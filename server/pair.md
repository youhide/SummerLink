# Paired private firmware provisioning

There are two owner-local helpers: `provision-direct-pair` for serverless Direct firmware, and `provision-pair` for optional RELAY or RELAY_ENCRYPTED mode. Neither sends START or connects to hardware.

## Direct LAN without a server

Use the original homebrew pair's fresh 16-digit nonzero session ID (see [first run](../docs/getting-started.md#5-prepare-the-first-original-homebrew-game)). The same identifier is passed to this helper. It is not an authentication secret.

Prepare two owner-private files in an owner-only directory: four LF-delimited lines per player, in this order: SSID, WPA2 passphrase, local UDP port (blank for 42464), and the bridge's own verified private IPv4 address. The addresses must be distinct; actual assigned addresses and the wholly private directly connected prefix are checked by firmware at runtime. The helper cannot verify DHCP or the physical interface offline. Use the private terminal entry and permission guidance below; append the local IPv4 as the fourth line before saving, never print or log the passphrase.

From the repository root (Bash, after setting `direct_dir` as in the first-run guide):

```sh
session="$(cat "$direct_dir/session-id.local")"
cargo run --manifest-path server/Cargo.toml --locked -- provision-direct-pair \
  "$session" "$direct_dir/direct0.local" "$direct_dir/direct1.local" \
  "$direct_dir/uart0.local" "$direct_dir/uart1.local"
```

The command creates a fresh shared 256-bit game HMAC key and complementary eight-line UART streams for Direct-only firmware: SSID, passphrase, **other** player's private IPv4, local UDP port, other player's UDP port, role (0 or 1), session ID and game key. It refuses existing output files, stages complete private mode-0600 streams before publishing and prints no credentials. Use both only after a successful command. Do not use these streams with a relay-enabled firmware unless its DIRECT mode has already been selected manually. No serial access, START, role admission, server, networking or hardware action is performed. The two files are sensitive credentials; follow the same private handling and discard rules below.

## Regional relay

The `provision-pair` helper turns two matching regional room credentials into two private UART input files for the optional ESP32-S3 RELAY or encrypted-only RELAY_ENCRYPTED mode. It requires matching SLB1 or matching SLB2 records, respectively, and rejects mixing versions. It creates a fresh 256-bit game HMAC secret shared by the pair, independently of their two regional role keys. No network, serial port, hardware, server request or cloud service is accessed by the helper.

## Prepare input files

For SLB1 use the [private-LAN regional listener](private-lan.md) and owner-local [room creation and join workflow](rooms.md). For SLB2 use the static owner-local records in the [encrypted private engineering path](../docs/encrypted-private-first-run.md); no encrypted broker or invitation service is available. The helper accepts one role 0 and one role 1 record in either order, but requires exactly the same room identifier, game session and private regional address/port. It rejects duplicated roles/keys, invalid or non-private endpoints, malformed records and degenerate keys.

Prepare two owner-private Wi-Fi input files in advance, one for each player. Each has exactly three LF-delimited lines:

1. SSID (1–32 UTF-8 bytes, without control characters).
2. WPA2 passphrase (8–63 printable ASCII bytes).
3. Local UDP port (1024–65535; an empty third line uses 42464).

For an empty port, terminate both the passphrase line and the blank third line with LF. The players can use the same Wi-Fi network file if appropriate, or separate files. Neither file is sent to the regional service.

Use an owner-only directory and files with no group/other access. For example, in a private local **Bash** terminal, the following only reads values from stdin, does not echo the passphrase, and uses the shell's builtin `printf`:

```sh
set +x
umask 077
set -o noclobber
mkdir -p "$HOME/.summerlink-local"
read -r -p 'SSID: ' ssid
read -r -s -p 'WPA2 passphrase: ' passphrase
printf '\n'
read -r -p 'Local UDP port [42464]: ' port
printf '%s\n%s\n%s\n' "$ssid" "$passphrase" "$port" > "$HOME/.summerlink-local/wifi0.local"
unset ssid passphrase port
```

Repeat with `wifi1.local` if the second player has different settings. Do not type secrets directly into shell commands, enable tracing/capture, or put either file in a repository.

## Create the pair

With two fresh joined role files, run the built server binary with paths only. Output 0 always corresponds to player 0, and output 1 to player 1, independent of role-input order.

```sh
summerlink-directory provision-pair \
  "$HOME/.summerlink-local/host.local" \
  "$HOME/.summerlink-local/guest.local" \
  "$HOME/.summerlink-local/wifi0.local" \
  "$HOME/.summerlink-local/wifi1.local" \
  "$HOME/.summerlink-local/uart0.local" \
  "$HOME/.summerlink-local/uart1.local"
```

