#!/usr/bin/env python3
"""Copy a GXRuntime card and set one persistent Wind Waker event flag.

    scripts/card_set_event_flag.py IN.card OUT.card EVENT_REGISTER_ID [SLOT]

For example, 0x0F80 sets event flag MET_KORL in quest log 1. The input card
is never modified. Both redundant save copies and their checksums are updated.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import card_container  # noqa: E402
from save_set_restart import BLOCK, QUEST, QUEST_DATA, block_checksum, quest_checksum  # noqa: E402

SAVE_EVENT_FLAGS = 0x618
SAVE_EVENT_FLAG_BYTES = 0x100


def set_event_flag(data, register_id, slot=1):
    """Set register_id (high byte = event byte, low byte = bit mask) in DATA."""
    if not 1 <= slot <= 3:
        raise ValueError("SLOT must be 1, 2, or 3")
    event_byte, mask = register_id >> 8, register_id & 0xFF
    if register_id < 0 or register_id > 0xFFFF or event_byte >= SAVE_EVENT_FLAG_BYTES:
        raise ValueError("event register ID must be a 16-bit value")
    if not mask or mask & (mask - 1):
        raise ValueError("event register ID must contain exactly one bit mask")
    if len(data) != 12 * BLOCK:
        raise ValueError("Wind Waker card payload must be a 12-block save")

    changed = []
    for copy in (0, 1):
        # The card-container entry is the raw save payload. Its first 64-byte
        # header is used only by Dolphin .gci exports, not by this GXRuntime
        # representation (card_set_restart.py uses the same base=0 layout).
        block = BLOCK * (1 + copy)
        quest = block + 8 + (slot - 1) * QUEST
        if struct.unpack_from(">Q", data, quest + QUEST_DATA)[0] != quest_checksum(
            data[quest:quest + QUEST]
        ):
            raise ValueError(f"quest log {slot}, copy {copy + 1}, has a bad checksum")
        flag_offset = quest + SAVE_EVENT_FLAGS + event_byte
        before = data[flag_offset]
        data[flag_offset] |= mask
        changed.append((flag_offset, before, data[flag_offset]))
        struct.pack_into(">Q", data, quest + QUEST_DATA,
                         quest_checksum(data[quest:quest + QUEST]))
        struct.pack_into(">I", data, block + BLOCK - 4,
                         block_checksum(data[block:block + BLOCK]))
    return changed


def main(argv):
    if len(argv) not in (4, 5):
        sys.exit(__doc__)
    source, output = argv[1:3]
    if os.path.abspath(source) == os.path.abspath(output):
        sys.exit("write to a new file, not over IN")
    register_id = int(argv[3], 0)
    slot = int(argv[4], 0) if len(argv) == 5 else 1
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
                set_event_flag(save, register_id, slot)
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
            print(f"wrote {output}: quest log {slot}, event register 0x{register_id:04X} set")
            return 0
        cursor = start + entry["length"]
    sys.exit(f"{source} has no Wind Waker save (gczelda)")


if __name__ == "__main__":
    sys.exit(main(sys.argv))
