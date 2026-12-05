from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class CoopRemoteLinkDrawIdentitySourceTest(unittest.TestCase):
    def test_native_draw_uses_process_identity_before_pointer_rebind(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        draw_start = source.index("g_coop_draw_actor = draw_actor;")
        draw_end = source.index(
            "if (hook_id == 19u && g_coop_phase2_trace_active", draw_start
        )
        draw_hook = source[draw_start:draw_end]

        self.assertIn(
            "host_coop_find_remote_actor_slot(cpu, draw_actor, &slot)",
            draw_hook,
        )
        self.assertIn("slot != host_coop_local_gameplay_slot()", draw_hook)
        self.assertNotIn(
            "g_coop_remote_actor_pointers[slot] != draw_actor", draw_hook
        )

        identity_start = source.index(
            "static bool host_coop_find_remote_actor_slot(")
        identity_end = source.index("static bool ", identity_start + 1)
        identity_helper = source[identity_start:identity_end]
        self.assertIn("candidate + 0x04u", identity_helper)
        self.assertIn("mem_read32(cpu, candidate + 0x04u)", identity_helper)
        self.assertIn("bluewake_coop_actor_find_process_slot", identity_helper)


if __name__ == "__main__":
    unittest.main()
