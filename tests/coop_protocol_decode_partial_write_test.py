"""Locks the frame_out-undefined-on-false contract for the frame decoder.

Captured 2026-12-03 from a fork audit (see
`docs/status/COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md`).

`bluewake_coop_decode_frame` writes field-by-field into `*frame_out`
and bails with `return false` at any of ~12 validity checks. When
any bail fires after the first few writes, `*frame_out` holds a
mix of this-packet and stale fields. No current caller reads the
output after `false`, so the bug is latent — but the contract is
not documented at the function, so a new caller could reasonably
read from `*frame_out` after `false` and silently consume a
half-written structure.

Smaller fix lane: add a comment block at the function header
making the contract explicit. This test pins both:
  - the vulnerable function shape still exists where the doc says
    (so a refactor that moves/renames the function doesn't leave
    the doc dangling); and
  - once the contract comment is present in source, that exact
    language stays in place.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
PROTO = ROOT / "runtime" / "host" / "src" / "coop_protocol.c"
DOC = (ROOT / "docs" / "status"
       / "COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md")


SOURCE = PROTO.read_text(encoding="utf-8")


def _decode_frame_region():
    """Return the (pre-header-comment, function-body) slice around the
    frame decoder, roughly 200 lines of context above plus the full body.
    """
    sig = re.search(
        r"\bbool\s+bluewake_coop_decode_frame\s*\(", SOURCE)
    assert sig is not None, (
        "bluewake_coop_decode_frame signature not found; "
        "update the doc and this test together.")
    start = sig.start()
    # Pre-header: up to ~40 lines of comment above the signature.
    pre_start = max(0, SOURCE.rfind("\n\n", 0, start))
    # Body: walk braces.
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


_HEADER, _BODY = _decode_frame_region()


# The contract comment, when it lands, must contain these phrases.
# Match flexibly on whitespace and case.
_CONTRACT_TOKENS = (
    "undefined",      # "*frame_out is left in an undefined state"
    "return false",   # the trigger
    "MUST NOT",       # "callers MUST NOT read from frame_out ..."
)


def _contract_is_documented():
    header_lower = _HEADER.lower()
    return all(tok.lower() in header_lower for tok in _CONTRACT_TOKENS)


_CONTRACT_DOCUMENTED = _contract_is_documented()


class CoopProtocolDecodePartialWriteTest(unittest.TestCase):
    def test_root_cause_doc_names_the_file_function_and_contract(self):
        text = DOC.read_text(encoding="utf-8")
        self.assertIn("coop_protocol.c", text)
        self.assertIn("bluewake_coop_decode_frame", text)
        self.assertIn("undefined state", text)
        self.assertIn("return false", text)

    def test_vulnerable_shape_still_exists_at_the_fix_location(self):
        # If the function is no longer field-by-field writing before
        # return false, the finding is stale. These markers guard the
        # doc's claim.
        self.assertIn("frame_out->frame", _BODY,
            "Decoder no longer writes frame_out->frame directly; "
            "the partial-write finding may be stale. Update the "
            "root-cause doc and this test together.")
        self.assertIn("frame_out->simulator_sequence", _BODY,
            "Decoder no longer writes frame_out->simulator_sequence "
            "directly; the partial-write finding may be stale.")
        self.assertIn("return false", _BODY,
            "Decoder no longer bails with `return false`; the "
            "partial-write contract may be obsolete.")
        # There must be at least a few early return-false sites
        # above the final return true. The doc claims ~12.
        falses = len(re.findall(r"return\s+false", _BODY))
        self.assertGreaterEqual(falses, 6,
            f"Decoder only has {falses} `return false` sites; the "
            "doc claims ~12. Update the doc if the function has "
            "been simplified.")

    @unittest.skipUnless(_CONTRACT_DOCUMENTED,
                         "Contract comment not yet present at "
                         "bluewake_coop_decode_frame's header. See "
                         "docs/status/COOP_PROTOCOL_DECODE_PARTIAL_"
                         "WRITE_2026-12-03.md for the exact phrases "
                         "the fix must include.")
    def test_contract_comment_pins_the_three_required_tokens(self):
        # Once the fix lands, these tokens must all appear in the
        # pre-signature comment block. Future refactors that touch
        # the header and drop one of them will fail this test.
        for tok in _CONTRACT_TOKENS:
            self.assertIn(tok.lower(), _HEADER.lower(),
                f"Contract comment is missing required token "
                f"'{tok}'; the fix regressed. See the doc for the "
                "mandatory phrases.")

    @unittest.skipUnless(_CONTRACT_DOCUMENTED,
                         "Contract comment not yet present; skipping "
                         "callers-audit cross-check.")
    def test_no_known_caller_reads_frame_out_after_false(self):
        # When the contract is documented, the callers in this repo
        # must respect it. A regex-level sanity check: no caller
        # pattern like
        #   if (!bluewake_coop_decode_frame(...)) { ... frame_out-> ... }
        # should exist. Walk the host sources and flag any match.
        runtime_host = ROOT / "runtime" / "host" / "src"
        if not runtime_host.exists():
            self.skipTest("runtime/host/src not available in this "
                          "checkout; cross-check cannot run.")
        bad = []
        for c in runtime_host.rglob("*.c"):
            text = c.read_text(encoding="utf-8", errors="replace")
            for m in re.finditer(
                r"if\s*\(\s*!\s*bluewake_coop_decode_frame[^)]*\)"
                r"\s*\{([^}]*)\}",
                text, re.DOTALL,
            ):
                block = m.group(1)
                # The `frame_out` local in the caller is usually
                # named `frame` or `frame_out`. If the failure arm
                # reads from either, flag it.
                if re.search(r"\bframe(_out)?\s*(->|\.)\s*\w", block):
                    bad.append(f"{c.name}@{m.start()}")
        self.assertFalse(bad,
            f"Caller(s) appear to read from the decode output on "
            f"the failure arm: {bad}. That violates the documented "
            "contract; either fix the caller or widen the contract.")


if __name__ == "__main__":
    unittest.main()
