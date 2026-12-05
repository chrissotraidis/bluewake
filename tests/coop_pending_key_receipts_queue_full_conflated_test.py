"""Fix-contract test for pending-key-receipts queue-FULL conflation.

See docs/status/COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04.md.

The vulnerable shape at `coop_pending_key_receipts.c:12-36`
returns a single bool that collapses two distinct failure
modes (invalid receipt vs. 8-entry queue full) into one
indistinguishable `false`. The caller at `main.c:26389`
acknowledges the conflation in its own error log string.

The test pins the vulnerable shape as it is today, and is
automatically skipped once the fix lands.
"""

from __future__ import annotations

import pathlib
import re
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = REPO_ROOT / "runtime" / "host" / "src" / "coop_pending_key_receipts.c"
HDR = REPO_ROOT / "runtime" / "host" / "src" / "coop_pending_key_receipts.h"
MAIN = REPO_ROOT / "runtime" / "host" / "src" / "main.c"


def _read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


SRC_TEXT = _read(SRC)
HDR_TEXT = _read(HDR)
MAIN_TEXT = _read(MAIN)


def _fix_applied() -> bool:
    # Any of three accepted fix shapes:
    #  - a new enum typedef for the push result
    #  - a CAPACITY variant name added to the enum/header/source
    #  - a dedicated "is_full" probe helper in the header
    if re.search(r"\b\w*PendingKeyPushResult\b", HDR_TEXT + SRC_TEXT):
        return True
    if re.search(r"PENDING_KEY_PUSH_CAPACITY", HDR_TEXT + SRC_TEXT):
        return True
    if "pending_key_receipts_is_full" in HDR_TEXT:
        return True
    return False


_FIX_APPLIED = _fix_applied()


class PendingKeyReceiptsQueueFullConflatedTest(unittest.TestCase):

    @unittest.skipUnless(
        not _FIX_APPLIED,
        "fix landed: a tri-state push result or a dedicated full-probe helper "
        "is present in the header/source; the conflation shape is no longer "
        "the current one to pin.",
    )
    def test_push_function_still_returns_bare_bool(self) -> None:
        """Header still declares a single-bool return from push()."""
        m = re.search(
            r"bool\s+bluewake_coop_pending_key_receipts_push\s*\(",
            HDR_TEXT,
        )
        self.assertIsNotNone(
            m,
            "expected the vulnerable bool-returning push() declaration still "
            "in the header; update this test if the signature changed.",
        )

    @unittest.skipUnless(
        not _FIX_APPLIED,
        "fix landed: tri-state or full-probe shape detected.",
    )
    def test_push_body_has_two_distinct_false_legs(self) -> None:
        """Both invalid-leg and capacity-leg still return the same `false`."""
        # Validation leg: receipt or slot out of range -> return false.
        invalid_leg = re.search(
            r"!receipt->key_before_valid[^;]*?return\s+false",
            SRC_TEXT,
            re.DOTALL,
        )
        self.assertIsNotNone(
            invalid_leg,
            "expected the validation leg returning false on invalid receipt; "
            "the vulnerable shape appears to have moved.",
        )
        # Capacity leg: free_entry == NULL -> return false.
        capacity_leg = re.search(
            r"free_entry\s*==\s*NULL[^;]*?return\s+false",
            SRC_TEXT,
            re.DOTALL,
        )
        self.assertIsNotNone(
            capacity_leg,
            "expected the capacity leg returning false when free_entry is "
            "NULL; the vulnerable shape appears to have moved.",
        )

    @unittest.skipUnless(
        not _FIX_APPLIED,
        "fix landed: tri-state or full-probe shape detected.",
    )
    def test_main_caller_still_logs_conflated_message(self) -> None:
        """main.c caller error log still says 'queue full or invalid'."""
        self.assertIn(
            "queue full or invalid",
            MAIN_TEXT,
            "expected the caller's conflated 'queue full or invalid' error "
            "line in main.c; the caller may have been refactored. If so, "
            "update or retire this test.",
        )


if __name__ == "__main__":
    unittest.main()
