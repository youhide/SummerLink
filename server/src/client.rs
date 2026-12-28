//! Host-side reference adapter for the regional envelope. Game authentication
//! is deliberately performed outside this layer by the existing SLN3 endpoint.
use crate::{
    discovery::local_endpoint,
    hex,
    region::{inner_valid_for, Replay, RoomMode, ENCRYPTED_INNER_MAX, MAX_PACKET},
    sign, token, unhex, verify,
};
use std::net::SocketAddr;
const RETRY_MS: u64 = 250;
const ADMISSION_MS: u64 = 15_000;
pub const MAX_INNER: usize = ENCRYPTED_INNER_MAX;

pub struct Credential {
    mode: RoomMode,
    room: String,
    session: u64,
    endpoint: SocketAddr,
    role: usize,
    key: [u8; 32],
}
impl Credential {
    pub fn parse(input: &str) -> Option<Self> {
        if input.len() > 256 {
            return None;
        }
        let f: Vec<_> = input
            .strip_suffix('\n')
            .unwrap_or(input)
            .split(' ')
            .collect();
        if f.len() != 7 || f[1] != "credentials" || !token(f[2], 16) {
            return None;
        }
        let mode = match f[0] {
            "SLB1" => RoomMode::Lan,
            "SLB2" | "SLB3" => RoomMode::Encrypted,
            _ => return None,
        };
        let session = u64::from_be_bytes(unhex(f[3])?);
        let endpoint = f[4].parse().ok()?;
        let role = match f[5] {
            "0" => 0,
            "1" => 1,
            _ => return None,
        };
        let key = unhex(f[6])?;
        if session == 0 || !local_endpoint(endpoint) || !crate::varied_key(&key) {
            return None;
        }
        Some(Self {
            mode,
            room: f[2].into(),
            session,
            endpoint,
            role,
            key,
        })
    }
    pub fn endpoint(&self) -> SocketAddr {
        self.endpoint
    }
    pub fn encrypted(&self) -> bool {
        self.mode == RoomMode::Encrypted
    }
}
enum Phase {
    Hello,
    Proof,
    Peer,
    Ready,
    Failed,
}
pub struct RelayClient {
    credential: Credential,
    phase: Phase,
    client: [u8; 16],
    challenge: [u8; 16],
    deadline: u64,
    next_retry: u64,
    last_time: u64,
    next_seq: u64,
    query: u64,
    received: Replay,
    peer: Option<SocketAddr>,
}
impl RelayClient {
    pub fn new(credential: Credential, client: [u8; 16], now: u64) -> Option<Self> {
        if client == [0; 16] {
            return None;
        }
        Some(Self {
            credential,
            phase: Phase::Hello,
            client,
            challenge: [0; 16],
            deadline: now.checked_add(ADMISSION_MS)?,
            next_retry: now,
            last_time: now,
            next_seq: 1,
            query: 0,
            received: Replay::default(),
            peer: None,
        })
    }
    pub fn endpoint(&self) -> SocketAddr {
        self.credential.endpoint
    }
    pub fn ready(&self) -> bool {
        matches!(self.phase, Phase::Ready)
    }
    pub fn failed(&self) -> bool {
        matches!(self.phase, Phase::Failed)
    }
    pub fn peer(&self) -> Option<SocketAddr> {
        self.peer
    }
    fn observe(&mut self, now: u64) -> bool {
        if self.failed() {
            return false;
        }
        if now < self.last_time || (!self.ready() && now >= self.deadline) {
            self.phase = Phase::Failed;
            return false;
        }
        self.last_time = now;
        true
    }
    fn sequence(&mut self) -> Option<u64> {
        if self.next_seq == u64::MAX {
            self.phase = Phase::Failed;
            return None;
        }
        let s = self.next_seq;
        self.next_seq += 1;
        Some(s)
    }
    pub fn tick(&mut self, now: u64) -> Option<String> {
        if !self.observe(now) || self.ready() || now < self.next_retry {
            return None;
        }
        self.next_retry = now.saturating_add(RETRY_MS);
        let c = &self.credential;
        let protocol = c.mode.wire();
        let body = match self.phase {
            Phase::Hello => format!(
                "{protocol} hello {} {} {}",
                c.room,
                c.role,
                hex(&self.client)
            ),
            Phase::Proof => format!(
                "{protocol} proof {} {} {}",
                c.room,
                c.role,
                hex(&self.challenge)
            ),
            Phase::Peer => {
                self.query = self.sequence()?;
                format!(
                    "{protocol} peer {} {} {} {:016x}",
                    self.credential.room,
                    self.credential.role,
                    hex(&self.challenge),
                    self.query
                )
            }
            _ => return None,
        };
        Some(sign(&body, &self.credential.key))
    }

