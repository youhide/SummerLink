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
fn key(role: usize) -> [u8; 32] {
    std::array::from_fn(|i| (i + 101 + role * 32) as u8)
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
    let session = "1a2b3c4d5e6f7890";
    let room = "stadium-room";
    let config = scratch.0.join("room.local");
    private(
        &config,
        &format!(
            "stadium {room} {session} {} {}\n",
            hex(&key(0)),
            hex(&key(1))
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
    let mut peers = Vec::new();
    for role in 0..2 {
        let credential = scratch.0.join(format!("role{role}.local"));
        private(
            &credential,
            &format!(
                "SLB3 credentials {room} {session} {service} {role} {}\n",
                hex(&key(role))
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
