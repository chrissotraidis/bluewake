#!/usr/bin/env python3
"""Generate BlueWake's production co-op stage/save-table index from GZLE01."""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from scripts import prepare
from scripts.wwhd import formats


DEFAULT_OUTPUT = ROOT / "config/coop/coop_memory_switch_exclusions.h"
STAGE_ROOT = "res/Stage/"

# Wind Waker's five small-key save tables and the retail number of distinct
# small-key doors in each. We check the counts against the user's GZLE01 DZS
# data so an unfamiliar door resource or changed placement fails closed.
EXPECTED_SMALL_KEY_DOORS = {3: 4, 4: 1, 5: 2, 6: 3, 7: 2}
SMALL_KEY_DOOR_TYPES = {"keyshut": 4, "keys12": 1}
# The runtime Door10/Door12 paths classify type 1 door20 entries as boss-key
# doors. The existing DRC barred-door latch was separately verified and kept.
BOSS_KEY_DOOR_TYPES = {"door20": 1}
EXTRA_AUDITED_LATCHES = {"M_NewD2": {0x3F}}
# Keep the runtime allowlist at the switches whose live actor identity has
# already been audited. The TGDR census below is useful evidence, but it does
# not establish that a TGDR placement becomes the same Door10/Door12 runtime
# actor and switch identity consumed by co-op.
VERIFIED_MEMORY_ALLOWLIST = {"M_NewD2": {0x3C, 0x3F, 0x40}}


@dataclass(frozen=True)
class DoorSwitch:
    stage: str
    save_slot: int
    resource: str
    door_type: int
    switch_id: int

    @property
    def is_small_key_door(self) -> bool:
        return self.resource.lower() in SMALL_KEY_DOOR_TYPES

    @property
    def is_boss_key_door(self) -> bool:
        return self.resource.lower() in BOSS_KEY_DOOR_TYPES

    @property
    def is_audited_extra_latch(self) -> bool:
        return self.switch_id in EXTRA_AUDITED_LATCHES.get(self.stage, set())

    @property
    def is_allowed_latch(self) -> bool:
        return (self.is_small_key_door or self.is_boss_key_door or
                self.is_audited_extra_latch)


def c_name(name: str) -> str:
    encoded = name.encode("ascii")
    if not encoded or len(encoded) > 8:
        raise ValueError(f"stage name must be 1..8 ASCII bytes: {name!r}")
    chars = [f"'{chr(byte)}'" for byte in encoded]
    chars.extend(["0u"] * (8 - len(chars)))
    return "{" + ", ".join(chars) + "}"


def parse_stage_save_table(data: bytes, stage_name: str) -> int:
    if len(data) < 4:
        raise ValueError(f"{stage_name}: truncated stage.dzs header")
    chunk_count = struct.unpack_from(">I", data, 0)[0]
    table_end = 4 + chunk_count * 12
    if chunk_count == 0 or table_end > len(data):
        raise ValueError(f"{stage_name}: invalid stage.dzs chunk table")
    stag = None
    for index in range(chunk_count):
        tag, count, offset = struct.unpack_from(">4sII", data, 4 + index * 12)
        if tag != b"STAG":
            continue
        if count < 1 or offset < table_end or offset + 0x18 > len(data):
            raise ValueError(f"{stage_name}: invalid STAG entry")
        stag = data[offset:offset + 0x18]
        break
    if stag is None:
        raise ValueError(f"{stage_name}: stage.dzs has no STAG chunk")
    # stage_stag_info_class::mProp stores the save table in bits 1..7.
    save_table = stag[9] >> 1
    if save_table >= 16:
        raise ValueError(f"{stage_name}: unsupported save table {save_table}")
    return save_table


def parse_tgdr_switches(data: bytes, stage_name: str,
                        save_slot: int) -> list[DoorSwitch]:
    if len(data) < 4:
        raise ValueError(f"{stage_name}: truncated stage.dzs header")
    chunk_count = struct.unpack_from(">I", data, 0)[0]
    table_end = 4 + chunk_count * 12
    if chunk_count == 0 or table_end > len(data):
        raise ValueError(f"{stage_name}: invalid stage.dzs chunk table")
    found = False
    doors: list[DoorSwitch] = []
    for index in range(chunk_count):
        tag, count, offset = struct.unpack_from(">4sII", data, 4 + index * 12)
        if tag != b"TGDR":
            continue
        if found:
            raise ValueError(f"{stage_name}: duplicate TGDR chunks")
        found = True
        size = count * 0x24
        if offset < table_end or offset + size > len(data):
            raise ValueError(f"{stage_name}: invalid TGDR range")
        for entry in range(count):
            record = data[offset + entry * 0x24:offset + (entry + 1) * 0x24]
            raw_name = record[:8].split(b"\0", 1)[0]
            try:
                resource = raw_name.decode("ascii")
            except UnicodeDecodeError as error:
                raise ValueError(f"{stage_name}: non-ASCII TGDR resource") from error
            if not resource:
                raise ValueError(f"{stage_name}: empty TGDR resource")
            parameters = struct.unpack_from(">I", record, 8)[0]
            door_type = (parameters >> 8) & 0x0F
            switch_id = parameters & 0xFF
            expected_type = SMALL_KEY_DOOR_TYPES.get(resource.lower())
            if expected_type is not None and door_type != expected_type:
                raise ValueError(
                    f"{stage_name}: {resource} has unexpected small-key door "
                    f"type {door_type}, expected {expected_type}")
            expected_type = BOSS_KEY_DOOR_TYPES.get(resource.lower())
            if expected_type is not None and door_type != expected_type:
                raise ValueError(
                    f"{stage_name}: {resource} has unexpected boss-key door "
                    f"type {door_type}, expected {expected_type}")
            doors.append(DoorSwitch(stage_name, save_slot, resource,
                                    door_type, switch_id))
    return doors


