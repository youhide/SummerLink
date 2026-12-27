# Session recovery and reliable delivery

![Reset and acknowledged application delivery sequence](../assets/session.svg)

## Why two different protocols?

A cartridge byte stream and a real-time game tick have different requirements. A corrupted or interrupted USB command needs a reliable reset boundary. A discrete application message, such as session configuration, must be acknowledged by the receiving application rather than mistaken for a successful USB transfer. For frequent controller input, the redundant sliding UDP frame windows from [transport and multiplayer architecture](transport.md) avoid serializing every game tick behind an individual acknowledgment. The bounded stop-and-wait envelope here is for discrete cooperative messages; it is **not** the high-frequency game-input transport.

## FTDI reset controller

The SummerCart64 manual specifies a reset sequence using emulated DTR and DSR. The upstream deployer also reads DSR from bit 5 and flushes both directions while the interface is disabled. The public Linux FTDI driver defines the vendor requests below. The implementation produces asynchronous operations; it does not access a USB bus.

| Step | USB request type | Request | Value | Data |
|---|---:|---:|---:|---|
| Assert DTR | 0x40 | 1 | 0x0101 | None |
| Poll DSR high | 0xc0 | 5 | 0 | Two bytes |
| Purge RX | 0x40 | 0 | 1 | None |
| Purge TX | 0x40 | 0 | 2 | None |
| Local purge barrier | — | — | — | Host only |
| Deassert DTR | 0x40 | 1 | 0x0100 | None |
| Poll DSR low | 0xc0 | 5 | 0 | Two bytes |

The request index is supplied by the host driver, using the FTDI interface mapping rather than an assumed endpoint address. Descriptor enumeration and actual adapter wiring are still untested. No EEPROM, mode, firmware, flash, state reset or SD commands are emitted.

Each planned operation has a monotonically increasing token; only its matching completion advances the state. Old completions are ignored across disconnect and restart. Polls are paced at a minimum of one millisecond (a prototype scheduling bound, not a measured device latency). A global monotonic deadline prevents hanging on a stuck DSR or missing completion. Failed transfer, malformed modem response, backwards time or expired deadline moves the state to failed. Only after the complete successful handshake can the parser be reset once; the activation gate cannot erase a live query by being called again.

The future host driver must cancel and quiesce bulk transfers before starting; the local purge operation is a barrier for its own buffers and stale work. Disconnect must poison the stream, shut down the active data path and report uncertainty to the application channel. The test harness explicitly simulates these responsibilities. Resetting USB framing alone does not undo anything the game already executed.

## Reliable application message

The bounded wire envelope uses SLA1 (four bytes), a 64-bit session ID, a 32-bit sequence, one-byte type, and one-byte payload length, followed by up to 64 payload bytes. Maximum size is 82 bytes. Sequence numbers never wrap. Data type 1 carries a nonempty application message; ACK type 2 has no payload. It is not a raw SC64 command, and no USB_WRITE encoder is enabled yet.

The sender retains one immutable message while waiting for a matching ACK. A timer permits at most four attempts. The receiver commits only the expected sequence; after application acceptance, it remembers the last payload and generates an ACK. A duplicate with exactly the same payload repeats the ACK without applying the message again. Conflicting live duplicates fail the receiver. Future messages wait; older ones are stale. Session IDs must be negotiated independently and never reused after an uncertain session.

This provides at-most-once application of a message **within one live receiver session**. It does not guarantee durable exactly-once delivery across console resets. If all acknowledgments disappear, a final failure cannot distinguish a committed remote action from a lost message. The sender enters an explicit uncertain state, refuses a new message, and rejects late ACKs. A disconnect mid-message also enters uncertainty; beginning a fresh session requires explicit caller reconciliation, not replaying an old side effect. Callback failure is terminal to avoid guessing whether a side effect happened. Receiver state, deduplication and application commit must be treated as one serialized operation; callbacks must not reenter the channel.

The test contains no cryptography and the session number is not authenticated. For Internet multiplayer, authenticate all session establishment and network traffic using a reviewed transport. Use independent channels for control events and real-time input, bounded queue sizes, and application-level identity/version checks.

## Linux validation

Linux GCC 14.2.0, local synchronous simulated control completions and application deliveries, plus regression of the original UDP loopback test. Run:

```sh
make test
ASAN_OPTIONS=detect_leaks=0 make sanitize
```

ASan and UBSan both passed. LeakSanitizer is disabled in the traced sandbox, not due to an observed leak.

```
Handshake cycles: 128; mock control/local operations: 1597; stale completions ignored: 3194
Messages confirmed: 4096; omitted data: 1366; omitted ACK: 2048; duplicate deliveries suppressed: 2048
Retry-exhaustion test: one receiver commit, sender uncertain; disconnect and conflicting replay fail closed
PASS
```

The handshake test varies the number of DSR status polls, checks every generated setup request, confirms exactly-once parser activation, and injects stale tokens before and after each operation. Additional tests cover disconnect/restart with a late callback, a truncated modem reply, failed completion, a deadline expiring during an operation, and DSR not reaching the expected level.

The message test omits every third initial data packet and every second first ACK, forcing retransmission and checking that each confirmed message changes application state exactly once. A separate exhaustion test commits once despite all four ACKs being lost and ends explicitly uncertain. New session state rejects stale data and ACK, callback failure fails closed, and a conflicting duplicate aborts the receiver.

No USB controller, ESP32, Wi-Fi path or N64 hardware was tested. Application messages have not yet been carried in the SC64 USB envelope.

## Primary references

- [SummerCart64 USB reset procedure](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/docs/03_usb_interface.md#resetting-communication).
- [SummerCart64 deployer FTDI wrapper](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/sw/deployer/src/sc64/ftdi.rs).
- [Linux FTDI vendor control request definitions](https://github.com/torvalds/linux/blob/master/drivers/usb/serial/ftdi_sio.h).
- [Espressif USB Host API](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/usb_host.html).
