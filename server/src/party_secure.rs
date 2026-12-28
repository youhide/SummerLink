//! SLP2: independently encrypted coordinator/role links for SLP1 game
//! records. The trusted coordinator sees confirmed game inputs. No public
//! listener, certificate service or firmware profile is implied.
use crate::{hex, sign, unhex, varied_key, verify};
use aes_gcm::{
    aead::{Aead, Payload},
    Aes256Gcm, KeyInit, Nonce,
};
use hmac::{Hmac, Mac};
use sha2::Sha256;

const HEADER: usize = 26;
pub const MAX_SECURE_WIRE: usize = HEADER + crate::party::MAX_WIRE + 16;
const LIMIT: u64 = 1 << 48;
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Side {
    Coordinator,
    Peer,
}
pub struct SecureLink {
    side: Side,
    session: u64,
    role: u8,
    key: [u8; 32],
    local: [u8; 16],
    remote: Option<[u8; 16]>,
    tx_key: Option<[u8; 32]>,
    rx_key: Option<[u8; 32]>,
    ready: bool,
    confirmed: bool,
    tx: u64,
    rx_high: u64,
    rx_seen: u64,
}
impl SecureLink {
    pub fn new(
        side: Side,
        session: u64,
        role: usize,
        key: [u8; 32],
        nonce: [u8; 16],
    ) -> Option<Self> {
        if session == 0 || role >= 4 || !varied_key(&key) || nonce == [0; 16] {
            return None;
        }
        Some(Self {
            side,
            session,
            role: role as u8,
            key,
            local: nonce,
            remote: None,
            tx_key: None,
            rx_key: None,
            ready: false,
            confirmed: false,
            tx: 0,
            rx_high: 0,
            rx_seen: 0,
        })
    }
    pub fn ready(&self) -> bool {
        self.ready
    }
    fn pair(&self) -> Option<([u8; 16], [u8; 16])> {
        let remote = self.remote?;
        Some(match self.side {
            Side::Peer => (self.local, remote),
            Side::Coordinator => (remote, self.local),
        })
    }
    fn derive(&mut self) -> Option<()> {
        let (client, server) = self.pair()?;
        if client == server {
            return None;
        }
        let key = |direction: &[u8]| {
            let mut mac = <Hmac<Sha256> as Mac>::new_from_slice(&self.key).expect("fixed key");
            mac.update(b"SummerLink SLP2 directional AES-256-GCM key v1");
            mac.update(&self.session.to_be_bytes());
            mac.update(&[self.role]);
            mac.update(&client);
            mac.update(&server);
            mac.update(direction);
            let out: [u8; 32] = mac.finalize().into_bytes().into();
            out
        };
        let c2h = key(b"C2H");
        let h2c = key(b"H2C");
        (self.tx_key, self.rx_key) = match self.side {
            Side::Peer => (Some(c2h), Some(h2c)),
            Side::Coordinator => (Some(h2c), Some(c2h)),
        };
        Some(())
    }
    /// Handshake retransmits immutable fresh transcript. No downgrade,
    /// mid-session reset or unauthenticated rekey.
    pub fn handshake(&self) -> Option<String> {
        if self.confirmed {
            return None;
        }
        let prefix = format!("SLP2 {} {:016x}", self.role, self.session);
        let body = match (self.side, self.pair(), self.ready) {
            (Side::Peer, None, _) => format!("{prefix} hello {}", hex(&self.local)),
            (Side::Peer, Some((c, s)), false) => format!("{prefix} proof {} {}", hex(&c), hex(&s)),
            (Side::Peer, Some(_), true) => return None,
            (Side::Coordinator, None, _) => return None,
            (Side::Coordinator, Some((c, s)), false) => {
                format!("{prefix} challenge {} {}", hex(&c), hex(&s))
            }
            (Side::Coordinator, Some((c, s)), true) => {
                format!("{prefix} ready {} {}", hex(&c), hex(&s))
            }
        };
        Some(sign(&body, &self.key))
    }
    pub fn receive_handshake(&mut self, packet: &[u8]) -> bool {
        if packet.len() > 256 {
            return false;
        }
        let Some(text) = std::str::from_utf8(packet).ok() else {
            return false;
        };
        let Some(body) = verify(text, &self.key) else {
            return false;
        };
        let f: Vec<_> = body.split(' ').collect();
        if f.len() < 5
            || f[0] != "SLP2"
            || f[1] != self.role.to_string()
            || f[2] != format!("{:016x}", self.session)
        {
            return false;
        }
        let Some(client) = unhex::<16>(f[4]) else {
            return false;
        };
        if client == [0; 16] {
            return false;
        }
        match (self.side, f[3], f.len()) {
            (Side::Coordinator, "hello", 5) => {
                if client == self.local || self.remote.is_some_and(|n| n != client) {
                    return false;
                }
                self.remote = Some(client);
                true
            }
            (Side::Peer, "challenge", 6) => {
                let Some(server) = unhex::<16>(f[5]) else {
                    return false;
                };
                if client != self.local
                    || server == [0; 16]
                    || server == client
                    || self.remote.is_some_and(|n| n != server)
                {
                    return false;
                }
                self.remote = Some(server);
                true
            }
            (Side::Coordinator, "proof", 6) => {
                let Some(server) = unhex::<16>(f[5]) else {
                    return false;
                };
                if self.pair() != Some((client, server)) {
                    return false;
                }
                if !self.ready {
                    if self.derive().is_none() {
                        return false;
                    }
                    self.ready = true;
                }
                true
            }
            (Side::Peer, "ready", 6) => {
                let Some(server) = unhex::<16>(f[5]) else {
                    return false;
                };
                if self.pair() != Some((client, server)) {
                    return false;
                }
                if !self.ready {
                    if self.derive().is_none() {
                        return false;
                    }
                    self.ready = true;
                }
                true
            }
            _ => false,
        }
    }
    fn nonce(seq: u64) -> [u8; 12] {
        let mut n = [0; 12];
        n[4..].copy_from_slice(&seq.to_be_bytes());
        n
    }
    fn tx_dir(&self) -> u8 {
        if self.side == Side::Peer {
            0
        } else {
            1
        }
    }
    pub fn seal(&mut self, plain: &[u8]) -> Option<Vec<u8>> {
        if !self.ready
            || plain.is_empty()
            || plain.len() > crate::party::MAX_WIRE
            || self.tx >= LIMIT - 1
        {
            return None;
        }
        let key = self.tx_key?;
        self.tx += 1;
        let mut header = [0; HEADER];
        header[..4].copy_from_slice(b"SLP2");
        header[4] = self.role;
        header[5] = self.tx_dir();
        header[8..16].copy_from_slice(&self.session.to_be_bytes());
        header[16..24].copy_from_slice(&self.tx.to_be_bytes());
        header[24..].copy_from_slice(&(plain.len() as u16).to_be_bytes());
        let cipher = Aes256Gcm::new_from_slice(&key).ok()?;
        let nonce = Self::nonce(self.tx);
        let encrypted = cipher
            .encrypt(
                Nonce::from_slice(&nonce),
                Payload {
                    msg: plain,
                    aad: &header,
                },
            )
            .ok()?;
        let mut out = Vec::with_capacity(HEADER + encrypted.len());
        out.extend(header);
        out.extend(encrypted);
        Some(out)
    }
    pub fn open(&mut self, packet: &[u8]) -> Option<Vec<u8>> {
        if !self.ready
            || packet.len() < HEADER + 17
            || packet.len() > MAX_SECURE_WIRE
            || &packet[..4] != b"SLP2"
            || packet[4] != self.role
            || packet[5] != (1 - self.tx_dir())
            || packet[6..8] != [0, 0]
            || packet[8..16] != self.session.to_be_bytes()
        {
            return None;
        }
        let seq = u64::from_be_bytes(packet[16..24].try_into().ok()?);
        let n = u16::from_be_bytes(packet[24..26].try_into().ok()?) as usize;
        if seq == 0
            || seq >= LIMIT
            || n == 0
            || n > crate::party::MAX_WIRE
            || packet.len() != HEADER + n + 16
        {
            return None;
        }
        if seq <= self.rx_high {
            let age = self.rx_high - seq;
            if age >= 64 || self.rx_seen & (1u64 << age) != 0 {
                return None;
            }
        }
        let key = self.rx_key?;
        let cipher = Aes256Gcm::new_from_slice(&key).ok()?;
        let nonce = Self::nonce(seq);
        let plain = cipher
            .decrypt(
                Nonce::from_slice(&nonce),
                Payload {
                    msg: &packet[HEADER..],
                    aad: &packet[..HEADER],
                },
            )
            .ok()?;
        // Only authenticated ciphertext may consume the replay window.
        if seq > self.rx_high {
            let distance = seq - self.rx_high;
            self.rx_seen = if distance >= 64 {
                1
            } else {
                (self.rx_seen << distance) | 1
            };
            self.rx_high = seq;
        } else {
            self.rx_seen |= 1u64 << (self.rx_high - seq);
        }
        self.confirmed = true;
        Some(plain)
    }
}
