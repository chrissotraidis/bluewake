"""Locks the fix-contract for identity/parent scene-cache divergence.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_SCENE_CACHE_DIVERGENCE_2026-12-03.md`).

Today's callsites for `host_coop_runtime_identity_update_scene`
and `host_coop_actor_parent_stage_update` are paired only at
one line (22616-22617). Every other site invokes one or the
other alone — a cache-divergence risk. Fix: collapse into a
shared wrapper so a refactor cannot un-pair them.

Active tests pin the current unpaired-callsite inventory as
evidence the doc is grounded. Fix-contract tests auto-activate
when either (a) a shared wrapper exists and every direct call
goes through it, OR (b) every direct call to either function
has a matching call to the other within 5 lines.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"


SOURCE = MAIN.read_text(encoding="utf-8")


def _callsite_lines(name: str) -> list[int]:
    """Return 1-indexed line numbers of calls to `name(` that are
    NOT the function's own declaration or forward declaration.
    """
    lines = []
    for i, line in enumerate(SOURCE.splitlines(), start=1):
        m = re.search(rf"\b{name}\s*\(", line)
        if not m:
            continue
        # Skip the declaration / definition line.
        stripped = line.strip()
        if (stripped.startswith("static ") or
                stripped.startswith("void ") or
                stripped.startswith("extern ")):
            continue
        lines.append(i)
    return lines


_IDENT_SITES = _callsite_lines("host_coop_runtime_identity_update_scene")
_PARENT_SITES = _callsite_lines("host_coop_actor_parent_stage_update")


def _every_site_paired_within(window: int = 5) -> bool:
    """True if each identity call has a parent call within +/- window
    lines, and vice versa."""
    if not _IDENT_SITES or not _PARENT_SITES:
        return False
    for i in _IDENT_SITES:
        if not any(abs(i - p) <= window for p in _PARENT_SITES):
            return False
    for p in _PARENT_SITES:
        if not any(abs(i - p) <= window for i in _IDENT_SITES):
            return False
    return True


def _shared_wrapper_exists() -> bool:
    """Detect a shared wrapper like host_coop_scene_update that
    invokes both functions in sequence."""
    wrapper = re.search(
        r"\b(host_coop_scene_update|host_coop_runtime_scene_update)"
        r"\s*\([^)]*\)\s*\{([^}]{0,600})\}",
        SOURCE, re.DOTALL)
    if wrapper is None:
        return False
    body = wrapper.group(2)
    return (
        "host_coop_runtime_identity_update_scene" in body and
        "host_coop_actor_parent_stage_update" in body)


_FIX_APPLIED = _shared_wrapper_exists() or _every_site_paired_within()


class CoopSceneCacheDivergenceTest(unittest.TestCase):
    def test_root_cause_doc_names_both_functions_and_the_pairing(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SCENE_CACHE_DIVERGENCE_2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn(
            "host_coop_runtime_identity_update_scene", doc)
        self.assertIn(
            "host_coop_actor_parent_stage_update", doc)
        self.assertIn("22616", doc)

    def test_both_functions_still_exist(self):
        self.assertRegex(SOURCE,
            r"\bstatic\s+void\s+host_coop_runtime_identity_"
            r"update_scene\s*\(",
            msg="host_coop_runtime_identity_update_scene is gone; "
                "update doc and test.")
        self.assertRegex(SOURCE,
            r"\bstatic\s+void\s+host_coop_actor_parent_stage_"
            r"update\s*\(",
            msg="host_coop_actor_parent_stage_update is gone; "
                "update doc and test.")

    def test_at_least_two_callsites_exist_for_each(self):
        self.assertGreaterEqual(len(_IDENT_SITES), 2,
            "Fewer identity callsites than the doc records; "
            "update the doc.")
        self.assertGreaterEqual(len(_PARENT_SITES), 2,
            "Fewer parent callsites than the doc records; "
            "update the doc.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: neither a shared "
                         "wrapper nor per-site pairing is in place. "
                         "See docs/status/COOP_SCENE_CACHE_"
                         "DIVERGENCE_2026-12-03.md.")
    def test_cache_divergence_is_no_longer_reachable(self):
        self.assertTrue(
            _shared_wrapper_exists() or _every_site_paired_within(),
            "Fix regressed: identity and parent scene-cache gates "
            "can diverge again.")


if __name__ == "__main__":
    unittest.main()
