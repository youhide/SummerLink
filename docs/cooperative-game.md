# Cooperative multiplayer game integration

SummerLink keeps the game simulation local. Both cooperating games have a shared session, player assignment, frame counter and deterministic starting state. A tick runs only when both input samples are available. This is a first product integration for original homebrew, not a promise of multiplayer in unmodified retail games.

## Input path

1. The game captures sequential local samples on a separate clock, with two-frame local lookahead and a fixed eight-frame bound against local execution and peer-consumed progress. A second sample cannot replace captured input.
2. The game emits a bounded SL02 window with up to eight samples and cumulative consumed-frame progress; unconsumed local samples cannot be dropped simply because the other direction advances. The game can resend the same window while waiting.
3. The SC64 bridge receives PKT U with the configured application datatype and validates player, session, counter, length and message format. A one-packet mailbox bounds memory; if occupied, further game input is dropped and the redundant window may be sent again.
4. The LAN transport authenticates the SL02 envelope via HMAC-SHA256 and forwards it to the authenticated remote bridge. The portable end-to-end harness uses real UDP sockets, and the official ESP-IDF firmware now wires the same bounded routing logic into a trusted-LAN UDP socket.
5. The remote bridge wraps SL02 in the acknowledged control envelope and SC64 CMD U. The cooperating game passes it to `sl_game_remote`, which accepts only peer input for that session and acknowledges accepted control messages. The game advances via `sl_game_tick` only after both inputs exist.

This initial control-envelope integration is correctness-oriented. A separate low-latency USB frame channel, adaptive input delay, real-hardware timing, physical input scheduling refinements and reviewed game-build identity/Internet session setup are needed before claiming real-world multiplayer performance. The fixed window avoids speculative advancement on original N64 hardware.

## Original N64 demo source

`examples/n64-input-demo` uses public [libdragon joypad, graphics, display and PI APIs](https://github.com/DragonMinded/libdragon/tree/e356bf3f56f7afbf7e5246329562f145965cfdfc/include). It captures controller axes, moves two graphical cursors using confirmed inputs, and renders the current tick and waiting status using nonblocking display acquisition. It uses datatype 0x02 with SummerLink envelope magic/session IDs; do not run it over a shared USB debug-data channel. The demo now uses paced capture and a cooperative SC64 command state machine, rather than the blocking libdragon USB helper. The demo source is original. Both player configurations have been compiled into original homebrew ROM images offline; no compiled ROM is published.

With a compatible installed libdragon toolchain, build with:

```sh
cd examples/n64-input-demo
make clean
make PLAYER=0 SESSION=0xcafe1234ULL LOOKAHEAD=2
```

Build independently with `PLAYER=1` and a matching explicitly agreed session for the second peer; the Makefile tracks changes in player, session and lookahead settings so a clean rebuild is not required. These example values are for isolated development, not production authentication. The N64 cross-build was verified for both player roles using the official libdragon MIPS64 GCC 16.2.0 release package (SHA-256 `fac8e6572493a66468b7d45df41b042f90b1a630ec96aa218bd5fb1f320a0a4d`) and official libdragon source commit `e356bf3f56f7afbf7e5246329562f145965cfdfc`. Both original demo images were 147,456 bytes and linked as MIPS-III executables. Board execution is unverified. The new direct cartridge service avoids the helper's transfer-completion waits, but individual PI word accesses are platform-synchronous; the physical timing budget still needs measurement. An uncertain cartridge action stops the demo. See [game pacing and cartridge I/O](game-pacing.md). Do not program a real device based on this stage.

## Linux end-to-end validation

The portable endpoint and bridge code run on Linux with a mock USB cartridge in each direction and real UDP sockets between peers. Neither player advances when the remote sample is withheld; the local game repeats its immutable captured input window, then the proven remote envelope delivers it and produces an application ACK. Every confirmed input is compared to the expected pair on both game instances.

```
Cooperative game ticks per peer: 2048; authenticated UDP deliveries: 4096; omitted sends / blocked ticks: 1365 / 1365; digest: 8a38a86951035d78
Authenticated control packets: 4; forged datagrams rejected: 16; replays rejected: 32
PASS
```

All thirteen portable transport, session, host, cooperative-game, LAN relay, cartridge-service, pacing, provisioning, authentication, regional codec, encrypted remote codec, startup gate and progress-retention test suites pass under GCC 14.2.0 and ASan/UBSan. The deterministic loopback test is not a measurement of Wi-Fi or N64 timing, and the ESP32-S3 LAN-enabled cross-build is not a physical test. The default firmware disables the USB and LAN paths.

The LAN coalescer also verifies 4,096 merged input windows and suppresses 4,096 duplicate windows, with eight fixed cache slots. Reordered data, gap fill, wrong sessions/players, truncation, conflicting inputs and idle expiry are covered.

See [readiness and preflight](readiness.md) for the matching-protocol build gate and [installation](getting-started.md#5-prepare-the-first-original-homebrew-game) for the staged homebrew preparation and physical connection gates. The obsolete SL01 input format and SLN2 network wrapper are rejected; the current demo and bridge use SL02/SLN3.
