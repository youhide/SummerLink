#!/bin/sh
# Opt-in bounded Free Battle setup trace, not a battle-playability test.
set -eu
cd "$(dirname "$0")/.."
: "${MUPEN_BUNDLE:?Path to extracted official Mupen64Plus 2.6.0 Linux bundle}"
: "${MUPEN_DEBUGGER_CORE:?Directory containing locally built DEBUGGER=1 core library}"
: "${N64_INST:?Activate official libdragon toolchain}"
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/test-stadium-scenes.sh /private/path/game.z64' >&2; exit 1; }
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
"${CC:-cc}" -Wall -Wextra -Werror -Wshadow -I"$bundle/api" adapters/pokemon-stadium/scene_smoke.c \
    -L"$debugger" -Wl,-rpath,"$debugger" -Wl,-l:libmupen64plus.so.2 -ldl -o "$work/trace"
cd "$bundle"
for role in 0 1; do
    mkdir "$work/role$role"
    SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 \
        timeout 300 "$work/trace" "$work/diagnostic.z64" "$work/role$role" "$bundle" "$work/input.so" 1 "$role" > "$work/role$role.log"
    cat "$work/role$role.log"
done
python3 - "$work" <<'PY'
import pathlib,re,sys
root=pathlib.Path(sys.argv[1])
def parse(role):
    text=(root/f"role{role}.log").read_text()
    scenes=[tuple(map(int,m)) for m in re.findall(r"Scene (\d+) at frame (\d+) sample (\d+)",text)]
    loaders=[(int(m[0]),int(m[1],16),int(m[2])) for m in re.findall(r"Relocated loader scene (\d+) entry ([0-9a-f]{8}) at sample (\d+)",text)]
    setup=[tuple(map(int,m)) for m in re.findall(r"Setup call (\d+) arg0 (\d+) at sample (\d+)",text)]
    a=re.search(r"Frames (\d+), controller entry (\d+), read call (\d+), SDK read (\d+), game poll (\d+), UI poll (\d+), Free Battle (\d+), trampoline (\d+); resident call match (\d+), zero pad (\d+), trampoline RAM match (\d+)",text)
    b=re.search(r"Raw controller samples (\d+), two port errors (\d+)/(\d+), RA mismatches (\d+), digest ([0-9a-f]{16})",text)
    c=re.search(r"Override mode (\d+) role (\d+), wrapper (\d+) staged (\d+) consumed (\d+) errors (\d+) pointer errors (\d+) trap (\d+), digest ([0-9a-f]{16})",text)
    assert a and b and c
    a=tuple(map(int,a.groups()))
    b=tuple(map(int,b.groups()[:4]))+(b.group(5),)
    c=tuple(map(int,c.groups()[:8]))+(c.group(9),)
    assert c[:2]==(1,role) and a[0]>=2600 and a[1]==a[2]==a[3]==a[7]==b[0]==c[2]==c[3]==c[4]
    assert a[6]==1 and a[8:]==(1,0,1) and b[1:4]==(0,0,0) and c[5:8]==(0,0,0)
    assert [s[0] for s in scenes]==[11,13,12,5,18,19,20]
    assert [l[0] for l in loaders]==[18,19,20] and len({l[1] for l in loaders})==1
    assert 0x80000000<=loaders[0][1]<0x80800000
    assert [s[1] for s in setup if s[0]==24]==[0,1]
    assert not any(s[0]==26 for s in setup)  # no team commit yet
    return scenes,loaders,setup,a,b,c
s0,l0,t0,a0,b0,c0=parse(0)
s1,l1,t1,a1,b1,c1=parse(1)
assert (s0,l0,t0,a0)==(s1,l1,t1,a1) and b0[4]!=b1[4] and c0[2:]==c1[2:]
print("Free Battle entry, two trainer ports, rental hub and relocated team selection reached identically; no completed team/battle claim.")
PY
