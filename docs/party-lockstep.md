# Two to four independently owned controller ports

SummerLink's new SLP1 foundation separates **participant identity** from the
four physical Nintendo 64 controller ports. A participant owns exactly one
explicit port (0–3, corresponding to console ports 1–4); two, three or four
participants can occupy any distinct ports. Unoccupied ports are neutral.
A game adapter must map its own input/polling semantics to these ports,
and verify deterministic state progression before it can claim support.

The existing verified Pokémon Stadium rental-battle adapter remains a
two-participant semantic protocol. SLP1 is not a compatible wire extension
to SLN3, SLE1/SLR2 or the Stadium semantic path. It does not activate or
modify that adapter's firmware or hardware paths.

```text
  role 0 / port 2 ─┐
  role 1 / port 0 ─┼── authenticated trusted room coordinator
  role 2 / port 3 ─┤       one immutable bundle per logical tick
  role 3 / port 1 ─┘       [port 0 | port 1 | port 2 | port 3]
                              ↓ return only complete vector
                     every peer consumes all four ports once
                              ↓ all role acknowledgements
                     next tick (or mutually confirmed terminal)
```

## Owner-local protocol and bounds

The separate `summerlink-party` executable is a loopback-only engineering
fixture. The coordinator is an explicitly trusted room authority: it knows
each distinct 256-bit role key, maps a sender's exact UDP endpoint to its
role and port, authenticates every message, and signs outgoing bundles
separately for each receiver. A compromised participant cannot use its own
key to forge a different participant's messages to the coordinator or
authenticate a coordinator message to another participant. A compromised
coordinator **can** equivocate; this architecture intentionally does not
claim decentralization, zero trust or end-to-end privacy against the host.
HMAC-SHA256 authenticates traffic; the fixture does not encrypt it.

Every SLP1 message binds its kind, session, role, tick and active-port
mask. A session is nonzero, limited to 3,600 ticks, and must use new
cryptographically generated identity/key material after a stop or restart.
The independent owner-local configuration maps each participant role to a
unique port, source endpoint and varied key. There is no open registration,
automatic role reassignment or fallback to another protocol. There is
no public listener, hardware command, firmware activation or START path.

- Each peer offers a single immutable input for its owned port and tick.
- The coordinator has four input slots and one in-flight tick. No
  partial vector is ever returned. Duplicate equal inputs are idempotent;
  a conflicting current input terminates the coordinator without
  releasing further ticks. Future, stale, wrong-role, wrong-session,
  tampered and unexpected-source traffic is rejected. Unknown ports
  cannot be controlled by another role.
- Once all occupied slots arrive, the coordinator repeatedly returns
  the same 16-byte, port-ordered vector to each role. Inactive slots
  are four zero bytes. The peer checks its own input, consumes exactly
  once, and sends an authenticated acknowledgement of the exact vector.
- Only after all roles acknowledge that vector may a new tick be
  published. Peers can prepare the next local input, but it is not
  consumed until the next complete bundle. A full acknowledgement
  frontier on the last tick causes the coordinator to send the signed
  terminal receipt for a bounded grace interval; the peer accepts it
  only after its own last complete vector. A lost terminal receipt
  beyond this interval can leave a peer uncertain; no resume is allowed.
- A five-second absolute progress deadline bounds each input/ack phase
  and each peer's local wait. Duplicates and irrelevant packets do not
  renew it. Fixed 256-byte maximum datagram, bounded 25 ms retransmission
  interval and source/role filters avoid unbounded allocation. Room
  setup is a private file, not a network-supplied packet. There is no
  public abuse-control or congestion-control claim.

This conservative one-tick barrier deliberately favors correctness over
prediction and rollback. It is not a latency benchmark for fast-action
four-player retail games; a future pipelined design must preserve the
same complete-vector, input-ownership and confirmation invariants.

## Reproduce the independent process acceptance

Run the complete offline acceptance from the repository root:

```sh
cargo test --manifest-path server/Cargo.toml --locked --test party --test party_process -- --nocapture
```

The test starts one local coordinator and actual independent peers (four,
three, and two in separate sessions), with deliberately permuted and
sparse role-to-port assignments. A separate UDP proxy per peer introduces
loss, reordering and duplication bidirectionally. Each session completes
32 logical ticks. All peers validate the actual input vector, compute
identical deterministic states (position and point counter per occupied
port) and a SHA-256 history digest. An independently written portable C
consumer in `src/party_game.c` matches the final serialized state, including
neutral inactive ports, and rejects duplicate ticks and unowned port values
without mutating the published state. The C module compiles as a
freestanding big-endian MIPS III/O32 object targeting VR4300 with GNU GCC
14.2.0; this is **not** a bootable N64 image or a hardware execution test.

