# Game pacing and cartridge I/O

SummerLink's cooperating N64 endpoint now separates input capture, deterministic simulation, cartridge I/O, and rendering. A slow USB transaction or a missing peer packet no longer needs to hold the demo inside a flashcart command loop.

![Paced input capture, confirmation and cartridge service](../assets/pacing.svg)

## Delayed input window

The demo captures one sequential input sample at a nominal 16,667 microsecond interval and uses a fixed two-frame local lookahead. Captured inputs are immutable. The game cannot advance until the local lookahead is available and the exact current input for both players has arrived. Future captures stop when eight frames are outstanding relative to either local simulation or peer-consumed progress; excess wall-clock samples are skipped rather than overwriting an existing frame. The simulation also has a minimum tick interval. A late tick resumes once its inputs are known, but it never catches up by running a burst of speculative ticks.

Each emitted SL02 datagram includes up to eight captured inputs and the local cumulative next-consumed frame. A peer can only acknowledge frames already offered to the transport. Reordered lower acknowledgments never move the retained window backward or erase input. Overlapping windows let the bridge fill gaps without inventing a missing input. The lookahead defaults to two frames and can be configured in the original demo from zero through seven; it is a local pacing preference, not a negotiated adaptive delay or authentication mechanism. Both sides should start at the same game/session identity. The bridge presence gate accepts an initial matching window beginning at frame zero with zero consumption progress, not just a single sample.

## Cooperative SC64 cartridge service

The original demo targets SummerCart64 **exclusively**. It does not call the generic libdragon USB helper, whose synchronous polling loops can wait for complete USB transfers. Instead, a portable step machine uses the pinned SC64 register ABI:

- Detect the SCv2 identifier after the documented unlock sequence; refuse the wrong identifier.
- Use only N64-side USB read/write status and transfer commands (`u`, `U`, `m`, `M`).
- Use two separate bounded regions in the documented 8 KiB cartridge data buffer: 0x1FFE0000 for inbound data and 0x1FFE0080 for outbound data. Messages are capped at 82 bytes and padded only to a PI word boundary. The controller firmware explicitly translates this BRAM range for USB transfers. No ROM-write-mode changes, SD operations, flash operations, persistent settings or arbitrary memory transfers are performed.
- Execute at most one PI word access per portable step. A small fixed work budget in the N64 event loop services the state machine between controller polling and rendering. Busy command polls are spaced by 100 microseconds and transfer-status polls by 500 microseconds. Idle polling is limited to 1 ms. Individual commands have 100 ms deadlines; a transfer has a one-second deadline.
- Maintain an immutable active transmit buffer, prioritize the one pending application ACK, and retain at most one newest unsent input window. Never overwrite the active buffer before the controller reports completion.
- Pause on an unavailable USB path before incoming application traffic; after accepting inbound traffic, a reset/power-save state, command error, invalid length or expired deadline is terminal. Stop and reconcile rather than blindly replay an uncertain action.

The portable step machine does not busy-spin on flashcart flags. The real N64 binding uses libdragon's synchronous `io_read` / `io_write` for individual PI words; a hardware bus fault or another active PI client can still block a word access. This is not a measured hard real-time guarantee. The demo must have exclusive ownership of the SC64 command registers and its selected data-buffer regions: do not combine it with generic USB debugging, other PI DMA clients, SD access or flash commands.

Rendering uses libdragon's nonblocking `display_try_get`, separate from the simulation clock, and draws the two confirmed player positions. Hardware timing, interrupt behavior, electrical design and actual SC64 BRAM access remain unverified physically. Do not deploy the direct cartridge backend before reviewing those assumptions.

## Offline validation

- The mock cartridge exercises the real portable state machine with 299 word operations and 29 commands; every step performs at most one bus operation. Additional scenarios verify immutable in-flight output, ACK priority over the latest queued input, stuck command/transfer timeout, I/O failure, invalid identity, oversized receive, reset during receive and backwards-clock rejection.
- The paced two-peer harness deliberately uses different local periods (16,667 and 16,680 microseconds), a 25 ms start offset, 0–81 ms network delays, periodic packet loss and burst loss. It services the actual LAN coalescer and application control protocol. Both peers complete 2,048 ticks with equal input digests, without violating the eight-frame bound or running catch-up bursts. Simulated elapsed time: 36.542 s; 2,707 omitted windows, 6,422 deliveries, 2,748 stale/duplicate windows, peak eight delayed datagrams, equal digest `8a38a86951035d78`. These are model results, not measured console latency.
- A targeted asymmetric outage regression reproduces the former loss of frame zero: when only one direction delivered data, one game could advance and evict its peer’s needed inputs. The corrected dual bound retains frames 0–7 even when the other game advances to tick 6. Three one-way loss bursts (90 omitted windows) recover both games to 256 ticks with the same digest `f3a348c57f8d8840`; 158 blocked ticks and 152 capture backpressure events are expected. Reordered ACKs, unoffered-frame claims and the old protocol version are checked explicitly.
- Both player configurations of the new original N64 demo cross-compile using the pinned official libdragon setup and produce 147,456-byte images. No ROM or firmware artifact is published or programmed.

Run `make test` and `make sanitize` on Linux. For the traced environment, use `ASAN_OPTIONS=detect_leaks=0 make sanitize`.

## References

- [Pinned SC64 N64 command list](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/docs/02_n64_commands.md)
- [Pinned bootloader SC64 register ABI](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/sw/bootloader/src/sc64.c)
- [Pinned bootloader data-buffer definition](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/sw/bootloader/src/sc64.h)
- [Pinned controller address validation and USB command handlers](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/sw/controller/src/cfg.c)
- [Pinned controller USB status flags](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/sw/controller/src/usb.c)
- [libdragon PI interfaces](https://github.com/DragonMinded/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/include/dma.h) and [nonblocking display acquisition](https://github.com/DragonMinded/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/include/display.h)
