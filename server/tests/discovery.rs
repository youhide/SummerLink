use std::{fmt::Write, net::SocketAddr};
use summerlink_directory::discovery::{
    parse_list, ping, pong, pong_matches, Registration, MAX_LIST, RENEW_MS,
};
use summerlink_directory::{hex, sign, Directory, LEASE_MS};
const KEY: [u8; 32] = [19; 32]; // test fixture
fn a() -> SocketAddr {
    "127.0.0.1:5001".parse().unwrap()
}
fn b() -> SocketAddr {
    "127.0.0.1:5002".parse().unwrap()
}
#[test]
fn registration_is_nonblocking_source_bound_and_recovers_loss() {
    let mut d = Directory::default();
    assert!(d.provision("node", "eu", KEY));
    let mut r = Registration::new("node", KEY, b()).unwrap();
    let hello = r.tick(0, || Some([1; 16])).unwrap();
    let dropped = d
        .handle(0, a(), hello.as_bytes(), || Some([2; 16]))
        .unwrap();
    assert!(r
        .tick(249, || panic!("retry does not draw new nonce"))
        .is_none());
    assert_eq!(r.tick(250, || None), Some(hello.clone()));
    let challenge = d.handle(250, a(), hello.as_bytes(), || None).unwrap();
    assert_eq!(challenge, dropped);
    assert!(!r.receive(250, a(), challenge.as_bytes()));
    assert!(!r.receive(
        250,
        b(),
        sign(
            &format!("SLD1 challenge node {} {}", hex(&[7; 16]), hex(&[2; 16])),
            &KEY
        )
        .as_bytes()
    ));
    assert!(r.receive(250, b(), challenge.as_bytes()));
    let proof = r.tick(250, || None).unwrap();
    let first_ack = d.handle(251, a(), proof.as_bytes(), || None).unwrap();
    let repeated = r.tick(500, || None).unwrap();
    assert_eq!(proof, repeated);
    let second_ack = d.handle(500, a(), repeated.as_bytes(), || None).unwrap();
    assert_eq!(first_ack, second_ack);
    assert!(r.receive(501, b(), second_ack.as_bytes()));
    assert_eq!(parse_list(d.list(501).as_bytes()).unwrap()[0].endpoint, a());
    assert!(!r.receive(502, b(), second_ack.as_bytes()));
    assert!(r.tick(501 + RENEW_MS - 1, || None).is_none());
    let fresh = r.tick(501 + RENEW_MS, || Some([3; 16])).unwrap();
    assert_ne!(fresh, hello);
    assert!(!r.receive(501 + RENEW_MS, b(), challenge.as_bytes()));
    // A down catalog cannot block room processing; retry timer is bounded.
    assert_eq!(r.tick(501 + RENEW_MS + 250, || None), Some(fresh));
    assert!(r.tick(501 + RENEW_MS + 5000, || None).is_none());
    assert!(r.tick(501 + RENEW_MS + 5250, || Some([4; 16])).is_some());
    assert!(parse_list(d.list(251 + LEASE_MS).as_bytes())
        .unwrap()
        .is_empty());
}
#[test]
fn ping_is_equal_size_source_checked_and_nonce_matched() {
    let p = ping([9; 16]);
    let q = pong(a(), &p).unwrap();
    assert_eq!(p.len(), q.len());
    assert!(pong_matches(&p, &q));
    assert!(!pong_matches(&ping([8; 16]), &q));
    assert!(pong(a(), &ping([0; 16])).is_none());
    assert!(pong(a(), &p[..19]).is_none());
    assert!(pong(a(), &[0; 21]).is_none());
    assert!(pong("192.0.2.1:5001".parse().unwrap(), &p).is_none());
}
#[test]
fn rejects_untrusted_catalog_rows_and_duplicates() {
    assert_eq!(parse_list(b"SLD1 nodes\n").unwrap().len(), 0);
    assert_eq!(
        parse_list(b"SLD1 nodes\nx europe-west 127.0.0.1:1234 42\n").unwrap()[0].ttl_ms,
        42
    );
    for row in [
        "x eu 192.0.2.1:80 1",
        "x eu 127.0.0.1:0 1",
        "x eu 127.0.0.1:1 0",
        "x eu 127.0.0.1:1 30001",
        "x eu 127.0.0.1:2 1\nx eu 127.0.0.1:3 1",
        "x eu 127.0.0.1:2 1\ny eu 127.0.0.1:2 1",
        "x eu 127.0.0.1:1 1 extra",
        "x \x1b[1m 127.0.0.1:1 1",
    ] {
        assert!(
            parse_list(format!("SLD1 nodes\n{row}\n").as_bytes()).is_none(),
            "accepted malformed list"
        );
    }
    assert!(parse_list(&[b'x'; MAX_LIST + 1]).is_none());
    assert!(parse_list(b"SLD1 nodes").is_none());
    let mut rows = String::new();
    for i in 1..=17 {
        writeln!(rows, "node-{i} eu 127.0.0.1:{} 1", 1000 + i).unwrap();
    }
    assert!(parse_list(format!("SLD1 nodes\n{rows}").as_bytes()).is_none());
}
#[test]
fn directory_cannot_publish_two_active_labels_on_one_socket() {
    let mut d = Directory::default();
    assert!(d.provision("a", "eu", KEY));
    assert!(d.provision("b", "other", [20; 32]));
    let hello = sign(&format!("SLD1 hello a {}", hex(&[1; 16])), &KEY);
    d.handle(0, a(), hello.as_bytes(), || Some([2; 16]))
        .unwrap();
    let proof = sign(&format!("SLD1 proof a {}", hex(&[2; 16])), &KEY);
    d.handle(1, a(), proof.as_bytes(), || None).unwrap();
    let other = sign(&format!("SLD1 hello b {}", hex(&[3; 16])), &[20; 32]);
    assert!(d
        .handle(2, a(), other.as_bytes(), || panic!("duplicate source"))
        .is_none());
    assert!(d
        .handle(LEASE_MS + 1, a(), other.as_bytes(), || Some([4; 16]))
        .is_some());
}
