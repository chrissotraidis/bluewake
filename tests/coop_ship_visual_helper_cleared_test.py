# SPDX-License-Identifier: GPL-3.0-or-later
"""Drift-pinner for the stateless ship-visual safety predicates."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = (ROOT / "runtime" / "host" / "src" / "coop_ship_visual.c").read_text()
HDR = (ROOT / "runtime" / "host" / "src" / "coop_ship_visual.h").read_text()


class ShipVisualHelperCleared(unittest.TestCase):

    def test_three_exports_return_bool(self):
        for sym in (
            "bluewake_coop_ship_visual_models_are_isolated",
            "bluewake_coop_ship_visual_ranges_are_isolated",
            "bluewake_coop_ship_visual_range_contains_joint",
        ):
            self.assertIn(f"bool {sym}(", SRC)
            self.assertIn(f"bool {sym}(", HDR)

    def test_models_are_isolated_fails_closed_on_zero_and_identity(self):
        slice_ = SRC.split(
            "bluewake_coop_ship_visual_models_are_isolated("
        )[1].split("bool bluewake_coop_ship_visual_ranges_are_isolated")[0]
        # Zero body, zero head, body==head, NULL-with-nonzero-count all bail.
        self.assertIn("body_model == 0u", slice_)
        self.assertIn("head_model == 0u", slice_)
        self.assertIn("body_model == head_model", slice_)
        self.assertIn("protected_models == NULL", slice_)

    def test_ranges_overlap_is_static_and_fails_safe(self):
        self.assertIn("static bool ranges_overlap(", SRC)
        overlap = SRC.split("static bool ranges_overlap(")[1].split(
            "bool bluewake_coop_ship_visual_ranges_are_isolated"
        )[0]
        # Zero size/address → treat as overlapping (safety default).
        self.assertIn("left.address == 0u", overlap)
        self.assertIn("left.size == 0u", overlap)
        self.assertIn("right.address == 0u", overlap)
        self.assertIn("right.size == 0u", overlap)
        # address+size overflow guard.
        self.assertIn("UINT32_MAX - left.size", overlap)
        self.assertIn("UINT32_MAX - right.size", overlap)
        self.assertIn("return true", overlap)

    def test_ranges_are_isolated_guards_null_and_self_overlap(self):
        slice_ = SRC.split(
            "bool bluewake_coop_ship_visual_ranges_are_isolated("
        )[1].split("bool bluewake_coop_ship_visual_range_contains_joint")[0]
        self.assertIn("protected_ranges == NULL", slice_)
        # Body/head self-overlap check comes before the protected loop.
        self_overlap = slice_.index("ranges_overlap(body, head)")
        loop_start = slice_.index("for (size_t i = 0u")
        self.assertLess(self_overlap, loop_start)

    def test_range_contains_joint_guards_mul_overflow(self):
        slice_ = SRC.split(
            "bool bluewake_coop_ship_visual_range_contains_joint("
        )[1]
        self.assertIn("matrix_size = 0x30u", slice_)
        self.assertIn("UINT32_MAX / matrix_size", slice_)
        self.assertIn("UINT32_MAX - matrices.size", slice_)
        # Final return checks both bounds; overflow-safe subtraction.
        self.assertIn("matrix_size <= matrices.size - offset", slice_)

    def test_matrix_size_literal_consistent(self):
        # 3x4 float J3D transform = 0x30 bytes; header comment and source.
        self.assertIn("0x30u", SRC)
        self.assertIn("0x30 bytes", HDR)


if __name__ == "__main__":
    unittest.main()
