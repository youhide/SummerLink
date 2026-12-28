# Authenticated LAN sessions

![Challenge-bound multiplayer input path](../assets/auth.svg)

SummerLink authenticates its local UDP multiplayer traffic with **HMAC-SHA256**, using the existing official ESP-IDF Mbed TLS implementation and its constant-time tag comparison. The portable tests also use OpenSSL and verify cross-library interoperability. No encryption is implemented: inputs, session ID, player index and nonces are visible to a LAN observer. This is not an Internet transport, NAT traversal system, matchmaking service or substitute for verified game identity.

## Setup and session gate

Enter a fresh, high-entropy 256-bit shared key into both bridges through [local UART setup](local-setup.md). The key is an exact 64-character hexadecimal value, not a password or session ID. Generate it privately with a cryptographically secure random source, keep it out of shell logs and shared chats, and use it only for this SummerLink session. Runtime configuration clears its temporary buffers; the firmware stores the live authentication key only in RAM and wipes it when stopping the session.

Each ESP32-S3 generates a fresh 128-bit challenge using `esp_fill_random` after station Wi-Fi is active. The configured peer must be on the actual directly connected private IPv4 subnet. Before any application write, the bridge requires:

1. The SC64 read-only identity/version probe.
2. A matching local cooperative-game frame-zero input window.
3. A valid authenticated peer proof naming the bridge's fresh local challenge and opposite player role.

Both sides periodically send authenticated HELLO messages and answer with PROOF messages. Receiving an old HELLO alone cannot establish, reset or replace a session. The receiving bridge accepts a peer only on a valid proof that binds both challenges and the explicit session ID. Once established, a different peer challenge is refused. Matching HELLO retransmissions can trigger another proof but cannot refresh data or game-progress deadlines.

The socket may receive authenticated input before both proofs have arrived, but such input cannot reach the cartridge until the receiving bridge has established its peer. Redundant input windows recover from dropped startup packets.

## Wire format

All multibyte integers are big-endian. The protocol uses a fixed 56-byte header, an optional SL02 input payload of at most 54 bytes, and a full 32-byte HMAC tag over the header and payload. Maximum datagram size: 142 bytes.

| Offset | Field | Bytes |
|---:|---|---:|
| 0 | Magic: SLN3 | 4 |
| 4 | Type: 1 HELLO, 2 PROOF, 3 INPUT | 1 |
| 5 | Sending player (0 or 1) | 1 |
| 6 | Payload length | 1 |
| 7 | Reserved, must be zero | 1 |
| 8 | Explicit session ID | 8 |
| 16 | Packet sequence (zero for control) | 8 |
| 24 | Sender challenge | 16 |
| 40 | Receiver challenge (zero for HELLO) | 16 |
| 56 | SL02 payload; INPUT only | 0–54 |
| 56 + length | Full HMAC-SHA256 tag | 32 |

HELLO and PROOF contain no payload. The HMAC covers the product-specific magic, type, direction, session, sequence, challenges and data. Input uses nonzero monotonically increasing sequences; the terminal counter is never used and exhaustion ends the session. A bounded 64-packet replay bitmap allows reordering but rejects duplicates and older packets outside the window. The inner SL02 player/session/length and cumulative progress bounds are validated before changing replay state. Packets with invalid tags, malformed envelopes, wrong role/session/challenge or stale counters never reach the SC64 input relay.

## Liveness

HELLO is retried every 250 ms before authentication; proofs are rate-bounded to at most one per 50 ms. The bridge aborts after 60 seconds without establishing the peer, five seconds without a fresh authenticated input packet after establishment, or 15 seconds without advancing the peer’s cumulative consumed-frame progress. A retransmitted input window or newly captured but unconsumed input may prove transport activity, but **does not extend game-progress liveness**. Replayed packets and proof/hello traffic extend neither deadline. Conflicting live game inputs also terminate. On failure, the session is not replayed or automatically rearmed; provision a fresh key and session ID.

## Version compatibility

SLN3 carries SL02 windows with cumulative consumed-frame progress. The earlier SLN2/SL01 pair is deliberately incompatible and rejected even when signed by a valid shared key; firmware and the cooperating game must be rebuilt from a matching revision. Rebooted peers with fresh challenges cannot replace an already established session. Both sides must stop and explicitly authorize a new session.

## Threat model

Authentication proves knowledge of the shared key, not the identity of a particular N64 program or physical player. A malicious device possessing the key can impersonate a peer; a hostile LAN can still block traffic or attempt denial of service. This design is for an isolated development LAN. The separate [SLE1 encrypted datagram foundation](remote-encryption.md) is offline-tested and not enabled in LAN firmware or regional listeners. Keep UDP ports unexposed; a reviewed encrypted transport, negotiation of game/build identity, secure invitations and broader network resilience remain separate work.

## Reproducible validation

The Linux authentication test uses existing OpenSSL HMAC and constant-time comparison. The cross-library test uses the same Mbed TLS backend as the ESP-IDF firmware. Both pass the RFC 4231 HMAC-SHA256 test vector, produce byte-identical authenticated HELLO datagrams, and interoperate in both directions. Tests inject handshake loss, wrong keys, forged tags, reflected direction, old session/challenge, malformed inner payload, exact 63/64 packet replay-window boundaries, sequence exhaustion and liveness faults.

The end-to-end two-game mock cartridge harness now uses actual authenticated UDP sockets on Linux: 2,048 ticks per peer, 4,096 valid authenticated input datagrams, four control packets, 16 rejected forged datagrams, 32 rejected replays, 1,365 deliberately omitted sends/blocked ticks and identical final input digest `8a38a86951035d78`. All ten portable suites and ASan/UBSan pass. This does not measure physical USB/Wi-Fi latency.

```sh
make test
make sanitize
# With the official Mbed TLS source built natively:
make test-crypto MBEDTLS_INCLUDE=/path/to/mbedtls/include MBEDTLS_LIB=/path/to/libmbedcrypto.a
```

The interoperability test was run against the Mbed TLS source pinned by ESP-IDF v5.4.2, commit `601990b1d81510a135da9bb0476d6ed3cb8c011b`.

## References

- [ESP-IDF ESP32-S3 random number generation](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/system/random.html) — radio-enabled hardware entropy and `esp_fill_random`.
- [ESP-IDF Mbed TLS integration](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/protocols/mbedtls.html).
- [Pinned ESP-IDF Mbed TLS HMAC API](https://github.com/espressif/mbedtls/blob/601990b1d81510a135da9bb0476d6ed3cb8c011b/include/mbedtls/md.h).
- [Pinned Mbed TLS constant-time comparison API](https://github.com/espressif/mbedtls/blob/601990b1d81510a135da9bb0476d6ed3cb8c011b/include/mbedtls/constant_time.h).
- [RFC 4231 HMAC-SHA test vectors](https://www.rfc-editor.org/rfc/rfc4231).
