"""End-to-end source pattern test for the carried-rock co-op lifecycle.

The existing coop_carry_* tests each cover one slice (draw probe, binding,
room release, live-link identity, auto-interact, live-link reconcile). None
chain the full flow:

    local Link grabs a DRC stone / STONE2
      -> capture frame publishes carrier_player + carry_prop
      -> remote peer receives the snapshot
      -> remote visual refresh latches THROWSTONE event bit 0x0310 so the
         replicated model submits
      -> local Link releases, held-process drops
      -> owner's next snapshot captures position + speed + speedF for the
         flying stone so peers can track it

If the "invisible rock / camera jump" ever regresses, this test fails at the
exact stage that lost its wiring. It is deliberately strict about the ordered
pairing of (a) grab and (b) release-with-speed-capture living in the same
snapshot-building section, because that locality is what guarantees peers see
a continuous carrier -> inertial-prop transition without an intermediate
"loose rock at zero speed" frame.

This is a source-structure test, not a gameplay test. It proves the code path
is wired; it does not prove the pixels look right.
"""

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "runtime" / "host" / "src" / "main.c"
LIFECYCLE = ROOT / "runtime" / "host" / "src" / "coop_actor_lifecycle.c"
PROTOCOL = ROOT / "runtime" / "host" / "src" / "coop_protocol.c"


