# Local room creation and invitations

This workflow replaces hand-editing per-player credential files for every local test. A regional node can generate an ephemeral two-player room and a single-use invitation through a private mailbox on the local Linux machine. No usernames, player lists, cloud accounts or public matchmaking are introduced.

```text
  owner-local create-room                owner-local join-room
            |                                      |
    private host credential             separate invite file
            |                                      |
            +---- private broker mailbox ----------+
                          |
                regional service (UDP)
                   /              \
              role 0              role 1
             existing SLR1 admission and SLN3 game traffic
```

The directory only discovers nodes; it does not see room creation, invites, role keys, game authentication keys or participants. Role credentials authorize admission to this regional node; the game's independent SLN3 authentication key must still be established between the cooperating peers separately. Generated credentials are consumed by the [Linux reference adapter](client.md) using the existing SLR1 admission protocol, not by the ESP32 firmware yet.

## Reproduce locally

Build in `server/` with `cargo build --locked`. Use private files in a dedicated directory on a local disk. The mailbox requires owner-only directory access; other users, including remote players, cannot access it. Each process using it is trusted as the same operating-system owner.

```sh
umask 077
mkdir -p "$HOME/.summerlink-local"
# Choose a fresh mailbox directory for each service run.
mkdir "$HOME/.summerlink-local/mailbox"
touch "$HOME/.summerlink-local/empty-rooms.local"
```

Run the built binary (replace the executable path as appropriate):

```sh
summerlink-directory region-local 127.0.0.1:46001 \
  "$HOME/.summerlink-local/empty-rooms.local" \
  "$HOME/.summerlink-local/mailbox"
```

In a second terminal, create and join a room. Choose new output filenames for every invocation; existing files are never overwritten.

```sh
summerlink-directory create-room "$HOME/.summerlink-local/mailbox" \
  "$HOME/.summerlink-local/host.local" "$HOME/.summerlink-local/invite.local"
summerlink-directory join-room "$HOME/.summerlink-local/mailbox" \
  "$HOME/.summerlink-local/invite.local" "$HOME/.summerlink-local/guest.local"
```

The client stages complete synced private files before publishing final names, refuses existing outputs before allocating or consuming an invitation, and never prints their secrets. An abruptly interrupted client can leave a private staging file or a lone complete output; use the credentials only after a successful command, never reuse an uncertain invitation. The host and guest credential files contain `SLB1 credentials ROOM SESSION ENDPOINT ROLE ROLE_KEY`; the separate invite file contains only `ROOM INVITE_TOKEN`. Do not share the host or guest role-key file with anyone else. The invitation must be kept private; it permits exactly one guest claim and is invalid after consumption or 60 seconds. The room expires 120 seconds after creation, not after the join. For the optional firmware mode, the [paired provisioning helper](pair.md) can construct the two UART field streams with a fresh independent game key. A new room has a fresh game session identifier but does not generate a game HMAC key.

A local regional node may also take the optional catalog arguments after the mailbox path: `CATALOG:PORT NODE_ID PRIVATE_NODE_KEY`. Static rooms are supported in the normal configuration file; an empty private file is accepted for dynamic-only mode.

## Safety and bounded state

| Resource | Bound |
|---|---|
| Combined static and dynamic rooms | 16 |
| Local pending requests | 8 owner-private mailbox slots |
| Request/response | 128 / 384 bytes |
| Client wait | 2 seconds; no automatic retries |
| Invitation | Independent random 256-bit capability; 60 seconds; one successful join |
| Role credentials | Independent random 256-bit keys; 120-second absolute room lifetime |
| Regional UDP admission | Existing fresh five-second challenge, authenticated bound endpoint, replay and rate limits |

Random material comes from the local operating system. The broker holds an HMAC verification tag for pending invite secrets; a successful join consumes the entry before returning the guest credential. Wrong tokens, duplicate claims, degenerate or duplicate key material, malformed requests and an exhausted room limit fail without issuing credentials. An expired room is reclaimed when provisioning a new room. No public listing, unauthenticated UDP create command, game-key minting or arbitrary relay destination is added.

The mailbox directory and files are owner-private, using mode 0700 and 0600 respectively. The mailbox uses eight known slots, atomic file publication, per-request random identifiers and one request consumption; the regional process never waits on a client or scans arbitrary filenames. This is an operating-system access-control boundary, **not** a remote authentication protocol. Processes running as the same account, privileged administrators, and untrusted local filesystems are outside its threat model.

A timeout or output-file failure can leave a newly created room or spent invitation until expiry; the client must not assume it can retry the same invitation. Create a new room when state is uncertain. A crashed client can occupy a mailbox slot; a stopped process may leave the service marker. Start a fresh private mailbox directory after confirming the old regional process has stopped. Do not delete or reuse an active mailbox. The room and invite lifetimes are bounded regardless of those local files. Remove old credential/invite files privately when finished.

## Validation

```sh
cargo test --locked --test broker
cargo test --locked --test broker_process
```

The state suite checks distinct role credentials, correct invite verification, one-time consumption, failed entropy, duplicate entropy, wrong role authentication, the room cap and expiration/reclamation. The process suite launches the actual regional service and separate CLI processes, exhausts the eight mailbox slots safely, checks existing-output protection and interrupted-write publication safety, races two guest joins (exactly one can win), confirms private file modes and no printed credentials, admits both generated roles over UDP, and confirms that a UDP create request is silently rejected.

No device is required. The firmware has a compile-tested optional regional transport, but physical interoperability remains pending; the [private-LAN listener](private-lan.md) can issue credentials containing its explicitly verified endpoint. Public room creation would require a separately reviewed authenticated encrypted control channel, account/operator policy, authorization, abuse limits, and client integration. This implementation deliberately does not expose it.
