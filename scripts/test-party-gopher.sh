#!/bin/sh
# Source-only original four-role native ROM acceptance. Never touches a
# physical N64, ESP32, SummerCart, serial device or public service.
set -eu
cd "$(dirname "$0")/.."
root=$(pwd)
: "${N64_INST:?Activate the official pinned libdragon SDK first}"
: "${GOPHER64:?Set the path to the official Gopher64 v1.2.8 Linux x86_64 binary}"
[ "$#" -eq 1 ] || { echo 'Usage: sh scripts/test-party-gopher.sh NEW_PRIVATE_DIRECTORY' >&2; exit 1; }
case "$1" in /*) output=$1;; *) output="$root/$1";; esac
[ ! -e "$output" ] && [ ! -L "$output" ] || { echo 'Output exists; use a fresh private directory' >&2; exit 1; }
emulator=$(realpath "$GOPHER64")
echo "a9cc640edad804a361df519b2a95fdfd4ac47d0486ab4a49759d6c93b91f8551  $emulator" | sha256sum -c
umask 077
mkdir "$output" "$output/roms"
session=$(python3 -c 'import secrets; print(f"{secrets.randbits(64) or 1:016x}")')
for port in 0 1 2 3; do
    make -C examples/n64-party-demo PARTY_PORT="$port" PARTY_GOPHER_USB=1 PARTY_HEADLESS=1 PARTY_SESSION="0x${session}ULL"
    cp examples/n64-party-demo/summerlink_party.z64 "$output/roms/usb$port.z64"
done
# Each explicit port build must be distinct.
python3 - "$output/roms" <<'PY'
from pathlib import Path
import hashlib, sys
images=[p.read_bytes() for p in sorted(Path(sys.argv[1]).glob("usb*.z64"))]
assert len(images)==4 and all(len(x)>4096 and x[:4]==bytes.fromhex("80371240") for x in images)
assert len({hashlib.sha256(x).digest() for x in images})==4
PY
cargo build --manifest-path server/Cargo.toml --locked --bin summerlink-party
set --
case "${PARTY_ENCRYPTED:-0}" in
    0) ;;
    1) set -- --encrypted;;
    *) echo 'PARTY_ENCRYPTED must be 0 or 1' >&2; exit 1;;
esac
if [ -n "${PARTY_PORTABLE_PEER:-}" ]; then
    [ "${PARTY_ENCRYPTED:-0}" = 1 ] || { echo 'A portable C bridge requires PARTY_ENCRYPTED=1' >&2; exit 1; }
    set -- "$@" --portable-peer "$PARTY_PORTABLE_PEER"
fi
python3 examples/n64-party-demo/gopher_fixture.py "$emulator" "$root/server/target/debug/summerlink-party" "$output/roms" "$session" "$output/acceptance" "$@"
