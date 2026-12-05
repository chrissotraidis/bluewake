"""Regression guards for placed KAMOME identity and native binding."""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
PROTOCOL_H = ROOT / "runtime/host/src/coop_protocol.h"
PROTOCOL_C = ROOT / "runtime/host/src/coop_protocol.c"
MAIN_C = ROOT / "runtime/host/src/main.c"


class PlacedKamomeMaterializationTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = PROTOCOL_H.read_text(encoding="utf-8")
        cls.protocol = PROTOCOL_C.read_text(encoding="utf-8")
        cls.main = MAIN_C.read_text(encoding="utf-8")

    def test_existing_wire_field_carries_root_placed_kamome_set_id(self):
        version = re.search(
            r"#define BLUEWAKE_COOP_PROTOCOL_VERSION (\d+)u", self.header
        )
        self.assertIsNotNone(version)
        self.assertGreaterEqual(int(version.group(1)), 101)
        self.assertIn("uint16_t placement_set_id;", self.header)
        self.assertIn("write_u16(out + 134u, actor->placement_set_id);",
                      self.protocol)
        self.assertIn("actor->placement_set_id = read_u16(in + 134u);",
                      self.protocol)
        self.assertIn("actor->placement_set_id != 0u", self.protocol)

    def test_publisher_uses_native_actr_set_id_in_stable_identity(self):
        start = self.main.index("const uint32_t spawn_discriminator =\n"
                                "                    mem_read16(cpu, actor + 0x1BCu)",
                                self.main.index("snapshot.active = 1u;", 20000))
        end = self.main.index("bool runtime_birth_pending", start)
        capture = self.main[start:end]
        self.assertIn("mem_read16(cpu, actor + 0x1BCu)", capture)
        self.assertIn("bluewake_coop_actor_stable_id(", self.main)
        self.assertIn("home_bits, spawn_discriminator)", self.main)

    def test_receiver_binds_only_matching_placed_native_identity(self):
        # The resolver body moved from `_internal` to `_impl` when the
        # internal name became a sampling profiler wrapper. Anchor on the
        # real body.
        start = self.main.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor_impl(")
        end = self.main.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor_internal(",
            start)
        lookup = self.main[start:end]
        self.assertIn("bluewake_coop_actor_stable_id(stage, home_room, profile",
                      lookup)
        self.assertIn("snapshot->placement_set_id == set_id", lookup)
        self.assertIn("snapshot->parent_actor_id == parent_actor_id", lookup)
        self.assertIn("host_coop_placed_replica_bind(", lookup)

    def test_late_native_placement_retires_replica_then_revalidates(self):
        start = self.main.index(
            "static u32 host_coop_start_placed_kamome_duplicate_delete(")
        end = self.main.index(
            "static bool host_coop_runtime_actor_seen_recently(", start)
        lifecycle = self.main[start:end]
        self.assertIn("native_actor_id != authoritative_actor->actor_id",
                      lifecycle)
        self.assertIn("placement_set_id != authoritative_actor->placement_set_id",
                      lifecycle)
        self.assertIn("replica->guest_actor == native_actor", lifecycle)
        self.assertIn("COOP_GUEST_DELETE_ACTOR, replica->guest_actor", lifecycle)
        self.assertIn("const uint64_t exact_id = bluewake_coop_actor_stable_id(",
                      lifecycle)
        self.assertIn("snapshot->placement_set_id == placement_set_id", lifecycle)
        self.assertIn("host_coop_placed_replica_bind(", lifecycle)

    def test_native_binding_keeps_scene_room_filter(self):
        start = self.main.index("static bool host_coop_actor_snapshot_matches_local_room(")
        end = self.main.index("static void host_coop_simulator_record_actor_deletion(",
                              start)
        helper = self.main[start:end]
        self.assertIn("bluewake_coop_transforms_share_play_space(", helper)
        self.assertIn("host_coop_actor_snapshot_matches_local_room(", self.main)

    def test_placed_kamome_parent_map_failure_retries_without_recreating_actor(self):
        start = self.main.index(
            "static void host_coop_runtime_actor_registered(CPUState* cpu, u32 actor) {")
        end = self.main.index(
            "static void host_coop_runtime_actor_prepare_phase1(", start)
        registration = self.main[start:end]
        self.assertIn("entry->status == 2u && entry->placed_replica != 0u",
                      registration)
        self.assertIn("entry->parent_bind_retry_retrace", registration)
        self.assertIn('"placed-kamome-parent-retry"', registration)
        self.assertIn("g_host_retrace_count + 120u", registration)
        self.assertIn("entry->status = 2u;\n        if (!parent_bound)",
                      registration)


if __name__ == "__main__":
    unittest.main()
