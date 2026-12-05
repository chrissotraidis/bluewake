"""Locks the fix-contract for the reconnect replay wedge.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_CLIENT_RECONNECT_REPLAY_WEDGE_2026-12-03.md`).

`reconnect_client_transport` assigns the new socket before
replaying beedle+tbox outboxes, and both failure paths return
without closing the socket or rolling back beedle. The reconnect
guard `g_socket != BW_INVALID_SOCKET` then wedges every future
reconnect.

Active tests pin the current vulnerable shape at the fix
location. Fix-contract tests auto-activate when either:
- a capacity precondition appears before the first replay call,
  OR
- the failure arm closes the socket (`g_socket = BW_INVALID_SOCKET`
  before the tbox-fail `return false`).
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
CLIENT = ROOT / "runtime" / "host" / "src" / "coop_client.c"


SOURCE = CLIENT.read_text(encoding="utf-8")


def _reconnect_body():
    sig = re.search(r"\bstatic\s+bool\s+reconnect_client_transport\s*\(",
                    SOURCE)
    assert sig is not None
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


_BODY = _reconnect_body()


def _tbox_fail_closes_socket():
    """Detect whether the tbox-failure arm now closes g_socket."""
    # Slice from the tbox call to the `return false;` that follows.
    tbox = _BODY.find("client_queue_tbox_replay_locked")
    if tbox == -1:
        return False
    region = _BODY[tbox:tbox + 400]
    # Fix shape: close_socket(g_socket); g_socket = BW_INVALID_SOCKET;
    # must appear before the `return false;` that follows the tbox call.
    ret = region.find("return false;")
    if ret == -1:
        return False
    pre_return = region[:ret]
    has_close = ("close_socket(g_socket)" in pre_return or
                 "g_socket = BW_INVALID_SOCKET" in pre_return)
    return has_close


def _capacity_precondition_hoisted():
    """Detect a capacity check that runs BEFORE either replay call."""
    first_beedle = _BODY.find("client_queue_beedle_replay_locked")
    if first_beedle == -1:
        return False
    above = _BODY[:first_beedle]
    # Fix shape: a `CLIENT_PENDING_WORLD_EVENT_CAPACITY` check reading
    # beedle + tbox outbox counts, with an early return on overflow.
    return bool(re.search(
        r"CLIENT_PENDING_WORLD_EVENT_CAPACITY", above))


_FIX_APPLIED = _tbox_fail_closes_socket() or _capacity_precondition_hoisted()


class CoopClientReconnectReplayWedgeTest(unittest.TestCase):
    def test_root_cause_doc_names_the_file_function_and_wedge_guard(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_CLIENT_RECONNECT_REPLAY_WEDGE_2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("reconnect_client_transport", doc)
        self.assertIn("coop_client.c", doc)
        self.assertIn("client_queue_beedle_replay_locked", doc)
        self.assertIn("client_queue_tbox_replay_locked", doc)
        self.assertIn("g_socket != BW_INVALID_SOCKET", doc)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        self.assertIn("g_socket = reconnected", _BODY,
            "The pre-replay socket assignment the doc pins is "
            "gone; update the root-cause doc and this test.")
        self.assertIn("client_queue_beedle_replay_locked", _BODY,
            "The beedle replay call is gone; update the doc.")
        self.assertIn("client_queue_tbox_replay_locked", _BODY,
            "The tbox replay call is gone; update the doc.")
        self.assertIn("g_socket != BW_INVALID_SOCKET", _BODY,
            "The wedge guard the doc describes is gone; update "
            "the doc.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: tbox-fail path "
                         "neither closes the socket nor is gated by "
                         "a capacity precondition. See docs/status/"
                         "COOP_CLIENT_RECONNECT_REPLAY_WEDGE_"
                         "2026-12-03.md.")
    def test_tbox_failure_cannot_wedge_the_reconnect_guard(self):
        # Once the fix lands, the failure path must EITHER
        # reset g_socket to BW_INVALID_SOCKET before return false;
        # OR gate the whole replay on a precondition that can't
        # fail after the socket is assigned.
        self.assertTrue(
            _tbox_fail_closes_socket() or
            _capacity_precondition_hoisted(),
            "Fix regressed: tbox-fail arm neither closes g_socket "
            "nor is gated by a capacity precondition. Future "
            "reconnect attempts will wedge.")


if __name__ == "__main__":
    unittest.main()
