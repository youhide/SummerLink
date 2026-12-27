# Transport and multiplayer architecture

## Design decision

![Architecture and test boundaries](../assets/architecture.svg)

An external, removable USB bridge is the first candidate. SummerCart64 already exposes a documented bidirectional USB interface. Its upstream FT232H EEPROM specifies FT1248 mode, not a UART: do not change EEPROM, switch the MPSSE mode, or assume USB CDC descriptors. The internal synchronous FT1248 link is not itself the proposed interface.

| Route | Rationale | Limit |
|---|---|---|
| ESP32-S3 native USB OTG host | Compact, Wi-Fi and official USB Host API; keep SC64 firmware unchanged | Full-speed host only; descriptor and FTDI control handshake untested |
| Linux PC or SBC USB host | Existing upstream deployer is a reference for interoperability | Extra hardware; not the proposed compact product |
| Internal header or direct FT1248 | Potential lower-level route | No supported, safe external data header established; not justified |
| Conventional ESP32 without USB OTG | Useful radio but no native host path | Needs additional USB host hardware |

ESP32-S3 must enumerate the observed device/interface and bulk endpoints, with actual descriptor packet sizes, without assuming a fixed endpoint address. Each FTDI bulk IN packet includes two status bytes. Status-only packets carry no data. Multiple full packets in one transfer each need stripping; the final packet may be short. The initial implementation accepts those transfer boundaries and rejects invalid lengths or reported line errors. The 16-byte synthetic test packet is deliberately small to exercise this rule, not a hardware descriptor observation.

The ESP32-S3's internal USB PHY is shared with USB Serial/JTAG. Use a separate debug path in a future hardware design. VBUS requires a protected host supply designed for the real load and reverse-current isolation; the upstream EEPROM advertises bus power and 500 mA, not a measurement of the assembled cartridge. No wiring is approved or provided here.

### Cartridge protocol discipline

The documented host command starts with three ASCII bytes CMD, an identifier and two big-endian 32-bit arguments. Replies are CMP or ERR with an identifier and a big-endian 32-bit payload length; asynchronous PKT frames use the same envelope. The parser can consume arbitrary stream fragments and validates the nested length of PKT U. The query encoder permits only v (identifier, exact SCv2 response) and V (firmware version, eight-byte response); it does not encode state reset, memory writes, flash or SD commands.

Exactly one query is outstanding. Unmatched responses, malformed lengths, callback refusal and timeout poison the parser. No guessing a new boundary inside potentially arbitrary payload bytes. A production driver must stop, perform the upstream DTR-high / DSR-high / purge / DTR-low / DSR-low handshake, and only then reset the local parser. That handshake is **not implemented** by this implementation. A USB host controller merely reporting transfer success is not evidence of game delivery: the USB_WRITE command U has no ordinary completion response and can emit a timeout packet if the N64 fails to consume it. Application-level sequence/acknowledgment is planned but not implemented.

### Multiplayer architecture

Choose UDP for redundant low-latency input delivery. The game itself needs to participate (original homebrew first, potentially explicit game-specific integrations later). The N64 has no generic exposed checkpoint mechanism; this is not FPGALab-style rollback. A cooperating deterministic simulation advances only after every player's input for that tick arrives. The fixed window bounds memory, future input admission and potential lead. If inputs stop, gameplay waits rather than inventing inputs or advancing divergent simulation.

The SL02 wire format is magic (4 bytes), session ID (8), player (1), count (1), first frame (4), cumulative next-consumed frame (4), followed by count contiguous four-byte inputs (big-endian buttons plus signed analog axes). The header is 22 bytes and the maximum window is 54 bytes. All values are validated before interpretation; frame counters never wrap. Cumulative progress is monotonic and cannot acknowledge a local frame that has never been offered. Capture is bounded by both local simulation and the peer’s acknowledged consumption, so one-way loss cannot evict the oldest missing sample. Duplicates for unconsumed ticks are idempotent unless they conflict, in which case the session fails. Consumed ticks are stale and ignored; future inputs outside the window are dropped and need retransmission. This inner SL02 format is not an authenticated network protocol on its own. The firmware now carries it inside the [authenticated LAN envelope](authentication.md) with fresh challenges, HMAC tags and replay protection. Session IDs alone are not authentication. A future public Internet implementation needs negotiated game/build identity, timing, seed and player assignments, reviewed encrypted Internet transport, rate regulation, a stall deadline and recovery/termination policy. Until then do not forward Internet data to the cartridge.

Redundant input windows should help recovery without TCP's ordered-stream head-of-line blocking; no bandwidth or latency claim is made before real measurements. A fixed 60 Hz game has a 16.67 ms tick; the game tick and delay must be negotiated, rather than assuming that every N64 title runs at 60 Hz. Network isolation and host command allowlisting are required: remote packets should never become arbitrary cartridge commands.

## Linux validation

Linux GCC 14.2.0, optimized C11, local UDP sockets. Run `make test`. Also ran AddressSanitizer and UndefinedBehaviorSanitizer with `ASAN_OPTIONS=detect_leaks=0 make sanitize` because this sandbox cannot use LeakSanitizer under tracing; neither ASan nor UBSan reported faults.

```
Stream split positions: 27; delivered mock frames: 58
UDP frames per peer: 4096; delivered datagrams: 3072; omitted: 1024; duplicate: 1024; stalls: 1024; digest: eb72d73e2dfb648c
PASS
```

The mock stream has an asynchronous PKT U followed by an identity completion. Every division of the byte stream into two fragments is exercised. Additional assertions check per-packet FTDI stripping, status-only and malformed one-byte packets, request allowlisting, version response, error response, wrong command response, oversized frames, unsolicited completions, timeout poisoning and malformed nested length. The UDP experiment processes eight-tick batches: intentionally withhold an older packet, deliver the newer half first, verify the game cannot advance, then deliver the complete window plus a duplicate newer half. Both sides compare every input to a reference and reach the identical digest. This is deterministic fault injection in loopback, not a realistic Wi-Fi impairment benchmark or a test of independent pacing. The harness also rejects stale session IDs, truncated datagrams, over-window input, consumed input, and conflicting live duplicates.

## Primary references

The SummerCart64 references are pinned to upstream commit [a1e7996](https://github.com/Polprzewodnikowy/SummerCart64/tree/a1e7996d2cbece686820a5c785029c68514f17b0).

- [SC64 USB interface](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/docs/03_usb_interface.md)
- [N64 commands](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/docs/02_n64_commands.md)
- [FT232H EEPROM configuration](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/fw/ftdi/ft232h_config.xml)
- [Upstream deployer FTDI implementation](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/sw/deployer/src/sc64/ftdi.rs)
- [Espressif ESP32-S3 USB Host API](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/usb_host.html)
- [Linux FTDI USB serial driver, packet status handling](https://github.com/torvalds/linux/blob/master/drivers/usb/serial/ftdi_sio.c)
