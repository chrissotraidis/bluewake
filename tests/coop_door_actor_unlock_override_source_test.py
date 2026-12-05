import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


class DoorActorUnlockOverrideSourceTests(unittest.TestCase):
    def test_unlock_override_requires_committed_exact_door_and_writes_local_lock(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(
            encoding="utf-8")
        helper = source.split(
            "static u32 host_coop_refresh_loaded_door_key(", 1)[1].split(
                "static void host_coop_apply_shared_tbox_state(", 1)[0]

        self.assertIn("host_coop_gameplay_stage(cpu, local_stage_text)", helper)
        self.assertIn("host_coop_authoritative_actor(cpu, actor)", helper)
        self.assertIn("host_coop_door_world_object(", helper)
        self.assertIn("door_object->revision == 0u", helper)
        self.assertIn("bluewake_coop_door_actor_unlock_override_allowed(", helper)
        self.assertIn("if (actor_unlock_allowed", helper)
        self.assertIn("mem_write8(cpu, actor + lock_offset, 0u)", helper)
        self.assertNotIn("COOP_GUEST_SWITCH_ON", helper)
        self.assertNotIn("COOP_GUEST_SWITCH_OFF", helper)


if __name__ == "__main__":
    unittest.main()
