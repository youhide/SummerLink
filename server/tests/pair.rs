use summerlink_directory::{
    hex,
    pair::{build_pair, PairError, RoleRecord, WifiFields},
};
fn key(seed: u8) -> [u8; 32] {
    std::array::from_fn(|i| seed.wrapping_add(i as u8))
}
fn role(room: &str, session: u64, ep: &str, role: usize, key: [u8; 32]) -> String {
    format!(
        "SLB1 credentials {room} {session:016x} {ep} {role} {}\n",
        hex(&key)
    )
}
fn credentials(role_id: usize, seed: u8) -> RoleRecord {
    RoleRecord::parse(&role("room", 42, "192.168.5.10:46001", role_id, key(seed))).unwrap()
}
fn wifi() -> [WifiFields; 2] {
    [
        WifiFields::parse("Test WiFi\nfixture passphrase\n\n").unwrap(),
        WifiFields::parse("Test-WiFi-2\nsecond fixture passphrase\n42465\n").unwrap(),
    ]
}
#[test]
fn produces_exact_uart_fields_without_start_and_distinct_keys() {
    let game = key(90);
    let result = build_pair(credentials(1, 50), credentials(0, 10), wifi(), || {
        Some(game)
    })
    .unwrap();
    for (i, record) in result.iter().enumerate() {
        let f: Vec<_> = record.lines().collect();
        assert_eq!(f.len(), 11);
        assert_eq!(f[0], "RELAY");
        assert_eq!(f[1], if i == 0 { "Test WiFi" } else { "Test-WiFi-2" });
        assert_eq!(f[3], "192.168.5.10");
        assert_eq!(f[4], if i == 0 { "42464" } else { "42465" });
        assert_eq!(f[5], "46001");
        assert_eq!(f[6], i.to_string());
        assert_eq!(f[7], "000000000000002a");
        assert_eq!(f[8], hex(&game));
        assert_eq!(f[9], "room");
        assert_eq!(f[10], hex(&key(if i == 0 { 10 } else { 50 })));
        assert!(!record.ends_with("START\n"));
    }
}
#[test]
fn rejects_mismatched_room_session_endpoint_roles_and_secrets() {
    for (room, session, ep) in [
        ("other", 42, "192.168.5.10:46001"),
        ("room", 43, "192.168.5.10:46001"),
        ("room", 42, "192.168.5.11:46001"),
        ("room", 42, "192.168.5.10:46002"),
    ] {
        let b = RoleRecord::parse(&role(room, session, ep, 1, key(50))).unwrap();
        assert_eq!(
            build_pair(credentials(0, 10), b, wifi(), || panic!(
                "do not generate for mismatched rows"
            ))
            .unwrap_err(),
            PairError::RoomMismatch
        );
    }
    assert_eq!(
        build_pair(credentials(0, 10), credentials(0, 50), wifi(), || None).unwrap_err(),
        PairError::DuplicateRole
    );
    assert_eq!(
        build_pair(credentials(0, 10), credentials(1, 10), wifi(), || None).unwrap_err(),
        PairError::DuplicateRoleKey
    );
    for game in [
        None,
        Some([0; 32]),
        Some([7; 32]),
        Some(key(10)),
        Some(key(50)),
    ] {
        assert_eq!(
            build_pair(credentials(0, 10), credentials(1, 50), wifi(), || game).unwrap_err(),
            PairError::GameEntropy
        );
    }
}
#[test]
fn parser_matches_firmware_field_boundaries() {
    for ep in [
        "127.0.0.1:46001",
        "8.8.8.8:46001",
        "0.0.0.0:46001",
        "192.168.5.10:80",
        "[::1]:46001",
    ] {
        assert!(RoleRecord::parse(&role("room", 42, ep, 0, key(1))).is_err());
    }
    for input in [
        role("-bad", 42, "192.168.5.10:46001", 0, key(1)),
        role("room", 0, "192.168.5.10:46001", 0, key(1)),
        role("room", 42, "192.168.5.10:46001", 2, key(1)),
        role("room", 42, "192.168.5.10:46001", 0, [7; 32]),
    ] {
        assert!(RoleRecord::parse(&input).is_err());
    }
    for bad in [
        "",
        "ssid\npassphrase",
        "ssid\npassword\n",
        "\npassword\n\n",
        "ssid\nshort\n\n",
        "ssid\npassword\n0\n",
        "ssid\npassword\n65536\n",
        "ssid\npassword\n-1\n",
        "ssid\npassword\n 1234\n",
        "ssid\npassword\n42464\nextra",
        "ssid\r\npassword\n\n",
        "ssid\npass\u{007f}word\n\n",
        "ssid\nnonasciiá\n\n",
    ] {
        assert!(WifiFields::parse(bad).is_err(), "unexpected acceptance");
    }
    assert!(WifiFields::parse("Rede não-ASCII\nabcdefgh\n1024\n").is_ok());
    assert!(WifiFields::parse(&format!("{}\n{}\n65535\n", "x".repeat(32), "y".repeat(63))).is_ok());
    assert!(WifiFields::parse(&format!("{}\npassword\n\n", "x".repeat(33))).is_err());
    assert!(WifiFields::parse(&format!("ssid\n{}\n\n", "y".repeat(64))).is_err());
}

