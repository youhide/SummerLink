# ESP32-S3 firmware setup

> [!CAUTION]
> Source builds only for offline development or supervised engineering validation. There are [zero physically qualified boards](hardware.md#compatibility-and-release-gate). Do not connect a bridge to production hardware for ordinary use. The logical root-port disable is not a physical VBUS power switch.

SummerLink uses the official Espressif USB Host and Wi-Fi station APIs. The firmware now contains the complete first trusted-LAN routing path from a cooperating game through SummerCart64, ESP32-S3 and UDP to the other bridge. This path has been cross-built offline. It has not been executed on physical hardware.

For the staged source-build and engineering-only supervised validation procedure, start with [installation and first run](getting-started.md).

## Build (offline)

Install the official [ESP-IDF v5.4.2](https://github.com/espressif/esp-idf/tree/v5.4.2) tools and activate its environment as described in Espressif's documentation. From the repository:

```sh
cd firmware/esp32s3
idf.py set-target esp32s3
idf.py build
```

The default config disables USB host, LAN and the optional regional transport. **Review the board's USB host role and power design before enabling anything on a real device.** Verify the external VBUS source/current limit, isolation and reverse-current protection. Use UART logging rather than assuming the shared USB PHY can simultaneously act as host and USB serial/JTAG.

The enabled paths can be cross-built without running or flashing them. All five profiles are cross-built. The four existing configurations keep their SLR1/SLN3 behavior; the separate [encrypted-only regional profile](encrypted-private-first-run.md) links SLE1 and Mbed TLS GCM and requires an 8192-byte main-task stack allowance. The optional encrypted configuration still requires explicit RELAY_ENCRYPTED and local START; it refuses legacy transport selections.

```sh
idf.py -B build-lan menuconfig
# SummerLink > Enable locally authorized USB host on a reviewed board
# SummerLink > Enable locally provisioned trusted-LAN multiplayer
# Optional: SummerLink > Enable optional regional relay development mode
# Encrypted-only profile: also enable encrypted relay and set main-task stack >= 8192
idf.py -B build-lan build
```

Leave the LAN option off for a read-only identity and version probe. Leave the regional option off for ordinary direct LAN play; the optional mode is [compile-tested preparation](relay-mode.md) with an explicitly enabled private-network server path; physical integration remains unverified. Even an enabled build requires an explicit local UART START. Network settings are not build settings or compiled into firmware.

Follow the [local provisioning guide](local-setup.md) for the runtime UART prompts and abort/restart behavior, and the [board review guide](hardware.md) before connecting a physical device. Build matching SL02/SLN3 firmware and game versions; there is no legacy fallback. Use matching explicit session values, a fresh shared 256-bit key entered locally, and complementary player roles with the original N64 demo. Only a private peer on a directly connected subnet wholly contained in a private IPv4 range may arm LAN. The socket binds the station's verified address, not a wildcard. DHCP address notifications and a fallback 100 ms interface check revalidate the original address and mask; a changed or unavailable binding stops the session without rearming. This is a compile-tested control and not a measurement of physical Wi-Fi event timing; no Internet or untrusted-network support is implied.

## Driver architecture

![Trusted-LAN input path](../assets/lan.svg)

The USB library task handles host-library events independently from the client. Client callbacks, protocol transitions, and socket polling share one owning task, avoiding concurrent mutation. Device arrival is queued; opening, descriptor validation, interface claiming and transfers happen outside the event callback. Control transfers include the eight-byte USB setup packet; actual completion lengths are checked. Bulk IN requests use exactly one descriptor-selected packet size so every FTDI status prefix is preserved. Bulk OUT ownership persists until completion.

After local START, private-subnet validation and local game presence verification, a nonblocking UDP socket connects to the runtime-configured peer address and port. [Authenticated mutual challenge proofs](authentication.md) must complete before the game path is armed; an HMAC and replay gate then validates incoming datagrams and forwards only SL02 controller data and cumulative consumed-frame progress to a bounded eight-sample coalescing buffer. It drains a maximum of eight datagrams per pump. Previously received matching samples are suppressed, missing gaps can be filled by overlapping windows, and a conflicting live sample aborts. Outgoing remote-input control envelopes use the existing SC64 application ACK path. Every 100 ms a stable window may be repeated when idle; USB application ACKs do not imply that a game has consumed a tick.

The firmware config uses a 1 kHz RTOS tick and requests no Wi-Fi power saving to avoid unnecessary scheduling and modem wake-up delays. This is a latency-oriented design choice, not a measured latency guarantee; it can increase power consumption.

On local abort, network disconnect or protocol fault, no new commands are sent. The driver stops the LAN socket and Wi-Fi station, requests logical USB root-port disable, attempts to halt/flush outstanding bulk work, waits for pending transfer callbacks before releasing the interface and freeing buffers, and never automatically replays uncertain commands. A stuck control completion leaves its allocation quarantined rather than forcibly freed. None of this USB behavior has yet been exercised physically.

## Build verification

The LAN-enabled firmware and the default disabled firmware cross-build against pinned ESP-IDF v5.4.2 source commit `f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0` using official Xtensa GCC 14.2.0 (`esp-14.2.0_20241119`, SDK archive SHA-256 verified). The enabled image has no player, peer, credential or shared key configuration compiled into it and supports both runtime roles. The current direct-only LAN build is 839,808 bytes; the UART-authorized probe-only build is 282,368 bytes. The current default-disabled image is 204,960 bytes. The relay-enabled image cross-build is 839,872 bytes (20% of the app partition remains free), includes a 6 KiB main-task stack allowance, and its generated sdkconfig contains only the USB/LAN/relay feature flags for SummerLink. The encrypted-only image is 844,576 bytes (19% of its app partition remains free), uses the 8 KiB allowance and links SLE1 receive/input, private SLR2 init and Mbed TLS GCM; no other profile links SLE1 receive. A string check of the encrypted image found none of the portable provisioning test SSID/passphrase/address/key fixtures. No device was flashed or connected, and no binary is published. Debug ROM ELF symbols were not installed in this minimal build; the resulting GDB-init warning did not affect compilation/linking.

## Troubleshooting

| Symptom | What to check |
|---|---|
| USB or LAN disabled | Intentional default. Complete the hardware review and explicitly enable the local build options. |
| Device not accepted | Full Speed negotiation, FT232H VID/PID, configuration and bulk endpoints. Descriptor profile is strict. |
| Probe timeout or wrong identity | Stop; check DTR/DSR and request completion. Application messaging stays disabled. |
| Waiting for local game | Confirm the cooperating demo session and player, not a retail game. |
| Waiting for authenticated peer | Confirm the fresh shared key, session ID, complementary roles and local peer addressing privately; do not expose the key. |
| Waiting for network input | Confirm the local runtime provisioned peer IPv4/ports, player/session and directly connected private subnet. SLN3 authenticates game traffic, but UDP may be lost and is not encrypted. |
| Fault/timeout/disconnect | Reconcile the session and start a fresh explicit game/bridge session; do not replay uncertain application effects. |

Official APIs: [ESP32-S3 USB Host](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/peripherals/usb_host.html), [Wi-Fi driver](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/network/esp_wifi.html), [lwIP](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-guides/lwip.html).
