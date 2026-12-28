//! Two-slot, pre-authorized regional rooms. No arbitrary destination forwarding.
use crate::{hex, sign, token, unhex, verify};
use std::{collections::BTreeMap, net::SocketAddr};

pub const MAX_ROOMS: usize = 16;
pub const MAX_PACKET: usize = 512;
pub const ROOM_MS: u64 = 120_000;
pub const STADIUM_ROOM_MS: u64 = 1_800_000;
pub const CHALLENGE_MS: u64 = 5_000;
pub const RATE_PER_SECOND: u16 = 120;
const INNER_MIN: usize = 88;
const INNER_MAX: usize = 142;
pub const ENCRYPTED_INNER_MAX: usize = 182;
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum RoomMode {
    Lan,
    Encrypted,
}
impl RoomMode {
    pub(crate) fn wire(self) -> &'static str {
        match self {
            Self::Lan => "SLR1",
            Self::Encrypted => "SLR2",
        }
    }
}
type Key = [u8; 32];

#[derive(Default)]
pub(crate) struct Replay {
    high: u64,
    seen: u64,
}
impl Replay {
    pub(crate) fn accept(&mut self, seq: u64) -> bool {
        if seq == 0 || seq == u64::MAX {
            return false;
        }
        if seq > self.high {
            let diff = seq - self.high;
            self.seen = if diff >= 64 {
                1
            } else {
                (self.seen << diff) | 1
            };
            self.high = seq;
            return true;
        }
        let age = self.high - seq;
        if age >= 64 || self.seen & (1 << age) != 0 {
            return false;
        }
        self.seen |= 1 << age;
        true
    }
}
#[derive(Default)]
struct Budget {
    second: u64,
    used: u16,
}
impl Budget {
    fn charge(&mut self, now: u64) -> bool {
        self.charge_limit(now, RATE_PER_SECOND)
    }
    fn charge_limit(&mut self, now: u64, limit: u16) -> bool {
        let second = now / 1000;
        if second != self.second {
            self.second = second;
            self.used = 0;
        }
        if self.used >= limit {
            return false;
        }
        self.used += 1;
        true
    }
}
struct Pending {
    src: SocketAddr,
    client_nonce: [u8; 16],
    nonce: [u8; 16],
    deadline: u64,
}
struct Bound {
    src: SocketAddr,
    nonce: [u8; 16],
    replay: Replay,
}
struct Slot {
    key: Key,
    pending: Option<Pending>,
    bound: Option<Bound>,
    budget: Budget,
}
impl Slot {
    fn new(key: Key) -> Self {
        Self {
            key,
            pending: None,
            bound: None,
            budget: Budget::default(),
        }
    }
}
struct Room {
    mode: RoomMode,
    session: u64,
    expires: u64,
    slots: [Slot; 2],
}

#[derive(Default)]
pub struct Region {
    rooms: BTreeMap<String, Room>,
    private: Option<crate::private_lan::PrivateSubnet>,
    private_encrypted: bool,
    ingress: Budget,
}
#[derive(Debug, PartialEq, Eq)]
pub struct Response {
    pub destination: SocketAddr,
    pub packet: String,
}

fn seq(s: &str) -> Option<u64> {
    Some(u64::from_be_bytes(unhex::<8>(s)?))
}

