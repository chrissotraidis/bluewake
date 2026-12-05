import unittest
from pathlib import Path


SOURCE = Path(__file__).parents[1] / "runtime/host/src/main.c"


class SimulatorFollowSlotTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = SOURCE.read_text(encoding="utf-8")

    def test_auto_selection_updates_the_slot_used_by_gameplay_hooks(self):
        self.assertIn("g_coop_simulator_preferred_slot", self.source)
        self.assertIn(
            "bluewake_coop_simulator_follow_slot(\n"
            "              &g_coop_frame, g_coop_simulator_preferred_slot,\n"
            "              g_coop_simulator_follow_slot)",
            self.source,
        )
        self.assertIn(
            "g_coop_simulator_follow_slot = simulator_follow_slot;",
            self.source,
        )
        self.assertIn(
            "bluewake_coop_simulator_set_followed_player_slot(\n"
            "            simulator_follow_slot)",
            self.source,
        )
        self.assertIn(
            "return g_coop_simulator_mode ? g_coop_simulator_follow_slot",
            self.source,
        )
        self.assertIn(
            "&g_coop_frame, g_coop_simulator_follow_slot,",
            self.source,
        )

    def test_old_shadow_slot_variable_is_not_used(self):
        self.assertNotIn("g_coop_simulator_active_follow_slot", self.source)

    def test_simulator_waits_for_retail_room_load_before_follow_transform(self):
        self.assertIn("host_coop_loaded_scene_matches", self.source)
        self.assertIn("0x803F6A78u", self.source)  # roomControl.mStayNo
        self.assertIn(
            "host_coop_loaded_scene_matches(\n"
            "                    cpu, &g_coop_frame.transforms[local_slot])",
            self.source,
        )

    def test_player_transform_waits_for_loaded_room_before_becoming_active(self):
        transform_start = self.source.index(
            "static BlueWakeCoopTransform host_coop_transform(CPUState* cpu) {"
        )
        helper_start = self.source.index(
            "static bool host_coop_loaded_scene_matches(", transform_start
        )
        transform = self.source[transform_start:helper_start]
        self.assertIn(
            "const bool loaded_scene_matches = transform.active != 0u &&\n"
            "        host_coop_loaded_scene_matches(cpu, &transform);",
            transform,
        )
        self.assertIn("if (!loaded_scene_matches)\n        transform.active = 0u;", transform)
        self.assertIn("loaded-scene=%u", transform)


if __name__ == "__main__":
    unittest.main()
