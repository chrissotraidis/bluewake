import sys
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import card_set_power_bracelet as bracelet
from save_set_restart import BLOCK, QUEST, block_checksum, quest_checksum


class CardSetPowerBraceletTest(unittest.TestCase):
    def make_save(self):
        data = bytearray(12 * BLOCK)
        for copy in (0, 1):
            block = BLOCK * (1 + copy)
            for slot in range(3):
                quest = block + 8 + slot * QUEST
                data[quest + 0x768:quest + 0x770] = quest_checksum(
                    data[quest:quest + QUEST]
                ).to_bytes(8, "big")
            data[block + BLOCK - 4:block + BLOCK] = block_checksum(
                data[block:block + BLOCK]
            ).to_bytes(4, "big")
        return data

    def test_sets_equipped_bracelet_and_ownership_in_both_copies(self):
        data = self.make_save()
        original = bytes(data)
        bracelet.grant_power_bracelet(data, 2)
        self.assertEqual(bytes(self.make_save()), original)
        for copy in (0, 1):
            block = BLOCK * (1 + copy)
            quest = block + 8 + QUEST
            self.assertEqual(data[quest + 0x10], 0x28)
            self.assertEqual(data[quest + 0xB6] & 1, 1)
            self.assertEqual(
                int.from_bytes(data[quest + 0x768:quest + 0x770], "big"),
                quest_checksum(data[quest:quest + QUEST]),
            )
            self.assertEqual(
                int.from_bytes(data[block + BLOCK - 4:block + BLOCK], "big"),
                block_checksum(data[block:block + BLOCK]),
            )

    def test_rejects_bad_size_slot_and_corrupt_quest(self):
        with self.assertRaises(ValueError):
            bracelet.grant_power_bracelet(bytearray(8), 1)
        with self.assertRaises(ValueError):
            bracelet.grant_power_bracelet(self.make_save(), 4)
        data = self.make_save()
        data[BLOCK + 8 + 0x100] ^= 1
        with self.assertRaises(ValueError):
            bracelet.grant_power_bracelet(data, 1)


if __name__ == "__main__":
    unittest.main()
