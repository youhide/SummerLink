use std::net::SocketAddr;
use summerlink_directory::{
    party::{Member, Party},
    party_secure::{SecureLink, Side},
    private_lan::PrivateSubnet,
    sign,
};
fn key(i: u8) -> [u8; 32] {
    std::array::from_fn(|n| n as u8 + i)
}
fn link(side: Side, session: u64, role: usize, k: u8, nonce: u8) -> SecureLink {
    SecureLink::new(side, session, role, key(k), [nonce; 16]).unwrap()
}
fn handshake(c: &mut SecureLink, h: &mut SecureLink) {
    let hello = c.handshake().unwrap();
    assert!(h.receive_handshake(hello.as_bytes()));
    assert!(!h.ready() && !c.ready());
    let challenge = h.handshake().unwrap();
    assert!(c.receive_handshake(challenge.as_bytes()));
    assert!(!h.ready() && !c.ready());
    let proof = c.handshake().unwrap();
    assert!(h.receive_handshake(proof.as_bytes()));
    assert!(h.ready() && !c.ready());
    let ready = h.handshake().unwrap();
    assert!(c.receive_handshake(ready.as_bytes()));
    assert!(c.ready());
}
#[test]
fn independently_authenticated_roles_and_fresh_directional_keys_reject_forgery_and_replay() {
    let mut client = link(Side::Peer, 7, 0, 1, 1);
    let mut host = link(Side::Coordinator, 7, 0, 1, 2);
    let mut other = link(Side::Coordinator, 7, 1, 33, 3);
    assert!(client.seal(b"hello").is_none());
    let hello = client.handshake().unwrap();
    assert!(!other.receive_handshake(hello.as_bytes()));
    handshake(&mut client, &mut host);
    let first = client.seal(b"first").unwrap();
    let second = client.seal(b"second").unwrap();
    assert_ne!(first, second);
    assert!(client.open(&first).is_none()); // wrong direction
    assert!(other.open(&first).is_none());
    let mut tampered = second.clone();
    tampered[23] ^= 0x80; // forged future counter cannot consume replay window
    assert!(host.open(&tampered).is_none());
    assert_eq!(host.open(&second).unwrap(), b"second");
    assert_eq!(host.open(&first).unwrap(), b"first");
    assert!(host.open(&second).is_none());
    assert!(host.open(&first).is_none());
    let down = host.seal(b"first").unwrap();
    assert_ne!(down, first);
    assert_eq!(client.open(&down).unwrap(), b"first");
    assert!(host.open(&down).is_none());
    // Repeated proof is idempotent and cannot reset ciphertext counters.
    assert!(host.receive_handshake(sign("SLP2 0 0000000000000007 proof 01010101010101010101010101010101 02020202020202020202020202020202",&key(1)).as_bytes()));
    assert!(host.open(&first).is_none());
    // A cold handshake with both new nonces derives independent keys, even
    // when an operator accidentally repeats the session ID and PSK.
    let mut fresh_client = link(Side::Peer, 7, 0, 1, 4);
    let mut fresh_host = link(Side::Coordinator, 7, 0, 1, 5);
    assert!(!fresh_client.receive_handshake(sign("SLP2 0 0000000000000007 challenge 01010101010101010101010101010101 02020202020202020202020202020202",&key(1)).as_bytes()));
    handshake(&mut fresh_client, &mut fresh_host);
    assert!(fresh_host.open(&first).is_none());
    let new = fresh_client.seal(b"first").unwrap();
    assert_ne!(new, first);
    assert_eq!(fresh_host.open(&new).unwrap(), b"first");
    // Cross-session and wrong-key traffic never establishes.
    let mut wrong = link(Side::Coordinator, 8, 0, 1, 6);
    assert!(!wrong.receive_handshake(hello.as_bytes()));
    let mut wrong = link(Side::Coordinator, 7, 0, 9, 6);
    assert!(!wrong.receive_handshake(hello.as_bytes()));
}
#[test]
fn private_party_requires_actual_policy_and_distinct_ports_keys_sources() {
    let bind: SocketAddr = "192.168.40.1:42464".parse().unwrap();
    let subnet = PrivateSubnet::new(bind, 24).unwrap();
    let good: Vec<_> = (0..4)
        .map(|i| Member {
            endpoint: format!("192.168.40.{}:42464", i + 2).parse().unwrap(),
            port: i,
            key: key((i * 32 + 1) as u8),
        })
        .collect();
    assert!(Party::new(7, 32, good.clone()).is_none());
    assert!(Party::private(7, 32, good.clone(), subnet).is_some());
    for bad in [
        "192.168.41.2:42464",
        "192.168.40.255:42464",
        "192.168.40.0:42464",
        "192.168.40.1:42465",
        "8.8.8.8:42464",
        "0.0.0.0:42464",
        "127.0.0.1:42464",
    ] {
        let mut m = good.clone();
        m[3].endpoint = bad.parse().unwrap();
        assert!(Party::private(7, 32, m, subnet).is_none());
    }
    let bin = env!("CARGO_BIN_EXE_summerlink-party");
    for addr in ["0.0.0.0:12345", "8.8.8.8:12345", "127.0.0.1:12345"] {
        assert!(!std::process::Command::new(bin)
            .args(["host-encrypted-lan", addr, "lo", "nonexistent"])
            .output()
            .unwrap()
            .status
            .success());
    }
}
