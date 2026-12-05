"""Drift-pinner for the cleared tbox outbox.

The companion doc
`docs/status/COOP_TBOX_OUTBOX_CLEARED_2026-12-04.md` records
that `runtime/host/src/coop_tbox_outbox.c` is sound across
canonical-record dedup, stale-safe acknowledge, and the CRC
persistence format. This test pins the invariants the audit
relied on; a regression should break this test and force a
re-read of the cleared doc.
"""

from __future__ import annotations

import pathlib
import re
import unittest


_REPO = pathlib.Path(__file__).resolve().parents[1]
_SRC = _REPO / "runtime" / "host" / "src" / "coop_tbox_outbox.c"


class TboxOutboxClearedDrift(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.text = _SRC.read_text(encoding="utf-8")

    def test_file_present(self) -> None:
        self.assertTrue(
            _SRC.exists(), f"missing source anchor: {_SRC}")

    def test_canonical_strips_identity(self) -> None:
        """`canonical_record` must zero per-emit identity bits.

        Dedup only works if two emits of the same receipt produce
        identical bytes regardless of the per-emit event_id and
        origin_slot.
        """
        self.assertRegex(
            self.text,
            r"canonical\.event_id\s*=\s*1u\s*;",
            "canonical_record must pin event_id to 1 before encode")
        self.assertRegex(
            self.text,
            r"canonical\.origin_slot\s*=\s*0u\s*;",
            "canonical_record must pin origin_slot to 0 before encode")

    def test_same_receipt_compares_bytes(self) -> None:
        """Dedup compares canonicalized record bytes."""
        self.assertRegex(
            self.text,
            r"memcmp\s*\(\s*a_record\s*,\s*b_record\s*,"
            r"\s*sizeof\s*\(\s*a_record\s*\)\s*\)\s*==\s*0",
            "same_receipt must compare the two canonical records byte-for-byte")

    def test_append_dedup_before_capacity(self) -> None:
        """Dedup must run before capacity rejection.

        A repeat emit of an already-stored receipt must succeed
        (idempotent) even if the outbox is at capacity.
        """
        append_body = re.search(
            r"bluewake_coop_tbox_outbox_append\s*\([^)]*\)\s*\{(.*?)\}\s*\n",
            self.text, re.DOTALL)
        self.assertIsNotNone(append_body, "append body not found")
        body = append_body.group(1)
        dedup_idx = body.find("same_receipt")
        cap_idx = body.find(
            "outbox->count >= BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY")
        self.assertGreaterEqual(dedup_idx, 0, "dedup loop missing")
        self.assertGreaterEqual(cap_idx, 0, "capacity check missing")
        self.assertLess(
            dedup_idx, cap_idx,
            "dedup must run before capacity rejection")

    def test_acknowledge_stale_safe(self) -> None:
        """Acknowledge returns true on a miss (idempotent)."""
        ack_body = re.search(
            r"bluewake_coop_tbox_outbox_acknowledge\s*\([^)]*\)\s*\{(.*?)\n\}",
            self.text, re.DOTALL)
        self.assertIsNotNone(ack_body, "acknowledge body not found")
        # The function ends with `return true;` AFTER the for loop
        # (the stale-ack-safe miss path).
        body = ack_body.group(1)
        # There are two `return true;` in the body: the hit path inside
        # the loop and the miss path after the loop closes.
        self.assertGreaterEqual(
            body.count("return true;"), 2,
            "acknowledge must have both a hit-path and a miss-path "
            "return true")
        # The final statement before the closing brace must be the
        # miss-path return true.
        self.assertTrue(
            body.rstrip().endswith("return true;"),
            "acknowledge must fall through the for loop to `return true;` "
            "on miss")

    def test_crc_offset_zeroed_for_crc(self) -> None:
        """The CRC slot (offset 12..15) is zeroed during compute."""
        self.assertRegex(
            self.text,
            r"i\s*>=\s*CRC_OFFSET\s*&&\s*i\s*<\s*CRC_OFFSET\s*\+\s*4u",
            "CRC must skip its own 4-byte slot")

    def test_stored_event_strips_identity(self) -> None:
        """Appended events store event_id=0 and origin_slot=0.

        This keeps the on-disk form canonical and prevents per-emit
        identifiers from leaking into the retained set.
        """
        self.assertRegex(
            self.text,
            r"stored\.event_id\s*=\s*0u\s*;",
            "appended event must zero event_id")
        self.assertRegex(
            self.text,
            r"stored\.origin_slot\s*=\s*0u\s*;",
            "appended event must zero origin_slot")

    def test_load_revalidates(self) -> None:
        """Loader runs full validate() before publishing."""
        self.assertRegex(
            self.text,
            r"ok\s*=\s*bluewake_coop_tbox_outbox_validate\s*\(\s*&loaded\s*\)",
            "load must revalidate the decoded outbox before publishing")


if __name__ == "__main__":  # pragma: no cover
    unittest.main()
