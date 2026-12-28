//! Owner-local generation of firmware UART field bundles. No network
//! operation, automatic START command, game key logging or role-file mutation.
use crate::{hex, private_lan::private_endpoint, token, unhex};
use std::{
    fmt,
    net::{IpAddr, SocketAddr},
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PairError {
    RoleRecord,
    RoomMismatch,
    DuplicateRole,
    DuplicateRoleKey,
    WifiFields,
    GameEntropy,
    DirectFields,
    DuplicateEndpoint,
    Session,
    StadiumRoom,
}
impl fmt::Display for PairError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(match self {
            Self::RoleRecord => "invalid private regional role record",
            Self::RoomMismatch => {
                "role records do not identify the same mode, room, game session and regional endpoint"
            }
            Self::DuplicateRole => "role records must contain one role 0 and one role 1",
            Self::DuplicateRoleKey => "regional role keys must be distinct",
            Self::WifiFields => {
                "invalid Wi-Fi fields: expected SSID, WPA2 passphrase and local UDP port"
            }
            Self::GameEntropy => "fresh independent game key could not be generated",
            Self::DirectFields => "invalid direct fields: expected SSID, WPA2 passphrase, local UDP port and local private IPv4",
            Self::DuplicateEndpoint => "direct players must have distinct private IPv4 addresses",
            Self::Session => "expected a nonzero 16-digit hexadecimal game session",
            Self::StadiumRoom => "invalid or mismatched private Stadium room bundle",
        })
    }
}
pub struct RoleRecord {
    encrypted: bool,
    stadium: bool,
    room: String,
    session: u64,
    endpoint: SocketAddr,
    role: usize,
    key: [u8; 32],
}
impl RoleRecord {
    pub fn parse(input: &str) -> Result<Self, PairError> {
        let err = PairError::RoleRecord;
        if input.len() > 256 {
            return Err(err);
        }
        let f: Vec<_> = input
            .strip_suffix('\n')
            .unwrap_or(input)
            .split(' ')
            .collect();
        if f.len() != 7 || f[1] != "credentials" || !token(f[2], 16) {
            return Err(err);
        }
        let (encrypted, stadium) = match f[0] {
            "SLB1" => (false, false),
            "SLB2" => (true, false),
            "SLB3" => (true, true),
            _ => return Err(err),
        };
        let session = u64::from_be_bytes(unhex(f[3]).ok_or(err)?);
        let endpoint: SocketAddr = f[4].parse().map_err(|_| err)?;
        let role = match f[5] {
            "0" => 0,
            "1" => 1,
            _ => return Err(err),
        };
        let key = unhex(f[6]).ok_or(err)?;
        if session == 0 || !private_endpoint(endpoint) || !crate::varied_key(&key) {
            return Err(err);
        }
        Ok(Self {
            encrypted,
            stadium,
            room: f[2].into(),
            session,
            endpoint,
            role,
            key,
        })
    }
}
pub struct WifiFields {
    ssid: String,
    password: String,
    local_port: u16,
}
impl WifiFields {
    pub fn parse(input: &str) -> Result<Self, PairError> {
        let err = PairError::WifiFields;
        if input.len() > 128 {
            return Err(err);
        }
        // Exactly three LF-delimited fields, with an optional final LF.
        // An empty third field (blank line) selects firmware's default port.
        let f: Vec<_> = input
            .strip_suffix('\n')
            .unwrap_or(input)
            .split('\n')
            .collect();
        if f.len() != 3
            || f[0].is_empty()
            || f[0].len() > 32
            || !f[0].bytes().all(|b| b >= 32 && b != 127)
            || !(8..=63).contains(&f[1].len())
            || !f[1].bytes().all(|b| (32..=126).contains(&b))
        {
            return Err(err);
        }
        let local_port = if f[2].is_empty() {
            42464
        } else {
            if f[2].len() > 5 || !f[2].bytes().all(|b| b.is_ascii_digit()) {
                return Err(err);
            }
            let p: u16 = f[2].parse().map_err(|_| err)?;
            if p < 1024 {
                return Err(err);
            }
            p
        };
        Ok(Self {
            ssid: f[0].into(),
            password: f[1].into(),
            local_port,
        })
    }
}
/// Self-contained owner-local room preparation. The relay config contains
/// only the two admission keys. The independent game key remains in the
/// two player field streams; the readiness receipt contains no secrets.
pub struct StadiumRoomBundle {
    pub region: String,
    pub roles: [String; 2],
    pub uart: [String; 2],
    pub ready: String,
}
fn stadium_record(
    room: &str,
    session: u64,
    endpoint: SocketAddr,
    role: usize,
    key: &[u8; 32],
) -> String {
    format!(
        "SLB3 credentials {room} {session:016x} {endpoint} {role} {}\n",
        hex(key)
    )
}
fn stadium_region(room: &str, session: u64, keys: [&[u8; 32]; 2]) -> String {
    format!(
        "stadium {room} {session:016x} {} {}\n",
        hex(keys[0]),
        hex(keys[1])
    )
}
fn stadium_receipt(room: &str, session: u64, endpoint: SocketAddr) -> String {
    format!("SUMMERLINK-STADIUM-ROOM-1\nmode STADIUM_RELAY\nroom {room}\nsession {session:016x}\nendpoint {endpoint}\nlease_ms {}\nlocal START required\n", crate::region::STADIUM_ROOM_MS)
}
pub fn build_stadium_room(
    endpoint: SocketAddr,
    wifi: [WifiFields; 2],
    mut random: impl FnMut() -> Option<[u8; 32]>,
) -> Result<StadiumRoomBundle, PairError> {
    if !private_endpoint(endpoint) {
        return Err(PairError::StadiumRoom);
    }
    let seed = random()
        .filter(crate::varied_key)
        .ok_or(PairError::GameEntropy)?;
    let session = u64::from_be_bytes(seed[..8].try_into().map_err(|_| PairError::GameEntropy)?);
    if session == 0 {
        return Err(PairError::Session);
    }
    let room = format!("st-{}", hex(&seed[8..14]));
    let keys = [
        random()
            .filter(crate::varied_key)
            .ok_or(PairError::GameEntropy)?,
        random()
            .filter(crate::varied_key)
            .ok_or(PairError::GameEntropy)?,
    ];
    if keys.contains(&seed) {
        return Err(PairError::GameEntropy);
    }
    let game = random()
        .filter(|k| crate::varied_key(k) && *k != seed)
        .ok_or(PairError::GameEntropy)?;
    let roles = std::array::from_fn(|i| stadium_record(&room, session, endpoint, i, &keys[i]));
    let uart = build_pair(
        RoleRecord::parse(&roles[0])?,
        RoleRecord::parse(&roles[1])?,
        wifi,
        || Some(game),
    )?;
    let region = stadium_region(&room, session, [&keys[0], &keys[1]]);
    let ready = stadium_receipt(&room, session, endpoint);
    let bundle = StadiumRoomBundle {
        region,
        roles,
        uart,
        ready,
    };
    verify_stadium_room(&bundle)?;
    Ok(bundle)
}
/// Check the exact room, both role records, both UART streams and readiness
/// receipt. This does not contact the server, determine live lease status,
/// or authorize either device.
pub fn verify_stadium_room(bundle: &StadiumRoomBundle) -> Result<(), PairError> {
    let err = PairError::StadiumRoom;
    let a = RoleRecord::parse(&bundle.roles[0])?;
    let b = RoleRecord::parse(&bundle.roles[1])?;
    if !a.stadium
        || !b.stadium
        || a.role != 0
        || b.role != 1
        || a.session != b.session
        || a.room != b.room
        || a.endpoint != b.endpoint
        || a.key == b.key
    {
        return Err(err);
    }
    if bundle.region != stadium_region(&a.room, a.session, [&a.key, &b.key])
        || bundle.ready != stadium_receipt(&a.room, a.session, a.endpoint)
        || bundle.roles[0] != stadium_record(&a.room, a.session, a.endpoint, 0, &a.key)
        || bundle.roles[1] != stadium_record(&b.room, b.session, b.endpoint, 1, &b.key)
    {
        return Err(err);
    }
    let fields: Vec<Vec<&str>> = bundle
        .uart
        .iter()
        .map(|u| u.strip_suffix('\n').unwrap_or(u).split('\n').collect())
        .collect();
    if fields.iter().any(|f| f.len() != 11) {
        return Err(err);
    }
    let game = unhex::<32>(fields[0][8]).ok_or(err)?;
    let wifi = [
        WifiFields::parse(&format!(
            "{}\n{}\n{}\n",
            fields[0][1], fields[0][2], fields[0][4]
        ))?,
        WifiFields::parse(&format!(
            "{}\n{}\n{}\n",
            fields[1][1], fields[1][2], fields[1][4]
        ))?,
    ];
    if build_pair(a, b, wifi, || Some(game))? != bundle.uart {
        return Err(err);
    }
    Ok(())
}
/// Prepare a replacement from a verified, retired match bundle. The
/// endpoint and Wi-Fi fields are preserved, but no session identity or
/// admission/game key may survive. This is not a network resume.
pub fn build_stadium_rematch(
    previous: &StadiumRoomBundle,
    random: impl FnMut() -> Option<[u8; 32]>,
) -> Result<StadiumRoomBundle, PairError> {
    verify_stadium_room(previous)?;
    let old = [
        RoleRecord::parse(&previous.roles[0])?,
        RoleRecord::parse(&previous.roles[1])?,
    ];
    let fields: Vec<Vec<&str>> = previous.uart.iter().map(|u| u.lines().collect()).collect();
    let old_game = unhex::<32>(fields[0][8]).ok_or(PairError::StadiumRoom)?;
    let wifi = [
        WifiFields::parse(&format!(
            "{}\n{}\n{}\n",
            fields[0][1], fields[0][2], fields[0][4]
        ))?,
        WifiFields::parse(&format!(
            "{}\n{}\n{}\n",
            fields[1][1], fields[1][2], fields[1][4]
        ))?,
    ];
    let next = build_stadium_room(old[0].endpoint, wifi, random)?;
    let new = [
        RoleRecord::parse(&next.roles[0])?,
        RoleRecord::parse(&next.roles[1])?,
    ];
    let game = unhex::<32>(next.uart[0].lines().nth(8).ok_or(PairError::StadiumRoom)?)
        .ok_or(PairError::StadiumRoom)?;
    let retired_keys = [old[0].key, old[1].key, old_game];
    if old[0].room == new[0].room
        || old[0].session == new[0].session
        || [new[0].key, new[1].key, game]
            .iter()
            .any(|key| retired_keys.contains(key))
    {
        return Err(PairError::GameEntropy);
    }
    Ok(next)
}

