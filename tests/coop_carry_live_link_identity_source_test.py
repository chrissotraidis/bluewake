import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopCarryLiveLinkIdentitySourceTest(unittest.TestCase):
    def test_carry_capture_excludes_current_link_not_stale_cache(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("const uint32_t capture_local_link =")
        end_marker = "snapshot.carry_prop = 1u;"
        end = source.index(end_marker, start) + len(end_marker)
        capture = source[start:end]

        # CarryTrace-20261116 showed held actor == actor == Link (profile
        # 0x00A9), while the cached local-player pointer did not identify it.
        # The current game singleton must therefore drive both held-field
        # reads and the self-actor rejection in the production capture path.
        self.assertIn("host_coop_guest_address(cpu, BLUEWAKE_GUEST_PLAYER, 4u)", capture)
        self.assertIn("mem_read32(cpu, BLUEWAKE_GUEST_PLAYER)", capture)
        self.assertIn("actor != capture_local_link", capture)
        self.assertIn("actor, capture_local_link)", capture)
        self.assertNotIn("g_coop_local_player", capture)

        # The scene trace can now distinguish a failed pickup from a held
        # process that is absent from the actor traversal. Record Link's
        # hold fields at the point they change, even before actor matching.
        self.assertIn('"[coop-carry-trace] player=%u link-held-state "', capture)
        self.assertIn("g_coop_carry_trace_link_process_id", capture)
        self.assertIn("g_coop_carry_trace_link_state_reported", capture)
        self.assertIn("held_actor_pointer", capture)

        trace_start = source.index(
            '"[coop-carry-trace] player=%u held-process-match "', start
        )
        trace_end = source.index("if (bluewake_coop_actor_profile_can_be_carried(", trace_start)
        trace = source[trace_start:trace_end]
        self.assertIn("actor == capture_local_link ? 1u : 0u", trace)


if __name__ == "__main__":
    unittest.main()
