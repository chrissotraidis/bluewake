"""Locks the fix-contract for the chest-reward silent-drop finding.

Captured 2026-12-04 (see
`docs/status/COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md`).

`host_coop_authorize_shared_tbox_reward` in main.c discards
the return of `bluewake_coop_client_submit_world_event` and
then blocks 1500ms waiting for the server's world-object
echo. On submit failure the wait times out and the chest
visually opens with no item awarded.

Fix: consume the submit return and short-circuit on false.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"

SOURCE = MAIN.read_text(encoding="utf-8")

FN = "host_coop_authorize_shared_tbox_reward"


def _slice() -> str | None:
    m = re.search(
        rf"\b\w+\s+{re.escape(FN)}\s*\([^)]*\)\s*\{{",
        SOURCE, re.DOTALL)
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


_SLICE = _slice()


def _vulnerable_shape_present(slice_text: str) -> bool:
    if slice_text is None:
        return False
    return bool(re.search(
        r"\(\s*void\s*\)\s*bluewake_coop_client_submit_world_event\s*\(",
        slice_text))


def _fix_applied_shape(slice_text: str) -> bool:
    """Detect: the submit's return value is consumed inside a
    conditional or stored to a named variable in the slice."""
    if slice_text is None:
        return False
    # Pattern A: `if (!...submit_world_event(...))` or similar
    if re.search(
            r"if\s*\(\s*!?\s*bluewake_coop_client_submit_world_event\s*\(",
            slice_text):
        return True
    # Pattern B: `bool|<type> name = ...submit_world_event(...)`
    if re.search(
            r"=\s*bluewake_coop_client_submit_world_event\s*\(",
            slice_text):
        return True
    # Pattern C: early return based on submit result inside the
    # same statement (e.g. a tri-state function return)
    if re.search(
            r"return\s+bluewake_coop_client_submit_world_event\s*\(",
            slice_text):
        return True
    return False


_FIX_APPLIED = _SLICE is not None and _fix_applied_shape(_SLICE)


class CoopTboxRewardSubmitSilentDropTest(unittest.TestCase):
    def test_root_cause_doc_names_the_function_and_the_line(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_2026-12-04.md"
               ).read_text(encoding="utf-8")
        self.assertIn(FN, doc)
        self.assertIn("main.c:25936", doc)
        self.assertIn("bluewake_coop_client_submit_world_event", doc)

    def test_function_still_exists(self):
        self.assertIsNotNone(_SLICE,
            f"{FN} is gone or renamed; update doc and test.")

    def test_1500ms_blocking_wait_still_present(self):
        self.assertIsNotNone(_SLICE)
        self.assertIn("bluewake_coop_client_wait_for_world_object",
                      _SLICE,
            "The synchronous blocking wait is gone; the mechanism "
            "may have shifted. Re-verify the finding.")
        self.assertIn("1500", _SLICE,
            "The 1500ms timeout constant is gone; re-verify.")

    @unittest.skipUnless(not _FIX_APPLIED,
                         "Fix applied: submit return consumed in "
                         "a conditional or binding.")
    def test_void_cast_still_swallows_submit_result(self):
        self.assertTrue(_vulnerable_shape_present(_SLICE),
            "The (void)-cast on submit_world_event is gone but "
            "_FIX_APPLIED did not detect the fix shape. Update "
            "either the doc or the detector.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: the chest-reward "
                         "path still swallows submit_world_event "
                         "FULL returns. See docs/status/"
                         "COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_"
                         "2026-12-04.md.")
    def test_submit_return_is_consumed(self):
        self.assertFalse(_vulnerable_shape_present(_SLICE),
            "Fix regressed: (void)-cast on submit_world_event is "
            "back. A submit failure will time out the 1500ms wait "
            "and open a chest with no reward.")


if __name__ == "__main__":
    unittest.main()
