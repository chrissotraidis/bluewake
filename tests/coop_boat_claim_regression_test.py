"""Focused source regression checks for remote Red Lions rider claims."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN_C = ROOT / "runtime" / "host" / "src" / "main.c"
SHIP_BINDING_C = ROOT / "runtime" / "host" / "src" / "coop_ship_binding.c"
SHIP_BINDING_TEST_C = ROOT / "tests" / "coop_ship_binding_test.c"


class BoatClaimRegressionTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.main = MAIN_C.read_text(encoding="utf-8")
        cls.binding = SHIP_BINDING_C.read_text(encoding="utf-8")
        cls.binding_test = SHIP_BINDING_TEST_C.read_text(encoding="utf-8")

    def test_authorized_active_rider_does_not_need_owner_transform(self):
        start = self.main.index("static bool host_coop_begin_owned_ship_cpad(")
        end = self.main.index("static void host_coop_end_owned_ship_cpad(", start)
        control = self.main[start:end]
        self.assertIn("owner_provisional_rider = owner_frame_active &&", control)
        self.assertIn("g_coop_frame.connected_player_mask, active_player_mask", control)
        self.assertIn("g_coop_frame.player_boat_driver[owner_slot]", control)
        self.assertNotIn("!owner_frame_active", control)

        # Preserve the actual selector regression vector: owner 2 is connected
        # but inactive (active mask contains only the assigned player-1 rider).
        self.assertIn(
            "bluewake_coop_ship_control_slot(\n"
            "        remote_rider_on_owner_two, 0x03u, 0x01u, 2u, 1u, false) == 0u",
            self.binding_test,
        )
        self.assertIn("const uint8_t eligible_mask = connected_player_mask & active_player_mask;",
                      self.binding)

    def test_missing_remote_actor_uses_only_scoped_owner_physics_fallback(self):
        start = self.main.index("static bool host_coop_begin_owned_ship_cpad(")
        end = self.main.index("static void host_coop_end_owned_ship_cpad(", start)
        control = self.main[start:end]
        self.assertIn("driver_actor_identity_valid", control)
        self.assertIn("g_coop_remote_actor_ids[driver_slot]", control)
        self.assertIn("g_coop_frame.connected_player_mask", control)
        self.assertIn("bluewake_coop_ship_scope_actor(", control)
        self.assertIn("g_coop_local_player", control)
        self.assertIn("host_coop_guest_address(cpu, g_coop_local_player, 0x22Cu)",
                      control)
        self.assertIn("assigned_rider && scoped_rider_valid", control)
        self.assertIn("scope=boat-execute-only", control)
        self.assertIn("bluewake_coop_ship_scope_actor(\n"
                      "        true, 0u, false, 0x81002000u, true) == 0x81002000u",
                      self.binding_test)

    def test_zero_procedure_handoff_is_bounded_and_get_off_releases_claim(self):
        helper_start = self.main.index(
            "static bool host_coop_ship_dismount_confirmed("
        )
        helper_end = self.main.index(
            "static bool host_coop_ship_board_claim_pending(", helper_start
        )
        self.assertIn(
            "COOP_GUEST_PLAYER_PROC_SHIP_GET_OFF",
            self.main[helper_start:helper_end],
        )

        report_start = self.main.index("const bool followed_dismount_confirmed =")
        report_end = self.main.index("const bool local_ship_valid =", report_start)
        report = self.main[report_start:report_end]
        self.assertIn("!followed_dismount_confirmed &&", report)
        self.assertIn("followed_process == 0u", report)
        self.assertIn("followed_claim_pending", report)
        self.assertIn("g_host_retrace_count <= pending_until_retrace", self.main)

        client_start = self.main.index("const bool returning_link_riding =")
        client_end = self.main.index("host_coop_end_link_ship_binding(", client_start)
        client_release = self.main[client_start:client_end]
        self.assertIn("!host_coop_ship_dismount_confirmed(", client_release)
        self.assertIn("returning_client_board_handoff_gap", client_release)


if __name__ == "__main__":
    unittest.main()
