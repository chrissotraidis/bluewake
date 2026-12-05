"""Drift-pin the crab-effect queue discipline.

Captured 2026-12-04 from an audit documented in
``docs/status/COOP_CRAB_EFFECT_CLEARED_2026-12-04.md``.

The queue is a 64-entry one-shot visual event ledger: idempotent push,
evict-oldest-not-in-flight on capacity, per-entry attempt budget with
retry support, inline expiry sweep during peek. The pins here guarantee
the shape is preserved against a refactor that would reintroduce silent
drop (push always zeroes on fail), lose idempotency, or let an in-flight
entry be evicted mid-emit.
"""

from __future__ import annotations

import os
import re
import unittest


_SRC = os.path.abspath(os.path.join(
    os.path.dirname(__file__), "..",
    "runtime", "host", "src", "coop_crab_effect.c"))
_HDR = os.path.abspath(os.path.join(
    os.path.dirname(__file__), "..",
    "runtime", "host", "src", "coop_crab_effect.h"))


def _read(path: str) -> str:
    with open(path, "r", encoding="utf-8") as fh:
        return fh.read()


class CrabEffectClearedDriftTest(unittest.TestCase):
    """Pin the queue invariants."""

    def test_capacity_and_max_attempts_constants(self) -> None:
        hdr = _read(_HDR)
        self.assertIn(
            "BLUEWAKE_COOP_CRAB_VISUAL_EVENT_CAPACITY = 64", hdr,
            "crab-visual queue capacity moved off 64; audit assumes 64")
        self.assertIn(
            "BLUEWAKE_COOP_CRAB_VISUAL_EVENT_MAX_ATTEMPTS = 3", hdr,
            "per-entry attempt budget moved off 3; retry cap shifted")

    def test_push_idempotent_same_actor_kind(self) -> None:
        src = _read(_SRC)
        # Same (actor, kind) refresh path must remain idempotent: it
        # refreshes expires_retrace only when neither in_flight nor
        # already-attempted, then returns true without appending a
        # second entry.
        self.assertTrue(
            re.search(
                r"entry->actor_id == actor_id && "
                r"entry->kind == \(uint8_t\)kind.*?"
                r"!entry->in_flight && entry->attempts == 0u.*?"
                r"entry->expires_retrace = expires_retrace",
                src, re.DOTALL),
            "push lost its idempotent (actor, kind) refresh path")

    def test_push_evict_oldest_filters_in_flight(self) -> None:
        src = _read(_SRC)
        # The oldest-slot search must only consider non-in-flight
        # entries. Evicting an in-flight entry would silently drop
        # a live emit mid-flight.
        self.assertTrue(
            re.search(
                r"entry->actor_id != 0u && !entry->in_flight &&\s+"
                r"\(oldest == NULL \|\| entry->order < oldest->order\)",
                src),
            "push evict-oldest no longer filters !in_flight; a live "
            "emit could be silently displaced")

    def test_push_returns_false_only_all_in_flight(self) -> None:
        src = _read(_SRC)
        # The only case `push` returns false (after the entry-is-bad
        # early return) is when `entry == NULL`, which requires both
        # `available == NULL` and `oldest == NULL` — the all-in-flight
        # state.
        self.assertIn(
            "BlueWakeCoopCrabVisualEventEntry* entry = available != NULL\n"
            "        ? available : oldest;",
            src,
            "push evict-oldest fallback shape changed")
        self.assertTrue(
            re.search(r"if \(entry == NULL\)\s*\n\s*return false;", src),
            "push no longer guards the all-in-flight terminal state")

    def test_next_expires_during_iteration(self) -> None:
        src = _read(_SRC)
        # The expiry sweep must run inline in `next` so a long-idle
        # queue doesn't need a separate reaper.
        self.assertTrue(
            re.search(
                r"entry->actor_id != 0u && retrace > entry->expires_retrace\)\s*\n"
                r"\s*\*entry = \(BlueWakeCoopCrabVisualEventEntry\)\{0\};",
                src),
            "next no longer expires stale entries inline")

    def test_begin_skips_in_flight_and_exhausted(self) -> None:
        src = _read(_SRC)
        # `begin` must refuse to promote an entry that's already in-flight
        # or has exhausted its attempt budget.
        self.assertTrue(
            re.search(
                r"entry->in_flight \|\|\s*\n\s*"
                r"entry->attempts >= BLUEWAKE_COOP_CRAB_VISUAL_EVENT_MAX_ATTEMPTS",
                src),
            "begin lost the in-flight / exhausted skip")
        # Attempts must be incremented before the in_flight flag flip
        # returns true, so a crash between begin and finish counts
        # as a consumed attempt (fail-closed).
        self.assertTrue(
            re.search(r"entry->in_flight = true;\s*\n\s*\+\+entry->attempts;",
                      src),
            "begin no longer increments attempts before return "
            "(fail-closed discipline weakened)")

    def test_finish_zero_on_success_or_exhausted(self) -> None:
        src = _read(_SRC)
        self.assertTrue(
            re.search(
                r"if \(succeeded \|\|\s*\n\s*"
                r"entry->attempts >= BLUEWAKE_COOP_CRAB_VISUAL_EVENT_MAX_ATTEMPTS\)",
                src),
            "finish zero-on-success-or-exhausted gate changed")
        self.assertIn(
            "*entry = (BlueWakeCoopCrabVisualEventEntry){0};", src,
            "finish no longer fully zeroes a successful / exhausted entry")

    def test_finish_retry_preserves_attempts(self) -> None:
        src = _read(_SRC)
        # Retriable failure clears in_flight and updates deadline;
        # it must NOT reset attempts (otherwise a flaky peer spins
        # the same emit forever).
        self.assertTrue(
            re.search(
                r"\} else \{\s*\n\s*entry->in_flight = false;\s*\n"
                r"\s*entry->expires_retrace = retry_expires_retrace;\s*\n\s*\}",
                src),
            "finish retry path no longer limited to in_flight + deadline "
            "update; attempts counter may be getting reset")

    def test_kind_valid_whitelist_excludes_none(self) -> None:
        src = _read(_SRC)
        self.assertTrue(
            re.search(
                r"return kind == BLUEWAKE_COOP_CRAB_VISUAL_SPLASH \|\|\s*\n"
                r"\s*kind == BLUEWAKE_COOP_CRAB_VISUAL_BURROW;",
                src),
            "crab_visual_kind_valid whitelist changed; a NONE/garbage "
            "kind could now reach the queue")


if __name__ == "__main__":
    unittest.main()
