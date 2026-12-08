from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class CoopPickupSelectionSourceTest(unittest.TestCase):
    def test_carry_classification_prefers_valid_local_link_over_shared_singleton(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "static bool host_coop_item_is_physical_carry_prop(CPUState* cpu, u32 actor) {"
        )
        end = source.index(
            "static bool host_coop_item_snapshot_is_shareable_reward(", start
        )
        helper = source[start:end]
        local_identity = helper.index("if (g_coop_local_player != 0u &&")
        singleton_fallback = helper.index(
            "if (link == 0u &&\n"
            "        host_coop_guest_address(cpu, BLUEWAKE_GUEST_PLAYER, 4u))"
        )
        self.assertLess(local_identity, singleton_fallback)
        self.assertIn(
            "mem_read16(cpu, g_coop_local_player + 0x0Eu) ==\n"
            "            BLUEWAKE_COOP_PLAYER_PROFILE",
            helper,
        )
        self.assertIn("g_coop_remote_actor_pointers[slot] ==\n", helper)
        self.assertEqual(helper.count("if (!remote_replica)\n"), 2)
        self.assertIn("bluewake_coop_carry_binding_is_locally_held(\n        link, held_actor, actor)", helper)

    def test_physical_carry_props_bypass_reward_reservation(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("static u32 host_coop_item_pickup_begin(CPUState* cpu) {")
        end = source.index("static bool host_coop_is_rupee_item", start)
        pickup = source[start:end]
        actor_guard = pickup.index("if (!actor_valid) {")
        carry_gate = pickup.index(
            "if (host_coop_item_is_physical_carry_prop(cpu, actor))"
        )
        # The first identity call only looks up a pending grant; the reservation
        # path's identity call is the one that must follow the carry and
        # snapshot gates.
        identity = pickup.index("if (!host_coop_item_world_identity(")
        reservation = pickup.index("host_coop_pickup_submit_reservation(txn)")
        self.assertLess(actor_guard, carry_gate)
        self.assertLess(carry_gate, identity)
        self.assertLess(carry_gate, reservation)
        runtime_drop_gate = pickup.index(
            "!host_coop_item_snapshot_is_shareable_reward("
        )
        self.assertLess(runtime_drop_gate, identity)
        self.assertLess(runtime_drop_gate, reservation)
        self.assertIn(
            "bluewake_coop_item_snapshot_is_shareable_reward(\n"
            "        snapshot, item_number, runtime_reward_supported)",
            source,
        )
        self.assertIn("bluewake_coop_carry_binding_is_locally_held(", source)
        self.assertIn("authoritative->carry_prop != 0u", source)

    def test_authenticated_runtime_rewards_are_shareable_but_props_are_not(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        predicate = (
            ROOT / "runtime/host/src/coop_actor_lifecycle.c"
        ).read_text(encoding="utf-8")
        self.assertIn(
            "bool bluewake_coop_item_snapshot_is_shareable_reward(",
            predicate,
        )
        for required in (
            "bluewake_coop_item_snapshot_is_rewardable(actor)",
            "runtime_reward_supported && actor != NULL",
            "actor->runtime_created != 0u",
            "actor->carrier_player == 0u",
            "actor->carry_prop == 0u",
            "(uint8_t)(actor->parameters & 0xFFu) == item_number",
        ):
            self.assertIn(required, predicate)

        remote_start = source.index(
            "const bool latest_rewardable = same_item &&"
        )
        remote_end = source.index("g_coop_item_pickup_pending_actor = 0u;", remote_start)
        remote = source[remote_start:remote_end]
        self.assertIn("host_coop_item_snapshot_is_shareable_reward(", remote)
        remote_pickup = source[
            source.rindex("static u32 host_coop_remote_item_pickup_begin("):
            source.rindex("static void host_coop_pickup_retry_finalizations(")
        ]
        self.assertIn(
            "host_coop_item_is_physical_carry_prop(cpu, actor) ||",
            remote_pickup,
        )

    def test_synchronous_completion_preserves_exact_actor_identity(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("static u32 host_coop_item_pickup_complete(CPUState* cpu) {")
        end = source.index("static void host_coop_pickup_retry_finalizations(", start)
        completion = source[start:end]
        self.assertIn(
            "host_coop_submit_placed_pickup_award_receipt(\n"
            "            cpu, stage, room, item_number, entity_id)",
            completion,
        )

    def test_receipt_selector_uses_exact_entity_when_available(self):
        source = (ROOT / "runtime/host/src/coop_pickup_state.c").read_text(
            encoding="utf-8"
        )
        start = source.index("BlueWakeCoopPickupTxn* bluewake_coop_pickup_find_finalizing(")
        selector = source[start:]
        self.assertIn("entity_id != 0u && txn->entity_id != entity_id", selector)
        self.assertIn("if (match != NULL)", selector)
        self.assertIn("return NULL;", selector)


if __name__ == "__main__":
    unittest.main()
