#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
scad="${OPENSCAD:-openscad}"
for profile in 57 63.5; do
    for part in base lid fit_coupon; do
        label="${part//_/-}"
        "$scad" --export-format binstl -o "SummerLink-${label}-${profile}x28.stl" \
            -D "part=\"$part\"" -D "pcb_length=$profile" summerlink_case.scad
    done
    "$scad" -o "SummerLink-plate-${profile}x28.3mf" \
        -D 'part="plate"' -D "pcb_length=$profile" summerlink_case.scad
    # CGAL returns no geometry for an empty intersection.
    tmp="$(mktemp -d)"
    "$scad" --export-format binstl -o "$tmp/intersection.stl" \
        -D 'part="collision"' -D "pcb_length=$profile" summerlink_case.scad > "$tmp/check.log" 2>&1 || true
    if [[ -s "$tmp/intersection.stl" ]] || ! grep -q 'Current top level object is empty' "$tmp/check.log"; then
        cat "$tmp/check.log"; rm -rf "$tmp"; exit 1
    fi
    rm -rf "$tmp"
done
python3 validate_meshes.py > mesh-validation.json