/// Strict SLN3 framing only. The relay has no game key and cannot authenticate
/// game inputs. All game protocol authentication remains at the final peer.
pub(crate) fn inner_valid(s: &str, session: u64, role: usize) -> bool {
    if s.len() < INNER_MIN * 2
        || s.len() > INNER_MAX * 2
        || s.len() % 2 != 0
        || !s
            .bytes()
            .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
    {
        return false;
    }
    let Some(h) = unhex::<24>(&s[..48]) else {
        return false;
    };
    let n = h[6] as usize;
    if &h[..4] != b"SLN3"
        || h[5] as usize != role
        || h[7] != 0
        || h[8..16] != session.to_be_bytes()
        || s.len() != (INNER_MIN + n) * 2
    {
        return false;
    }
    let seq = u64::from_be_bytes(h[16..24].try_into().expect("fixed header"));
    match h[4] {
        1 | 2 => n == 0 && seq == 0,
        3 => (26..=54).contains(&n) && (n - 22) % 4 == 0 && seq != 0 && seq != u64::MAX,
        _ => false,
    }
}
/// The encrypted room can carry only clear handshake controls or sealed
/// SLE1 records. The relay checks framing, never the end-to-end game tag.
pub(crate) fn inner_valid_for(mode: RoomMode, s: &str, session: u64, role: usize) -> bool {
    if mode == RoomMode::Lan {
        return inner_valid(s, session, role);
    }
    if s.len() == INNER_MIN * 2 && inner_valid(s, session, role) {
        return &s[8..10] == "01" || &s[8..10] == "02";
    }
    if s.len() < (24 + 114 + 16) * 2
        || s.len() > ENCRYPTED_INNER_MAX * 2
        || s.len() % 2 != 0
        || !s
            .bytes()
            .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
    {
        return false;
    }
    let Some(h) = unhex::<24>(&s[..48]) else {
        return false;
    };
    let n = u16::from_be_bytes([h[6], h[7]]) as usize;
    let seq = u64::from_be_bytes(h[16..24].try_into().expect("fixed header"));
    &h[..4] == b"SLE1"
        && h[4] as usize == role
        && h[5] == 0
        && h[8..16] == session.to_be_bytes()
        && (114..=INNER_MAX).contains(&n)
        && (n - 114) % 4 == 0
        && s.len() == (24 + n + 16) * 2
        && seq > 0
        && seq <= 1 << 24
}
impl Region {
    pub fn private_lan(subnet: crate::private_lan::PrivateSubnet) -> Self {
        Self {
            private: Some(subnet),
            ..Self::default()
        }
    }
    /// Separate, static encrypted-only private interface policy.
    pub fn private_encrypted(subnet: crate::private_lan::PrivateSubnet) -> Self {
        Self {
            private: Some(subnet),
            private_encrypted: true,
            ..Self::default()
        }
    }
    pub fn permits_service_endpoint(&self, endpoint: SocketAddr) -> bool {
        match self.private {
            Some(subnet) => endpoint == subnet.bind(),
            None => crate::discovery::local_endpoint(endpoint),
        }
    }
    pub fn prune(&mut self, now: u64) {
        self.rooms.retain(|_, room| now < room.expires);
    }
    pub fn provision(&mut self, now: u64, id: &str, session: u64, keys: [Key; 2]) -> bool {
        if self.private_encrypted {
            return false;
        }
        self.provision_mode(now, id, session, keys, RoomMode::Lan, ROOM_MS)
    }
    /// Encrypted rooms require explicit loopback or encrypted-only private policy.
    pub fn provision_encrypted(
        &mut self,
        now: u64,
        id: &str,
        session: u64,
        keys: [Key; 2],
    ) -> bool {
        if self.private.is_some() && !self.private_encrypted {
            return false;
        }
        self.provision_mode(now, id, session, keys, RoomMode::Encrypted, ROOM_MS)
    }
    /// Explicit long-lived opaque Stadium room. The lease is absolute,
    /// owner-provisioned and never extended by heartbeat or data.
    pub fn provision_stadium_encrypted(
        &mut self,
        now: u64,
        id: &str,
        session: u64,
        keys: [Key; 2],
    ) -> bool {
        if self.private.is_some() && !self.private_encrypted {
            return false;
        }
        self.provision_mode(now, id, session, keys, RoomMode::Encrypted, STADIUM_ROOM_MS)
    }
    /// Parse exactly the static owner-local room service format. No room
    /// file can implicitly enable encrypted mode, ordinary mode or a broker.
    pub fn provision_static_line(&mut self, now: u64, line: &str, encrypted_only: bool) -> bool {
        let f: Vec<_> = line.split(' ').collect();
        let fields = if encrypted_only {
            if f.len() != 5 || !matches!(f[0], "encrypted" | "stadium") {
                return false;
            }
            &f[1..]
        } else {
            if f.len() != 4 {
                return false;
            }
            &f[..]
        };
        let Some(session) = unhex::<8>(fields[1]).map(u64::from_be_bytes) else {
            return false;
        };
        let (Some(a), Some(b)) = (unhex(fields[2]), unhex(fields[3])) else {
            return false;
        };
        if encrypted_only && f[0] == "stadium" {
            self.provision_stadium_encrypted(now, fields[0], session, [a, b])
        } else if encrypted_only {
            self.provision_encrypted(now, fields[0], session, [a, b])
        } else {
            self.provision(now, fields[0], session, [a, b])
        }
    }
    fn provision_mode(
        &mut self,
        now: u64,
        id: &str,
        session: u64,
        keys: [Key; 2],
        mode: RoomMode,
        lifetime: u64,
    ) -> bool {
        self.prune(now);
        if self.rooms.len() >= MAX_ROOMS
            || !token(id, 16)
            || session == 0
            || self.rooms.contains_key(id)
            || keys[0] == keys[1]
            || keys.iter().any(|k| !crate::varied_key(k))
            || self
                .rooms
                .values()
                .any(|r| r.session == session || r.slots.iter().any(|s| keys.contains(&s.key)))
        {
            return false;
        }
        let Some(expires) = now.checked_add(lifetime) else {
            return false;
        };
        self.rooms.insert(
            id.into(),
            Room {
                mode,
                session,
                expires,
                slots: keys.map(Slot::new),
            },
        );
        true
    }