## Original N64 homebrew and virtual SummerCart64 acceptance

The original [four-controller demo](../examples/n64-party-demo/main.c)
has two explicit **emulator-only** source build modes:

- `PARTY_SELFTEST=1`: autonomous synthetic native input vectors; no
  cartridge USB access. Each of four independently booted original role ROMs
  produced the same 28-byte native state after 32 ticks.
- `PARTY_GOPHER_USB=1`: requires an explicitly agreed fresh session; the
  original game sends its local controller-port sample through the emulator's
  virtual SummerCart64, consumes only a complete vector, and returns its
  actual C game state before the SLP1 peer sends the network ACK.
  The 48-byte SLP4 virtual envelope binds the session, port, mask, logical
  tick, message kind and canonical padding. It is a separate virtual
  cartridge profile, not a substitute for an authenticated network layer.

The [Gopher64 v1.2.8](https://github.com/gopher64/gopher64/releases/tag/v1.2.8)
official unmodified Linux emulator provides a virtual SC64 USB development
stream through `GOPHER64_USB_BIND` (see its
[official transport implementation](https://github.com/gopher64/gopher64/blob/v1.2.8/src/ui/usb.rs)).
The fixture generates fresh isolated configs, explicitly enables virtual USB,
binds each emulated adapter to its own **loopback** TCP endpoint, and never
uses a device or an externally exposed listener. Four independent original
N64 ROM processes connect via those virtual adapters to four independent
authenticated SLP1 UDP peers and a trusted loopback coordinator. A separate
fault proxy per peer injects loss, duplication and reordering. The game
provides deterministic synthetic controller samples, not human input.

A verified run delivered 32 actual native C state receipts from each of four
N64 CPUs (128 total), with role-to-port mapping 2,0,3,1. All four emulator
ISViewer terminal traces and the independent Rust peers agreed:
```text
native state: 00000020026603fb000a03e50078000b00c300f5000b01a100d1000a
history digest: b1890fe42f5cf1e5499a756355073986514ec249163f9c879a536a4b9908fbfc
UDP drops: 129; duplicates: 229; reordered: 181
```
Fault totals depend on process scheduling. A separate portable C receipt
fixture corrupts one role's second native state receipt and proves the host
cannot finish the room; a receipt must match before an authenticated network
ACK is emitted.

To reproduce with the pinned official libdragon SDK/source commit
[`e356bf3f56f7afbf7e5246329562f145965cfdfc`](https://github.com/DragonMinded/libdragon/tree/e356bf3f56f7afbf7e5246329562f145965cfdfc)
and its MIPS64 GCC 16.2.0 package (SHA-256
`fac8e6572493a66468b7d45df41b042f90b1a630ec96aa218bd5fb1f320a0a4d`),
activate `N64_INST` and point `GOPHER64` at the exact official Linux binary
(the script verifies its release SHA-256). A Linux SDL offscreen backend and
software Vulkan implementation are sufficient; no display or physical device
is required. Then run:

```sh
N64_INST=/path/to/libdragon GOPHER64=/path/to/gopher64 \
  sh scripts/test-party-gopher.sh /private/path/new-party-run
cargo test --manifest-path server/Cargo.toml --locked --test party_native_process
```

All generated ROMs, local role credentials and logs remain in the private run
directory. Never distribute or flash these explicit virtual diagnostic ROMs.
The current Mupen64Plus 2.6.0/current core boot path was not accepted; upstream
[issue #1185](https://github.com/mupen64plus/mupen64plus-core/issues/1185)
documents newer libdragon IPL3 boot failures. The successful execution used
Gopher64 and libdragon's upstream open-source IPL3, not a Nintendo boot image
or any commercial game.

**Remaining product gates:** the current ESP-IDF firmware still exposes only
existing two-player profiles; the virtual bridge does not qualify physical
PI/USB/SC64 behavior. Four-party device-side encrypted transport and separate
owner provisioning, physical cartridge compatibility, human game pacing and
board/electrical verification are distinct gates. No public deployment or
hardware activation is implemented here. Every commercial game needs its
own verified adapter; the number of original controller ports alone does
not establish deterministic four-player retail compatibility.

## SLP2 encrypted owner-private room

SLP2 is a **separate, explicit encrypted** network profile for the
same immutable four-port barrier. It does not silently accept SLP1
configuration or plaintext game packets. Each owner-enrolled role shares
its own independent 256-bit secret with the trusted coordinator, and the
coordinator accepts traffic only from that role's exact assigned endpoint.
The coordinator sees the game's input vectors; this is not confidentiality
against the coordinator, decentralized play, or a public service.

The role and coordinator each generate a fresh 128-bit nonce from the
operating system's cryptographic random source. Role-specific HMAC-SHA256
hello/challenge/proof/ready messages bind the session, role and both
nonces. Directional AES-256-GCM keys are independently derived with
domain separation from that transcript using HMAC-SHA256. The
[RustCrypto AES-GCM implementation](https://crates.io/crates/aes-gcm)
is pinned by Cargo.lock. The profile does not implement its own AES/GCM.
Each encryption consumes a new sequence number, including retransmissions;
direction, role, session, sequence and length are authenticated associated
data. The receiver checks a bounded 64-record replay window, and marks a
record only after successful AEAD verification. The original SLP1 HMAC
and full-vector barrier remain inside the encrypted record. Replays,
forged future counters, wrong direction/role/session, tampered tags and
the retired transcript cannot release an input; no mid-session key reset
or re-entry exists. Independent fresh nonces also separate accidental
repetition of an old identity/key, but operators must still generate
a fresh room session and all role keys after every restart.

The explicit commands `host-encrypted` and `peer-encrypted` retain
loopback-only binding. For an independently reviewed trusted private
interface, `host-encrypted-lan PRIVATE_IP:PORT INTERFACE PRIVATE_ROOM_FILE`
and `peer-encrypted-lan LOCAL_IP:PORT INTERFACE REGIONAL_IP:PORT PRIVATE_ROLE_FILE`
require an exact assigned active RFC1918 interface address, a directly
connected route and same-subnet unicast endpoints. Wildcard, public,
local-host, broadcast/network, mismatched interface and invalid prefix
are rejected. Interface verification is refreshed during the session;
a changed or stale result stops the process. The single-room bound
coordinator does not accept registration, arbitrary destinations,
public forwarding, NAT traversal, or player impersonation. Prepare
owner-private mode-0600 configuration files with header `SLP2` and
fresh independent keys, for example the same field layouts as the
local `SLP1` fixture, version changed explicitly. No key belongs in
arguments, logs, game ROMs, Git or the public directory.

For the actual original four-N64 virtual acceptance use:

```sh
PARTY_ENCRYPTED=1 N64_INST=/path/to/libdragon GOPHER64=/path/to/gopher64 \\
  sh scripts/test-party-gopher.sh /private/path/new-encrypted-party-run
cargo test --manifest-path server/Cargo.toml --locked --test party_secure --test party_process
```

An actual four independent original N64 CPU run completed all 128 native
receipts and confirmed terminal results through encrypted SLP2,
the virtual SC64 transport and independent UDP processes. It reproduced
the same native state and history digest as SLP1 despite 127 packet drops,
219 duplicates and 177 reordered deliveries. Portable tests additionally
exercise forged ciphertext and reject old handshake/session/role records
without consuming a fresh receive counter. No physical private NIC was
available in the test environment: the real process tests remain
loopback, and private subnet/bind checking is synthetic. A device-side
SLP2 implementation, ESP-IDF integration and validated physical SC64
envelope are still required before the four-player hardware profile can
be enabled. Global community matchmaking/relay deployment and independent
security review remain separate gates.

### Portable embedded client codec

The source-only `src/party_secure.c` implements the SLP2 client wire
codec independently of Rust using the existing vetted OpenSSL EVP and
official Mbed TLS HMAC/AES-GCM interfaces. It accepts no legacy protocol,
holds one independent fresh role transcript, clears the local C key
material on explicit teardown, authenticates the complete record header,
and marks only verified records in its 64-entry replay window. Socket
binding, CSPRNG provisioning, room lifetime and progress deadlines remain
the caller's responsibility; this is not a physical activation path.

```sh
cargo test --manifest-path server/Cargo.toml --locked --test party_secure_c_process -- --nocapture
```

With the official Mbed TLS include and libmbedcrypto paths from
[preflight](readiness.md), the real separate-process test runs two
OpenSSL C roles and two Mbed TLS C roles through the Rust SLP2
coordinator. All four portable game states agree after 32 complete ticks
while the network proxy drops, duplicates, reorders and forges
ciphertext tags. The C client rejects replayed and invalid records without
advancing game state. The C codec and its game consumer also cross-compile
to ESP32-S3 object code with official Espressif GCC 14.2.0; this is not a
linked ESP-IDF firmware, a physical network test or a device qualification.
A separately gated ESP-IDF SLP4 mailbox/provisioning/transport profile still
needs integration. No existing two-player firmware profile changes.
