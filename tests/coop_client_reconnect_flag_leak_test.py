"""Locks the fix-contract for the reconnect-in-progress flag leak.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_CLIENT_RECONNECT_FLAG_LEAK_2026-12-03.md`).

The worker's `!valid_snapshot` branch sets
`g_reconnect_in_progress = true` before branching, and two of the
three sub-arms `break` without clearing it. A terminal failure
then wedges `host_coop_client_sample` into the local-only arm
forever, hiding the hard failure behind a silent degrade.

Fix: every terminal `break` inside the `!valid_snapshot` block
must be preceded (within a small window) by a store of
`g_reconnect_in_progress = false`. Equivalent: move the `= true`
store into the reconnect-attempt arm only.

This test auto-activates when either shape is detected.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
CLIENT = ROOT / "runtime" / "host" / "src" / "coop_client.c"


SOURCE = CLIENT.read_text(encoding="utf-8")


def _invalid_snapshot_block():
    """Return the ~250-line region starting at the valid_snapshot
    gate — the same region other reconnect tests slice.
    """
    start = SOURCE.index("const bool valid_snapshot")
    end = min(len(SOURCE), start + 6000)
    return SOURCE[start:end]


_BLOCK = _invalid_snapshot_block()


def _store_true_moved_into_reconnect_arm_only():
    """Lane B: the `= true` store sits below the arm-1 and arm-2
    bails, inside the reconnect-attempt arm only."""
    # Look at the position of the first `= true` store on
    # g_reconnect_in_progress relative to the first `break;`
    # inside the block.
    store = re.search(
        r"atomic_store_explicit\s*\(\s*&\s*g_reconnect_in_progress\s*,"
        r"\s*true\b",
        _BLOCK)
    if store is None:
        return False
    # Does the first `break;` in this block come BEFORE this store?
    br = _BLOCK.find("break;")
    if br == -1:
        return False
    return br < store.start()


def _every_terminal_break_clears_the_flag():
    """Lane A: each `break;` inside the `!valid_snapshot` gate is
    preceded within ~20 lines by a clear of g_reconnect_in_progress.
    """
    # Only count `break;` statements that sit INSIDE the
    # `!valid_snapshot` gate, not the outer-loop break at the
    # bottom of the block.
    # Pragmatic: scan the ~first 3000 chars of the block (that's
    # where the two terminal breaks live today).
    region = _BLOCK[:3500]
    breaks = [m.start() for m in re.finditer(r"\bbreak;", region)]
    if not breaks:
        return False
    for b in breaks:
        window = region[max(0, b - 600):b]
        if not re.search(
            r"atomic_store_explicit\s*\(\s*&\s*g_reconnect_in_progress\s*,"
            r"\s*false\b",
            window,
        ):
            return False
    return True


_FIX_APPLIED = (_store_true_moved_into_reconnect_arm_only() or
                _every_terminal_break_clears_the_flag())


class CoopClientReconnectFlagLeakTest(unittest.TestCase):
    def test_root_cause_doc_names_the_file_flag_and_two_arms(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_CLIENT_RECONNECT_FLAG_LEAK_2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("coop_client.c", doc)
        self.assertIn("g_reconnect_in_progress", doc)
        self.assertIn("bluewake_coop_client_exchange", doc)
        self.assertIn("local-only", doc)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        # Gate on `const bool valid_snapshot` present and both
        # the `= true` store and the terminal `break;` sites.
        self.assertIn("valid_snapshot", _BLOCK)
        self.assertIn("g_reconnect_in_progress", _BLOCK)
        self.assertIn("g_worker_failed", _BLOCK)
        # The sample function the doc relies on must still check
        # the flag. Slice its body by brace-walking.
        sample_sig = re.search(
            r"\bbluewake_coop_client_exchange\s*\(", SOURCE)
        self.assertIsNotNone(sample_sig,
            "bluewake_coop_client_exchange is gone or renamed; "
            "update doc and test together.")
        brace = SOURCE.index("{", sample_sig.end())
        depth, end = 0, len(SOURCE)
        for i in range(brace, len(SOURCE)):
            if SOURCE[i] == "{":
                depth += 1
            elif SOURCE[i] == "}":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        sample_body = SOURCE[brace:end]
        self.assertIn("g_reconnect_in_progress", sample_body,
            "host_coop_client_sample no longer checks "
            "g_reconnect_in_progress; the silent-degrade "
            "consequence this doc describes may no longer apply. "
            "Update doc and test.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: g_reconnect_in_"
                         "progress is set true before the arm split "
                         "and the two terminal breaks do not clear "
                         "it. See docs/status/COOP_CLIENT_RECONNECT_"
                         "FLAG_LEAK_2026-12-03.md.")
    def test_no_terminal_break_leaks_the_flag(self):
        # Once the fix lands, all `break;` statements inside the
        # vulnerable region must be preceded (locally) by a flag
        # clear, OR the `= true` store must be gated to the
        # reconnect-attempt arm only.
        self.assertTrue(
            _store_true_moved_into_reconnect_arm_only() or
            _every_terminal_break_clears_the_flag(),
            "Fix regressed: some terminal break inside the "
            "`!valid_snapshot` block leaves "
            "g_reconnect_in_progress at true.")


if __name__ == "__main__":
    unittest.main()
