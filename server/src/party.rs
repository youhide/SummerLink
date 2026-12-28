//! Separate four-port lockstep profile. A trusted owner-local coordinator
//! authenticates each role independently; no retail or firmware activation.
use crate::{hex, sign, unhex, varied_key, verify};
use std::net::SocketAddr;

pub const MAX_WIRE: usize = 256;
pub const MAX_TICKS: u32 = 3600;
pub const TICK_TIMEOUT_MS: u64 = 5000;
pub type Input = [u8; 4];
pub type Bundle = [Input; 4];

#[derive(Clone, Copy)]
pub struct Member {
    pub endpoint: SocketAddr,
    pub port: usize,
    pub key: [u8; 32],
}
pub struct Party {
    session: u64,
    ticks: u32,
    members: Vec<Member>,
    mask: u8,
}
fn local(addr: SocketAddr) -> bool {
    addr.is_ipv4() && addr.ip().is_loopback() && addr.port() >= 1024
}
impl Party {
    pub fn members(&self) -> &[Member] {
        &self.members
    }
    pub fn new(session: u64, ticks: u32, members: Vec<Member>) -> Option<Self> {
        Self::with_policy(session, ticks, members, local)
    }
    pub fn private(
        session: u64,
        ticks: u32,
        members: Vec<Member>,
        subnet: crate::private_lan::PrivateSubnet,
    ) -> Option<Self> {
        Self::with_policy(session, ticks, members, |a| subnet.accepts(a))
    }
    fn with_policy(
        session: u64,
        ticks: u32,
        members: Vec<Member>,
        accept: impl Fn(SocketAddr) -> bool,
    ) -> Option<Self> {
        if session == 0 || !(1..=MAX_TICKS).contains(&ticks) || !(2..=4).contains(&members.len()) {
            return None;
        }
        let mut mask = 0u8;
        for (i, m) in members.iter().enumerate() {
            if !accept(m.endpoint)
                || m.port >= 4
                || !varied_key(&m.key)
                || members[..i].iter().any(|other| {
                    other.endpoint == m.endpoint || other.port == m.port || other.key == m.key
                })
            {
                return None;
            }
            mask |= 1 << m.port;
        }
        Some(Self {
            session,
            ticks,
            members,
            mask,
        })
    }
}
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Phase {
    Inputs,
    Acks,
    Done,
    Failed,
}
pub struct Coordinator {
    party: Party,
    tick: u32,
    phase: Phase,
    deadline: u64,
    inputs: [Option<Input>; 4],
    acks: u8,
}
fn decode<'a>(packet: &'a [u8], key: &[u8; 32]) -> Option<Vec<&'a str>> {
    if packet.len() > MAX_WIRE {
        return None;
    }
    let text = std::str::from_utf8(packet).ok()?;
    Some(verify(text, key)?.split(' ').collect())
}
fn header(session: u64, kind: &str, role: usize, tick: u32, mask: u8) -> String {
    format!("SLP1 {kind} {session:016x} {role} {tick:08x} {mask:02x}")
}
impl Coordinator {
    pub fn new(party: Party, now: u64) -> Self {
        Self::with_startup(party, now, TICK_TIMEOUT_MS)
    }
    /// Reviewed private-LAN clients need finite time to join Wi-Fi and authenticate.
    pub fn private_start(party: Party, now: u64) -> Self {
        Self::with_startup(party, now, 60_000)
    }
    fn with_startup(party: Party, now: u64, startup: u64) -> Self {
        Self {
            party,
            tick: 1,
            phase: Phase::Inputs,
            deadline: now.saturating_add(startup),
            inputs: [None; 4],
            acks: 0,
        }
    }
    pub fn phase(&self) -> Phase {
        self.phase
    }
    pub fn expire(&mut self, now: u64) {
        if matches!(self.phase, Phase::Inputs | Phase::Acks) && now >= self.deadline {
            self.phase = Phase::Failed;
        }
    }
    pub fn receive(&mut self, now: u64, source: SocketAddr, packet: &[u8]) {
        self.expire(now);
        if matches!(self.phase, Phase::Done | Phase::Failed) {
            return;
        }
        let Some(role) = self.party.members.iter().position(|m| m.endpoint == source) else {
            return;
        };
        let member = self.party.members[role];
        let Some(f) = decode(packet, &member.key) else {
            return;
        };
        if f.len() < 6
            || f[0] != "SLP1"
            || f[2] != format!("{:016x}", self.party.session)
            || f[3] != role.to_string()
            || f[4] != format!("{:08x}", self.tick)
            || f[5] != format!("{:02x}", self.party.mask)
        {
            return;
        }
        match f[1] {
            "input" if f.len() == 7 => {
                let Some(input) = unhex(f[6]) else {
                    return;
                };
                if let Some(old) = self.inputs[member.port] {
                    if old != input {
                        self.phase = Phase::Failed;
                    }
                    return;
                }
                if self.phase != Phase::Inputs {
                    return;
                }
                self.inputs[member.port] = Some(input);
                if self
                    .party
                    .members
                    .iter()
                    .all(|m| self.inputs[m.port].is_some())
                {
                    self.phase = Phase::Acks;
                    self.deadline = now.saturating_add(TICK_TIMEOUT_MS);
                }
            }
            "ack" if f.len() == 7 && self.phase == Phase::Acks => {
                let bundle = self.bundle();
                if f[6] != hex(&bundle.concat()) {
                    return;
                }
                self.acks |= 1 << role;
                if self.acks == (1u8 << self.party.members.len()) - 1 {
                    if self.tick == self.party.ticks {
                        self.phase = Phase::Done;
                    } else {
                        self.tick += 1;
                        self.phase = Phase::Inputs;
                        self.inputs = [None; 4];
                        self.acks = 0;
                        self.deadline = now.saturating_add(TICK_TIMEOUT_MS);
                    }
                }
            }
            _ => {}
        }
    }
    fn bundle(&self) -> Bundle {
        std::array::from_fn(|i| self.inputs[i].unwrap_or([0; 4]))
    }
    /// Only a complete immutable four-controller-port vector is published;
    /// absent ports are neutral. Separate per-role authenticators prevent one
    /// receiver from impersonating the coordinator to another.
    pub fn broadcast(&self) -> Vec<(SocketAddr, String)> {
        if !matches!(self.phase, Phase::Acks | Phase::Done) {
            return Vec::new();
        }
        let kind = if self.phase == Phase::Done {
            "done"
        } else {
            "bundle"
        };
        let encoded = hex(&self.bundle().concat());
        self.party
            .members
            .iter()
            .enumerate()
            .map(|(r, m)| {
                (
                    m.endpoint,
                    sign(
                        &format!(
                            "{} {encoded}",
                            header(self.party.session, kind, r, self.tick, self.party.mask)
                        ),
                        &m.key,
                    ),
                )
            })
            .collect()
    }
}
pub struct Peer {
    session: u64,
    ticks: u32,
    role: usize,
    port: usize,
    mask: u8,
    key: [u8; 32],
    next: u32,
    pending: Option<Input>,
    last: Option<(u32, Bundle)>,
    done: bool,
    failed: bool,
    deadline: u64,
}
impl Peer {
    pub fn new(
        session: u64,
        ticks: u32,
        role: usize,
        port: usize,
        mask: u8,
        key: [u8; 32],
        now: u64,
    ) -> Option<Self> {
        if session == 0
            || !(1..=MAX_TICKS).contains(&ticks)
            || mask & !15 != 0
            || !(2..=4).contains(&mask.count_ones())
            || role >= mask.count_ones() as usize
            || port >= 4
            || mask & (1 << port) == 0
            || !varied_key(&key)
        {
            return None;
        }
        Some(Self {
            session,
            ticks,
            role,
            port,
            mask,
            key,
            next: 1,
            pending: None,
            last: None,
            done: false,
            failed: false,
            deadline: now.saturating_add(TICK_TIMEOUT_MS),
        })
    }
    pub fn next(&self) -> u32 {
        self.next
    }
    pub fn done(&self) -> bool {
        self.done
    }
    pub fn failed(&self) -> bool {
        self.failed
    }
    pub fn expire(&mut self, now: u64) {
        if !self.done && now >= self.deadline {
            self.failed = true;
        }
    }
    pub fn offer(&mut self, input: Input) -> bool {
        if self.failed || self.done || self.next > self.ticks {
            return false;
        }
        if self.pending.is_some_and(|old| old != input) {
            self.failed = true;
            return false;
        }
        self.pending = Some(input);
        true
    }
    pub fn outbound(&self) -> Vec<String> {
        if self.failed || self.done {
            return Vec::new();
        }
        let mut packets = Vec::new();
        if let Some((tick, bundle)) = self.last {
            packets.push(sign(
                &format!(
                    "{} {}",
                    header(self.session, "ack", self.role, tick, self.mask),
                    hex(&bundle.concat())
                ),
                &self.key,
            ));
        }
        if let Some(input) = self.pending {
            packets.push(sign(
                &format!(
                    "{} {}",
                    header(self.session, "input", self.role, self.next, self.mask),
                    hex(&input)
                ),
                &self.key,
            ));
        }
        packets
    }
    pub fn receive(&mut self, now: u64, packet: &[u8]) -> Option<Bundle> {
        self.expire(now);
        if self.failed || self.done {
            return None;
        }
        let f = decode(packet, &self.key)?;
        if f.len() != 7
            || f[0] != "SLP1"
            || f[2] != format!("{:016x}", self.session)
            || f[3] != self.role.to_string()
            || f[5] != format!("{:02x}", self.mask)
        {
            return None;
        }
        let raw = unhex::<16>(f[6])?;
        let bundle: Bundle =
            std::array::from_fn(|i| raw[4 * i..4 * i + 4].try_into().expect("fixed slice"));
        if bundle
            .iter()
            .enumerate()
            .any(|(i, v)| self.mask & (1 << i) == 0 && *v != [0; 4])
        {
            return None;
        }
        if f[1] == "done"
            && self.next == self.ticks + 1
            && f[4] == format!("{:08x}", self.ticks)
            && self.last == Some((self.ticks, bundle))
        {
            self.done = true;
            return None;
        }
        if f[1] != "bundle" || f[4] != format!("{:08x}", self.next) || self.next > self.ticks {
            return None;
        }
        if self.pending != Some(bundle[self.port]) {
            self.failed = true;
            return None;
        }
        self.last = Some((self.next, bundle));
        self.next += 1;
        self.pending = None;
        self.deadline = now.saturating_add(TICK_TIMEOUT_MS);
        Some(bundle)
    }
}
