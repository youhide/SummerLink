# Pokémon Stadium semantic bridge

> [!CAUTION]
> Engineering source build only. No qualified physical board or active real
> PI retail runtime is distributed. Do not connect hardware until the
> [electrical review](hardware.md) has passed. Logical shutdown does not
> isolate VBUS. This profile is not a consumer flashing procedure.

The exact-revision native retail game owns its own battle state. Before the
battle, both peers use confirmed SLN3 menu inputs. The cartridge announces
an explicit `SLB0` frontier at the transition into the battle. Both
bridges must agree on the same session, complementary roles and confirmed
menu frontier; raw SI network traffic is no longer accepted as battle input.

| Local cartridge packet | Bridge transport | Meaning |
|---|---|---|
| SLB0 | SLH1 | One-way battle phase, authenticated heartbeat and matching menu frontier |
| SAC1 | SAX1 | The original game's legal move, forced action or roster decision |
| SLT0 OUTCOME / END | SLT2 | Same authoritative outcome, final semantic decision frontier and intentional end |
| SLT0 CONFIRM | Via SC64 application delivery | Remote terminal agreement; native game waits for this before original battle return |

Each network domain is HMAC-authenticated through the established session's
fresh complementary nonces, explicit roles and sequence counters. Old or
forged packets do not refresh heartbeat liveness. Neither cryptographic
authentication nor the stable state digest makes an untrusted opponent's
game implementation trustworthy: this is cooperative engineering, not
an anti-cheat protocol.

The SLT2 terminal includes the exact final semantic decision number, not
the menu poll count. A terminal datagram may overtake an acknowledgement
for the already-offered final action: that decision may still complete,
but any new action beyond the terminal frontier is refused. This fixes a
real asynchronous regional-routing race.

### Closing the menu frontier without dropping its last input

A peer can finish its last raw menu poll before the other peer has received
that exact input window. The phase marker must therefore not erase the final
outbound window. Both the Linux fixture and firmware retain one validated,
immutable local menu window and, after local phase entry, retry only those
exact bytes every 20 ms using fresh authenticated envelopes. A signed
peer phase with the same consumed frontier stops the retry. No new raw
input is accepted or delivered to a cartridge after its local phase marker;
no missing input is synthesized. A wrong phase frontier, conflicting input
or expired peer still stops the session. This is a one-way closing barrier,
not a return to raw controller netplay.

The deterministic failure regression suppresses every final raw transmission
from the faster peer, then deliberately omits the first three frozen-window
retries. Before this fix, the lagging peer timed out after about five seconds.
Afterward both direct and actual encrypted regional loopback process tests
recover with either role faster, consume exactly the eight offered raw pairs,
and complete a mutually authenticated semantic decision. The slow peer's
final poll recovered in roughly 62 ms in the measured test (not Internet or
physical-cartridge latency). The retained tail stops after phase confirmation.

Current action retries are 25 ms rather than 50 ms, retained ACK retries
50 ms rather than 100 ms. The pending-decision retry schedule uses 40 current-action, 20 retained-ACK
and four heartbeat packets per second, plus low-rate control. Fresh
decisions can trigger immediate sends; the existing hard 120-packet/s
regional role cap remains authoritative.
Frozen menu traffic is exclusive with active semantic decisions. Quicker
retransmission does not predict choices or bypass state agreement.

The bridge uses a bounded current decision and a retained prior
acknowledgement, never an unbounded queue. The cartridge host retains at
most two semantic messages to support actual FTDI packet coalescing. A
decision can reach the original game only after both choices, the same
canonical pre-state identity and mutual receipt are established. Conflicting
signed phase, action and terminal records fail closed. The native runtime
allows at most 120 seconds for a decision and 30 seconds for terminal
agreement; heartbeats every 250 ms remain independent of game choices and
stop a lost peer after five seconds. The local frame loop continues to
service the bridge during ordinary independent rendering. No network
key enters the cartridge.

The exact same portable `src/stadium_bridge.c` implementation is used by
the Linux native emulator fixture and the ESP-IDF profile. Its portable
regression completes 32 role-owned decisions, an explicit forced
replacement, a 30-second human-choice pause and deliberately omitted
datagrams and mutual terminal confirmation; signed conflicting phase,
pre-state and outcome tests verify no delivery. The same test passed
with OpenSSL on one peer and the official IDF Mbed TLS 3.6.3 source
built natively on the other.

## Source-only engineering build

Use the pinned official ESP-IDF v5.4.2 environment and the
[installation source-build function](getting-started.md#2-build-from-source-no-board-connected).
Select `build_profile stadium` only for offline compilation. The profile
requires USB-probe and LAN flags, disallows the regional and encrypted
relay flags, uses an 8 KiB main-task stack and is disabled by default.
The local UART parser explicitly requires the literal `STADIUM` transport
selection; it does not accept `DIRECT`, `RELAY` or `RELAY_ENCRYPTED` in
this profile. Local START and every electrical gate remain mandatory.
No initial credentials are embedded in firmware. The official pinned
ESP-IDF v5.4.2/Xtensa 14.2 source build after the phase-tail fix produced an 848,576-byte firmware
image (19% application partition free) and linked the semantic bridge,
frozen menu retransmission helpers and host mailbox symbols; the five pre-existing firmware profiles were previously
rebuilt successfully with the Stadium feature excluded. The ordinary
encrypted profile was rebuilt again after adding the distinct regional
Stadium mode; it still excludes the semantic bridge. No binary is
distributed or flashed.

The [private retail native acceptance](stadium-native-cartridge.md) uses two
actual Linux emulators of the exact revision, a virtual SC64 peripheral
and the shared bridge over real authenticated UDP. The full six-rental native replication completed 37 decisions, 74 original
commits, ten distinct KOs and matched authoritative state despite 1,873
omitted semantic datagrams and different independent frame counts. The
explicit terminal application message reached and was acknowledged by
both native games. Source code may be built without any commercial ROM. Private diagnostic images are generated
only from a user-supplied canonical revision. No ROM, patched binary,
game assets or hardware firmware image is published here.

The separate [encrypted Stadium regional mode](stadium-regional.md) carries
these same authenticated messages inside SLE1/SLR2. Direct and regional
profiles cannot fall back to one another. Remaining gates are actual
private-NIC operation, physical board qualification, PI/SC64/FTDI timing,
interactive human-player bench testing, reviewed retail activation and
public Internet/discovery deployment review.
