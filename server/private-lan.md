# Explicit private-LAN regional listener

The default regional service, catalog, discovery and Linux reference adapter remain loopback-only. The separate `region-lan` command is preparation for a cooperating physical bridge on a reviewed, trusted private network. It does not register with a catalog, announce players, answer discovery pings, or expose a public room-creation interface.

## Address policy

The operator supplies the exact RFC1918 IPv4 address, UDP port (1024–65535) and Linux interface name. The service checks the active interface's assigned address and prefix via the installed iproute2 utility, then requires a matching directly connected main-table link route. No network configuration is modified. The prefix must remain wholly within its RFC1918 block and contain ordinary unicast host addresses (not /31 or /32). Wildcard, loopback, public, link-local, carrier-grade NAT, IPv6, network/broadcast and unassigned addresses fail closed.

The UDP socket binds only the verified address. Source policy rejects packets outside that same subnet, addresses with privileged or zero ports, network/broadcast addresses, and the listener's own address. The interface and route are rechecked on a separate thread every five seconds. A changed address/prefix, disappeared link route, inspection error or stale result (12 seconds) terminates the listener instead of rebinding.

This is Linux address-and-route validation, not packet-level proof of the physical ingress interface. Linux can accept traffic destined to an assigned address through another interface. Use a trusted LAN and appropriate host firewall restrictions for the selected interface/subnet, with no port forwarding, tunnels or routing from untrusted networks. The command does not modify firewall rules, and makes no public-network security claim.

## Local setup

First verify the intended interface and its address with system tools. The following uses example addresses; substitute the actual assigned address, interface and chosen port.

```sh
ip -o -4 address show dev eth0 scope global up
ip -o -4 route show table main scope link
```

Build in `server/` with `cargo build --locked`. Choose a fresh owner-only mailbox and an empty private room configuration for dynamic rooms, or provide a private static room configuration.

```sh
umask 077
mkdir -p "$HOME/.summerlink-local"
mkdir "$HOME/.summerlink-local/lan-mailbox"
touch "$HOME/.summerlink-local/empty-rooms.local"

summerlink-directory region-lan 192.168.50.10:46001 eth0 \
  "$HOME/.summerlink-local/empty-rooms.local" \
  "$HOME/.summerlink-local/lan-mailbox"
```

The private [room workflow](rooms.md) remains entirely local to the operator. The optional mailbox issues fresh role credentials containing exactly the verified regional address/port. Use [paired firmware provisioning](pair.md) to generate separate private UART field files from the two role records. This creates one independent shared game key and preserves distinct role keys. The [optional regional firmware transport](../docs/relay-mode.md) accepts those fields through UART; the local owner must still authorize START manually. Do not send credentials to public issues, logs or the directory. The Linux reference adapter remains loopback-only.

## Security and bounds

Only SLR1 challenge/proof, peer confirmation and restricted relay packets are accepted. Existing per-role HMAC, source-bound challenge, replay window, 16-room / two-role limit, 120-second room expiration, 120 authenticated requests per role per fixed second and 512-byte packet limit remain unchanged. The private mode also caps total ingress work at 4,096 on-subnet packets per fixed second before HMAC verification, with no attacker-keyed state. Packets outside this budget may be dropped; it is not a denial-of-service guarantee.

No private-network catalog registration, unauthenticated node query, room invitation, player count, or ping is exposed. The regional node forwards only to the other authenticated endpoint in its room. Game SLN3 HMAC and replay checks remain end-to-end and separate from role credentials. Neither hop encrypts game datagrams; public/routed Internet use is unsupported.

## Validation and limitation

```sh
cargo test --locked --test private_lan
cargo test --locked --test client_process
```

Native tests exercise exact subnet boundaries, forbidden addresses, assigned-address and directly connected-route parsing, repeat interface verification, private source gating, authenticated two-role relay, replay rejection, local broker endpoint binding, ingress caps and CLI fail-closed behavior. The complete existing separate-process C/Rust game integration remains tested on Linux loopback.

The isolated test environment exposed only loopback and denied netlink inspection and isolated network interface configuration. Therefore the private address and route policy tests use synthetic Linux interface/route records and socket addresses; an actual private-interface bind and physical ESP32 session have **not** been exercised. Run the private mode on a reviewed Linux host before attaching hardware. No service has been deployed.
