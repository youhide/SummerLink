# SummerLink network services

The open/community hosting architecture separates **discovery**, **regional rendezvous** and **game traffic**. Local authenticated LAN multiplayer in the firmware remains independent of all servers. The [encrypted remote datagram foundation](../docs/remote-encryption.md) now interoperates through the explicit [SLR2 encrypted room service](encrypted-room.md), with an additional separate private-interface policy and encrypted-only firmware cross-build. Existing SLR1 and legacy private-LAN listeners do not forward SLE1. The encrypted private first run is an [engineering-only path](../docs/encrypted-private-first-run.md). No external service is enabled. The [owner-local Direct pair helper](pair.md#direct-lan-without-a-server) creates complementary private UART streams without a running server. The [Stadium room preparation helper](pair.md#prepare-a-private-stadium-room-in-one-command) creates and checks a fresh private regional room, two separate role records and both private UART streams in one owner-local step, without exposing credentials or activating a service.

| Plane | Responsibility | Availability |
|---|---|---|
| Directory | Optional catalog of enrolled regional nodes and recently observed reachability | Local prototype implemented |
| Regional node | Local ephemeral room creation/join, explicit admission and authenticated peer rendezvous | Local prototype implemented |
| Direct peers | Input-only synchronized game execution | Authenticated LAN path implemented |
| Relay | Forward authorized session datagrams between two fixed endpoints | Local prototype implemented; encrypted Internet transport and fallback selection planned |

An explicit [authenticated owner-only discovery path](discovery.md#authenticated-owner-private-stadium-discovery-sld2) now stages pre-enrolled Stadium nodes in loopback or a reviewed exact private interface, with measured selection and selected-node room preparation. It remains separate from any public service. A future official catalog could list independent operators without becoming a mandatory control point. Players should be able to select an operator directly. Managed official hosting, donations and sponsorship are possibilities, not services available today.

## Local directory

This is a runnable Linux implementation of the directory's registration and lease logic, **not a public matchmaking service**. The catalog and discovery commands use IPv4 loopback only; they reject non-loopback addresses. The directory maintains at most 16 pre-enrolled operator identities with unique 256-bit keys and configured regions. A node's observed UDP endpoint appears only after answering a fresh, source-bound challenge. The actual regional service performs this registration from the same bound socket that handles rooms, rather than running a separate heartbeat client. A heartbeat renews a 30-second lease; an expired node disappears. A duplicate response can recover an acknowledgement but never renews a lease. A new source waits for an existing lease to expire. After catalog restart, all previous leases and pending challenges disappear.

The region is operator configuration, not authenticated geography. Health is only a recent authenticated round trip to the directory, not proof of serving matches, available bandwidth or player count. No node supplies player counts, load, advertised URL or arbitrary destination. The catalog makes no outgoing probes. Catalog listing is intentionally local and unauthenticated.

Authentication is HMAC-SHA256 with a full 32-byte tag, using [RustCrypto HMAC](https://docs.rs/crate/hmac/0.12.1) and [SHA-256](https://docs.rs/crate/sha2/0.10.9). The Linux client and catalog obtain independent 128-bit random nonces from the operating system. One pending challenge per node expires after five seconds. Replay, invalid tags, wrong endpoints and malformed packets cannot create or renew a lease. The UDP wire format is `SLD1`; it is separate from the LAN game protocol. There is no confidential transport; loopback does not protect from other privileged local processes.

## Reproduce on Linux

Use a recent Rust toolchain with Cargo, rustfmt and Clippy. The host interoperability test also needs a C11 compiler and OpenSSL development headers/library. The lockfile records dependency versions. No service account, firmware, physical device or CI runner is needed.

```sh
cd server
cargo test --locked
cargo fmt --check
cargo clippy --locked --all-targets -- -D warnings
```

For a manual loopback test, use a private directory outside the repository. The files below contain fresh generated secrets; do not commit or share them. Requires OpenSSL CLI for key generation only.

```sh
umask 077
mkdir -p "$HOME/.summerlink-local"
cd "$HOME/.summerlink-local"
openssl rand -hex 32 > north.local
openssl rand -hex 32 > south.local
{ printf 'north europe-west '; cat north.local
  printf 'south america-south '; cat south.local
} > catalog.local
for label in north south; do
  session="$(openssl rand -hex 8)"
  k0="$(openssl rand -hex 32)"
  k1="$(openssl rand -hex 32)"
  printf 'room-a %s %s %s\n' "$session" "$k0" "$k1" > "$label-rooms.local"
done
unset session k0 k1
```

Build from the repository with `cargo build --locked` in `server/`. Run the resulting binary in separate terminals (replace the path to the binary as needed):

```sh
summerlink-directory catalog 127.0.0.1:46000 "$HOME/.summerlink-local/catalog.local"
summerlink-directory region 127.0.0.1:46001 "$HOME/.summerlink-local/north-rooms.local" 127.0.0.1:46000 north "$HOME/.summerlink-local/north.local"
summerlink-directory region 127.0.0.1:46002 "$HOME/.summerlink-local/south-rooms.local" 127.0.0.1:46000 south "$HOME/.summerlink-local/south.local"
summerlink-directory list 127.0.0.1:46000
summerlink-directory select 127.0.0.1:46000
summerlink-directory probe 127.0.0.1:46001
```

The list command shows unexpired node leases, configured regions, observed service endpoints and remaining lease time in milliseconds. The select command measures the responding services and sorts by observed RTT (microseconds); stale/unresponsive entries are excluded. Probe accepts a directly configured endpoint without requiring the catalog. See [discovery protocol and limits](discovery.md). Stop a node to see the lease expire. Catalog config contains one `id region key` record per line. Key files must be regular files without group or other access; keep them out of source control. Neither program logs keys. The service renews periodically from its actual bound endpoint and tolerates ordinary dropped challenge/ack messages with bounded retries. The previous standalone heartbeat command is no longer exposed.

## Regional rooms and relay

The same executable now provides a separate `region` mode with pre-enrolled two-player rooms, authenticated peer endpoint discovery, and bounded forwarding of the existing SLN3 game datagrams. See [protocol, operator setup and local tests](regional.md). The firmware has an optional compile-tested C regional transport mode, and the server has an explicit [private-LAN listener](private-lan.md) with validated source-subnet policy. Actual private-interface execution and physical integration remain unverified. Games retain independent authentication keys and ordinary LAN play is unaffected.

## Private LAN regional listener

The default regional service remains loopback-only. The separate, opt-in `region-lan` command verifies an assigned private IPv4 address and directly connected route, then accepts only authenticated same-subnet room traffic, with no catalog registration or discovery replies. See [private-network setup and limits](private-lan.md) and the [supervised regional first run](../docs/regional-first-run.md). No listener is deployed by this project.

## Local room creation and join

The optional `region-local` mode provisions ephemeral rooms through an owner-private local mailbox. `create-room` generates independent host and guest credentials and a one-time invitation; `join-room` consumes that invitation. Neither the catalog nor UDP exposes credentials. See [local room workflow and limits](rooms.md). This is a Linux provisioning workflow only, not consumer Internet matchmaking.

## Paired firmware setup

The owner-local `provision-pair` helper validates the two generated role records and two private Wi-Fi input files, generates one independent shared game key, and writes separate role-ordered UART field files without printing credentials or issuing START. See [paired provisioning](pair.md).

## Host-side relay adapter

The Linux reference adapter reads a private generated role credential, performs SLR1 admission and peer confirmation, and bridges opaque SLN3 datagrams between a configured local game endpoint and the regional service. The existing C SLN3/OpenSSL implementation is exercised through two separate adapter processes. See [reference client setup and validation](client.md). No game key is passed to the relay adapter or regional service.

## Boundaries before external hosting

- Choose and publish the project's distribution license before community redistribution.
- Define enrollment, key rotation/revocation, trust roots, encrypted transport, abuse/rate limits, private address handling and operator requirements before any routed or Internet endpoint is considered. The existing opt-in mode is restricted to a verified directly connected private LAN.
- Extend the local regional rendezvous service with reviewed remote session authorization, independent peer identity and explicit game/build compatibility checks. A directory must not mint gameplay credentials.
- Test authenticated direct connectivity and NAT traversal first; only then expose the restricted relay through an encrypted, quota-limited production transport.
- Define measurement and privacy policies. Do not pretend a registered node represents a player, advertise geographic latency without measuring it, or publish private participant addresses.
- No infrastructure is deployed, no real hosts or players are listed, and the ESP32 firmware does not depend on this service.
