"""Guard the prompt-driven physical-carry test hook and its local-only gate."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "runtime" / "host" / "src" / "main.c"
HARNESS = ROOT / "tests" / "fixtures" / "TEST_ALL_LOCAL.ps1"


class CarryAutoInteractSourceTest(unittest.TestCase):
    def test_runtime_hook_is_opt_in_and_waits_for_real_action_prompt(self):
        source = HOST.read_text(encoding="utf-8")
        self.assertIn('getenv("BLUEWAKE_TEST_CARRY_AUTO_INTERACT")', source)
        self.assertIn('strcmp(carry_auto_interact, "1") == 0', source)
        self.assertIn('event=auto-interact-armed', source)
        self.assertIn('event=auto-interact-a', source)
        self.assertIn('(probe_r_status == 0x11u ||', source)
        self.assertIn('probe_r_status == 0x0Fu)', source)
        self.assertIn('probe_attention_is_drc_stone', source)
        self.assertIn('probe_attention_is_drc_stone &&', source)
        self.assertIn('probe_player + 0x31A4u', source)
        self.assertIn('BLUEWAKE_COOP_DRC_STONE_PROFILE', source)
        self.assertIn('BLUEWAKE_COOP_STONE2_PROFILE', source)
        self.assertIn('attention-stone=%u', source)
        self.assertIn('Require the prompt and a real DRC carry', source)
        self.assertIn('generic prompt byte', source)
        self.assertIn('host_coop_local_gameplay_slot() == 0u', source)
        self.assertIn('bluewake_coop_transforms_share_play_space(', source)
        self.assertIn('carry_position_fixture_ready &&', source)
        self.assertIn('g_coop_test_player_position_applied;', source)
        self.assertIn('g_coop_control_ready_retraces >= 8u &&', source)
        self.assertIn('g_coop_test_carry_fixture_saw_control_loss', source)
        self.assertIn('g_coop_carry_trace_process_id != 0u', source)
        self.assertIn('carry_actor->carrier_player == 1u', source)
        self.assertIn('carry_actor->carry_prop != 0u', source)
        self.assertIn('g_coop_test_carry_auto_interact_completed = true;', source)
        self.assertIn('!g_coop_test_carry_auto_interact_completed &&', source)

    def test_harness_enables_it_only_for_player_one_and_clears_default_a(self):
        harness = HARNESS.read_text(encoding="utf-8")
        self.assertIn(
            "$ClearDefaultPadHold -or $VerifyMovement -or $AutoCarryInteract",
            harness,
        )
        self.assertIn(
            "BLUEWAKE_TEST_CARRY_AUTO_INTERACT = if ($AutoCarryInteract -and $slot -eq 1) { '1' } else { '' }",
            harness,
        )
        self.assertIn(
            "$ClearDefaultPadHold -or ($AutoCarryInteract -and $slot -eq 1)",
            harness,
        )
        self.assertIn(
            "$TestSharedKeyDoor -or $ClearDefaultPadHold -or",
            harness,
        )


if __name__ == "__main__":
    unittest.main()
