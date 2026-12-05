"""Source-pattern contract between the FPS diagnostic runbook and the
three profilers it subtracts.

Added 2026-12-03 after an arithmetic bug in the runbook was traced to a
misread of one profiler's window size. The runbook parses specific
field tokens from `[coop-tick-perf]`, `[coop-exchange-perf]`, and
`[coop-actor-index-perf]` log lines. If any of those tokens are
renamed, the next gameplay session's logs cannot be subtracted, and
the diagnostic flow breaks silently.

This test pins the tokens that the runbook formulas depend on, and the
window-size constants whose interpretation feeds the runbook's
normalisation note.
"""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
RUNBOOK = (ROOT / "docs" / "status"
           / "COOP_FPS_AND_CARRY_DIAGNOSTIC_RUNBOOK_2026-12-02.md")
TICK_PERF_HEADER = ROOT / "runtime" / "host" / "src" / "coop_tick_perf.h"
CLIENT = ROOT / "runtime" / "host" / "src" / "coop_client.c"
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"


class CoopFpsDiagnosticContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.runbook = RUNBOOK.read_text(encoding="utf-8")
        cls.tick_perf = TICK_PERF_HEADER.read_text(encoding="utf-8")
        cls.client = CLIENT.read_text(encoding="utf-8")
        cls.main = MAIN.read_text(encoding="utf-8")

    def test_tick_perf_fields_the_runbook_subtracts_still_exist(self):
        # Only the fields the runbook's arithmetic reads must be in both
        # places. `window_wall_ms` is emitted for operator reference but
        # is not part of the formula, so the runbook does not reference it.
        for field in ("total_avg_us",):
            self.assertIn(field, self.tick_perf,
                          f"tick-perf header no longer emits {field!r}")
            self.assertIn(field, self.runbook,
                          f"runbook no longer references {field!r}")
        # The emit side must still include window_wall_ms so an operator
        # can tell which per-second window a line belongs to.
        self.assertIn("window_wall_ms", self.tick_perf)

    def test_exchange_perf_fields_the_runbook_subtracts_still_exist(self):
        for field in ("lock_avg_us", "frame_copy_avg_us",
                      "cache_copy_avg_us"):
            self.assertIn(field, self.client,
                          f"exchange-perf no longer emits {field!r}")
            self.assertIn(field, self.runbook,
                          f"runbook no longer references {field!r}")

    def test_actor_index_perf_field_the_runbook_subtracts_still_exists(self):
        self.assertIn("avg_wall_us", self.main)
        self.assertIn("[coop-actor-index-perf]", self.main)
        self.assertIn("actor_index_avg_wall_us", self.runbook)

    def test_tick_and_exchange_profiles_share_one_second_window(self):
        # The runbook's "closest-triplet" rule assumes tick and exchange
        # roll at the same cadence. If either changes to 5 s, the rule
        # stops being valid; this test flags that at CI time.
        self.assertIn("1000000000ull", self.tick_perf)
        self.assertIn("1000000000u", self.client)

    def test_actor_index_profile_rolls_over_a_five_second_window(self):
        # The runbook's note that per-call µs are directly comparable
        # even with different window sizes depends on this constant
        # still being 5 s.
        self.assertIn("5000000000ull", self.main)

    def test_runbook_arithmetic_subtracts_each_component_once(self):
        # The corrected formula:
        #   frame_apply_avg_us = total_avg_us
        #                       - (frame_copy_avg_us + cache_copy_avg_us
        #                          + lock_avg_us)
        #                       - actor_index_avg_wall_us
        # Each subtracted field appears once in the formula; pin that.
        formula_start = self.runbook.index("frame_apply_avg_us = total_avg_us")
        formula_end = self.runbook.index("```", formula_start)
        formula = self.runbook[formula_start:formula_end]
        for field in ("frame_copy_avg_us", "cache_copy_avg_us",
                      "lock_avg_us", "actor_index_avg_wall_us"):
            self.assertEqual(formula.count(field), 1,
                             f"runbook formula subtracts {field!r} "
                             f"a different number of times than once")
        # No bogus "/ 5" slips back in.
        self.assertNotIn("/ 5", formula)

    def test_no_doc_references_the_pre_rename_actor_index_env_var(self):
        # The 2026-12-03 rename fix hit the launcher and runbook but
        # missed two docs in the first pass. This test pins that every
        # operator-facing doc under docs/status/ uses the C-source name
        # for the actor-index profile env var. The 12-02 handoff doc
        # keeps the old name ONLY inside a historical "bug catch" bullet;
        # anywhere else, the old name is a silent diagnostic break.
        status_dir = ROOT / "docs" / "status"
        for path in sorted(status_dir.glob("*.md")):
            text = path.read_text(encoding="utf-8")
            # The historical mention in the handoff doc names the bug
            # alongside the correct name on the next line, so it is a
            # legitimate pre-rename string. Allow at most one such
            # mention per file, and only when the correct name also
            # appears in the same file.
            legacy_count = text.count("BLUEWAKE_COOP_ACTOR_INDEX_PROFILE")
            if legacy_count == 0:
                continue
            self.assertLessEqual(legacy_count, 1,
                                 f"{path.name}: has {legacy_count} "
                                 f"references to the pre-rename env var; "
                                 f"at most one (historical) is allowed")
            self.assertIn("BLUEWAKE_COOP_PROFILE_ACTOR_INDEX", text,
                          f"{path.name}: references pre-rename env var "
                          f"but not the current one")

    def test_profile_env_vars_the_launcher_sets_still_gate_these_profiles(self):
        # PLAYER_PROFILE_ALL.bat sets these three vars; if a rename
        # drops one of them from the C sources, the launcher stops
        # working silently.
        self.assertIn('"BLUEWAKE_COOP_PROFILE_TICK"', self.tick_perf)
        self.assertIn('"BLUEWAKE_COOP_PROFILE_EXCHANGE"', self.client)
        self.assertIn('"BLUEWAKE_COOP_PROFILE_ACTOR_INDEX"', self.main)
        launcher = (ROOT / "scripts" / "windows" / "coop"
                    / "PLAYER_PROFILE_ALL.bat").read_text(encoding="utf-8")
        for var in ("BLUEWAKE_COOP_PROFILE_TICK",
                    "BLUEWAKE_COOP_PROFILE_EXCHANGE",
                    "BLUEWAKE_COOP_PROFILE_ACTOR_INDEX"):
            self.assertIn(var, launcher,
                          f"PLAYER_PROFILE_ALL.bat no longer sets {var}")


if __name__ == "__main__":
    unittest.main()
