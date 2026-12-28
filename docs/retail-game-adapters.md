# Retail game adapters

SummerLink is designed to support original N64 cartridges' game logic running
from a locally patched image on SummerCart64. A network bridge cannot make an
unmodified retail game deterministic or intercept its input polling by itself.
A game adapter is required. No retail adapter or retail ROM is shipped today.

## Initial target: Pokémon Stadium (US v1.0)

Start with a two-player Free Battle using rental Pokémon, not Transfer Pak,
Game Boy Tower, save synchronization, or other modes. This is a proposed target
and is **not supported yet**. The public [pret project README](https://github.com/pret/pokestadium/blob/master/README.md)
identifies the US v1.0 revision by MD5 `ed1378bc12115f71209a77844965ba50`.
The expected canonical image is 32 MiB (33,554,432 bytes). Use only a legally
obtained local image. Do not upload a ROM to the public repository.

```sh
python3 tools/rom-adapter/patch.py identify /private/path/pokestadium.z64
```

The command reads a canonical big-endian image, reports its size, SHA-256 and
MD5, and recognizes the candidate revision only by size and published MD5.
MD5 is an identification hint, not a security check; the actual revision
manifest must pin the complete SHA-256 computed from verified input. The tool
always reports `adapter_available: false` until an actual retail integration
exists. Byte-swapped images are rejected rather than silently transformed.

## Local patch tooling

The tool accepts an original and a **locally built** modified image of the same
length, writes a revision-locked edit manifest, applies it, or exports a BPS
delta. It does not create a retail game hook automatically. The manifest
contains exact expected and replacement bytes, so keep it private unless its
redistribution is explicitly safe; no commercial ROM/derived assets are
published. Use a private directory outside this checkout and never commit
local patches, manifests or ROMs.

```sh
# ORIG, MODIFIED, PRIVATE are paths to the owner's local files and directory.
python3 tools/rom-adapter/patch.py plan "$ORIG" "$MODIFIED" "$PRIVATE/revision.patch.local.json"
python3 tools/rom-adapter/patch.py apply "$ORIG" "$PRIVATE/revision.patch.local.json" "$PRIVATE/verified.z64"
python3 tools/rom-adapter/patch.py bps "$ORIG" "$PRIVATE/revision.patch.local.json" "$PRIVATE/adapter.bps"
```

The source and target SHA-256, size, ordered non-overlapping edit offsets and
expected bytes are validated before output. Only fixed-length changes are
accepted, capped at 1 MiB changed and 65,536 spans. A destination is created
exclusively; the original image is never modified. The BPS exporter uses
SourceRead and TargetRead, and the standard three CRC32 footer checks
([BPS format specification](https://github.com/bates64/flips/blob/master/bps_spec.md)).
A BPS CRC is not a substitute for the revision manifest SHA-256. Header
checksums and boot compatibility must be produced by the actual reviewed game
build process; this generic tool does not repair N64 header checksums or
identify a boot CIC.

## Controller and simulation boundary

`src/input_hook.h` is the original shared C entry point. Every logical game
tick calls begin once, advances simulation only on `SL_OK`, reads both
immutable controller slots any number of times, and calls end once after all
state mutations. A delayed input returns `SL_WAIT` before consuming a tick.
Both consoles agree which global player is slot 0 and 1, even though the
local physical controller is always port 1. Do not call begin per controller
poll. Local input capture and bounded cartridge service must continue during
a stall, while game-state updates remain paused. Abort the session on
`SL_BAD`; don't fall back to speculative or local-only simulation.

The existing original homebrew uses this hook and keeps its local framebuffer
independent from controller exchange. The adapter must also gate game
simulation scheduling, RNG, timers, asynchronous/resource-dependent
state changes, menu and action transitions, and persistent save access;
merely redirecting controller input is not sufficient. N64 overlay loading
and instruction/cache boundaries require revision-specific verification.
Do not guess addresses from a different ROM or PC recompilation.

## Pokémon Stadium integration acceptance

| Gate | Required evidence |
|---|---|
| Revision | Candidate fingerprint matched locally; complete SHA-256, exact expected bytes and segment mapping verified |
| Controller hook | Both peers map local P1 to the session role, repeated game polls see the same snapshot |
| Game schedule | Rental team selections, match setup, battle decisions, RNG seed and gameplay timers advance from confirmed inputs only |
| State comparison | Two independently running instances produce matching battle state at agreed boundaries, including delayed input, duplicate packets and peer timeout |
| Safe integration | No unexpected save writes, no Transfer Pak, no global menu claims; exact ROM output checksum and boot verified |
| Physical gate | Reviewed SummerCart64/bridge power, USB transport and actual N64 operation; see hardware compatibility matrix |

The next input is an owner-provided canonical US v1.0 ROM, or local access to
one. The next engineering task is to map this particular revision's controller
and battle scheduling paths, implement an original revision-specific hook,
and prove actual rental battles before calling it compatible.

## Offline verification

`make check` runs synthetic ROM revision/offset/overwrite rejection and
portable C controller-hook tests (normal and sanitizers). With the official
libdragon environment activated, `PREFLIGHT_N64=1 sh scripts/preflight.sh`
builds both original homebrew roles and independently decodes BPS in both
directions, checking exact byte-for-byte reconstruction. These are original
fixtures, not a Pokémon Stadium patch or an emulator/physical battle test.
