#![forbid(unsafe_code)]
use std::fs::File;
use std::path::Path;
mod interface;
mod local_ipc;
use std::io::{self, Read};
use std::net::{SocketAddr, UdpSocket};
use std::os::unix::fs::{MetadataExt, PermissionsExt};
use std::time::{Duration, Instant};
use summerlink_directory::discovery::{self, Registration};
use summerlink_directory::{unhex, Directory, MAX_PACKET};

fn random() -> io::Result<[u8; 16]> {
    let mut r = [0; 16];
    File::open("/dev/urandom")?.read_exact(&mut r)?;
    Ok(r)
}
fn invalid() -> io::Error {
    io::Error::new(
        io::ErrorKind::InvalidInput,
        "invalid configuration or arguments",
    )
}
fn addr(s: &str) -> io::Result<SocketAddr> {
    let a: SocketAddr = s.parse().map_err(|_| invalid())?;
    if !a.is_ipv4() || !a.ip().is_loopback() || a.port() == 0 {
        return Err(invalid());
    }
    Ok(a)
}
fn private_file(path: &str) -> io::Result<String> {
    // Require the named regular private file rather than following a symlink
    // to a credential source. Compare the opened inode before reading.
    let before = std::fs::symlink_metadata(path)?;
    if !before.is_file() || before.permissions().mode() & 0o077 != 0 {
        return Err(invalid());
    }
    let f = File::open(path)?;
    let meta = f.metadata()?;
    if !meta.is_file()
        || meta.permissions().mode() & 0o077 != 0
        || meta.dev() != before.dev()
        || meta.ino() != before.ino()
        || meta.uid() != before.uid()
    {
        return Err(invalid());
    }
    let mut s = String::new();
    f.take(4097).read_to_string(&mut s)?;
    if s.len() > 4096 {
        return Err(invalid());
    }
    Ok(s)
}
fn catalog(bind: SocketAddr, path: &str) -> io::Result<()> {
    let mut d = Directory::default();
    let contents = private_file(path)?;
    for line in contents.lines() {
        let f: Vec<_> = line.split(' ').collect();
        if f.len() != 3 || !d.provision(f[0], f[1], unhex(f[2]).ok_or_else(invalid)?) {
            return Err(invalid());
        }
    }
    if contents.is_empty() {
        return Err(invalid());
    }
    serve_catalog(bind, d, None)
}
fn catalog_owner(
    bind: SocketAddr,
    path: &str,
    watch: Option<interface::InterfaceWatch>,
) -> io::Result<()> {
    let scope = watch.as_ref().map_or(discovery::Scope::Loopback, |w| {
        discovery::Scope::Private(w.subnet())
    });
    let contents = private_file(path)?;
    let mut lines = contents.lines();
    let header: Vec<_> = lines.next().ok_or_else(invalid)?.split(' ').collect();
    if header.len() != 2 || header[0] != "reader" {
        return Err(invalid());
    }
    let mut d =
        Directory::owner(scope, unhex(header[1]).ok_or_else(invalid)?).ok_or_else(invalid)?;
    let mut count = 0;
    for line in lines {
        let f: Vec<_> = line.split(' ').collect();
        if f.len() != 5
            || f[0] != "node"
            || !d.provision_owner(f[1], f[2], f[3], unhex(f[4]).ok_or_else(invalid)?)
        {
            return Err(invalid());
        }
        count += 1;
    }
    if count == 0 {
        return Err(invalid());
    }
    serve_catalog(bind, d, watch)
}
fn serve_catalog(
    bind: SocketAddr,
    mut d: Directory,
    mut watch: Option<interface::InterfaceWatch>,
) -> io::Result<()> {
    let socket = UdpSocket::bind(bind)?;
    socket.set_read_timeout(Some(Duration::from_millis(25)))?;
    let start = Instant::now();
    let mut buf = [0; MAX_PACKET + 1];
    loop {
        if watch.as_mut().is_some_and(|w| !w.valid()) {
            return Err(io::Error::new(
                io::ErrorKind::AddrNotAvailable,
                "private catalog interface changed or cannot be verified",
            ));
        }
        let (n, src) = match socket.recv_from(&mut buf) {
            Ok(v) => v,
            Err(e)
                if matches!(
                    e.kind(),
                    io::ErrorKind::WouldBlock
                        | io::ErrorKind::TimedOut
                        | io::ErrorKind::Interrupted
                ) =>
            {
                continue
            }
            Err(e) => return Err(e),
        };
        if watch.as_mut().is_some_and(|w| !w.valid()) {
            return Err(invalid());
        }
        if let Some(response) = d.handle(start.elapsed().as_millis() as u64, src, &buf[..n], || {
            random().ok()
        }) {
            let _ = socket.send_to(response.as_bytes(), src);
        }
    }
}

