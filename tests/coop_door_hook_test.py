from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class OrderedDoorHookTests(unittest.TestCase):
    def test_door_order_hook_uses_live_retail_call_argument_order(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(
            encoding="utf-8")
        capture = source.split(
            "static void host_coop_capture_ordered_door(CPUState* cpu)",
            1)[1].split("static void host_coop_submit_open_doors(", 1)[0]

        self.assertIn("const u32 link = mem_read32(", capture)
        self.assertIn("const u32 door = cpu->gpr[4]", capture)
        self.assertIn("cpu->gpr[3] != link", capture)
        self.assertNotIn("mem_read16(cpu, link + 0xFAu) == 0u", capture)
        self.assertIn("host_coop_capture_ordered_door(cpu)", source)

        hook_config = (ROOT / "mods/betterww/options.txt").read_text(
            encoding="utf-8")
        self.assertIn(
            "hook 0x80025B8C coop_render before 49", hook_config)

    def test_room_transition_trace_records_refresh_gate_and_return(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(
            encoding="utf-8")
        self.assertIn('getenv("BLUEWAKE_COOP_TRACE_DOOR_TRANSITION")', source)
        self.assertIn('[coop-door-transition] refresh-gate', source)
        self.assertIn('[coop-door-transition] refresh-begin', source)
        self.assertIn('[coop-door-transition] refresh-return', source)
        self.assertIn('loaded-room=%d', source)
        self.assertIn('mem_read8(cpu, 0x803F6A78u)', source)
        self.assertIn('overlap-idle=%u', source)
        door_return = source.split(
            "if (g_coop_guest_call_stage ==\n            COOP_GUEST_CALL_WAIT_DOOR_SET_KEY)",
            1)[1].split("if (g_coop_guest_call_stage ==\n            COOP_GUEST_CALL_WAIT_TBOX_CREATE_INIT)",
            1)[0]
        self.assertIn("host_coop_scene_overlap_idle(cpu) ? 1u : 0u",
                      door_return)
        self.assertNotIn("transform.active != 0u ? 1u : 0u",
                         door_return)

    def test_key_refresh_waits_until_event_and_room_overlap_are_idle(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(
            encoding="utf-8")
        idle_gate = source.split(
            "static bool host_coop_door_refresh_transition_idle(",
            1)[1].split("static u32 host_coop_refresh_loaded_door_key(",
                        1)[0]
        self.assertIn("BLUEWAKE_GUEST_EVENT_MODE", idle_gate)
        self.assertIn("mem_read8(cpu, BLUEWAKE_GUEST_EVENT_MODE) == 0u",
                      idle_gate)
        self.assertIn("host_coop_scene_overlap_idle(cpu)", idle_gate)

        refresh = source.split(
            "static u32 host_coop_refresh_loaded_door_key(", 1)[1].split(
                "static void host_coop_apply_shared_tbox_state(", 1)[0]
        self.assertIn("if (!host_coop_door_refresh_transition_idle(cpu))",
                      refresh)
        self.assertIn("[coop-door-transition] refresh-deferred", refresh)
        self.assertLess(refresh.index(
            "if (!host_coop_door_refresh_transition_idle(cpu))"),
            refresh.index("host_coop_guest_call1(cpu, target, actor"))

        self.assertIn("host_coop_loaded_scene_matches(cpu, &door_scene)",
                      refresh)
        self.assertLess(refresh.index(
            "if (!host_coop_loaded_scene_matches(cpu, &door_scene))"),
            refresh.index("host_coop_guest_call1(cpu, target, actor"))
        self.assertIn("refresh-deferred-loaded-scene", refresh)

    def test_door_key_guest_call_releases_transition_state_on_both_returns(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(
            encoding="utf-8")
        exception = source.split(
            "if (g_coop_guest_call_stage == COOP_GUEST_CALL_WAIT_DOOR_SET_KEY &&",
            1)[1].split("if (hook_id == 37u && g_coop_enabled &&", 1)[0]
        completion = source.split(
            "if (g_coop_guest_call_stage ==\n            COOP_GUEST_CALL_WAIT_DOOR_SET_KEY)",
            1)[1].split(
                "if (g_coop_guest_call_stage ==\n            COOP_GUEST_CALL_WAIT_TBOX_CREATE_INIT)",
                1)[0]

        for branch in (exception, completion):
            self.assertIn("g_coop_door_key_refresh_pending_actor = 0u", branch)
            self.assertIn("g_coop_door_key_refresh_pending_id = 0u", branch)
            self.assertIn("g_coop_guest_call_stage = COOP_GUEST_CALL_IDLE", branch)
            self.assertIn("host_coop_guest_restore_registers(cpu)", branch)
            self.assertIn("host_coop_world_actor_target_end(cpu)", branch)

        self.assertIn("host_coop_mark_failed(__LINE__)", exception)
        self.assertIn("if (actor_valid)", completion)


if __name__ == "__main__":
    unittest.main()
