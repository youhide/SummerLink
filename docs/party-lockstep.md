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

The portable C state module provides an original cartridge-side integration
starting point, independent of any commercial ROM. The next integration
requires a separately reviewed four-port USB/SC64 envelope, native firmware
provisioning/authentication for the profile, and an actual original
homebrew adapter tested in an emulator. The current ESP-IDF firmware
continues to expose only its existing two-player profiles; the electrical,
manual START, physical/private-NIC and public service gates remain
unchanged. Every commercial game needs its own validated adapter;
Nintendo 64's four controller ports alone do not guarantee that an
arbitrary game can synchronize four distinct online machines.
