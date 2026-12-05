#!/usr/bin/env python3
"""Copy a GXRuntime card and give one quest log the Power Bracelets.

    scripts/card_set_power_bracelet.py IN.card OUT.card [SLOT]

This is for disposable local co-op fixtures. The input card is never modified.
Both redundant quest-log copies and the enclosing save/card checksums are
updated. SLOT is the quest log, 1 to 3 (default 1).
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import card_container  # noqa: E402
from save_set_restart import BLOCK, QUEST, block_checksum, quest_checksum  # noqa: E402

PLAYER_STATUS_A = 0x00
SELECT_EQUIP = PLAYER_STATUS_A + 0x0E
COLLECT = 0x0B4
BRACELET_EQUIP_INDEX = 2
BRACELET_COLLECT_BIT = 0x01


def grant_power_bracelet(data, slot=1):
    if not 1 <= slot <= 3:
        raise ValueError("SLOT must be 1, 2, or 3")
    if len(data) != 12 * BLOCK:
        raise ValueError("Wind Waker card payload must be a 12-block save")

    changed = []
    for copy in (0, 1):
        block = BLOCK * (1 + copy)
        quest = block + 8 + (slot - 1) * QUEST
        stored_checksum = struct.unpack_from(">Q", data, quest + 0x768)[0]
        if stored_checksum != quest_checksum(data[quest:quest + QUEST]):
            raise ValueError(
                f"quest log {slot}, copy {copy + 1}, has a bad checksum"
            )

        equip_offset = quest + SELECT_EQUIP + BRACELET_EQUIP_INDEX
        collect_offset = quest + COLLECT + BRACELET_EQUIP_INDEX
        before_equip = data[equip_offset]
        before_collect = data[collect_offset]
        data[equip_offset] = 0x28
        data[collect_offset] |= BRACELET_COLLECT_BIT
        changed.append((copy + 1, before_equip, data[equip_offset],
                        before_collect, data[collect_offset]))

        struct.pack_into(">Q", data, quest + 0x768,
                         quest_checksum(data[quest:quest + QUEST]))
        struct.pack_into(">I", data, block + BLOCK - 4,
                         block_checksum(data[block:block + BLOCK]))
    return changed


def main(argv):
    if len(argv) not in (3, 4):
        sys.exit(__doc__)
    source, output = argv[1:3]
    if os.path.abspath(source) == os.path.abspath(output):
        sys.exit("write to a new file, not over IN")
    slot = int(argv[3], 0) if len(argv) == 4 else 1
    card = card_container.load(source)
    if not card["body_hash_ok"]:
        sys.exit(f"{source} has a damaged card-container body hash")
    blob = bytearray(open(source, "rb").read())
    cursor = card_container.HEADER_SIZE
    for entry in card["files"]:
        start = cursor + card_container.RECORD_SIZE
        if entry["name"] == "gczelda" and entry["game"] == "GZLE01":
            if entry["length"] != 12 * BLOCK or not entry["hash_ok"]:
                sys.exit(f"{source} has no valid 12-block Wind Waker save")
            save = bytearray(entry["data"])
            try:
                changes = grant_power_bracelet(save, slot)
            except ValueError as error:
                sys.exit(str(error))
            blob[start:start + entry["length"]] = save
            struct.pack_into(">I", blob, cursor + 64,
                             card_container.fnv1a_32(save))
            body = blob[card_container.HEADER_SIZE:
                        card_container.HEADER_SIZE + card["body_size"]]
            struct.pack_into(">I", blob, 36, card_container.fnv1a_32(body))
            os.makedirs(os.path.dirname(os.path.abspath(output)), exist_ok=True)
            with open(output, "wb") as handle:
                handle.write(blob)
            for copy, old_equip, new_equip, old_collect, new_collect in changes:
                print(
                    f"copy {copy}: bracelet equip 0x{old_equip:02X}->0x{new_equip:02X}, "
                    f"collect 0x{old_collect:02X}->0x{new_collect:02X}"
                )
            print(f"wrote disposable fixture: {output}")
            return 0
        cursor = start + entry["length"]
    sys.exit(f"{source} has no Wind Waker save (gczelda)")


if __name__ == "__main__":
    sys.exit(main(sys.argv))
