"""Execute only our original counter payload with a small strict MIPS interpreter."""
import ctypes
import pathlib
import random
import struct
import subprocess
import sys

BASE = 0x80001000
STATE = 0x80002000
STACK = 0x80004000
RETURN = 0x80005000
MASK32 = 0xffffffff
MASK64 = 0xffffffffffffffff


def sign(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


class Machine:
    def __init__(self, code, state, entry):
        self.mem = bytearray(0x6000)
        self.mem[BASE & 0xffff:(BASE & 0xffff)+len(code)] = code
        self.mem[STATE & 0xffff:(STATE & 0xffff)+len(state)] = state
        self.reg = [0] + [0xabcdef0000000000 + i for i in range(1, 32)]
        self.reg[29] = sign(STACK, 32) & MASK64
        self.reg[31] = sign(RETURN, 32) & MASK64
        self.pc = entry
        self.trap = False

    def read(self, addr, length):
        assert 0x80000000 <= addr < 0x80006000 and addr % length == 0
        return int.from_bytes(self.mem[addr & 0xffff:(addr & 0xffff)+length], "big")

    def write(self, addr, value, length):
        assert 0x80002000 <= addr < 0x80004000 and addr % length == 0
        self.mem[addr & 0xffff:(addr & 0xffff)+length] = (value & ((1 << (length*8))-1)).to_bytes(length, "big")

    def execute(self, pc, delay=False):
        i = self.read(pc, 4)
        op, rs, rt, rd, sh, fn = i >> 26, (i >> 21)&31, (i >> 16)&31, (i >> 11)&31, (i >> 6)&31, i&63
        imm = i & 0xffff
        r = self.reg
        a = (r[rs]+sign(imm,16))&MASK32
        next_pc = pc+4
        if op == 9:
            r[rt] = sign(a,32)&MASK64
        elif op == 15:
            r[rt] = sign(imm<<16,32)&MASK64
        elif op in (0x23,0x24,0x37):
            size = {0x23:4,0x24:1,0x37:8}[op]
            v = self.read(a,size)
            r[rt] = sign(v,32)&MASK64 if op==0x23 else v
        elif op in (0x28,0x2b,0x3f):
            self.write(a,r[rt],{0x28:1,0x2b:4,0x3f:8}[op])
        elif op in (4,5):
            assert not delay
            taken = (r[rs]==r[rt]) == (op==4)
            self.execute(pc+4,True)
            next_pc = pc+4+(sign(imm,16)<<2) if taken else pc+8
        elif op == 0:
            if fn in (0,2):
                v = ((r[rt]&MASK32)<<sh)&MASK32 if fn==0 else (r[rt]&MASK32)>>sh
                r[rd] = sign(v,32)&MASK64
            elif fn==0x26:
                r[rd] = r[rs]^r[rt]
            elif fn==8:
                assert not delay
                next_pc=r[rs]&MASK32
                self.execute(pc+4,True)
            elif fn==13:
                self.trap=True
            else:
                raise AssertionError(f"unexpected SPECIAL {fn}")
        else:
            raise AssertionError(f"unexpected opcode {op}")
        r[0]=0
        return next_pc

    def run(self):
        before=self.reg.copy()
        for _ in range(100):
            if self.pc==RETURN or self.trap:
                break
            self.pc=self.execute(self.pc)
        else:
            raise AssertionError("payload did not terminate")
        if not self.trap:
            assert self.pc==RETURN
            assert all(self.reg[i]==before[i] for i in range(32) if i!=2)
        return self.reg[2]&MASK32, bytes(self.mem[STATE&0xffff:(STATE&0xffff)+32])


class Clock(ctypes.Structure):
    _fields_=[("state",ctypes.c_uint32*3),("draws",ctypes.c_uint32*3),
              ("tick",ctypes.c_uint32),("active",ctypes.c_bool),("failed",ctypes.c_bool)]

    def wire(self):
        return struct.pack(">7I??2x",*self.state,*self.draws,self.tick,self.active,self.failed)


def test(code, symbols, library):
    c=ctypes.CDLL(str(library.resolve()))
    c.sl_stadium_clock_init.argtypes=[ctypes.POINTER(Clock),ctypes.c_uint64,ctypes.c_uint32]
    c.sl_stadium_clock_begin.argtypes=[ctypes.POINTER(Clock),ctypes.c_uint32]
    c.sl_stadium_clock_read.argtypes=[ctypes.POINTER(Clock),ctypes.c_uint,ctypes.POINTER(ctypes.c_uint32)]
    clock=Clock()
    rng=random.Random(123)
    entries=[symbols["sl_stadium_"+domain+"_counter"] for domain in ("battle","accuracy","ai")]
    assert c.sl_stadium_clock_init(ctypes.byref(clock),0x1234567890abcdef,1)==0
    assert c.sl_stadium_clock_begin(ctypes.byref(clock),0)==0
    for _ in range(4096):
        domain=rng.randrange(3)
        machine=Machine(code,clock.wire(),entries[domain])
        value,data=machine.run()
        output=ctypes.c_uint32()
        assert c.sl_stadium_clock_read(ctypes.byref(clock),domain,ctypes.byref(output))==0
        assert not machine.trap and value==output.value and data==clock.wire()
    for reason in ("inactive","failed","overflow"):
        assert c.sl_stadium_clock_init(ctypes.byref(clock),1,1)==0
        clock.active=reason!="inactive"
        clock.failed=reason=="failed"
        if reason=="overflow":
            clock.draws[0]=MASK32
        before=clock.wire()
        machine=Machine(code,before,entries[0])
        _,data=machine.run()
        assert machine.trap and data[:29]==before[:29] and data[29]==1
    print("MIPS counter payload: 4096 C-equivalent calls, 64-bit register restoration, inactive/failure/overflow traps")


if __name__=="__main__":
    prefix, elf, binary, lib = sys.argv[1:]
    symbols={}
    for line in subprocess.check_output([prefix+"nm","-n",elf],text=True).splitlines():
        fields=line.split()
        if len(fields)==3:
            symbols[fields[2]]=int(fields[0],16)
    test(pathlib.Path(binary).read_bytes(),symbols,pathlib.Path(lib))
