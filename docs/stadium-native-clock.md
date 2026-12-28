# Pokémon Stadium: ROM-installed deterministic clock

The private US Rev 2 adapter now installs original deterministic MIPS III
counter code in the ROM itself. No debugger code installation, return-register
rewriting, expansion-memory scratch allocation or per-draw intervention is
required. Two actual independently running emulators completed a normal
rental Free Battle over authenticated UDP with the same observed HP, KO,
winner, controller stream and native RNG results.

**Engineering diagnostic; not a hardware or general-purpose gameplay
release.** The trusted Linux fixture still stages authenticated controller
pairs and the session-derived seed through the debugger. A console-side
SC64 transport and a stable authoritative game tick are remaining gates.

## Original native code and exact revision checks

The original compact clock has three entry points and a shared xorshift32
service. Its 132 instruction bytes and three 8-byte seed/counter records
use distinct resident padding ranges. It uses ordinary O32 caller-saved
registers, retains the return address and does not alter non-scratch
registers. A counter overflow traps before either state or count changes.
An unseeded clock with an inactive input mailbox tail-calls the original
Count function; an unseeded clock with an activated input mailbox traps.

The generator validates the exact canonical source fingerprint and all
three original JAL targets. It verifies every proposed code/state pad
is zero in both the original and existing input diagnostic, follows the
previous function's JR and NOP delay slot, has no direct incoming branch
in the resident scan, and overlaps none of the other validated pads. All
ten assembled sections are size- and SHA-256-pinned. It patches the three
external Count calls in the battle overlay and repairs the CIC checksum.
The original fragment loader then resolves the new resident targets when
the overlay is dynamically relocated; the emulator verifier checks those
loaded instructions before it seeds the three domains.

This establishes the observed resident/relocation behavior in the actual
tested game path, not unrestricted lifetime or compatibility with other
scenes, revisions or physical hardware.

## Verified evidence

The first actual ROM-installed test reached normal game battle and returned.

| Observation | Role 0 | Role 1 |
|---|---:|---:|
| Controller samples confirmed | 4,144 | 4,144 |
| Deliberately dropped UDP data | 500 | 503 |
| Nonzero battle input samples offered | 70 | 70 |
| Battle turns / processing calls | 4 / 8 | 4 / 8 |
| Native RNG draws (random / accuracy) | 54 / 2 | 54 / 2 |
| Independent C/native state comparisons | 2,388 | 2,388 |
| Initial displayed HP | 126 / 126 | 126 / 126 |
| Final displayed HP | 0 / 126 | 0 / 126 |
| Observed HP reaching zero / winner | 1 / 2 | 1 / 2 |
| Phase, winner, HP/status digest | 10d9de78d6e8528f | 10d9de78d6e8528f |
| Native counter return digest | b9708aeceac4e0d0 | b9708aeceac4e0d0 |
| Consumed input pair digest | 1ae8836e4dd47aec | 1ae8836e4dd47aec |
| Native clock / network / input errors | 0 | 0 |

The complete final script, with overflow checked before mutation and a
fresh random session, independently completed **5,019 confirmed polls,
six turns and winner 2** in both peers, with 605/606 omitted datagrams,
matching phase/HP/status digest `fc1186e585361688`, at least one observed
KO, nonzero battle inputs from both roles and zero errors. The script
requires equal native RNG state, controller digest, HP and winner traces.

The separate ROM-free instruction test executes 4,096 randomly interleaved
native clock calls against the independent C reference, checks non-scratch
registers, all three inactive fallback paths, missing-seed traps and
overflow without state mutation. Synthetic padding tests reject altered
original or diagnostic padding, return delay slots and incoming branches.

## Reproduce privately

Build with the same official debugger-enabled Mupen64Plus and MIPS
toolchain from [the authenticated emulator fixture](stadium-network-battle.md).

```sh
MUPEN_BUNDLE=/path/to/official/bundle \
MUPEN_DEBUGGER_CORE=/path/to/core/projects/unix \
  sh scripts/test-stadium-native-battle.sh /private/path/original.z64
```

Use `MIPS_BINUTILS_PREFIX=mips64-linux-gnuabi64-` as an alternative to
libdragon when GNU MIPS cross-binutils are installed. To check only the
original payload with no ROM:

```sh
sh scripts/build-stadium-resident-clock.sh build/resident-clock-check
```

Temporary image, config, session files and logs are private and removed.
No ROM, extracted game assets or patch binary are distributed. The current
fixture is scripted, not an interactive two-player client.

## Remaining gates

- Move seed and input staging into the game-side SC64 runtime with
  authenticated session identity and explicit start/abort. Reserve native
  runtime memory, arbitrate the cartridge's PI bus with original game
  activity, and exercise reset/disconnect without input continuation.
- Verify a logical simulation boundary separate from controller polls,
  with bounded network stalls, actual independent human input, replay
  protection and more battle rules/seeds. Compare actual authoritative
  state beyond displayed HP, status and selected phase/winner.
- Validate native code/cache and padding lifetime in all supported paths
  before producing a hardware adapter. Electrical qualification and
  physical N64/SC64/ESP32 tests remain mandatory; no release claim.

The [native runtime allocation and loader](stadium-runtime-loader.md) now demonstrates real game-owned ROM DMA, reserved pool memory, cache invalidation and payload execution through a complete battle, alongside a portable game-side SC64 coordinator.

The [native cartridge endpoint](stadium-native-cartridge.md) also initializes the session-derived native clock itself and exchanges confirmed controller pairs through its own cartridge protocol.
