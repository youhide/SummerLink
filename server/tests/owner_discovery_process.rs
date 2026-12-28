use std::{
    fs::{self, DirBuilder, OpenOptions},
    io::Write,
    net::UdpSocket,
    os::unix::fs::{DirBuilderExt, OpenOptionsExt, PermissionsExt},
    path::{Path, PathBuf},
    process::{Child, Command, Output, Stdio},
    time::{Duration, Instant},
};
use summerlink_directory::{hex, sign, verify};
struct Scratch(PathBuf);
impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
struct ChildGuard(Child);
impl Drop for ChildGuard {
    fn drop(&mut self) {
        let _ = self.0.kill();
        let _ = self.0.wait();
    }
}
fn private(p: &Path, text: &str) {
    let mut f = OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(p)
        .unwrap();
    f.write_all(text.as_bytes()).unwrap();
}
fn launch(args: &[&str]) -> ChildGuard {
    ChildGuard(
        Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
            .args(args)
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn()
            .unwrap(),
    )
}
fn run(args: &[&str]) -> Output {
    Command::new(env!("CARGO_BIN_EXE_summerlink-directory"))
        .args(args)
        .output()
        .unwrap()
}
fn key(n: u8) -> [u8; 32] {
    std::array::from_fn(|i| n + i as u8)
}
#[test]
fn actual_authenticated_loopback_catalog_selects_live_stadium_services() {
    let p = std::env::temp_dir().join(format!("summerlink-owner-discovery-{}", std::process::id()));
    DirBuilder::new().mode(0o700).create(&p).unwrap();
    let work = Scratch(p);
    let metadata = work.0.join("nodes.local");
    let enroll = work.0.join("enrollment");
    private(
        &metadata,
        "node-a america-south stadium\nnode-b europe-west stadium\n",
    );
    let prepare = |input: &Path, out: &Path| {
        run(&[
            "prepare-owner-catalog",
            input.to_str().unwrap(),
            out.to_str().unwrap(),
        ])
    };
    let bad = work.0.join("bad.local");
    private(
        &bad,
        "node-a america-south stadium\nnode-a europe-west stadium\n",
    );
    assert!(!prepare(&bad, &enroll).status.success() && !enroll.exists());
    fs::set_permissions(&metadata, fs::Permissions::from_mode(0o644)).unwrap();
    assert!(!prepare(&metadata, &enroll).status.success() && !enroll.exists());
    fs::set_permissions(&metadata, fs::Permissions::from_mode(0o600)).unwrap();
    let accepted = prepare(&metadata, &enroll);
    assert!(accepted.status.success() && accepted.stdout.is_empty() && accepted.stderr.is_empty());
    let config = enroll.join("catalog.local");
    let reader = enroll.join("reader.key");
    let ka = enroll.join("nodes/node-a.key");
    let kb = enroll.join("nodes/node-b.key");
    let ready = fs::read_to_string(enroll.join("READY")).unwrap();
    let generated = [
        fs::read_to_string(&reader).unwrap(),
        fs::read_to_string(&ka).unwrap(),
        fs::read_to_string(&kb).unwrap(),
    ];
    assert_ne!(generated[0], generated[1]);
    assert_ne!(generated[1], generated[2]);
    assert_ne!(generated[0], generated[2]);
    for (p, k) in [
        (&reader, &generated[0]),
        (&ka, &generated[1]),
        (&kb, &generated[2]),
    ] {
        assert_eq!(fs::metadata(p).unwrap().permissions().mode() & 0o777, 0o600);
        assert!(!ready.contains(k.trim()));
    }
    assert!(!prepare(&metadata, &enroll).status.success());
    assert_eq!(fs::read_to_string(&reader).unwrap(), generated[0]);
    let wrong = work.0.join("wrong.key");
    private(&wrong, &hex(&key(101)));
    let rooms = work.0.join("rooms.local");
    let empty = work.0.join("empty.local");
    private(
        &rooms,
        &format!(
            "stadium room-a 123456789abcdef0 {} {}\n",
            hex(&key(110)),
            hex(&key(150))
        ),
    );
    private(&empty, "");
    let reserved: Vec<_> = (0..3)
        .map(|_| UdpSocket::bind("127.0.0.1:0").unwrap())
        .collect();
    let ep: Vec<_> = reserved
        .iter()
        .map(|s| s.local_addr().unwrap().to_string())
        .collect();
    drop(reserved);
    let _catalog = launch(&["catalog-owner", &ep[0], config.to_str().unwrap()]);
    let reused = work.0.join("reused.local");
    private(
        &reused,
        &format!(
            "stadium room-x 223456789abcdef0 {} {}\n",
            generated[1].trim(),
            hex(&key(150))
        ),
    );
    assert!(!run(&[
        "region-stadium-catalog",
        &ep[1],
        reused.to_str().unwrap(),
        &ep[0],
        "node-a",
        ka.to_str().unwrap()
    ])
    .status
    .success());
    let mut a = launch(&[
        "region-stadium-catalog",
        &ep[1],
        rooms.to_str().unwrap(),
        &ep[0],
        "node-a",
        ka.to_str().unwrap(),
    ]);
    let _b = launch(&[
        "region-stadium-catalog",
        &ep[2],
        empty.to_str().unwrap(),
        &ep[0],
        "node-b",
        kb.to_str().unwrap(),
    ]);
    let until = Instant::now() + Duration::from_secs(5);
    let list = loop {
        let out = run(&["list-owner", &ep[0], reader.to_str().unwrap()]);
        let text = String::from_utf8(out.stdout).unwrap();
        if out.status.success() && text.contains("node-a") && text.contains("node-b") {
            break text;
        }
        assert!(
            Instant::now() < until,
            "registered owner endpoints not listed"
        );
        std::thread::sleep(Duration::from_millis(30));
    };
    assert!(
        list.contains(&format!("node-a america-south stadium {}", ep[1]))
            && list.contains(&format!("node-b europe-west stadium {}", ep[2]))
    );
    for k in &generated {
        assert!(!list.contains(k.trim()));
    }
    for k in [key(110), key(150)] {
        assert!(!list.contains(&hex(&k)));
    }
    let selected = run(&["select-owner", &ep[0], reader.to_str().unwrap(), "stadium"]);
    assert!(selected.status.success());
    let text = String::from_utf8(selected.stdout).unwrap();
    assert!(
        text.starts_with("SLD2 measured\n") && text.contains("node-a") && text.contains("node-b")
    );
    let lines: Vec<_> = text
        .lines()
        .skip(1)
        .map(|l| l.split_whitespace().collect::<Vec<_>>())
        .collect();
    assert_eq!(lines.len(), 2);
    assert!(lines[0][5].parse::<u128>().unwrap() <= lines[1][5].parse::<u128>().unwrap());
    let none = run(&[
        "select-owner",
        &ep[0],
        reader.to_str().unwrap(),
        "encrypted",
    ]);
    assert!(none.status.success());
    assert_eq!(String::from_utf8(none.stdout).unwrap(), "SLD2 measured\n");
    // The listed service socket also responds to actual regional admission, not a separate heartbeat daemon.
    let s = UdpSocket::bind("127.0.0.1:0").unwrap();
    s.connect(&ep[1]).unwrap();
    s.set_read_timeout(Some(Duration::from_millis(200)))
        .unwrap();
    let hello = sign(&format!("SLR2 hello room-a 0 {}", hex(&[9; 16])), &key(110));
    s.send(hello.as_bytes()).unwrap();
    let mut buf = [0; 512];
    let n = s.recv(&mut buf).unwrap();
    assert!(verify(std::str::from_utf8(&buf[..n]).unwrap(), &key(110))
        .unwrap()
        .starts_with("SLR2 challenge room-a 0"));
    a.0.kill().unwrap();
    a.0.wait().unwrap();
    let still = run(&["list-owner", &ep[0], reader.to_str().unwrap()]);
    assert!(String::from_utf8_lossy(&still.stdout).contains("node-a")); // lease not yet expired
    let after = run(&["select-owner", &ep[0], reader.to_str().unwrap(), "stadium"]);
    assert!(after.status.success());
    let text = String::from_utf8_lossy(&after.stdout);
    assert!(!text.contains("node-a") && text.contains("node-b"));
    assert!(!run(&["list-owner", &ep[0], wrong.to_str().unwrap()])
        .status
        .success());
    assert!(
        !run(&["catalog-owner", "0.0.0.0:5000", config.to_str().unwrap()])
            .status
            .success()
    );
    assert!(!run(&[
        "catalog-owner-lan",
        "192.168.123.123:5000",
        "does-not-exist",
        config.to_str().unwrap()
    ])
    .status
    .success());
    assert!(!run(&[
        "list-owner-lan",
        "192.168.5.1:5000",
        "192.168.5.9:42464",
        "does-not-exist",
        reader.to_str().unwrap()
    ])
    .status
    .success());
}
