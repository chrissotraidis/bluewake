import unittest
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]


class ConfirmedActorDeletionHookTest(unittest.TestCase):
    def test_hook_is_after_delete_callback_and_before_free(self):
        options = (ROOT / "mods" / "betterww" / "options.txt").read_text()
        self.assertIn("hook 0x8003CA24 coop_render before 37", options)
        self.assertNotIn("hook 0x80024478 coop_render before 33", options)
        subprocess.run(
            [sys.executable, str(ROOT / "scripts" / "mods" / "game_options.py"),
             "check", str(ROOT / "mods" / "betterww" / "options.txt")],
            check=True,
        )

    def test_handler_requires_success_and_uses_live_actor_register(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text()
        marker = source.index("// GZLE01 fpcBs_Delete at 0x8003C9FC")
        start = source.rindex("if (hook_id == 37u && g_coop_enabled", 0, marker)
        end = source.index("    // Several synthetic calls launched", start)
        handler = source[start:end]
        self.assertIn("cpu->gpr[31] == 1u", handler)
        self.assertIn("const u32 actor = cpu->gpr[30];", handler)
        self.assertIn("!applying_authoritative_delete", handler)
        self.assertIn("host_coop_simulator_record_actor_deletion(cpu, actor)", handler)
        self.assertIn("bluewake_coop_actor_parent_forget", handler)
        self.assertIn("host_coop_runtime_identity_forget(cpu, actor)", handler)
        self.assertNotIn("hook_id == 33u", source)
        self.assertNotIn("host_coop_simulator_record_actor_deletion(cpu, cpu->gpr[3])", source)
    def test_relay_driven_actor_delete_does_not_publish_another_tombstone(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text()
        marker = source.index("// GZLE01 fpcBs_Delete at 0x8003C9FC")
        start = source.rindex("if (hook_id == 37u && g_coop_enabled", 0, marker)
        end = source.index("    // Several synthetic calls launched", start)
        handler = source[start:end]
        self.assertIn(
            "g_coop_guest_call_stage ==\n"
            "                COOP_GUEST_CALL_WAIT_AUTHORITATIVE_ACTOR_DELETE",
            handler,
        )
        self.assertIn("host_coop_simulator_record_actor_deletion(cpu, actor)", handler)

    def test_placed_root_kamome_room_cleanup_is_not_published_as_death(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text()
        start = source.index("static void host_coop_simulator_record_actor_deletion(")
        end = source.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor_internal(",
            start,
        )
        handler = source[start:end]
        cleanup_guard = handler.index(
            "tombstone.profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&"
        )
        tombstone_publish = handler.index("published deletion tombstone")
        self.assertLess(cleanup_guard, tombstone_publish)
        self.assertIn("set_id != UINT16_MAX", handler[cleanup_guard:tombstone_publish])
        self.assertIn("tombstone.parent_is_root != 0u", handler[cleanup_guard:tombstone_publish])
        self.assertIn("set_id != UINT16_MAX && tombstone.parent_is_root != 0u)\n        return;", handler[cleanup_guard:tombstone_publish])

    def test_player_publisher_can_apply_relay_tombstones_without_simulator(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text()
        # The resolver logic lives in `_impl`; `_internal` is now a
        # performance-sampling wrapper that forwards to it. Match the body.
        resolver_start = source.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor_impl("
        )
        resolver_end = source.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor_internal(",
            resolver_start,
        )
        resolver = source[resolver_start:resolver_end]
        self.assertIn("!g_coop_frame.simulator_active &&", resolver)
        self.assertIn("!g_coop_player_actor_publishing)", resolver)
        self.assertIn("!g_coop_have_frame", resolver)
        self.assertIn("snapshot->profile_name == profile", resolver)
        # The direct == check on parameters was replaced by a helper that
        # also accounts for runtime-vs-placed identity and server-rejected
        # births, but the parameters input is still what feeds it.
        self.assertIn(
            "bluewake_coop_runtime_actor_parameters_match(\n"
            "            profile, parameters, snapshot->parameters,",
            resolver,
        )
        self.assertIn("snapshot->runtime_created ==", resolver)
        self.assertIn("snapshot->spawn_room == home_room", resolver)
        self.assertIn("snapshot->parent_actor_id == parent_actor_id", resolver)
        self.assertIn("memcmp(snapshot->stage_name, stage, sizeof(stage)) == 0", resolver)

        start = source.index("static u32 host_coop_start_authoritative_actor_delete(")
        end = source.index("static bool host_coop_item_world_identity(", start)
        handler = source[start:end]
        # The paren-wrapped two-line test was rewritten as a delete-gate bit
        # (bit 6 of delete_gate). The semantic check is preserved.
        self.assertIn(
            "if (!g_coop_frame.simulator_active &&\n"
            "        !g_coop_player_actor_publishing)\n"
            "        delete_gate |= 1u << 6u;",
            handler,
        )
        self.assertIn("if (g_coop_simulator_mode) delete_gate |= 1u << 5u;",
                      handler)
        self.assertIn("candidate->actor_id == tombstone->actor_id", handler)
        self.assertIn("entry->signature_id != signature_id", handler)
        self.assertIn("entry->profile_name != tombstone->profile_name", handler)

    def test_runtime_item_keeps_identity_across_mutable_hold_state(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text()
        start = source.index("static uint64_t host_coop_runtime_actor_identity(")
        end = source.index("const uint64_t signature_id =", start)
        handler = source[start:end]
        # The single-profile item guard was broadened to also cover DRC stone
        # and stone2 when their identity would otherwise mutate during the
        # pickup -> held -> throw lifecycle.
        self.assertIn(
            "if ((profile == BLUEWAKE_COOP_ITEM_PROFILE ||\n"
            "         profile == BLUEWAKE_COOP_DRC_STONE_PROFILE ||\n"
            "         profile == BLUEWAKE_COOP_STONE2_PROFILE) &&\n"
            "        actor_pointer != 0u)",
            handler,
        )
        self.assertIn("identity->server_rejected_birth", handler)
        self.assertIn("return identity->actor_id;", handler)
        self.assertLess(
            source.index("profile == BLUEWAKE_COOP_ITEM_PROFILE", start),
            source.index("const uint64_t signature_id =", start),
        )

    def test_network_runtime_replica_cleanup_does_not_echo_as_world_delete(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text()
        helper_start = source.index(
            "static bool host_coop_runtime_actor_is_unregistered_network_spawn("
        )
        record_start = source.index(
            "static void host_coop_simulator_record_actor_deletion(",
            helper_start,
        )
        helper = source[helper_start:record_start]
        self.assertIn("spawn->status != 1u", helper)
        self.assertIn("spawn->actor_id != tombstone->actor_id", helper)
        self.assertIn("spawn->process_id != process_id", helper)
        self.assertIn("spawn->profile_name != tombstone->profile_name", helper)
        self.assertIn("return true;", helper)

        record_end = source.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor_internal(",
            record_start,
        )
        record = source[record_start:record_end]
        cleanup = record.index(
            "bluewake_coop_runtime_replica_deletion_is_cleanup("
        )
        authority_cleanup = record.index(
            "bluewake_coop_runtime_actor_deletion_is_non_authoritative_replica("
        )
        publish = record.index("published deletion tombstone")
        self.assertLess(cleanup, publish)
        self.assertLess(authority_cleanup, publish)
        self.assertIn("return;", record[cleanup:publish])
        self.assertIn("current_actor->owner_slot", record[authority_cleanup:publish])
        self.assertIn("host_coop_runtime_actor_is_unregistered_network_spawn(",
                      record[cleanup:publish])

        forget_start = source.index(
            "static void host_coop_runtime_identity_forget(CPUState* cpu,"
        )
        forget_end = source.index(
            "static void host_coop_actor_parent_stage_update(", forget_start
        )
        forget = source[forget_start:forget_end]
        self.assertIn("entry->placed_replica == 0u", forget)
        self.assertIn("entry->status == 1u", forget)
        self.assertIn("entry->process_id == process_id", forget)
        self.assertIn("entry->profile_name == profile_name", forget)
        self.assertIn(
            "entry->status = queued_network_create_retired ? 8u : 5u",
            forget,
        )


if __name__ == "__main__":
    unittest.main()
