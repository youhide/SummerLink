# Product readiness and preflight

SummerLink has a coherent offline-verified cooperative multiplayer path, from the original N64 demo through a SummerCart64 bridge and authenticated LAN input exchange. This document records what can be checked locally and what still requires hardware-specific validation. It is not a release claim or permission to connect an arbitrary board.

## Consumer release status: blocked

The [compatibility matrix](hardware.md#compatibility-and-release-gate) contains **zero physically qualified configurations**. Offline development and source builds can proceed, but no board is approved for ordinary use. No ready-to-flash consumer firmware release should be distributed while this gate is closed. Logical USB shutdown cannot guarantee physical VBUS isolation. Qualification requires actual independent electrical and end-to-end measurements on the exact supported configuration; passing software tests cannot substitute for those results.

## One-command Linux preflight

From the repository root, with a C11 compiler, Make, OpenSSL development headers/library and a recent Rust toolchain with Cargo, rustfmt and Clippy:

```sh
sh scripts/preflight.sh
```

This runs all portable normal/sanitized C suites, Rust format/Clippy/tests, and the generated UART/C-auth and separate-process game interoperability regressions. No CI account, serial connection or firmware flashing is used. To include all eight official firmware configurations, activate the reviewed ESP-IDF v5.4.2 environment and run:

```sh
PREFLIGHT_IDF=1 sh scripts/preflight.sh
```

The command builds disabled, probe-only, direct-only, relay-enabled, encrypted-only relay, Stadium direct semantic and Stadium encrypted-only regional images in a new ignored local build directory and checks generated feature flags, RAM-only Wi-Fi configuration and main-task stack allowance (6 KiB in ordinary profiles, 8 KiB in encrypted-only and both Stadium modes). It verifies Mbed TLS GCM and the SLE1/private-SLR2 symbols in the encrypted image, and absence of the SLE1 receive symbol in the other profiles. The prior official six-profile rebuild produced 204,960 / 283,904 / 841,376 / 841,456 / 846,160 / 847,568-byte images respectively. With the terminal decision frontier and encrypted Stadium regional addition, the ordinary encrypted, direct Stadium and encrypted Stadium profiles were rebuilt at 847,376 / 847,888 / 854,096 bytes respectively. All three have about 19% application partition free. The direct and regional Stadium profiles have distinct flags; ordinary encrypted has no semantic bridge symbol, while only encrypted Stadium links the typed Stadium AEAD endpoints. It never flashes or deploys. For optional native cross-library HMAC verification, provide `MBEDTLS_INCLUDE` and `MBEDTLS_LIB` from the pinned official Mbed TLS source; the preflight runs game HMAC, Stadium semantic HMAC, regional relay HMAC, ordinary SLE1 and typed Stadium SLE1 encrypted-datagram interoperability with those paths.

To also cross-build both original N64 game roles, activate the official libdragon toolchain described in [cooperative game](cooperative-game.md) and run:

```sh
PREFLIGHT_N64=1 PREFLIGHT_IDF=1 sh scripts/preflight.sh
```

The N64 option uses a public offline fixture session, independently checks the ROM headers and that the two roles are distinct, and verifies that invalid session IDs and existing output directories are rejected. It does not upload a ROM or program hardware. Use the [first-run guide](getting-started.md#5-prepare-the-first-original-homebrew-game) to build a fresh pair for an actual reviewed session.

## Offline evidence

The portable command performs thirteen C suites in both normal and ASan/UBSan configurations. In a traced sandbox that cannot run LeakSanitizer, use `ASAN_OPTIONS=detect_leaks=0 sh scripts/preflight.sh`; ordinary Linux runs should leave leak detection enabled. Build firmware from the same revision as the [original cooperative game](cooperative-game.md): SL02/SLN3 is the current pair, without legacy fallback.

| Area | Offline evidence |
|---|---|
| Cartridge/USB transport | Strict descriptors, DTR/DSR reset, bounded 20-second startup gate, terminal probe-only completion, asynchronous ownership and partial-transfer/disconnect/timeout tests |
| Encrypted remote codec | Isolated SLE1 AES-GCM/HKDF; 1,024 encrypted loopback UDP deliveries, replay/tamper and OpenSSL/Mbed TLS interop; explicit loopback SLR2 relay integration with Rust adapters and direct portable C clients; separate private-interface policy, encrypted-only official firmware build and generated SLB2 UART pair proof; no public listener or physical execution |
| Linux reference opponent | Two actual Linux peers with direct UDP and a loopback fault proxy; identical confirmed-input digest and positions at tick 120, including sanitized execution |
| Cooperative N64 service | Bounded PI word and command state machine, ACK priority, immutable in-flight output, pacing and fault tests |
| LAN multiplayer | Real local UDP, auth/replay rejection, reordering, one-way outage recovery, cumulative progress and capture retention |
| Local provisioning | Bounded parser, no build-time credentials/key, local START/abort/restart, private subnet restrictions and clearing tests |
| Toolchains | Official ESP-IDF and original N64 demo cross-builds; no physical execution |

The independent [community directory](../server/README.md) can also be built and tested with Cargo on Linux. The [opt-in private regional listener](../server/private-lan.md) has native address-policy coverage; private-interface and physical execution remain unverified. [Paired provisioning](../server/pair.md) generates owner-private UART streams checked by the actual portable firmware parser and game-auth implementation. The serverless Direct pair helper also generates matching private UART streams from a shared homebrew session ID and distinct private station addresses; the same portable parser and auth test verifies both roles. Its authenticated registration, lease, local room creation and invitation, regional room admission, restricted relay, host adapter/portable SLR1 interoperability and measured discovery tests run on loopback only; it is not required for the firmware or game.

## Final pre-hardware integration boundaries

- Role keys and game keys are independent. Static regional rooms, the owner broker, host adapter and C firmware reject degenerate all-equal role keys; a fresh CSPRNG key is still mandatory.
- Room create/join and paired provisioning stage and sync complete private credential and UART streams before publishing final names; interrupted writes do not create empty or partial final streams. The local owner must still explicitly confirm START.
- Inner SLN3 authentication/replay, outer SLR1 admission/replay, absolute room/invite expiration, source binding, private address policy, malformed data, queue/room limits and generated UART compatibility have dedicated native tests.
- Firmware binds the originally verified private station address, rejects masks extending into public ranges, and checks the interface/address/mask on DHCP events plus a 100 ms fallback. Portable regression tests cover broad-prefix rejection, unchanged renewal and changed bindings. Actual private-NIC bind, interface/route changes while traffic flows, and private-source enforcement on a real reviewed Linux LAN remain unverified. The isolated test environment has loopback only; synthetic interface/route records and live loopback processes are not a substitute for this gate.

## Physical prerequisites (not yet verified)

The [encrypted private-LAN engineering first-run path](encrypted-private-first-run.md) is cross-built and its policy/provisioning is tested offline, not physically validated. The [single-console engineering smoke path](single-console-smoke.md) uses a scripted Linux opponent in place of the second physical setup. It is a bounded reference test only; no board, cartridge, console or physical private interface has been verified.

Use the staged [installation and first-run guide](getting-started.md) only after the applicable gates below have been reviewed.

- [ ] Verify the exact development board schematic, independent UART0 and native OTG data paths, USB-C role/CC circuitry, current-limited host VBUS and reverse-current isolation. See [hardware requirements](hardware.md).
- [ ] Verify the actual FT232H descriptors and Full Speed fallback with a reviewed host-power path. Confirm the read-only identity/version probe and reset sequence before any application transfer.
- [ ] Verify the exclusive SC64 BRAM/register assumptions on cooperating homebrew and measure actual USB, Wi-Fi and game pacing. A cross-build or mock result is not hardware timing evidence.
- [ ] Verify a matching cooperative game and firmware version with a fresh local session and shared key. Authentication is for the private LAN only; no public port forwarding.
- [ ] Verify physical abort/disconnect and power behavior. A logical root-port disable is not proof that externally powered VBUS is off. On uncertainty, stop and reconcile; never replay into an old session.

## Remaining product scope

The [encrypted remote datagram foundation](remote-encryption.md) and [encrypted local rooms](../server/encrypted-room.md) are offline-tested, but public Internet operation remains blocked by network policy, provisioning, integration and independent security review.

Universal retail-game integration, game/build negotiation, physical performance, reviewed encrypted Internet transport, matchmaking, RetroAchievements and cloud saves are not complete. Do not present those as available features. No separate cloud or paid infrastructure is required for the local validation path.

## First retail game

The [native Stadium cartridge endpoint](stadium-native-cartridge.md) has verified actual full six-rental battles through virtual SC64 and the same authenticated semantic bridge used by the opt-in ESP32-S3 firmware, including independent presentation pacing, ordinary wins and native terminal confirmation; the default real PI profile has zero physical calls. The [retail package and future bench acceptance](stadium-bench-start.md) separates source-only steps from hardware qualification and the still-disabled real retail activation. The [encrypted Stadium regional path](stadium-regional.md) also completed an ordinary native match through the real Rust SLR2 relay using the separately keyed AEAD mode. This does not change the hardware or public-release gate.
