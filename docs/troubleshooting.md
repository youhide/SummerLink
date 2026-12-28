# Troubleshooting

Stop at the first failing gate instead of enabling more features. SummerLink has been cross-built and exercised with Linux models and loopback processes; the physical USB and private-interface checks are still outstanding. There is no supported universal retail-ROM multiplayer or public Internet relay.

## Build and flash

| Symptom | Check / safe action |
|---|---|
| IDF not found or wrong version | Activate the official ESP-IDF v5.4.2 environment in the current shell; `idf.py --version` should identify that version. Use a fresh build directory. |
| Configure/build failure | Confirm ESP32-S3 target, official compiler, CMake/Ninja, and available disk. Run the [Linux preflight](readiness.md). Do not substitute a random binary or firmware image. |
| Invalid configuration or unexpectedly enabled feature | Check the generated profile-specific sdkconfig. A disabled image has no enabled SummerLink flags; probe has only USB_PROBE; direct adds LAN; relay adds RELAY. Rebuild in a new directory if in doubt. |
| Device is missing from serial ports | Verify the independent USB-to-UART/programming connector, data cable and board-specific driver using [Espressif's serial guide](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/get-started/establish-serial-connection.html). Keep SC64 disconnected. |
| Serial permission denied or port busy | Close other monitors and use the operating system's normal serial access configuration. Do not switch to an unrelated device or force a flash. |
| Download mode or flash error | Keep cartridge disconnected; confirm the exact ESP32-S3 board and documented bootloader procedure. Do not use erase-flash, --force, or guessed offsets. |
| `USB probe disabled.` | Expected with default-disabled firmware; it is not a hardware error. Do not enable USB host before the board review. |

If the bridge reports `LAN interface binding changed; session stopped`, verify the original station DHCP reservation, address and subnet mask. A new address, mask or unavailable interface ends the session; do not try to resume the old session. Reboot with fresh agreed credentials only after reconciling the network configuration.

The encrypted-only profile must receive RELAY_ENCRYPTED and a matched SLB2-generated stream. DIRECT or RELAY rejection is intentional. Do not switch modes to bypass a failed SLR2 handshake. The private regional listener must be on the verified directly connected private subnet; public or legacy fallback is not implemented.

## Local setup and read-only USB probe

| Symptom | Check / safe action |
|---|---|
| No UART prompts | Confirm correct verified independent UART0 link, 115200 8N1, no flow control. The disabled profile intentionally does not start setup. Do not use the native OTG path as a simultaneous serial monitor. |
| `Invalid field; try again.` | Enter one correct field per prompt, using explicit DIRECT or RELAY only when offered. Check field lengths and input format in [local setup](local-setup.md). Turn local echo and capture off. |
| Setup canceled or expired | Five-minute authorization window expired, or an abort/control character was received. Reboot and enter a fresh configuration; RESTART clears a form at confirmation. |
| No cartridge / device not accepted / unexpected enumeration | Stop and check exact host-role wiring, CC, VBUS current limit, reverse-current isolation and Full Speed compatibility. A passive cable is not a host power supply. Do not rewire while powered or force device acceptance. |
| `USB probe deadline expired` or no `read-only probe complete` marker | The attempt ends after 20 seconds; stop and inspect descriptor selection, FTDI reset/handshake and identity/version. Reboot only after reconciling the fault. Do not enable the game path to bypass a failed probe. |
| Wrong cartridge identity/version | Stop, check the actual SummerCart64 firmware and relevant upstream documentation. No automatic cartridge update is performed. |
| Heating, unstable power, repeated reset or abnormal VBUS | Stop immediately using the reviewed physical power disconnect. Logical USB disable is not proof of external VBUS removal. Revisit the [power review](hardware.md), not software retries. |

## Direct or regional game

| Symptom | Check / safe action |
|---|---|
| Demo wrong player / wrong image | Use the freshly built original homebrew for the bridge's role and same session. P1/P2 on the demo correspond to UART roles 0/1. A retail ROM is not an integration test. |
| Read-only probe succeeds, but game never arms | Confirm the local cooperating demo is running and has the matching role/session. The bridge waits for verified local presence, not merely any running ROM. |
| Wi-Fi initialization fails or address not accepted | Verify WPA2 credentials and a different unicast peer/region on the same directly connected private IPv4 subnet. No routed/public/wildcard addresses or automatic reconnection. |
| `Waiting for authenticated LAN peer` | Confirm both bridges use one fresh shared game key, matching session, complementary roles and reciprocal peer/local ports. Do not post keys or UART streams. |
| Regional listener refuses interface | Confirm exact active RFC1918 address, interface and matching main-table connected link route with [private-LAN requirements](../server/private-lan.md). Never weaken the check or choose a public/wildcard bind. |
| `Waiting for authenticated regional admission` | Confirm regional address/port, room, session, distinct role keys and complementary roles. One-time invites are not role keys. Both peers must be admitted before the end-to-end game handshake. |
| Regional room or admission expires | Current room lifetime is 120 seconds, invitation lifetime 60 seconds and regional client admission deadline 15 seconds. Prepare before starting the regional process; create fresh credentials/session after expiry. |
| Authenticated peer confirmed, but ticks wait | Confirm both original demos have continuing input and matching role/session. Waiting rather than inventing missing input is intentional. Actual Wi-Fi latency, USB pacing and console timing need physical measurement. |
| Disconnect, conflicting input, stale session or abort | Stop both bridges and use reviewed power-off procedure. Reboot/setup a new explicit session with fresh game key and role credentials. No automatic fallback, re-admission or replay. |

## What to report after a physical test

Keep a private record of the exact board revision/schematic reference, host-power measurements, USB descriptors and SC64 firmware/version, firmware profile/protocol version, game role and observed UI/tick behavior, and the point where a fault first appeared.

For a public issue, include only nonsecret technical details needed to reproduce it. Remove Wi-Fi SSIDs/passphrases, session and role keys, invitations, UART input files, private addresses, serial identifiers and unrelated personal information. Do not attach full unreviewed serial logs, saved credentials, ROM collections or binaries. No physical run has yet been confirmed by the project.

See [installation](getting-started.md), [hardware review](hardware.md) and [product preflight](readiness.md).
