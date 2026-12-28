#!/usr/bin/env python3
"""Private emulator-only native cartridge runtime images; no hardware release."""
import argparse
import pathlib
import os
import stat
import struct
from patch import digest,publish,read_rom
from stadium_diagnostic import checksum_6103,branch_target
from stadium import encode_jal
from stadium_runtime_diagnostic import make_runtime_diagnostic,SECTIONS,PROBE_ROM

RUNTIME_SHA="56e4f4d8e1142bad4efde7516040571a61ad26e738e49894542a88e2668a8f8a"
MOCK_SHA="d6b11a7dea63497a9fcf8e37409f0a01917aaa969194bbfd98da9025184dd61d"
GATE_SHA="828a494d45b368cea561419da6696d40f97891ba919530da8d9982dc53b0d6d4"
ANIMATION_SHA="e698b981bec909921ef46820a60277c6f96f5ebd697345f7d61a0fb1d0713cb4"
FULL_LOADER={
    "ram":"8db9fec1964df3945f22d83b0d74ed22ccb4a1336dddd1337410910f147844b7",
    "cache_args":"9ea8a64f27d79216fba7fcc01e845c1aa6a98a3e6626499c3466d5dc80649d01",
}
def make_retail(source,input_dir,clock_dir,probe_dir,full_dir,payload_dir,configuration=None):
    output=bytearray(make_runtime_diagnostic(source,input_dir,clock_dir,probe_dir))
    if any(b!=255 for b in source[PROBE_ROM:PROBE_ROM+0x10000]):
        raise ValueError("Runtime area is not exact ROM filler")
    for name,(offset,sha) in SECTIONS.items():
        p=(full_dir/(name+".bin")).read_bytes()
        if len(p)!=12 or digest(p)!=FULL_LOADER.get(name,sha):
            raise ValueError("Unexpected original full runtime loader")
        output[offset:offset+12]=p
    p=bytearray((payload_dir/("mock.bin" if configuration is not None else "runtime.bin")).read_bytes())
    if len(p)!=0xf034 or digest(p)!=(MOCK_SHA if configuration is not None else RUNTIME_SHA) or any(p[0xf000:0xf034]):
        raise ValueError("Unexpected inactive native runtime payload")
    if configuration is not None:
        role,session=configuration
        if role not in (0,1) or not 0<session<=0xffffffffffffffff:
            raise ValueError("Invalid test role/session")
        struct.pack_into(">4I",p,0xf000,0x534c4346,role,session>>32,session&0xffffffff)
    p.extend(bytes(0x10000-len(p)))
    output[PROBE_ROM:PROBE_ROM+0x10000]=p
    gate=(payload_dir/"gate.bin").read_bytes()
    if len(gate)!=48 or digest(gate)!=GATE_SHA:
        raise ValueError("Unexpected original native input gate")
    output[0x599a0:0x599a0+96]=gate+bytes(96-len(gate))
    # Every direct Count call in the exact battle fragment's code range.
    # The three baseline targets already redirect; animation uses an independent
    # domain and the second AI call joins the existing AI domain.
    from stadium_clock_diagnostic import BASE
    pads=((0x50D54,12),(0x5F024,8))
    for off,n in pads:
        if any(source[off:off+n]) or any(output[off:off+n]) or struct.unpack_from(">II",source,off-8)!=(0x03E00008,0):
            raise ValueError("Unsafe animation clock pad")
    for pos in range(0x1000,0x66D00,4):
        target=branch_target(struct.unpack_from(">I",source,pos)[0],pos+BASE)
        if target is not None and any(a+BASE<=target<a+BASE+n for a,n in pads):
            raise ValueError("Incoming branch into animation clock pad")
    animation=(payload_dir/"animation-clock.bin").read_bytes()
    if len(animation)!=12 or digest(animation)!=ANIMATION_SHA:
        raise ValueError("Unexpected original animation clock dispatch")
    output[0x50D54:0x50D54+12]=animation
    fragment=0x2EACD0
    vram=0x84300000
    count_word=encode_jal(vram,0x8005BE40)
    sites=[vram+i-fragment for i in range(fragment,fragment+0x90000,4)
           if struct.unpack_from(">I",source,i)[0]==count_word]
    if sites!=[0x8430C390,0x8436F740,0x8436F7F0,0x8437685C,0x84376940]:
        raise ValueError("Unexpected direct Count call set")
    for pc,target in ((0x8430C390,0x80050154),(0x8437685C,0x8001B164)):
        struct.pack_into(">I",output,fragment+pc-vram,encode_jal(pc,target))
    # Original external render call records native outcome; original
    # resident pool-pop call marks the native end boundary before freeing.
    for pc,target,replacement,off in (
        (0x84300F28,0x800150B4,0x803F0010,fragment+0xF28),
        (0x8002A1E0,0x80002838,0x803F0018,0x8002A1E0-BASE)):
        if struct.unpack_from(">I",source,off)[0]!=encode_jal(pc,target):
            raise ValueError("Terminal observation call revision mismatch")
        struct.pack_into(">I",output,off,encode_jal(pc,replacement))
    for pc,target,replacement in (
        (0x8430F930,0x8430F794,0x803F0028),
        (0x8430F98C,0x8430F794,0x803F0030),
        (0x8430F9B8,0x8430CD0C,0x803F0020)):
        off=fragment+pc-vram
        if struct.unpack_from(">I",source,off)[0]!=encode_jal(pc,target):
            raise ValueError("Semantic action collection/commit revision mismatch")
        struct.pack_into(">I",output,off,encode_jal(pc,replacement))
    struct.pack_into(">II",output,0x10,*checksum_6103(output))
    return bytes(output)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("source","input_dir","clock_dir","probe_dir","full_dir","payload_dir","output"):
        p.add_argument(name,type=pathlib.Path)
    p.add_argument("--mock-role",type=int,choices=(0,1))
    p.add_argument("--mock-session-file",type=pathlib.Path)
    a=p.parse_args()
    try:
        cfg=None
        if a.mock_role is not None or a.mock_session_file is not None:
            if a.mock_role is None or a.mock_session_file is None:
                raise ValueError("Specify both mock role and private session file")
            # Only the public session identity enters a private diagnostic, not the game key.
            fd=os.open(a.mock_session_file,os.O_RDONLY|os.O_NOFOLLOW|os.O_CLOEXEC)
            with os.fdopen(fd,"rb") as f:
                st=os.fstat(f.fileno())
                if not stat.S_ISREG(st.st_mode) or st.st_uid!=os.getuid() or stat.S_IMODE(st.st_mode)!=0o600 or st.st_size!=40:
                    raise ValueError("Mock session file must be an owner-only 40-byte regular file")
                session=int.from_bytes(f.read(8),"big")
            cfg=(a.mock_role,session)
        result=make_retail(read_rom(a.source),a.input_dir,a.clock_dir,a.probe_dir,a.full_dir,a.payload_dir,cfg)
        publish(a.output,result)
        print("Private retail runtime diagnostic SHA-256",digest(result))
    except (OSError,ValueError) as exc:
        p.exit(1,f"Retail runtime rejected: {exc}\n")
if __name__=="__main__":
    main()
