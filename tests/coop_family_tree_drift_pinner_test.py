"""Cross-subsystem drift-pinner for the three 2026-12-04 bug families.

Gate against silent regression of:

  Family 1 — Queue-FULL / invalid conflation (6 known sites)
  Family 2 — Fire-and-forget emit silent-drop in main.c (14 known sites)
  Family 3 — Partial-write-on-error (3 known sites)

See docs/status/COOP_FAMILY_TREE_DRIFT_PINNER_2026-12-04.md.

Per-family `_FIX_APPLIED` detection lets each class auto-skip once
the corresponding fix shape lands.
"""

from __future__ import annotations

import pathlib
import re
import unittest


_REPO = pathlib.Path(__file__).resolve().parents[1]
_SERVER_C = _REPO / "windows" / "src" / "coop_server.c"
_MAIN_C = _REPO / "runtime" / "host" / "src" / "main.c"
_CLIENT_C = _REPO / "runtime" / "host" / "src" / "coop_client.c"
_PROTOCOL_C = _REPO / "runtime" / "host" / "src" / "coop_protocol.c"
_ACTOR_TRANSFORM_C = _REPO / "runtime" / "host" / "src" / "coop_actor_transform.c"
_PENDING_KEY_RECEIPTS_C = _REPO / "runtime" / "host" / "src" / "coop_pending_key_receipts.c"
_DOOR_SPENDS_C = _REPO / "runtime" / "host" / "src" / "coop_door_spends.c"
_WORLD_STATE_C = _REPO / "runtime" / "host" / "src" / "coop_world_state.c"

_DOCS = _REPO / "docs" / "status"


def _read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


# ---------------------------------------------------------------------------
# Family 1 — Queue-FULL / invalid conflation
# ---------------------------------------------------------------------------

# Fix recognition: a RETRY_LATER wire-result variant surfaced anywhere
# in server + runtime/host (single source of truth), OR every one of the
# six primitives switched to a tri-state return.
def _family1_fix_applied() -> bool:
    try:
        corpus = _read(_SERVER_C) + _read(_PENDING_KEY_RECEIPTS_C) + _read(_DOOR_SPENDS_C)
    except Exception:
        return False
    return "BLUEWAKE_COOP_WORLD_EVENT_RESULT_RETRY_LATER" in corpus


_F1_FIX = _family1_fix_applied()


