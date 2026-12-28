use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::{Read, Write},
    net::UdpSocket,
    os::unix::fs::{DirBuilderExt, OpenOptionsExt},
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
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
fn run(dir: &Path, game: &Path, corrupt: bool) {
    let bin = env!("CARGO_BIN_EXE_summerlink-party");
    let sockets: Vec<_> = (0..5)
        .map(|_| UdpSocket::bind("127.0.0.1:0").unwrap())
        .collect();
    let endpoints: Vec<_> = sockets
        .iter()
        .map(|s| s.local_addr().unwrap().to_string())
        .collect();
    drop(sockets);
    let sid = if corrupt { 0x72311414 } else { 0x17a13214 };
    let ports = [2, 3, 0, 1];
    let mut conf = format!("SLP1 {sid:016x} 32\n");
    for r in 0..4 {
        let key: [u8; 32] =
            std::array::from_fn(|n| (n + 1 + r * 32 + usize::from(corrupt) * 16) as u8);
        conf += &format!("{} {} {}\n", endpoints[r + 1], ports[r], hex(&key));
        private(
            &dir.join(format!("role{r}.local")),
            &format!("SLP1 {sid:016x} 32 {r} {} 0f {}\n", ports[r], hex(&key)),
        );
    }
    let config = dir.join("host.local");
    private(&config, &conf);
    let mut games: Vec<_> = (0..4)
        .map(|r| {
            Process(
                Command::new(game)
                    .args([
                        ports[r].to_string(),
                        if corrupt && r == 1 {
                            "corrupt"
                        } else {
                            "normal"
                        }
                        .into(),
                    ])
                    .stdin(Stdio::piped())
                    .stdout(Stdio::piped())
                    .stderr(Stdio::piped())
                    .spawn()
                    .unwrap(),
            )
        })
        .collect();
    let mut host = Process(
        Command::new(bin)
            .args(["host", &endpoints[0]])
            .arg(config)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .unwrap(),
    );
    thread::sleep(Duration::from_millis(50));
    let mut peers: Vec<_> = games
        .iter_mut()
        .enumerate()
        .map(|(r, g)| {
            Process(
                Command::new(bin)
                    .args(["native-peer", &endpoints[r + 1], &endpoints[0]])
                    .arg(dir.join(format!("role{r}.local")))
                    .stdin(Stdio::from(g.0.stdout.take().unwrap()))
                    .stdout(Stdio::from(g.0.stdin.take().unwrap()))
                    .stderr(Stdio::piped())
                    .spawn()
                    .unwrap(),
            )
        })
        .collect();
    let deadline = Instant::now() + Duration::from_secs(20);
    loop {
        if host.0.try_wait().unwrap().is_some()
            && peers.iter_mut().all(|p| p.0.try_wait().unwrap().is_some())
            && games.iter_mut().all(|p| p.0.try_wait().unwrap().is_some())
        {
            break;
        }
        assert!(Instant::now() < deadline, "receipt fixture timeout");
        thread::sleep(Duration::from_millis(20));
    }
    let stderr = |p: &mut Process| {
        let mut out = String::new();
        p.0.stderr.take().unwrap().read_to_string(&mut out).unwrap();
        out
    };
    let mut summary = String::new();
    host.0
        .stdout
        .take()
        .unwrap()
        .read_to_string(&mut summary)
        .unwrap();
    let status = host.0.wait().unwrap();
    if corrupt {
        assert!(!status.success() && summary.is_empty());
        assert!(stderr(&mut host).contains("terminal failure"));
        assert!(!peers[1].0.wait().unwrap().success());
        assert!(stderr(&mut peers[1]).contains("native game state mismatch"));
        return;
    }
    assert!(status.success() && summary.contains("32 complete ticks"));
    let states: Vec<_> = peers
        .iter_mut()
        .map(|p| {
            assert!(p.0.wait().unwrap().success());
            stderr(p).split("digest ").nth(1).unwrap().trim().to_owned()
        })
        .collect();
    assert!(states.iter().all(|x| x == &states[0]));
    for g in &mut games {
        assert!(g.0.wait().unwrap().success());
        assert!(stderr(g).contains("32 confirmed state receipts"));
    }
    eprintln!(
        "Four independent portable C cartridge consumers, each 32 authenticated state receipts: {}",
        states[0]
    );
}
#[test]
fn native_peer_receipt_gate_is_authenticated_and_fail_closed() {
    let dir = std::env::temp_dir().join(format!("summerlink-party-native-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let work = Scratch(dir);
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let game = work.0.join("game");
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
            "server/tests/party_native_fixture.c",
            "-o"
        ])
        .arg(&game)
        .status()
        .unwrap()
        .success());
    for corrupt in [false, true] {
        let case = work.0.join(if corrupt { "corrupt" } else { "normal" });
        DirBuilder::new().mode(0o700).create(&case).unwrap();
        run(&case, &game, corrupt);
    }
}