def derive_memory_allowlists(
    stages: list[tuple[str, int]], doors: list[DoorSwitch]
) -> tuple[dict[str, set[int]], dict[int, set[int]]]:
    stages_by_name = dict(stages)
    # Count distinct save-table bits: the Wind Temple's alternate scene
    # variants intentionally repeat the same two TGDR placements.
    small_key_switches: dict[int, set[int]] = defaultdict(set)
    stage_switches: dict[str, set[int]] = defaultdict(set)
    slot_switches: dict[int, set[int]] = defaultdict(set)
    slot_door_uses: dict[tuple[int, int], set[tuple[str, int, str]]] = defaultdict(set)

    for door in doors:
        if stages_by_name.get(door.stage) != door.save_slot:
            raise ValueError(f"{door.stage}: TGDR save-table mismatch")
        if door.switch_id >= 0x80:
            if door.is_small_key_door:
                raise ValueError(
                    f"{door.stage}: small-key door switch 0x{door.switch_id:02X} "
                    "is not a saved memory switch")
            continue
        slot_door_uses[(door.save_slot, door.switch_id)].add(
            (door.stage, door.door_type, door.resource.lower()))
        if door.is_small_key_door:
            small_key_switches[door.save_slot].add(door.switch_id)
        # Do not infer runtime allowlist entries from TGDR alone. Its switch
        # parameter is not yet proven to match the live actor identity.

    observed_counts = {
        slot: len(small_key_switches.get(slot, set()))
        for slot in EXPECTED_SMALL_KEY_DOORS
    }
    if observed_counts != EXPECTED_SMALL_KEY_DOORS:
        raise ValueError(
            "GZLE01 small-key door inventory differs from the audited retail "
            f"counts: {observed_counts!r}")

    for stage, switches in VERIFIED_MEMORY_ALLOWLIST.items():
        if stage not in stages_by_name:
            raise ValueError(f"verified allowlist stage missing from GZLE01: {stage}")
        stage_switches[stage].update(switches)
        slot_switches[stages_by_name[stage]].update(switches)

    # A memory switch is save-table-wide. If another stage in that table uses
    # an admitted bit for a different kind of door, do not synchronize it.
    for slot, switches in slot_switches.items():
        for switch_id in switches:
            uses = slot_door_uses[(slot, switch_id)]
            if any(not any(door.stage == stage and
                           door.switch_id == switch_id and
                           door.door_type == door_type and
                           door.resource.lower() == resource
                           for door in doors if door.is_allowed_latch)
                   for stage, door_type, resource in uses):
                raise ValueError(
                    f"save table {slot} switch 0x{switch_id:02X} is also used "
                    "by a non-allowlisted TGDR door")

    for stage, switches in EXTRA_AUDITED_LATCHES.items():
        if stage not in stages_by_name:
            raise ValueError(f"audited latch stage missing from GZLE01: {stage}")
        for switch_id in switches:
            slot = stages_by_name[stage]
            uses = slot_door_uses.get((slot, switch_id), set())
            if not uses or any(
                use_stage != stage or resource != "zenshut" or door_type != 2
                for use_stage, door_type, resource in uses
            ):
                raise ValueError(
                    f"{stage}: audited latch 0x{switch_id:02X} no longer "
                    "matches its audited Zenshut placement")
    return dict(stage_switches), dict(slot_switches)