    /// The absolute admission lifetime is fixed at provisioning. No packet,
    /// including a fresh authenticated one, can renew a room or move a role.
    pub fn handle(
        &mut self,
        now: u64,
        source: SocketAddr,
        bytes: &[u8],
        mut random: impl FnMut() -> Option<[u8; 16]>,
    ) -> Option<Response> {
        if bytes.len() > MAX_PACKET {
            return None;
        }
        if let Some(subnet) = self.private {
            // Bound unauthenticated work by a single global ingress budget,
            // before any HMAC verification. No attacker-keyed state.
            if !subnet.accepts(source) || !self.ingress.charge_limit(now, 4096) {
                return None;
            }
        } else if !crate::discovery::local_endpoint(source) {
            return None;
        }
        let packet = std::str::from_utf8(bytes).ok()?;
        let mut f = packet.split(' ');
        let protocol = f.next()?;
        let kind = f.next()?;
        let id = f.next()?;
        let role = match f.next()? {
            "0" => 0,
            "1" => 1,
            _ => return None,
        };
        let room = self.rooms.get_mut(id)?;
        if protocol != room.mode.wire() || now >= room.expires {
            return None;
        }
        let (slot, other) = if role == 0 {
            let [a, b] = &mut room.slots;
            (a, b)
        } else {
            let [a, b] = &mut room.slots;
            (b, a)
        };
        let body = verify(packet, &slot.key)?;
        let fields: Vec<_> = body.split(' ').collect();
        let nonce = unhex::<16>(fields.get(4)?)?;
        if nonce == [0; 16] {
            return None;
        }
        // Source mismatch never consumes the bound endpoint's budget.
        if slot.bound.as_ref().is_some_and(|b| b.src != source) {
            return None;
        }
        if !slot.budget.charge(now) {
            return None;
        }
        let response = |body: &str| {
            Some(Response {
                destination: source,
                packet: sign(body, &slot.key),
            })
        };
        match kind {
            "hello" if fields.len() == 5 => {
                if slot.bound.is_some() {
                    return None;
                }
                if let Some(p) = slot.pending.as_ref().filter(|p| now < p.deadline) {
                    if p.src != source || p.client_nonce != nonce {
                        return None;
                    }
                    return response(&format!(
                        "{protocol} challenge {id} {role} {} {}",
                        hex(&nonce),
                        hex(&p.nonce)
                    ));
                }
                let challenge = random()?;
                if challenge == [0; 16] {
                    return None;
                }
                slot.pending = Some(Pending {
                    src: source,
                    client_nonce: nonce,
                    nonce: challenge,
                    deadline: now.checked_add(CHALLENGE_MS)?,
                });
                response(&format!(
                    "{protocol} challenge {id} {role} {} {}",
                    hex(&nonce),
                    hex(&challenge)
                ))
            }
            "proof" if fields.len() == 5 => {
                if slot.bound.is_none() {
                    let p = slot.pending.as_ref()?;
                    if now >= p.deadline
                        || p.src != source
                        || p.nonce != nonce
                        || other.bound.as_ref().is_some_and(|b| b.src == source)
                    {
                        return None;
                    }
                    slot.bound = Some(Bound {
                        src: source,
                        nonce,
                        replay: Replay::default(),
                    });
                    slot.pending = None;
                }
                if slot.bound.as_ref()?.nonce != nonce {
                    return None;
                }
                response(&format!("{protocol} ack {id} {role} {}", hex(&nonce)))
            }
            "peer" if fields.len() == 6 => {
                let bound = slot.bound.as_mut()?;
                let peer = other.bound.as_ref()?;
                let s = seq(fields[5])?;
                if bound.nonce != nonce || !bound.replay.accept(s) {
                    return None;
                }
                response(&format!(
                    "{protocol} peer-at {id} {role} {} {} {}",
                    hex(&nonce),
                    fields[5],
                    peer.src
                ))
            }
            "data" if fields.len() == 7 => {
                let bound = slot.bound.as_mut()?;
                let peer = other.bound.as_ref()?;
                let s = seq(fields[5])?;
                if bound.nonce != nonce
                    || !inner_valid_for(room.mode, fields[6], room.session, role)
                    || !bound.replay.accept(s)
                {
                    return None;
                }
                Some(Response {
                    destination: peer.src,
                    packet: sign(
                        &format!(
                            "{protocol} from {id} {role} {} {} {}",
                            hex(&peer.nonce),
                            fields[5],
                            fields[6]
                        ),
                        &other.key,
                    ),
                })
            }
            _ => None,
        }
    }
}
