use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::Write,
    os::unix::fs::{DirBuilderExt, OpenOptionsExt, PermissionsExt},
    path::{Path, PathBuf},
    process::Command,
};
struct Scratch(PathBuf);
impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
fn private(path: &Path, text: &str) {
    let mut f = OpenOptions::new()
        .create_new(true)
        .write(true)
        .mode(0o600)
        .open(path)
        .unwrap();
    f.write_all(text.as_bytes()).unwrap();
}
#[test]
fn owner_party_bundle_produces_independent_verified_uart_roles_without_start() {
    let work =
        std::env::temp_dir().join(format!("summerlink-party-provision-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&work).unwrap();
    let work = Scratch(work);
    for i in 0..4 {
        private(
            &work.0.join(format!("wifi-{i}")),
            &format!("network-{i}\nfixture passphrase {i}\n"),
        );
    }
    let meta = work.0.join("members");
    private(&meta,"192.168.40.2:42464 2 wifi-0\n192.168.40.3:42465 0 wifi-1\n192.168.40.4:42466 3 wifi-2\n192.168.40.5:42467 1 wifi-3\n");
    let bin = env!("CARGO_BIN_EXE_summerlink-party");
    let out = work.0.join("party");
    let prepare = |host: &str, out: &Path| {
        Command::new(bin)
            .args(["prepare-encrypted-room", host, "24"])
            .arg(&meta)
            .arg(out)
            .output()
            .unwrap()
    };
    assert!(!prepare("0.0.0.0:42464", &out).status.success() && !out.exists());
    let prepared = prepare("192.168.40.1:42464", &out);
    assert!(prepared.status.success());
    assert!(!prepare("192.168.40.1:42464", &out).status.success());
    let host = fs::read_to_string(out.join("region/host.local")).unwrap();
    let ready = fs::read_to_string(out.join("READY")).unwrap();
    assert!(host.starts_with("SLP2 ") && ready.starts_with("SUMMERLINK-PARTY-ROOM-1"));
    let rows: Vec<_> = host
        .lines()
        .skip(1)
        .map(|l| l.split_whitespace().collect::<Vec<_>>())
        .collect();
    assert_eq!(rows.len(), 4);
    let mut keys = std::collections::BTreeSet::new();
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
    let test = work.0.join("parse");
    assert!(Command::new("cc")
        .current_dir(root)
        .args([
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-pedantic",
            "-Isrc",
            "src/provision.c",
            "server/tests/party_provision_bundle.c",
            "-o"
        ])
        .arg(&test)
        .status()
        .unwrap()
        .success());
    let mut cmd = Command::new(test);
    for (i, row) in rows.iter().enumerate() {
        let path = out.join(format!("player-{i}/uart.local"));
        let text = fs::read_to_string(&path).unwrap();
        let lines: Vec<_> = text.lines().collect();
        assert_eq!(lines.len(), 11);
        assert_eq!(lines[0], "PARTY");
        assert!(!text.ends_with("START\n"));
        assert_eq!(lines[6], i.to_string());
        assert_eq!(lines[7], row[1]);
        assert_eq!(lines[10], row[2]);
        assert!(keys.insert(lines[10].to_owned()));
        assert!(
            !ready.contains(lines[10])
                && !host.contains(lines[2])
                && !String::from_utf8_lossy(&prepared.stdout).contains(lines[10])
        );
        assert_eq!(
            fs::metadata(&path).unwrap().permissions().mode() & 0o777,
            0o600
        );
        cmd.arg(path);
    }
    let parsed = cmd.output().unwrap();
    assert!(
        parsed.status.success()
            && String::from_utf8_lossy(&parsed.stdout).contains("explicit START only")
    );
    let next = work.0.join("new-party");
    assert!(prepare("192.168.40.1:42464", &next).status.success());
    let new = fs::read_to_string(next.join("region/host.local")).unwrap();
    assert_ne!(new.lines().next(), host.lines().next());
    assert!(new
        .lines()
        .skip(1)
        .all(|l| !keys.contains(l.split_whitespace().nth(2).unwrap())));
}
