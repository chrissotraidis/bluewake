"""Locks the fix-contract for pig-hit queue-FULL conflated with invalid.

Captured 2026-12-04 (see
`docs/status/COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_REJECTED_2026-12-04.md`).

The PIG_HIT_RESULT handler in coop_server.c combines a
proposal-lookup failure and an authority-queue FULL failure
into a single `valid = duplicate || (A && B)` expression and
terminal-rejects both. Transient queue-FULL is silently
retired from the client FIFO.

Fix: distinguish the two and route queue-FULL to RETRY_LATER
without advancing world_event_acknowledged.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "windows" / "src" / "coop_server.c"

SOURCE = SERVER.read_text(encoding="utf-8")


def _handler_slice() -> str | None:
    """Return the text from the PIG_HIT_RESULT handler's opening
    through its terminating `continue;`."""
    start_m = re.search(
        r"if\s*\(\s*proposal\.kind\s*==\s*"
        r"BLUEWAKE_COOP_WORLD_PIG_HIT_RESULT\s*\)\s*\{",
        SOURCE)
    if start_m is None:
        return None
    depth = 0
    start = start_m.end() - 1
    for i in range(start, len(SOURCE)):
        c = SOURCE[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return SOURCE[start:i + 1]
    return None


_SLICE = _handler_slice()


VULNERABLE_RE = re.compile(
    r"const\s+bool\s+valid\s*=\s*duplicate\s*\|\|\s*"
    r"\(\s*pig_hit_result_command_locked\s*\([^)]*\)\s*&&\s*"
    r"queue_pig_hit_command_locked\s*\([^)]*\)\s*\)\s*;",
    re.DOTALL)


def _vulnerable_shape_present(slice_text: str) -> bool:
    if slice_text is None:
        return False
    return bool(VULNERABLE_RE.search(slice_text))


def _fix_applied_shape(slice_text: str) -> bool:
    """Detect either:
    - A separate branch (two if-conditions on the two predicates
      and distinct `continue` paths), OR
    - A reference to a RETRY_LATER world-event-result variant.
    """
    if slice_text is None:
        return False
    if "RETRY_LATER" in slice_text:
        return True
    # Separate-branch shape: both predicates appear as standalone
    # if-conditions, not as one && expression.
    lookup_standalone = re.search(
        r"if\s*\(\s*!?\s*pig_hit_result_command_locked\s*\(",
        slice_text)
    queue_standalone = re.search(
        r"if\s*\(\s*!?\s*queue_pig_hit_command_locked\s*\(",
        slice_text)
    return lookup_standalone is not None and \
           queue_standalone is not None


_FIX_APPLIED = _SLICE is not None and _fix_applied_shape(_SLICE)


class CoopServerPigHitQueueFullConflatedTest(unittest.TestCase):
    def test_root_cause_doc_names_the_handler_and_primitive(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_"
                 "REJECTED_2026-12-04.md"
               ).read_text(encoding="utf-8")
        self.assertIn("queue_pig_hit_command_locked", doc)
        self.assertIn("pig_hit_result_command_locked", doc)
        self.assertIn("11907", doc)
        self.assertIn("10870", doc)

    def test_handler_slice_still_exists(self):
        self.assertIsNotNone(_SLICE,
            "The PIG_HIT_RESULT handler block is gone or its "
            "shape changed; update doc and test.")

    def test_queue_primitive_still_returns_bool(self):
        self.assertRegex(SOURCE,
            r"queue_pig_hit_command_locked\s*\([^)]*\)\s*\{",
            msg="queue_pig_hit_command_locked is gone; re-verify.")

    @unittest.skipUnless(not _FIX_APPLIED,
                         "Fix applied: handler separates lookup "
                         "failure from queue failure, or routes "
                         "queue failure to RETRY_LATER.")
    def test_vulnerable_shape_still_conflates_the_two_failures(self):
        self.assertTrue(_vulnerable_shape_present(_SLICE),
            "The vulnerable `valid = duplicate || (A && B)` "
            "shape is no longer at the documented location. If "
            "the fix landed, _FIX_APPLIED should have caught it.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: queue-FULL is "
                         "still conflated with invalid-hit. See "
                         "docs/status/COOP_SERVER_PIG_HIT_"
                         "QUEUE_FULL_CONFLATED_REJECTED_"
                         "2026-12-04.md.")
    def test_handler_distinguishes_queue_full_from_invalid(self):
        self.assertFalse(_vulnerable_shape_present(_SLICE),
            "Fix regressed: handler collapsed back to the single "
            "`duplicate || (A && B)` expression. Queue-FULL will "
            "again terminal-reject legitimate pig hits.")


if __name__ == "__main__":
    unittest.main()
