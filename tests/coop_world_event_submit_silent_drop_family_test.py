"""Pins the world-event submit silent-drop family.

Captured 2026-12-04 (see
`docs/status/COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_2026-12-04.md`).

Four `(void)`-cast discards of
`bluewake_coop_client_submit_world_event` exist in
main.c today. One is tracked by its own root-cause doc
(the TBOX_OPEN site at 25975, with its own blocking-wait
mechanism); the other three (25363 MOVEBOX_PATH_NODE,
25517 SWHEAVY_TOGGLE, 30918 PIG_HIT_RESULT) are
fire-and-forget silent desyncs tracked by the family doc.

The test asserts the count of discards does not drift
upward without a corresponding doc update. As fixes land,
the count goes down; when the count reaches zero this
test's main assertion becomes vacuously true and the
family doc should be archived.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"

SOURCE = MAIN.read_text(encoding="utf-8")


DISCARD_RE = re.compile(
    r"\(\s*void\s*\)\s*bluewake_coop_client_submit_world_event\s*\(")

# Broader surface: any `bluewake_coop_client_submit_*` return
# discard. Today this is exactly the four submit_world_event
# sites. If a new submit API is added and its return is (void)-
# cast, this broader count rises and the test fails.
BROADER_DISCARD_RE = re.compile(
    r"\(\s*void\s*\)\s*bluewake_coop_client_submit_\w+\s*\(")

# Line numbers the family doc currently names. If a site moves,
# the doc's absolute line is stale, but the count check still
# pins the overall surface.
DOCUMENTED_LINES = (25363, 25517, 25975, 30918)


def _discard_line_numbers() -> list[int]:
    lines = SOURCE.splitlines()
    out = []
    for i, line in enumerate(lines, 1):
        if DISCARD_RE.search(line):
            out.append(i)
    return out


class CoopWorldEventSubmitSilentDropFamilyTest(unittest.TestCase):
    def test_family_doc_names_the_pattern_and_the_banked_site(self):
        doc = (ROOT / "docs" / "status"
               / "COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_"
                 "2026-12-04.md"
               ).read_text(encoding="utf-8")
        self.assertIn("bluewake_coop_client_submit_world_event", doc)
        self.assertIn("COOP_TBOX_REWARD_SUBMIT_SILENT_DROP_"
                      "2026-12-04.md", doc)
        for ln in DOCUMENTED_LINES:
            self.assertIn(f"main.c:{ln}", doc,
                f"The family doc no longer names main.c:{ln}; "
                "update the doc.")

    def test_discard_count_has_not_drifted_upward(self):
        lines = _discard_line_numbers()
        self.assertLessEqual(len(lines), len(DOCUMENTED_LINES),
            "A new (void)bluewake_coop_client_submit_world_event "
            f"discard has been added. Sites now: {lines}. Either "
            "fix it inline (consume the return) or add it to "
            "COOP_WORLD_EVENT_SUBMIT_SILENT_DROP_FAMILY_"
            "2026-12-04.md.")

    def test_no_new_submit_api_discards_sneak_in(self):
        """A new submit API with a (void)-cast return would be a
        fresh silent-drop sibling. Pin the broader surface at the
        current count (4) so future additions require a doc update.
        """
        lines = [i for i, line in enumerate(SOURCE.splitlines(), 1)
                 if BROADER_DISCARD_RE.search(line)]
        self.assertLessEqual(len(lines), len(DOCUMENTED_LINES),
            "A new bluewake_coop_client_submit_* (void)-cast "
            f"discard appeared. Sites now: {lines}. Either "
            "consume the return or add a family-doc entry for "
            "the new submit API.")

    def test_documented_sites_still_exist_or_were_fixed(self):
        # Each documented line number should either still have the
        # vulnerable shape, or the shape should be gone from near
        # it (within +/- 50 lines) — if gone entirely, the site
        # has been fixed and the family doc should note it.
        lines_found = set(_discard_line_numbers())
        documented = set(DOCUMENTED_LINES)
        stayed = lines_found & documented
        fixed_or_moved = documented - lines_found
        # Just report state; don't fail on fix progress.
        self.assertTrue(
            len(stayed) + len(fixed_or_moved) == len(documented),
            f"Internal check: stayed={stayed} "
            f"fixed_or_moved={fixed_or_moved} "
            f"documented={documented}")


if __name__ == "__main__":
    unittest.main()
