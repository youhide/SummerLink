"""Independent instruction-level checks of only the original resident code."""
import ctypes
import pathlib
import random
import struct
import sys
from stadium_mips_test import Machine, Clock, MASK32, MASK64, sign

sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools/rom-adapter"))
from stadium_clock_diagnostic import SECTIONS, STATE, BASE

RETURN=0x80007000
ORIGINAL=0x8005BE40
MAILBOX=0x800005B0
ENTRIES=[SECTIONS[n][0]+BASE for n in ("random","accuracy","ai")]
STATE_ADDRESSES=[x+BASE for x,_ in STATE]


class ResidentMachine(Machine):
    def __init__(self, code, states, counts, domain, active=True):
        self.mem={}
        for name,(offset,size,_) in SECTIONS.items():
            payload=code[name]
            assert len(payload)==size
            for i in range(0,size,4):
                self.mem[BASE+offset+i]=int.from_bytes(payload[i:i+4],"big")
        self.state_words=set()
        for i,a in enumerate(STATE_ADDRESSES):
            self.mem[a],self.mem[a+4]=states[i],counts[i]
            self.state_words.update((a,a+4))
        self.mem[MAILBOX]=int(active)
        self.reg=[0]+[0xabcdef0000000000+i for i in range(1,32)]
        self.reg[31]=sign(RETURN,32)&MASK64
        self.pc=ENTRIES[domain]
        self.trap=False

    def read(self,a,n):
        assert n==4 and a in self.mem
        return self.mem[a]

    def write(self,a,v,n):
        assert n==4 and a in self.state_words
        self.mem[a]=v&MASK32

    def execute(self,pc,delay=False):
        i=self.read(pc,4)
        op=i>>26
        if op==2:
            assert not delay
            self.execute(pc+4,True)
            return ((pc+4)&0xF0000000)|((i&0x03FFFFFF)<<2)
        if op==1:
            assert ((i>>16)&31)==12 # TEQI
            if self.reg[(i>>21)&31]==sign(i&0xffff,16)&MASK64:
                self.trap=True
            return pc+4
        return super().execute(pc,delay)

    def run(self):
        before=self.reg.copy()
        for _ in range(100):
            if self.pc in (RETURN,ORIGINAL) or self.trap:
                break
            self.pc=self.execute(self.pc)
        else:
            raise AssertionError("resident clock did not return")
        if not self.trap:
            assert self.pc in (RETURN,ORIGINAL)
            assert all(self.reg[i]==before[i] for i in range(32) if i not in (1,2,3))
        return self.reg[2]&MASK32,[self.mem[a] for a in STATE_ADDRESSES],[self.mem[a+4] for a in STATE_ADDRESSES]


def main():
    root=pathlib.Path(sys.argv[1]); library=pathlib.Path(sys.argv[2])
    code={n:(root/(n+".bin")).read_bytes() for n in SECTIONS}
    c=ctypes.CDLL(str(library.resolve()))
    c.sl_stadium_clock_init.argtypes=[ctypes.POINTER(Clock),ctypes.c_uint64,ctypes.c_uint32]
    c.sl_stadium_clock_begin.argtypes=[ctypes.POINTER(Clock),ctypes.c_uint32]
    c.sl_stadium_clock_read.argtypes=[ctypes.POINTER(Clock),ctypes.c_uint,ctypes.POINTER(ctypes.c_uint32)]
    rng=random.Random(710)
    clock=Clock()
    assert c.sl_stadium_clock_init(ctypes.byref(clock),0x1234567890abcdef,1)==0
    assert c.sl_stadium_clock_begin(ctypes.byref(clock),0)==0
    for _ in range(4096):
        domain=rng.randrange(3)
        m=ResidentMachine(code,list(clock.state),list(clock.draws),domain)
        v,states,counts=m.run()
        ref=ctypes.c_uint32()
        assert c.sl_stadium_clock_read(ctypes.byref(clock),domain,ctypes.byref(ref))==0
        assert not m.trap and m.pc==RETURN and v==ref.value and states==list(clock.state) and counts==list(clock.draws)
    for domain in range(3):
        m=ResidentMachine(code,[0]*3,[0]*3,domain,False)
        _,a,b=m.run()
        assert m.pc==ORIGINAL and not m.trap and a==b==[0]*3
        m=ResidentMachine(code,[0]*3,[0]*3,domain,True)
        _,a,b=m.run()
        assert m.trap and a==b==[0]*3
        seed=[1,2,3]; count=[0,0,0];count[domain]=MASK32
        m=ResidentMachine(code,seed,count,domain)
        _,a,b=m.run()
        assert m.trap and a==seed and b==count
    print("Resident clock: 4096 native C-equivalent calls, preserved non-scratch registers, inactive fallback, missing-seed and atomic overflow traps")
if __name__=="__main__":
    main()
