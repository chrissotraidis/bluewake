# SPDX-License-Identifier: GPL-3.0-or-later
"""Drift-pin coop_visual_refresh_cache.c.

See docs/status/COOP_VISUAL_REFRESH_CACHE_CLEARED_2026-12-04.md.
"""

import os
import unittest


ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "runtime", "host", "src", "coop_visual_refresh_cache.c")
HDR = os.path.join(ROOT, "runtime", "host", "src", "coop_visual_refresh_cache.h")


def _read(path):
    with open(path, "r", encoding="utf-8") as fh:
        return fh.read()


class CoopVisualRefreshCacheClearedTest(unittest.TestCase):
    def test_capacity_1024_power_of_two_mask(self) -> None:
        hdr = _read(HDR)
        self.assertIn(
            "BLUEWAKE_COOP_VISUAL_REFRESH_CACHE_CAPACITY = 1024u",
            hdr,
        )
        src = _read(SRC)
        self.assertIn(
            "actor & (BLUEWAKE_COOP_VISUAL_REFRESH_CACHE_CAPACITY - 1u)",
            src,
        )

    def test_zero_key_rejection_contains(self) -> None:
        src = _read(SRC)
        contains_slice = src[src.index("_contains("):src.index("_store(")]
        self.assertIn("pose->actor == 0u", contains_slice)
        self.assertIn("pose->process_id == 0u", contains_slice)
        self.assertIn("pose->process_id == UINT32_MAX", contains_slice)
        self.assertIn("pose->model == 0u", contains_slice)
        self.assertIn("pose->actor_id == 0u", contains_slice)

    def test_zero_key_rejection_store(self) -> None:
        src = _read(SRC)
        store_slice = src[src.index("_store("):src.index("_forget_actor(")]
        self.assertIn("pose->actor == 0u", store_slice)
        self.assertIn("pose->process_id == 0u", store_slice)
        self.assertIn("pose->process_id == UINT32_MAX", store_slice)
        self.assertIn("pose->model == 0u", store_slice)
        self.assertIn("pose->actor_id == 0u", store_slice)

    def test_pose_equal_checks_all_seven_fields(self) -> None:
        src = _read(SRC)
        equal_slice = src[src.index("visual_pose_equal("):src.index(
            "_contains("
        )]
        for field in (
            "actor",
            "process_id",
            "model",
            "actor_id",
            "position_bits",
            "scale_bits",
            "shape_angles",
        ):
            self.assertIn(field, equal_slice, field)

    def test_forget_actor_is_scoped(self) -> None:
        src = _read(SRC)
        self.assertIn("entry->valid && entry->pose.actor == actor", src)

    def test_store_sets_valid_after_pose(self) -> None:
        src = _read(SRC)
        store_slice = src[src.index("_store("):src.index("_forget_actor(")]
        # pose write must come before valid = true (no partial-visibility shape
        # would matter under g_state_lock anyway, but drift-pin the order).
        pose_idx = store_slice.index("entry->pose = *pose;")
        valid_idx = store_slice.index("entry->valid = true;")
        self.assertLess(pose_idx, valid_idx)

    def test_pose_fields_are_bit_patterns(self) -> None:
        hdr = _read(HDR)
        self.assertIn("uint32_t position_bits[3];", hdr)
        self.assertIn("uint32_t scale_bits[3];", hdr)
        self.assertIn("int16_t shape_angles[3];", hdr)


if __name__ == "__main__":
    unittest.main()
