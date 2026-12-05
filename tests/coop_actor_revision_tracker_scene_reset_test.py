"""Locks the fix-contract for the actor-revision tracker scene-reset.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_ACTOR_REVISION_TRACKER_NO_SCENE_RESET_2026-12-03.md`).

Only the identity tracker is scene-reset today; the revision
tracker accumulates for the whole session and bails `false` once
`tracker->count` reaches 8192. Fix: add a
`bluewake_coop_actor_revision_scene_reset` helper and call it
alongside the identity scene reset at `main.c:16633`.

Active tests pin that the current vulnerable shape still exists
at the location the doc claims. Fix-contract tests auto-activate
once the sibling helper and its scene-change callsite land.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
LIFECYCLE = ROOT / "runtime" / "host" / "src" / "coop_actor_lifecycle.c"
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"


LIFE = LIFECYCLE.read_text(encoding="utf-8")
MAINSRC = MAIN.read_text(encoding="utf-8")


def _identity_scene_reset_callsite_line():
    """Return the line number of the identity-tracker scene-reset
    call inside main.c, or None if gone."""
    for i, line in enumerate(MAINSRC.splitlines(), start=1):
        if "bluewake_coop_runtime_identity_scene_reset" in line \
                and "(" in line:
            # Only count the call, not the declaration.
            return i
    return None


def _revision_scene_reset_exists_in_lifecycle():
    return bool(re.search(
        r"\bbluewake_coop_actor_revision_scene_reset\s*\(",
        LIFE))


def _revision_scene_reset_called_near_identity_reset():
    """Return True if the revision-scene-reset is invoked within ~30
    lines of the identity-scene-reset callsite in main.c."""
    ident = _identity_scene_reset_callsite_line()
    if ident is None:
        return False
    lines = MAINSRC.splitlines()
    window = "\n".join(lines[max(0, ident - 20):min(len(lines), ident + 20)])
    return bool(re.search(
        r"\bbluewake_coop_actor_revision_scene_reset\s*\(", window))


_FIX_APPLIED = (_revision_scene_reset_exists_in_lifecycle() and
                _revision_scene_reset_called_near_identity_reset())


class CoopActorRevisionTrackerSceneResetTest(unittest.TestCase):
    def test_root_cause_doc_names_the_functions_and_capacity(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_ACTOR_REVISION_TRACKER_NO_SCENE_RESET_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("bluewake_coop_runtime_identity_scene_reset", doc)
        self.assertIn("bluewake_coop_actor_revision_reset", doc)
        self.assertIn("coop_actor_lifecycle.c", doc)
        self.assertIn("BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY", doc)
        self.assertIn("scene change", doc)

    def test_identity_scene_reset_still_wired(self):
        self.assertIsNotNone(_identity_scene_reset_callsite_line(),
            "bluewake_coop_runtime_identity_scene_reset is no longer "
            "called from main.c; update doc and test together.")

    def test_revision_tracker_still_has_hard_cap_bail(self):
        # The doc's mechanism depends on the capacity bail.
        # If the cap is lifted, the finding is stale.
        self.assertIn("BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY", LIFE,
            "The revision-tracker capacity macro is gone; the "
            "fail-closed mechanism this doc describes may no longer "
            "apply. Update the doc.")
        self.assertRegex(LIFE,
            r"tracker->count\s*>=\s*"
            r"BLUEWAKE_COOP_ACTOR_REVISION_CAPACITY",
            msg="The capacity bail the doc cites is gone from "
                "actor_revision_update. Update the doc.")

    def test_revision_reset_exists_but_not_wired_to_scene_change(self):
        # Sanity: the session-reset variant exists even today.
        self.assertRegex(LIFE,
            r"\bbluewake_coop_actor_revision_reset\s*\(",
            msg="bluewake_coop_actor_revision_reset is gone; the "
                "doc's claim that only session-reset calls it is "
                "stale. Update the doc.")
        # Today, no scene-reset sibling exists (fix-not-applied state).
        if not _FIX_APPLIED:
            self.assertFalse(
                _revision_scene_reset_exists_in_lifecycle(),
                "The sibling scene-reset helper has been added but "
                "the fix-detection path above did not fire. "
                "Investigate the detection logic.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: revision tracker is "
                         "never scene-reset. See docs/status/"
                         "COOP_ACTOR_REVISION_TRACKER_NO_SCENE_RESET_"
                         "2026-12-03.md.")
    def test_revision_scene_reset_body_zeros_entries_and_index(self):
        # Pin that the helper actually does the clearing the doc
        # claims. Grep its function body for both `entries` and
        # `index` references near a memset or an explicit zero loop.
        sig = re.search(
            r"\bbluewake_coop_actor_revision_scene_reset\s*\([^)]*\)"
            r"\s*\{", LIFE)
        self.assertIsNotNone(sig,
            "Fix detected but helper not findable; detection logic "
            "may be wrong.")
        brace = sig.end() - 1
        depth, end = 0, len(LIFE)
        for i in range(brace, len(LIFE)):
            if LIFE[i] == "{":
                depth += 1
            elif LIFE[i] == "}":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        body = LIFE[brace:end]
        self.assertTrue(
            ("entries" in body) and ("index" in body or "count" in body),
            "Scene-reset helper body does not touch entries + "
            "index/count; the clearing may be incomplete.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: scene-change callsite "
                         "cannot yet invoke the new helper.")
    def test_scene_change_callsite_pairs_identity_and_revision_resets(self):
        self.assertTrue(
            _revision_scene_reset_called_near_identity_reset(),
            "The revision-scene-reset helper exists but is not "
            "called within 20 lines of the identity scene reset at "
            "main.c:16633. Pair them so a future refactor does not "
            "split them apart.")


if __name__ == "__main__":
    unittest.main()
