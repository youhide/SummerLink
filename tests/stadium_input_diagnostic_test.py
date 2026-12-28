"""Original synthetic pad and payload rejection tests."""
import pathlib
import struct
import sys
import unittest

sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools/rom-adapter"))
from stadium_input_diagnostic import PADS, verify_pads, make_input_diagnostic


class TestInputDiagnostic(unittest.TestCase):
    def test_pad_guards(self):
        rom=bytearray(0x70000)
        for off,_,distance in PADS:
            struct.pack_into(">I",rom,off-distance,0x03e00008)
        verify_pads(rom)
        for off,size,distance in PADS:
            rom[off+size-1]=1
            with self.assertRaises(ValueError):
                verify_pads(rom)
            rom[off+size-1]=0
            target=off+0x80000400-0x1000
            struct.pack_into(">I",rom,0x1000,(2<<26)|((target>>2)&0x03ffffff))
            with self.assertRaises(ValueError):
                verify_pads(rom)
            struct.pack_into(">I",rom,0x1000,0)
            rom[off-distance]=0xff
            with self.assertRaises(ValueError):
                verify_pads(rom)
            rom[off-distance]=3
        with self.assertRaises(ValueError):
            make_input_diagnostic(rom,b"",b"",b"")


if __name__=="__main__":
    unittest.main()
