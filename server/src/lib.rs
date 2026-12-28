#![forbid(unsafe_code)]
//! Bounded, authenticated directory state. No game traffic or relay allocation.
use hmac::{Hmac, Mac};
use sha2::Sha256;
use std::collections::{BTreeMap, VecDeque};
use std::net::SocketAddr;

pub const MAX_NODES: usize = 16;
pub const MAX_PACKET: usize = 256;
pub const LEASE_MS: u64 = 30_000;
pub const CHALLENGE_MS: u64 = 5_000;
type Key = [u8; 32];
type HmacSha256 = Hmac<Sha256>;

pub fn hex(bytes: &[u8]) -> String {
    const DIGITS: &[u8; 16] = b"0123456789abcdef";
    let mut result = String::with_capacity(bytes.len().saturating_mul(2));
    for &byte in bytes {
        result.push(DIGITS[(byte >> 4) as usize] as char);
        result.push(DIGITS[(byte & 15) as usize] as char);
    }
    result
}
pub fn unhex<const N: usize>(s: &str) -> Option<[u8; N]> {
    if s.len() != N * 2
        || !s
            .bytes()
            .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
    {
        return None;
    }
    let mut out = [0; N];
    for (i, b) in out.iter_mut().enumerate() {
        *b = u8::from_str_radix(&s[i * 2..i * 2 + 2], 16).ok()?;
    }
    Some(out)
}
/// Reject degenerate all-equal regional and game credentials, matching the
/// firmware UART parser. Callers must still obtain keys from a CSPRNG.
pub(crate) fn varied_key(key: &[u8; 32]) -> bool {
    key.iter().any(|b| *b != key[0])
}
pub fn token(s: &str, max: usize) -> bool {
    !s.is_empty()
        && s.len() <= max
        && s.as_bytes()[0].is_ascii_alphanumeric()
        && s.bytes()
            .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'-')
}
pub fn sign(body: &str, key: &Key) -> String {
    let mut mac = HmacSha256::new_from_slice(key).expect("fixed-size HMAC key");
    mac.update(body.as_bytes());
    format!("{body} {}", hex(&mac.finalize().into_bytes()))
}
pub fn verify<'a>(packet: &'a str, key: &Key) -> Option<&'a str> {
    let (body, tag) = packet.rsplit_once(' ')?;
    let tag = unhex::<32>(tag)?;
    let mut mac = HmacSha256::new_from_slice(key).ok()?;
    mac.update(body.as_bytes());
    mac.verify_slice(&tag).ok()?;
    Some(body)
}

struct Pending {
    source: SocketAddr,
    client: [u8; 16],
    challenge: [u8; 16],
    deadline: u64,
}
struct Lease {
    source: SocketAddr,
    deadline: u64,
    challenge: [u8; 16],
}
struct Node {
    region: String,
    profile: Option<String>,
    key: Key,
    pending: Option<Pending>,
    lease: Option<Lease>,
}

struct OwnerPolicy {
    scope: discovery::Scope,
    reader: Key,
    recent: VecDeque<(SocketAddr, [u8; 16])>,
    second: u64,
    used: u8,
    last: u64,
}
impl OwnerPolicy {
    fn query(&mut self, now: u64, source: SocketAddr, packet: &str) -> Option<[u8; 16]> {
        let body = verify(packet, &self.reader)?;
        let f: Vec<_> = body.split(' ').collect();
        if f.len() != 4
            || f[0] != "SLD2"
            || f[1] != "list"
            || f[2].parse::<SocketAddr>().ok() != Some(source)
            || f[2] != source.to_string()
        {
            return None;
        }
        let nonce = unhex::<16>(f[3])?;
        if nonce == [0; 16] || now < self.last || self.recent.contains(&(source, nonce)) {
            return None;
        }
        self.last = now;
        let second = now / 1000;
        if second != self.second {
            self.second = second;
            self.used = 0;
        }
        if self.used >= 16 {
            return None;
        }
        self.used += 1;
        if self.recent.len() >= 64 {
            self.recent.pop_front();
        }
        self.recent.push_back((source, nonce));
        Some(nonce)
    }
}
#[derive(Default)]
pub struct Directory {
    nodes: BTreeMap<String, Node>,
    owner: Option<OwnerPolicy>,
}
impl Directory {
    pub fn owner(scope: discovery::Scope, reader: Key) -> Option<Self> {
        if !varied_key(&reader) {
            return None;
        }
        Some(Self {
            nodes: BTreeMap::new(),
            owner: Some(OwnerPolicy {
                scope,
                reader,
                recent: VecDeque::new(),
                second: 0,
                used: 0,
                last: 0,
            }),
        })
    }
    pub fn provision_owner(&mut self, id: &str, region: &str, profile: &str, key: Key) -> bool {
        if self.owner.as_ref().is_none_or(|p| p.reader == key)
            || !varied_key(&key)
            || !discovery::valid_profile(profile)
        {
            return false;
        }
        if !self.provision_node(id, region, key) {
            return false;
        }
        self.nodes.get_mut(id).expect("new node").profile = Some(profile.into());
        true
    }
    pub fn provision(&mut self, id: &str, region: &str, key: Key) -> bool {
        if self.owner.is_some() {
            return false;
        }
        self.provision_node(id, region, key)
    }
    fn provision_node(&mut self, id: &str, region: &str, key: Key) -> bool {
        if self.nodes.len() == MAX_NODES
            || !token(id, 16)
            || !token(region, 16)
            || self.nodes.contains_key(id)
            || key == [0; 32]
            || self.nodes.values().any(|n| n.key == key)
        {
            return false;
        }
        self.nodes.insert(
            id.into(),
            Node {
                region: region.into(),
                profile: None,
                key,
                pending: None,
                lease: None,
            },
        );
        true
    }

