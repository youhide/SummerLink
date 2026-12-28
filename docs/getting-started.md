# Installation and first run

> [!CAUTION]
> **Engineering-only procedure.** No bridge/cartridge combination is physically qualified for public use. General users should stop after the offline source-build section; no hardware is required. The remaining steps are a supervised validation plan for an engineering bench with independently reviewed electrical protection, not a consumer installation guide. An incorrect USB power path can damage hardware. See the [compatibility matrix and release gate](hardware.md#compatibility-and-release-gate).

SummerLink's cooperating N64 demo is the first physical engineering target through SummerCart64 and an ESP32-S3 bridge. The [Pokémon Stadium native retail endpoint](stadium-native-cartridge.md) separately completes actual battles through a virtual SC64 bus in Linux; follow its [retail package and future bench gate](stadium-bench-start.md), not the homebrew procedure, for that target. Both games execute locally. The network carries authenticated controller input, not video or ROM data.

**Development status:** the Linux preflight and official ESP-IDF cross-builds pass. No physical bridge, cartridge, console, private-interface session or enclosure fit has been verified. There is no ready-to-flash release, universal retail-game support or Internet matchmaking service. Follow the gates below in order; a passing build is not permission to connect an unreviewed board.

## Choose a path

| Goal | Configuration | Server needed? |
|---|---|---|
| Prepare and verify software only | Default disabled firmware and Linux preflight | No |
| Engineering bench: first board/USB validation | Probe-only firmware | No |
| Engineering bench: first two-player game after the probe passes | Direct private-LAN firmware | No |
| Engineering bench: optional local relay after direct play is validated | Relay-enabled firmware + explicit private-LAN regional service | Linux host on the same private LAN |
| Engineering bench: encrypted relay after previous gates | [Encrypted-only firmware and separate SLR2 private service](encrypted-private-first-run.md) | Reviewed private Linux interface |

For ordinary use, stop after offline validation. The following sequence is only for qualified engineering personnel validating a specific hardware configuration: disabled build, independent electrical bench checks, read-only probe, then Direct LAN.

## 1. Software and hardware prerequisites

For compilation:

- A recent Linux development machine is the verified path. ESP-IDF also provides an official macOS toolchain; SummerLink has not been cross-built on macOS in this validation.
- [Official ESP-IDF v5.4.2 setup](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/get-started/linux-macos-setup.html), including its Python environment, CMake, Ninja and Xtensa compiler.
- A C11 compiler, Make, OpenSSL development library and a Rust toolchain with Cargo/rustfmt/Clippy for the Linux preflight and optional server.
- An installed [official libdragon](https://github.com/DragonMinded/libdragon) toolchain compatible with the [pinned demo build](cooperative-game.md#original-n64-demo-source), for the original N64 homebrew.

For a future single-console engineering smoke test, the [Linux reference opponent](single-console-smoke.md) replaces the second physical setup; the first bridge must still be independently qualified. For two physical players, each needs an original N64, working SummerCart64 with its own configured SD card/menu, controller/display, and its own **reviewed** ESP32-S3 host-capable bridge. A standard USB-C cable or the presence of two USB-C connectors is not proof of safe host support. Direct mode needs a trusted WPA2 private IPv4 LAN, with both bridges on the same directly connected subnet.

Before any physical USB connection:

- [ ] Confirm the exact schematic/revision, independent USB-to-UART bridge and native OTG connector.
- [ ] Confirm USB host role/CC termination, regulated VBUS, current limiting and reverse-current protection along the intended cable/power path.
- [ ] Confirm the cartridge's Full Speed enumeration and actual power requirements can be supported. Do not treat the FT232H advertised maximum current as measured consumption.
- [ ] Plan a safe power-off/disconnect procedure for faults. The firmware's USB root-port disable is not proof that external VBUS is off.

Read the full [board and power review](hardware.md). The optional [3D-printable prototype enclosure](../hardware/enclosure/README.md) is a separate mechanical design, not a verified fit or electrical approval. If any of these checks are unknown, stop after software preparation.

## 2. Build from source (no board connected)

Install ESP-IDF in an independent directory according to its official guide. A Linux/macOS shell with the required prerequisites can use:

```sh
mkdir -p "$HOME/esp"
git clone --branch v5.4.2 --recursive https://github.com/espressif/esp-idf.git "$HOME/esp/esp-idf"
cd "$HOME/esp/esp-idf"
./install.sh esp32s3
. ./export.sh
idf.py --version
```

If the IDF installation already exists, activate it with `. "$HOME/esp/esp-idf/export.sh"` instead of cloning over it. The version should be `ESP-IDF v5.4.2`.

In a separate working directory, clone SummerLink:

```sh
git clone https://github.com/youhide/SummerLink.git
cd SummerLink
sh scripts/preflight.sh
```

Optionally build all eight official configurations in a fresh ignored local directory:

```sh
PREFLIGHT_IDF=1 sh scripts/preflight.sh
```

No USB device is needed. See [preflight results and remaining gates](readiness.md).

For a specific firmware image, run the following in Bash from the SummerLink root. It makes a new build directory and refuses to overwrite an existing one; no personal network settings are used.

```bash
build_profile() {
    profile="$1"
    usb=n; lan=n; relay=n; encrypted=n; stadium=n; stadium_relay=n; party=n; stack=6144
    case "$profile" in
        disabled) ;;
        probe) usb=y ;;
        direct) usb=y; lan=y ;;
        relay) usb=y; lan=y; relay=y ;;
        encrypted) usb=y; lan=y; relay=y; encrypted=y; stack=8192 ;;
        stadium) usb=y; lan=y; stadium=y; stack=8192 ;;
        stadium-relay) usb=y; lan=y; relay=y; encrypted=y; stadium_relay=y; stack=8192 ;;
        party) usb=y; lan=y; party=y; stack=8192 ;;
        *) printf 'Unknown profile\n' >&2; return 1 ;;
    esac

    work="$PWD/build/install-$profile"
    mkdir -p "$PWD/build" || return 1
    mkdir "$work" || return 1
    sed -e "s/CONFIG_SUMMERLINK_ENABLE_USB_PROBE=n/CONFIG_SUMMERLINK_ENABLE_USB_PROBE=$usb/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_LAN=n/CONFIG_SUMMERLINK_ENABLE_LAN=$lan/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_RELAY=n/CONFIG_SUMMERLINK_ENABLE_RELAY=$relay/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_ENCRYPTED_RELAY=n/CONFIG_SUMMERLINK_ENABLE_ENCRYPTED_RELAY=$encrypted/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_STADIUM_SEMANTIC=n/CONFIG_SUMMERLINK_ENABLE_STADIUM_SEMANTIC=$stadium/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_STADIUM_RELAY=n/CONFIG_SUMMERLINK_ENABLE_STADIUM_RELAY=$stadium_relay/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_PARTY=n/CONFIG_SUMMERLINK_ENABLE_PARTY=$party/" \
        -e "s/CONFIG_ESP_MAIN_TASK_STACK_SIZE=6144/CONFIG_ESP_MAIN_TASK_STACK_SIZE=$stack/" \
        firmware/esp32s3/sdkconfig.defaults > "$work/sdkconfig.defaults" || return 1

    cmake -G Ninja -S firmware/esp32s3 -B "$work/compile" \
        -DIDF_TARGET=esp32s3 -DSDKCONFIG="$work/sdkconfig" \
        -DSDKCONFIG_DEFAULTS="$work/sdkconfig.defaults" &&
    cmake --build "$work/compile" --parallel 2
}

build_profile disabled
```

For offline build verification or supervised engineering work, call `build_profile probe`, `build_profile direct`, `build_profile relay`, `build_profile encrypted`, `build_profile stadium`, `build_profile stadium-relay`, or `build_profile party` as needed. The encrypted and [Stadium semantic](stadium-bridge.md) / [encrypted Stadium regional](stadium-regional.md) profiles and the [PARTY profile](party-lockstep.md) are separate source-only engineering paths, not consumer flashing options. Use a fresh directory for a changed configuration rather than reusing an old sdkconfig. The selected build produces `compile/summerlink.bin` and the matching bootloader and partition table in that profile's directory.

Before flashing, check the generated config for the exact intended profile:

```sh
grep '^CONFIG_SUMMERLINK_ENABLE_' "$work/sdkconfig" || true
```

| Profile | Enabled flags |
|---|---|
| disabled | none |
| probe | USB_PROBE |
| direct | USB_PROBE, LAN |
| relay | USB_PROBE, LAN, RELAY |
| encrypted | USB_PROBE, LAN, RELAY, ENCRYPTED_RELAY (8192-byte stack allowance) |
| stadium | USB_PROBE, LAN, STADIUM_SEMANTIC (8192-byte stack allowance) |
| stadium-relay | USB_PROBE, LAN, RELAY, ENCRYPTED_RELAY, STADIUM_RELAY (8192-byte stack allowance) |
| party | USB_PROBE, LAN, PARTY (8192-byte stack allowance; [original engineering demo only](party-lockstep.md)) |

The generated config must not enable Wi-Fi NVS configuration. The build contains no SSID, password, session key or player-specific setting. All user credentials are collected locally at runtime.

## 3. Engineering bench only: flash a reviewed ESP32-S3 board (cartridge disconnected)

**Stop here for ordinary use. The following is a supervised engineering procedure, not an approved public installation. It has not been executed as part of SummerLink validation.** Flashing overwrites portions of the target ESP32 firmware; preserve anything needed from the board first. It does not program SummerCart64.

1. Keep the cartridge, native OTG cable and N64 disconnected from the ESP32. Check the target board and its independent programming/UART connector.
2. Connect only the verified programming/UART connector to the computer. Identify the exact serial port using the board's documentation and [Espressif serial connection guide](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/get-started/establish-serial-connection.html). Do not let a flasher select an arbitrary device.
3. If necessary, use the board manufacturer's documented download-mode procedure. Do not improvise wiring or drivers.

From the SummerLink root, select the **already built** profile explicitly. Set the serial port to the actual verified device, not the example value.

```sh
profile=disabled
work="$PWD/build/install-$profile"
PORT=/dev/ttyUSB0  # example only; replace with the verified UART port

idf.py -C "$PWD/firmware/esp32s3" -B "$work/compile" \
  -D SDKCONFIG="$work/sdkconfig" \
  -D SDKCONFIG_DEFAULTS="$work/sdkconfig.defaults" \
  -p "$PORT" flash
```

This is Espressif's normal flash target, which writes the matching bootloader, partition table and application together. Do not use `erase-flash`, `--force`, arbitrary flash offsets or an unrelated image. Flash and monitor are separate steps so that the owner retains control over the physical connection.

For the disabled profile alone, open the monitor:

```sh
idf.py -C "$PWD/firmware/esp32s3" -B "$work/compile" \
  -D SDKCONFIG="$work/sdkconfig" \
  -D SDKCONFIG_DEFAULTS="$work/sdkconfig.defaults" \
  -p "$PORT" monitor
```

Expected source-defined message: `USB probe disabled.` This proves only that the disabled application booted, not that USB host or power circuitry works. Exit IDF Monitor using its documented exit shortcut (Ctrl-]); close it before opening another terminal or flashing.

## 4. First read-only cartridge probe

Only after the [hardware gate](hardware.md) has been independently satisfied, build and flash the probe profile using the same procedure above **with the cartridge disconnected during flashing**. Use the board's reviewed power and data paths for the first cartridge connection; do not hot-plug an unknown or unpowered arrangement. Keep the independent UART0 path available.

Open a private serial terminal at 115200 baud, 8 data bits, no parity, 1 stop bit, no flow control, local echo and capture disabled. The probe profile asks for explicit local authorization. It does not collect Wi-Fi credentials.

- Before any authorization, verify the intended host power/data path again.
- Type `START` manually only when ready for the reviewed read-only probe. No helper sends it automatically.
- Expected source-defined success marker: `SCv2 firmware ...; read-only probe complete`. Record the reported version and hardware configuration privately. The probe-only profile then closes the logical USB host path; reboot for a new attempt. If the complete read-only probe has not succeeded within 20 seconds of logical root-port enable, the attempt terminates. Logical disable does not guarantee external VBUS is off.
- If identity, version, descriptor negotiation or power behavior is unexpected, stop. Do not try a different firmware image, force USB configuration or enable multiplayer to bypass the probe.

The identity/version probe performs FTDI reset/handshake and read-only SC64 identification. It does not update cartridge firmware or upload a ROM. Confirm both intended bridges independently before attempting the first cooperative game.

## 5. Prepare the first original homebrew game

Begin with Direct mode, after both read-only probes pass. Both game images must share a fresh game session identifier but have complementary roles. The shared game authentication key is separate from the session identifier; it is never built into the ROM.

In a private directory outside the repository, create a fresh session ID using an operating-system CSPRNG. Generate the game key separately only for manual setup; the optional paired provisioning helper generates it itself. The session ID may be used in the build command; the key must never be printed, passed as a command-line argument, or stored in the repository.

```bash
direct_dir="$HOME/.summerlink-local/direct-session"
(
    set -eu
    umask 077
    set -o noclobber
    mkdir -p "$HOME/.summerlink-local"
    mkdir "$direct_dir"
    openssl rand -hex 8 > "$direct_dir/session-id.local"
)
```

If the directory already exists, choose a fresh directory name; do not overwrite or reuse an old session. Stop on a failed command. Reject the all-zero session ID and regenerate if necessary.

With the official libdragon toolchain activated (`N64_INST` must point to its installation and its `bin` directory must be on PATH), build both roles from the same repository revision:

```bash
(
    set -eu
    session="$(cat "$direct_dir/session-id.local")"
    test "$session" != 0000000000000000
    mkdir -p build
    sh scripts/build-homebrew-pair.sh "$session" build/install-homebrew
)
```

The helper builds in a fresh isolated scratch tree, checks both ROM headers and rejects byte-identical roles before copying them to a new output directory. It refuses an existing output path and never reads the game key. Use a new output directory each time, and use the pair only after the command succeeds. Both builds have been verified offline; no physical ROM execution is claimed.

With the console off and its existing SD card/menu working, use the normal SummerCart64 standalone SD/menu procedure to load only the generated, original homebrew image for that role. Back up the existing SD contents first; do not format the card, replace its menu, or update cartridge firmware solely for this guide. See the upstream [SummerCart64 startup guide](https://github.com/Polprzewodnikowy/SummerCart64/blob/main/docs/00_quick_startup_guide.md). When the bridge owns the USB link, do not run a separate SC64 deployer/debug session at the same time.

## 6. First direct-LAN game

Build and flash the Direct profile on each reviewed bridge with the cartridge disconnected. Then use the already validated physical connection procedure.

Before authorization, arrange stable, verified DHCP addresses for both bridges on the same trusted private subnet. The station addresses must be known to both players; use the router's DHCP reservation workflow and verified station identities rather than guesses. Do not enable Internet port forwarding, route across subnets, or substitute a public server.

For Direct-only firmware, the [owner-local paired provisioning helper](../server/pair.md#direct-lan-without-a-server) can prepare both complementary UART streams using the session ID from step 5. It independently generates their shared game key without any server or serial connection. Use only after successful pair generation. Alternatively, for manual setup generate the fresh key in the private session directory with `(umask 077; set -o noclobber; openssl rand -hex 32 > "$direct_dir/game-key.local")` in Bash. Choose one key source; never mix a generated pair with a different manual key.

Open each local private UART terminal. Enter the corresponding prepared stream or the following manual fields, one line at a time, using [local provisioning](local-setup.md). If using the relay-enabled build instead, select DIRECT first; the direct-only build starts with the SSID.

| Field | Player 0 bridge | Player 1 bridge |
|---|---|---|
| SSID and passphrase | Reviewed local WPA2 network | Reviewed local WPA2 network |
| Peer private IPv4 | Actual player 1 bridge address | Actual player 0 bridge address |
| Local / peer UDP port | 42464 / 42464 by default | 42464 / 42464 by default |
| Local player | 0 | 1 |
| Game session | Matching generated session | Same session |
| Shared session key | Same fresh game key, entered privately | Same fresh game key, entered privately |

Confirm the original homebrew role/session is correct on each console. Its display labels the players P1/P2; the UART configuration uses roles 0/1 respectively. Type `START` on each bridge manually only after the hardware and settings review.

The firmware first verifies the read-only probe and local game presence, then authenticates its peer. Expected source-defined markers include `Waiting for authenticated LAN peer` followed by `Authenticated LAN peer confirmed; cooperative input armed`. The demo should show both players' cursors and confirmed tick progress when both inputs are available; it must wait rather than invent inputs when the peer is unavailable. Compare behavior on both consoles and stop if they diverge or a fault appears. The actual frame timing, USB transactions and power behavior are physical test gates.

### Optional regional relay

After Direct mode succeeds, the [private-LAN regional setup](../server/private-lan.md) and [paired provisioning workflow](../server/pair.md) are available as an optional development path. This requires a separately reviewed Linux host on the same private subnet. The server has an explicit private-LAN listener but its actual NIC operation has not been validated in the isolated environment.

For a physical first run, prepare game builds and terminal input files before starting a room whenever possible. The 120-second regional room lifetime is currently a hard development limit, not a normal match duration. The [regional installation sequence](regional-first-run.md) describes the static-room approach that allows preparing matching game images before the server starts. Do not attempt remote Internet matchmaking or port forwarding.

## 7. Stop and recover

On any fault, abort or finished test, send Control-C or Control-D to each local UART setup/session (ensure the terminal passes the control byte instead of consuming it). Stop the regional service if used. Never assume software shutdown removes external VBUS; follow the reviewed power-off path before disconnecting. Do not unplug or swap a powered cartridge or bridge to force recovery.

Restart with a fresh explicitly authorized session, independent new game key and, for regional mode, fresh room credentials. Do not replay uncertain game/application actions or silently reuse an old room.

See [troubleshooting](troubleshooting.md) for stage-by-stage checks and [physical readiness](readiness.md) for the remaining acceptance gates.
