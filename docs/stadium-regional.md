# Encrypted Stadium regional engineering mode

> [!CAUTION]
> Source-only and loopback/private-LAN engineering. Zero physically qualified
> boards; no consumer firmware or active physical retail ROM is distributed.
> The [electrical qualification](hardware.md) gate is mandatory. No public
> listener, port forwarding, cloud deployment or automatic reconnect is
> included.

The first game target is exact canonical Pokémon Stadium US Rev 2, untimed
two-player rental Free Battle. The cartridge exchanges confirmed raw SI
inputs for the menu, then role-owned semantic decisions and forced roster
replacements inside the battle. Native terminal confirmation ensures both
peers observed the same final result before ordinary return.

## Architecture

Both endpoints authenticate using the **separate Stadium SLE1 handshake
and directional traffic key domains**. Menu inputs and semantic heartbeat,
action and terminal records share a monotonic per-direction AEAD record
counter; the nonce never repeats between message types. An authenticated
semantic record is padded inside the existing largest valid SLE1 record.
The opaque regional SLR2 relay therefore keeps its current maximum packet
size, source binding, complementary roles, replay and ingress/rate
checks; it does not receive the game key or inspect moves, roster choices,
state digest or game outcome.

The explicit Stadium owner-provisioned room has an absolute 30-minute
lease, rather than the ordinary encrypted room's two minutes. Neither
authenticated traffic nor heartbeats renew it; the node and both clients
stop at their own finite upper bounds. A failed or expired session needs
fresh authorization and a new room/session. The relay never forwards to a
caller-selected arbitrary destination. SLT2 includes the exact final
decision frontier, so a reordered terminal packet cannot discard the
already-offered final decision or allow a later one.

## Offline reproduction

