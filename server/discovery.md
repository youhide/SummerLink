# Service discovery and selection

The directory is optional. A regional service can be configured with its own catalog identity and a private heartbeat key, or run standalone. The service sends registration and renewal packets from its actual listening UDP socket. The catalog records the source address of the proved registration; the advertised service endpoint is not supplied by client configuration or by a separate heartbeat process.

```text
 catalog: SLD1 registration and leases
                 |
      observed source address
                 |
 regional service (one UDP socket)
     SLD1 -> catalog replies
     SLP1 -> same-size ping response
     SLR1 -> room and relay
                 ^
            discovery client
```

The registration state machine uses a five-second attempt deadline, 250 ms retry spacing and ten-second renewal interval. It only accepts authenticated replies from the configured catalog address, matching the currently active client nonce or challenge. It never blocks the regional receive loop while awaiting the catalog. The service can continue handling rooms when the optional catalog is unavailable.

A live lease for one observed UDP endpoint excludes other identities claiming that same endpoint. Catalog restarts drop all leases; stopped services disappear after 30 seconds. A lease indicates recent authenticated registration, not room availability or game readiness.

## Client selection

- `list CATALOG:PORT` parses at most 16 valid entries with unique node IDs and endpoints, bounded labels and positive lease lifetimes. It rejects malformed replies in full. The catalog is not a trust root for games or operators.
- `select CATALOG:PORT` retrieves the directory snapshot and sends one short challenge per candidate from a local UDP client socket. Each attempt has a 250 ms deadline; the complete sequential probe phase is bounded by 16 attempts. Expired entries and endpoints without matching responses are omitted.
- `probe REGION:PORT` measures a directly configured service and needs no catalog.

Selection emits `SLD1 measured` followed by `ID REGION ENDPOINT RTT_US`, sorted by measured round-trip duration; ties sort by node ID. The measurements are single local samples, not geographical latency, gameplay latency, available room counts, or a match-quality guarantee. They are not persisted.

All addresses are IPv4 loopback only. A ping is exactly 20 bytes: four ASCII bytes `SLP1` and a fresh 16-byte random nonce. A response is exactly 20 bytes: `SLQ1` and the same nonce, sent only to the observed source. Invalid sizes, all-zero nonces, other markers and non-loopback sources are refused. The client accepts only the matching nonce from its connected endpoint. This provides a bounded, non-amplifying reachability probe, not service identity authentication; room admission still requires its independently provisioned role key.

## Reproducible local tests

```sh
cargo test --locked --test discovery
cargo test --locked --test loopback
```

The first suite exercises challenge and acknowledgement loss, wrong-source and stale responses, retries, renewal scheduling, expiration, unique endpoint enforcement, strict list parsing and exact-size nonce-echo matching. The second starts a real catalog process, two independent regional service processes and the client executable. It checks that both discovered addresses are the actual room service endpoints, admits a room HELLO at a listed endpoint, measures and sorts reachability, stops one regional service while its catalog lease is still present, and confirms that it is no longer selected. Direct probing still works after the catalog stops.

The ESP32 firmware does not use this selection path yet. Remote identities, encryption, authenticated public directory replies, abuse controls, repeated quality measurements and automatic direct-versus-relay connectivity selection remain to be designed. No Internet endpoints or external services are accessed.

## Authenticated owner-private Stadium discovery (SLD2)

The optional owner staging directory is a **separate protocol and explicit
command family**. Legacy SLD1 remains IPv4 loopback-only. SLD2 accepts only
pre-enrolled operators with distinct node keys, and a separate owner-reader
key authenticates queries and replies. A reader key is an owner-trusted
shared HMAC credential, not a public trust root. Do not distribute it to
unknown players. Region and allowed profile are owner-authored catalog
metadata; a server registration must prove the same enrolled profile. A node
cannot advertise an arbitrary region, endpoint, load, player count, room,
invitation or game key.

The catalog observes the source of the regional service's own listening
socket, challenges and authenticates registration, and exposes only node ID,
region label, allowed profile, observed IP/port and remaining 30-second
lease. Renewal, challenge and duplicate-proof handling retain the existing
bounded schedule. Readers send a signed fresh nonce and canonical local
endpoint; the catalog verifies that this matches the observed source and
signs the reply over that source and nonce. Replies from other sources,
wrong keys, malformed metadata, stale nonce and out-of-scope endpoints are
rejected. The owner query path is bounded to 16 accepted queries/second and
64 recent source/nonce pairs; duplicate queries still in that window are
rejected, and replayed replies cannot match a fresh reader challenge. Node
registration keys, room admission keys and game secrets never appear in a
listing. There is no unauthenticated SLD2 listing or self-registration.

A probe is still a same-size nonce echo **reachability measurement**, not
cryptographic proof of node identity, free-room capacity, Internet latency
or physical game readiness. Authentic catalog metadata plus the exact
source-bound response identify an enrolled service; independent SLR2/SLE1
credentials remain mandatory for game admission. A staged service may have
an empty owner-private room file: its listing indicates reachability, not
that a playable room exists.

### Prepare the owner keys locally

In an owner-only directory, prepare `nodes.local` containing one enrolled
operator per line (`ID REGION PROFILE`), with no keys and at most sixteen
entries. Region labels are configurable, not measured geography. The first
implemented owner staging service is `stadium`, an encrypted-only profile.
Other accepted labels are reserved for separately enrolled `lan` and
`encrypted` service profiles; do not label a Stadium service as another
profile. The node must register the owner-enrolled profile.

