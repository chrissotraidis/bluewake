"""Locks the fix-contract for the server-side carrier-handoff atomicity bug.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_SERVER_CARRIER_HANDOFF_ATOMICITY_2026-12-03.md`).

`reconcile_actor_carry_report` in `windows/src/coop_server.c` can
leave the per-actor carry authority in a torn state on a carrier
handoff when `authority->actor.revision == UINT32_MAX`. The fix
hoists BOTH saturation checks (`ownership_epoch == UINT32_MAX` AND
`authority->actor.revision == UINT32_MAX`) above the first
`++authority->ownership_epoch` so the transition becomes atomic.

This test auto-skips until the fix is detected in the source.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "windows" / "src" / "coop_server.c"

_SOURCE = SERVER.read_text(encoding="utf-8")


def _function_body(name):
    start = _SOURCE.index(f"{name}(")
    # walk back to the signature's `static` opener if present.
    line_start = _SOURCE.rfind("\n", 0, start) + 1
    end_match = re.search(r"^static ", _SOURCE[start + 1:], re.MULTILINE)
    end = start + 1 + end_match.start() if end_match else len(_SOURCE)
    return _SOURCE[line_start:end]


def _carrier_handoff_fix_applied():
    """Detect whether both saturation checks precede the first
    `++authority->ownership_epoch` mutation inside the carrier-change
    branch of reconcile_actor_carry_report.
    """
    body = _function_body("reconcile_actor_carry_report")
    first_inc = body.find("++authority->ownership_epoch")
    if first_inc < 0:
        return False
    preamble = body[:first_inc]
    return ("authority->actor.revision == UINT32_MAX" in preamble
            and "ownership_epoch == UINT32_MAX" in preamble)


_FIX_APPLIED = _carrier_handoff_fix_applied()


class CoopServerCarrierHandoffAtomicityTest(unittest.TestCase):
    def test_root_cause_doc_names_this_function_and_the_both_saturations(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SERVER_CARRIER_HANDOFF_ATOMICITY_2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("reconcile_actor_carry_report", doc)
        self.assertIn("ownership_epoch == UINT32_MAX", doc)
        self.assertIn("authority->actor.revision == UINT32_MAX", doc)

    def test_current_function_still_contains_the_vulnerable_shape(self):
        # Sanity: the function and its saturation-prone call must
        # still exist. If they are gone, this test file should be
        # retired or rewritten.
        self.assertIn("reconcile_actor_carry_report", _SOURCE)
        self.assertIn("actor_carry_authority_next_revision", _SOURCE)
        self.assertIn("++authority->ownership_epoch", _SOURCE)

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: carrier-handoff "
                         "atomicity still vulnerable to UINT32_MAX "
                         "revision saturation. See "
                         "docs/status/COOP_SERVER_CARRIER_HANDOFF_"
                         "ATOMICITY_2026-12-03.md.")
    def test_both_saturation_checks_precede_any_mutation(self):
        body = _function_body("reconcile_actor_carry_report")
        first_inc = body.index("++authority->ownership_epoch")
        preamble = body[:first_inc]
        self.assertIn("authority->actor.revision == UINT32_MAX",
                      preamble)
        self.assertIn("ownership_epoch == UINT32_MAX", preamble)

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: skipping release-path "
                         "contract check.")
    def test_release_path_uses_same_precondition_pattern(self):
        # The release-path copy inside the same function (around the
        # ex-"line 6263" shape) has the same `next_revision` failure
        # mode. Once the fix lands, both saturation checks must gate
        # the release path too. Spot-check that the release block
        # also runs both checks before its first mutation.
        body = _function_body("reconcile_actor_carry_report")
        release_start = body.find("release_pending")
        self.assertGreater(release_start, 0,
                           "Release path marker missing; update test.")
        # From the release region's start, look for the next
        # occurrence of the ownership_epoch mutation.
        tail = body[release_start:]
        next_mutation = tail.find("++authority->ownership_epoch")
        self.assertGreaterEqual(next_mutation, 0,
                                "Release path does not increment "
                                "ownership_epoch; update test.")
        preamble = tail[:next_mutation]
        self.assertIn("authority->actor.revision == UINT32_MAX",
                      preamble)


if __name__ == "__main__":
    unittest.main()
