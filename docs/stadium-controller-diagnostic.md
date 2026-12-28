# Rev 2 controller diagnostic

This is a bootable **inert diagnostic**, not multiplayer. It generates a local
modified copy of an exact, legally obtained Pokémon Stadium US Rev 2 ROM.
It never changes game input, adds no assets, and never writes to the source.

## What changed and why

The direct SDK controller read at resident virtual address 0x80005AE4 is
redirected to a two-instruction tail trampoline in documented padding at ROM
0x1F70 (virtual 0x80001370). The trampoline jumps to the original SDK
controller read; its original JAL return address, registers and delay slot
are preserved. The 16-byte pad was checked against the exact ROM fingerprint,
its preceding return and zero padding, with no direct branch target in the
scanned resident code region. It was also checked in actual emulated RAM.
This is evidence for this small placement only, not a general allocator.

The checksum implementation accepts only the known CIC-6103 boot fingerprint
and recomputes the original header first. Rev 2 exposes an equality edge case
in the commonly used [legacy checksum algorithm](https://n64dev.org/n64crc.html):
the comparison must include equality. The actual IPL3's unsigned less-than
test and zero branch establish that rule; the corrected calculation exactly
matches the original header. Bootcode is never modified. Synthetic equality
and zero-window tests guard the correction.

```sh
python3 tools/rom-adapter/stadium_diagnostic.py /private/path/original.z64 /private/path/diagnostic.z64
```

The diagnostic path is opt-in, revision-locked, refuses overwrite, and does
not distribute a ROM or BPS. Do not load it onto unqualified physical hardware.

## Reproducible emulator trace

Use the official [Mupen64Plus 2.6.0 release](https://github.com/mupen64plus/mupen64plus-core/releases/tag/2.6.0)
plugin bundle and compile its official source core with `DEBUGGER=1 OSD=0
NETPLAY=0 VULKAN=0`. This was built with Debian 13 development dependencies
SDL2, libpng, binutils, X11 headers, NASM and zlib; no patched emulator source
or unofficial binary was used. The headless harness uses the debugger-enabled
library, official RSP and Rice graphics (offscreen), no audio plugin, and an
original scripted two-controller input plugin. No screenshot or audio
is generated; private temporary ROM and save/config data are removed on exit.

```sh
MUPEN_BUNDLE=/path/to/extracted/official/bundle \\
MUPEN_DEBUGGER_CORE=/path/to/core/projects/unix \\
  sh scripts/test-stadium-trace.sh /private/path/original.z64
```

| Runtime observation | Original | Inert diagnostic |
|---|---:|---:|
| Video frame callbacks | 600 | 600 |
| Controller routine entries | 574 | 574 |
| Direct SDK reads | 574 | 574 |
| Game controller polls | 292 | 292 |
| Raw input snapshots | 574 | 574 |
| Return-address mismatches | 0 | 0 |
| Port 1 / 2 read errors | 0 / 0 | 0 / 0 |
| Trampoline executions | 0 | 574 |
| Raw input digest | 784cb342e1c96005 | 784cb342e1c96005 |

The harness reads the OSContPad pointer at SDK entry (after the caller's
delay slot) and hashes only controller values/status after return, not game
assets or RAM dumps. Both runs reach the same measured controller polling
behavior, and the patched resident trampoline is observed executing on every
SDK read. These are actual original and modified ROM runs; no Free Battle
was reached and no game-state equivalence is established. The [controlled two-player input diagnostic](stadium-input-diagnostic.md) is verified separately. The remaining gate is game-tick scheduling.
