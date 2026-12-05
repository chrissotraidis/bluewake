"""Fix-contract test for door-spends queue-FULL conflation.

See docs/status/COOP_DOOR_SPENDS_QUEUE_FULL_CONFLATED_2026-12-04.md.

`bluewake_coop_door_spends_note_with_switch` in
`coop_door_spends.c` collapses three outcomes (permanent
invalid, intentional conflict reject, transient queue FULL)
into a single `bool false`. The single caller at
`main.c:9983-9989` logs "queue full or invalid" and
early-returns, so transient fill silently loses the spend
attribution.

The test pins the vulnerable shape as it is today, and is
skipped once a tri-state return (CAPACITY variant) lands.
"""

from __future__ import annotations

import pathlib
import re
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = REPO_ROOT / "runtime" / "host" / "src" / "coop_door_spends.c"
HDR = REPO_ROOT / "runtime" / "host" / "src" / "coop_door_spends.h"
MAIN = REPO_ROOT / "runtime" / "host" / "src" / "main.c"


def _read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


def _has_tri_state(src: str, hdr: str) -> bool:
    # Return-type widened off `bool`, OR a CAPACITY-ish enum variant
    # defined in the module, OR the caller's log no longer conflates.
    enum_variant = re.search(
        r"BLUEWAKE_COOP_DOOR_SPEND_NOTE_(CAPACITY|FULL|RETRY_LATER)",
        hdr + src,
    )
    if enum_variant is not None:
        return True
    typed_return = re.search(
        r"BlueWakeCoopDoorSpendNote\s+bluewake_coop_door_spends_note",
        hdr + src,
    )
    return typed_return is not None


_SRC_TEXT = _read(SRC) if SRC.exists() else ""
_HDR_TEXT = _read(HDR) if HDR.exists() else ""
_MAIN_TEXT = _read(MAIN) if MAIN.exists() else ""
_FIX_APPLIED = _has_tri_state(_SRC_TEXT, _HDR_TEXT)


class DoorSpendsConflationContract(unittest.TestCase):
    """Pins today's single-bool return and the caller's conflation log."""

    @unittest.skipUnless(SRC.exists(), "coop_door_spends.c must exist")
    def test_source_file_present(self) -> None:
        self.assertTrue(SRC.exists())
        self.assertTrue(HDR.exists())

    @unittest.skipIf(_FIX_APPLIED, "tri-state return landed")
    def test_primitive_still_returns_bool(self) -> None:
        # The vulnerable shape today: `bool` return on both header and
        # source declarations of note_with_switch.
        self.assertRegex(
            _HDR_TEXT,
            r"bool\s+bluewake_coop_door_spends_note_with_switch",
        )
        self.assertRegex(
            _SRC_TEXT,
            r"bool\s+bluewake_coop_door_spends_note_with_switch",
        )

    @unittest.skipIf(_FIX_APPLIED, "tri-state return landed")
    def test_capacity_leg_still_returns_false(self) -> None:
        # Lines 69-70 today: `if (free_candidate == NULL) return false;`
        self.assertRegex(
            _SRC_TEXT,
            r"free_candidate\s*==\s*NULL\s*\)\s*\n?\s*return\s+false\s*;",
        )

    @unittest.skipIf(_FIX_APPLIED, "tri-state return landed")
    def test_caller_log_still_conflates(self) -> None:
        # The main.c caller logs "queue full or invalid" — proof that
        # the two outcomes are indistinguishable to the caller.
        self.assertIn("queue full or invalid", _MAIN_TEXT)

    @unittest.skipIf(_FIX_APPLIED, "tri-state return landed")
    def test_capacity_is_sixteen(self) -> None:
        # Drift-pin the capacity constant so future bumps surface as
        # a distinct review event.
        self.assertRegex(
            _HDR_TEXT,
            r"BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES\s+16u",
        )


if __name__ == "__main__":
    unittest.main()
