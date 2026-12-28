"""Generate synthetic JAL metadata fixture; no commercial game material."""
import pathlib
import struct
import sys
import unittest

sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools/rom-adapter"))
import stadium


class AuditTest(unittest.TestCase):
    def test_sites(self):
        rom=bytearray(0x400000)
        for _,(base,start),pc,target in stadium.CALLS:
            self.assertEqual((pc+4)&0xf0000000,target&0xf0000000)
            struct.pack_into(">I",rom,pc-base+start,(3<<26)|((target>>2)&0x03ffffff))
        self.assertEqual(len(stadium.check_calls(rom)),21)
        entries=(0x80001000,0x8000108c,0x80001118)
        plans=stadium.clock_redirect_plan(rom,entries)
        patched=bytearray(rom)
        for (off,word),entry,(_,_,pc,_) in zip(plans,entries,stadium.CALLS[-3:]):
            struct.pack_into(">I",patched,off,word)
            self.assertEqual(stadium.decode_jal(word,pc),entry)
            self.assertEqual(patched[off+4:off+8],rom[off+4:off+8])
        for bad in ((1,2,3),(entries[0],entries[0],entries[2]),(0x90001000,*entries[1:])):
            with self.assertRaises(ValueError):
                stadium.clock_redirect_plan(rom,bad)
        with self.assertRaises(ValueError):
            stadium.audit(rom)
        for _,(base,start),pc,target in stadium.CALLS:
            off=pc-base+start
            word=struct.unpack_from(">I",rom,off)[0]
            struct.pack_into(">I",rom,off,word^1)
            with self.assertRaises(ValueError):
                stadium.check_calls(rom)
            struct.pack_into(">I",rom,off,word)
        with self.assertRaises(ValueError):
            stadium.check_calls(rom[:0x1000])


if __name__=="__main__":
    unittest.main()
