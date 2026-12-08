"""Index: every partial-write status doc has a drift-pin test beside it.

The partial-write-on-error family under docs/status/ grew over
multiple dated audits. Each finding is banked as
`docs/status/*PARTIAL_WRITE*_YYYY-MM-DD.md` and pinned by a
corresponding `tests/*partial_write*_test.py`. This index test
is a cheap tripwire: a new doc without a pin test — or a pin
test without a doc — fails here before it slips through review.

The map covers docs found on 2026-12-05. Add new entries here
(and deliberately remove entries when a cleared doc is archived)
rather than loosening the match.
"""

from __future__ import annotations

import pathlib
import unittest


REPO = pathlib.Path(__file__).resolve().parent.parent
DOCS = REPO / "docs" / "status"
TESTS = REPO / "tests"


# Keep each doc paired with the test that owns its drift pin.
# Doc/test pairs live in pairs; a cleared-family doc ends in
# `*CLEARED*` and gets no drift test of its own.
EXPECTED_PAIRS = {
    "COOP_ACTOR_TRANSFORM_PARTIAL_WRITE_ON_ERROR_2026-12-04.md":
        "coop_actor_transform_partial_write_on_error_test.py",
    "COOP_PROTOCOL_DECODE_INPUT_PARTIAL_WRITE_2026-12-03.md":
        "coop_protocol_decode_input_partial_write_test.py",
    "COOP_PROTOCOL_DECODE_PARTIAL_WRITE_2026-12-03.md":
        "coop_protocol_decode_partial_write_test.py",
    "COOP_PROTOCOL_READ_POSE_PARTIAL_WRITE_2026-12-04.md":
        "coop_protocol_read_pose_partial_write_test.py",
    "COOP_SESSION_STORE_ENCODE_PARTIAL_WRITE_2026-12-03.md":
        "coop_session_store_encode_partial_write_test.py",
}

# A `*CLEARED*` doc records a family that is no longer present.
# It owns no drift-pin test and only needs a cross-family summary.
CLEARED_DOCS = {
    "COOP_RUNTIME_HOST_PARTIAL_WRITE_FAMILY_CLEARED_2026-12-04.md",
}


class PartialWriteFamilyIndexTest(unittest.TestCase):

    def test_every_expected_doc_exists(self) -> None:
        for doc in EXPECTED_PAIRS:
            self.assertTrue(
                (DOCS / doc).exists(),
                f"expected doc missing: docs/status/{doc}",
            )

    def test_every_expected_pin_test_exists(self) -> None:
        for test in EXPECTED_PAIRS.values():
            self.assertTrue(
                (TESTS / test).exists(),
                f"expected pin test missing: tests/{test}",
            )

    def test_every_cleared_doc_exists(self) -> None:
        for doc in CLEARED_DOCS:
            self.assertTrue(
                (DOCS / doc).exists(),
                f"expected cleared-family doc missing: docs/status/{doc}",
            )

    def test_no_orphan_partial_write_doc(self) -> None:
        found = {p.name for p in DOCS.glob("*PARTIAL_WRITE*.md")}
        expected = set(EXPECTED_PAIRS) | CLEARED_DOCS
        orphans = found - expected
        self.assertFalse(
            orphans,
            "new partial-write doc(s) landed without an index entry — "
            "add the pin test and extend EXPECTED_PAIRS or CLEARED_DOCS: "
            f"{sorted(orphans)}",
        )

    def test_no_orphan_partial_write_pin_test(self) -> None:
        found = {p.name for p in TESTS.glob("*partial_write*_test.py")}
        expected = set(EXPECTED_PAIRS.values())
        # family-wide summary test is intentional and owns no doc.
        expected.add("coop_runtime_host_partial_write_family_test.py")
        # entry-sentinel drift pins back the cleared-family doc —
        # it tracks the still-safe baseline, not a specific finding.
        expected.add("coop_runtime_host_partial_write_entry_sentinels_test.py")
        # this index test itself is not a pin test.
        expected.add("coop_partial_write_family_index_test.py")
        orphans = found - expected
        self.assertFalse(
            orphans,
            "new partial-write pin test(s) landed without an index entry — "
            f"extend EXPECTED_PAIRS or the exception list: {sorted(orphans)}",
        )


if __name__ == "__main__":
    unittest.main()
