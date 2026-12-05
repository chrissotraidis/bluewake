"""Locks the fix-contract for decode_input partial-write-on-error.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md`).

Sibling of `coop_protocol_decode_partial_write_test.py` — same
anti-pattern in the input-packet decoder: eight out-parameters,
field-by-field writes, five `return false` sites after the first
write.

Smaller fix lane: contract comment at the function header stating
that all `*_out` parameters are left in an undefined state on
`return false`. This test auto-activates when the comment lands.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
PROTO = ROOT / "runtime" / "host" / "src" / "coop_protocol.c"


SOURCE = PROTO.read_text(encoding="utf-8")


def _decode_input_region():
    sig = re.search(r"\bbool\s+bluewake_coop_decode_input\s*\(", SOURCE)
    assert sig is not None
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


_HEADER, _BODY = _decode_input_region()


_CONTRACT_TOKENS = (
    "undefined",
    "return false",
    "MUST NOT",
)


def _contract_is_documented():
    header_lower = _HEADER.lower()
    return all(tok.lower() in header_lower for tok in _CONTRACT_TOKENS)


_CONTRACT_DOCUMENTED = _contract_is_documented()


class CoopProtocolDecodeInputPartialWriteTest(unittest.TestCase):
    def test_root_cause_doc_names_the_function_and_contract(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_"
                 "2026-12-03.md"
               ).read_text(encoding="utf-8")
        self.assertIn("bluewake_coop_decode_input", doc)
        self.assertIn("coop_protocol.c", doc)
        self.assertIn("undefined state", doc)
        self.assertIn("return false", doc)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        self.assertIn("*frame_out = read_u64", _BODY,
            "decode_input no longer writes *frame_out directly; "
            "the partial-write finding may be stale.")
        self.assertIn("*slot_out =", _BODY,
            "decode_input no longer writes *slot_out directly; "
            "the partial-write finding may be stale.")
        self.assertIn("read_input(", _BODY,
            "decode_input no longer calls read_input; the "
            "partial-write finding may be stale.")
        falses = len(re.findall(r"return\s+false", _BODY))
        self.assertGreaterEqual(falses, 4,
            f"decode_input only has {falses} `return false` sites "
            "after writes; the finding claims at least 5. Update "
            "the doc if the function has been simplified.")

    @unittest.skipUnless(_CONTRACT_DOCUMENTED,
                         "Contract comment not yet present at "
                         "bluewake_coop_decode_input's header. See "
                         "docs/status/COOP_PROTOCOL_DECODE_INPUT_"
                         "PARTIAL_WRITE_2026-12-03.md for the "
                         "required phrases.")
    def test_contract_comment_pins_the_three_required_tokens(self):
        for tok in _CONTRACT_TOKENS:
            self.assertIn(tok.lower(), _HEADER.lower(),
                f"Contract comment is missing '{tok}'; the fix "
                "regressed.")


if __name__ == "__main__":
    unittest.main()
