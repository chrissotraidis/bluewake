"""Locks the fix-contract for bomb/beedle txn-ledger FULL conflation.

Captured 2026-12-04 (see
`docs/status/COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_REJECTED_2026-12-04.md`).

Both `bomb_transaction_apply_locked` and
`beedle_transaction_apply_locked` return `bool` where
`false` collapses permanent failure (bad proposal, missing
session-store, reducer-not-ready) and transient failure
(txn-ledger FULL) into one terminal REJECTED in the handler.

Fix: tri-state primitive return + RETRY_LATER variant in
the two handlers.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "windows" / "src" / "coop_server.c"

SOURCE = SERVER.read_text(encoding="utf-8")


def _function_slice(name: str) -> str | None:
    m = re.search(
        rf"\bstatic\s+\w+\s+{re.escape(name)}\s*\([^)]*\)\s*\{{",
        SOURCE, re.DOTALL)
    if m is None:
        return None
    depth = 0
    start = m.end() - 1
    for i in range(start, len(SOURCE)):
        c = SOURCE[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return SOURCE[start:i + 1]
    return None


_BOMB_SLICE = _function_slice("bomb_transaction_apply_locked")
_BEEDLE_SLICE = _function_slice("beedle_transaction_apply_locked")


def _handler_slice(kind_pattern: str) -> str | None:
    m = re.search(
        rf"if\s*\(\s*proposal\.kind\s*==\s*{kind_pattern}",
        SOURCE)
    if m is None:
        return None
    # Walk back to the opening brace of the if-block.
    brace_m = re.search(r"\{", SOURCE[m.end():])
    if brace_m is None:
        return None
    start = m.end() + brace_m.start()
    depth = 0
    for i in range(start, len(SOURCE)):
        c = SOURCE[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return SOURCE[start:i + 1]
    return None


_BOMB_HANDLER = _handler_slice("BLUEWAKE_COOP_WORLD_BOMB_RESERVE")
_BEEDLE_HANDLER = _handler_slice(
    "BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE")


def _conflation_present_in_handler(slice_text: str) -> bool:
    if slice_text is None:
        return False
    # Vulnerable shape: `const bool accepted = *_transaction_apply_locked(...)`
    # followed by ack-advance and single-bool REJECTED mapping.
    return bool(re.search(
        r"const\s+bool\s+accepted\s*=\s*\w+_transaction_apply_locked",
        slice_text))


def _fix_applied_shape() -> bool:
    """Detect either a tri-state enum return, or a RETRY_LATER
    branch in either handler slice."""
    for slice_text in (_BOMB_SLICE, _BEEDLE_SLICE,
                       _BOMB_HANDLER, _BEEDLE_HANDLER):
        if slice_text is None:
            continue
        if "RETRY_LATER" in slice_text:
            return True
        if re.search(r"TXN_(RETRY_LATER|FULL|TRANSIENT)", slice_text):
            return True
    return False


_FIX_APPLIED = _fix_applied_shape()


class CoopServerTxnLedgerFullConflatedTest(unittest.TestCase):
    def test_doc_names_both_primitives_and_handlers(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_"
                 "REJECTED_2026-12-04.md"
               ).read_text(encoding="utf-8")
        self.assertIn("bomb_transaction_apply_locked", doc)
        self.assertIn("beedle_transaction_apply_locked", doc)
        self.assertIn("BOMB_TXN_LEDGER_CAPACITY", doc)
        self.assertIn("11850", doc)
        self.assertIn("11867", doc)

    def test_primitives_still_exist(self):
        self.assertIsNotNone(_BOMB_SLICE,
            "bomb_transaction_apply_locked is gone; update doc.")
        self.assertIsNotNone(_BEEDLE_SLICE,
            "beedle_transaction_apply_locked is gone; update doc.")

    def test_bomb_ledger_full_check_still_present(self):
        self.assertIsNotNone(_BOMB_SLICE)
        self.assertRegex(_BOMB_SLICE,
            r"BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY",
            msg="The bomb-ledger FULL check constant is gone; "
                "re-verify the mechanism.")

    def test_handlers_still_exist(self):
        self.assertIsNotNone(_BOMB_HANDLER,
            "BOMB_RESERVE/FINISH handler block is gone.")
        self.assertIsNotNone(_BEEDLE_HANDLER,
            "BEEDLE_TRADE_RESERVE/FINISH handler block is gone.")

    @unittest.skipUnless(not _FIX_APPLIED,
                         "Fix applied: tri-state or RETRY_LATER "
                         "detected in a primitive or handler.")
    def test_both_handlers_still_conflate_on_single_bool(self):
        self.assertTrue(_conflation_present_in_handler(_BOMB_HANDLER),
            "The vulnerable single-bool `accepted` shape is gone "
            "from the BOMB handler but _FIX_APPLIED did not catch "
            "the fix. Update the detector.")
        self.assertTrue(_conflation_present_in_handler(_BEEDLE_HANDLER),
            "The vulnerable single-bool `accepted` shape is gone "
            "from the BEEDLE handler but _FIX_APPLIED did not "
            "catch the fix. Update the detector.")

    @unittest.skipUnless(_FIX_APPLIED,
                         "Fix not yet applied: txn-ledger FULL "
                         "still terminal-rejects legitimate "
                         "transactions. See docs/status/"
                         "COOP_SERVER_TXN_LEDGER_FULL_CONFLATED_"
                         "REJECTED_2026-12-04.md.")
    def test_both_handlers_distinguish_full_from_invalid(self):
        bomb_bad = _conflation_present_in_handler(_BOMB_HANDLER)
        beedle_bad = _conflation_present_in_handler(_BEEDLE_HANDLER)
        self.assertFalse(bomb_bad and beedle_bad,
            "Fix regressed: BOTH handlers reverted to the single-"
            "bool `accepted` shape. Transient ledger-FULL again "
            "terminal-rejects legitimate transactions.")


if __name__ == "__main__":
    unittest.main()
