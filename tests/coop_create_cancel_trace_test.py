"""Ensure ship create cancellation is observable before changing spawn behavior."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class CoopCreateRequestStateTraceTest(unittest.TestCase):
    def test_state_hook_is_wired_at_request_state_helper(self):
        options = (ROOT / "mods" / "betterww" / "options.txt").read_text(
            encoding="utf-8"
        )
        game_options = (ROOT / "runtime" / "host" / "src" / "game_options.c").read_text(
            encoding="utf-8"
        )

        self.assertIn("hook 0x8003CE54 coop_render before 50", options)
        self.assertIn("hook 0x8003CE7C coop_render before 50", options)
        self.assertIn("hook 0x8003CE90 coop_render before 50", options)
        self.assertIn("hook 0x8003CEB8 coop_render before 50", options)
        self.assertIn("hook 0x8003CED0 coop_render before 50", options)
        self.assertIn("hook 0x8003D4B8 coop_render before 50", options)
        self.assertIn("hook 0x8003D4C8 coop_render before 50", options)
        self.assertIn("HOOK_COOP_CREATE_REQUEST_STATE = 50", game_options)
        self.assertIn("case HOOK_COOP_CREATE_REQUEST_STATE:", game_options)
        # The old inline (addr, index) hook tuples in scripts/mods/game_options.py
        # moved into mods/betterww/options.txt (checked above). The generic
        # parser in game_options.py parses that spec; verify the parser still
        # exposes a `hook` site kind.
        options_tool = (ROOT / "scripts" / "mods" / "game_options.py").read_text(
            encoding="utf-8"
        )
        self.assertIn('what == "hook"', options_tool)

    def test_state_trace_only_reports_tracked_ship_requests(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        start = source.index("if (hook_id == 50u && g_coop_enabled")
        end = source.index("if (hook_id == 23u &&", start)
        trace = source[start:end]

        self.assertIn("trace->request != request", trace)
        self.assertIn("trace->process_id != process_id", trace)
        self.assertIn("[coop-boat-request-state]", trace)
        self.assertNotIn("trace->active = false", trace)
        self.assertIn('cpu->lr', trace)

    def test_dispatch_trace_reports_request_phase_and_profile(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        start = source.index('"[coop-actor] create-request dispatch')
        end = source.index("++g_coop_create_request_reports", start)
        trace = source[start:end]

        # The one-field phase=%u was split into explicit creating/cancelling
        # columns, with the retail proc-name still reported from request+0x50.
        self.assertIn("creating=%u cancelling=%u", trace)
        self.assertIn("proc-name=0x%04X", trace)
        self.assertIn('request + 0x50u', trace)

    def test_ship_creation_phase_trace_tracks_exact_request(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        self.assertIn('const bool trace_ship_phase =', source)
        self.assertIn('"[coop-boat-create] phase-entry pc=', source)
        self.assertIn('mem_read16(&cpu, request + 0x50u) ==', source)
        self.assertIn("entry->process_id != process_id", source)
        self.assertIn("BLUEWAKE_COOP_SHIP_PROFILE", source)
        self.assertIn('request + 0x4Cu', source)

    def test_create_dispatch_trace_matches_pending_ship_process_ids(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        start = source.index("if (hook_id == 22u && g_coop_create_request_reports")
        end = source.index("if (hook_id == 23u &&", start)
        trace = source[start:end]

        self.assertIn("entry->profile_name == BLUEWAKE_COOP_SHIP_PROFILE", trace)
        self.assertIn("entry->process_id == actor_id", trace)
        self.assertIn("tracked_ship_request ||", trace)
        self.assertIn("captured %s create request", trace)

    def test_ship_layer_request_is_followed_through_queue_passes(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        self.assertIn("BLUEWAKE_SHIP_LAYER_REQUEST_TRACE_CAPACITY 8u", source)
        start = source.index('"[coop-boat-layer-request] request=')
        end = source.index("++ship_layer_request_reports", start)
        capture = source[start:end]
        self.assertIn("g_coop_ship_layer_request_traces", capture)
        self.assertIn(".request = request", capture)
        self.assertIn(".process_id = mem_read32(cpu, request + 0x3Cu)", capture)

        start = source.index("if (hook_id == 23u && g_coop_enabled)")
        end = source.index("if (hook_id == 29u", start)
        follow = source[start:end]
        self.assertIn("BLUEWAKE_COOP_SHIP_PROFILE", follow)
        self.assertIn("process_id != trace->process_id", follow)
        self.assertIn("layer != trace->layer", follow)
        self.assertIn("[coop-boat-request-pass] request=", follow)
        self.assertIn("cancelling=%u", follow)
        self.assertIn("queue=%08X/%08X/%u", follow)
        self.assertIn("trace->reports < 16u", follow)

    def test_request_state_probe_uses_captured_request_identity(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        start = source.index("if (hook_id == 50u && g_coop_enabled")
        end = source.index("if (hook_id == 23u &&", start)
        state = source[start:end]
        self.assertIn("trace->request != request", state)
        self.assertIn("trace->process_id != process_id", state)
        self.assertIn("[coop-boat-request-state]", state)
        self.assertNotIn("g_coop_actor_trace_enabled", state)

    def test_request_state_trace_captures_actor_load_and_handler_results(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        start = source.index("if (hook_id == 50u && g_coop_enabled")
        end = source.index("if (hook_id == 23u &&", start)
        trace = source[start:end]
        self.assertIn("cpu->pc == 0x8003CE90u", trace)
        self.assertIn("cpu->pc == 0x8003CEB8u", trace)
        self.assertIn("cpu->pc == 0x8003CED0u", trace)
        self.assertIn("cpu->pc == 0x8003CE7Cu", trace)
        self.assertIn("cpu->gpr[31]", trace)
        self.assertIn("r3=0x%08X", trace)
        self.assertIn("cancelling-before=%u", trace)
        self.assertIn("actor-load", trace)
        self.assertIn("layer-handler", trace)
        self.assertIn("cancel-set", trace)
        self.assertIn("request-cleanup", trace)

    def test_actor_manager_results_are_correlated_to_ship_requests(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        # A 0x8003D4A8 case was added ahead of the two existing addresses;
        # the block now opens with that one.
        start = source.index("if (cpu->pc == 0x8003D4A8u || cpu->pc == 0x8003D4B8u ||")
        end = source.index("if (cpu->pc == 0x8003CE7Cu", start)
        trace = source[start:end]
        self.assertIn("cpu->gpr[30]", trace)
        self.assertIn("process_object + 0x14u", trace)
        # Kinds were renamed from (creating-id-lookup / post-lookup-helper /
        # layer-check) to the retail actor-manager phases below.
        self.assertIn("delete-queue-insert", trace)
        self.assertIn("execute-list-lookup", trace)
        self.assertIn("execute-queue-removal", trace)
        self.assertIn("abort-helper", trace)
        self.assertIn("result=0x%08X", trace)
        self.assertIn("trace->request != request", trace)


if __name__ == "__main__":
    unittest.main()
