use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::Write,
    net::{SocketAddr, UdpSocket},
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
fn reserve() -> UdpSocket {
    UdpSocket::bind("127.0.0.1:0").unwrap()
}
fn run(work: &Path, count: usize, ports: &[usize], encrypted: bool) {
    let profile = if encrypted { "SLP2" } else { "SLP1" };
    const TICKS: u32 = 32;
    let bin = env!("CARGO_BIN_EXE_summerlink-party");
    let host_socket = reserve();
    let hub = host_socket.local_addr().unwrap();
    let peers: Vec<_> = (0..count).map(|_| reserve()).collect();
    let peer_addrs: Vec<_> = peers.iter().map(|s| s.local_addr().unwrap()).collect();
    let proxies: Vec<_> = (0..count).map(|_| reserve()).collect();
    let proxy_addrs: Vec<_> = proxies.iter().map(|s| s.local_addr().unwrap()).collect();
    let mask = ports.iter().fold(0u8, |m, p| m | (1 << p));
    let sid = 0x1234000000000000u64 + count as u64 + (if encrypted { 8 } else { 0 });
    let mut conf = format!("{profile} {sid:016x} {TICKS}\n");
    let keys: Vec<[u8; 32]> = (0..count)
        .map(|r| std::array::from_fn(|i| (count * 16 + r * 32 + i + 1) as u8))
        .collect();
    for r in 0..count {
        conf += &format!("{} {} {}\n", proxy_addrs[r], ports[r], hex(&keys[r]));
        private(
            &work.join(format!("role-{profile}-{count}-{r}.local")),
            &format!(
                "{profile} {sid:016x} {TICKS} {r} {} {mask:02x} {}\n",
                ports[r],
                hex(&keys[r])
            ),
        );
    }
    let cfg = work.join(format!("host-{profile}-{count}.local"));
    private(&cfg, &conf);
    drop(host_socket);
    drop(peers);
    assert!(!Command::new(bin)
        .args([
            if encrypted { "host" } else { "host-encrypted" },
            &hub.to_string()
        ])
        .arg(&cfg)
        .output()
        .unwrap()
        .status
        .success());
    let mut h = Process(
        Command::new(bin)
            .args([
                if encrypted { "host-encrypted" } else { "host" },
                &hub.to_string(),
            ])
            .arg(cfg)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .unwrap(),
    );
    let stop = Arc::new(AtomicBool::new(false));
    let mut workers = Vec::new();
    for (r, s) in proxies.into_iter().enumerate() {
        let end = stop.clone();
        let peer = peer_addrs[r];
        workers.push(thread::spawn(move || {
            s.set_read_timeout(Some(Duration::from_millis(5))).unwrap();
            let mut buffer = [0; 512];
            let mut counters = [0usize; 2];
            let mut delayed: [Option<(Vec<u8>, SocketAddr)>; 2] = [None, None];
            let mut lost = 0;
            let mut duplicate = 0;
            let mut reordered = 0;
            let mut tampered = 0;
            while !end.load(Ordering::Relaxed) {
                let Ok((n, src)) = s.recv_from(&mut buffer) else {
                    continue;
                };
                let (dir, dest) = if src == hub {
                    (0, peer)
                } else if src == peer {
                    (1, hub)
                } else {
                    continue;
                };
                counters[dir] += 1;
                let k = counters[dir];
                if (k + r) % 11 == 1 {
                    lost += 1;
                    continue;
                }
                if (k + r) % 7 == 2 && delayed[dir].is_none() {
                    delayed[dir] = Some((buffer[..n].to_vec(), dest));
                    continue;
                }
                if encrypted {
                    assert!(buffer[..n].starts_with(b"SLP2"));
                    if !buffer[..n].starts_with(b"SLP2 ") && n > 42 && k % 9 == 0 {
                        let mut forged = buffer[..n].to_vec();
                        forged[n - 1] ^= 1;
                        s.send_to(&forged, dest).unwrap();
                        tampered += 1;
                    }
                }
                s.send_to(&buffer[..n], dest).unwrap();
                if let Some((old, where_to)) = delayed[dir].take() {
                    s.send_to(&old, where_to).unwrap();
                    reordered += 1;
                }
                if (k + r) % 5 == 3 {
                    s.send_to(&buffer[..n], dest).unwrap();
                    duplicate += 1;
                }
            }
            (lost, duplicate, reordered, tampered)
        }));
    }
    let mut clients: Vec<_> = (0..count)
        .map(|r| {
            Process(
                Command::new(bin)
                    .args([
                        if encrypted { "peer-encrypted" } else { "peer" },
                        &peer_addrs[r].to_string(),
                        &proxy_addrs[r].to_string(),
                    ])
                    .arg(work.join(format!("role-{profile}-{count}-{r}.local")))
                    .stdout(Stdio::piped())
                    .stderr(Stdio::piped())
                    .spawn()
                    .unwrap(),
            )
        })
        .collect();
    let deadline = Instant::now() + Duration::from_secs(25);
    loop {
        if h.0.try_wait().unwrap().is_some()
            && clients
                .iter_mut()
                .all(|c| c.0.try_wait().unwrap().is_some())
        {
            break;
        }
        assert!(Instant::now() < deadline, "party fixture timed out");
        thread::sleep(Duration::from_millis(25));
    }
    stop.store(true, Ordering::Relaxed);
    let mut stats = (0, 0, 0, 0);
    for w in workers {
        let s = w.join().unwrap();
        stats.0 += s.0;
        stats.1 += s.1;
        stats.2 += s.2;
        stats.3 += s.3;
    }
    assert!(stats.0 > 0 && stats.1 > 0 && stats.2 > 0);
    assert_eq!(stats.3 > 0, encrypted);
    use std::io::Read;
    let output = |p: &mut Process| {
        let mut o = String::new();
        let mut e = String::new();
        p.0.stdout.take().unwrap().read_to_string(&mut o).unwrap();
        p.0.stderr.take().unwrap().read_to_string(&mut e).unwrap();
        assert!(p.0.wait().unwrap().success(), "{e}");
        o
    };
    assert!(output(&mut h).contains("32 complete ticks, all acknowledgements received"));
    let results: Vec<_> = clients.iter_mut().map(output).collect();
    let parsed: Vec<_> = results
        .iter()
        .map(|o| {
            o.split("digest ")
                .nth(1)
                .unwrap()
                .split_whitespace()
                .collect::<Vec<_>>()
        })
        .collect();
    assert!(parsed
        .iter()
        .all(|v| v.len() == 3 && v[0].len() == 64 && v == &parsed[0] && v[1] == "state"));
    // Independent portable C state consumer, suitable for future cartridge
    // integration, confirms the actual positions, points and completed tick.
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let cbin = work.join(format!("party-game-{profile}-{count}"));
    assert!(Command::new("cc")
        .current_dir(root)
        .args([
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-pedantic",
            "-Isrc",
            "src/party_game.c",
            "server/tests/party_game_fixture.c",
            "-o"
        ])
        .arg(&cbin)
        .status()
        .unwrap()
        .success());
    let c = Command::new(cbin)
        .args([mask.to_string(), TICKS.to_string()])
        .output()
        .unwrap();
    assert!(c.status.success());
    assert_eq!(String::from_utf8(c.stdout).unwrap().trim(), parsed[0][2]);
    eprintln!("{count} separate peers: 32 ticks, digest {}, C/Rust game state {}, drops {}, duplicates {}, reordered {}, forged {}",parsed[0][0],parsed[0][2],stats.0,stats.1,stats.2,stats.3);
}
#[test]
fn two_three_and_four_independent_udp_peers_converge_under_faults() {
    let dir = std::env::temp_dir().join(format!("summerlink-party-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let work = Scratch(dir);
    run(&work.0, 4, &[2, 0, 3, 1], false);
    run(&work.0, 3, &[2, 0, 3], false);
    run(&work.0, 2, &[3, 1], false);
    run(&work.0, 4, &[2, 0, 3, 1], true);
}
