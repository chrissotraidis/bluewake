"""Drift-pin the carry-binding predicate discipline.

Captured 2026-12-04 from an audit documented in
``docs/status/COOP_CARRY_BINDING_PREDICATES_CLEARED_2026-12-04.md``.

The module is 77 lines of pure predicate helpers with no state and no I/O.
The audit focused on the three load-bearing invariants:

  * both ``0u`` and ``UINT32_MAX`` are rejected as actor/process sentinels;
  * Link himself never classifies as a carried prop
    (``actor != local_link`` in the pointer predicates);
  * process IDs are not strong enough to establish identity
    (``has_partial_match`` is pointer-only; ``is_candidate`` discards its
    process-ID arguments).

A regression that weakened any of these would open up the
"every rock on screen binds to Link" failure mode the header warns about.
"""

from __future__ import annotations

import os
import re
import unittest


_SRC = os.path.abspath(os.path.join(
    os.path.dirname(__file__), "..",
    "runtime", "host", "src", "coop_carry_binding.c"))


def _read() -> str:
    with open(_SRC, "r", encoding="utf-8") as fh:
        return fh.read()


class CarryBindingPredicatesClearedDriftTest(unittest.TestCase):
    """Pin the invariants that keep Link from becoming his own prop."""

    def test_rejects_zero_and_uint32_max_sentinels(self) -> None:
        src = _read()
        # Each of these sentinel checks must appear multiple times
        # (across the six predicates) — pinning the overall discipline
        # rather than a single site.
        self.assertGreaterEqual(src.count("UINT32_MAX"), 6,
            "invalid-sentinel discipline weakened (UINT32_MAX checks fell "
            "below six)")
        # Both predicates that compare actor vs local_link must reject
        # zero local_link and zero held_actor; the function body contains
        # multiple `!= 0u` guards for this reason.
        self.assertGreaterEqual(
            len(re.findall(r"!=\s*0u", src)), 8,
            "zero-sentinel discipline weakened (fewer `!= 0u` guards)")

    def test_link_is_not_his_own_prop(self) -> None:
        src = _read()
        self.assertGreaterEqual(src.count("actor != local_link"), 2,
            "`actor != local_link` must gate both `matches` and "
            "`is_locally_held` — Link must never classify as a prop")

    def test_is_candidate_discards_process_id(self) -> None:
        src = _read()
        # The function must explicitly `(void)`-cast its process-ID
        # arguments so a future refactor that "uses" them re-reads this
        # comment first.
        self.assertIn("(void)held_process_id;", src)
        self.assertIn("(void)actor_process_id;", src)

    def test_partial_match_is_pointer_only_and_excludes_full_match(
        self,
    ) -> None:
        src = _read()
        # The return expression must be `pointer_matches && !process_matches`
        # — not just `pointer_matches`. Otherwise the predicate overlaps
        # `matches` and loses its single purpose (bridge a process-ID flip
        # while the pointer is stable).
        self.assertIn("pointer_matches && !process_matches", src,
            "`has_partial_match` must stay pointer-only AND exclude the "
            "full-match overlap so callers do not re-bind every same-type "
            "prop to Link")

    def test_identity_matches_requires_both_axes(self) -> None:
        src = _read()
        # Both the process-ID equality and the actor-ID equality must gate
        # the result. If either side is weakened, guest-pointer reuse can
        # smuggle a stale cached carry state onto a different live actor.
        self.assertIn("cached_process_id == process_id", src)
        self.assertIn("cached_actor_id == actor_id", src)


if __name__ == "__main__":
    unittest.main()
