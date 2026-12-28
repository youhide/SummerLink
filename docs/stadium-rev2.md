# Pokémon Stadium US Rev 2 integration

**Development only, no playable retail patch.** The exact canonical Rev 2
ROM fingerprint is pinned in `tools/rom-adapter/stadium.py`. The read-only
auditor compares 21 direct MIPS JAL call sites in the resident code and
battle fragment 62 against public symbol metadata:
[US Rev 2 symbol map](https://github.com/team-hippodrome/pokestadium/tree/e96f63ff74f9ae4d52e1ecdb8faea8baa99b1c1d/linker_scripts/us_rev2)
and [segment map](https://github.com/team-hippodrome/pokestadium/blob/e96f63ff74f9ae4d52e1ecdb8faea8baa99b1c1d/yamls/us_rev2/rom.yaml).
No game routine bodies, assets, ROM, generated patch, or extracted instruction
sequences are included.

```sh
python3 tools/rom-adapter/stadium.py /private/path/pokestadium.z64
```

## Confirmed structural boundaries

| Boundary | Static evidence in Rev 2 |
|---|---|
| Controller read | `Cont_ReadInputs` at 0x80005AB0 calls `osContGetReadData` at 0x80058FD4 after waiting on the SI message. |
| Multiple polling paths | `Controller_PollInputs`, `Ui_SendMessageAndPollInput` and crash-screen polling reach the controller code. Do not treat a controller poll as a simulation frame. |
| Free Battle | `Game_Thread` calls `State_FreeBattle` at 0x8002A08C; it calls the rule wizard and fragment loader. |
| Battle engine | Fragment 62 begins at ROM 0x2EACD0, virtual 0x84300000. Its frame dispatcher, action collection, battle timers and action phases were verified structurally. |
| Pause is not a universal gate | `BattleScene_UpdatePausedFrame` contains a direct call to `BattleScene_UpdateFrame`; a paused rendering path cannot be assumed side-effect free. |
| Randomness is not deterministic by default | `Battle_Random`, `Battle_RandomAccuracy` and `BattleAI_SeedRandomState` each directly call `osGetCount` (0x8005BE40). |

The exact counter-call sites in fragment 62 are:

| Purpose | Call-site virtual address | ROM offset |
|---|---|---|
| Battle random | 0x8436F740 | 0x35A410 |
| Accuracy random | 0x8436F7F0 | 0x35A4C0 |
| AI seed | 0x84376940 | 0x361610 |

These are static address and control-flow observations, not runtime traces.
Both peers can consume the same input sequence but still diverge because
free-running CPU counter values differ. Global replacement of `osGetCount`
would also affect unrelated engine subsystems; use separate game-specific
call sites instead. The battle fragment is relocatable, so any on-ROM JAL
patch requires correct relocation at the actual load location.

## Original deterministic counter payload

`src/stadium_clock.c` provides per-match, per-domain deterministic
counter values using a non-cryptographic generator and explicit confirmed
tick boundaries. A common session/match ID seeds both roles identically.
Battle random, accuracy and AI seed counters have independent state and
draw counts. Matching state/draw counts still require the same logical
game paths; this is not a synchronization guarantee by itself. A missing
or failed tick must stop simulation, not return an arbitrary random value.

`adapters/pokemon-stadium/clock_hooks.S` is original VR4300 MIPS III code
with three distinct replacement entrypoints. The wrappers preserve all
registers they modify except the required return value, use full 64-bit
register spills, restore the stack and return address, and trap rather than
continue when called outside an active tick or after failure/overflow.

The test links at synthetic addresses (not known game free space) and
executes the actual assembled instructions in a small strict interpreter
against the native C reference. It does **not** run retail game code.

```sh
# Official libdragon toolchain, no ROM required.
sh scripts/test-stadium-payload.sh
```

Verified: 4,096 assembled MIPS executions match the C reference, including
64-bit register preservation and terminal traps. The native clock test
compares 12,288 paired draws and verifies domain isolation, invalid lifecycle
and overflow. The original JAL planner verifies expected call target, reach,
alignment and distinct entries without changing the delay-slot instruction.
The synthetic audit tests reject corrupted and truncated call sites and the
wrong full-ROM fingerprint. Neither tool writes a retail ROM.

## Unmodified emulator baseline

The official Mupen64Plus 2.6.0 Linux bundle can execute this exact unmodified
Rev 2 ROM with offscreen software rendering, HLE RSP and dummy audio. Two
independent local processes reached 120 frame callbacks and stopped cleanly.
These are boot/runtime smoke observations, not rental battle or state
convergence tests. A debugger-enabled upstream build now verifies real RAM and controller call paths; see the [inert diagnostic](stadium-controller-diagnostic.md).

```sh
# Extract the official release from:
# https://github.com/mupen64plus/mupen64plus-core/releases/tag/2.6.0
MUPEN_BUNDLE=/path/to/official/extracted/bundle \
  sh scripts/test-stadium-boot.sh /private/path/pokestadium.z64
```

The opt-in smoke checks the full source fingerprint and static call graph
first, then executes the unmodified image in a fresh private temporary
configuration/save directory removed on exit. No screenshots or audio are
captured. It is not part of the default preflight and does not download a ROM.

## Remaining game integration

1. Debugger-enabled emulation with two virtual controllers and private save files is verified; the [two-slot input diagnostic](stadium-input-diagnostic.md) verifies explicit controlled substitution. No
   audio, image or retail assets should be committed.
2. Verify controller-presence emulation, raw input handoff before pressed/
   held calculations, and the Free Battle rental selection state.
3. Prove reserved resident executable/data allocation, actual fragment
   relocation and instruction/data cache coherency before emitting JAL edits.
   A zero-filled ROM region alone does not demonstrate safe RAM lifetime.
4. Establish an authenticated common match seed and frame boundary before
   gameplay, then redirect the three RNG sites to the original payload.
   Keep gameplay and asynchronous side effects paused when inputs are not
   confirmed. Continue bounded cartridge service.
5. Compare two independent emulator runs after identical input, delayed
   command delivery and abort, including battle actions, active participants,
   HP, status, turn count, RNG state and timer state. Confirm no save writes.
6. Only then generate revision-locked local role images and boot-test them.
   Physical cartridge/bridge qualification remains separate and mandatory.

The [inert diagnostic](stadium-controller-diagnostic.md) boots a locally modified image and preserves observed controller behavior. The [input diagnostic](stadium-input-diagnostic.md) verifies both controller slots in independent emulator roles. The [authenticated emulator battle](stadium-network-battle.md) now demonstrates an ordinary completed rental battle using debugger-only deterministic clock substitution over real loopback UDP. A native RNG patch and full state/interactive acceptance remain pending.

The following [ROM-installed native clock](stadium-native-clock.md) now redirects all three Count calls through original resident code and verifies matching completed battle HP/KO and RNG across authenticated emulator peers.
