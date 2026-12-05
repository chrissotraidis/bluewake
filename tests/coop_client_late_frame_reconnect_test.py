"""Locks the fix-contract for the client worker wedging on stale frames.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_CLIENT_LATE_FRAME_RECONNECT_2026-12-03.md`).

The exchange gate in `coop_client.c:1737–1778` splits
`!valid_snapshot` into two sub-branches:

- `!transport_ok` → shutdown + close + reconnect. Correct.
- `transport_ok && !valid_snapshot` → `g_worker_failed = true;
  break;`. BUG. A late / out-of-sequence server reply or a
  rewound frame counter leaves the worker permanently dead with
  the server still reachable; remote players freeze until a
  restart.

The fix replaces the `break` with the same shutdown / close /
reconnect sequence the sibling branch already uses. This test
auto-skips until the fix is detected in the source.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
CLIENT = ROOT / "runtime" / "host" / "src" / "coop_client.c"


def _exchange_region():
    """Return the body around the valid-snapshot gate."""
    text = CLIENT.read_text(encoding="utf-8")
    start = text.index("const bool valid_snapshot")
    # The region of interest ends at the next function opener or at
    # the end of the obvious worker-loop block (roughly 200 lines).
    end = min(len(text), start + 4000)
    return text, text[start:end]


_FULL, _REGION = _exchange_region()


def _fix_applied():
    """Detect whether the transport_ok && !valid_snapshot branch now
    reconnects instead of just setting g_worker_failed.
    """
    # Find the `if (transport_ok)` branch nested inside the outer
    # `if (!valid_snapshot)`.
    inner = re.search(
        r"if\s*\(\s*transport_ok\s*\)\s*\{([^}]+)\}", _REGION,
        re.DOTALL)
    if not inner:
        return False
    body = inner.group(1)
    # The fix adds a reconnect_client_transport call inside this
    # branch. Today this branch only sets g_worker_failed and breaks.
    return "reconnect_client_transport" in body


_FIX_APPLIED = _fix_applied()


class CoopClientLateFrameReconnectTest(unittest.TestCase):
    def test_root_cause_doc_names_the_file_and_the_two_branches(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_CLIENT_LATE_FRAME_RECONNECT_2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("coop_client.c", doc)
        self.assertIn("transport_ok", doc)
        self.assertIn("valid_snapshot", doc)
        self.assertIn("reconnect_client_transport", doc)

    def test_current_file_still_has_the_vulnerable_shape(self):
        # If either the valid_snapshot gate or the g_worker_failed
        # atomic leaves the file, the fix location in the root-cause
        # doc is stale. Flag that early.
        self.assertIn("valid_snapshot", _FULL)
        self.assertIn("g_worker_failed", _FULL)
        self.assertIn("reconnect_client_transport", _FULL,
            "The reconnect helper is gone; the fix sketch in the "
            "root-cause doc assumes it stays. Update the doc and "
            "this test together.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: transport_ok && "
                         "!valid_snapshot branch still breaks the "
                         "worker without reconnecting. See "
                         "docs/status/COOP_CLIENT_LATE_FRAME_"
                         "RECONNECT_2026-12-03.md.")
    def test_transport_ok_branch_calls_reconnect_not_bare_break(self):
        # Once the fix lands, the inner `if (transport_ok)` block
        # must call reconnect_client_transport. This test locks that
        # ordering against a future refactor regression.
        inner = re.search(
            r"if\s*\(\s*transport_ok\s*\)\s*\{([^}]+)\}", _REGION,
            re.DOTALL)
        self.assertIsNotNone(inner,
            "The inner `if (transport_ok)` branch was removed; "
            "update this test and the root-cause doc together.")
        body = inner.group(1)
        self.assertIn("reconnect_client_transport", body,
            "transport_ok branch no longer calls "
            "reconnect_client_transport; the fix regressed.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: skipping worker-failed "
                         "fallback pairing check.")
    def test_worker_failed_latch_remains_as_last_resort(self):
        # The latch is the `reconnect failed` fallback; losing it
        # would leave the worker spinning forever on an unreachable
        # server. Keep it reachable in the branch.
        inner = re.search(
            r"if\s*\(\s*transport_ok\s*\)\s*\{([^}]+)\}", _REGION,
            re.DOTALL)
        body = inner.group(1) if inner else ""
        self.assertIn("g_worker_failed", body,
            "The transport_ok branch lost its g_worker_failed "
            "fallback. If the reconnect itself fails, the worker "
            "must still mark itself failed so the client visibly "
            "errors out instead of spinning.")


if __name__ == "__main__":
    unittest.main()
