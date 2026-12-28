#!/bin/sh
# Deliberately opt-in; unmodified owner-supplied Rev 2 ROM, official Mupen64Plus
# 2.6.0 Linux release. No screenshot/audio output or game artifact publication.
set -eu
cd "$(dirname "$0")/.."
root=$(pwd)
: "${MUPEN_BUNDLE:?Path to extracted official Mupen64Plus 2.6.0 Linux bundle}"
[ "$#" -eq 1 ] || { echo "Usage: sh scripts/test-stadium-boot.sh /private/path/game.z64" >&2; exit 1; }
rom=$(realpath "$1")
bundle=$(realpath "$MUPEN_BUNDLE")
umask 077
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
python3 tools/rom-adapter/stadium.py "$rom" > "$work/audit.json"
"${CC:-cc}" -Wall -Wextra -I"$bundle/api" "$root/adapters/pokemon-stadium/boot_smoke.c" \
    -L"$bundle" -Wl,-rpath,"$bundle" -Wl,-l:libmupen64plus.so.2 -ldl -o "$work/boot"
mkdir "$work/config"
cd "$bundle"
SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 \
    timeout 60 "$work/boot" "$rom" "$work/config" "$bundle"
