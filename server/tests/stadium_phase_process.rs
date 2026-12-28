use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::Write,
    net::UdpSocket,
    os::unix::fs::{DirBuilderExt, OpenOptionsExt},
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
};
use summerlink_directory::hex;
struct Scratch(PathBuf);
impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
struct Region(Child);
impl Drop for Region {
    fn drop(&mut self) {
        let _ = self.0.kill();
        let _ = self.0.wait();
    }
}
fn private(path: &Path, bytes: &[u8]) {
    let mut f = OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(path)
        .unwrap();
    f.write_all(bytes).unwrap();
}
#[test]
fn final_menu_window_loss_recovers_over_encrypted_regional_service() {
    let dir = std::env::temp_dir().join(format!("summerlink-phase-race-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let work = Scratch(dir);
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let peer = work.0.join("peer");
    let cc = Command::new("cc")
        .current_dir(root)
        .args([
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-pedantic",
            "-O2",
            "-DSL_PHASE_RACE_TEST",
            "-Isrc",
            "-Itests",
            "-Iadapters/pokemon-stadium",
            "adapters/pokemon-stadium/emulator_link.c",
            "src/stadium_bridge.c",
            "src/remote.c",
            "src/relay.c",
            "src/crypto_gcm_openssl.c",
            "src/summerlink.c",
            "src/session.c",
            "src/auth.c",
            "src/provision.c",
            "tests/crypto_openssl.c",
            "tests/stadium_phase_link_test.c",
            "-lcrypto",
            "-o",
        ])
        .arg(&peer)
        .status()
        .unwrap();
    assert!(cc.success());
    for fast in 0..2 {
        let sockets: Vec<_> = (0..3)
            .map(|_| UdpSocket::bind("127.0.0.1:0").unwrap())
            .collect();
        let ports: Vec<_> = sockets
            .iter()
            .map(|s| s.local_addr().unwrap().port())
            .collect();
        drop(sockets);
        let bind = format!("127.0.0.1:{}", ports[0]);
        let sid: u64 = 0x123456789abcdef0 + fast;
        let session = format!("{sid:016x}");
        let room = format!("phase-{fast}");
        let keys: [[u8; 32]; 2] =
            std::array::from_fn(|r| std::array::from_fn(|i| (i + 50 + r * 32) as u8));
        let config = work.0.join(format!("room-{fast}"));
        private(
            &config,
            format!(
                "stadium {room} {session} {} {}\n",
                hex(&keys[0]),
                hex(&keys[1])
            )
            .as_bytes(),
        );
        let game = work.0.join(format!("game-{fast}"));
        let mut game_bytes = sid.to_be_bytes().to_vec();
        game_bytes.extend(1u8..=32);
        private(&game, &game_bytes);
        let creds: Vec<_> = (0..2)
            .map(|r| {
                let p = work.0.join(format!("role-{fast}-{r}"));
                private(
                    &p,
                    format!(
                        "SLB3 credentials {room} {session} {bind} {r} {}\n",
                        hex(&keys[r])
                    )
                    .as_bytes(),
                );
                p
            })
            .collect();
        let _region = Region(
            Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
                .args(["region-encrypted", &bind])
                .arg(&config)
                .stdin(Stdio::null())
                .stdout(Stdio::null())
                .spawn()
                .unwrap(),
        );
        let spawn = |role: usize| {
            Command::new(&peer)
                .args([
                    role.to_string(),
                    fast.to_string(),
                    ports[role + 1].to_string(),
                    ports[0].to_string(),
                ])
                .arg(&game)
                .arg(&creds[role])
                .stdout(Stdio::piped())
                .spawn()
                .unwrap()
        };
        let p0 = spawn(0);
        let p1 = spawn(1);
        for result in [
            p0.wait_with_output().unwrap(),
            p1.wait_with_output().unwrap(),
        ] {
            assert!(
                result.status.success(),
                "{}",
                String::from_utf8_lossy(&result.stdout)
            );
            println!("{}", String::from_utf8_lossy(&result.stdout));
        }
    }
}
