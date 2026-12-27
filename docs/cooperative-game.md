# Cooperative multiplayer game integration

SummerLink keeps the game simulation local. Both cooperating games have a shared session, player assignment, frame counter and deterministic starting state. A tick runs only when both input samples are available. This is a first product integration for original homebrew, not a promise of multiplayer in unmodified retail games.

## Input path

1. The game captures one local input sample for its current tick. A second sample cannot replace the already captured input.
2. The game emits a bounded SL01 window with up to eight recent samples. The game can resend the same window while waiting.
3. The SC64 bridge receives PKT U with the configured application datatype and validates player, session, counter, length and message format. A one-packet mailbox bounds memory; if occupied, further game input is dropped and the redundant window may be sent again.
4. The LAN transport forwards SL01 to the remote bridge. The portable end-to-end harness uses real UDP sockets; ESP32 network wiring is not yet enabled.
5. The remote bridge wraps SL01 in the acknowledged control envelope and SC64 CMD U. The cooperating game passes it to `sl_game_remote`, which accepts only peer input for that session and acknowledges accepted control messages. The game advances via `sl_game_tick` only after both inputs exist.

This initial control-envelope integration is correctness-oriented. A separate low-latency USB frame channel, adaptive input delay, independent pacing, acknowledgments/retransmission policy for tick input, and authenticated session setup are needed before claiming real-world multiplayer performance. The fixed window avoids speculative advancement on original N64 hardware.

## Original N64 demo source

`examples/n64-input-demo` uses public [libdragon joypad and console APIs](https://github.com/DragonMinded/libdragon/tree/e356bf3f56f7afbf7e5246329562f145965cfdfc/include) plus its SC64-compatible [USB API](https://github.com/DragonMinded/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/include/usb.h). It captures controller axes, moves two text-grid cursors using confirmed inputs, and displays the current tick and whether it is waiting. It uses libdragon's defined raw-binary datatype 0x02 with the SummerLink envelope magic/session IDs; do not run it over a shared USB debug-data channel. The demo is original source only, not a compiled ROM.

With a compatible installed libdragon toolchain, the intended build is:

```sh
cd examples/n64-input-demo
make clean
make PLAYER=0 SESSION=0xcafe1234ULL
```

Build independently with `PLAYER=1` and a matching explicitly agreed session for the second peer. These example values are for isolated development, not production authentication. The actual N64 cross-build and board execution are still unverified. Do not program a real device based on this stage.

## Linux end-to-end validation

The portable endpoint and bridge code run on Linux with a mock USB cartridge in each direction and real UDP sockets between peers. Neither player advances when the remote sample is withheld; the local game repeats its immutable captured input window, then the proven remote envelope delivers it and produces an application ACK. Every confirmed input is compared to the expected pair on both game instances.

```
Cooperative game ticks per peer: 2048; UDP deliveries: 4096; omitted sends / blocked ticks: 1365 / 1365; digest: 8a38a86951035d78
PASS
```

All portable transport, session, host and cooperative-game tests pass under GCC 14.2.0 and ASan/UBSan. The deterministic loopback test is not a measurement of Wi-Fi or N64 timing, and the ESP firmware only enables the reviewed read-only probe flow at present.
