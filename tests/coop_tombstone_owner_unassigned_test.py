"""Locks that every tombstone / unavailable / local_tombstone snapshot
in runtime/host/src/main.c sets its `owner_slot` to either
`BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED` (the "no one owns this marker"
sentinel) or to a `current_actor->owner_slot` carry-over (the
"deletion authority picks up the prior owner" path).

Captured 2026-12-03 from a fork test-coverage audit. If a new site
forgets to set owner_slot, the zero-initialised default is a VALID
player slot (slot 0 = player 1). The server reconciler then grants
player 1 authority over the tombstone, and deletions become contested
or revived. Silent multiplayer corruption.

An existing test (`coop_scene_actor_authority_test.py`) covers three
sites deeply (publisher owner-slot logic, tombstone authority merge,
sea spawn anchor). This test is the *coverage* net: it walks every
`BlueWakeCoopActorSnapshot <name> = {0};` declaration in main.c and
pins that its next-100-lines window contains an explicit owner_slot
assignment to one of the two legitimate values.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"

# The three tombstone/marker variable names that the fork audit found.
# If a new one shows up in future code, add it here deliberately — the
# whitelist is short on purpose.
_MARKER_NAMES = ("tombstone", "unavailable", "local_tombstone")

# Window size (lines) after the declaration in which the owner_slot
# assignment must appear. 100 lines is comfortable — the current sites
# set owner_slot within ~5 lines; if a future site stretches past 100,
# that's worth a code-review look even if correct.
_WINDOW_LINES = 100


class CoopTombstoneOwnerUnassignedTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = MAIN.read_text(encoding="utf-8")
        cls.lines = cls.text.splitlines()

    def _declaration_sites(self):
        pattern = re.compile(
            r"BlueWakeCoopActorSnapshot\s+(\w+)\s*=\s*\{0\}\s*;")
        for idx, line in enumerate(self.lines, start=1):
            match = pattern.search(line)
            if match and match.group(1) in _MARKER_NAMES:
                yield idx, match.group(1)

    def test_marker_sites_still_exist(self):
        # Sanity: if the markers all disappear, the invariant is vacuous.
        # Today there are 5 (3 unavailable, 1 tombstone, 1 local_tombstone).
        sites = list(self._declaration_sites())
        self.assertGreaterEqual(
            len(sites), 3,
            "Fewer tombstone/marker declaration sites than expected; "
            "if this is a deliberate refactor, update this test.")

    def test_every_marker_site_sets_owner_slot(self):
        offending = []
        for line_no, name in self._declaration_sites():
            window = "\n".join(
                self.lines[line_no - 1:line_no - 1 + _WINDOW_LINES])
            # Permitted shapes:
            #   <name>.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
            #   <name>.owner_slot = current_actor->owner_slot;
            # Formatting may split either across two lines.
            if re.search(
                    rf"{re.escape(name)}\.owner_slot\s*=\s*"
                    r"BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED\s*;",
                    window):
                continue
            if re.search(
                    rf"{re.escape(name)}\.owner_slot\s*=\s*"
                    r"current_actor->owner_slot\s*;",
                    window):
                continue
            offending.append(f"{name} @ line {line_no}")
        self.assertFalse(
            offending,
            "These tombstone/marker snapshot declarations do not set "
            "`owner_slot` to either BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED "
            "or `current_actor->owner_slot` within the next "
            f"{_WINDOW_LINES} lines. The zero-initialised default is "
            "slot 0 (= player 1), so the server reconciler would grant "
            "player 1 authority over the marker and the deletion flow "
            f"would become contested: {offending}")


if __name__ == "__main__":
    unittest.main()
