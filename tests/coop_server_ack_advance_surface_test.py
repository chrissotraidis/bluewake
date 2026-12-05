"""Pins the server's ack-advance surface map.

Captured 2026-12-04 (see
`docs/status/COOP_SERVER_ACK_ADVANCE_SURFACE_MAP_2026-12-04.md`).

Eight sites in coop_server.c write to
`g_shared_frame.world_event_acknowledged[slot]`. Three are
open findings (BOMB, BEEDLE, PIG_HIT_RESULT); five are
verified correct. A new ack-advance outside this map could
silently introduce a fourth conflation sibling.

This test pins the count. If the count drifts upward, the
map and the docs must be updated.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "windows" / "src" / "coop_server.c"

SOURCE = SERVER.read_text(encoding="utf-8")


ACK_WRITE_RE = re.compile(
    r"g_shared_frame\.world_event_acknowledged\[slot\]\s*=")


# Current expected number of write sites.
EXPECTED_COUNT = 8

# The known good-or-banked line hotspots. Documented so a reviewer
# seeing a drift knows which sites were previously accounted for.
DOCUMENTED_LINES = (11787, 11838, 11857, 11876, 11895,
                    11930, 11963, 12501)


def _ack_write_lines() -> list[int]:
    lines = SOURCE.splitlines()
    return [i for i, line in enumerate(lines, 1)
            if ACK_WRITE_RE.search(line)]


class CoopServerAckAdvanceSurfaceTest(unittest.TestCase):
    def test_map_doc_names_the_pattern_and_the_count(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_SERVER_ACK_ADVANCE_SURFACE_MAP_"
                 "2026-12-04.md"
               ).read_text(encoding="utf-8")
        self.assertIn("world_event_acknowledged[slot]", doc)
        self.assertIn("Eight sites", doc)
        for ln in DOCUMENTED_LINES:
            self.assertIn(str(ln), doc,
                f"The ack-advance map no longer names line {ln}; "
                "update the doc.")

    def test_ack_advance_count_matches_the_map(self):
        lines = _ack_write_lines()
        self.assertEqual(
            len(lines), EXPECTED_COUNT,
            f"Ack-advance site count changed: expected "
            f"{EXPECTED_COUNT}, found {len(lines)} at {lines}. "
            "Either update the ack-advance surface map doc and "
            "this test, or verify the new site is not a new "
            "transient/permanent conflation sibling (see "
            "COOP_SERVER_PIG_HIT_QUEUE_FULL_CONFLATED_"
            "REJECTED_2026-12-04.md for the pattern).")

    def test_every_documented_line_is_near_an_ack_write(self):
        found = set(_ack_write_lines())
        # Allow +/- 3 lines of drift for whitespace churn, as long
        # as each documented line is near at least one real write.
        for doc_line in DOCUMENTED_LINES:
            nearby = any(abs(f - doc_line) <= 3 for f in found)
            self.assertTrue(nearby,
                f"Documented ack-advance line {doc_line} no "
                f"longer corresponds to a real write site "
                f"(nearest writes: {sorted(found)}). Update the "
                "map doc.")


if __name__ == "__main__":
    unittest.main()
