"""Locks the fix-contract for world-event result single-slot loss.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-03.md`).

The shared-frame carries ONE result slot per player. Back-to-back
durable-receipt events in a single frame collide — only the last
survives. Fix: widen to a ring (or a cursor+queue) and have the
client ingest every unseen entry per poll.

This test pins the current single-slot shape as evidence the
doc is grounded. The fix-contract test auto-activates when the
shared-frame schema widens to include a cursor-style field.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
PROTO_H = ROOT / "runtime" / "host" / "src" / "coop_protocol.h"
CLIENT = ROOT / "runtime" / "host" / "src" / "coop_client.c"


PROTO_SRC = PROTO_H.read_text(encoding="utf-8")
CLIENT_SRC = CLIENT.read_text(encoding="utf-8")


def _single_slot_declared() -> bool:
    return bool(re.search(
        r"\buint64_t\s+world_event_result_id\s*\[\s*"
        r"BLUEWAKE_COOP_PLAYERS\s*\]\s*;",
        PROTO_SRC))


def _fix_applied() -> bool:
    """Detect a ring-ified or cursor-paired shared-frame slot.

    Any of these is treated as the fix:
    - `world_event_result_id[...][...]` 2D array (ring per slot).
    - A `world_event_result_cursor` field in the shared frame.
    - A `world_event_result_ring_` prefixed field.
    """
    two_d = re.search(
        r"world_event_result_id\s*\[[^\]]+\]\s*\[[^\]]+\]\s*;",
        PROTO_SRC)
    cursor = re.search(
        r"\bworld_event_result_(cursor|head|tail|next)\b",
        PROTO_SRC)
    ring = re.search(
        r"\bworld_event_result_ring_\w+",
        PROTO_SRC)
    return bool(two_d or cursor or ring)


_FIX_APPLIED = _fix_applied()


class CoopWorldEventResultSingleSlotLossTest(unittest.TestCase):
    def test_root_cause_doc_names_the_structure_and_mechanism(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_WORLD_EVENT_RESULT_SINGLE_SLOT_LOSS_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("world_event_result_id", doc)
        self.assertIn("BlueWakeCoopSharedFrame", doc)
        self.assertIn("receipt_result_known", doc)
        self.assertIn("CLIENT_PENDING_WORLD_EVENT_CAPACITY", doc)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        # Without the fix, the one-slot-per-player declaration
        # must be there verbatim.
        if not _FIX_APPLIED:
            self.assertTrue(_single_slot_declared(),
                "Neither the vulnerable one-slot-per-player array "
                "nor a fix (ring / cursor / 2D) is present in "
                "coop_protocol.h. The doc's claim is stale.")
        # Either way, the client worker must still ingest from
        # the shared-frame slot via `world_event_result_id`.
        self.assertIn("world_event_result_id", CLIENT_SRC,
            "The client no longer reads from "
            "world_event_result_id; the mechanism the doc "
            "describes may no longer apply.")

    def test_client_ingest_site_still_exists(self):
        # The ingest pattern at coop_client.c:1812-1831 that reads
        # `snapshot.world_event_result_id[g_slot]` into
        # `g_world_event_result_ids[...]`.
        self.assertIn("g_world_event_result_ids", CLIENT_SRC,
            "The client's result cache is gone; the doc's "
            "mechanism may no longer apply.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: shared frame still "
                         "has a single `world_event_result_id[...]` "
                         "per player. See docs/status/COOP_WORLD_"
                         "EVENT_RESULT_SINGLE_SLOT_LOSS_2026-12-"
                         "03.md.")
    def test_shared_frame_result_slot_is_now_a_ring_or_cursor(self):
        # Once the fix lands, the single-array form must be gone.
        self.assertFalse(_single_slot_declared(),
            "Both the vulnerable 1D slot AND the fix shape are "
            "present; one of them is stale. The schema was likely "
            "widened without removing the old field.")


if __name__ == "__main__":
    unittest.main()
