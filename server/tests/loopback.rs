//! Actual process-level UDP registration, no external network.
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::net::UdpSocket;
use std::os::unix::fs::OpenOptionsExt;
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::time::{Duration, Instant};
use summerlink_directory::discovery::parse_list;
use summerlink_directory::{hex, sign, verify};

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
fn catalog_lists_actual_regional_service_endpoints_and_client_probes_them() {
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
    let catalog = launch(&["catalog", &addr, cfg.to_str().unwrap()]);
    let deadline = Instant::now() + Duration::from_secs(3);
    loop {
        if let Some(list) = listing(&addr) {
            assert_eq!(list, "SLD1 nodes\n");
            break;
        }
        assert!(Instant::now() < deadline, "catalog startup timeout");
        std::thread::sleep(Duration::from_millis(20));
    }
    let rooms = scratch.0.join("rooms.local");
    private(
        &rooms,
        &format!(
            "room-a {:016x} {} {}\n",
            99,
            hex(&fixture(31)),
            hex(&fixture(32))
        ),
    );
    let r1 = UdpSocket::bind("127.0.0.1:0").unwrap();
    let r2 = UdpSocket::bind("127.0.0.1:0").unwrap();
    let ep1 = r1.local_addr().unwrap().to_string();
    let ep2 = r2.local_addr().unwrap().to_string();
    drop(r1);
    drop(r2);
    let a_service = launch(&[
        "region",
        &ep1,
        rooms.to_str().unwrap(),
        &addr,
        "node-a",
        a.to_str().unwrap(),
    ]);
    let _b_service = launch(&[
        "region",
        &ep2,
        rooms.to_str().unwrap(),
        &addr,
        "node-b",
        b.to_str().unwrap(),
    ]);

    let deadline = Instant::now() + Duration::from_secs(3);
    loop {
        if let Some(list) = listing(&addr) {
            if list.contains("node-a america-south 127.0.0.1:")
                && list.contains("node-b europe-west 127.0.0.1:")
            {
                let entries = parse_list(list.as_bytes()).unwrap();
                assert_eq!(entries.len(), 2);
                assert_eq!(entries[0].endpoint.to_string(), ep1);
                assert_eq!(entries[1].endpoint.to_string(), ep2);
                break;
            }
        }
        assert!(Instant::now() < deadline, "node registration timeout");
        std::thread::sleep(Duration::from_millis(20));
    }
    // Verify the listed endpoint also handles room admission, not merely pings.
    let socket = UdpSocket::bind("127.0.0.1:0").unwrap();
    socket.connect(&ep1).unwrap();
    socket
        .set_read_timeout(Some(Duration::from_secs(1)))
        .unwrap();
    let hello = sign(
        &format!("SLR1 hello room-a 0 {}", hex(&[7; 16])),
        &fixture(31),
    );
    socket.send(hello.as_bytes()).unwrap();
    let mut buf = [0; 512];
    let n = socket.recv(&mut buf).unwrap();
    let body = verify(std::str::from_utf8(&buf[..n]).unwrap(), &fixture(31)).unwrap();
    assert!(body.starts_with("SLR1 challenge room-a 0 "));
    let select = || {
        let output = Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
            .args(["select", &addr])
            .output()
            .unwrap();
        assert!(output.status.success());
        String::from_utf8(output.stdout).unwrap()
    };
    let measured = select();
    let rows: Vec<_> = measured.lines().skip(1).collect();
    assert_eq!(rows.len(), 2);
    assert!(rows
        .iter()
        .any(|r| r.contains(&format!("node-a america-south {ep1} "))));
    assert!(rows
        .iter()
        .any(|r| r.contains(&format!("node-b europe-west {ep2} "))));
    let rtt = |r: &str| r.split(' ').next_back().unwrap().parse::<u128>().unwrap();
    assert!(rtt(rows[0]) <= rtt(rows[1]));
    // Kill one regional process while its catalog lease still exists. An
    // unresponsive endpoint must not be ranked as reachable.
    drop(a_service);
    assert!(listing(&addr).unwrap().contains("node-a"));
    let reduced = select();
    assert!(!reduced.contains("node-a"));
    assert!(reduced.contains("node-b"));
    drop(catalog); // Direct configured selection survives an unavailable catalog.
    let direct = Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
        .args(["probe", &ep2])
        .output()
        .unwrap();
    assert!(direct.status.success());
    assert!(String::from_utf8(direct.stdout).unwrap().starts_with(&ep2));
}

const fn fixture(seed: u8) -> [u8; 32] {
    let mut key = [seed; 32];
    key[31] = seed.wrapping_add(1);
    key
}
