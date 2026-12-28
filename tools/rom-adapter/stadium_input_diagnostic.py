#!/usr/bin/env python3
"""Local emulator-only Stadium controller override (default inert)."""
import argparse
from pathlib import Path
import struct

from patch import digest, publish, read_rom
from stadium import encode_jal
from stadium_diagnostic import branch_target, checksum_6103, make_diagnostic

PAYLOAD_SHA = "9fa7b3725d38f1a64357d4742bbeef3b77fbda75c1ce4834b24c0ac8649d484b"
INACTIVE_SHA = "b2a5d0900a6f7d976a42da9cb870b528bdda4aca98be440bb6349e7fbfec4c0c"
TRAP_SHA = "ef975eafa006328a82bc7e936e2f69b1e2b1e610c86cd8c355e984491185406e"
# offset, size, return instruction distance preceding pad
PADS = ((0x11B0,16,20),(0x599A0,96,8),(0x52BF0,16,8),(0x5C550,16,8))


def verify_pads(source):
    for off,size,distance in PADS:
        if any(source[off:off+size]) or struct.unpack_from(">I",source,off-distance)[0]!=0x03e00008:
            raise ValueError("Unexpected pad boundary")
        if any(source[off-distance+4:off]):
            raise ValueError("Unexpected return delay/alignment padding")
        pc=off+0x80000400-0x1000
        for pos in range(0x1000,0x70000,4):
            target=branch_target(struct.unpack_from(">I",source,pos)[0],pos+0x80000400-0x1000)
            if target is not None and pc<=target<pc+size:
                raise ValueError("Direct branch enters proposed pad")


def make_input_diagnostic(source,payload,inactive,trap):
    if len(payload)!=96 or digest(payload)!=PAYLOAD_SHA or len(inactive)!=16 or digest(inactive)!=INACTIVE_SHA or len(trap)!=8 or digest(trap)!=TRAP_SHA:
        raise ValueError("Unexpected original assembled payload")
    output=bytearray(make_diagnostic(source))
    verify_pads(source)
    # Original read remains the inert diagnostic. Queue release is wrapped,
    # so replacement occurs after the raw SDK read and before game processing.
    struct.pack_into(">I",output,0x66EC,encode_jal(0x80005AEC,0x80058DA0))
    output[0x599A0:0x599A0+96]=payload
    output[0x52BF0:0x52BF0+16]=inactive
    output[0x5C550:0x5C550+8]=trap
    struct.pack_into(">II",output,0x10,*checksum_6103(output))
    return bytes(output)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for arg in ("source","payload","inactive","trap","output"):
        parser.add_argument(arg)
    args=parser.parse_args()
    try:
        source=read_rom(args.source)
        with Path(args.payload).open("rb") as f:
            payload=f.read(97)
        with Path(args.inactive).open("rb") as f:
            inactive=f.read(17)
        with Path(args.trap).open("rb") as f:
            trap=f.read(9)
        output=make_input_diagnostic(source,payload,inactive,trap)
        publish(args.output,output)
        print("Local emulator-only input diagnostic created; SHA-256",digest(output))
    except (OSError,ValueError) as exc:
        parser.exit(1,f"Input diagnostic rejected: {exc}\n")


if __name__=="__main__":
    main()
