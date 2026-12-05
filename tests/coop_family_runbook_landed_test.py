"""Drift-pinner for the co-op family runbook.

`docs/CONTRIBUTING_COOP_FAMILIES.md` is the contributor-side
companion to `tests/coop_family_tree_drift_pinner_test.py`.
This test ensures the runbook stays discoverable, names all
three families, and references the fix-shape templates and
the enforcement test by filename.
"""

import os
import unittest


REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
RUNBOOK = os.path.join(REPO, "docs", "CONTRIBUTING_COOP_FAMILIES.md")


def _read_runbook():
    with open(RUNBOOK, "r", encoding="utf-8") as fh:
        return fh.read()


class RunbookPresent(unittest.TestCase):
    def test_runbook_file_exists(self):
        self.assertTrue(
            os.path.isfile(RUNBOOK),
            f"expected contributor runbook at {RUNBOOK}",
        )


class RunbookNamesFamilies(unittest.TestCase):
    def setUp(self):
        self.body = _read_runbook()

    def test_family_1_named(self):
        self.assertIn("Queue-FULL/invalid conflation", self.body)

    def test_family_2_named(self):
        self.assertIn("Fire-and-forget emit silent-drop", self.body)

    def test_family_3_named(self):
        self.assertIn("Partial-write-on-error", self.body)


class RunbookNamesFixTemplates(unittest.TestCase):
    def setUp(self):
        self.body = _read_runbook()

    def test_family_1_template_pig_feed_txn(self):
        self.assertIn("coop_pig_feed_txn.c", self.body)

    def test_family_1_template_birth_authority(self):
        self.assertIn("coop_runtime_birth_authority.c", self.body)

    def test_family_2_template_beedle_outbox(self):
        self.assertIn("coop_beedle_outbox.c", self.body)

    def test_family_2_template_tbox_outbox(self):
        self.assertIn("coop_tbox_outbox.c", self.body)


class RunbookReferencesGate(unittest.TestCase):
    def test_runbook_cites_drift_pinner_test(self):
        body = _read_runbook()
        self.assertIn(
            "tests/coop_family_tree_drift_pinner_test.py",
            body,
            "runbook must cite the single enforcement gate",
        )


if __name__ == "__main__":
    unittest.main()
