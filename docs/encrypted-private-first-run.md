# Encrypted private-LAN engineering first run

> [!CAUTION]
> **No board/cartridge configuration is physically qualified.** This is a staged engineering validation plan, not a consumer installation guide. Incorrect power routing can damage equipment. Stop at offline compilation until the exact [hardware qualification and release gate](hardware.md#compatibility-and-release-gate) has been satisfied. No USB, VBUS, board or console operation has been tested.

The optional encrypted firmware profile connects two cooperating bridges to one explicitly reviewed private SLR2 regional endpoint. Games still execute locally. SLE1 protects controller input end to end with independently provisioned game keys; the regional relay sees only authenticated outer routing records, handshake controls and ciphertext. It does not receive the game key. No public listener, cloud service, Internet/NAT forwarding or automatic fallback is provided.

## Offline preparation

Run the [seven-profile source preflight](readiness.md) and compile the encrypted profile using [build_profile encrypted](getting-started.md#2-build-from-source-no-board-connected). The profile explicitly enables USB_PROBE, LAN, RELAY and ENCRYPTED_RELAY, uses an 8192-byte main-task stack allowance and links the official Mbed TLS GCM provider and SLE1 codec. It refuses compilation if the stack allowance is smaller; actual stack high-water and hardware timing are not measured. Ordinary non-encrypted profiles do not link SLE1. The distinct [Stadium regional profile](stadium-regional.md) uses separate encrypted key domains and typed records; neither profile falls back to the other. Default firmware still disables USB/LAN/relay/encrypted relay.

Prepare a reviewed private Linux service host with an exact IPv4 address and interface. Both bridges and service must be distinct unicast addresses on the same wholly RFC1918 subnet. The `region-encrypted-lan` command checks the assigned address, directly connected link route and interface health, requires source addresses from that same subnet, and stops when the interface cannot be verified. There is no public binding, broker or discovery on that listener. This is policy-tested using synthetic interface records; actual private-NIC routing is not verified in the isolated development environment.

## Prepare fresh owner-local room and credentials

Before starting a regional process, prepare both original homebrew roles and the two private UART streams. Use a private local Bash terminal with capture, history of entered secrets and tracing disabled. The static room lifetime is only 120 seconds and starts when the regional service starts. Never reuse an expired room.

```bash
(
    set -eu
    set +x
    umask 077
    set -o noclobber
    d="$HOME/.summerlink-local/encrypted-room"
    mkdir -p "$HOME/.summerlink-local"
    mkdir "$d"
    read -r -p "Reviewed private regional IPv4:port: " endpoint
    room="enc-$(openssl rand -hex 4)"
    session="$(openssl rand -hex 8)"
    test "$session" != 0000000000000000
    role0="$(openssl rand -hex 32)"
    role1="$(openssl rand -hex 32)"
    printf "encrypted %s %s %s %s\n" "$room" "$session" "$role0" "$role1" > "$d/rooms.local"
    printf "SLB2 credentials %s %s %s 0 %s\n" "$room" "$session" "$endpoint" "$role0" > "$d/role0.local"
    printf "SLB2 credentials %s %s %s 1 %s\n" "$room" "$session" "$endpoint" "$role1" > "$d/role1.local"
    printf "%s\n" "$session" > "$d/session-id.local"
    unset role0 role1
)
```

Use a new directory if an old one exists; do not overwrite or reuse its contents. The service receives only `rooms.local`; the two role records are for owner-local provisioning. The game key is generated separately by the paired helper below, not copied from a regional key. Static role records must match mode (SLB2), room, session, endpoint and complementary roles. The helper rejects mixed SLB1/SLB2, duplicate role keys and invalid private endpoints. See [private paired provisioning](../server/pair.md). Prepare `wifi0.local` and `wifi1.local` as that guide describes (three LF-delimited fields; SSID, WPA2 passphrase, local UDP port), with mode 0600. No real keys or network fields belong in the repository.

```bash
d="$HOME/.summerlink-local/encrypted-room"
cargo run --manifest-path server/Cargo.toml --locked -- provision-pair \
  "$d/role0.local" "$d/role1.local" "$d/wifi0.local" "$d/wifi1.local" \
  "$d/uart0.local" "$d/uart1.local"
session="$(cat "$d/session-id.local")"
sh scripts/build-homebrew-pair.sh "$session" build/install-encrypted-homebrew
```

Use the generated files only after successful completion; do not send them to a server or log output. Each private UART stream begins `RELAY_ENCRYPTED`, contains the fresh common game key and distinct role key, and stops before START. The encrypted-only firmware refuses DIRECT and RELAY, and the old firmware does not accept RELAY_ENCRYPTED. The original game image stays unchanged except for matching role and session, because the bridge terminates the network encryption.

## Future supervised bench sequence

Only after independent electrical qualification and a successful read-only probe on both bridges, use the already verified physical procedures in [first run](getting-started.md). Flash the encrypted profile with the cartridge disconnected; load the matching original role images via the normal cartridge menu. Prepare UART prompts before starting the regional room. No hardware action is automated.

From the Linux repository root, with a reviewed private regional endpoint and its exact interface supplied by the engineer:

```sh
cargo run --manifest-path server/Cargo.toml --locked -- region-encrypted-lan "$REGIONAL_ENDPOINT" "$REGIONAL_INTERFACE" "$d/rooms.local"
```

The command is for the reviewed engineering LAN only: no port forwarding, wildcard bind, extra network service or public interface. Local source tests do not establish real-NIC reachability. `region-encrypted` and `relay-peer-encrypted` remain loopback fixture commands; the private service has no automatic discovery or broker.

On each bridge, enter the corresponding generated fields in a private UART terminal, never auto-send START. The private endpoint is validated again after DHCP and bound to the exact assigned station address. The C SLR2 peer hint is required to name a separate unicast peer on the same reviewed subnet, never the local address or regional service; it is not used as a new socket destination. Confirm power conditions, role and session on both consoles. Manually type START only when authorized. Expected source-defined messages include `Waiting for authenticated encrypted regional admission` and `Authenticated encrypted peer confirmed; cooperative input armed`. The USB identity gate, 20-second probe deadline and logical stop behavior remain unchanged.

On any power fault, unexpected identity, DHCP or mask change, timeout, authentication failure or stopped session, use the existing local abort and independently reviewed physical power-off procedure. Never replay or silently switch to SLR1. A fresh room/session and independently generated credentials are required for another run.

## What has actually been tested

The native private source and peer-hint policies, encrypted-only UART parser, mixed-mode role rejection and real generated private UART streams have portable regressions. The generated game/role keys initialize the actual C private SLR2 and SLE1 endpoints; mutual authentication and tampered/replayed input rejection pass. Separate real Linux loopback peers interoperate through the Rust SLR2 relay using OpenSSL and the official Mbed TLS implementation. The official encrypted ESP32-S3 firmware cross-build is 844,576 bytes (19% app partition free) and links private SLR2 and SLE1/Mbed TLS GCM. All four ordinary profiles also cross-build, with no SLE1 receive symbol. No firmware has been flashed or physically executed; private NIC use, electrical behavior, actual cartridge/console operation, stack/timing and network resilience on hardware remain gates.

Public Internet use remains blocked by secure remote invitation/key distribution, relay identity and discovery trust, NAT/transport/abuse policy, independent security review and physical qualification. The private encrypted profile is not a consumer release.
