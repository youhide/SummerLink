//! Actual process-level UDP registration, no external network.
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::net::UdpSocket;
use std::os::unix::fs::OpenOptionsExt;
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::time::{Duration, Instant};
use summerlink_directory::hex;

struct Process(Child);
impl Drop for Process {
    fn drop(&mut self) {
        let _ = self.0.kill();
        let _ = self.0.wait();
    }
}
struct Scratch(PathBuf);
impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
fn private(path: &Path, data: &str) {
    let mut f = OpenOptions::new()
        .create_new(true)
        .write(true)
        .mode(0o600)
        .open(path)
        .unwrap();
    f.write_all(data.as_bytes()).unwrap();
}
fn launch(args: &[&str]) -> Process {
    Process(
        Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
            .args(args)
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn()
            .unwrap(),
    )
}
fn listing(addr: &str) -> Option<String> {
    let socket = UdpSocket::bind("127.0.0.1:0").unwrap();
    socket.connect(addr).unwrap();
    socket
        .set_read_timeout(Some(Duration::from_millis(100)))
        .unwrap();
    socket.send(b"SLD1 list").unwrap();
    let mut buf = [0; 2048];
    let n = socket.recv(&mut buf).ok()?;
    String::from_utf8(buf[..n].to_vec()).ok()
}
#[test]
fn two_independently_launched_nodes_are_discovered_on_loopback() {
    let p = std::env::temp_dir().join(format!("summerlink-directory-test-{}", std::process::id()));
    fs::create_dir(&p).unwrap();
    let scratch = Scratch(p);
    let cfg = scratch.0.join("catalog.local");
    let a = scratch.0.join("a.local");
    let b = scratch.0.join("b.local");
    // Deterministic, public test-only keys. Never use them outside this test.
    let ka = hex(&[20; 32]);
    let kb = hex(&[21; 32]);
    private(
        &cfg,
        &format!("node-a america-south {ka}\nnode-b europe-west {kb}\n"),
    );
    private(&a, &ka);
    private(&b, &kb);
    let reservation = UdpSocket::bind("127.0.0.1:0").unwrap();
    let addr = reservation.local_addr().unwrap().to_string();
    drop(reservation);
    let _catalog = launch(&["catalog", &addr, cfg.to_str().unwrap()]);
    let deadline = Instant::now() + Duration::from_secs(3);
    loop {
        if let Some(list) = listing(&addr) {
            assert_eq!(list, "SLD1 nodes\n");
            break;
        }
        assert!(Instant::now() < deadline, "catalog startup timeout");
        std::thread::sleep(Duration::from_millis(20));
    }
    let _a = launch(&["node", &addr, "node-a", a.to_str().unwrap()]);
    let _b = launch(&["node", &addr, "node-b", b.to_str().unwrap()]);
    let deadline = Instant::now() + Duration::from_secs(3);
    loop {
        if let Some(list) = listing(&addr) {
            if list.contains("node-a america-south 127.0.0.1:")
                && list.contains("node-b europe-west 127.0.0.1:")
            {
                assert_eq!(list.lines().count(), 3);
                break;
            }
        }
        assert!(Instant::now() < deadline, "node registration timeout");
        std::thread::sleep(Duration::from_millis(20));
    }
}
