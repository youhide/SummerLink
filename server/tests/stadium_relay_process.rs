use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::Write,
    net::UdpSocket,
    os::unix::fs::{DirBuilderExt, OpenOptionsExt},
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
};
use summerlink_directory::{hex, sign};
struct Scratch(PathBuf);
impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
struct Process(Child);
impl Drop for Process {
    fn drop(&mut self) {
        let _ = self.0.kill();
        let _ = self.0.wait();
    }
}
fn private(path: &Path, text: &str) {
    let mut f = OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(path)
        .unwrap();
    f.write_all(text.as_bytes()).unwrap();
}
fn key(match_number: usize, role: usize) -> [u8; 32] {
    std::array::from_fn(|i| (i + 101 + role * 32 + match_number * 64) as u8)
}
#[test]
fn real_encrypted_stadium_semantic_peers_cross_opaque_regional_relay() {
    let dir = std::env::temp_dir().join(format!("summerlink-stadium-relay-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let scratch = Scratch(dir);
    let sockets: Vec<_> = (0..3)
        .map(|_| UdpSocket::bind("127.0.0.1:0").unwrap())
        .collect();
    let ports: Vec<_> = sockets
        .iter()
        .map(|s| s.local_addr().unwrap().port())
        .collect();
    drop(sockets);
    let service = format!("127.0.0.1:{}", ports[0]);
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let compile = |dest: &Path, mbed: Option<(&std::ffi::OsStr, &std::ffi::OsStr)>| {
        let mut cc = Command::new("cc");
        cc.current_dir(root).args([
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-pedantic",
            "-O2",
            "-Isrc",
            "-Itests",
            "server/tests/stadium_relay_peer.c",
            "src/summerlink.c",
            "src/auth.c",
            "src/provision.c",
            "src/remote.c",
            "src/relay.c",
            "src/stadium_bridge.c",
            "src/crypto_gcm_openssl.c",
            "tests/crypto_openssl.c",
        ]);
        if let Some((include, lib)) = mbed {
            cc.arg("-DSL_TEST_MBEDTLS")
                .arg("-I")
                .arg(include)
                .args(["src/crypto_mbedtls.c", "src/crypto_gcm_mbedtls.c"])
                .arg(lib);
        }
        assert!(cc
            .args(["-lcrypto", "-o"])
            .arg(dest)
            .status()
            .unwrap()
            .success());
    };
    let peer = scratch.0.join("peer");
    compile(&peer, None);
    let second = match (
        std::env::var_os("MBEDTLS_INCLUDE"),
        std::env::var_os("MBEDTLS_LIB"),
    ) {
        (Some(i), Some(l)) => {
            let p = scratch.0.join("peer-mbed");
            compile(&p, Some((&i, &l)));
            p
        }
        (None, None) => peer.clone(),
        _ => panic!("set both official Mbed TLS paths"),
    };
    for match_number in 0..2 {
        let (session, room) = if match_number == 0 {
            ("1a2b3c4d5e6f7890", "stadium-room")
        } else {
            ("2a2b3c4d5e6f7890", "stadium-next")
        };
        let config = scratch.0.join(format!("room-{match_number}.local"));
        private(
            &config,
            &format!(
                "stadium {room} {session} {} {}\n",
                hex(&key(match_number, 0)),
                hex(&key(match_number, 1))
            ),
        );
        let bin = env!("CARGO_BIN_EXE_summerlink-directory");
        assert!(!Command::new(bin)
            .args(["region", &service])
            .arg(&config)
            .output()
            .unwrap()
            .status
            .success());
        let _region = Process(
            Command::new(bin)
                .args(["region-encrypted", &service])
                .arg(&config)
                .stdin(Stdio::null())
                .stdout(Stdio::null())
                .spawn()
                .unwrap(),
        );
        if match_number == 1 {
            // The same listener endpoint now hosts only the new room. A delayed
            // retired signed hello may not receive a challenge, even on the same address.
            let old = UdpSocket::bind(("127.0.0.1", ports[1])).unwrap();
            old.set_read_timeout(Some(std::time::Duration::from_millis(100)))
                .unwrap();
            std::thread::sleep(std::time::Duration::from_millis(50));
            for candidate_room in ["stadium-room", "stadium-next"] {
                let datagram = sign(
                    &format!("SLR2 hello {candidate_room} 0 {}", hex(&[7; 16])),
                    &key(0, 0),
                );
                old.send_to(datagram.as_bytes(), &service).unwrap();
                let mut answer = [0; 512];
                assert!(
                    matches!(old.recv_from(&mut answer), Err(e) if matches!(e.kind(), std::io::ErrorKind::WouldBlock | std::io::ErrorKind::TimedOut))
                );
            }
        }
        let mut peers = Vec::new();
        for role in 0..2 {
            let credential = scratch.0.join(format!("role{match_number}-{role}.local"));
            private(
                &credential,
                &format!(
                    "SLB3 credentials {room} {session} {service} {role} {}\n",
                    hex(&key(match_number, role))
                ),
            );
            peers.push(
                Command::new(if role == 0 { &peer } else { &second })
                    .args([
                        role.to_string(),
                        ports[1 + role].to_string(),
                        ports[0].to_string(),
                        session.into(),
                    ])
                    .arg(credential)
                    .stdin(Stdio::null())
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
        assert!(
            results.iter().all(|r| r.status.success()),
            "peer results: {:?}",
            results
                .iter()
                .map(|r| String::from_utf8_lossy(&r.stderr))
                .collect::<Vec<_>>()
        );
        for result in results {
            let output = String::from_utf8(result.stdout).unwrap();
            assert!(
                output.contains("32 semantic decisions, terminal confirmed")
                    && output.contains("rejected")
            );
            eprintln!("{output}");
        }
    }
}
