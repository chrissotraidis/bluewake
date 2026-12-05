import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopCarriedRoomReleaseTest(unittest.TestCase):
    def test_room_cache_is_scoped_until_native_room_evidence_changes(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("static void host_coop_carried_room_cache_remember(")
        end = source.index("static bool host_coop_stalfos_animation_from_call(", start)
        helpers = source[start:end]

        self.assertIn("room < 0", helpers)
        self.assertIn("bluewake_coop_stage_name_valid(stage)", helpers)
        self.assertIn("memcmp(entry->stage, snapshot->stage_name", helpers)
        self.assertIn("snapshot->room = entry->room;", helpers)
        self.assertIn("snapshot->room != entry->spawn_room", helpers)
        self.assertIn(
            "snapshot.actor_id, carrier_stage, carrier_room,\n"
            "                            snapshot.spawn_room",
            source,
        )
        self.assertIn("if (snapshot->room == entry->room)", helpers)
        self.assertIn("uint32_t process_id;", source)
        self.assertIn("uint64_t actor_id;", source)
        self.assertIn("snapshot.actor_id, carrier_stage, carrier_room", source)
        self.assertIn("bluewake_coop_carry_binding_identity_matches(", helpers)
        self.assertIn("snapshot->actor_id))", helpers)
        self.assertIn("Guest actor addresses are recycled", helpers)

    def test_capture_remembers_held_room_and_applies_it_after_release(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        anchor = source.rindex(
            "snapshot.room = (int8_t)mem_read8(cpu, actor + 0x20Au);"
        )
        start = source.index("if (snapshot.carrier_player != 0u &&", anchor)
        end = source.index(
            "if (host_coop_actor_has_shared_combat_health(", start
        )
        capture = source[start:end]

        self.assertIn("snapshot.room = carrier_room;", capture)
        self.assertIn(
            "host_coop_carried_room_cache_remember(\n"
            "                            actor, mem_read32(cpu, actor + 4u),\n"
            "                            snapshot.actor_id, carrier_stage, carrier_room,\n"
            "                            snapshot.spawn_room);",
            capture,
        )
        self.assertIn("if (snapshot.carrier_player == 0u)", capture)
        self.assertIn(
            "host_coop_carried_room_cache_apply(\n"
            "                        cpu, actor, &snapshot);",
            capture,
        )
        self.assertIn("host_coop_carried_room_cache_forget(actor);", source)


if __name__ == "__main__":
    unittest.main()
