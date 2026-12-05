"""Fix-contract test for the generic world-reducer FULL/INVALID conflation.

Pins the vulnerable pattern in windows/src/coop_server.c where the
tri-state BlueWakeCoopWorldApplyResult is collapsed to a two-state
wire result, mapping both WORLD_FULL (transient) and WORLD_INVALID
(permanent) to REJECTED, while ack-advancing the event so the
client retires it. See:
  docs/status/COOP_SERVER_GENERIC_WORLD_REDUCER_FULL_CONFLATED_2026-12-04.md
"""

from __future__ import annotations

import pathlib
import re
import unittest


REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
SERVER_C = REPO_ROOT / "windows" / "src" / "coop_server.c"
WORLD_C = REPO_ROOT / "runtime" / "host" / "src" / "coop_world_state.c"


def _read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def _generic_dispatch_slice(server_text: str) -> str:
    """Slice from the generic-dispatch anchor to the apply_result mapping.

    Anchors on the `beedle_award = proposal.kind ==` fingerprint unique
    to the per-packet world-event dispatcher body; walks forward to the
    terminating `ReleaseSRWLockExclusive` after the result-mapping.
    """
    anchor = server_text.find("const bool beedle_award = proposal.kind ==")
    assert anchor >= 0, "Generic world-event dispatch anchor not found"
    end = server_text.find(
        "ReleaseSRWLockExclusive(&g_state_lock);", anchor
    )
    assert end > anchor, "Generic dispatch slice end not found"
    return server_text[anchor:end]


def _fix_applied(server_text: str) -> bool:
    """Detect any of the fix shapes documented in the fix-lane section."""
    slice_ = _generic_dispatch_slice(server_text)
    retry_later_variant = re.search(
        r"BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER", slice_
    )
    # A separate branch for WORLD_FULL before the ack-advance.
    pre_ack_full_bail = re.search(
        r"apply_result\s*==\s*BLUEWAKE_COOP_WORLD_FULL[^\n]*\n[^\n]*continue",
        slice_,
    )
    # A non-REJECTED mapping for WORLD_FULL in the result ternary.
    non_rejected_full_mapping = re.search(
        r"BLUEWAKE_COOP_WORLD_FULL\s*\?\s*BLUEWAKE_COOP_WORLD_EVENT_RESULT_(?!REJECTED)",
        slice_,
    )
    return bool(
        retry_later_variant or pre_ack_full_bail or non_rejected_full_mapping
    )


_SERVER_TEXT = _read(SERVER_C)
_WORLD_TEXT = _read(WORLD_C)
_FIX_APPLIED = _fix_applied(_SERVER_TEXT)


@unittest.skipUnless(
    not _FIX_APPLIED,
    "generic world-reducer FULL conflation fix detected; drift-pin retired",
)
class GenericWorldReducerFullConflatedTest(unittest.TestCase):
    """Pin the vulnerable pattern before any fix."""

    def test_wire_result_mapping_still_collapses_full_to_rejected(self) -> None:
        slice_ = _generic_dispatch_slice(_SERVER_TEXT)
        # The vulnerable ternary: APPLIED/DUPLICATE -> ACCEPTED, everything
        # else (including FULL and CONFLICT and INVALID) -> REJECTED.
        pattern = re.compile(
            r"world_event_result\[slot\]\s*=\s*"
            r"\(apply_result\s*==\s*BLUEWAKE_COOP_WORLD_APPLIED\s*\|\|\s*"
            r"apply_result\s*==\s*BLUEWAKE_COOP_WORLD_DUPLICATE\)"
            r"\s*\?\s*BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED"
            r"\s*:\s*BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED",
            re.DOTALL,
        )
        self.assertRegex(slice_, pattern)

    def test_ack_advance_still_fires_when_not_durable_commit_failure(
        self,
    ) -> None:
        slice_ = _generic_dispatch_slice(_SERVER_TEXT)
        self.assertRegex(
            slice_,
            re.compile(
                r"!durable_commit_failure\s*&&\s*proposal\.event_id\s*>\s*"
                r"\s*g_shared_frame\.world_event_acknowledged\[slot\]",
                re.DOTALL,
            ),
        )

    def test_world_full_still_returned_from_both_new_object_paths(
        self,
    ) -> None:
        # Two FULL returns in the reducer: TRANSIENT_SWITCH and generic.
        full_returns = re.findall(
            r"return\s+BLUEWAKE_COOP_WORLD_FULL\s*;", _WORLD_TEXT
        )
        self.assertGreaterEqual(len(full_returns), 2)

    def test_pending_pickup_full_still_returned_from_server(self) -> None:
        # The third FULL return site in the server itself.
        pattern = re.compile(
            r"if\s*\(\s*free_index\s*<\s*0\s*\)\s*\n"
            r"\s*return\s+BLUEWAKE_COOP_WORLD_FULL\s*;",
            re.DOTALL,
        )
        self.assertRegex(_SERVER_TEXT, pattern)

    def test_printf_already_distinguishes_full(self) -> None:
        # The log message proves the server knows FULL is transient;
        # only the wire-result encoding loses it.
        self.assertIn(
            "World-state object capacity reached; proposal rejected.",
            _SERVER_TEXT,
        )


class GenericWorldReducerFullConflatedDocTest(unittest.TestCase):
    """The doc is expected to stay present until the fix lands."""

    def test_doc_present(self) -> None:
        doc = REPO_ROOT / "docs" / "status" / (
            "COOP_SERVER_GENERIC_WORLD_REDUCER_FULL_CONFLATED_2026-12-04.md"
        )
        self.assertTrue(doc.exists(), f"missing: {doc}")
        text = doc.read_text(encoding="utf-8", errors="replace")
        # Cross-reference the family.
        for sibling in (
            "COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04",
            "COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04",
            "COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04",
            "COOP_DOOR_SPENDS_QUEUE_FULL_CONFLATED_2026-12-04",
            "COOP_PIG_FEED_TXN_CLEARED_2026-12-04",
        ):
            self.assertIn(sibling, text, f"missing cross-ref: {sibling}")


if __name__ == "__main__":
    unittest.main()
