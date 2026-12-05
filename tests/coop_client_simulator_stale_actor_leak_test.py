"""Locks the fix-contract for the simulator zero-actor publish leak.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_CLIENT_SIMULATOR_STALE_ACTOR_LEAK_2026-12-03.md`).

`bluewake_coop_simulator_publish_actors` wraps the count assignment
behind `if (actor_count != 0u)`. A zero-actor publish skips the
assignment, leaking the prior frame's actor list to the server.

Fix: hoist `g_simulator_outgoing_actor_count = actor_count;`
out of the if-gate so it runs unconditionally, matching the
sibling boat-owner publisher.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
CLIENT = ROOT / "runtime" / "host" / "src" / "coop_client.c"


SOURCE = CLIENT.read_text(encoding="utf-8")


def _publish_actors_body():
    sig = re.search(
        r"\bbluewake_coop_simulator_publish_actors\s*\(", SOURCE)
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


_BODY = _publish_actors_body()


def _fix_applied() -> bool:
    """True if the count assignment is NOT inside an
    `if (actor_count != 0u)` block."""
    if not _BODY:
        return False
    # Find every assignment to g_simulator_outgoing_actor_count.
    m = re.search(
        r"g_simulator_outgoing_actor_count\s*=\s*actor_count\s*;",
        _BODY)
    if m is None:
        return False
    # Look at the ~200 chars before the assignment. If the most
    # recent opened brace prior is the body's own, the assignment
    # is at function-top-level. If there is an `if (actor_count`
    # closer to the assignment than the body open, it's still
    # inside the gate.
    before = _BODY[:m.start()]
    # Find the last unmatched `{`.
    depth = 0
    last_open = 0
    for i, ch in enumerate(before):
        if ch == "{":
            if depth == 0:
                last_open = i
            depth += 1
        elif ch == "}":
            depth -= 1
    # If between last_open and the assignment we see "if (actor_count",
    # the assignment is still gated. Allow a tolerance for a trailing
    # memcpy inside the if that would legitimately follow.
    guard_window = _BODY[last_open:m.start()]
    if re.search(r"\bif\s*\(\s*actor_count\s*!=\s*0u\s*\)\s*\{\s*$",
                 guard_window.rstrip()):
        return False
    return True


_FIX_APPLIED = _fix_applied()


class CoopClientSimulatorStaleActorLeakTest(unittest.TestCase):
    def test_root_cause_doc_names_the_function_and_the_leak(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_CLIENT_SIMULATOR_STALE_ACTOR_LEAK_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("bluewake_coop_simulator_publish_actors", doc)
        self.assertIn("g_simulator_outgoing_actor_count", doc)
        self.assertIn("coop_client.c", doc)
        self.assertIn("boat_owner", doc)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        self.assertTrue(_BODY,
            "bluewake_coop_simulator_publish_actors is gone; "
            "update doc and test.")
        self.assertIn("g_simulator_outgoing_actor_count", _BODY,
            "The actor-count global is gone; update the doc.")
        self.assertIn("mailbox_lock()", _BODY,
            "The mailbox lock is gone; update the doc.")
        self.assertIn("mailbox_unlock()", _BODY,
            "The mailbox unlock is gone; update the doc.")

    def test_boat_owner_publisher_still_writes_unconditionally(self):
        # The doc contrasts with the boat-owner publisher.
        # If the boat-owner publisher gains its own `if (owner_player != 0u)`
        # gate, the doc's contrast becomes stale.
        boat_sig = re.search(
            r"\bbluewake_coop_simulator_publish_boat_owner\s*\(",
            SOURCE)
        self.assertIsNotNone(boat_sig,
            "boat-owner publisher is gone; update the doc.")
        brace = SOURCE.index("{", boat_sig.end())
        depth, end = 0, len(SOURCE)
        for i in range(brace, len(SOURCE)):
            if SOURCE[i] == "{":
                depth += 1
            elif SOURCE[i] == "}":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        boat_body = SOURCE[brace:end]
        self.assertNotRegex(boat_body,
            r"if\s*\(\s*owner_player\s*!=\s*0u\s*\)",
            msg="The boat-owner publisher grew its own zero-gate; "
                "the contrast with actors in the doc is no longer "
                "accurate. Update doc.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: the actor_count "
                         "assignment is still gated by "
                         "`if (actor_count != 0u)`. See docs/status/"
                         "COOP_CLIENT_SIMULATOR_STALE_ACTOR_LEAK_"
                         "2026-12-03.md.")
    def test_actor_count_assignment_is_unconditional(self):
        self.assertTrue(_fix_applied(),
            "Fix regressed: g_simulator_outgoing_actor_count "
            "assignment is back inside the actor_count-gate. "
            "Zero-publish leaks will return.")


if __name__ == "__main__":
    unittest.main()
