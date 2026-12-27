#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
scad="${OPENSCAD:-openscad}"
for l in 57 63.5; do
    for p in base lid fit_coupon latch_coupon; do
        label="${p//_/-}"
        "$scad" --export-format binstl -o "SummerLink-snap-$label-${l}x28.stl" \
            -D "part=\"$p\"" -D "pcb_length=$l" summerlink_snap.scad
    done
    python3 make_plate.py "SummerLink-snap-base-${l}x28.stl" "SummerLink-snap-lid-${l}x28.stl" "SummerLink-snap-plate-${l}x28.3mf"
    tmp="$(mktemp -d)"
    "$scad" --export-format binstl -o "$tmp/intersection.stl" -D 'part="collision"' \
        -D "pcb_length=$l" summerlink_snap.scad > "$tmp/check.log" 2>&1 || true
    if [[ -s "$tmp/intersection.stl" ]] || ! grep -q 'Current top level object is empty' "$tmp/check.log"; then
        cat "$tmp/check.log"; rm -rf "$tmp"; exit 1
    fi
    rm -rf "$tmp"
done
python3 validate_meshes.py > mesh-validation.json
python3 first_layer.py > first-layer-validation.json
