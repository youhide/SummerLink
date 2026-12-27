use std::net::SocketAddr;
use summerlink_directory::region::{
    Region, Response, CHALLENGE_MS, MAX_PACKET, MAX_ROOMS, RATE_PER_SECOND, ROOM_MS,
};
use summerlink_directory::{hex, sign, verify};

const KEYS: [[u8; 32]; 2] = [fixture(11), fixture(12)]; // public deterministic test fixtures
const SESSION: u64 = 0x0102030405060708;
fn endpoint(role: usize) -> SocketAddr {
    format!("127.0.0.1:{}", 5000 + role).parse().unwrap()
}
fn make() -> Region {
    let mut r = Region::default();
    assert!(r.provision(0, "room", SESSION, KEYS));
    r
}
fn request(
    r: &mut Region,
    now: u64,
    role: usize,
    src: SocketAddr,
    rest: &str,
    kind: &str,
    rng: u8,
) -> Option<Response> {
    let wire = sign(&format!("SLR1 {kind} room {role} {rest}"), &KEYS[role]);
    r.handle(now, src, wire.as_bytes(), || Some([rng; 16]))
}
fn bind(r: &mut Region, role: usize, nonce: u8) {
    let challenge = request(r, 1, role, endpoint(role), &hex(&[1; 16]), "hello", nonce).unwrap();
    assert_eq!(
        verify(&challenge.packet, &KEYS[role]).unwrap(),
        format!(
            "SLR1 challenge room {role} {} {}",
            hex(&[1; 16]),
            hex(&[nonce; 16])
        )
    );
    let ack = request(r, 2, role, endpoint(role), &hex(&[nonce; 16]), "proof", 0).unwrap();
    assert_eq!(ack.destination, endpoint(role));
}
fn inner(role: usize, session: u64) -> String {
    // Frame-valid opaque SLN3 control with dummy tag; regional node must not claim
    // end-to-end verification. Existing C SLN3 tests cover actual game HMAC.
    let mut p = [0u8; 88];
    p[..4].copy_from_slice(b"SLN3");
    p[4] = 1;
    p[5] = role as u8;
    p[8..16].copy_from_slice(&session.to_be_bytes());
    hex(&p)
}
fn data(
    r: &mut Region,
    now: u64,
    role: usize,
    nonce: u8,
    sequence: u64,
    payload: &str,
) -> Option<Response> {
    request(
        r,
        now,
        role,
        endpoint(role),
        &format!("{} {:016x} {payload}", hex(&[nonce; 16]), sequence),
        "data",
        0,
    )
}

#[test]
fn authenticated_peer_discovery_and_exact_two_endpoint_relay() {
    let mut r = make();
    bind(&mut r, 0, 2);
    assert!(data(&mut r, 3, 0, 2, 1, &inner(0, SESSION)).is_none());
    bind(&mut r, 1, 3);
    let at = request(
        &mut r,
        4,
        0,
        endpoint(0),
        &format!("{} {:016x}", hex(&[2; 16]), 1),
        "peer",
        0,
    )
    .unwrap();
    assert_eq!(
        verify(&at.packet, &KEYS[0]).unwrap(),
        format!(
            "SLR1 peer-at room 0 {} {:016x} {}",
            hex(&[2; 16]),
            1,
            endpoint(1)
        )
    );
    let p = inner(0, SESSION);
    let response = data(&mut r, 4, 0, 2, 2, &p).unwrap();
    assert_eq!(response.destination, endpoint(1));
    assert_eq!(
        verify(&response.packet, &KEYS[1]).unwrap(),
        format!("SLR1 from room 0 {} {:016x} {p}", hex(&[3; 16]), 2)
    );
    assert!(verify(&response.packet, &KEYS[0]).is_none());
    assert!(data(&mut r, 4, 0, 2, 2, &p).is_none());
    assert!(data(&mut r, 4, 1, 3, 1, &inner(1, SESSION)).is_some());
    assert!(request(
        &mut r,
        4,
        0,
        endpoint(1),
        &format!("{} {:016x} {p}", hex(&[2; 16]), 3),
        "data",
        0
    )
    .is_none());
}

