#!/usr/bin/env python3
"""Private emulator-only native cartridge runtime images; no hardware release."""
import argparse
import pathlib
import os
import stat
import struct
from patch import digest,publish,read_rom
from stadium_diagnostic import checksum_6103
from stadium_runtime_diagnostic import make_runtime_diagnostic,SECTIONS,PROBE_ROM

RUNTIME_SHA="8482ca8818f0a9be5c73617ce8562dbf70f11d9dad8dfd143a9d82fffc87126c"
MOCK_SHA="a73fec415769c84f507e78ae70e881ac6a3a9069bf5c27914e913367110ef463"
GATE_SHA="828a494d45b368cea561419da6696d40f97891ba919530da8d9982dc53b0d6d4"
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
    if len(p)!=0xf014 or digest(p)!=(MOCK_SHA if configuration is not None else RUNTIME_SHA) or any(p[0xf000:0xf014]):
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
