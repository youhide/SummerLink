# Pokémon Stadium native runtime allocation

The private Rev 2 native-clock adapter now has a concrete loader for original
game-side runtime code. This is a **private emulator diagnostic**, not a
consumer ROM patch or physical cartridge release.

The actual main-pool initializer uses external limits of 4 MiB or 6 MiB. The
diagnostic verifies both original delay-slot instructions and caps the pool
at 0x803F0000, reserving 64 KiB before the minimum 4 MiB boundary. The
diagnostic intentionally limits the pool to the same extent even in the
otherwise larger profile; this must be reviewed for broader game paths.

The pinned public map marks padding after ROM 0x1FE1050. The generator
verifies filler bytes before placing the original 256-byte marker payload at
0x1FE2000. Nine original 12-byte resident loader sections use nonoverlapping
validated padding. At the original ROM-device initialization call, the
loader preserves the caller's return address, invokes the actual original
ROM initialization, calls the original cartridge ROM DMA service with
0x1FE2000 / 0x803F0000 / 256 bytes, invokes the original instruction-cache
invalidation routine, and executes the loaded native marker function.
The game continues its ordinary initialization.

No debugger memory write installs or executes the loader/payload; it
observes the boot arguments, calls and persistent marker. In the actual
two-peer native-clock battle, both observed one pool reservation, one
loader entry, one payload DMA, one instruction-cache invalidation, one
native marker execution before the first frame, and **4,192 marker checks
with zero errors**. Both completed 4,144 confirmed controller polls, four
turns, one KO, 126/126 to 0/126 displayed HP and winner 2 under 510 deliberately
dropped UDP datagrams per peer. The fixture at this stage still stages
controller and seed data through the Linux debugger.

## Portable game-side cartridge coordinator

The new original `sl_stadium_runtime` connects the existing cooperative
SC64 word transport and game input window into a game-specific poll
boundary. It requires explicit start, retains one immutable local sample,
services at most one PI word operation per step, and only returns the
controller pair once verified by the native lockstep receiver. It retains
cumulative progress and can continue servicing while idle. A backwards
clock, terminal cart condition, invalid lifecycle or five-second poll
deadline fails closed; it never fabricates a remote input.

A ROM-free two-device BRAM/register simulation completed 256 polls per
role, intentionally omitted 170 outgoing windows, exercised 169,460
waiting steps and compared every actual confirmed input value. Explicit
start, idle behavior, terminal abort and timeout passed; the same test
passed address/undefined-behavior sanitizers.

## Reproduce

```sh
sh scripts/build-stadium-runtime-probe.sh build/runtime-probe
MUPEN_BUNDLE=/path/to/official/bundle \
MUPEN_DEBUGGER_CORE=/path/to/debugger/core \
  sh scripts/test-stadium-runtime-probe.sh /private/path/original.z64
make check
```

The original payload build needs official libdragon or GNU MIPS cross
binutils selected through MIPS_BINUTILS_PREFIX. The private emulator
test requires the exact owner-provided canonical source and performs no
hardware access. No ROM, executable payload binary, save or game assets
are included in the repository.

This confirms a specific loader path and memory lifetime in the tested
battle only. The next step is executing the native C cartridge endpoint
from this reserved region, testing the shared PI bus boundary, eliminating
debugger controller/seed staging, and then reviewing physical electrical
qualification. No consumer-ready hardware claim follows from this probe.

The next [native cartridge endpoint](stadium-native-cartridge.md) executes the full original cartridge coordinator in MIPS code and completes an actual battle through virtual SC64/UDP without debugger controller or seed writes.
