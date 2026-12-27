use std::net::SocketAddr;
use summerlink_directory::{
    hex, sign, unhex, verify, Directory, CHALLENGE_MS, LEASE_MS, MAX_NODES, MAX_PACKET,
};
const KEY: [u8; 32] = [7; 32]; // public test fixture, never an operator credential
fn a() -> SocketAddr {
    "127.0.0.1:1111".parse().unwrap()
}
fn b() -> SocketAddr {
    "127.0.0.1:2222".parse().unwrap()
}
fn setup() -> Directory {
    let mut d = Directory::default();
    assert!(d.provision("node-a", "america-south", KEY));
    d
}
fn packet(kind: &str, nonce: [u8; 16]) -> String {
    sign(&format!("SLD1 {kind} node-a {}", hex(&nonce)), &KEY)
}
fn hello(
    d: &mut Directory,
    now: u64,
    src: SocketAddr,
    client: [u8; 16],
    challenge: [u8; 16],
) -> Option<String> {
    d.handle(now, src, packet("hello", client).as_bytes(), || {
        Some(challenge)
    })
}
fn proof(d: &mut Directory, now: u64, src: SocketAddr, challenge: [u8; 16]) -> Option<String> {
    d.handle(now, src, packet("proof", challenge).as_bytes(), || {
        panic!("proof draws no randomness")
    })
}
#[test]
fn health_requires_fresh_source_bound_consumed_challenge() {
    let mut d = setup();
    assert_eq!(d.list(0), "SLD1 nodes\n");
    let challenge = hello(&mut d, 0, a(), [1; 16], [2; 16]).unwrap();
    assert_eq!(
        verify(&challenge, &KEY).unwrap(),
        format!("SLD1 challenge node-a {} {}", hex(&[1; 16]), hex(&[2; 16]))
    );
    assert_eq!(hello(&mut d, 1, a(), [1; 16], [8; 16]), Some(challenge));
    assert!(proof(&mut d, 2, b(), [2; 16]).is_none());
    assert!(proof(&mut d, 2, a(), [9; 16]).is_none());
    assert!(proof(&mut d, 3, a(), [2; 16]).is_some());
    assert!(d
        .list(3)
        .contains("node-a america-south 127.0.0.1:1111 30000"));
    assert!(proof(&mut d, 10_000, a(), [2; 16]).is_some());
    assert!(d.list(3 + LEASE_MS - 1).contains("node-a"));
    assert_eq!(d.list(3 + LEASE_MS), "SLD1 nodes\n");
    assert!(proof(&mut d, 3 + LEASE_MS, a(), [2; 16]).is_none());
}
#[test]
fn renew_expire_reboot_and_out_of_order() {
    let mut d = setup();
    hello(&mut d, 0, a(), [1; 16], [2; 16]).unwrap();
    assert!(proof(&mut d, CHALLENGE_MS, a(), [2; 16]).is_none());
    hello(&mut d, CHALLENGE_MS, a(), [3; 16], [4; 16]).unwrap();
    assert!(proof(&mut d, CHALLENGE_MS + 1, a(), [4; 16]).is_some());
    hello(&mut d, 10_000, a(), [5; 16], [6; 16]).unwrap();
    assert!(proof(&mut d, 10_010, a(), [6; 16]).is_some());
    assert!(proof(&mut d, 10_011, a(), [4; 16]).is_none());
    assert!(d.list(35_000).contains("5010"));
    assert!(hello(&mut d, 35_001, b(), [9; 16], [10; 16]).is_none());
    hello(&mut d, 40_010, b(), [9; 16], [10; 16]).unwrap();
    assert!(proof(&mut d, 40_011, b(), [10; 16]).is_some());
    let mut reboot = setup();
    assert!(proof(&mut reboot, 0, a(), [6; 16]).is_none());
    assert_eq!(reboot.list(0), "SLD1 nodes\n");
    hello(&mut reboot, 0, b(), [7; 16], [8; 16]).unwrap();
    assert!(proof(&mut reboot, 1, b(), [8; 16]).is_some());
    assert!(reboot.list(1).contains("127.0.0.1:2222"));
}
#[test]
fn rejects_forgery_malformed_nonlocal_and_overflow() {
    let mut d = setup();
    let signed = packet("hello", [1; 16]);
    let forged = sign(&format!("SLD1 hello node-a {}", hex(&[1; 16])), &[9; 32]);
    for bytes in [
        forged.as_bytes(),
        b"",
        b"SLD1 hello",
        b"SLD1 hello unknown 123",
        &[0xff],
        &[b'x'; MAX_PACKET + 1],
    ] {
        assert!(d
            .handle(0, a(), bytes, || panic!("bad packet draws randomness"))
            .is_none());
    }
    let nonlocal = "192.0.2.1:5555".parse().unwrap();
    assert!(d
        .handle(0, nonlocal, signed.as_bytes(), || panic!(
            "nonlocal draws randomness"
        ))
        .is_none());
    assert!(d.handle(0, a(), signed.as_bytes(), || None).is_none());
    assert!(d
        .handle(u64::MAX, a(), signed.as_bytes(), || Some([2; 16]))
        .is_none());
    assert!(unhex::<1>("FC").is_none());
    assert!(unhex::<1>("é").is_none());
    assert!(verify(&signed.replace("hello", "proof"), &KEY).is_none());
}
#[test]
fn configured_bound_no_fake_nodes_no_duplicate_keys() {
    let mut d = setup();
    assert!(!d.provision("node-a", "other", [2; 32]));
    assert!(!d.provision("node-b", "other", KEY));
    assert!(!d.provision("node-b", "other", [0; 32]));
    assert!(!d.provision("bad id", "other", [2; 32]));
    assert!(!d.provision("node-b", "untrusted region", [2; 32]));
    for i in 1..MAX_NODES {
        assert!(d.provision(&format!("node-{i}"), "eu", [i as u8 + 10; 32]));
    }
    assert!(!d.provision("too-many", "eu", [99; 32]));
    assert_eq!(d.list(0), "SLD1 nodes\n");
}
