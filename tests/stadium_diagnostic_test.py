"""Synthetic-only regression for CIC 6103 equality and branch decoding."""
import pathlib
import sys
import unittest

sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools/rom-adapter"))
from stadium_diagnostic import checksum_words, checksum_6103, branch_target, make_diagnostic


class TestDiagnostic(unittest.TestCase):
    def test_equal_compare_uses_rotation(self):
        seed=0xa3886759
        rot=((seed << (seed&31)) | (seed >> (32-(seed&31)))) & 0xffffffff
        expected_total=(seed*2)&0xffffffff
        carry=seed+1
        rotate=(seed+rot)&0xffffffff
        compared=seed^rot
        mixed=(seed+(rotate^seed))&0xffffffff
        self.assertEqual(checksum_words([seed]),((expected_total^carry)&0xffffffff,((rotate^compared)+mixed)&0xffffffff))
        self.assertEqual(checksum_words([0]*262144),(seed,(seed*262145)&0xffffffff))

    def test_bounds(self):
        self.assertEqual(branch_target(0x1000ffff,0x80001000),0x80001000)
        self.assertEqual(branch_target(0x08000400,0x80002000),0x80001000)
        self.assertIsNone(branch_target(0,0x80002000))
        with self.assertRaises(ValueError):
            checksum_6103(bytes(0x101000))
        with self.assertRaises(ValueError):
            make_diagnostic(bytes(0x101000))


if __name__=="__main__":
    unittest.main()