class CoopCarryRockEndToEndSourceTest(unittest.TestCase):
    """Chain the grab -> remote-display -> release -> throw source stages."""

    @classmethod
    def setUpClass(cls):
        cls.main = MAIN.read_text(encoding="utf-8")
        cls.lifecycle = LIFECYCLE.read_text(encoding="utf-8")
        cls.protocol = PROTOCOL.read_text(encoding="utf-8")

    # ------------------------------------------------------------------
    # Stage 1 — grab: owner publishes carrier_player + carry_prop on stone
    # ------------------------------------------------------------------
    def test_grab_publishes_carrier_and_carry_prop_for_stone_profiles(self):
        source = self.main
        # Anchor on the enclosing if-condition so the slice captures the
        # carryable + binding guards as well as the body.
        grab_anchor = source.index(
            "if (bluewake_coop_actor_profile_can_be_carried(\n"
            "                        snapshot.profile_name) && carry_binding_readable &&\n"
            "                    carry_binding_is_candidate)"
        )
        slice_end = source.index(
            "// Retail's heavy-lift check requires both the", grab_anchor
        )
        grab = source[grab_anchor:slice_end]

        # Carrier player is set from the local gameplay slot (1-based) and the
        # snapshot is marked as a physical prop before release can be
        # distinguished from a plain item pickup.
        self.assertIn(
            "snapshot.carrier_player = (uint8_t)(\n"
            "                        host_coop_local_gameplay_slot() + 1u);",
            grab,
        )
        self.assertIn("snapshot.carry_prop = 1u;", grab)

        # The grab gate still requires the profile to be carryable and a
        # resolved carry binding; otherwise a wrong actor could inherit
        # carrier_player.
        self.assertIn(
            "bluewake_coop_actor_profile_can_be_carried(\n"
            "                        snapshot.profile_name)",
            grab,
        )
        self.assertIn("carry_binding_readable &&", grab)
        self.assertIn("carry_binding_is_candidate", grab)

    # ------------------------------------------------------------------
    # Stage 2 — release: owner emits a "released" trace and clears its trace
    # ------------------------------------------------------------------
    def test_release_trace_fires_when_held_process_clears(self):
        source = self.main

        release_anchor = source.index(
            '"[coop-carry-trace] player=%u released "'
        )
        # The release detection lives in an else-if after the "actor_held"
        # trace path; its guard is held_process == 0 or UINT32_MAX plus a
        # cached trace process id.
        start = source.rindex(
            "} else if ((held_process_id == 0u ||\n"
            "                                held_process_id == UINT32_MAX)",
            0,
            release_anchor,
        )
        # The block ends at the closing of the released trace, just before
        # the carry_binding_readable grab gate.
        end = source.index(
            "const bool carry_binding_readable =", release_anchor
        )
        release = source[start:end]

        self.assertIn("g_coop_carry_trace_process_id != 0u", release)
        self.assertIn(
            "g_coop_carry_trace_released_process_id =\n"
            "                            g_coop_carry_trace_process_id;",
            release,
        )
        self.assertIn("g_coop_carry_trace_process_id = 0u;", release)
        self.assertIn(
            '"[coop-carry-trace] player=%u released "\n'
            '                            "held-process=0x%08X retrace=%llu\\n"',
            release,
        )

    # ------------------------------------------------------------------
    # Stage 3 — position + speed capture after release lets peers track the
    # flying stone without a 0-speed stall frame.
    # ------------------------------------------------------------------
    def test_snapshot_captures_position_speed_and_speedF_from_actor(self):
        source = self.main

        # The position + speed snapshot block.  We anchor on the speed_bits
        # memcpy because it is a narrow unique string.
        speed_anchor = source.index(
            "memcpy(snapshot.speed_bits,\n"
            "                       (const uint32_t[3]){"
        )
        # Walk back to the position_bits memcpy that precedes it in the
        # same block, to prove the pairing.
        position_anchor = source.rindex(
            "memcpy(snapshot.position_bits,", 0, speed_anchor
        )
        # And the scalar ground speed that daItem_c uses for inertial props.
        speedF_anchor = source.index(
            "snapshot.speed_f_bits = mem_read32(cpu, actor + 0x254u);",
            speed_anchor,
        )

        block = source[position_anchor:speedF_anchor + 128]

        # Correct retail actor offsets: position at 0x1F8..0x200,
        # speed vector at 0x220..0x228, speedF at 0x254.
        self.assertIn("mem_read32(cpu, actor + 0x1F8u)", block)
        self.assertIn("mem_read32(cpu, actor + 0x1FCu)", block)
        self.assertIn("mem_read32(cpu, actor + 0x200u)", block)
        self.assertIn("mem_read32(cpu, actor + 0x220u)", block)
        self.assertIn("mem_read32(cpu, actor + 0x224u)", block)
        self.assertIn("mem_read32(cpu, actor + 0x228u)", block)
        self.assertIn("mem_read32(cpu, actor + 0x254u)", block)

    def test_owner_post_release_trace_reports_speed_vector_and_status(self):
        source = self.main
        start = source.index('"[coop-carry-trace] owner-post-release "')
        end = source.index(
            "g_coop_carry_trace_released_next_retrace =\n"
            "                        g_host_retrace_count + 15u;",
            start,
        )
        trace = source[start:end]

        # The owner-post-release trace must carry the full inertial state so
        # the invisible-rock / camera-jump report has evidence to point at.
        self.assertIn('"process=0x%08X retrace=%llu carrier=%u "', trace)
        self.assertIn('"pos=(%.1f,%.1f,%.1f) speed=(%.2f,%.2f,%.2f) "', trace)
        self.assertIn('"speedF=%.2f status=0x%08X\\n"', trace)
        self.assertIn("host_f32(snapshot.speed_bits[0])", trace)
        self.assertIn("host_f32(snapshot.speed_f_bits)", trace)
        self.assertIn("mem_read32(cpu, actor + 0x1C4u)", trace)

    # ------------------------------------------------------------------
    # Stage 4 — remote peer: THROWSTONE event bit gates model submission.
    # ------------------------------------------------------------------
    def test_remote_peer_latches_throwstone_event_bit_for_drc_stone(self):
        source = self.main

        start = source.index(
            "// Retail daThrowstone_c::_draw skips model submission unless save event\n"
            "    // bit 0x0310 is set."
        )
        end = source.index("BlueWakeCoopVisualPose stone2_pose", start)
        gate = source[start:end]

        # Only latch under the correct conditions: remote carrier and the
        # DRC stone profile.  A local carrier must not be short-circuited
        # through this path because retail already sets the bit for them.
        self.assertIn(
            "if (remote_carrier &&\n"
            "        snapshot->profile_name == BLUEWAKE_COOP_DRC_STONE_PROFILE)",
            gate,
        )
        self.assertIn(
            "const u32 throwstone_event_byte = 0x803C522Fu;", gate
        )
        # The bit is 0x10, not any larger value — this is the existing
        # shared-progress mask bit for 0x0310 within the event byte.
        self.assertIn("(event_flags & 0x10u) == 0u", gate)
        self.assertIn(
            "mem_write8(cpu, throwstone_event_byte,\n"
            "                           (u8)(event_flags | 0x10u));",
            gate,
        )
        # Must consult host_coop_progress_read8 so the write is not
        # redundant with existing peer state.
        self.assertIn("host_coop_progress_read8(cpu, throwstone_event_byte)", gate)

    # ------------------------------------------------------------------
    # Stage 5 — remote item-replica draw flags honour the authoritative
    # carrier so a released prop reappears and a held prop stays hidden
    # for every peer except the carrier.
    # ------------------------------------------------------------------
    def test_item_replica_draw_flags_follow_remote_carrier(self):
        lifecycle = self.lifecycle
        start = lifecycle.index(
            "uint8_t bluewake_coop_item_replica_draw_flags("
        )
        end = lifecycle.index(
            "uint32_t bluewake_coop_actor_reconcile_remote_carry_status(",
            start,
        )
        flags = lifecycle[start:end]

        # A released prop regains its draw bit when the authoritative
        # snapshot says it is visible or the actor is being carried
        # remotely; a locally held prop keeps its retail draw state.
        self.assertIn("snapshot_visible || force_remote_carried_draw", flags)
        self.assertIn("local_draw_flags | 0x01u", flags)
        self.assertIn("local_draw_flags & (uint8_t)~0x01u", flags)

    def test_protocol_carry_draw_visible_bit_round_trips(self):
        # The authoritative carry visibility bit must survive the wire so
        # the replica draw flags above have signal to act on.  Bit layout
        # in packet byte 187: 0x04 = visible, 0x08 = valid.
        protocol = self.protocol
        self.assertIn("out[187] |= 0x04u", protocol)
        self.assertIn("out[187] |= 0x08u", protocol)
        self.assertIn("(in[187] >> 2u) & 0x01u", protocol)

    # ------------------------------------------------------------------
    # Stage ordering — grab must be set before the always-capture position
    # and speed block in the same per-actor snapshot-building iteration,
    # so a frame that straddles the release never ships a zero-speed stone.
    # ------------------------------------------------------------------
    def test_grab_precedes_position_speed_capture_in_same_snapshot_loop(self):
        source = self.main
        grab_offset = source.index(
            "snapshot.carry_prop = 1u;"
        )
        position_offset = source.index(
            "memcpy(snapshot.position_bits,", grab_offset
        )
        speed_offset = source.index(
            "memcpy(snapshot.speed_bits,", position_offset
        )
        # The three live in order inside a single snapshot-building block,
        # with no intervening function boundary (no `^static ` definition
        # between them, which would prove they are in different functions).
        between = source[grab_offset:speed_offset]
        self.assertNotRegex(
            between,
            r"\nstatic\s+(?:u32|u64|void|bool|int|BlueWake)",
            "grab, position, and speed must share one snapshot-building function",
        )

    # ------------------------------------------------------------------
    # Harness — test must stay runnable from the repo root with `py -3`.
    # ------------------------------------------------------------------
    def test_this_file_is_a_py3_unittest_entrypoint(self):
        # Ensure the test infrastructure sees this as a discoverable test.
        this = Path(__file__).read_text(encoding="utf-8")
        self.assertIn("if __name__ == \"__main__\":", this)
        self.assertIn("unittest.main()", this)


if __name__ == "__main__":
    unittest.main()