For the same Wi-Fi settings, provide `wifi0.local` as both Wi-Fi input paths. The command reads only private regular files, rejects symbolic-link inputs, requires owner-private output directories, and creates new mode-0600 output files. It refuses existing files rather than replacing them. No keys, SSIDs, passwords or output contents are printed. Both streams are fully written and synced to owner-private staging files before either final filename is published. A normal failure removes anything newly published by the command. An abrupt process termination can leave a private staging file or one complete output, never a truncated published stream. Use the files only after a successful command and confirm both exist; discard an interrupted pair and create a fresh room.

Each output contains exactly 11 lines in firmware prompt order: RELAY (SLB1) or RELAY_ENCRYPTED (SLB2), SSID, passphrase, private regional IPv4, local port, regional port, role, game session, independent shared game key, room ID and that player's regional role key. The helper never appends START. Both cooperating N64 games still need the matching session identifier and complementary roles. The firmware independently verifies that the regional host is a different unicast address on its directly connected private subnet.

Generate the pair as close as possible to testing: the broker invitation expires 60 seconds after creating the room, and the room itself expires 120 seconds after creation. Prepare Wi-Fi settings, firmware and terminal setup beforehand. If time expires or a role was already bound, create a fresh room and new output filenames rather than reusing old admission credentials. Pair generation does not renew a room or check live room state.

## Enter the fields manually

Use the [local UART setup](../docs/local-setup.md) with local echo and capture disabled, after the board and power review. At the appropriate RELAY or RELAY_ENCRYPTED selection prompt, enter the corresponding private file's fields one line at a time (or use a reviewed terminal's paced local paste facility so prompts and line boundaries are preserved). Never pass the file to a public terminal logger.

Once the firmware reaches its confirmation prompt, review the setup and manually type START when ready. This explicit action authorizes USB host and Wi-Fi initialization. The helper does not connect to a serial device or issue any command. Abort, restart and timeout still use the existing firmware behavior.

Both output files contain Wi-Fi and game credentials. Keep each file private; do not share the other player's regional role key. Remove obsolete role, invite and UART files through normal owner-controlled private file management. The helper is not a password store or an encrypted transport.

## Reproducible validation

```sh
cargo test --locked --test pair
cargo test --locked --test pair_process
```

The native tests verify matching room/session/endpoint/roles, separate keys, strict Wi-Fi field limits, and exact UART field order. The process test generates real random regional role credentials through the broker with a synthetic private subnet, runs the CLI using private files, verifies mode-0600 outputs, rejects overwrites, insecure inputs/output directories and symbolic-link inputs, verifies interrupted writes with an OS file-size limit cannot publish empty UART files, and checks that no credentials are printed.

The generated streams are then consumed by the existing C firmware setup parser. The test proves that the parser remains at the explicit confirmation step, authorizes START only inside the host simulation, initializes independent SLR1 credentials, performs mutual SLN3 game authentication with the generated shared key, and rejects forged and replayed game packets. The process test also creates a Direct pair, verifies complementary addresses and ports, rejects a zero session and output collision, feeds both streams into the actual Direct firmware parser, and checks mutual SLN3 authentication plus forged/replayed datagram rejection. The direct unit tests cover malformed endpoints, duplicate addresses, invalid session and degenerate entropy. Repeated generation produces a different game key. No device, actual private interface or real network credentials are involved.

### Prepare a private Stadium room in one command

For the initial retail profile, use `prepare-stadium-room` rather than
manually generating a room row, game session, two role secrets and a
separate game secret. First prepare both private Wi-Fi field files using the
three-line format above. Choose a new directory under an existing owner-only
(mode 0700) parent. Use the **reviewed private IPv4 endpoint of the regional
service**, not an assumed public address or a directory advertisement:

```sh
# Replace the example endpoint only after reviewing the actual bench interface.
# wifi0.local and wifi1.local are owner-private input files made above.
base="$HOME/.summerlink-local"
cargo run --manifest-path server/Cargo.toml --locked -- prepare-stadium-room \
  192.168.50.20:42464 "$base/wifi0.local" "$base/wifi1.local" "$base/stadium-match"
cargo run --manifest-path server/Cargo.toml --locked -- check-stadium-room "$base/stadium-match"
```

The output is an owner-only hierarchy, with mode-0600 files:

```text
stadium-match/
├── READY                    # nonsecret local consistency receipt
├── region/
│   └── rooms.local          # server admission keys only; no game key or Wi-Fi credentials
├── player-0/
│   ├── role.local           # role 0 admission record
│   └── uart.local           # role 0 private field stream
└── player-1/
    ├── role.local           # role 1 admission record
    └── uart.local           # role 1 private field stream
```

