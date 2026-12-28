use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::Write,
    net::SocketAddr,
    os::unix::fs::{symlink, DirBuilderExt, OpenOptionsExt, PermissionsExt},
    path::{Path, PathBuf},
    process::{Command, Output},
};
use summerlink_directory::{
    hex,
    pair::{build_stadium_rematch, build_stadium_room, verify_stadium_room, WifiFields},
    private_lan::PrivateSubnet,
    region::{Region, STADIUM_ROOM_MS},
    sign, unhex,
};
struct Scratch(PathBuf);
impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
fn private(path: &Path, s: &str) {
    let mut f = OpenOptions::new()
        .create_new(true)
        .write(true)
        .mode(0o600)
        .open(path)
        .unwrap();
    f.write_all(s.as_bytes()).unwrap();
}
fn prepare(endpoint: &str, wifi: [&Path; 2], out: &Path) -> Output {
    Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
        .args(["prepare-stadium-room", endpoint])
        .args(wifi)
        .arg(out)
        .output()
        .unwrap()
}
fn check(dir: &Path) -> Output {
    Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
        .arg("check-stadium-room")
        .arg(dir)
        .output()
        .unwrap()
}
const ENDPOINT: &str = "192.168.5.1:5000";
#[test]
fn new_owner_bundle_provisions_exact_private_stadium_room_and_real_firmware_parser() {
    let dir = std::env::temp_dir().join(format!("summerlink-stadium-room-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let work = Scratch(dir);
    let w0 = work.0.join("wifi0.local");
    let w1 = work.0.join("wifi1.local");
    private(&w0, "network zero\nfixture passphrase zero\n\n");
    private(&w1, "network one\nfixture passphrase one\n42465\n");
    let out = work.0.join("match");
    for e in [
        "0.0.0.0:5000",
        "127.0.0.1:5000",
        "8.8.8.8:5000",
        "192.168.5.1:80",
        "[::1]:5000",
    ] {
        assert!(!prepare(e, [&w0, &w1], &out).status.success() && !out.exists());
    }
    let public = work.0.join("public");
    DirBuilder::new().mode(0o755).create(&public).unwrap();
    assert!(!prepare(ENDPOINT, [&w0, &w1], &public.join("match"))
        .status
        .success());
    fs::set_permissions(&w0, fs::Permissions::from_mode(0o644)).unwrap();
    assert!(!prepare(ENDPOINT, [&w0, &w1], &out).status.success() && !out.exists());
    fs::set_permissions(&w0, fs::Permissions::from_mode(0o600)).unwrap();
    let link = work.0.join("link.local");
    symlink(&w0, &link).unwrap();
    assert!(!prepare(ENDPOINT, [&link, &w1], &out).status.success() && !out.exists());
    let partial = work.0.join("interrupted");
    let limited = Command::new("sh")
        .args([
            "-c",
            "ulimit -f 0; exec \"$@\"",
            "sh",
            env!("CARGO_BIN_EXE_summerlink-directory"),
            "prepare-stadium-room",
            ENDPOINT,
        ])
        .args([&w0, &w1, &partial])
        .output()
        .unwrap();
    assert!(
        !limited.status.success()
            && !partial.join("READY").exists()
            && !check(&partial).status.success()
    );
    let ok = prepare(ENDPOINT, [&w0, &w1], &out);
    assert!(ok.status.success() && ok.stdout.is_empty() && ok.stderr.is_empty());
    for name in ["", "region", "player-0", "player-1"] {
        assert_eq!(
            fs::metadata(out.join(name)).unwrap().permissions().mode() & 0o777,
            0o700
        );
    }
    for name in [
        "READY",
        "region/rooms.local",
        "player-0/role.local",
        "player-1/role.local",
        "player-0/uart.local",
        "player-1/uart.local",
    ] {
        assert_eq!(
            fs::metadata(out.join(name)).unwrap().permissions().mode() & 0o777,
            0o600
        );
    }
    let region = fs::read_to_string(out.join("region/rooms.local")).unwrap();
    let a = fs::read_to_string(out.join("player-0/uart.local")).unwrap();
    let b = fs::read_to_string(out.join("player-1/uart.local")).unwrap();
    let ready = fs::read_to_string(out.join("READY")).unwrap();
    let f: Vec<_> = a.lines().collect();
    let g: Vec<_> = b.lines().collect();
    let row: Vec<_> = region.split_whitespace().collect();
    assert_eq!(f.len(), 11);
    assert_eq!(g.len(), 11);
    assert_eq!(f[0], "STADIUM_RELAY");
    assert_eq!(g[0], "STADIUM_RELAY");
    assert_eq!(f[6], "0");
    assert_eq!(g[6], "1");
    assert_eq!(f[8], g[8]);
    assert_ne!(f[10], g[10]);
    assert_ne!(f[8], f[10]);
    assert_ne!(g[8], g[10]);
    assert!(!region.contains(f[8]) && !region.contains(f[2]) && !region.contains(g[2]));
    assert!(
        !ready.contains(f[8])
            && !ready.contains(f[10])
            && !ready.contains(g[10])
            && !ready.contains(f[2])
            && !ready.contains(g[2])
    );
    assert!(!a.ends_with("START\n") && !b.ends_with("START\n"));
    assert_eq!(
        [row[0], row[1], row[2], row[3], row[4]],
        ["stadium", f[9], f[7], f[10], g[10]]
    );
    let checked = check(&out);
    assert!(checked.status.success() && checked.stderr.is_empty());
    assert!(!String::from_utf8_lossy(&checked.stdout).contains(f[8]));
    assert!(!prepare(ENDPOINT, [&w0, &w1], &out).status.success());
    assert_eq!(
        fs::read_to_string(out.join("region/rooms.local")).unwrap(),
        region
    );
    let fresh = work.0.join("next-match");
    let rematch = |retired: bool, source: &Path, output: &Path| {
        let mut cmd = Command::new(env!("CARGO_BIN_EXE_summerlink-directory"));
        cmd.arg("prepare-stadium-rematch");
        if retired {
            cmd.arg("--retired");
        }
        cmd.arg(source).arg(output).output().unwrap()
    };
    assert!(!rematch(false, &out, &fresh).status.success() && !fresh.exists());
    assert!(!rematch(true, &out, &out.join("nested")).status.success());
    let next = rematch(true, &out, &fresh);
    assert!(next.status.success());
    assert!(String::from_utf8_lossy(&next.stdout).contains("old room not revoked"));
    assert!(check(&fresh).status.success());
    assert!(!rematch(true, &out, &fresh).status.success());
    assert_eq!(
        fs::read_to_string(out.join("region/rooms.local")).unwrap(),
        region
    );
    assert_eq!(
        fs::read_to_string(out.join("player-0/uart.local")).unwrap(),
        a
    );
    assert_eq!(
        fs::read_to_string(out.join("player-1/uart.local")).unwrap(),
        b
    );
    let other = fs::read_to_string(fresh.join("region/rooms.local")).unwrap();
    let other_row: Vec<_> = other.split_whitespace().collect();
    assert_ne!(row[1], other_row[1]);
    assert_ne!(row[2], other_row[2]);
    assert_ne!(row[3], other_row[3]);
    assert_ne!(row[4], other_row[4]);
    let other_uart = fs::read_to_string(fresh.join("player-0/uart.local")).unwrap();
    let newer: Vec<_> = other_uart.lines().collect();
    assert_eq!(&f[0..7], &newer[0..7]); // same local setup, fresh game identity
    let previous_keys = [row[3], row[4], f[8]];
    assert!([other_row[3], other_row[4], newer[8]]
        .iter()
        .all(|key| !previous_keys.contains(key)));
    assert!(!previous_keys
        .iter()
        .any(|key| String::from_utf8_lossy(&next.stdout).contains(key)));
    assert!(!other_uart.ends_with("START\n"));
    // A replacement-only region rejects every retired role even if the source address
    // and UDP port are unchanged. Neither a stale hello nor an old role key can admit.
    let mut replacement =
        Region::private_encrypted(PrivateSubnet::new(ENDPOINT.parse().unwrap(), 24).unwrap());
    assert!(replacement.provision_static_line(0, other.trim_end(), true));
    for role in 0..2 {
        let source: SocketAddr = format!("192.168.5.{}:42464", 10 + role).parse().unwrap();
        for room in [row[1], other_row[1]] {
            let retired = sign(
                &format!("SLR2 hello {room} {role} {}", hex(&[9; 16])),
                &unhex::<32>(row[3 + role]).unwrap(),
            );
            assert!(replacement
                .handle(0, source, retired.as_bytes(), || Some([8; 16]))
                .is_none());
        }
        let hello = sign(
            &format!("SLR2 hello {} {role} {}", other_row[1], hex(&[9; 16])),
            &unhex::<32>(other_row[3 + role]).unwrap(),
        );
        assert!(replacement
            .handle(0, source, hello.as_bytes(), || Some([8; 16]))
            .is_some());
    }
    fs::set_permissions(
        out.join("player-0/uart.local"),
        fs::Permissions::from_mode(0o644),
    )
    .unwrap();
    assert!(!check(&out).status.success());
    fs::set_permissions(
        out.join("player-0/uart.local"),
        fs::Permissions::from_mode(0o600),
    )
    .unwrap();
    let moved = out.join("player-0-original");
    fs::rename(out.join("player-0"), &moved).unwrap();
    symlink(&moved, out.join("player-0")).unwrap();
    assert!(!check(&out).status.success());
    fs::remove_file(out.join("player-0")).unwrap();
    fs::rename(&moved, out.join("player-0")).unwrap();
    assert!(check(&out).status.success());
    // Mixed-room file or modified game key is rejected before any activation.
    fs::write(
        out.join("player-1/uart.local"),
        fs::read_to_string(fresh.join("player-1/uart.local")).unwrap(),
    )
    .unwrap();
    assert!(!check(&out).status.success());
    fs::write(out.join("player-1/uart.local"), &b).unwrap();
    assert!(check(&out).status.success());
    // The exact owner-provisioned row goes through the service's shared parser.
    let bind: SocketAddr = ENDPOINT.parse().unwrap();
    let subnet = PrivateSubnet::new(bind, 24).unwrap();
    let mut r = Region::private_encrypted(subnet);
    assert!(!r.provision_static_line(0, region.trim_end(), false));
    assert!(r.provision_static_line(0, region.trim_end(), true));
    let keys = [unhex::<32>(row[3]).unwrap(), unhex::<32>(row[4]).unwrap()];
    let sources: [SocketAddr; 2] = [
        "192.168.5.10:42464".parse().unwrap(),
        "192.168.5.11:42465".parse().unwrap(),
    ];
    for role in 0..2 {
        let hello = sign(
            &format!(
                "SLR2 hello {} {role} {}",
                row[1],
                hex(&[role as u8 + 3; 16])
            ),
            &keys[role],
        );
        assert!(r
            .handle(0, sources[role], hello.as_bytes(), || Some(
                [role as u8 + 1; 16]
            ))
            .is_some());
        let proof = sign(
            &format!(
                "SLR2 proof {} {role} {}",
                row[1],
                hex(&[role as u8 + 1; 16])
            ),
            &keys[role],
        );
        assert!(r
            .handle(1, sources[role], proof.as_bytes(), || None)
            .is_some());
    }
    // The exact generated credentials stop working at the absolute room lease.
    let late = sign(
        &format!("SLR2 hello {} 0 {}", row[1], hex(&[3; 16])),
        &keys[0],
    );
    assert!(r
        .handle(STADIUM_ROOM_MS, sources[0], late.as_bytes(), || Some(
            [7; 16]
        ))
        .is_none());
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let bin = work.0.join("pair-auth");
    assert!(Command::new("cc")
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
            "src/relay.c",
            "src/remote.c",
            "src/crypto_gcm_openssl.c",
            "tests/crypto_openssl.c",
            "server/tests/pair_auth.c",
            "-lcrypto",
            "-o"
        ])
        .arg(&bin)
        .status()
        .unwrap()
        .success());
    let proof = Command::new(bin)
        .arg(out.join("player-0/uart.local"))
        .arg(out.join("player-1/uart.local"))
        .arg("stadium")
        .output()
        .unwrap();
    assert!(proof.status.success());
    assert!(String::from_utf8_lossy(&proof.stdout)
        .contains("explicit START gate, private SLR2 roles and separate SLE1 auth: PASS"));
    assert!(proof.stderr.is_empty());
    let proof = Command::new(work.0.join("pair-auth"))
        .arg(fresh.join("player-0/uart.local"))
        .arg(fresh.join("player-1/uart.local"))
        .arg("stadium")
        .output()
        .unwrap();
    assert!(proof.status.success() && proof.stderr.is_empty());
    let proof = Command::new(work.0.join("pair-auth"))
        .arg(out.join("player-0/uart.local"))
        .arg(out.join("player-1/uart.local"))
        .arg("stadium")
        .arg(fresh.join("player-0/uart.local"))
        .arg(fresh.join("player-1/uart.local"))
        .output()
        .unwrap();
    assert!(proof.status.success() && proof.stderr.is_empty());
    assert!(String::from_utf8_lossy(&proof.stdout)
        .contains("retired encrypted packets and mixed session rejected"));
}
#[test]
fn entropy_failure_and_mutation_are_fail_closed() {
    let wifi = || {
        [
            WifiFields::parse("ssid\npassword\n\n").unwrap(),
            WifiFields::parse("ssid\npassword\n\n").unwrap(),
        ]
    };
    let bind = ENDPOINT.parse().unwrap();
    let k = |n: u8| std::array::from_fn(|i| n + i as u8);
    assert!(build_stadium_room(bind, wifi(), || Some(k(1))).is_err());
    let mut keys = [k(1), k(2), k(3), k(1)].into_iter();
    assert!(build_stadium_room(bind, wifi(), || keys.next()).is_err());
    let mut keys = [k(1), k(2), k(3), k(4)].into_iter();
    let mut b = build_stadium_room(bind, wifi(), || keys.next()).unwrap();
    assert!(verify_stadium_room(&b).is_ok());
    for draws in [
        [k(1), k(5), k(6), k(7)], // old identity
        [k(5), k(2), k(6), k(7)], // old role
        [k(5), k(6), k(4), k(7)], // old game key used as role
        [k(5), k(6), k(7), k(3)], // old role used as game
    ] {
        let mut draws = draws.into_iter();
        assert!(build_stadium_rematch(&b, || draws.next()).is_err());
    }
    let mut draws = [k(5), k(6), k(7), k(8)].into_iter();
    assert!(build_stadium_rematch(&b, || draws.next()).is_ok());
    b.ready.push_str("START\n");
    assert!(verify_stadium_room(&b).is_err());
    assert!(build_stadium_rematch(&b, || panic!("must validate first")).is_err());
}
