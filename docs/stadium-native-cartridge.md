# Pokémon Stadium native cartridge endpoint

A private, exact-revision Pokémon Stadium US Rev 2 image now executes
SummerLink's original MIPS C cartridge endpoint within the game. Two
independent emulator instances completed a normal rental Free Battle
through a virtual SC64 word bus and an actual authenticated SLN3 UDP
connection. The native runtime itself initializes its deterministic
clock, captures each local physical-controller input, performs the SC64
register/BRAM command protocol, receives and acknowledges application
windows, waits for confirmed input pairs and writes the original game's
controller records. It no longer needs debugger seed or controller-pair
injection.

**This is a virtual-device integration test, not a physical adapter
release.** The two active diagnostic images are explicitly compiled with
an emulator-only bus. The real PI-backed firmware candidate builds but
is intentionally inactive and cannot be activated by the public diagnostic
generator. No consumer hardware image, download, public service, game
ROM or protected media is distributed.

## Data path

- The [native loader](stadium-runtime-loader.md) reserves 64 KiB in the
  game pool, uses the game's ROM DMA service and invalidates the instruction
  cache before transferring control. The full original freestanding runtime
  is approximately 10 KiB including working state; the fixed reserved
  region also contains private diagnostic configuration and virtual-device
  registers.
- The default-inactive native resident input gate returns to the original
  queue-release call until the native boot entry publishes its ready marker.
  The original O32 stack argument-home area is kept clear and the original
  64-bit argument registers and return address are restored before the
  tail call. An active poll failure stops at a terminal trap before release.
- In the active *virtual* profile, only a per-role/session identity from a
  private owner-only file is embedded in local diagnostic ROMs. The
  network authentication key stays in the Linux host fixture.
- The virtual controllers are actual independent Mupen input plugins,
  not direct game-memory writes. The native runtime calls its original
  `sl_cart`, `sl_game` and `sl_stadium_runtime` services. The host
  services only the six-word virtual device request/response mailbox,
  emulates SC64 packet commands, and exchanges authenticated UDP data with
  the other peer. All game-side input and RNG writes occur in native code.
- The separately built real backend uses the original game's extended
  cartridge PI read/write APIs and the existing ROM-device handle. Those
  APIs acquire/release the SDK's PI access lock for each word; physical
  arbitration, DMA interaction and electrical behavior still require
  review and bench validation.

## Real emulator evidence

| Observation | Role 0 | Role 1 |
|---|---:|---:|
| Confirmed original controller polls | 4,146 | 4,146 |
| Frame callbacks | 4,194 | 4,194 |
| Virtual SC64 native word reads | 228,038 | 228,061 |
| Virtual SC64 native word writes | 215,559 | 215,568 |
| Native transmitted input windows | 4,146 | 4,146 |
| Native received application ACKs | 4,145 | 4,145 |
| Unlock words | 3 | 3 |
| Deliberately dropped UDP datagrams | 505 | 500 |
| Nonzero battle inputs | 70 | 70 |
| Turns / processing calls | 4 / 8 | 4 / 8 |
| Initial / final displayed HP | 126/126 → 0/126 | 126/126 → 0/126 |
| Observed KO / winner | 1 / 2 | 1 / 2 |
| Native clock reference comparisons | 2,390 | 2,390 |
| Native clock digest | b9708aeceac4e0d0 | b9708aeceac4e0d0 |
| Phase, winner, HP/status digest | 0b229474dccbc70f | 0b229474dccbc70f |
| Consumed input digest | 11e5584ada7aefac | 11e5584ada7aefac |
| Input, native clock and network errors | 0 | 0 |

The complete fresh-session reproduction independently produced a different ordinary result: 4,142 confirmed polls, four turns, displayed HP 126/126 → 126/0, winner 1 in both peers, 563/558 deliberately dropped datagrams, and 227,818/227,841 native reads plus 215,351/215,360 native writes. The complete script also passed its inactive and outage checks. The full portable test and ASan/UBSan suites passed.

The inactive physical profile also booted 600 frames, passed 574 original
controller polls through the native dispatch, reproduced the original
raw controller digest `784cb342e1c96005`, and made **zero physical PI
calls**. No physical board has been accessed.

In independent active virtual-device failure runs, both roles successfully
completed 32 polls. All subsequent input windows were deliberately
withheld. Both native CPUs stopped at their own terminal input gate on
poll 33 with runtime status 3; the original queue-release consumption
count remained exactly 32. No host-side game-state mutation or synthetic
input fallback occurred.

A separate deliberately asymmetric virtual-device delay test exposed a real
scheduler boundary limitation. Holding role 1's remote envelope for 150
additional SC64 register operations every 31st window preserved the same
native RNG sequence, displayed HP, KO and winner 2, but role 1 returned
after 4,145 confirmed controller polls while role 0 needed poll 4,146.
Role 0 stopped rather than fabricate an input when the peer ended. This
is a failed stress acceptance, not a completed synchronized match; the
controller-poll boundary alone is insufficient under arbitrary timing.
The logical game-tick and end-of-match boundary must be made explicit
before physical multiplayer readiness.

The native cart startup deadline is armed on the first actual controller
poll, not during early ROM/audio initialization. This corrects a real
early-boot timeout exposed by the integrated emulator test.

## Reproduce privately

The original freestanding build uses GNU MIPS GCC 14.2.0 and binutils 2.44
with O32/MIPS III flags, no target operating-system libc and no ROM asset
dependencies. The local generator pins both physical-inactive and virtual
runtime section fingerprints and accepts only the canonical private source.

```sh
export MIPS_CC=mips64-linux-gnuabi64-gcc-14
export MIPS_BINUTILS_PREFIX=mips64-linux-gnuabi64-
sh scripts/build-stadium-retail-runtime.sh build/retail-runtime
MUPEN_BUNDLE=/path/to/official/bundle \
MUPEN_DEBUGGER_CORE=/path/to/debugger/core \
  sh scripts/test-stadium-retail-runtime.sh /private/path/original.z64
```

The build source is original. The opt-in test creates private temporary
inactive/virtual role images, fresh owner-local credentials, separate
emulator configurations, bounded authenticated loopback sockets and
then deletes temporary game images and logs. Neither the generator nor
test enables the real PI profile. The test is scripted, not an interactive
human-player UX.

## Remaining acceptance gates

- The game-specific runtime currently gates each raw SI controller poll,
  not a generally established authoritative simulation tick for all retail
  paths. Verify asymmetric waiting, scheduler/timer behavior, more rental
  battle seeds/rules, and additional actual state comparisons.
- Integrate complete interactive human controllers and controlled session
  setup/abort without relying on a private test script. Validate isolation
  across game resets and unrelated activity.
- Verify the actual real PI/SC64/FTDI interface and ESP32-S3 bridge on a
  reviewed electrically qualified hardware setup, exercising arbitration,
  device resets, timeouts and mechanical fit. The ordinary physical adapter
  remains disabled; no raw PI command is executed by the emulator test.
- Internet deployment, consumer release, broad retail compatibility,
  cloud saves and achievement integration remain separate gates.
