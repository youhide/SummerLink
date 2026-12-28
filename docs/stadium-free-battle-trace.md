# Rev 2 Free Battle and rental setup trace

**Actual game setup, not a completed battle or netplay feature.** The
[controlled input diagnostic](stadium-input-diagnostic.md) was driven farther
through the original game in two independent emulator instances. Controller
events navigated the normal UI; no program counter, menu state, trainer state
or game data was forcibly changed. Both virtual controllers were present;
the two global input records were injected by the original MIPS wrapper.

## Verified scene transitions

The public Rev 2 game-state and fragment symbol metadata is pinned in the
[upstream map](https://github.com/team-hippodrome/pokestadium/tree/e96f63ff74f9ae4d52e1ecdb8faea8baa99b1c1d/linker_scripts/us_rev2).
The trace observes actual resident function entry/call breakpoints and the
actual indirect-call register at the fragment loader, rather than assuming
the original overlay link address remains valid at runtime.

| Runtime event | Video frame | Consumed sample at entry |
|---|---:|---:|
| Title screen | 211 | 188 |
| Menu select | 302 | 278 |
| Area select | 447 | 422 |
| Free Battle (0x8002A08C) | 719 | 693 |
| Rules wizard (0x80029F98 call) | 719 | 693 |
| Create trainers for ports 0 and 1 | — | 933 |
| Rental hub (0x80029FD4 call) | 971 | 943 |
| Rental team selection (0x8002A010 call) | 1100 | 1071 |

The area map used normal D-down, D-right and A controller events to choose
Free Battle. The rules wizard was advanced with ordinary confirms.
Subsequent deterministic A and directional events reached team selection,
but no `Trainer_AddPokemon` call or battle-engine entry occurred within
the 2,600-frame bounded run.

## Actual overlay relocation

At the three resident wizard call sites, the fragment loader's indirect
JALR (0x80029040) used entry address **0x80144DA0** for all three successive
fragments in both processes. The same allocated address is reused for
different overlays. The virtual symbols in the original map
(e.g. free-battle settings at 0x8400xxxx) are therefore not correct runtime
execution addresses. A future battle hook must identify the active
fragment and verify its relocated functions and relocation entries. It
cannot simply patch a fixed RAM address from a previous scene.

| Measured value | Role 0 | Role 1 |
|---|---:|---:|
| Video frame callbacks | 2600 | 2600 |
| Controller poll samples staged / consumed | 2566 / 2566 | 2566 / 2566 |
| Game controller polls | 1867 | 1867 |
| Trainer ports | 0, 1 | 0, 1 |
| Raw physical controller digest | 48089903f8024185 | be8593ff26b36605 |
| Substituted pair digest | 1d95061d9b219b2c | 1d95061d9b219b2c |
| Substitution, pointer, port or return-address error | 0 | 0 |

The matching trace establishes reproducible UI/setup progression and input
substitution, not equal full game-state, selected teams or battle results.

## Reproduce

Use the same owner-supplied local canonical Rev 2 image, official libdragon
toolchain and debugger-enabled Mupen64Plus core/plugin bundle described in
the [input diagnostic](stadium-input-diagnostic.md):

```sh
MUPEN_BUNDLE=/path/to/extracted/official/bundle \\
MUPEN_DEBUGGER_CORE=/path/to/core/projects/unix \\
  sh scripts/test-stadium-scenes.sh /private/path/original.z64
```

The two-process harness generates a fresh private diagnostic, uses the same
input events with complementary physical roles, checks scene/call/entry
sequences and controller digests, and removes temporary files. It is not
part of the default test suite and neither captures nor distributes video,
audio, copyrighted assets, memory dumps or ROM files.

## Next integration gate

Resolve the dynamically relocated rental team-selection overlay's actual
input/selection state to guide six valid rental selections per player and
verify committed team records. Then reach the battle engine, identify its
relocated RNG call sites and authoritative simulation boundary, and prove
same seed/tick/action progression and actual battle state under independent
peer timing. Only after connecting the validated game input boundary to
the authenticated SummerLink transport and testing stalls can we claim
network gameplay. Hardware qualification remains separate and mandatory.

The subsequent [authenticated emulator battle fixture](stadium-network-battle.md) has progressed beyond this original setup-only trace.