@unittest.skipIf(_F1_FIX, "RETRY_LATER variant landed; Family 1 drift-pin retired")
class Family1QueueFullConflationCount(unittest.TestCase):
    """Six known conflation sites — any count change forces review."""

    def test_six_sites_banked(self) -> None:
        banked = [
            _DOCS / "COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md",
            _DOCS / "COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md",
            _DOCS / "COOP_SERVER_GENERIC_WORLD_REDUCER_FULL_CONFLATED_2026-12-04.md",
            _DOCS / "COOP_PENDING_KEY_RECEIPTS_QUEUE_FULL_CONFLATED_2026-12-04.md",
            _DOCS / "COOP_DOOR_SPENDS_QUEUE_FULL_CONFLATED_2026-12-04.md",
        ]
        # 5 docs, but txn_ledger covers two handlers (bomb + beedle), giving 6 sites.
        for doc in banked:
            self.assertTrue(doc.exists(), f"missing conflation doc: {doc}")

    def test_server_still_has_pig_hit_duplicate_conflation(self) -> None:
        text = _read(_SERVER_C)
        pattern = re.compile(
            r"const bool valid = duplicate \|\|\s*\(\s*"
            r"pig_hit_result_command_locked\([^)]*\)\s*&&\s*"
            r"queue_pig_hit_command_locked\([^)]*\)\s*\)\s*;",
            re.DOTALL,
        )
        self.assertRegex(text, pattern,
            "pig-hit `duplicate || (A && B)` conflation shape no longer present")

    def test_server_still_has_bomb_and_beedle_txn_accepted_bool(self) -> None:
        text = _read(_SERVER_C)
        for primitive in (
            "bomb_transaction_apply_locked",
            "beedle_transaction_apply_locked",
        ):
            self.assertRegex(
                text,
                rf"const bool accepted = {primitive}\s*\(",
                f"{primitive} no longer returns via single-bool accepted",
            )

    def test_server_still_has_three_world_full_return_sites(self) -> None:
        # Two in world_state (TRANSIENT_SWITCH, generic new-object),
        # one in coop_server itself (pending-pickup table).
        world_returns = re.findall(
            r"return\s+BLUEWAKE_COOP_WORLD_FULL\s*;", _read(_WORLD_STATE_C)
        )
        server_returns = re.findall(
            r"return\s+BLUEWAKE_COOP_WORLD_FULL\s*;", _read(_SERVER_C)
        )
        self.assertEqual(
            len(world_returns), 2,
            f"expected 2 WORLD_FULL return sites in coop_world_state.c, "
            f"found {len(world_returns)} — add a per-site doc and update "
            f"the family-tree pinner"
        )
        self.assertEqual(
            len(server_returns), 1,
            f"expected 1 WORLD_FULL return site in coop_server.c, "
            f"found {len(server_returns)} — add a per-site doc and update "
            f"the family-tree pinner"
        )

    def test_client_side_push_still_single_bool(self) -> None:
        receipts = _read(_PENDING_KEY_RECEIPTS_C)
        door_spends = _read(_DOOR_SPENDS_C)
        # These primitives must still return bool for the conflation to exist.
        # If either goes tri-state, that's a per-family fix and the whole
        # class skips above; this guard catches the case where one is
        # rewritten without surfacing the tri-state keyword to the corpus
        # the fix-detector checks.
        self.assertRegex(
            receipts,
            r"\bbool\s+\w*push\w*\s*\(",
            "coop_pending_key_receipts push shape missing",
        )
        self.assertRegex(
            door_spends,
            r"\bbool\s+\w*note_with_switch\w*\s*\(",
            "coop_door_spends note_with_switch shape missing",
        )


# ---------------------------------------------------------------------------
# Family 2 — Fire-and-forget emit silent-drop in main.c
# ---------------------------------------------------------------------------

def _family2_fix_applied() -> bool:
    try:
        corpus = _read(_MAIN_C) + _read(_CLIENT_C)
    except Exception:
        return False
    if "RETRY_LATER" in corpus:
        return True
    if re.search(
        r"host_coop_retry_submit_|bluewake_coop_retry_queue_push", corpus
    ):
        return True
    return False


_F2_FIX = _family2_fix_applied()

# The expected total, by submit identifier. Count of `(void)…(` call sites.
_F2_EXPECTED = {
    r"\(void\)bluewake_coop_client_submit_world_event\(": 4,
    r"\(void\)host_coop_pickup_submit_reservation\(": 4,
    r"\(void\)host_coop_pickup_submit_final_claim\(": 4,
    r"\(void\)host_coop_submit_transient_switch\(": 1,
    r"\(void\)bluewake_coop_client_finish_bomb\(": 1,
}


@unittest.skipIf(_F2_FIX, "retry helper or RETRY_LATER landed; Family 2 drift-pin retired")
class Family2FireAndForgetEmitCount(unittest.TestCase):
    """Fourteen known silent-drop sites — any count drift forces review."""

    def test_banked_docs_present(self) -> None:
        for name in (
            "COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md",
            "COOP_MAIN_FIRE_AND_FORGET_EMIT_FAMILY_EXTENSION_2026-12-04.md",
        ):
            self.assertTrue(
                (_DOCS / name).exists(), f"missing silent-drop doc: {name}"
            )

    def test_per_identifier_void_discard_counts_match(self) -> None:
        main_text = _read(_MAIN_C)
        total = 0
        for pattern, expected in _F2_EXPECTED.items():
            hits = re.findall(pattern, main_text)
            self.assertEqual(
                len(hits), expected,
                f"main.c `{pattern}` discard count changed: "
                f"expected {expected}, found {len(hits)}. "
                f"Add per-site doc + update the family-tree pinner.",
            )
            total += len(hits)
        # 4 + 4 + 4 + 1 + 1 = 14 total.
        self.assertEqual(
            total, 14,
            f"family-2 total discard count drifted from 14 to {total}",
        )


