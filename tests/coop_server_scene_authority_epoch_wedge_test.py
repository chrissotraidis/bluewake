"""Locks the fix-contract for scene-authority epoch-wedge.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_SERVER_SCENE_AUTHORITY_EPOCH_WEDGE_2026-12-03.md`).

`scene_actor_authority_locked` bails on `authority->epoch ==
UINT32_MAX` without tearing down the row. Every future owner
change for that (stage_name, room) silently fails. Fix: set
`authority->valid = false;` before the saturation bail so the
next call rebuilds the row from a free index.

Active tests pin the current vulnerable shape at the fix
location. Fix-contract test auto-activates when a `valid =
false` write (or equivalent reclaim) appears before the
saturation return.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "windows" / "src" / "coop_server.c"


SOURCE = SERVER.read_text(encoding="utf-8")


def _authority_locked_body():
    sig = re.search(
        r"\bscene_actor_authority_locked\s*\(", SOURCE)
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


_BODY = _authority_locked_body()


def _fix_applied():
    """Detect whether the saturation bail now clears `valid`.

    Look for the `authority->epoch == UINT32_MAX` branch and
    confirm a `authority->valid = false` (or memset-zero,
    memcpy reset) appears before its `return false;`.
    """
    if not _BODY:
        return False
    sat = re.search(
        r"authority->epoch\s*==\s*UINT32_MAX\s*\)\s*(\{[^}]*\}|\s*)"
        r"[^;]*return\s+false",
        _BODY, re.DOTALL)
    if sat is None:
        # Branch shape has changed; conservatively say "not fixed"
        # unless the valid-clear is visible near every remaining
        # saturation bail.
        return False
    # Slice from the `UINT32_MAX` match to its `return false`.
    start = sat.start()
    end = sat.end()
    region = _BODY[start:end]
    return (
        "authority->valid = false" in region or
        "memset(authority, 0" in region or
        re.search(r"\*\s*authority\s*=\s*\(SceneActorAuthority\)\{\s*0\s*\}",
                  region) is not None
    )


_FIX_APPLIED = _fix_applied()


class CoopServerSceneAuthorityEpochWedgeTest(unittest.TestCase):
    def test_root_cause_doc_names_the_function_and_saturation(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SERVER_SCENE_AUTHORITY_EPOCH_WEDGE_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("scene_actor_authority_locked", doc)
        self.assertIn("coop_server.c", doc)
        self.assertIn("UINT32_MAX", doc)
        self.assertIn("valid", doc)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        self.assertTrue(_BODY,
            "scene_actor_authority_locked is gone or renamed; "
            "update doc and test.")
        self.assertIn("authority->epoch", _BODY,
            "The authority->epoch field is gone; update the doc.")
        self.assertIn("UINT32_MAX", _BODY,
            "The UINT32_MAX saturation check is gone; update the "
            "doc.")
        self.assertIn("authority->valid", _BODY,
            "The authority->valid field is gone; update the doc.")

    def test_dead_code_is_either_removed_or_unchanged(self):
        # The `authority->epoch == 0u` check after the saturation
        # gate is dead. Pin that it hasn't grown an inconsistent
        # sibling.
        occurrences = re.findall(
            r"authority->epoch\s*==\s*0u", _BODY)
        # Allow 0 or 1 — zero if removed as part of the fix,
        # one if left alone. Two or more is a regression.
        self.assertLessEqual(
            len(occurrences), 1,
            "Multiple `authority->epoch == 0u` checks exist; the "
            "dead-code sibling may have been duplicated. Clean up.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: saturation bail does "
                         "not clear authority->valid. See "
                         "docs/status/COOP_SERVER_SCENE_AUTHORITY_"
                         "EPOCH_WEDGE_2026-12-03.md.")
    def test_saturation_bail_clears_valid_before_return(self):
        # Once the fix lands, the UINT32_MAX branch MUST clear
        # authority->valid (or memset-zero the row) before its
        # return false;. Pins the invariant against a future
        # refactor.
        sat = re.search(
            r"authority->epoch\s*==\s*UINT32_MAX", _BODY)
        self.assertIsNotNone(sat)
        tail = _BODY[sat.start():sat.start() + 400]
        self.assertTrue(
            ("authority->valid = false" in tail) or
            ("memset(authority, 0" in tail),
            "Saturation bail still leaves authority->valid at "
            "true; fix regressed.")


if __name__ == "__main__":
    unittest.main()
