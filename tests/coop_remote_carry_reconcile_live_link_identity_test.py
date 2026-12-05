import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]


class CoopRemoteCarryReconcileLiveLinkIdentityTest(unittest.TestCase):
    def test_reconciliation_reads_held_binding_from_live_link_singleton(self):
        source = (ROOT / "runtime/host/src/main.c").read_text(encoding="utf-8")
        start = source.index(
            "if (authoritative_actor->active != 0u &&\n"
            "                bluewake_coop_actor_profile_can_be_carried("
        )
        end = source.index(
            "const uint32_t actor_status = mem_read32(", start
        )
        reconcile = source[start:end]

        self.assertIn("reconcile_local_link", reconcile)
        self.assertIn(
            "host_coop_guest_address(\n"
            "                        cpu, BLUEWAKE_GUEST_PLAYER, 4u)",
            reconcile,
        )
        self.assertIn(
            "mem_read32(cpu, BLUEWAKE_GUEST_PLAYER)", reconcile
        )
        self.assertIn("reconcile_local_link + 0x318Cu", reconcile)
        self.assertIn("reconcile_local_link + 0x3190u", reconcile)
        self.assertIn("held_actor, actor,\n                            reconcile_local_link)", reconcile)
        self.assertIn("bluewake_coop_carry_binding_has_partial_match(", reconcile)
        self.assertIn("reconcile_local_link) ||", reconcile)
        self.assertNotIn("g_coop_local_player", reconcile)


if __name__ == "__main__":
    unittest.main()
