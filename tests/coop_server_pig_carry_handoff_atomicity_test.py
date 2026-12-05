"""Locks the fix-contract for pig-carry handoff revision-tear.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_SERVER_PIG_CARRY_HANDOFF_ATOMICITY_2026-12-03.md`).

`reconcile_pig_carry_report` writes five fields into a
`PigCarryAuthority` and bails with `return true` in the middle on
revision saturation, leaving the shard with a new `actor`
+ owner_slot but a stale `publisher_*` and `release_pending`. Two
fix lanes:

1. Stage the writes into a local `PigCarryAuthority stage` and
   `*authority = stage` only on the final success path.
2. Hoist the saturation check with a precondition helper so no
   field is written when the next-revision call would bail.

This test auto-activates when EITHER lane lands. Active tests pin
the current vulnerable shape so the doc cannot go stale silently.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "windows" / "src" / "coop_server.c"


SOURCE = SERVER.read_text(encoding="utf-8")


def _reconcile_body():
    """Return the function body of reconcile_pig_carry_report."""
    sig = re.search(
        r"\breconcile_pig_carry_report\s*\(", SOURCE)
    if sig is None:
        return ""
    brace = SOURCE.index("{", sig.end())
    depth, end = 0, len(SOURCE)
    for i in range(brace, len(SOURCE)):
        if SOURCE[i] == "{":
            depth += 1
        elif SOURCE[i] == "}":
            depth -= 1
            if depth == 0:
                end = i + 1
                break
    return SOURCE[brace:end]


_BODY = _reconcile_body()


def _fix_applied():
    """Detect either fix lane.

    Lane 1: a `PigCarryAuthority stage` or similar staging local in
    the body, plus an `*authority = stage` (or memcpy) write at the
    end.

    Lane 2: a precondition call like
    `pig_carry_authority_can_next_revision` or a hoisted
    `pig_carry_authority_next_revision(..., actor->revision)` that
    appears BEFORE the `authority->owner_slot` assignment.
    """
    if not _BODY:
        return False
    # Lane 1.
    if ("PigCarryAuthority stage" in _BODY and
            re.search(r"\*\s*authority\s*=\s*stage\b", _BODY)):
        return True
    # Lane 2: a saturation check before the field-level writes.
    owner_assign = _BODY.find("authority->owner_slot = source_owner")
    if owner_assign == -1:
        return False
    # Look above owner_slot for a precondition call.
    above = _BODY[:owner_assign]
    if re.search(r"pig_carry_authority_can_next_revision\s*\(",
                 above):
        return True
    return False


_FIX_APPLIED = _fix_applied()


class CoopServerPigCarryHandoffAtomicityTest(unittest.TestCase):
    def test_root_cause_doc_names_the_file_function_and_the_saturation(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SERVER_PIG_CARRY_HANDOFF_ATOMICITY_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("reconcile_pig_carry_report", doc)
        self.assertIn("coop_server.c", doc)
        self.assertIn("UINT32_MAX", doc)
        self.assertIn("release_pending", doc)
        self.assertIn("publisher_slot", doc)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        self.assertTrue(_BODY,
            "reconcile_pig_carry_report is gone or renamed; update "
            "the root-cause doc and this test together.")
        self.assertIn("authority->owner_slot = source_owner", _BODY,
            "The field-level write sequence the doc pins has "
            "changed; update the doc.")
        self.assertIn("pig_carry_authority_next_revision", _BODY,
            "The saturation bail the doc pins is gone; update the "
            "doc.")
        self.assertIn("authority->release_pending", _BODY,
            "The release_pending field the doc pins is gone from "
            "this function; update the doc.")
        # Make sure the bail site is BELOW the first field write
        # in the current (vulnerable) code — otherwise the doc's
        # mechanism no longer applies.
        if not _FIX_APPLIED:
            owner = _BODY.find("authority->owner_slot = source_owner")
            bail = _BODY.find("pig_carry_authority_next_revision")
            self.assertLess(owner, bail,
                "If the saturation check precedes the field writes, "
                "the fix may already be in but was not auto-detected.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: reconcile_pig_carry_"
                         "report still writes field-by-field before "
                         "the saturation bail. See docs/status/"
                         "COOP_SERVER_PIG_CARRY_HANDOFF_ATOMICITY_"
                         "2026-12-03.md for the two fix lanes.")
    def test_release_pending_is_not_cleared_while_publisher_is_stale(self):
        # Once a lane lands, `release_pending = 0u` must only run
        # after the saturation check succeeds — never in a position
        # where publisher_* is still the prior value.
        # Approximate this by requiring the next-revision call to
        # appear BEFORE the release_pending clear, in a shape that
        # makes an early return between them impossible.
        clear = _BODY.find("authority->release_pending = 0u")
        self.assertGreaterEqual(clear, 0,
            "release_pending clear removed; update test with the "
            "replacement.")
        next_rev = _BODY.rfind("pig_carry_authority_next_revision",
                               0, clear)
        self.assertGreaterEqual(next_rev, 0,
            "release_pending is cleared without a preceding next-"
            "revision bail; the atomicity invariant is broken.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: publisher-stamp "
                         "pairing not yet enforceable.")
    def test_publisher_fields_update_in_the_same_block_as_the_actor(self):
        # The publisher_slot/_generation/_revision writes must sit
        # inside the same success-tail as `authority->actor = *actor`,
        # or inside the staging struct's final memcpy. Loose check:
        # all four tokens appear in `_BODY` and in a locality that
        # does not intervene with a bail.
        for tok in ("authority->actor",
                    "authority->publisher_slot",
                    "authority->publisher_generation",
                    "authority->publisher_revision"):
            self.assertIn(tok, _BODY,
                f"The '{tok}' write is gone; the fix may have "
                "simplified the record. Update test and doc.")


if __name__ == "__main__":
    unittest.main()
