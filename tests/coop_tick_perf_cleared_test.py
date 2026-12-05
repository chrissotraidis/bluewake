"""Drift-pin the tick-perf instrumentation discipline.

Captured 2026-12-04 from an audit documented in
``docs/status/COOP_TICK_PERF_CLEARED_2026-12-04.md``.

The profiler is static-inline per-translation-unit and opt-in via the
``BLUEWAKE_COOP_PROFILE_TICK`` env var. The pins here hold the window
state's per-TU isolation, the overflow-safe QPC divmod on Windows, the
reversed-clock saturation, the window-boundary reset shape, and the
divide-by-zero guard in the summary print. A regression on any of these
reintroduces either silent counter corruption or a divide-by-zero NaN
in the output stream.
"""

from __future__ import annotations

import os
import re
import unittest


_HDR = os.path.abspath(os.path.join(
    os.path.dirname(__file__), "..",
    "runtime", "host", "src", "coop_tick_perf.h"))


def _read() -> str:
    with open(_HDR, "r", encoding="utf-8") as fh:
        return fh.read()


class TickPerfClearedDriftTest(unittest.TestCase):
    """Pin the tick-perf window and clock invariants."""

    def test_opt_in_env_var_name(self) -> None:
        hdr = _read()
        self.assertIn("BLUEWAKE_COOP_PROFILE_TICK", hdr,
            "opt-in env var renamed; existing runbooks reference "
            "BLUEWAKE_COOP_PROFILE_TICK=1")

    def test_window_state_is_static_per_tu(self) -> None:
        hdr = _read()
        # Per-TU `static` is load-bearing: a future refactor that moves
        # the macro to a shared .c file would silently merge windows
        # from different hot paths and distort total_max_us.
        self.assertTrue(
            re.search(
                r"static BwCoopTickPerfWindow g_bw_coop_tick_perf_window",
                hdr),
            "g_bw_coop_tick_perf_window lost its `static` scoping")
        self.assertTrue(
            re.search(
                r"static int g_bw_coop_tick_perf_enabled",
                hdr),
            "g_bw_coop_tick_perf_enabled lost its `static` scoping")

    def test_qpc_divmod_shape(self) -> None:
        hdr = _read()
        # Overflow-safe form: (tick/freq) * 1e9 + ((tick%freq) * 1e9)/freq.
        # Naive `(tick * 1e9) / freq` overflows ~58y from boot on 10 MHz QPC.
        self.assertIn(
            "(tick_value / frequency_value) * 1000000000ull +", hdr,
            "Windows QPC conversion dropped the divmod form; overflow-safety "
            "lost")
        self.assertIn(
            "((tick_value % frequency_value) * 1000000000ull) / frequency_value",
            hdr,
            "Windows QPC conversion dropped the modulo remainder term; "
            "sub-second precision lost")

    def test_qpf_zero_falls_back_to_tickcount(self) -> None:
        hdr = _read()
        self.assertIn(
            "return (uint64_t)GetTickCount64() * 1000000u;", hdr,
            "QPF-zero fallback path to GetTickCount64 dropped")

    def test_start_ns_zero_is_skip_sentinel(self) -> None:
        hdr = _read()
        self.assertTrue(
            re.search(
                r"if \(start_ns == 0u \|\| !bw_coop_tick_perf_enabled\(\)\)\s*\n"
                r"\s*return;",
                hdr),
            "end() lost the `start_ns == 0u` skip sentinel; disabled or "
            "clock-failed samples may now corrupt the window")

    def test_reversed_clock_saturates(self) -> None:
        hdr = _read()
        self.assertIn(
            "end_ns > start_ns ? end_ns - start_ns : 0u", hdr,
            "elapsed-ns no longer saturates at 0 on a reversed monotonic "
            "clock; total_wall_ns_max can be corrupted by one misread")

    def test_window_boundary_shape(self) -> None:
        hdr = _read()
        # Sub-1s windows return without emitting.
        self.assertIn(
            "if (end_ns - w->window_start_ns < 1000000000ull)", hdr,
            "1-second window boundary check shape changed")
        # Window reset must memset then re-seed with end_ns, not
        # window_start_ns + 1e9 — otherwise a slow summary skews the
        # next window.
        self.assertTrue(
            re.search(
                r"memset\(w, 0, sizeof\(\*w\)\);\s*\n"
                r"\s*w->window_start_ns = end_ns;",
                hdr),
            "window reset shape changed; a slow print may now skew the "
            "next window's start timestamp")

    def test_calls_d_guards_divide_by_zero(self) -> None:
        hdr = _read()
        # calls_d = calls != 0 ? calls : 1.0 — a clock-jump with zero
        # calls would otherwise print NaN for total_avg_us.
        self.assertIn(
            "w->calls != 0u ? (double)w->calls : 1.0", hdr,
            "calls_d divide-by-zero guard dropped; summary can now print "
            "NaN for total_avg_us on a 1-second clock jump with no samples")

    def test_label_defaults_to_slot(self) -> None:
        hdr = _read()
        self.assertIn('BLUEWAKE_COOP_TICK_PERF_LABEL "slot"', hdr,
            "default telemetry label changed; downstream log parsers "
            "may not catch the new string")

    def test_three_state_env_cache(self) -> None:
        hdr = _read()
        # The -1 unqueried / 0 off / 1 on cache state must survive;
        # otherwise every call pays for a getenv.
        self.assertIn("g_bw_coop_tick_perf_enabled = -1;", hdr,
            "3-state env-var cache initial sentinel dropped")
        self.assertTrue(
            re.search(
                r"g_bw_coop_tick_perf_enabled =\s*\n"
                r"\s*\(setting != NULL && strcmp\(setting, \"1\"\) == 0\)"
                r" \? 1 : 0;",
                hdr),
            "3-state env-var cache resolution shape changed")


if __name__ == "__main__":
    unittest.main()
