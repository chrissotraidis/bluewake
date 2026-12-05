from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class RuntimeEnemyTombstoneServerGateTest(unittest.TestCase):
    def test_runtime_terminal_record_matches_its_stable_identity(self):
        source = (ROOT / "windows/src/coop_server.c").read_text(
            encoding="utf-8")
        start = source.index("static bool terminal_enemy_record_matches_actor(")
        end = source.index("\nstatic bool terminal_enemy_ledger_has_actor", start)
        matcher = source[start:end]
        self.assertIn("record->runtime_created == actor->runtime_created",
                      matcher)
        self.assertIn("actor->runtime_created == 1u", matcher)
        self.assertIn("record->runtime_spawn_ordinal == actor->runtime_spawn_ordinal",
                      matcher)
        self.assertIn("record->parent_actor_id == actor->parent_actor_id",
                      matcher)
        self.assertNotIn("actor->runtime_created == 0u &&\n        actor->parent_is_root",
                         matcher)

        retirement_at = source.index("static void retire_scene_tombstones(")
        retirement_end = source.index("\nstatic void append_scene_tombstones", retirement_at)
        retirement = source[retirement_at:retirement_end]
        self.assertIn("terminal_enemy_ledger_has_actor(actor)", retirement)
        self.assertIn("!durable_terminal_enemy", retirement)

    def test_all_shared_enemy_profiles_gate_room_unloads_and_zero_hp_deaths(self):
        source = (ROOT / "windows/src/coop_server.c").read_text(
            encoding="utf-8")
        source_death_at = source.index(
            "const bool placed_shared_enemy_zero_health_death =")
        source_death_end = source.index(";", source_death_at) + 1
        source_death = source[source_death_at:source_death_end]
        self.assertIn("actor_has_shared_enemy_state(actor->profile_name)",
                      source_death)
        self.assertIn("previous_actor->health == 0", source_death)
        self.assertIn("incoming_placed_zero_health_tombstone",
                      source_death)
        self.assertIn(
            "bluewake_coop_enemy_tombstone_has_terminal_presentation(actor)",
            source_death)
        self.assertNotIn("simulator_shard == scene_actor_source_shard(",
                         source_death)

        incoming_at = source.index(
            "const bool incoming_placed_zero_health_tombstone =")
        incoming_end = source.index(";", incoming_at) + 1
        incoming = source[incoming_at:incoming_end]
        self.assertIn("same_placed_shared_enemy(actor, previous_actor)",
                      incoming)
        self.assertIn("actor->max_health == previous_actor->max_health",
                      incoming)
        self.assertIn("actor->health == 0", incoming)

        proof_at = source.index(
            "\n                canonical_zero_proof =\n", incoming_end)
        proof_end = source.index(";", proof_at) + 1
        proof = source[proof_at:proof_end]
        self.assertIn("incoming_placed_zero_health_tombstone", proof)
        self.assertIn("? *actor : *previous_actor", proof)

        unload_at = source.index(
            "const bool placed_enemy_unload_without_death_proof =")
        unload_end = source.index(";", unload_at) + 1
        unload = source[unload_at:unload_end]
        self.assertIn("actor_has_shared_enemy_state(actor->profile_name)",
                      unload)
        self.assertIn("!confirmed_placed_terminal_enemy_death", unload)
        self.assertIn("!placed_shared_enemy_zero_health_death", unload)

    def test_runtime_terminal_tombstone_reaches_cross_shard_death_gate(self):
        source = (ROOT / "windows/src/coop_server.c").read_text(
            encoding="utf-8")
        proof_at = source.index(
            "const bool terminal_runtime_enemy_tombstone_proof =")
        proof_end = source.index(";", proof_at) + 1
        proof = source[proof_at:proof_end]
        self.assertIn(
            "bluewake_coop_runtime_enemy_tombstone_death_allowed(", proof)
        self.assertIn(
            "same_enemy || canonical_runtime_keese_identity, actor", proof)

        observed_at = source.index(
            "const bool observed_terminal_health =", proof_end)
        observed_end = source.index(";", observed_at) + 1
        observed = source[observed_at:observed_end]
        self.assertIn("terminal_runtime_enemy_tombstone_proof", observed)

        moblin_at = source.index(
            "const bool runtime_moblin_death_valid =", observed_end)
        moblin_end = source.index(";", moblin_at) + 1
        moblin = source[moblin_at:moblin_end]
        self.assertIn("terminal_runtime_enemy_tombstone_proof", moblin)

    def test_runtime_keese_zero_health_proof_is_durably_admitted(self):
        death_source = (ROOT / "runtime/host/src/coop_enemy_death.c").read_text(
            encoding="utf-8")
        start = death_source.index(
            "bool bluewake_coop_runtime_enemy_tombstone_death_allowed(")
        end = death_source.index("\nbool ", start + 1)
        predicate = death_source[start:end]
        self.assertIn("BLUEWAKE_COOP_KEESE_PROFILE", predicate)
        self.assertIn("actor->active == 0u", predicate)
        self.assertIn("actor->max_health > 0", predicate)
        self.assertIn("actor->health == 0", predicate)
        self.assertNotIn(
            "bluewake_coop_enemy_tombstone_has_terminal_presentation(actor)",
            predicate[:predicate.index("if (actor->profile_name ==")])

        server = (ROOT / "windows/src/coop_server.c").read_text(
            encoding="utf-8")
        self.assertIn("canonical_runtime_keese_identity", server)
        self.assertIn(
            "runtime_shared_enemy_identity_is_canonical(actor)", server)
        start = server.index(
            "static bool server_commit_terminal_enemy_death_locked(")
        end = server.index("\n}", start)
        commit = server[start:end]
        self.assertIn("proof->profile_name == BLUEWAKE_COOP_KEESE_PROFILE",
                      commit)

    def test_cross_shard_redead_terminal_proof_reaches_health_gate(self):
        source = (ROOT / "windows/src/coop_server.c").read_text(
            encoding="utf-8")
        proof_at = source.index(
            "const bool terminal_redead_tombstone_proof =")
        proof_end = source.index(";", proof_at) + 1
        proof = source[proof_at:proof_end]
        self.assertIn("same_enemy", proof)
        self.assertIn("BLUEWAKE_COOP_REDEAD_PROFILE", proof)
        self.assertIn(
            "bluewake_coop_enemy_tombstone_has_terminal_presentation(",
            proof)

        observed_at = source.index(
            "const bool observed_terminal_health =", proof_end)
        observed_end = source.index(";", observed_at) + 1
        observed = source[observed_at:observed_end]
        self.assertIn("terminal_redead_tombstone_proof", observed)


if __name__ == "__main__":
    unittest.main()