The receipt is published last, after all complete files are written and
synced. A failed or interrupted preparation can leave an owner-private
incomplete directory; it has no valid `READY` receipt. Never hand it off.
The checker validates all five credential files against the receipt,
including the exact mode, endpoint, room, session, two distinct admission
keys and the independent shared game key. It rejects mixed bundles, edited
or missing fields, non-private files and symbolic-link child directories.
Neither command prints credentials, contacts a network service, reads a
serial device, starts a game or includes START.

Only the regional operator receives `region/rooms.local`. Each player
receives **only their own** `uart.local` (and their own role record if needed
for an engineering client), through a secure channel. Do not share the
entire bundle, another player's files or the Wi-Fi input files. Keep all
five files private and outside version control. The `READY` receipt only
means the local artifacts agree; it is not proof the service is running,
its interface is approved, or the hardware is safe to connect. The game
secret never appears in the regional room config.

After all electrical and interface gates are satisfied, the operator may
use the existing explicit `region-encrypted-lan` command with the generated
`region/rooms.local` and the reviewed interface. The generated player UART
streams stop at the manual confirmation step. The 30-minute room lease starts
when the service loads the row, not when the files are prepared; it never
renews from traffic. Do not restart a room using the old files: prepare a
fresh directory and keys for each new match or service restart. The helper
never deletes or overwrites an existing bundle. It does not assert live lease
status, make an encrypted room discoverable on the catalog, or distribute
secrets over a public service.

The process regression `cargo test --locked --test stadium_room_process`
uses the actual static room parser, synthetic private subnet admission,
absolute lease expiry and the real C firmware parser and independent
SLE1 game authentication. It deliberately rejects public endpoints, insecure
paths, interrupted preparation, corrupted/mixed bundles and entropy reuse.
No actual interface, device or external service is accessed.

### Stadium encrypted regional role files

Two matching owner-private SLB3 records use the same field order as SLB2
but select the explicit STADIUM_RELAY profile. SLB2/SLB3 mixed-mode records
are rejected; the generated field streams keep the new game key independent
of the two regional role keys and never include START. The node must be
owner-provisioned with a matching `stadium` room row and reviewed private
interface. See [Stadium regional mode](../docs/stadium-regional.md).

### Prepare a fresh rematch after retirement

A confirmed result is terminal, and a disconnect can leave the game state
uncertain. Neither permits an in-place reconnect or a resume of the old
cartridge state. For an owner-private dedicated regional service:

1. After normal mutual terminal confirmation, or a failed session that the
   operator has marked abandoned, stop both peers and the old regional
   process. Confirm it has actually exited; if using reviewed hardware,
   follow the separate safe shutdown and power qualification procedure.
   Never restart the old process with its old room file.
2. Prepare a replacement using the previous verified local bundle:

   ```sh
   cargo run --manifest-path server/Cargo.toml --locked -- prepare-stadium-rematch \
     --retired "$base/stadium-match" "$base/stadium-rematch"
   cargo run --manifest-path server/Cargo.toml --locked -- check-stadium-room \
     "$base/stadium-rematch"
   ```

   The explicit `--retired` flag is an operator assertion, not independent
   evidence of termination. The command verifies the entire old bundle,
   preserves only the endpoint and each player's local Wi-Fi/port fields,
   creates a new room and session ID plus three independent keys, and
   rejects reuse of **any** old key in **any** of the new roles. It refuses
   output collisions, never overwrites old credentials, and never outputs
   START or prints keys. It neither contacts nor revokes a live room.
   If the previous bundle is incomplete or inconsistent, prepare a fresh
   room from the original owner-private Wi-Fi inputs instead.
3. Start the dedicated regional process with **only** the replacement
   `region/rooms.local` file, after its interface policy is reviewed.
   The lease starts again on load. Never merge the retired row into its
   configuration or issue the old player streams. Distribute each new
   credential only to its intended recipient through a secure channel.
4. Reset each game to a fresh session and independently review both
   provisioned endpoints, role, exact game revision and session identity.
   In the reviewed bench pathway, neither player may authorize START
   until the required setup checks pass. No automatic re-entry or session
   resume is implemented. Retain or securely dispose of retired private
   files according to local credential-handling requirements, but never
   use them again for a match.

The Linux test creates a replacement from generated credentials and
consumes both sets in the actual C setup parser, with the explicit START
gate preserved. It exercises a private-subnet policy model and two
consecutive 32-decision encrypted semantic fixtures using separate
regional/peer processes on the same loopback endpoint, with a cold service
restart. Delayed retired-room and retired-key/new-room requests receive
no response. A captured old encrypted game record and old handshake are
also rejected by the new generated C session, without consuming its
replay window; a fresh record is then accepted. This is transport/credential
evidence, not native in-game
rematch animation or hardware reset verification.
