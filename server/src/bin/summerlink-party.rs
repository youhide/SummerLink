#![forbid(unsafe_code)]
//! Separate SLP1 loopback fixture and SLP2 explicit encrypted private profile.
#[path = "../interface.rs"]
mod interface;
use sha2::{Digest, Sha256};
use std::{
    fs::{self, DirBuilder, File, OpenOptions},
    io::{self, Read, Write},
    net::{SocketAddr, UdpSocket},
    os::unix::fs::{DirBuilderExt, MetadataExt, OpenOptionsExt, PermissionsExt},
    path::Path,
    time::{Duration, Instant},
};
use summerlink_directory::{
    hex,
    party::{Coordinator, Member, Party, Peer, Phase},
    party_secure::{SecureLink, Side, MAX_SECURE_WIRE},
    private_lan::PrivateSubnet,
    unhex,
};

fn invalid() -> io::Error {
    io::Error::new(
        io::ErrorKind::InvalidInput,
        "invalid private party configuration",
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
fn nonce() -> io::Result<[u8; 16]> {
    let mut nonce = [0; 16];
    File::open("/dev/urandom")?.read_exact(&mut nonce)?;
    Ok(nonce)
}
fn new_link(side: Side, sid: u64, role: usize, key: [u8; 32]) -> io::Result<SecureLink> {
    SecureLink::new(side, sid, role, key, nonce()?).ok_or_else(invalid)
}
fn scoped(s: &str, scope: Option<PrivateSubnet>) -> io::Result<SocketAddr> {
    if let Some(net) = scope {
        let a = s.parse().map_err(|_| invalid())?;
        if !net.accepts(a) {
            return Err(invalid());
        }
        Ok(a)
    } else {
        local(s)
    }
}
fn valid(watch: &mut Option<interface::InterfaceWatch>) -> io::Result<()> {
    if watch.as_mut().is_some_and(|w| !w.valid()) {
        return Err(io::Error::other("private interface changed"));
    }
    Ok(())
}
fn host(
    bind: SocketAddr,
    conf: &str,
    encrypted: bool,
    mut watch: Option<interface::InterfaceWatch>,
) -> io::Result<()> {
    let scope = watch.as_ref().map(interface::InterfaceWatch::subnet);
    if scope.is_some() && !encrypted {
        return Err(invalid());
    }
    let profile = if encrypted { "SLP2" } else { "SLP1" };
    let mut lines = conf.lines();
    let first: Vec<_> = lines.next().ok_or_else(invalid)?.split(' ').collect();
    if first.len() != 3 || first[0] != profile {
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
                endpoint: scoped(f[0], scope)?,
                port: f[1].parse().map_err(|_| invalid())?,
                key: unhex(f[2]).ok_or_else(invalid)?,
            })
        })
        .collect::<io::Result<_>>()?;
    let sid = session(first[1])?;
    let party = if let Some(net) = scope {
        Party::private(sid, ticks, members, net)
    } else {
        Party::new(sid, ticks, members)
    }
    .ok_or_else(invalid)?;
    let mut secure: Vec<(SocketAddr, SecureLink)> = if encrypted {
        party
            .members()
            .iter()
            .enumerate()
            .map(|(role, m)| Ok((m.endpoint, new_link(Side::Coordinator, sid, role, m.key)?)))
            .collect::<io::Result<_>>()?
    } else {
        Vec::new()
    };
    if party.members().iter().any(|m| m.endpoint == bind) {
        return Err(invalid());
    }
    let s = socket(bind)?;
    let start = Instant::now();
    let mut state = if scope.is_some() {
        Coordinator::private_start(party, 0)
    } else {
        Coordinator::new(party, 0)
    };
    let mut buf = [0; MAX_SECURE_WIRE + 1];
    let mut last = 0;
    let mut completed = None;
    loop {
        valid(&mut watch)?;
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
                println!(
                    "{profile} coordinator: {ticks} complete ticks, all acknowledgements received"
                );
                return Ok(());
            }
        }
        if now >= last {
            for (addr, link) in &secure {
                if let Some(h) = link.handshake() {
                    s.send_to(h.as_bytes(), addr)?;
                }
            }
            for (addr, packet) in state.broadcast() {
                if encrypted {
                    if let Some((_, link)) = secure.iter_mut().find(|(a, _)| *a == addr) {
                        if link.ready() {
                            s.send_to(&link.seal(packet.as_bytes()).ok_or_else(invalid)?, addr)?;
                        }
                    }
                } else {
                    s.send_to(packet.as_bytes(), addr)?;
                }
            }
            last = now + 25;
        }
        match s.recv_from(&mut buf) {
            Ok((n, source)) => {
                if scope.is_some_and(|net| !net.accepts(source)) {
                    continue;
                }
                if encrypted {
                    if let Some((_, link)) = secure.iter_mut().find(|(a, _)| *a == source) {
                        let wire = &buf[..n];
                        if wire.starts_with(b"SLP2 ") {
                            link.receive_handshake(wire);
                        } else if let Some(plain) = link.open(wire) {
                            state.receive(ms(start), source, &plain);
                        }
                    }
                } else {
                    state.receive(ms(start), source, &buf[..n]);
                }
            }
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
fn peer(
    bind: SocketAddr,
    hub: SocketAddr,
    conf: &str,
    native: bool,
    encrypted: bool,
    mut watch: Option<interface::InterfaceWatch>,
) -> io::Result<()> {
    let profile = if encrypted { "SLP2" } else { "SLP1" };
    if bind == hub {
        return Err(invalid());
    }
    let fields: Vec<_> = conf.trim_end_matches('\n').split(' ').collect();
    if fields.len() != 7 || fields[0] != profile {
        return Err(invalid());
    }
    let ticks = fields[2].parse().map_err(|_| invalid())?;
    let role = fields[3].parse().map_err(|_| invalid())?;
    let port = fields[4].parse().map_err(|_| invalid())?;
    let mask = unhex::<1>(fields[5]).ok_or_else(invalid)?[0];
    let sid = session(fields[1])?;
    let key = unhex(fields[6]).ok_or_else(invalid)?;
    let mut secure = if encrypted {
        Some(new_link(Side::Peer, sid, role, key)?)
    } else {
        None
    };
    let mut state = Peer::new(sid, ticks, role, port, mask, key, 0).ok_or_else(invalid)?;
    let s = socket(bind)?;
    s.connect(hub)?;
    // Wait for the actual native ROM to boot before starting the local
    // session clock. Each subsequent tick is gated on an applied receipt.
    let mut next_offer = if native { Some(native_line()?) } else { None };
    let mut offered = 0;
    let start = Instant::now();
    let mut last = 0;
    let mut buf = [0; MAX_SECURE_WIRE + 1];
    let mut digest = Sha256::new();
    let mut demo = Demo::new(mask);
    loop {
        valid(&mut watch)?;
        let now = ms(start);
        state.expire(now);
        if state.failed() {
            return Err(io::Error::other(
                "SLP1 terminal failure: no confirmed input bundle",
            ));
        }
        if state.done() {
            let summary = format!(
                "{profile} role {role}: {ticks} ticks, digest {} state {}",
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
            if let Some(link) = secure.as_mut() {
                if let Some(h) = link.handshake() {
                    s.send(h.as_bytes())?;
                }
                if link.ready() {
                    for packet in state.outbound() {
                        s.send(&link.seal(packet.as_bytes()).ok_or_else(invalid)?)?;
                    }
                }
            } else {
                for packet in state.outbound() {
                    s.send(packet.as_bytes())?;
                }
            }
            last = now + 25;
        }
        match s.recv(&mut buf) {
            Ok(n) => {
                let opened;
                let wire = if let Some(link) = secure.as_mut() {
                    if buf[..n].starts_with(b"SLP2 ") {
                        link.receive_handshake(&buf[..n]);
                        continue;
                    }
                    let Some(plain) = link.open(&buf[..n]) else {
                        continue;
                    };
                    opened = plain;
                    &opened[..]
                } else {
                    &buf[..n]
                };
                if let Some(bundle) = state.receive(ms(start), wire) {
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
/// Owner-only provisioning for the distinct original PARTY profile.
fn prepare_room(host: SocketAddr, prefix: u8, metadata: &Path, output: &Path) -> io::Result<()> {
    let subnet = PrivateSubnet::new(host, prefix).ok_or_else(invalid)?;
    let owner_dir = metadata
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    let owner = fs::symlink_metadata(owner_dir)?;
    if !owner.is_dir() || owner.permissions().mode() & 0o077 != 0 {
        return Err(invalid());
    }
    if fs::symlink_metadata(metadata)?.uid() != owner.uid() {
        return Err(invalid());
    }
    let metadata_text = read_private(metadata.to_str().ok_or_else(invalid)?)?;
    let mut sid = [0; 8];
    File::open("/dev/urandom")?.read_exact(&mut sid)?;
    let sid = u64::from_be_bytes(sid);
    let mut members = Vec::new();
    let mut wifi = Vec::new();
    for line in metadata_text.lines() {
        let f: Vec<_> = line.split(' ').collect();
        if f.len() != 3 || !summerlink_directory::token(f[2], 32) {
            return Err(invalid());
        }
        let endpoint = f[0].parse().map_err(|_| invalid())?;
        let controller = f[1].parse().map_err(|_| invalid())?;
        let path = owner_dir.join(f[2]);
        if fs::symlink_metadata(&path)?.uid() != owner.uid() {
            return Err(invalid());
        }
        let text = read_private(path.to_str().ok_or_else(invalid)?)?;
        let mut fields = text.strip_suffix('\n').unwrap_or(&text).split('\n');
        let ssid = fields.next().ok_or_else(invalid)?;
        let pass = fields.next().ok_or_else(invalid)?;
        if fields.next().is_some()
            || ssid.is_empty()
            || ssid.len() > 32
            || !ssid.bytes().all(|b| b >= 32 && b != 127)
            || !(8..=63).contains(&pass.len())
            || !pass.bytes().all(|b| (32..=126).contains(&b))
        {
            return Err(invalid());
        }
        let mut key = [0; 32];
        File::open("/dev/urandom")?.read_exact(&mut key)?;
        members.push(Member {
            endpoint,
            port: controller,
            key,
        });
        wifi.push((ssid.to_owned(), pass.to_owned()));
    }
    let party = Party::private(sid, 32, members, subnet).ok_or_else(invalid)?;
    let parent = output
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    let parent_meta = fs::symlink_metadata(parent)?;
    if !parent_meta.is_dir()
        || parent_meta.uid() != owner.uid()
        || parent_meta.permissions().mode() & 0o077 != 0
    {
        return Err(invalid());
    }
    let mask = party.members().iter().fold(0u8, |m, v| m | (1 << v.port));
    let write = |path: &Path, data: &str| -> io::Result<()> {
        let mut f = OpenOptions::new()
            .create_new(true)
            .write(true)
            .mode(0o600)
            .open(path)?;
        f.write_all(data.as_bytes())?;
        f.sync_all()
    };
    let mkdir = |path: &Path| DirBuilder::new().mode(0o700).create(path);
    mkdir(output)?;
    let mut rows = format!("SLP2 {sid:016x} 32\n");
    let mut receipt=format!("SUMMERLINK-PARTY-ROOM-1\nendpoint {host}\nsession {sid:016x}\nmask {mask}\nlocal START required\n");
    for (role, member) in party.members().iter().enumerate() {
        let secret = hex(&member.key);
        rows += &format!("{} {} {secret}\n", member.endpoint, member.port);
        receipt += &format!(
            "role {role} port {} endpoint {}\n",
            member.port, member.endpoint
        );
        let dir = output.join(format!("player-{role}"));
        mkdir(&dir)?;
        write(
            &dir.join("peer.local"),
            &format!(
                "SLP2 {sid:016x} 32 {role} {} {mask:02x} {secret}\n",
                member.port
            ),
        )?;
        let (ssid, pass) = &wifi[role];
        write(
            &dir.join("uart.local"),
            &format!(
                "PARTY\n{ssid}\n{pass}\n{}\n{}\n{}\n{role}\n{}\n{mask}\n{sid:016x}\n{secret}\n",
                host.ip(),
                member.endpoint.port(),
                host.port(),
                member.port
            ),
        )?;
        File::open(&dir)?.sync_all()?;
    }
    let region = output.join("region");
    mkdir(&region)?;
    write(&region.join("host.local"), &rows)?;
    File::open(&region)?.sync_all()?;
    File::open(output)?.sync_all()?;
    let ready = output.join("READY");
    let publish = (|| -> io::Result<()> {
        write(&ready, &receipt)?;
        File::open(output)?.sync_all()?;
        File::open(parent)?.sync_all()
    })();
    if let Err(e) = publish {
        let _ = fs::remove_file(&ready);
        return Err(e);
    }
    println!("New private PARTY room prepared; no network, device, or START action performed.");
    Ok(())
}
fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args().collect();
    match args.get(1).map(String::as_str) {
        Some("host" | "host-encrypted") if args.len() == 4 => host(
            local(&args[2])?,
            &read_private(&args[3])?,
            args[1] == "host-encrypted",
            None,
        ),
        Some("peer" | "native-peer" | "peer-encrypted" | "native-peer-encrypted")
            if args.len() == 5 =>
        {
            peer(
                local(&args[2])?,
                local(&args[3])?,
                &read_private(&args[4])?,
                args[1].starts_with("native-"),
                args[1].ends_with("-encrypted"),
                None,
            )
        }
        Some("host-encrypted-lan") if args.len() == 5 => {
            let bind = args[2].parse().map_err(|_| invalid())?;
            let watch = interface::InterfaceWatch::start(bind, &args[3])?;
            host(bind, &read_private(&args[4])?, true, Some(watch))
        }
        Some("peer-encrypted-lan") if args.len() == 6 => {
            let bind = args[2].parse().map_err(|_| invalid())?;
            let watch = interface::InterfaceWatch::start(bind, &args[3])?;
            let hub = scoped(&args[4], Some(watch.subnet()))?;
            peer(
                bind,
                hub,
                &read_private(&args[5])?,
                false,
                true,
                Some(watch),
            )
        }
        Some("prepare-encrypted-room") if args.len() == 6 => prepare_room(
            args[2].parse().map_err(|_| invalid())?,
            args[3].parse().map_err(|_| invalid())?,
            Path::new(&args[4]),
            Path::new(&args[5]),
        ),
        _ => Err(invalid()),
    }
}