/// An owner-local pair of firmware field streams, ordered by player role.
/// Final START is deliberately omitted.
pub fn build_pair(
    a: RoleRecord,
    b: RoleRecord,
    wifi: [WifiFields; 2],
    random: impl FnOnce() -> Option<[u8; 32]>,
) -> Result<[String; 2], PairError> {
    if a.role == b.role {
        return Err(PairError::DuplicateRole);
    }
    if a.encrypted != b.encrypted
        || a.stadium != b.stadium
        || a.room != b.room
        || a.session != b.session
        || a.endpoint != b.endpoint
    {
        return Err(PairError::RoomMismatch);
    }
    if a.key == b.key {
        return Err(PairError::DuplicateRoleKey);
    }
    let game = random()
        .filter(|k| crate::varied_key(k) && *k != a.key && *k != b.key)
        .ok_or(PairError::GameEntropy)?;
    let roles = if a.role == 0 { [a, b] } else { [b, a] };
    Ok(std::array::from_fn(|i| {
        let r = &roles[i];
        let w = &wifi[i];
        format!(
            "{}\n{}\n{}\n{}\n{}\n{}\n{}\n{:016x}\n{}\n{}\n{}\n",
            if r.stadium {
                "STADIUM_RELAY"
            } else if r.encrypted {
                "RELAY_ENCRYPTED"
            } else {
                "RELAY"
            },
            w.ssid,
            w.password,
            r.endpoint.ip(),
            w.local_port,
            r.endpoint.port(),
            r.role,
            r.session,
            hex(&game),
            r.room,
            hex(&r.key)
        )
    }))
}

