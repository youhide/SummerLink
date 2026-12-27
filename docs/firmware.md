# ESP32-S3 firmware setup

SummerLink uses the official Espressif USB Host and Wi-Fi station APIs. The firmware now contains the complete first trusted-LAN routing path from a cooperating game through SummerCart64, ESP32-S3 and UDP to the other bridge. This path has been cross-built offline. It has not been executed on physical hardware.

## Build (offline)

Install the official [ESP-IDF v5.4.2](https://github.com/espressif/esp-idf/tree/v5.4.2) tools and activate its environment as described in Espressif's documentation. From the repository:

```sh
cd firmware/esp32s3
idf.py set-target esp32s3
idf.py build
```

The default config disables both USB host and LAN. **Review the board's USB host role and power design before enabling anything on a real device.** Verify the external VBUS source/current limit, isolation and reverse-current protection. Use UART logging rather than assuming the shared USB PHY can simultaneously act as host and USB serial/JTAG.

The enabled paths can be cross-built without running or flashing them:

```sh
idf.py -B build-lan menuconfig
# SummerLink > Enable USB host on a reviewed board
# SummerLink > Enable trusted-LAN cooperative multiplayer
idf.py -B build-lan build
```

Leave the second option off for a read-only identity and version probe. LAN requires the first option. Build-time configuration and artifacts are local and ignored by Git. **A LAN firmware binary contains the configured Wi-Fi password; do not share it or its sdkconfig.** Credentials are not logged and the driver requests RAM-only Wi-Fi configuration, but that does not remove them from a configured binary. Runtime provisioning and credential storage are future work.

## Trusted-LAN setup

Intended for two original cooperative demo endpoints on an isolated WPA2 LAN. This is not authenticated Internet multiplayer. Do not forward UDP ports or expose the bridge to an untrusted network.

| Setting | Player 0 bridge | Player 1 bridge |
|---|---|---|
| SSID/password | Your local WPA2 network | Same local network |
| Peer IPv4 | Player 1 bridge address | Player 0 bridge address |
| Local UDP port | 42464 (example) | 42464 (example) |
| Peer UDP port | Other bridge local port | Other bridge local port |
| Local player | 0 | 1 |
| Session ID | Fresh agreed nonzero hex value | Same value |

Build the original N64 demo independently with the matching player and session values. The firmware can prepare a game session after the read-only SCv2 and firmware-version probe, but it **cannot transmit application data until a matching input window beginning at frame zero is received from the local cooperative game**. A wrong session/player or unrelated local data cannot trigger arming. This presence check is a protocol gate, not proof of game binary identity.

The station attempts connection once. A configured peer may start later; temporary UDP backpressure, unreachable peer or dropped input is handled as packet loss. The bridge aborts on Wi-Fi disconnect, conflicting valid-frame input, or 15 seconds without new remote input progress after arming. It does not rearm or replay an uncertain session automatically. Restart and explicitly choose a fresh game/bridge session after reconciliation.

## Driver architecture

![Trusted-LAN input path](../assets/lan.svg)

The USB library task handles host-library events independently from the client. Client callbacks, protocol transitions, and socket polling share one owning task, avoiding concurrent mutation. Device arrival is queued; opening, descriptor validation, interface claiming and transfers happen outside the event callback. Control transfers include the eight-byte USB setup packet; actual completion lengths are checked. Bulk IN requests use exactly one descriptor-selected packet size so every FTDI status prefix is preserved. Bulk OUT ownership persists until completion.

After local game presence verification, a nonblocking UDP socket connects to the configured peer address and port, validates incoming session/player/length, and forwards only SL01 controller data to a bounded eight-sample coalescing buffer. It drains a maximum of eight datagrams per pump. Previously received matching samples are suppressed, missing gaps can be filled by overlapping windows, and a conflicting live sample aborts. Outgoing remote-input control envelopes use the existing SC64 application ACK path. Every 100 ms a stable window may be repeated when idle; USB application ACKs do not imply that a game has consumed a tick.

The firmware config uses a 1 kHz RTOS tick and requests no Wi-Fi power saving to avoid unnecessary scheduling and modem wake-up delays. This is a latency-oriented design choice, not a measured latency guarantee; it can increase power consumption.

On disconnect or protocol fault, no new commands are sent. The driver closes the LAN socket, attempts to halt/flush outstanding bulk work, waits for pending transfer callbacks before releasing the interface and freeing buffers, and never automatically replays uncertain commands. A stuck control completion leaves its allocation quarantined rather than forcibly freed. None of this USB behavior has yet been exercised physically.

## Build verification

The enabled LAN firmware compiled and linked successfully on Linux using the pinned ESP-IDF v5.4.2 source commit `f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0`, its official Xtensa GCC 14.2.0 toolchain (`esp-14.2.0_20241119`, SDK archive SHA-256 verified) and the pinned SDK Wi-Fi/PHY/coexistence components. Both enabled player configurations compiled separately to 810,880-byte app binaries with a 1 MiB application partition. The default disabled USB/LAN firmware also compiled (204,944 bytes). Build-only placeholder network settings were used; no actual Wi-Fi credentials were accessed. No device was flashed or connected, and no binary is published. Debug ROM ELF symbols were not installed in this minimal build; the resulting GDB-init warning did not affect compilation/linking.

## Troubleshooting

| Symptom | What to check |
|---|---|
| USB or LAN disabled | Intentional default. Complete the hardware review and explicitly enable the local build options. |
| Device not accepted | Full Speed negotiation, FT232H VID/PID, configuration and bulk endpoints. Descriptor profile is strict. |
| Probe timeout or wrong identity | Stop; check DTR/DSR and request completion. Application messaging stays disabled. |
| Waiting for local game | Confirm the cooperating demo session and player, not a retail game. |
| Waiting for network input | Confirm each peer's IPv4/ports and player/session values. LAN UDP is not authenticated and may be lost. |
| Fault/timeout/disconnect | Reconcile the session and start a fresh explicit game/bridge session; do not replay uncertain application effects. |

Official APIs: [ESP32-S3 USB Host](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/peripherals/usb_host.html), [Wi-Fi driver](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/network/esp_wifi.html), [lwIP](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-guides/lwip.html).
