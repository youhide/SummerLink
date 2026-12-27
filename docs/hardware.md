# ESP32-S3 board and USB host review

The ESP32-S3 is the intended bridge family because it has Wi-Fi and a native Full Speed USB OTG controller. A module memory-capacity label does not establish the functionality, power routing or USB-C role of a particular development board. Two USB-C connectors and no soldered headers can be convenient, but they are not evidence of safe host support. A solder-free setup is plausible only when the board already exposes both required data paths and a reviewed host-power path; otherwise a host-capable board or proper external host-power interface is required.

![Board-agnostic data paths and power gate](../assets/board.svg)

## Compatibility and release gate

**Physically qualified configurations: 0.** A configuration means the exact bridge model and PCB revision, cartridge revision, cable, power source or adapter, firmware profile, and intended supply modes. A chip name alone is not a configuration.

| Candidate | Available evidence | Qualified for consumer use? |
|---|---|---|
| Generic ESP32-S3 development boards (including dual USB-C and different memory variants) | Native USB controller capability only; exact connector, CC and VBUS design varies | No — unqualified |
| Espressif ESP32-S3-USB-OTG development kit | Official reference design; SummerLink does not implement its board-specific mux/power controls | No — reference only |
| Original SummerCart64 v2 | Upstream schematic reviewed; actual assembled cartridge and its power behavior not measured | No — schematic evidence only |
| Other cartridge revisions, clones and custom adapters | No physical evidence for the complete configuration | No — unqualified |

A source build, disabled firmware, successful read-only USB exchange, schematic review, vendor current rating or tested protocol does not qualify a hardware configuration. Before a consumer-facing release, record the exact configuration and independent electrical bench results for host role, regulated VBUS, current limiting, reverse-current isolation, all intended power combinations, and fault/shutdown behavior. Then verify cartridge enumeration, read-only identity and actual end-to-end operation with that qualified configuration. Publish the scope of the qualification and known limits; all unlisted combinations remain unqualified.

Do not publish ready-to-flash consumer firmware or advertise a supported board while the qualification list is empty. Bench-only source builds remain available for engineering work. Even qualified hardware cannot carry a zero-risk guarantee.

## Required paths (not a wiring or power-design approval)

- Local setup uses UART0 at 115200 8N1. Verify that one port really reaches a USB-to-UART bridge connected to UART0. A label such as UART, COM or USB-to-TTL is a clue, not a substitute for the board schematic.
- Cartridge data uses the native USB OTG controller, with native D- on GPIO19 and D+ on GPIO20, connected to the cartridge's FT232H USB device through the board's reviewed host-capable path. The ESP32-S3 host is Full Speed; the actual SummerCart64 enumeration/fallback remains untested. A USB-to-UART bridge cannot substitute for that OTG endpoint.
- The native OTG and native USB Serial/JTAG functions share the internal PHY. The independent UART bridge is the intended setup/diagnostic channel while OTG is hosting the cartridge.

## USB-C and VBUS gate

Before plugging an ESP32-S3 development board into SummerCart64, obtain its exact model/revision and schematic. Check the native-USB connector's CC role circuitry, host-mode D+/D- routing, how VBUS is generated or switched, current limiting, overcurrent behavior and reverse-current isolation between connectors and the board power supply. A board designed only to **receive** USB-C power may have sink CC termination and no safe 5 V host output, even when the native OTG data pins are connected. A standard USB-C cable cannot create the missing host role or power supply.

The upstream SC64 FT232H EEPROM advertises a bus-powered device with 500 mA maximum configuration power. That is not a measurement of the assembled cartridge's consumption. Do not assume the second connector supplies a safe host VBUS or combine power sources through unreviewed adapters. The firmware's logical root-port disable is also not proof that external VBUS is switched off.

### Cartridge-side power architecture (original SC64 v2)

