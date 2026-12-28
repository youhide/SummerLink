#!/bin/sh
# Build only original MIPS loader/probe; no game ROM.
set -eu
cd "$(dirname "$0")/.."
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/build-stadium-runtime-probe.sh OUTPUT_DIRECTORY' >&2; exit 1; }
output=$1
[ ! -e "$output" ] && [ ! -L "$output" ] || { echo 'Output exists' >&2; exit 1; }
mkdir "$output"
if [ -n "${MIPS_BINUTILS_PREFIX:-}" ]; then
    prefix=$MIPS_BINUTILS_PREFIX
    "${prefix}as" -mips3 -mabi=32 -EB adapters/pokemon-stadium/runtime_loader.S -o "$output/loader.o"
    ld_flags="-m elf32btsmip"
else
    : "${N64_INST:?Activate official libdragon toolchain, or set MIPS_BINUTILS_PREFIX}"
    prefix="$N64_INST/bin/mips64-elf-"
    "${prefix}gcc" -march=vr4300 -mabi=32 -mno-abicalls -fno-pic -c adapters/pokemon-stadium/runtime_loader.S -o "$output/loader.o"
    ld_flags=
fi
"${prefix}ld" $ld_flags -T adapters/pokemon-stadium/runtime_loader.ld "$output/loader.o" -o "$output/loader.elf"
for section in entry init rom ram dma cache_args cache run return; do
    "${prefix}objcopy" -j ".sl_loader_$section" -O binary "$output/loader.elf" "$output/$section.bin"
done
"${prefix}objcopy" -j .sl_runtime_probe -O binary "$output/loader.elf" "$output/probe.bin"
python3 - "$output" <<'PY'
import pathlib,sys
sys.path.insert(0,"tools/rom-adapter")
from stadium_runtime_diagnostic import SECTIONS,PROBE_SHA,PROBE_SIZE
from patch import digest
d=pathlib.Path(sys.argv[1])
for name,(_,sha) in SECTIONS.items():
    b=(d/(name+".bin")).read_bytes()
    assert len(b)==12 and digest(b)==sha,name
b=(d/"probe.bin").read_bytes()
assert len(b)==PROBE_SIZE and digest(b)==PROBE_SHA
print("Original runtime loader and marker payload fingerprints verified.")
PY
