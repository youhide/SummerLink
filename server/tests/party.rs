use std::net::SocketAddr;
use summerlink_directory::{
    hex,
    party::{Coordinator, Member, Party, Peer, Phase, TICK_TIMEOUT_MS},
    sign,
};
fn key(i: usize) -> [u8; 32] {
    std::array::from_fn(|n| (n + 1 + 32 * i) as u8)
}
fn member(i: usize) -> Member {
    Member {
        endpoint: format!("127.0.0.1:{}", 18000 + i)
            .parse::<SocketAddr>()
            .unwrap(),
        port: i,
        key: key(i),
    }
}
fn input(session: u64, role: usize, tick: u32, value: u8, k: usize) -> String {
    sign(
        &format!(
            "SLP1 input {session:016x} {role} {tick:08x} 0f {}",
            hex(&[value; 4])
        ),
        &key(k),
    )
}
#[test]
fn complete_vector_is_immutable_and_authenticated_or_terminal() {
    let roles = (0..4).map(member).collect();
    let mut c = Coordinator::new(Party::new(7, 2, roles).unwrap(), 0);
    for role in 0..3 {
        c.receive(
            1,
            member(role).endpoint,
            input(7, role, 1, role as u8, role).as_bytes(),
        );
    }
    // Correct source wrong signer; valid signer wrong source; stale session; future tick.
    for (source, p) in [
        (member(3).endpoint, input(7, 3, 1, 3, 0)),
        (member(0).endpoint, input(7, 3, 1, 3, 3)),
        (member(3).endpoint, input(6, 3, 1, 3, 3)),
        (member(3).endpoint, input(7, 3, 2, 3, 3)),
    ] {
        c.receive(2, source, p.as_bytes());
    }
    assert_eq!(c.phase(), Phase::Inputs);
    assert!(c.broadcast().is_empty());
    c.receive(3, member(3).endpoint, input(7, 3, 1, 3, 3).as_bytes());
    assert_eq!(c.phase(), Phase::Acks);
    let broadcasts = c.broadcast();
    assert_eq!(broadcasts.len(), 4);
    for role in 0..4 {
        let mut peer = Peer::new(7, 2, role, role, 15, key(role), 0).unwrap();
        assert!(peer.offer([role as u8; 4]));
        let wrong = (role + 1) % 4;
        assert!(peer.receive(4, broadcasts[wrong].1.as_bytes()).is_none());
        let b = peer.receive(5, broadcasts[role].1.as_bytes()).unwrap();
        assert_eq!(b, [[0; 4], [1; 4], [2; 4], [3; 4]]);
        assert!(peer.receive(6, broadcasts[role].1.as_bytes()).is_none());
        let ack = peer.outbound()[0].clone();
        c.receive(7, member(role).endpoint, ack.as_bytes());
        if role < 3 {
            assert_eq!(c.phase(), Phase::Acks);
        }
    }
    assert_eq!(c.phase(), Phase::Inputs);
    for (role, member) in (0..4).map(member).enumerate() {
        c.receive(
            8,
            member.endpoint,
            input(7, role, 1, role as u8, role).as_bytes(),
        );
    }
    assert!(c.broadcast().is_empty());
    c.receive(9, member(0).endpoint, input(7, 0, 2, 1, 0).as_bytes());
    c.receive(10, member(0).endpoint, input(7, 0, 2, 2, 0).as_bytes());
    assert_eq!(c.phase(), Phase::Failed);
    assert!(c.broadcast().is_empty());
}
#[test]
fn invalid_members_and_missing_role_cannot_produce_partial_tick() {
    let mut members = vec![member(0), member(1)];
    members[1].key = members[0].key;
    assert!(Party::new(7, 2, members.clone()).is_none());
    members[1] = member(1);
    members[1].port = members[0].port;
    assert!(Party::new(7, 2, members).is_none());
    let mut c = Coordinator::new(Party::new(7, 2, (0..4).map(member).collect()).unwrap(), 0);
    c.receive(1, member(0).endpoint, input(7, 0, 1, 0, 0).as_bytes());
    c.receive(
        TICK_TIMEOUT_MS - 1,
        member(0).endpoint,
        input(7, 0, 1, 0, 0).as_bytes(),
    );
    c.expire(TICK_TIMEOUT_MS);
    assert_eq!(c.phase(), Phase::Failed);
    assert!(c.broadcast().is_empty());
    let mut p = Peer::new(7, 2, 0, 0, 15, key(0), 0).unwrap();
    assert!(p.offer([0; 4]));
    p.expire(TICK_TIMEOUT_MS);
    assert!(p.failed());
    assert!(p.outbound().is_empty());
}
