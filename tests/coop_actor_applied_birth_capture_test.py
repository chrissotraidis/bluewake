import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopActorAppliedBirthCaptureTest(unittest.TestCase):
    def test_simulator_capture_keeps_the_granted_identity(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("if (g_coop_simulator_mode && snapshot.runtime_created != 0u)")
        end = source.index("// setAnm capture happens", start)
        capture = source[start:end]

        self.assertIn("entry->guest_actor != actor", capture)
        self.assertIn("entry->birth_token == 0u &&", capture)
        self.assertIn("entry->applied_birth_token == 0u", capture)
        self.assertIn("snapshot.runtime_birth_token = entry->birth_token", capture)
        self.assertIn("snapshot.actor_id = entry->actor_id", capture)
        self.assertIn("snapshot.runtime_spawn_ordinal =\n                            entry->spawn_ordinal", capture)

    def test_boat_slot_fallback_does_not_replace_a_server_grant(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("// An accepted server birth grant is the canonical")
        end = source.index("if (g_coop_actor_trace_enabled)", start)
        boat_identity = source[start:end]

        self.assertIn("entry->applied_birth_token == 0u", boat_identity)
        self.assertIn("!entry->authoritative", boat_identity)
        self.assertIn("snapshot.actor_id = entry->actor_id", boat_identity)
        self.assertIn("retained_owner_ship_identity = true", boat_identity)
        self.assertIn("if (!retained_owner_ship_identity)", boat_identity)

    def test_exact_grant_replay_skips_rebinding_the_same_parent(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("bool grant_already_applied = false;")
        end = source.index("(void)bluewake_coop_actor_parent_forget(", start)
        replay = source[start:end]

        self.assertIn("grant_already_applied = true", replay)
        self.assertIn("bluewake_coop_actor_parent_resolve_process(", replay)
        self.assertIn("mapped_guest_actor == guest_actor", replay)
        self.assertIn("mapped_actor_id == grant->actor_id", replay)
        self.assertIn("continue;", replay)


if __name__ == "__main__":
    unittest.main()
