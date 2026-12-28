#![forbid(unsafe_code)]
//! Loopback-only engineering fixture for the separate SLP1 profile.
use sha2::{Digest, Sha256};
use std::{
    fs::File,
    io::{self, Read, Write},
    net::{SocketAddr, UdpSocket},
    os::unix::fs::{MetadataExt, PermissionsExt},
    time::{Duration, Instant},
};
use summerlink_directory::{
    hex,
    party::{Coordinator, Member, Party, Peer, Phase, MAX_WIRE},
    unhex,
};

fn invalid() -> io::Error {
    io::Error::new(
        io::ErrorKind::InvalidInput,
        "invalid private SLP1 fixture configuration",
    )
}
fn local(s: &str) -> io::Result<SocketAddr> {
    let a: SocketAddr = s.parse().map_err(|_| invalid())?;
    if !a.is_ipv4() || !a.ip().is_loopback() || a.port() < 1024 {
        return Err(invalid());
    }
    Ok(a)
}
fn read_private(path: &str) -> io::Result<String> {
    let before = std::fs::symlink_metadata(path)?;
    if !before.is_file() || before.permissions().mode() & 0o077 != 0 {
        return Err(invalid());
    }
    let f = File::open(path)?;
    let opened = f.metadata()?;
    if !opened.is_file()
        || opened.permissions().mode() & 0o077 != 0
        || before.ino() != opened.ino()
        || before.dev() != opened.dev()
    {
        return Err(invalid());
    }
    let mut out = String::new();
    f.take(1025).read_to_string(&mut out)?;
    if out.len() > 1024 {
        return Err(invalid());
    }
    Ok(out)
}
fn ms(start: Instant) -> u64 {
    start.elapsed().as_millis() as u64
}
fn socket(a: SocketAddr) -> io::Result<UdpSocket> {
    let s = UdpSocket::bind(a)?;
    s.set_read_timeout(Some(Duration::from_millis(4)))?;
    Ok(s)
}
fn wait(e: &io::Error) -> bool {
    matches!(
        e.kind(),
        io::ErrorKind::WouldBlock | io::ErrorKind::TimedOut | io::ErrorKind::Interrupted
    )
}
fn session(s: &str) -> io::Result<u64> {
    Ok(u64::from_be_bytes(unhex(s).ok_or_else(invalid)?))
}
fn host(bind: SocketAddr, conf: &str) -> io::Result<()> {
    let mut lines = conf.lines();
    let first: Vec<_> = lines.next().ok_or_else(invalid)?.split(' ').collect();
    if first.len() != 3 || first[0] != "SLP1" {
        return Err(invalid());
    }
    let ticks = first[2].parse().map_err(|_| invalid())?;
    let members: Vec<Member> = lines
        .map(|l| {
            let f: Vec<_> = l.split(' ').collect();
            if f.len() != 3 {
                return Err(invalid());
            }
            Ok(Member {
                endpoint: local(f[0])?,
                port: f[1].parse().map_err(|_| invalid())?,
                key: unhex(f[2]).ok_or_else(invalid)?,
            })
        })
        .collect::<io::Result<_>>()?;
    let party = Party::new(session(first[1])?, ticks, members).ok_or_else(invalid)?;
    if party.members().iter().any(|m| m.endpoint == bind) {
        return Err(invalid());
    }
    let s = socket(bind)?;
    let start = Instant::now();
    let mut state = Coordinator::new(party, 0);
    let mut buf = [0; MAX_WIRE + 1];
    let mut last = 0;
    let mut completed = None;
    loop {
        let now = ms(start);
        state.expire(now);
        if state.phase() == Phase::Failed {
            return Err(io::Error::other(
                "SLP1 terminal failure: conflict or missing role",
            ));
        }
        if state.phase() == Phase::Done {
            let stop = *completed.get_or_insert(now + 500);
            if now >= stop {
                println!("SLP1 coordinator: {ticks} complete ticks, all acknowledgements received");
                return Ok(());
            }
        }
        if now >= last {
            for (addr, packet) in state.broadcast() {
                s.send_to(packet.as_bytes(), addr)?;
            }
            last = now + 25;
        }
        match s.recv_from(&mut buf) {
            Ok((n, source)) => state.receive(ms(start), source, &buf[..n]),
            Err(e) if wait(&e) => {}
            Err(e) => return Err(e),
        }
    }
}
fn fixture_input(tick: u32, port: usize) -> [u8; 4] {
    let p = port as u32;
    [
        if (tick + p) % 3 == 0 { 0x80 } else { 0 },
        0,
        (((tick * 7 + p * 13) % 161) as i16 - 80) as i8 as u8,
        (((tick * 11 + p * 17) % 161) as i16 - 80) as i8 as u8,
    ]
}
struct Demo {
    tick: u32,
    mask: u8,
    x: [u16; 4],
    y: [u16; 4],
    points: [u16; 4],
}
impl Demo {
    fn new(mask: u8) -> Self {
        Self {
            tick: 0,
            mask,
            x: std::array::from_fn(|p| {
                if mask & (1 << p) != 0 {
                    128 * p as u16 + 64
                } else {
                    0
                }
            }),
            y: std::array::from_fn(|p| {
                if mask & (1 << p) != 0 {
                    64 * p as u16 + 128
                } else {
                    0
                }
            }),
            points: [0; 4],
        }
    }
    fn step(&mut self, tick: u32, ports: &[[u8; 4]; 4]) {
        assert_eq!(self.tick + 1, tick);
        for (p, input) in ports.iter().enumerate() {
            if self.mask & (1 << p) == 0 {
                assert_eq!(*input, [0; 4]);
                continue;
            }
            self.x[p] = (i32::from(self.x[p]) + i32::from(input[2] as i8)).rem_euclid(1024) as u16;
            self.y[p] = (i32::from(self.y[p]) + i32::from(input[3] as i8)).rem_euclid(1024) as u16;
            if input[0] & 0x80 != 0 {
                self.points[p] = self.points[p].saturating_add(1);
            }
        }
        self.tick = tick;
    }
    fn snapshot(&self) -> [u8; 28] {
        let mut out = [0; 28];
        out[..4].copy_from_slice(&self.tick.to_be_bytes());
        for p in 0..4 {
            out[4 + 6 * p..6 + 6 * p].copy_from_slice(&self.x[p].to_be_bytes());
            out[6 + 6 * p..8 + 6 * p].copy_from_slice(&self.y[p].to_be_bytes());
            out[8 + 6 * p..10 + 6 * p].copy_from_slice(&self.points[p].to_be_bytes());
        }
        out
    }
}
// Virtual emulator harness stdio, explicitly not a cartridge or firmware
// credential channel. Each bounded line carries only synthetic game data.
fn native_line() -> io::Result<String> {
    let mut line = Vec::new();
    let mut input = io::stdin().lock();
    for _ in 0..128 {
        let mut byte = [0];
        input.read_exact(&mut byte)?;
        if byte[0] == b'\n' {
            return String::from_utf8(line).map_err(|_| invalid());
        }
        line.push(byte[0]);
    }
    Err(invalid())
}
fn native_send(line: &str) -> io::Result<()> {
    let mut out = io::stdout().lock();
    writeln!(out, "{line}")?;
    out.flush()
}
fn peer(bind: SocketAddr, hub: SocketAddr, conf: &str, native: bool) -> io::Result<()> {
    if bind == hub {
        return Err(invalid());
    }
    let fields: Vec<_> = conf.trim_end_matches('\n').split(' ').collect();
    if fields.len() != 7 || fields[0] != "SLP1" {
        return Err(invalid());
    }
    let ticks = fields[2].parse().map_err(|_| invalid())?;
    let role = fields[3].parse().map_err(|_| invalid())?;
    let port = fields[4].parse().map_err(|_| invalid())?;
    let mask = unhex::<1>(fields[5]).ok_or_else(invalid)?[0];
    let mut state = Peer::new(
        session(fields[1])?,
        ticks,
        role,
        port,
        mask,
        unhex(fields[6]).ok_or_else(invalid)?,
        0,
    )
    .ok_or_else(invalid)?;
    let s = socket(bind)?;
    s.connect(hub)?;
    // Wait for the actual native ROM to boot before starting the local
    // session clock. Each subsequent tick is gated on an applied receipt.
    let mut next_offer = if native { Some(native_line()?) } else { None };
    let mut offered = 0;
    let start = Instant::now();
    let mut last = 0;
    let mut buf = [0; MAX_WIRE + 1];
    let mut digest = Sha256::new();
    let mut demo = Demo::new(mask);
    loop {
        let now = ms(start);
        state.expire(now);
        if state.failed() {
            return Err(io::Error::other(
                "SLP1 terminal failure: no confirmed input bundle",
            ));
        }
        if state.done() {
            let summary = format!(
                "SLP1 role {role}: {ticks} ticks, digest {} state {}",
                hex(&digest.finalize()),
                hex(&demo.snapshot())
            );
            if native {
                native_send("done")?;
                eprintln!("{summary}");
            } else {
                println!("{summary}");
            }
            return Ok(());
        }
        if state.next() <= ticks && offered != state.next() {
            let sample = fixture_input(state.next(), port);
            if native {
                let line = if let Some(line) = next_offer.take() {
                    line
                } else {
                    native_line()?
                };
                if line != format!("offer {} {}", state.next(), hex(&sample)) {
                    return Err(invalid());
                }
            }
            if !state.offer(sample) {
                return Err(invalid());
            }
            offered = state.next();
        }
        if now >= last {
            for packet in state.outbound() {
                s.send(packet.as_bytes())?;
            }
            last = now + 25;
        }
        match s.recv(&mut buf) {
            Ok(n) => {
                if let Some(bundle) = state.receive(ms(start), &buf[..n]) {
                    // Independent deterministic four-port state, not an N64 ROM:
                    // each simulated tick consumes exactly all four inputs once.
                    digest.update((state.next() - 1).to_be_bytes());
                    for (p, v) in bundle.iter().enumerate() {
                        let expect = if mask & (1 << p) != 0 {
                            fixture_input(state.next() - 1, p)
                        } else {
                            [0; 4]
                        };
                        if *v != expect {
                            return Err(io::Error::other("SLP1 fixture input mismatch"));
                        }
                        digest.update(v);
                    }
                    demo.step(state.next() - 1, &bundle);
                    if native {
                        native_send(&format!(
                            "bundle {} {}",
                            state.next() - 1,
                            hex(&bundle.concat())
                        ))?;
                        let applied = native_line()?;
                        if applied
                            != format!("applied {} {}", state.next() - 1, hex(&demo.snapshot()))
                        {
                            return Err(io::Error::other("SLP1 native game state mismatch"));
                        }
                        // No network ACK is emitted until the native CPU has
                        // actually consumed the complete vector and its state agrees.
                    }
                    digest.update(demo.snapshot());
                }
            }
            Err(e) if wait(&e) => {}
            Err(e) => return Err(e),
        }
    }
}
fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args().collect();
    match args.get(1).map(String::as_str) {
        Some("host") if args.len() == 4 => host(local(&args[2])?, &read_private(&args[3])?),
        Some("peer" | "native-peer") if args.len() == 5 => peer(
            local(&args[2])?,
            local(&args[3])?,
            &read_private(&args[4])?,
            args[1] == "native-peer",
        ),
        _ => Err(invalid()),
    }
}
