# Product readiness and preflight

SummerLink has a coherent offline-verified cooperative multiplayer path, from the original N64 demo through a SummerCart64 bridge and authenticated LAN input exchange. This document records what can be checked locally and what still requires hardware-specific validation. It is not a release claim or permission to connect an arbitrary board.

## Offline gate

- Install a C11 compiler, Make and OpenSSL development headers/library on Linux.
- Run `make check` from the repository. It performs the eleven portable test suites and ASan/UBSan with local UDP sockets, without a CI service or hardware. If a traced sandbox cannot run LeakSanitizer, use `ASAN_OPTIONS=detect_leaks=0 make check` there; ordinary Linux runs may leave leak detection enabled.
- Optionally run the [cross-library HMAC interoperability test](authentication.md#reproducible-validation) against the official pinned Mbed TLS source.
- Build [ESP-IDF firmware](firmware.md) from the same revision as the [original cooperative game](cooperative-game.md). The current protocol pair is **SL02 / SLN3**, displayed in the enabled firmware’s UART setup and the original demo HUD. Old SL01/SLN2 packets are rejected with no fallback. The default firmware does not start USB host or Wi-Fi.

| Area | Offline evidence |
|---|---|
| Cartridge/USB transport | Strict descriptors, DTR/DSR reset, identity/version gate, asynchronous ownership and partial-transfer/disconnect/timeout tests |
| Cooperative N64 service | Bounded PI word and command state machine, ACK priority, immutable in-flight output, pacing and fault tests |
| LAN multiplayer | Real local UDP, auth/replay rejection, reordering, one-way outage recovery, cumulative progress and capture retention |
| Local provisioning | Bounded parser, no build-time credentials/key, local START/abort/restart, private subnet restrictions and clearing tests |
| Toolchains | Official ESP-IDF and original N64 demo cross-builds; no physical execution |

The independent [community directory](../server/README.md) can also be built and tested with Cargo on Linux. The [opt-in private regional listener](../server/private-lan.md) has native address-policy coverage; private-interface and physical execution remain unverified. [Paired provisioning](../server/pair.md) generates owner-private UART streams checked by the actual portable firmware parser and game-auth implementation. Its authenticated registration, lease, local room creation and invitation, regional room admission, restricted relay, host adapter/portable SLR1 interoperability and measured discovery tests run on loopback only; it is not required for the firmware or game.

## Physical prerequisites (not yet verified)

- [ ] Verify the exact development board schematic, independent UART0 and native OTG data paths, USB-C role/CC circuitry, current-limited host VBUS and reverse-current isolation. See [hardware requirements](hardware.md).
- [ ] Verify the actual FT232H descriptors and Full Speed fallback with a reviewed host-power path. Confirm the read-only identity/version probe and reset sequence before any application transfer.
- [ ] Verify the exclusive SC64 BRAM/register assumptions on cooperating homebrew and measure actual USB, Wi-Fi and game pacing. A cross-build or mock result is not hardware timing evidence.
- [ ] Verify a matching cooperative game and firmware version with a fresh local session and shared key. Authentication is for the private LAN only; no public port forwarding.
- [ ] Verify physical abort/disconnect and power behavior. A logical root-port disable is not proof that externally powered VBUS is off. On uncertainty, stop and reconcile; never replay into an old session.

## Remaining product scope

Universal retail-game integration, game/build negotiation, physical performance, reviewed encrypted Internet transport, matchmaking, RetroAchievements and cloud saves are not complete. Do not present those as available features. No separate cloud or paid infrastructure is required for the local validation path.
