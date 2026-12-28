//! Nonblocking catalog registration and bounded local discovery.
use crate::private_lan::PrivateSubnet;
use crate::{hex, sign, token, unhex, verify, LEASE_MS, MAX_NODES};
use std::{collections::BTreeSet, net::SocketAddr};

pub const MAX_LIST: usize = 2048;
pub const PING_BYTES: usize = 20;
pub const RETRY_MS: u64 = 250;
pub const RENEW_MS: u64 = 10_000;
const ATTEMPT_MS: u64 = 5_000;
type Key = [u8; 32];

pub fn local_endpoint(a: SocketAddr) -> bool {
    a.is_ipv4() && a.ip().is_loopback() && a.port() != 0
}

/// Explicit address policy. Private mode is anchored to the caller's
/// independently verified active interface, never a wildcard or public bind.
#[derive(Clone, Copy, Debug)]
pub enum Scope {
    Loopback,
    Private(PrivateSubnet),
}
impl Scope {
    pub fn accepts(self, endpoint: SocketAddr) -> bool {
        match self {
            Self::Loopback => local_endpoint(endpoint),
            Self::Private(s) => s.accepts(endpoint),
        }
    }
}
pub fn valid_profile(profile: &str) -> bool {
    matches!(profile, "stadium" | "encrypted" | "lan")
}
enum Phase {
    Idle,
    Hello([u8; 16]),
    Proof([u8; 16]),
}
pub struct Registration {
    id: String,
    key: Key,
    catalog: SocketAddr,
    phase: Phase,
    next: u64,
    deadline: u64,
    profile: Option<String>,
}
impl Registration {
    pub fn new(id: &str, key: Key, catalog: SocketAddr) -> Option<Self> {
        if !token(id, 16) || key == [0; 32] || !local_endpoint(catalog) {
            return None;
        }
        Some(Self {
            id: id.into(),
            key,
            catalog,
            phase: Phase::Idle,
            next: 0,
            deadline: 0,
            profile: None,
        })
    }
    pub fn new_owner(
        id: &str,
        key: Key,
        catalog: SocketAddr,
        scope: Scope,
        profile: &str,
    ) -> Option<Self> {
        if !token(id, 16)
            || !crate::varied_key(&key)
            || !scope.accepts(catalog)
            || !valid_profile(profile)
        {
            return None;
        }
        Some(Self {
            id: id.into(),
            key,
            catalog,
            phase: Phase::Idle,
            next: 0,
            deadline: 0,
            profile: Some(profile.into()),
        })
    }
    pub fn owner(&self) -> bool {
        self.profile.is_some()
    }
    pub fn matches_key(&self, key: &Key) -> bool {
        &self.key == key
    }
    fn version(&self) -> &str {
        if self.owner() {
            "SLD2"
        } else {
            "SLD1"
        }
    }
    pub fn endpoint(&self) -> SocketAddr {
        self.catalog
    }

