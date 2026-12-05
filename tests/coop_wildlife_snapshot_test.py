"""Source guards for the supported ambient-wildlife actor snapshot."""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN_C = ROOT / "runtime" / "host" / "src" / "main.c"
PROTOCOL_H = ROOT / "runtime" / "host" / "src" / "coop_protocol.h"
PROTOCOL_C = ROOT / "runtime" / "host" / "src" / "coop_protocol.c"
LIFECYCLE_C = ROOT / "runtime" / "host" / "src" / "coop_actor_lifecycle.c"
OPTIONS_TXT = ROOT / "mods" / "betterww" / "options.txt"
OPTIONS_PY = ROOT / "scripts" / "mods" / "game_options.py"


class WildlifeSnapshotTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.main = MAIN_C.read_text(encoding="utf-8")
        cls.protocol = PROTOCOL_H.read_text(encoding="utf-8")
        cls.protocol_impl = PROTOCOL_C.read_text(encoding="utf-8")
        cls.lifecycle = LIFECYCLE_C.read_text(encoding="utf-8")
        cls.options = OPTIONS_TXT.read_text(encoding="utf-8")
        cls.options_impl = OPTIONS_PY.read_text(encoding="utf-8")
        cls.animation = (ROOT / "runtime" / "host" / "src" /
                        "coop_actor_animation.c").read_text(encoding="utf-8")

    def assert_protocol_supports(self, minimum_version):
        match = re.search(
            r"#define BLUEWAKE_COOP_PROTOCOL_VERSION (\d+)u", self.protocol
        )
        self.assertIsNotNone(match, "co-op protocol version is declared")
        self.assertGreaterEqual(int(match.group(1)), minimum_version)

    def test_kamome_profile_and_state_flags_are_explicit(self):
        self.assertIn("#define BLUEWAKE_COOP_KAMOME_PROFILE 0x00C3u",
                      self.protocol)
        self.assertIn("#define BLUEWAKE_COOP_ACTOR_STATE_KAMOME 0x10u",
                      self.protocol)
        self.assertIn(
            "#define BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION 0x20u",
            self.protocol,
        )
        self.assertIn(
            "#define BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION 0x02u",
            self.protocol,
        )
        self.assertIn("kamome_anim_state", self.protocol)
        self.assertIn("kamome_move_state", self.protocol)
        self.assertIn("kamome_joint_target_rotations", self.protocol)

    def test_retail_npc_kam_profile_is_not_a_placed_kamome_replica(self):
        # Retail GZLE01 maps 0x00C4 to NPC_KAM; the KAMOME2 alias is only in
        # the demo enum. Only the confirmed KAMOME profile may use the placed
        # visibility materializer and placement-set wire field.
        self.assertNotIn("BLUEWAKE_COOP_HYOIKAM_PROFILE", self.protocol)
        self.assertIn("const bool placed_kamome_replica", self.main)
        self.assertNotIn("placed_visibility_replica", self.main)
        self.assertNotIn("BLUEWAKE_COOP_HYOIKAM_PROFILE", self.main)
        self.assertNotIn("BLUEWAKE_COOP_HYOIKAM_PROFILE",
                         self.protocol_impl)

    def test_pig_frame_profile_is_allowed_by_protocol_validator(self):
        self.assertIn("#define BLUEWAKE_COOP_PIG_PROFILE 0x00DDu",
                      self.protocol)
        frame_validation = self.protocol_impl[
            self.protocol_impl.index("actor->profile_name == BLUEWAKE_COOP_TBOX_PROFILE"):
            self.protocol_impl.index("actor->animation_frame_bits & 0x7F800000u")
        ]
        self.assertIn("actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE",
                      frame_validation)

    def test_pig_normal_move_mode_is_captured_and_applied(self):
        capture_start = self.main.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_PIG_PROFILE")
        capture = self.main[capture_start:capture_start + 5000]
        self.assertIn("actor + 0x41Eu", capture)
        self.assertIn("pig_behavior == 0", capture)
        self.assertIn("actor + 0x420u", capture)
        self.assertIn("snapshot.pig_mode = pig_mode", capture)
        self.assertIn("snapshot.pig_target_yaw", capture)
        self.assertIn("snapshot.pig_wander_timer = pig_wander_timer", capture)
        self.assertIn("actor + 0x426u", capture)
        self.assertIn("bluewake_coop_pig_behavior_snapshot_apply(", self.main)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION", self.protocol)

    def test_pig_swim_state_phase_and_timer_are_captured_and_applied(self):
        start = self.main.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_PIG_PROFILE"
        )
        capture = self.main[start:self.main.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_KAMOME_PROFILE", start
        )]
        self.assertIn("pig_behavior == 2", capture)
        self.assertIn("bluewake_coop_pig_swim_mode_valid(pig_mode)", capture)
        self.assertIn("actor + 0x432u", capture)
        self.assertIn("actor + 0x436u", capture)
        self.assertIn("actor + 0x440u", capture)
        self.assertIn("snapshot.pig_swim_phase", capture)
        self.assertIn("snapshot.pig_swim_timer", capture)
        self.assertIn("snapshot.pig_swim_surface_state", capture)
        animation = (ROOT / "runtime" / "host" / "src" /
                     "coop_actor_animation.c").read_text(encoding="utf-8")
        self.assertIn("snapshot->pig_behavior ==\n                BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL", animation)
        self.assertIn("actor + 0x436u", animation)
        self.assertIn("actor + 0x440u", animation)
        self.assert_protocol_supports(95)
        self.assertIn("pig_swim_animation_clip", capture)
        self.assertIn("pig_swim_animation_aux_clip", capture)
        self.assertIn("g_coop_kb_anm_init_pc", self.main)
        self.assertIn("host_coop_guest_call_pig_anm_init(", self.main)
        self.assertIn("COOP_GUEST_CALL_WAIT_PIG_ANM_INIT", self.main)

    def test_pig_feed_link_uses_only_unambiguous_stable_esa_identity(self):
        self.assertIn("BLUEWAKE_COOP_ESA_PROFILE 0x00DEu", self.protocol)
        self.assertIn("pig_feed_bait_actor_id", self.protocol)
        self.assertIn("bluewake_coop_actor_parent_resolve_process(",
                      self.main)
        self.assertIn("bait_process_id =", self.main)
        self.assertIn("mem_read16(cpu, bait_guest_actor + 0x0Eu) ==\n"
                      "                                    BLUEWAKE_COOP_ESA_PROFILE",
                      self.main)
        self.assertIn("write_u64(out + offset + 24u, actor->pig_feed_bait_actor_id)",
                      self.protocol_impl)
        self.assertIn("BLUEWAKE_COOP_ESA_PROFILE", self.protocol_impl)
        self.assertIn("if (bait_actor_id != 0u)", self.protocol_impl)

    def test_pig_feed_replica_is_visual_only_and_tombstones_bait_fail_closed(self):
        animation = (ROOT / "runtime" / "host" / "src" /
                     "coop_actor_animation.c").read_text(encoding="utf-8")
        self.assertIn("BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL", self.protocol)
        self.assertIn("pig_feed_visual_mode_valid", self.protocol_impl)
        self.assertIn("return mode >= 0x28 && mode <= 0x31", self.protocol_impl)
        self.assertIn("pig_mode <= 0x2B", self.protocol_impl)
        self.assertIn("pig_mode >= 0x2C", animation)
        self.assertIn("snapshot->pig_feed_bait_actor_id == 0u", animation)
        self.assertIn("snapshot->pig_feed_bait_actor_id != 0u", animation)
        self.assertIn("snapshot->pig_behavior ==\n                BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL", animation)
        self.assertIn("Native esa_demo_move, camera/events, bait deletion, and rewards",
                      animation)
        self.assert_protocol_supports(95)
        self.assertIn("pig_mode <= 0x2B", self.main)
        self.assertIn("host_coop_pig_animation_cache_get", self.main)

    def test_pig_carry_mode_and_stable_player_number_are_captured(self):
        start = self.main.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_PIG_PROFILE"
        )
        end = self.main.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_KAMOME_PROFILE", start
        )
        capture = self.main[start:end]
        self.assertIn("pig_behavior == 1", capture)
        self.assertIn("bluewake_coop_pig_carry_mode_valid(pig_mode)", capture)
        self.assertIn("actor + 0x4F4u", capture)
        self.assertIn("actor + 0x4F8u", capture)
        apply = self.animation[self.animation.index(
            "bool bluewake_coop_pig_behavior_snapshot_apply("):]
        self.assertIn("actor + 0x4F4u", apply)
        self.assertIn("actor + 0x4F8u", apply)
        self.assertIn("Link's process-local held-actor", apply)
        self.assertIn("snapshot.pig_carrier_player", capture)
        self.assertIn("host_coop_local_gameplay_slot() + 1u", capture)
        self.assertIn("snapshot.pig_carrier_sample_id", capture)
        self.assertIn("snapshot.pig_carrier_position_bits", capture)
        self.assertIn("bluewake_coop_pig_attachment_compose(", self.main)
        self.assertIn("snapshot.pig_swim_animation_valid = 1u", capture)

    def test_pig_combat_state_and_active_animation_are_captured(self):
        start = self.main.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_PIG_PROFILE"
        )
        end = self.main.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_KAMOME_PROFILE", start
        )
        capture = self.main[start:end]
        self.assertIn("pig_behavior == 3", capture)
        self.assertIn("bluewake_coop_pig_combat_mode_valid(pig_mode)", capture)
        self.assertIn("snapshot.pig_behavior = 3u", capture)
        self.assertIn("snapshot.pig_mode = pig_mode", capture)
        self.assertIn("actor + 0x44Cu, 2u", capture)
        self.assertIn("actor + 0x4B0u, 4u", capture)
        self.assertIn("snapshot.pig_combat_flash_phase", capture)
        self.assertIn("snapshot.pig_combat_flash_blend_q8_8", capture)
        self.assertIn("snapshot.pig_swim_animation_valid = 1u", capture)
        self.assertIn("mem_read16(&cpu, actor + 0x41Eu) == 3u", self.main)
        self.assertIn("authoritative_actor->pig_behavior == 3u", self.main)

    def test_remote_pig_target_sphere_refresh_does_not_run_pig_ai(self):
        start = self.main.index(
            "static bool host_coop_remote_pig_collision_prepare("
        )
        end = self.main.index(
            "static u32 host_coop_remote_pig_collision_call(", start
        )
        prepare = self.main[start:end]
        self.assertIn("COOP_GUEST_PIG_SPHERE = 0x83Cu", self.main)
        self.assertIn("COOP_GUEST_PIG_STTS = 0x800u", self.main)
        self.assertIn("y + scale * 35.0 + 25.0", prepare)
        self.assertIn("scale * 25.0 + 20.0", prepare)
        call_start = self.main.index(
            "static u32 host_coop_remote_pig_collision_call("
        )
        call_end = self.main.index(
            "static u32 host_coop_remote_pig_collision_begin(", call_start
        )
        self.assertIn("COOP_GUEST_COLLISION_SET",
                      self.main[call_start:call_end])
        self.assertIn(
            "COOP_GUEST_CALL_WAIT_REMOTE_PIG_COLLISION_SET", self.main
        )
        begin = self.main[
            self.main.index("static u32 host_coop_remote_pig_collision_begin("):
            self.main.index("static uint16_t host_coop_runtime_spawn_entry(")
        ]
        self.assertIn("snapshot->owner_slot", begin)
        self.assertNotIn("snapshot->owner_player", begin)
        hit_start = self.main.index(
            "static u32 host_coop_remote_pig_hit_check_begin(")
        hit_end = self.main.index(
            "static uint16_t host_coop_runtime_spawn_entry(", hit_start)
        hit_check = self.main[hit_start:hit_end]
        self.assertIn("COOP_GUEST_CALL_WAIT_REMOTE_PIG_HIT_CHECK", hit_check)
        self.assertIn("bluewake_coop_actor_find_process_slot", hit_check)
        self.assertIn("host_coop_slot_in_local_room(attacker_slot)", hit_check)
        self.assertIn("g_coop_player_actor_publishing", hit_check)
        self.assertIn("g_coop_simulator_mode", hit_check)
        self.assertIn("g_coop_kb_pl_attack_hit_check_pc", hit_check)
        self.assertIn("actor + 0x403u", hit_check)
        self.assertIn("host_coop_guest_call8(", hit_check)
        self.assertNotIn("BlueWakeCoopWorldEvent pig_hit = {0};", hit_check)
        self.assertNotIn("bluewake_coop_client_submit_world_event(&pig_hit)",
                         hit_check)
        completion_start = self.main.index(
            "if (g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_REMOTE_PIG_HIT_CHECK)")
        completion_end = self.main.index(
            "if (g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_OWNED_SHIP_STEER_INIT)",
            completion_start)
        completion = self.main[completion_start:completion_end]
        self.assertIn("BlueWakeCoopWorldEvent result = {0};", completion)
        self.assertIn("BLUEWAKE_COOP_WORLD_PIG_HIT_RESULT", completion)
        self.assertIn("health_after < health_before", completion)
        self.assertIn(
            "bluewake_coop_client_submit_world_event(&result)", completion)
        apply_start = self.main.index(
            "if (authoritative_actor->profile_name ==\n"
            "                    BLUEWAKE_COOP_PIG_PROFILE &&\n"
            "                !g_coop_simulator_mode &&\n"
            "                g_coop_guest_call_stage == COOP_GUEST_CALL_IDLE)"
        )
        apply = self.main[apply_start:apply_start + 500]
        self.assertIn("host_coop_remote_pig_hit_check_begin(", apply)
        self.assertIn("host_coop_remote_pig_collision_begin(", apply)
        self.assertNotIn("host_coop_guest_call", prepare)

    def test_snapshot_captures_joint_rotations_and_animation_metadata(self):
        capture = self.main[
            self.main.index("if (snapshot.profile_name == BLUEWAKE_COOP_KAMOME_PROFILE"):
            self.main.index("if (snapshot.profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE")
        ]
        self.assertIn("actor + 0x2A8u, 0x0Cu", capture)
        self.assertIn("actor + 0x2ACu + i * 2u", capture)
        self.assertIn("snapshot.kamome_joint_rotations[i]", capture)
        self.assertIn("snapshot.parent_is_root != 0u ||", capture)
        self.assertIn("snapshot.parent_actor_id != 0u", capture)
        self.assertIn("actor + 0x2A8u, 2u", capture)
        self.assertIn("actor + 0x2A8u", capture)
        self.assertIn("actor + 0x2A9u", capture)
        self.assertIn("actor + 0x2B0u", capture)
        self.assertIn("actor + 0x2B2u", capture)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION", capture)
        self.assertIn("extension for action state when this actor is a child",
                      capture)
        animation_start = self.main.index(
            "// setAnm capture happens before this actor receives its stable")
        animation_end = self.main.index(
            "bool retained_owner_ship_identity = false;",
            animation_start)
        animation_publish = self.main[animation_start:animation_end]
        self.assertIn("host_coop_kamome_animation_cache_get(",
                      animation_publish)
        self.assertIn("snapshot.kamome_animation_clip = animation.clip",
                      animation_publish)
        self.assertIn("snapshot.kamome_animation_loop_mode", animation_publish)
        self.assertIn("snapshot.kamome_animation_speed_q4_4", animation_publish)
        self.assertIn("snapshot.kamome_animation_morph_frames", animation_publish)
        self.assertIn("snapshot.kamome_sound_animation", animation_publish)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION",
                      animation_publish)
        self.assertIn("[coop-wildlife-trace] side=simulator", self.main)
        self.assertIn("current-y=%d current-z=%d target-y=%d target-z=%d", self.main)

    def test_invalid_kamome_animation_request_clears_cached_metadata(self):
        forget_start = self.main.index(
            "static void host_coop_kamome_animation_cache_forget(")
        forget_end = self.main.index(
            "static bool host_coop_kamome_animation_cache_get(", forget_start)
        forget = self.main[forget_start:forget_end]
        self.assertIn("g_coop_kamome_animation_cache[i].morf == morf", forget)
        self.assertIn("memset(&g_coop_kamome_animation_cache[i], 0", forget)

        hook_start = self.main.index(
            "if (g_coop_kamome_anm_init_pc != 0u &&")
        hook_end = self.main.index(
            "if (g_coop_moblin_anm_init_pc != 0u", hook_start)
        hook = self.main[hook_start:hook_end]
        self.assertIn("host_coop_kamome_animation_cache_store(&animation)", hook)
        self.assertIn("else\n                // Do not keep publishing an earlier clip", hook)
        self.assertIn("host_coop_kamome_animation_cache_forget(morf)", hook)

    def test_kamome_setanm_capture_uses_local_resource_indices(self):
        # The shared retail DOL setter is the verified boundary for both the
        # initial createHeap clip and later action changes. Resource pointers
        # may be inspected in this process, but only their Kamome table index
        # and scalar playback metadata are retained for replication.
        self.assertIn("COOP_GUEST_MCA_MORF_SET_ANM = 0x80012D78u",
                      self.main)
        resource_lookup_start = self.main.index(
            "static bool host_coop_kamome_resource_index(")
        resource_lookup_end = self.main.index(
            "static bool host_coop_kamome_resource_pointer(",
            resource_lookup_start)
        resource_lookup = self.main[resource_lookup_start:resource_lookup_end]
        self.assertIn("mem_read32(cpu, table + i * 4u) == resource",
                      resource_lookup)
        self.assertIn("*index_out = (u16)i", resource_lookup)

        capture_start = self.main.index(
            "static bool host_coop_kamome_animation_from_set_anm(")
        capture_end = self.main.index(
            "static void host_coop_kamome_animation_cache_store(",
            capture_start)
        capture = self.main[capture_start:capture_end]
        self.assertIn("const u32 morf = cpu->gpr[3]", capture)
        self.assertIn("const u32 resource = cpu->gpr[4]", capture)
        self.assertIn("host_coop_kamome_resource_index(cpu, resource, &clip)",
                      capture)
        self.assertIn("cpu->gpr[5]", capture)
        self.assertIn("cpu->fpr[1]", capture)
        self.assertIn("cpu->fpr[2]", capture)
        self.assertIn("cpu->gpr[10]", capture)
        self.assertIn("(u8)sound_index", capture)

        hook_start = self.main.index(
            "const u32 set_anm_pc = host_canonical_linked_pc(cpu.pc);")
        hook_end = self.main.index(
            "// The host CPU hook may observe an instrumented function entry",
            hook_start)
        hook = self.main[hook_start:hook_end]
        self.assertIn("COOP_GUEST_MCA_MORF_SET_ANM + 4u", hook)
        self.assertIn("host_coop_kamome_animation_from_set_anm(", hook)
        self.assertIn("host_coop_kamome_animation_cache_store(&animation)",
                      hook)
        self.assertIn("host_coop_kamome_animation_cache_forget(cpu.gpr[3])",
                      hook)
        self.assertNotIn("actor_id", capture)

        snapshot_start = self.protocol.index(
            "typedef struct BlueWakeCoopActorSnapshot {")
        snapshot_end = self.protocol.index(
            "} BlueWakeCoopActorSnapshot;", snapshot_start)
        snapshot = self.protocol[snapshot_start:snapshot_end]
        self.assertIn("uint16_t kamome_animation_clip", snapshot)
        self.assertIn("uint8_t kamome_sound_animation", snapshot)
        self.assertNotIn("uint32_t morf;", snapshot)
        self.assertNotIn("void*", snapshot)

    def test_target_position_uses_identity_keyed_sidecar_and_server_relay(self):
        self.assertIn("BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE 36u",
                      self.protocol)
        self.assertIn("bluewake_coop_encode_kamome_target_sidecar",
                      self.protocol_impl)
        self.assertIn("bluewake_coop_decode_kamome_target_sidecar",
                      self.protocol_impl)
        self.assertIn("actor->actor_id", self.protocol_impl)
        self.assertIn(
            "actors[actor_index].profile_name !=\n"
            "                 BLUEWAKE_COOP_KAMOME_PROFILE &&",
            self.protocol_impl)
        self.assertIn("actors[actor_index].profile_name !=\n"
                      "                 BLUEWAKE_COOP_PIG_PROFILE",
                      self.protocol_impl)
        self.assertIn("BLUEWAKE_COOP_PIG_PROFILE", self.protocol_impl)
        self.assertIn("invalid simulator actor target sidecar",
                      (ROOT / "windows" / "src" / "coop_server.c").read_text(
                          encoding="utf-8"))

    def test_nonfinite_optional_target_does_not_drop_bird_snapshot(self):
        start = self.main.index(
            "// GZLE01 d_a_kamome.h places mTargetPos at actor +0x2C0.")
        capture = self.main[start:self.main.index(
            "BlueWakeCoopKamomeAnimationCacheEntry animation", start)]
        self.assertIn("host_coop_float_bits_finite(target_bits[0])", capture)
        self.assertIn("host_coop_float_bits_finite(target_bits[1])", capture)
        self.assertIn("host_coop_float_bits_finite(target_bits[2])", capture)
        self.assertIn("snapshot.kamome_target_valid = 1u", capture)
        self.assertIn("host_coop_float_bits_finite(\n"
                      "                                forward_target_bits)", capture)
        self.assertIn("snapshot.kamome_forward_target_valid = 1u", capture)
        self.assertIn("must not invalidate the entire", capture)

    def test_pig_roaming_target_is_captured_and_applied_before_normal_move_reads_it(self):
        self.assertIn("snapshot.pig_target_position_bits[axis] = bits", self.main)
        self.assertIn("snapshot.pig_target_valid = 1u", self.main)
        self.assertIn("g_coop_kb_normal_move_target_pc", self.main)
        self.assertIn("0x2860u", self.main)
        self.assertIn("actor = (u32)cpu.gpr[30]", self.main)
        self.assertIn("applied-before-read=1", self.main)
        self.assertIn("actor + 0x4CCu", self.main)

    def test_target_is_captured_and_applied_before_steering_consumes_it(self):
        capture = self.main[
            self.main.index("GZLE01 d_a_kamome.h places mTargetPos"):
            self.main.index("if (snapshot.profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE")
        ]
        self.assertIn("actor + 0x2C0u, 12u", capture)
        self.assertIn("actor + 0x2C8u", capture)
        self.assertIn("snapshot.kamome_target_valid = 1u", capture)
        self.assertIn("snapshot.kamome_forward_target_bits", capture)
        self.assertIn("actor + 0x2CCu", capture)
        self.assertIn("host_rel_alias_linked_function(module_id, 1u,\n                                                           0xCACu)",
                      self.main)
        hook = self.main[
            self.main.index("cpu.pc == g_coop_kamome_pos_move_pc"):
            self.main.index("if (g_coop_kamome_anm_init_pc != 0u",
                             self.main.index("cpu.pc == g_coop_kamome_pos_move_pc"))
        ]
        self.assertIn("const u32 actor = cpu.gpr[3]", hook)
        self.assertIn("host_coop_authoritative_kamome(&cpu, actor)", hook)
        self.assertIn("bluewake_coop_kamome_target_snapshot_apply(", hook)
        self.assertIn("const bool target_applied", hook)
        self.assertIn("if (target_applied && g_coop_wildlife_trace_enabled", hook)
        self.assertIn("applied-before-move=1", hook)

    def test_forward_speed_target_is_applied_before_native_bird_movement(self):
        capture = self.main[
            self.main.index("GZLE01 d_a_kamome.h places mTargetPos"):
            self.main.index("if (snapshot.profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE")
        ]
        self.assertIn("actor + 0x2CCu", capture)
        self.assertIn("snapshot.kamome_forward_target_bits =", capture)
        self.assertIn("snapshot.kamome_forward_target_valid = 1u", capture)

        hook_start = self.main.index(
            "if (g_coop_enabled && g_coop_kamome_pos_move_pc != 0u &&"
        )
        hook_end = self.main.index(
            "if (g_coop_enabled && g_coop_kb_anm_init_pc != 0u", hook_start
        )
        hook = self.main[hook_start:hook_end]
        self.assertIn("host_coop_authoritative_kamome(&cpu, actor)", hook)
        self.assertIn(
            "mem_write32(&cpu, actor + 0x2CCu,\n"
            "                        target_snapshot->kamome_forward_target_valid != 0u\n"
            "                            ? target_snapshot->kamome_forward_target_bits : 0u)",
            hook,
        )
        self.assertLess(
            hook.index("mem_write32(&cpu, actor + 0x2CCu"),
            hook.index("applied-before-move=1"),
        )

    def test_missing_forward_speed_target_clears_stale_replica_value(self):
        apply = self.animation[
            self.animation.index("bool bluewake_coop_kamome_motion_snapshot_apply("):
            self.animation.index("bool bluewake_coop_pig_behavior_snapshot_apply(")
        ]
        self.assertIn("write32(context, actor + 0x2CCu,", apply)
        self.assertIn(
            "snapshot->kamome_forward_target_valid != 0u\n"
            "                ? snapshot->kamome_forward_target_bits : 0u",
            apply,
        )
        self.assertNotIn(
            "if (snapshot->kamome_forward_target_valid != 0u)\n"
            "        write32(context, actor + 0x2CCu",
            apply,
        )

    def test_remote_apply_restores_joint_rotations_and_reinitializes_changed_clip(self):
        kamome_flag = self.main.index(
            "BLUEWAKE_COOP_ACTOR_STATE_KAMOME) != 0u &&\n"
            "                authoritative_actor->profile_name =="
        )
        start = self.main.rfind("if (", 0, kamome_flag)
        apply = self.main[start : self.main.index(
            "++g_coop_authoritative_actor_apply_window_count", start
        )]
        self.assertIn("bluewake_coop_kamome_motion_snapshot_apply(", apply)
        self.assertIn("[coop-wildlife-trace] side=client", apply)
        self.assertIn("current-y=%d/%d current-z=%d/%d", apply)
        self.assertIn("host_coop_kamome_animation_cache_get", apply)
        self.assertIn("bluewake_coop_kamome_animation_matches(", apply)
        self.assertIn("host_rel_alias_raw_function", apply)
        self.assertIn("host_coop_guest_call_kamome_set_anm", apply)
        self.assertIn("g_coop_kamome_reconcile_frame_bits", apply)
        animation = (ROOT / "runtime" / "host" / "src" /
                     "coop_actor_animation.c").read_text(encoding="utf-8")
        self.assertIn("write8(context, actor + 0x2A8u", animation)
        self.assertIn("write16(context, actor + 0x2ACu", animation)
        self.assertIn("actor + 0x2ACu", animation)
        self.assertIn("actor + 0x2B0u", animation)
        self.assertIn("snapshot->kamome_joint_target_rotations[1]",
                      animation)

    def test_server_routes_open_sea_kamome_across_room_ids(self):
        server = (ROOT / "windows" / "src" / "coop_server.c").read_text(
            encoding="utf-8")
        helper = server[
            server.index("static bool scene_cache_has_actor_in_play_space("):
            server.index("// Find one duplicate identity", server.index(
                "static bool scene_cache_has_actor_in_play_space("))
        ]
        source_start = server.index("static int scene_actor_source_shard(")
        source_end = server.index(
            "// Door authorization is tied to one exact placed actor.",
            source_start)
        source = server[source_start:source_end]
        fanout = server[
            server.index("static void append_scene_actors("):
            server.index("// Caller holds g_state_lock. A world claim",
                         server.index("static void append_scene_actors("))
        ]
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.c").read_text(encoding="utf-8")
        self.assertIn("bluewake_coop_actor_snapshot_in_play_space(actor, &scene)",
                      helper)
        # Prefer a shard with a live actor, then fall back to a current
        # tombstone-only cache so open-sea KAMOME routing survives room-ID
        # differences without choosing stale state ahead of live state.
        live_pass = source.index(
            "scene_cache_has_actor_in_play_space(\n"
            "                &g_scene_actor_caches[shard], shard,\n"
            "                stage_name, room, true)")
        tombstone_fallback = source.index(
            "scene_cache_has_actor_in_play_space(\n"
            "                &g_scene_actor_caches[shard], shard,\n"
            "                stage_name, room, false)", live_pass)
        self.assertLess(live_pass, tombstone_fallback)
        self.assertEqual(source.count(
            "scene_cache_has_actor_in_play_space("), 3)
        self.assertIn(
            "bluewake_coop_actor_snapshot_in_play_space(actor, transform)",
            fanout)
        actor_scope = protocol[
            protocol.index("bool bluewake_coop_actor_snapshot_in_play_space("):
            protocol.index("bool bluewake_coop_transforms_share_stage(",
                           protocol.index(
                               "bool bluewake_coop_actor_snapshot_in_play_space("))
        ]
        self.assertIn(
            "(actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE ||",
            actor_scope)
        self.assertIn("actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE",
                      actor_scope)
        self.assertIn("bluewake_coop_transforms_share_play_space",
                      actor_scope)

    def test_server_fans_out_room_local_crabs_rats_and_placed_pigs(self):
        server = (ROOT / "windows" / "src" / "coop_server.c").read_text(
            encoding="utf-8")
        wildlife = server[
            server.index("static void append_scene_wildlife_observations("):
            server.index("static void append_scene_actors(", server.index(
                "static void append_scene_wildlife_observations("))
        ]
        fanout = server[
            server.index("static void append_scene_actors("):
            server.index("// Caller holds g_state_lock. A world claim",
                         server.index("static void append_scene_actors("))
        ]

        # Crab and rat snapshots, plus placed pigs, must survive a room frame
        # whose ordinary actors came from a different connected publisher.
        # Seagulls use their separate open-sea cross-room merge instead.
        self.assertIn("BLUEWAKE_COOP_CRAB_PROFILE", wildlife)
        self.assertIn("BLUEWAKE_COOP_RAT_PROFILE", wildlife)
        self.assertIn("const bool placed_pig", wildlife)
        self.assertIn("actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE",
                      wildlife)
        self.assertIn("actor->runtime_created == 0u", wildlife)
        self.assertIn("bluewake_coop_actor_snapshot_in_play_space(actor, transform)",
                      wildlife)
        self.assertIn("scene_has_pig_tombstone(actor)", wildlife)
        self.assertIn("frame->actors[projected].actor_id == actor->actor_id",
                      wildlife)
        self.assertIn("cache->observation_sequence[i]", wildlife)
        self.assertIn("append_scene_wildlife_observations(frame, transform, player_slot)",
                      fanout)
        self.assertIn("append_scene_placed_kamome(frame, transform, source_shard)",
                      fanout)

    def test_replica_does_not_run_local_wildlife_ai(self):
        # Keyed doors keep their retail reaction path, and only the persistent
        # SWHEAVY type-3 variant may run locally to derive visuals/collision
        # from the merged save switch. Ambient wildlife stays snapshot-driven.
        start = self.lifecycle.index(
            "bool bluewake_coop_actor_should_run_local_event_logic("
        )
        helper = self.lifecycle[start : self.lifecycle.index(
            "bool bluewake_coop_door_refresh_plan(", start
        )]
        self.assertIn("bluewake_coop_door_profile_supported(profile_name)",
                      helper)
        self.assertIn("profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE", helper)
        self.assertIn("((parameters >> 24u) & 3u) == 3u", helper)
        self.assertNotIn("BLUEWAKE_COOP_KAMOME_PROFILE", helper)

    def test_rat_behavior_and_animation_are_snapshot_projected(self):
        self.assertIn("BLUEWAKE_COOP_RAT_PROFILE 0x00C7u", self.protocol)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION 0x02u",
                      self.protocol)
        self.assertIn("rat_behavior_mode", self.protocol)
        self.assertIn("rat_behavior_substate", self.protocol)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_RAT_ANIMATION 0x08u",
                      self.protocol)
        self.assertIn("rat_animation_morph_bits", self.protocol)
        self.assertIn("rat_animation_speed_bits", self.protocol)
        self.assertIn("pointer_offset = 0x2B8u", self.animation)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION", self.main)
        self.assertIn("mem_write8(cpu, actor + 0x2BCu", self.main)
        self.assertIn("hook_id == 59u", self.main)
        self.assertIn("COOP_GUEST_CALL_WAIT_RAT_ANM_INIT", self.main)
        self.assertIn("g_coop_nz_module_id, 1u, 0x2864u", self.main)
        self.assertIn("hook d_a_nz.rel+0x2864 coop_render before 59",
                      self.options)
        # Hook sites are represented as parsed option entries rather than a
        # hard-coded address/callback tuple in the options parser.
        self.assertIn(
            'self.sites.append((where, index, "hook" if kind == "before" else "after", int(value, 0)))',
            self.options_impl)
        delete_start = self.main.index("// GZLE01 fpcBs_Delete at 0x8003C9FC")
        delete_end = self.main.index("\n    if (hook_id == 31u", delete_start)
        delete_hook = self.main[delete_start:delete_end]
        self.assertIn("host_coop_rat_animation_cache_forget(actor)",
                      delete_hook)

    def test_rat_receiver_clears_stale_local_bomb_process_reference(self):
        start = self.main.index(
            "if (authoritative_actor->profile_name ==\n"
            "                    BLUEWAKE_COOP_RAT_PROFILE &&\n"
            "                actor <= UINT32_MAX - 0x2C8u")
        end = self.main.index(
            "if (authoritative_actor->profile_name ==\n"
            "                    BLUEWAKE_COOP_CRAB_PROFILE", start)
        apply = self.main[start:end]
        self.assertIn("uint32_t local_target_process_id = UINT32_MAX", apply)
        self.assertIn(
            "BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION) != 0u &&", apply)
        self.assertIn(
            "BLUEWAKE_COOP_ACTOR_STATE_RAT_TARGET) != 0u &&", apply)
        self.assertIn("mem_write32(cpu, actor + 0x2C4u,\n"
                      "                            local_target_process_id)", apply)
        # This outer block runs for every rat snapshot, including one that
        # omits ACTION. Only a current ACTION+TARGET pair replaces sentinel.
        self.assertNotIn(
            "BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION) != 0u &&\n"
            "                actor <= UINT32_MAX - 0x2C8u", apply)

    def test_crab_animation_frame_is_allowed_and_uses_verified_morf(self):
        self.assertIn("BLUEWAKE_COOP_CRAB_PROFILE 0x00C9u", self.protocol)
        self.assertIn("actor->profile_name == BLUEWAKE_COOP_CRAB_PROFILE",
                      self.protocol_impl)
        self.assertIn("profile == BLUEWAKE_COOP_CRAB_PROFILE",
                      self.animation)
        self.assertIn("pointer_offset = 0x2B8u", self.animation)

    def test_crab_authoritative_movement_and_burrow_state_is_projected(self):
        self.assertIn("crab_movement_mode", self.protocol)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION", self.protocol)
        self.assertIn("actor + 0x2BDu", self.main)
        self.assertIn("actor + 0x2CCu", self.main)
        self.assertIn("crab_vertical_offset_bits", self.main)
        self.assertIn("host_coop_crab_animation_from_call", self.main)
        self.assertIn("host_coop_guest_call_crab_anm_init", self.main)
        self.assertIn("COOP_GUEST_CALL_WAIT_CRAB_ANM_INIT", self.main)
        self.assertIn("host_rel_alias_linked_function(module_id, 1u", self.main)
        self.assertIn("0x120u);", self.main)
        self.assertIn("cpu->gpr[6] = UINT32_MAX", self.main)
        self.assertIn("crab_animation_clip", self.protocol)
        self.assertIn("crab_timers[4]", self.protocol)
        self.assertIn("crab_target_yaw", self.protocol)
        self.assertIn("crab_turn_step", self.protocol)
        self.assertIn("actor + 0x2C2u", self.main)
        self.assertIn("actor + 0x2D2u", self.main)

    def test_kui_rope_switch_refresh_requires_canonical_latched_switch(self):
        hook = self.main[
            self.main.index("bool kui_switch_latched = false;"):
            self.main.index("const bool local_movebox_interaction =",
                            self.main.index("bool kui_switch_latched = false;"))
        ]
        self.assertIn("BLUEWAKE_COOP_KUI_PROFILE", hook)
        self.assertIn("kui_type == 2u || kui_type == 4u", hook)
        self.assertIn("switch_id == 0xFFu", hook)
        self.assertIn("host_coop_guest_address(cpu, actor + 0x308u, 2u)", hook)
        self.assertIn("host_coop_guest_address(cpu, actor + 0x2E8u, 1u)", hook)
        self.assertIn("g_coop_frame.progress.switch_stage_name", hook)
        self.assertIn("bluewake_coop_progress_switch_is_latching(", hook)
        self.assertIn("bluewake_coop_progress_switch_is_set(", hook)

        branch = self.main[
            self.main.index("const bool local_kui_latched_update ="):
            self.main.index("const u32 runtime_spawn =",
                            self.main.index(
                                "const bool local_kui_latched_update ="))
        ]
        self.assertIn("local_kui_latched_update ||", branch)
        self.assertIn("mem_write16(cpu, actor + 0x308u, 0u)", branch)
        self.assertIn("mem_write8(cpu, actor + 0x2E8u, 0u)", branch)


if __name__ == "__main__":
    unittest.main()
