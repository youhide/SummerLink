#!/bin/sh
# Private ROM + virtual SC64 only. The real PI backend is tested inactive.
set -eu
cd "$(dirname "$0")/.."
: "${MUPEN_BUNDLE:?Path to official Mupen64Plus 2.6.0 Linux bundle}"
: "${MUPEN_DEBUGGER_CORE:?Path to upstream DEBUGGER=1 core library}"
: "${MIPS_CC:?Set pinned GNU MIPS cross compiler}"
: "${MIPS_BINUTILS_PREFIX:?Set pinned GNU MIPS cross binutils prefix}"
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/test-stadium-retail-runtime.sh /private/path/game.z64' >&2; exit 1; }
rom=$(realpath "$1")
bundle=$(realpath "$MUPEN_BUNDLE")
debugger=$(realpath "$MUPEN_DEBUGGER_CORE")
umask 077
work=$(mktemp -d)
pid0= pid1= region_pid=
cleanup(){
    [ -z "$pid0" ] || kill "$pid0" 2>/dev/null || :
    [ -z "$pid1" ] || kill "$pid1" 2>/dev/null || :
    [ -z "$region_pid" ] || kill "$region_pid" 2>/dev/null || :
    rm -rf "$work"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
sh scripts/build-stadium-input-hook.sh "$work/input-hook"
sh scripts/build-stadium-resident-clock.sh "$work/clock"
sh scripts/build-stadium-runtime-probe.sh "$work/probe"
sh scripts/build-stadium-retail-runtime.sh "$work/runtime"
python3 - "$work" "${STADIUM_SIX:-0}" <<'PY'
import pathlib,secrets,sys
d=pathlib.Path(sys.argv[1]);six=sys.argv[2]=="1"
(d/"session.key").write_bytes(secrets.token_bytes(40))
PY
python3 tools/rom-adapter/stadium_retail_runtime.py "$rom" "$work/input-hook" "$work/clock" "$work/probe" "$work/runtime/full-loader" "$work/runtime" "$work/inactive.z64"
for role in 0 1; do
    python3 tools/rom-adapter/stadium_retail_runtime.py "$rom" "$work/input-hook" "$work/clock" "$work/probe" "$work/runtime/full-loader" "$work/runtime" "$work/role$role.z64" --mock-role "$role" --mock-session-file "$work/session.key"
done
"${CC:-cc}" -Wall -Wextra -Werror -fPIC -shared -I"$bundle/api" adapters/pokemon-stadium/scripted_input.c -o "$work/input.so"
"${CC:-cc}" -Wall -Wextra -Werror -fPIC -shared -I"$bundle/api" adapters/pokemon-stadium/mock_input.c -o "$work/mock-input.so"
"${CC:-cc}" -Wall -Wextra -Werror -Wshadow -I"$bundle/api" adapters/pokemon-stadium/retail_inactive_smoke.c \
    -L"$debugger" -Wl,-rpath,"$debugger" -Wl,-l:libmupen64plus.so.2 -ldl -o "$work/inactive"
fixture=adapters/pokemon-stadium/native_cart_smoke.c
case "${STADIUM_SIX:-0}" in
    0) ;;
    1) fixture=adapters/pokemon-stadium/native_six_smoke.c;;
    *) echo 'STADIUM_SIX must be 0 or 1' >&2; exit 1;;
esac
"${CC:-cc}" -Wall -Wextra -Werror -Wshadow -Isrc -Itests -Iadapters/pokemon-stadium -I"$bundle/api" \
    "$fixture" adapters/pokemon-stadium/emulator_link.c src/stadium_bridge.c src/remote.c src/relay.c src/crypto_gcm_openssl.c \
    src/stadium_clock.c src/stadium_action.c src/summerlink.c src/session.c src/auth.c src/provision.c tests/crypto_openssl.c \
    -L"$debugger" -Wl,-rpath,"$debugger" -Wl,-l:libmupen64plus.so.2 -ldl -lcrypto -o "$work/battle"
regional_bin=
if [ -n "${STADIUM_RELAY_BINARY:-}" ]; then
    regional_bin=$(realpath "$STADIUM_RELAY_BINARY")
    [ -x "$regional_bin" ] || { echo 'STADIUM_RELAY_BINARY must be executable' >&2; exit 1; }
fi
cd "$bundle"
mkdir "$work/inactive-config"
SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 timeout 180 \
    "$work/inactive" "$work/inactive.z64" "$work/inactive-config" "$bundle" "$work/input.so" 0 0 > "$work/inactive.log"
port0=${STADIUM_PORT0:-46260}
port1=${STADIUM_PORT1:-46261}
region_port=${STADIUM_REGION_PORT:-46262}
run_role(){
    relay_role=
    peer_port=$3
    if [ -n "$regional_bin" ]; then
        relay_role="$work/$5-role$1.local"
        peer_port="$region_port"
    fi
    SL_STADIUM_REGIONAL_ROLE_FILE="$relay_role" SL_MOCK_OUTAGE_AT="$4" SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 \
        timeout 1200 "$work/battle" "$work/role$1.z64" "$work/$5-$1" "$bundle" "$work/mock-input.so" 1 "$1" "$2" "$peer_port" "$work/session.key" > "$work/$5-$1.log"
}
# Each emulator boot makes fresh auth nonces. Both test pairs use only the
# generated private diagnostic session, never a public network listener.
for phase in battle outage; do
    mkdir "$work/$phase-0" "$work/$phase-1"
    if [ -n "$regional_bin" ]; then
        python3 - "$work" "$phase" "$region_port" <<'PYREGION'
