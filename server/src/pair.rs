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
