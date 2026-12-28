# Stadium Rev 2 controlled input diagnostic

**Emulator-only engineering path. Not network-ready or physically qualified.**
A local diagnostic ROM now executes original MIPS III code inside Pokémon
Stadium itself to substitute both raw controller records. It does not
implement the online game-tick gate, cartridge transport, or battle RNG
integration. Do not flash it or use it for normal gameplay.

## Resident hook and mailbox

The exact revision and prior inert SDK-read trampoline remain verified.
The queue-release call at virtual 0x80005AEC, after the raw SDK input read
and before the original game processes its buttons/sticks, now tail-calls
an original 96-byte wrapper. The actual OSContPad pointer at SDK entry
was verified against the Rev 2 resident symbol `gControllerPads`
(0x800A7510). Two packed big-endian four-byte input values are written to
the two six-byte raw records. The second is unaligned; MIPS SWL/SWR writes
exactly its four input bytes, leaving the status and padding unchanged.
The wrapper restores 64-bit registers, preserves the original JAL return
address and tail-jumps to the original queue-release function.

| Purpose | ROM offset | Resident virtual address |
|---|---:|---:|
| Mailbox | 0x11B0 | 0x800005B0 |
| Override | 0x599A0 | 0x80058DA0 |
| Inactive gate | 0x52BF0 | 0x80051FF0 |
| Terminal trap | 0x5C550 | 0x8005B950 |

These four public map padding ranges are zero in the exact source, follow
a return and its delay/alignment padding, and have no direct branch
targets in the scanned resident code. The payload section sizes and SHA-256
are pinned. The generator repairs and verifies the Rev 2 CIC checksum
without touching the bootcode. These observations do not establish general
safe allocation or readiness for physical hardware.

The four 32-bit mailbox words are: offered sequence, player 1 input,
player 2 input, last consumed sequence. All zero is inactive and preserves
the native game behavior. The diagnostic stager publishes both input words
first, then offers the next nonzero sequence. The wrapper checks exactly
last+1, writes both slots, and records the consumed sequence. A repeated,
skipped or zero token after activation goes to an explicit trap before
queue release; a new session requires a fresh emulator boot. The local
debugger is the trusted stager. There is no hardware mailbox, shared-memory
ordering or firmware authentication claim here. Sequence counts controller
polls, not logical game frames.

## Reproducible acceptance

With the official libdragon toolchain, official Mupen64Plus release plugin
bundle and the locally compiled debugger-enabled 2.6.0 core described in
[the inert diagnostic](stadium-controller-diagnostic.md):

```sh
MUPEN_BUNDLE=/path/to/extracted/official/bundle \\
MUPEN_DEBUGGER_CORE=/path/to/core/projects/unix \\
  sh scripts/test-stadium-input-hook.sh /private/path/original.z64
```

The script locally assembles the original payload, builds and validates a
private exact-revision diagnostic image, then runs six independent emulator
processes. Temporary game images, configuration and save files are deleted
on exit. Rendering is offscreen with no screenshot or audio capture.
No ROM, patch binary, save or extracted game assets are distributed.

| Observation | Active role 0 | Active role 1 |
|---|---:|---:|
| Video frame callbacks | 600 | 600 |
| Original SDK reads | 574 | 574 |
| Game controller polls | 272 | 272 |
| Staged / consumed samples | 574 / 574 | 574 / 574 |
| Raw physical input digest | 02da21f3d7c52f85 | 899a6e772cd3bd05 |
| Substituted two-slot digest | d15bd16e06a0fe53 | d15bd16e06a0fe53 |
| Pointer, substitution, port or return-address error | 0 | 0 |

Complementary roles have different virtual physical input streams but both
consume the identical staged controller pair after the actual game hook.
The inactive run preserves the previous original raw input digest
`784cb342e1c96005`, 574 reads and 292 game polls. Three separate failure
runs (replay/no fresh token, skipped token, zero reset attempt) each accept
50 samples and reach the trap with the 51st poll, before a further queue
release. The debugger stops at the trap entry; these are fail-closed
emulator paths, not a user-facing recovery UI.

`PREFLIGHT_N64=1 sh scripts/preflight.sh` builds and checks the original
payload hashes without a commercial ROM. Synthetic tests also validate
padding and payload rejection. Only the opt-in command exercises the
actual game image.

The [Free Battle setup trace](stadium-free-battle-trace.md) reaches the rental team-selection overlay in both independent roles. The next gate is completing team selection and separating the simulation tick, deterministic RNG and input sampling boundaries. The substitution digest is not battle-state convergence.
