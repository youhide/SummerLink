# Encrypted regional rooms

**Private engineering mode only.** The encrypted room path integrates the [SLE1 datagram codec](../docs/remote-encryption.md) with a restricted authenticated local relay. An explicit encrypted-only ESP32 profile and separate private-interface listener are available for offline source builds and future supervised engineering validation, but no physical or private-NIC operation is verified. Ordinary firmware, legacy private-LAN listener, broker, public discovery and consumer release do not enable this mode. No external network service is provided.

## Explicit protocol separation

| Mode | Room configuration | Regional wire | Role record | Game datagrams |
|---|---|---|---|---|
| Existing LAN/local relay | Existing four-field room record | SLR1 | SLB1 | SLN3 |
| Encrypted local relay | Explicit `encrypted` room record | SLR2 | SLB2 | Domain-separated SLN3 HELLO/PROOF controls, sealed SLE1 INPUT only |

The loopback encrypted service is started with `region-encrypted LOOPBACK:PORT PRIVATE_ROOMS`; normal `region`, `region-local` and `region-lan` never provision encrypted rooms. That command rejects non-loopback and legacy records. The separate `region-encrypted-lan PRIVATE_IP:PORT INTERFACE PRIVATE_ROOMS` requires the exact verified private interface/address and directly connected route, rejects public/wildcard endpoints, only admits same-subnet sources, and stops on stale or changed interface policy. Neither encrypted command has a broker, catalog registration or discovery pings. The private-interface path has synthetic policy coverage, not actual NIC execution. `relay-peer-encrypted ROLE_FILE LOCAL:PORT GAME:PORT` likewise accepts only SLB2 role credentials and loopback endpoints. Legacy `relay-peer` rejects SLB2. There is no negotiated fallback.

Static encrypted room records have exactly five space-separated fields: `encrypted ROOM SESSION_HEX ROLE0_KEY_HEX ROLE1_KEY_HEX`. Role credentials use `SLB2 credentials ROOM SESSION_HEX REGION_IP:PORT ROLE ROLE_KEY_HEX`. Keep files in an owner-private directory with mode 0600. Use independent fresh 256-bit regional role keys and a fresh game PSK known only to the two game endpoints. The relay and its adapters do not receive the game PSK. The static encrypted path is not a secure Internet invitation or key-distribution service.

## Relay policy

The SLR2 envelope uses the same bounded two-slot admission challenge, source binding, receiver-specific outer HMAC, outer replay window, 120 requests/role per second, 120-second absolute room lifetime and 16-room cap as SLR1. The relay validates the opaque payload's visible role, session, type, length and sequence framing independently of admission. It allows only 88-byte SLN3 handshake controls or a well-shaped SLE1 ciphertext record; plaintext SLN3 INPUT never forwards in an encrypted room. The maximum 182-byte encrypted record fits the 512-byte outer datagram cap, including a maximum-length room identifier.

The regional relay cannot authenticate or decrypt the protected controller content without the game PSK. Shape-valid altered ciphertext may pass its outer admission checks if an authorized role or relay re-signs it. The final endpoint must reject it using GCM and its own SLN3 replay/authentication state. Metadata and handshake control records remain visible; no forward secrecy or traffic hiding is promised. Legacy SLR1 C/ESP32 clients cannot join SLR2 rooms. The portable C library has separate `sl_relay_init_encrypted`, `sl_relay_send_encrypted` and `sl_relay_receive_encrypted` APIs; the encrypted receive requires a 182-byte buffer while the legacy receive keeps its 142-byte contract and refuses encrypted state. The C loopback SLR2 peer hint must be loopback; the distinct private C init requires an already verified local/region private binding and a different same-subnet peer hint. Neither can change the connected destination. The [encrypted private firmware profile](../docs/encrypted-private-first-run.md) accepts only RELAY_ENCRYPTED and uses the private API.

## Reproducible Linux validation

From the repository root, without any device, external interface or service:

```sh
cargo test --manifest-path server/Cargo.toml --locked --test encrypted_region
cargo test --manifest-path server/Cargo.toml --locked --test encrypted_region_process
```

The first test verifies both directions of mode isolation, exact maximum-size records, header and plaintext rejection, authenticated outer replay, wrong endpoints, tampered outer HMACs, and the restriction against encrypted provisioning on a private-LAN listener.

The process test starts one regional daemon, two authenticated Rust relay adapters, and two independent portable C/Linux reference game peers with the explicit loopback encrypted fixture mode. A local proxy observes only clear HELLO/PROOF controls and sealed SLE1 game inputs, rejects unexpected wire types, injects bad outer HMACs and wrong-source requests, re-signs altered ciphertext with an independently valid outer role key, replays a signed outer sequence, and periodically drops/duplicates datagrams. The relay forwards the deliberately corrupted but shape-valid ciphertext opaquely; the endpoint cryptographic checks reject it. A second run removes both Rust host adapters: two actual C game peers perform regional SLR2 admission directly and authenticate/decrypt the game data themselves. When the official Mbed TLS paths are supplied as in [preflight](../docs/readiness.md), role 0 uses OpenSSL and role 1 uses Mbed TLS for both HMAC and AES-GCM. The owner-private SLB2 role files must name the exact connected loopback endpoint, matching role and session, and their key must differ from the game key; legacy or mismatched records are rejected before opening a socket. Both integration paths report the same confirmed state:

```text
tick 120 digest 57162454791adb25 P1 80,176 P2 240,116
```

The portable native SLR2 unit test also checks mode mismatch, maximum encrypted record handling, legacy buffer guard, public peer hint rejection, replay/tamper and timeout zeroization. All five official ESP-IDF profiles cross-build; only the encrypted-only profile links SLE1 and private SLR2. The generated private SLB2 UART streams are tested by the real C encrypted-only parser, with matching game/role keys, private admission and SLE1 authentication. No ESP32 is flashed.

The separate [SLE1 acceptance](../docs/remote-encryption.md#reproducible-acceptance) checks ciphertext/tag mutations and replay state directly, including OpenSSL/Mbed TLS interoperability. The process test uses public fixtures only; no real Wi-Fi credentials or physical hardware are involved. All services are temporary local test processes.

See the [private encrypted engineering plan](../docs/encrypted-private-first-run.md) for exact offline build and local provisioning steps. The private service still requires future actual reviewed NIC/bridge testing.

## Release gates

Actual encrypted ESP32 operation, authenticated remote invitation/key distribution, real private-interface operation, NAT traversal, operator identity/discovery trust, public relay rate/abuse controls, forward-secrecy and independent security review are not delivered by this local path. No public bind, externally reachable relay, automatic fallback or ready-for-use Internet deployment is authorized. The hardware qualification gate remains closed.

## Stadium semantic encrypted room

The [Stadium regional profile](../docs/stadium-regional.md) uses the same
bounded opaque SLR2 packet shape, with a separate end-to-end key domain.
In an encrypted-only, owner-provisioned private room file, the explicit
`stadium ROOM SESSION ROLE0_KEY ROLE1_KEY` row selects a 30-minute absolute
lease for a human rental battle. The ordinary `encrypted` row retains the
two-minute lease. No relay message or heartbeat renews either lifetime.

Private paired role records for this source profile use the SLB3 label
and produce the distinct STADIUM_RELAY local UART selection. The current
encrypted owner-provisioned mode does not expose a public broker or
discovery service. See the Stadium guide for source-only native loopback
reproduction and reviewed physical prerequisites.
