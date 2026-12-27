# SummerLink screwless snap enclosure

![Tool-free SummerLink housing assembled and exploded, CAD render](SummerLink-snap-preview.jpg)

The compact enclosure uses **two integral, externally accessible
snap tabs** and a continuous registration lip. There are no screws,
nuts, heat-set inserts, adhesive or separate fasteners. Push the lid
straight down after checking the edges; the tapered tabs deflect over
the base wall and rest in the matching recesses. To open, unplug all
cables, gently pull both finger tabs away from the sides and lift.
The hooks are outside the electronics compartment. Do not pry
against the PCB or connector.

**Unprinted engineering candidate** — no board fit, snap force,
fatigue, thermal behavior, USB-C host power or RF performance has been
physically verified. Print the small latch coupon first, with the
intended filament.

## Files

| Nominal board envelope | Outside shell (length × base width × height) | 3MF model plate | Separate STLs |
|---|---|---|---|
| 57 × 28 mm | 65.1 × 35.6 × 14.1 mm | [57 mm plate](SummerLink-snap-plate-57x28.3mf) | [Base](SummerLink-snap-base-57x28.stl) · [Lid](SummerLink-snap-lid-57x28.stl) |
| 63.5 × 28 mm | 71.6 × 35.6 × 14.1 mm | [63.5 mm plate](SummerLink-snap-plate-63.5x28.3mf) | [Base](SummerLink-snap-base-63.5x28.stl) · [Lid](SummerLink-snap-lid-63.5x28.stl) |

The external release tabs extend to approximately 39.9 mm total width. The revised clip roots sit flush with the lid exterior, and the engraved wordmark is on the **vertical base wall** so it cannot create first-layer islands.
The two plates are geometry-only 3MF files, with two independent objects
8 mm apart and each object placed on Z = 0. Split into objects for separate colours if needed.
No printer-specific slicer profile or G-code is included.

Start with [fit coupon](SummerLink-snap-fit-coupon-57x28.stl) and
[latch coupon](SummerLink-snap-latch-coupon-57x28.stl). The latch coupon
contains both matching 12 mm strips oriented for printing. Width and
latch geometry are the same for both nominal profiles. The supplied
short and long files are **mechanical envelopes**, not proof of
compatibility with a particular generic ESP32-S3 board.

## Fit and snap settings

The [parametric SCAD](summerlink_snap.scad) exposes board and header
clearance, the broad USB opening, edge supports, tab dimensions,
hook engagement and recess clearance. The default clip is a 9 mm
cantilever, 1.3 mm thick, with 0.55 mm nominal hook engagement and
0.35 mm notch clearance. These dimensions are design candidates,
not a measured fatigue or strength specification.

Use a nonconductive PETG as the initial clip material rather than
assuming rigid PLA will tolerate repeated bending. Print the base
upright and the lid with its engraved face down, as delivered.
Start with a 0.4 mm nozzle, 0.20 mm layers, at least 4 walls and
20–30% infill. Inspect the preview of the tiny tapered clip ramps
and vent bridges; add support if the slicer/printer requires it.

1. Measure the complete unpowered PCB envelope and all protruding
   components and header tails; follow the
   [mechanical measurement process](../fastened.md). The default
   3.0 mm underside and 5.5 mm top clearance target a bare board.
2. Test the rail fit coupon first. Verify only clear substrate edges
   contact the ledges and retainers. Check all actual plug housings
   in the front opening. Adjust dimensions instead of forcing a fit.
3. Test the latch coupon using the intended filament. It must close
   with light finger pressure, release without a tool and show no
   cracking, whitening, layer separation or excessive looseness.
   If it is too tight, increase `notch_clearance` / `clip_clearance`
   or reduce `clip_bite`, then regenerate and retest.
4. Install the board with power disconnected. Close both side tabs
   without bending the board. Reopen and inspect for abrasion and
   clearance before any electrical test. Never use a case as strain
   relief for the cartridge, or attach real power before the
   [board and USB-C safety review](../../../docs/hardware.md).

## Validation

Both nominal base/lid combinations passed exact assembled solid
intersection checks (no overlapping solid volume). All six individual
base/lid/fit coupon STLs are closed, oriented, positive-volume meshes;
the two latch coupon files each have two watertight components, and
both 3MF plates have two separately placed, watertight, build-plane-aligned objects.
See [mesh-validation.json](mesh-validation.json).

![Actual first-layer geometry at 0.20 mm](SummerLink-first-layer.jpg)

The first-layer correction makes the entire clip root coplanar with
the broad lid face and removes lettering from that face. Cross-sections
at 0.10, 0.20 and 0.30 mm have one connected exterior per part.
Direct build-plane contact for the 57 mm profile is 2,307 mm² at
the base and 2,233 mm² at the lid. See
[first-layer-validation.json](first-layer-validation.json). This
is an actual CAD mesh section, not slicer output or adhesion evidence.

To regenerate the supplied geometry:

```sh
bash generate.sh
# Or regenerate individual custom STLs, then make a two-object plate:
openscad --export-format binstl -o custom-base.stl -D 'part="base"' summerlink_snap.scad
openscad --export-format binstl -o custom-lid.stl -D 'part="lid"' summerlink_snap.scad
python3 make_plate.py custom-base.stl custom-lid.stl custom.3mf
```

The previous [fastened enclosure](../fastened.md) remains available as
an alternative. The screwless version is recommended for the first
mechanical prototype, but neither variant has been physically printed
or cleared for use with an actual console.