/// Owner-local station configuration for the first direct-LAN game.
/// The actual DHCP prefix and assigned address are checked by the firmware.
pub struct DirectFields {
    wifi: WifiFields,
    address: IpAddr,
}
impl DirectFields {
    pub fn parse(input: &str) -> Result<Self, PairError> {
        let err = PairError::DirectFields;
        if input.len() > 144 {
            return Err(err);
        }
        let (wifi, address) = input
            .strip_suffix('\n')
            .unwrap_or(input)
            .rsplit_once('\n')
            .ok_or(err)?;
        let wifi = WifiFields::parse(&format!("{wifi}\n")).map_err(|_| err)?;
        let address: IpAddr = address.parse().map_err(|_| err)?;
        if !private_endpoint(SocketAddr::new(address, wifi.local_port)) {
            return Err(err);
        }
        Ok(Self { wifi, address })
    }
}
/// The two output streams target the direct-only firmware (no mode line).
/// A non-secret session ID is shared with the original homebrew pair builder.
pub fn build_direct_pair(
    session: u64,
    peers: [DirectFields; 2],
    random: impl FnOnce() -> Option<[u8; 32]>,
) -> Result<[String; 2], PairError> {
    if session == 0 {
        return Err(PairError::Session);
    }
    if peers[0].address == peers[1].address {
        return Err(PairError::DuplicateEndpoint);
    }
    let game = random()
        .filter(crate::varied_key)
        .ok_or(PairError::GameEntropy)?;
    Ok(std::array::from_fn(|i| {
        let local = &peers[i];
        let remote = &peers[1 - i];
        format!(
            "{}\n{}\n{}\n{}\n{}\n{}\n{session:016x}\n{}\n",
            local.wifi.ssid,
            local.wifi.password,
            remote.address,
            local.wifi.local_port,
            remote.wifi.local_port,
            i,
            hex(&game)
        )
    }))
}
