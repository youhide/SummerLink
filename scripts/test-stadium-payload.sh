#!/bin/sh
# Synthetic addresses only. Never produces or modifies a game image.
set -eu
cd "$(dirname "$0")/.."
: "${N64_INST:?Activate official libdragon toolchain}"
mkdir -p build
prefix="$N64_INST/bin/mips64-elf-"
"${prefix}gcc" -march=vr4300 -mabi=32 -mno-abicalls -fno-pic -c adapters/pokemon-stadium/clock_hooks.S -o build/stadium-hook.o
"${prefix}ld" -Ttext=0x80001000 --defsym=sl_stadium_clock_state=0x80002000 -e sl_stadium_battle_counter build/stadium-hook.o -o build/stadium-hook.elf
"${prefix}objcopy" -j .text -O binary build/stadium-hook.elf build/stadium-hook.bin
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic -fPIC -shared -Isrc src/stadium_clock.c -o build/stadium-clock-reference.so
python3 tests/stadium_mips_test.py "$prefix" build/stadium-hook.elf build/stadium-hook.bin build/stadium-clock-reference.so