Activate the official ESP-IDF v5.4.2 build environment. The
[installation guide](getting-started.md#2-build-from-source-no-board-connected)
defines the source-build function; select `build_profile stadium-relay`.
This enables USB_PROBE, LAN, RELAY, ENCRYPTED_RELAY and STADIUM_RELAY,
uses an 8 KiB main-task stack and does not enable the direct Stadium
profile. The UART parser requires the exact selection `STADIUM_RELAY`. The final
official source build produced **854,784 bytes** with 18% app partition
free and linked the typed Stadium AEAD, encrypted-private relay and
semantic bridge symbols. The separate direct and ordinary encrypted
profiles were rebuilt and exclude the regional Stadium codec.
No ordinary encrypted or direct transport fallback is permitted.

With the pinned MIPS compiler, the official Mupen64Plus release and
debugger core, build the local-only Rust regional node and run the
private native acceptance:

```sh
(cd server && cargo build --locked)
STADIUM_RELAY_BINARY="$PWD/server/target/debug/summerlink-directory" \
  sh scripts/test-stadium-retail-runtime.sh /private/path/original.z64
# Optional: set STADIUM_SIX=1 for a full six-rental acceptance.
```

The script creates separate owner-private role files and fresh game/role
secrets, starts only a loopback regional service, and tears it down
after each independent battle/outage run. No protected game assets,
patched ROM or key enters Git. The deterministic portable process test
uses two separate real C endpoints with the same bridge as firmware;
OpenSSL and official Mbed TLS interoperate across the actual Rust relay.

## Future reviewed private regional bench (not a consumer activation)

Prefer the [one-command private Stadium room preparation and verification](../server/pair.md#prepare-a-private-stadium-room-in-one-command)
helper. It produces the reviewed node's owner-private room config and the
two complementary player UART streams in a fresh directory, with separate
role admission keys and an independent game key. No network, serial or
START action is performed, and the readiness receipt is not hardware or
live service approval.

A reviewed owner may configure an encrypted-only private regional node
using the existing [SLR2 private interface policy](encrypted-private-first-run.md).
The private room file must be mode 0600 and contains an explicit
`stadium` row (placeholders only):

```text
stadium ROOM SESSION_HEX_16 ROLE0_KEY_HEX_64 ROLE1_KEY_HEX_64
```

The associated private owner-local role records use the separate SLB3 label:

```text
SLB3 credentials ROOM SESSION_HEX_16 PRIVATE_IP:PORT 0 ROLE0_KEY_HEX_64
SLB3 credentials ROOM SESSION_HEX_16 PRIVATE_IP:PORT 1 ROLE1_KEY_HEX_64
```

The [paired provisioning helper](../server/pair.md) accepts only matching
SLB3 roles and emits owner-private STADIUM_RELAY field streams with a fresh
independent game key. It never emits START. The room must be created on
an explicitly reviewed encrypted-only interface, never wildcard/public.
Ordinary SLB2 encrypted and SLB1 direct records cannot substitute for
SLB3. Source-only local tests require no physical network interface or
cartridge.

The optional [authenticated owner-private discovery](../server/discovery.md#authenticated-owner-private-stadium-discovery-sld2)
now lists pre-enrolled Stadium services and measures reachability at their
observed endpoints. It may prepare a local room bundle for an explicitly
selected live Stadium node on a verified private interface. The operator
still loads the generated room config separately. The directory never
lists rooms, credentials, game availability or player counts, and the
ordinary local broker remains separate. Public discovery/admission and
Internet operation still require reviewed identities, invitation/key
distribution, NAT/abuse policy, independent security review and physical
tests.

For subsequent matches, use the
[explicit owner-private rematch flow](../server/pair.md#prepare-a-fresh-rematch-after-retirement)
after retiring the old service and both peers. The operator must perform
a fresh game reset, launch the service with only new room credentials,
and retain the manual START gate. No live-room revocation or automatic
game resume occurs.

## Verified evidence

A native one-rental acceptance additionally suppressed every outbound raw
window at the actual final controller poll 1,813, then omitted the first
three frozen-tail retries. Both original game processes completed normally
with 1,814 confirmed menu polls, four decisions, eight original commits,
1,819 native application acknowledgements per role, 0/126 final HP and
winner 2. Their semantic digest `4e2d00849b99c4f5` and authoritative clock
digest `87cf1b4a3c171d4d` matched. The fast peer made eight frozen-window
retry attempts; the other made none. This is a local emulator/virtual
SC64 acceptance, not a physical benchmark.

The regional final-menu race regression exercises the real Rust relay and
portable native fixture from separate processes in both pacing directions.
With the final raw window suppressed and three subsequent retries omitted,
its slower peer completed the last raw poll in roughly 62 ms rather than
hitting the prior five-second timeout. The fast peer retained at most one
immutable window, sent fresh encrypted retries, then stopped once the
matching authenticated phase arrived. Afterward both agreed on the same
semantic choice without accepting a new raw input. See the
[phase barrier and retry budget](stadium-bridge.md#closing-the-menu-frontier-without-dropping-its-last-input).

Four independent real encrypted loopback regional sessions each completed
32 semantic decisions and mutual terminal confirmation despite deliberate
loss, corrupted GCM tags and replayed ciphertext. A deterministic regression
specifically reproduces END overtaking the final action acknowledgement.
The typed AEAD tests verify that ordinary SLE1 and Stadium handshake domains
cannot establish one another, canonical encrypted padding, shared
menu/semantic nonce counters, fresh-transcript replay rejection and
counter exhaustion.

Two actual native independent Pokémon Stadium emulators also completed a
normal rental match through the Rust encrypted regional service: 1,814
confirmed menu polls, 2,331 independent battle polls, four semantic
decisions and eight original commit calls per peer. Both observed
126/126 → 0/126 HP and winner 2, semantic digest `ddb956bd4eae4a1d`,
authoritative clock digest `b9708aeceac4e0d0` and outcome
`3245e94347355f32`. The fixture omitted 245 semantic and 20 terminal
datagrams across both roles; the native application acknowledgement
count was 1,819 each, including terminal confirmation. Both returned
normally without input, clock or transport errors.

A second native acceptance completed a full six-rental battle through the
same encrypted regional node. Both independent emulators executed all 37
semantic decisions, 74 original commit calls, 28 turns and 50 battle
processing calls. Ten distinct KOs and five/four replacements led from
126/126 to 0/122 HP, winner 2. The semantic digest
`14d708c3ff3c3178` and authoritative clock digest `f3c9ebdaa20b38e6`
matched, despite separate local battle poll counts of 17,591 and 17,608.
The fixture deliberately omitted 1,787 semantic datagrams; both roles
received 2,994 native acknowledgement events, including terminal
confirmation, and returned normally with no input, clock or transport
errors. The two emulator logs covered 659 seconds of wall time, exceeding
the ordinary 120-second encrypted-room lease. This validates the explicit
Stadium lease in the local fixture, not a real console latency benchmark.

The native encrypted outage fixture also stopped both roles after 32
confirmed menu polls: poll 33 was withheld and neither role consumed an
unconfirmed controller sample. The native role-file parser rejects
noncanonical hexadecimal session and authentication key fields before
creating its socket.

Physical/private-NIC behavior, electrical safety, real PI/FTDI timing,
interaction by two human players and secure public Internet deployment
remain unverified; no source build constitutes physical qualification.
