#!/bin/sh
# Opt-in private diagnostic; no ROM/media is published.
set -eu
cd "$(dirname "$0")/.."
: "${MUPEN_BUNDLE:?Path to official Mupen64Plus 2.6.0 Linux bundle}"
: "${MUPEN_DEBUGGER_CORE:?Path to upstream DEBUGGER=1 core library}"
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/test-stadium-runtime-probe.sh /private/path/game.z64' >&2; exit 1; }
rom=$(realpath "$1")
bundle=$(realpath "$MUPEN_BUNDLE")
debugger=$(realpath "$MUPEN_DEBUGGER_CORE")
umask 077
work=$(mktemp -d)
pid0= pid1=
cleanup() {
    [ -z "$pid0" ] || kill "$pid0" 2>/dev/null || :
    [ -z "$pid1" ] || kill "$pid1" 2>/dev/null || :
    rm -rf "$work"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
sh scripts/build-stadium-input-hook.sh "$work/payload"
sh scripts/build-stadium-resident-clock.sh "$work/native-clock"
sh scripts/build-stadium-runtime-probe.sh "$work/loader"
python3 tools/rom-adapter/stadium_runtime_diagnostic.py "$rom" "$work/payload" "$work/native-clock" "$work/loader" "$work/diagnostic.z64"
"${CC:-cc}" -Wall -Wextra -Werror -fPIC -shared -I"$bundle/api" adapters/pokemon-stadium/scripted_input.c -o "$work/input.so"
"${CC:-cc}" -Wall -Wextra -Werror -Wshadow -Isrc -Itests -Iadapters/pokemon-stadium -I"$bundle/api" \
    adapters/pokemon-stadium/runtime_probe_smoke.c adapters/pokemon-stadium/emulator_link.c \
    src/stadium_clock.c src/summerlink.c src/auth.c src/provision.c tests/crypto_openssl.c \
    -L"$debugger" -Wl,-rpath,"$debugger" -Wl,-l:libmupen64plus.so.2 -ldl -lcrypto -o "$work/battle"
python3 - "$work" <<'PY2'
import pathlib,secrets,sys
p=pathlib.Path(sys.argv[1])/"session.key"
p.write_bytes(secrets.token_bytes(40))
PY2
cd "$bundle"
mkdir "$work/role0" "$work/role1"
port0=${STADIUM_PORT0:-46260}
port1=${STADIUM_PORT1:-46261}
run_peer() {
    SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 \
        timeout 900 "$work/battle" "$work/diagnostic.z64" "$work/role$1" "$bundle" "$work/input.so" 1 "$1" "$2" "$3" "$work/session.key" > "$work/role$1.log"
}
run_peer 0 "$port0" "$port1" & pid0=$!
run_peer 1 "$port1" "$port0" & pid1=$!
wait "$pid0"; pid0=
wait "$pid1"; pid1=
python3 - "$work" <<'PY2'
import pathlib,re,sys
root=pathlib.Path(sys.argv[1])
def parse(role):
    t=(root/f"role{role}.log").read_text()
    def get(pattern):
        m=re.search(pattern,t)
        if not m: raise SystemExit(f"Role {role}: missing result")
        return m.groups()
    result=get(r"Battle counts: frame (\d+) phase (\d+) turn (\d+) process (\d+) random (\d+) accuracy (\d+) AI (\d+) winner (\d+), native clock ([0-9a-f]{16}) phase digest ([0-9a-f]{16})")
    clock=get(r"Deterministic clock ([0-9a-f]{16}) errors (\d+), network exchanges (\d+) attempted (\d+) drops (\d+) received (\d+) failures (\d+)")
    loader=get(r"Runtime loader pool (\d+) entry (\d+) DMA (\d+) cache (\d+) probe (\d+) marker checks (\d+) errors (\d+)")
    assert loader[:5]==("1",)*5 and int(loader[5])>0 and loader[6]=="0"
    native=get(r"Native ROM seeded (\d+), independent state comparisons (\d+)")
    hp=get(r"HP initial (\d+)/(\d+) final (\d+)/(\d+) changes (\d+) KOs (\d+) returned (\d+)")
    active=get(r"Nonzero active battle inputs role (\d+) count (\d+)")
    teams=get(r"Team commits (\d+), Trainer_AddPokemon (\d+), battle entries (\d+)")
    inputs=get(r"Override mode (\d+) role (\d+), wrapper (\d+) staged (\d+) consumed (\d+) errors (\d+) pointer errors (\d+) trap (\d+), digest ([0-9a-f]{16})")
    assert native[0]=="1" and int(native[1])>0
    assert int(hp[0])>0 and int(hp[1])>0 and int(hp[2])*int(hp[3])==0 and int(hp[5])>=1 and hp[6]=="1"
    assert active[0]==str(role) and int(active[1])>0
    assert teams==("2","2","1") and "Battle engine returned at sample " in t
    assert int(result[2])>0 and int(result[3])>0 and int(result[7]) in (1,2)
    assert clock[1]==clock[6]=="0" and int(clock[4])>0 and int(clock[5])>0
    assert inputs[:2]==("1",str(role)) and inputs[2]==inputs[3]==inputs[4]==clock[2]
    assert inputs[5:8]==("0","0","0")
    print(f"Role {role}: {clock[2]} polls, {clock[4]} dropped datagrams, {result[2]} turns, winner {result[7]}, phase digest {result[9]}")
    return result[:8]+result[8:],clock[0],inputs[2:],hp,native,loader,get(r"Battle engine returned at sample (\d+)")
assert parse(0)==parse(1),"Peers diverged"
print("Both private emulator peers completed the same ordinary battle result with native ROM-installed runtime probe, deterministic clock and observed KO.")
PY2