#[test]
fn direct_pair_uses_complementary_addresses_and_rejects_bad_inputs() {
    use summerlink_directory::pair::{build_direct_pair, DirectFields};
    let input = |address: &str| format!("fixture ssid\nfixture passphrase\n42465\n{address}\n");
    let parse = |address: &str| DirectFields::parse(&input(address)).unwrap();
    for address in [
        "127.0.0.1",
        "8.8.8.8",
        "0.0.0.0",
        "::1",
        "192.168.5.10:42465",
    ] {
        assert!(DirectFields::parse(&input(address)).is_err());
    }
    assert!(DirectFields::parse("fixture ssid\nfixture passphrase\n42465\n").is_err());
    assert_eq!(
        build_direct_pair(
            0,
            [parse("192.168.5.10"), parse("192.168.5.11")],
            || panic!("invalid session")
        )
        .unwrap_err(),
        PairError::Session
    );
    assert_eq!(
        build_direct_pair(
            42,
            [parse("192.168.5.10"), parse("192.168.5.10")],
            || panic!("duplicate address")
        )
        .unwrap_err(),
        PairError::DuplicateEndpoint
    );
    assert_eq!(
        build_direct_pair(42, [parse("192.168.5.10"), parse("192.168.5.11")], || Some(
            [1; 32]
        ))
        .unwrap_err(),
        PairError::GameEntropy
    );
    let pair = build_direct_pair(42, [parse("192.168.5.10"), parse("192.168.5.11")], || {
        Some(key(90))
    })
    .unwrap();
    for (role, record) in pair.iter().enumerate() {
        let f: Vec<_> = record.lines().collect();
        assert_eq!(f.len(), 8);
        assert_eq!(
            f[2],
            if role == 0 {
                "192.168.5.11"
            } else {
                "192.168.5.10"
            }
        );
        assert_eq!(f[5], role.to_string());
        assert_eq!(f[6], "000000000000002a");
        assert_eq!(f[7], hex(&key(90)));
        assert!(!record.ends_with("START\n"));
    }
}

#[test]
fn encrypted_role_pair_is_distinct_and_never_falls_back() {
    let record = |mode: &str, role_id: usize, seed: u8| {
        RoleRecord::parse(
            &role("room", 42, "192.168.5.10:46001", role_id, key(seed)).replacen("SLB1", mode, 1),
        )
        .unwrap()
    };
    assert_eq!(
        build_pair(record("SLB1", 0, 10), record("SLB2", 1, 50), wifi(), || {
            None
        })
        .unwrap_err(),
        PairError::RoomMismatch
    );
    let pair = build_pair(record("SLB2", 0, 10), record("SLB2", 1, 50), wifi(), || {
        Some(key(90))
    })
    .unwrap();
    for p in pair {
        assert!(
            p.starts_with("RELAY_ENCRYPTED\n")
                && p.lines().count() == 11
                && !p.ends_with("START\n")
        );
    }
    assert!(RoleRecord::parse(
        &role("room", 42, "127.0.0.1:46001", 0, key(10)).replacen("SLB1", "SLB2", 1)
    )
    .is_err());
}

#[test]
fn stadium_role_pair_requires_identical_explicit_mode() {
    let record = |mode: &str, role_id: usize, seed: u8| {
        RoleRecord::parse(
            &role("room", 42, "192.168.5.10:46001", role_id, key(seed)).replacen("SLB1", mode, 1),
        )
        .unwrap()
    };
    assert_eq!(
        build_pair(record("SLB2", 0, 10), record("SLB3", 1, 50), wifi(), || {
            None
        })
        .unwrap_err(),
        PairError::RoomMismatch
    );
    let pair = build_pair(record("SLB3", 0, 10), record("SLB3", 1, 50), wifi(), || {
        Some(key(90))
    })
    .unwrap();
    assert!(pair.iter().all(|p| p.starts_with("STADIUM_RELAY\n")
        && p.lines().count() == 11
        && !p.ends_with("START\n")));
}
