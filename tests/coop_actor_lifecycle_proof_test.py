import importlib.util
import tempfile
import unittest
from pathlib import Path


SCRIPT = Path(__file__).with_name("verify_actor_lifecycle_proof.py")
SPEC = importlib.util.spec_from_file_location("actor_lifecycle_proof", SCRIPT)
PARSER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PARSER)


def record(event, actor="0123456789ABCDEF", profile="002D"):
    return (
        f"[coop-lifecycle-proof] event={event} id={actor} profile=0x{profile}\n"
    )


class ActorLifecycleProofTest(unittest.TestCase):
    def test_complete_same_actor_chain_passes(self):
        simulator = record("authoritative_birth") + record("authoritative_delete")
        client = "".join(record(event) for event in (
            "remote_create_queued", "remote_created", "remote_draw",
            "remote_delete_applied",
        ))
        server = record("tombstone_acknowledged")
        passed, message = PARSER.inspect_logs(simulator, client, server)
        self.assertTrue(passed)
        self.assertIn("PASS actor=0123456789ABCDEF", message)

    def test_records_for_different_actors_never_combine(self):
        simulator = record("authoritative_birth") + record("authoritative_delete")
        client = "".join(record(event, actor="FEDCBA9876543210") for event in (
            "remote_create_queued", "remote_created", "remote_draw",
            "remote_delete_applied",
        ))
        server = record("tombstone_acknowledged")
        passed, message = PARSER.inspect_logs(simulator, client, server)
        self.assertFalse(passed)
        self.assertIn("matching actor/profile identity", message)

    def test_profile_mismatch_never_combines(self):
        simulator = record("authoritative_birth", profile="002D")
        client = record("remote_created", profile="0030")
        passed, message = PARSER.inspect_logs(simulator, client, "")
        self.assertFalse(passed)
        self.assertIn("remote_create_queued", message)

    def test_existing_weak_logs_are_not_promoted_to_full_proof(self):
        simulator = (
            "[coop-actor] published deletion tombstone "
            "id=0123456789ABCDEF profile=0x002D\n"
        )
        client = (
            "[coop-actor] synchronized runtime actor registered "
            "id=0123456789ABCDEF process=0x00001234 parent-map=ready\n"
            "[coop-actor] removing locally simulated actor after server deletion "
            "id=0123456789ABCDEF profile=0x002D\n"
        )
        passed, message = PARSER.inspect_logs(simulator, client, "")
        self.assertFalse(passed)
        self.assertIn("authoritative_birth", message)
        self.assertIn("remote_draw", message)
        self.assertIn("remote_delete_applied", message)
        self.assertIn("tombstone_acknowledged", message)

    def test_malformed_and_wrong_role_records_are_ignored(self):
        malformed = (
            "[coop-lifecycle-proof] event=remote_draw id=bad profile=0x002D\n"
        )
        wrong_role = record("remote_draw")
        passed, message = PARSER.inspect_logs("", malformed + wrong_role, "")
        self.assertFalse(passed)
        self.assertIn("authoritative_birth", message)
        self.assertNotIn("PASS", message)

    def test_exact_server_ack_identity_suffix_is_accepted(self):
        server = (
            "[coop-lifecycle-proof] event=tombstone_acknowledged "
            "id=0123456789ABCDEF profile=0x002D snapshot=42 "
            "tombstone=39 revision=00000017 player=2\n"
        )
        records = PARSER._records(server, PARSER.ROLE_EVENTS["server"])
        self.assertEqual(
            records[("0123456789ABCDEF", "002D")],
            {"tombstone_acknowledged"},
        )
        malformed = server.replace("revision=00000017", "revision=17")
        self.assertEqual(PARSER._records(malformed, PARSER.ROLE_EVENTS["server"]), {})

    def test_proof_record_and_file_limits_fail_closed(self):
        overlong_records = "[coop-lifecycle-proof]" + "x" * 200
        self.assertFalse(PARSER.RECORD_RE.fullmatch(overlong_records))
        self.assertEqual(PARSER.MAX_LOG_BYTES, 32 * 1024 * 1024)
        self.assertEqual(PARSER.MAX_LOG_LINES, 250_000)
        with tempfile.TemporaryDirectory() as temp_dir:
            oversized = Path(temp_dir) / "oversized.log"
            oversized.write_bytes(b"x")
            with oversized.open("r+b") as stream:
                stream.truncate(PARSER.MAX_LOG_BYTES + 1)
            with self.assertRaisesRegex(ValueError, "exceeds"):
                PARSER._read_bounded(oversized)


if __name__ == "__main__":
    unittest.main()
