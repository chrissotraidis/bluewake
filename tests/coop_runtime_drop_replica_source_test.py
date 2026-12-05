"""Regression checks for remote runtime item drops without their source parent."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "runtime" / "host" / "src" / "main.c"


class RuntimeDropReplicaSourceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = SOURCE.read_text(encoding="utf-8")

    def test_item_drop_can_materialize_without_missing_enemy_parent(self):
        start = self.source.index(
            "static u32 host_coop_start_runtime_actor(CPUState* cpu, u32 return_pc)"
        )
        body_start = self.source.index("{", start)
        body_end = self.source.index(
            "static u32 host_coop_start_rejected_wizzrobe_child_delete(",
            body_start,
        )
        spawn = self.source[body_start:body_end]
        parent_gate = spawn.index("bool detached_item_replica = false;")
        parent_fallback = spawn.index(
            "detached_item_replica = true;", parent_gate
        )
        child_factory = spawn.index("COOP_GUEST_CREATE_CHILD", parent_fallback)
        root_factory = spawn.index("COOP_GUEST_CREATE_ACTOR", child_factory)
        self.assertIn(
            "if (actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE)",
            spawn[parent_gate:parent_fallback],
        )
        self.assertIn(
            "actor->parent_actor_id != 0u && !detached_item_replica",
            spawn[child_factory - 180 : child_factory],
        )
        self.assertLess(child_factory, root_factory)

    def test_detached_item_binds_to_the_authoritative_child_identity(self):
        start = self.source.index(
            "static void host_coop_runtime_actor_registered(CPUState* cpu, u32 actor)"
        )
        body_start = self.source.index("{", start)
        body_end = self.source.index(
            "static void host_coop_runtime_actor_prepare_phase1(", body_start
        )
        registration = self.source[body_start:body_end]
        detached = registration.index(
            "registered detached runtime item replica"
        )
        fallback = registration[registration.rfind(
            "if (!g_coop_simulator_mode && g_coop_runtime_actor_sync &&",
            0,
            detached,
        ):detached]
        self.assertIn("profile == BLUEWAKE_COOP_ITEM_PROFILE", fallback)
        self.assertIn("parent_is_root", fallback)
        self.assertIn("authoritative->parent_actor_id == 0u", fallback)
        self.assertIn("entry->process_id != process_id", fallback)
        self.assertIn("authoritative->parameters != parameters", fallback)
        self.assertIn("authoritative->spawn_room", fallback)
        self.assertIn("authoritative->spawn_position_bits", fallback)
        self.assertIn("authoritative_signature", fallback)
        self.assertIn("entry->signature_id != authoritative_signature", fallback)
        self.assertIn("entry->signature_id", fallback)
        self.assertIn("bound_actor_id != entry->actor_id", fallback)
        self.assertIn('"detached-runtime-item-replica"', fallback)

    def test_rupee_drops_use_the_generic_item_replica_path(self):
        # Loot item IDs vary by drop type, so replica admission must key off
        # the authenticated ITEM actor identity rather than reward/item ID.
        start = self.source.index(
            "static u32 host_coop_start_runtime_actor(CPUState* cpu, u32 return_pc)"
        )
        body_start = self.source.index("{", start)
        body_end = self.source.index(
            "static u32 host_coop_start_rejected_wizzrobe_child_delete(",
            body_start,
        )
        spawn = self.source[body_start:body_end]
        self.assertIn(
            "bluewake_coop_runtime_render_only_profile_allowed(\n"
            "                     actor->profile_name, BLUEWAKE_COOP_BOMB_PROFILE)",
            spawn,
        )
        self.assertIn(
            "if (actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE)", spawn
        )
        self.assertIn("detached_item_replica = true;", spawn)
        self.assertNotIn("actor->item_number", spawn)
        self.assertNotIn("actor->parameters == 0x01u", spawn)


if __name__ == "__main__":
    unittest.main()