    /// The serving socket calls this while owning its receive loop. No waiting
    /// on authentication or a down catalog can block room traffic.
    pub fn tick(&mut self, now: u64, random: impl FnOnce() -> Option<[u8; 16]>) -> Option<String> {
        if !matches!(self.phase, Phase::Idle) && now >= self.deadline {
            self.phase = Phase::Idle;
            self.next = now.saturating_add(RETRY_MS);
        }
        if now < self.next {
            return None;
        }
        if matches!(self.phase, Phase::Idle) {
            self.next = now.saturating_add(RETRY_MS);
            let nonce = random()?;
            if nonce == [0; 16] {
                return None;
            }
            self.deadline = now.checked_add(ATTEMPT_MS)?;
            self.phase = Phase::Hello(nonce);
        }
        self.next = now.saturating_add(RETRY_MS);
        let suffix = self
            .profile
            .as_ref()
            .map_or_else(String::new, |p| format!(" {p}"));
        match self.phase {
            Phase::Hello(nonce) => Some(sign(
                &format!(
                    "{} hello {}{suffix} {}",
                    self.version(),
                    self.id,
                    hex(&nonce)
                ),
                &self.key,
            )),
            Phase::Proof(nonce) => Some(sign(
                &format!(
                    "{} proof {}{suffix} {}",
                    self.version(),
                    self.id,
                    hex(&nonce)
                ),
                &self.key,
            )),
            Phase::Idle => None,
        }
    }
    pub fn receive(&mut self, now: u64, source: SocketAddr, packet: &[u8]) -> bool {
        if source != self.catalog || packet.len() > crate::MAX_PACKET || now >= self.deadline {
            return false;
        }
        let Some(body) = std::str::from_utf8(packet)
            .ok()
            .and_then(|p| verify(p, &self.key))
        else {
            return false;
        };
        let f: Vec<_> = body.split(' ').collect();
        if f.first() != Some(&self.version()) || f.get(2) != Some(&self.id.as_str()) {
            return false;
        }
        let off = if let Some(profile) = self.profile.as_ref() {
            if f.get(3) != Some(&profile.as_str()) {
                return false;
            }
            4
        } else {
            3
        };
        match self.phase {
            Phase::Hello(client)
                if f.len() == off + 2
                    && f[1] == "challenge"
                    && unhex::<16>(f[off]) == Some(client) =>
            {
                let Some(challenge) = unhex::<16>(f[off + 1]) else {
                    return false;
                };
                if challenge == [0; 16] {
                    return false;
                }
                self.phase = Phase::Proof(challenge);
                self.next = now;
                true
            }
            Phase::Proof(challenge)
                if f.len() == off + 1
                    && f[1] == "ack"
                    && unhex::<16>(f[off]) == Some(challenge) =>
            {
                self.phase = Phase::Idle;
                self.next = now.saturating_add(RENEW_MS);
                true
            }
            _ => false,
        }
    }
}

/// A ping is precisely a marker plus a random 16-byte nonce. No larger reply
/// or state allocation, and no caller-supplied destination.
pub fn ping(nonce: [u8; 16]) -> [u8; PING_BYTES] {
    let mut p = [0; PING_BYTES];
    p[..4].copy_from_slice(b"SLP1");
    p[4..].copy_from_slice(&nonce);
    p
}
pub fn pong(source: SocketAddr, packet: &[u8]) -> Option<[u8; PING_BYTES]> {
    pong_scoped(Scope::Loopback, source, packet)
}
pub fn pong_scoped(scope: Scope, source: SocketAddr, packet: &[u8]) -> Option<[u8; PING_BYTES]> {
    if !scope.accepts(source)
        || packet.len() != PING_BYTES
        || &packet[..4] != b"SLP1"
        || packet[4..] == [0; 16]
    {
        return None;
    }
    let mut p = [0; PING_BYTES];
    p[..4].copy_from_slice(b"SLQ1");
    p[4..].copy_from_slice(&packet[4..]);
    Some(p)
}
pub fn pong_matches(request: &[u8; PING_BYTES], response: &[u8]) -> bool {
    response.len() == PING_BYTES && &response[..4] == b"SLQ1" && request[4..] == response[4..]
}

