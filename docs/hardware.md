# ESP32-S3 board and USB host review

The ESP32-S3 is the intended bridge family because it has Wi-Fi and a native Full Speed USB OTG controller. A module memory-capacity label does not establish the functionality, power routing or USB-C role of a particular development board. Two USB-C connectors and no soldered headers can be convenient, but they are not evidence of safe host support. A solder-free setup is plausible only when the board already exposes both required data paths and a reviewed host-power path; otherwise a host-capable board or proper external host-power interface is required.

![Board-agnostic data paths and power gate](../assets/board.svg)

## Required paths (not a wiring or power-design approval)

- Local setup uses UART0 at 115200 8N1. Verify that one port really reaches a USB-to-UART bridge connected to UART0. A label such as UART, COM or USB-to-TTL is a clue, not a substitute for the board schematic.
- Cartridge data uses the native USB OTG controller, with native D- on GPIO19 and D+ on GPIO20, connected to the cartridge's FT232H USB device through the board's reviewed host-capable path. The ESP32-S3 host is Full Speed; the actual SummerCart64 enumeration/fallback remains untested. A USB-to-UART bridge cannot substitute for that OTG endpoint.
- The native OTG and native USB Serial/JTAG functions share the internal PHY. The independent UART bridge is the intended setup/diagnostic channel while OTG is hosting the cartridge.

## USB-C and VBUS gate

Before plugging an ESP32-S3 development board into SummerCart64, obtain its exact model/revision and schematic. Check the native-USB connector's CC role circuitry, host-mode D+/D- routing, how VBUS is generated or switched, current limiting, overcurrent behavior and reverse-current isolation between connectors and the board power supply. A board designed only to **receive** USB-C power may have sink CC termination and no safe 5 V host output, even when the native OTG data pins are connected. A standard USB-C cable cannot create the missing host role or power supply.

The upstream SC64 FT232H EEPROM advertises a bus-powered device with 500 mA maximum configuration power. That is not a measurement of the assembled cartridge's consumption. Do not assume the second connector supplies a safe host VBUS or combine power sources through unreviewed adapters. The firmware's logical root-port disable is also not proof that external VBUS is switched off.

A useful reference is Espressif's own ESP32-S3-USB-OTG development board, which explicitly includes host/device data routing and a current-limited host-power path. Generic dual-USB-C dev boards may differ. No board-specific pinout, soldering plan or physical power connection is approved by this document. Review the actual board first.

The optional [parametric prototype enclosure](../hardware/enclosure/README.md) is a mechanical artifact, not a verified fit or board power approval.

## Primary references

- [Espressif ESP32-S3 USB OTG development board](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-usb-otg/user_guide.html) — example host/device routing and current limiting.
- [Espressif ESP32-S3 schematic checklist](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html) — native USB GPIO19/GPIO20.
- [Espressif ESP32-S3 USB Host library](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32s3/api-reference/peripherals/usb_host.html) — host controller API and Full Speed support.
- [Pinned SummerCart64 FT232H EEPROM](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/fw/ftdi/ft232h_config.xml) — device configuration and advertised power.
