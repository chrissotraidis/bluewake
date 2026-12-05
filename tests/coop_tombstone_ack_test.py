"""Guard the server's snapshot-specific actor deletion acknowledgment path."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "windows" / "src" / "coop_server.c"


class TombstoneAcknowledgmentTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = SERVER.read_text(encoding="utf-8")

    def test_ack_requires_exact_last_snapshot_sequence_and_actor_id(self):
        self.assertIn(
            "simulator_ack == last_sent_simulator_sequence", self.source
        )
        self.assertIn(
            "slot, &last_sent_scene, simulator_ack,\n"
            "                last_sent_tombstone_ids, last_sent_tombstone_count",
            self.source,
        )
        self.assertIn(
            "bluewake_coop_actor_tombstone_was_sent(\n"
            "                    actor->actor_id, sent_tombstone_ids,\n"
            "                    sent_tombstone_count)",
            self.source,
        )

    def test_ack_set_is_derived_from_actual_outgoing_frame(self):
        # append_scene_actors took more arguments after the player-actor
        # resume-seed path landed; match on the call site without pinning
        # the exact argument tail.
        append = self.source.index("append_scene_actors(&snapshot, &transform, slot,")
        capture = self.source.index("sent_tombstone_ids[sent_tombstone_count++]", append)
        # send_all later began taking a sent_bytes out-pointer instead of
        # NULL; match on the fixed prefix.
        send = self.source.index("send_all(peer, reply, reply_size,", capture)
        saved = self.source.index("last_sent_simulator_sequence = snapshot.simulator_sequence", send)
        self.assertLess(append, capture)
        self.assertLess(capture, send)
        self.assertLess(send, saved)
        self.assertIn("actor->actor_id != 0u && actor->active == 0u", self.source[capture - 450:capture])

    def test_lifecycle_marker_is_emitted_only_for_new_exact_actor_ack(self):
        ack = self.source.index("static void acknowledge_scene_tombstones(")
        next_function = self.source.index(
            "static void forget_tombstone_acknowledgements_outside_scene", ack
        )
        body = self.source[ack:next_function]
        sent_check = body.index("bluewake_coop_actor_tombstone_was_sent(")
        marker = body.index("[coop-lifecycle-proof] event=tombstone_acknowledged")
        ack_bit_check = body.index("(cache->tombstone_ack_mask[i] & player_bit) == 0u")
        set_ack = body.index("cache->tombstone_ack_mask[i] |= player_bit")
        self.assertLess(sent_check, ack_bit_check)
        self.assertLess(ack_bit_check, marker)
        self.assertLess(marker, set_ack)
        for identity_field in (
            "id=%016llX", "profile=0x%04X", "snapshot=%llu",
            "tombstone=%llu", "revision=%08X", "player=%u",
        ):
            self.assertIn(identity_field, body[marker:set_ack])
        self.assertIn("acknowledged_sequence", body[marker:set_ack])
        self.assertIn("cache->tombstone_sequence[i]", body[marker:set_ack])
        self.assertIn("actor->revision", body[marker:set_ack])

    def test_verbose_lifecycle_ack_log_is_opt_in(self):
        self.assertIn(
            'getenv("BLUEWAKE_COOP_SERVER_TRACE_LIFECYCLE")', self.source
        )
        ack = self.source.index("static void acknowledge_scene_tombstones(")
        next_function = self.source.index(
            "static void forget_tombstone_acknowledgements_outside_scene", ack
        )
        body = self.source[ack:next_function]
        marker = body.index("[coop-lifecycle-proof] event=tombstone_acknowledged")
        trace_gate = body.rfind("if (server_lifecycle_trace_enabled())", 0, marker)
        ack_bit_set = body.index("cache->tombstone_ack_mask[i] |= player_bit")
        self.assertGreaterEqual(trace_gate, 0)
        self.assertLess(marker, ack_bit_set)
        self.assertIn("g_server_log", self.source)


if __name__ == "__main__":
    unittest.main()
