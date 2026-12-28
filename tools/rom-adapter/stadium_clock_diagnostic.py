#!/usr/bin/env python3
"""Private exact-revision resident clock diagnostic; not a hardware release."""
import argparse
import pathlib
import struct

from patch import digest, publish, read_rom
from stadium import clock_redirect_plan, audit
from stadium_diagnostic import branch_target, checksum_6103
from stadium_input_diagnostic import make_input_diagnostic

# Original linked sections, offset after the previous function's return delay.
SECTIONS = {
    "common": (0x8EA4,28,"44362a1ccd9d52852ef03d8dcbe8cef89ad279f3d6cf1c87a73fd7e1583afe85"),
    "inactive": (0x6094,12,"d3926e9e82def20d38cafab84acff6875edb5249a55cc5973417838431be58e8"),
    "random": (0xC044,12,"d0ec2cb361a0fb9f566dd5e030bc5379039d075e9af4f3d7c3a85b671dea372d"),
    "accuracy": (0xE584,12,"ee9a28cac253882bdf101c8699f8775543f5b3a3ba76ca5e428e40289ae5a4ef"),
    "ai": (0x1BD64,12,"ecec2adbd5a1201187b2398aa6bf4ac0b948d2472a892118bbc8ae87991374ab"),
    "shift": (0x2C1D4,12,"876921b81ea532ad66efcb9b494cef7364bd988e5b098f66504672c24c030756"),
    "store": (0x2FEB4,12,"ff48247acd1dc316c0887d7e5d46004c4217521c22283da68cea5fed00286350"),
    "increment": (0x4BA74,12,"1f33c96e75f62c9bd2c69127b089f219373acefa8f0cfbab5e37035b2677ed5f"),
    "return": (0x50AC4,8,"9f2a6845f2522ac2eb4f41ebcb38abb8f6a9ea7bbba394ba6b61903c738d79ac"),
    "inactive_finish": (0x59B44,12,"ce8271aa22fa611c14952b90899da2f0975186857b5ff186601038f791685f09"),
}
STATE = ((0x518D4,8),(0x519D4,8),(0x51CF4,8))
BASE=0x7FFFF400

def verify_clock_pads(source, original_diagnostic):
    ranges=[(off,size) for off,size,sha in SECTIONS.values()]+list(STATE)
    for i,(off,size) in enumerate(ranges):
        if any(source[off:off+size]) or any(original_diagnostic[off:off+size]):
            raise ValueError("Clock pad not reserved by the exact diagnostic")
        if struct.unpack_from(">II",source,off-8)!=(0x03E00008,0):
            raise ValueError("Clock pad does not follow a return and delay slot")
        for a,b in ranges[:i]:
            if off<a+b and a<off+size:
                raise ValueError("Clock pad overlap")
    for pos in range(0x1000,0x66D00,4):
        target=branch_target(struct.unpack_from(">I",source,pos)[0],pos+BASE)
        if target is not None and any(a+BASE<=target<a+BASE+b for a,b in ranges):
            raise ValueError("Direct resident branch enters clock padding")

def make_clock_diagnostic(source,input_dir,clock_dir):
    audit(source)
    original=make_input_diagnostic(source,*[(input_dir/x).read_bytes() for x in ("text.bin","inactive.bin","trap.bin")])
    verify_clock_pads(source,original)
    output=bytearray(original)
    for name,(offset,size,sha) in SECTIONS.items():
        path=clock_dir/(name+".bin")
        with path.open("rb") as f:
            payload=f.read(size+1)
        if len(payload)!=size or digest(payload)!=sha:
            raise ValueError("Unexpected original clock section")
        output[offset:offset+size]=payload
    entries=[SECTIONS[name][0]+BASE for name in ("random","accuracy","ai")]
    for offset,word in clock_redirect_plan(source,entries):
        struct.pack_into(">I",output,offset,word)
    struct.pack_into(">II",output,0x10,*checksum_6103(output))
    return bytes(output)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("source","input_dir","clock_dir","output"):
        p.add_argument(name,type=pathlib.Path)
    a=p.parse_args()
    try:
        result=make_clock_diagnostic(read_rom(a.source),a.input_dir,a.clock_dir)
        publish(a.output,result)
        print("Private native clock diagnostic SHA-256",digest(result))
    except (OSError,ValueError) as exc:
        p.exit(1,f"Clock diagnostic rejected: {exc}\n")
if __name__=="__main__":
    main()
