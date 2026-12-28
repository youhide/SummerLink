# SummerLink

> [!CAUTION]
> **Pre-hardware development only. Zero physically qualified boards.** Do not connect a SummerLink bridge to a cartridge or console for ordinary use. Incorrect USB power routing can damage equipment. Firmware shutdown controls logical USB only; it does not guarantee VBUS isolation. There is no ready-for-use firmware release. Offline builds are welcome; physical work is restricted to a reviewed engineering bench. See the [hardware compatibility matrix and release gate](docs/hardware.md#compatibility-and-release-gate).

![SummerLink architecture: original N64, SummerCart64, ESP32-S3 and a remote peer](assets/architecture.svg)

**Connect original Nintendo 64 hardware to multiplayer over Wi-Fi.** SummerLink is an ESP32-S3 USB-host bridge for SummerCart64, designed to keep game execution on the real console and exchange controller inputs or game-specific semantic decisions instead of video. RetroAchievements and cloud saves are planned extensions.

> Under development. The transport and cooperative multiplayer logic are tested on Linux; the ESP32-S3 LAN firmware and both original N64 demo player builds cross-compile with official toolchains. No physical SummerCart64, ESP32 or Nintendo 64 has been connected or programmed. Retail games need explicit, game-specific integration; universal online compatibility is not claimed.

## Start here

| I want to… | Guide |
|---|---|
| Build offline or review the engineering bench procedure | [Installation and first run](docs/getting-started.md) |
| Run a scripted Linux reference opponent or review the future single-console smoke test | [Linux reference peer](docs/single-console-smoke.md) |
| Run the offline validation without hardware | [Linux preflight](docs/readiness.md) |
| Check USB host role and board power safety | [Hardware review](docs/hardware.md) |
| Print the optional prototype enclosure | [Enclosure files](hardware/enclosure/README.md) — physical fit not verified |
| Prepare a local ROM revision or review the first retail target | [Retail game adapters](docs/retail-game-adapters.md) |
| Diagnose build, setup or game problems | [Troubleshooting](docs/troubleshooting.md) |

Start with offline validation and the disabled firmware build. The read-only probe, Direct LAN and optional regional mode are staged engineering checks only, not public installation steps. All physical tests remain pending.

## Product direction

- **Original hardware:** a removable ESP32-S3 bridge through the existing SummerCart64 USB interface.
- **Input-only multiplayer:** deterministic local execution with peer-acknowledged bounded input windows, redundant UDP packets and clear stalls when input is missing.
- **Guarded cartridge protocol access:** explicit identity/version probes, bounded protocol envelopes, reset handling and conservative uncertainty on interrupted transfers.
- **No mandatory cloud service:** authenticated local LAN play first; reviewed encrypted remote connectivity and matchmaking will follow. The optional regional node directory is being developed independently.
- **Local setup:** Wi-Fi credentials, peer, session and shared authentication key are entered over UART at runtime. No credentials are compiled into firmware; explicit local START is required.

## What's implemented

| Component | Status |
|---|---|
| SC64 protocol + FTDI framing | Linux verified |
| Bounded UDP input-only lockstep | Linux loopback verified |
| Reliable application control and retry handling | Linux verified |
| Descriptor-gated USB host adapter | Linux verified |
| ESP32-S3 USB + authenticated LAN UDP firmware | Runtime setup, HMAC/replay gate and official ESP-IDF cross-build; hardware pending |
| Linux reference opponent | Scripted local execution; two-process loopback convergence under loss, duplication and reordering |
| Retail game adapter tooling | Revision-pinned local edits and BPS export tested; Pokémon Stadium US Rev 2 static audit and original MIPS counter payload verified; inert and controlled two-slot MIPS diagnostics verified; [ROM-installed native RNG and two authenticated Linux peers completed rental battles with matching observed HP, KO and winner](docs/stadium-native-clock.md); [native game-side cartridge endpoint completed six-rental battles with semantic move and roster barriers](docs/stadium-native-cartridge.md); [direct semantic private-LAN](docs/stadium-bridge.md) and [encrypted regional](docs/stadium-regional.md) firmware source paths; physical profile inactive pending qualification |
| Cooperating N64 game integration | Paced sampling, bounded SC64 service and both original demo cross-builds verified offline |
| Community node directory | Local Rust authenticated leases on actual regional sockets, client discovery and measured UDP RTT |
| Regional rooms and relay | Local Rust room creation and one-time invitations, authenticated admission, discovery and restricted SLN3 forwarding tested over UDP |
| Regional host adapter | Linux Rust and portable C SLR1 clients interoperate with existing C SLN3 peers |
| Optional regional firmware mode | Official ESP-IDF cross-build, private-LAN listener and owner-local paired UART provisioning; physical execution pending |
| Encrypted remote game datagrams | AES-GCM/HKDF codec, Linux SLR2 interoperability, explicit private-interface SLR2 policy and encrypted-only official ESP-IDF cross-build; physical/private-NIC execution pending; no public listener |
| Internet matchmaking, public NAT traversal, RetroAchievements, cloud saves | Planned |

## Developer setup

Linux, Python 3, a C11 compiler, Make, OpenSSL development headers/library (libcrypto), and a Rust toolchain with Cargo, rustfmt and Clippy are required for the complete portable preflight:

```sh
sh scripts/preflight.sh
# Optional official firmware build checks: PREFLIGHT_IDF=1 sh scripts/preflight.sh
```

- [Community network services](server/README.md)
- [Product readiness and preflight](docs/readiness.md)
- [Architecture and multiplayer transport](docs/transport.md)
- [Session recovery and reliable delivery](docs/session-reliability.md)
- [USB host adapter and cartridge envelope](docs/usb-host.md)
- [ESP32-S3 firmware setup and troubleshooting](docs/firmware.md)
- [Pokémon Stadium semantic bridge](docs/stadium-bridge.md)
- [Encrypted Pokémon Stadium regional mode](docs/stadium-regional.md)
- [Prepare and verify a private Stadium room](server/pair.md#prepare-a-private-stadium-room-in-one-command)
- [Retire a session and prepare a fresh rematch](server/pair.md#prepare-a-fresh-rematch-after-retirement)
- [Two to four-player lockstep and original four-CPU N64 virtual acceptance](docs/party-lockstep.md)
- [Authenticated owner-private regional discovery](server/discovery.md#authenticated-owner-private-stadium-discovery-sld2)
- [Local runtime Wi-Fi provisioning](docs/local-setup.md)
- [Optional regional firmware transport](docs/relay-mode.md)
- [Paired private UART configuration](server/pair.md)
- [Authenticated LAN sessions and replay protection](docs/authentication.md)
- [Encrypted remote datagram foundation](docs/remote-encryption.md)
- [Encrypted regional rooms](server/encrypted-room.md)
- [Encrypted private-LAN engineering first run](docs/encrypted-private-first-run.md)
- [Board and USB host power review](docs/hardware.md)
- [Retail ROM adapters and Pokémon Stadium target](docs/retail-game-adapters.md)
- [Cooperative game integration and original N64 demo](docs/cooperative-game.md)
- [Delayed input pacing and cartridge I/O](docs/game-pacing.md)

![Trusted-LAN multiplayer path](assets/lan.svg)

![Authenticated session and replay gate](assets/auth.svg)

![Board data paths and power gate](assets/board.svg)

![Delayed input pacing](assets/pacing.svg)

![USB host adapter readiness gates](assets/host.svg)

SummerLink is independent of the SummerCart64 project and its maintainers. No game assets or ROMs are included.

## Software licensing

| Original software | License |
| --- | --- |
| Firmware, clients, adapters and tools | [GPL-3.0-only](LICENSES/GPL-3.0-only.txt) |
| Regional nodes, directory and other server software | [AGPL-3.0-only](LICENSES/AGPL-3.0-only.txt) |

See [LICENSING.md](LICENSING.md) for exact scope, third-party terms and exclusions. These licenses do not grant rights to commercial games, proprietary firmware, assets or recordings.
