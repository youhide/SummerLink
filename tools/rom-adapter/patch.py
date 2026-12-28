#!/usr/bin/env python3
"""Local revision-pinned, same-size N64 ROM adapter and BPS exporter."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import zlib

MAX_ROM = 64 * 1024 * 1024
MAX_CHANGED = 1024 * 1024
MAX_EDITS = 65536
MAX_MANIFEST = 16 * 1024 * 1024
STADIUM_US_10_MD5 = "ed1378bc12115f71209a77844965ba50"
STADIUM_US_12_MD5 = "6dc6820cef755fc1253d06df45c9bd2a"
MAGIC = bytes.fromhex("80371240")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def read_rom(path):
    with Path(path).open("rb") as stream:
        data = stream.read(MAX_ROM + 1)
    if not 4096 <= len(data) <= MAX_ROM or data[:4] != MAGIC or len(data) % 4:
        raise ValueError("Expected canonical big-endian z64 ROM, 4 KiB–64 MiB")
    return data


def plan(source, target):
    if len(source) != len(target):
        raise ValueError("Only same-size revised ROMs are supported")
    edits = []
    i = 4
    changed = 0
    while i < len(source):
        if source[i] == target[i]:
            i += 1
            continue
        start = i
        while i < len(source) and source[i] != target[i]:
            i += 1
        changed += i - start
        if changed > MAX_CHANGED:
            raise ValueError("Changed-byte budget exceeded")
        if len(edits) >= MAX_EDITS:
            raise ValueError("Edit count exceeded")
        edits.append({"offset": start, "expected": source[start:i].hex(),
                      "replacement": target[start:i].hex()})
    if not edits:
        raise ValueError("No changes")
    return {"format": "summerlink-rom-adapter-v1", "size": len(source),
            "source_sha256": digest(source), "target_sha256": digest(target),
            "edits": edits}


def apply(source, manifest):
    if not isinstance(manifest, dict) or set(manifest) != {
        "format", "size", "source_sha256", "target_sha256", "edits"
    } or manifest["format"] != "summerlink-rom-adapter-v1":
        raise ValueError("Unsupported manifest")
    if type(manifest["size"]) is not int or manifest["size"] != len(source):
        raise ValueError("Wrong source size")
    for key in ("source_sha256", "target_sha256"):
        if not isinstance(manifest[key], str) or not re.fullmatch("[0-9a-f]{64}", manifest[key]):
            raise ValueError("Invalid SHA-256")
    if digest(source) != manifest["source_sha256"]:
        raise ValueError("Wrong source revision SHA-256")
    edits = manifest["edits"]
    if not isinstance(edits, list) or not edits or len(edits) > MAX_EDITS:
        raise ValueError("Invalid edit count")
    result = bytearray(source)
    end = 4
    changed = 0
    for edit in edits:
        if not isinstance(edit, dict) or set(edit) != {"offset", "expected", "replacement"}:
            raise ValueError("Invalid edit")
        offset = edit["offset"]
        if type(offset) is not int or offset < end:
            raise ValueError("Overlapping, unordered or invalid offset")
        for key in ("expected", "replacement"):
            value = edit[key]
            if not isinstance(value, str) or len(value) > 2 * MAX_CHANGED or not re.fullmatch("(?:[0-9a-f]{2})+", value):
                raise ValueError("Invalid edit bytes")
        before, after = bytes.fromhex(edit["expected"]), bytes.fromhex(edit["replacement"])
        end = offset + len(before)
        changed += len(before)
        if end > len(source) or changed > MAX_CHANGED or len(before) != len(after) or before == after:
            raise ValueError("Invalid edit bounds")
        if source[offset:end] != before:
            raise ValueError("Expected bytes mismatch")
        result[offset:end] = after
    if digest(result) != manifest["target_sha256"]:
        raise ValueError("Wrong target SHA-256")
    return bytes(result)


def number(value):
    """BPS biased variable-length integer."""
    out = bytearray()
    while True:
        part = value & 127
        value >>= 7
        if not value:
            return bytes(out + bytes((part | 128,)))
        out.append(part)
        value -= 1


def bps(source, target, edits):
    # Only SourceRead and TargetRead; no copying arbitrary source spans.
    out = bytearray(b"BPS1" + number(len(source)) + number(len(target)) + number(0))
    pos = 0
    for edit in edits:
        offset = edit["offset"]
        if offset > pos:
            out += number((offset - pos - 1) * 4)
        replacement = bytes.fromhex(edit["replacement"])
        out += number((len(replacement) - 1) * 4 + 1) + replacement
        pos = offset + len(replacement)
    if pos < len(source):
        out += number((len(source) - pos - 1) * 4)
    out += struct.pack("<II", zlib.crc32(source), zlib.crc32(target))
    out += struct.pack("<I", zlib.crc32(out))
    return bytes(out)


def publish(path, contents):
    # Never overwrite a source ROM or a previously generated file, including symlinks.
    path = Path(path)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(contents)
            stream.flush()
            os.fsync(stream.fileno())
    except BaseException:
        path.unlink()
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    identify = sub.add_parser("identify")
    identify.add_argument("source")
    create = sub.add_parser("plan")
    for name in ("source", "target", "manifest"):
        create.add_argument(name)
    for command in ("apply", "bps"):
        action = sub.add_parser(command)
        for name in ("source", "manifest", "output"):
            action.add_argument(name)
    args = parser.parse_args()
    try:
        source = read_rom(args.source)
        if args.command == "identify":
            md5 = hashlib.md5(source, usedforsecurity=False).hexdigest()
            candidate = "unrecognized"
            if len(source) == 33554432:
                if md5 == STADIUM_US_10_MD5:
                    candidate = "Pokemon Stadium US v1.0 candidate"
                elif md5 == STADIUM_US_12_MD5:
                    candidate = "Pokemon Stadium US Rev 2 candidate"
            print(json.dumps({"size": len(source), "sha256": digest(source), "md5": md5,
                              "target": candidate,
                              "adapter_available": False}, indent=2))
        elif args.command == "plan":
            data = plan(source, read_rom(args.target))
            publish(args.manifest, (json.dumps(data, indent=2) + "\n").encode())
        else:
            with Path(args.manifest).open("rb") as stream:
                raw = stream.read(MAX_MANIFEST + 1)
            if len(raw) > MAX_MANIFEST:
                raise ValueError("Manifest too large")
            def unique(pairs):
                obj = {}
                for key, value in pairs:
                    if key in obj:
                        raise ValueError("Duplicate manifest key")
                    obj[key] = value
                return obj
            data = json.loads(raw, object_pairs_hook=unique)
            target = apply(source, data)
            publish(args.output, target if args.command == "apply" else bps(source, target, data["edits"]))
    except (OSError, ValueError, TypeError, RecursionError) as exc:
        parser.exit(1, f"Adapter rejected: {exc}\n")


if __name__ == "__main__":
    main()
