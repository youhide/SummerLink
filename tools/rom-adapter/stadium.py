#!/usr/bin/env python3
"""Read-only, exact-revision structural audit for Pokémon Stadium US Rev 2."""
import argparse
import json
import struct

from patch import read_rom, digest

REVISION_SHA256 = "a2dc9d14bae5035bda8a7ca05b9c16e61bb5a19be5e707dd6f6e1fe98ceba4ea"
REVISION_SIZE = 33554432
# Public symbol/segment metadata: team-hippodrome/pokestadium
# e96f63ff74f9ae4d52e1ecdb8faea8baa99b1c1d, us_rev2.
# These are addresses and direct branch targets, not extracted routine bodies.
RESIDENT = (0x80000400, 0x1000)
BATTLE = (0x84300000, 0x2EACD0)
CALLS = (
    ("controller_start", RESIDENT, 0x80005A98, 0x80058F50),
    ("controller_receive", RESIDENT, 0x80005AE4, 0x80058FD4),
    ("controller_queue_release", RESIDENT, 0x80005AEC, 0x80005D48),
    ("controller_analog_adjust", RESIDENT, 0x80005B48, 0x80005950),
    ("game_controller_poll", RESIDENT, 0x800290E4, 0x80005AB0),
    ("ui_controller_poll", RESIDENT, 0x8002EEEC, 0x80005AB0),
    ("free_battle_enter", RESIDENT, 0x8002B4B0, 0x8002A08C),
    ("free_battle_rules", RESIDENT, 0x8002A0E0, 0x80029E98),
    ("free_battle_overlay_load", RESIDENT, 0x8002A128, 0x80029028),
    ("battle_frame_dispatch", BATTLE, 0x84300ED0, 0x8432AEE4),
    ("battle_pause_may_update", BATTLE, 0x84300FE8, 0x84300E88),
    ("battle_action_collection", BATTLE, 0x8430FB50, 0x8430F8B8),
    ("battle_action_select", BATTLE, 0x8430FBDC, 0x8430FB20),
    ("battle_timer", BATTLE, 0x8430FBE4, 0x8430CCC8),
    ("battle_selection_timer", BATTLE, 0x8430FBEC, 0x8430D294),
    ("battle_first_action", BATTLE, 0x8432879C, 0x84324988),
    ("battle_second_action", BATTLE, 0x843287AC, 0x843249F8),
    ("battle_end_turn", BATTLE, 0x843287BC, 0x84326A78),
    ("battle_rng_clock", BATTLE, 0x8436F740, 0x8005BE40),
    ("battle_accuracy_clock", BATTLE, 0x8436F7F0, 0x8005BE40),
    ("battle_ai_seed_clock", BATTLE, 0x84376940, 0x8005BE40),
)


def decode_jal(word, pc):
    if word >> 26 != 3:
        raise ValueError("Expected MIPS JAL")
    return ((pc + 4) & 0xF0000000) | ((word & 0x03FFFFFF) << 2)


def check_calls(rom):
    checked = []
    for name, (vram, start), pc, target in CALLS:
        offset = pc - vram + start
        if offset < 0 or offset + 4 > len(rom) or offset % 4:
            raise ValueError(f"Invalid call site: {name}")
        try:
            actual = decode_jal(struct.unpack_from(">I", rom, offset)[0], pc)
        except ValueError as exc:
            raise ValueError(f"Unexpected instruction at {name}") from exc
        if actual != target:
            raise ValueError(f"Unexpected call target at {name}")
        checked.append({"name": name, "rom_offset": f"0x{offset:08x}",
                        "vram": f"0x{pc:08x}", "target": f"0x{target:08x}"})
    return checked



def encode_jal(pc, target):
    if not 0 <= target <= 0xffffffff or target % 4 or (pc + 4) & 0xf0000000 != target & 0xf0000000:
        raise ValueError("Unreachable or unaligned JAL target")
    return (3 << 26) | ((target >> 2) & 0x03ffffff)


def clock_redirect_plan(rom, entries):
    """Read-only future patch planner; caller must independently prove payload
    placement, overlay relocation, lifetime and runtime entry before any write."""
    if len(entries) != 3 or len(set(entries)) != 3:
        raise ValueError("Three distinct clock-domain entrypoints required")
    plans = []
    for (_, (base, start), pc, old), entry in zip(CALLS[-3:], entries):
        offset = pc - base + start
        if offset + 8 > len(rom) or decode_jal(struct.unpack_from(">I", rom, offset)[0], pc) != old:
            raise ValueError("Clock call revision mismatch")
        plans.append((offset, encode_jal(pc, entry)))
    return plans


def audit(rom):
    if len(rom) != REVISION_SIZE or digest(rom) != REVISION_SHA256:
        raise ValueError("Expected exact canonical Pokémon Stadium US Rev 2 SHA-256")
    return {"revision": "Pokemon Stadium USA Rev 2", "sha256": digest(rom),
            "static_call_sites": check_calls(rom), "adapter_available": False,
            "runtime_verified": False, "writes_performed": 0}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom")
    args = parser.parse_args()
    try:
        print(json.dumps(audit(read_rom(args.rom)), indent=2))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"Audit rejected: {exc}\n")


if __name__ == "__main__":
    main()