def read_stage_tables(
    iso_path: Path,
) -> tuple[list[tuple[str, int]], list[str], list[DoorSwitch]]:
    with iso_path.open("rb") as disc:
        metadata = prepare.validate_disc_header(disc)
        if metadata.get("disc_id") != "GZLE01":
            raise ValueError(f"expected GZLE01; found {metadata.get('disc_id')!r}")
        entries = prepare.read_fst(
            disc, metadata["fst_offset"], metadata["fst_size"])
        stages: list[tuple[str, int]] = []
        doors: list[DoorSwitch] = []
        skipped: list[str] = []
        names: set[str] = set()
        for entry in entries:
            path = entry["path"]
            if entry["is_dir"] or not path.startswith(STAGE_ROOT) or \
                    not path.endswith("/Stage.arc"):
                continue
            name = path[len(STAGE_ROOT):-len("/Stage.arc")]
            if not name or "/" in name or name.casefold() in names:
                raise ValueError(f"duplicate or malformed stage name: {path}")
            names.add(name.casefold())
            disc.seek(entry["offset"])
            archive = formats.yaz0(disc.read(entry["size"]))
            files = dict(formats.rarc(archive))
            stage_dzs = files.get("dzs/stage.dzs")
            if stage_dzs is None:
                # The retail disc has one resource-only Name stage with no play scene.
                skipped.append(name)
                continue
            stage_dzs = formats.yaz0(stage_dzs)
            save_slot = parse_stage_save_table(stage_dzs, name)
            stages.append((name, save_slot))
            doors.extend(parse_tgdr_switches(stage_dzs, name, save_slot))
    stages.sort(key=lambda row: row[0].casefold())
    if len(stages) < 150:
        raise ValueError(f"only found {len(stages)} playable stages; refusing to generate")
    if dict(stages).get("M_NewD2") != 3:
        raise ValueError("the audited M_NewD2 save-table mapping changed")
    return stages, skipped, doors


def render(
    stages: list[tuple[str, int]],
    stage_allowlist: dict[str, set[int]],
    slot_allowlist: dict[int, set[int]],
) -> str:
    lines = [
        "/*",
        " * Generated from the user's GZLE01 stage archives and STAG.mProp.",
        " * Memory switches require both a save-table mask and an exact stage map.",
        " * Only the already audited M_NewD2 switches 0x3C, 0x3F, and 0x40",
        " * are admitted. TGDR door candidates are not runtime-verified yet.",
        " */",
        "#ifndef BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_H",
        "#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_H",
        "",
        "#include <stdint.h>",
        "",
        "#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED 1",
        "#define BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED 1",
        f"#define BLUEWAKE_COOP_SWITCH_STAGE_COUNT {len(stages)}u",
        "",
        "static const uint8_t bluewake_coop_memory_switch_exclusions[16][16] = {",
    ]
    for slot in range(16):
        masks = [0xFF] * 16
        for switch_id in slot_allowlist.get(slot, set()):
            byte_index, bit_index = divmod(switch_id, 8)
            masks[byte_index] &= ~(1 << bit_index)
        contents = ", ".join(f"0x{value:02X}u" for value in masks)
        lines.append(f"    {{{contents}}},")
    lines += [
        "};",
        "",
        "typedef struct BlueWakeCoopStageSwitchTable {",
        "    uint8_t stage_name[8];",
        "    uint8_t save_slot;",
        "    uint32_t memory_words[4];",
        "    uint32_t dan_words[2];",
        "    uint16_t zone_words[64][3];",
        "    uint32_t toggle_memory_words[2];",
        "} BlueWakeCoopStageSwitchTable;",
        "",
        "static const BlueWakeCoopStageSwitchTable",
        "bluewake_coop_stage_switch_table[BLUEWAKE_COOP_SWITCH_STAGE_COUNT] = {",
    ]
    for name, save_slot in stages:
        memory_mask = sum(1 << switch for switch in stage_allowlist.get(name, set()))
        memory_words = [
            (memory_mask >> (word_index * 32)) & 0xFFFFFFFF
            for word_index in range(4)
        ]
        mem = ", ".join(f"0x{word:08X}u" for word in memory_words)
        lines.append(
            f"    {{{c_name(name)}, {save_slot}u, {{{mem}}}, {{0u, 0u}}, "
            "{{0u}}, {0u, 0u}},")
    lines += ["};", "", "#endif", ""]
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path, help="user-owned GZLE01 revision 0 image")
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--check", action="store_true",
                        help="fail if the output differs; do not write it")
    args = parser.parse_args()
    stages, skipped, doors = read_stage_tables(args.iso)
    stage_allowlist, slot_allowlist = derive_memory_allowlists(stages, doors)
    generated = render(stages, stage_allowlist, slot_allowlist)
    if args.check:
        if not args.output.is_file() or args.output.read_text(encoding="utf-8") != generated:
            print(f"stale generated co-op stage table: {args.output}", file=sys.stderr)
            return 1
    else:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with args.output.open("w", encoding="utf-8", newline="\n") as output:
            output.write(generated)
    print(f"{len(stages)} playable stages mapped; {len(skipped)} resource-only stage skipped")
    for name, table in stages:
        switches = sorted(stage_allowlist.get(name, set()))
        if switches:
            values = ",".join(f"0x{switch:02X}" for switch in switches)
            print(f"memory allowlist: {name} save-table={table} switches={values}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
