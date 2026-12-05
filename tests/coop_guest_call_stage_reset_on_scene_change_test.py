"""Locks the fix-contract for the guest-call-stage leak across doors.

Captured 2026-12-03 from fork audits (see
`docs/status/COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md`).

A remote-actor visual-refresh WAIT stage (BOMB_MATRIX /
STONE_EXECUTE / ITEM_TIMER) can be in flight when the local player
walks through a door. The retail function the call targeted never
returns (actor pointer invalid in the new scene's heap), so
`hook_id==31u` never fires for that site and
`g_coop_guest_call_stage` stays non-IDLE for the rest of the
session. 27+ downstream guards then block every remote visual
refresh.

The fix adds one reset block at the scene-transition boundary
inside `host_coop_transform`, in the `!loaded_scene_matches`
branch. The block resets:

- `g_coop_guest_call_stage = COOP_GUEST_CALL_IDLE`
- calls `host_coop_guest_restore_registers(cpu)`
- clears `g_coop_item_visual_pending_actor`,
  `g_coop_item_visual_pending_process`,
  `g_coop_item_visual_pending_id`

This test auto-skips until the fix is detected in the source.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"


def _host_coop_transform_body():
    text = MAIN.read_text(encoding="utf-8")
    start = text.index(
        "static BlueWakeCoopTransform host_coop_transform(")
    end_match = re.search(r"^static ", text[start + 1:], re.MULTILINE)
    end = start + 1 + end_match.start() if end_match else len(text)
    return text[start:end]


def _fix_applied(body):
    # The fix lands a reset of g_coop_guest_call_stage to
    # COOP_GUEST_CALL_IDLE inside host_coop_transform. Today the only
    # mentions of this symbol inside the function are reads; the fix
    # introduces a write.
    if "g_coop_guest_call_stage = COOP_GUEST_CALL_IDLE" not in body:
        return False
    # The reset must be gated on a scene-transition condition (either
    # !loaded_scene_matches or a direct overlap_idle check) so it does
    # not clobber a legitimately-in-flight call at steady state.
    guard_patterns = (
        "!loaded_scene_matches",
        "!host_coop_loaded_scene_matches",
        "!host_coop_scene_overlap_idle",
    )
    return any(g in body for g in guard_patterns)


_BODY = _host_coop_transform_body()
_FIX_APPLIED = _fix_applied(_BODY)


class CoopGuestCallStageResetOnSceneChangeTest(unittest.TestCase):
    def test_root_cause_doc_names_the_function_and_the_three_waits(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("host_coop_transform", doc)
        self.assertIn("g_coop_guest_call_stage", doc)
        for stage in ("BOMB_MATRIX", "STONE_EXECUTE", "ITEM_TIMER"):
            self.assertIn(stage, doc)

    def test_current_function_still_has_the_scene_transition_branch(self):
        # Sanity: if the branch the fix lands into disappears, this
        # test needs rewriting.
        self.assertTrue(
            "transform.active = 0u" in _BODY,
            "host_coop_transform's `transform.active = 0u` branch is "
            "no longer present; the fix location named in the "
            "root-cause doc is stale. Update or retire this test.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: host_coop_transform "
                         "still does not reset g_coop_guest_call_stage "
                         "on the scene-transition boundary. See "
                         "docs/status/COOP_GUEST_CALL_STAGE_LEAK_"
                         "ON_DOOR_2026-12-03.md.")
    def test_reset_targets_all_three_pending_visual_fields(self):
        # When the fix lands it must also clear the three pending-
        # actor fields the WAIT paths read, or the next remote-visual
        # refresh after the door will consume stale state.
        for field in ("g_coop_item_visual_pending_actor",
                      "g_coop_item_visual_pending_process",
                      "g_coop_item_visual_pending_id"):
            self.assertIn(f"{field} = 0u", _BODY,
                f"The fix resets the guest-call stage but forgot to "
                f"clear {field}; the next remote-visual refresh after "
                f"a door would consume the previous scene's pending "
                f"state.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: skipping restore-"
                         "registers pairing check.")
    def test_reset_pairs_with_restore_registers(self):
        # Resetting the stage without restoring the CPU registers the
        # original save stashed would leave the guest in a half-torn
        # state next time it is sampled. Pair them.
        self.assertIn("host_coop_guest_restore_registers(cpu)", _BODY,
            "The fix resets g_coop_guest_call_stage but does not "
            "call host_coop_guest_restore_registers(cpu) in the "
            "same branch; the paired-save/restore invariant from "
            "coop_guest_register_pairing_test.py requires it.")


if __name__ == "__main__":
    unittest.main()
