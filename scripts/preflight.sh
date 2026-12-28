#!/bin/sh
# Reproducible local product preflight. Never flash, start a service or access
# a physical device. Use an activated official ESP-IDF environment for IDF=1.
set -eu
cd "$(dirname "$0")/.."
root=$(pwd)
make check
(
    cd server
    cargo fmt --check
    cargo test --locked
    cargo clippy --locked --all-targets -- -D warnings
)
if [ -n "${MBEDTLS_INCLUDE:-}" ] || [ -n "${MBEDTLS_LIB:-}" ]; then
    make test-crypto MBEDTLS_INCLUDE="$MBEDTLS_INCLUDE" MBEDTLS_LIB="$MBEDTLS_LIB"
fi
case "${PREFLIGHT_N64:-0}" in
    0) ;;
    1)
        mkdir -p "$root/build"
        pair=$(mktemp -d "$root/build/preflight-n64.XXXXXX")
        # A fixed public test identifier is intentional; never use it for a real session.
        sh scripts/test-stadium-payload.sh
        sh scripts/build-stadium-input-hook.sh "$pair/input-hook"
        sh scripts/build-stadium-resident-clock.sh "$pair/resident-clock"
        sh scripts/build-stadium-runtime-probe.sh "$pair/runtime-probe"
        sh scripts/build-homebrew-pair.sh 1a2b3c4d5e6f7890 "$pair/roles"
        test "$(cat "$pair/roles/session-id.local")" = 1a2b3c4d5e6f7890
        python3 tests/rom_patch_test.py "$pair/roles/player0.z64" "$pair/roles/player1.z64"
        python3 tests/rom_patch_test.py "$pair/roles/player1.z64" "$pair/roles/player0.z64"
        # Invalid session and overwrite attempts must not change the first pair.
        if sh scripts/build-homebrew-pair.sh 0000000000000000 "$pair/invalid"; then exit 1; fi
        if sh scripts/build-homebrew-pair.sh 1a2b3c4d5e6f7890 "$pair/roles"; then exit 1; fi
        test ! -e "$pair/invalid"
        printf '%s\n' "Both original N64 roles cross-built and invalid/overwrite guards passed."
        ;;
    *) printf '%s\n' 'PREFLIGHT_N64 must be 0 or 1' >&2; exit 1;;
esac
case "${PREFLIGHT_RETAIL:-0}" in
    0) ;;
    1)
        mkdir -p "$root/build"
        retail=$(mktemp -d "$root/build/preflight-retail.XXXXXX")
        sh scripts/build-stadium-retail-runtime.sh "$retail/runtime"
        ;;
    *) printf '%s\n' 'PREFLIGHT_RETAIL must be 0 or 1' >&2; exit 1;;
esac
case "${PREFLIGHT_IDF:-0}" in
    0) printf '%s\n' "Portable preflight passed. Set PREFLIGHT_IDF=1 for the eight official firmware builds."; exit 0;;
    1) ;;
    *) printf '%s\n' "PREFLIGHT_IDF must be 0 or 1" >&2; exit 1;;
esac
: "${IDF_PATH:?Activate the official ESP-IDF v5.4.2 environment first}"
if [ "$(python "$IDF_PATH/tools/idf.py" --version)" != "ESP-IDF v5.4.2" ]; then
    printf '%s\n' "Expected official ESP-IDF v5.4.2" >&2
    exit 1
