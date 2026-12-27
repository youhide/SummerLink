use std::net::SocketAddr;
use summerlink_directory::{
    client::{Credential, RelayClient},
    hex,
    region::Region,
    sign,
};
const KEYS: [[u8; 32]; 2] = [fixture(41), fixture(42)]; // public test fixtures
const SESSION: u64 = 42;
fn server() -> SocketAddr {
    "127.0.0.1:6000".parse().unwrap()
}
fn peer(role: usize) -> SocketAddr {
    format!("127.0.0.1:{}", 6001 + role).parse().unwrap()
}
fn client(role: usize) -> RelayClient {
    RelayClient::new(
        Credential::parse(&format!(
            "SLB1 credentials room {SESSION:016x} {} {role} {}",
            server(),
            hex(&KEYS[role])
        ))
        .unwrap(),
        [role as u8 + 1; 16],
        0,
    )
    .unwrap()
}
fn setup() -> Region {
    let mut r = Region::default();
    assert!(r.provision(0, "room", SESSION, KEYS));
    r
}
fn inner(role: usize) -> Vec<u8> {
    let mut p = vec![0; 88];
    p[..4].copy_from_slice(b"SLN3");
    p[4] = 1;
    p[5] = role as u8;
    p[8..16].copy_from_slice(&SESSION.to_be_bytes());
    p
}
fn admission(c: &mut RelayClient, r: &mut Region, role: usize) {
    let hello = c.tick(0).unwrap();
    let challenge = r
        .handle(0, peer(role), hello.as_bytes(), || {
            Some([role as u8 + 8; 16])
        })
        .unwrap();
    assert!(c.tick(249).is_none());
    assert_eq!(c.tick(250), Some(hello));
    // wrong source, wrong role and wrong nonce cannot advance admission.
    c.receive(250, peer(1 - role), challenge.packet.as_bytes());
    let fake = sign(
        &format!(
            "SLR1 challenge room {role} {} {}",
            hex(&[99; 16]),
            hex(&[9; 16])
        ),
        &KEYS[role],
    );
    c.receive(250, server(), fake.as_bytes());
    assert!(c.tick(499).is_none());
    c.receive(499, server(), challenge.packet.as_bytes());
    let proof = c.tick(499).unwrap();
    let ack = r
        .handle(499, peer(role), proof.as_bytes(), || None)
        .unwrap();
    assert!(c.tick(748).is_none());
    assert_eq!(c.tick(749), Some(proof));
    // Old challenge and forged acknowledgement do not advance proof phase.
    c.receive(749, server(), challenge.packet.as_bytes());
    let forged = sign(
        &format!("SLR1 ack room {role} {}", hex(&[role as u8 + 8; 16])),
        &KEYS[1 - role],
    );
    c.receive(749, server(), forged.as_bytes());
    assert!(!c.ready());
    c.receive(749, server(), ack.packet.as_bytes());
}
#[test]
fn authenticated_admission_peer_confirmation_and_opaque_relay() {
    let mut r = setup();
    let mut a = client(0);
    let mut b = client(1);
    assert!(a.transmit(0, &inner(0)).is_none());
    admission(&mut a, &mut r, 0);
    admission(&mut b, &mut r, 1);
    for (role, c) in [(0, &mut a), (1, &mut b)] {
        let query = c.tick(750).unwrap();
        let answer = r
            .handle(750, peer(role), query.as_bytes(), || None)
            .unwrap();
        // A stale but correctly signed response cannot complete readiness.
        let stale = sign(
            &format!(
                "SLR1 peer-at room {role} {} {:016x} {}",
                hex(&[role as u8 + 8; 16]),
                99,
                peer(1 - role)
            ),
            &KEYS[role],
        );
        c.receive(750, server(), stale.as_bytes());
        assert!(!c.ready());
        c.receive(750, server(), answer.packet.as_bytes());
        assert!(c.ready());
        assert_eq!(c.peer(), Some(peer(1 - role)));
    }
    let p = inner(0);
    assert!(a.transmit(751, &inner(1)).is_none());
    let first = a.transmit(751, &p).unwrap();
    let second = a.transmit(751, &p).unwrap();
    let first = r.handle(751, peer(0), first.as_bytes(), || None).unwrap();
    let second = r.handle(751, peer(0), second.as_bytes(), || None).unwrap();
    assert!(b.receive(751, peer(0), second.packet.as_bytes()).is_none());
    assert!(b.receive(751, server(), second.packet.as_bytes()).is_some());
    assert!(b.receive(751, server(), first.packet.as_bytes()).is_some());
    assert!(b.receive(751, server(), first.packet.as_bytes()).is_none());
    // Forged outer HMAC, wrong receiver nonce, wrong inner role and oversize.
    let forged = sign(
        &format!(
            "SLR1 from room 0 {} {:016x} {}",
            hex(&[9; 16]),
            100,
            hex(&p)
        ),
        &KEYS[0],
    );
    assert!(b.receive(751, server(), forged.as_bytes()).is_none());
    let wrong = sign(
        &format!(
            "SLR1 from room 0 {} {:016x} {}",
            hex(&[99; 16]),
            100,
            hex(&p)
        ),
        &KEYS[1],
    );
    assert!(b.receive(751, server(), wrong.as_bytes()).is_none());
    let wrong = sign(
        &format!(
            "SLR1 from room 0 {} {:016x} {}",
            hex(&[9; 16]),
            100,
            hex(&inner(1))
        ),
        &KEYS[1],
    );
    assert!(b.receive(751, server(), wrong.as_bytes()).is_none());
    let correct = sign(
        &format!(
            "SLR1 from room 0 {} {:016x} {}",
            hex(&[9; 16]),
            100,
            hex(&p)
        ),
        &KEYS[1],
    );
    assert_eq!(b.receive(751, server(), correct.as_bytes()), Some(p));
}
#[test]
fn malformed_credentials_and_bounded_admission_fail_closed() {
    for s in [
        "",
        "SLB1 credentials room 0000000000000000 127.0.0.1:5000 0 00",
        "SLB1 credentials room 000000000000002a 192.0.2.1:5000 0 00",
        "SLB1 credentials room 000000000000002a 127.0.0.1:5000 2 00",
    ] {
        assert!(Credential::parse(s).is_none());
    }
    assert!(Credential::parse(&format!(
        "SLB1 credentials room {SESSION:016x} {} 0 {}",
        server(),
        hex(&[7; 32])
    ))
    .is_none());
    let mut a = client(0);
    assert!(a.tick(0).is_some());
    assert!(a.tick(15_000).is_none());
    assert!(a.failed());
    let mut b = client(1);
    assert!(b.tick(10).is_some());
    assert!(b.tick(9).is_none());
    assert!(b.failed());
}

const fn fixture(seed: u8) -> [u8; 32] {
    let mut key = [seed; 32];
    key[31] = seed.wrapping_add(1);
    key
}
