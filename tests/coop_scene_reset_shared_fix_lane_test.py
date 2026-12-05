"""Pins the shared scene-reset fix lane invariant.

Captured 2026-12-04 (see
`docs/status/COOP_SCENE_RESET_SHARED_FIX_LANE_2026-12-04.md`).

The function `host_coop_runtime_identity_update_scene` at
`main.c:16619` is the shared scene-reset cleanup block. Three
open scene-leak findings each propose adding a global clear
here:

- `g_coop_runtime_spawn_fields_overridden`
- `g_coop_guest_call_stage`
- `g_coop_carry_unwind_link` / _actor / _process

Until the fix lands, none of them are cleared. After the fix
lands, all three should be cleared in the same place.
Mixed state (one cleared, two forgotten) is the failure
mode this test pins against.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"

SOURCE = MAIN.read_text(encoding="utf-8")

SHARED_FN = "host_coop_runtime_identity_update_scene"


def _function_slice(name: str) -> str | None:
    m = re.search(
        rf"\bstatic\s+void\s+{re.escape(name)}\s*\([^)]*\)\s*\{{",
        SOURCE)
    if m is None:
        return None
    depth = 0
    start = m.end() - 1
    for i in range(start, len(SOURCE)):
        c = SOURCE[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return SOURCE[start:i + 1]
    return None


_SLICE = _function_slice(SHARED_FN)


# Current cleanup surface — drift pinner. If any of these stop
# being touched in the function, the shared discipline weakened.
CURRENT_TOUCHES = (
    "g_coop_placed_replica_identities",
    "g_coop_runtime_identity_last_seen",
    "g_coop_runtime_spawn_entries",
    "g_coop_runtime_spawn_entry_count",
    "g_coop_runtime_create_calls",
    "g_coop_runtime_birth_bind_reports",
    "g_coop_runtime_identity_reports",
    "g_coop_runtime_identity_match_reported",
    "g_coop_fast_untracked_process_ids",
    "g_coop_fast_untracked_overflow",
    "g_coop_runtime_identity_stage",
    "g_coop_runtime_identity_have_stage",
)


# The three open scene-leak findings' globals. Each is a single
# representative name per doc; the carry-unwind doc has three
# but we check them collectively.
LEAK_GLOBALS_BY_DOC = {
    "COOP_RUNTIME_SPAWN_OVERRIDE_SCENE_LEAK_2026-12-03.md":
        ("g_coop_runtime_spawn_fields_overridden",),
    "COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md":
        ("g_coop_guest_call_stage",),
    "COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md":
        ("g_coop_carry_unwind_link",
         "g_coop_carry_unwind_actor",
         "g_coop_carry_unwind_process"),
}


def _docs_cleared_in_slice(slice_text: str) -> set[str]:
    """Return the set of leak-doc names whose globals ALL appear
    (textually, as either an assignment or memset) in the slice."""
    if slice_text is None:
        return set()
    out = set()
    for doc, names in LEAK_GLOBALS_BY_DOC.items():
        if all(name in slice_text for name in names):
            out.add(doc)
    return out


class CoopSceneResetSharedFixLaneTest(unittest.TestCase):
    def test_diagnostic_doc_names_the_function_and_the_three_findings(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SCENE_RESET_SHARED_FIX_LANE_2026-12-04.md"
               ).read_text(encoding="utf-8")
        self.assertIn(SHARED_FN, doc)
        for name in LEAK_GLOBALS_BY_DOC:
            self.assertIn(name, doc,
                f"The shared-fix-lane doc does not reference "
                f"{name}; update one or the other.")

    def test_shared_function_still_exists(self):
        self.assertIsNotNone(_SLICE,
            f"The shared cleanup function {SHARED_FN} is gone or "
            "renamed; update the diagnostic doc and this test.")

    def test_current_cleanup_surface_is_still_cleared(self):
        self.assertIsNotNone(_SLICE)
        missing = [name for name in CURRENT_TOUCHES
                   if name not in _SLICE]
        self.assertFalse(missing,
            "The shared scene-reset function no longer touches "
            "these globals; the cleanup discipline has weakened: "
            f"{missing}")

    def test_scene_leak_globals_cleared_as_a_whole(self):
        """Either all three findings' globals are cleared in the
        shared function, or none are. Mixed state is the failure
        mode we pin against.
        """
        cleared = _docs_cleared_in_slice(_SLICE)
        self.assertIn(len(cleared), (0, 3),
            "Scene-leak globals are PARTIALLY cleared in the "
            f"shared function (cleared: {sorted(cleared)}; "
            f"expected either all three findings' globals or none). "
            "The invariant 'one scene-reset discipline' is "
            "broken — finish the fix by adding the remaining "
            "clears to host_coop_runtime_identity_update_scene.")


if __name__ == "__main__":
    unittest.main()
