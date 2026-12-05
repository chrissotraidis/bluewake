import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopActorBirthHookTest(unittest.TestCase):
    def test_hooks_bracket_the_verified_standard_create_function(self):
        options = (ROOT / "mods/betterww/options.txt").read_text(
            encoding="utf-8")
        self.assertIn(
            "hook 0x8002451C coop_render before 43", options)
        self.assertIn(
            "hook 0x80024594 coop_render before 44", options)
        self.assertIn(
            "hook 0x80024710 coop_render before 45", options)
        self.assertIn(
            "hook 0x8002478C coop_render before 46", options)
        self.assertIn(
            "hook 0x80024814 coop_render before 47", options)
        self.assertIn(
            "hook 0x800249D0 coop_render before 48", options)

    def test_hook_ids_are_dispatched_to_birth_capture(self):
        options = (ROOT / "runtime/host/src/game_options.c").read_text(
            encoding="utf-8")
        self.assertIn("HOOK_COOP_RUNTIME_CREATE_BEGIN = 43", options)
        self.assertIn("HOOK_COOP_RUNTIME_CREATE_RETURN = 44", options)
        self.assertIn("HOOK_COOP_RUNTIME_CHILD_CREATE_BEGIN = 45", options)
        self.assertIn("HOOK_COOP_RUNTIME_CHILD_CREATE_RETURN = 46", options)
        self.assertIn("HOOK_COOP_RUNTIME_OFFSET_CHILD_CREATE_BEGIN = 47", options)
        self.assertIn("HOOK_COOP_RUNTIME_OFFSET_CHILD_CREATE_RETURN = 48", options)
        self.assertIn("case HOOK_COOP_RUNTIME_CREATE_BEGIN:", options)
        self.assertIn("case HOOK_COOP_RUNTIME_CREATE_RETURN:", options)
        self.assertIn("case HOOK_COOP_RUNTIME_CHILD_CREATE_BEGIN:", options)
        self.assertIn("case HOOK_COOP_RUNTIME_CHILD_CREATE_RETURN:", options)
        self.assertIn("case HOOK_COOP_RUNTIME_OFFSET_CHILD_CREATE_BEGIN:", options)
        self.assertIn("case HOOK_COOP_RUNTIME_OFFSET_CHILD_CREATE_RETURN:", options)

    def test_exact_process_ticket_is_bound_at_actor_registration(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        self.assertIn(
            "static void host_coop_runtime_create_begin(CPUState* cpu, uint8_t kind)",
            main)
        self.assertIn(
            "static void host_coop_runtime_create_return(CPUState* cpu, uint8_t kind)",
            main)
        self.assertIn(".guest_stack = cpu->gpr[1]", main)
        self.assertIn(".parent_actor_id = parent_actor_id", main)
        self.assertIn(".owner_player = owner_player", main)
        self.assertIn(".owner_player = call->owner_player", main)
        self.assertIn(
            "const uint64_t signature_id = kind == 2u || !parent_mapped ? 0u",
            main)
        self.assertIn(".process_id = process_id", main)
        self.assertIn(".parent_process_id = call->parent_process_id", main)
        self.assertIn("bluewake_coop_actor_birth_expire(", main)
        self.assertIn(
            "bluewake_coop_actor_birth_consume(\n"
            "                &g_coop_runtime_birth_tickets, process_id, &ticket)",
            main)
        self.assertIn("bluewake_coop_actor_birth_matches(", main)
        self.assertIn('"runtime-birth-ticket"', main)

    def test_simulator_identity_assignment_consumes_birth_ticket(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        identity = main.split(
            "static uint64_t host_coop_runtime_actor_identity(", 1)[1].split(
                "static ", 1)[0]
        self.assertIn("bluewake_coop_actor_birth_consume(", identity)
        self.assertIn("birth_ticket_valid = bluewake_coop_actor_birth_matches(",
                      identity)
        self.assertIn("bool may_assign_new_identity =", identity)
        self.assertIn("consumed runtime birth pid=", identity)

    def test_pig_reward_trace_reports_runtime_birth_profile_and_identity(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        self.assertIn('getenv("BLUEWAKE_COOP_PIG_REWARD_TRACE")', main)
        self.assertIn('[coop-pig-reward-birth] stage=%.8s room=%d', main)
        self.assertIn('profile=0x%04X params=0x%08X', main)
        self.assertIn('id=%016llX ordinal=%u parent=%016llX', main)

    def test_child_identity_resolves_exact_birth_parent_before_ticket_consume(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        identity = main.split(
            "static uint64_t host_coop_runtime_actor_identity(", 1)[1].split(
                "static ", 1)[0]
        recovery = identity.index("bluewake_coop_actor_birth_peek(")
        signature = identity.index("const uint64_t signature_id =")
        consume = identity.index("bluewake_coop_actor_birth_consume(")
        self.assertLess(recovery, signature)
        self.assertLess(signature, consume)
        self.assertIn("pending_ticket.parent_process_id == parent_process_id",
                      identity)
        self.assertIn("pending_ticket.profile_name == profile", identity)
        self.assertIn(
            "resolved_parent_actor_id = pending_ticket.parent_actor_id",
            identity)
        self.assertIn(
            "signature_id, resolved_parent_actor_id, actor_pointer);",
            identity)

    def test_scene_identity_reset_precedes_new_scene_birth_registration(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        scene_update = main.split(
            "static void host_coop_runtime_identity_update_scene(", 1)[1].split(
                "static uint64_t host_coop_runtime_actor_identity(", 1)[0]
        self.assertIn("bluewake_coop_runtime_identity_scene_reset(", scene_update)
        self.assertIn("bluewake_coop_actor_birth_clear(", scene_update)
        for function_name, next_function, birth_marker in (
            ("static void host_coop_runtime_create_begin(",
             "static void host_coop_runtime_create_return(",
             "BlueWakeCoopRuntimeCreateCall* available"),
            ("static void host_coop_runtime_actor_registered(",
             "static void host_coop_runtime_actor_prepare_phase1(",
             "bluewake_coop_actor_birth_consume("),
        ):
            function = main.split(function_name, 1)[1].split(
                next_function, 1)[0]
            self.assertLess(
                function.index("host_coop_runtime_identity_update_scene(stage)"),
                function.index(birth_marker),
            )

    def test_pending_birth_ticket_makes_actor_snapshot_eligible(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        capture = main.split(
            "bool runtime_birth_pending = false;", 1)[1].split(
                "if (snapshot.parent_is_root &&", 1)[0]
        self.assertIn("bluewake_coop_actor_birth_peek(", capture)
        self.assertIn("ticket.profile_name == snapshot.profile_name", capture)
        self.assertIn("ticket.parent_process_id ==", capture)
        self.assertIn("runtime_birth_pending ||", main)

    def test_simulator_generic_actor_execute_binds_runtime_birth(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        execute = main.split(
            "if (g_coop_runtime_actor_sync) {\n"
            "            // Generic runtime actors", 1)[1].split(
                "host_coop_runtime_actor_registered(cpu, actor);", 1)[0]
        self.assertIn("authoritative registration point", execute)
        self.assertNotIn("!g_coop_simulator_mode", execute)

    def test_native_ship_capture_uses_verified_birth_ticket(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        registration = main.split(
            "if (bluewake_coop_actor_birth_matches(\n"
            "                    &ticket, process_id, parent_process_id, profile,",
            1)[1].split("uint64_t bound_actor_id = 0u;", 1)[0]
        bind = main.split("const bool parent_bound = host_coop_actor_parent_bind(", 1)[1].split(
            'fprintf(stderr,\n                        "[coop-actor] bound runtime birth', 1)[0]
        self.assertIn("ticket.profile_name == BLUEWAKE_COOP_SHIP_PROFILE", bind)
        self.assertIn("ticket.owner_player ==", bind)
        self.assertIn("g_coop_local_ship_actor = actor", bind)
        self.assertIn("g_coop_local_ship_process_id = process_id", bind)

    def test_pending_ship_spawn_carries_authoritative_owner(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        create_begin = main.split(
            "static void host_coop_runtime_create_begin(", 1)[1].split(
                "static void host_coop_runtime_create_return(", 1)[0]
        self.assertIn("g_coop_runtime_spawn_pending_entry", create_begin)
        self.assertIn("owner_player = entry->owner_player", create_begin)
        self.assertIn("entry->owner_player = ship_snapshot ? actor->owner_player",
                      main)

        execute = main.split("if (hook_id == 30u) {", 1)[1].split(
            "host_coop_capture_local_ship_actor(cpu);", 1)[0]
        self.assertIn("ticket.owner_player ==", execute)

    def test_ownerless_ship_birth_cannot_use_generic_identity_allocation(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        identity = main.split(
            "static uint64_t host_coop_runtime_actor_identity(", 1)[1].split(
                "static ", 1)[0]
        self.assertIn("birth_owner_player == 0u", identity)
        self.assertIn("may_assign_new_identity = false", identity)
        registration = main.split(
            "static void host_coop_runtime_actor_registered(", 1)[1].split(
                "static void host_coop_runtime_actor_prepare_phase1(", 1)[0]
        self.assertIn("ticket.owner_player == 0u", registration)
        self.assertIn('"[coop-boat] refusing ship birth without owner "',
                      registration)

    def test_ship_profile_is_documented_as_bluewake_runtime_alias(self):
        protocol = (ROOT / "runtime/host/src/coop_protocol.h").read_text(
            encoding="utf-8")
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        self.assertIn(
            "#define BLUEWAKE_COOP_SHIP_PROFILE 0x01B5u", protocol)
        self.assertIn("retail SHIP is 0x00A7 and AGB is 0x01B5", protocol)
        self.assertIn("static bool host_activate_ship_profile(", main)
        self.assertIn("const u32 ship_profile_id = 0x01B5u;", main)

    def test_birth_match_helper_requires_parent_process_for_deferred_child(self):
        birth = (ROOT / "runtime/host/src/coop_actor_birth.c").read_text(
            encoding="utf-8")
        self.assertIn("ticket->parent_process_id != parent_process_id", birth)
        self.assertIn("ticket->profile_name != profile_name", birth)
        self.assertIn("ticket->signature_id == 0u", birth)
        tests = (ROOT / "tests/coop_actor_birth_test.c").read_text(
            encoding="utf-8")
        self.assertIn("test_registration_match_and_late_parent_resolution", tests)

    def test_retired_parent_can_only_be_recovered_from_exact_birth_ticket(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        registration = main.split(
            "static void host_coop_runtime_actor_registered(", 1)[1].split(
                "static void host_coop_runtime_actor_prepare_phase1(", 1)[0]
        self.assertIn("bluewake_coop_actor_birth_resolve_parent(", registration)
        self.assertIn("bluewake_coop_actor_birth_expire(", registration)
        self.assertIn("parent_actor_id = ticket_parent_actor_id", registration)
        self.assertIn("recovered retired parent identity", registration)
        self.assertIn("host_coop_runtime_actor_defer(actor, parent_process_id)",
                      registration)
        birth = (ROOT / "runtime/host/src/coop_actor_birth.c").read_text(
            encoding="utf-8")
        self.assertIn("ticket->process_id != process_id", birth)
        self.assertIn("ticket->parent_process_id != parent_process_id", birth)
        self.assertIn("ticket->profile_name != profile_name", birth)
        self.assertIn("ticket->parent_actor_id == 0u", birth)
        self.assertIn("test_ticket_recovers_parent_after_process_mapping_retires",
                      (ROOT / "tests/coop_actor_birth_test.c").read_text(
                          encoding="utf-8"))

    def test_both_fast_create_overloads_have_exact_return_hooks(self):
        options = (ROOT / "mods/betterww/options.txt").read_text(
            encoding="utf-8")
        self.assertIn("hook 0x80024614 coop_render before 43", options)
        self.assertIn("hook 0x80024688 coop_render before 44", options)
        self.assertIn("hook 0x8002468C coop_render before 43", options)
        self.assertIn("hook 0x8002470C coop_render before 44", options)

        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        lifecycle = main.split("static u32 host_coop_lifecycle(", 1)[1].split(
            "if (hook_id == 49u)", 1)[0]
        self.assertIn("cpu->pc == 0x80024614u", lifecycle)
        self.assertIn("host_coop_runtime_create_begin(cpu, 3u)", lifecycle)
        # `before` return hooks dispatch on the preceding stack-restore
        # instruction, not on the `blr` address named in options.txt.
        self.assertIn("cpu->pc == 0x80024684u", lifecycle)
        self.assertIn("host_coop_runtime_create_return(cpu, 3u)", lifecycle)
        self.assertIn("cpu->pc == 0x80024708u", lifecycle)
        self.assertIn("host_coop_fast_create_name_return(cpu)", lifecycle)

    def test_factory_return_matches_pre_restore_guest_stack(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        returned = main.split(
            "static void host_coop_runtime_create_return(", 1)[1].split(
                "static void host_coop_fast_create_name_return(", 1)[0]
        self.assertIn("const uint32_t frame_size = kind == 2u ? 96u : 32u",
                      returned)
        self.assertIn("call->guest_stack == cpu->gpr[1] + frame_size",
                      returned)

    def test_birth_factory_capture_runs_for_player_actor_publishers(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        for function_name, next_function in (
            ("static void host_coop_runtime_create_begin(",
             "static void host_coop_runtime_create_return("),
            ("static void host_coop_runtime_create_return(",
             "static void host_coop_fast_create_name_return("),
        ):
            function = main.split(function_name, 1)[1].split(
                next_function, 1)[0]
            self.assertIn(
                "(!g_coop_simulator_mode && !g_coop_player_actor_publishing)",
                function,
            )

    def test_fast_create_void_pointer_is_validated_before_pid_ticket(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        returned = main.split(
            "static void host_coop_runtime_create_return(", 1)[1].split(
                "static void host_coop_fast_create_name_return(", 1)[0]
        self.assertIn("if (kind == 3u)", returned)
        self.assertIn("returned_actor = cpu->gpr[3]", returned)
        self.assertIn("host_coop_guest_address(cpu, returned_actor, 0x1E4u)",
                      returned)
        self.assertIn("process_id = mem_read32(cpu, returned_actor + 4u)",
                      returned)
        self.assertIn("returned_profile == call->profile_name", returned)
        self.assertIn("returned_signature == call->signature_id", returned)
        self.assertIn("!return_metadata_matches", returned)
        self.assertIn("returned_signature + UINT64_C(1)", returned)
        self.assertIn("return_identity_valid && process_id != 0u", returned)
        self.assertIn("kind == 3u && return_identity_valid && !recorded", returned)
        self.assertIn("host_coop_fast_create_mark_untracked(process_id)", returned)
        self.assertIn(".process_id = process_id", returned)
        self.assertIn(".fast_create_actor_pointer =", returned)

    def test_string_fast_create_wrapper_never_parses_name_pointer_as_profile(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        lifecycle = main.split("static u32 host_coop_lifecycle(", 1)[1].split(
            "if (hook_id == 49u)", 1)[0]
        self.assertIn("else if (cpu->pc != 0x8002468Cu)", lifecycle)
        identity = main.split(
            "static bool host_coop_fast_create_actor_identity(", 1)[1].split(
                "static void host_coop_runtime_create_return(", 1)[0]
        self.assertIn("mem_read32(cpu, actor + 4u)", identity)
        wrapper = main.split(
            "static void host_coop_fast_create_name_return(", 1)[1].split(
                "static void host_coop_runtime_actor_registered(", 1)[0]
        self.assertIn("const uint32_t actor = cpu->gpr[3]", wrapper)
        self.assertIn("host_coop_fast_create_actor_identity(", wrapper)
        self.assertIn("bluewake_coop_actor_birth_peek(", wrapper)
        self.assertIn("bluewake_coop_actor_birth_record(", wrapper)
        self.assertIn("if (!recorded)\n        host_coop_fast_create_mark_untracked(process_id)",
                      wrapper)
        self.assertIn("string fastCreate returned actor=", wrapper)
        self.assertIn("signature + UINT64_C(1)", wrapper)

    def test_unrecorded_fast_birth_suppresses_heuristic_identity(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        identity = main.split(
            "static uint64_t host_coop_runtime_actor_identity(", 1)[1].split(
                "static ", 1)[0]
        self.assertIn(
            "fast_birth_untracked =\n                host_coop_fast_create_identity_untracked(process_id)",
            identity)
        self.assertIn(
            "may_assign_new_identity = !fast_birth_untracked &&", identity)
        reset = main.split(
            "static void host_coop_runtime_identity_update_scene(", 1)[1].split(
                "static void host_coop_fast_create_mark_untracked(", 1)[0]
        self.assertIn("memset(g_coop_fast_untracked_process_ids, 0", reset)
        self.assertIn("g_coop_fast_untracked_overflow = false", reset)

    def test_rejected_wizzrobe_child_birth_is_retired_on_its_local_simulator(self):
        main = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        self.assertIn("bluewake_coop_runtime_identity_reject_birth(", main)
        rejection = main.split(
            "if (grant->status !=\n                    BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_ACCEPTED)",
            1)[1].split("fprintf(stderr,\n                    \"[coop-actor] server rejected runtime birth", 1)[0]
        self.assertIn("profile == BLUEWAKE_COOP_WIZZROBE_PROFILE", rejection)
        self.assertIn("parameters == UINT32_C(0xFFFFFF0C)", rejection)

        delete = main.split(
            "static u32 host_coop_start_rejected_wizzrobe_child_delete(",
            1)[1].split(
                "static u32 host_coop_start_authoritative_actor_delete(", 1)[0]
        self.assertIn("entry->server_rejected_birth", delete)
        self.assertIn("entry->signature_id == signature_id", delete)
        self.assertIn("COOP_GUEST_DELETE_ACTOR", delete)
        self.assertIn("g_coop_simulator_mode", delete)

        actor_execute = main.split(
            "const u32 rejected_summon_door_delete =", 1)[1].split(
                "const u32 shared_item_delete =", 1)[0]
        self.assertIn("host_coop_start_rejected_wizzrobe_child_delete(",
                      actor_execute)


if __name__ == "__main__":
    unittest.main()
