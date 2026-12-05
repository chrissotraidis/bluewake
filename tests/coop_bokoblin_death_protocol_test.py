from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]


class BokoblinDeathProtocolContractTest(unittest.TestCase):
    def test_death_extension_is_profile_scoped_and_canonical_hp_gated(self):
        header = (ROOT / "runtime/host/src/coop_protocol.h").read_text()
        protocol = (ROOT / "runtime/host/src/coop_protocol.c").read_text()
        runtime = (ROOT / "runtime/host/src/main.c").read_text()

        version = re.search(
            r"#define BLUEWAKE_COOP_PROTOCOL_VERSION (\d+)u", header)
        self.assertIsNotNone(version)
        self.assertGreaterEqual(int(version.group(1)), 115)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH 0x04u",
                      header)
        self.assertIn("actor->health != 0", protocol)
        self.assertIn("actor->profile_name != BLUEWAKE_COOP_BOKOBLIN_PROFILE",
                      protocol)
        self.assertIn("write_u32(out + 158u, actor->bokoblin_death_joint_phase)",
                      protocol)
        self.assertIn("actor->bokoblin_death_reaction_state = in[149]",
                      protocol)

        capture_at = runtime.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&"
        )
        capture_end = runtime.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE",
            capture_at,
        )
        capture = runtime[capture_at:capture_end]
        self.assertIn("snapshot.health == 0", capture)
        self.assertIn("death_reaction + 0x488u", capture)
        self.assertIn("death_reaction + 0x4A8u", capture)

    def test_same_poll_deletion_keeps_early_reaction_proof(self):
        runtime = (ROOT / "runtime/host/src/main.c").read_text()
        deletion_at = runtime.index(
            "// Keep the retail terminal proof when a placed Bokoblin is deleted"
        )
        deletion_end = runtime.index(
            "// Preserve the placed Moblin's terminal proof", deletion_at
        )
        deletion = runtime[deletion_at:deletion_end]
        self.assertIn("early_death_reaction_proof", deletion)
        self.assertIn("action == 0", deletion)
        self.assertIn("death_reaction + 0x488u", deletion)
        self.assertIn("tombstone.health = 0", deletion)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH", deletion)

        chuchu_at = runtime.index(
            "// A ChuChu can enter its terminal action and be deleted"
        )
        chuchu_end = runtime.index(
            "// Preserve the placed Moblin's terminal proof", chuchu_at
        )
        chuchu_deletion = runtime[chuchu_at:chuchu_end]
        self.assertIn("health == 0", chuchu_deletion)
        self.assertIn("current_action == 4u", chuchu_deletion)
        self.assertIn("action_state == 0x35u", chuchu_deletion)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION",
                      chuchu_deletion)
        self.assertIn(
            "bluewake_coop_chuchu_death_animation_frame_read(",
            chuchu_deletion,
        )

        apply_at = runtime.index(
            "// Only a server frame with canonical zero HP may install the"
        )
        apply_end = runtime.index(
            "if ((authoritative_actor->state_flags &\n"
            "                 BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION)",
            apply_at,
        )
        apply = runtime[apply_at:apply_end]
        self.assertIn("authoritative_actor->health == 0", apply)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH", apply)
        self.assertIn("mem_write16(cpu, death_reaction + 0x488u", apply)
        self.assertIn("mem_write32(cpu, death_reaction + 0x478u", apply)


if __name__ == "__main__":
    unittest.main()
