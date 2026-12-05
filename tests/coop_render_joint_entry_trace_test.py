from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class CoopRenderJointEntryTraceTest(unittest.TestCase):
    def test_verified_joint_entry_hook_is_wired_to_coop_callback(self):
        options = (ROOT / "mods" / "betterww" / "options.txt").read_text(
            encoding="utf-8")
        game_options = (ROOT / "scripts" / "mods" / "game_options.py").read_text(
            encoding="utf-8")
        dispatch = (ROOT / "runtime" / "host" / "src" / "game_options.c").read_text(
            encoding="utf-8")

        self.assertIn(
            "hook 0x802F58D8 coop_render before 52", options)
        self.assertIn(
            'self.sites.append((where, index, "hook" if kind == "before" else "after", int(value, 0)))',
            game_options)
        self.assertIn("HOOK_COOP_JOINT_ENTRY = 52", dispatch)
        self.assertIn("case HOOK_COOP_JOINT_ENTRY:", dispatch)

    def test_trace_is_scoped_to_remote_model_and_read_only(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8")
        start = source.index("if (hook_id == 52u")
        end = source.index("if (hook_id == 39u", start)
        trace = source[start:end]

        self.assertIn("COOP_GUEST_J3D_SYS_MODEL", trace)
        self.assertIn("active_model != g_coop_remote_models[slot]", trace)
        self.assertIn("remote Link joint entered packet setup", trace)
        self.assertIn("visible=%u hidden=%u", trace)
        self.assertIn("mat-packets=0x%08X shape-packets=0x%08X", trace)
        self.assertIn("mesh_count < 64u", trace)
        self.assertNotIn("mem_write", trace)

    def test_local_boat_pose_trace_brackets_joint_cb0_without_writes(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8")
        helper_start = source.index("static void host_coop_trace_joint_cb0(")
        helper_end = source.index("static uint8_t host_coop_progress_read8(",
                                  helper_start)
        helper = source[helper_start:helper_end]
        self.assertIn("[coop-joint-cb0] phase=%s", helper)
        self.assertIn('"root-basis=(%08X', helper)
        self.assertIn('"joint-basis=(%08X', helper)
        self.assertIn("actor != g_coop_local_player", helper)
        self.assertNotIn("mem_write", helper)
        self.assertIn("static bool joint_cb0_trace_pending;", source)
        self.assertIn('host_coop_trace_joint_cb0(&cpu, "return",', source)
        self.assertIn("dispatch_input_pc == joint_cb0_trace_return_pc", source)
        self.assertIn("joint_cb0_trace_pending = false;", source)
        self.assertIn("joint_cb0_trace_pending = true;", source)
        self.assertIn("dispatch_input_pc == 0x80103C40u", source)
        self.assertIn("dispatch_input_r4 == 12u", source)

    def test_remote_clone_reapplies_owner_pose_after_calc_and_diff(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8")
        calc_start = source.index(
            "case COOP_GUEST_CALL_WAIT_REMOTE_CALC:")
        envelope_start = source.index(
            "case COOP_GUEST_CALL_WAIT_REMOTE_ENVELOPES:", calc_start)
        calc = source[calc_start:envelope_start]
        self.assertIn("J3DModel::calc", calc)
        self.assertIn("if (!host_coop_write_pose_matrices(cpu, model, &pose))",
                      calc)
        self.assertLess(calc.index("host_coop_write_pose_matrices"),
                        calc.index("COOP_GUEST_J3D_MODEL_CALC_ENVELOPES"))

        diff_start = source.index("case COOP_GUEST_CALL_WAIT_REMOTE_DIFF:")
        entry_start = source.index(
            "case COOP_GUEST_CALL_WAIT_REMOTE_ENTRY:", diff_start)
        diff = source[diff_start:entry_start]
        self.assertIn("host_coop_write_pose_matrices(", diff)
        self.assertIn("g_coop_remote_models[g_coop_model_slot], &pose", diff)
        self.assertLess(diff.index("host_coop_write_pose_matrices"),
                        diff.index("host_coop_show_root_shapes"))
        self.assertIn("COOP_GUEST_J3D_MODEL_ENTRY", diff)

    def test_boat_pose_trace_enables_bounded_remote_clone_stage_sampling(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8")
        start = source.index("g_coop_calc_trace_sample_pending =")
        end = source.index("return host_coop_guest_call(cpu, COOP_GUEST_J3D_MODEL_CALC",
                            start)
        gate = source[start:end]
        self.assertIn("g_coop_actor_trace_enabled || g_coop_pose_trace_enabled",
                      gate)
        self.assertIn("g_coop_calc_trace_reports[g_coop_model_slot] < 8u",
                      gate)
        self.assertIn(">= 120u", gate)

    def test_clone_trace_reports_joint_differences_and_rider_context(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8")
        start = source.index("static void host_coop_pose_joint_diff_counts(")
        end = source.index("static bool host_coop_remote_link_is_well_behind_camera(",
                           start)
        helper = source[start:end]
        self.assertIn("joint_differences_out[i] = UINT16_MAX", helper)
        self.assertIn("pose->joint_count <= 12u", helper)
        self.assertIn("const u16 joint = (u16)(10u + index)", helper)
        self.assertIn("COOP_CALC_JOINT_DIFF_AFTER_VIEWCALC", source)
        self.assertIn("j10=%u,%u,%u,%u,%u,%u,%u", source)
        self.assertIn("j11=%u,%u,%u,%u,%u,%u,%u", source)
        self.assertIn("j12=%u,%u,%u,%u,%u,%u,%u", source)
        context = source[source.index("[coop-render-calc-context]"):]
        self.assertIn("global-status0=0x%08X", context)
        self.assertIn("frame-boat-owner=%u", context)
        self.assertIn("ship-owner=%u", context)


if __name__ == "__main__":
    unittest.main()