```sh
umask 077
base="$HOME/.summerlink-local"
mkdir -m 700 "$base" # omit if this owner-only directory already exists
# Nonsecret, owner-authored staging labels. Choose your own.
printf '%s\n' 'node-a local-staging stadium' 'node-b local-staging stadium' > "$base/nodes.local"
cargo run --manifest-path server/Cargo.toml --locked -- prepare-owner-catalog \
  "$base/nodes.local" "$base/owner-catalog"
```

The fresh owner-only directory contains `catalog.local` (all enrollment keys
and the reader key), `reader.key` (only the reader key), `nodes/ID.key` (each
operator's independent registration key) and a nonsecret `READY` receipt
published last. Each file is mode 0600; no credential is printed, no network
listener is started, no existing directory overwritten. Do not reuse an
incomplete directory or share the catalog config with players or node
operators. Give each reviewed operator only its own node key. The reader key
is for trusted owner staging clients only. Do not reuse reader/node keys as
room or game keys; the registered Stadium node also rejects its own
registration key if it appears in a room row.

### Loopback engineering path

Run these commands in separate terminals on Linux; use an empty mode-0600
room file for staging or a matching private Stadium room config. All addresses
here are loopback, and no device, public listener or Internet service is used.

```sh
cargo run --manifest-path server/Cargo.toml --locked -- catalog-owner \
  127.0.0.1:43000 "$base/owner-catalog/catalog.local"
# Before starting a staging node, create an empty private room file only if one does not exist.
(set -o noclobber; umask 077; : > "$base/rooms.local")
# In the regional node terminal (separate exact bound service sockets):
cargo run --manifest-path server/Cargo.toml --locked -- region-stadium-catalog \
  127.0.0.1:43001 "$base/rooms.local" 127.0.0.1:43000 node-a "$base/owner-catalog/nodes/node-a.key"
# In a trusted reader terminal:
cargo run --manifest-path server/Cargo.toml --locked -- list-owner \
  127.0.0.1:43000 "$base/owner-catalog/reader.key"
cargo run --manifest-path server/Cargo.toml --locked -- select-owner \
  127.0.0.1:43000 "$base/owner-catalog/reader.key" stadium
```

`list-owner` prints `ID REGION PROFILE ENDPOINT TTL_MS`. `select-owner`
probes only the requested owner-enrolled profile and prints the same fields
plus `RTT_US`, in measured RTT order (then node ID), omitting expired or
unreachable entries. A node that stops responding is excluded by selection
even if its catalog registration lease has not expired yet.

### Explicit reviewed private-interface staging

These are source paths for a future reviewed private LAN, not consumer or
public activation. Every catalog, node and reader command has an explicit
assigned RFC1918 IPv4 address/port and interface name. Each independently
verifies its local active interface, prefix, same-subnet destinations and
observed sources. Wildcard, public, loopback-as-private, network/broadcast,
self-as-private-peer and other-subnet endpoints are rejected. Interface loss
or change stops the corresponding operation. No port is automatically opened
or forwarded. Use distinct assigned private IPs for catalog, node and reader;
use the loopback path above for one-host offline testing. Example addresses
below are placeholders, not instructions to assume an interface exists.

```sh
cargo run --manifest-path server/Cargo.toml --locked -- catalog-owner-lan \
  192.168.50.10:43000 eth0 "$base/owner-catalog/catalog.local"
cargo run --manifest-path server/Cargo.toml --locked -- region-stadium-catalog-lan \
  192.168.50.20:43001 eth0 "$base/rooms.local" 192.168.50.10:43000 node-a "$base/owner-catalog/nodes/node-a.key"
# On the reviewed owner reader interface:
cargo run --manifest-path server/Cargo.toml --locked -- select-owner-lan \
  192.168.50.10:43000 192.168.50.30:43002 eth0 "$base/owner-catalog/reader.key" stadium
```

Use `list-owner-lan` with the same arguments except the final profile to
inspect the signed listing without probing. To avoid manually copying an
endpoint, explicitly select a known enrolled node ID and prepare a fresh
private room bundle in one step:

```sh
cargo run --manifest-path server/Cargo.toml --locked -- prepare-stadium-room-selected-lan \
  192.168.50.10:43000 192.168.50.30:43002 eth0 "$base/owner-catalog/reader.key" \
  node-a "$base/wifi0.local" "$base/wifi1.local" "$base/stadium-match"
```

This command checks the live authenticated Stadium entry for `node-a`, probes
only that endpoint, rechecks its remaining lease and the local interface,
then invokes the [owner-local room preparation](pair.md#prepare-a-private-stadium-room-in-one-command)
with the observed endpoint. It never contacts a public network, provisions a
running node, distributes game credentials or sends START. The reviewed
operator still receives only the new `region/rooms.local` and explicitly loads
it at the selected node before users start a match. Do not restart a service
that has ongoing matches. Reprepare fresh room credentials for subsequent
runs rather than reusing revoked or expired files.

### Validation and boundary

```sh
cargo test --locked --test owner_discovery
cargo test --locked --test owner_discovery_process
```

The synthetic private policy tests cover scope, owner enrollment and profile
binding, rejection of unauthorized registration, nonce/source-bound signed
queries and replies, metadata tampering, duplicate query rate and absolute
lease expiry and feeds the exact live private Stadium selection into the
owner-local room bundle generator. The real process test starts an owner catalog and two separate
actual Stadium regional services on Linux loopback, prepares enrollment keys,
selects both measured endpoints, admits a room challenge at a listed service,
then excludes the stopped service while its lease is still live. Invalid
private binds fail before opening sockets. No live private-interface test,
hardware activation, public discovery, global matchmaking, public trust root,
Internet NAT traversal or open room creation is claimed.
