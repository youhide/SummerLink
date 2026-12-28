use std::net::SocketAddr;
use summerlink_directory::{
    discovery::{self, owner_list_request, parse_owner_list, Registration, Scope},
    hex,
    private_lan::PrivateSubnet,
    sign, Directory, LEASE_MS,
};
fn ep(s: &str) -> SocketAddr {
    s.parse().unwrap()
}
fn key(n: u8) -> [u8; 32] {
    std::array::from_fn(|i| n + i as u8)
}
#[test]
fn private_owner_catalog_authenticity_scope_metadata_and_expiry() {
    let catalog = ep("192.168.5.1:5000");
    let node = ep("192.168.5.2:5001");
    let reader = ep("192.168.5.10:42464");
    let scope = Scope::Private(PrivateSubnet::new(catalog, 24).unwrap());
    let node_scope = Scope::Private(PrivateSubnet::new(node, 24).unwrap());
    assert!(Directory::owner(scope, [7; 32]).is_none());
    let mut d = Directory::owner(scope, key(1)).unwrap();
    assert!(!d.provision("legacy", "region", key(33)));
    assert!(!d.provision_owner("reader", "region", "stadium", key(1)));
    assert!(!d.provision_owner("bad", "region", "unknown", key(33)));
    assert!(d.provision_owner("node-a", "america-south", "stadium", key(33)));
    assert!(!d.provision_owner("node-b", "region", "stadium", key(33)));
    assert!(d.provision_owner("node-b", "europe-west", "encrypted", key(65)));
    let mut reg =
        Registration::new_owner("node-a", key(33), catalog, node_scope, "stadium").unwrap();
    let hello = reg.tick(0, || Some([8; 16])).unwrap();
    assert!(hello.starts_with("SLD2 hello"));
    for outside in [
        "0.0.0.0:5001",
        "8.8.8.8:5001",
        "127.0.0.1:5001",
        "192.168.6.2:5001",
        "192.168.5.255:5001",
        "192.168.5.1:5001",
    ] {
        assert!(d
            .handle(0, ep(outside), hello.as_bytes(), || Some([9; 16]))
            .is_none());
    }
    let unknown = sign(
        &format!("SLD2 hello unknown stadium {}", hex(&[8; 16])),
        &key(33),
    );
    assert!(d
        .handle(0, node, unknown.as_bytes(), || Some([9; 16]))
        .is_none());
    let old = sign(&format!("SLD1 hello node-a {}", hex(&[8; 16])), &key(33));
    assert!(d
        .handle(0, node, old.as_bytes(), || Some([9; 16]))
        .is_none());
    let metadata = sign(
        &format!("SLD2 hello node-a {} europe-west encrypted", hex(&[8; 16])),
        &key(33),
    );
    assert!(d
        .handle(0, node, metadata.as_bytes(), || Some([9; 16]))
        .is_none());
    let wrong_profile = sign(
        &format!("SLD2 hello node-a encrypted {}", hex(&[8; 16])),
        &key(33),
    );
    assert!(d
        .handle(0, node, wrong_profile.as_bytes(), || Some([9; 16]))
        .is_none());
    let challenge = d
        .handle(0, node, hello.as_bytes(), || Some([9; 16]))
        .unwrap();
    assert!(!reg.receive(0, ep("192.168.5.3:5000"), challenge.as_bytes()));
    assert!(reg.receive(0, catalog, challenge.as_bytes()));
    let proof = reg.tick(1, || None).unwrap();
    let ack = d.handle(1, node, proof.as_bytes(), || None).unwrap();
    assert!(reg.receive(1, catalog, ack.as_bytes()));
    let nonce = [11; 16];
    let request = owner_list_request(reader, nonce, &key(1)).unwrap();
    assert!(d.handle(2, reader, b"SLD1 list", || None).is_none());
    assert!(d
        .handle(
            2,
            reader,
            owner_list_request(reader, nonce, &key(33))
                .unwrap()
                .as_bytes(),
            || None
        )
        .is_none());
    assert!(d.handle(2, node, request.as_bytes(), || None).is_none());
    assert!(d
        .handle(2, ep("192.168.6.10:42464"), request.as_bytes(), || None)
        .is_none());
    let response = d.handle(2, reader, request.as_bytes(), || None).unwrap();
    let list = parse_owner_list(response.as_bytes(), &key(1), reader, nonce, scope).unwrap();
    assert_eq!(list.len(), 1);
    let n = &list[0];
    assert_eq!(
        (
            &n.id[..],
            &n.region[..],
            &n.profile[..],
            n.endpoint,
            n.ttl_ms
        ),
        ("node-a", "america-south", "stadium", node, LEASE_MS - 1)
    );
    let parsed = || parse_owner_list(response.as_bytes(), &key(1), reader, nonce, scope).unwrap();
    assert!(discovery::choose_stadium_private(parsed(), "unknown", 0).is_none());
    assert!(discovery::choose_stadium_private(parsed(), "node-a", LEASE_MS).is_none());
    let chosen = discovery::choose_stadium_private(parsed(), "node-a", 1).unwrap();
    assert_eq!(chosen.endpoint, node);
    // The actual authenticated private selection feeds the same preparation
    // routine; no credential is present until the owner-local generation.
    let wifi =
        || summerlink_directory::pair::WifiFields::parse("fixture\nfixture-password\n\n").unwrap();
    let mut entropy = [key(120), key(130), key(140), key(150)].into_iter();
    let bundle =
        summerlink_directory::pair::build_stadium_room(chosen.endpoint, [wifi(), wifi()], || {
            entropy.next()
        })
        .unwrap();
    assert!(summerlink_directory::pair::verify_stadium_room(&bundle).is_ok());
    assert!(bundle.ready.contains(&format!("endpoint {node}\n")));
    assert!(!response.contains(bundle.uart[0].lines().nth(8).unwrap()));
    for k in [key(1), key(33), key(65)] {
        assert!(!response.contains(&hex(&k)));
    }
    assert!(parse_owner_list(response.as_bytes(), &key(1), reader, [12; 16], scope).is_none());
    assert!(parse_owner_list(response.as_bytes(), &key(1), node, nonce, scope).is_none());
    assert!(parse_owner_list(response.as_bytes(), &key(33), reader, nonce, scope).is_none());
    assert!(d.handle(3, reader, request.as_bytes(), || None).is_none());
    let tampered = response.replace("america-south", "europe-west");
    assert!(parse_owner_list(tampered.as_bytes(), &key(1), reader, nonce, scope).is_none());
    // Even signed malformed metadata is rejected, including out-of-scope endpoint or invented format.
    for row in [
        "a r stadium 8.8.8.8:5001 30",
        "a r stadium 192.168.5.255:5001 30",
        "a r unknown 192.168.5.2:5001 30",
        "a r stadium 192.168.5.2:5001 30001",
        "a r stadium 192.168.5.2:5001 30 extra",
    ] {
        let packet = sign(
            &format!("SLD2 nodes {reader} {}\n{row}\n", hex(&nonce)),
            &key(1),
        );
        assert!(parse_owner_list(packet.as_bytes(), &key(1), reader, nonce, scope).is_none());
    }
    // Correct repeated proof recovers ACK but cannot renew the lease.
    assert!(d
        .handle(LEASE_MS, node, proof.as_bytes(), || None)
        .is_some());
    let req = owner_list_request(reader, [13; 16], &key(1)).unwrap();
    let resp = d
        .handle(LEASE_MS + 1, reader, req.as_bytes(), || None)
        .unwrap();
    assert!(
        parse_owner_list(resp.as_bytes(), &key(1), reader, [13; 16], scope)
            .unwrap()
            .is_empty()
    );
    // Owner-list amplification is limited even for a valid reader credential.
    for i in 1..=17 {
        let mut n = [0; 16];
        n[0] = i;
        let q = owner_list_request(reader, n, &key(1)).unwrap();
        assert_eq!(
            d.handle(40000, reader, q.as_bytes(), || None).is_some(),
            i <= 16
        );
    }
    let ping = discovery::ping([1; 16]);
    assert!(discovery::pong_scoped(node_scope, reader, &ping).is_some());
    assert!(discovery::pong_scoped(node_scope, ep("192.168.6.1:42464"), &ping).is_none());
}