fn region(
    bind: SocketAddr,
    path: &str,
    mut registration: Option<Registration>,
    broker_path: Option<&Path>,
    mut private_watch: Option<interface::InterfaceWatch>,
    encrypted_only: bool,
) -> io::Result<()> {
    use summerlink_directory::region::{Region, MAX_PACKET};
    let owner_registration = registration.as_ref().is_some_and(Registration::owner);
    if (private_watch.is_some() && registration.is_some() && !owner_registration)
        || (encrypted_only
            && (registration.is_some() && !owner_registration || broker_path.is_some()))
        || (owner_registration && (!encrypted_only || broker_path.is_some()))
    {
        return Err(invalid());
    }
    let mut region = match private_watch.as_ref() {
        Some(w) if encrypted_only => Region::private_encrypted(w.subnet()),
        Some(w) => Region::private_lan(w.subnet()),
        None => Region::default(),
    };
    let contents = private_file(path)?;
    for line in contents.lines() {
        if owner_registration {
            let f: Vec<_> = line.split(' ').collect();
            if f.len() != 5
                || [f[3], f[4]].iter().any(|x| {
                    unhex::<32>(x)
                        .is_none_or(|k| registration.as_ref().is_some_and(|r| r.matches_key(&k)))
                })
            {
                return Err(invalid());
            }
        }
        if (owner_registration && !line.starts_with("stadium "))
            || !region.provision_static_line(0, line, encrypted_only)
        {
            return Err(invalid());
        }
    }
    if contents.is_empty() && broker_path.is_none() && !owner_registration {
        return Err(invalid());
    }
    let socket = UdpSocket::bind(bind)?;
    let mut broker = broker_path.map(local_ipc::LocalBroker::bind).transpose()?;
    socket.set_read_timeout(Some(Duration::from_millis(25)))?;
    let start = Instant::now();
    let mut buf = [0; MAX_PACKET + 1];
    loop {
        let now = start.elapsed().as_millis() as u64;
        if private_watch.as_mut().is_some_and(|watch| !watch.valid()) {
            return Err(io::Error::new(
                io::ErrorKind::AddrNotAvailable,
                "private interface changed or cannot be verified",
            ));
        }
        if let Some(broker) = broker.as_mut() {
            broker.poll(now, &mut region, bind);
        }
        if let Some(reg) = registration.as_mut() {
            if let Some(packet) = reg.tick(now, || random().ok()) {
                let _ = socket.send_to(packet.as_bytes(), reg.endpoint());
            }
        }
        let (n, src) = match socket.recv_from(&mut buf) {
            Ok(value) => value,
            Err(e)
                if matches!(
                    e.kind(),
                    io::ErrorKind::WouldBlock
                        | io::ErrorKind::TimedOut
                        | io::ErrorKind::Interrupted
                ) =>
            {
                continue
            }
            Err(e) => return Err(e),
        };
        let now = start.elapsed().as_millis() as u64;
        if private_watch.as_mut().is_some_and(|watch| !watch.valid()) {
            return Err(invalid());
        }
        if buf[..n].starts_with(b"SLD1 ") || buf[..n].starts_with(b"SLD2 ") {
            if let Some(reg) = registration.as_mut() {
                reg.receive(now, src, &buf[..n]);
            }
            continue;
        }
        if owner_registration || private_watch.is_none() && !encrypted_only {
            let scope = private_watch
                .as_ref()
                .map_or(discovery::Scope::Loopback, |w| {
                    discovery::Scope::Private(w.subnet())
                });
            if let Some(reply) = discovery::pong_scoped(scope, src, &buf[..n]) {
                let _ = socket.send_to(&reply, src);
                continue;
            }
        }
        if let Some(reply) = region.handle(now, src, &buf[..n], || random().ok()) {
            let _ = socket.send_to(reply.packet.as_bytes(), reply.destination);
        }
    }
}
fn relay_peer(path: &str, local: SocketAddr, game: SocketAddr, encrypted: bool) -> io::Result<()> {
    use summerlink_directory::client::{Credential, RelayClient, MAX_INNER};
    use summerlink_directory::region::MAX_PACKET;
    let credential = Credential::parse(&private_file(path)?).ok_or_else(invalid)?;
    if credential.encrypted() != encrypted
        || local == game
        || local == credential.endpoint()
        || game == credential.endpoint()
    {
        return Err(invalid());
    }
    let regional = UdpSocket::bind("127.0.0.1:0")?;
    regional.connect(credential.endpoint())?;
    regional.set_nonblocking(true)?;
    let host = UdpSocket::bind(local)?;
    host.connect(game)?;
    host.set_nonblocking(true)?;
    let start = Instant::now();
    let mut client = RelayClient::new(credential, random()?, 0).ok_or_else(invalid)?;
    let mut wire = [0; MAX_PACKET + 1];
    let mut inner = [0; MAX_INNER + 1];
    while start.elapsed() < Duration::from_secs(120) {
        let now = start.elapsed().as_millis() as u64;
        if let Some(packet) = client.tick(now) {
            let _ = regional.send(packet.as_bytes());
        }
        if client.failed() {
            return Err(io::Error::new(
                io::ErrorKind::TimedOut,
                "regional admission failed",
            ));
        }
        // Bounded work per iteration; no buffering of game packets.
        for _ in 0..8 {
            match regional.recv(&mut wire) {
                Ok(n) => {
                    if let Some(bytes) = client.receive(now, client.endpoint(), &wire[..n]) {
                        let _ = host.send(&bytes);
                    }
                }
                Err(e)
                    if matches!(
                        e.kind(),
                        io::ErrorKind::WouldBlock
                            | io::ErrorKind::Interrupted
                            | io::ErrorKind::ConnectionRefused
                    ) =>
                {
                    break
                }
                Err(e) => return Err(e),
            }
        }
        for _ in 0..8 {
            match host.recv(&mut inner) {
                Ok(n) => {
                    if let Some(packet) = client.transmit(now, &inner[..n]) {
                        let _ = regional.send(packet.as_bytes());
                    }
                }
                Err(e)
                    if matches!(
                        e.kind(),
                        io::ErrorKind::WouldBlock
                            | io::ErrorKind::Interrupted
                            | io::ErrorKind::ConnectionRefused
                    ) =>
                {
                    break
                }
                Err(e) => return Err(e),
            }
        }
        std::thread::sleep(Duration::from_millis(1));
    }
    Ok(())
}
fn configured_registration(remote: SocketAddr, id: &str, path: &str) -> io::Result<Registration> {
    Registration::new(
        id,
        unhex::<32>(private_file(path)?.trim_end()).ok_or_else(invalid)?,
        remote,
    )
    .ok_or_else(invalid)
}
fn key_file(path: &str) -> io::Result<[u8; 32]> {
    let s = private_file(path)?;
    unhex(s.strip_suffix('\n').unwrap_or(&s)).ok_or_else(invalid)
}
fn configured_owner_registration(
    remote: SocketAddr,
    id: &str,
    path: &str,
    scope: discovery::Scope,
) -> io::Result<Registration> {
    Registration::new_owner(id, key_file(path)?, remote, scope, "stadium").ok_or_else(invalid)
}
struct OwnerClient {
    socket: UdpSocket,
    scope: discovery::Scope,
    watch: Option<interface::InterfaceWatch>,
    catalog: SocketAddr,
    key: [u8; 32],
}
impl OwnerClient {
    fn new(
        catalog: SocketAddr,
        local: SocketAddr,
        watch: Option<interface::InterfaceWatch>,
        key: [u8; 32],
    ) -> io::Result<Self> {
        let scope = watch.as_ref().map_or(discovery::Scope::Loopback, |w| {
            discovery::Scope::Private(w.subnet())
        });
        if !scope.accepts(catalog)
            || local == catalog
            || (watch.is_none() && (!local.is_ipv4() || !local.ip().is_loopback()))
        {
            return Err(invalid());
        }
        let socket = UdpSocket::bind(local)?;
        Ok(Self {
            socket,
            scope,
            watch,
            catalog,
            key,
        })
    }
    fn ensure(&mut self) -> io::Result<()> {
        if self.watch.as_mut().is_some_and(|w| !w.valid()) {
            return Err(io::Error::new(
                io::ErrorKind::AddrNotAvailable,
                "private discovery interface changed or cannot be verified",
            ));
        }
        Ok(())
    }
    fn query(&mut self) -> io::Result<Vec<discovery::OwnerCandidate>> {
        self.ensure()?;
        self.socket.connect(self.catalog)?;
        let nonce = random()?;
        let p = discovery::owner_list_request(self.socket.local_addr()?, nonce, &self.key)
            .ok_or_else(invalid)?;
        self.socket.send(p.as_bytes())?;
        let until = Instant::now() + Duration::from_secs(2);
        let mut buf = [0; discovery::MAX_LIST + 1];
        loop {
            self.ensure()?;
            let pending = until.saturating_duration_since(Instant::now());
            if pending.is_zero() {
                return Err(io::Error::new(
                    io::ErrorKind::TimedOut,
                    "authenticated directory query timed out",
                ));
            }
            self.socket.set_read_timeout(Some(pending))?;
            let n = self.socket.recv(&mut buf)?;
            if let Some(entries) = discovery::parse_owner_list(
                &buf[..n],
                &self.key,
                self.socket.local_addr()?,
                nonce,
                self.scope,
            ) {
                self.ensure()?;
                return Ok(entries);
            }
        }
    }
    fn probe(&mut self, endpoint: SocketAddr) -> io::Result<Duration> {
        self.ensure()?;
        if !self.scope.accepts(endpoint) {
            return Err(invalid());
        }
        self.socket.connect(endpoint)?;
        let p = discovery::ping(random()?);
        let start = Instant::now();
        let until = start + Duration::from_millis(250);
        self.socket.send(&p)?;
        let mut reply = [0; discovery::PING_BYTES + 1];
        loop {
            self.ensure()?;
            let pending = until.saturating_duration_since(Instant::now());
            if pending.is_zero() {
                return Err(io::Error::new(io::ErrorKind::TimedOut, "probe timed out"));
            }
            self.socket.set_read_timeout(Some(pending))?;
            let n = self.socket.recv(&mut reply)?;
            if discovery::pong_matches(&p, &reply[..n]) {
                self.ensure()?;
                return Ok(start.elapsed());
            }
        }
    }
    fn list(&mut self) -> io::Result<()> {
        let start = Instant::now();
        let entries = self.query()?;
        self.ensure()?;
        println!("SLD2 nodes");
        for c in entries {
            let ttl = c.ttl_ms.saturating_sub(start.elapsed().as_millis() as u64);
            if ttl > 0 {
                println!("{} {} {} {} {}", c.id, c.region, c.profile, c.endpoint, ttl);
            }
        }
        Ok(())
    }
    fn measured(
        &mut self,
        profile: &str,
    ) -> io::Result<(Instant, Vec<(Duration, discovery::OwnerCandidate)>)> {
        if !discovery::valid_profile(profile) {
            return Err(invalid());
        }
        let start = Instant::now();
        let entries = self.query()?;
        let mut measured = Vec::new();
        for c in entries {
            if c.profile != profile || start.elapsed().as_millis() >= c.ttl_ms as u128 {
                continue;
            }
            if let Ok(rtt) = self.probe(c.endpoint) {
                if start.elapsed().as_millis() < c.ttl_ms as u128 {
                    measured.push((rtt, c));
                }
            }
            self.ensure()?;
        }
        measured.sort_by(|(a, ca), (b, cb)| a.cmp(b).then(ca.id.cmp(&cb.id)));
        Ok((start, measured))
    }
    fn select(&mut self, profile: &str) -> io::Result<()> {
        let (start, measured) = self.measured(profile)?;
        println!("SLD2 measured");
        for (rtt, c) in measured {
            let ttl = c.ttl_ms.saturating_sub(start.elapsed().as_millis() as u64);
            if ttl > 0 {
                println!(
                    "{} {} {} {} {} {}",
                    c.id,
                    c.region,
                    c.profile,
                    c.endpoint,
                    ttl,
                    rtt.as_micros()
                );
            }
        }
        Ok(())
    }
    fn prepare(&mut self, id: &str, wifi: [&Path; 2], out: &Path) -> io::Result<()> {
        if !summerlink_directory::token(id, 16) {
            return Err(invalid());
        }
        let start = Instant::now();
        let entries = self.query()?;
        let node =
            discovery::choose_stadium_private(entries, id, start.elapsed().as_millis() as u64)
                .ok_or_else(invalid)?;
        if start.elapsed().as_millis() >= node.ttl_ms as u128 {
            return Err(invalid());
        }
        self.probe(node.endpoint)?;
        if start.elapsed().as_millis() >= node.ttl_ms as u128 {
            return Err(invalid());
        }
        self.ensure()?;
        local_ipc::prepare_stadium_room(node.endpoint, wifi, out)
    }
}
fn owner_loopback(catalog: &str, key: &str) -> io::Result<OwnerClient> {
    OwnerClient::new(
        addr(catalog)?,
        "127.0.0.1:0".parse().map_err(|_| invalid())?,
        None,
        key_file(key)?,
    )
}
fn owner_private(
    catalog: &str,
    local: &str,
    interface: &str,
    key: &str,
) -> io::Result<OwnerClient> {
    let local = local.parse().map_err(|_| invalid())?;
    let watch = interface::InterfaceWatch::start(local, interface)?;
    OwnerClient::new(
        catalog.parse().map_err(|_| invalid())?,
        local,
        Some(watch),
        key_file(key)?,
    )
}
fn listing(remote: SocketAddr) -> io::Result<Vec<discovery::Candidate>> {
    let socket = UdpSocket::bind("127.0.0.1:0")?;
    socket.connect(remote)?;
    socket.set_read_timeout(Some(Duration::from_secs(2)))?;
    socket.send(b"SLD1 list")?;
    let mut buf = [0; discovery::MAX_LIST + 1];
    let n = socket.recv(&mut buf)?;
    discovery::parse_list(&buf[..n]).ok_or_else(invalid)
}
fn probe(remote: SocketAddr) -> io::Result<Duration> {
    let socket = UdpSocket::bind("127.0.0.1:0")?;
    socket.connect(remote)?;
    let request = discovery::ping(random()?);
    let start = Instant::now();
    socket.send(&request)?;
    let until = start + Duration::from_millis(250);
    let mut buf = [0; discovery::PING_BYTES + 1];
    loop {
        let pending = until.saturating_duration_since(Instant::now());
        if pending.is_zero() {
            return Err(io::Error::new(io::ErrorKind::TimedOut, "probe timed out"));
        }
        socket.set_read_timeout(Some(pending))?;
        let n = socket.recv(&mut buf)?;
        if discovery::pong_matches(&request, &buf[..n]) {
            return Ok(start.elapsed());
        }
    }
}
fn select(remote: SocketAddr) -> io::Result<()> {
    let started = Instant::now();
    let candidates = listing(remote)?;
    let mut measured = Vec::new();
    for c in candidates {
        if started.elapsed().as_millis() >= c.ttl_ms as u128 {
            continue;
        }
        if let Ok(rtt) = probe(c.endpoint) {
            if started.elapsed().as_millis() < c.ttl_ms as u128 {
                measured.push((rtt, c));
            }
        }
    }
    measured.sort_by(|(a, ca), (b, cb)| a.cmp(b).then(ca.id.cmp(&cb.id)));
    println!("SLD1 measured");
    for (rtt, c) in measured {
        if started.elapsed().as_millis() < c.ttl_ms as u128 {
            println!("{} {} {} {}", c.id, c.region, c.endpoint, rtt.as_micros());
        }
    }
    Ok(())
}

