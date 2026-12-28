#!/bin/sh
# Original source-only MIPS diagnostic payload, no ROM or hardware.
set -eu
cd "$(dirname "$0")/.."
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/build-stadium-input-hook.sh OUTPUT_DIRECTORY' >&2; exit 1; }
output=$1
[ ! -e "$output" ] && [ ! -L "$output" ] || { echo 'Output exists' >&2; exit 1; }
mkdir "$output"
if [ -n "${MIPS_BINUTILS_PREFIX:-}" ]; then
    prefix=$MIPS_BINUTILS_PREFIX
    "${prefix}as" -mips3 -mabi=32 -EB adapters/pokemon-stadium/input_override.S -o "$output/override.o"
    "${prefix}ld" -m elf32btsmip -T adapters/pokemon-stadium/input_override.ld -e sl_stadium_override "$output/override.o" -o "$output/override.elf"
else
    : "${N64_INST:?Activate official libdragon toolchain, or set MIPS_BINUTILS_PREFIX}"
    prefix="$N64_INST/bin/mips64-elf-"
    "${prefix}gcc" -march=vr4300 -mabi=32 -mno-abicalls -fno-pic -c adapters/pokemon-stadium/input_override.S -o "$output/override.o"
    "${prefix}ld" -T adapters/pokemon-stadium/input_override.ld -e sl_stadium_override "$output/override.o" -o "$output/override.elf"
fi
for section in text inactive trap; do
    "${prefix}objcopy" -j ".$section" -O binary "$output/override.elf" "$output/$section.bin"
done
(cd "$output"; sha256sum -c <<'SUM'
9fa7b3725d38f1a64357d4742bbeef3b77fbda75c1ce4834b24c0ac8649d484b  text.bin
b2a5d0900a6f7d976a42da9cb870b528bdda4aca98be440bb6349e7fbfec4c0c  inactive.bin
ef975eafa006328a82bc7e936e2f69b1e2b1e610c86cd8c355e984491185406e  trap.bin
SUM
)
