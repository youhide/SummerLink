#!/usr/bin/env python3
"""Private runtime allocation and native ROM-DMA probe, never a hardware release."""
import argparse
import pathlib
import struct
from patch import digest,publish,read_rom
from stadium import encode_jal
from stadium_diagnostic import branch_target,checksum_6103
from stadium_clock_diagnostic import BASE,make_clock_diagnostic

# Original section fingerprints. All are new code, not game routine copies.
SECTIONS={
 "entry":(0x54444,"3d1f90b0b4ad93044e716c803721bb78f7fc176d7ff55b65626cd3d02797ec27"),
 "init":(0x567B4,"2f392291ab13096fabf599f6dda13b1d49ef3d43106925207b2eb3e5c2486fb6"),
 "rom":(0x56B24,"4754d6356ac17e6a4bb2989f4aa3624b8403ccc89b247005e8fc0c530db688f4"),
 "ram":(0x57364,"ebf4847e715491c64d60f5f6489663dc082f89df09a838fc61244dec259e5008"),
 "dma":(0x59ED4,"7dd0144a22737dc54b7548e076aa6954ee8e73a92fad9c6356544a7668835877"),
 "cache_args":(0x5B614,"fe76f408c4178a9e4f5c158261d8dec0b3957e8ecc0481959ba8748c005ac210"),
 "cache":(0x5BC84,"f2c9e397a228a524fa249d4bd4eb565ab384b870a5aab857cd433755c96ba20e"),
 "run":(0x5DBE4,"32073fb5e8b3ad2c7226552a4f89f56ac16906ebc58243f58cf763b09fe91cb3"),
 "return":(0x5EE24,"a927eb269ad1dd7fa5a559ad2dad108ad8bd3fb3725eaab75293a685d94a6828"),
}
PROBE_SHA="c0af136209c1480af92d8d0e2d0992f73f204247fb4e5e74121e6b9b47fdae82"
PROBE_ROM=0x1FE2000
PROBE_SIZE=0x100

def make_runtime_diagnostic(source,input_dir,clock_dir,loader_dir):
    previous=make_clock_diagnostic(source,input_dir,clock_dir)
    output=bytearray(previous)
    for name,(off,sha) in SECTIONS.items():
        if any(source[off:off+12]) or any(previous[off:off+12]) or struct.unpack_from(">II",source,off-8)!=(0x03E00008,0):
            raise ValueError("Unsafe runtime loader padding")
        payload=(loader_dir/(name+".bin")).read_bytes()
        if len(payload)!=12 or digest(payload)!=sha:
            raise ValueError("Unexpected original loader code")
        output[off:off+12]=payload
    for pos in range(0x1000,0x66D00,4):
        target=branch_target(struct.unpack_from(">I",source,pos)[0],pos+BASE)
        if target is not None and any(a+BASE<=target<a+BASE+12 for a,_ in SECTIONS.values()):
            raise ValueError("Incoming branch into loader padding")
    # Public segment map identifies padding after 0x1FE1050. Reserve the
    # exact region and reject every non-filler byte before any payload write.
    if any(x!=0xff for x in previous[PROBE_ROM:PROBE_ROM+PROBE_SIZE]):
        raise ValueError("Runtime ROM probe area is not filler")
    probe=(loader_dir/"probe.bin").read_bytes()
    if len(probe)!=PROBE_SIZE or digest(probe)!=PROBE_SHA:
        raise ValueError("Unexpected original runtime probe")
    output[PROBE_ROM:PROBE_ROM+PROBE_SIZE]=probe
    # MainPool_Init's public symbol/actual call metadata shows the two
    # LUI a1 delay-slot words for 4/6 MiB. Both diagnostic paths cap at
    # 0x803f0000, reserving the top 64 KiB of the minimum physical 4 MiB.
    for pc,old in ((0x80002F90,0x3C058060),(0x80002FA8,0x3C058040)):
        off=pc-BASE
        if struct.unpack_from(">I",source,off)[0]!=old:
            raise ValueError("Pool boundary revision mismatch")
        struct.pack_into(">I",output,off,0x3C05803F)
    pc=0x8003759C
    off=pc-BASE
    if struct.unpack_from(">I",source,off)[0]!=encode_jal(pc,0x8004AE80):
        raise ValueError("ROM init call revision mismatch")
    struct.pack_into(">I",output,off,encode_jal(pc,SECTIONS["entry"][0]+BASE))
    struct.pack_into(">II",output,0x10,*checksum_6103(output))
    return bytes(output)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("source","input_dir","clock_dir","loader_dir","output"):
        p.add_argument(name,type=pathlib.Path)
    a=p.parse_args()
    try:
        result=make_runtime_diagnostic(read_rom(a.source),a.input_dir,a.clock_dir,a.loader_dir)
        publish(a.output,result)
        print("Private runtime probe diagnostic SHA-256",digest(result))
    except (OSError,ValueError) as exc:
        p.exit(1,f"Runtime diagnostic rejected: {exc}\n")
if __name__=="__main__":
    main()
