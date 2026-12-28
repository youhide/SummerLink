use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::{self, Write},
    net::{SocketAddr, UdpSocket},
    os::unix::fs::{symlink, DirBuilderExt, OpenOptionsExt, PermissionsExt},
    path::{Path, PathBuf},
    process::{Command, Stdio},
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc,
    },
    thread,
    time::Duration,
};
struct Scratch(PathBuf);
impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
fn private(path: &Path, data: &str) {
    let mut file = OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(path)
        .unwrap();
    file.write_all(data.as_bytes()).unwrap();
}
fn config(path: &Path, local: u16, peer: u16, role: usize) {
    let bytes: Vec<u8> = (1..=32).collect();
    let key = summerlink_directory::hex(&bytes); // public test-only fixture
    private(
        path,
        &format!("127.0.0.1\n{local}\n127.0.0.1\n{peer}\n{role}\n1a2b3c4d5e6f7890\n{key}\n"),
    );
}
fn socket() -> UdpSocket {
    UdpSocket::bind("127.0.0.1:0").unwrap()
}
fn port(s: &UdpSocket) -> u16 {
    s.local_addr().unwrap().port()
}
fn paired(binary: &Path, dir: &Path, fault: bool) -> String {
    let reserved = [socket(), socket()];
    let local = [port(&reserved[0]), port(&reserved[1])];
    let proxy = if fault {
        Some([socket(), socket()])
    } else {
        None
    };
    let remote = match &proxy {
        Some(p) => [port(&p[0]), port(&p[1])],
        None => [local[1], local[0]],
    };
    let cfg = [
        dir.join(format!("peer-{fault}-0.local")),
        dir.join(format!("peer-{fault}-1.local")),
    ];
    for i in 0..2 {
        config(&cfg[i], local[i], remote[i], i);
    }
    drop(reserved);
    let stop = Arc::new(AtomicBool::new(false));
    let forwarder = proxy.map(|s| {
        for p in &s {
            p.set_nonblocking(true).unwrap();
        }
        let stop = Arc::clone(&stop);
        thread::spawn(move || {
            let mut count = [0usize; 2];
            let mut held: [Option<Vec<u8>>; 2] = [None, None];
            while !stop.load(Ordering::Relaxed) {
                for role in 0..2 {
                    let mut buf = [0; 512];
                    match s[role].recv_from(&mut buf) {
                        Ok((n, source)) => {
                            let expected: SocketAddr =
                                format!("127.0.0.1:{}", local[role]).parse().unwrap();
                            if source != expected {
                                continue;
                            }
                            count[role] += 1;
                            if count[role] % 7 == 0 {
                                continue;
                            }
                            let dest = ("127.0.0.1", local[1 - role]);
                            if count[role] % 13 == 0 && held[role].is_none() {
                                held[role] = Some(buf[..n].to_vec());
                                continue;
                            }
                            s[1 - role].send_to(&buf[..n], dest).unwrap();
                            if count[role] % 11 == 0 {
                                s[1 - role].send_to(&buf[..n], dest).unwrap();
                            }
                            if let Some(delayed) = held[role].take() {
                                s[1 - role].send_to(&delayed, dest).unwrap();
                            }
                        }
                        Err(e) if e.kind() == io::ErrorKind::WouldBlock => {}
                        Err(e) => panic!("fixture proxy: {e}"),
                    }
                }
                thread::sleep(Duration::from_millis(1));
            }
            assert!(count.iter().all(|c| *c > 50));
        })
    });
    let mut peers = Vec::new();
    for path in &cfg {
        peers.push(
            Command::new(binary)
                .arg("--loopback-test")
                .arg(path)
                .stdout(Stdio::piped())
                .stderr(Stdio::piped())
                .spawn()
                .unwrap(),
        );
    }
    let results: Vec<_> = peers
        .into_iter()
        .map(|p| p.wait_with_output().unwrap())
        .collect();
    stop.store(true, Ordering::Relaxed);
    if let Some(t) = forwarder {
        t.join().unwrap();
    }
    for r in &results {
        assert!(
            r.status.success(),
            "reference peer failed: {}",
            String::from_utf8_lossy(&r.stderr)
        );
        assert!(r.stderr.is_empty());
    }
    assert_eq!(results[0].stdout, results[1].stdout);
    String::from_utf8(results[0].stdout.clone()).unwrap()
}
#[test]
fn two_reference_peers_converge_with_and_without_udp_faults() {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let dir = std::env::temp_dir().join(format!("summerlink-ref-peer-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let scratch = Scratch(dir);
    let binary = scratch.0.join("linux-input-peer");
    let compile = |binary: &Path, sanitized: bool| {
        let mut command = Command::new("cc");
        command.current_dir(root);
        if sanitized {
            command.args([
                "-g",
                "-fsanitize=address,undefined",
                "-fno-omit-frame-pointer",
            ]);
        }
        assert!(command
            .args([
                "-std=c11",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-pedantic",
                "-O2",
                "-Isrc",
                "examples/linux-input-peer/main.c",
                "src/summerlink.c",
                "src/session.c",
                "src/game.c",
                "src/pacing.c",
                "src/provision.c",
                "src/auth.c",
                "src/lan.c",
                "src/remote.c",
                "src/relay.c",
                "src/crypto_gcm_openssl.c",
                "-lcrypto",
                "-o"
            ])
            .arg(binary)
            .status()
            .unwrap()
            .success());
    };
    compile(&binary, false);
    let baseline = paired(&binary, &scratch.0, false);
    let faulty = paired(&binary, &scratch.0, true);
    assert_eq!(baseline, faulty);
    assert_eq!(
        baseline,
        "tick 120 digest 57162454791adb25 P1 80,176 P2 240,116\n"
    );
    let invalid = scratch.0.join("peer-false-0.local");
    let rejected = Command::new(&binary)
        .arg("--private-lan")
        .arg(&invalid)
        .output()
        .unwrap();
    assert!(!rejected.status.success() && rejected.stdout.is_empty());
    fs::set_permissions(&invalid, fs::Permissions::from_mode(0o644)).unwrap();
    let rejected = Command::new(&binary)
        .arg("--loopback-test")
        .arg(&invalid)
        .output()
        .unwrap();
    assert!(!rejected.status.success() && rejected.stdout.is_empty());
    fs::set_permissions(&invalid, fs::Permissions::from_mode(0o600)).unwrap();
    let link = scratch.0.join("link.local");
    symlink(&invalid, &link).unwrap();
    let rejected = Command::new(&binary)
        .arg("--loopback-test")
        .arg(link)
        .output()
        .unwrap();
    assert!(!rejected.status.success() && rejected.stdout.is_empty());
    let sanitized = scratch.0.join("linux-input-peer-sanitize");
    let sanitized_paths = scratch.0.join("sanitized");
    DirBuilder::new()
        .mode(0o700)
        .create(&sanitized_paths)
        .unwrap();
    compile(&sanitized, true);
    assert_eq!(baseline, paired(&sanitized, &sanitized_paths, true));
}
