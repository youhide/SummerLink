#!/bin/sh
# Original source-only clock sections. No game ROM required.
set -eu
cd "$(dirname "$0")/.."
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/build-stadium-resident-clock.sh OUTPUT_DIRECTORY' >&2; exit 1; }
output=$1
[ ! -e "$output" ] && [ ! -L "$output" ] || { echo 'Output exists' >&2; exit 1; }
mkdir "$output"
if [ -n "${MIPS_BINUTILS_PREFIX:-}" ]; then
    prefix=$MIPS_BINUTILS_PREFIX
    "${prefix}as" -mips3 -mabi=32 -EB adapters/pokemon-stadium/clock_resident.S -o "$output/clock.o"
    ld_flags="-m elf32btsmip"
else
    : "${N64_INST:?Activate official libdragon toolchain, or set MIPS_BINUTILS_PREFIX}"
    prefix="$N64_INST/bin/mips64-elf-"
    "${prefix}gcc" -march=vr4300 -mabi=32 -mno-abicalls -fno-pic -c adapters/pokemon-stadium/clock_resident.S -o "$output/clock.o"
    ld_flags=
fi
# ld_flags contains only fixed, internal option words.
"${prefix}ld" $ld_flags -T adapters/pokemon-stadium/clock_resident.ld "$output/clock.o" -o "$output/clock.elf"
for section in common inactive random accuracy ai shift store increment return inactive_finish; do
    "${prefix}objcopy" -j ".sl_clock_$section" -O binary "$output/clock.elf" "$output/$section.bin"
done
python3 - "$output" <<'PY'
import pathlib,sys
sys.path.insert(0,"tools/rom-adapter")
from stadium_clock_diagnostic import SECTIONS
from patch import digest
directory=pathlib.Path(sys.argv[1])
for name,(_,n,sha) in SECTIONS.items():
    p=(directory/(name+".bin")).read_bytes()
    assert len(p)==n and digest(p)==sha, name
print("All 10 original resident sections match pinned SHA-256")
PY
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fPIC -shared -Isrc src/stadium_clock.c -o "$output/reference.so"
python3 tests/stadium_resident_clock_test.py "$output" "$output/reference.so"
