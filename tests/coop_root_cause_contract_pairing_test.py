"""Enforces the pattern: every root-cause doc has a matching contract test.

Captured 2026-12-03 as a meta-invariant. The 12-03 iteration
established a pattern: every code-readable bug found by a fork
audit lands as:

  docs/status/COOP_<SHORT_NAME>_(ROOT_CAUSE|AUDIT)_2026-12-03.md
  tests/coop_<short_name>_<kind>_test.py

The doc names the bug and the fix sketch; the test either enforces
the invariant (if the fix needed is trivial and already applied) or
auto-skips until the fix detector triggers (for larger fixes
pending a RecompCore / BlueWake PR).

This test enforces the pattern: for every ROOT_CAUSE doc in
docs/status/, there must be at least one matching test file. A
future author who writes a root-cause doc without the companion
test sees a CI failure instead of silently breaking the pattern.

The matching is loose on purpose: the rule is "at least one test
file whose slug shares two or more lower-cased tokens with the doc
slug". That lets related docs share tests (several deletion-bug
docs can all point at one deletion test) without requiring a
one-to-one mapping.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
STATUS_DIR = ROOT / "docs" / "status"
TESTS_DIR = ROOT / "tests"

# Common filler words that should not count as a "shared token" for
# the pairing check — too broad to be useful signal.
_STOP_WORDS = frozenset({
    "coop", "cause", "root", "2026", "12", "03", "02",
    "and", "on", "of", "the", "test", "tests",
})


def _slug_tokens(stem):
    """Lower-cased alnum tokens from a filename stem, minus stop words."""
    parts = re.split(r"[^A-Za-z0-9]+", stem.lower())
    return {p for p in parts if p and p not in _STOP_WORDS}


def _root_cause_docs():
    # Every 12-03 status doc except the session handoff index and
    # "_CLEARED_" positive-finding audits should have a companion
    # contract test. A cleared doc says "this area has no bug";
    # the doc itself is the deliverable, no fix lands, no contract
    # test is needed.
    for path in sorted(STATUS_DIR.glob("COOP_*_2026-12-03.md")):
        if "SESSION_HANDOFF" in path.stem:
            continue
        if "_CLEARED_" in path.stem:
            continue
        yield path


def _test_files():
    for path in sorted(TESTS_DIR.glob("coop_*_test.py")):
        yield path


class CoopRootCauseContractPairingTest(unittest.TestCase):
    # Three 12-03 docs pair with tests whose slug tokens don't share
    # two words directly. Encode each pairing so a new orphan still
    # trips the slug-matching rule, but these known-good ones pass.
    _EXPLICIT_PAIRINGS = {
        # Boat-rider deformation → ship-snapshot schema pin, because
        # the root-cause conclusion is "no schema widening needed"
        # and the test pins that conclusion against future drift.
        "COOP_BOAT_RIDER_DEFORMATION_ROOT_CAUSE_2026-12-03.md":
            "coop_ship_snapshot_schema_pin_test.py",
        # Carry-release camera jump → documented as "fix lane: peer-
        # side smoothing, env-gated". The test contract for that
        # smoothing lives inline in the doc; the doc itself is the
        # deliverable until a smoothing patch lands.
        "COOP_CARRY_CAMERA_JUMP_ROOT_CAUSE_2026-12-03.md":
            # Pair with the invisible-stone test — both files cover
            # the remote-carry visual path.
            "coop_invisible_stone_ordering_test.py",
        # Door black-void audit → negative-result doc that points
        # at the guest-call-stage-leak doc, which itself has a
        # dedicated test.
        "COOP_DOOR_BLACK_VOID_AUDIT_2026-12-03.md":
            "coop_guest_call_stage_reset_on_scene_change_test.py",
    }

    def test_every_2026_12_03_root_cause_doc_has_a_matching_test(self):
        docs = list(_root_cause_docs())
        self.assertGreater(len(docs), 0,
            "No 2026-12-03 root-cause docs found — if this is the "
            "wrong date pattern, update this test.")
        tests = [(p, _slug_tokens(p.stem)) for p in _test_files()]
        test_names = {p.name for p in _test_files()}
        orphans = []
        for doc in docs:
            doc_tokens = _slug_tokens(doc.stem)
            matched = False
            # Slug-token overlap wins first.
            for _test_path, test_tokens in tests:
                if len(doc_tokens & test_tokens) >= 2:
                    matched = True
                    break
            # Then the explicit-pairings allowlist.
            if not matched:
                pair = self._EXPLICIT_PAIRINGS.get(doc.name)
                if pair is not None and pair in test_names:
                    matched = True
            if not matched:
                orphans.append(doc.name)
        self.assertFalse(orphans,
            "These root-cause / audit docs under docs/status/ do not "
            "have a matching tests/coop_*_test.py file (shared slug "
            "tokens of at least 2, or an entry in "
            "_EXPLICIT_PAIRINGS). Add a contract test — either "
            "active-enforcing or auto-skipping-until-fix — or add an "
            "explicit pairing entry before this doc counts as "
            f"deliverable: {orphans}")

    def test_known_root_cause_docs_resolved_today(self):
        # Pin the current (2026-12-03) set so a doc that gets deleted
        # or renamed is visible in the test, not just a silent file
        # move. If the set changes deliberately, update this list.
        expected = {
            "COOP_CARRY_CAMERA_JUMP_ROOT_CAUSE_2026-12-03.md",
            "COOP_CARRY_INVISIBLE_STONE_ROOT_CAUSE_2026-12-03.md",
            "COOP_SERVER_CARRIER_HANDOFF_ATOMICITY_2026-12-03.md",
            "COOP_BOAT_RIDER_DEFORMATION_ROOT_CAUSE_2026-12-03.md",
            "COOP_DOOR_BLACK_VOID_AUDIT_2026-12-03.md",
            "COOP_GUEST_CALL_STAGE_LEAK_ON_DOOR_2026-12-03.md",
        }
        present = {p.name for p in _root_cause_docs()}
        missing = expected - present
        self.assertFalse(missing,
            "A 2026-12-03 root-cause doc that this test file pinned "
            "has disappeared. If this is a deliberate rename or "
            f"consolidation, update the expected set: {missing}")


if __name__ == "__main__":
    unittest.main()
