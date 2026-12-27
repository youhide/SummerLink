use hmac::{Hmac, Mac};
use sha2::Sha256;
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::net::UdpSocket;
use std::os::unix::fs::OpenOptionsExt;
use std::process::{Child, Command, Stdio};
use std::time::{Duration, Instant};
use summerlink_directory::{hex, sign, unhex, verify};
const GAME_KEY: [u8; 32] = fixture(83); // test-only end-to-end key; never provided to region process
const K: [[u8; 32]; 2] = [fixture(51), fixture(52)]; // test fixtures
const SESSION: u64 = 42;
struct Proc(Child);
impl Drop for Proc {
    fn drop(&mut self) {
        let _ = self.0.kill();
        let _ = self.0.wait();
    }
}
struct Scratch(std::path::PathBuf);
impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
fn recv(socket: &UdpSocket, role: usize) -> Option<String> {
    let mut buf = [0; 513];
    let n = socket.recv(&mut buf).ok()?;
    verify(std::str::from_utf8(&buf[..n]).ok()?, &K[role]).map(str::to_string)
}
fn send(socket: &UdpSocket, role: usize, kind: &str, rest: &str) {
    socket
        .send(sign(&format!("SLR1 {kind} room {role} {rest}"), &K[role]).as_bytes())
        .unwrap();
}
fn test_inner(role: usize) -> String {
    let mut p = [0; 88];
    p[..4].copy_from_slice(b"SLN3");
    p[4] = 1;
    p[5] = role as u8;
    p[8..16].copy_from_slice(&SESSION.to_be_bytes());
    p[24..40].fill(role as u8 + 1);
    let mut mac = Hmac::<Sha256>::new_from_slice(&GAME_KEY).unwrap();
    mac.update(&p[..56]);
    p[56..88].copy_from_slice(&mac.finalize().into_bytes());
    hex(&p)
}
fn verify_game_payload(s: &str) {
    let p = unhex::<88>(s).unwrap();
    let mut mac = Hmac::<Sha256>::new_from_slice(&GAME_KEY).unwrap();
    mac.update(&p[..56]);
    mac.verify_slice(&p[56..]).unwrap();
}
fn wait_for(socket: &UdpSocket, role: usize, prefix: &str, secs: u64) -> String {
    let end = Instant::now() + Duration::from_secs(secs);
    loop {
        if let Some(s) = recv(socket, role) {
            if s.starts_with(prefix) {
                return s;
            }
        }
        assert!(Instant::now() < end, "timed out waiting for {prefix}");
    }
}
#[test]
fn regional_peer_subprocess() {
    let Ok(role) = std::env::var("SUMMERLINK_TEST_ROLE") else {
        return;
    };
    let role: usize = role.parse().unwrap();
    let socket = UdpSocket::bind("127.0.0.1:0").unwrap();
    socket
        .connect(std::env::var("SUMMERLINK_TEST_REGION").unwrap())
        .unwrap();
    socket
        .set_read_timeout(Some(Duration::from_millis(100)))
        .unwrap();
    let client = hex(&[role as u8 + 1; 16]);
    let prefix = format!("SLR1 challenge room {role} {client} ");
    // Discard first challenge (simulate response loss), resend HELLO.
    let end = Instant::now() + Duration::from_secs(3);
    loop {
        send(&socket, role, "hello", &client);
        if recv(&socket, role).is_some_and(|s| s.starts_with(&prefix)) {
            break;
        }
        assert!(Instant::now() < end);
    }
    send(&socket, role, "hello", &client);
    let challenge = wait_for(&socket, role, &prefix, 2);
    let nonce = challenge.strip_prefix(&prefix).unwrap();
    // Discard first ACK; duplicate proof must recover the response only.
    send(&socket, role, "proof", nonce);
    let ack = format!("SLR1 ack room {role} {nonce}");
    wait_for(&socket, role, &ack, 2);
    send(&socket, role, "proof", nonce);
    assert_eq!(wait_for(&socket, role, &ack, 2), ack);
    // Test harness barrier: do not let a gameplay packet race with the
    // other process's deliberate discarded acknowledgement.
    let shared = std::path::PathBuf::from(std::env::var("SUMMERLINK_TEST_BARRIER").unwrap());
    fs::write(shared.join(format!("ready-{role}")), b"ready").unwrap();
    let deadline = Instant::now() + Duration::from_secs(3);
    while !shared.join(format!("ready-{}", 1 - role)).exists() {
        assert!(Instant::now() < deadline);
        std::thread::sleep(Duration::from_millis(5));
    }
    let from = format!("SLR1 from room {} {nonce} ", 1 - role);
    let payload = test_inner(role);
    if role == 1 {
        let end = Instant::now() + Duration::from_secs(3);
        let mut sequence = 1u64;
        loop {
            send(&socket, role, "peer", &format!("{nonce} {sequence:016x}"));
            if recv(&socket, role).is_some_and(|s| s.starts_with("SLR1 peer-at room 1 ")) {
                break;
            }
            sequence += 1;
            assert!(Instant::now() < end);
        }
        send(
            &socket,
            role,
            "data",
            &format!("{nonce} {:016x} {payload}", 50),
        );
        // Sender intentionally omits 101, sends 102 before 100, and sends a
        // duplicate plus malformed/forged packets. Only 100 and 102 arrive.
        let mut received = Vec::new();
        let deadline = Instant::now() + Duration::from_secs(3);
        while received.len() < 2 {
            if let Some(s) = recv(&socket, role) {
                if let Some(s) = s.strip_prefix(&from) {
                    let (seq, p) = s.split_once(' ').unwrap();
                    assert_eq!(p, test_inner(0));
                    verify_game_payload(p);
                    received.push(u64::from_str_radix(seq, 16).unwrap());
                }
            }
            assert!(Instant::now() < deadline);
        }
        received.sort_unstable();
        assert_eq!(received, [100, 102]);
        assert!(
            recv(&socket, role).is_none(),
            "unexpected third relay packet"
        );
        send(
            &socket,
            role,
            "data",
            &format!("{nonce} {:016x} {payload}", 51),
        );
    } else {
        assert_eq!(
            wait_for(&socket, role, &from, 4),
            format!("{from}{:016x} {}", 50, test_inner(1))
        );
        send(
            &socket,
            role,
            "data",
            &format!("{nonce} {:016x} {payload}", 102),
        );
        send(
            &socket,
            role,
            "data",
            &format!("{nonce} {:016x} {payload}", 100),
        );
        send(
            &socket,
            role,
            "data",
            &format!("{nonce} {:016x} {payload}", 102),
        );
        socket
            .send(
                sign(
                    &format!("SLR1 data room 0 {nonce} {:016x} {payload}", 103),
                    &K[1],
                )
                .as_bytes(),
            )
            .unwrap();
        send(&socket, role, "data", &format!("{nonce} {:016x} 1234", 104));
        assert_eq!(
            wait_for(&socket, role, &from, 4),
            format!("{from}{:016x} {}", 51, test_inner(1))
        );
    }
}
#[test]
fn separate_processes_relay_only_allowed_packets_with_loss_and_reordering() {
    let p = std::env::temp_dir().join(format!("summerlink-region-test-{}", std::process::id()));
    fs::create_dir(&p).unwrap();
    let scratch = Scratch(p);
    let path = scratch.0.join("rooms.local");
    let mut f = OpenOptions::new()
        .create_new(true)
        .write(true)
        .mode(0o600)
        .open(&path)
        .unwrap();
    writeln!(f, "room {SESSION:016x} {} {}", hex(&K[0]), hex(&K[1])).unwrap();
    drop(f);
    let reservation = UdpSocket::bind("127.0.0.1:0").unwrap();
    let addr = reservation.local_addr().unwrap().to_string();
    drop(reservation);
    let _region = Proc(
        Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
            .args(["region", &addr, path.to_str().unwrap()])
            .stdin(Stdio::null())
            .spawn()
            .unwrap(),
    );
    let launch = |role: usize| {
        Proc(
            Command::new(std::env::current_exe().unwrap())
                .args(["--exact", "regional_peer_subprocess", "--nocapture"])
                .env("SUMMERLINK_TEST_ROLE", role.to_string())
                .env("SUMMERLINK_TEST_REGION", &addr)
                .env("SUMMERLINK_TEST_BARRIER", &scratch.0)
                .spawn()
                .unwrap(),
        )
    };
    // Give the regional process time to bind before connected UDP requests.
    std::thread::sleep(Duration::from_millis(100));
    let mut a = launch(0);
    let mut b = launch(1);
    let deadline = Instant::now() + Duration::from_secs(10);
    loop {
        let x = a.0.try_wait().unwrap();
        let y = b.0.try_wait().unwrap();
        if let (Some(x), Some(y)) = (x, y) {
            assert!(x.success() && y.success());
            break;
        }
        assert!(Instant::now() < deadline, "peer process timeout");
        std::thread::sleep(Duration::from_millis(20));
    }
}

const fn fixture(seed: u8) -> [u8; 32] {
    let mut key = [seed; 32];
    key[31] = seed.wrapping_add(1);
    key
}
