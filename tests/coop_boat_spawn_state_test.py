"""Regression checks for early-vs-canonical sea-boat spawn correction state."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN_C = ROOT / "runtime" / "host" / "src" / "main.c"


class BoatSpawnCorrectionStateTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = MAIN_C.read_text(encoding="utf-8")
        late_start = cls.source.index(
            "static bool host_coop_space_local_spawn(CPUState* cpu) {"
        )
        early_start = cls.source.index(
            "static bool host_coop_space_local_boat_early(CPUState* cpu,",
            late_start,
        )
        pose_start = cls.source.index(
            "static BlueWakeCoopPose host_coop_pose(CPUState* cpu) {",
            early_start,
        )
        cls.late_spacing = cls.source[late_start:early_start]
        cls.early_nudge = cls.source[early_start:pose_start]

    def test_local_spacing_waits_for_retail_arrival_landing(self):
        self.assertIn("spacing_guard_player + 0x31D8u", self.late_spacing)
        self.assertIn("procedure == 0x98u || procedure == 0x99u",
                      self.late_spacing)
        self.assertIn("return false;", self.late_spacing)

    def test_cross_boat_fixture_waits_for_unique_ready_remote_ship(self):
        start = self.source.index(
            "static void host_coop_test_player_position(CPUState* cpu, u32 actor) {"
        )
        end = self.source.index(
            "\nstatic bool host_coop_slot_in_local_room(u8 slot);", start + 1
        )
        fixture = self.source[start:end]

        # The authoritative frame must identify exactly one ship for the
        # requested owner and stage before the fixture can target it. Red
        # Lions snapshots are stage-global, so their current room may differ
        # from Link's room.
        target_lookup = fixture.index(
            "const BlueWakeCoopActorSnapshot* target_ship = NULL;"
        )
        replica_lookup = fixture.index("bool target_ship_replica_ready = false;")
        placement = fixture.index(
            "g_coop_test_player_position_applied = true;", replica_lookup
        )
        fall_path = fixture.index("g_coop_test_player_fall_init_pending = true;")
        lookup = fixture[target_lookup:replica_lookup]
        self.assertIn("candidate->owner_player !=", lookup)
        self.assertIn("candidate->profile_name != BLUEWAKE_COOP_SHIP_PROFILE", lookup)
        self.assertNotIn("candidate->room != link_room", lookup)
        self.assertIn("memcmp(candidate->stage_name, stage, sizeof(stage)) != 0", lookup)
        self.assertIn("if (target_ship != NULL)\n                return;", lookup)
        self.assertIn("if (target_ship == NULL)\n            return;", lookup)

        # A local actor bound to that server-identified actor ID must be
        # present, even when this rendered client holds a non-authoritative
        # replica; its X/Z must have caught up before placement/FALL is armed.
        replica_gate = fixture[replica_lookup:placement]
        self.assertIn("identity->actor_id != target_ship->actor_id", replica_gate)
        self.assertNotIn("!identity->authoritative", replica_gate)
        self.assertIn("identity->guest_actor == 0u", replica_gate)
        self.assertIn("if (!target_ship_replica_ready) {", replica_gate)
        self.assertIn("target_ship_actor + 0x1F8u", replica_gate)
        self.assertIn("target_ship_actor + 0x200u", replica_gate)
        self.assertIn("target_ship->position_bits[0]", replica_gate)
        self.assertIn("target_ship->position_bits[2]", replica_gate)
        self.assertIn("replica_distance_squared > 100.0f * 100.0f", replica_gate)
        self.assertIn("if (!isfinite(replica_distance_squared) ||", replica_gate)
        self.assertLess(
            replica_gate.index("if (!target_ship_replica_ready) {"),
            replica_gate.index("replica_distance_squared > 100.0f * 100.0f"),
        )

        # Keep the broad coordinate limit: Outset's sea coordinates exceed
        # ordinary stage-local ranges but remain valid for this fixture.
        self.assertIn("fabsf(position[axis]) <= 500000.0f", fixture)
        self.assertLess(
            fixture.index("fabsf(position[axis]) <= 500000.0f"), placement
        )
        self.assertLess(placement, fall_path)

    def test_own_ship_fixture_uses_control_admission_gated_native_a_edge(self):
        # Dynamic positioning covers both the own-ship and cross-boat probes.
        # Both must schedule the same short native A edge only after FALL
        # setup, with the rendered client's control-admission lock cycle gated.
        fixture_start = self.source.index(
            "static void host_coop_test_player_position(CPUState* cpu, u32 actor) {"
        )
        fixture_end = self.source.index(
            "\nstatic bool host_coop_slot_in_local_room(u8 slot);", fixture_start
        )
        fixture = self.source[fixture_start:fixture_end]

        scheduler_start = self.source.index(
            "static void host_coop_test_schedule_remote_boat_a_edge("
        )
        scheduler_end = self.source.index(
            "\nstatic void host_coop_test_retry_remote_boat_a_edge_after_admission(",
            scheduler_start,
        )
        scheduler = self.source[scheduler_start:scheduler_end]

        self.assertIn("g_coop_test_player_near_ship_owner != 0u ||", fixture)
        self.assertIn("g_coop_test_player_near_own_ship", fixture)
        self.assertIn("g_coop_test_player_fall_init_pending = true;", fixture)
        fall_setup_start = self.source.index(
            "if (hook_id == 12u && g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_TEST_SHIP_FALL_INIT) {"
        )
        fall_setup_end = self.source.index(
            "if (hook_id == 12u && g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_RUNTIME_ACTOR_PROBE)",
            fall_setup_start,
        )
        fall_setup = self.source[fall_setup_start:fall_setup_end]
        self.assertIn("host_coop_test_schedule_remote_boat_a_edge(", fall_setup)
        self.assertIn('"native-FALL-init-return"', self.source)
        self.assertIn('"already-in-FALL"', self.source)
        self.assertIn("if (g_coop_control_ready_retraces >= 8u)", scheduler)
        self.assertIn("g_coop_test_remote_boat_a_edge_waiting_admission = true;", scheduler)
        self.assertIn(
            "g_coop_test_remote_boat_a_edge_saw_control_lock = true;", scheduler
        )
        self.assertIn(
            "if (channel == 0u && boat_gameplay_neutral &&\n"
            "        (g_coop_test_player_near_ship_owner != 0u ||\n"
            "         g_coop_test_player_near_own_ship)",
            self.source,
        )
        self.assertIn("g_coop_test_remote_boat_jump_start_retrace", scheduler)
        self.assertIn("g_coop_test_remote_boat_jump_until_retrace", scheduler)

    def test_provisional_nudge_does_not_consume_canonical_boat_spacing(self):
        self.assertIn(
            "!g_coop_local_ship_spawn_spacing_applied",
            self.late_spacing,
        )
        self.assertNotIn(
            "g_coop_local_ship_early_overlap_nudge_applied",
            self.late_spacing,
        )
        self.assertIn(
            "g_coop_local_ship_spawn_spacing_applied = true;",
            self.late_spacing,
        )
        self.assertIn(
            "g_coop_local_ship_early_overlap_nudge_applied = true;",
            self.early_nudge,
        )
        self.assertIn(
            "g_coop_local_ship_spawn_spacing_applied = true;",
            self.early_nudge,
        )

    def test_spawn_spacing_waits_while_local_link_rides_teammate_boat(self):
        start = self.source.index(
            "static bool host_coop_space_local_spawn(CPUState* cpu) {"
        )
        end = self.source.index(
            "\nstatic bool host_coop_space_local_boat_early(", start
        )
        spacing = self.source[start:end]
        rider_guard = spacing.index('"remote-boat-rider"')
        self.assertIn("claimed_boat_owner != (u8)(local_slot + 1u)", spacing)
        self.assertIn("host_coop_player_ship_riding_process(", spacing)
        self.assertIn("boarding_claim_pending", spacing)
        self.assertIn("native_ride_status", spacing)
        self.assertIn("return false;", spacing[rider_guard:])
        self.assertLess(
            rider_guard,
            spacing.index("bluewake_coop_actor_spawn_spacing(", rider_guard),
        )

    def test_position_fixture_runs_on_rendered_client_and_simulator(self):
        self.assertIn(
            "if (g_coop_simulator_mode ||\n"
            "                getenv(\"BLUEWAKE_TEST_PLAYER_POSITION\") != NULL)\n"
            "                host_coop_test_player_position(cpu, actor);",
            self.source,
        )
        self.assertIn(
            'getenv("BLUEWAKE_TEST_PLAYER_NEAR_OWN_SHIP");',
            self.source,
        )

    def test_remote_boat_creation_does_not_wait_for_local_ship_pointer(self):
        start = self.source.index(
            "static u32 host_coop_start_runtime_actor(CPUState* cpu, u32 return_pc) {"
        )
        end = self.source.index(
            "\nstatic u32 host_coop_start_rejected_wizzrobe_child_delete(",
            start,
        )
        spawn_path = self.source[start:end]

        # Red Lions Create publishes itself asynchronously through the global
        # singleton. Remote replicas must still be queued before a local ship
        # exists; the return/exception paths restore the verified local pointer
        # or null using host_coop_restore_local_ship_actor().
        self.assertNotIn("waiting for verified local ship", spawn_path)
        self.assertNotIn("remote_ship_snapshot && !local_ship_pointer_valid", spawn_path)
        self.assertIn("host_coop_capture_local_ship_actor(cpu);", spawn_path)
        self.assertIn("actor->owner_player", spawn_path)

    def test_early_overlap_nudge_is_guarded_from_repeating(self):
        self.assertIn(
            "g_coop_local_ship_early_overlap_nudge_applied ||",
            self.early_nudge,
        )

    def test_both_corrections_reset_for_a_new_coop_connection(self):
        connect_start = self.source.index("g_coop_enabled = true;")
        connect_end = self.source.index("if (simulator_role)", connect_start)
        connection_setup = self.source[connect_start:connect_end]
        self.assertIn(
            "g_coop_local_ship_spawn_spacing_applied = false;",
            connection_setup,
        )
        self.assertIn(
            "g_coop_local_ship_early_overlap_nudge_applied = false;",
            connection_setup,
        )


if __name__ == "__main__":
    unittest.main()