    /// Catalog observes the UDP source, never trusts a submitted address or load.
    /// A fresh opaque challenge is consumed exactly once; duplicate proof may
    /// recover the ACK but cannot extend a lease.
    pub fn handle(
        &mut self,
        now: u64,
        source: SocketAddr,
        bytes: &[u8],
        mut random: impl FnMut() -> Option<[u8; 16]>,
    ) -> Option<String> {
        let scope = self
            .owner
            .as_ref()
            .map_or(discovery::Scope::Loopback, |p| p.scope);
        if bytes.len() > MAX_PACKET || !scope.accepts(source) {
            return None;
        }
        let packet = std::str::from_utf8(bytes).ok()?;
        if packet.starts_with("SLD2 list ") {
            let nonce = self.owner.as_mut()?.query(now, source, packet)?;
            return self.owner_list(now, source, nonce);
        }
        if packet == "SLD1 list" {
            return self.owner.is_none().then(|| self.list(now));
        }
        let version = if self.owner.is_some() { "SLD2" } else { "SLD1" };
        let mut fields = packet.split(' ');
        if fields.next()? != version {
            return None;
        }
        let kind = fields.next()?;
        let id = fields.next()?;
        if self.nodes.iter().any(|(other, n)| {
            other != id
                && n.lease
                    .as_ref()
                    .is_some_and(|l| now < l.deadline && l.source == source)
        }) {
            return None;
        }
        let n = self.nodes.get_mut(id)?;
        let body = verify(packet, &n.key)?;
        let f: Vec<_> = body.split(' ').collect();
        let off = if let Some(profile) = n.profile.as_ref() {
            if f.get(3) != Some(&profile.as_str()) {
                return None;
            }
            4
        } else {
            3
        };
        if f.len() != off + 1 {
            return None;
        }
        let suffix = n
            .profile
            .as_ref()
            .map_or_else(String::new, |p| format!(" {p}"));
        let nonce = unhex::<16>(f[off])?;
        if nonce == [0; 16] {
            return None;
        }
        match kind {
            "hello" => {
                if n.lease
                    .as_ref()
                    .is_some_and(|l| now < l.deadline && l.source != source)
                {
                    return None;
                }
                if let Some(p) = n.pending.as_ref().filter(|p| now < p.deadline) {
                    if p.source != source || p.client != nonce {
                        return None;
                    }
                    return Some(sign(
                        &format!(
                            "{version} challenge {id}{suffix} {} {}",
                            hex(&nonce),
                            hex(&p.challenge)
                        ),
                        &n.key,
                    ));
                }
                let challenge = random()?;
                if challenge == [0; 16] {
                    return None;
                }
                n.pending = Some(Pending {
                    source,
                    client: nonce,
                    challenge,
                    deadline: now.checked_add(CHALLENGE_MS)?,
                });
                Some(sign(
                    &format!(
                        "{version} challenge {id}{suffix} {} {}",
                        hex(&nonce),
                        hex(&challenge)
                    ),
                    &n.key,
                ))
            }
            "proof" => {
                if let Some(p) = n
                    .pending
                    .as_ref()
                    .filter(|p| now < p.deadline && p.source == source && p.challenge == nonce)
                {
                    let deadline = now.checked_add(LEASE_MS)?;
                    n.lease = Some(Lease {
                        source,
                        deadline,
                        challenge: p.challenge,
                    });
                    n.pending = None;
                } else if !n
                    .lease
                    .as_ref()
                    .is_some_and(|l| now < l.deadline && source == l.source && nonce == l.challenge)
                {
                    return None;
                }
                Some(sign(
                    &format!("{version} ack {id}{suffix} {}", hex(&nonce)),
                    &n.key,
                ))
            }
            _ => None,
        }
    }
    fn owner_list(&self, now: u64, source: SocketAddr, nonce: [u8; 16]) -> Option<String> {
        let p = self.owner.as_ref()?;
        let mut body = format!("SLD2 nodes {source} {}\n", hex(&nonce));
        for (id, node) in &self.nodes {
            if let Some(l) = node.lease.as_ref().filter(|l| now < l.deadline) {
                let profile = node.profile.as_ref()?;
                body.push_str(&format!(
                    "{id} {} {profile} {} {}\n",
                    node.region,
                    l.source,
                    l.deadline - now
                ));
            }
        }
        let wire = sign(&body, &p.reader);
        (wire.len() <= discovery::MAX_LIST).then_some(wire)
    }
    pub fn list(&self, now: u64) -> String {
        let mut out = "SLD1 nodes\n".to_string();
        if self.owner.is_some() {
            return out;
        }
        for (id, node) in &self.nodes {
            if let Some(l) = node.lease.as_ref().filter(|l| now < l.deadline) {
                // Endpoint has been verified on IPv4 loopback.
                out.push_str(&format!(
                    "{id} {} {} {}\n",
                    node.region,
                    l.source,
                    l.deadline - now
                ));
            }
        }
        out
    }
}

pub mod region;

pub mod discovery;

pub mod broker;

pub mod client;

pub mod private_lan;

pub mod pair;

pub mod party;

pub mod party_secure;
