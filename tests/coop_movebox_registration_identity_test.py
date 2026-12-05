"""Keep authored Moveboxes out of the runtime-birth retry queue."""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "runtime" / "host" / "src" / "main.c").read_text(
    encoding="utf-8"
)


class CoopMoveboxRegistrationIdentityTests(unittest.TestCase):
    def test_placed_movebox_registration_skips_runtime_pending_path(self):
        start = SOURCE.index("static void host_coop_runtime_actor_registered(")
        end = SOURCE.index("static void host_coop_runtime_actor_prepare_phase1(", start)
        registration = SOURCE[start:end]

        placed_identity = registration.index(
            "host_coop_movebox_uses_placed_identity("
        )
        pending_skip = registration.index("bluewake_coop_actor_pending_forget(",
                                           placed_identity)
        pending_return = registration.index("return;", pending_skip)
        generic_runtime_path = registration.index(
            "host_coop_runtime_actor_defer(actor,"
        )

        self.assertIn("const uint16_t set_id = mem_read16(cpu, actor + 0x1BCu);",
                      registration)
        self.assertIn("const bool parent_is_root = parent_process_id == UINT32_MAX;",
                      registration)
        self.assertLess(placed_identity, pending_skip)
        self.assertLess(pending_skip, pending_return)
        self.assertLess(pending_return, generic_runtime_path)

    def test_birth_ticket_still_excludes_runtime_movebox_from_placed_identity(self):
        start = SOURCE.index("static bool host_coop_movebox_uses_placed_identity(")
        end = SOURCE.index("static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor_internal(", start)
        helper = SOURCE[start:end]

        self.assertIn("ticket.profile_name == profile", helper)
        self.assertIn("ticket.parent_process_id == parent_process_id", helper)
        self.assertIn("return false;", helper)


if __name__ == "__main__":
    unittest.main()
