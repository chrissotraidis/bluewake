# SPDX-License-Identifier: GPL-3.0-or-later
"""Drift-pinner for the placed-replica dual index clear on 2026-12-04.

Pins atomic-rollback and encoding properties the clear doc
depends on.
"""

from __future__ import annotations

import pathlib
import re
import unittest

_REPO = pathlib.Path(__file__).resolve().parent.parent
_SRC = _REPO / "runtime" / "host" / "src" / "coop_placed_replica_index.c"
_HDR = _REPO / "runtime" / "host" / "src" / "coop_placed_replica_index.h"


class PlacedReplicaIndexClearedTest(unittest.TestCase):
    def setUp(self) -> None:
        self.assertTrue(_SRC.exists(), f"{_SRC} missing")
        self.assertTrue(_HDR.exists(), f"{_HDR} missing")
        self.src = _SRC.read_text(encoding="utf-8")
        self.hdr = _HDR.read_text(encoding="utf-8")

    def test_table_capacity_is_2048(self) -> None:
        self.assertRegex(
            self.hdr,
            r"BLUEWAKE_COOP_PLACED_REPLICA_INDEX_CAPACITY\s+2048u\b",
        )

    def test_identity_capacity_is_1023(self) -> None:
        self.assertRegex(
            self.hdr,
            r"BLUEWAKE_COOP_PLACED_REPLICA_CAPACITY\s+1023u\b",
        )

    def test_dual_insert_has_rollback_label(self) -> None:
        # Both insert passes must jump to the shared `invalid` label
        # on any failure, and `invalid` must memset the whole index.
        self.assertIn("invalid:", self.src)
        self.assertEqual(
            self.src.count("goto invalid"),
            # 1 zero-id/actor (shared guard); 2 duplicate hits
            # (guest + id); 2 probe-exhaustion legs (guest + id)
            # via `if (!guest_inserted)` / `if (!id_inserted)`.
            5,
            "goto invalid count changed — review rollback discipline",
        )
        # invalid: label memsets to zero, then returns false.
        invalid_match = re.search(
            r"invalid:\s*\n\s*memset\(index,\s*0,\s*sizeof\(\*index\)\);\s*\n\s*return\s+false;",
            self.src,
        )
        self.assertIsNotNone(
            invalid_match, "invalid label must memset then return false"
        )

    def test_valid_flag_is_final_write_before_success_return(self) -> None:
        # `index->valid = true;` must appear exactly once in build,
        # right before the success return.
        build_match = re.search(
            r"bluewake_coop_placed_replica_index_build\s*\([^)]*\)\s*\{(.*?)\n\}\s*\n\n",
            self.src,
            re.DOTALL,
        )
        self.assertIsNotNone(build_match, "build function not found")
        body = build_match.group(1)
        valid_pos = body.find("index->valid = true;")
        self.assertGreaterEqual(valid_pos, 0, "valid=true missing")
        tail = body[valid_pos:]
        # Only the success return must follow the valid-write.
        self.assertRegex(tail, r"index->valid\s*=\s*true;\s*\n\s*return\s+true;")

    def test_both_lookups_check_identity_valid(self) -> None:
        for fn in (
            "bluewake_coop_placed_replica_index_find_guest",
            "bluewake_coop_placed_replica_index_find_id",
        ):
            match = re.search(
                re.escape(fn) + r"\s*\([^)]*\)\s*\{(.*?)\n\}",
                self.src,
                re.DOTALL,
            )
            self.assertIsNotNone(match, f"{fn} not found")
            self.assertIn(
                "identity->valid",
                match.group(1),
                f"{fn} must re-verify identity->valid",
            )

    def test_encoded_is_index_plus_one(self) -> None:
        # Both insert sites use the (i + 1u) encoding.
        self.assertGreaterEqual(
            len(re.findall(r"\(uint16_t\)\(i\s*\+\s*1u\)", self.src)),
            2,
        )


if __name__ == "__main__":
    unittest.main()
