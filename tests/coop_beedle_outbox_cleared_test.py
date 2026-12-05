"""Drift-pinner for the cleared beedle outbox.

The companion doc
`docs/status/COOP_BEEDLE_OUTBOX_CLEARED_2026-12-04.md`
records that `runtime/host/src/coop_beedle_outbox.c` is sound
across its mutator discipline and persistence format. This
test pins the invariants the audit relied on; a regression in
any of them should break this test and force a re-read of the
cleared doc.
"""

from __future__ import annotations

import pathlib
import re
import unittest


_REPO = pathlib.Path(__file__).resolve().parents[1]
_SRC = _REPO / "runtime" / "host" / "src" / "coop_beedle_outbox.c"


class BeedleOutboxClearedDrift(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.text = _SRC.read_text(encoding="utf-8")

    def test_file_present(self) -> None:
        self.assertTrue(
            _SRC.exists(), f"missing source anchor: {_SRC}")

    def test_staged_copy_on_append(self) -> None:
        """Both append paths stage into `next` and only then publish.

        Drops of this pattern would re-open the partial-write
        family on a transient failure between fields.
        """
        appends = re.findall(
            r"\b(bluewake_coop_beedle_outbox_append"
            r"(?:_transaction(?:_with_unit_price)?)?)\b",
            self.text)
        # Three public append symbols: append, append_transaction,
        # append_transaction_with_unit_price (and their calls).
        self.assertGreaterEqual(
            len(set(appends)), 3,
            "expected three append entry points")
        # Each must stage a copy before mutation.
        staged_assignments = re.findall(
            r"BlueWakeCoopBeedleOutbox\s+next\s*=\s*\*outbox\s*;",
            self.text)
        self.assertGreaterEqual(
            len(staged_assignments), 2,
            "append paths must stage `next = *outbox;` before mutating")

    def test_validate_gates_mutators(self) -> None:
        """Every public mutator opens with a validate() check."""
        # Match the appearance of the validator call near the top
        # of each public mutator body.
        calls = re.findall(
            r"!bluewake_coop_beedle_outbox_validate\s*\(\s*outbox\s*\)",
            self.text)
        # Append (point), append_transaction, append_with_unit_price,
        # acknowledge, acknowledge_points_through, acknowledge_trade,
        # get_trade_phase, set_trade_phase — 8 mutators/readers.
        # (append_transaction delegates to _with_unit_price, so a single
        #  validate suffices there; counted once.)
        self.assertGreaterEqual(
            len(calls), 7,
            "at least 7 mutator/reader entry points must gate on "
            "validate(outbox)")

    def test_trade_phase_fsm_whitelisted(self) -> None:
        """The phase transitions are an explicit whitelist."""
        # The allowed-pair expression lives in set_trade_phase.
        self.assertIn(
            "BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING",
            self.text)
        self.assertIn(
            "BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED",
            self.text)
        self.assertIn(
            "BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_COMMIT_REQUESTED",
            self.text)
        self.assertIn(
            "BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED",
            self.text)
        # The guard clause rejects anything not in the allowed table.
        self.assertRegex(
            self.text,
            r"if\s*\(\s*!allowed\s*\)\s*return\s+false\s*;",
            "trade-phase FSM must reject un-whitelisted transitions")

    def test_crc_offset_zeroed_for_crc(self) -> None:
        """The CRC slot (offset 20..23) is zeroed during compute."""
        self.assertRegex(
            self.text,
            r"i\s*>=\s*20u\s*&&\s*i\s*<\s*24u\s*\?\s*0u\s*:\s*data\[i\]",
            "CRC must skip its own 4-byte slot")

    def test_version_whitelist(self) -> None:
        """Loader must accept exactly versions 1, 2, 3 — no drift."""
        for ver in ("1u", "2u", "3u"):
            self.assertIn(
                f"prefix[8] == {ver}", self.text,
                f"version {ver} must remain supported")

    def test_monotonic_ack_cuts_head(self) -> None:
        """`_acknowledge` is head-based batch retire."""
        self.assertRegex(
            self.text,
            r"while\s*\(\s*remove\s*<\s*outbox->count\s*&&\s*"
            r"outbox->operations\[remove\]\.operation_id\s*<=\s*"
            r"operation_id\s*\)",
            "acknowledge must scan from the head using <= operation_id")


if __name__ == "__main__":  # pragma: no cover
    unittest.main()