    /// Returns only an opaque, frame-validated SLN3 datagram after authenticating
    /// the outer response. The actual game endpoint must verify its own HMAC.
    pub fn receive(&mut self, now: u64, source: SocketAddr, packet: &[u8]) -> Option<Vec<u8>> {
        if !self.observe(now) || source != self.endpoint() || packet.len() > MAX_PACKET {
            return None;
        }
        let c = &self.credential;
        let body = verify(std::str::from_utf8(packet).ok()?, &c.key)?;
        let f: Vec<_> = body.split(' ').collect();
        if f.first() != Some(&c.mode.wire()) || f.get(2) != Some(&c.room.as_str()) {
            return None;
        }
        let own_role = if c.role == 0 { "0" } else { "1" };
        let opposite = if c.role == 0 { "1" } else { "0" };
        match self.phase {
            Phase::Hello
                if f.len() == 6
                    && f[1] == "challenge"
                    && f[3] == own_role
                    && unhex::<16>(f[4]) == Some(self.client) =>
            {
                let challenge = unhex::<16>(f[5])?;
                if challenge == [0; 16] {
                    return None;
                }
                self.challenge = challenge;
                self.phase = Phase::Proof;
                self.next_retry = now;
                None
            }
            Phase::Proof
                if f.len() == 5
                    && f[1] == "ack"
                    && f[3] == own_role
                    && unhex::<16>(f[4]) == Some(self.challenge) =>
            {
                self.phase = Phase::Peer;
                self.next_retry = now;
                None
            }
            Phase::Peer
                if f.len() == 7
                    && f[1] == "peer-at"
                    && f[3] == own_role
                    && unhex::<16>(f[4]) == Some(self.challenge) =>
            {
                let query = u64::from_be_bytes(unhex(f[5])?);
                let endpoint = f[6].parse().ok()?;
                if self.query == 0 || query != self.query || !local_endpoint(endpoint) {
                    return None;
                }
                self.peer = Some(endpoint);
                self.phase = Phase::Ready;
                None
            }
            Phase::Ready
                if f.len() == 7
                    && f[1] == "from"
                    && f[3] == opposite
                    && unhex::<16>(f[4]) == Some(self.challenge) =>
            {
                let seq = u64::from_be_bytes(unhex(f[5])?);
                if !inner_valid_for(c.mode, f[6], c.session, 1 - c.role)
                    || !self.received.accept(seq)
                {
                    return None;
                }
                let bytes = (0..f[6].len())
                    .step_by(2)
                    .map(|i| u8::from_str_radix(&f[6][i..i + 2], 16))
                    .collect::<Result<Vec<_>, _>>()
                    .ok()?;
                Some(bytes)
            }
            _ => None,
        }
    }

    pub fn transmit(&mut self, now: u64, inner: &[u8]) -> Option<String> {
        if !self.observe(now) || !self.ready() || inner.len() > MAX_INNER {
            return None;
        }
        let payload = hex(inner);
        if !inner_valid_for(
            self.credential.mode,
            &payload,
            self.credential.session,
            self.credential.role,
        ) {
            return None;
        }
        let seq = self.sequence()?;
        let c = &self.credential;
        let protocol = c.mode.wire();
        Some(sign(
            &format!(
                "{protocol} data {} {} {} {seq:016x} {payload}",
                c.room,
                c.role,
                hex(&self.challenge)
            ),
            &c.key,
        ))
    }
}