fn list(remote: SocketAddr) -> io::Result<()> {
    let entries = listing(remote)?;
    println!("SLD1 nodes");
    for c in entries {
        println!("{} {} {} {}", c.id, c.region, c.endpoint, c.ttl_ms);
    }
    Ok(())
}
fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args().collect();
    match args.get(1).map(String::as_str) {
        Some("region") if args.len() == 4 => {
            region(addr(&args[2])?, &args[3], None, None, None, false)
        }
        Some("region-encrypted") if args.len() == 4 => {
            region(addr(&args[2])?, &args[3], None, None, None, true)
        }
        Some("region") if args.len() == 7 => region(
            addr(&args[2])?,
            &args[3],
            Some(configured_registration(
                addr(&args[4])?,
                &args[5],
                &args[6],
            )?),
            None,
            None,
            false,
        ),
        Some("region-local") if args.len() == 5 => region(
            addr(&args[2])?,
            &args[3],
            None,
            Some(Path::new(&args[4])),
            None,
            false,
        ),
        Some("region-local") if args.len() == 8 => region(
            addr(&args[2])?,
            &args[3],
            Some(configured_registration(
                addr(&args[5])?,
                &args[6],
                &args[7],
            )?),
            Some(Path::new(&args[4])),
            None,
            false,
        ),
        Some("region-encrypted-lan") if args.len() == 5 => {
            let bind = args[2].parse().map_err(|_| invalid())?;
            let watch = interface::InterfaceWatch::start(bind, &args[3])?;
            region(bind, &args[4], None, None, Some(watch), true)
        }
        Some("region-lan") if args.len() == 5 || args.len() == 6 => {
            let bind = args[2].parse().map_err(|_| invalid())?;
            let watch = interface::InterfaceWatch::start(bind, &args[3])?;
            region(
                bind,
                &args[4],
                None,
                args.get(5).map(Path::new),
                Some(watch),
                false,
            )
        }
        Some("create-room") if args.len() == 5 => local_ipc::create(
            Path::new(&args[2]),
            Path::new(&args[3]),
            Path::new(&args[4]),
        ),
        Some("join-room") if args.len() == 5 => local_ipc::join(
            Path::new(&args[2]),
            Path::new(&args[3]),
            Path::new(&args[4]),
        ),
        Some("prepare-stadium-room") if args.len() == 6 => local_ipc::prepare_stadium_room(
            args[2].parse().map_err(|_| invalid())?,
            [Path::new(&args[3]), Path::new(&args[4])],
            Path::new(&args[5]),
        ),
        Some("prepare-stadium-rematch") if args.len() == 5 && args[2] == "--retired" => {
            local_ipc::prepare_stadium_rematch(Path::new(&args[3]), Path::new(&args[4]))
        }
        Some("check-stadium-room") if args.len() == 3 => {
            local_ipc::check_stadium_room(Path::new(&args[2]))
        }
        Some("provision-pair") if args.len() == 8 => local_ipc::provision_pair(
            [Path::new(&args[2]), Path::new(&args[3])],
            [Path::new(&args[4]), Path::new(&args[5])],
            [Path::new(&args[6]), Path::new(&args[7])],
        ),
        Some("provision-direct-pair") if args.len() == 7 => local_ipc::provision_direct_pair(
            &args[2],
            [Path::new(&args[3]), Path::new(&args[4])],
            [Path::new(&args[5]), Path::new(&args[6])],
        ),
        Some("relay-peer") if args.len() == 5 => {
            relay_peer(&args[2], addr(&args[3])?, addr(&args[4])?, false)
        }
        Some("relay-peer-encrypted") if args.len() == 5 => {
            relay_peer(&args[2], addr(&args[3])?, addr(&args[4])?, true)
        }
        Some("prepare-owner-catalog") if args.len() == 4 => {
            local_ipc::prepare_owner_catalog(Path::new(&args[2]), Path::new(&args[3]))
        }
        Some("catalog-owner") if args.len() == 4 => catalog_owner(addr(&args[2])?, &args[3], None),
        Some("catalog-owner-lan") if args.len() == 5 => {
            let bind = args[2].parse().map_err(|_| invalid())?;
            let watch = interface::InterfaceWatch::start(bind, &args[3])?;
            catalog_owner(bind, &args[4], Some(watch))
        }
        Some("region-stadium-catalog") if args.len() == 7 => region(
            addr(&args[2])?,
            &args[3],
            Some(configured_owner_registration(
                addr(&args[4])?,
                &args[5],
                &args[6],
                discovery::Scope::Loopback,
            )?),
            None,
            None,
            true,
        ),
        Some("region-stadium-catalog-lan") if args.len() == 8 => {
            let bind = args[2].parse().map_err(|_| invalid())?;
            let watch = interface::InterfaceWatch::start(bind, &args[3])?;
            let reg = configured_owner_registration(
                args[5].parse().map_err(|_| invalid())?,
                &args[6],
                &args[7],
                discovery::Scope::Private(watch.subnet()),
            )?;
            region(bind, &args[4], Some(reg), None, Some(watch), true)
        }
        Some("list-owner") if args.len() == 4 => owner_loopback(&args[2], &args[3])?.list(),
        Some("select-owner") if args.len() == 5 => {
            owner_loopback(&args[2], &args[3])?.select(&args[4])
        }
        Some("list-owner-lan") if args.len() == 6 => {
            owner_private(&args[2], &args[3], &args[4], &args[5])?.list()
        }
        Some("select-owner-lan") if args.len() == 7 => {
            owner_private(&args[2], &args[3], &args[4], &args[5])?.select(&args[6])
        }
        Some("prepare-stadium-room-selected-lan") if args.len() == 10 => {
            owner_private(&args[2], &args[3], &args[4], &args[5])?.prepare(
                &args[6],
                [Path::new(&args[7]), Path::new(&args[8])],
                Path::new(&args[9]),
            )
        }
        Some("catalog") if args.len() == 4 => catalog(addr(&args[2])?, &args[3]),
        Some("select") if args.len() == 3 => select(addr(&args[2])?),
        Some("probe") if args.len() == 3 => {
            let endpoint = addr(&args[2])?;
            println!("{endpoint} {}", probe(endpoint)?.as_micros());
            Ok(())
        }
        Some("list") if args.len() == 3 => list(addr(&args[2])?),
        _ => {
            eprintln!("usage: summerlink-directory catalog LOOPBACK:PORT PRIVATE_CONFIG | region LOOPBACK:PORT PRIVATE_ROOMS [CATALOG:PORT ID PRIVATE_KEY] | region-encrypted LOOPBACK:PORT PRIVATE_ROOMS | region-encrypted-lan PRIVATE_IP:PORT INTERFACE PRIVATE_ROOMS | region-local LOOPBACK:PORT PRIVATE_ROOMS BROKER_DIRECTORY [CATALOG:PORT ID PRIVATE_KEY] | region-lan PRIVATE_IP:PORT INTERFACE PRIVATE_ROOMS [BROKER_DIRECTORY] | create-room BROKER_DIRECTORY ROLE_FILE INVITE_FILE | join-room BROKER_DIRECTORY INVITE_FILE ROLE_FILE | prepare-owner-catalog NODE_METADATA NEW_DIRECTORY | catalog-owner LOOPBACK:PORT CONFIG | catalog-owner-lan PRIVATE_IP:PORT INTERFACE CONFIG | region-stadium-catalog LOOPBACK:PORT ROOMS CATALOG:PORT NODE_ID NODE_KEY | region-stadium-catalog-lan PRIVATE_IP:PORT INTERFACE ROOMS CATALOG:PORT NODE_ID NODE_KEY | list-owner CATALOG:PORT READER_KEY | select-owner CATALOG:PORT READER_KEY PROFILE | list-owner-lan CATALOG:PORT LOCAL_IP:PORT INTERFACE READER_KEY | select-owner-lan CATALOG:PORT LOCAL_IP:PORT INTERFACE READER_KEY PROFILE | prepare-stadium-room-selected-lan CATALOG:PORT LOCAL_IP:PORT INTERFACE READER_KEY NODE_ID WIFI_0 WIFI_1 NEW_DIRECTORY | prepare-stadium-room PRIVATE_IP:PORT WIFI_0 WIFI_1 NEW_DIRECTORY | prepare-stadium-rematch --retired PREVIOUS_DIRECTORY NEW_DIRECTORY | check-stadium-room DIRECTORY | provision-pair ROLE_A ROLE_B WIFI_0 WIFI_1 UART_0 UART_1 | provision-direct-pair SESSION LOCAL_0 LOCAL_1 UART_0 UART_1 | relay-peer ROLE_FILE LOCAL:PORT GAME:PORT | relay-peer-encrypted ROLE_FILE LOCAL:PORT GAME:PORT | list LOOPBACK:PORT | select LOOPBACK:PORT | probe LOOPBACK:PORT");
            Err(invalid())
        }
    }
}
