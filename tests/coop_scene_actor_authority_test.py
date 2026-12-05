import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopSceneActorAuthorityTest(unittest.TestCase):
    def test_new_player_actor_does_not_default_to_player_one_authority(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        capture_start = source.index(
            "const uint8_t actor_publisher_owner_slot ="
        )
        capture_end = source.index(
            "for (u8 i = 0; i < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++i)",
            capture_start,
        )
        capture = source[capture_start:capture_end]
        self.assertIn(
            "snapshot.owner_slot =\n"
            "                    BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;",
            capture,
        )

        authority_start = source.index(
            "const BlueWakeCoopActorSnapshot* prior_authority =",
            capture_end,
        )
        authority_end = source.index(
            "if (!bluewake_coop_actor_publisher_may_publish(",
            authority_start,
        )
        authority = source[authority_start:authority_end]
        self.assertIn("snapshot.owner_slot = prior_authority->owner_slot;", authority)
        self.assertIn(
            "snapshot.ownership_epoch =\n"
            "                            prior_authority->ownership_epoch;",
            authority,
        )

    def test_player_actor_markers_and_tombstones_use_unassigned_owner(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        marker_blocks = source.split(
            "BlueWakeCoopActorSnapshot unavailable = {0};"
        )[1:]
        self.assertEqual(len(marker_blocks), 3)
        for block in marker_blocks:
            self.assertIn(
                "unavailable.owner_slot =\n"
                "                BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;",
                block[:180],
            )

        for declaration, field in (
            ("BlueWakeCoopActorSnapshot tombstone = {0};", "tombstone"),
            ("BlueWakeCoopActorSnapshot local_tombstone = {0};",
             "local_tombstone"),
        ):
            start = source.index(declaration)
            self.assertIn(
                f"{field}.owner_slot =", source[start:start + 220]
            )

        current_actor_start = source.index(
            "const BlueWakeCoopActorSnapshot* current_actor = NULL;"
        )
        current_actor_end = source.index(
            "bluewake_coop_runtime_actor_deletion_is_non_authoritative_replica(",
            current_actor_start,
        )
        deletion_authority = source[current_actor_start:current_actor_end]
        self.assertIn("tombstone.owner_slot = current_actor->owner_slot;",
                      deletion_authority)
        self.assertIn(
            "tombstone.ownership_epoch = current_actor->ownership_epoch;",
            deletion_authority,
        )

        ship_capture = source.index(
            "BlueWakeCoopActorSnapshot snapshot = {0};",
            source.index("static void host_coop_simulator_refresh_owned_ship_snapshot"),
        )
        self.assertIn(
            "snapshot.owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;",
            source[ship_capture:ship_capture + 200],
        )

    def test_player_actor_publisher_drops_foreign_replicas_but_keeps_carry(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        start = source.index("bool snapshot_relevant =")
        end = source.index(
            "if (g_coop_test_moblin_spear &&", start
        )
        capture = source[start:end]
        self.assertIn("g_coop_player_actor_publishing", capture)
        self.assertIn("g_coop_actor_index_ready", capture)
        self.assertIn("bluewake_coop_actor_index_find(", capture)
        self.assertIn(
            "bluewake_coop_actor_publisher_may_publish(", capture
        )
        self.assertIn("snapshot.carrier_player", capture)
        self.assertIn("snapshot_relevant = false;", capture)

    def test_player_scene_owner_keeps_native_actor_simulation(self):
        source = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
            encoding="utf-8"
        )
        owner_start = source.index(
            "const bool locally_authoritative_scene_actor ="
        )
        owner_end = source.index(
            "if (local_ship_process_matches", owner_start
        )
        owner = source[owner_start:owner_end]
        self.assertIn("!g_coop_simulator_mode", owner)
        self.assertIn("g_coop_player_actor_publishing", owner)
        self.assertIn("authoritative_actor->owner_slot == local_slot", owner)
        self.assertIn("!remote_owned_ship_snapshot", owner)

        remote_ship_start = source.index(
            "const bool remote_owned_ship_snapshot ="
        )
        remote_ship_end = source.index(
            "const bool locally_authoritative_scene_actor =", remote_ship_start
        )
        remote_ship = source[remote_ship_start:remote_ship_end]
        self.assertIn(
            "authoritative_actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE",
            remote_ship,
        )
        self.assertIn(
            "authoritative_actor->owner_player != (uint8_t)(local_slot + 1u)",
            remote_ship,
        )

        # The two separate `if (authoritative_actor != NULL && !locally_owned_ship
        # && …)` blocks (one guarding revision_update, one guarding apply)
        # were consolidated into a single guard with the same
        # !locally_authoritative_scene_actor requirement. Verify the
        # consolidated guard and the downstream apply gate still exist and
        # that at least one revision_update call still runs.
        guard_start = source.index(
            "if (authoritative_actor != NULL && !locally_owned_ship &&",
            owner_end,
        )
        guard = source[guard_start:guard_start + 220]
        self.assertIn("!locally_authoritative_scene_actor", guard)
        self.assertIn("bluewake_coop_actor_revision_update(", source)
        self.assertIn(
            "if (!locally_owned_ship && !locally_authoritative_scene_actor)",
            source[guard_start:],
        )


if __name__ == "__main__":
    unittest.main()
