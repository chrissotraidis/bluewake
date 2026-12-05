"""Drift-pin the actor-input helper disciplines.

Captured 2026-12-04 from an audit documented in
``docs/status/COOP_ACTOR_INPUT_CLEARED_2026-12-04.md``.

Three concerns share one file: a small frame-keyed scope stack for the
per-actor CPAD override, the CPAD-info encoder, and the scene-scoped
simulator input routing. The invariants pinned here each prevent a
different confusion:

  * ``scope_pop`` must key on the PPC stack pointer, not on ``actor``;
  * ``consume_input_event`` must refuse gaps (strict +1 monotonic);
  * ``simulator_actor_input`` must not let an arbitrary invalid slot
    borrow the gamepad channel;
  * scene-match must reject the zeroed-vs-zeroed cross-match;
  * R-trigger-lock must fire only on the rising edge.
"""

from __future__ import annotations

import os
import re
import unittest


_SRC = os.path.abspath(os.path.join(
    os.path.dirname(__file__), "..",
    "runtime", "host", "src", "coop_actor_input.c"))


def _read() -> str:
    with open(_SRC, "r", encoding="utf-8") as fh:
        return fh.read()


class ActorInputClearedDriftTest(unittest.TestCase):
    """Pin the three-concern invariants in coop_actor_input.c."""

    def test_scope_pop_keys_on_stack_pointer(self) -> None:
        src = _read()
        # The comment at the pop site is load-bearing: a regression
        # that re-introduces an `actor ==` check here reopens the
        # "saved r30 vs. entry actor" confusion.
        self.assertIn("if (top->stack_pointer != stack_pointer)", src,
            "scope_pop no longer keys on stack_pointer alone")

    def test_scope_pop_zeroes_vacated_slot(self) -> None:
        src = _read()
        # The two-line shape `--*count; scopes[*count] = (…){0};`
        # must stay in order. Zeroing before the decrement would
        # clear the wrong slot (one past the top).
        self.assertTrue(
            re.search(
                r"--\*count;\s*\n\s*scopes\[\*count\]\s*=\s*"
                r"\(BlueWakeCoopActorInputScope\)\{0\};",
                src),
            "scope_pop zero-vacated-slot ordering changed; the "
            "post-decrement write must stay after `--*count`")

    def test_consume_input_event_strict_plus_one(self) -> None:
        src = _read()
        # Both halves of the gap check must stay:
        #   (a) skip anything <= already-consumed;
        #   (b) refuse any strictly-greater event that is not
        #       exactly consumed+1.
        self.assertIn(
            "if (candidate->sequence <= *consumed_sequence)",
            src,
            "consume_input_event dropped the already-consumed skip")
        self.assertIn(
            "if (candidate->sequence != *consumed_sequence + 1u)",
            src,
            "consume_input_event dropped the strict +1 monotonic check "
            "— a gap would be silently skipped")

    def test_consume_input_event_terminal_sentinel(self) -> None:
        src = _read()
        self.assertIn("*consumed_sequence == UINT64_MAX", src,
            "consume_input_event dropped the UINT64_MAX terminal "
            "sentinel; wrap-around could re-deliver events")

    def test_simulator_actor_input_sentinel_only_fallback(self) -> None:
        src = _read()
        # Only the explicit SIMULATOR_SLOT value may fall back to the
        # channel. Any other out-of-range value must return the
        # neutral input.
        self.assertIn(
            "active_actor_slot == BLUEWAKE_COOP_SIMULATOR_SLOT", src,
            "simulator_actor_input no longer gates the channel "
            "fallback on the explicit SIMULATOR_SLOT sentinel")
        self.assertIn("return &kNeutralSimulatorInput;", src)

    def test_scene_match_rejects_empty_stage_name(self) -> None:
        src = _read()
        # Both entry points must OR up `scene_has_name` from a per-
        # byte scan of the stage name buffer. A zeroed buffer from
        # either side must not satisfy the match.
        self.assertGreaterEqual(
            src.count("bool scene_has_name = false;"), 2,
            "scene_has_name scan removed from one of the two entries")
        self.assertGreaterEqual(
            src.count("stage_name[i] != 0u"), 2,
            "stage-name empty-check dropped from one of the two entries")

    def test_translate_buttons_covers_twelve_buttons(self) -> None:
        src = _read()
        # Dense mapping — any regression that drops a line (e.g.
        # merges two cases) will show up as a count regression.
        mappings = re.findall(
            r"if \(\(buttons & 0x[0-9A-Fa-f]+u\) != 0u\) hold \|= "
            r"0x[0-9A-Fa-f]+u;", src)
        self.assertGreaterEqual(len(mappings), 12,
            f"translate_buttons now maps only {len(mappings)} buttons "
            "— retail CPAD expects 12 (D-pad 4, triggers 3, A/B/X/Y, "
            "Start)")

    def test_r_trigger_lock_rising_edge(self) -> None:
        src = _read()
        # TRIGGER_LOCK_R must be 1 only when the previous hold did
        # NOT already carry the R bit (0x0400). A regression that
        # drops this edge check leaves TRIGGER_LOCK_R latched and
        # Link's R-action state machine fires every frame R is held.
        self.assertIn("(previous_hold & 0x0400u) == 0u ? 1u : 0u",
                      src,
            "R-trigger-lock rising-edge compare removed; "
            "daPy_lk_c::setStickData will see a latched trigger")


if __name__ == "__main__":
    unittest.main()
