# SummerLink

![SummerLink architecture: original N64, SummerCart64, ESP32-S3 and a remote peer](assets/architecture.svg)

**Connect original Nintendo 64 hardware to multiplayer over Wi-Fi.** SummerLink is an ESP32-S3 USB-host bridge for SummerCart64, designed to keep game execution on the real console and exchange controller inputs instead of video. RetroAchievements and cloud saves are planned extensions.

> Under development. The transport and cooperative multiplayer logic are tested on Linux; the ESP32-S3 LAN firmware and both original N64 demo player builds cross-compile with official toolchains. No physical SummerCart64, ESP32 or Nintendo 64 has been connected or programmed. Retail games need explicit, game-specific integration; universal online compatibility is not claimed.

## Product direction

- **Original hardware:** a removable ESP32-S3 bridge through the existing SummerCart64 USB interface.
- **Input-only multiplayer:** deterministic local execution with bounded input windows, redundant UDP packets and clear stalls when input is missing.
- **Safe cartridge access:** explicit identity/version probes, bounded protocol envelopes, reset handling and conservative uncertainty on interrupted transfers.
- **No mandatory cloud service:** local network play first; authenticated remote connectivity and matchmaking will follow.
- **Local setup:** Wi-Fi credentials, peer and session are entered over UART at runtime. No credentials are compiled into firmware; explicit local START is required.

## What's implemented

| Component | Status |
|---|---|
| SC64 protocol + FTDI framing | Linux verified |
| Bounded UDP input-only lockstep | Linux loopback verified |
| Reliable application control and retry handling | Linux verified |
| Descriptor-gated USB host adapter | Linux verified |
| ESP32-S3 USB + trusted-LAN UDP firmware | Runtime UART provisioning + official ESP-IDF cross-build; hardware pending |
| Cooperating N64 game integration | Paced sampling, bounded SC64 service and both original demo cross-builds verified offline |
| Internet matchmaking, RetroAchievements, cloud saves | Planned |

## Developer setup

Linux, a C11 compiler and Make are sufficient for portable tests:

```sh
make test
make sanitize
```

- [Architecture and multiplayer transport](docs/transport.md)
- [Session recovery and reliable delivery](docs/session-reliability.md)
- [USB host adapter and cartridge envelope](docs/usb-host.md)
- [ESP32-S3 firmware setup and troubleshooting](docs/firmware.md)
- [Local runtime Wi-Fi provisioning](docs/local-setup.md)
- [Board and USB host power review](docs/hardware.md)
- [Cooperative game integration and original N64 demo](docs/cooperative-game.md)
- [Delayed input pacing and cartridge I/O](docs/game-pacing.md)

![Trusted-LAN multiplayer path](assets/lan.svg)

![Board data paths and power gate](assets/board.svg)

![Delayed input pacing](assets/pacing.svg)

![USB host adapter readiness gates](assets/host.svg)

SummerLink is independent of the SummerCart64 project and its maintainers. No game assets or ROMs are included.