import pathlib,secrets,sys
d=pathlib.Path(sys.argv[1]);phase=sys.argv[2];port=int(sys.argv[3])
session=(d/"session.key").read_bytes()[:8].hex()
keys=[secrets.token_hex(32) for _ in range(2)]
(d/f"{phase}-room.local").write_text(f"stadium private-test {session} {keys[0]} {keys[1]}\n")
for role in range(2):
    (d/f"{phase}-role{role}.local").write_text(f"SLB3 credentials private-test {session} 127.0.0.1:{port} {role} {keys[role]}\n")
PYREGION
        "$regional_bin" region-encrypted "127.0.0.1:$region_port" "$work/$phase-room.local" >"$work/$phase-region.log" & region_pid=$!
    fi
    cut=
    [ "$phase" = battle ] || cut=32
    run_role 0 "$port0" "$port1" "$cut" "$phase" & pid0=$!
    run_role 1 "$port1" "$port0" "$cut" "$phase" & pid1=$!
    wait "$pid0"; pid0=
    wait "$pid1"; pid1=
    if [ -n "$region_pid" ]; then
        kill "$region_pid" 2>/dev/null || :
        wait "$region_pid" 2>/dev/null || :
        region_pid=
    fi
done
python3 - "$work" "${STADIUM_SIX:-0}" <<'PY'
import pathlib,re,sys
d=pathlib.Path(sys.argv[1]);six=sys.argv[2]=="1"
inactive=(d/"inactive.log").read_text()
assert "Inactive runtime marker 534c5254 native polls 574 physical PI calls 0" in inactive and "digest 784cb342e1c96005" in inactive
print("Default-inactive physical runtime: 600 frames, 574 original controller polls, zero physical PI calls.")
def get(t,p):
    m=re.search(p,t)
    if not m:raise SystemExit("Missing verification result")
    return m.groups()
def parse(role):
    t=(d/f"battle-{role}.log").read_text()
    result=get(t,r"Battle counts: frame (\d+) phase (\d+) turn (\d+) process (\d+) random (\d+) accuracy (\d+) AI (\d+) winner (\d+), native clock ([0-9a-f]{16}) phase digest ([0-9a-f]{16})")
    clock=get(t,r"Deterministic clock ([0-9a-f]{16}) errors (\d+), network exchanges (\d+) attempted (\d+) drops (\d+) received (\d+) failures (\d+)")
    native=get(t,r"Native ROM seeded (\d+), independent state comparisons (\d+)")
    hp=get(t,r"HP initial (\d+)/(\d+) final (\d+)/(\d+) changes (\d+) KOs (\d+) returned (\d+)")
    bus=get(t,r"Mock SC64 reads (\d+) writes (\d+) native windows (\d+) ACKs (\d+) unlock words (\d+)")
    inputs=get(t,r"Override mode (\d+) role (\d+), wrapper (\d+) staged (\d+) consumed (\d+) errors (\d+) pointer errors (\d+) trap (\d+), digest ([0-9a-f]{16})")
    active=get(t,r"Nonzero active battle inputs role (\d+) count (\d+)")
    assert native[0]=="1" and int(native[1])>0 and all(int(x)>0 for x in bus[:4]) and bus[4]=="3"
    assert int(hp[0])>0 and int(hp[1])>0 and int(hp[2])*int(hp[3])==0 and int(hp[5])>=1 and hp[6]=="1"
    assert active[0]==str(role) and int(active[1])>0
    assert f"Team commits 2, Trainer_AddPokemon {12 if six else 2}, battle entries 1" in t
    ko=()
    if six:
        ko=get(t,r"Distinct KO masks ([0-9a-f]{2})/([0-9a-f]{2}) replacement count (\d+)/(\d+)")
        assert int(ko[0],16)==63 or int(ko[1],16)==63
        assert int(ko[2])+int(ko[3])>=5
    assert int(result[2])>0 and int(result[7]) in (1,2)
    assert clock[1]==clock[6]=="0" and int(clock[4])>0 and int(clock[5])>0
    semantic=get(t,r"Semantic menu polls (\d+) local battle polls (\d+) decisions (\d+) original commits (\d+) digest ([0-9a-f]{16}) sent/dropped (\d+)/(\d+)")
    terminal=get(t,r"Native terminal result ([0-9a-f]{16}), end polls (\d+)/(\d+), terminal fill (\d+), sent/dropped (\d+)/(\d+)")
    assert semantic[0]==clock[2] and int(semantic[1])>0 and int(semantic[2])>0 and int(semantic[3])>0
    assert int(semantic[6])>0 and int(terminal[5])>0 and terminal[1]==terminal[2]==semantic[0] and terminal[3]=="0"
    assert inputs[:2]==("1",str(role)) and inputs[2]==inputs[3]==inputs[4]
    assert int(inputs[2])==int(semantic[0])+int(semantic[1])
    assert inputs[5:8]==("0","0","0")
    print(f"Role {role}: {clock[2]} confirmed menu polls, {semantic[1]} independent battle polls, {semantic[2]} semantic decisions, {bus[0]} native reads, {bus[1]} native writes, {clock[4]} omitted UDP datagrams, {result[2]} turns, HP {hp[0]}/{hp[1]} -> {hp[2]}/{hp[3]}, winner {result[7]}")
    return result[2:8],clock[0],hp,semantic[2:5],terminal[0],ko
assert parse(0)==parse(1),"Native peers diverged"
for role in (0,1):
    text=(d/f"outage-{role}.log").read_text()
    assert "Native outage stopped after 32 confirmed polls; next poll withheld; actual runtime status 3" in text
    assert f"role {role}, wrapper 33 staged 33 consumed 32 errors 0 pointer errors 0 trap 0" in text
print("Both native peers refused poll 33 on complete network outage.")
PY