#[test]
fn loss_reordering_replay_window_wrong_session_and_restart() {
    let mut r = make();
    bind(&mut r, 0, 2);
    bind(&mut r, 1, 3);
    let p = inner(0, SESSION);
    assert!(data(&mut r, 3, 0, 2, 100, &p).is_some());
    assert!(data(&mut r, 3, 0, 2, 98, &p).is_some());
    assert!(data(&mut r, 3, 0, 2, 98, &p).is_none());
    assert!(data(&mut r, 3, 0, 2, 36, &p).is_none());
    assert!(data(&mut r, 3, 0, 2, 37, &p).is_some());
    assert!(data(&mut r, 3, 0, 2, 0, &p).is_none());
    assert!(data(&mut r, 3, 0, 2, u64::MAX, &p).is_none());
    assert!(data(&mut r, 3, 0, 2, 101, &inner(1, SESSION)).is_none());
    assert!(data(&mut r, 3, 0, 2, 101, &inner(0, SESSION + 1)).is_none());
    assert!(data(&mut r, 3, 0, 2, 101, &p).is_some());
    let mut restarted = make();
    bind(&mut restarted, 0, 4);
    bind(&mut restarted, 1, 5);
    assert!(data(&mut restarted, 3, 0, 2, 101, &p).is_none());
    assert!(data(&mut restarted, 3, 0, 4, 1, &p).is_some());
}
#[test]
fn challenge_source_binding_admission_expiry_and_budget() {
    let mut r = make();
    let first = request(&mut r, 0, 0, endpoint(0), &hex(&[1; 16]), "hello", 2).unwrap();
    assert_eq!(
        request(&mut r, 1, 0, endpoint(0), &hex(&[1; 16]), "hello", 8),
        Some(first)
    );
    assert!(request(&mut r, 1, 0, endpoint(1), &hex(&[2; 16]), "proof", 0).is_none());
    assert!(request(
        &mut r,
        CHALLENGE_MS,
        0,
        endpoint(0),
        &hex(&[2; 16]),
        "proof",
        0
    )
    .is_none());
    // New pending challenge after expiry, then exact endpoint admission.
    request(
        &mut r,
        CHALLENGE_MS,
        0,
        endpoint(0),
        &hex(&[3; 16]),
        "hello",
        4,
    )
    .unwrap();
    request(
        &mut r,
        CHALLENGE_MS + 1,
        0,
        endpoint(0),
        &hex(&[4; 16]),
        "proof",
        0,
    )
    .unwrap();
    request(
        &mut r,
        CHALLENGE_MS + 1,
        0,
        endpoint(0),
        &hex(&[4; 16]),
        "proof",
        0,
    )
    .unwrap();
    assert!(request(
        &mut r,
        CHALLENGE_MS + 2,
        0,
        endpoint(1),
        &hex(&[9; 16]),
        "hello",
        3
    )
    .is_none());
    request(
        &mut r,
        CHALLENGE_MS + 2,
        1,
        endpoint(0),
        &hex(&[7; 16]),
        "hello",
        6,
    )
    .unwrap();
    // A second role cannot bind to the same UDP source.
    assert!(request(
        &mut r,
        CHALLENGE_MS + 3,
        1,
        endpoint(0),
        &hex(&[6; 16]),
        "proof",
        0
    )
    .is_none());
    request(
        &mut r,
        2 * CHALLENGE_MS + 2,
        1,
        endpoint(1),
        &hex(&[8; 16]),
        "hello",
        7,
    )
    .unwrap();
    request(
        &mut r,
        2 * CHALLENGE_MS + 3,
        1,
        endpoint(1),
        &hex(&[7; 16]),
        "proof",
        0,
    )
    .unwrap();
    let p = inner(0, SESSION);
    for i in 1..=RATE_PER_SECOND as u64 {
        assert!(data(&mut r, 12_000, 0, 4, i, &p).is_some());
    }
    assert!(data(&mut r, 12_999, 0, 4, 121, &p).is_none());
    assert!(data(&mut r, 13_000, 0, 4, 121, &p).is_some());
    assert!(data(&mut r, ROOM_MS - 1, 0, 4, 122, &p).is_some());
    assert!(data(&mut r, ROOM_MS, 0, 4, 123, &p).is_none());
}
#[test]
fn finite_room_limit_and_invalid_packets_never_forward() {
    let mut r = make();
    assert!(!r.provision(0, "weak-key", SESSION + 100, [[7; 32], fixture(2)]));
    assert!(!r.provision(0, "other", SESSION, [fixture(1), fixture(2)]));
    assert!(!r.provision(0, "other", SESSION + 1, [KEYS[0], fixture(2)]));
    for i in 1..MAX_ROOMS {
        assert!(r.provision(
            0,
            &format!("room-{i}"),
            SESSION + i as u64,
            [fixture(20 + i as u8), fixture(40 + i as u8)]
        ));
    }
    assert!(!r.provision(0, "overflow", SESSION + 20, [fixture(90), fixture(91)]));
    let valid = sign(&format!("SLR1 hello room 0 {}", hex(&[1; 16])), &KEYS[0]);
    let forged = sign(&format!("SLR1 hello room 0 {}", hex(&[1; 16])), &KEYS[1]);
    for packet in [
        forged.as_bytes(),
        b"SLR1 hello room 2 x",
        b"SLR1 hello missing 0 x",
        b"SLR1 list",
        &[0xff],
        &[b'x'; MAX_PACKET + 1],
    ] {
        assert!(r
            .handle(0, endpoint(0), packet, || panic!(
                "invalid packet must not draw random bytes"
            ))
            .is_none());
    }
    assert!(r
        .handle(
            0,
            "192.0.2.1:4999".parse().unwrap(),
            valid.as_bytes(),
            || panic!("nonloopback")
        )
        .is_none());
}

const fn fixture(seed: u8) -> [u8; 32] {
    let mut key = [seed; 32];
    key[31] = seed.wrapping_add(1);
    key
}
