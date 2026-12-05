"""Pins the 12-03 findings-index page against doc drift.

The index page `docs/status/COOP_2026-12-03_FINDINGS_INDEX.md`
is a roll-up of every 2026-12-03 doc. It is easy for a future
tick to ship a new doc under the same date and forget to link
it from the index — the index then quietly goes out of date.

This test keeps the index honest: every file in
`docs/status/` matching `COOP_*_2026-12-03.md` (except the
index itself and the handoff) must be linked from the index.
"""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
STATUS = ROOT / "docs" / "status"
INDEX = STATUS / "COOP_2026-12-03_FINDINGS_INDEX.md"


def _all_12_03_docs():
    return sorted(
        p.name for p in STATUS.glob("COOP_*_2026-12-03.md")
        if p.name != INDEX.name)


def _linked_doc_names():
    text = INDEX.read_text(encoding="utf-8")
    return set(re.findall(r"\(([A-Z_][A-Z0-9_]*_2026-12-03\.md)\)",
                          text))


class Coop20261203FindingsIndexTest(unittest.TestCase):
    def test_index_file_exists(self):
        self.assertTrue(INDEX.exists(),
            "The 12-03 findings-index page is missing.")

    def test_every_12_03_doc_is_linked_from_the_index(self):
        all_docs = set(_all_12_03_docs())
        linked = _linked_doc_names()
        missing = sorted(all_docs - linked)
        self.assertFalse(missing,
            "These 12-03 docs exist in docs/status/ but are not "
            "linked from COOP_2026-12-03_FINDINGS_INDEX.md. Either "
            "add them to the index or rename them if they are "
            f"obsolete: {missing}")

    def test_index_does_not_link_nonexistent_docs(self):
        all_docs = set(_all_12_03_docs())
        linked = _linked_doc_names()
        orphan = sorted(linked - all_docs)
        self.assertFalse(orphan,
            "These links in COOP_2026-12-03_FINDINGS_INDEX.md "
            f"point to files that don't exist: {orphan}")

    def test_index_distinguishes_root_cause_from_cleared(self):
        # The index splits findings into Root-cause / Audit /
        # Cleared sections. Every linked doc whose filename
        # contains _CLEARED_ MUST appear in the Cleared block,
        # not in the Root-cause block.
        text = INDEX.read_text(encoding="utf-8")
        # Split the text around the ### headings.
        root_cause_section = ""
        cleared_section = ""
        audit_section = ""
        current = None
        for line in text.splitlines():
            if line.startswith("### Root-cause"):
                current = "root"
            elif line.startswith("### Audit"):
                current = "audit"
            elif line.startswith("### Positive-finding") or \
                 line.startswith("### Cleared"):
                current = "cleared"
            elif line.startswith("## ") or line.startswith("### "):
                current = None
            if current == "root":
                root_cause_section += line + "\n"
            elif current == "cleared":
                cleared_section += line + "\n"
            elif current == "audit":
                audit_section += line + "\n"
        cleared_links = re.findall(
            r"\(([A-Z_][A-Z0-9_]*_CLEARED_2026-12-03\.md)\)",
            cleared_section)
        root_cause_cleared_links = re.findall(
            r"\(([A-Z_][A-Z0-9_]*_CLEARED_2026-12-03\.md)\)",
            root_cause_section)
        # Every *_CLEARED_* file must land in the Cleared block,
        # not in the Root-cause block.
        all_cleared = [
            d for d in _all_12_03_docs() if "_CLEARED_" in d]
        for d in all_cleared:
            if d not in cleared_links:
                self.fail(
                    f"The cleared doc '{d}' is not linked in the "
                    "Cleared section of the index. Move it out of "
                    "Root-cause into Cleared.")
        self.assertFalse(root_cause_cleared_links,
            f"A _CLEARED_ doc is linked in the Root-cause section "
            f"of the index: {root_cause_cleared_links}. Move it to "
            "the Cleared section.")


if __name__ == "__main__":
    unittest.main()
