# Linux reference relay adapter

The [encrypted native C client](encrypted-room.md) uses separate SLR2 init/send/receive APIs and is validated directly against the Rust loopback daemon. The C legacy API and existing ESP32 profiles remain SLR1-only. A separate [encrypted-only ESP32 profile](../docs/encrypted-private-first-run.md) cross-builds the private SLR2 API, without physical validation.

This guide describes the existing SLR1/SLB1 client. The [explicit SLR2/SLB2 encrypted room mode](encrypted-room.md) is a separate path with no fallback; Linux reference adapters are loopback-only and the private firmware path has offline policy coverage, not real NIC validation.

The reference adapter connects a cooperating host game endpoint to a regional node using a private role credential created by the [room broker](rooms.md). It is an actual transport adapter, not an implementation of the game state machine.

```text
 C SLN3 endpoint (game key)         C SLN3 endpoint (game key)
         | opaque SLN3                       | opaque SLN3
  Rust relay-peer (role 0 key)        Rust relay-peer (role 1 key)
         |           authenticated SLR1      |
         +------------ regional node --------+
                       (role keys only)
```

The game's end-to-end authentication key is known only to the cooperating game peers. The adapter and region do not read or mint it. The adapter checks the outer transport but cannot authenticate game inputs; the final game endpoint must still verify the inner SLN3 HMAC, peer nonce, session, role and replay sequence. SLN3 is authenticated, not encrypted.

## Use locally

Start the regional service, create a room, and join its invitation as described in [room creation](rooms.md). The resulting private host and guest files each contain the room ID, game session identifier, observed regional endpoint, role, and role key. Their permissions must exclude group and other access.

Run two adapters with distinct loopback UDP ports. Each listens at its own local endpoint and accepts game datagrams only from the explicitly configured local game address, using a connected UDP socket. A cooperating game process listens at the game endpoint and sends its SLN3 datagrams to the adapter.

```sh
summerlink-directory relay-peer "$HOME/.summerlink-local/host.local" \
  127.0.0.1:46101 127.0.0.1:46201
summerlink-directory relay-peer "$HOME/.summerlink-local/guest.local" \
  127.0.0.1:46102 127.0.0.1:46202
```

The role credential file is not passed to the game process. The game must use the matching session identifier and role and establish its own fresh shared game authentication secret out of band. The CLI takes only a path and local endpoints; it does not print credentials or game datagrams. The local game-facing port is restricted by source address, not by a separate local HMAC. The loopback-only same-user trust boundary remains in force.

## State and bounds

- The adapter retries authenticated SLR1 HELLO and PROOF at 250 ms intervals. It only accepts a correct role-bound challenge matching its fresh client nonce and a signed acknowledgement matching that challenge.
- After admission it polls for a peer with authenticated sequence-numbered requests. The response must match the outstanding request, local challenge and role. No gameplay datagrams are forwarded before peer confirmation.
- Admission and peer readiness have a 15-second combined deadline. On timeout or monotonic clock regression the adapter fails closed. Restarting does not silently reclaim the old server-side binding; create a fresh room.
- Each outgoing outer request uses a fresh nonzero 64-bit sequence without wrap. The adapter limits its receive replay history to 64 sequences and rejects repeated, old or misbound outer deliveries.
- The adapter checks maximum 512-byte outer packets, maximum 142-byte inner packets, exact SLN3 framing, room game session and sender role. The authenticated inner bytes remain unchanged.
- A delivery must come from the configured regional endpoint, name the opposite role, carry the receiver's current admission challenge and pass outer HMAC verification. Wrong source, tag, role, nonce, session, invalid framing and outer replays are dropped.
- There is no delivery acknowledgement for game data and no hidden retransmission queue. The SLR1 ACK is for admission only. The existing SLN3 game layer owns input recovery, end-to-end authentication and liveness.
- Each proxy iteration reads at most eight regional and eight local packets; no game packet backlog is allocated. The process has a 120-second local upper lifetime, independent from the server's earlier absolute room expiry. Game-layer liveness detects a lost or expired room.

## Reproduce the interoperability test

Requires Cargo, a C11 compiler and OpenSSL development headers/library.

```sh
cd server
cargo test --locked --test client
cargo test --locked --test client_process
```

The process test starts a real regional broker, generates host and guest role keys, consumes the invitation, launches two independently configured Rust adapters, and compiles and runs the existing C SLN3 authentication implementation using OpenSSL. The C endpoints each verify 16 deterministic remote input samples. They also send corrupted inner game authentication tags and replay the same inner SLN3 packet through fresh outer SLR1 request sequences. Each receiver must reject both while still accepting valid inputs. The game secret is a public test fixture in the C test executable only; it is never given to the regional service or reference adapters.

State tests additionally cover admission retries, stale and forged acknowledgement/peer replies, source binding, malformed credential parsing, admission expiration, wrong inner role, an out-of-order outer sequence, duplicate rejection and wrong receiver nonce. The adapter does not infer game authentication from successful relay admission.

A second process test uses the same native C SLR1 codec compiled into firmware directly against the Rust regional node, with both real game authentication endpoints and the same forged/replay assertions. Both paths are entirely Linux loopback. The ESP32 firmware now has an optional [portable C SLR1 transport mode](../docs/relay-mode.md), using the same regional credential fields entered over UART rather than reading Linux role files. Its server counterpart defaults to loopback and now offers an explicit [private-LAN mode](private-lan.md). The Linux reference adapter itself remains loopback-only. Actual private-interface and physical execution remain unverified. Direct-versus-relay selection, NAT traversal, encrypted remote transport, public authorization and real hardware remain separate work.
