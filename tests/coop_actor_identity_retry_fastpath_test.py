import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopActorIdentityRetryFastPathTest(unittest.TestCase):
    def test_guest_pointer_fallback_rejects_ambiguous_mappings(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("host_coop_runtime_identity_for_guest(uint32_t guest_actor)")
        end = source.index("static BlueWakeCoopRuntimeIdentityEntry*\nhost_coop_runtime_identity_for_actor_id(", start)
        lookup = source[start:end]
        self.assertIn("if (g_coop_runtime_identity_index.valid)\n        return NULL;", lookup)
        self.assertIn("match != NULL", lookup)
        self.assertIn("return match;", lookup)
        self.assertNotIn("if (entry->guest_actor == guest_actor)\n            return entry;", lookup)

    def test_player_links_use_player_slot_transforms_not_runtime_actor_ids(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("static uint64_t host_coop_runtime_actor_identity(")
        end = source.index("static bool host_coop_actor_relevant_to_players(", start)
        identity = source[start:end]
        player_guard = identity.index(
            "if (profile == BLUEWAKE_COOP_PLAYER_PROFILE)"
        )
        scene_tracker = identity.index(
            "host_coop_runtime_identity_update_scene(stage)"
        )
        self.assertIn("return 0u;", identity[player_guard:scene_tracker])
        self.assertLess(player_guard, scene_tracker)

    def test_guest_identity_lookup_is_the_retry_fallback(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("if (set_id == UINT16_MAX && !placed_movebox && actor_id == 0u")
        end = source.index("if (!g_coop_simulator_mode && g_coop_wildlife_trace_enabled", start)
        retry = source[start:end]
        self.assertIn("actor_id = host_coop_runtime_actor_identity(", retry)
        self.assertIn("if (actor_id == 0u)", retry)
        self.assertIn("host_coop_runtime_identity_for_guest(actor)", retry)
        self.assertLess(retry.index("if (actor_id == 0u)"),
                        retry.index("host_coop_runtime_identity_for_guest(actor)"))

    def test_rejected_parent_bind_is_retried_at_a_bounded_interval(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index("if (identity_already_known) {")
        end = source.index("const uint64_t signature_id", start)
        retry = source[start:end]
        self.assertIn("g_host_retrace_count < known_identity->parent_bind_retry_retrace", retry)
        self.assertLess(
            retry.index("g_host_retrace_count < known_identity->parent_bind_retry_retrace"),
            retry.index("host_coop_actor_parent_bind("),
        )
        self.assertIn("g_host_retrace_count + 120u", retry)

    def test_recycled_process_id_releases_only_an_unreadable_old_actor(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.rindex("static bool host_coop_actor_parent_bind(")
        end = source.index(
            "static void host_coop_runtime_identity_update_scene(", start
        )
        bind = source[start:end]
        old_actor_check = bind.index(
            "!host_coop_guest_address(cpu, previous_guest_actor, 0x290u)"
        )
        forget = bind.index("bluewake_coop_actor_parent_forget(", old_actor_check)
        rebind = bind.index("bluewake_coop_actor_parent_bind(", forget)
        self.assertLess(old_actor_check, forget)
        self.assertLess(forget, rebind)
        # A recycled process can rematerialize the same stable actor ID at a
        # different address. Recovery is based on the stale guest allocation,
        # not on the stable ID changing.
        self.assertNotIn("previous_actor_id != actor_id", bind)
        self.assertIn("previous_guest_actor != guest_actor", bind)

    def test_identity_last_seen_touch_uses_actor_index_and_skips_zero_ids(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "// This resolver runs from actor Execute and draw hooks. A missing or\n"
            "    // provisional identity is common while a remote actor is being matched;"
        )
        end = source.index(
            "if (observed == BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE &&",
            start,
        )
        touch = source[start:end]
        self.assertIn("if (id != 0u && actor_pointer != 0u)", touch)
        self.assertIn("host_coop_runtime_identity_for_guest(actor_pointer)", touch)
        self.assertNotIn("for (uint16_t", touch)
        self.assertNotIn("for (size_t", touch)


if __name__ == "__main__":
    unittest.main()
