import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopLocalCarryUnwindSourceTest(unittest.TestCase):
    def test_unwind_is_gated_by_exact_local_link_and_canonical_remote_actor(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "static u32 host_coop_start_losing_local_carry_unwind("
        )
        end = source.index(
            "static void host_coop_begin_remote_player_status0(", start
        )
        helper = source[start:end]

        self.assertIn("mem_read32(cpu, BLUEWAKE_GUEST_PLAYER) != link", helper)
        self.assertIn("link + 0x318Cu", helper)
        self.assertIn("link + 0x3190u", helper)
        self.assertIn("held_process, actor_process, held_actor, held_actor, link", helper)
        self.assertIn("bluewake_coop_actor_profile_can_be_carried(profile)", helper)
        self.assertIn("placed->process_id == actor_process", helper)
        self.assertIn("runtime->authoritative", helper)
        self.assertIn("!runtime->server_rejected_birth", helper)
        self.assertIn("bluewake_coop_actor_index_find(", helper)
        self.assertIn("&g_coop_actor_index", helper)
        self.assertIn("canonical == NULL", helper)
        self.assertIn("canonical->profile_name != profile", helper)
        self.assertIn("canonical->carrier_player", helper)
        self.assertIn("COOP_GUEST_LINK_FREE_GRAB_ITEM, link", helper)
        self.assertIn("COOP_GUEST_ACTOR_EXECUTE_RETURN", helper)
        self.assertNotIn("mem_write32(cpu, link + 0x318C", helper)
        self.assertNotIn("mem_write32(cpu, link + 0x3190", helper)

    def test_execute_entry_and_return_use_retail_unwind_then_restart(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        hook = source.index("if (hook_id == 11u) {")
        call = source.index("host_coop_start_losing_local_carry_unwind(", hook)
        status_scope = source.index("host_coop_begin_local_player_status0(", call)
        self.assertLess(call, status_scope)

        self.assertIn(
            "COOP_GUEST_LINK_FREE_GRAB_ITEM = 0x8013AF84u", source
        )
        self.assertIn("COOP_GUEST_LINK_EXECUTE_ENTRY = 0x80121870u", source)
        self.assertIn(
            "COOP_GUEST_CALL_WAIT_LOCAL_CARRY_UNWIND", source
        )
        completion = source.index(
            "if (hook_id == 12u && g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_LOCAL_CARRY_UNWIND) {"
        )
        handler = source[completion:]
        self.assertIn("host_coop_guest_restore_registers(cpu);", handler)
        self.assertIn("return COOP_GUEST_LINK_EXECUTE_ENTRY;", handler)
        self.assertIn("return cpu->lr;", handler)
        self.assertIn("unwind_completed", handler)


if __name__ == "__main__":
    unittest.main()
