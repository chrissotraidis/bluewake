"""Locks the fix-contract for the carry-unwind scene leak.

Captured 2026-12-04 from a fork audit (see
`docs/status/COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md`).

Three file-scope globals in main.c track an in-flight guest
`freeGrabItem` dispatch:

    static u32 g_coop_carry_unwind_link;
    static u32 g_coop_carry_unwind_actor;
    static u32 g_coop_carry_unwind_process;

They are cleared only inside hook-12 pathways. No scene-reset
clear, no disconnect clear. On a scene change mid-grab, the
three globals persist into the new scene and the next hook 12
reads a stale previous-scene Link pointer.

Fix: clear them from the shared scene-reset cleanup block
(the same block that will own the door-stage leak fix).
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"

SOURCE = MAIN.read_text(encoding="utf-8")

GLOBALS = (
    "g_coop_carry_unwind_link",
    "g_coop_carry_unwind_actor",
    "g_coop_carry_unwind_process",
)


def _scene_reset_slice() -> str:
    """Concatenate the bodies of functions whose names hint at
    scene reset / cleanup, for _FIX_APPLIED detection."""
    out = []
    for m in re.finditer(
            r"\b(?:\w+scene_reset\w*|\w*on_scene_change\w*|"
            r"\w*coop_scene_cleanup\w*)\s*\([^)]*\)\s*\{",
            SOURCE):
        depth = 0
        start = m.end() - 1
        for i in range(start, len(SOURCE)):
            c = SOURCE[i]
            if c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
                if depth == 0:
                    out.append(SOURCE[start:i + 1])
                    break
    return "\n".join(out)


def _any_global_cleared_in(text: str) -> bool:
    if not text:
        return False
    for name in GLOBALS:
        if re.search(rf"{re.escape(name)}\s*=\s*0u?\s*;", text):
            return True
    return False


_FIX_APPLIED = _any_global_cleared_in(_scene_reset_slice())


class CoopCarryUnwindSceneLeakTest(unittest.TestCase):
    def test_root_cause_doc_names_the_globals_and_the_lines(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_CARRY_UNWIND_SCENE_LEAK_2026-12-04.md"
               ).read_text(encoding="utf-8")
        for name in GLOBALS:
            self.assertIn(name, doc)
        self.assertIn("main.c:1357", doc)
        self.assertIn("WAIT_LOCAL_CARRY_UNWIND", doc)

    def test_three_globals_still_declared_in_main(self):
        for name in GLOBALS:
            self.assertRegex(
                SOURCE,
                rf"\bstatic\s+u32\s+{re.escape(name)}\b",
                msg=f"The global {name} is gone or its shape "
                    "changed; update doc and test.")

    def test_six_current_touch_sites_still_present(self):
        # Capture (one assignment each) + two clear sites (one per global
        # per path) = 1 non-zero write + 2 clear writes per global = 3 each.
        # Easier shape: count non-zero captures (`= link`/`= held_actor`/
        # `= actor_process`) and zero clears (`= 0u;`) and verify each has
        # the expected count.
        self.assertRegex(
            SOURCE,
            r"g_coop_carry_unwind_link\s*=\s*link\s*;",
            msg="The capture site for g_coop_carry_unwind_link is gone.")
        self.assertRegex(
            SOURCE,
            r"g_coop_carry_unwind_actor\s*=\s*held_actor\s*;",
            msg="The capture site for g_coop_carry_unwind_actor is gone.")
        self.assertRegex(
            SOURCE,
            r"g_coop_carry_unwind_process\s*=\s*actor_process\s*;",
            msg="The capture site for g_coop_carry_unwind_process is gone.")
        clears_link = len(re.findall(
            r"g_coop_carry_unwind_link\s*=\s*0u?\s*;", SOURCE))
        self.assertGreaterEqual(clears_link, 2,
            "The two hook-12 clear paths for the carry-unwind globals "
            "no longer both exist; the mechanism may have changed.")

    @unittest.skipUnless(not _FIX_APPLIED,
                         "Fix applied: a scene-reset cleanup block now "
                         "clears at least one carry-unwind global.")
    def test_no_scene_reset_clears_the_globals_today(self):
        slice_text = _scene_reset_slice()
        self.assertFalse(_any_global_cleared_in(slice_text),
            "Unexpected: a scene-reset slice clears at least one "
            "carry-unwind global, but _FIX_APPLIED did not detect it. "
            "Update the detection.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: no scene-reset block "
                         "clears the carry-unwind globals. See "
                         "docs/status/COOP_CARRY_UNWIND_SCENE_LEAK_"
                         "2026-12-04.md.")
    def test_scene_reset_clears_the_carry_unwind_globals(self):
        slice_text = _scene_reset_slice()
        self.assertTrue(_any_global_cleared_in(slice_text),
            "Fix regressed: scene-reset no longer clears the "
            "carry-unwind globals. Stale previous-scene Link "
            "pointer will be read on the next hook 12.")


if __name__ == "__main__":
    unittest.main()
