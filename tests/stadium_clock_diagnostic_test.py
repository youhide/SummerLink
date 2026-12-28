"""Synthetic geometry tests; no retail content required."""
import pathlib
import struct
import sys
import unittest

sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools/rom-adapter"))
from stadium_clock_diagnostic import SECTIONS, STATE, BASE, verify_clock_pads, make_clock_diagnostic


class TestResidentClockDiagnostic(unittest.TestCase):
    def test_geometry(self):
        ranges=[(a,b) for a,b,_ in SECTIONS.values()]+list(STATE)
        rom=bytearray(0x70000)
        for off,_ in ranges:
            struct.pack_into(">II",rom,off-8,0x03E00008,0)
        verify_clock_pads(rom,rom)
        for off,size in ranges:
            modified=bytearray(rom)
            modified[off+size-1]=1
            with self.assertRaises(ValueError):
                verify_clock_pads(rom,modified)
            with self.assertRaises(ValueError):
                verify_clock_pads(modified,rom)
            modified=bytearray(rom)
            modified[off-4]=1
            with self.assertRaises(ValueError):
                verify_clock_pads(modified,rom)
            modified=bytearray(rom)
            struct.pack_into(">I",modified,0x1000,0x08000000|(((off+BASE)>>2)&0x03ffffff))
            with self.assertRaises(ValueError):
                verify_clock_pads(modified,modified)
        with self.assertRaises(ValueError):
            make_clock_diagnostic(rom,pathlib.Path("."),pathlib.Path("."))

if __name__=="__main__":
    unittest.main()
