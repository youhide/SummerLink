# Pokémon Stadium: local package and future bench acceptance

> [!CAUTION]
> The actual hardware runtime remains inactive. No board/cartridge combination
> is qualified, no retail image is authorized for flashing, and this
> procedure does not override the electrical or game-timing release gates.

The first retail target is canonical Pokémon Stadium US Rev 2, ordinary
rental Free Battle without Transfer Pak. The current private emulator
acceptance generates original diagnostic code locally from a verified
owner-provided image. It neither supplies nor redistributes any Nintendo
game content.

## 1. Complete the no-hardware package

Use Linux, GNU MIPS GCC 14.2.0/binutils 2.44, C11/OpenSSL, and the same
official Mupen64Plus 2.6.0 release bundle plus DEBUGGER=1 upstream core
documented in [the native cartridge endpoint](stadium-native-cartridge.md).
Use the original canonical big-endian 32 MiB image, not an arbitrary patched
copy:

```sh
python3 tools/rom-adapter/stadium.py /private/path/original.z64
make check
export MIPS_CC=mips64-linux-gnuabi64-gcc-14
export MIPS_BINUTILS_PREFIX=mips64-linux-gnuabi64-
sh scripts/build-stadium-retail-runtime.sh build/retail-runtime
MUPEN_BUNDLE=/path/to/official/bundle \
MUPEN_DEBUGGER_CORE=/path/to/debugger/core \
  sh scripts/test-stadium-retail-runtime.sh /private/path/original.z64
```

The test runs an inactive physical profile and explicit virtual SC64 role
images with fresh private credentials. It validates native game/clock,
controller values, actual HP/KO/winner, virtual cart envelopes, authenticated
UDP and terminal outage. Temporary images are removed automatically.
The original game fingerprint must match; a wrong revision is rejected.
No external ROM, key, generated ROM, game assets or binary belongs in Git.

A **passing normal battle is not itself the release gate**. The previous raw-SI tests exposed actual roster divergence under independent
pacing; the six-rental semantic fixture now converges, but the supported
rule/scene scope remains bounded. See the live acceptance limits. Do not bypass a failed
stress test or resume a terminal session.

## 2. Prepare the independent bridge software

Use the official ESP-IDF v5.4.2 environment and the
[existing firmware installation and first-run instructions](getting-started.md),
including the default disabled build and official optional firmware profile
checks. The ESP32-S3 firmware includes an explicit source-only
[Stadium direct semantic profile](stadium-bridge.md) and
[encrypted regional profile](stadium-regional.md); their configuration
is local, not embedded in the game runtime. Run the source-only preflight
with `PREFLIGHT_RETAIL=1` if the pinned MIPS compiler is available and
`PREFLIGHT_IDF=1` only in the official IDF environment.

At this stage no physical USB connection, flash, AP join, START or public
port is required. No server is needed for Direct private-LAN validation.

## 3. Electrical board qualification is separate

Follow the [board, USB role and power review](hardware.md). Establish the
exact board and cartridge revisions, independent UART0 setup path, native
USB host data path, CC/role, regulated current-limited and reverse-isolated
VBUS, actual power-source combinations and safe shutdown behavior. Use a
reviewed current-limited bench fixture and dummy load before attaching an
N64 or cartridge. The development board's connector shape and a successful
source build do not qualify it. The optional
[prototype enclosure](../hardware/enclosure/README.md) is mechanically
unvalidated and does not qualify the electrical path.

**Stop if a hardware prerequisite is unknown.** Only after qualification
may reviewed personnel execute the existing read-only identity probe.
The physical device must enumerate as expected and the reset/version
sequence, abort and physical power-off behavior must be observed before
any application command is authorized.

## 4. Future controlled physical game integration

This is the target acceptance order, not an instruction to activate the
current ROM:

1. Demonstrate the existing [single-console engineering smoke](single-console-smoke.md)
   with the qualified bridge, original cooperating demo and scripted Linux
   reference peer. That is a transport/hardware smoke, not a retail game.
2. Obtain a distinct trusted private-LAN session for the actual retail
   runtime, require complementary roles and matching canonical game
   revision/build, and generate fresh independent authentication secrets
   only through the [local provisioning flow](local-setup.md). The game
   receives only a session identity and role, never the Wi-Fi password or
   network key. Do not repurpose the emulator-only role generator for
   physical activation.
3. Before a physical retail image is allowed, review the native PI
   arbitration/address mapping on the actual SC64, supply an explicitly
   reviewed real-PI start/configuration path, and validate authoritative
   game tick/end alignment and reset handling. The current public generator
   enables only the virtual SC64 fixture; the physical implementation is
   deliberately default-inactive.
4. For the first physical retail battle, observe identity, confirmed
   input flow, peer authentication, disconnect/reconnect terminal behavior,
   actual HP/KO/winner and game state on two qualified peers. An ordinary
   Linux scripted opponent is not a full Pokémon Stadium counterpart.
   The actual retail emulator fixture remains loopback-only until its
   private-network integration is independently reviewed.
5. Confirm board protection/power-off behavior externally; logical USB
   root disable is not proof that VBUS is removed. A failure requires an
   entirely fresh authorized session, not automatic reconnect. For regional
   play, see the [explicit retirement and rematch workflow](../server/pair.md#prepare-a-fresh-rematch-after-retirement).

## 5. Supported first retail scope and reviewed acceptance checklist

- Exact canonical Pokémon Stadium US Rev 2; ordinary untimed two-player
  Rental Free Battle, using normal menu entry, legal move selections and
  forced roster replacements. One-rental and six-rental normal outcomes
  are verified in the private native emulator fixture.
- Not verified: timed rules, voluntary forfeit, Transfer Pak, tournaments,
  minigames, CPU opponents, other ROM revisions or other titles.
- Before any physical game activation: exact board/cartridge qualification,
  observed read-only probe, protected VBUS and independent UART0 path,
  reviewed real PI/SC64 bus behavior, matching canonical revision/session,
  actual private-NIC binding at both endpoints, and explicit manual START.
- First reviewed retail acceptance: complete an ordinary match; compare
  authoritative decisions, HP/KO/winner and terminal acknowledgement;
  deliberately interrupt the link and verify no unconfirmed action is
  released and no automatic reconnection occurs. Confirm physical supply
  shutdown externally.

No universal game compatibility, public Internet service, binary release,
or physical approval follows from the current software results.
