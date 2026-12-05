import sys
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import card_set_event_flag as event_flag
from save_set_restart import BLOCK, QUEST, QUEST_DATA, block_checksum, quest_checksum


class CardSetEventFlagTest(unittest.TestCase):
    def make_save(self):
        data = bytearray(12 * BLOCK)
        for copy in (0, 1):
            block = BLOCK * (1 + copy)
            for slot in range(3):
                quest = block + 8 + slot * QUEST
                data[quest + QUEST_DATA:quest + QUEST_DATA + 8] = (
                    quest_checksum(data[quest:quest + QUEST]).to_bytes(8, "big")
                )
            data[block + BLOCK - 4:block + BLOCK] = block_checksum(
                data[block:block + BLOCK]
            ).to_bytes(4, "big")
        return data

    def test_met_korl_sets_both_redundant_copies_and_valid_checksums(self):
        data = self.make_save()
        original = bytes(data)
        event_flag.set_event_flag(data, 0x0F80, 1)
        self.assertEqual(bytes(self.make_save()), original)
        for copy in (0, 1):
            block = BLOCK * (1 + copy)
            quest = block + 8
            self.assertEqual(data[quest + 0x618 + 0x0F] & 0x80, 0x80)
            self.assertEqual(
                int.from_bytes(data[quest + QUEST_DATA:quest + QUEST_DATA + 8], "big"),
                quest_checksum(data[quest:quest + QUEST]),
            )
            self.assertEqual(
                int.from_bytes(data[block + BLOCK - 4:block + BLOCK], "big"),
                block_checksum(data[block:block + BLOCK]),
            )

    def test_rejects_multibit_register_and_invalid_slot(self):
        with self.assertRaises(ValueError):
            event_flag.set_event_flag(self.make_save(), 0x0FC0)
        with self.assertRaises(ValueError):
            event_flag.set_event_flag(self.make_save(), 0x0F80, 4)


if __name__ == "__main__":
    unittest.main()