# ---------------------------------------------------------------------------
# Family 3 — Partial-write-on-error
# ---------------------------------------------------------------------------

def _family3_fix_applied() -> bool:
    """Any of the three partial-write primitives switched to a staged-write.

    Per-site tests already recognize stage-then-commit rewrites.
    Here we just mirror that: if neither read_pose nor the two
    actor_transform helpers still write-then-validate, the family
    is effectively closed.
    """
    try:
        protocol = _read(_PROTOCOL_C)
        transform = _read(_ACTOR_TRANSFORM_C)
    except Exception:
        return False

    # Simple sentinel: look for "staged" or "stage_" tokens near the
    # three helper names, indicating the staged-local rewrite landed.
    def _staged_near(text: str, needle: str) -> bool:
        idx = text.find(needle)
        if idx < 0:
            return True  # helper gone entirely => definitely not conflating
        window = text[idx : idx + 1800]
        return bool(
            re.search(r"\bstaged\b|\bstage_pose\b|\bfinite_check_pass\b", window)
        )

    read_pose_fixed = _staged_near(protocol, "read_pose(")
    offset_fixed = _staged_near(transform, "bluewake_coop_pose_spawn_offset")
    attach_fixed = _staged_near(transform, "bluewake_coop_actor_attachment_compose")
    return read_pose_fixed and offset_fixed and attach_fixed


_F3_FIX = _family3_fix_applied()


@unittest.skipIf(_F3_FIX, "staged-write fix landed for all 3 sites; Family 3 drift-pin retired")
class Family3PartialWriteOnErrorCount(unittest.TestCase):
    """Three known partial-write sites; any new helper sibling must be banked."""

    def test_banked_docs_present(self) -> None:
        for name in (
            "COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md",
            "COOP_ACTOR_TRANSFORM_PARTIAL_WRITE_ON_ERROR_2026-12-04.md",
            "COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md",
        ):
            self.assertTrue(
                (_DOCS / name).exists(),
                f"missing partial-write doc: {name}",
            )

    def test_read_pose_still_present(self) -> None:
        self.assertIn("read_pose(", _read(_PROTOCOL_C),
            "inner read_pose helper disappeared without a doc update")

    def test_two_transform_helpers_still_present(self) -> None:
        text = _read(_ACTOR_TRANSFORM_C)
        for name in (
            "bluewake_coop_pose_spawn_offset",
            "bluewake_coop_actor_attachment_compose",
        ):
            self.assertIn(
                name, text,
                f"transform helper {name} disappeared without a doc update",
            )

    def test_sibling_hunt_closed_doc_still_lists_three_sites(self) -> None:
        doc = (_DOCS / "COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md"
               ).read_text(encoding="utf-8", errors="replace")
        for anchor in (
            "read_pose",
            "pose-offset",
            "attachment-compose",
        ):
            self.assertIn(
                anchor, doc,
                f"family-cleared doc no longer mentions {anchor}; "
                f"a fourth sibling likely landed",
            )


# ---------------------------------------------------------------------------
# Cross-family: the summary doc itself is present and names every family.
# ---------------------------------------------------------------------------

class FamilyTreePinnerDocPresent(unittest.TestCase):
    def test_doc_present_and_covers_all_three_families(self) -> None:
        doc = _DOCS / "COOP_FAMILY_TREE_DRIFT_PINNER_2026-12-04.md"
        self.assertTrue(doc.exists(), f"missing: {doc}")
        text = doc.read_text(encoding="utf-8", errors="replace")
        for anchor in (
            "Family 1 — Queue-FULL",
            "Family 2 — Fire-and-forget",
            "Family 3 — Partial-write",
        ):
            self.assertIn(anchor, text, f"missing family header: {anchor!r}")


if __name__ == "__main__":
    unittest.main()
