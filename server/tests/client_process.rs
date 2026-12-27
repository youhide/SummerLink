use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::Write,
    net::UdpSocket,
    os::unix::fs::{DirBuilderExt, OpenOptionsExt},
    path::{Path, PathBuf},
    process::{Child, Command, Output, Stdio},
    time::{Duration, Instant},
};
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
fn run_peer_path(native: bool) {
    let dir = std::env::temp_dir().join(format!(
        "summerlink-client-test-{}-{native}",
        std::process::id()
    ));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let scratch = Scratch(dir);
    let cfg = scratch.0.join("empty.local");
    private(&cfg, "");
    let mailbox = scratch.0.join("broker");
    DirBuilder::new().mode(0o700).create(&mailbox).unwrap();
    let mailbox = mailbox.to_str().unwrap();
    // Reserve all five ports simultaneously so no endpoint aliases another.
    let reserved: Vec<_> = (0..5)
        .map(|_| UdpSocket::bind("127.0.0.1:0").unwrap())
        .collect();
    let endpoints: Vec<_> = reserved.iter().map(|s| s.local_addr().unwrap()).collect();
    drop(reserved);
    let endpoint = endpoints[0].to_string();
    let _region = Proc(
        Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
            .args(["region-local", &endpoint, cfg.to_str().unwrap(), mailbox])
            .stdin(Stdio::null())
            .spawn()
            .unwrap(),
    );
    let deadline = Instant::now() + Duration::from_secs(3);
    while !Path::new(mailbox).join("service.active").exists() {
        assert!(Instant::now() < deadline);
        std::thread::sleep(Duration::from_millis(10));
    }
    let host = scratch.0.join("host.local");
    let guest = scratch.0.join("guest.local");
    let invite = scratch.0.join("invite.local");
    assert!(run(&[
        "create-room",
        mailbox,
        host.to_str().unwrap(),
        invite.to_str().unwrap()
    ])
    .status
    .success());
    assert!(run(&[
        "join-room",
        mailbox,
        invite.to_str().unwrap(),
        guest.to_str().unwrap()
    ])
    .status
    .success());
    // Session identifier is public metadata; admission keys stay in private files.
    let record = fs::read_to_string(&host).unwrap();
    let session = record.split_whitespace().nth(3).unwrap();
    let peers: Vec<_> = if native {
        Vec::new()
    } else {
        [&host, &guest]
            .iter()
            .enumerate()
            .map(|(role, path)| {
                Proc(
                    Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
                        .args([
                            "relay-peer",
                            path.to_str().unwrap(),
                            &endpoints[1 + role].to_string(),
                            &endpoints[3 + role].to_string(),
                        ])
                        .stdin(Stdio::null())
                        .stdout(Stdio::null())
                        .spawn()
                        .unwrap(),
                )
            })
            .collect()
    };
    // Build the existing C authentication implementation, not a Rust clone.
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let binary = scratch.0.join("game-peer");
    let mut compiler = Command::new("cc");
    if native {
        compiler.args(["-DSL_TEST_NATIVE_RELAY", "src/relay.c"]);
    }
    let status = compiler
        .current_dir(root)
        .args([
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-pedantic",
            "-O2",
            "-Isrc",
            "-Itests",
            "src/summerlink.c",
            "src/provision.c",
            "src/auth.c",
            "tests/crypto_openssl.c",
            "server/tests/relay_game_peer.c",
            "-lcrypto",
            "-o",
        ])
        .arg(&binary)
        .status()
        .unwrap();
    assert!(status.success());
    let mut games: Vec<_> = (0..2)
        .map(|role| {
            let mut game = Command::new(&binary);
            game.args([
                role.to_string(),
                endpoints[3 + role].port().to_string(),
                (if native {
                    endpoints[0]
                } else {
                    endpoints[1 + role]
                })
                .port()
                .to_string(),
                session.into(),
            ]);
            if native {
                game.arg([&host, &guest][role]);
            }
            Proc(game.stdout(Stdio::piped()).spawn().unwrap())
        })
        .collect();
    let deadline = Instant::now() + Duration::from_secs(15);
    loop {
        let statuses: Vec<_> = games.iter_mut().map(|g| g.0.try_wait().unwrap()).collect();
        if statuses.iter().all(Option::is_some) {
            assert!(statuses.iter().all(|s| s.unwrap().success()));
            for (role, g) in games.iter_mut().enumerate() {
                use std::io::Read;
                let mut output = String::new();
                g.0.stdout
                    .take()
                    .unwrap()
                    .read_to_string(&mut output)
                    .unwrap();
                assert!(output.starts_with(&format!("role {role}: 16 inputs verified,")));
                assert!(
                    output.contains("forged game tags")
                        && output.contains("inner replays rejected")
                );
            }
            break;
        }
        assert!(Instant::now() < deadline, "game peers timed out");
        std::thread::sleep(Duration::from_millis(20));
    }
    drop(peers);
}

#[test]
fn broker_credentials_admit_host_proxies_and_real_c_game_peers() {
    run_peer_path(false);
}
#[test]
fn broker_credentials_admit_native_c_relay_and_game_peers() {
    run_peer_path(true);
}
