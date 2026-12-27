# ESP32-S3 firmware setup

The bridge uses the official Espressif USB Host library. The current firmware binds the validated descriptor/reset/identity path to actual ESP-IDF transfer structures and callbacks. It deliberately stops at read-only SC64 readiness: Wi-Fi session wiring and physical multiplayer are not yet enabled in the firmware.

## Build (offline)

Install the official [ESP-IDF v5.4.2](https://github.com/espressif/esp-idf/tree/v5.4.2) tools and activate its environment as described in Espressif's documentation. From the repository:

```sh
cd firmware/esp32s3
idf.py set-target esp32s3
idf.py build
```

Default configuration **does not enable the USB probe**. The enabled branch can be compiled in an isolated build directory for review without running or flashing it:

```sh
idf.py -B build-probe menuconfig
# SummerLink > Enable USB host read-only probe on a reviewed board
idf.py -B build-probe build
```

Selecting it only enables USB enumeration, the FTDI reset plan, and the identity/version commands. No application writes, SD writes, firmware updates or runtime cartridge programming are enabled by this firmware.

Before any physical test, independently review the selected board's USB host role, USB VBUS source/current limit, isolation and reverse-current protection. Use UART logging rather than assuming the shared USB PHY can operate as host and USB serial/JTAG simultaneously. The current product is not ready to connect to a flashcart without this review.

## Driver architecture

The USB library task handles host-library events independently from the client. Client callbacks and protocol transitions share one owning task, avoiding concurrent mutation. Device arrival is queued; opening, descriptor validation, interface claiming and transfers happen outside the event callback. Control transfers include the eight-byte USB setup packet; actual completion lengths are checked before parsing. Bulk IN requests use exactly one descriptor-selected packet size so FTDI's status prefix is always preserved. Bulk OUT buffer ownership persists until its completion.

On disconnect or protocol fault, no new commands are sent. The driver attempts to halt/flush outstanding bulk work, waits for every pending transfer callback before releasing the interface and freeing the buffers, and does not automatically replay uncertain commands. A stuck control completion leaves its allocation quarantined; it is not forcibly freed. This behavior has been compiled but has not been exercised on physical USB hardware.

## Build verification

The enabled read-only probe firmware cross-compiled and linked successfully on Linux against the pinned ESP-IDF v5.4.2 source commit `f5c3654a1c2d2a01f7f67def7a0dc48e691f63c0` and its official Espressif Xtensa GCC 14.2.0 toolchain (`esp-14.2.0_20241119`, archive SHA-256 matched SDK tools.json).

The final app binary was 236,560 bytes, with a 1 MiB application partition. No binaries are included in this repository and nothing was flashed or connected. Debug ROM ELF symbols were not installed for this minimal build; that generated a nonfatal GDB-init warning and did not affect compile/link.

## Troubleshooting

| Symptom | What to check |
|---|---|
| Probe disabled | This is intentional in the default build. Validate the hardware and explicitly configure the option before testing. |
| Device not accepted | Verify Full Speed negotiation, FT232H VID/PID, configuration and bulk endpoints. The descriptor profile is intentionally strict. |
| Timeout during reset | Do not issue further commands; check DTR/DSR status and control completions. |
| Probe reports an invalid identity or version | Do not arm application messaging; the driver closes the path. |
| USB disconnect or transfer failure | Reconnect and repeat the read-only probe after quiescing old transfers; do not replay any uncertain application action. |

Official API: [ESP32-S3 USB Host](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/peripherals/usb_host.html).
