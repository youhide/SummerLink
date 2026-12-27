# SummerLink

![SummerLink architecture: original N64, SummerCart64, ESP32-S3 and a remote peer](assets/architecture.svg)

A research project bringing modern network connectivity to original Nintendo 64 hardware through SummerCart64 and an ESP32-S3 USB host. The long-term goal is online multiplayer, RetroAchievements and cloud saves, without replacing the console.

**Current status: Linux-only proof of concept.** No flashcart, radio, or console has been connected or programmed. Retail games are not automatically network-enabled.

## First study: two small, independent layers

- **Cartridge link:** bounded SC64 command decoder and FTDI packet stripping; only identity and firmware-version queries can be encoded.
- **Network link:** two-peer input-only lockstep with a fixed eight-frame buffer. No video, ROM or console memory is transferred.
- **Evidence:** deterministic mock cartridge input and real loopback UDP sockets, including deliberately omitted, duplicated and reordered datagrams.

| Result | Verified |
|---|---:|
| Stream split positions | 27 |
| Frames consumed per UDP peer | 4,096 |
| Datagrams delivered / deliberately omitted | 3,072 / 1,024 |
| Waits for missing inputs | 1,024 |
| Final peer digest | Identical |

See [Study 001: transport and multiplayer](docs/001-transport.md) for the exact methodology, reference links, and open questions.

## Run locally

Linux, a C11 compiler and Make; no dependencies, tools from vendors, or physical hardware required.

```sh
make test
make sanitize
```

## Direction

1. Prove descriptor enumeration, vendor-specific FTDI control requests and safe read-only queries on a USB-host implementation.
2. Add bounded, acknowledged application messages to a cooperating original homebrew program.
3. Measure real end-to-end USB and Wi-Fi jitter; implement adaptive delay and authenticated sessions before Internet play.
4. Evaluate game-specific integration, RetroAchievements and cloud saves independently.

The study does not use game assets or copyrighted ROMs. It is independent of the SummerCart64 project and its maintainers.
