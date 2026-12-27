# SummerLink enclosure

![SummerLink enclosure assembled and exploded, rendered from the actual CAD](SummerLink-enclosure-preview.jpg)

A two-part, rounded, screw-closed enclosure for a removable dual-USB-C
ESP32-S3 bridge. The front opening exposes both USB-C connectors without
assuming their exact spacing or swapping their labels. The lid has an
engraved wordmark and ventilation slots; there are side vents, a small
internal registration lip, narrow PCB edge supports, guides, end stops
and four lid fastener bosses outside the PCB.

**Mechanical prototypes, not universal fit or electrical qualification.**
Development boards with the same ESP32-S3 module marking can have
different PCB lengths, connector placement, antenna overhang, solder
tails and top-side components. Measure the unpowered board first.
The illustrated PCB is a geometric placeholder, not a photograph or
schematic of a supported board.

## Download

| Nominal board envelope | Assembled outside size | Print layout | Individual pieces |
|---|---|---|---|
| 57 × 28 mm | 65.1 × 42.9 × 14.1 mm | [3MF](SummerLink-plate-57x28.3mf) | [Base STL](SummerLink-base-57x28.stl) · [Lid STL](SummerLink-lid-57x28.stl) |
| 63.5 × 28 mm | 71.6 × 42.9 × 14.1 mm | [3MF](SummerLink-plate-63.5x28.3mf) | [Base STL](SummerLink-base-63.5x28.stl) · [Lid STL](SummerLink-lid-63.5x28.stl) |

Print the [8 mm-wide fit coupon](SummerLink-fit-coupon-57x28.stl) first.
It has the same width, edge support and pilot geometry for either profile.
The 3MF files contain the two manifold shells in print orientation,
8 mm apart, in millimetres. They are geometry only, not pre-sliced
G-code or a Bambu printer-specific profile. Split into objects in your
slicer or use the individual STLs if you want separate colours.

The default models use a nominal 1.6 mm PCB thickness, 3.0 mm clearance
below the board and 5.5 mm above it. They assume unobstructed edge
supports and no long soldered pin headers. The
[OpenSCAD source](summerlink_case.scad) lets you adjust every dimension.

## Measure, then print

1. With all cables unplugged, measure the complete PCB/module envelope
   including antenna overhang, but not removable cables. Measure maximum
   top/bottom component and pin height. Identify both actual USB connector
   footprints, plug housings, buttons, solder pads and any bottom components.
2. Set `pcb_length`, `pcb_width`, `pcb_thickness`, `under_clearance` and
   `top_clearance` to the **measured** dimensions plus a reasonable gap.
   The supplied 0.45 mm per-side fit clearance is a starting point, not
   a tolerance certification. For installed headers, increase clearance
   and check the edge supports and retainers; do not force the supplied
   bare-board case around protruding metal pins.
3. Print the coupon (or a locally regenerated coupon of your dimensions).
   Trial fit the unpowered PCB without flexing it. Check that supports
   touch only clear substrate edges, never solder joints, connector bodies,
   components or conductive pin tips. Adjust `side_clearance` and
   `edge_overlap` if necessary. If the PCB edges are obstructed, do not
   use the default retainers/stops; adapt the support geometry first.
4. Test both unpowered cable plug housings for insertion and removal.
   The wide opening is deliberate. Adjust `usb_window_height` /
   `usb_window_extra` if the cable housings are larger; never force or
   lever a plug against the case. Remove the lid for button access with
   power disconnected, rather than inserting a conductive tool through vents.

## Printing and assembly

Suggested starting settings (verify in your slicer): nonconductive PETG
or PLA for a fit prototype, 0.4 mm nozzle, 0.20 mm layers, 4 walls,
20–30% infill, 4–5 top/bottom layers. Base is already upright and
the lid top face is already down on the plate; inspect the engraving,
vent bridges and screw pilots in preview. Supports should normally
not be needed, but check the sliced geometry on your printer.

Use four short M2.5 × 6 mm screws if the pilot test confirms adequate
engagement without splitting or bottoming out. Nonconductive nylon
fasteners are preferable near an antenna; avoid conductive/metal-filled
filament and any loose metal inside the case. Clean stringing and sharp
edges. Seat the board on the ledges, verify movement and connector
clearance, then close with light, even screw pressure. Do not clamp,
bend or drill the PCB. The enclosure carries no external load from
the cartridge connector: provide strain relief and slack for the
actual cables.

The enclosure has vents, but thermal and RF performance have **not**
been measured. Test temperature, fit, antenna performance and cable
strain before treating it as a regular-use enclosure. Do not use it as
a substitute for the [USB-C host and VBUS safety review](../../docs/hardware.md).

## Regenerate

Open the SCAD file in OpenSCAD Customizer and set `part` to `base`,
`lid`, `fit_coupon` or `plate`. Examples:

```sh
openscad --export-format binstl -o custom-base.stl -D 'part="base"' -D 'pcb_length=57' summerlink_case.scad
openscad -o custom-plate.3mf -D 'part="plate"' -D 'pcb_length=57' summerlink_case.scad
python3 validate_meshes.py
# Regenerate and validate both nominal profiles:
bash generate.sh
```

The supplied meshes passed CGAL solid generation and independent
edge-incidence, orientation, connectedness, volume and build-plane
checks. Both assembled base/lid intersections contained no overlapping
solid volume. The two layout files each contain two watertight shells,
8 mm apart. See [mesh validation](mesh-validation.json).

No case has been physically printed or fitted; no PCB or cartridge
was connected, powered or tested. The separate
[first-run hardware gates](../../docs/readiness.md) remain mandatory.
