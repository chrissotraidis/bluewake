"""Source-level regression for remote boat model isolation."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"
VISUAL_C = ROOT / "runtime" / "host" / "src" / "coop_ship_visual.c"


class ShipVisualIsolationSourceTest(unittest.TestCase):
    def test_remote_ship_models_are_checked_before_any_model_calculation(self):
        source = MAIN.read_text(encoding="utf-8")
        start = source.index(
            "static u32 host_coop_remote_ship_visual_begin("
        )
        end = source.index(
            "static u32 host_coop_remote_ship_collision_start(", start
        )
        visual = source[start:end]
        guard = visual.index("bluewake_coop_ship_visual_models_are_isolated(")
        first_calc = visual.index("host_coop_remote_ship_set_base_matrix(")
        self.assertLess(guard, first_calc)
        self.assertIn("memcpy(protected_models, g_coop_remote_models", visual)
        self.assertIn("g_coop_local_ship_actor", visual)
        self.assertIn("local_link + 0x32Cu", visual)
        self.assertIn(
            "protected_models[BLUEWAKE_COOP_PLAYERS + 2u]", visual
        )
        self.assertIn("protected_models,", visual[guard:])
        self.assertIn("return 0u;", visual[guard:])
        range_guard = visual.index(
            "bluewake_coop_ship_visual_ranges_are_isolated("
        )
        self.assertLess(range_guard, first_calc)
        self.assertIn("host_coop_ship_visual_matrix_range", visual)

    def test_body_joint_four_is_bounded_by_the_model_matrix_allocation(self):
        source = MAIN.read_text(encoding="utf-8")
        start = source.index(
            "if (g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_REMOTE_SHIP_BODY_CALC)"
        )
        end = source.index(
            "if (g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_REMOTE_SHIP_HEAD_CALC)", start
        )
        body_return = source[start:end]
        range_at = body_return.index("host_coop_ship_visual_matrix_range(")
        joint_guard_at = body_return.index(
            "bluewake_coop_ship_visual_range_contains_joint("
        )
        copy_at = body_return.index("mem_write32(cpu, head_model + 0x24u")
        head_calc_at = body_return.index("COOP_GUEST_MCA_MORF_CALC")
        self.assertLess(range_at, joint_guard_at)
        self.assertLess(joint_guard_at, copy_at)
        self.assertLess(copy_at, head_calc_at)
        self.assertIn("4u", body_return[joint_guard_at:copy_at])

    def test_matrix_range_resolver_uses_model_joint_count_and_storage_pointer(self):
        source = MAIN.read_text(encoding="utf-8")
        start = source.index(
            "static bool host_coop_ship_visual_matrix_range("
        )
        end = source.index(
            "static void host_coop_ship_trace_joint_meshes(", start
        )
        resolver = source[start:end]
        self.assertIn("model + 0x8Cu", resolver)
        self.assertIn("model_data + 0x28u", resolver)
        self.assertIn("joint_count * 0x30u", resolver)

    def test_isolation_rejects_aliases_but_ignores_empty_slots(self):
        source = VISUAL_C.read_text(encoding="utf-8")
        self.assertIn("body_model == head_model", source)
        self.assertIn("body_model == protected_model", source)
        self.assertIn("head_model == protected_model", source)
        self.assertIn("protected_model != 0u", source)

    def test_remote_boat_trace_captures_auxiliary_salvage_models(self):
        source = MAIN.read_text(encoding="utf-8")
        start = source.index(
            "static void host_coop_ship_draw_submission_finish(CPUState* cpu)"
        )
        end = source.index(
            "static void host_coop_ship_draw_submission_begin(", start
        )
        trace = source[start:end]
        self.assertIn("g_coop_actor_trace_enabled && cpu != NULL", trace)
        for offset in ("0x300u", "0x304u", "0x308u"):
            self.assertIn("g_coop_ship_draw_actor + " + offset, trace)
        self.assertIn("cannon_matrices", trace)
        self.assertIn("salvage_matrices", trace)
        self.assertIn("auxiliary_link_matrices", trace)
        self.assertIn("[coop-boat-render] auxiliary models", trace)
        self.assertIn('"remote-ship", "aux-link"', trace)
        self.assertIn('"aux-link",\n                auxiliary_link_model', trace)

    def test_remote_boat_trace_samples_evaluated_joint_pose_at_model_entry(self):
        source = MAIN.read_text(encoding="utf-8")
        start = source.index(
            "static void host_coop_ship_trace_joint_pose("
        )
        end = source.index(
            "static void host_coop_ship_draw_submission_finish(", start
        )
        trace = source[start:end]
        self.assertIn("!g_coop_actor_trace_enabled && !g_coop_draw_trace_enabled", trace)
        self.assertIn("host_coop_ship_visual_matrix_range(cpu, model, &range)", trace)
        self.assertIn("range.size / 0x30u", trace)
        self.assertIn("farthest-joint=%u delta=%.1f", trace)
        self.assertIn("reports[trace_slot] >= 8u", trace)
        self.assertIn("g_host_retrace_count + 120u", trace)
        self.assertIn("last_seen_retrace[trace_slot] + 300u", trace)
        self.assertIn("traced_actors[trace_slot] = actor", trace)

        entry_start = source.index(
            "static void host_coop_ship_draw_model_entry(CPUState* cpu)"
        )
        entry_end = source.index(
            "static bool host_coop_remote_ship_set_base_matrix(", entry_start
        )
        entry = source[entry_start:entry_end]
        self.assertIn("host_coop_ship_trace_joint_pose(", entry)

    def test_local_rider_binds_assigned_ship_through_link_model_draw(self):
        source = MAIN.read_text(encoding="utf-8")
        hook_start = source.index("if (hook_id == 24u) {")
        hook_end = source.index("if (hook_id == 19u && g_coop_phase2_trace_active", hook_start)
        draw_entry = source[hook_start:hook_end]
        self.assertIn("host_coop_restore_link_ship_draw_binding(cpu);", draw_entry)
        self.assertIn("draw_actor == local_player", draw_entry)
        self.assertIn("host_coop_begin_link_ship_draw_binding(", draw_entry)

        binding_start = source.index(
            "static void host_coop_begin_link_ship_draw_binding("
        )
        binding_end = source.index(
            "static HostCoopShipBindingEndResult host_coop_end_link_ship_binding(",
            binding_start,
        )
        draw_binding = source[binding_start:binding_end]
        self.assertIn("reported_owner =", draw_binding)
        self.assertIn("owner_override", draw_binding)
        self.assertIn("g_coop_local_boat_owner_override", draw_binding)
        self.assertIn("g_coop_simulator_boat_owner_override", draw_binding)
        self.assertIn("BLUEWAKE_COOP_SHIP_PROFILE", draw_binding)
        self.assertIn("target_actor, owner_player", draw_binding)

        post_start = source.index("static u32 host_coop_draw_post(CPUState* cpu)")
        post = source[post_start:post_start + 900]
        self.assertIn("host_coop_restore_link_ship_draw_binding(cpu);", post)
        self.assertLess(
            post.index("host_coop_restore_link_ship_draw_binding(cpu);"),
            post.index("if (!g_coop_enabled"),
        )
        self.assertIn("returned_draw_actor == g_coop_local_player", post)
        self.assertIn(
            'if (returned_local_link)\n'
            '        host_coop_trace_link_draw_pose(cpu, "draw-return-bound");',
            post,
        )

    def test_draw_binding_uses_separate_tracker_and_restores_saved_singleton(self):
        source = MAIN.read_text(encoding="utf-8")
        start = source.index(
            "static bool host_coop_begin_link_ship_binding_with_tracker("
        )
        end = source.index(
            "static HostCoopShipBindingEndResult host_coop_end_link_ship_binding(",
            start,
        )
        binding = source[start:end]
        self.assertIn("BlueWakeCoopShipBindingTracker* tracker", binding)
        self.assertIn("&g_coop_ship_binding_tracker);", binding)
        self.assertIn("&g_coop_ship_draw_binding_tracker", binding)
        self.assertIn("BLUEWAKE_GUEST_SHIP_ACTOR, saved_singleton", binding)
        self.assertIn("bluewake_coop_ship_binding_end(", binding)
        self.assertIn("BLUEWAKE_GUEST_SHIP_ACTOR, saved_singleton", binding)


if __name__ == "__main__":
    unittest.main()
