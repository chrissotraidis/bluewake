"""Source pattern test for the coop tick-perf instrumentation.

Added 2026-12-02 to localise where two-client FPS time is spent. The
existing BLUEWAKE_COOP_PROFILE_EXCHANGE profile covers the network
exchange sub-stage and BLUEWAKE_COOP_ACTOR_INDEX_PROFILE covers the
actor-index rebuild. This test guards the third profiler that wraps the
whole host coop tick (host_coop_sample_impl) so (total) minus (exchange)
minus (actor_index) names the frame-apply path.

The instrumentation must stay opt-in, must sit AFTER the two early
no-op returns in host_coop_sample_impl so idle retraces are not timed,
and must use the cleanup attribute so no return path can forget to
close the scope.
"""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"
HEADER = ROOT / "runtime" / "host" / "src" / "coop_tick_perf.h"
IMPL = ROOT / "runtime" / "host" / "src" / "coop_tick_perf.c"
HOST_CMAKE = ROOT / "runtime" / "host" / "CMakeLists.txt"


class CoopTickPerfSourceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.main = MAIN.read_text(encoding="utf-8")
        cls.header = HEADER.read_text(encoding="utf-8")
        cls.impl = IMPL.read_text(encoding="utf-8")
        cls.cmake = HOST_CMAKE.read_text(encoding="utf-8")

    def test_header_is_opt_in_via_env(self):
        self.assertIn('"BLUEWAKE_COOP_PROFILE_TICK"', self.header)
        self.assertIn("g_bw_coop_tick_perf_enabled", self.header)
        self.assertIn('fprintf(stderr,\n'
                      '                    "[coop-tick-perf] opt-in '
                      'total-tick timing enabled\\n");',
                      self.header)

    def test_header_reports_per_second_rolling_window(self):
        self.assertIn("1000000000ull", self.header)
        # The slot/shard label is a macro so a server translation unit can
        # override it; the format string is split across token-paste to pick
        # up BLUEWAKE_COOP_TICK_PERF_LABEL.
        self.assertIn('"[coop-tick-perf] "', self.header)
        self.assertIn('BLUEWAKE_COOP_TICK_PERF_LABEL', self.header)
        self.assertIn('"=%u calls=%llu "', self.header)
        self.assertIn('"total_avg_us=%.2f total_max_us=%.2f "',
                      self.header)
        self.assertIn('"window_wall_ms=%.3f\\n"', self.header)

    def test_header_allows_server_to_override_slot_fn_and_label(self):
        # Server translation units don't link coop_client.c, so the header
        # exposes override macros rather than hard-coding bluewake_coop_client_slot.
        self.assertIn("#ifndef BLUEWAKE_COOP_TICK_PERF_SLOT_FN", self.header)
        self.assertIn("#ifndef BLUEWAKE_COOP_TICK_PERF_LABEL", self.header)
        self.assertIn('#  define BLUEWAKE_COOP_TICK_PERF_LABEL "slot"',
                      self.header)

    def test_header_uses_cleanup_attribute_for_scope_guard(self):
        self.assertIn(
            "#if defined(__clang__) || defined(__GNUC__)",
            self.header,
        )
        self.assertIn("__attribute__((cleanup(bw_coop_tick_perf_cleanup)))",
                      self.header)
        # Preprocessor-indented under a feature-test #if, hence the extra
        # whitespace after `#`.
        self.assertIn("#  define COOP_TICK_PERF_SCOPE()", self.header)

    def test_header_clock_matches_client_now_ns_shape(self):
        # Mirrors the pattern in coop_client.c's client_now_ns so timestamps
        # are comparable across the exchange and tick profilers.
        self.assertIn("QueryPerformanceCounter(&ticks)", self.header)
        self.assertIn("QueryPerformanceFrequency(&frequency)", self.header)
        self.assertIn("clock_gettime(CLOCK_MONOTONIC", self.header)

    def test_impl_is_a_stub_because_header_is_static_inline(self):
        # Refactored 2026-12-02: made the whole module header-only so a
        # server translation unit (which doesn't link coop_client.c) can
        # include the header and get its own per-TU window state. The .c
        # file stays as a compilable stub so the host CMake source list
        # does not need to change.
        self.assertIn('#include "coop_tick_perf.h"', self.impl)
        self.assertNotIn("static inline", self.impl)
        # No function or global definitions in the .c file.
        self.assertNotRegex(self.impl, r"^\s*(?:bool|void|uint\w*)\s+\w+\(")
        self.assertNotIn("g_bw_coop_tick_perf_enabled = -1", self.impl)

    def test_header_owns_the_two_mutable_globals_as_static_storage(self):
        # Header-only: each translation unit that includes the header gets
        # its own copy. Host and server are different processes, so there
        # is nothing to share.
        self.assertIn("static int g_bw_coop_tick_perf_enabled = -1;",
                      self.header)
        self.assertIn(
            "static BwCoopTickPerfWindow g_bw_coop_tick_perf_window = {0};",
            self.header,
        )

    def test_cmake_registers_the_implementation_file(self):
        self.assertIn("src/coop_tick_perf.c", self.cmake)

    def test_main_includes_tick_perf_header_with_other_coop_includes(self):
        include_block = self.main[
            self.main.index('#include "coop_actor_input.h"'):
            self.main.index('#include "rel_scratch_allocator.h"')
        ]
        self.assertIn('#include "coop_tick_perf.h"', include_block)

    def test_scope_guard_is_inside_host_coop_sample_impl_after_early_returns(self):
        func_start = self.main.index(
            "static bool host_coop_sample_impl(CPUState* cpu, u64 host_retrace,"
        )
        # The two no-op early returns must stay before the scope guard; the
        # tick timer only measures retraces that actually run co-op work.
        early_returns_end = self.main.index(
            "if (g_coop_have_frame && g_coop_host_retrace == host_retrace)\n"
            "        return true;",
            func_start,
        )
        scope_site = self.main.index("COOP_TICK_PERF_SCOPE();", early_returns_end)
        # And the scope must still be inside the function (before transform()).
        transform_call = self.main.index(
            "BlueWakeCoopTransform transform = host_coop_transform(cpu);",
            scope_site,
        )
        self.assertLess(scope_site, transform_call)
        self.assertLess(early_returns_end, scope_site)

    def test_scope_guard_is_only_used_in_this_function(self):
        # Keep the surface area of the first integration minimal: one call
        # site, not scattered through main.c.
        self.assertEqual(self.main.count("COOP_TICK_PERF_SCOPE();"), 1)


if __name__ == "__main__":
    unittest.main()
