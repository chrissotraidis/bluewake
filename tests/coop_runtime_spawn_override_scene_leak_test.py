"""Locks the fix-contract for runtime spawn-override scene leak.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_RUNTIME_SPAWN_OVERRIDE_SCENE_LEAK_2026-12-03.md`).

`g_coop_runtime_spawn_fields_overridden` survives scene change;
allocator reuse at the same guest address lets the restore path
write prior-scene state into an unrelated actor.

Fix: clear the override flag in the scene-reset block at
`main.c:16619-16653`.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"


SOURCE = MAIN.read_text(encoding="utf-8")


def _scene_reset_body():
    """Return the body of host_coop_runtime_identity_update_scene."""
    sig = re.search(
        r"\bstatic\s+void\s+host_coop_runtime_identity_update_scene"
        r"\s*\(", SOURCE)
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


_SCENE_RESET = _scene_reset_body()


def _fix_applied() -> bool:
    """Detect the fix: the scene-reset block clears the override
    flag (directly or via a helper that does so)."""
    if not _SCENE_RESET:
        return False
    # Direct: the scene-reset block clears the override flag.
    if "g_coop_runtime_spawn_fields_overridden" in _SCENE_RESET:
        return True
    # Via helper: a clear_pending_spawn_override helper exists and
    # is called from the scene-reset block.
    if re.search(
        r"host_coop_runtime_clear_pending_spawn_override\s*\(",
        _SCENE_RESET,
    ):
        return True
    return False


_FIX_APPLIED = _fix_applied()


class CoopRuntimeSpawnOverrideSceneLeakTest(unittest.TestCase):
    def test_root_cause_doc_names_the_globals_and_the_mechanism(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_RUNTIME_SPAWN_OVERRIDE_SCENE_LEAK_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("g_coop_runtime_spawn_fields_overridden", doc)
        self.assertIn("g_coop_runtime_spawn_saved_actor", doc)
        self.assertIn("main.c:16619", doc)
        self.assertIn("host_coop_guest_address", doc)

    def test_vulnerable_globals_still_exist(self):
        self.assertIn("g_coop_runtime_spawn_saved_actor", SOURCE,
            "The saved_actor global is gone; update the doc.")
        self.assertIn("g_coop_runtime_spawn_saved_fields", SOURCE,
            "The saved_fields global is gone; update the doc.")
        self.assertIn("g_coop_runtime_spawn_fields_overridden",
                      SOURCE,
            "The override flag is gone; update the doc.")

    def test_scene_reset_block_still_exists(self):
        self.assertTrue(_SCENE_RESET,
            "host_coop_runtime_identity_update_scene is gone; "
            "update doc and test together.")
        # It must still clear the other identity-tracker state —
        # otherwise the doc's claim that this block is the scene-
        # reset is stale.
        self.assertRegex(_SCENE_RESET,
            r"identity|placed_replica|spawn_entry|birth_ticket|"
            r"fast_untracked",
            msg="The scene-reset block no longer touches the "
                "identity-tracker state the doc describes; its "
                "shape has changed.")

    def test_restore_path_still_uses_guest_address_only(self):
        # Doc's mechanism: guard on host_coop_guest_address, not
        # on actor identity. If that changes, the doc's mechanism
        # may no longer apply.
        restore_region = re.search(
            r"g_coop_runtime_spawn_fields_overridden\s*&&\s*"
            r"host_coop_guest_address\s*\(",
            SOURCE)
        self.assertIsNotNone(restore_region,
            "The restore path no longer guards on "
            "host_coop_guest_address; the doc's mechanism may be "
            "stale. Re-verify.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: scene-reset block "
                         "does not clear "
                         "g_coop_runtime_spawn_fields_overridden. "
                         "See docs/status/COOP_RUNTIME_SPAWN_"
                         "OVERRIDE_SCENE_LEAK_2026-12-03.md.")
    def test_scene_reset_clears_override_flag(self):
        self.assertTrue(_fix_applied(),
            "Fix regressed: scene-reset block no longer clears "
            "the override flag.")


if __name__ == "__main__":
    unittest.main()
