import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopActorCarrierCaptureTest(unittest.TestCase):
    def test_provisional_placed_stone_id_waits_for_simulator_reconciliation(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "if ((profile == BLUEWAKE_COOP_ITEM_PROFILE ||\n"
            "         profile == BLUEWAKE_COOP_DRC_STONE_PROFILE ||"
        )
        end = source.index("uint64_t resolved_parent_actor_id", start)
        identity = source[start:end]
        self.assertIn(
            "bluewake_coop_runtime_identity_reconcile_provisional(", identity
        )
        self.assertIn("identity->signature_id", identity)
        self.assertIn("!identity->authoritative", identity)
        self.assertIn("if (match != BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE", identity)
        self.assertIn("return 0u;", identity)

    def test_remote_link_replicas_are_not_carry_targets(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "static void host_coop_remote_player_disable_carry_attention("
        )
        end = source.index(
            "static void host_coop_begin_remote_player_status0(", start
        )
        helper = source[start:end]
        self.assertIn("COOP_GUEST_ACTOR_ATTENTION_FLAGS = 0x280u", source)
        self.assertIn("COOP_GUEST_ATTENTION_ACTION_CARRY = 0x00000010u", source)
        self.assertIn("BLUEWAKE_COOP_PLAYER_PROFILE", helper)
        self.assertIn("attention_flags & ~COOP_GUEST_ATTENTION_ACTION_CARRY", helper)
        self.assertIn("host_coop_remote_player_disable_carry_attention(cpu, actor);", source)
        self.assertIn(
            "host_coop_remote_player_disable_carry_attention(\n"
            "            cpu, g_coop_remote_actor_pointers[slot]);",
            source,
        )

    def test_carry_prop_decoder_reads_only_its_assigned_wire_flag(self):
        source = (ROOT / "runtime/host/src/coop_protocol.c").read_text(
            encoding="utf-8"
        )
        start = source.index("static bool read_actor_snapshot(")
        end = source.index("\nstatic ", start + len("static "))
        decoder = source[start:end]
        self.assertIn("actor->carrier_player = in[172];", decoder)
        self.assertIn(
            "actor->carry_prop = (uint8_t)((in[187] >> 1u) & 0x01u);",
            decoder,
        )
        # Byte 188 is outside the fixed 188-byte actor record and belongs to
        # the next record/field in the enclosing packet.
        self.assertNotIn("in[188]", decoder)

    def test_fresh_actor_snapshot_starts_without_a_player_owner_claim(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        capture_start = source.index(
            "if (g_coop_enabled &&\n"
            "            (g_coop_simulator_mode || g_coop_player_actor_publishing)) {")
        snapshot_start = source.index(
            "BlueWakeCoopActorSnapshot snapshot;", capture_start)
        snapshot_end = source.index(
            "for (u8 i = 0; i < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++i)",
            snapshot_start)
        initialization = source[snapshot_start:snapshot_end]
        self.assertIn("memset(&snapshot, 0, sizeof(snapshot));", initialization)
        self.assertIn(
            "snapshot.owner_slot =\n"
            "                    BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;",
            initialization,
        )

    def test_any_actual_local_link_grab_is_published_as_carried(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        claim = source.index("snapshot.carrier_player = (uint8_t)(")
        start = source.rfind("const bool carry_binding_readable =", 0, claim)
        end = source.index("snapshot.carrier_player = (uint8_t)(", start) + len(
            "snapshot.carrier_player = (uint8_t)(")
        capture_end = source.index(
            "host_coop_local_gameplay_slot() + 1u);", end
        ) + len("host_coop_local_gameplay_slot() + 1u);")
        carry_prop = source.index("snapshot.carry_prop = 1u;", capture_end)
        capture_end = carry_prop + len("snapshot.carry_prop = 1u;")
        capture = source[start:capture_end]
        self.assertIn("bluewake_coop_actor_profile_can_be_carried(", capture)
        self.assertIn("snapshot.profile_name)", capture)
        self.assertIn("host_coop_local_gameplay_slot() <", source)
        self.assertIn("capture_local_link + 0x318Cu", capture)
        self.assertIn("capture_local_link + 0x3190u", capture)
        self.assertIn("actor + 4u", capture)
        self.assertIn(
            "bluewake_coop_carry_binding_is_candidate(", capture
        )
        self.assertIn("carry_binding_is_candidate", capture)
        self.assertIn("snapshot.carrier_player = (uint8_t)(", capture)
        self.assertIn("snapshot.carry_prop = 1u;", capture)
        self.assertIn(
            "host_coop_local_gameplay_slot() + 1u",
            source[end:end + 100])

    def test_held_actor_uses_live_carrier_room_not_stale_actor_room(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("if (snapshot.carrier_player != 0u &&")
        end = source.index("if (host_coop_actor_has_shared_combat_health(", start)
        capture = source[start:end]
        self.assertIn("snapshot.room = carrier_room;", capture)
        self.assertIn("capture_local_link + 0x20Au", capture)
        self.assertIn("capture_local_link + 0x1F8u", capture)
        self.assertNotIn("g_coop_local_player", capture)
        self.assertNotIn("carrier_room == snapshot.room", capture)
        self.assertIn("spawn_room remains untouched", capture)
        self.assertIn("const uint32_t held_actor_position[3]", capture)
        for offset in ("0x1F8u", "0x1FCu", "0x200u"):
            self.assertIn(f"mem_read32(cpu, actor + {offset})", capture)
        self.assertIn(
            "bluewake_coop_actor_attachment_capture(\n"
            "                                carrier_position, carrier_yaw,\n"
            "                                held_actor_position,",
            capture,
        )
        self.assertNotIn("snapshot.position_bits[0]) -", capture)

    def test_released_physical_item_bypasses_reward_pickup(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "static u32 host_coop_remote_item_pickup_begin(\n"
            "    CPUState* cpu, u32 actor,\n"
            "    const BlueWakeCoopActorSnapshot* snapshot) {"
        )
        end = source.index(
            "static void host_coop_pickup_retry_finalizations(", start
        )
        pickup = source[start:end]
        self.assertIn("snapshot->carrier_player != 0u", pickup)
        self.assertIn("snapshot->carry_prop != 0u", pickup)

    def test_physical_carry_target_never_enters_synthetic_item_get(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "static u32 host_coop_remote_item_pickup_begin(\n"
            "    CPUState* cpu, u32 actor,\n"
            "    const BlueWakeCoopActorSnapshot* snapshot) {"
        )
        end = source.index(
            "static void host_coop_pickup_retry_finalizations(", start
        )
        pickup = source[start:end]
        self.assertIn(
            "bluewake_coop_actor_is_carry_target(\n"
            "            snapshot->profile_name, mem_read32(cpu, actor + 0x1C4u))",
            pickup,
        )
        self.assertIn("synthetic item-get path", pickup)

    def test_remote_pickup_checks_reward_eligibility_before_reserving(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "static u32 host_coop_remote_item_pickup_begin(\n"
            "    CPUState* cpu, u32 actor,\n"
            "    const BlueWakeCoopActorSnapshot* snapshot) {"
        )
        end = source.index(
            "static void host_coop_pickup_retry_finalizations(", start
        )
        pickup = source[start:end]
        eligibility = pickup.index(
            "host_coop_item_snapshot_is_shareable_reward(snapshot, item_number)"
        )
        reservation = pickup.index("host_coop_pickup_txn(")
        retail_check = pickup.index("COOP_GUEST_ITEM_CHECK_PLAYER_GET")
        self.assertLess(eligibility, reservation)
        self.assertLess(eligibility, retail_check)

    def test_async_pickup_rechecks_latest_actor_before_retail_reward(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "if (hook_id == 31u && g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_REMOTE_ITEM_PICKUP_READY) {"
        )
        end = source.index(
            "if (hook_id == 31u && g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_REMOTE_ITEM_PICKUP_EXECUTE) {",
            start,
        )
        ready = source[start:end]
        self.assertIn("bluewake_coop_actor_index_find(", ready)
        self.assertIn(
            "host_coop_item_snapshot_is_shareable_reward(", ready
        )
        self.assertLess(
            ready.index("if (same_item && latest_rewardable)"),
            ready.index("COOP_GUEST_ITEM_GET_EXECUTE"),
        )
        self.assertIn("bluewake_coop_pickup_cancel_before_reward(", ready)

    def test_server_cancels_only_matching_carried_uncommitted_pickup(self):
        source = (ROOT / "windows/src/coop_server.c").read_text(
            encoding="utf-8"
        )
        start = source.index("static void reconcile_simulator_actors(")
        end = source.index("static void ", start + len("static void "))
        reconcile = source[start:end]
        self.assertIn("authority->held != 0u", reconcile)
        self.assertIn("actor_carry_identity_matches(actor, &authority->actor)", reconcile)
        cancel_at = reconcile.index(
            "bluewake_coop_world_state_cancel_carried_pickup("
        )
        cancel = reconcile[cancel_at:reconcile.index(")", cancel_at) + 1]
        self.assertIn("actor->actor_id", cancel)
        self.assertIn("actor->stage_name", cancel)
        self.assertNotIn("actor->room", cancel)

    def test_remote_carryable_refresh_applies_replicated_scale(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "static u32 host_coop_remote_carryable_visual_refresh_begin(\n"
            "    CPUState* cpu, u32 actor,\n"
            "    const BlueWakeCoopActorSnapshot* snapshot) {"
        )
        end = source.index(
            "static bool host_coop_remote_ship_apply_snapshot_pose(", start
        )
        refresh = source[start:end]
        self.assertIn("snapshot->scale_bits[axis]", refresh)
        self.assertIn("actor + 0x214u + axis * 4u", refresh)

    def test_stone2_carry_replica_refreshes_its_own_model_matrix(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        lifecycle = (ROOT / "runtime/host/src/coop_actor_lifecycle.c").read_text(
            encoding="utf-8"
        )
        self.assertIn("BLUEWAKE_COOP_STONE2_PROFILE", lifecycle)
        start = source.index(
            "static bool host_coop_remote_stone2_set_base_matrix("
        )
        end = source.index(
            "static bool host_coop_remote_boko_spear_set_base_matrix(", start
        )
        stone2 = source[start:end]
        self.assertIn("actor + 0x2D0u", stone2)
        self.assertIn("model + 0x18u, 12u", stone2)
        self.assertIn("model + 0x18u + axis * 4u", stone2)
        self.assertIn("snapshot->scale_bits[axis]", stone2)
        self.assertIn("model, position_bits, shape_angles", stone2)
        refresh_start = source.index(
            "static u32 host_coop_remote_carryable_visual_refresh_begin("
        )
        refresh_end = source.index(
            "static bool host_coop_remote_ship_apply_snapshot_pose(",
            refresh_start,
        )
        refresh = source[refresh_start:refresh_end]
        self.assertIn("if (stone2)", refresh)
        self.assertIn("BLUEWAKE_COOP_STONE2_PROFILE", refresh)

    def test_heavy_stone_claim_captures_live_bracelet_ownership_and_equipment(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        claim = source.index("snapshot.carry_prop = 1u;", source.index(
            "const bool carry_binding_is_candidate"))
        start = source.index("if (snapshot.profile_name ==", claim)
        end = source.index("\n                }", start)
        capture = source[start:end]
        self.assertIn("BLUEWAKE_COOP_DRC_STONE_PROFILE", capture)
        self.assertIn("BLUEWAKE_COOP_STONE2_PROFILE", capture)
        self.assertIn("0x4CBEu", capture)
        self.assertIn("0x4C18u", capture)
        self.assertIn("BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_OWNED", capture)
        self.assertIn("BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_EQUIPPED", capture)

    def test_server_checks_save_ownership_and_equipped_claim_before_authority(self):
        source = (ROOT / "windows/src/coop_server.c").read_text(
            encoding="utf-8")
        start = source.index("static bool actor_carry_capability_authorized_locked(")
        end = source.index("// Returns true when a carry/throw update", start)
        gate = source[start:end]
        self.assertIn("BLUEWAKE_COOP_STONE2_PROFILE", gate)
        self.assertIn("// DRC THROWSTONE (0x01CC) is a normal throwable rock.", gate)
        self.assertNotIn("BLUEWAKE_COOP_DRC_STONE_PROFILE", gate)
        self.assertIn("BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_EQUIPPED", gate)
        self.assertIn("g_player_last_progress_seen_mask", gate)
        self.assertIn("collectible_flags[2]", gate)
        self.assertIn("actor_carry_capability_authorized_locked(", source[end:])

    def test_mutated_pickup_parameters_need_a_server_bound_identity(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("const bool snapshot_parameters_match =")
        end = source.index("const bool snapshot_runtime_match =", start)
        lookup = source[start:end]
        self.assertIn(
            "bluewake_coop_runtime_actor_parameters_match(",
            lookup,
        )
        self.assertIn(
            "bluewake_coop_runtime_pickup_parameters_may_change(",
            (ROOT / "runtime/host/src/coop_actor_lifecycle.c").read_text(
                encoding="utf-8"
            ),
        )

    def test_held_bombs_use_common_attachment_capture_and_keep_fuse_path(self):
        lifecycle = (ROOT / "runtime/host/src/coop_actor_lifecycle.c").read_text(
            encoding="utf-8"
        )
        self.assertIn(
            "profile_name == BLUEWAKE_COOP_BOMB_PROFILE", lifecycle
        )

        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        capture_start = source.index(
            "if (bluewake_coop_actor_profile_can_be_carried(\n"
            "                        snapshot.profile_name)",
            source.index("const bool carry_binding_is_candidate"),
        )
        capture_end = source.index(
            "if (snapshot.profile_name ==\n"
            "                        BLUEWAKE_COOP_SWHEAVY_PROFILE",
            capture_start,
        )
        capture = source[capture_start:capture_end]
        self.assertIn("snapshot.carry_prop = 1u;", capture)
        self.assertIn("bluewake_coop_actor_attachment_capture(", source)
        self.assertIn("snapshot.carrier_offset_valid = 1u;", source)

        fuse_start = source.index(
            "if (authoritative_actor->profile_name ==\n"
            "                    BLUEWAKE_COOP_BOMB_PROFILE &&"
        )
        fuse_end = source.index("if (authoritative_actor->profile_name ==", fuse_start + 8)
        fuse = source[fuse_start:fuse_end]
        self.assertIn("authoritative_actor->bomb_rest_time", fuse)
        self.assertIn("actor + 0x6FCu", fuse)
        self.assertIn("host_coop_bomb_explosion_visual_begin(", fuse)

    def test_remote_carrier_reconciles_retail_carry_status(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "if (authoritative_actor != NULL && !locally_owned_ship &&\n"
            "            !locally_authoritative_scene_actor) {"
        )
        end = source.index(
            "if (authoritative_actor->active == 0u)", start
        )
        apply = source[start:end]
        self.assertIn("bluewake_coop_actor_profile_can_be_carried(", apply)
        self.assertIn("reconcile_local_link + 0x318Cu", apply)
        self.assertIn("reconcile_local_link + 0x3190u", apply)
        self.assertIn("mem_read32(cpu, BLUEWAKE_GUEST_PLAYER)", apply)
        self.assertNotIn("g_coop_local_player", apply)
        self.assertIn(
            "bluewake_coop_actor_reconcile_remote_carry_status(", apply
        )
        self.assertIn("authoritative_actor->carrier_player", apply)
        self.assertIn("bluewake_coop_carry_binding_matches(", apply)
        self.assertNotIn("held_actor == actor ||", apply)

    def test_remote_carried_props_are_hidden_from_pickup_before_local_link_update(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        helper_start = source.index(
            "static void host_coop_reconcile_remote_carried_prop_attention("
        )
        helper_end = source.index(
            "static void host_coop_begin_remote_player_status0(", helper_start
        )
        helper = source[helper_start:helper_end]
        self.assertIn("g_coop_frame.actor_count", helper)
        self.assertIn("snapshot->carrier_player == 0u", helper)
        self.assertIn("snapshot->carrier_player == local_player", helper)
        self.assertIn("bluewake_coop_actor_profile_can_be_carried(", helper)
        self.assertIn("host_coop_placed_replica_for_id(snapshot->actor_id)", helper)
        self.assertIn(
            "host_coop_runtime_identity_for_actor_id(snapshot->actor_id)",
            helper,
        )
        self.assertIn(
            "bluewake_coop_actor_reconcile_remote_carry_attention(", helper
        )

        local_link_start = source.index(
            "if (actor == mem_read32(cpu, BLUEWAKE_GUEST_PLAYER)) {"
        )
        local_link_update = source.index(
            "host_coop_link_scene_update(cpu, actor);", local_link_start
        )
        carry_attention = source.index(
            "host_coop_reconcile_remote_carried_prop_attention(cpu);",
            local_link_start,
        )
        self.assertLess(carry_attention, local_link_update)

    def test_remote_carried_pose_falls_back_to_authoritative_world_snapshot(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "int16_t actor_attached_yaw = 0;\n"
            "            bool actor_is_attached_to_link = false;"
        )
        end = source.index(
            "if (!g_coop_simulator_mode &&\n"
            "                authoritative_actor->active != 0u &&",
            start,
        )
        apply = source[start:end]
        self.assertIn("bluewake_coop_actor_carrier_pose_resolve(", apply)
        self.assertIn(
            "authoritative_actor->carrier_offset_valid != 0u\n"
            "                        ? &g_coop_frame.transforms[",
            apply,
        )
        self.assertIn("                        : NULL;", apply)
        transform_loop = apply[apply.index("for (u8 axis = 0; axis < 3u; ++axis)"):]
        self.assertIn("actor + 0x1F8u + axis * 4u", transform_loop)
        self.assertIn("actor_position_bits[axis]", transform_loop)
        self.assertNotIn(
            "authoritative_actor->carrier_offset_valid != 0u) {", apply
        )
        self.assertNotIn("actor_waiting_for_carrier_transform", apply)


if __name__ == "__main__":
    unittest.main()
