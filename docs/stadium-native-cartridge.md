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

## Native semantic battle boundary

The initial raw-SI transport also completed one six-rental match: 20,644
confirmed polls per peer, twelve team additions, 28 turns and 50 processing
calls; ten distinct KOs (roster masks `3f/0f`), five/four replacements,
HP 126/126 → 0/122 and winner 2. This was not enough: a second six-rental
run consumed identical raw-input streams for 38,379 polls but selected
different replacement slots, diverged in HP/RNG and timed out without a
winner. The raw input digest cannot establish game-state agreement.

The current virtual profile therefore uses confirmed raw input only
before battle starts. Once the exact Rev 2 battle overlay is active,
each peer samples its own controller independently. The original game
collects the local legal action and generates an uncommitted placeholder
for the remote side. Before the original move/switch commit routines,
a native barrier exchanges both roles' semantic selections and verifies
the decision ordinal, active-role mask, session identity and canonical
pre-state digest. It validates moves/PP/disabled slots, living roster
slots and forced actions against the original active game state. A
one-sided decision carries an explicit PASS for the other role. No
remote selection is committed until the current pair agrees; abnormal
choices, mismatched identity/state and bounded timeouts stop execution.
The digest includes stable numeric party and active-battle state and the
native authoritative RNG domains, but is not a hash of all RAM. Timed
battle rules, voluntary forfeit and unverified special move/effect paths
are outside this acceptance.

The separate `SAC1` native cartridge action and `SLT0` outcome/end
events use the existing bounded SC64 application channel. The Linux
reference peers use distinct `SAX1` and historical `SLT1` HMAC-authenticated UDP
domains with fresh session nonces, role binding, replay checks and
bounded retransmission. The current shared bridge uses SLT2 to bind terminal agreement to the final
semantic decision, avoiding premature end when a final action ACK reorders.
The [shared nonblocking bridge](stadium-bridge.md) now also provides the
explicit opt-in ESP32-S3 direct private-LAN source path. This is still
virtual-device acceptance, not a physically deployable image.

The first native semantic match completed from normal menu input
through the original battle return on both independent roles:

| Observation | Role 0 | Role 1 |
|---|---:|---:|
| Confirmed menu polls | 1,814 | 1,814 |
| Independent battle controller polls | 2,331 | 2,331 |
| Native semantic decisions / original commits | 4 / 8 | 4 / 8 |
| Semantic decisions digest | ddb956bd4eae4a1d | ddb956bd4eae4a1d |
| Native outcome digest | 3245e94347355f32 | 3245e94347355f32 |
| Action datagrams deliberately omitted | 8 | 14 |
| Terminal datagrams deliberately omitted | 8 | 4 |
| HP / observed winner | 126/126 → 0/126; 2 | 126/126 → 0/126; 2 |
| Native outcome/end events | 1/1 | 1/1 |
| Native input, clock and transport errors | 0 | 0 |

Neither peer received raw remote controller input during battle. Their
raw physical-controller digests intentionally differ. Only the semantic
state and outcome must agree. The exact same runtime's inactive profile
preserved all 574 original controller polls across 600 frames, made zero
physical PI calls and matched digest `784cb342e1c96005`. On a complete
menu transport outage, both peers released exactly 32 polls and withheld
poll 33 without fallback. Portable coverage validates 4,096 two-role
decisions, duplicates/conflicts and masked replacement, plus independent
authenticated loopback decision and end exchanges under deliberate
packet loss and pre-state mismatch.

### Full six-rental match

Two independently paced native peers completed an ordinary six-versus-six
rental Free Battle. This is a stronger acceptance than the earlier raw-SI
match because the peers' presentation timelines actually differed.

| Observation | Role 0 | Role 1 |
|---|---:|---:|
| Confirmed menu polls | 2,956 | 2,956 |
| Independent battle polls | 17,583 | 17,611 |
| Decision barriers / original commit calls | 37 / 74 | 37 / 74 |
| Turns / processing calls | 28 / 50 | 28 / 50 |
| Semantic decision digest | 14d708c3ff3c3178 | 14d708c3ff3c3178 |
| Native authoritative clock digest | f3c9ebdaa20b38e6 | f3c9ebdaa20b38e6 |
| Native outcome digest | 8f0e9bb4ba830e65 | 8f0e9bb4ba830e65 |
| Independent cosmetic RNG draws | 50 | 44 |
| Deliberately omitted semantic datagrams | 130 | 109 |
| Distinct KOs / replacement counts | 10; 5/4 | 10; 5/4 |
| Initial / final HP; winner | 126/126 → 0/122; 2 | 126/126 → 0/122; 2 |
| Native outcome/end events | 1/1 | 1/1 |
| Input, native clock and transport errors | 0 | 0 |