The [pinned upstream SC64 v2 schematic](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/hw/pcb/sc64v2.kicad_sch) shows a USB-C device receptacle (J1) with separate 5.1 kΩ pull-downs on CC1 and CC2 (R4/R5). USB VBUS feeds the TC1264-3.3VDB regulator (U1); its 3.3 V output feeds IN1 of the TPS2111A power multiplexer (U2). The N64 3.3 V rail feeds IN2, and the selected output powers the cartridge circuitry, including the FT232HL. Texas Instruments specifies that the TPS2111A prevents reverse conduction and conduction between its inputs.

This explains how the original design separates the cartridge's USB-powered and console-powered supply paths. It does not establish electrical safety for a particular assembled cartridge, clone or modified revision, and it does not protect the ESP32 board's upstream USB power paths. The bridge-side VBUS source, host role, current limit and reverse isolation still require verification on the exact board. If external power is needed, use a reviewed host-power interface with these protections, not a passive cable that joins two live 5 V sources. No adapter circuit or physical connection is approved until both schematics and actual power behavior have been checked.

A useful reference is Espressif's own ESP32-S3-USB-OTG development board, which explicitly includes host/device data routing and a current-limited host-power path. This example has a Type-A host socket and a separate Micro-USB UART port; the vendor documents that a USB data-switch control defaults to device mode, and that the UART supply alone does not power the host socket. SummerLink currently has no board-specific GPIO power or mux driver for this kit, so it is a reference for reviewing a design, not a supported plug-and-play kit. Generic dual-USB-C dev boards may differ.

For a minimal bridge, prioritize a board with a documented, already available native USB host data path, a separate UART0 bridge and a reviewed 5 V host supply with current limiting and reverse isolation. Confirm the actual cartridge connector and select a data-capable USB 2.0 cable that matches the reviewed host role; a charge-only cable cannot carry the FT232H data. A Type-A host to a compatible device cable avoids relying on a dual-role Type-C port to negotiate the host role, but it does not by itself resolve host power or cartridge isolation. Do not use a passive Y-cable or an improvised two-supply adapter. No board-specific pinout, soldering plan or physical power connection is approved by this document. Review the actual board first.

### Bench acceptance before connecting a cartridge

A reviewed host-power interface must be validated independently of the N64 and cartridge. Do not use either device as the first power-path test.

- With the board unpowered, inspect and compare the actual connector, CC circuitry, VBUS routing and switch/reverse-blocking circuitry against its exact schematic.
- With a current-limited bench supply and a suitable USB test fixture or dummy load, have the reviewed design checked for regulated 5 V output within its rated load, overcurrent protection and no unexpected voltage at an unpowered supply or connector. Repeat for each intended power-source state, including UART-only, external-only, both permitted supplies and shutdown. Do not deliberately short a live USB port.
- Confirm the proper USB host and device roles with the intended data cable and a benign USB test device. If role selection, measured supply behavior or reverse isolation cannot be established, do not connect the cartridge.
- The firmware's one-shot probe and timeout stop logical USB traffic; external VBUS must be controlled independently by the reviewed hardware. Do not rely on software shutdown for safe power isolation.

These are acceptance gates, not completed measurements or a board-specific wiring plan.

The optional [parametric prototype enclosure](../hardware/enclosure/README.md) is a mechanical artifact, not a verified fit or board power approval.

## Primary references

- [Espressif ESP32-S3 USB OTG development board](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-usb-otg/user_guide.html) — example host/device routing and current limiting.
- [Espressif ESP32-S3 schematic checklist](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html) — native USB GPIO19/GPIO20.
- [Espressif ESP32-S3 USB Host library](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/peripherals/usb_host.html) — host controller API and Full Speed support.
- [Texas Instruments TPS2111A](https://www.ti.com/product/TPS2111A) — power multiplexing and reverse/cross-conduction protection.
- [Pinned SummerCart64 FT232H EEPROM](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/fw/ftdi/ft232h_config.xml) — device configuration and advertised power.
