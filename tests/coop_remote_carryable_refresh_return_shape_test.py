"""Locks the early-return shape of host_coop_remote_carryable_visual_refresh_begin.

Captured 2026-12-03 from a fork test-coverage audit. The function's
`u32` return doubles as a guest-call start signal: non-zero means
"I started a guest call, suppress draw this retrace"; zero means
"no call started, proceed normally". An accidental `return 1u;` on
an early-exit path would make callers think a call is pending and
skip the regular draw, so a carried prop would vanish on the peer.
This is silent in code review.

This test pins the invariant that every early return in this
function is either `return 0u;` or a `host_coop_guest_call*(...)`
invocation whose return value is the fresh call id.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"


class CoopRemoteCarryableRefreshReturnShapeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = MAIN.read_text(encoding="utf-8")
        start = cls.source.index(
            "static u32 host_coop_remote_carryable_visual_refresh_begin("
        )
        # Function ends at the next top-level `static ` opener at col 0.
        end_match = re.search(r"^static ", cls.source[start + 1:],
                              re.MULTILINE)
        end = (start + 1 + end_match.start()
               if end_match else len(cls.source))
        cls.body = cls.source[start:end]

    def test_function_has_multiple_early_return_sites(self):
        # If there is only one `return` in this function, the invariant
        # is vacuous and the test is uninteresting. Pin the shape.
        return_count = len(re.findall(r"\breturn\s", self.body))
        self.assertGreaterEqual(return_count, 4,
                                "The function used to have many "
                                "early-exit paths; a refactor that "
                                "collapses them all deserves a look.")

    def test_every_early_return_is_zero_or_a_guest_call_start(self):
        # Scan the whole function body for `return <expr>;` sites. An
        # accidental non-zero scalar would silently make the peer
        # suppress a draw that should have proceeded.
        returns = re.findall(r"\breturn\s+([^;]+?);", self.body,
                             re.DOTALL)
        self.assertGreater(len(returns), 0)
        allowed_prefixes = (
            "host_coop_guest_call",
            "host_coop_remote_item_pickup_begin",
        )
        # A `return <local>;` is permitted only when the local was
        # just assigned from an allowed-prefix expression. Capture
        # the identifiers we have established as "holds a guest-call
        # start result" by reading their assignment line.
        guest_call_locals = set()
        for match in re.finditer(
                r"const\s+u32\s+(\w+)\s*=\s*([A-Za-z_][\w]*)\(", self.body):
            if any(match.group(2).startswith(prefix)
                   for prefix in allowed_prefixes):
                guest_call_locals.add(match.group(1))
        for raw in returns:
            # Normalise whitespace/newlines inside the return expression.
            expression = re.sub(r"\s+", " ", raw).strip()
            if expression == "0u":
                continue
            if any(expression.startswith(prefix)
                   for prefix in allowed_prefixes):
                continue
            if expression in guest_call_locals:
                continue
            self.fail(
                f"unexpected early return in "
                f"host_coop_remote_carryable_visual_refresh_begin: "
                f"{expression!r}. Early returns here must be `0u`, "
                f"a guest-call-start expression, or a local that "
                f"holds one (today: {sorted(guest_call_locals)!r}). "
                f"A scalar non-zero return would make the caller "
                f"suppress a draw that should have proceeded.")

    def test_no_return_true_or_return_false_slipped_in(self):
        # Guard against a bool-returning refactor landing here —
        # the function returns `u32`, not `bool`.
        self.assertNotIn("return true;", self.body)
        self.assertNotIn("return false;", self.body)


if __name__ == "__main__":
    unittest.main()
