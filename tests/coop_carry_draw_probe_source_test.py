import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopCarryDrawProbeSourceTest(unittest.TestCase):
    def test_carry_trace_records_authoritative_stone_lifecycle_changes(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "// Carry diagnostics need to distinguish a dropped prop's expected native")
        end = source.index("host_coop_runtime_actor_retry_pending(cpu);", start)
        trace = source[start:end]
        self.assertIn("if (g_coop_carry_trace_enabled && !g_coop_simulator_mode)", trace)
        self.assertIn("BLUEWAKE_COOP_DRC_STONE_PROFILE", trace)
        self.assertIn('"[coop-carry-trace] authority-frame local-player=%u "', trace)
        self.assertIn('"actor-id=%016llX revision=%u active=%u carrier=%u "', trace)
        self.assertIn("traced_stone_revisions[trace_index] = snapshot->revision;", trace)
        self.assertIn("traced_stone_carriers[trace_index] == 0u", trace)

    def test_carry_tombstone_trace_names_delete_gate_and_duplicate_status(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("static u32 host_coop_start_authoritative_actor_delete(")
        end = source.index("static u32 host_coop_start_remote_ship_scene_exit_delete(", start)
        deletion = source[start:end]
        self.assertIn('"[coop-carry-trace] tombstone-delete-deferred "', deletion)
        self.assertIn("gate=0x%08X ", deletion)
        self.assertIn('"[coop-carry-trace] tombstone-delete-already-handled "', deletion)

    def test_stale_tombstone_and_delete_attempt_have_distinct_trace_points(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        self.assertIn('"[coop-carry-trace] tombstone-revision-rejected "', source)
        self.assertIn("prior-revision=%u ", source)
        self.assertIn('"prior-epoch=%u prior-active=%u prior-actor=0x%08X\\n"', source)
        self.assertIn('"[coop-carry-trace] tombstone-delete-attempt "', source)

    def test_local_carrier_snapshot_bypasses_stale_scene_relevance(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("const bool player_published_placed_door =")
        end = source.index("if (snapshot_relevant && g_coop_player_actor_publishing", start)
        publisher = source[start:end]
        self.assertIn("snapshot.carrier_player ==", publisher)
        self.assertIn("(uint8_t)(actor_publisher_owner_slot + 1u)", publisher)
        self.assertIn("player_is_local_carrier ||", publisher)

    def test_default_pad_hold_is_cleared_after_play_scene_when_requested(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("static u16 host_pad_buttons(u32 channel, u16 fallback)")
        end = source.index("static DolPadState host_pad_state(", start)
        buttons = source[start:end]
        configure_start = source.index("static bool configure_virtual_pad(")
        configure = source[configure_start:]
        self.assertIn("g_pad_clear_default_in_play &&\n        g_play_scene_reported", buttons)
        self.assertLess(buttons.index("fallback = 0u;"),
                        buttons.index("host_pad_script_allowed()"))
        script_start = source.index("const BluewakePadScriptPress* press = &g_pad_script[i];")
        script_filter = source[script_start:source.index(
            "u64 press_start = 0u, press_end = 0u;", script_start)]
        self.assertIn("g_pad_clear_default_in_play", script_filter)
        self.assertIn("g_play_scene_reported && !press->relative_to_play_scene",
                      script_filter)
        self.assertIn('getenv("BLUEWAKE_PAD_CLEAR_DEFAULT_IN_PLAY")', configure)
        self.assertIn('strcmp(clear_default_in_play, "1") != 0', configure)

    def test_throwstone_draw_hook_reaches_coop_lifecycle_dispatcher(self):
        options = (ROOT / "runtime/host/src/game_options.c").read_text(
            encoding="utf-8")
        self.assertIn("HOOK_COOP_THROWSTONE_DRAW = 72", options)
        switch = options[options.index("static u32 native_hook("):]
        self.assertIn("case HOOK_COOP_THROWSTONE_DRAW:", switch)
        self.assertIn(
            "if (option_on(g_coop_render) && g_coop_lifecycle != NULL)\n"
            "            return g_coop_lifecycle(cpu, id);",
            switch,
        )

    def test_drc_stone_draw_trace_correlates_callback_to_model_submission(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        trace_struct = source[
            source.index("typedef struct BlueWakeCoopCarryDrawTrace {"):
            source.index("} BlueWakeCoopCarryDrawTrace;", source.index(
                "typedef struct BlueWakeCoopCarryDrawTrace {"))]
        self.assertIn("uint64_t actor_id;", trace_struct)

        model_entry = source[
            source.index('"[coop-carry-draw] carryable-J3DModel-entry "'):
            source.index("// Prove the isolated remote Link clone", source.index(
                '"[coop-carry-draw] carryable-J3DModel-entry "'))]
        self.assertIn("actorId=%016llX", model_entry)
        self.assertIn("trace->actor_id", model_entry)

        stone_hook = source.index(
            "if (hook_id == 72u && g_coop_enabled && !g_coop_simulator_mode &&")
        stone_end = source.index("// Sea-stage actor-layer requests", stone_hook)
        stone_block = source[stone_hook:stone_end]
        self.assertIn(
            "const BlueWakeCoopActorSnapshot* carry_snapshot =\n"
            "                    host_coop_authoritative_actor(cpu, actor);",
            stone_block,
        )
        self.assertIn("actorId=%016llX carrier=%u status=0x%08X", stone_block)
        self.assertIn("(unsigned long long)(carry_snapshot != NULL", stone_block)
        self.assertIn("trace->actor_id =", stone_block)

    def test_remote_drc_stone_draw_state_diagnostic_correlates_cull_and_gate(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        lifecycle = source[
            source.index("static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)"):
            source.index("if (hook_id == 66u || hook_id == 67u)", source.index(
                "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)"))]
        start = lifecycle.index('[coop-carry-cull] remote-drcstone-draw-state')
        end = lifecycle.index('if (scope_started && draw_status != actor_status', start)
        diagnostic = lifecycle[start:end]
        scope_context_start = lifecycle.rfind(
            "if (scope_started && remotely_carried", 0, start)
        scope_context = lifecycle[scope_context_start:end]

        # No visual visibility override is inferred from NODRAW. Instead this
        # diagnostic records the authoritative remote carrier, retail cull bit,
        # draw-scope status, and THROWSTONE event gate on the same actor.
        self.assertIn("scope_started && remotely_carried", scope_context)
        self.assertIn("status-before=0x%08X", diagnostic)
        self.assertIn("draw-status=0x%08X cull-before=%u", diagnostic)
        self.assertIn("host_coop_trace_save_event_bit(cpu, 0x0310u)", diagnostic)
        self.assertIn("mem_read32(cpu, actor + 0x298u)", diagnostic)
        self.assertIn("g_host_retrace_count -", scope_context)
        self.assertIn(">=\n                                  120u", scope_context)

    def test_remote_bomb_carry_rebuilds_only_the_render_matrix(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "static u32 host_coop_remote_carryable_visual_refresh_begin(")
        end = source.index(
            "static bool host_coop_remote_ship_apply_snapshot_pose(", start)
        block = source[start:end]
        self.assertIn("snapshot->profile_name == BLUEWAKE_COOP_BOMB_PROFILE", block)
        self.assertIn("const u32 actor_span = stone2 ? 0x6ACu : bomb ? 0x7CCu", block)
        self.assertIn("COOP_GUEST_BOMB_SET_MTX = 0x800DC2D0u", source)
        self.assertIn("cpu, COOP_GUEST_BOMB_SET_MTX, actor", block)
        self.assertIn("COOP_GUEST_CALL_WAIT_REMOTE_BOMB_MATRIX", block)
        self.assertIn("daBomb_c::set_mtx", source)

    def test_remote_thrown_stone_latches_its_shared_draw_gate(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        progress = (ROOT / "tests/coop_save_progress_test.c").read_text(
            encoding="utf-8")
        start = source.index(
            "static u32 host_coop_remote_carryable_visual_refresh_begin(")
        end = source.index(
            "static bool host_coop_remote_ship_apply_snapshot_pose(", start)
        block = source[start:end]
        self.assertIn("if (remote_carrier &&", block)
        self.assertIn(
            "snapshot->profile_name == BLUEWAKE_COOP_DRC_STONE_PROFILE",
            block,
        )
        self.assertIn("const u32 throwstone_event_byte = 0x803C522Fu", block)
        self.assertIn("event_flags & 0x10u", block)
        self.assertIn("event_flags | 0x10u", block)
        self.assertIn("[coop-carry-visual-state]", block)
        self.assertIn("model-valid=%u status=0x%08X event0310=%d", block)
        self.assertIn(
            "THROWSTONE visibility gate (0x0310) is safe shared progression",
            progress,
        )

    def test_remote_drc_stone_keeps_the_owner_world_pose(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("int16_t actor_attached_yaw = 0;")
        end = source.index("for (u8 axis = 0; axis < 3u; ++axis) {", start)
        pose_selection = source[start:end]
        position_init = source.rfind(
            "uint32_t actor_position_bits[3];", 0, start
        )
        self.assertGreaterEqual(position_init, 0)
        self.assertIn("memcpy(actor_position_bits,", source[position_init:start])
        self.assertIn(
            "authoritative_actor->profile_name !=\n"
            "                    BLUEWAKE_COOP_DRC_STONE_PROFILE",
            pose_selection,
        )
        self.assertIn("bluewake_coop_actor_carrier_pose_resolve(", pose_selection)
        self.assertIn("directly from current.pos", source)

    def test_remote_carried_props_lose_pickup_attention_before_visual_refresh(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        anchor = source.index("bool local_link_holds_actor = false;")
        start = source.rfind(
            "if (authoritative_actor != NULL && !locally_owned_ship &&",
            0,
            anchor,
        )
        end = source.index("if (authoritative_actor->active == 0u)", start)
        actor_update = source[start:end]
        self.assertIn("bluewake_coop_actor_profile_can_be_carried(", actor_update)
        self.assertIn("actor + 0x280u", actor_update)
        self.assertIn(
            "bluewake_coop_actor_reconcile_remote_carry_attention(", actor_update
        )
        self.assertIn("authoritative_actor->carrier_player", actor_update)
        self.assertIn("authoritative_actor->carry_prop != 0u", actor_update)

    def test_remote_item_replica_syncs_released_and_carried_visibility(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        protocol = (ROOT / "runtime/host/src/coop_protocol.c").read_text(
            encoding="utf-8")
        start = source.index(
            "static u32 host_coop_remote_carryable_visual_refresh_begin(")
        end = source.index(
            "static bool host_coop_remote_ship_apply_snapshot_pose(", start)
        visual = source[start:end]
        self.assertIn(
            "bluewake_coop_item_replica_visibility_is_authoritative(", visual
        )
        self.assertIn("snapshot->carry_draw_visible_valid != 0u", visual)
        self.assertIn("bluewake_coop_item_replica_draw_flags(", visual)
        self.assertIn("bluewake_coop_item_remote_carrier_requires_draw(", visual)
        self.assertIn("actor + 0x63Bu", visual)
        lifecycle = (ROOT / "runtime/host/src/coop_actor_lifecycle.c").read_text(
            encoding="utf-8")
        start = lifecycle.index("uint8_t bluewake_coop_item_replica_draw_flags(")
        end = lifecycle.index("uint32_t bluewake_coop_actor_reconcile_remote_carry_status(", start)
        draw_flags = lifecycle[start:end]
        self.assertIn("snapshot_visible || force_remote_carried_draw", draw_flags)
        self.assertIn("local_draw_flags | 0x01u", draw_flags)
        self.assertIn("local_draw_flags & (uint8_t)~0x01u", draw_flags)
        self.assertIn("snapshot.carry_draw_visible =", source)
        self.assertIn("snapshot.carry_draw_visible_valid = 1u", source)
        self.assertIn("out[187] |= 0x04u", protocol)
        self.assertIn("out[187] |= 0x08u", protocol)
        self.assertIn("(in[187] >> 2u) & 0x01u", protocol)
        self.assertIn(
            "actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE",
            lifecycle,
        )

    def test_carryable_draw_probe_brackets_native_item_visibility_gate(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        options = (ROOT / "mods/betterww/options.txt").read_text(encoding="utf-8")

        hook = source.index(
            "if ((hook_id == 70u || hook_id == 71u) && g_coop_enabled &&")
        probe = source.index('[coop-carry-draw] %s', hook)
        block = source[hook:probe]
        self.assertIn("g_coop_carry_trace_enabled", block)
        self.assertIn("host_coop_guest_address(cpu, actor, 0x6C0u)", block)
        self.assertIn("actor + 0x63Bu", block)  # daItemBase_c::mDrawFlags
        self.assertIn("actor + 0x66Bu", block)  # daItem_c::mItemStatus
        self.assertIn("actor + 0x1C4u", block)  # carry-target state
        self.assertIn("carryStatus=0x%08X", source[probe:])
        self.assertIn("process=0x%08X", source[probe:])
        self.assertIn("remote-state-received", source)
        self.assertIn("actor-id=%016llX", source)
        self.assertIn("traced_item_draws", block)
        self.assertIn("traced_item_base_draws", block)
        self.assertIn("trace->draw_flags != draw_flags", block)
        self.assertIn("trace->item_status != item_status", block)
        self.assertIn("trace->actor_status != actor_status", block)
        self.assertIn("trace->model != model", block)
        self.assertIn("state_changed || periodic", block)
        self.assertIn("DrawBase-entry(chkDraw-passed)", source[probe:])
        self.assertIn("g_coop_carry_trace_enabled =", source)
        self.assertIn('getenv("BLUEWAKE_COOP_TRACE_CARRY")', source)
        self.assertIn(
            "hook 0x800F8950 coop_render before 70",
            options,
        )
        self.assertIn(
            "hook 0x800F9074 coop_render before 71",
            options,
        )
        stone_hook = source.index(
            "if (hook_id == 72u && g_coop_enabled && !g_coop_simulator_mode &&")
        stone_probe = source.index("[coop-carry-draw] THROWSTONE-draw-entry", stone_hook)
        stone_end = source.index(
            "// Sea-stage actor-layer requests", stone_hook)
        stone_block = source[stone_hook:stone_end]
        self.assertIn("BLUEWAKE_COOP_DRC_STONE_PROFILE", stone_block)
        self.assertIn("host_coop_authoritative_actor(cpu, actor)", stone_block)
        self.assertIn("const bool remotely_carried = carry_snapshot != NULL", stone_block)
        self.assertIn("if ((actor_status & BLUEWAKE_COOP_ACTOR_STATUS_CARRY) != 0u ||", stone_block)
        self.assertIn('"status=0x%08X remoteCarrier=%u "', stone_block)
        self.assertIn("carry_trace->carrier_player !=", stone_block)
        self.assertIn(
            "host_coop_trace_save_event_bit(\n                    cpu, 0x0310u)",
            stone_block,
        )
        self.assertIn("trace->event0310 != event0310", stone_block)
        self.assertIn("trace->last_report_retrace >=\n                        120u", stone_block)
        self.assertIn(
            "returns before submitting the model while event bit 0x0310 is\n        // clear",
            stone_block,
        )
        self.assertIn(
            "hook d_a_stone.rel+0x35B0 coop_render before 72",
            options,
        )
        self.assertIn("BLUEWAKE_COOP_STONE2_PROFILE", source)
        self.assertIn("BLUEWAKE_COOP_DRC_STONE_PROFILE", source)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATUS_CARRY", source)
        self.assertIn("actor + 0x2D0u", source)
        self.assertIn("[coop-carry-snapshot]", source)
        self.assertIn("snapshot.actor_id", source[source.index(
            "[coop-carry-snapshot]"):])
        self.assertIn("STONE2-actor-draw", source)
        self.assertIn("DRCSTONE-actor-draw", source)
        self.assertIn('"base=(%.1f,%.1f,%.1f) base-valid=%u "', source)
        self.assertIn("mem_read32(cpu, model + 0x30u)", source)
        self.assertIn("mem_read32(cpu, model + 0x40u)", source)
        self.assertIn("mem_read32(cpu, model + 0x50u)", source)
        self.assertIn("carryable-J3DModel-entry", source)
        dispatch = source.index("[coop-carry-draw] DRCSTONE-dispatch")
        dispatch_hook = source.rfind(
            "if (hook_id == 32u && g_coop_enabled && !g_coop_simulator_mode &&",
            0,
            dispatch,
        )
        dispatch_block = source[dispatch_hook:dispatch]
        self.assertIn("BLUEWAKE_COOP_DRC_STONE_PROFILE", dispatch_block)
        self.assertIn("host_coop_authoritative_actor(cpu, actor)", dispatch_block)
        self.assertIn("snapshot-carrier=%u", source[dispatch:])
        self.assertNotIn(
            "(actor_status & BLUEWAKE_COOP_ACTOR_STATUS_CARRY) == 0u\n"
            "                    ? host_coop_authoritative_actor(cpu, actor)",
            dispatch_block,
        )
        self.assertIn("host_shared_guest_alias_contains(profile_entry, 4u)",
                      dispatch_block)
        self.assertIn("methods + 0x10u", dispatch_block)
        self.assertIn("actor + 0xA8u", dispatch_block)
        self.assertIn("process_method_table + 0x10u", dispatch_block)
        self.assertIn('"process-draw=0x%08X pause=0x%02X subtype=0x%08X "', source[dispatch:])
        self.assertIn('"leaf-draw-enable=0x%02X actor-condition=0x%08X "', source[dispatch:])
        self.assertIn('mem_read8(cpu, actor + 0xBCu)', source[dispatch:])
        self.assertIn('"leaf-methods=0x%08X leaf-draw=0x%08X "', source[dispatch:])
        self.assertIn('mem_read32(cpu, actor + 0xB8u)', source[dispatch_hook:dispatch])
        self.assertIn('"leaf-draw-enable=0x%02X actor-condition=0x%08X "', source[dispatch:])
        self.assertIn('mem_read32(cpu, actor + 0x1C8u)', source[dispatch:])
        stone2_hook = source.index(
            "if (hook_id == 32u && g_coop_enabled && !g_coop_simulator_mode &&\n"
            "        g_coop_carry_trace_enabled)")
        stone2_probe = source.index("STONE2-actor-draw", stone2_hook)
        stone2_block = source[stone2_hook:stone2_probe]
        self.assertIn("host_coop_authoritative_actor(cpu, actor)", stone2_block)
        self.assertIn("snapshot->carrier_player", stone2_block)
        self.assertIn("remotely_carried", stone2_block)
        self.assertIn("g_coop_carry_model_draw_traces[i].actor == actor", stone2_block)
        self.assertIn("trace->actor_status != status", stone2_block)
        self.assertIn("remoteCarrier=%u", source[stone2_probe:])
        self.assertIn("hook 0x80023540 coop_render before 32", options)
        self.assertIn("hook 0x80023628 coop_render before 73", options)
        self.assertIn("bluewake_coop_remote_carry_cull_scope_begin", source)
        self.assertIn("bluewake_coop_remote_carry_cull_scope_end", source)
        self.assertIn("bluewake_coop_remote_carry_cull_scope_overflow_end", source)
        self.assertIn("draw_status & ~BLUEWAKE_COOP_ACTOR_STATUS_CULL", source)
        self.assertIn("const bool trace_carryable = g_coop_enabled", source)
        self.assertIn("g_coop_carry_trace_enabled &&", source)
        self.assertIn("bluewake_coop_actor_profile_can_be_carried(actor_profile)", source)
        self.assertIn('"[coop-carry-cull] experimental-carried-actor "', source)
        self.assertIn("host_shared_guest_alias_contains(actor, 0x1CCu)", source)
        dispatcher = (ROOT / "runtime/host/src/game_options.c").read_text(
            encoding="utf-8")
        self.assertIn("HOOK_COOP_ACTOR_DRAW_RETURN = 73", dispatcher)
        self.assertIn("case HOOK_COOP_ACTOR_DRAW_RETURN:", dispatcher)
        self.assertIn('"[coop-carry-cull] draw-scope-begin', source)
        self.assertIn('"[coop-carry-cull] draw-scope-end', source)
        self.assertIn("hook 0x802EEA2C coop_render before 40", options)


if __name__ == "__main__":
    unittest.main()
