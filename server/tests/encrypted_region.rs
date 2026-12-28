use std::net::SocketAddr;
use summerlink_directory::{
    client::{Credential, RelayClient},
    hex,
    private_lan::PrivateSubnet,
    region::{Region, MAX_PACKET},
    sign, verify,
};
const ROOM: &str = "encrypted-room01";
const SESSION: u64 = 0x1a2b3c4d5e6f7890;
fn key(role: usize) -> [u8; 32] {
    std::array::from_fn(|i| (i + 32 * role + 1) as u8)
}
fn endpoint(p: u16) -> SocketAddr {
    format!("127.0.0.1:{p}").parse().unwrap()
}
fn sealed(role: usize) -> Vec<u8> {
    let mut p = vec![0xa5; 182];
    p[..4].copy_from_slice(b"SLE1");
    p[4] = role as u8;
    p[5] = 0;
    p[6..8].copy_from_slice(&142u16.to_be_bytes());
    p[8..16].copy_from_slice(&SESSION.to_be_bytes());
    p[16..24].copy_from_slice(&1u64.to_be_bytes());
    p
}
fn plain(role: usize) -> Vec<u8> {
    let mut p = vec![0; 114];
    p[..4].copy_from_slice(b"SLN3");
    p[4] = 3;
    p[5] = role as u8;
    p[6] = 26;
    p[8..16].copy_from_slice(&SESSION.to_be_bytes());
    p[16..24].copy_from_slice(&1u64.to_be_bytes());
    p
}
fn credential(role: usize, mode: &str) -> Credential {
    Credential::parse(&format!(
        "{mode} credentials {ROOM} {SESSION:016x} {} {role} {}",
        endpoint(5000),
        hex(&key(role))
    ))
    .unwrap()
}
fn step(r: &mut Region, c: &mut RelayClient, role: usize, now: u64) {
    if let Some(wire) = c.tick(now) {
        if let Some(response) = r.handle(now, endpoint(5001 + role as u16), wire.as_bytes(), || {
            Some([role as u8 + 1; 16])
        }) {
            assert_eq!(response.destination, endpoint(5001 + role as u16));
            assert!(response.packet.starts_with("SLR2 "));
            c.receive(now, endpoint(5000), response.packet.as_bytes());
        }
    }
}
#[test]
fn encrypted_room_isolated_protocol_and_authenticated_opaque_delivery() {
    let mut r = Region::default();
    assert!(r.provision_encrypted(0, ROOM, SESSION, [key(0), key(1)]));
    let mut wrong = RelayClient::new(credential(0, "SLB1"), [8; 16], 0).unwrap();
    let hello = wrong.tick(0).unwrap();
    assert!(r
        .handle(0, endpoint(5001), hello.as_bytes(), || Some([1; 16]))
        .is_none());
    let mut c = [
        RelayClient::new(credential(0, "SLB2"), [8; 16], 0).unwrap(),
        RelayClient::new(credential(1, "SLB2"), [9; 16], 0).unwrap(),
    ];
    for now in (0..1000).step_by(250) {
        for (i, role) in c.iter_mut().enumerate() {
            step(&mut r, role, i, now);
        }
    }
    assert!(c.iter().all(RelayClient::ready));
    assert!(c[0].transmit(1000, &plain(0)).is_none());
    let p = sealed(0);
    for i in [4, 5, 6, 7, 8, 16] {
        let mut malformed = p.clone();
        malformed[i] ^= 1;
        assert!(c[0].transmit(1000, &malformed).is_none());
    }
    let packet = c[0].transmit(1000, &p).unwrap();
    assert!(packet.len() <= MAX_PACKET);
    let body = verify(&packet, &key(0)).unwrap();
    let legacy = sign(&body.replacen("SLR2", "SLR1", 1), &key(0));
    assert!(r
        .handle(1000, endpoint(5001), legacy.as_bytes(), || None)
        .is_none());
    // Correct outer key, wrong protocol or plaintext game payload, and a
    // forged endpoint cannot advance the regional replay counter.
    let plaintext = sign(&body.replace(&hex(&p), &hex(&plain(0))), &key(0));
    assert!(r
        .handle(1000, endpoint(5001), plaintext.as_bytes(), || None)
        .is_none());
    assert!(r
        .handle(1000, endpoint(5099), packet.as_bytes(), || None)
        .is_none());
    let mut bad = packet.clone().into_bytes();
    let last = bad.len() - 1;
    bad[last] = if bad[last] == b'a' { b'b' } else { b'a' };
    assert!(r.handle(1000, endpoint(5001), &bad, || None).is_none());
    let response = r
        .handle(1000, endpoint(5001), packet.as_bytes(), || None)
        .unwrap();
    assert_eq!(response.destination, endpoint(5002));
    assert!(response.packet.len() <= MAX_PACKET);
    assert!(r
        .handle(1000, endpoint(5001), packet.as_bytes(), || None)
        .is_none());
    assert!(c[1]
        .receive(1000, endpoint(5099), response.packet.as_bytes())
        .is_none());
    let mut bad = response.packet.clone().into_bytes();
    let last = bad.len() - 1;
    bad[last] = if bad[last] == b'a' { b'b' } else { b'a' };
    assert!(c[1].receive(1000, endpoint(5000), &bad).is_none());
    assert_eq!(
        c[1].receive(1000, endpoint(5000), response.packet.as_bytes()),
        Some(p)
    );
    assert!(c[1]
        .receive(1000, endpoint(5000), response.packet.as_bytes())
        .is_none());
    let mut legacy_room = Region::default();
    assert!(legacy_room.provision(0, ROOM, SESSION, [key(0), key(1)]));
    let mut encrypted = RelayClient::new(credential(0, "SLB2"), [8; 16], 0).unwrap();
    assert!(legacy_room
        .handle(
            0,
            endpoint(5001),
            encrypted.tick(0).unwrap().as_bytes(),
            || Some([1; 16])
        )
        .is_none());
    let mut private =
        Region::private_lan(PrivateSubnet::new("192.168.5.1:5000".parse().unwrap(), 24).unwrap());
    assert!(!private.provision_encrypted(0, ROOM, SESSION, [key(0), key(1)]));
}
