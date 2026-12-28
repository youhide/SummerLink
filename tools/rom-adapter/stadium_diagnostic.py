#!/usr/bin/env python3
"""Local, inert controller-read trampoline for the exact Stadium US Rev 2 image.

Diagnostic only: no network, gameplay or save changes. No usable online patch.
"""
import argparse
import struct
import zlib

from patch import digest, publish, read_rom
from stadium import audit, encode_jal

CAVE_ROM = 0x1F70
CAVE_VRAM = 0x80001370
CALL_ROM = 0x66E4
CALL_VRAM = 0x80005AE4
ORIGINAL_TARGET = 0x80058FD4
MASK = 0xffffffff


def checksum_6103(rom):
    """Compute the CIC 6103 IPL3 ROM-header integrity checksum.

    Algorithm reference: https://n64dev.org/n64crc.html
    Only the known 6103 variant is accepted; no bootcode changes.
    """
    if len(rom) < 0x101000 or zlib.crc32(rom[0x40:0x1000]) != 0x0B050EE0:
        raise ValueError("Expected CIC 6103 bootcode fingerprint")
    return checksum_words(word for (word,) in struct.iter_unpack(">I", rom[0x1000:0x101000]))


def checksum_words(words):
    seed = (0x78 * 0x6C078965 + 1) & MASK
    total = carry = xor = rotate = compare = mixed = seed
    for word in words:
        new_total = total + word
        if new_total > MASK:
            carry = (carry + 1) & MASK
        total = new_total & MASK
        xor ^= word
        shift = word & 31
        rotated = ((word << shift) | (word >> ((32-shift)&31))) & MASK
        rotate = (rotate + rotated) & MASK
        # The actual 6103 IPL3 uses SLTU(accumulator, word), then takes
        # the rotation branch when false, including equality. Some legacy
        # checksum utilities use > instead of >= and fail on Rev 2.
        compare ^= rotated if compare >= word else total ^ word
        mixed = (mixed + (rotate ^ word)) & MASK
    return ((total ^ carry) + xor) & MASK, ((rotate ^ compare) + mixed) & MASK


def branch_target(word, pc):
    op = word >> 26
    if op in (2, 3):
        return ((pc + 4) & 0xf0000000) | ((word & 0x03ffffff) << 2)
    if op in (1, 4, 5, 6, 7, 20, 21, 22, 23) or (16 <= op <= 19 and (word >> 21) & 31 == 8):
        displacement = (word & 0xffff) - (0x10000 if word & 0x8000 else 0)
        return (pc + 4 + displacement * 4) & MASK
    return None


def make_diagnostic(rom):
    audit(rom)  # exact revision and all 21 original static call sites
    if checksum_6103(rom) != struct.unpack_from(">II", rom, 0x10):
        raise ValueError("Original header checksum mismatch")
    if any(rom[CAVE_ROM:CAVE_ROM+16]):
        raise ValueError("Mapped pad is not zero-filled")
    # Public segment map has a 16-byte padding range at ROM 0x1f70.
    # The previous function returns at 0x1f5c, followed by its zero delay
    # slot and alignment padding. Reject a different boundary.
    if struct.unpack_from(">I", rom, CAVE_ROM-20)[0] != 0x03e00008 or any(rom[CAVE_ROM-16:CAVE_ROM]):
        raise ValueError("Unexpected preceding return/padding boundary")
    for offset in range(0x1000, 0x70000, 4):
        word = struct.unpack_from(">I", rom, offset)[0]
        target = branch_target(word, offset + 0x80000400 - 0x1000)
        if target is not None and CAVE_VRAM <= target < CAVE_VRAM+16:
            raise ValueError("Unexpected existing direct branch into padding")
    modified = bytearray(rom)
    # Tail jump preserves all registers, including the JAL-produced return
    # address. The original controller call's own delay slot is unchanged.
    struct.pack_into(">I", modified, CALL_ROM, encode_jal(CALL_VRAM, CAVE_VRAM))
    struct.pack_into(">II", modified, CAVE_ROM,
                     encode_jal(CAVE_VRAM, ORIGINAL_TARGET) ^ (1 << 26), 0)
    struct.pack_into(">II", modified, 0x10, *checksum_6103(modified))
    return bytes(modified)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source")
    parser.add_argument("output")
    args = parser.parse_args()
    try:
        source = read_rom(args.source)
        result = make_diagnostic(source)
        publish(args.output, result)
        print("Local inert diagnostic created; SHA-256", digest(result))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"Diagnostic rejected: {exc}\n")


if __name__ == "__main__":
    main()
