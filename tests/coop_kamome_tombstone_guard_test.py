"""Regression guard for cross-shard KAMOME cleanup tombstones."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "windows" / "src" / "coop_server.c"


class KamomeTombstoneGuardTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = SERVER.read_text(encoding="utf-8")

    def test_placed_and_runtime_tombstones_cannot_erase_live_cross_room_bird(self):
        helper_start = self.source.index(
            "static bool scene_actor_has_active_copy_on_other_shard("
        )
        helper_end = self.source.index(
            "static bool placed_tbox_tombstone_is_pending_claim(", helper_start
        )
        helper = self.source[helper_start:helper_end]
        self.assertIn("candidate->active != 0u", helper)
        self.assertIn("candidate->actor_id == tombstone->actor_id", helper)
        self.assertIn(
            "bluewake_coop_actor_snapshot_in_play_space(\n"
            "                    candidate, &tombstone_scene)",
            helper,
        )

        append_start = self.source.index("static void append_scene_tombstones(")
        append_end = self.source.index("static bool queue_runtime_birth_grant_locked(", append_start)
        append = self.source[append_start:append_end]
        guard = append.index(
            "if (tombstone->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&"
        )
        overwrite = append.index(
            "frame->actors[existing] = *tombstone;", guard
        )
        self.assertIn(
            "scene_actor_has_active_copy_on_other_shard(shard, tombstone)",
            append[guard:overwrite],
        )
        self.assertNotIn("tombstone->runtime_created", append[guard:overwrite])
        self.assertLess(guard, overwrite)


if __name__ == "__main__":
    unittest.main()
