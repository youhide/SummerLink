//! Explicit private IPv4 regional listener policy. An address/prefix must
//! match a currently assigned, active interface address before binding.
use std::net::{Ipv4Addr, SocketAddr};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct PrivateSubnet {
    bind: SocketAddr,
    network: u32,
    mask: u32,
    broadcast: u32,
    prefix: u8,
}
pub fn private_endpoint(a: SocketAddr) -> bool {
    matches!(a,SocketAddr::V4(v4) if v4.ip().is_private() && v4.port()>=1024)
}
pub fn interface_name(name: &str) -> bool {
    !name.is_empty()
        && name.len() <= 15
        && name != "lo"
        && name.as_bytes()[0].is_ascii_alphanumeric()
        && name
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-' || b == b'.')
}
impl PrivateSubnet {
    /// Prefix is supplied by the verified OS interface record, not a guess.
    pub fn new(bind: SocketAddr, prefix: u8) -> Option<Self> {
        if !private_endpoint(bind) || prefix > 30 {
            return None;
        }
        let SocketAddr::V4(addr) = bind else {
            return None;
        };
        let octets = addr.ip().octets();
        let min = if octets[0] == 10 {
            8
        } else if octets[0] == 172 {
            12
        } else {
            16
        };
        // A prefix must not include any address outside the RFC1918 block.
        if prefix < min {
            return None;
        }
        let mask = u32::MAX << (32 - prefix);
        let ip = u32::from(*addr.ip());
        let network = ip & mask;
        let broadcast = network | !mask;
        if ip == network || ip == broadcast {
            return None;
        }
        Some(Self {
            bind,
            network,
            mask,
            broadcast,
            prefix,
        })
    }
    pub fn bind(&self) -> SocketAddr {
        self.bind
    }
    pub fn network(&self) -> Ipv4Addr {
        Ipv4Addr::from(self.network)
    }
    pub fn prefix(&self) -> u8 {
        self.prefix
    }
    pub fn accepts(&self, source: SocketAddr) -> bool {
        if !private_endpoint(source) || source.ip() == self.bind.ip() {
            return false;
        }
        let SocketAddr::V4(addr) = source else {
            return false;
        };
        let ip = u32::from(*addr.ip());
        ip & self.mask == self.network && ip != self.network && ip != self.broadcast
    }
}
/// Parse iproute2's one-line IPv4 address listing, restricted to selected
/// active interface and global scope. "global" is Linux address scope, not
/// a public-address allowance; PrivateSubnet further requires RFC1918.
pub fn from_interface_listing(
    bind: SocketAddr,
    interface: &str,
    output: &str,
) -> Option<PrivateSubnet> {
    if !private_endpoint(bind) || !interface_name(interface) || output.len() > 65_536 {
        return None;
    }
    let mut result = None;
    for line in output.lines() {
        let f: Vec<_> = line.split_ascii_whitespace().collect();
        if f.len() < 6 || f[2] != "inet" || f[1].split('@').next() != Some(interface) {
            continue;
        }
        if !f.windows(2).any(|v| v == ["scope", "global"])
            || f.iter()
                .any(|v| matches!(*v, "tentative" | "dadfailed" | "deprecated"))
        {
            continue;
        }
        let (ip, prefix) = f[3].split_once('/')?;
        let ip: Ipv4Addr = ip.parse().ok()?;
        if bind.ip() != std::net::IpAddr::V4(ip) {
            continue;
        }
        if result.is_some() {
            return None;
        }
        result = Some(PrivateSubnet::new(bind, prefix.parse().ok()?)?);
    }
    result
}

/// Require a matching directly connected main-table link route. An address
/// alone (for example, a noprefixroute address) is insufficient.
pub fn has_link_route(subnet: PrivateSubnet, interface: &str, output: &str) -> bool {
    if !interface_name(interface) || output.len() > 65_536 {
        return false;
    }
    let destination = format!("{}/{}", subnet.network(), subnet.prefix());
    output.lines().any(|line| {
        let f: Vec<_> = line.split_ascii_whitespace().collect();
        f.first() == Some(&destination.as_str())
            && f.windows(2).any(|v| v == ["dev", interface])
            && f.windows(2).any(|v| v == ["scope", "link"])
            && !f
                .iter()
                .any(|v| matches!(*v, "via" | "nexthop" | "linkdown" | "dead"))
    })
}
