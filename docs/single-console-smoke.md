# Single-console engineering smoke test

> [!CAUTION]
> **No physically qualified board configuration exists yet.** This is a prospective engineering-bench protocol, not a consumer installation guide. Incorrect USB power can damage equipment. Do not connect a cartridge before the [electrical qualification and release gate](hardware.md#compatibility-and-release-gate) has been satisfied for the actual configuration. Logical USB shutdown cannot isolate external VBUS.

The Linux reference peer allows one original N64 cooperative demo to exchange authenticated controller inputs with a scripted software opponent instead of requiring a second physical console and bridge. The console continues to execute and draw its game locally; Linux runs the same portable lockstep, pacing, LAN coalescer and SLN3 authentication code. This is not a retail-game emulator, a controller forwarder, a streaming service or an Internet multiplayer implementation.

## Offline acceptance

From the repository root, a C11 compiler, Make and OpenSSL development library are sufficient to build the peer:

```sh
make -C examples/linux-input-peer
cargo test --manifest-path server/Cargo.toml --locked --test reference_peer
```

The integration runs two actual Linux peer processes, first over direct loopback UDP and then through an isolated loopback packet proxy that drops every seventh packet, duplicates every eleventh and holds every thirteenth for reordering. It checks the exact confirmed-input digest and both cursor positions at tick 120, including an ASan/UBSan run with the same fault pattern. Both peers produced:

```text
tick 120 digest 57162454791adb25 P1 80,176 P2 240,116
```

The test also rejects a loopback address in private-LAN mode, world-readable configuration files and symbolic links. Both processes use fresh random nonces and independently retain their bounded input windows. The fault proxy and scripted fixtures never access a physical interface. A private-NIC run is not established by loopback; electrical qualification, actual interface routing, timing and game/bridge I/O remain separate physical gates.

## Future supervised one-console procedure

1. Independently complete the [bench power and role checks](hardware.md#bench-acceptance-before-connecting-a-cartridge) for the exact bridge/cart/cable/power combination. Only then run the disabled firmware and the one-shot read-only probe using the [engineering installation sequence](getting-started.md#4-first-read-only-cartridge-probe). Confirm identity/version and stop the logical host. A second physical bridge is not required for this probe.
2. On a reviewed private LAN, reserve and verify the bridge and Linux host addresses. They must be distinct unicast addresses within the same wholly private IPv4 prefix. Review the Linux host's actual route/firewall policy and ensure no port forwarding or other exposed interface; no public network or regional server is needed.
3. Generate a new session identifier and game key in a private local directory, using Bash in a terminal with capture and tracing disabled. The key is never passed on the command line or printed. Enter the actual reviewed addresses and local UDP ports (1024–65535) when prompted.

```bash
(
    set -eu
    set +x
    umask 077
    set -o noclobber
    dir="$HOME/.summerlink-local/single-smoke"
    mkdir -p "$HOME/.summerlink-local"
    mkdir "$dir"
    openssl rand -hex 8 > "$dir/session-id.local"
    openssl rand -hex 32 > "$dir/game-key.local"
    read -r -p "Linux private IPv4: " linux_ip
    read -r -p "Linux UDP port: " linux_port
    read -r -p "Bridge private IPv4: " bridge_ip
    read -r -p "Bridge UDP port: " bridge_port
    {
        printf "%s\n%s\n%s\n%s\n1\n" "$linux_ip" "$linux_port" "$bridge_ip" "$bridge_port"
        cat "$dir/session-id.local" "$dir/game-key.local"
    } > "$dir/reference.local"
)
```

If the directory exists, choose a fresh path rather than overwriting. Reject an all-zero session; regenerate in a fresh directory if needed. The reference file has exactly seven LF-terminated lines: Linux IPv4, Linux port, bridge IPv4, bridge port, role, session identifier and game key. The executable accepts only owner-owned regular files with no group/other permissions, rejects symlinks, malformed fields and degenerate keys. Treat this file and the game-key file as credentials. Do not commit them or send them to a server.

4. Build the original homebrew pair using the same revision and private session identifier as in [step 5](getting-started.md#5-prepare-the-first-original-homebrew-game). The console uses **player0.z64** (role 0); Linux runs role 1 without a ROM. Load only the original cooperative demo using the previously verified standalone cartridge menu. Flash the reviewed Direct-only firmware while the cartridge is disconnected, following the engineering-only instructions.
5. Enter the bridge's Wi-Fi fields and verified peer address/ports in its private UART terminal. The bridge role is 0, remote peer is the Linux IPv4, local UDP port is the bridge port, peer UDP port is the Linux port. Enter the same session ID and game key from the private files; use a local private editor and terminal, not a logged command or shell history. Leave the bridge waiting for manual START.
6. On the reviewed Linux interface, start the reference peer:

```sh
build/linux-input-peer --private-lan "$HOME/.summerlink-local/single-smoke/reference.local"
```

Then manually authorize the bridge's START only after confirming the physical checks and correct configuration. The reference peer binds its exact assigned local IPv4 and connects only to the specified peer, requires a unique active interface with a wholly private prefix, and rechecks that binding every 100 ms. This is a fail-closed source/address check, not a substitute for reviewed routing and firewall policy. It has a 60-second total engineering deadline, 5-second authenticated-input idle timeout and 15-second confirmed-progress timeout; it never rebinds or resumes an old session. Start a fresh session if setup does not complete in time.

7. Observe the reference terminal and N64 display. The terminal reports confirmed tick and the two cursor positions; the Linux role uses a deterministic scripted square motion, while the N64 role uses its real local controller. The console should show confirmed progress and both cursors moving according to their inputs. A temporary delay must stall the simulation rather than invent input. This test does not establish real-world latency or prove display synchronization from a terminal screenshot.
8. End the test manually with Ctrl+C on Linux and the documented abort procedure on the bridge. Confirm the independently reviewed physical power-off path before disconnecting. On any unexpected identity, input, timing or electrical behavior, stop and reconcile; never repeat an uncertain session. Use fresh credentials for another run.

The software opponent is useful for reducing the required equipment for an initial test, not for qualifying unreviewed hardware. General use and consumer release remain blocked until documented physical qualification.
