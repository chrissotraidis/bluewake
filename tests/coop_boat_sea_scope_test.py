"""Regression checks for sea-only boat projection and local visibility."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
SERVER_C = ROOT / "windows" / "src" / "coop_server.c"
MAIN_C = ROOT / "runtime" / "host" / "src" / "main.c"
SERVER_INTEGRATION_C = ROOT / "tests" / "coop_server_integration_test.c"


class CoopBoatSeaScopeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = SERVER_C.read_text(encoding="utf-8")
        cls.main = MAIN_C.read_text(encoding="utf-8")
        cls.server_integration = SERVER_INTEGRATION_C.read_text(encoding="utf-8")

    def test_relay_projects_ships_only_to_exact_open_sea(self):
        start = self.server.index(
            "static void append_scene_ship_actors(BlueWakeCoopFrame* frame,"
        )
        end = self.server.index("\nstatic const SceneActorCache* scene_cache_for_ship_owner(\n", start)
        projection = self.server[start:end]
        sea_gate = projection.index(
            "if (!bluewake_coop_transform_is_at_sea(transform))"
        )
        owner_scan = projection.index("for (uint8_t owner = 0u;")
        self.assertLess(sea_gate, owner_scan)
        self.assertIn("scene_cache_for_ship_owner(owner, &ship_shard)", projection)
        self.assertIn(
            'memcmp(actor->stage_name, "sea", sizeof("sea")) == 0',
            projection,
        )
        self.assertIn(
            'memcmp(actor->stage_name, transform->stage_name,\n'
            '                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0',
            projection,
        )
        self.assertIn("!stage_match", projection)

    def test_projection_uses_cache_for_current_owner_authority(self):
        start = self.server.index(
            "static void append_scene_ship_actors(BlueWakeCoopFrame* frame,"
        )
        end = self.server.index(
            "\nstatic const SceneActorCache* scene_cache_for_ship_owner(",
            start,
        )
        projection = self.server[start:end]

        helper_start = self.server.index(
            "static const SceneActorCache* scene_cache_for_ship_owner(\n",
            start,
        )
        helper_end = self.server.index(
            "\nstatic void copy_simulator_actor_cache(", helper_start
        )
        helper = self.server[helper_start:helper_end]
        self.assertIn("g_simulator_followed_slots[owner_slot] == owner_slot", helper)
        self.assertIn("g_simulator_followed_slots[shard] == owner_slot", helper)
        self.assertIn("g_player_actor_publisher_mask", helper)
        self.assertIn("return &g_scene_actor_caches[owner_slot];", helper)
        self.assertNotIn("for (uint8_t ship_shard", projection)
        self.assertIn("scene_cache_for_ship_owner(owner, &ship_shard)", projection)

    def test_active_off_sea_player_marker_releases_stale_rider_assignment(self):
        marker_update = self.server.index(
            "g_shared_frame.transforms[slot] = transform;"
        )
        cleanup_start = self.server.index(
            "bluewake_coop_world_state_reclaim_unoccupied_transient_switches(",
            marker_update,
        )
        release = self.server[marker_update:cleanup_start]

        # The authoritative scene marker must release both the driver binding
        # and client-claim precedence without waiting for the next simulator
        # poll. Inactive/loading markers are not evidence of a scene change.
        self.assertIn("if (transform.active != 0u &&", release)
        self.assertIn(
            "!bluewake_coop_transform_is_at_sea(&transform)", release
        )
        self.assertIn(
            'set_player_boat_owner_locked(slot, 0u, "player-marker-off-sea");',
            release,
        )
        self.assertIn(
            "g_player_boat_claim_from_client[slot] = false;", release
        )

    def test_new_client_boat_claim_requires_rider_to_be_at_open_sea(self):
        claim_start = self.server.index(
            "} else if (boat_owner_player != BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED) {"
        )
        claim_end = self.server.index(
            "g_shared_frame.game_info_hashes[slot] = hash;", claim_start
        )
        claim = self.server[claim_start:claim_end]
        self.assertIn(
            "const bool rider_at_sea =\n"
            "                bluewake_coop_transform_is_at_sea(&transform);",
            claim,
        )
        self.assertIn("const bool owner_connected = rider_at_sea &&", claim)

        integration_start = self.server_integration.index(
            "// A first-time client claim must be rejected while the rider is on island"
        )
        integration_end = self.server_integration.index(
            "g_override_scene_slot = 1u;", integration_start
        )
        regression = self.server_integration[integration_start:integration_end]
        self.assertIn("g_override_scene_sea_floor_group = 0u;", regression)
        self.assertIn("g_override_boat_owner_claim = 1u;", regression)
        self.assertIn("snapshot.player_boat_owner[2] != 0u", regression)
        self.assertIn("Off-sea client cannot create a new boat claim: PASS", regression)
        self.assertIn("g_override_scene_sea_floor_group = 1u;", regression)
        self.assertIn("snapshot.player_boat_owner[2] != 1u", regression)
        self.assertIn("Open-sea client claim succeeds after ashore rejection: PASS", regression)

    def test_same_stage_island_land_clears_stale_claim_and_sea_reentry_restores_it(self):
        start = self.server_integration.index(
            "// A player can remain in sea while walking on an island"
        )
        end = self.server_integration.index(
            "// Simulator actor caches can outlive a water-to-island transition.",
            start,
        )
        regression = self.server_integration[start:end]
        self.assertIn('memcpy(g_override_scene_name, "sea", sizeof("sea") - 1u);',
                      regression)
        self.assertIn("g_override_scene_room = 44;", regression)
        self.assertIn("g_override_scene_sea_floor_group = 0u;", regression)
        self.assertIn("g_override_boat_owner_claim = 1u;", regression)
        self.assertIn("snapshot.player_boat_owner[1] != 0u", regression)
        self.assertIn("snapshot.player_boat_driver[0] != 0u", regression)
        self.assertIn("Same-stage island land clears a stale client boat claim: PASS",
                      regression)
        self.assertIn("g_override_scene_sea_floor_group = 1u;", regression)
        self.assertIn("snapshot.player_boat_owner[1] != 1u", regression)
        self.assertIn("snapshot.player_boat_driver[0] != 2u", regression)
        self.assertIn("Same-stage boat claim is accepted again over open water: PASS",
                      regression)

    def test_client_hides_retained_boat_outside_sea_and_allows_sea_reentry(self):
        start = self.main.index(
            "if (hook_id == 32u && g_coop_enabled && !g_coop_simulator_mode &&\n"
            "        host_coop_is_ship_actor(cpu, cpu->gpr[3])) {"
        )
        end = self.main.index("\n    if (hook_id == 32u) {", start)
        draw_gate = self.main[start:end]
        self.assertIn("host_coop_transform(cpu)", draw_gate)
        self.assertIn(
            "if (!bluewake_coop_transform_is_at_sea(&local_scene))",
            draw_gate,
        )
        self.assertIn("host_coop_restore_ship_draw_status(cpu);", draw_gate)
        self.assertIn("return cpu->lr;", draw_gate)

        # Retained local actor identity is not tombstoned by visibility
        # suppression. The scene-exit cleanup only removes remote replicas;
        # an active sea snapshot re-arms that same ID on re-entry.
        exit_start = self.main.index(
            "static u32 host_coop_start_remote_ship_scene_exit_delete("
        )
        exit_end = self.main.index("\nstatic bool host_coop_item_world_identity(", exit_start)
        exit_delete = self.main[exit_start:exit_end]
        self.assertIn("if (bluewake_coop_transform_is_at_sea(&local_scene))", exit_delete)
        self.assertIn("entry->owner_player == (uint8_t)(local_slot + 1u)", exit_delete)
        self.assertIn("local_tombstone.actor_id = actor_id;", exit_delete)

        spawn_start = self.main.index(
            "static u32 host_coop_start_runtime_actor(CPUState* cpu, u32 return_pc) {"
        )
        spawn_end = self.main.index(
            "\nstatic u32 host_coop_start_rejected_wizzrobe_child_delete(",
            spawn_start,
        )
        spawn = self.main[spawn_start:spawn_end]
        sea_gate = spawn.index("!bluewake_coop_transform_is_at_sea(local)")
        self.assertIn("!bluewake_coop_transform_is_at_sea(&live_scene)", spawn)
        self.assertIn("entry->status == 5u", spawn)
        self.assertIn("entry->status = 0u;", spawn[sea_gate:])

    def test_late_registered_remote_ship_rebinds_room_only_at_sea(self):
        start = self.main.index(
            "static void host_coop_runtime_actor_prepare_phase1(CPUState* cpu,"
        )
        end = self.main.index("\nstatic ", start + 1)
        registration = self.main[start:end]
        self.assertIn(
            "const bool local_open_sea_matches = local_scene_matches &&\n"
            "                bluewake_coop_transform_is_at_sea(local_scene);",
            registration,
        )
        self.assertIn(
            "if (profile == BLUEWAKE_COOP_SHIP_PROFILE &&\n"
            "                local_open_sea_matches)",
            registration,
        )
        self.assertIn(
            "profile == BLUEWAKE_COOP_SHIP_PROFILE &&\n"
            "                 local_open_sea_matches || remote_open_sea_kamome",
            registration,
        )


if __name__ == "__main__":
    unittest.main()
