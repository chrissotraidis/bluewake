"""Source regression for runtime rupee replicas at the client boundary.

These checks cover admission, materialization, remote visibility, and pickup
routing. They do not substitute for an in-game render/pickup observation.
"""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
HOST = ROOT / "runtime" / "host" / "src" / "main.c"
LIFECYCLE = ROOT / "runtime" / "host" / "src" / "coop_actor_lifecycle.c"


def function_region(source, signature, next_signature):
    start = source.index(signature)
    end = source.index(next_signature, start)
    return source[start:end]


class RuntimeRupeeClientProbeSourceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.host = HOST.read_text(encoding="utf-8")
        cls.lifecycle = LIFECYCLE.read_text(encoding="utf-8")

    def test_remote_runtime_item_snapshot_reaches_replica_factory(self):
        spawn = function_region(
            self.host,
            "static u32 host_coop_start_runtime_actor(CPUState* cpu, u32 return_pc)",
            "static u32 host_coop_start_rejected_wizzrobe_child_delete(",
        )
        self.assertIn("actor->active", spawn)
        self.assertIn("bluewake_coop_actor_snapshot_in_render_interest(", spawn)
        self.assertIn("g_coop_frame.simulator_active", spawn)
        self.assertIn("bluewake_coop_runtime_actor_matches_scene(actor, local)", spawn)
        self.assertIn("expected_id != actor->actor_id", spawn)
        self.assertIn("actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE", spawn)
        self.assertIn("detached_item_replica = true;", spawn)
        self.assertIn("host_coop_use_runtime_spawn_fields(cpu, local_player, actor)", spawn)
        self.assertIn("actor->profile_name, actor->parameters, local_player + 0x1F8u", spawn)
        self.assertIn("COOP_GUEST_CREATE_CHILD", spawn)
        self.assertIn("COOP_GUEST_CREATE_ACTOR", spawn)

    def test_item_visibility_is_sampled_for_placed_and_runtime_item_snapshots(self):
        capture_start = self.host.index(
            "snapshot.active = 1u;\n                snapshot.revision = g_coop_simulator_actor_revision;"
        )
        capture = self.host[capture_start:capture_start + 1800]
        item_sample = capture.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&"
        )
        runtime_classification = capture.index("snapshot.runtime_created =")
        self.assertLess(runtime_classification, item_sample)
        sampled_item = capture[item_sample:item_sample + 650]
        self.assertIn("snapshot.carry_draw_visible =", sampled_item)
        self.assertIn("snapshot.carry_draw_visible_valid = 1u", sampled_item)
        self.assertIn("actor + 0x63Bu", sampled_item)
        self.assertIn("for every ITEM snapshot", capture)

    def test_detached_remote_item_replica_binds_to_server_actor_id(self):
        registration = function_region(
            self.host,
            "static void host_coop_runtime_actor_registered(CPUState* cpu, u32 actor) {",
            "static void host_coop_runtime_actor_prepare_phase1(CPUState* cpu,",
        )
        for evidence in (
            "profile == BLUEWAKE_COOP_ITEM_PROFILE",
            "authoritative->runtime_created == 0u",
            "authoritative->parameters != parameters",
            "authoritative->spawn_position_bits",
            "entry->signature_id != authoritative_signature",
            "bound_actor_id != entry->actor_id",
            '"detached-runtime-item-replica"',
            "entry->status = 2u",
        ):
            self.assertIn(evidence, registration)

    def test_remote_item_visual_refresh_can_force_authoritative_visibility(self):
        visual = function_region(
            self.host,
            "static u32 host_coop_remote_carryable_visual_refresh_begin(",
            "static bool host_coop_remote_ship_apply_snapshot_pose(",
        )
        self.assertIn("remote_owner", visual)
        self.assertIn("remote_carrier", visual)
        self.assertIn("BLUEWAKE_COOP_ITEM_PROFILE", visual)
        self.assertIn("bluewake_coop_item_replica_visibility_is_authoritative(", visual)
        self.assertIn("bluewake_coop_item_replica_draw_flags(", visual)
        self.assertIn("actor + 0x63Bu", visual)
        visibility = function_region(
            self.lifecycle,
            "bool bluewake_coop_item_replica_visibility_is_authoritative(",
            "bool bluewake_coop_actor_snapshot_within_horizontal_radius(",
        )
        self.assertIn("if (remote_carrier)\n        return true;", visibility)
        self.assertNotIn("actor->runtime_created != 0u", visibility)
        self.assertIn(
            "return actor->carry_draw_visible_valid != 0u &&\n"
            "        actor->carry_draw_visible != 0u;",
            visibility,
        )

    def test_rupee_item_pickup_uses_authenticated_shared_claim_path(self):
        pickup = function_region(
            self.host,
            "static u32 host_coop_item_pickup_begin(CPUState* cpu) {",
            "static bool host_coop_is_rupee_item(u8 item_number) {",
        )
        self.assertIn("g_coop_simulator_mode || !bluewake_coop_client_connected()", pickup)
        self.assertIn("host_coop_item_is_physical_carry_prop(cpu, actor)", pickup)
        self.assertIn("host_coop_item_snapshot_is_shareable_reward(", pickup)
        self.assertIn("host_coop_item_world_identity(cpu, actor", pickup)
        self.assertIn("bluewake_coop_pickup_begin(", pickup)
        self.assertIn("host_coop_pickup_submit_reservation(txn)", pickup)
        self.assertIn("BLUEWAKE_COOP_PICKUP_ACTION_GRANT_REWARD", pickup)

        reward = function_region(
            self.host,
            "static bool host_coop_item_snapshot_is_shareable_reward(",
            "static u32 host_coop_item_pickup_begin(",
        )
        self.assertIn("host_coop_is_rupee_item(item_number)", reward)
        self.assertIn("bluewake_coop_item_snapshot_is_shareable_reward(", reward)
        self.assertIn("actor->runtime_created != 0u", self.lifecycle)
        self.assertIn("(uint8_t)(actor->parameters & 0xFFu) == item_number", self.lifecycle)


if __name__ == "__main__":
    unittest.main()
