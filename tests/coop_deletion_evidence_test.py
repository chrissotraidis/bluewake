import importlib.util
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PARSER_PATH = ROOT / "windows" / "coop-launchers" / "VERIFY_CONFIRMED_DELETION.py"

# The log-parsing helper this suite exercises lives under windows/coop-launchers/
# only in a fully assembled packaging tree. In a bare source checkout it may be
# absent; skip the whole class rather than fail at import time, because the
# intent (verify that the parser recognises the correct evidence chain) only
# makes sense when the parser itself is available.
if PARSER_PATH.exists():
    SPEC = importlib.util.spec_from_file_location("confirmed_deletion", PARSER_PATH)
    PARSER = importlib.util.module_from_spec(SPEC)
    SPEC.loader.exec_module(PARSER)
else:
    PARSER = None


@unittest.skipUnless(PARSER_PATH.exists(),
                     "windows/coop-launchers/VERIFY_CONFIRMED_DELETION.py "
                     "is not in this checkout; skip until it is restored.")
class ConfirmedDeletionEvidenceTest(unittest.TestCase):
    def setUp(self):
        self.health_active = (
            "[coop-combat] simulator health retrace=10 actor=0123456789ABCDEF "
            "profile=0x002D stage=M_NewD2 room=0 health=5->4 max=5\n"
        )
        self.health_dead = (
            "[coop-combat] simulator health retrace=20 actor=0123456789ABCDEF "
            "profile=0x002D stage=M_NewD2 room=0 health=1->0 max=5\n"
        )
        self.tombstone = (
            "[coop-actor] published deletion tombstone "
            "id=0123456789ABCDEF profile=0x002D\n"
        )
        self.remote_apply = (
            "[coop-actor] removing locally simulated actor after server deletion "
            "id=0123456789ABCDEF profile=0x002D\n"
        )

    def test_requires_full_same_actor_evidence_chain(self):
        passed, _ = PARSER.inspect_evidence(
            self.health_active + self.health_dead + self.tombstone,
            self.remote_apply,
        )
        self.assertTrue(passed)

    def test_exact_runtime_tombstone_log_with_terminal_health_passes(self):
        runtime_log = (
            "[coop-actor] published deletion tombstone "
            "id=0123456789ABCDEF profile=0x002D stage=M_NewD2 room=0\n"
        )
        passed, message = PARSER.inspect_evidence(
            self.health_active + self.health_dead + runtime_log,
            self.remote_apply,
        )
        self.assertTrue(passed)
        self.assertIn("PASS", message)

    def test_no_death_or_removal_is_inconclusive(self):
        passed, message = PARSER.inspect_evidence(
            self.health_active + self.tombstone, ""
        )
        self.assertFalse(passed)
        self.assertIn("INCONCLUSIVE", message)

    def test_different_actor_ids_cannot_be_combined(self):
        remote = self.remote_apply.replace("0123456789ABCDEF", "FEDCBA9876543210")
        passed, _ = PARSER.inspect_evidence(
            self.health_active + self.health_dead + self.tombstone, remote
        )
        self.assertFalse(passed)

    def test_health_zero_without_published_and_applied_tombstone_is_inconclusive(self):
        passed, _ = PARSER.inspect_evidence(
            self.health_active + self.health_dead, self.remote_apply
        )
        self.assertFalse(passed)

    def test_positive_health_and_publish_and_apply_without_terminal_is_inconclusive(self):
        passed, message = PARSER.inspect_evidence(
            self.health_active + self.tombstone, self.remote_apply
        )
        self.assertFalse(passed)
        self.assertIn("INCONCLUSIVE", message)

    def test_historic_tombstone_log_remains_supported(self):
        historic = (
            "[coop-simulator] actor deletion snapshot "
            "id=0123456789ABCDEF profile=0x002D\n"
        )
        passed, _ = PARSER.inspect_evidence(
            self.health_active + self.health_dead + historic,
            self.remote_apply,
        )
        self.assertTrue(passed)

    def test_terminal_health_for_different_profile_does_not_pass(self):
        unrelated_terminal = self.health_dead.replace("profile=0x002D", "profile=0x0030")
        passed, message = PARSER.inspect_evidence(
            self.health_active + unrelated_terminal + self.tombstone,
            self.remote_apply,
        )
        self.assertFalse(passed)
        self.assertIn("INCONCLUSIVE", message)


if __name__ == "__main__":
    unittest.main()
