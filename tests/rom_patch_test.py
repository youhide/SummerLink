"""Original test data only; optional actual homebrew image pair."""
import copy
import importlib.util
import pathlib
import subprocess
import sys
import tempfile
import unittest
import zlib
import struct

ROOT = pathlib.Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("patch", ROOT / "tools/rom-adapter/patch.py")
patch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(patch)


def decode_bps(source, wire):
    # Independent minimal decoder of the two actions emitted by this tool.
    assert wire[:4] == b"BPS1"
    assert struct.unpack("<I", wire[-4:])[0] == zlib.crc32(wire[:-4])
    assert struct.unpack("<I", wire[-12:-8])[0] == zlib.crc32(source)
    cursor = 4
    def read_number():
        nonlocal cursor
        value, shift = 0, 1
        while True:
            byte = wire[cursor]
            cursor += 1
            value += (byte & 127) * shift
            if byte & 128:
                return value
            shift *= 128
            value += shift
    assert read_number() == len(source)
    count = read_number()
    metadata = read_number()
    cursor += metadata
    result = bytearray()
    while len(result) < count:
        action = read_number()
        length = (action >> 2) + 1
        if action & 3 == 0:
            result += source[len(result):len(result) + length]
        elif action & 3 == 1:
            result += wire[cursor:cursor + length]
            cursor += length
        else:
            raise AssertionError("Unexpected action")
    assert cursor == len(wire) - 12 and len(result) == count
    assert zlib.crc32(result) == struct.unpack("<I", wire[-8:-4])[0]
    return bytes(result)


class TestPatch(unittest.TestCase):
    def setUp(self):
        self.source = patch.MAGIC + bytes(16380)
        changed = bytearray(self.source)
        changed[4:7] = b"one"
        changed[5000:5300] = b"x" * 300
        changed[-1] = 42
        self.target = bytes(changed)
        self.recipe = patch.plan(self.source, self.target)

    def test_roundtrip(self):
        self.assertEqual(patch.apply(self.source, self.recipe), self.target)
        self.assertEqual(decode_bps(self.source, patch.bps(self.source, self.target, self.recipe["edits"])), self.target)

    def test_reject_invalid(self):
        for key, value in (("offset", 3), ("offset", len(self.source)), ("offset", True),
                           ("expected", "ff"), ("replacement", "a"), ("replacement", "00"), ("replacement", "00 00")):
            altered = copy.deepcopy(self.recipe)
            altered["edits"][0][key] = value
            with self.assertRaises(ValueError):
                patch.apply(self.source, altered)
        for key in ("source_sha256", "target_sha256"):
            altered = copy.deepcopy(self.recipe)
            altered[key] = "0" * 64
            with self.assertRaises(ValueError):
                patch.apply(self.source, altered)
        with self.assertRaises(ValueError):
            patch.apply(self.target, self.recipe)
        altered = copy.deepcopy(self.recipe)
        altered["edits"].insert(1, altered["edits"][0])
        with self.assertRaises(ValueError):
            patch.apply(self.source, altered)

    def test_cli_no_overwrite(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = pathlib.Path(folder)
            source, target, recipe, output = (folder / name for name in ("source.z64", "target.z64", "recipe.json", "output.z64"))
            source.write_bytes(self.source)
            target.write_bytes(self.target)
            cmd = [sys.executable, str(ROOT / "tools/rom-adapter/patch.py")]
            identified = subprocess.check_output(cmd + ["identify", str(source)], text=True)
            self.assertIn('"adapter_available": false', identified)
            self.assertIn('"target": "unrecognized"', identified)
            subprocess.run(cmd + ["plan", str(source), str(target), str(recipe)], check=True)
            subprocess.run(cmd + ["apply", str(source), str(recipe), str(output)], check=True)
            self.assertEqual(output.read_bytes(), self.target)
            for dest in (source, output):
                self.assertNotEqual(subprocess.run(cmd + ["apply", str(source), str(recipe), str(dest)], capture_output=True).returncode, 0)
            self.assertEqual(source.read_bytes(), self.source)
            output.unlink()
            output.symlink_to(target)
            self.assertNotEqual(subprocess.run(cmd + ["apply", str(source), str(recipe), str(output)], capture_output=True).returncode, 0)
            self.assertTrue(output.is_symlink())
            self.assertEqual(target.read_bytes(), self.target)

if __name__ == "__main__":
    if len(sys.argv) == 3:
        source, target = map(patch.read_rom, sys.argv[1:])
        manifest = patch.plan(source, target)
        assert patch.apply(source, manifest) == target
        wire = patch.bps(source, target, manifest["edits"])
        assert decode_bps(source, wire) == target
        print(f"Original role ROMs: {len(source)} bytes, {len(wire)} byte BPS; exact target SHA verified")
    else:
        unittest.main()