#[derive(Debug, PartialEq, Eq)]
pub struct Candidate {
    pub id: String,
    pub region: String,
    pub endpoint: SocketAddr,
    pub ttl_ms: u64,
}
/// A malformed directory reply is rejected in full. It is not a trust root;
/// The parsed region and endpoint are discovery hints only.
pub fn parse_list(bytes: &[u8]) -> Option<Vec<Candidate>> {
    if bytes.len() > MAX_LIST || !bytes.ends_with(b"\n") {
        return None;
    }
    let s = std::str::from_utf8(bytes).ok()?;
    let mut lines = s.strip_suffix('\n')?.split('\n');
    if lines.next()? != "SLD1 nodes" {
        return None;
    }
    let mut ids = BTreeSet::new();
    let mut endpoints = BTreeSet::new();
    let mut out = Vec::new();
    for line in lines {
        if out.len() >= MAX_NODES {
            return None;
        }
        let f: Vec<_> = line.split(' ').collect();
        if f.len() != 4 || !token(f[0], 16) || !token(f[1], 16) {
            return None;
        }
        let endpoint: SocketAddr = f[2].parse().ok()?;
        let ttl_ms: u64 = f[3].parse().ok()?;
        if !local_endpoint(endpoint)
            || ttl_ms == 0
            || ttl_ms > LEASE_MS
            || !ids.insert(f[0])
            || !endpoints.insert(endpoint)
        {
            return None;
        }
        out.push(Candidate {
            id: f[0].into(),
            region: f[1].into(),
            endpoint,
            ttl_ms,
        });
    }
    Some(out)
}

/// Owner-reader request is bound to its observed endpoint and fresh nonce.
/// Reader authentication is separate from operator enrollment credentials.
pub fn owner_list_request(source: SocketAddr, nonce: [u8; 16], key: &Key) -> Option<String> {
    if nonce == [0; 16] || !crate::varied_key(key) {
        return None;
    }
    Some(sign(&format!("SLD2 list {source} {}", hex(&nonce)), key))
}
#[derive(Debug, PartialEq, Eq)]
pub struct OwnerCandidate {
    pub id: String,
    pub region: String,
    pub profile: String,
    pub endpoint: SocketAddr,
    pub ttl_ms: u64,
}
pub fn parse_owner_list(
    bytes: &[u8],
    key: &Key,
    source: SocketAddr,
    nonce: [u8; 16],
    scope: Scope,
) -> Option<Vec<OwnerCandidate>> {
    if bytes.len() > MAX_LIST || nonce == [0; 16] || !crate::varied_key(key) {
        return None;
    }
    let body = verify(std::str::from_utf8(bytes).ok()?, key)?;
    let mut lines = body.strip_suffix('\n')?.split('\n');
    let expected = format!("SLD2 nodes {source} {}", hex(&nonce));
    if lines.next()? != expected {
        return None;
    }
    let mut ids = BTreeSet::new();
    let mut endpoints = BTreeSet::new();
    let mut out = Vec::new();
    for line in lines {
        let f: Vec<_> = line.split(' ').collect();
        if out.len() >= MAX_NODES
            || f.len() != 5
            || !token(f[0], 16)
            || !token(f[1], 16)
            || !valid_profile(f[2])
        {
            return None;
        }
        let endpoint: SocketAddr = f[3].parse().ok()?;
        let ttl_ms: u64 = f[4].parse().ok()?;
        if !scope.accepts(endpoint)
            || endpoint.to_string() != f[3]
            || ttl_ms.to_string() != f[4]
            || ttl_ms == 0
            || ttl_ms > LEASE_MS
            || !ids.insert(f[0])
            || !endpoints.insert(endpoint)
        {
            return None;
        }
        out.push(OwnerCandidate {
            id: f[0].into(),
            region: f[1].into(),
            profile: f[2].into(),
            endpoint,
            ttl_ms,
        });
    }
    Some(out)
}

/// An explicit, still-live owner-enrolled Stadium node for private room
/// preparation. The caller must separately probe the observed endpoint and
/// recheck its lease and local interface before generating credentials.
pub fn choose_stadium_private(
    entries: Vec<OwnerCandidate>,
    id: &str,
    elapsed_ms: u64,
) -> Option<OwnerCandidate> {
    if !token(id, 16) {
        return None;
    }
    entries.into_iter().find(|c| {
        c.id == id
            && c.profile == "stadium"
            && elapsed_ms < c.ttl_ms
            && crate::private_lan::private_endpoint(c.endpoint)
    })
}
