#!/bin/sh
# Build two original homebrew images offline, without touching a device.
set -eu
cd "$(dirname "$0")/.."
root=$(pwd)
if [ "$#" -ne 2 ]; then
    printf '%s\n' 'Usage: sh scripts/build-homebrew-pair.sh SESSION_HEX OUTPUT_DIRECTORY' >&2
    exit 1
fi
session=$1
case "$session" in
    *[!0-9a-fA-F]*|0000000000000000) printf '%s\n' 'Session must be a nonzero 16-digit hexadecimal identifier' >&2; exit 1;;
esac
if [ "${#session}" -ne 16 ]; then
    printf '%s\n' 'Session must be a nonzero 16-digit hexadecimal identifier' >&2; exit 1
fi
: "${N64_INST:?Activate the official libdragon toolchain first}"
# Resolve the destination before changing directories. Never replace an old pair.
case "$2" in /*) output=$2;; *) output="$root/$2";; esac
if [ -e "$output" ] || [ -L "$output" ]; then
    printf '%s\n' 'Output already exists; choose a fresh directory' >&2; exit 1
fi
mkdir -p "$root/build"
umask 077
work=$(mktemp -d "$root/build/homebrew-pair.XXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
mkdir -p "$work/examples/n64-input-demo" "$work/src"
cp src/*.c src/*.h "$work/src/"
cp examples/n64-input-demo/Makefile examples/n64-input-demo/main.c "$work/examples/n64-input-demo/"
for role in 0 1; do
    demo="$work/examples/n64-input-demo"
    make -C "$demo" PLAYER="$role" SESSION="0x${session}ULL" LOOKAHEAD=2
    rom="$demo/summerlink_demo.z64"
    # A big-endian N64 ROM begins with 80 37 12 40.
    magic=$(od -An -tx1 -N4 "$rom" | tr -d ' \n')
    test "$magic" = 80371240
    cp "$rom" "$work/player$role.z64"
done
if cmp -s "$work/player0.z64" "$work/player1.z64"; then
    printf '%s\n' 'Role images unexpectedly identical' >&2; exit 1
fi
# Only publish after both distinct images have built. mkdir is the no-overwrite gate.
mkdir "$output"
cp "$work/player0.z64" "$work/player1.z64" "$output/"
printf '%s\n' "$session" > "$output/session-id.local"
printf 'Two original role images built in %s; no device was accessed.\n' "$output"
