//! Linux interface inspection using the installed iproute2 system utility.
//! No privilege escalation, route or interface modification.
use std::{
    io::{self, Read},
    net::SocketAddr,
    path::Path,
    process::{Command, Stdio},
    sync::mpsc::{self, Receiver},
    thread,
    time::{Duration, Instant},
};
use summerlink_directory::private_lan::{self, PrivateSubnet};

fn invalid() -> io::Error {
    io::Error::new(
        io::ErrorKind::InvalidInput,
        "private bind requires an active, assigned RFC1918 interface address and valid prefix",
    )
}
fn ip_output(args: &[&str]) -> io::Result<String> {
    let ip = ["/usr/sbin/ip", "/sbin/ip", "/usr/bin/ip"]
        .into_iter()
        .find(|p| Path::new(p).is_file())
        .ok_or_else(invalid)?;
    let mut child = Command::new(ip)
        .args(args)
        .env("LC_ALL", "C")
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()?;
    let mut bytes = Vec::new();
    let read = child
        .stdout
        .take()
        .ok_or_else(invalid)?
        .take(65_537)
        .read_to_end(&mut bytes);
    if read.is_err() || bytes.len() > 65_536 {
        let _ = child.kill();
        let _ = child.wait();
        return Err(invalid());
    }
    if !child.wait()?.success() {
        return Err(invalid());
    }
    String::from_utf8(bytes).map_err(|_| invalid())
}
fn inspect(bind: SocketAddr, interface: &str) -> io::Result<PrivateSubnet> {
    if !private_lan::private_endpoint(bind) || !private_lan::interface_name(interface) {
        return Err(invalid());
    }
    let addresses = ip_output(&[
        "-o", "-4", "address", "show", "dev", interface, "scope", "global", "up",
    ])?;
    let subnet =
        private_lan::from_interface_listing(bind, interface, &addresses).ok_or_else(invalid)?;
    let routes = ip_output(&[
        "-o", "-4", "route", "show", "table", "main", "scope", "link",
    ])?;
    if !private_lan::has_link_route(subnet, interface, &routes) {
        return Err(invalid());
    }
    Ok(subnet)
}
pub struct InterfaceWatch {
    expected: PrivateSubnet,
    rx: Receiver<(Instant, io::Result<PrivateSubnet>)>,
    last_verified: Instant,
}
impl InterfaceWatch {
    /// Initial inspection completes before bind; refresh occurs outside UDP
    /// ownership loop, and stale inspection is treated as terminal.
    pub fn start(bind: SocketAddr, interface: &str) -> io::Result<Self> {
        let expected = inspect(bind, interface)?;
        let interface = interface.to_owned();
        let (tx, rx) = mpsc::sync_channel(1);
        thread::Builder::new()
            .name("summerlink-interface-watch".into())
            .spawn(move || loop {
                thread::sleep(Duration::from_secs(5));
                let result = inspect(bind, &interface);
                let failed = result.as_ref().ok() != Some(&expected);
                if tx.send((Instant::now(), result)).is_err() || failed {
                    return;
                }
            })?;
        Ok(Self {
            expected,
            rx,
            last_verified: Instant::now(),
        })
    }
    pub fn subnet(&self) -> PrivateSubnet {
        self.expected
    }
    pub fn valid(&mut self) -> bool {
        match self.rx.try_recv() {
            Ok((verified, Ok(subnet))) if subnet == self.expected => {
                self.last_verified = verified;
            }
            Ok(_) | Err(mpsc::TryRecvError::Disconnected) => return false,
            Err(mpsc::TryRecvError::Empty) => {}
        }
        self.last_verified.elapsed() < Duration::from_secs(12)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn fixture() -> PrivateSubnet {
        PrivateSubnet::new("192.168.5.10:46001".parse().unwrap(), 24).unwrap()
    }
    #[test]
    fn changed_missing_or_stale_interface_verification_is_terminal() {
        let (tx, rx) = mpsc::sync_channel(1);
        let mut watch = InterfaceWatch {
            expected: fixture(),
            rx,
            last_verified: Instant::now(),
        };
        assert!(watch.valid());
        tx.send((Instant::now(), Ok(fixture()))).unwrap();
        assert!(watch.valid());
        tx.send((
            Instant::now(),
            Ok(PrivateSubnet::new(fixture().bind(), 25).unwrap()),
        ))
        .unwrap();
        assert!(!watch.valid());
        let (tx, rx) = mpsc::sync_channel(1);
        let mut stale = InterfaceWatch {
            expected: fixture(),
            rx,
            last_verified: Instant::now() - Duration::from_secs(13),
        };
        assert!(!stale.valid());
        tx.send((Instant::now() - Duration::from_secs(13), Ok(fixture())))
            .unwrap();
        assert!(!stale.valid());
        let (tx, rx) = mpsc::sync_channel(1);
        drop(tx);
        let mut lost = InterfaceWatch {
            expected: fixture(),
            rx,
            last_verified: Instant::now(),
        };
        assert!(!lost.valid());
    }
}
