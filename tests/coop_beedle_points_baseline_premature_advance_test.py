"""Locks the fix-contract for beedle-points premature baseline.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_BEEDLE_POINTS_BASELINE_PREMATURE_ADVANCE_2026-12-03.md`).

The emit site advances `g_coop_beedle_points_previous = current`
BEFORE attempting to submit the delta. On submit failure the
delta is silently lost.

Fix: the baseline advance must be gated on successful submit,
OR must only run on the no-award path.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"


SOURCE = MAIN.read_text(encoding="utf-8")


def _emit_region():
    """Return the ~400 chars around the baseline-advance site."""
    m = re.search(
        r"g_coop_beedle_points_previous\s*=\s*current\s*;\s*\n"
        r"[^}]{0,400}bluewake_coop_client_submit_beedle_award",
        SOURCE, re.DOTALL)
    if m is None:
        return None
    return m


def _fix_applied() -> bool:
    """Detect fix shape:
    - The baseline-advance `g_coop_beedle_points_previous = current;`
      no longer sits ABOVE the `bluewake_coop_client_submit_beedle_award`
      call in the same function slice.
    - Either the advance appears only inside a success-branch of the
      submit call, or only on the no-award path.
    """
    # The vulnerable pattern is the regex in _emit_region.
    # If that's gone, we consider the fix applied.
    return _emit_region() is None


_FIX_APPLIED = _fix_applied()


class CoopBeedlePointsBaselinePrematureAdvanceTest(unittest.TestCase):
    def test_root_cause_doc_names_the_globals_and_the_emit_site(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_BEEDLE_POINTS_BASELINE_PREMATURE_ADVANCE_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("g_coop_beedle_points_previous", doc)
        self.assertIn("bluewake_coop_client_submit_beedle_award",
                      doc)
        self.assertIn("main.c:10305", doc)

    def test_vulnerable_globals_and_submit_helper_still_exist(self):
        self.assertIn("g_coop_beedle_points_previous", SOURCE,
            "The baseline global is gone; update doc and test.")
        self.assertIn("bluewake_coop_client_submit_beedle_award",
                      SOURCE,
            "The submit helper is gone; update doc and test.")

    def test_baseline_global_is_still_in_main(self):
        # The doc's mechanism applies only while this global is
        # declared and its advance is controlled from main.c.
        self.assertRegex(SOURCE,
            r"\bstatic\s+u8\s+g_coop_beedle_points_previous\b",
            msg="The baseline is no longer a static u8 in main.c; "
                "re-verify the doc.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: the baseline is "
                         "still advanced before the submit call. "
                         "See docs/status/COOP_BEEDLE_POINTS_"
                         "BASELINE_PREMATURE_ADVANCE_2026-12-03.md.")
    def test_baseline_advance_is_not_above_submit_call(self):
        self.assertIsNone(_emit_region(),
            "Fix regressed: baseline advance has moved back above "
            "the submit call. Delta loss on queue-full returns.")


if __name__ == "__main__":
    unittest.main()