fi
jobs=${PREFLIGHT_JOBS:-2}
case "$jobs" in ''|*[!0-9]*|0) printf '%s\n' "Invalid PREFLIGHT_JOBS" >&2; exit 1;; esac
mkdir -p "$root/build"
work=$(mktemp -d "$root/build/preflight-idf.XXXXXX")
printf 'Local firmware build directory: %s\n' "$work"
# A fresh private build directory avoids using a developer's sdkconfig. Reuse
# only this new build tree serially to contain disk usage.
umask 077
want_flag() {
    if [ "$2" = y ]; then
        grep -qx "CONFIG_SUMMERLINK_ENABLE_$1=y" "$3"
    else
        if grep -qx "CONFIG_SUMMERLINK_ENABLE_$1=y" "$3"; then return 1; fi
        return 0
    fi
}
for mode in disabled probe direct relay encrypted stadium stadium-relay party; do
    usb=n; lan=n; relay=n; encrypted=n; stadium=n; stadium_relay=n; party=n; stack=6144
    case "$mode" in
        probe) usb=y;;
        direct) usb=y; lan=y;;
        relay) usb=y; lan=y; relay=y;;
        encrypted) usb=y; lan=y; relay=y; encrypted=y; stack=8192;;
        stadium) usb=y; lan=y; stadium=y; stack=8192;;
        stadium-relay) usb=y; lan=y; relay=y; encrypted=y; stadium_relay=y; stack=8192;;
        party) usb=y; lan=y; party=y; stack=8192;;
    esac
    defaults="$work/$mode.defaults"
    config="$work/sdkconfig.$mode"
    sed -e "s/CONFIG_SUMMERLINK_ENABLE_USB_PROBE=n/CONFIG_SUMMERLINK_ENABLE_USB_PROBE=$usb/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_LAN=n/CONFIG_SUMMERLINK_ENABLE_LAN=$lan/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_RELAY=n/CONFIG_SUMMERLINK_ENABLE_RELAY=$relay/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_ENCRYPTED_RELAY=n/CONFIG_SUMMERLINK_ENABLE_ENCRYPTED_RELAY=$encrypted/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_STADIUM_SEMANTIC=n/CONFIG_SUMMERLINK_ENABLE_STADIUM_SEMANTIC=$stadium/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_STADIUM_RELAY=n/CONFIG_SUMMERLINK_ENABLE_STADIUM_RELAY=$stadium_relay/" \
        -e "s/CONFIG_SUMMERLINK_ENABLE_PARTY=n/CONFIG_SUMMERLINK_ENABLE_PARTY=$party/" \
        -e "s/CONFIG_ESP_MAIN_TASK_STACK_SIZE=6144/CONFIG_ESP_MAIN_TASK_STACK_SIZE=$stack/" \
        firmware/esp32s3/sdkconfig.defaults > "$defaults"
    cmake -G Ninja -S firmware/esp32s3 -B "$work/compile" \
        -DIDF_TARGET=esp32s3 -DSDKCONFIG="$config" -DSDKCONFIG_DEFAULTS="$defaults"
    cmake --build "$work/compile" --parallel "$jobs"
    want_flag USB_PROBE "$usb" "$config"
    want_flag LAN "$lan" "$config"
    want_flag RELAY "$relay" "$config"
    want_flag ENCRYPTED_RELAY "$encrypted" "$config"
    want_flag STADIUM_SEMANTIC "$stadium" "$config"
    want_flag STADIUM_RELAY "$stadium_relay" "$config"
    want_flag PARTY "$party" "$config"
    if grep -qx 'CONFIG_ESP_WIFI_NVS_ENABLED=y' "$config"; then
        printf '%s\n' 'Wi-Fi NVS unexpectedly enabled' >&2; exit 1
    fi
    if grep '^CONFIG_SUMMERLINK_' "$config" | grep -qEv '^CONFIG_SUMMERLINK_ENABLE_(USB_PROBE|LAN|RELAY|ENCRYPTED_RELAY|STADIUM_SEMANTIC|STADIUM_RELAY|PARTY)=y$'; then
        printf '%s\n' 'Unexpected SummerLink build-time setting' >&2; exit 1
    fi
    grep -qx "CONFIG_ESP_MAIN_TASK_STACK_SIZE=$stack" "$config"
    if [ "$encrypted" = y ]; then
        grep -qx 'CONFIG_MBEDTLS_GCM_C=y' "$config"
        if [ "$stadium_relay" = y ]; then
            xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_remote_stadium_receive$'
            xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_remote_stadium_semantic$'
            xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_relay_init_stadium_encrypted_private$'
        else
            xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_remote_receive$'
            xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_relay_init_encrypted_private$'
        fi
    else
        if xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_remote_receive$'; then
            printf '%s\n' 'Encrypted game codec linked into an ordinary profile' >&2; exit 1
        fi
    fi
    if [ "$stadium" = y ] || [ "$stadium_relay" = y ]; then
        xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_stadium_bridge_receive$'
        xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_host_take_semantic$'
    else
        if xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_stadium_bridge_receive$'; then
            printf '%s\n' 'Retail semantic codec linked into another profile' >&2; exit 1
        fi
    fi
    if [ "$party" = y ]; then
        grep -qx 'CONFIG_MBEDTLS_GCM_C=y' "$config"
        xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_party_bridge_receive$'
        xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_host_prepare_party$'
        xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_host_queue_party$'
    else
        if xtensa-esp32s3-elf-nm "$work/compile/summerlink.elf" | grep -q ' T sl_party_bridge_receive$'; then
            printf '%s\n' 'PARTY codec linked into another profile' >&2; exit 1
        fi
    fi
    printf '%s: %s bytes; configuration verified\n'  "$mode" "$(wc -c < "$work/compile/summerlink.bin")"
done
printf '%s\n' "All eight firmware configurations built; no binary was flashed. Private-network and physical validation remain separate gates."
