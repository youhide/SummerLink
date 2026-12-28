use std::{
    fs::{self, DirBuilder, File, OpenOptions},
    io::{Read, Write},
    os::unix::fs::{symlink, DirBuilderExt, OpenOptionsExt, PermissionsExt},
    path::{Path, PathBuf},
    process::{Command, Output},
};
use summerlink_directory::{broker::Broker, hex, private_lan::PrivateSubnet, region::Region};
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
fn run(args: &[&Path]) -> Output {
    Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
        .arg("provision-pair")
        .args(args)
        .output()
        .unwrap()
}
fn random() -> Option<[u8; 32]> {
    let mut key = [0; 32];
    File::open("/dev/urandom").ok()?.read_exact(&mut key).ok()?;
    Some(key)
}
#[test]
fn generated_private_pair_is_consumed_by_real_firmware_parser_and_game_auth() {
    let dir = std::env::temp_dir().join(format!("summerlink-pair-test-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&dir).unwrap();
    let scratch = Scratch(dir);
    // Real broker generation with a synthetic verified-subnet policy; no NIC.
    let subnet = PrivateSubnet::new("192.168.5.10:46001".parse().unwrap(), 24).unwrap();
    let mut region = Region::private_lan(subnet);
    let mut broker = Broker::default();
    let created = broker.create(0, &mut region, random).unwrap();
    let joined = broker
        .join(1, &mut region, &created.room, created.invite)
        .unwrap();
    let host = scratch.0.join("host.local");
    let guest = scratch.0.join("guest.local");
    private(
        &host,
        &format!(
            "SLB1 credentials {} {:016x} {} 0 {}\n",
            created.room,
            created.session,
            subnet.bind(),
            hex(&created.host_key)
        ),
    );
    private(
        &guest,
        &format!(
            "SLB1 credentials {} {:016x} {} 1 {}\n",
            joined.room,
            joined.session,
            subnet.bind(),
            hex(&joined.guest_key)
        ),
    );
    let wifi0 = scratch.0.join("wifi0.local");
    let wifi1 = scratch.0.join("wifi1.local");
    private(&wifi0, "fixture network zero\nfixture passphrase zero\n\n");
    private(
        &wifi1,
        "fixture network one\nfixture passphrase one\n42465\n",
    );
    let out0 = scratch.0.join("uart0.local");
    let out1 = scratch.0.join("uart1.local");
    // A reserved second output must not overwrite or leave the first.
    private(&out1, "keep");
    let rejected = run(&[&host, &guest, &wifi0, &wifi1, &out0, &out1]);
    assert!(!rejected.status.success() && !out0.exists());
    assert_eq!(fs::read_to_string(&out1).unwrap(), "keep");
    fs::remove_file(&out1).unwrap();
    // No publicly readable input or symbolic link accepted.
    fs::set_permissions(&wifi0, fs::Permissions::from_mode(0o644)).unwrap();
    assert!(
        !run(&[&host, &guest, &wifi0, &wifi1, &out0, &out1])
            .status
            .success()
            && !out0.exists()
    );
    fs::set_permissions(&wifi0, fs::Permissions::from_mode(0o600)).unwrap();
    let link = scratch.0.join("link.local");
    symlink(&host, &link).unwrap();
    assert!(
        !run(&[&link, &guest, &wifi0, &wifi1, &out0, &out1])
            .status
            .success()
            && !out0.exists()
    );
    // Wrong output directory permissions also fail before writing.
    let public = scratch.0.join("public");
    DirBuilder::new().mode(0o755).create(&public).unwrap();
    assert!(
        !run(&[
            &host,
            &guest,
            &wifi0,
            &wifi1,
            &public.join("out.local"),
            &out1
        ])
        .status
        .success()
            && !out1.exists()
    );
    // Reproduce interrupted writes with a zero OS file-size limit. The
    // process may terminate via SIGXFSZ; neither public final path may exist.
    let limited = Command::new("sh")
        .args([
            "-c",
            "ulimit -f 0; exec \"$@\"",
            "sh",
            env!("CARGO_BIN_EXE_summerlink-directory"),
            "provision-pair",
        ])
        .args([&host, &guest, &wifi0, &wifi1, &out0, &out1])
        .output()
        .unwrap();
    assert!(!limited.status.success());
    assert!(!out0.exists() && !out1.exists());
    // Role files may be supplied in either order; output is always role order.
    let accepted = run(&[&guest, &host, &wifi0, &wifi1, &out0, &out1]);
    assert!(accepted.status.success() && accepted.stdout.is_empty() && accepted.stderr.is_empty());
    for p in [&out0, &out1] {
        assert_eq!(fs::metadata(p).unwrap().permissions().mode() & 0o777, 0o600);
    }
    let a = fs::read_to_string(&out0).unwrap();
    let b = fs::read_to_string(&out1).unwrap();
    let f: Vec<_> = a.lines().collect();
    let g: Vec<_> = b.lines().collect();
    assert!(f[8] == g[8]);
    assert!(f[8] != f[10]);
    assert!(g[8] != g[10]);
    assert!(f[10] != g[10]);
    assert!(f[10] == hex(&created.host_key));
    assert!(g[10] == hex(&joined.guest_key));
    assert!(!a.ends_with("START\n") && !b.ends_with("START\n"));
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let binary = scratch.0.join("pair-auth");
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
        .arg(&binary)
        .status()
        .unwrap()
        .success());
    let proof = Command::new(&binary).args([&out0, &out1]).output().unwrap();
    assert!(proof.status.success());
    assert_eq!(String::from_utf8(proof.stdout).unwrap(),"generated role pair: firmware parser, explicit START gate, independent SLR1 keys and mutual SLN3 auth: PASS\n");
    assert!(proof.stderr.is_empty());
    let direct0 = scratch.0.join("direct0.local");
    let direct1 = scratch.0.join("direct1.local");
    private(
        &direct0,
        "fixture network zero\nfixture passphrase zero\n\n192.168.5.10\n",
    );
    private(
        &direct1,
        "fixture network one\nfixture passphrase one\n42465\n192.168.5.11\n",
    );
    let dout0 = scratch.0.join("direct-uart0.local");
    let dout1 = scratch.0.join("direct-uart1.local");
    let direct_run = |session: &str| {
        Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
            .args(["provision-direct-pair", session])
            .args([&direct0, &direct1, &dout0, &dout1])
            .output()
            .unwrap()
    };
    assert!(!direct_run("0000000000000000").status.success());
    assert!(!dout0.exists() && !dout1.exists());
    private(&dout1, "preserve");
    assert!(!direct_run("1a2b3c4d5e6f7890").status.success() && !dout0.exists());
    assert_eq!(fs::read_to_string(&dout1).unwrap(), "preserve");
    fs::remove_file(&dout1).unwrap();
    let ok = direct_run("1a2b3c4d5e6f7890");
    assert!(ok.status.success() && ok.stdout.is_empty() && ok.stderr.is_empty());
    for p in [&dout0, &dout1] {
        assert_eq!(fs::metadata(p).unwrap().permissions().mode() & 0o777, 0o600);
        let fields = fs::read_to_string(p).unwrap();
        assert_eq!(fields.lines().count(), 8);
        assert!(!fields.ends_with("START\n"));
    }
    let proof = Command::new(&binary)
        .args([&dout0, &dout1])
        .arg("direct")
        .output()
        .unwrap();
    assert!(proof.status.success());
    assert_eq!(String::from_utf8(proof.stdout).unwrap(),"generated direct pair: firmware parser, explicit START gate, complementary peers and mutual SLN3 auth: PASS\n");
    assert!(proof.stderr.is_empty());
    let enc0 = scratch.0.join("enc0.local");
    let enc1 = scratch.0.join("enc1.local");
    private(
        &enc0,
        &fs::read_to_string(&host)
            .unwrap()
            .replacen("SLB1", "SLB2", 1),
    );
    private(
        &enc1,
        &fs::read_to_string(&guest)
            .unwrap()
            .replacen("SLB1", "SLB2", 1),
    );
    let eout0 = scratch.0.join("enc-uart0.local");
    let eout1 = scratch.0.join("enc-uart1.local");
    assert!(
        !run(&[&enc0, &guest, &wifi0, &wifi1, &eout0, &eout1])
            .status
            .success()
            && !eout0.exists()
            && !eout1.exists()
    );
    let result = run(&[&enc0, &enc1, &wifi0, &wifi1, &eout0, &eout1]);
    assert!(result.status.success() && result.stdout.is_empty() && result.stderr.is_empty());
    for p in [&eout0, &eout1] {
        let fields = fs::read_to_string(p).unwrap();
        assert!(fields.starts_with("RELAY_ENCRYPTED\n") && !fields.ends_with("START\n"));
        assert_eq!(fs::metadata(p).unwrap().permissions().mode() & 0o777, 0o600);
    }
    let proof = Command::new(&binary)
        .args([&eout0, &eout1])
        .arg("encrypted")
        .output()
        .unwrap();
    assert!(proof.status.success());
    assert_eq!(String::from_utf8(proof.stdout).unwrap(),"generated encrypted pair: firmware parser, explicit START gate, private SLR2 roles and SLE1 auth: PASS\n");
    assert!(proof.stderr.is_empty());
    let stadium0 = scratch.0.join("stadium-role0.local");
    let stadium1 = scratch.0.join("stadium-role1.local");
    private(
        &stadium0,
        &fs::read_to_string(&host)
            .unwrap()
            .replacen("SLB1", "SLB3", 1),
    );
    private(
        &stadium1,
        &fs::read_to_string(&guest)
            .unwrap()
            .replacen("SLB1", "SLB3", 1),
    );
    let sout0 = scratch.0.join("stadium-uart0.local");
    let sout1 = scratch.0.join("stadium-uart1.local");
    let mixed = run(&[&stadium0, &enc1, &wifi0, &wifi1, &sout0, &sout1]);
    assert!(!mixed.status.success() && !sout0.exists() && !sout1.exists());
    let generated = run(&[&stadium0, &stadium1, &wifi0, &wifi1, &sout0, &sout1]);
    assert!(
        generated.status.success() && generated.stdout.is_empty() && generated.stderr.is_empty()
    );
    for p in [&sout0, &sout1] {
        let fields = fs::read_to_string(p).unwrap();
        assert!(fields.starts_with("STADIUM_RELAY\n") && !fields.ends_with("START\n"));
        assert_eq!(fs::metadata(p).unwrap().permissions().mode() & 0o777, 0o600);
    }
    let proof = Command::new(&binary)
        .args([&sout0, &sout1])
        .arg("stadium")
        .output()
        .unwrap();
    assert!(proof.status.success() && proof.stderr.is_empty());
    assert_eq!(String::from_utf8(proof.stdout).unwrap(),"generated Stadium relay pair: firmware parser, explicit START gate, private SLR2 roles and separate SLE1 auth: PASS\n");
    // Repeating with fresh output paths produces a new independent game key.
    let repeat0 = scratch.0.join("repeat0.local");
    let repeat1 = scratch.0.join("repeat1.local");
    assert!(run(&[&host, &guest, &wifi0, &wifi1, &repeat0, &repeat1])
        .status
        .success());
    assert!(
        fs::read_to_string(&repeat0)
            .unwrap()
            .lines()
            .nth(8)
            .unwrap()
            != f[8]
    );
}
