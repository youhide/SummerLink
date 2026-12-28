# Software licensing

The original SummerLink software uses the following SPDX identifiers:

| Scope | License |
| --- | --- |
| Original firmware, portable C libraries, clients, adapters and tools in `firmware/`, `src/`, `adapters/`, `tools/`, `examples/`, `scripts/`, `tests/` and the root `Makefile` | [GPL-3.0-only](LICENSES/GPL-3.0-only.txt) |
| Original server implementation in `server/src/`, Rust server integration tests in `server/tests/*.rs`, and server crate manifest | [AGPL-3.0-only](LICENSES/AGPL-3.0-only.txt) |
| Original portable C client/interop fixtures in `server/tests/*.c` | [GPL-3.0-only](LICENSES/GPL-3.0-only.txt) |

The scope applies to original software source and associated build metadata, not to third-party material contained or referenced within these paths. Existing third-party terms and notices remain applicable. Documentation, illustrations, media and hardware designs are outside this software licensing grant unless explicitly stated otherwise.

Both licenses are **version 3 only**, not version 3 or later. The unmodified license texts are supplied in [GPL-3.0-only.txt](LICENSES/GPL-3.0-only.txt) and [AGPL-3.0-only.txt](LICENSES/AGPL-3.0-only.txt), from the [GNU General Public License](https://www.gnu.org/licenses/gpl-3.0.txt) and [GNU Affero General Public License](https://www.gnu.org/licenses/agpl-3.0.txt). The relevant license terms govern distribution, corresponding source, notices and (for AGPL software) remote network interaction.

## Games and other third-party material

No Nintendo or other commercial game ROM, original game asset, proprietary firmware, trademark, or recording is granted a license by SummerLink. The retail adapter source is original software; its license does not authorize redistribution of an original or modified commercial ROM. Use independently obtained, lawful game files. Generate required game-specific artifacts locally.

## Dependency review

The current locked server dependency graph for the Linux x86-64 target declares the following:

- Direct: `aes-gcm 0.10.3`, `hmac 0.12.1`, and `sha2 0.10.9` declare Apache-2.0 or MIT alternatives.
- Transitive: most declare MIT or Apache-2.0 alternatives; `generic-array 0.14.7` declares MIT and `subtle 2.6.1` declares BSD-3-Clause. `version_check 0.9.5` uses the older MIT/Apache-2.0 metadata notation.

The declarations were inspected with `cargo metadata --locked --filter-platform x86_64-unknown-linux-gnu`. They do not replace the individual upstream notices, license files or review of other target-specific artifacts.

External tools and frameworks retain their own licenses:

- [ESP-IDF v5.4.2](https://github.com/espressif/esp-idf/tree/v5.4.2) uses Apache-2.0 at the framework root. Individual components, binary libraries and associated toolchains may have separate terms.
- [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) provides Apache-2.0 or GPL-2.0-or-later options; embedded tools use the ESP-IDF component version.
- [OpenSSL](https://github.com/openssl/openssl) and the official [libdragon SDK](https://github.com/DragonMinded/libdragon) are independently obtained build/test dependencies. The pinned libdragon repository root carries the Unlicense; separately sourced components retain their own terms.
- [Gopher64](https://github.com/gopher64/gopher64) is an independent emulator used as a separate process, not bundled with SummerLink. Its upstream repository includes GPLv3 terms.
- [Mupen64Plus](https://github.com/mupen64plus/mupen64plus-core) is an independent emulator used by development harnesses. Its upstream license material includes GPLv2 terms. Specific components must be checked for any GPL-2.0-only restrictions before distributing linked or combined harness binaries.

This inventory is a source-level review, not a comprehensive distribution compatibility conclusion. No identified dependency declares GPL-2.0-only in the inspected Rust Linux graph. Before a binary or firmware distribution, review the actual selected components, notices, corresponding-source obligations, vendor binary terms, and any linked test harnesses. Do not distribute combined emulator-linked binaries until those terms are resolved.

Licensing original source is not physical hardware qualification or a consumer release.
