#![forbid(unsafe_code)]
use std::fs::File;
use std::io::{self, Read};
use std::net::{SocketAddr, UdpSocket};
use std::os::unix::fs::PermissionsExt;
use std::time::{Duration, Instant};
use summerlink_directory::{hex, sign, token, unhex, verify, Directory, MAX_PACKET};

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
    let f = File::open(path)?;
    let meta = f.metadata()?;
    if !meta.is_file() || meta.permissions().mode() & 0o077 != 0 {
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
    let socket = UdpSocket::bind(bind)?;
    let start = Instant::now();
    let mut buf = [0; MAX_PACKET + 1];
    loop {
        let (n, src) = socket.recv_from(&mut buf)?;
        if let Some(response) = d.handle(start.elapsed().as_millis() as u64, src, &buf[..n], || {
            random().ok()
        }) {
            // Invalid input never triggers a response; socket errors on a
            // response do not terminate directory availability.
            let _ = socket.send_to(response.as_bytes(), src);
        }
    }
}
fn region(bind: SocketAddr, path: &str) -> io::Result<()> {
    use summerlink_directory::region::{Region, MAX_PACKET};
    let mut region = Region::default();
    let contents = private_file(path)?;
    for line in contents.lines() {
        let f: Vec<_> = line.split(' ').collect();
        if f.len() != 4
            || !region.provision(
                0,
                f[0],
                u64::from_be_bytes(unhex::<8>(f[1]).ok_or_else(invalid)?),
                [
                    unhex(f[2]).ok_or_else(invalid)?,
                    unhex(f[3]).ok_or_else(invalid)?,
                ],
            )
        {
            return Err(invalid());
        }
    }
    if contents.is_empty() {
        return Err(invalid());
    }
    let socket = UdpSocket::bind(bind)?;
    let start = Instant::now();
    let mut buf = [0; MAX_PACKET + 1];
    loop {
        let (n, src) = socket.recv_from(&mut buf)?;
        if let Some(reply) =
            region.handle(start.elapsed().as_millis() as u64, src, &buf[..n], || {
                random().ok()
            })
        {
            let _ = socket.send_to(reply.packet.as_bytes(), reply.destination);
        }
    }
}
fn exchange(
    socket: &UdpSocket,
    packet: &str,
    key: &[u8; 32],
    expected: impl Fn(&str) -> bool,
) -> io::Result<String> {
    let start = Instant::now();
    let mut buf = [0; MAX_PACKET + 1];
    while start.elapsed() < Duration::from_secs(3) {
        socket.send(packet.as_bytes())?;
        let until = Instant::now() + Duration::from_millis(250);
        while Instant::now() < until {
            socket.set_read_timeout(Some(
                until
                    .saturating_duration_since(Instant::now())
                    .max(Duration::from_millis(1)),
            ))?;
            match socket.recv(&mut buf) {
                Ok(n) if n <= MAX_PACKET => {
                    if let Some(body) = std::str::from_utf8(&buf[..n])
                        .ok()
                        .and_then(|s| verify(s, key))
                    {
                        if expected(body) {
                            return Ok(body.into());
                        }
                    }
                }
                Ok(_) => {}
                Err(e)
                    if matches!(
                        e.kind(),
                        io::ErrorKind::WouldBlock | io::ErrorKind::TimedOut
                    ) =>
                {
                    break
                }
                Err(e) => return Err(e),
            }
        }
    }
    Err(io::Error::new(
        io::ErrorKind::TimedOut,
        "directory exchange timed out",
    ))
}
fn node(remote: SocketAddr, id: &str, path: &str) -> io::Result<()> {
    let key = unhex::<32>(private_file(path)?.trim_end()).ok_or_else(invalid)?;
    if !token(id, 16) || key == [0; 32] {
        return Err(invalid());
    }
    let socket = UdpSocket::bind("127.0.0.1:0")?;
    socket.connect(remote)?;
    loop {
        let client = hex(&random()?);
        let prefix = format!("SLD1 challenge {id} {client} ");
        let result = exchange(
            &socket,
            &sign(&format!("SLD1 hello {id} {client}"), &key),
            &key,
            |body| body.strip_prefix(&prefix).and_then(unhex::<16>).is_some(),
        );
        if let Ok(body) = result {
            let challenge = body.strip_prefix(&prefix).ok_or_else(invalid)?;
            let expected = format!("SLD1 ack {id} {challenge}");
            let _ = exchange(
                &socket,
                &sign(&format!("SLD1 proof {id} {challenge}"), &key),
                &key,
                |b| b == expected,
            );
        }
        std::thread::sleep(Duration::from_secs(10));
    }
}
fn list(remote: SocketAddr) -> io::Result<()> {
    let socket = UdpSocket::bind("127.0.0.1:0")?;
    socket.connect(remote)?;
    socket.set_read_timeout(Some(Duration::from_secs(2)))?;
    socket.send(b"SLD1 list")?;
    let mut buf = [0; 2048];
    let n = socket.recv(&mut buf)?;
    print!("{}", std::str::from_utf8(&buf[..n]).map_err(|_| invalid())?);
    Ok(())
}
fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args().collect();
    match args.get(1).map(String::as_str) {
        Some("region") if args.len() == 4 => region(addr(&args[2])?, &args[3]),
        Some("catalog") if args.len() == 4 => catalog(addr(&args[2])?, &args[3]),
        Some("node") if args.len() == 5 => node(addr(&args[2])?, &args[3], &args[4]),
        Some("list") if args.len() == 3 => list(addr(&args[2])?),
        _ => {
            eprintln!("usage: summerlink-directory catalog LOOPBACK:PORT PRIVATE_CONFIG | region LOOPBACK:PORT PRIVATE_ROOMS | node LOOPBACK:PORT ID PRIVATE_KEY | list LOOPBACK:PORT");
            Err(invalid())
        }
    }
}
