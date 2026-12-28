# Regional rooms and restricted relay

This guide describes existing SLR1 rooms. A separate [explicit encrypted room mode](encrypted-room.md) exists with separate loopback and explicitly private-interface engineering policies; it does not change the legacy SLR1 path.

The regional node operates independently of the directory. Optional [catalog registration](discovery.md) uses the same bound socket and never blocks room traffic. It handles two authenticated room participants, discovers their observed UDP endpoints and optionally forwards bounded game datagrams. A peer can use the returned endpoint for direct communication in a future connectivity client. This is a local service milestone, **not automatic public matchmaking, NAT traversal or Internet play**.

```text
              optional directory (catalog only)
                       :
        regional service: room admission + rendezvous
              /                         \
      authenticated role 0        authenticated role 1
              |                         |
              +----- direct SLN3 -------+  preferred when feasible
              +---- restricted relay ---+  alternate path
```

The role keys authenticate requests and responses at the regional hop. The separate SLN3 game key stays with both players; the regional node never receives it. SLN3 authenticates game traffic but does not encrypt it. The relay checks framing and room/session/role consistency only, not the inner tag, game compatibility or gameplay correctness.

## Limits

| Control | Local implementation |
|---|---|
| Rooms | 16 pre-enrolled rooms maximum; two roles each |
| Session lifetime | 120 seconds from process provisioning; absolute expiry, no renewal |
| Admission | Unique nondegenerate 256-bit role keys; 128-bit fresh challenge, five-second pending deadline |
| Endpoint | Observed IPv4 UDP source after proof; one endpoint per role, disjoint endpoints, no rebinding |
| Replay | Independent 64-sequence acceptance window for each bound role; no sequence wrap |
| Rate | 120 authenticated requests per role per monotonic fixed second; a second boundary can allow two adjacent bursts |
| Packet size | 512-byte outer cap; 88–142-byte inner SLN3 datagram with consistent header and payload length |
| Destination | Other authenticated role in this same room, never caller-supplied |
| Network | Loopback default; explicit verified [private-LAN mode](private-lan.md); no arbitrary forwarding or public listener |

Static rooms are supported; [local dynamic room provisioning](rooms.md) is available through a separate owner-private mailbox. There is no public room search or unauthenticated participant listing. No data is queued or retransmitted by the service. Lost datagrams are the responsibility of the endpoint protocols. An expired room stays unavailable; dynamic provisioning can reclaim its bounded slot with fresh room credentials. A restart loses all bindings and uses new random admission challenges; stale signed requests cannot match the new challenges. Reuse neither room credentials nor a game session for new matches.

## Run locally

From `server/`, run `cargo build --locked`. Create a private room file **outside the repository** with four space-separated fields per row: room ID, nonzero game session (exactly 16 lowercase hexadecimal characters), unique role 0 key and unique role 1 key (64 lowercase hexadecimal characters each). The following creates fresh example local credentials; the session must match both cooperating clients.

```sh
umask 077
mkdir -p "$HOME/.summerlink-local"
cd "$HOME/.summerlink-local"
session="$(openssl rand -hex 8)"
key0="$(openssl rand -hex 32)"
key1="$(openssl rand -hex 32)"
printf 'room-a %s %s %s\n' "$session" "$key0" "$key1" > rooms.local
unset session key0 key1
```

Run the built binary (with its actual path):

```sh
summerlink-directory region 127.0.0.1:46001 "$HOME/.summerlink-local/rooms.local"
```

A room becomes unavailable after its absolute deadline. Local packet-level clients are exercised by the tests, not a public firmware setup screen. A directly configured service works without the directory.

## SLR1 wire format

ASCII fields separated by one space, with no newline. All hexadecimal is lowercase. The 64-character HMAC-SHA256 tag is appended after a single space; it covers the exact preceding ASCII body. The body includes the message kind to separate request and response authentication. Each role uses its own key.

| Kind | Body fields after `SLR1` |
|---|---|
| Hello | `hello ROOM ROLE CLIENT_NONCE` |
| Challenge | `challenge ROOM ROLE CLIENT_NONCE CHALLENGE` |
| Proof | `proof ROOM ROLE CHALLENGE` |
| Ack | `ack ROOM ROLE CHALLENGE` |
| Peer request | `peer ROOM ROLE CHALLENGE SEQUENCE` |
| Peer response | `peer-at ROOM ROLE CHALLENGE SEQUENCE OBSERVED_PEER_ADDRESS` |
| Relay request | `data ROOM ROLE CHALLENGE SEQUENCE INNER_HEX` |
| Relay delivery | `from ROOM SENDER_ROLE RECEIVER_CHALLENGE SENDER_SEQUENCE INNER_HEX` |

The room ID is at most 16 lowercase letters, digits and hyphens, beginning with a letter or digit. ROLE is 0 or 1. Nonces are 32 hexadecimal characters; sequence numbers are 16 hexadecimal characters, excluding zero and all ones. The relay signs deliveries with the receiver's role key and challenge. Clients must verify that binding and apply their receive replay check, then pass the preserved bytes to SLN3 for its independent key, peer nonce, role, sequence, and session checks. The relay does not consume or rewrite inner game messages.

## Validation

```sh
cargo test --locked --test region
cargo test --locked --test region_process
```

The regional service and two independent peer processes exercise real localhost UDP sockets. Tests discard initial challenge and acknowledgement responses, recover both, discover a peer, deliberately omit a data sequence, forward two out-of-order authenticated SLN3 control datagrams without changing their bytes, and reject duplicate, malformed and forged outer packets. The receiver independently verifies the inner game HMAC with a test-only key never passed to the regional process. State tests also cover source mismatch, same-source role conflicts, wrong game session/role, replay-window boundary, stale proof and restart challenges, rate limit, absolute expiry and maximum room capacity.

## Remaining work

Direct authenticated LAN remains the available standalone firmware path. The optional C regional mode is cross-built, and the explicit private-LAN server mode is policy-tested; physical interoperability remains unverified. Before remote use, a reviewed authenticated/encrypted control and relay transport, operator identity and key provisioning/rotation, compatibility negotiation, firmware adapter integration, client-driven direct connectivity testing, NAT handling, public abuse limits and relay selection are required. The default implementation is loopback-restricted; the private-LAN mode is not Internet-capable. No service is deployed and no player statistics are collected.
