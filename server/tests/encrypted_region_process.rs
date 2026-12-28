use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::{self, Write},
    net::{SocketAddr, UdpSocket},
    os::unix::fs::{symlink, DirBuilderExt, OpenOptionsExt},
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc,
    },
    thread,
    time::Duration,
};
use summerlink_directory::{hex, sign, verify};
const ROOM: &str = "encrypted-room01";
const SESSION: &str = "1a2b3c4d5e6f7890";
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
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(path)
        .unwrap();
    f.write_all(data.as_bytes()).unwrap();
}
fn socket() -> UdpSocket {
    UdpSocket::bind("127.0.0.1:0").unwrap()
}
fn key(role: usize) -> [u8; 32] {
    std::array::from_fn(|i| (i + 32 * role + 101) as u8)
}
fn config(path: &Path, local: SocketAddr, peer: SocketAddr, role: usize) {
    // Public test game key is distinct from both regional role keys. Neither
    // regional service nor relay adapter receives this configuration.
    let game: [u8; 32] = std::array::from_fn(|i| (i + 1) as u8);
    private(
        path,
        &format!(
            "127.0.0.1\n{}\n127.0.0.1\n{}\n{role}\n{SESSION}\n{}\n",
            local.port(),
            peer.port(),
            hex(&game)
        ),
    );
}
fn run_encrypted_peers(native: bool) {
    let dir = std::env::temp_dir().join(format!(
        "summerlink-encrypted-region-{}-{native}",
        std::process::id()
    ));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let scratch = Scratch(dir);
    let reserved: Vec<_> = (0..5).map(|_| socket()).collect();
    let endpoints: Vec<_> = reserved.iter().map(|s| s.local_addr().unwrap()).collect();
    let proxy = [socket(), socket()];
    let proxy_addr = [
        proxy[0].local_addr().unwrap(),
        proxy[1].local_addr().unwrap(),
    ];
    let service = endpoints[0];
    drop(reserved);
    let room = scratch.0.join("room.local");
    private(
        &room,
        &format!(
            "encrypted {ROOM} {SESSION} {} {}\n",
            hex(&key(0)),
            hex(&key(1))
        ),
    );
    let bin = env!("CARGO_BIN_EXE_summerlink-directory");
    assert!(!Command::new(bin)
        .args(["region", &service.to_string()])
        .arg(&room)
        .output()
        .unwrap()
        .status
        .success());
    assert!(!Command::new(bin)
        .args(["region-encrypted", "0.0.0.0:42464"])
        .arg(&room)
        .output()
        .unwrap()
        .status
        .success());
    let legacy_room = scratch.0.join("legacy-room.local");
    private(
        &legacy_room,
        &format!("{ROOM} {SESSION} {} {}\n", hex(&key(0)), hex(&key(1))),
    );
    assert!(!Command::new(bin)
        .args(["region-encrypted", &service.to_string()])
        .arg(legacy_room)
        .output()
        .unwrap()
        .status
        .success());
    let alias = scratch.0.join("room-alias.local");
    symlink(&room, &alias).unwrap();
    assert!(!Command::new(bin)
        .args(["region-encrypted", &service.to_string()])
        .arg(&alias)
        .output()
        .unwrap()
        .status
        .success());
    assert!(!Command::new(bin)
        .args(["region-encrypted-lan", "0.0.0.0:42464", "lo"])
        .arg(&room)
        .output()
        .unwrap()
        .status
        .success());
    let _region = Proc(
        Command::new(bin)
            .args(["region-encrypted", &service.to_string()])
            .arg(&room)
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .spawn()
            .unwrap(),
    );
    let stop = Arc::new(AtomicBool::new(false));
    let proxy_stop = Arc::clone(&stop);
    let forwarder = thread::spawn(move || {
        for s in &proxy {
            s.set_nonblocking(true).unwrap();
        }
        let mut adapter = [None, None];
        let mut records = [0usize; 2];
        let mut controls = [0usize; 2];
        let mut damaged: [Option<String>; 2] = [None, None];
        let mut forwarded = [false; 2];
        while !proxy_stop.load(Ordering::Relaxed) {
            for role in 0..2 {
                let mut buf = [0; 513];
                match proxy[role].recv_from(&mut buf) {
                    Ok((n, source)) => {
                        let packet = std::str::from_utf8(&buf[..n]).unwrap();
                        let body = verify(packet, &key(role)).expect("test role outer tag");
                        let f: Vec<_> = body.split(' ').collect();
                        assert_eq!(f[0], "SLR2");
                        if source == service {
                            if f[1] == "from" {
                                let sender: usize = f[3].parse().unwrap();
                                if damaged[sender].as_ref().is_some_and(|p| p == f[6]) {
                                    forwarded[sender] = true;
                                }
                            }
                            if let Some(dest) = adapter[role] {
                                proxy[role].send_to(&buf[..n], dest).unwrap();
                            }
                            continue;
                        }
                        if adapter[role].is_none() {
                            assert_eq!(f[1], "hello");
                            adapter[role] = Some(source);
                        }
                        assert_eq!(adapter[role], Some(source));
                        if f[1] == "data" {
                            let inner = f[6];
                            if inner.starts_with("534c4e33") {
                                assert!(
                                    inner.len() == 176
                                        && (&inner[8..10] == "01" || &inner[8..10] == "02")
                                );
                                controls[role] += 1;
                            } else {
                                assert!(
                                    inner.starts_with("534c4531")
                                        && inner.len() >= 308
                                        && inner.len() <= 364
                                );
                                records[role] += 1;
                                if damaged[role].is_none() {
                                    // A corrupt outer HMAC and a valid role packet from
                                    // the other source must not reserve this sequence.
                                    let mut bad = buf[..n].to_vec();
                                    let last = bad.len() - 1;
                                    bad[last] = if bad[last] == b'a' { b'b' } else { b'a' };
                                    proxy[role].send_to(&bad, service).unwrap();
                                    proxy[1 - role].send_to(&buf[..n], service).unwrap();
                                    // A compromised relay/role can re-sign ciphertext,
                                    // but the endpoint must reject the altered GCM tag.
                                    let mut changed = inner.to_owned().into_bytes();
                                    let last = changed.len() - 1;
                                    changed[last] = if changed[last] == b'a' { b'b' } else { b'a' };
                                    let changed = String::from_utf8(changed).unwrap();
                                    let altered = sign(&body.replace(inner, &changed), &key(role));
                                    damaged[role] = Some(changed);
                                    proxy[role].send_to(altered.as_bytes(), service).unwrap();
                                    // Same outer seq replay (with original inner) must
                                    // not replace the first authenticated delivery.
                                    proxy[role].send_to(&buf[..n], service).unwrap();
                                    continue;
                                }
                                if records[role] % 19 == 0 {
                                    continue;
                                }
                                if records[role] % 23 == 0 {
                                    proxy[role].send_to(&buf[..n], service).unwrap();
                                }
                            }
                        }
                        proxy[role].send_to(&buf[..n], service).unwrap();
                    }
                    Err(e) if e.kind() == io::ErrorKind::WouldBlock => {}
                    Err(e) => panic!("loopback proxy: {e}"),
                }
            }
            thread::sleep(Duration::from_millis(1));
        }
        assert!(controls.iter().all(|n| *n > 0));
        assert!(records.iter().all(|n| *n > 100));
        assert!(forwarded.iter().all(|x| *x));
    });
    let credential = [scratch.0.join("role0.local"), scratch.0.join("role1.local")];
    let cfg = [scratch.0.join("game0.local"), scratch.0.join("game1.local")];
    let mut adapters = Vec::new();
    for role in 0..2 {
        private(
            &credential[role],
            &format!(
                "SLB2 credentials {ROOM} {SESSION} {} {role} {}\n",
                proxy_addr[role],
                hex(&key(role))
            ),
        );
        config(
            &cfg[role],
            endpoints[3 + role],
            if native {
                proxy_addr[role]
            } else {
                endpoints[1 + role]
            },
            role,
        );
        let local = endpoints[1 + role].to_string();
        let game = endpoints[3 + role].to_string();
        assert!(!Command::new(bin)
            .arg("relay-peer")
            .arg(&credential[role])
            .args([&local, &game])
            .output()
            .unwrap()
            .status
            .success());
        let legacy = scratch.0.join(format!("legacy-role{role}.local"));
        private(
            &legacy,
            &format!(
                "SLB1 credentials {ROOM} {SESSION} {} {role} {}\n",
                proxy_addr[role],
                hex(&key(role))
            ),
        );
        assert!(!Command::new(bin)
            .arg("relay-peer-encrypted")
            .arg(&legacy)
            .args([&local, &game])
            .output()
            .unwrap()
            .status
            .success());
        if !native {
            adapters.push(Proc(
                Command::new(bin)
                    .arg("relay-peer-encrypted")
                    .arg(&credential[role])
                    .args([&local, &game])
                    .stdin(Stdio::null())
                    .stdout(Stdio::null())
                    .spawn()
                    .unwrap(),
            ));
        }
    }
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let peer = scratch.0.join("reference-peer");
    let compile = |out: &Path, mbed: Option<(&std::ffi::OsStr, &std::ffi::OsStr)>| {
        let mut cc = Command::new("cc");
        cc.current_dir(root).args([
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
        ]);
        if let Some((include, lib)) = mbed {
            cc.arg("-DSL_REFERENCE_MBEDTLS")
                .arg("-I")
                .arg(include)
                .args(["src/crypto_mbedtls.c", "src/crypto_gcm_mbedtls.c"])
                .arg(lib);
        }
        assert!(cc
            .args(["-lcrypto", "-o"])
            .arg(out)
            .status()
            .unwrap()
            .success());
    };
    compile(&peer, None);
    let mbed = if native {
        match (
            std::env::var_os("MBEDTLS_INCLUDE"),
            std::env::var_os("MBEDTLS_LIB"),
        ) {
            (Some(include), Some(lib)) => {
                let path = scratch.0.join("reference-peer-mbedtls");
                compile(&path, Some((&include, &lib)));
                eprintln!("native SLR2 fixture: role 0 OpenSSL, role 1 official Mbed TLS");
                Some(path)
            }
            (None, None) => None,
            _ => panic!("set both MBEDTLS_INCLUDE and MBEDTLS_LIB"),
        }
    } else {
        None
    };
    if native {
        let legacy = scratch.0.join("legacy-role0.local");
        assert!(!Command::new(&peer)
            .arg("--loopback-encrypted-relay-test")
            .arg(&cfg[0])
            .arg(&legacy)
            .output()
            .unwrap()
            .status
            .success());
        assert!(!Command::new(&peer)
            .arg("--loopback-encrypted-relay-test")
            .arg(&cfg[0])
            .arg(&credential[1])
            .output()
            .unwrap()
            .status
            .success());
        let same = scratch.0.join("same-key.local");
        let game: [u8; 32] = std::array::from_fn(|i| (i + 1) as u8);
        private(
            &same,
            &format!(
                "SLB2 credentials {ROOM} {SESSION} {} 0 {}\n",
                proxy_addr[0],
                hex(&game)
            ),
        );
        assert!(!Command::new(&peer)
            .arg("--loopback-encrypted-relay-test")
            .arg(&cfg[0])
            .arg(&same)
            .output()
            .unwrap()
            .status
            .success());
    }
    let games: Vec<_> = cfg
        .iter()
        .enumerate()
        .map(|(role, path)| {
            let mut game = Command::new(if role == 1 {
                mbed.as_ref().unwrap_or(&peer)
            } else {
                &peer
            });
            if native {
                game.arg("--loopback-encrypted-relay-test")
                    .arg(path)
                    .arg(&credential[role]);
            } else {
                game.arg("--loopback-encrypted-test").arg(path);
            }
            game.stdout(Stdio::piped())
                .stderr(Stdio::piped())
                .spawn()
                .unwrap()
        })
        .collect();
    let outputs: Vec<_> = games
        .into_iter()
        .map(|p| p.wait_with_output().unwrap())
        .collect();
    stop.store(true, Ordering::Relaxed);
    forwarder.join().unwrap();
    for result in outputs {
        assert!(
            result.status.success(),
            "{}",
            String::from_utf8_lossy(&result.stderr)
        );
        assert!(result.stderr.is_empty());
        assert_eq!(
            String::from_utf8(result.stdout).unwrap(),
            "tick 120 digest 57162454791adb25 P1 80,176 P2 240,116\n"
        );
    }
    drop(adapters);
}

#[test]
fn encrypted_reference_peers_converge_through_local_regional_process() {
    run_encrypted_peers(false);
}
#[test]
fn native_c_encrypted_peers_converge_through_rust_regional_process() {
    run_encrypted_peers(true);
}
