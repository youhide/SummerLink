use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::Write,
    net::UdpSocket,
    os::unix::fs::{DirBuilderExt, OpenOptionsExt},
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc,
    },
    thread,
    time::{Duration, Instant},
};
use summerlink_directory::hex;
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
fn private(path: &Path, content: &str) {
    let mut f = OpenOptions::new()
        .create_new(true)
        .write(true)
        .mode(0o600)
        .open(path)
        .unwrap();
    f.write_all(content.as_bytes()).unwrap();
}
#[test]
fn four_portable_encrypted_c_peers_interoperate_with_rust_coordinator() {
    let dir = std::env::temp_dir().join(format!("summerlink-party-c-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let work = Scratch(dir);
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
            "src/party_secure.c",
            "src/party_game.c",
            "src/provision.c",
            "src/summerlink.c",
            "src/crypto_gcm_openssl.c",
            "tests/crypto_openssl.c",
            "server/tests/party_secure_peer.c",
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
    let openssl = work.0.join("openssl");
    compile(&openssl, None);
    let mbed = match (
        std::env::var_os("MBEDTLS_INCLUDE"),
        std::env::var_os("MBEDTLS_LIB"),
    ) {
        (Some(i), Some(l)) => {
            let p = work.0.join("mbed");
            compile(&p, Some((&i, &l)));
            p
        }
        (None, None) => openssl.clone(),
        _ => panic!("set both Mbed TLS paths"),
    };
    let sockets: Vec<_> = (0..5)
        .map(|_| UdpSocket::bind("127.0.0.1:0").unwrap())
        .collect();
    let addrs: Vec<_> = sockets.iter().map(|s| s.local_addr().unwrap()).collect();
    drop(sockets);
    let proxies: Vec<_> = (0..4)
        .map(|_| UdpSocket::bind("127.0.0.1:0").unwrap())
        .collect();
    let proxy_addrs: Vec<_> = proxies.iter().map(|s| s.local_addr().unwrap()).collect();
    let stop = Arc::new(AtomicBool::new(false));
    let mut workers = Vec::new();
    for (role, proxy) in proxies.into_iter().enumerate() {
        let flag = stop.clone();
        let hub = addrs[0];
        let peer = addrs[role + 1];
        workers.push(thread::spawn(move || {
            proxy
                .set_read_timeout(Some(Duration::from_millis(5)))
                .unwrap();
            let mut buffer = [0; 512];
            let mut counters = [0usize; 2];
            let mut held: [Option<Vec<u8>>; 2] = [None, None];
            let mut lost = 0;
            let mut replay = 0;
            let mut reordered = 0;
            let mut forged = 0;
            while !flag.load(Ordering::Relaxed) {
                let Ok((n, src)) = proxy.recv_from(&mut buffer) else {
                    continue;
                };
                let (d, to) = if src == hub {
                    (0, peer)
                } else if src == peer {
                    (1, hub)
                } else {
                    continue;
                };
                assert!(buffer[..n].starts_with(b"SLP2"));
                counters[d] += 1;
                let k = counters[d] + role;
                if k % 13 == 1 {
                    lost += 1;
                    continue;
                }
                if k % 7 == 2 && held[d].is_none() {
                    held[d] = Some(buffer[..n].to_vec());
                    continue;
                }
                if !buffer[..n].starts_with(b"SLP2 ") && n > 42 && k % 5 == 0 {
                    let mut bad = buffer[..n].to_vec();
                    bad[n - 1] ^= 1;
                    proxy.send_to(&bad, to).unwrap();
                    forged += 1;
                }
                proxy.send_to(&buffer[..n], to).unwrap();
                if let Some(old) = held[d].take() {
                    proxy.send_to(&old, to).unwrap();
                    reordered += 1;
                }
                if k % 5 == 3 {
                    proxy.send_to(&buffer[..n], to).unwrap();
                    replay += 1;
                }
            }
            (lost, replay, reordered, forged)
        }));
    }

    let mut rows = "SLP2 00000001a2b3c4d5 32\n".to_string();
    let ports = [3, 1, 0, 2];
    for role in 0..4 {
        let key: [u8; 32] = std::array::from_fn(|i| (i + 1 + role * 32) as u8);
        rows += &format!("{} {} {}\n", proxy_addrs[role], ports[role], hex(&key));
        private(
            &work.0.join(format!("role{role}.local")),
            &format!(
                "SLP2 00000001a2b3c4d5 32 {role} {} 0f {}\n",
                ports[role],
                hex(&key)
            ),
        );
    }
    let config = work.0.join("host.local");
    private(&config, &rows);
    let mut host = Process(
        Command::new(env!("CARGO_BIN_EXE_summerlink-party"))
            .args(["host-encrypted", &addrs[0].to_string()])
            .arg(config)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .unwrap(),
    );
    thread::sleep(Duration::from_millis(50));
    let mut peers: Vec<_> = (0..4)
        .map(|role| {
            Process(
                Command::new(if role % 2 == 0 { &openssl } else { &mbed })
                    .arg(work.0.join(format!("role{role}.local")))
                    .args([
                        addrs[role + 1].port().to_string(),
                        proxy_addrs[role].port().to_string(),
                    ])
                    .stdout(Stdio::piped())
                    .stderr(Stdio::piped())
                    .spawn()
                    .unwrap(),
            )
        })
        .collect();
    let deadline = Instant::now() + Duration::from_secs(15);
    loop {
        if host.0.try_wait().unwrap().is_some()
            && peers.iter_mut().all(|p| p.0.try_wait().unwrap().is_some())
        {
            break;
        }
        assert!(Instant::now() < deadline);
        thread::sleep(Duration::from_millis(25));
    }
    stop.store(true, Ordering::Relaxed);
    let mut stats = [0; 4];
    for w in workers {
        let s = w.join().unwrap();
        stats[0] += s.0;
        stats[1] += s.1;
        stats[2] += s.2;
        stats[3] += s.3;
    }
    assert!(stats.iter().all(|x| *x > 0));
    use std::io::Read;
    let output = |p: &mut Process| {
        let mut o = String::new();
        let mut e = String::new();
        p.0.stdout.take().unwrap().read_to_string(&mut o).unwrap();
        p.0.stderr.take().unwrap().read_to_string(&mut e).unwrap();
        assert!(p.0.wait().unwrap().success(), "{e}");
        o
    };
    assert!(output(&mut host).contains("SLP2 coordinator: 32 complete ticks"));
    for p in &mut peers {
        let o = output(p);
        assert!(
            o.contains("32 ticks, state 00000020026603fb000a03e50078000b00c300f5000b01a100d1000a")
        );
        assert!(!o.contains("replay 0,") && !o.contains("rejected 0"));
        eprintln!("{o}");
    }
    eprintln!("Four independent portable C SLP2 roles, Rust coordinator, matching 32-tick game state, loss/duplicate/reorder/forgery {stats:?}");
}
