#!/bin/sh
# Original freestanding O32 code. No commercial ROM or target libc needed.
set -eu
cd "$(dirname "$0")/.."
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/build-stadium-retail-runtime.sh OUTPUT_DIRECTORY' >&2; exit 1; }
: "${MIPS_CC:?Set to the pinned GNU MIPS cross compiler, GCC 14.2.0}"
: "${MIPS_BINUTILS_PREFIX:?Set GNU MIPS cross binutils prefix, version 2.44}"
output=$1
[ ! -e "$output" ] && [ ! -L "$output" ] || { echo 'Output exists' >&2; exit 1; }
mkdir "$output" "$output/full-loader"
prefix=$MIPS_BINUTILS_PREFIX
compile(){
    "${MIPS_CC}" -march=vr4300 -mabi=32 -mno-abicalls -fno-pic -G0 -ffreestanding -fno-builtin \
        -ffunction-sections -fdata-sections -Os -Wall -Wextra -Werror \
        -Iadapters/pokemon-stadium/freestanding -Isrc "$@"
}
for source in src/summerlink.c src/session.c src/cart.c src/game.c src/stadium_runtime.c src/stadium_clock.c src/stadium_action.c adapters/pokemon-stadium/freestanding/memory.c; do
    name=$(basename "$source" .c)
    compile -c "$source" -o "$output/$name.o"
done
"${prefix}as" -mips3 -mabi=32 -EB adapters/pokemon-stadium/runtime_vectors.S -o "$output/vectors.o"
for profile in runtime mock; do
    flag=
    [ "$profile" = runtime ] || flag=-DSL_RETAIL_MOCK_IO
    compile $flag -c adapters/pokemon-stadium/retail_runtime.c -o "$output/$profile.o"
    "${prefix}ld" -m elf32btsmip --gc-sections --defsym sl_original_queue_release=0x80005d48 --defsym sl_original_render_root=0x800150b4 --defsym sl_original_pool_pop=0x80002838 \
        -T adapters/pokemon-stadium/runtime_payload.ld "$output/summerlink.o" "$output/session.o" \
        "$output/cart.o" "$output/game.o" "$output/stadium_runtime.o" "$output/stadium_clock.o" "$output/stadium_action.o" \
        "$output/memory.o" "$output/vectors.o" "$output/$profile.o" -o "$output/$profile.elf"
    "${prefix}objcopy" -O binary --gap-fill=0 "$output/$profile.elf" "$output/$profile.bin"
done
"${prefix}as" -mips3 -mabi=32 -EB --defsym SL_RUNTIME_FULL=1 adapters/pokemon-stadium/runtime_loader.S -o "$output/full-loader/loader.o"
"${prefix}ld" -m elf32btsmip -T adapters/pokemon-stadium/runtime_loader.ld "$output/full-loader/loader.o" -o "$output/full-loader/loader.elf"
for name in entry init rom ram dma cache_args cache run return; do
    "${prefix}objcopy" -j ".sl_loader_$name" -O binary "$output/full-loader/loader.elf" "$output/full-loader/$name.bin"
done
"${prefix}as" -mips3 -mabi=32 -EB adapters/pokemon-stadium/runtime_input_gate.S -o "$output/gate.o"
"${prefix}ld" -m elf32btsmip -T adapters/pokemon-stadium/runtime_input_gate.ld "$output/gate.o" -o "$output/gate.elf"
"${prefix}objcopy" -j .text -O binary "$output/gate.elf" "$output/gate.bin"
"${prefix}as" -mips3 -mabi=32 -EB adapters/pokemon-stadium/animation_clock.S -o "$output/animation-clock.o"
"${prefix}ld" -m elf32btsmip -T adapters/pokemon-stadium/animation_clock.ld "$output/animation-clock.o" -o "$output/animation-clock.elf"
"${prefix}objcopy" -j .sl_animation -O binary "$output/animation-clock.elf" "$output/animation-clock.bin"
python3 - "$output" <<'PY'
import pathlib,sys
sys.path.insert(0,"tools/rom-adapter")
from stadium_retail_runtime import RUNTIME_SHA,MOCK_SHA,GATE_SHA,ANIMATION_SHA,FULL_LOADER,SECTIONS
from patch import digest
d=pathlib.Path(sys.argv[1])
for name,n,sha in (("runtime",0xf034,RUNTIME_SHA),("mock",0xf034,MOCK_SHA),("gate",48,GATE_SHA),("animation-clock",12,ANIMATION_SHA)):
    b=(d/(name+".bin")).read_bytes()
    assert len(b)==n and digest(b)==sha,name
for name,(_,sha) in SECTIONS.items():
    b=(d/"full-loader"/(name+".bin")).read_bytes()
    assert len(b)==12 and digest(b)==FULL_LOADER.get(name,sha),name
print("Native physical-inactive and virtual SC64 runtime fingerprints verified.")
PY
