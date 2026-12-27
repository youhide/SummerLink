# USB host adapter and cartridge envelope

![Portable host state machine and the SC64 data boundary](../assets/host.svg)

## Scope

The portable C11 host adapter connects the transport and session layers into one asynchronous USB-host state machine. It generates validated operations without including vendor SDK headers or performing USB I/O. The official ESP-IDF binding implements the read-only probe and explicitly gated LAN application path; both remain untested on hardware. All descriptors, control completions, bulk transfers and the N64 application in this implementation are synthetic Linux fixtures. No connected hardware has been used. The firmware installs its logical USB root port disabled, enables it only after explicit local START and successful client registration, and requires a completed identity/version probe within 20 seconds. The probe-only profile closes the logical host path after one successful probe; the LAN profile continues only after that gate passes. Any timeout is terminal until reboot. This does not switch physical VBUS without a board-specific reviewed power circuit.

### Enumeration gate

SummerCart64 firmware's FT232H EEPROM identifies the bridge as USB vendor 0x0403 and product 0x6014. The adapter requires that identity, then accepts a deliberately narrow descriptor profile: one configuration with one vendor-class interface at alternate setting zero, one bulk IN and one bulk OUT endpoint, and legal Full Speed bulk packet sizes (8, 16, 32 or 64 bytes). The actual endpoint addresses and packet sizes are extracted from the descriptors, not hard-coded. The FTDI single-channel vendor control index is one (USB interface number zero plus one). The backend must separately verify the negotiated bus speed and configure/claim the selected interface through ESP-IDF. The descriptor profile is an assumption to confirm on a real board, not a captured descriptor set.

Configuration total length, descriptor bounds, interface count, endpoint type/direction, duplicate endpoints and required descriptors are checked before publishing the selection. Unsupported alternative settings and ambiguous interfaces are rejected. Malformed input cannot leave a partially accepted device configuration.

### Host adapter contract

The adapter gives an ESP-IDF integration a narrow interface:

1. The host driver opens a device and supplies its raw device/configuration descriptors to `sl_host_attach`. Driver resources are quiesced before reattachment.
2. `sl_host_control_next` and `sl_host_control_done` drive the reset operations from the session layer. Driver must honor the local purge barrier and complete it only after its own buffers and old I/O are cleared.
3. The adapter enables the stream and generates only SC64 identifier and version commands. It accepts the exact SCv2 identity before moving to read-only readiness.
4. `sl_host_next_out` supplies a stable buffer, transfer token and length. The driver submits to the selected bulk OUT endpoint and reports completion status and the actual byte count. `sl_host_in` accepts completed bulk-IN transfers, including their FTDI status prefixes; callers must preserve USB transfer packet boundaries.
5. A monotonic `sl_host_tick` and explicit detach path make timeouts and disconnects terminal. Each attach increments an epoch; stale callback epochs and stale OUT/control tokens are rejected. Cancellation of actual outstanding USB work remains a driver responsibility.

An IN reply may legitimately arrive before the completion callback for its OUT transfer, but the shared outgoing buffer cannot be reused until both events arrive. A short or failed OUT is never treated as a partial command to resume. A fault poisons the parser; a new attach must reset and probe again.

### Application envelope

After both read-only probes, an explicit local opt-in establishes a cooperating application's session ID and datatype. The test uses datatype 0xa7 solely as a private fixture; the SC64 protocol does not allocate that value to SummerLink. No runtime discovery of an arbitrary retail game or permission to send network-generated raw commands is implied.

The sender wraps the 82-byte maximum SLA1 control message from the session layer in the documented SC64 host-to-cart USB_WRITE envelope:

```
CMD + U | datatype (BE32, upper bits zero) | length (BE32) | application bytes
```

The simulated N64 receives the control message and feeds it to the receiver logic. Its ACK is wrapped in a documented SC64 asynchronous DATA packet:

```
PKT + U | payload length (BE32) | datatype | app length (BE24) | ACK
```

Both the outer and nested lengths are validated before the envelope can reach the application sender. An unrelated datatype or stale/duplicate ACK cannot mark delivery complete. Only a matching SLA1 ACK does. SC64 USB_WRITE does not return an ordinary completion frame, and its asynchronous DATA_FLUSHED notification contains no sequence. Consequently this adapter does **not** blindly issue retries on this path: an unexpected flush, timeout, transfer failure or disconnect enters a failed/uncertain state. The caller must reconcile state and establish a fresh session after reset. The abstract retry protocol from the session layer is valid with live, known receiver state; it is not automatically enabled across uncertain SC64 transactions.

The cooperative game endpoint also validates game-to-bridge SL02 input packets and relays peer input in a control envelope; the high-frequency USB timing budget remains unmeasured. See [cooperative game integration](cooperative-game.md). The product LAN wrapper authenticates its peer and rejects replay before application input; game-build negotiation and physical fault recovery are not yet verified. A driver must not expose the encoder to untrusted network input. No physical USB_WRITE has been performed.

## Linux validation

Linux GCC 14.2.0 with C11 warnings-as-errors, ASan and UBSan; all portable test suites pass. As before, the traced environment needs `ASAN_OPTIONS=detect_leaks=0 make sanitize`.

```
Malformed/truncated descriptor cases rejected: 75
Successful read-only probe commands: 10; application messages: 1024; mock FTDI packets: 5137; stale host callbacks: 58
Discard, short OUT, timeout and disconnect blocked without replay
PASS
```

The descriptor mutation tests exercise every truncated prefix, missing or malformed lengths, unsupported interfaces and alternate settings, wrong vendor identity, endpoint duplication/type/direction and invalid packet size. A second valid fixture selects different endpoints and 16/32-byte packet sizes. The adapter test generates the reset requests, probes a mock identity/version, and sends 1,024 maximum-size control envelopes to the actual application receiver logic. ACKs arrive both before and after OUT completion; duplicates and unrelated datatypes are injected. Stale callbacks, wrong identifier, SC64 error response, malformed FTDI status framing, G discard, partial transfer, timeout and detach are independently exercised. The 5,137 packet count reflects synthetic input fragments, not on-wire observed USB traffic.

## References

- [Pinned SC64 FT232H configuration](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/fw/ftdi/ft232h_config.xml)
- [Pinned SC64 USB interface](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/docs/03_usb_interface.md)
- [Pinned N64 commands](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/docs/02_n64_commands.md)
- [Linux FTDI serial driver](https://github.com/torvalds/linux/blob/master/drivers/usb/serial/ftdi_sio.c)
- [Espressif USB Host library](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/usb_host.html)

See [firmware setup](firmware.md) for the ESP-IDF integration and hardware safety prerequisites. Descriptor and firmware assumptions must be checked on a real device before granting application access.
