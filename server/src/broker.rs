//! Owner-local room provisioning. The private local mailbox is a separate
//! capability boundary; no join token or role key passes through UDP discovery.
use crate::{
    hex,
    region::{Region, MAX_ROOMS, ROOM_MS},
    unhex,
};
use hmac::{Hmac, Mac};
use sha2::Sha256;
use std::{collections::BTreeMap, net::SocketAddr};
pub const INVITE_MS: u64 = 60_000;
pub const MAX_REQUEST: usize = 128;
pub const MAX_RESPONSE: usize = 384;
type Key = [u8; 32];
type HmacSha256 = Hmac<Sha256>;

fn invite_mac(key: &Key) -> [u8; 32] {
    let mut mac = HmacSha256::new_from_slice(key).expect("fixed HMAC key");
    mac.update(b"SummerLink SLB1 one-time room invite");
    mac.finalize().into_bytes().into()
}
fn invite_matches(key: &Key, tag: &[u8; 32]) -> bool {
    let mut mac = HmacSha256::new_from_slice(key).expect("fixed HMAC key");
    mac.update(b"SummerLink SLB1 one-time room invite");
    mac.verify_slice(tag).is_ok()
}
struct PendingInvite {
    tag: [u8; 32],
    role_key: Key,
    session: u64,
    expires: u64,
    room_expires: u64,
}
#[derive(Default)]
pub struct Broker {
    invites: BTreeMap<String, PendingInvite>,
}
pub struct Created {
    pub room: String,
    pub session: u64,
    pub host_key: Key,
    pub invite: Key,
    pub expires: u64,
}
pub struct Joined {
    pub room: String,
    pub session: u64,
    pub guest_key: Key,
    pub expires: u64,
}

impl Broker {
    pub fn prune(&mut self, now: u64, region: &mut Region) {
        self.invites.retain(|_, invite| now < invite.expires);
        region.prune(now);
    }
    pub fn create(
        &mut self,
        now: u64,
        region: &mut Region,
        mut random: impl FnMut() -> Option<Key>,
    ) -> Option<Created> {
        self.prune(now, region);
        if self.invites.len() >= MAX_ROOMS {
            return None;
        }
        let id = random()?;
        let host_key = random()?;
        let guest_key = random()?;
        let invite = random()?;
        // Fail closed on entropy failure or accidental duplicate material.
        let values = [id, host_key, guest_key, invite];
        if !crate::varied_key(&host_key)
            || !crate::varied_key(&guest_key)
            || !crate::varied_key(&invite)
            || values.contains(&[0; 32])
            || values
                .iter()
                .enumerate()
                .any(|(i, v)| values[..i].contains(v))
        {
            return None;
        }
        let room = hex(&id[..8]); // 16-character opaque identifier
        let session = u64::from_be_bytes(id[8..16].try_into().expect("fixed slice"));
        let expires = now.checked_add(ROOM_MS)?;
        let invite_expires = now.checked_add(INVITE_MS)?;
        if self.invites.contains_key(&room)
            || !region.provision(now, &room, session, [host_key, guest_key])
        {
            return None;
        }
        self.invites.insert(
            room.clone(),
            PendingInvite {
                tag: invite_mac(&invite),
                role_key: guest_key,
                session,
                expires: invite_expires,
                room_expires: expires,
            },
        );
        Some(Created {
            room,
            session,
            host_key,
            invite,
            expires,
        })
    }
    pub fn join(
        &mut self,
        now: u64,
        region: &mut Region,
        room: &str,
        invite: Key,
    ) -> Option<Joined> {
        self.prune(now, region);
        let p = self.invites.get(room)?;
        if !invite_matches(&invite, &p.tag) {
            return None;
        }
        let p = self.invites.remove(room)?;
        Some(Joined {
            room: room.into(),
            session: p.session,
            guest_key: p.role_key,
            expires: p.room_expires,
        })
    }
    /// This method must only be called after the private local IPC boundary
    /// checks. The UDP service never dispatches SLB1.
    pub fn handle(
        &mut self,
        now: u64,
        region: &mut Region,
        endpoint: SocketAddr,
        request: &[u8],
        random: impl FnMut() -> Option<Key>,
    ) -> Option<String> {
        if request.len() > MAX_REQUEST || !region.permits_service_endpoint(endpoint) {
            return None;
        }
        let s = std::str::from_utf8(request).ok()?;
        if s == "SLB1 create" {
            let c = self.create(now, region, random)?;
            Some(format!(
                "SLB1 created {} {:016x} {endpoint} {} {} {}",
                c.room,
                c.session,
                hex(&c.host_key),
                hex(&c.invite),
                c.expires - now
            ))
        } else {
            let f: Vec<_> = s.split(' ').collect();
            if f.len() != 4 || f[0] != "SLB1" || f[1] != "join" || unhex::<8>(f[2]).is_none() {
                return None;
            }
            let c = self.join(now, region, f[2], unhex(f[3])?)?;
            Some(format!(
                "SLB1 joined {} {:016x} {endpoint} {} {}",
                c.room,
                c.session,
                hex(&c.guest_key),
                c.expires - now
            ))
        }
    }
}
