"""Source guards for snapshot-driven remote Darknut body animation."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN_C = ROOT / "runtime" / "host" / "src" / "main.c"
ANIMATION_C = ROOT / "runtime" / "host" / "src" / "coop_actor_animation.c"


def function_body(source, signature):
    """Return a C function body using brace matching from its signature."""
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]
    raise AssertionError(f"unterminated function: {signature}")


class DarknutAnimationSourceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.main = MAIN_C.read_text(encoding="utf-8")
        cls.animation = ANIMATION_C.read_text(encoding="utf-8")

    def test_darknut_publisher_and_receiver_use_existing_sampled_frame(self):
        capture = self.main.index("if (bluewake_coop_actor_animation_frame_read(")
        capture_end = self.main.index("snapshot.active = 1u;", capture)
        publisher = self.main[capture:capture_end]
        self.assertIn("snapshot.animation_frame_bits", publisher)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME", publisher)

        apply = self.main.index(
            "if (bluewake_coop_actor_animation_snapshot_should_apply("
        )
        apply_end = self.main.index("if (authoritative_actor->profile_name ==", apply)
        receiver = self.main[apply:apply_end]
        self.assertIn("bluewake_coop_actor_animation_frame_write(", receiver)
        self.assertIn("authoritative_actor->animation_frame_bits", receiver)

        policy = function_body(
            self.animation,
            "bool bluewake_coop_actor_animation_snapshot_should_apply(",
        )
        self.assertIn("Remote Darknut Execute is suppressed", policy)
        self.assertNotIn("BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION) != 0u)\n        return false", policy)

    def test_darknut_does_not_guess_retail_play_arguments_for_remote_tick(self):
        receiver_start = self.main.index(
            "if (!g_coop_simulator_mode &&\n                authoritative_actor->profile_name ==\n                    BLUEWAKE_COOP_DARKNUT_PROFILE",
            self.main.index("host_coop_darknut_snapshot_animation(")
        )
        receiver_end = self.main.index(
            "BLUEWAKE_COOP_MOBLIN_PROFILE", receiver_start
        )
        receiver = self.main[receiver_start:receiver_end]
        self.assertNotIn("host_coop_darknut_visual_update_begin(", receiver)
        self.assertIn("bluewake_coop_actor_animation_frame_write(",
                      self.main)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME", receiver)

    def test_authoritative_remote_init_seeds_the_local_replica_cache(self):
        apply_start = self.main.index(
            "g_coop_darknut_reconcile_actor = actor;",
            self.main.index("if (!g_coop_simulator_mode", 0),
        )
        apply_end = self.main.index(
            "return host_coop_guest_call_darknut_anm_init(", apply_start
        )
        apply = self.main[apply_start:apply_end]
        self.assertGreaterEqual(
            self.main.rfind("remote.actor = actor;", 0, apply_start), 0
        )
        self.assertIn("g_coop_darknut_reconcile_animation = remote;", apply)
        self.assertIn("g_coop_darknut_reconcile_component = component;", apply)

        lifecycle = function_body(
            self.main, "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)",
        )
        complete = lifecycle.index(
            "COOP_GUEST_CALL_WAIT_DARKNUT_ANM_INIT"
        )
        callback = lifecycle[complete:]
        self.assertIn("host_coop_darknut_animation_cache_store(", callback)
        self.assertIn("&g_coop_darknut_reconcile_animation", callback)
        self.assertIn("g_coop_darknut_reconcile_component", callback)
        self.assertIn("if (!failed", callback)

    def test_publisher_serializes_captured_darknut_body_clip(self):
        capture = self.main.index("snapshot.darknut_mode =")
        end = self.main.index("snapshot.active = 1u;", capture)
        body = self.main[capture:end]
        self.assertIn("host_coop_darknut_animation_cache_get(", body)
        self.assertIn("COOP_DARKNUT_ANIMATION_BODY", body)
        self.assertIn("snapshot.darknut_animation_clip = animation.clip;", body)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION", body)

    def test_animation_capture_accepts_dispatch_pc_after_entry_instruction(self):
        capture = self.main.index(
            "const bool darknut_body_anm_entry ="
        )
        end = self.main.index("const u32 actor = cpu.gpr[3];", capture)
        body = self.main[capture:end]
        for entry in (
            "g_coop_darknut_anm_init_pc",
            "g_coop_darknut_tate_anm_init_pc",
            "g_coop_darknut_yoroi_anm_init_pc",
        ):
            self.assertIn(f"cpu.pc == {entry} + 4u", body)
            self.assertIn(f"cpu.pc == {entry}", body)

    def test_combat_trace_reports_darknut_init_pc_ranges(self):
        probe = self.main.index("[coop-darknut-init-pc]")
        start = self.main.rfind("if (g_coop_combat_trace_enabled)", 0, probe)
        self.assertGreaterEqual(start, 0)
        body = self.main[start:probe]
        self.assertIn("g_coop_darknut_anm_init_pc", body)
        self.assertIn("g_coop_darknut_tate_anm_init_pc", body)
        self.assertIn("g_coop_darknut_yoroi_anm_init_pc", body)
        self.assertIn("dispatch_input_pc < starts[component]", body)
        self.assertIn("dispatch_input_pc >= ends[component]", body)
        self.assertIn("g_coop_darknut_init_pc_probe_reports[component] >= 16u", body)

    def test_combat_trace_reports_rel_input_and_output_pc(self):
        probe = self.main.index("[coop-darknut-module-pc]")
        start = self.main.rfind("if (g_coop_combat_trace_enabled", 0, probe)
        self.assertGreaterEqual(start, 0)
        body = self.main[start:probe]
        self.assertIn("dispatch_input_pc >= g_coop_darknut_text_start", body)
        self.assertIn("cpu.pc >= g_coop_darknut_text_start", body)
        self.assertIn("g_coop_darknut_text_end", body)
        self.assertIn("g_coop_darknut_module_pc_probe_reports < 32u", body)

    def test_snapshot_gate_keeps_authoritative_darknut_frames_applicable(self):
        body = function_body(
            self.animation,
            "bool bluewake_coop_actor_animation_snapshot_should_apply(",
        )
        self.assertIn("Remote Darknut Execute is suppressed", body)
        self.assertNotIn("profile == BLUEWAKE_COOP_DARKNUT_PROFILE", body)
        self.assertIn("return !(profile == BLUEWAKE_COOP_MOBLIN_PROFILE", body)


if __name__ == "__main__":
    unittest.main()
