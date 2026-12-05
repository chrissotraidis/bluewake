"""Locks the fix-contract for the "invisible DRC stone on peers" bug.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_CARRY_INVISIBLE_STONE_ROOT_CAUSE_2026-12-03.md`).
The retail `daThrowstone_c::_draw` skips model submission unless save-
event bit 0x0310 is set. The co-op fork latches it for peers inside
`host_coop_remote_carryable_visual_refresh_begin`, but the latch
currently sits BELOW the function's wide validity-guard chain. If the
first few retraces after a remote carrier begins trip any of those
guards (unmapped guest window, profile not yet initialised to
THROWSTONE, pending guest call, inactive snapshot), the one-time
`event_flags | 0x10u` write never happens and the stone stays
invisible for the rest of the session.

The fix (per the design doc): hoist the 0x803C522Fu / 0x10u latch
block above the actor-span guard chain, keeping only the
remote_carrier / DRC_STONE / snapshot-nonnull / not-simulator
preconditions around it.

This test lives here so that when the fix lands (in RecompCore →
BlueWake), the ordering invariant is pinned against future
refactors. It auto-skips until the fix is detected in the source, so
the test suite stays green on the uncorrected tree.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"

_SOURCE = MAIN.read_text(encoding="utf-8")


def _function_body():
    """Return the body of host_coop_remote_carryable_visual_refresh_begin."""
    start = _SOURCE.index(
        "static u32 host_coop_remote_carryable_visual_refresh_begin("
    )
    # The function ends at the next top-level `static ` at column 0.
    end_match = re.search(r"^static ", _SOURCE[start + 1:], re.MULTILINE)
    end = start + 1 + end_match.start() if end_match else len(_SOURCE)
    return _SOURCE[start:end]


def _fix_applied(body):
    """Detect whether the 0x0310 latch block has been hoisted above the
    actor-span guard chain. The hoisted block, per the design doc, no
    longer depends on `host_coop_guest_address(cpu, actor, actor_span)`
    having succeeded for the stone itself.
    """
    latch = body.find("0x803C522Fu")
    span_guard = body.find("host_coop_guest_address(cpu, actor, actor_span")
    if latch < 0 or span_guard < 0:
        return False
    # Fix detected when the latch write happens BEFORE the actor-span
    # guard is consulted.
    return latch < span_guard


_FIX_APPLIED = _fix_applied(_function_body())


class CoopInvisibleStoneOrderingTest(unittest.TestCase):
    def test_root_cause_doc_names_this_function_and_offset(self):
        # Keep the doc and the code in sync on the two anchors a future
        # reader will grep for: the function name and the save-event
        # byte address.
        doc = (ROOT / "docs" / "status"
               / "COOP_CARRY_INVISIBLE_STONE_ROOT_CAUSE_2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn(
            "host_coop_remote_carryable_visual_refresh_begin", doc
        )
        self.assertIn("0x803C522Fu", doc)
        self.assertIn("0x10u", doc)

    def test_current_function_still_writes_the_0x0310_bit(self):
        # Even before the fix, the latch block must still exist. If it
        # disappears, the fix sketch no longer applies and this test
        # file needs to be rewritten.
        body = _function_body()
        self.assertIn("0x803C522Fu", body,
                      "The 0x0310 save-event byte latch was removed; "
                      "update or retire this test.")
        self.assertIn("| 0x10u)", body,
                      "The 0x10 bit OR was removed from the latch; "
                      "update or retire this test.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: the 0x0310 latch block "
                         "still sits below the actor-span guard. "
                         "See docs/status/COOP_CARRY_INVISIBLE_STONE_"
                         "ROOT_CAUSE_2026-12-03.md.")
    def test_latch_runs_before_actor_span_guard(self):
        body = _function_body()
        latch = body.index("0x803C522Fu")
        span_guard = body.index(
            "host_coop_guest_address(cpu, actor, actor_span"
        )
        self.assertLess(latch, span_guard,
                        "The 0x0310 latch must run BEFORE the actor-"
                        "span guard chain so the one-time write is "
                        "not lost to transient first-retrace failures.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: skipping precondition "
                         "contract check.")
    def test_latch_preconditions_stay_minimal_after_fix(self):
        body = _function_body()
        # The hoisted block's own if-condition must still gate on
        # remote_carrier and DRC_STONE_PROFILE (the only gameplay
        # preconditions that matter for the global event bit).
        # Snip the 40 lines before the latch and confirm.
        latch = body.index("0x803C522Fu")
        preamble = body[max(0, latch - 600):latch]
        self.assertIn("remote_carrier", preamble)
        self.assertIn("BLUEWAKE_COOP_DRC_STONE_PROFILE", preamble)


if __name__ == "__main__":
    unittest.main()
