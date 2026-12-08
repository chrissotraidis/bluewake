import subprocess
import sys
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


class CoopSwitchHookTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.options = (ROOT / "mods/betterww/options.txt").read_text()
        cls.dispatch = (ROOT / "runtime/host/src/game_options.c").read_text()
        cls.main = (ROOT / "runtime/host/src/main.c").read_text()
        cls.progress = (ROOT / "runtime/host/src/coop_save_progress.c").read_text()
        cls.server = (ROOT / "windows/src/coop_server.c").read_text()
        cls.protocol = (ROOT / "runtime/host/src/coop_protocol.h").read_text()

    def test_revision_specific_hook_site_and_dispatch_are_registered(self):
        self.assertIn("hook 0x8005DB24 coop_render before 38", self.options)
        self.assertIn("HOOK_COOP_SWITCH_OBSERVE = 38", self.dispatch)
        self.assertIn("case HOOK_COOP_SWITCH_OBSERVE:", self.dispatch)
        self.assertIn("if (hook_id == 38u)", self.main)

    def test_observer_preserves_guest_registers_and_checks_stage_and_whitelist(self):
        start = self.main.index("if (hook_id == 38u) {")
        end = self.main.index("if (hook_id == 35u)", start)
        handler = self.main[start:end]
        self.assertIn("const s32 switch_id = (s32)cpu->gpr[4]", handler)
        self.assertIn("const s32 room_arg = (s32)cpu->gpr[5]", handler)
        self.assertIn("switch_id < 0 || switch_id >= 0xF0", handler)
        self.assertIn("bluewake_coop_stage_name_valid(stage_name)", handler)
        self.assertIn("bluewake_coop_progress_switch_is_latching(", handler)
        self.assertIn("room_arg < 0 || room_arg >= 64", handler)
        self.assertNotIn("cpu->gpr[", handler[handler.index("if (hook_id == 38u)"):].replace(
            "cpu->gpr[4]", "").replace("cpu->gpr[5]", ""))
        self.assertNotIn("mem_write", handler)

    def test_latching_query_is_fail_closed_on_generated_stage_and_room_masks(self):
        start = self.progress.index("bool bluewake_coop_progress_switch_is_latching(")
        end = self.progress.index("static uint32_t read_be32", start)
        helper = self.progress[start:end]
        self.assertIn("switch_id >= 0xF0u", helper)
        self.assertIn("find_switch_stage_by_name(stage_name)", helper)
        self.assertIn("bluewake_coop_memory_switch_exclusions", helper)
        self.assertIn("table->dan_words", helper)
        self.assertIn("room >= 64u", helper)
        self.assertIn("table->zone_words[room]", helper)

    def test_zone_projection_failure_is_reported_and_keeps_canonical_retry(self):
        self.assertIn(
            "const bool switches_applied =\n"
            "                bluewake_coop_progress_apply_stage_switches(",
            self.main,
        )
        self.assertIn("canonical progress will retry", self.main)
        self.assertIn(
            "bool bluewake_coop_progress_apply_stage_switches(",
            self.progress,
        )

    def test_canonical_snapshot_still_applies_generated_masks(self):
        start = self.progress.index("static void merge_stage_switch_sample(")
        end = self.progress.index("void bluewake_coop_progress_reducer_select_stage_switches", start)
        reducer = self.progress[start:end]
        self.assertIn("find_switch_stage(", reducer)
        self.assertIn("table->dan_words[word]", reducer)
        self.assertIn("table->zone_words[room][word]", reducer)
        self.assertIn("state->save_slot != incoming->switch_save_slot", reducer)

    def test_momentary_pressure_switch_uses_separate_holder_event(self):
        self.assertIn("hook 0x8005DCEC coop_render before 51", self.options)
        self.assertIn("HOOK_COOP_SWITCH_OFF_OBSERVE = 51", self.dispatch)
        generated_sites = subprocess.run(
            [
                sys.executable,
                str(ROOT / "scripts/mods/game_options.py"),
                "sites",
                str(ROOT / "mods/betterww/options.txt"),
            ],
            check=True,
            capture_output=True,
            text=True,
        ).stdout
        self.assertIn("0x8005DCEC 19 hook 0x33", generated_sites)
        self.assertIn("BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH = 7u", self.protocol)
        self.assertIn("BLUEWAKE_COOP_SWPUSH_PROFILE 0x001D", self.protocol)
        self.assertIn("host_coop_submit_transient_switch(cpu, true)", self.main)
        self.assertIn("host_coop_submit_transient_switch(cpu, false)", self.main)
        self.assertIn("(u32)callback_switch_id != actor_switch_id", self.main)
        self.assertIn("host_coop_apply_shared_transient_switch(cpu, actor)", self.main)
        self.assertIn("COOP_GUEST_CALL_WAIT_TRANSIENT_SWITCH_SET", self.main)
        self.assertIn("g_coop_applying_authoritative_switch", self.main)
        self.assertIn("COOP_GUEST_SWITCH_ON : COOP_GUEST_SWITCH_OFF", self.main)
        self.assertIn("transient_switch_holder_mask", (ROOT / "runtime/host/src/coop_world_state.c").read_text())
        self.assertIn("BLUEWAKE_COOP_SWPUSH_PROFILE", self.server)
        self.assertIn("((actor->parameters >> 24u) & 3u) == 1u", self.server)

    def test_swheavy_toggle_uses_completed_rev_switch_result(self):
        self.assertIn("hook 0x8005E178 coop_render before 53", self.options)
        self.assertIn("HOOK_COOP_SWHEAVY_TOGGLE = 53", self.dispatch)
        generated_sites = subprocess.run(
            [
                sys.executable,
                str(ROOT / "scripts/mods/game_options.py"),
                "sites",
                str(ROOT / "mods/betterww/options.txt"),
            ],
            check=True,
            capture_output=True,
            text=True,
        ).stdout
        self.assertIn("0x8005E178 19 hook 0x35", generated_sites)
        start = self.main.index("if (hook_id == 53u) {")
        end = self.main.index("if (hook_id == 38u)", start)
        handler = self.main[start:end]
        self.assertIn("cpu->gpr[3]", self.main[
            self.main.index("static void host_coop_submit_swheavy_toggle"):
            self.main.index("static bool host_coop_submit_transient_switch")])
        self.assertIn("cpu->gpr[31]", self.main[
            self.main.index("static void host_coop_submit_swheavy_toggle"):
            self.main.index("static bool host_coop_submit_transient_switch")])
        self.assertIn("BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE", self.main[
            self.main.index("static void host_coop_submit_swheavy_toggle"):
            self.main.index("static bool host_coop_submit_transient_switch")])
        self.assertIn("BLUEWAKE_COOP_SWHEAVY_PROFILE", self.main[
            self.main.index("static bool host_coop_swheavy_toggle_identity"):
            self.main.index("static void host_coop_submit_swheavy_toggle")])
        self.assertIn("((proposal->source_parameters >> 24u) & 3u) != 2u",
                      (ROOT / "runtime/host/src/coop_world_state.c").read_text())


if __name__ == "__main__":
    unittest.main()
