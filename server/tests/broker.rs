use std::net::SocketAddr;
use summerlink_directory::{
    broker::{Broker, INVITE_MS, MAX_REQUEST},
    hex,
    region::{Region, MAX_ROOMS, ROOM_MS},
    sign, verify,
};
fn a() -> SocketAddr {
    "127.0.0.1:5001".parse().unwrap()
}
fn rng(seed: u8) -> impl FnMut() -> Option<[u8; 32]> {
    let mut n = seed;
    move || {
        let out = fixture(n);
        n += 1;
        Some(out)
    }
}
#[test]
fn fresh_role_credentials_are_disjoint_one_time_and_bound_to_room() {
    let mut b = Broker::default();
    let mut r = Region::default();
    let c = b.create(0, &mut r, rng(1)).unwrap();
    assert_ne!(c.host_key, c.invite);
    assert!(b.join(1, &mut r, &c.room, [9; 32]).is_none());
    let j = b.join(2, &mut r, &c.room, c.invite).unwrap();
    assert_ne!(j.guest_key, c.invite);
    assert_ne!(j.guest_key, c.host_key);
    assert_eq!(j.room, c.room);
    assert_eq!(j.session, c.session);
    assert_eq!(c.expires, j.expires);
    assert!(b.join(3, &mut r, &c.room, c.invite).is_none());
    let wire = sign(
        &format!("SLR1 hello {} 1 {}", c.room, hex(&[3; 16])),
        &c.host_key,
    );
    assert!(r
        .handle(3, a(), wire.as_bytes(), || panic!(
            "host cannot claim guest role"
        ))
        .is_none());
    let wire = sign(
        &format!("SLR1 hello {} 1 {}", c.room, hex(&[3; 16])),
        &j.guest_key,
    );
    let reply = r.handle(3, a(), wire.as_bytes(), || Some([4; 16])).unwrap();
    assert!(verify(&reply.packet, &j.guest_key).is_some());
}
#[test]
fn capacity_invite_and_room_expiry_reclaim_bounded_slots() {
    let mut b = Broker::default();
    let mut r = Region::default();
    let mut rng = rng(5);
    let first = b.create(0, &mut r, &mut rng).unwrap();
    for _ in 1..MAX_ROOMS {
        assert!(b.create(0, &mut r, &mut rng).is_some());
    }
    assert!(b.create(1, &mut r, &mut rng).is_none());
    assert!(b
        .join(INVITE_MS, &mut r, &first.room, first.invite)
        .is_none());
    // Expiration of invites alone cannot evict still-active rooms.
    assert!(b.create(INVITE_MS, &mut r, &mut rng).is_none());
    let replacement = b.create(ROOM_MS, &mut r, &mut rng).unwrap();
    assert_ne!(replacement.room, first.room);
    let stale = sign(
        &format!("SLR1 hello {} 0 {}", first.room, hex(&[3; 16])),
        &first.host_key,
    );
    assert!(r
        .handle(ROOM_MS, a(), stale.as_bytes(), || panic!("expired room"))
        .is_none());
}
#[test]
fn malformed_no_entropy_and_duplicate_entropy_fail_closed() {
    let mut b = Broker::default();
    let mut r = Region::default();
    for req in [
        b"SLB1 list".as_slice(),
        b"SLB1 create extra",
        b"SLB1 join no no",
        &[0xff],
        &[b'x'; MAX_REQUEST + 1],
    ] {
        assert!(b
            .handle(0, &mut r, a(), req, || panic!(
                "invalid request draws entropy"
            ))
            .is_none());
    }
    assert!(b.handle(0, &mut r, a(), b"SLB1 create", || None).is_none());
    assert!(b
        .handle(0, &mut r, a(), b"SLB1 create", || Some([7; 32]))
        .is_none());
    let c = b.create(0, &mut r, rng(1)).unwrap();
    assert!(b.create(0, &mut r, rng(1)).is_none());
    assert!(b.join(1, &mut r, &c.room, c.invite).is_some());
}

const fn fixture(seed: u8) -> [u8; 32] {
    let mut key = [seed; 32];
    key[31] = seed.wrapping_add(1);
    key
}
