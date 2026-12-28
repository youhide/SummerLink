#!/bin/sh
# Opt-in: owner ROM, official release plugins and local DEBUGGER=1 core.
set -eu
cd "$(dirname "$0")/.."
root=$(pwd)
: "${MUPEN_BUNDLE:?Path to extracted official Mupen64Plus 2.6.0 Linux bundle}"
: "${MUPEN_DEBUGGER_CORE:?Directory containing locally built DEBUGGER=1 core library}"
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/test-stadium-trace.sh /private/path/game.z64' >&2; exit 1; }
rom=$(realpath "$1")
bundle=$(realpath "$MUPEN_BUNDLE")
debugger=$(realpath "$MUPEN_DEBUGGER_CORE")
umask 077
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
python3 tools/rom-adapter/stadium_diagnostic.py "$rom" "$work/diagnostic.z64"
"${CC:-cc}" -Wall -Wextra -Werror -fPIC -shared -I"$bundle/api" adapters/pokemon-stadium/scripted_input.c -o "$work/input.so"
"${CC:-cc}" -Wall -Wextra -Werror -I"$bundle/api" adapters/pokemon-stadium/trace_smoke.c \
    -L"$debugger" -Wl,-rpath,"$debugger" -Wl,-l:libmupen64plus.so.2 -ldl -o "$work/trace"
mkdir "$work/base" "$work/patched"
cd "$bundle"
for mode in base patched; do
    image="$rom"
    [ "$mode" = base ] || image="$work/diagnostic.z64"
    SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 \
        timeout 180 "$work/trace" "$image" "$work/$mode" "$bundle" "$work/input.so" > "$work/$mode.log"
    cat "$work/$mode.log"
done
python3 - "$work/base.log" "$work/patched.log" <<'PY'
import pathlib,re,sys
def parse(path):
    text=pathlib.Path(path).read_text()
    a=re.search(r"Frames (\d+), controller entry (\d+), read call (\d+), SDK read (\d+), game poll (\d+), UI poll (\d+), Free Battle (\d+), trampoline (\d+); resident call match (\d+), zero pad (\d+), trampoline RAM match (\d+)",text)
    b=re.search(r"Raw controller samples (\d+), two port errors (\d+)/(\d+), RA mismatches (\d+), digest ([0-9a-f]{16})",text)
    assert a and b
    return tuple(map(int,a.groups())),tuple(map(int,b.groups()[:4]))+(b.group(5),)
base,pair0=parse(sys.argv[1])
patched,pair1=parse(sys.argv[2])
assert base[:7]==patched[:7] and base[0]>=600 and base[1]>0 and base[4]>0
assert base[1]==base[2]==base[3] and patched[7]==patched[3]
assert base[7:]==(0,1,1,0) and patched[8:]==(1,0,1)
assert pair0==pair1 and pair0[0]==base[3] and pair0[1:4]==(0,0,0)
print("Inert diagnostic: real original/patched controller traces agree, trampoline executed on every SDK read")
PY
