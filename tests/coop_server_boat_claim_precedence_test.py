"""Source regression checks for client/simulator boat-claim precedence."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER_C = ROOT / "windows" / "src" / "coop_server.c"


class ServerBoatClaimPrecedenceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = SERVER_C.read_text(encoding="utf-8")

    def test_owner_zero_releases_claim_and_client_precedence(self):
        start = self.server.index("if (boat_owner_player == 0u) {")
        end = self.server.index(
            "} else if (boat_owner_player != BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED)",
            start,
        )
        zero_report = self.server[start:end]

        self.assertIn("g_player_boat_claim_from_client[slot] = false;", zero_report)
        self.assertIn(
            'set_player_boat_owner_locked(slot, 0u, "client-zero");',
            zero_report,
        )
        self.assertNotIn("g_player_boat_claim_from_client[slot] = true;", zero_report)

    def test_valid_client_claim_keeps_precedence_and_simulator_can_apply_after_release(self):
        start = self.server.index(
            "} else if (boat_owner_player != BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED)"
        )
        end = self.server.index("g_shared_frame.game_info_hashes[slot] = hash;", start)
        claim_report = self.server[start:end]
        self.assertIn("if (owner_connected)", claim_report)
        self.assertIn("g_player_boat_claim_from_client[slot] = true;", claim_report)

        simulator_start = self.server.index("bool apply_boat_owner_report =")
        simulator_end = self.server.index("if (reported_boat_owner != 0u)", simulator_start)
        simulator_gate = self.server[simulator_start:simulator_end]
        self.assertIn("!g_player_boat_claim_from_client[followed_slot]", simulator_gate)
        self.assertIn(
            "bluewake_coop_transform_is_at_sea(\n"
            "                &g_shared_frame.transforms[followed_slot])",
            simulator_gate,
        )

    def test_simulator_claim_is_unblocked_after_prior_owner_zero_report(self):
        zero_start = self.server.index("if (boat_owner_player == 0u) {")
        zero_end = self.server.index(
            "} else if (boat_owner_player != BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED)",
            zero_start,
        )
        zero_report = self.server[zero_start:zero_end]
        clear_precedence = zero_report.index(
            "g_player_boat_claim_from_client[slot] = false;"
        )

        simulator_start = self.server.index("bool apply_boat_owner_report =")
        simulator_end = self.server.index(
            "if (reported_boat_owner != 0u)", simulator_start
        )
        simulator_gate = self.server[simulator_start:simulator_end]
        self.assertIn("!g_player_boat_claim_from_client[followed_slot]", simulator_gate)
        self.assertLess(clear_precedence, len(zero_report))

    def test_precedence_flag_resets_for_new_or_departed_connection(self):
        self.assertGreaterEqual(
            self.server.count("g_player_boat_claim_from_client[slot] = false;"),
            3,
        )

    def test_simulator_claim_uses_only_mapped_current_owner_cache(self):
        helper_start = self.server.index(
            "static const SceneActorCache* scene_cache_for_ship_owner("
        )
        helper_end = self.server.index("// A simulator reply has three reserved identities", helper_start)
        owner_resolver = self.server[helper_start:helper_end]
        self.assertIn("g_simulator_followed_slots[shard] == owner_slot", owner_resolver)

        claim_start = self.server.index("if (reported_boat_owner != 0u)")
        claim_end = self.server.index("server_sequence = ++g_shared_frame.simulator_sequence;", claim_start)
        claim = self.server[claim_start:claim_end]
        self.assertIn("scene_cache_for_ship_owner(owner_slot, &owner_shard)", claim)
        self.assertIn("scene_cache_has_owned_ship(owner_cache, owner_shard,", claim)
        self.assertNotIn("any_scene_cache_has_owned_ship", claim)

        ship_check_start = self.server.index(
            "static bool scene_cache_has_owned_ship("
        )
        ship_check_end = self.server.index(
            "static bool scene_cache_has_owned_ship_in_room(", ship_check_start
        )
        ship_check = self.server[ship_check_start:ship_check_end]
        self.assertIn("memcmp(actor->stage_name, sea_stage", ship_check)

    def test_simulator_claim_rejects_missing_authoritative_cache_but_retains_existing_binding(self):
        claim_start = self.server.index("if (reported_boat_owner != 0u)")
        claim_end = self.server.index("server_sequence = ++g_shared_frame.simulator_sequence;", claim_start)
        claim = self.server[claim_start:claim_end]
        self.assertIn("if (!owner_connected)", claim)
        self.assertIn("apply_boat_owner_report = false;", claim)
        self.assertIn("retain the rider's last", claim)


if __name__ == "__main__":
    unittest.main()
