use std::net::SocketAddr;
use summerlink_directory::{
    broker::Broker,
    hex,
    private_lan::{from_interface_listing, has_link_route, private_endpoint, PrivateSubnet},
    region::Region,
    sign, verify,
};
fn a(s: &str) -> SocketAddr {
    s.parse().unwrap()
}
const KEY: [[u8; 32]; 2] = [fixture(13), fixture(14)]; // public test fixture
fn policy() -> PrivateSubnet {
    PrivateSubnet::new(a("192.168.5.10:46001"), 24).unwrap()
}
#[test]
fn rejects_untrusted_bind_and_source_ranges() {
    let p = policy();
    for source in ["192.168.5.11:42464", "192.168.5.254:65535"] {
        assert!(p.accepts(a(source)));
    }
    for source in [
        "192.168.5.10:42464",
        "192.168.5.0:42464",
        "192.168.5.255:42464",
        "192.168.6.11:42464",
        "10.0.0.1:42464",
        "127.0.0.1:42464",
        "8.8.8.8:42464",
        "0.0.0.0:42464",
        "169.254.1.2:42464",
        "224.0.0.1:42464",
        "192.168.5.11:0",
        "192.168.5.11:1023",
        "[::1]:42464",
    ] {
        assert!(!p.accepts(a(source)), "unexpected source {source}");
    }
    for bind in [
        "0.0.0.0:46001",
        "127.0.0.1:46001",
        "8.8.8.8:46001",
        "100.64.0.1:46001",
        "[::]:46001",
        "[::ffff:192.168.5.10]:46001",
        "192.168.5.10:0",
        "192.168.5.10:80",
    ] {
        assert!(!private_endpoint(a(bind)));
    }
    for prefix in [0, 7, 15, 31, 32, 255] {
        assert!(PrivateSubnet::new(a("192.168.5.10:46001"), prefix).is_none());
    }
    assert!(PrivateSubnet::new(a("192.168.5.0:46001"), 24).is_none());
    assert!(PrivateSubnet::new(a("192.168.5.255:46001"), 24).is_none());
    assert!(PrivateSubnet::new(a("10.1.1.1:46001"), 8).is_some());
    assert!(PrivateSubnet::new(a("172.16.0.1:46001"), 12).is_some());
    assert!(PrivateSubnet::new(a("172.16.0.1:46001"), 11).is_none());
}
#[test]
fn verifies_assigned_address_and_directly_connected_route() {
    let bind = a("192.168.5.10:46001");
    let line =
        "2: eth0    inet 192.168.5.10/24 brd 192.168.5.255 scope global dynamic noprefixroute eth0";
    let p = from_interface_listing(bind, "eth0", line).unwrap();
    assert_eq!(p, policy());
    assert!(from_interface_listing(bind, "eth1", line).is_none());
    assert!(from_interface_listing(bind, "lo", line).is_none());
    assert!(
        from_interface_listing(bind, "eth0", &line.replace("scope global", "scope host")).is_none()
    );
    assert!(from_interface_listing(bind, "eth0", &line.replace("dynamic", "tentative")).is_none());
    assert!(from_interface_listing(bind, "eth0", &format!("{line}\n{line}")).is_none());
    assert!(from_interface_listing(bind, "eth0", &line.replace("/24", "/16")).is_some());
    assert!(has_link_route(
        p,
        "eth0",
        "192.168.5.0/24 dev eth0 proto kernel scope link src 192.168.5.10 metric 100"
    ));
    for route in [
        "default via 192.168.5.1 dev eth0",
        "192.168.5.0/24 dev eth1 proto kernel scope link",
        "192.168.5.0/24 via 192.168.5.1 dev eth0 scope link",
        "192.168.5.0/24 dev eth0 scope global",
        "192.168.5.0/24 dev eth0 scope link linkdown",
        "192.168.5.0/25 dev eth0 scope link",
        "192.168.0.0/16 dev eth0 scope link",
    ] {
        assert!(
            !has_link_route(p, "eth0", route),
            "unexpected route {route}"
        );
    }
}
fn bind_role(r: &mut Region, role: usize, source: SocketAddr, nonce: u8) {
    let hello = sign(
        &format!("SLR1 hello room {role} {}", hex(&[role as u8 + 1; 16])),
        &KEY[role],
    );
    let result = r
        .handle(0, source, hello.as_bytes(), || Some([nonce; 16]))
        .unwrap();
    assert_eq!(result.destination, source);
    let proof = sign(
        &format!("SLR1 proof room {role} {}", hex(&[nonce; 16])),
        &KEY[role],
    );
    assert!(r.handle(1, source, proof.as_bytes(), || None).is_some());
}
#[test]
fn private_source_policy_applies_before_authenticated_admission_and_relay() {
    let p = policy();
    let mut r = Region::private_lan(p);
    assert!(r.provision(0, "room", 42, KEY));
    let hello = sign(&format!("SLR1 hello room 0 {}", hex(&[1; 16])), &KEY[0]);
    for source in [
        "192.168.6.11:42464",
        "127.0.0.1:42464",
        "192.168.5.10:42464",
        "192.168.5.255:42464",
    ] {
        assert!(r
            .handle(0, a(source), hello.as_bytes(), || panic!(
                "reject before challenge"
            ))
            .is_none());
    }
    let mut default = Region::default();
    assert!(default.provision(0, "room", 42, KEY));
    assert!(default
        .handle(0, a("192.168.5.11:42464"), hello.as_bytes(), || panic!(
            "default loopback only"
        ))
        .is_none());
    let peer0 = a("192.168.5.11:42464");
    let peer1 = a("192.168.5.12:42464");
    bind_role(&mut r, 0, peer0, 3);
    bind_role(&mut r, 1, peer1, 4);
    let mut inner = [0u8; 88];
    inner[..4].copy_from_slice(b"SLN3");
    inner[4] = 1;
    inner[8..16].copy_from_slice(&42u64.to_be_bytes());
    let body = format!(
        "SLR1 data room 0 {} {:016x} {}",
        hex(&[3; 16]),
        1,
        hex(&inner)
    );
    assert!(r
        .handle(
            2,
            a("192.168.6.11:42464"),
            sign(&body, &KEY[0]).as_bytes(),
            || None
        )
        .is_none());
    let forwarded = r
        .handle(2, peer0, sign(&body, &KEY[0]).as_bytes(), || None)
        .unwrap();
    assert_eq!(forwarded.destination, peer1);
    assert!(verify(&forwarded.packet, &KEY[1])
        .unwrap()
        .ends_with(&hex(&inner)));
    assert!(r
        .handle(2, peer0, sign(&body, &KEY[0]).as_bytes(), || None)
        .is_none());
}
#[test]
fn private_ingress_cap_and_broker_credentials_remain_bounded() {
    let p = policy();
    let mut r = Region::private_lan(p);
    let mut b = Broker::default();
    // Broker cannot advertise another private address or loopback for this listener.
    for endpoint in [
        a("192.168.5.11:46001"),
        a("127.0.0.1:46001"),
        a("192.168.5.10:46002"),
    ] {
        assert!(b
            .handle(0, &mut r, endpoint, b"SLB1 create", || panic!(
                "wrong service endpoint"
            ))
            .is_none());
    }
    let mut entropy = 1;
    let response = b
        .handle(0, &mut r, p.bind(), b"SLB1 create", || {
            let out = fixture(entropy);
            entropy += 1;
            Some(out)
        })
        .unwrap();
    assert!(response.contains("192.168.5.10:46001"));
    let mut capped = Region::private_lan(p);
    assert!(capped.provision(0, "room", 42, KEY));
    for _ in 0..4096 {
        assert!(capped
            .handle(0, a("192.168.5.11:42464"), b"invalid", || panic!(
                "no random"
            ))
            .is_none());
    }
    let hello = sign(&format!("SLR1 hello room 0 {}", hex(&[1; 16])), &KEY[0]);
    assert!(capped
        .handle(999, a("192.168.5.11:42464"), hello.as_bytes(), || panic!(
            "ingress capped"
        ))
        .is_none());
    assert!(capped
        .handle(1000, a("192.168.5.11:42464"), hello.as_bytes(), || Some(
            [3; 16]
        ))
        .is_some());
}

#[test]
fn cli_rejects_nonprivate_wildcard_and_unverified_interface_before_bind() {
    use std::process::Command;
    let exe = env!("CARGO_BIN_EXE_summerlink-directory");
    for (bind, interface) in [
        ("0.0.0.0:46001", "eth0"),
        ("8.8.8.8:46001", "eth0"),
        ("127.0.0.1:46001", "eth0"),
        ("[::]:46001", "eth0"),
        ("192.168.5.10:80", "eth0"),
        ("192.168.5.10:46001", "lo"),
        ("192.168.5.10:46001", "bad;name"),
        ("192.168.5.10:46001", "sl-no-such-if"),
    ] {
        let result = Command::new(exe)
            .args([
                "region-lan",
                bind,
                interface,
                "/nonexistent-test-room-config",
            ])
            .output()
            .unwrap();
        assert!(!result.status.success(), "unexpected bind acceptance");
        assert!(
            String::from_utf8_lossy(&result.stderr).contains("private bind requires"),
            "did not reject bind/interface policy before config"
        );
    }
}

const fn fixture(seed: u8) -> [u8; 32] {
    let mut key = [seed; 32];
    key[31] = seed.wrapping_add(1);
    key
}