The actual original forced-switch path selected side 1 slot 1 with a
one-sided role mask and an explicit PASS from side 0. Later decisions
selected side 0 slot 5 and side 1 slot 4. The peers' displayed replacement
times and animation draw counts diverged without changing the original
committed choices, authoritative battle clock or final outcome. The final
phase digests deliberately differ because they include presentation-frame
observations, not authoritative turn state.

The separate [six-rental fixture](../adapters/pokemon-stadium/native_six_smoke.c)
was first recorded for this acceptance at commit
`888912dac0597ffaa72346991e9595d6e4436506`, using the previous native runtime.
The current fixture uses the shared nonblocking bridge and explicit terminal confirmation.
It runs only against private exact-revision images and scripted physical
inputs, not downloaded or redistributed ROMs.

### Shared firmware bridge and native terminal confirmation

The same six-rental fixture was then repeated with the final shared
nonblocking bridge, explicit cartridge phase marker and terminal
confirmation returned to the native game. Both independent peers again
completed ordinary battle return, agreeing on all 37 decisions, 74
original commit calls, 28 turns, 50 processing calls, ten KOs and five/four
replacements. The role-local battle poll counts were 17,591 and 17,608.
The authoritative semantic, clock and outcome digests were again
`14d708c3ff3c3178`, `f3c9ebdaa20b38e6` and `8f0e9bb4ba830e65`.
Both displayed initial HP 126/126 and final HP 0/122, winner 2.

The shared bridge intentionally omitted 947/926 semantic datagrams and
8/6 terminal datagrams. Each cartridge received and acknowledged 2,994
application messages, including 37 remote semantic choices and the
terminal confirmation. No synthetic controller fallback, input, pointer,
native clock or transport errors were observed. Actual cosmetic animation
draw counts were 49/50, independently paced, with no effect on authoritative
battle state. The one-rental shared-bridge replication also completed
four decisions, eight original commits and a native terminal acknowledgement
with identical digest/outcome from the prior native semantic profile.

The pinned MIPS runtime source build reproduced both payload fingerprints.
The latest default real PI candidate remained inactive for 600 frames,
574 original controller polls and zero physical PI calls; both virtual
outage peers withheld poll 33 after exactly 32 completed menu polls.
A fresh-session invocation of the complete reproduction script also passed
its inactive, ordinary one-rental battle and two-role outage checks. Both
roles completed 1,814 menu polls and 2,331 independent battle polls, four
semantic decisions, four turns and winner 2 (HP 126/126 → 0/126).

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
# Optional six-rental acceptance: set STADIUM_SIX=1 with the same command.
```

The build source is original. The opt-in test creates private temporary
inactive/virtual role images, fresh owner-local credentials, separate
emulator configurations, bounded authenticated loopback sockets and
then deletes temporary game images and logs. Neither the generator nor
test enables the real PI profile. The test is scripted, not an interactive
human-player UX.

## Remaining acceptance gates

- Verify more six-rental semantic replacement matches, additional
  authoritative move/effect state and independent scheduling, as well as
  actual non-loopback transport. A single ordinary battle is not universal
  compatibility. Both the direct and encrypted regional semantic firmware
  profiles remain disabled by default and have no public listener.
- Integrate complete interactive human controllers and controlled session
  setup/abort without relying on a private test script. Validate isolation
  across game resets and unrelated activity.
- Verify the actual real PI/SC64/FTDI interface and ESP32-S3 bridge on a
  reviewed electrically qualified hardware setup, exercising arbitration,
  device resets, timeouts and mechanical fit. The ordinary physical adapter
  remains disabled; no raw PI command is executed by the emulator test.
- Internet deployment, consumer release, broad retail compatibility,
  cloud saves and achievement integration remain separate gates.
