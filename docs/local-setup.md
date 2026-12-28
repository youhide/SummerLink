# Local provisioning

SummerLink firmware has no compiled Wi-Fi credentials, peer address, UDP ports, player index, session ID or shared authentication key. The same enabled LAN firmware image can be configured for either player at runtime. Optional [owner-local paired provisioning](../server/pair.md#direct-lan-without-a-server) creates matching Direct-only UART field streams with a fresh shared key, without a server or hardware access. START remains manual.

The UART setup runs only when USB host support is explicitly enabled in the firmware build. The default build does not start USB host or Wi-Fi. Before any field test, complete the [board and power review](hardware.md).

## Local authorization

Use the board's independently verified UART0 bridge (not the native USB OTG port), with a serial terminal set to **115200 baud, 8 data bits, no parity, 1 stop bit, no flow control, local echo off**. The firmware prints fixed prompts and never prints or echoes entered values. Do not send real credentials to an issue, chat, build log or public repository.

For a LAN-enabled firmware, enter one field per line. If the optional regional transport was enabled at build time, the first field is `DIRECT` or `RELAY`; a direct-only build starts with the SSID as usual. The separate encrypted-only profile instead accepts only `RELAY_ENCRYPTED`, rejects DIRECT/RELAY, and requires the SLB2 private room provisioning described in the [encrypted engineering guide](encrypted-private-first-run.md). A restart retains this mode restriction.

| Prompt | Accepted value |
|---|---|
| Wi-Fi SSID | 1–32 bytes, no control characters |
| WPA2 passphrase | 8–63 printable ASCII bytes; not echoed |
| Peer or regional IPv4 | Numeric RFC1918 address: 10/8, 172.16/12 or 192.168/16 |
| Local UDP port | 1024–65535, blank uses 42464 |
| Peer or regional UDP port | 1024–65535, blank uses 42464 |
| Local player | Exactly 0 or 1 |
| Fresh game session | Nonzero hexadecimal value, up to 16 digits (optional 0x prefix) |
| Fresh shared session key | Exactly 64 hexadecimal digits from a cryptographic random generator; not echoed |

The peer must also be a different unicast address on the same directly connected private subnet after DHCP. Network, broadcast, public/routed and self addresses cannot arm the socket. The entire connected prefix must be private, and the socket binds the verified local station address. DHCP notifications and a periodic 100 ms check revalidate the address and mask; changes stop the active session. An unchanged lease renewal does not by itself stop play. Use complementary player roles and peer/local ports on both bridges, with the same fresh session value configured in both cooperating games. Generate a fresh key privately (for example, with a local `openssl rand -hex 32` command in a terminal without capture), and share it securely out of band between the two bridges. Do not use an ordinary passphrase, a repeated key or a session ID as a substitute. The key authenticates LAN traffic; the session ID alone does not. See [authenticated LAN sessions](authentication.md).

In optional RELAY or RELAY_ENCRYPTED mode, enter two additional fields after the independent game key: the regional room identifier (1–16 lowercase letters, digits or hyphens, not starting with a hyphen), and the distinct 64-digit regional role key. The room, role and session must match an issued regional credential, not the invitation token. Both keys must be different. The regional address must still be on the directly connected private subnet. This is a compile-tested firmware path; the server provides an explicit [private-LAN listener](../server/private-lan.md), but actual private-interface and physical bridge interoperability remain unverified. See [regional mode](relay-mode.md).

For two RELAY-mode players, the [owner-local paired provisioning helper](../server/pair.md) generates the exact field sequence for both UART setups without placing START in either file.

At the confirmation prompt:

- **START** authorizes the local action: initialize the station and USB host for this session. A probe-only build asks for START without collecting any network fields.
- **RESTART** discards the entire form and begins again.
- **ABORT** (or Control-C / Control-D anywhere) clears the setup and leaves Wi-Fi and USB host stopped.
- Five minutes without completing authorization expires the setup. A new setup requires a reboot; there is no automatic fallback or stored network.

After START, UART input is no longer parsed as configuration. Control-C or Control-D terminates the active session; bounded input polling only looks for those abort characters. The client stops issuing new USB commands, closes its UDP socket, stops/deinitializes Wi-Fi, and requests logical USB root-port disable while draining old transfers. This is not a guarantee of physical VBUS removal on an arbitrary board: only the reviewed board power path or physically disconnecting power can ensure that. Reboot for a new setup with a fresh agreed session ID and shared key. Connection timeout, Wi-Fi loss, USB fault, conflicting input or idle expiry also terminates without automatic replay or rearm.

## Data handling

Configuration state, password and shared-key entry buffers are volatile and explicitly cleared on cancel, restart, timeout or consumption. The runtime Wi-Fi configuration copies the credentials into the driver, clears the temporary station structure, disables Wi-Fi NVS configuration and selects RAM storage. The SDK may use NVS for unrelated radio calibration; the application never saves a network password or erases NVS automatically. Driver-managed serial and Wi-Fi RAM may temporarily contain copies; this is not protection against a physical RAM inspection.

The shared game key and optional regional role key are used in separate RAM-only HMAC sessions and explicitly cleared when the session stops. There are no credential or key Kconfig values, default passwords, startup files, or generated credential-bearing firmware artifacts. Setup messages contain fixed prompts only. Wi-Fi diagnostics are reduced and the application does not log the user-provided SSID, passphrase, peer address, session ID or shared key. A terminal with local echo or capture enabled could still record typed information; configure the terminal locally.

## Validation

The portable parser is tested on Linux for field limits, overflow, backspace/CRLF, invalid control characters, decimal ports, hexadecimal counters, private IPv4 and subnet validation, exact 64-digit secret parsing, explicit mode selection, independent role key, explicit START, abort/restart, timeout, one-time consumption and clearing. A deterministic randomized test processes 512 setup streams; 443 exercise control-character aborts, checking bounded state and clearing. UART and Wi-Fi behavior have not been tested on hardware.
