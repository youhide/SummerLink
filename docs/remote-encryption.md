# Encrypted remote datagram transport

**Offline foundation only.** SLE1 is a separate, explicitly selected codec for eventual remote multiplayer. It is exercised by the explicit [SLR2 loopback encrypted room path](../server/encrypted-room.md), including direct portable C SLR2 clients and the Linux reference peer’s loopback fixture mode. The native path has been exercised with OpenSSL on one peer and official Mbed TLS on the other. An independent encrypted-only ESP32 engineering profile and explicit SLR2 private-interface listener have now been built and policy-tested. Ordinary firmware paths, existing regional rooms, discovery and consumer releases do not enable it. No actual private NIC or physical ESP32 has executed the encrypted path. The current private-LAN SLN3 and SLR1 paths remain unchanged. No public listener, NAT service or deployment is added.

## Security boundary

The current LAN path authenticates inputs but does not encrypt them. A remote relay should not need the game secret or the controller data. SLE1 provides an initial end-to-end encryption layer while retaining the existing bounded input authentication and replay checks. It assumes two cooperating endpoints already share a fresh 256-bit game key through a separate trusted provisioning mechanism. It uses [AES-256-GCM](https://csrc.nist.gov/pubs/sp/800/38/d/final) and [HKDF-SHA256](https://www.rfc-editor.org/rfc/rfc5869) built from vetted HMAC, with [OpenSSL EVP](https://docs.openssl.org/3.0/man3/EVP_EncryptInit/) and [Mbed TLS GCM](https://mbed-tls.readthedocs.io/projects/api/en/v3.6.4/api/file/gcm_8h/) adapters. No AES, GCM or SHA primitive is hand-written.

1. Both roles derive their handshake authentication key as HMAC-SHA256(game key, ASCII `SummerLink SLE1 handshake key`). Existing SLN3 HELLO and PROOF framing is used, but the domains differ: a normal LAN PSK cannot authenticate a remote-mode handshake. A valid proof must name the local fresh CSPRNG challenge.
2. Once the mutual role/session challenge exchange establishes, HKDF-Extract uses the exact 32-byte salt `nonce(role0) || nonce(role1)` and original game key as IKM. HKDF-Expand uses ASCII `SummerLink SLE1 AES-256-GCM` followed by the big-endian 64-bit session and one sender-role byte, deriving a separate 32-byte key for each sender (one SHA-256 output block). The original game key and KDF scratch are cleared after derivation.
3. Each outgoing input receives a fresh SLN3 sequence number. The complete authenticated SLN3 input record is then encrypted; the SLE1 header is associated data. The 96-bit GCM IV is four zero bytes followed by the big-endian sequence. Separate directional keys and fresh challenge transcripts isolate roles and new runtimes. Repeated input windows receive a new sequence, never a repeated GCM IV under the same key.
4. The receiver rejects invalid framing, wrong role/session, out-of-range counters and already-seen or too-old sequence numbers without changing replay state. Only successful GCM authentication, a matching decrypted inner sequence and the existing SLN3 authentication/replay validation can deliver input or advance its receive state. Unverified plaintext stays inside a cleared scratch buffer. Plain SLN3 INPUT is rejected even if its HMAC is valid; only domain-separated HELLO/PROOF are permitted unencrypted.
5. Each direction is limited to 2^24 encrypted records. Exhaustion, crypto failure on send or session timeout terminates the state and clears its traffic and handshake keys. There is no automatic rekey, nonce wrap, fallback, or session resume. A new session must be explicitly arranged with fresh CSPRNG material. Do not copy or reinitialize a live codec state or reuse a runtime challenge.

## Wire record

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | SLE1 magic |
| 4 | 1 | Sender role (0 or 1) |
| 5 | 1 | Reserved, zero |
| 6 | 2 | Encrypted inner record length, big-endian |
| 8 | 8 | Session identifier, big-endian |
| 16 | 8 | Record sequence, big-endian |
| 24 | variable | AES-256-GCM ciphertext containing complete SLN3 INPUT |
| after ciphertext | 16 | GCM authentication tag |

Maximum record size is 182 bytes. Metadata (length, session, role, sequence and handshake challenge) remains visible; SLE1 protects game input contents, not traffic analysis. The PSK design does not provide forward secrecy or independent human identity authentication. Compromised authorized peer credentials remain a security risk. Endpoint/source binding, congestion and rate limits belong to an independently reviewed network adapter; the codec alone does not authenticate an IP address or prevent denial of service.

## Reproducible acceptance

Run the normal and sanitized portable suites with `sh scripts/preflight.sh`. To also exercise cross-library wire interoperability, provide the official Mbed TLS include and libmbedcrypto paths as documented in [preflight](readiness.md). The SLE1 suite sends 1,024 encrypted datagrams over real connected Linux loopback sockets, verifies both directions and rejects 1,024 repeated datagrams plus too-old records. It checks an AES-GCM known-answer vector, a fixed independently computed KDF fixture, key dependence on either challenge, new keys after fresh transcript, live-peer rejection of unilateral reboot, ciphertext/header mutations at every byte, truncated prefixes, direction/session, contradictory authenticated outer/inner sequence, plaintext downgrade, repeated input with fresh counters, exhaustion and timeout clearing. The cross-library variant uses OpenSSL for one role and official Mbed TLS for the other. All fixtures use public test keys only.

## External network integration remains disabled

The existing SLR1 regional relay accepts SLN3-shaped game packets and does not forward SLE1 records. The separate SLR2 loopback and encrypted-only private-interface service policies and SLB2 role records implement explicit encrypted-room admission and opaque sealed forwarding; normal LAN rooms cannot downgrade or join that mode. Remote use still needs secure authenticated key/invite distribution, congestion/abuse limits, NAT and regional discovery behavior, actual private-NIC and firmware interoperability, along with hardware validation. A public directory or relay must not learn the game key. These are release blockers, not features delivered by this codec. This construction has not received independent security review; do not expose an Internet listener or ship consumer firmware on the basis of these offline tests.
