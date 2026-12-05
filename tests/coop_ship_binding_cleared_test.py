"""Drift-pin the ship-binding scope-stack discipline.

Captured 2026-12-04 from an audit documented in
``docs/status/COOP_SHIP_BINDING_CLEARED_2026-12-04.md``.

The module tracks Link execution frames across the native boat-singleton
rebind hooks. The invariants pinned here are the write-safety contract:

  * every mutator rejects a corrupted tracker before touching it;
  * every pop/unwind zeroes the freed slot before decrementing ``count``;
  * ``begin`` refuses two reasons for a second push (ship-pointer with a
    different owner; same actor/frame key already held);
  * ``driver_slot`` fails closed when two players claim the same boat;
  * ``owner_report`` routes player numbers through ``valid_player_number``;
  * ``control_slot`` requires all three conditions to grant provisional
    owner input.

Weakening any of these opens up either a stale-singleton leak (wrong
boat survives through a return) or a dual-ownership drive (two
simulators each accept a different rider on one boat).
"""

from __future__ import annotations

import os
import re
import unittest


_SRC = os.path.abspath(os.path.join(
    os.path.dirname(__file__), "..",
    "runtime", "host", "src", "coop_ship_binding.c"))


def _read() -> str:
    with open(_SRC, "r", encoding="utf-8") as fh:
        return fh.read()


class ShipBindingClearedDriftTest(unittest.TestCase):
    """Pin the scope-stack and ownership-report disciplines."""

    def test_four_mutators_with_corruption_guard(self) -> None:
        src = _read()
        for fn in (
            "bluewake_coop_ship_binding_begin",
            "bluewake_coop_ship_binding_end",
            "bluewake_coop_ship_binding_force_unwind",
            "bluewake_coop_ship_binding_promote_to_parent",
        ):
            self.assertIn(fn, src,
                f"required mutator {fn} disappeared from ship_binding")
        # Each mutator carries a `count > CAPACITY` corruption guard —
        # four separate sites. A regression that drops the check in one
        # mutator could let a torn tracker write past the array.
        occurrences = src.count(
            "tracker->count > BLUEWAKE_COOP_SHIP_BINDING_SCOPE_CAPACITY")
        self.assertGreaterEqual(occurrences, 4,
            "corruption guard dropped from at least one mutator "
            f"(found {occurrences}, expected >= 4)")

    def test_zero_before_shrink(self) -> None:
        """A scope must be memset'd before count is decremented."""
        src = _read()
        # Every function that shrinks the stack must do so after clearing
        # the scope(s) being removed.  Pin the presence of both memset
        # patterns used in the module.
        self.assertIn("memset(top, 0, sizeof(*top));", src,
            "`end` dropped its zero-before-shrink memset")
        self.assertIn("memset(nested, 0, sizeof(*nested));", src,
            "`promote_to_parent` dropped its zero-before-shrink memset")
        # force_unwind loops over the tail; the construction is a
        # memset inside a for-loop over [match, count).
        self.assertTrue(
            re.search(r"for \(uint16_t i = match; i < tracker->count;"
                      r" \+\+i\)\s*memset\(&tracker->scopes\[i\]",
                      src),
            "`force_unwind` dropped its per-slot zero sweep before "
            "truncating count")

    def test_begin_two_axis_collision(self) -> None:
        src = _read()
        # Both collision checks must be present. Dropping either one
        # reopens a different stale-pointer failure mode.
        self.assertIn(
            "scope->bound_ship_pointer == bound_ship_pointer &&\n"
            "            scope->owner != owner", src,
            "ship-pointer-with-different-owner collision check dropped")
        self.assertIn(
            "scope->link_actor == link_actor &&\n"
            "            scope->guest_stack_pointer == guest_stack_pointer",
            src,
            "same-actor-same-frame collision check dropped")

    def test_driver_slot_fails_closed_on_duplicate_claim(self) -> None:
        src = _read()
        # The duplicate-claim scan must iterate every slot and compare
        # the boat-owner mapping. Any regression that converts the loop
        # to a single lookup lets each simulator accept a different rider.
        self.assertIn("player_boat_owner[slot] == boat_owner_player",
                      src,
            "driver_slot duplicate-claim scan rewritten; dual-ownership "
            "drive becomes possible")
        # NO_DRIVER must still be a terminal sentinel on duplicate.
        self.assertIn("BLUEWAKE_COOP_SHIP_NO_DRIVER", src)

    def test_owner_report_validates_player_numbers(self) -> None:
        src = _read()
        # Both inputs must be routed through valid_player_number so an
        # out-of-range byte cannot forge an owner assignment.
        self.assertIn("valid_player_number(local_override)", src,
            "owner_report no longer validates local_override")
        self.assertIn("valid_player_number(authoritative_owner)", src,
            "owner_report no longer validates authoritative_owner")

    def test_control_slot_requires_three_provisional_conditions(self) -> None:
        src = _read()
        # The provisional-rider gate must stay a hard three-way AND;
        # otherwise a stale/malformed assignment value grants owner input
        # alongside a server-assigned different driver.
        self.assertIn(
            "assigned_driver_player != 0u || !owner_provisional_rider ||",
            src,
            "control_slot provisional-rider gate weakened")

    def test_valid_player_number_is_one_through_four(self) -> None:
        src = _read()
        self.assertIn(
            "player >= 1u && player <= "
            "BLUEWAKE_COOP_SHIP_BINDING_PLAYER_COUNT", src,
            "valid_player_number range weakened; zero or >4 could be "
            "treated as a real player claim")


if __name__ == "__main__":
    unittest.main()
