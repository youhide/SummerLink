use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::Write,
    net::UdpSocket,
    os::unix::fs::{DirBuilderExt, OpenOptionsExt, PermissionsExt},
    path::{Path, PathBuf},
    process::{Child, Command, Output, Stdio},
    time::{Duration, Instant},
};
use summerlink_directory::{hex, sign, unhex, verify};
struct Proc(Child);
impl Drop for Proc {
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
fn run(args: &[&str]) -> Output {
    Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
        .args(args)
        .output()
        .unwrap()
}
#[test]
fn local_create_join_and_udp_role_admission_across_processes() {
    let dir = std::env::temp_dir().join(format!("summerlink-broker-test-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let scratch = Scratch(dir);
    let cfg = scratch.0.join("rooms.local");
    private(&cfg, "");
    let p = scratch.0.join("broker");
    DirBuilder::new().mode(0o700).create(&p).unwrap();
    let sock = p.to_str().unwrap();
    let reservation = UdpSocket::bind("127.0.0.1:0").unwrap();
    let endpoint = reservation.local_addr().unwrap().to_string();
    drop(reservation);
    let _server = Proc(
        Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
            .args(["region-local", &endpoint, cfg.to_str().unwrap(), sock])
            .stdin(Stdio::null())
            .spawn()
            .unwrap(),
    );
    let deadline = Instant::now() + Duration::from_secs(3);
    while !p.join("service.active").exists() {
        assert!(Instant::now() < deadline);
        std::thread::sleep(Duration::from_millis(10));
    }
    // The local mailbox refuses more than eight simultaneous client slots.
    for i in 0..8 {
        private(&p.join(format!("slot-{i}.lock")), &hex(&[i as u8 + 1; 16]));
    }
    let busy_role = scratch.0.join("busy-role.local");
    let busy_invite = scratch.0.join("busy-invite.local");
    assert!(!run(&[
        "create-room",
        sock,
        busy_role.to_str().unwrap(),
        busy_invite.to_str().unwrap()
    ])
    .status
    .success());
    assert!(!busy_role.exists() && !busy_invite.exists());
    for i in 0..8 {
        fs::remove_file(p.join(format!("slot-{i}.lock"))).unwrap();
    }
    // Unrelated files in the private directory are not requests.
    private(&p.join("unrelated.local"), "SLB1 create");
    let role0 = scratch.0.join("host.local");
    let invite = scratch.0.join("invite.local");
    let role1 = scratch.0.join("guest.local");
    let a = run(&[
        "create-room",
        sock,
        role0.to_str().unwrap(),
        invite.to_str().unwrap(),
    ]);
    assert!(
        a.status.success(),
        "create failed: {}",
        String::from_utf8_lossy(&a.stderr)
    );
    assert!(a.stdout.is_empty());
    // Existing output file must not consume the one-time invitation.
    let occupied = scratch.0.join("occupied.local");
    private(&occupied, "do not overwrite");
    assert!(!run(&[
        "join-room",
        sock,
        invite.to_str().unwrap(),
        occupied.to_str().unwrap()
    ])
    .status
    .success());
    assert_eq!(fs::read_to_string(&occupied).unwrap(), "do not overwrite");
    // Two independent CLI processes race the same invite; exactly one wins.
    let rival = scratch.0.join("rival.local");
    let launch = |out: &Path| {
        Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
            .args([
                "join-room",
                sock,
                invite.to_str().unwrap(),
                out.to_str().unwrap(),
            ])
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .unwrap()
    };
    let one = launch(&role1);
    let two = launch(&rival);
    let first = one.wait_with_output().unwrap();
    let second = two.wait_with_output().unwrap();
    assert_ne!(first.status.success(), second.status.success());
    assert!(first.stdout.is_empty() && second.stdout.is_empty());
    let role1 = if first.status.success() {
        assert!(!rival.exists());
        role1
    } else {
        assert!(!role1.exists());
        rival
    };
    let repeated = scratch.0.join("duplicate.local");
    assert!(!run(&[
        "join-room",
        sock,
        invite.to_str().unwrap(),
        repeated.to_str().unwrap()
    ])
    .status
    .success());
    assert!(!repeated.exists());
    let a = fs::read_to_string(&role0).unwrap();
    let b = fs::read_to_string(&role1).unwrap();
    let inv = fs::read_to_string(&invite).unwrap();
    for file in [&role0, &role1, &invite] {
        assert_eq!(
            fs::metadata(file).unwrap().permissions().mode() & 0o777,
            0o600
        );
    }
    let f: Vec<_> = a.split_whitespace().collect();
    let g: Vec<_> = b.split_whitespace().collect();
    assert_eq!(&f[..5], &g[..5]);
    assert_eq!(f[4], endpoint);
    assert_eq!(f[5], "0");
    assert_eq!(g[5], "1");
    assert_ne!(f[6], g[6]);
    assert!(!inv.contains(f[6]) && !inv.contains(g[6]));
    let k0 = unhex::<32>(f[6]).unwrap();
    let k1 = unhex::<32>(g[6]).unwrap();
    let mut clients = Vec::new();
    for (role, key) in [(0, k0), (1, k1)] {
        let socket = UdpSocket::bind("127.0.0.1:0").unwrap();
        socket.connect(&endpoint).unwrap();
        socket
            .set_read_timeout(Some(Duration::from_secs(1)))
            .unwrap();
        let hello = sign(
            &format!("SLR1 hello {} {role} {}", f[2], hex(&[role as u8 + 1; 16])),
            &key,
        );
        socket.send(hello.as_bytes()).unwrap();
        let mut buf = [0; 512];
        let n = socket.recv(&mut buf).unwrap();
        let challenge = verify(std::str::from_utf8(&buf[..n]).unwrap(), &key)
            .unwrap()
            .split_whitespace()
            .last()
            .unwrap()
            .to_string();
        socket
            .send(sign(&format!("SLR1 proof {} {role} {challenge}", f[2]), &key).as_bytes())
            .unwrap();
        let n = socket.recv(&mut buf).unwrap();
        assert_eq!(
            verify(std::str::from_utf8(&buf[..n]).unwrap(), &key).unwrap(),
            format!("SLR1 ack {} {role} {challenge}", f[2])
        );
        clients.push(socket);
    }
    // The broker is never a UDP command and cannot create anonymous rooms.
    clients[0]
        .set_read_timeout(Some(Duration::from_millis(150)))
        .unwrap();
    clients[0].send(b"SLB1 create").unwrap();
    assert!(clients[0].recv(&mut [0; 512]).is_err());
}

#[test]
fn interrupted_broker_cli_never_exposes_empty_final_credentials() {
    let dir = std::env::temp_dir().join(format!(
        "summerlink-broker-limit-test-{}",
        std::process::id()
    ));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let scratch = Scratch(dir);
    let mailbox = scratch.0.join("broker");
    DirBuilder::new().mode(0o700).create(&mailbox).unwrap();
    // Only a local mailbox marker is needed: the size limit kills the client
    // during its first request write, before a service ever processes it.
    private(&mailbox.join("service.active"), "SLB1");
    let host = scratch.0.join("host.local");
    let invite = scratch.0.join("invite.local");
    let guest = scratch.0.join("guest.local");
    let limited = |args: &[&str]| {
        Command::new("sh")
            .args([
                "-c",
                "ulimit -f 0; exec \"$@\"",
                "sh",
                env!("CARGO_BIN_EXE_summerlink-directory"),
            ])
            .args(args)
            .output()
            .unwrap()
    };
    let result = limited(&[
        "create-room",
        mailbox.to_str().unwrap(),
        host.to_str().unwrap(),
        invite.to_str().unwrap(),
    ]);
    assert!(!result.status.success() && !host.exists() && !invite.exists());
    private(&invite, &format!("0123456789abcdef {}\n", hex(&[7; 32])));
    let result = limited(&[
        "join-room",
        mailbox.to_str().unwrap(),
        invite.to_str().unwrap(),
        guest.to_str().unwrap(),
    ]);
    assert!(!result.status.success() && !guest.exists());
}
