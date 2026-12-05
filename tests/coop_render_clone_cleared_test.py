# SPDX-License-Identifier: GPL-3.0-or-later
"""Drift-pin coop_render_clone.c predicates.

See docs/status/COOP_RENDER_CLONE_CLEARED_2026-12-04.md.
"""

import os
import re
import unittest


ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "runtime", "host", "src", "coop_render_clone.c")


def _read():
    with open(SRC, "r", encoding="utf-8") as fh:
        return fh.read()


class CoopRenderCloneClearedTest(unittest.TestCase):
    def test_can_replace_is_three_way_and(self) -> None:
        body = _read()
        # Compact body of can_replace_native_draw is the single expression
        # "model_exists && model_valid && pose_matches_local_rig".
        self.assertRegex(
            body,
            r"return\s+model_exists\s*&&\s*model_valid\s*&&\s*"
            r"pose_matches_local_rig\s*;",
        )

    def test_well_behind_null_fail_open(self) -> None:
        body = _read()
        self.assertIn(
            "if (eye == NULL || center == NULL || position == NULL)",
            body,
        )

    def test_well_behind_per_axis_isfinite_gate(self) -> None:
        body = _read()
        # First arithmetic loop guards each axis with isfinite before the
        # subtraction / dot accumulation.
        self.assertRegex(
            body,
            r"if\s*\(!isfinite\(eye\[axis\]\)\s*\|\|\s*"
            r"!isfinite\(center\[axis\]\)\s*\|\|\s*"
            r"!isfinite\(position\[axis\]\)\)",
        )

    def test_well_behind_post_arithmetic_isfinite_gate(self) -> None:
        body = _read()
        # Second gate covers overflow during accumulation.
        self.assertIn("!isfinite(view_length_squared)", body)
        self.assertIn("!isfinite(player_length_squared)", body)
        self.assertIn("!isfinite(dot)", body)

    def test_well_behind_near_camera_fail_open_thresholds(self) -> None:
        body = _read()
        self.assertIn("view_length_squared <= 0.0f", body)
        self.assertIn("player_length_squared <= 1.0f", body)

    def test_well_behind_side_plane_short_circuit(self) -> None:
        body = _read()
        self.assertIn("dot >= 0.0f", body)

    def test_angular_margin_constant(self) -> None:
        body = _read()
        # cos(angle) <= -0.25 ⇒ dot^2 >= 0.0625 * ||view||^2 * ||to_player||^2
        self.assertIn("0.0625f", body)


if __name__ == "__main__":
    unittest.main()
