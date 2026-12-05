# SPDX-License-Identifier: GPL-3.0-or-later
"""Drift-pinner for the client submit primitives (validate-then-publish)."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = (ROOT / "runtime" / "host" / "src" / "coop_client.c").read_text()


def _slice(src, start_sig, end_sig):
    i = src.index(start_sig)
    j = src.index(end_sig, i + len(start_sig))
    return src[i:j]


class ClientSubmitPrimitivesCleared(unittest.TestCase):

    def test_five_bool_entry_points_present(self):
        for sig in (
            "bool bluewake_coop_client_submit_world_event(",
            "bool bluewake_coop_client_submit_world_event_with_id(",
            "bool bluewake_coop_client_submit_tbox_reward_receipt(",
            "bool bluewake_coop_client_submit_pickup_award_receipt(",
            "bool bluewake_coop_client_submit_beedle_award(",
            "bool bluewake_coop_client_submit_beedle_trade(",
            "bool bluewake_coop_client_submit_beedle_trade_with_unit_price(",
        ):
            self.assertIn(sig, SRC)

    def test_tbox_reward_stages_candidate_then_publishes(self):
        slice_ = _slice(
            SRC,
            "bool bluewake_coop_client_submit_tbox_reward_receipt(",
            "bool bluewake_coop_client_submit_pickup_award_receipt(",
        )
        # candidate staged before publish.
        stage = slice_.index("BlueWakeCoopTboxOutbox candidate = g_tbox_outbox;")
        persist = slice_.index("client_tbox_outbox_persist(&candidate)")
        publish = slice_.index("g_tbox_outbox = candidate;")
        self.assertLess(stage, persist)
        self.assertLess(persist, publish)

    def test_pickup_award_stages_candidate_then_publishes(self):
        slice_ = _slice(
            SRC,
            "bool bluewake_coop_client_submit_pickup_award_receipt(",
            "bool bluewake_coop_client_submit_beedle_award(",
        )
        stage = slice_.index("BlueWakeCoopTboxOutbox candidate = g_tbox_outbox;")
        persist = slice_.index("client_tbox_outbox_persist(&candidate)")
        publish = slice_.index("g_tbox_outbox = candidate;")
        self.assertLess(stage, persist)
        self.assertLess(persist, publish)

    def test_beedle_award_disk_before_memory_comment_and_order(self):
        slice_ = _slice(
            SRC,
            "bool bluewake_coop_client_submit_beedle_award(",
            "bool bluewake_coop_client_submit_beedle_trade(",
        )
        self.assertIn(
            "Publish to memory only after the operation ID and delta reached disk",
            slice_,
        )
        stage = slice_.index("BlueWakeCoopBeedleOutbox candidate = g_beedle_outbox;")
        persist = slice_.index("client_beedle_outbox_persist(&candidate)")
        publish = slice_.index("g_beedle_outbox = candidate;")
        self.assertLess(stage, persist)
        self.assertLess(persist, publish)

    def test_saturation_gate_on_event_id(self):
        gate = "g_next_world_event_id == 0u"
        # Appears at every receipt/trade primitive.
        for start_sig, end_sig in [
            (
                "bool bluewake_coop_client_submit_tbox_reward_receipt(",
                "bool bluewake_coop_client_submit_pickup_award_receipt(",
            ),
            (
                "bool bluewake_coop_client_submit_pickup_award_receipt(",
                "bool bluewake_coop_client_submit_beedle_award(",
            ),
            (
                "bool bluewake_coop_client_submit_beedle_award(",
                "bool bluewake_coop_client_submit_beedle_trade(",
            ),
            (
                "bool bluewake_coop_client_submit_beedle_trade_with_unit_price(",
                "\n}\n",
            ),
        ]:
            slice_ = _slice(SRC, start_sig, end_sig)
            self.assertIn(gate, slice_)
            self.assertIn("UINT64_MAX", slice_)

    def test_dedup_scan_precedes_capacity(self):
        for start_sig, end_sig in [
            (
                "bool bluewake_coop_client_submit_tbox_reward_receipt(",
                "bool bluewake_coop_client_submit_pickup_award_receipt(",
            ),
            (
                "bool bluewake_coop_client_submit_pickup_award_receipt(",
                "bool bluewake_coop_client_submit_beedle_award(",
            ),
        ]:
            slice_ = _slice(SRC, start_sig, end_sig)
            dedup = slice_.index("for (uint8_t i = 0u; i < g_pending_world_event_count")
            cap = slice_.index("g_pending_world_event_count >=")
            self.assertLess(dedup, cap)

    def test_beedle_trade_unresolved_and_wallet_guards(self):
        slice_ = _slice(
            SRC,
            "bool bluewake_coop_client_submit_beedle_trade_with_unit_price(",
            "\n}\n",
        )
        self.assertIn("another Beedle transaction is still unresolved", slice_)
        self.assertIn("> 5000u", slice_)
        self.assertIn("Beedle trade result exceeds wallet bounds", slice_)

    def test_world_event_primitive_also_bool(self):
        # The base world-event primitive doesn't touch disk; just mailbox.
        slice_ = _slice(
            SRC,
            "bool bluewake_coop_client_submit_world_event_with_id(",
            "bool bluewake_coop_client_submit_tbox_reward_receipt(",
        )
        self.assertIn("g_pending_world_event_count >=", slice_)
        self.assertIn("queued.origin_slot = g_slot", slice_)
        self.assertIn("bluewake_coop_encode_world_event(validation", slice_)


if __name__ == "__main__":
    unittest.main()
