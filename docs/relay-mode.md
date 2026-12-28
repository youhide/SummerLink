# Optional regional firmware transport (SLR1)

This firmware configuration is SLR1-only. The separate [portable C SLR2 client](../server/encrypted-room.md) has been tested on Linux, and a distinct [encrypted-only ESP32 engineering profile](encrypted-private-first-run.md) has been built with separate provisioning and private SLR2 policy. This legacy SLR1 guide does not enable or validate that path. Neither profile has been executed on hardware.

The ESP32-S3 firmware now contains the portable C SLR1 client state machine in addition to ordinary direct SLN3 transport. The regional hop authenticates admission and datagrams independently of the end-to-end SLN3 game HMAC. The regional role key never becomes the game authentication key.

```text
 cooperating N64 / SC64
           |
  existing SL02 input relay
           |
  existing SLN3 game authentication
           |
           +---- DIRECT: private peer socket
           |
           +---- RELAY: SLR1 outer envelope -> regional node
```

**Status:** portable C interoperability with the Rust regional service has been tested over Linux loopback, and the optional firmware has been cross-built using the official pinned ESP-IDF v5.4.2 tools. The regional service defaults to loopback and now provides an explicit [private-LAN listener](../server/private-lan.md) with verified interface and source-subnet policy. Native address-policy tests passed; the isolated Linux environment lacks a private network interface, so actual private-interface execution and physical USB/Wi-Fi validation remain required. Do not interpret this as a usable Internet relay or a hardware validation.

## Explicit opt-in

In a reviewed development build, enable USB host, trusted-LAN multiplayer and the optional regional relay development mode. The default configuration leaves all three disabled. A relay-enabled build asks for DIRECT or RELAY at runtime; DIRECT preserves the ordinary LAN path. The regional mode accepts the server's separate role key and room identifier in UART setup after the shared game key, with no compile-time credentials.

The runtime region address and port use the existing peer fields and are still required to be a different unicast host on the same private subnet after DHCP. A connected UDP socket restricts inbound packets to that configured address. No server lookup, external DNS, Internet route, automatic fallback or remote credentials are added to the firmware. The standalone local LAN path does not depend on the regional service.

The regional credential contains the game session identifier, player role, room, regional endpoint and regional role key. For firmware, those fields can be prepared using [paired provisioning](../server/pair.md) and entered via local UART. The helper generates a fresh independent shared game key for both peers while keeping the regional role keys separate. The room invitation is not a role key. See [local provisioning](local-setup.md) and [room generation](../server/rooms.md).

## Bounded client behavior

- The C codec uses existing vetted HMAC-SHA256 and constant-time verification callbacks; ESP-IDF supplies Mbed TLS. It uses fixed buffers and never allocates a per-packet queue.
- Admission HELLO/PROOF and peer-confirmation retries are spaced 250 ms apart, with a terminal 15-second readiness deadline. A successful peer response must match the current challenge, role, room and outstanding query sequence.
- Only after authenticated outer admission does the firmware send SLN3 game handshake controls. Only after the independent SLN3 mutual proof does the USB game path arm. No outer ACK is treated as a game acknowledgement.
- Regional wire packets are capped at 512 bytes and opaque inner SLN3 datagrams at 142 bytes. The codec checks inner framing, session and direction, verifies the outer HMAC and recipient challenge, and retains a 64-sequence replay window. Receive errors never deliver an unverified inner payload.
- Input-only traffic is carried through the same bounded Wi-Fi pump and existing SC64 application path; a maximum of eight incoming datagrams is handled per pump. Game-layer input progress and authentication liveness remain in force.
- Regional codec state has a 120-second local upper lifetime; the server's absolute room expiry may occur earlier. Timeout, sequence exhaustion, time regression, Wi-Fi loss, USB fault or local abort stops the path and clears both role and game keys. There is no automatic re-admission or switch to direct mode; use a fresh explicitly authorized room and game session.

The firmware uses the same station-address binding and bounded DHCP/interface revalidation as Direct mode; a changed binding ends the session, rather than silently rebinding. The optional image size is 839,872 bytes (20% application partition free). The firmware default increases the main-task stack allowance to 6 KiB for the bounded outer encoding and authentication frames. This is a compile-time allowance, not a measured hardware stack high-water result.

## Offline validation

```sh
make check
cd server
cargo test --locked --test client_process
```

The C codec regression covers authenticated admission, stale or forged replies, opaque delivery, replay/reordering, expiration and key clearing, and 1,024 malformed HMAC-authenticated outer messages. The same regression runs with both native OpenSSL and the pinned ESP-IDF Mbed TLS source on Linux.

The server process suite runs both the existing Rust adapter path and the native C SLR1 path directly against the Rust regional node. Each uses independently generated role credentials and the existing C SLN3 game implementation. Both cooperating endpoints receive and verify 16 deterministic remote inputs and reject corrupt game HMACs and replays carried through fresh outer sequences. The C codec used by the native process path is the same source compiled into ESP-IDF. No physical device, public service, real credential or firmware binary is distributed by these tests.
