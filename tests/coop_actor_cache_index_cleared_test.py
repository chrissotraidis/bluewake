# SPDX-License-Identifier: GPL-3.0-or-later
"""Drift-pinner for the actor-cache index clear on 2026-12-04.

Pins the properties the clear doc relies on so a future
regression trips a test rather than an in-production miss.
"""

from __future__ import annotations

import pathlib
import re
import unittest

_REPO = pathlib.Path(__file__).resolve().parent.parent
_SRC = _REPO / "runtime" / "host" / "src" / "coop_actor_cache_index.c"
_HDR = _REPO / "runtime" / "host" / "src" / "coop_actor_cache_index.h"


class ActorCacheIndexClearedTest(unittest.TestCase):
    def setUp(self) -> None:
        self.assertTrue(_SRC.exists(), f"{_SRC} missing")
        self.assertTrue(_HDR.exists(), f"{_HDR} missing")
        self.src = _SRC.read_text(encoding="utf-8")
        self.hdr = _HDR.read_text(encoding="utf-8")

    def test_table_capacity_is_8192(self) -> None:
        self.assertRegex(
            self.hdr,
            r"BLUEWAKE_COOP_ACTOR_CACHE_INDEX_CAPACITY\s+8192u\b",
        )

    def test_max_entries_is_4096(self) -> None:
        self.assertRegex(
            self.src,
            r"BLUEWAKE_COOP_ACTOR_CACHE_MAX_ENTRIES\s*=\s*4096u",
        )

    def test_encoded_is_actor_index_plus_one(self) -> None:
        self.assertIn("(uint16_t)(actor_index + 1u)", self.src)

    def test_find_guards_slot_against_actor_count(self) -> None:
        self.assertIn("actor_index >= actor_count", self.src)

    def test_build_memsets_before_validation(self) -> None:
        build_match = re.search(
            r"bluewake_coop_actor_cache_index_build\s*\([^)]*\)\s*\{([^}]*)",
            self.src,
            re.DOTALL,
        )
        self.assertIsNotNone(build_match, "build function not found")
        body = build_match.group(1)
        memset_pos = body.find("memset(index, 0")
        self.assertGreaterEqual(memset_pos, 0, "memset missing from build")
        count_check_pos = body.find("actor_count >")
        self.assertGreaterEqual(count_check_pos, 0, "count check missing")
        self.assertLess(
            memset_pos,
            count_check_pos,
            "memset must come before the actor_count validation",
        )


if __name__ == "__main__":
    unittest.main()
