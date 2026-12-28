# Pokémon Stadium: authenticated emulator battle

SummerLink's initial retail adapter now completes a normal Free Battle
in two independent Linux emulator instances connected over authenticated
SLN3 UDP. This is a **private emulator engineering fixture**, not an N64
release, a physical cartridge test or a general retail netplay adapter.

The locally generated diagnostic uses the revision-pinned controller
wrapper. Each instance offers its own role's controller input, obtains
both confirmed inputs through the existing bounded lockstep transport,
and only then publishes the two-slot ready token to the game. The
transport sends no ROM, framebuffer, game state or audio. The fixture
deliberately drops every seventeenth outgoing data datagram. Control
handshake and redundant input history remain bounded.

The original game executes its ordinary menu navigation and rental
selection. Under the selected Anything Goes rules, each trainer commits
one rental; the normal battle engine executes its own turns and declares
a winner. The fixture does not write the winner or trigger a forfeit.
Where action observations are unavailable, the game's normal timer/default
selection is allowed to run. This is not yet interactive player input.

## Why the deterministic clock is necessary

Independent earlier six-rental runs entered the battle and consumed the
same input stream but made different numbers of game RNG reads (24 vs 8
ordinary random calls, plus two accuracy calls per process). Equal input
and a matching coarse scene trace alone therefore do not prove deterministic
gameplay.

The battle overlay is dynamically relocated by the original game. The
fixture observes the actual loader's indirect entry, installs breakpoints
relative to that entry and substitutes the return register at the three
identified Count-call returns with the existing deterministic
`sl_stadium_clock` implementation. This is a debugger-only test
substitution, **not** an installed native runtime RNG hook. It avoids
changing the system clock and keeps separate random/accuracy/AI domains.

## Verified run

| Observation | Role 0 | Role 1 |
|---|---:|---:|
| Emulator frame callbacks | 4,192 | 4,192 |
| Authenticated controller samples | 4,144 | 4,144 |
| Deliberately dropped data datagrams | 515 | 517 |
| Actual trainer team commits / additions | 2 / 2 | 2 / 2 |
| Battle turns / processing calls | 4 / 8 | 4 / 8 |
| Random / accuracy / AI observations | 54 / 2 / 0 | 54 / 2 / 0 |
| Actual winner value | 2 | 2 |
| Winner observed / battle engine returned (poll) | 4,129 / 4,144 | 4,129 / 4,144 |
| Deterministic replacement digest | b9708aeceac4e0d0 | b9708aeceac4e0d0 |
| Observed phase/winner digest | f335a96af781211c | f335a96af781211c |
| Consumed controller pair digest | b23398eb4dd47aec | b23398eb4dd47aec |
| Clock, network, controller, pointer and trap errors | 0 | 0 |

These are observations from one actual run, not golden results for all
seeds. The complete reproduction script was rerun with a fresh random
session: both peers completed 4,140 confirmed polls, four turns, winner
1 and matching phase digest 291e899afb24392c, despite 537/543 dropped
datagrams. The portable test and ASan/UBSan suites also passed. Matching observed phase and winner does not prove all game state
matches. The provisional HP observation found no valid runtime record in
this run; no HP equality or KO count is claimed.

## Reproduce privately

Use the same owner-provided canonical US Rev 2 ROM, official
Mupen64Plus 2.6.0 bundle, upstream DEBUGGER=1 build and libdragon
toolchain from the [input diagnostic](stadium-input-diagnostic.md).
The Linux compiler also needs OpenSSL headers/libraries.

```sh
MUPEN_BUNDLE=/path/to/official/extracted/bundle \
MUPEN_DEBUGGER_CORE=/path/to/core/projects/unix \
  sh scripts/test-stadium-battle.sh /private/path/original.z64
```

Alternatively, for just the original diagnostic sections, set
`MIPS_BINUTILS_PREFIX=mips64-linux-gnuabi64-` for a GNU MIPS cross-binutils
installation. The output section fingerprints remain mandatory and
identical to the libdragon build.

The test creates a private temporary image, fresh 40-byte session/key
file, separate emulator configurations and loopback-only connected
sockets. It compares the role traces, requires genuine battle return and
winner, and removes all temporary data. Alternate local ports can be
selected through STADIUM_PORT0 and STADIUM_PORT1. No third-party ROM,
game asset or generated ROM is included.

## Remaining acceptance gates

- Install and validate native, revision-locked RNG redirection through
  the relocated overlay; prove saved registers, relocation and cache
  handling, with an inert default and explicit authenticated match seed.
- Resolve and compare actual participant, HP, status, action and timer
  state; exercise independent interactive player choices, multiple seeds,
  battle rules, stalls and abort.
- Connect the native game-side input/clock boundary to the existing SC64
  transport. The debugger harness is not the cartridge runtime.
- Physical USB-host electrical qualification and actual N64/cartridge
  tests remain mandatory. No consumer release or public network service
  is authorized by this fixture.

The subsequent [native ROM-installed clock fixture](stadium-native-clock.md) supersedes the per-draw debugger replacement and observes actual HP/KO convergence.
