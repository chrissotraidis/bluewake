"""Drift-pinner for the 'ack-advance without result' mirror pattern.

Every ack-advance site in windows/src/coop_server.c must be paired with
a world_event_result write in the same critical section (same block,
within a narrow line window). A future handler that advances the ack
without writing a result would introduce a worse variant of the
queue-FULL/invalid conflation family: the client advances its FIFO
with no RESULT signal at all, so no retry is possible.

See docs/status/COOP_SERVER_ACK_RESULT_ATOMICITY_CLEARED_2026-12-04.md.
"""

from __future__ import annotations

import os
import re
import unittest


REPO_ROOT = os.path.abspath(
    os.path.join(os.path.dirname(__file__), os.pardir)
)
SERVER_PATH = os.path.join(REPO_ROOT, "windows", "src", "coop_server.c")


def _load_server_source() -> list[str]:
    with open(SERVER_PATH, "r", encoding="utf-8") as fp:
        return fp.read().splitlines()


ACK_WRITE_RE = re.compile(
    r"world_event_acknowledged\[slot\]\s*=\s*"
)
RESULT_WRITE_RE = re.compile(
    r"world_event_result\[slot\]\s*=\s*"
)
RESULT_ID_WRITE_RE = re.compile(
    r"world_event_result_id\[slot\]\s*=\s*"
)


class AckResultAtomicityTest(unittest.TestCase):
    """Every ack-advance write pairs with a result write nearby."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.lines = _load_server_source()

    def _ack_write_lines(self) -> list[int]:
        """Return 1-indexed line numbers of ack-advance *writes* only.

        Excludes lines that reference world_event_acknowledged[slot] on
        the right-hand side (reads inside a comparison).
        """
        out: list[int] = []
        for idx, line in enumerate(self.lines, start=1):
            if ACK_WRITE_RE.search(line):
                out.append(idx)
        return out

    def _result_write_lines(self) -> list[int]:
        out: list[int] = []
        for idx, line in enumerate(self.lines, start=1):
            if RESULT_WRITE_RE.search(line):
                out.append(idx)
        return out

    def _result_id_write_lines(self) -> list[int]:
        out: list[int] = []
        for idx, line in enumerate(self.lines, start=1):
            if RESULT_ID_WRITE_RE.search(line):
                out.append(idx)
        return out

    def test_ack_write_count_pinned(self) -> None:
        """Count pinned at 8 — matches the ack-advance surface map.

        Bumping this count forces review of the new ack-advance site
        against the ack/result pairing invariant below.
        """
        self.assertEqual(
            len(self._ack_write_lines()),
            8,
            msg=(
                "ack-advance write count drifted; a new handler was "
                "likely added. Audit it against the ack/result "
                "pairing and update "
                "COOP_SERVER_ACK_ADVANCE_SURFACE_MAP and "
                "COOP_SERVER_ACK_RESULT_ATOMICITY_CLEARED."
            ),
        )

    def test_result_write_count_pinned(self) -> None:
        """Count pinned at 8 — one result write per ack-advance site."""
        self.assertEqual(
            len(self._result_write_lines()),
            8,
            msg=(
                "world_event_result[slot] write count drifted. A "
                "new result write without an ack-advance is fine "
                "(duplicate replies); losing one is the bug. Audit "
                "and update the cleared doc."
            ),
        )

    def test_each_ack_pairs_with_nearby_result(self) -> None:
        """Every ack-advance has a result write within 15 lines after it.

        15 lines is wider than the current maximum (~11 lines at the
        generic site) but tight enough that a handler which forgets
        the result write would trip this.
        """
        ack_lines = self._ack_write_lines()
        result_lines = set(self._result_write_lines())
        WINDOW = 15
        unpaired: list[int] = []
        for ack in ack_lines:
            if not any(
                ack <= result <= ack + WINDOW
                for result in result_lines
            ):
                unpaired.append(ack)
        self.assertEqual(
            unpaired,
            [],
            msg=(
                f"ack-advance at line(s) {unpaired} has no "
                f"world_event_result[slot] write within {WINDOW} "
                "lines after it. This introduces an 'ack without "
                "result' silent-drop mirror of the queue-FULL "
                "conflation family — see "
                "COOP_SERVER_ACK_RESULT_ATOMICITY_CLEARED_2026-12-04.md"
            ),
        )

    def test_each_ack_pairs_with_nearby_result_id(self) -> None:
        """Every ack-advance has a result_id write within 15 lines after it.

        The triple (acknowledged, result_id, result) is the atomic
        signal to the client. result_id tells the client WHICH event
        the result refers to.
        """
        ack_lines = self._ack_write_lines()
        result_id_lines = set(self._result_id_write_lines())
        WINDOW = 15
        unpaired: list[int] = []
        for ack in ack_lines:
            if not any(
                ack <= rid <= ack + WINDOW
                for rid in result_id_lines
            ):
                unpaired.append(ack)
        self.assertEqual(
            unpaired,
            [],
            msg=(
                f"ack-advance at line(s) {unpaired} has no "
                "world_event_result_id[slot] write nearby. The "
                "client cannot tell WHICH event the result slot "
                "answers without this."
            ),
        )

    def test_generic_site_pair_gate_on_durable_commit_failure(self) -> None:
        """Generic apply-result site gates BOTH ack and result on
        !durable_commit_failure, so a failed durable commit leaves the
        client's FIFO head in place AND no result lands.
        """
        joined = "\n".join(self.lines[12490:12515])
        self.assertIn(
            "!durable_commit_failure",
            joined,
            msg=(
                "Generic site expected to gate on "
                "!durable_commit_failure; the gate moved. Audit the "
                "generic apply-result region (~12495-12511)."
            ),
        )
        # The gate must appear at least twice in the window — once for
        # the ack-advance block, once for the result block.
        occurrences = joined.count("!durable_commit_failure")
        self.assertGreaterEqual(
            occurrences,
            2,
            msg=(
                "Generic site must gate BOTH the ack-advance and the "
                "result write on !durable_commit_failure (paired "
                "skip). Found only "
                f"{occurrences} occurrence(s) in the region."
            ),
        )


if __name__ == "__main__":
    unittest.main()
