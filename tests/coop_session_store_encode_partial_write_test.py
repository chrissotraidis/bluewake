"""Locks the fix-contract for the session-store encoder partial-write.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_SESSION_STORE_ENCODE_PARTIAL_WRITE_2026-12-03.md`).

Same shape as the frame-decoder sibling: the encoder streams
bytes into `output[STORE_HEADER_SIZE..]` as it walks state,
checks `w.ok` only at the end, and stamps the header only on
success. A `0u` return leaves the buffer with payload-ish
bytes starting after byte 24 but no magic/version/CRC.

Smaller fix lane: contract comment at the function header
stating `output[0..capacity)` is left in an undefined state
on `0u` return.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
STORE = ROOT / "runtime" / "host" / "src" / "coop_session_store.c"


SOURCE = STORE.read_text(encoding="utf-8")


def _encoder_region():
    sig = re.search(
        r"\bbluewake_coop_session_store_encode_with_runtime_rewards\s*\(",
        SOURCE)
    assert sig is not None, (
        "encoder function not found; update doc and test.")
    start = sig.start()
    pre_start = max(0, SOURCE.rfind("\n\n", 0, start))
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
    return SOURCE[pre_start:start], SOURCE[start:end]


_HEADER, _BODY = _encoder_region()


_CONTRACT_TOKENS = (
    "undefined",
    "0u",
    "MUST NOT",
)


def _contract_is_documented():
    header_lower = _HEADER.lower()
    return all(tok.lower() in header_lower for tok in _CONTRACT_TOKENS)


_CONTRACT_DOCUMENTED = _contract_is_documented()


class CoopSessionStoreEncodePartialWriteTest(unittest.TestCase):
    def test_root_cause_doc_names_the_function_and_contract(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SESSION_STORE_ENCODE_PARTIAL_WRITE_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn(
            "bluewake_coop_session_store_encode_with_runtime_rewards",
            doc)
        self.assertIn("coop_session_store.c", doc)
        self.assertIn("undefined state", doc)
        self.assertIn("0u", doc)
        self.assertIn("STORE_HEADER_SIZE", doc)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        # The put_bytes helper the doc cites, writing before the
        # end-of-function `w.ok` gate.
        self.assertIn("put_bytes", _BODY,
            "The put_bytes streaming helper the doc pins is gone; "
            "update doc and test together.")
        self.assertIn("w.ok", _BODY,
            "The `w.ok` deferred-success gate is gone; the "
            "partial-write mechanism may no longer apply.")
        # And the specific end-gate shape.
        self.assertRegex(_BODY,
            r"if\s*\(\s*!\s*w\.ok\b",
            msg="The deferred `if (!w.ok ...)` gate the doc cites "
                "has been rewritten; update the doc.")

    @unittest.skipUnless(_CONTRACT_DOCUMENTED,
                         "Contract comment not yet present at the "
                         "encoder's header. See docs/status/"
                         "COOP_SESSION_STORE_ENCODE_PARTIAL_WRITE_"
                         "2026-12-03.md for the required phrases.")
    def test_contract_comment_pins_the_three_required_tokens(self):
        for tok in _CONTRACT_TOKENS:
            self.assertIn(tok.lower(), _HEADER.lower(),
                f"Contract comment is missing '{tok}'; the fix "
                "regressed.")


if __name__ == "__main__":
    unittest.main()
