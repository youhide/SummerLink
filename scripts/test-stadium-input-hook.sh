#!/bin/sh
# Emulator-only opt-in: generates local private diagnostic, never flashes.
set -eu
cd "$(dirname "$0")/.."
: "${MUPEN_BUNDLE:?Path to extracted official Mupen64Plus 2.6.0 Linux bundle}"
: "${MUPEN_DEBUGGER_CORE:?Directory containing locally built DEBUGGER=1 core library}"
: "${N64_INST:?Activate official libdragon toolchain}"
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/test-stadium-input-hook.sh /private/path/game.z64' >&2; exit 1; }
rom=$(realpath "$1")
bundle=$(realpath "$MUPEN_BUNDLE")
debugger=$(realpath "$MUPEN_DEBUGGER_CORE")
umask 077
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
sh scripts/build-stadium-input-hook.sh "$work/payload"
python3 tools/rom-adapter/stadium_input_diagnostic.py "$rom" "$work/payload/text.bin" \
    "$work/payload/inactive.bin" "$work/payload/trap.bin" "$work/diagnostic.z64"
"${CC:-cc}" -Wall -Wextra -Werror -fPIC -shared -I"$bundle/api" adapters/pokemon-stadium/scripted_input.c -o "$work/input.so"
"${CC:-cc}" -Wall -Wextra -Werror -Wshadow -I"$bundle/api" adapters/pokemon-stadium/input_override_smoke.c \
    -L"$debugger" -Wl,-rpath,"$debugger" -Wl,-l:libmupen64plus.so.2 -ldl -o "$work/trace"
cd "$bundle"
for spec in '1 0' '1 1' '0 0' '2 0' '3 0' '4 0'; do
    set -- $spec
    mkdir "$work/m$1-r$2"
    SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 \
        timeout 180 "$work/trace" "$work/diagnostic.z64" "$work/m$1-r$2" "$bundle" "$work/input.so" "$1" "$2" > "$work/m$1-r$2.log"
    cat "$work/m$1-r$2.log"
done
python3 - "$work" <<'PY'
import pathlib,re,sys
root=pathlib.Path(sys.argv[1])
def result(mode,role):
    text=(root/f"m{mode}-r{role}.log").read_text()
    a=re.search(r"Frames (\d+), controller entry (\d+), read call (\d+), SDK read (\d+), game poll (\d+), UI poll (\d+), Free Battle (\d+), trampoline (\d+); resident call match (\d+), zero pad (\d+), trampoline RAM match (\d+)",text)
    b=re.search(r"Raw controller samples (\d+), two port errors (\d+)/(\d+), RA mismatches (\d+), digest ([0-9a-f]{16})",text)
    c=re.search(r"Override mode (\d+) role (\d+), wrapper (\d+) staged (\d+) consumed (\d+) errors (\d+) pointer errors (\d+) trap (\d+), digest ([0-9a-f]{16})",text)
    assert a and b and c
    a=tuple(map(int,a.groups()))
    b=tuple(map(int,b.groups()[:4]))+(b.group(5),)
    c=tuple(map(int,c.groups()[:8]))+(c.group(9),)
    assert c[:2]==(mode,role) and a[1]==a[2]==a[3]==a[7]==b[0]==c[2]
    assert b[1:4]==(0,0,0) and c[5:7]==(0,0) and a[8:]==(1,0,1)
    return a,b,c
a,b,c=result(1,0)
a1,b1,c1=result(1,1)
assert a==a1 and a[0]>=600 and a[4]>0 and b[4]!=b1[4]
assert c[2:]==c1[2:] and c[2]==c[3]==c[4]>0 and c[7]==0
inactive,raw,disabled=result(0,0)
assert inactive[0]>=600 and disabled[3:5]==(0,0) and disabled[7]==0
for mode in (2,3,4):
    x,y,z=result(mode,0)
    assert z[2:8]==(51,50,50,0,0,1)
print("Input substitution: different physical inputs, identical consumed two-slot digest; inert and three terminal sequence guards pass")
PY
