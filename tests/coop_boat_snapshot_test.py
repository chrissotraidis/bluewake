"""Static regression for guest-memory bounds around boat joint snapshots."""

from pathlib import Path
import json
import shutil
import subprocess
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN_C = ROOT / "runtime" / "host" / "src" / "main.c"
ACTOR_INDEX_C = ROOT / "runtime" / "host" / "src" / "coop_actor_index.c"
COOP_SERVER_C = ROOT / "windows" / "src" / "coop_server.c"
COOP_CLIENT_C = ROOT / "runtime" / "host" / "src" / "coop_client.c"
OPTIONS_TXT = ROOT / "mods" / "betterww" / "options.txt"
GAME_OPTIONS_C = ROOT / "runtime" / "host" / "src" / "game_options.c"
BOAT_HARNESS = ROOT / "windows" / "coop-launchers" / "TEST_ALL_LOCAL.ps1"


def requires_boat_harness(test):
    return unittest.skipUnless(
        BOAT_HARNESS.is_file(),
        "local boat automation harness is not included in this source checkout",
    )(test)


@unittest.skipUnless(BOAT_HARNESS.is_file(),
                     "local boat automation harness is not included in this source checkout")
class BoatHarnessRideEvidenceParserTest(unittest.TestCase):
    def test_simulator_native_samples_count_as_sustained_riding(self):
        pwsh = shutil.which("pwsh")
        if pwsh is None:
            self.skipTest("PowerShell Core is required to execute the harness parser")

        source = BOAT_HARNESS.read_text(encoding="utf-8")
        start = source.index("function Get-PlayerOneRidingStateLines(")
        end = source.index("\n$ErrorActionPreference", start)
        parser = source[start:end]
        samples = [
            "[coop-sim-ship-input] after retrace=2545 slot=1 player=0x80AAAED4 proc=0x000000AA itemTrigger=0x00 itemButton=0x00 equip=0x0100 cpadHold=0x0000 cpadTrigger=0x0000 frameButtons=0x0000 ride=0x00010000 playX=0x78 savedX=1 itemX=0x78 shipMode=2",
            "[coop-sim-ship-input] after retrace=2602 slot=1 player=0x80AAAED4 proc=0x000000AA itemTrigger=0x00 itemButton=0x00 equip=0x0100 cpadHold=0x0000 cpadTrigger=0x0000 frameButtons=0x0000 ride=0x00010000 playX=0x78 savedX=1 itemX=0x00 shipMode=2",
            "[coop-sim-ship-input] after retrace=2605 slot=1 player=0x80AAAED4 proc=0x000000AA itemTrigger=0x00 itemButton=0x00 equip=0x0100 cpadHold=0x0000 cpadTrigger=0x0000 frameButtons=0x0000 ride=0x00010000 playX=0x78 savedX=1 itemX=0x78 shipMode=2",
            "[coop-sim-ship-input] after retrace=2622 slot=1 player=0x80AAAED4 proc=0x000000AA itemTrigger=0x00 itemButton=0x00 equip=0x0100 cpadHold=0x0000 cpadTrigger=0x0000 frameButtons=0x0000 ride=0x00010000 playX=0x78 savedX=1 itemX=0x00 shipMode=2",
            "[coop-sim-ship-input] after retrace=2627 slot=1 player=0x80AAAED4 proc=0x000000AA itemTrigger=0x00 itemButton=0x00 equip=0x0100 cpadHold=0x0000 cpadTrigger=0x0000 frameButtons=0x0000 ride=0x00010000 playX=0x78 savedX=1 itemX=0x78 shipMode=2",
            "[coop-sim-ship-input] after retrace=2630 slot=1 player=0x80AAAED4 proc=0x00000089 itemTrigger=0x00 itemButton=0x00 equip=0x0100 cpadHold=0x0000 cpadTrigger=0x0000 frameButtons=0x0000 ride=0x00010000 playX=0x78 savedX=1 itemX=0x78 shipMode=0",
            "[coop-sim-ship-input] after retrace=2700 slot=2 player=0x80AAAED4 proc=0x000000AA ride=0x00010000 shipMode=2",
            "[coop-sim-ship-input] before retrace=2701 slot=1 player=0x80AAAED4 proc=0x000000AA ride=0x00010000 shipMode=2",
            "[coop-sim-ship-input] after retrace=2702 slot=1 player=0x80AAAED4 proc=0x000000AA ride=0x00000000 shipMode=2",
            "[coop-sim-ship-input] after retrace=2703 slot=1 player=0x80AAAED4 proc=0x000000AA ride=0x00010000 shipMode=0",
            "[coop-local-boat-state] retrace=2500 slot=1 proc=0x00000088 ride=0x00000000",
            "[coop-sim-ship-input] after retrace=2631 slot=1 player=0x80AAAED4 proc=0x00000089 itemTrigger=0x00 itemButton=0x00 equip=0x0100 cpadHold=0x0000 cpadTrigger=0x0000 frameButtons=0x0000 ride=0x00000000 playX=0x78 savedX=1 itemX=0x78 shipMode=0",
        ]
        quoted_samples = ",\n".join(
            "    '" + sample.replace("'", "''") + "'" for sample in samples
        )
        command = (
            parser
            + "\n$lines = @(\n"
            + quoted_samples
            + "\n)\nGet-PlayerOneRidingStateLines -Lines $lines"
        )
        result = subprocess.run(
            [pwsh, "-NoProfile", "-NonInteractive", "-Command", command],
            check=True,
            capture_output=True,
            text=True,
        )
        accepted = result.stdout.splitlines()
        self.assertEqual(accepted, samples[:6])

        retraces = sorted({
            int(line.split(" retrace=", 1)[1].split(" ", 1)[0])
            for line in accepted
        })
        self.assertGreaterEqual(len(retraces), 5)
        self.assertGreaterEqual(retraces[-1] - retraces[0], 30)


@unittest.skipUnless(BOAT_HARNESS.is_file(),
                     "local boat automation harness is not included in this source checkout")
class BoatHarnessRemoteVisibilityEvidenceParserTest(unittest.TestCase):
    def test_rendered_client_requires_registered_remote_actor_draw_and_two_poses(self):
        pwsh = shutil.which("pwsh")
        if pwsh is None:
            self.skipTest("PowerShell Core is required to execute the harness parser")

        source = BOAT_HARNESS.read_text(encoding="utf-8")
        start = source.index("function Get-PlayerOneRemoteBoatVisualEvidence(")
        end = source.index("\n$ErrorActionPreference", start)
        parser = source[start:end]
        lines = [
            "[coop-boat-collision] registered 3 remote cylinders and head sphere owner=2 actor=0x80AC6B70 retrace=885",
            "[coop-boat-render] native draw submission actor=0x80AC6B70 body-model=0x81747CA4 head-model=0x8174FBF4 ride=0 body-entry=1 head-entry=1 phase=post-spacing retrace=885",
            "[coop-boat-render] native draw submission actor=0x80AA6488 body-model=0x81697894 head-model=0x8169F834 ride=0 body-entry=1 head-entry=1 phase=initial retrace=735",
            "[coop-boat] authoritative replica update retrace=885 id=F3ACD16790EBC839 owner=2 process=0000023A room=44 local-x=C844EB18 server-x=C844E585 local-y=183.1 server-y=183.1 local-z=489883F1 server-z=48987661 local-sail=0 server-sail=0 local-steer=0 server-steer=0",
            "[coop-boat] authoritative replica update retrace=1005 id=F3ACD16790EBC839 owner=2 process=0000023A room=44 local-x=C844EB18 server-x=C844EB18 local-y=0.1 server-y=0.6 local-z=4897A2F1 server-z=4897A2F1 local-sail=0 server-sail=0 local-steer=0 server-steer=0",
        ]

        def parse(sample_lines):
            quoted = ",\n".join(
                "    '" + line.replace("'", "''") + "'" for line in sample_lines
            )
            command = (
                parser
                + "\n$lines = @(\n"
                + quoted
                + "\n)\n"
                + "Get-PlayerOneRemoteBoatVisualEvidence -Lines $lines | "
                  "ConvertTo-Json -Compress -Depth 4"
            )
            result = subprocess.run(
                [pwsh, "-NoProfile", "-NonInteractive", "-Command", command],
                check=True,
                capture_output=True,
                text=True,
            )
            return json.loads(result.stdout)

        evidence = parse(lines)
        self.assertTrue(evidence["HasRemoteCollisionRegistration"])
        self.assertTrue(evidence["HasRemoteBoatNativeDraw"])
        self.assertTrue(evidence["HasDistinctOwnerTwoHorizontalPoses"])
        self.assertEqual(len(evidence["RemoteCollisionLines"]), 1)
        self.assertEqual(len(evidence["RemoteBoatDrawLines"]), 1)
        self.assertEqual(len(evidence["OwnerTwoPoseTuples"]), 2)

        # A local boat draw and repeated remote pose do not satisfy visibility.
        incomplete = parse([
            lines[0],
            lines[2],
            lines[3],
            lines[3],
        ])
        self.assertTrue(incomplete["HasRemoteCollisionRegistration"])
        self.assertFalse(incomplete["HasRemoteBoatNativeDraw"])
        self.assertFalse(incomplete["HasDistinctOwnerTwoHorizontalPoses"])


class BoatSnapshotBoundsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = MAIN_C.read_text(encoding="utf-8")
        cls.options = OPTIONS_TXT.read_text(encoding="utf-8")

    def test_link_ship_draw_binding_accepts_both_riding_signals(self):
        start = self.source.index(
            "static void host_coop_begin_link_ship_draw_binding("
        )
        end = self.source.index(
            "static HostCoopShipBindingEndResult host_coop_end_link_ship_binding(",
            start,
        )
        binder = self.source[start:end]
        self.assertIn("host_coop_player_ship_riding_process(", binder)
        self.assertIn("BLUEWAKE_GUEST_PLAYER_STATUS0", binder)
        self.assertIn("COOP_GUEST_PLAYER_SHIP_RIDE_STATUS", binder)
        self.assertIn("if (!g_coop_have_frame || !link_riding)", binder)

    def test_ship_profile_uses_unadjusted_text_section_callback_offsets(self):
        start = self.source.index("const u32 method_targets[5] = {")
        end = self.source.index("};", start)
        methods = self.source[start:end]
        for offset in ("0xD018u", "0xBB1Cu", "0xB9D4u", "0xB9F4u", "0x0B14u"):
            self.assertIn(offset, methods)
        self.assertNotIn("0xCF24u", methods)
        self.assertNotIn("0xBA28u", methods)
        self.assertNotIn("0xB8E0u", methods)
        self.assertNotIn("0xB900u", methods)
        self.assertNotIn("0x0A20u", methods)

    def test_boat_snapshot_routing_requires_exact_sea_stage(self):
        main_source = self.source
        server = COOP_SERVER_C.read_text(encoding="utf-8")
        start = server.index("static void append_scene_ship_actors(")
        end = server.index("static bool runtime_kamome_birth_parent_is_current(", start)
        projection = server[start:end]
        self.assertIn("bluewake_coop_transform_is_at_sea(transform)", projection)
        self.assertIn(
            'memcmp(actor->stage_name, "sea", sizeof("sea")) == 0',
            projection,
        )
        self.assertIn(
            'memcmp(actor->stage_name, transform->stage_name', projection
        )
        self.assertIn(
            "const bool runtime_valid = actor->runtime_created == 1u;",
            projection,
        )
        self.assertIn("actor->runtime_spawn_ordinal == actor_owner", projection)

        spawn_start = main_source.index(
            "// Simulator shards must instantiate teammate Red Lions too:")
        spawn_end = main_source.index("const bool moblin_spear_snapshot", spawn_start)
        spawn = main_source[spawn_start:spawn_end]
        self.assertIn('memcmp(actor->stage_name, "sea", sizeof("sea")) != 0', spawn)
        self.assertIn("bluewake_coop_transform_is_at_sea(local)", spawn)

    def test_outset_land_suppresses_boat_and_sea_stage_water_is_allowed(self):
        protocol = (ROOT / "runtime" / "host" / "src" / "coop_protocol.c").read_text(encoding="utf-8")
        start = protocol.index("bool bluewake_coop_transform_is_at_sea(")
        end = protocol.index("bool bluewake_coop_actor_snapshot_in_play_space(", start)
        gate = protocol[start:end]
        self.assertIn("transform->sea_floor_group != 0u", gate)
        self.assertNotIn("transform->room == 0 ||", gate)
        self.assertIn('memcmp(transform->stage_name, sea_stage, sizeof(sea_stage)) == 0', gate)
        transform = self.source[
            self.source.index("static BlueWakeCoopTransform host_coop_transform(CPUState* cpu) {"):
            self.source.index("static bool host_coop_loaded_scene_matches(", self.source.index(
                "static BlueWakeCoopTransform host_coop_transform(CPUState* cpu) {"))
        ]
        self.assertIn("const u8 sea_floor_group = mem_read8(cpu, 0x803A2F05u)", transform)
        self.assertIn("const bool on_ground = (acch_flags & 0x20u) != 0u", transform)
        self.assertIn("const bool swimming = (mode_flags & 0x00040000u) != 0u", transform)
        self.assertIn("const bool aboard_ship = (mode_flags & 0x00010000u) != 0u", transform)
        self.assertIn("if (on_ground && !swimming && !aboard_ship)", transform)

    def test_remote_boat_pose_render_and_collision_recheck_live_sea_scope(self):
        sections = (
            (
                "static bool host_coop_remote_ship_apply_snapshot_pose(",
                "static u32 host_coop_remote_ship_visual_begin(",
            ),
            (
                "static u32 host_coop_remote_ship_visual_begin(",
                "static u32 host_coop_remote_ship_collision_start(",
            ),
            (
                "static u32 host_coop_remote_ship_collision_begin(",
                "// Remote pigs skip daKb_Execute",
            ),
        )
        for start_marker, end_marker in sections:
            start = self.source.index(start_marker)
            end = self.source.index(end_marker, start)
            operation = self.source[start:end]
            self.assertIn("host_coop_transform(cpu)", operation)
            self.assertIn(
                "bluewake_coop_actor_snapshot_in_play_space(snapshot, &local_scene)",
                operation,
            )

    def test_boat_joint_transform_trace_pairs_before_and_after_per_joint(self):
        start = self.source.index("typedef struct HostCoopJointTransformTrace {")
        end = self.source.index("} HostCoopJointTransformTrace;", start)
        trace_type = self.source[start:end]
        self.assertIn("u64 next_retrace", trace_type)
        self.assertIn("bool pending", trace_type)
        self.assertIn("u32 before[3]", trace_type)

        trace_start = self.source.index(
            "static HostCoopJointTransformTrace joint_transform_trace[13]"
        )
        trace_end = self.source.index(
            "[coop-boat-joint-transform] phase=after", trace_start
        )
        trace = self.source[trace_start:trace_end]
        self.assertIn("joint_number >= 10u", trace)
        self.assertIn("joint_number <= 12u", trace)
        self.assertIn("trace->next_retrace = g_host_retrace_count + 30u", trace)
        self.assertIn("trace->pending = true", trace)
        self.assertIn("[coop-boat-joint-transform] phase=before", trace)

        after_start = self.source.index(
            "if (hook_id == 76u && g_coop_enabled", trace_start
        )
        after_end = self.source.index("if (hook_id == 74u", after_start)
        after = self.source[after_start:after_end]
        self.assertIn("trace->pending", after)
        self.assertIn("trace->pending = false", after)
        self.assertIn("trace->actor == link", after)
        self.assertIn("trace->stack_pointer == stack_pointer", after)
        self.assertIn("trace->transform + 20u", after)
        self.assertIn("[coop-boat-joint-transform] phase=after", after)

    def test_remote_boat_replica_is_removed_when_client_leaves_sea(self):
        start = self.source.index(
            "static u32 host_coop_start_remote_ship_scene_exit_delete("
        )
        end = self.source.index(
            "static bool host_coop_item_world_identity(", start
        )
        cleanup = self.source[start:end]
        self.assertIn("g_coop_simulator_mode", cleanup)
        self.assertIn("!g_coop_player_actor_publishing", cleanup)
        self.assertIn(
            "const BlueWakeCoopTransform local_scene = host_coop_transform(cpu);",
            cleanup,
        )
        self.assertIn("bluewake_coop_transform_is_at_sea(&local_scene)", cleanup)
        self.assertNotIn("g_coop_frame.transforms[local_slot]", cleanup)
        self.assertIn("entry->owner_player == (uint8_t)(local_slot + 1u)",
                      cleanup)
        self.assertIn("entry->process_id != process_id", cleanup)
        self.assertIn("host_coop_start_authoritative_actor_delete(", cleanup)
        self.assertIn("COOP_GUEST_WORLD_ACTOR_EXECUTE_RETURN", cleanup)

        hook_start = self.source.index(
            "if (hook_id == 31u && !hook31_deferred_completion)"
        )
        hook_end = self.source.index("if (hook_id == 11u)", hook_start)
        hook = self.source[hook_start:hook_end]
        self.assertIn(
            "host_coop_start_remote_ship_scene_exit_delete(cpu, actor)",
            hook,
        )

        deletion_start = self.source.index(
            "static void host_coop_simulator_record_actor_deletion("
        )
        deletion_end = self.source.index(
            "tombstone.parameters = mem_read32(cpu, actor + 0xB0u);",
            deletion_start,
        )
        deletion_gate = self.source[deletion_start:deletion_end]
        self.assertIn("entry->owner_player !=", deletion_gate)
        self.assertIn("replica_actor_id", deletion_gate)

    def test_owned_boat_snapshot_capture_is_open_sea_only(self):
        trace_start = self.source.index(
            "static void host_coop_trace_simulator_ship_source(")
        trace_end = self.source.index(
            "static void host_coop_simulator_refresh_owned_ship_snapshot(",
            trace_start,
        )
        trace = self.source[trace_start:trace_end]
        self.assertIn("g_coop_simulator_mode", trace)
        self.assertIn("bluewake_coop_client_slot()", trace)
        self.assertIn('owner-frame-active=%d', trace)

        start = self.source.index(
            "static void host_coop_simulator_refresh_owned_ship_snapshot(CPUState* cpu) {"
        )
        end = self.source.index("static void host_coop_restore_local_ship_actor(", start)
        capture = self.source[start:end]
        sea_gate = capture.index(
            "if (!bluewake_coop_transform_is_at_sea(&local_scene))"
        )
        inactive_gate = capture.index("if (local_scene.active == 0u)")
        snapshot_work = capture.index("BlueWakeCoopActorSnapshot snapshot = {0};")
        self.assertIn("const BlueWakeCoopTransform local_scene = host_coop_transform(cpu);",
                      capture)
        self.assertIn('cpu, "inactive-transform", g_coop_local_ship_actor',
                      capture)
        self.assertIn('"outside-open-sea"', capture)
        self.assertLess(inactive_gate, sea_gate)
        self.assertLess(sea_gate, snapshot_work)

    def test_boat_driver_claim_is_cleared_outside_open_sea(self):
        start = self.source.index("uint8_t boat_owner_player = 0u;")
        end = self.source.index(
            "if (!bluewake_coop_simulator_publish_boat_owner(boat_owner_player))",
            start,
        )
        publish = self.source[start:end]
        sea_check = publish.index("const bool followed_open_sea =")
        riding_assignment = publish.index(
            "bluewake_coop_ship_claim_in_scope(\n"
            "                followed_open_sea, followed_link_riding)"
        )
        clear_claim = publish.index(
            "} else {\n            // A stale ship-ride bit can survive briefly"
        )
        self.assertIn(
            "const BlueWakeCoopTransform followed_local_scene =\n"
            "            host_coop_transform(cpu);",
            publish[:sea_check],
        )
        self.assertIn(
            "bluewake_coop_transform_is_at_sea(&followed_local_scene)",
            publish[sea_check:],
        )
        self.assertNotIn("g_coop_frame.transforms[followed_slot]",
                         publish[sea_check:])
        self.assertLess(sea_check, riding_assignment)
        self.assertLess(riding_assignment, clear_claim)
        self.assertIn("g_coop_simulator_boat_owner_override = 0u;",
                      publish[clear_claim:])
        self.assertIn("boat_owner_player = confirmed_owner;",
                      publish[riding_assignment:clear_claim])

    def test_confirmed_retail_ship_ride_keeps_sea_scope_marker(self):
        transform = self.source[
            self.source.index("static BlueWakeCoopTransform host_coop_transform("):
            self.source.index("const bool overlap_idle =", self.source.index(
                "static BlueWakeCoopTransform host_coop_transform("))
        ]
        self.assertIn("const bool retail_ship_ride = host_coop_guest_address(",
                      transform)
        self.assertIn("COOP_GUEST_PLAYER_SHIP_RIDE_STATUS", transform)
        self.assertIn("const bool retail_ship_procedure = host_coop_guest_address(",
                      transform)
        self.assertIn("host_coop_player_ship_riding_process(", transform)
        self.assertIn("const bool aboard_ship = (mode_flags & 0x00010000u) != 0u ||",
                      transform)
        self.assertIn("retail_ship_ride ||", transform)
        self.assertIn("retail_ship_procedure;", transform)

    def test_boat_owner_report_updates_outside_contended_mailbox(self):
        client = COOP_CLIENT_C.read_text(encoding="utf-8")
        self.assertIn(
            "static _Atomic uint8_t g_pending_boat_owner_player;", client)
        report_store = client.index(
            "atomic_store_explicit(&g_pending_boat_owner_player, boat_owner_player,")
        lock_attempt = client.index("if (!mailbox_try_lock_bounded())", report_store)
        self.assertLess(report_store, lock_attempt)
        self.assertIn(
            "atomic_load_explicit(\n            &g_pending_boat_owner_player, memory_order_acquire)",
            client)
        self.assertIn('[coop-boat-network-encode] slot=%u sequence=%llu ',
                      client)

    def test_client_exchange_accepts_unreported_boat_owner_sentinel(self):
        client = COOP_CLIENT_C.read_text(encoding="utf-8")
        start = client.index("bool bluewake_coop_client_exchange(")
        end = client.index("\n}\n", start)
        exchange = client[start:end]
        self.assertIn("boat_owner_player != BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED",
                      exchange)
        self.assertIn("boat_owner_player > BLUEWAKE_COOP_PLAYERS &&",
                      exchange)

    def test_stale_boats_are_not_echoed_or_used_ashore(self):
        server = COOP_SERVER_C.read_text(encoding="utf-8")
        copy_start = server.index("static void copy_simulator_actor_cache(")
        copy_end = server.index("// A headless scene simulator", copy_start)
        copy_cache = server[copy_start:copy_end]
        self.assertIn("followed_transform", copy_cache)
        self.assertIn("bluewake_coop_transform_is_at_sea(followed_transform)",
                      copy_cache)
        self.assertIn('memcmp(actor->stage_name, "sea", sizeof("sea"))',
                      copy_cache)

        lookup_start = self.source.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_live_ship_snapshot("
        )
        lookup_end = self.source.index(
            "// Refresh and register the initialized Red Lions", lookup_start
        )
        lookup = self.source[lookup_start:lookup_end]
        self.assertIn("bluewake_coop_transform_is_at_sea(&local_scene)",
                      lookup)

        draw_guard = self.source.index(
            "if (hook_id == 32u && g_coop_enabled && !g_coop_simulator_mode &&"
        )
        draw_end = self.source.index("if (hook_id == 32u) {", draw_guard)
        land_draw_gate = self.source[draw_guard:draw_end]
        self.assertNotIn("cpu->gpr[3] != g_coop_local_ship_actor", land_draw_gate)
        self.assertIn("Boats are visible only in the open sea", land_draw_gate)
        self.assertIn("bluewake_coop_transform_is_at_sea(&local_scene)",
                      land_draw_gate)
        self.assertIn("return cpu->lr", land_draw_gate)

    def test_ship_profile_create_is_wrapper_not_create_method(self):
        # zeldaret/tww config/GZLE01/rels/d_a_ship/symbols.txt maps
        # daShip_Create__FP10fopAc_ac_c to .text+0xD018, while
        # create__8daShip_cFv is the separate .text+0xBFD8 method.
        start = self.source.index("const u32 method_targets[5] = {")
        end = self.source.index("};", start)
        methods = self.source[start:end]
        self.assertIn("0xD018u), // daShip_Create", methods)
        self.assertNotIn("0xBFD8u", methods)
        self.assertIn("daShip_c::create\n    // is a separate method at text+0xBFD8", self.source)

    def test_ship_create_trace_uses_text_section_offset_without_adjustment(self):
        start = self.source.index(
            "// GZLE01 symbols place profile wrapper daShip_Create"
        )
        end = self.source.index("if (g_coop_enabled &&", start)
        trace = self.source[start:end]
        self.assertIn("text+0xD018", trace)
        self.assertIn("1u, 0xD018u", trace)
        self.assertNotIn("0xCF24u", trace)

    def test_ship_create_trace_matches_dispatch_input_not_block_return(self):
        start = self.source.index("if (g_coop_enabled &&", self.source.index(
            "text-relative=0x0000D018"))
        end = self.source.index("if (g_coop_kamome_anm_init_pc", start)
        trace = self.source[start:end]
        self.assertIn("dispatch_input_pc == ship_create_trace_entry_pc", trace)
        self.assertIn("dispatch_input_r3", trace)
        self.assertIn("dispatch_input_sp", trace)
        self.assertNotIn("cpu.pc == ship_create_trace_entry_pc", trace)

    def test_ship_profile_lookup_trace_captures_resolved_method_table(self):
        start = self.source.index("if (hook_id == 25u && g_coop_enabled")
        end = self.source.index("if ((hook_id == 25u || hook_id == 26u) &&", start)
        trace = self.source[start:end]
        self.assertIn("host_coop_is_ship_actor(cpu, actor)", trace)
        self.assertIn("profile_list + profile_id * 4u", trace)
        self.assertIn("profile + 0x2Cu", trace)
        self.assertIn("host_shared_guest_alias_contains(", trace)
        self.assertIn("host_coop_guest_address(\n                    cpu, profile, 0x30u)", trace)
        self.assertIn("const bool entry_valid", trace)
        self.assertIn("profile + 0x24u", trace)
        self.assertIn('"create=0x%08X delete=0x%08X execute=0x%08X "', trace)
        self.assertIn("[coop-boat-profile] heap actor=", trace)
        self.assertIn("hook 0x80024D44 coop_render before 25", self.options)

    def test_boat_trace_watches_only_guest_ship_ride_status_writes(self):
        start = self.source.index("static void heap_write_watch(")
        end = self.source.index("static u32 host_raw_ram_read32(", start)
        watch = self.source[start:end]

        self.assertIn("ride_status_address = 0x803CA8D0u", watch)
        self.assertIn("guest_start < ride_status_address + 4u", watch)
        self.assertIn("(u64)guest_start + size > ride_status_address", watch)
        self.assertIn(
            "(pending_ride_status_write.status_before ^ status_now) &\n"
            "             0x00010000u",
            watch,
        )
        self.assertIn("[coop-boat-ride-write] pc=0x%08X lr=0x%08X", watch)
        self.assertIn("procedure_fn", watch)
        self.assertIn("coop_ride_status_transition_reports < 128u", watch)
        self.assertNotIn("mem_write", watch)
        journal_setup = self.source.index(
            "if (g_runqueue_trace || g_pad_lifecycle_trace ||"
        )
        journal_setup_end = self.source.index(
            "ppc_set_mem_write_journal(heap_write_watch, &cpu);",
            journal_setup,
        )
        self.assertIn("g_coop_actor_trace_enabled", self.source[
            journal_setup:journal_setup_end
        ])

    def test_remote_ship_draw_temporarily_disables_local_ride_visibility_gate(self):
        start = self.source.index(
            "static void host_coop_restore_ship_draw_status(")
        end = self.source.index(
            "static bool host_coop_begin_owned_ship_cpad(", start)
        scope = self.source[start:end]
        self.assertIn("actor == g_coop_local_ship_actor", scope)
        self.assertIn("COOP_GUEST_PLAYER_SHIP_RIDE_STATUS", scope)
        self.assertIn("status & ~COOP_GUEST_PLAYER_SHIP_RIDE_STATUS", scope)
        self.assertIn("host_coop_restore_ship_draw_status(cpu);", scope)
        self.assertIn("host_coop_prepare_ship_draw_status(cpu, cpu->gpr[3]);",
                      self.source)
        self.assertIn("host_coop_restore_ship_draw_status(cpu);",
                      self.source[self.source.index("static u32 host_coop_draw_post("):])
        self.assertIn("host_coop_restore_ship_draw_status(cpu);",
                      self.source[self.source.index("if (hook_id == 11u) {"):])

    def test_remote_ship_draw_traces_body_and_head_model_submission(self):
        options = OPTIONS_TXT.read_text(encoding="utf-8")
        self.assertIn(
            "hook 0x802EEA2C coop_render before 40", options)
        option_hooks = (
            ROOT / "scripts" / "mods" / "game_options.py"
        ).read_text(encoding="utf-8")
        self.assertIn('elif what == "hook" and kind in ("before", "after")',
                      option_hooks)
        self.assertIn(
            'self.sites.append((where, index, "hook" if kind == "before" else "after", int(value, 0)))',
            option_hooks,
        )
        self.assertIn("HOOK_COOP_MODEL_ENTRY = 40", (
            ROOT / "runtime" / "host" / "src" / "game_options.c"
        ).read_text(encoding="utf-8"))
        self.assertIn("host_coop_ship_draw_submission_begin(cpu, cpu->gpr[3]);",
                      self.source)
        self.assertIn("if (hook_id == 40u)", self.source)
        self.assertIn("model == g_coop_ship_draw_body_model", self.source)
        self.assertIn("model == g_coop_ship_draw_head_model", self.source)
        self.assertIn("body-entry=%u head-entry=%u", self.source)
        self.assertIn("[coop-boat-render] J3DModel::entry", self.source)
        self.assertIn("local-y=%.1f server-y=%.1f", self.source)

    def test_remote_ship_visibility_trace_uses_verified_camera_identity_only(self):
        start = self.source.index(
            "static void host_coop_ship_visibility_trace(")
        end = self.source.index(
            "static void host_coop_ship_draw_model_entry(", start)
        trace = self.source[start:end]

        self.assertIn("BLUEWAKE_GUEST_PLAYER_CAMERA_ID", trace)
        self.assertIn("BLUEWAKE_GUEST_CAMERA_INFO", trace)
        self.assertIn("camera_id == 0", trace)
        self.assertIn("BLUEWAKE_CAMERA_PLAYER_ACTOR_OFFSET", trace)
        self.assertIn("camera_player", trace)
        self.assertIn("g_coop_remote_ship_collision_actor[slot] == actor",
                      trace)
        self.assertIn("spacing_sample_stage", trace)
        self.assertIn("traced_before_spacing", trace)
        self.assertIn("spacing_sample_pending", trace)
        self.assertIn("spacing_elapsed < 30u", trace)
        self.assertIn("spacing_elapsed < 150u", trace)
        self.assertIn("g_coop_local_spawn_spacing_applied", trace)
        self.assertIn("actor + 0x1F8u", trace)
        self.assertIn("local_ship + 0x1F8u", trace)
        self.assertIn("frustum=not-measured projection-matrix=unverified", trace)
        self.assertIn("camera-process=0x%08X", trace)
        self.assertIn("camera-player=0x%08X", trace)
        self.assertIn("camera_view_valid", trace)
        self.assertIn("camera_process + 0xD8u", trace)
        self.assertIn("camera_process + 0xE4u", trace)
        self.assertIn("remote-forward-dot=%.1f", trace)
        self.assertIn("camera-alignment-cos=%.3f camera-angle-deg=%.1f", trace)
        self.assertIn("camera-heading-angle-deg=%.1f", trace)
        self.assertIn("camera-sample=%s", trace)
        self.assertIn("camera_angle_degrees = acos(camera_alignment_cos)", trace)
        self.assertIn("remote-pos=(%.1f,%.1f,%.1f)", trace)
        self.assertIn("local-pos=(%.1f,%.1f,%.1f)", trace)
        self.assertIn("static u32 traced_actors[BLUEWAKE_COOP_PLAYERS * 2u];",
                      trace)

    def test_visibility_trace_is_not_gated_by_one_time_draw_entry(self):
        start = self.source.index(
            "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)")
        end = self.source.index(
            "static void host_coop_report_pose_mismatches(", start)
        draw_hook = self.source[start:end]
        trace_call = draw_hook.index("host_coop_ship_visibility_trace(cpu, actor);")
        report_once = draw_hook.index(
            "if (!already_reported && traced_ship_draw_count")

        self.assertIn("g_coop_remote_ship_collision_actor[owner] == actor",
                      draw_hook)
        self.assertLess(trace_call, report_once)

    def test_visibility_trace_does_not_claim_j3d_entry_proves_visible_pixels(self):
        start = self.source.index(
            "static void host_coop_ship_visibility_trace(")
        end = self.source.index(
            "static void host_coop_ship_draw_model_entry(", start)
        trace = self.source[start:end]
        self.assertIn("draw-gate-evidence=body/head-J3D-entry-counts-follow",
                      trace)
        self.assertIn("body-entry=%u head-entry=%u", self.source)
        self.assertIn("phase=%s retrace=%llu", self.source)
        self.assertIn("ship_actor_post_spacing_reported", self.source)
        self.assertIn("native draw submission", self.source)

    def test_sea_spawn_moves_each_owners_boat_with_link(self):
        start = self.source.index("static bool host_coop_space_local_spawn(")
        end = self.source.index("static BlueWakeCoopPose host_coop_pose(", start)
        spawn = self.source[start:end]
        self.assertIn('host_coop_local_gameplay_slot();', spawn)
        self.assertNotIn('bluewake_coop_client_slot();', spawn)
        self.assertIn('const bool sea_stage = bluewake_coop_transform_is_at_sea(&current);', spawn)
        self.assertIn('if (sea_stage && !g_coop_local_ship_spawn_spacing_applied', spawn)
        self.assertIn('host_coop_capture_local_ship_actor(cpu);', spawn)
        self.assertIn('host_coop_is_ship_actor(cpu, local_ship)', spawn)
        self.assertIn('const bool yaw_cache_needed = spaced.yaw != current.yaw',
                      spawn)
        self.assertIn('mem_write16(cpu, 0x803F6F12u, (u16)spaced.yaw)',
                      spawn)
        self.assertIn('mem_write16(cpu, 0x803F6F1Au, (u16)spaced.shape_yaw)',
                      spawn)
        self.assertIn('mem_read32(cpu, local_ship + 4u) !=', spawn)
        self.assertIn('bluewake_coop_actor_spawn_translate_xz(', spawn)
        self.assertIn('mem_write32(cpu, local_ship + 0x1E4u + axis * 4u',
                      spawn)
        self.assertIn('mem_write32(cpu, local_ship + 0x1F8u + axis * 4u',
                      spawn)
        self.assertLess(spawn.index('local_ship + 0x1E4u'),
                        spawn.index('host_coop_apply_authoritative_transform'))

    def test_overlapping_boats_are_spaced_before_control_admission(self):
        helper_start = self.source.index(
            "static bool host_coop_space_local_boat_early(CPUState* cpu, "
            "u32 actor) {")
        helper_end = self.source.index(
            "static BlueWakeCoopPose host_coop_pose(", helper_start)
        helper = self.source[helper_start:helper_end]
        self.assertIn("bluewake_coop_actor_boat_spawn_delta(", helper)
        self.assertIn("g_coop_simulator_mode", helper)
        self.assertIn("g_coop_local_ship_spawn_spacing_applied", helper)
        self.assertIn("g_coop_local_spawn_spacing_applied", helper)
        self.assertIn("fabsf(delta_x) > 6000.0f", helper)
        self.assertIn("fabsf(delta_z) > 6000.0f", helper)
        self.assertIn("pre-admission transform", helper)
        self.assertIn("host_coop_space_local_spawn(cpu)", helper)
        self.assertIn("canonical_frame.transforms[local_slot] =", helper)
        self.assertIn("canonical_frame.sea_spawn_anchor", helper)
        self.assertIn("late owner boat aligned to canonical", helper)
        self.assertIn("mem_write32(cpu, actor + 0x1E4u + axis * 4u", helper)
        self.assertIn("mem_write32(cpu, actor + 0x1F8u + axis * 4u", helper)
        self.assertIn("host_coop_simulator_refresh_owned_ship_snapshot(cpu);",
                      helper)
        self.assertIn("host_coop_space_local_boat_early(cpu, actor);",
                      self.source)
        spawn_start = self.source.index(
            "static bool host_coop_space_local_spawn(CPUState* cpu) {")
        spawn_end = self.source.index(
            "static bool host_coop_space_local_boat_early(", spawn_start)
        spawn = self.source[spawn_start:spawn_end]
        self.assertIn("!g_coop_local_ship_spawn_spacing_applied", spawn)

    def test_remote_boat_runtime_copy_tracks_the_client_loaded_room(self):
        prepare_start = self.source.index(
            "static void host_coop_runtime_actor_prepare_phase1(")
        prepare_end = self.source.index(
            "static void host_coop_update_remote_ship_scene_rooms(",
            prepare_start,
        )
        prepare = self.source[prepare_start:prepare_end]
        # The authoritative Red Lions can be global within the sea stage
        # (spawn_room == -1). Its remote process runs in the viewer's loaded
        # room while the snapshot retains the owner's room.
        self.assertIn("process_room = snapshot->room", prepare)
        self.assertIn("local_scene_matches", prepare)
        self.assertIn("process_room = local_scene->room", prepare)
        self.assertIn("snapshot->spawn_room", prepare)

        migrate_start = self.source.index(
            "static void host_coop_update_remote_ship_scene_rooms(")
        migrate_end = self.source.index(
            "static void host_coop_runtime_actor_retry_pending(",
            migrate_start,
        )
        migrate = self.source[migrate_start:migrate_end]
        self.assertIn("bluewake_coop_actor_index_find(", migrate)
        self.assertIn("if (!g_coop_actor_index_ready)", migrate)
        self.assertIn("candidate->actor_id == identity->actor_id", migrate)
        self.assertIn(
            "snapshot->profile_name == (ship_actor\n"
            "                    ? BLUEWAKE_COOP_SHIP_PROFILE\n"
            "                    : BLUEWAKE_COOP_KAMOME_PROFILE)",
            migrate,
        )
        self.assertIn("!bluewake_coop_ship_snapshot_is_locally_owned(",
                      migrate)
        self.assertIn("mem_write8(cpu, identity->guest_actor + 0x20Au,",
                      migrate)
        self.assertIn('"[coop-boat-room] migrated remote process room "',
                      migrate)

        spawn_start = self.source.index(
            "static u32 host_coop_start_runtime_actor(")
        spawn_end = self.source.index(
            "static u32 host_coop_start_authoritative_actor_delete(",
            spawn_start,
        )
        spawn = self.source[spawn_start:spawn_end]
        self.assertIn(
            "ship_snapshot && actor->spawn_room == -1\n"
            "            ? local->room : actor->room",
            spawn,
        )
        self.assertIn(
            "if (hook_id == 29u)\n"
            "        host_coop_update_remote_ship_scene_rooms(cpu);",
            self.source,
        )

    def test_boat_state_trace_reads_forward_velocity_with_guest_bounds_check(self):
        format_start = self.source.index('"[coop-boat-state] retrace=')
        trace_start = self.source.rindex(
            "const u32 forward_velocity", 0, format_start
        )
        trace_end = self.source.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&",
            trace_start,
        )
        trace = self.source[trace_start:trace_end]
        self.assertIn('"fwdVel=%08X target=%08X "', trace)
        self.assertIn('"path=%u mode=%u next=%u part=%u state=%08X "', trace)
        self.assertIn('(unsigned)mem_read8(cpu, actor + 0x34Bu)', trace)
        self.assertIn("actor <= UINT32_MAX - 0x400u", trace)
        self.assertIn("actor + 0x3FCu, 4u", trace)
        self.assertIn("mem_read32(cpu, actor + 0x3FCu)", trace)
        self.assertIn("host_coop_guest_address(cpu, 0x803CA7DBu, 1u)", trace)
        self.assertIn("saved_x_index < 21u", trace)
        self.assertIn("0x803C4C44u + saved_x_index", trace)
        self.assertIn('"itemX=%02X savedX=%u\\n"', trace)
        self.assertIn('"sail=%d tiller=%d selectedX=%u "', trace)

    def test_pending_sail_trace_captures_ship_execute_context(self):
        hook_start = self.source.index('if (hook_id == 30u) {')
        trace_start = self.source.index(
            "const u8 ship_owner_slot = host_coop_local_gameplay_slot();",
            hook_start,
        )
        trace_end = self.source.index(
            "if (g_coop_enabled && g_coop_simulator_mode", trace_start
        )
        trace = self.source[trace_start:trace_end]
        self.assertIn("g_coop_sail_ship_execute_pending[ship_owner_slot]", trace)
        self.assertIn('"[coop-sail-ship-before-execute] retrace=%llu "', trace)
        self.assertIn('"globalShip=0x%08X status0=0x%08X ride=%u "', trace)
        self.assertIn('"player=0x%08X playerProc=0x%08X "', trace)
        self.assertIn('"activeActorSlot=%u mode=%u next=%u part=%u "', trace)
        self.assertIn('"shipProcFnValid=%u shipProcFn=0x%08X\\n"', trace)
        self.assertIn('actor + 0x19D4u, 4u', trace)
        self.assertIn('player_valid ? mem_read32(cpu, player + 0x31D8u)', trace)

    def test_owned_waiting_ship_uses_retail_steer_initializer(self):
        self.assertIn("COOP_GUEST_SHIP_REL_MODULE = 168u", self.source)
        self.assertIn("COOP_GUEST_SHIP_STEER_MOVE_INIT_TEXT_OFFSET = 0x4004u",
                      self.source)
        start = self.source.index('if (hook_id == 30u) {')
        end = self.source.index(
            "const bool ship_input_scope_ready =\n"
            "            host_coop_begin_owned_ship_cpad",
            start,
        )
        repair = self.source[start:end]
        for evidence in (
            'g_coop_simulator_mode',
            'actor == g_coop_local_ship_actor',
            'g_coop_guest_call_stage == COOP_GUEST_CALL_IDLE',
            'mem_read8(cpu, actor + 0x34Cu) == 0u',
            'mem_read8(cpu, actor + 0x34Du) == 1u',
            '0x00010000u',
            'mem_read32(cpu, player + 0x31D8u) == 0x88u',
            'mem_read32(cpu, BLUEWAKE_GUEST_SHIP_ACTOR) == actor',
            'host_coop_guest_save_registers(cpu)',
            'COOP_GUEST_CALL_WAIT_OWNED_SHIP_STEER_INIT',
            'host_coop_guest_call1(',
        ):
            self.assertIn(evidence, repair)
        continuation = self.source.index(
            'COOP_GUEST_CALL_WAIT_OWNED_SHIP_STEER_INIT) {')
        completion = self.source[continuation:continuation + 1400]
        self.assertIn('mem_read8(cpu, ship + 0x34Cu) != 1u', completion)
        self.assertIn('host_coop_guest_restore_registers(cpu)', completion)
        self.assertIn('g_coop_guest_call_stage = COOP_GUEST_CALL_IDLE',
                      completion)

    def test_local_x_trace_uses_client_owned_ship_and_checked_guest_reads(self):
        start = self.source.index('"[coop-local-boat-input] retrace=')
        block_start = self.source.rindex(
            'if ((input.buttons & 0x0400u)', 0, start
        )
        end = self.source.index('previous_buttons = input.buttons;', start)
        trace = self.source[block_start:end]
        self.assertIn('host_coop_guest_address(cpu, ship, 0x400u)', trace)
        self.assertIn('ship + 4u', trace)
        self.assertIn('g_coop_local_ship_process_id', trace)
        self.assertIn('0x803A4E22u', trace)
        self.assertIn('cpad_trig=0x%04X', trace)
        self.assertIn('proc=0x%08X', trace)
        self.assertIn('mode=%u next=%u', trace)

    @requires_boat_harness
    def test_boat_test_enables_guest_pad_trigger_probe(self):
        launcher = (ROOT / 'windows' / 'coop-launchers' /
                    'TEST_ALL_LOCAL.ps1').read_text(encoding='utf-8')
        self.assertIn('if ($TestBoatBoarding)', launcher)
        self.assertIn("$vars.BLUEWAKE_INPUT_PROBE = '1'", launcher)
        self.assertIn("$vars.BLUEWAKE_MOUSE_TEST_ITEM = '0x78@700'", launcher)
        self.assertIn("$vars.BLUEWAKE_MOUSE_TEST_ITEM_PERSIST = '1'", launcher)
        self.assertIn('$TestBoatBoardingAfterCameraEvent', launcher)
        self.assertIn(
            "$vars.BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE = '900'",
            launcher,
        )
        mouse = (ROOT / 'runtime' / 'host' / 'src' / 'mouse_camera.c').read_text(
            encoding='utf-8'
        )
        self.assertIn('{0x78, 1}', mouse)
        self.assertIn('BLUEWAKE_MOUSE_TEST_ITEM_PERSIST', mouse)
        self.assertIn('if (!g_test_item_persistent)', mouse)

    @requires_boat_harness
    def test_boat_test_supports_four_owned_simulator_shards(self):
        launcher = (ROOT / 'windows' / 'coop-launchers' /
                    'TEST_ALL_LOCAL.ps1').read_text(encoding='utf-8')
        self.assertIn(
            '($PlayerCount -lt 2 -or $SimulatorCount -ne $PlayerCount)',
            launcher,
        )
        self.assertIn(
            'at least two players and one owner simulator shard per player',
            launcher,
        )
        self.assertNotIn('requires exactly two players and two simulator shards',
                         launcher)

    @requires_boat_harness
    def test_bounded_local_test_fails_if_client_or_simulator_exits_early(self):
        launcher = (ROOT / 'windows' / 'coop-launchers' /
                    'TEST_ALL_LOCAL.ps1').read_text(encoding='utf-8')
        start = launcher.index('if ($DurationSeconds -gt 0) {')
        end = launcher.index(
            'if (-not $client.HasExited) { $null = $client.CloseMainWindow() }',
            start,
        )
        duration = launcher[start:end]

        self.assertIn(
            '$durationDeadline = [DateTime]::UtcNow.AddSeconds($DurationSeconds)',
            duration,
        )
        self.assertIn('foreach ($client in $clients)', duration)
        self.assertIn('if ($client.HasExited)', duration)
        self.assertIn('Player client process', duration)
        self.assertIn('foreach ($shardProcess in $simulators)', duration)
        self.assertIn('if ($shardProcess.HasExited)', duration)
        self.assertIn('Headless simulator process', duration)
        self.assertIn('$launchComplete = $false', duration)

    def test_simulator_instantiates_remote_boats_only_in_open_sea(self):
        start = self.source.index(
            'static u32 host_coop_start_runtime_actor(')
        end = self.source.index(
            'static u32 host_coop_start_authoritative_actor_delete(', start)
        spawn = self.source[start:end]

        self.assertNotIn('g_coop_simulator_mode ||', spawn[:2500])
        self.assertIn(
            'g_coop_simulator_mode\n'
            '        ? g_coop_simulator_follow_slot : bluewake_coop_client_slot()',
            spawn,
        )
        self.assertIn("Simulator shards must instantiate teammate Red Lions too",
                      spawn)
        ship_gate_start = spawn.index(
            "// Red Lions replicas belong to sea scenes only.")
        ship_gate_end = spawn.index(
            "const bool moblin_spear_snapshot", ship_gate_start)
        ship_gate = spawn[ship_gate_start:ship_gate_end]
        self.assertIn(
            'memcmp(actor->stage_name, "sea", sizeof("sea")) != 0',
            ship_gate,
        )
        self.assertIn("!bluewake_coop_transform_is_at_sea(local)", ship_gate)

        self.assertIn('host_coop_runtime_actor_is_pending_simulator_ship',
                      self.source)
        prepare_start = self.source.index(
            'static void host_coop_runtime_actor_prepare_phase1(')
        prepare_end = self.source.index(
            'static void host_coop_runtime_actor_retry_pending(',
            prepare_start,
        )
        prepare = self.source[prepare_start:prepare_end]
        self.assertIn(
            '(g_coop_simulator_mode &&\n'
            '         !host_coop_runtime_actor_is_pending_simulator_ship(cpu, actor))',
            prepare,
        )
        probe_start = self.source.index(
            'COOP_GUEST_CALL_WAIT_RUNTIME_ACTOR_PROBE) {')
        probe_end = self.source.index(
            'COOP_GUEST_CALL_WAIT_AUTHORITATIVE_ACTOR_DELETE) {', probe_start)
        probe = self.source[probe_start:probe_end]
        self.assertIn('simulator_ship_process_found', probe)
        self.assertIn('awaiting native Create/execute', probe)
        self.assertNotIn('host_coop_runtime_actor_prepare_phase1(cpu, actor);',
                         probe)
        self.assertNotIn('host_coop_runtime_actor_registered(cpu, actor);',
                         probe)
        self.assertNotIn('simulator replica registered early', probe)

    def test_simulator_actor_cache_reserves_a_slot_for_its_owned_ship(self):
        self.assertIn(
            'BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES - 1u', self.source)
        self.assertIn('reserved simulator actor slot was consumed', self.source)
        self.assertIn('local_owned_ship_snapshot', self.source)

    def test_teammate_boat_creation_is_gated_to_open_sea(self):
        start = self.source.index(
            'static u32 host_coop_start_runtime_actor(')
        end = self.source.index(
            'static u32 host_coop_start_authoritative_actor_delete(', start)
        spawn = self.source[start:end]

        ship_gate_start = spawn.index(
            "// Red Lions replicas belong to sea scenes only.")
        remote_gate = spawn.index(
            'memcmp(actor->stage_name, "sea", sizeof("sea")) != 0',
            ship_gate_start,
        )
        actor_create = spawn.index('host_coop_use_runtime_spawn_fields(')
        self.assertLess(remote_gate, actor_create)
        gate = spawn[ship_gate_start:actor_create]
        self.assertIn('!bluewake_coop_transform_is_at_sea(local)', gate)
        self.assertIn('continue;', gate)

    def test_stale_sea_frame_cannot_recreate_boat_after_local_scene_exit(self):
        start = self.source.index(
            'static u32 host_coop_start_runtime_actor(')
        end = self.source.index(
            'static u32 host_coop_start_authoritative_actor_delete(', start)
        spawn = self.source[start:end]
        gate_start = spawn.index(
            '// Red Lions replicas belong to sea scenes only.')
        gate_end = spawn.index('const bool moblin_spear_snapshot', gate_start)
        gate = spawn[gate_start:gate_end]
        live_scene_check = gate.index('host_coop_transform(cpu)')
        live_sea_check = gate.index(
            '!bluewake_coop_transform_is_at_sea(&live_scene)')
        scene_match = spawn.index(
            'bluewake_coop_runtime_actor_matches_scene(actor, local)')
        actor_create = spawn.index('host_coop_use_runtime_spawn_fields(')

        # A network frame can retain the last sea transform across a local
        # door/shore transition. Require the current guest scene before that
        # snapshot is allowed through to the remote actor creation path.
        self.assertIn('!bluewake_coop_transform_is_at_sea(local)', gate)
        self.assertLess(live_scene_check, live_sea_check)
        self.assertLess(gate_end, scene_match)
        self.assertLess(scene_match, actor_create)
        self.assertIn('continue;', gate)

    @requires_boat_harness
    def test_pad_script_can_schedule_relative_to_each_process_play_scene(self):
        self.assertIn('relative_to_play_scene', self.source)
        self.assertIn('host_pad_script_press_window(', self.source)
        self.assertIn('strncmp(start_text, "play+", 5u)', self.source)
        self.assertIn('base = g_play_scene_retrace;', self.source)
        launcher = (ROOT / 'windows' / 'coop-launchers' /
                    'TEST_ALL_LOCAL.ps1').read_text(encoding='utf-8')
        self.assertGreaterEqual(launcher.count(r'play\+\d+'), 2)

    @requires_boat_harness
    def test_boat_test_seeds_sail_on_authoritative_simulator_shards(self):
        launcher = (ROOT / 'windows' / 'coop-launchers' /
                    'TEST_ALL_LOCAL.ps1').read_text(encoding='utf-8')
        simulator_start = launcher.index('$simulatorVars = @{')
        simulator_end = launcher.index('if ($TraceSharedChest)', simulator_start)
        simulator_setup = launcher[simulator_start:simulator_end]
        self.assertIn('if ($TestBoatBoarding)', simulator_setup)
        self.assertIn(
            "$simulatorVars.BLUEWAKE_MOUSE_TEST_ITEM = '0x78@700'",
            simulator_setup,
        )
        self.assertIn(
            "$simulatorVars.BLUEWAKE_MOUSE_TEST_ITEM_PERSIST = '1'",
            simulator_setup,
        )
        self.assertIn(
            "BLUEWAKE_PAD_SCRIPT = $openingPadScript",
            simulator_setup,
        )
        self.assertIn(
            "$simulatorVars.BLUEWAKE_PAD_SCRIPT_BOAT_TEST = '1'",
            simulator_setup,
        )

        shard_start = launcher.index('$shardVars = @{')
        shard_end = launcher.index('if ($TraceSharedChest)', shard_start)
        shard_setup = launcher[shard_start:shard_end]
        self.assertIn('if ($TestBoatBoarding)', shard_setup)
        self.assertIn(
            "$shardVars.BLUEWAKE_MOUSE_TEST_ITEM = '0x78@700'",
            shard_setup,
        )
        self.assertIn(
            "$shardVars.BLUEWAKE_MOUSE_TEST_ITEM_PERSIST = '1'",
            shard_setup,
        )
        self.assertIn(
            "BLUEWAKE_PAD_SCRIPT = $openingPadScript",
            shard_setup,
        )
        self.assertIn(
            "$shardVars.BLUEWAKE_PAD_SCRIPT_BOAT_TEST = '1'",
            shard_setup,
        )

    def test_delayed_boat_position_waits_for_retrace_and_event_control(self):
        start = self.source.index('static void host_coop_test_player_position(')
        end = self.source.index('static bool host_coop_slot_in_local_room(', start)
        block = self.source[start:end]
        self.assertIn('BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE', block)
        self.assertIn('g_host_retrace_count <', block)
        self.assertIn('mem_read8(cpu, BLUEWAKE_GUEST_EVENT_MODE) != 0u', block)
        self.assertIn('g_coop_test_player_position_applied = true;', block)
        self.assertIn('actor + 0x4024u + 0x118u', block)
        self.assertIn('g_coop_test_player_position_bits[axis]', block)

    def test_local_boat_state_sampler_tracks_retail_transition_read_only(self):
        start = self.source.index('static void host_coop_trace_local_boat_state(')
        end = self.source.index('static void host_input_chain_probe(', start)
        trace = self.source[start:end]
        self.assertIn('host_coop_guest_address(cpu, ship, 0x400u)', trace)
        self.assertIn('host_coop_guest_address(cpu, ship + 4u, 4u)', trace)
        self.assertIn('mem_read8(cpu, ship + 0x34Cu)', trace)
        self.assertIn('mem_read32(cpu, ship + 0x3FCu)', trace)
        self.assertIn('periodic_ride_sample', trace)
        self.assertIn('g_host_retrace_count % 10u == 0u', trace)
        self.assertIn('if (!changed && (cpad_trig & 0x0040u) == 0u &&', trace)
        self.assertNotIn('mem_write', trace)
        self.assertIn('host_coop_trace_local_boat_state(cpu);', self.source)

    def test_simulator_sail_probe_distinguishes_link_input_from_boat_input(self):
        start = self.source.index(
            'static void host_coop_trace_simulator_ship_input(')
        end = self.source.index('static u32 host_coop_lifecycle(', start)
        trace = self.source[start:end]
        for marker in (
            '[coop-sim-ship-input]', 'itemTrigger=0x%02X',
            'cpadTrigger=0x%04X', 'frameButtons=0x%04X',
            'playX=0x%02X', 'itemX=0x%02X', 'shipMode=%u',
        ):
            self.assertIn(marker, trace)
        self.assertIn('host_coop_trace_simulator_ship_input(cpu, "before")',
                      self.source)
        self.assertIn('host_coop_trace_simulator_ship_input(cpu, "after")',
                      self.source)

    def test_remote_rider_skips_only_the_automatic_talk_order_for_the_owned_boat(self):
        start = self.source.index('if (hook_id == 54u && g_coop_enabled')
        end = self.source.index('if (hook_id == 43u)', start)
        guard = self.source[start:end]
        for evidence in (
            'g_coop_local_ship_actor',
            'cpu->gpr[4] == 0u',
            'cpu->gpr[5] == 0x1EAu',
            'cpu->gpr[9] == g_coop_local_ship_actor',
            'COOP_GUEST_PLAYER_SHIP_RIDE_STATUS',
            'g_coop_frame.player_boat_driver[owner_slot]',
            'g_coop_frame.player_boat_owner[driver_slot]',
            '[coop-boat-talk-order-suppressed]',
            'cpu->gpr[3] = 0u;',
            'return cpu->lr;',
        ):
            self.assertIn(evidence, guard)
        self.assertIn('hook 0x8006FEE8 coop_render before 54',
                      Path('mods/betterww/options.txt').read_text())

    def test_simulator_owner_input_is_not_held_by_remote_spawn_barrier(self):
        start = self.source.index(
            'static bool host_coop_simulator_owner_input_admitted(\n'
            '    CPUState* cpu, u32 actor, u8 slot) {')
        end = self.source.index(
            'static bool host_coop_spawn_work_remaining(', start)
        gate = self.source[start:end]
        for requirement in (
            'g_coop_simulator_mode',
            'actor != mem_read32(cpu, BLUEWAKE_GUEST_PLAYER)',
            'g_play_scene_reported',
            'host_coop_gameplay_stage(\n        cpu, stage_name)',
        ):
            self.assertIn(requirement, gate)
        self.assertNotIn('g_coop_frame.transforms[slot]', gate)
        self.assertNotIn('host_coop_slot_in_local_room(slot)', gate)
        self.assertNotIn('g_coop_phase5_ready_retraces >=', gate)
        hook = self.source[self.source.index('if (hook_id == 11u)'):]
        self.assertIn(
            'host_coop_simulator_owner_input_admitted(', hook)
        self.assertIn(
            ': g_coop_control_ready_retraces >= 8u;', hook
        )

    def test_sail_steer_entry_hook_is_trace_only_and_manifested(self):
        options = (ROOT / 'mods' / 'betterww' / 'options.txt').read_text(
            encoding='utf-8'
        )
        self.assertIn('hook 0x80141180 coop_render before 39', options)
        manifest = (ROOT / 'scripts' / 'mods' / 'game_options.py').read_text(
            encoding='utf-8'
        )
        self.assertIn('elif what == "hook" and kind in ("before", "after")',
                      manifest)
        self.assertIn(
            'self.sites.append((where, index, "hook" if kind == "before" else "after", int(value, 0)))',
            manifest,
        )
        game_options = (ROOT / 'runtime' / 'host' / 'src' /
                        'game_options.c').read_text(encoding='utf-8')
        self.assertIn('HOOK_COOP_SHIP_STEER_INIT = 39', game_options)
        self.assertIn('case HOOK_COOP_SHIP_STEER_INIT:', game_options)
        hook_start = self.source.index('if (hook_id == 39u')
        hook_end = self.source.index('if (hook_id == 31u)', hook_start)
        hook = self.source[hook_start:hook_end]
        self.assertIn('[coop-sail-steer-entry]', hook)
        self.assertNotIn('mem_write', hook)

    def test_proc_fall_return_trace_uses_existing_link_unwind_hook(self):
        hook_start = self.source.index('} else if (hook_id == 12u) {')
        hook_end = self.source.index(
            'const bool returning_link_riding =', hook_start)
        hook = self.source[hook_start:hook_end]
        self.assertIn('[coop-boat-test] Link execute return=', hook)
        self.assertIn('g_coop_simulator_mode', hook)
        self.assertIn('mem_read32(cpu, link + 0x3574u)', hook)
        self.assertIn(
            'mem_read32(cpu, returning_link_actor + 0x3574u) != 0u', hook)

    def test_owned_ship_lookup_filters_owner_before_accepting_signature(self):
        actor_index = ACTOR_INDEX_C.read_text(encoding="utf-8")
        start = actor_index.index(
            "const BlueWakeCoopActorSnapshot* "
            "bluewake_coop_actor_index_find_owned_ship("
        )
        end = actor_index.index(
            "bool bluewake_coop_ship_snapshot_is_locally_owned(", start
        )
        lookup = actor_index[start:end]

        self.assertIn("candidate->owner_player != owner_player", lookup)
        self.assertIn("if (match != NULL)\n            return NULL;", lookup)

    def test_snapshot_reads_are_guarded_by_full_guest_span(self):
        # The simulator also samples ship speed earlier in main.c. Anchor on
        # the capture block that owns home_bits so this assertion remains tied
        # to the player actor snapshot rather than that simulator fast path.
        end = self.source.index("uint32_t home_bits[3]")
        start = self.source.rindex(
            "if (snapshot.profile_name == BLUEWAKE_COOP_SHIP_PROFILE) {",
            0,
            end,
        )
        block = self.source[start:end]

        self.assertIn("actor <= UINT32_MAX - 0x3E4u", block)
        self.assertIn(
            "host_coop_guest_address(cpu, actor + 0x358u,\n                                                0x8Cu)",
            block,
        )
        self.assertLess(
            block.index("host_coop_guest_address"),
            block.index("mem_read16(cpu, actor + 0x364u)"),
        )
        self.assertLess(
            block.index("host_coop_guest_address"),
            block.index("mem_read16(cpu, actor + 0x366u)"),
        )
        self.assertIn("mem_read32(cpu, actor + 0x358u)", block)
        self.assertIn("mem_read8(cpu, actor + 0x34Cu)", block)
        self.assertIn("mem_read8(cpu, actor + 0x34Du)", block)
        self.assertIn("mem_read8(cpu, actor + 0x34Eu)", block)
        self.assertIn("mem_read32(cpu, actor + 0x3E0u)", block)

    def test_remote_boat_writes_are_guarded_by_full_guest_span(self):
        comment = self.source.index(
            "// Keep remote boat sailing state and model joints aligned"
        )
        start = self.source.index(
            "if (actor <= UINT32_MAX - 0x3E4u", comment
        )
        end = self.source.index("\n                }", start)
        block = self.source[start:end]

        self.assertIn("actor <= UINT32_MAX - 0x3E4u", block)
        self.assertIn(
            "host_coop_guest_address(cpu, actor + 0x358u, 0x8Cu)", block
        )
        self.assertLess(
            block.index("host_coop_guest_address"),
            block.index("mem_write16(cpu, actor + 0x364u"),
        )
        self.assertLess(
            block.index("host_coop_guest_address"),
            block.index("mem_write16(cpu, actor + 0x366u"),
        )
        for expression in (
            "mem_write32(cpu, actor + 0x358u",
            "mem_write8(cpu, actor + 0x34Cu",
            "mem_write8(cpu, actor + 0x34Du",
            "mem_write8(cpu, actor + 0x34Eu",
            "mem_write32(cpu, actor + 0x3E0u",
        ):
            self.assertIn(expression, block)

    def test_remote_boat_refreshes_collision_without_native_execute(self):
        start = self.source.index(
            "if (authoritative_actor != NULL && !locally_owned_ship &&\n"
            "            !locally_authoritative_scene_actor) {"
        )
        end = self.source.index(
            "if (g_coop_actor_spawn_enabled && hook_id == 17u)", start
        )
        branch = self.source[start:end]
        ship_pose = branch.index(
            "if (authoritative_actor->profile_name ==\n"
            "                BLUEWAKE_COOP_SHIP_PROFILE) {"
        )
        return_at = branch.index(
            "return collision_call != 0u ? collision_call : cpu->lr;",
            ship_pose,
        )
        remote_ship_guard = branch[ship_pose:return_at]

        self.assertIn("!locally_owned_ship", branch[:ship_pose])
        self.assertLess(
            branch.index("mem_write32(cpu, actor + 0x1F8u"), ship_pose
        )
        self.assertLess(
            remote_ship_guard.index("mem_write16(cpu, actor + 0x364u"),
            remote_ship_guard.index("host_coop_restore_local_ship_actor(cpu)"),
        )
        self.assertLess(
            remote_ship_guard.index("mem_write16(cpu, actor + 0x366u"),
            remote_ship_guard.index("host_coop_restore_local_ship_actor(cpu)"),
        )
        self.assertLess(
            remote_ship_guard.index("host_coop_restore_local_ship_actor(cpu)"),
            remote_ship_guard.index("host_coop_remote_ship_collision_begin("),
        )
        self.assertIn("host_coop_remote_ship_collision_begin(", branch)
        self.assertNotIn(
            "host_coop_start_runtime_actor(", remote_ship_guard
        )

    def test_remote_ship_collision_registers_all_retail_colliders_once(self):
        start = self.source.index(
            "static bool host_coop_remote_ship_collision_prepare("
        )
        end = self.source.index(
            "static uint16_t host_coop_runtime_spawn_entry(", start
        )
        block = self.source[start:end]
        for expression in (
            "COOP_GUEST_SHIP_CYLINDERS",
            "COOP_GUEST_SHIP_CYLINDER_STRIDE",
            "COOP_GUEST_SHIP_CYLINDER_CENTER",
            "COOP_GUEST_SHIP_CYLINDER_STTS",
            "COOP_GUEST_SHIP_CYLINDER_CO_SPRM",
            "COOP_GUEST_SHIP_CO_SPRM",
            "cylinder_offsets[COOP_GUEST_SHIP_CYLINDER_COUNT]",
            "100.0, -20.0, -100.0",
            "host_f32_bits(pos_y - 30.0)",
            "mem_write32(cpu, co_sprm, COOP_GUEST_SHIP_CO_SPRM)",
            "const u32 sphere = actor + COOP_GUEST_SHIP_SPHERE",
            "const u32 atama_matrix = head_nodes +",
            "host_f32_bits(sphere_x)",
            "host_f32_bits(sphere_y)",
            "host_f32_bits(sphere_z)",
            "host_f32_bits(75.0)",
            "mem_write32(cpu, sphere_co_sprm, COOP_GUEST_SHIP_CO_SPRM)",
            "COOP_GUEST_COLLISION_SET",
            "COOP_GUEST_COLLISION_SERVER",
            "COOP_GUEST_REMOTE_SHIP_COLLISION_RETURN",
            "COOP_GUEST_CALL_WAIT_REMOTE_SHIP_COLLISION_SET",
            "g_coop_remote_ship_collision_retrace[owner_slot]",
        ):
            self.assertIn(expression, block)
        return_hook = self.source.index("if (hook_id == 31u)", start)
        return_hook = self.source.index(
            "if (g_coop_guest_call_stage ==\n"
            "            COOP_GUEST_CALL_WAIT_REMOTE_SHIP_COLLISION_SET)",
            return_hook,
        )
        return_branch = self.source[return_hook:return_hook + 1800]
        self.assertIn(
            "COOP_GUEST_CALL_WAIT_REMOTE_SHIP_COLLISION_SET",
            return_branch,
        )
        self.assertIn(
            "COOP_GUEST_REMOTE_SHIP_COLLISION_RETURN = 0x80023BD8u",
            self.source,
        )
        self.assertIn("COOP_GUEST_SHIP_CO_SET = 0x01u", self.source)
        self.assertIn("COOP_GUEST_SHIP_CO_IS_OTHER = 0x08u", self.source)
        self.assertIn("COOP_GUEST_SHIP_CO_VS_GROUP_ALL = 0x70u", self.source)
        self.assertIn("COOP_GUEST_SHIP_SPHERE = 0x1710u", self.source)
        self.assertIn("COOP_GUEST_SHIP_SPHERE_JOINT_ATAMA = 8u", self.source)
        self.assertIn("COOP_GUEST_SHIP_COLLISION_OBJECT_COUNT", self.source)
        self.assertIn(
            "registered 3 remote cylinders ", self.source
        )
        self.assertIn("and head sphere", self.source)
        self.assertIn(
            "hook 0x80023BD8 coop_render before 31",
            OPTIONS_TXT.read_text(encoding="utf-8"),
        )

    def test_authoritative_simulator_registers_teammate_boat_collision(self):
        start = self.source.index(
            "static u32 host_coop_remote_ship_collision_begin(")
        end = self.source.index(
            "static uint16_t host_coop_runtime_spawn_entry(", start)
        begin = self.source[start:end]
        collision_start_at = self.source.index(
            "static u32 host_coop_remote_ship_collision_start("
        )
        collision_start_end = self.source.index(
            "static u32 host_coop_remote_ship_collision_begin(",
            collision_start_at,
        )
        collision_start = self.source[collision_start_at:collision_start_end]
        self.assertIn("host_coop_local_gameplay_slot()", collision_start)
        self.assertIn(
            "owner_slot == host_coop_local_gameplay_slot()", collision_start
        )
        self.assertIn(
            "host_coop_remote_ship_collision_prepare(", collision_start
        )
        collision_begin_at = self.source.index(
            "static u32 host_coop_remote_ship_collision_begin("
        )
        collision_begin_end = self.source.index(
            "static uint16_t host_coop_runtime_spawn_entry(",
            collision_begin_at,
        )
        collision_begin = self.source[collision_begin_at:collision_begin_end]
        self.assertIn(
            "host_coop_remote_ship_apply_snapshot_pose(cpu, actor, snapshot)",
            collision_begin,
        )
        self.assertLess(
            collision_begin.index(
                "host_coop_remote_ship_apply_snapshot_pose(cpu, actor, snapshot)"
            ),
            collision_begin.index(
                "host_coop_remote_ship_collision_start("
            ),
        )

    def test_remote_ship_pose_is_applied_before_visual_model_calc(self):
        pose_start = self.source.index(
            "static bool host_coop_remote_ship_apply_snapshot_pose("
        )
        pose_end = self.source.index(
            "static u32 host_coop_remote_ship_visual_begin(", pose_start
        )
        pose = self.source[pose_start:pose_end]
        for expression in (
            "snapshot->profile_name != BLUEWAKE_COOP_SHIP_PROFILE",
            "host_coop_local_gameplay_slot()",
            "snapshot->position_bits[axis]",
            "snapshot->current_angles[axis]",
            "snapshot->shape_angles[axis]",
        ):
            self.assertIn(expression, pose)

        visual_start = self.source.index(
            "static u32 host_coop_remote_ship_visual_begin("
        )
        visual_end = self.source.index(
            "static u32 host_coop_remote_ship_collision_start(", visual_start
        )
        visual = self.source[visual_start:visual_end]
        fail_closed = visual.index(
            "if (!host_coop_remote_ship_apply_snapshot_pose(cpu, actor, snapshot))"
        )
        self.assertIn("return 0u;", visual[fail_closed:fail_closed + 110])
        apply_at = visual.index(
            "host_coop_remote_ship_apply_snapshot_pose(cpu, actor, snapshot)"
        )
        model_at = visual.index("host_coop_remote_ship_model_fields(")
        matrix_at = visual.index("host_coop_remote_ship_set_base_matrix(")
        self.assertLess(apply_at, model_at)
        self.assertLess(apply_at, matrix_at)

        collision_start = self.source.index(
            "static u32 host_coop_remote_ship_collision_begin("
        )
        collision_end = self.source.index(
            "// Remote pigs skip daKb_Execute", collision_start
        )
        collision = self.source[collision_start:collision_end]
        apply_at = collision.index(
            "host_coop_remote_ship_apply_snapshot_pose(cpu, actor, snapshot)"
        )
        fail_closed = collision.index("if (!host_coop_remote_ship_apply_snapshot_pose(")
        start_collision = collision.index("host_coop_remote_ship_collision_start(")
        self.assertIn("return 0u;", collision[fail_closed:start_collision])
        self.assertLess(apply_at, start_collision)

    def test_remote_ship_body_and_head_models_get_render_only_calc(self):
        model_helpers = self.source[
            self.source.index("static bool host_coop_remote_ship_model_fields("):
            self.source.index("static u32 host_coop_remote_ship_collision_start(")
        ]
        for expression in (
            "actor + 0x298u",
            "actor + 0x29Cu",
            "morf + 0x50u",
            "model + 0x24u",
            "COOP_GUEST_MCA_MORF_CALC",
            "COOP_GUEST_CALL_WAIT_REMOTE_SHIP_BODY_CALC",
        ):
            self.assertIn(expression, model_helpers)

        body_return = self.source[
            self.source.index(
                "if (g_coop_guest_call_stage ==\n"
                "            COOP_GUEST_CALL_WAIT_REMOTE_SHIP_BODY_CALC)"
            ):self.source.index(
                "if (g_coop_guest_call_stage ==\n"
                "            COOP_GUEST_CALL_WAIT_REMOTE_SHIP_HEAD_CALC)"
            )
        ]
        self.assertIn("4u * 0x30u", body_return)
        self.assertIn("head_model + 0x24u", body_return)
        self.assertIn("COOP_GUEST_MCA_MORF_CALC", body_return)

    def test_remote_boat_replaces_same_id_unowned_tombstone(self):
        server = COOP_SERVER_C.read_text(encoding="utf-8")
        start = server.index("static void append_scene_ship_actors(")
        end = server.index("static void append_scene_actors(", start)
        block = server[start:end]

        self.assertIn("present->actor_id != outgoing.actor_id", block)
        self.assertIn(
            "present->active == 0u && present->owner_player == 0u", block
        )
        self.assertIn(
            "outgoing.active != 0u && outgoing.owner_player != 0u", block
        )
        self.assertIn("*present = outgoing;", block)
        self.assertIn("if (!actor_identity_present", block)

    def test_owned_boat_deletion_uses_the_owner_scoped_snapshot_identity(self):
        start = self.source.index(
            "static void host_coop_simulator_record_actor_deletion("
        )
        end = self.source.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor(",
            start,
        )
        deletion = self.source[start:end]

        self.assertIn(
            "bluewake_coop_ship_actor_matches_local_process(", deletion
        )
        self.assertIn(
            "const uint8_t publisher_owner_slot = g_coop_simulator_mode\n"
            "        ? g_coop_simulator_follow_slot : bluewake_coop_client_slot();",
            deletion,
        )
        self.assertIn("tombstone.owner_player = (uint8_t)(owner_slot + 1u);", deletion)
        self.assertIn("tombstone.runtime_created = 1u;", deletion)
        self.assertIn(
            "bluewake_coop_runtime_actor_instance_id(\n"
            "                signature, owner_slot)",
            deletion,
        )
        self.assertIn("tombstone.runtime_spawn_ordinal = owner_slot;", deletion)
        self.assertIn(
            "tombstone.owner_player ==\n"
            "            (uint8_t)(publisher_owner_slot + 1u)",
            deletion,
        )
        self.assertIn(
            "bluewake_coop_runtime_actor_id(\n"
            "                tombstone.stage_name, tombstone.spawn_room,",
            deletion,
        )

        active_start = self.source.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&\n"
            "                    bluewake_coop_ship_actor_matches_local_process("
        )
        active_end = self.source.index(
            "const bool snapshot_valid =", active_start
        )
        active_ship = self.source[active_start:active_end]
        self.assertIn("snapshot.runtime_created = 1u;", active_ship)
        self.assertIn("if (!retained_owner_ship_identity)", active_ship)
        self.assertIn("snapshot.runtime_spawn_ordinal = owner_slot;", active_ship)
        self.assertIn(
            "bluewake_coop_runtime_actor_id(\n"
            "                                    snapshot.stage_name, snapshot.spawn_room,",
            active_ship,
        )
        self.assertIn(
            "bluewake_coop_runtime_actor_instance_id(\n"
            "                                    signature, owner_slot)",
            active_ship,
        )

    def test_stale_local_ship_handle_can_rebind_without_adopting_remote_boat(self):
        start = self.source.index(
            "static void host_coop_capture_local_ship_actor(CPUState* cpu)"
        )
        end = self.source.index(
            "static void host_coop_restore_local_ship_actor(CPUState* cpu)",
            start,
        )
        block = self.source[start:end]

        self.assertIn("g_coop_local_ship_actor + 4u", block)
        self.assertIn("g_coop_local_ship_process_id", block)
        self.assertIn("g_coop_local_ship_actor = 0u", block)
        self.assertIn("g_coop_local_ship_process_id = 0u", block)
        self.assertIn("host_coop_authoritative_actor(cpu, actor)", block)
        self.assertIn("bluewake_coop_ship_snapshot_is_locally_owned(", block)
        self.assertIn("bluewake_coop_client_slot()", block)

    def test_simulator_stale_ship_rebind_rejects_known_remote_replica(self):
        helper_start = self.source.index(
            "static bool host_coop_simulator_ship_is_known_remote(u32 actor)"
        )
        helper_end = self.source.index(
            "static void host_coop_capture_local_ship_actor(CPUState* cpu)",
            helper_start,
        )
        helper = self.source[helper_start:helper_end]
        self.assertIn("identity->guest_actor != actor", helper)
        self.assertIn("identity->actor_id", helper)
        self.assertIn("bluewake_coop_actor_index_find(", helper)
        self.assertIn(
            "!bluewake_coop_ship_snapshot_is_locally_owned(", helper
        )

        capture_end = self.source.index(
            "static void host_coop_restore_local_ship_actor(CPUState* cpu)",
            helper_end,
        )
        capture = self.source[helper_end:capture_end]
        reject = capture.index(
            "if (host_coop_simulator_ship_is_known_remote(actor))"
        )
        adopt = capture.index("g_coop_local_ship_actor = actor;", reject)
        self.assertLess(reject, adopt)
        self.assertIn("return;", capture[reject:adopt])

    def test_owned_simulator_boat_uses_currently_assigned_rider_input(self):
        start = self.source.index(
            "static bool host_coop_begin_owned_ship_cpad(CPUState* cpu, u32 actor)"
        )
        end = self.source.index(
            "static void host_coop_capture_local_ship_actor(CPUState* cpu)",
            start,
        )
        block = self.source[start:end]
        self.assertIn("!g_coop_simulator_mode", block)
        self.assertIn("actor != g_coop_local_ship_actor", block)
        self.assertIn("mem_read32(cpu, actor + 4u) != g_coop_local_ship_process_id", block)
        self.assertIn("host_coop_local_gameplay_slot()", block)
        self.assertIn("const bool owner_frame_active = g_coop_have_frame", block)
        self.assertIn(
            "bluewake_coop_transform_is_at_sea(\n"
            "            &g_coop_frame.transforms[owner_slot])",
            block,
        )
        self.assertIn(
            "if (bluewake_coop_transform_is_at_sea(\n"
            "                    &g_coop_frame.transforms[slot]))",
            block,
        )
        self.assertIn("uint8_t driver_slot = g_coop_have_frame", block)
        self.assertNotIn("uint8_t driver_slot = owner_frame_active", block)
        self.assertIn(": BLUEWAKE_COOP_SHIP_NO_DRIVER", block)
        self.assertIn("g_coop_ship_actor_cpad_initialized[owner_slot]", block)
        self.assertIn("g_coop_ship_actor_cpad_state[owner_slot]", block)
        self.assertIn("bluewake_coop_ship_control_slot(", block)
        self.assertIn("g_coop_frame.players[driver_slot]", block)
        self.assertIn("applied rider input to boat CPAD", block)
        self.assertIn("COOP_GUEST_SHIP_MODE_WAIT", block)
        self.assertIn("COOP_GUEST_SHIP_MODE_PADDLE_MOVE", block)
        self.assertIn('mem_write8(cpu, actor + 0x34Du', block)
        self.assertIn("coop-boat-native-paddle-init", block)
        self.assertIn("driver_input_active &&", block)
        self.assertIn("owner_input_reports < 64u", block)
        self.assertIn("deliberately separate from the Link CPAD cache", block)
        self.assertIn("g_coop_ship_player_globals_overridden = true", block)
        self.assertIn("if (assigned_rider && scoped_rider_valid)", block)
        self.assertNotIn("assigned_rider = false", block)
        self.assertIn(
            "const u32 scoped_rider_status = assigned_rider && scoped_rider_valid",
            block,
        )
        self.assertIn("g_coop_simulator_boat_owner_override ==", block)
        self.assertIn("owner_provisional_rider", block)
        self.assertIn("if (assigned_rider)", block)
        self.assertIn("An unassigned boat gets neutral input", block)
        self.assertIn("g_coop_ship_rider_status_snapshot &", block)
        self.assertIn("!assigned_rider", block)
        self.assertIn(
            "mem_write32(cpu, BLUEWAKE_GUEST_PLAYER, scoped_rider_actor)",
            block,
        )
        self.assertIn(
            "mem_write32(cpu, BLUEWAKE_GUEST_LINK_PLAYER, scoped_rider_actor)",
            block,
        )
        self.assertIn("bluewake_coop_ship_scope_actor(", block)
        self.assertIn("scope=boat-execute-only", block)
        self.assertIn("host_coop_cpad_read(cpu, g_coop_ship_cpad_snapshot)", block)
        self.assertIn(
            "host_coop_cpad_write(\n            cpu, g_coop_ship_actor_cpad_state[owner_slot])",
            block,
        )
        self.assertLess(
            block.index("bluewake_coop_actor_input_apply("),
            block.index("host_coop_cpad_write(\n            cpu, g_coop_ship_actor_cpad_state[owner_slot])"),
        )
        self.assertIn("host_coop_cpad_write(cpu, g_coop_ship_cpad_snapshot)", block)
        self.assertIn("g_coop_ship_rider_status_snapshot |", block)
        self.assertIn("host_coop_restore_ship_rider_status(cpu)", block)
        end_start = self.source.index(
            "static void host_coop_end_owned_ship_cpad(CPUState* cpu, u32 actor)"
        )
        abort_start = self.source.index(
            "static void host_coop_abort_owned_ship_cpad(CPUState* cpu)",
            end_start,
        )
        abort_end = self.source.index(
            "static void host_coop_capture_local_ship_actor(", abort_start
        )
        for scope in (self.source[end_start:abort_start],
                      self.source[abort_start:abort_end]):
            self.assertIn("g_coop_ship_player_globals_overridden", scope)
            self.assertIn(
                "mem_write32(cpu, BLUEWAKE_GUEST_PLAYER,\n                    g_coop_ship_player_snapshot)",
                scope,
            )
            self.assertIn(
                "mem_write32(cpu, BLUEWAKE_GUEST_LINK_PLAYER,\n                    g_coop_ship_link_player_snapshot)",
                scope,
            )

        execute_start = self.source.index("if (hook_id == 30u) {")
        execute_hook = self.source[execute_start:]
        self.assertLess(
            execute_hook.index("host_coop_restore_local_ship_actor(cpu)"),
            execute_hook.index("host_coop_begin_owned_ship_cpad(cpu, actor)"),
        )
        self.assertIn("const bool ship_input_scope_ready", execute_hook)
        self.assertIn("if (!ship_input_scope_ready && g_coop_enabled", execute_hook)
        self.assertIn("skipped native boat execute", execute_hook)

        return_start = self.source.index("if (hook_id == 31u) {")
        return_end = self.source.index(
            "host_coop_end_owned_ship_cpad(cpu, cpu->gpr[30]);",
            return_start,
        )
        return_hook = self.source[return_start:return_end]
        self.assertIn("const u32 execute_return_actor =", return_hook)
        self.assertIn(
            "host_coop_actor_execute_frame_return_actor(cpu)", return_hook)
        lifecycle = self.source.index(
            "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)"
        )
        cleanup = self.source.index(
            "host_coop_end_owned_ship_cpad(cpu, cpu->gpr[30]);", lifecycle
        )
        first_early_return = self.source.index(
            "if (hook_id == 31u && g_coop_guest_call_stage ==", lifecycle
        )
        self.assertLess(cleanup, first_early_return)
        self.assertIn(
            "COOP_GUEST_CALL_WAIT_DOOR_SET_KEY",
            self.source[first_early_return:],
        )
        end_start = self.source.index(
            "static void host_coop_end_owned_ship_cpad(CPUState* cpu, u32 actor)"
        )
        abort_scope = self.source.index(
            "static void host_coop_abort_owned_ship_cpad(CPUState* cpu)",
            end_start,
        )
        end_scope = self.source[end_start:abort_scope]
        self.assertIn("bluewake_coop_actor_input_scope_pop(", end_scope)
        self.assertIn("bluewake_coop_actor_input_scope_unwind(", end_scope)

    def test_boat_test_scripts_finish_intro_after_save_route_suppression(self):
        start = self.source.index("static bool host_pad_script_allowed(void)")
        end = self.source.index("static u16 host_pad_buttons(", start)
        gate = self.source[start:end]
        self.assertIn('getenv("BLUEWAKE_PAD_SCRIPT_BOAT_TEST")', gate)
        self.assertIn('strcmp(boat_test, "1") == 0', gate)
        buttons_start = self.source.index("static u16 host_pad_buttons(")
        state_start = self.source.index("static DolPadState host_pad_state(")
        self.assertIn(
            "host_pad_script_allowed()",
            self.source[buttons_start:state_start],
        )
        self.assertIn("host_pad_script_allowed()", self.source[state_start:])

    @requires_boat_harness
    def test_boat_harness_uses_full_opener_and_neutral_gameplay_default(self):
        launcher = (ROOT / "windows" / "coop-launchers" / "TEST_ALL_LOCAL.ps1").read_text(
            encoding="utf-8"
        )
        self.assertIn("$effectiveOpeningPadEndFrame = $OpeningPadEndFrame", launcher)
        self.assertIn("[int]$OpeningPadEndFrame = 1600", launcher)
        self.assertIn('"${frame}:0x0100:2"', launcher)
        self.assertIn("BLUEWAKE_PAD_BUTTONS = '0x0100'", launcher)

    @requires_boat_harness
    def test_boat_test_neutralizes_menu_fallback_at_play_scene(self):
        start = self.source.index("static u16 host_pad_buttons(u32 channel, u16 fallback)")
        end = self.source.index("static DolPadState host_pad_state(", start)
        buttons = self.source[start:end]
        gate_start = self.source.index("static bool host_pad_script_allowed(void)")
        gate_end = self.source.index("static u16 host_pad_buttons(", gate_start)
        script_gate = self.source[gate_start:gate_end]
        launcher = (ROOT / "windows" / "coop-launchers" / "TEST_ALL_LOCAL.ps1").read_text(
            encoding="utf-8"
        )
        self.assertIn('getenv("BLUEWAKE_PAD_SCRIPT_BOAT_TEST")', buttons)
        self.assertIn("strcmp(boat_test_env, \"1\") == 0 &&\n        g_play_scene_reported", buttons)
        self.assertIn('strcmp(boat_test, "1") == 0', script_gate)
        self.assertIn(
            "if (boat_gameplay_neutral || door_gameplay_neutral)\n"
            "        fallback = 0u;",
            buttons,
        )
        self.assertIn("!boat_gameplay_neutral && g_title_pad_pulse.configured", buttons)
        self.assertIn(
            "if (boat_test_gameplay && (press->buttons & 0x0100u) != 0u)",
            buttons,
        )
        self.assertIn("explicit_script_press_active = true;", buttons)
        self.assertIn("!explicit_script_press_active &&", buttons)
        self.assertIn(
            "!boat_gameplay_neutral &&\n        g_save_start_pulse.configured",
            buttons,
        )
        self.assertIn(
            "!boat_gameplay_neutral && g_pad_pulse_enabled",
            buttons,
        )
        self.assertIn(
            "!boat_gameplay_neutral && g_pad_pulse2_enabled",
            buttons,
        )
        self.assertIn(
            "!boat_gameplay_neutral && g_pad_pulse3_enabled",
            buttons,
        )
        self.assertIn(
            "BLUEWAKE_PAD_SCRIPT_BOAT_TEST = $(if ($TestBoatBoarding -or $TraceMovebox) { '1' } else { '0' })",
            launcher,
        )
        self.assertIn("$simulatorVars.BLUEWAKE_PAD_SCRIPT_BOAT_TEST = '1'", launcher)
        self.assertIn("$shardVars.BLUEWAKE_PAD_SCRIPT_BOAT_TEST = '1'", launcher)

    @requires_boat_harness
    def test_remote_boat_fixture_targets_a_distinct_live_authoritative_ship(self):
        self.assertIn('BLUEWAKE_TEST_PLAYER_NEAR_SHIP_OWNER', self.source)
        self.assertIn('candidate->owner_player !=', self.source)
        self.assertIn('candidate->profile_name != BLUEWAKE_COOP_SHIP_PROFILE',
                      self.source)
        self.assertIn('distance_squared < 200.0f * 200.0f', self.source)
        self.assertIn('target_y + 160.0f', self.source)
        self.assertIn('targetShip=%llu', self.source)

        launcher = (ROOT / 'windows' / 'coop-launchers' /
                    'TEST_ALL_LOCAL.ps1').read_text(encoding='utf-8')
        self.assertIn('[switch]$TestRemoteBoatBoarding', launcher)
        self.assertIn('TestRemoteBoatBoarding requires two players/two simulator shards',
                      launcher)
        self.assertIn("$RemoteBoatBoardingPosition = 'sea:-201313:162:308666:0'",
                      launcher)
        self.assertIn('$testPlayerPositionsBySlot[1] = $RemoteBoatBoardingPosition',
                      launcher)
        self.assertIn('$testPlayerPositionsBySlot[1] -notmatch \'^sea:\'',
                      launcher)
        self.assertIn('$vars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = \'1\'', launcher)
        self.assertIn(
            '$boardThenSteer = "play+900:0x0400:30,play+650:0:2400:${steerX}:${steerY}:0:0:255"',
            launcher,
        )
        self.assertIn("$vars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '1'",
                      launcher)
        self.assertIn('g_coop_test_remote_boat_jump_start_retrace =', self.source)
        self.assertIn('g_coop_test_remote_boat_jump_until_retrace =', self.source)
        self.assertIn('host_coop_test_schedule_remote_boat_a_edge(', self.source)
        self.assertIn('"native-FALL-init-return"', self.source)
        self.assertIn('"already-in-FALL"', self.source)
        self.assertIn('g_host_retrace_count >=\n'
                      '            g_coop_test_remote_boat_jump_start_retrace',
                      self.source)
        self.assertNotIn("'play+40:0x0100:3'", launcher)
        self.assertIn('[coop-boat-pad-script] remote-boat A pulse retrace=',
                      self.source)
        self.assertIn('[coop-boat-board-result] player=%u boatOwner=%u',
                      self.source)
        self.assertIn(
            'if (g_coop_simulator_mode ||\n'
            '                getenv("BLUEWAKE_TEST_PLAYER_POSITION") != NULL)\n'
            '                host_coop_test_player_position(cpu, actor);',
            self.source,
        )

    @requires_boat_harness
    def test_remote_boat_harness_sends_paddle_throttle_and_requires_runtime_proof(self):
        launcher = (ROOT / "windows" / "coop-launchers" /
                    "TEST_ALL_LOCAL.ps1").read_text(encoding="utf-8")

        # Keep Player 2's target boat stationary through boarding. Avoid a
        # post-board A press because it can release the native rider claim;
        # instead select the seeded Sail and throttle.
        self.assertIn("if ($slot -eq 1)", launcher)
        self.assertIn(
            "play+900:0x0400:30,play+650:0:2400:${steerX}:${steerY}:0:0:255",
            launcher,
        )
        self.assertIn('if ($x -and $z) { "$x,$z" }', launcher)
        self.assertIn(
            "$shardVars.BLUEWAKE_TEST_PLAYER_POSITION =\n"
            "                $testPlayerPositionsBySlot[$followSlot]",
            launcher,
        )
        self.assertIn(
            "$shardVars.BLUEWAKE_TEST_PLAYER_POSITION_SLOT = [string]$followSlot",
            launcher,
        )
        self.assertIn(
            "$vars.BLUEWAKE_TEST_PLAYER_POSITION = $testPlayerPositionsBySlot[$slot]",
            launcher,
        )
        self.assertIn(
            "Resolve Player 2's boat from Player 1's authoritative frame",
            launcher,
        )
        client_remote_comment = launcher.index(
            '# Resolve Player 2\'s boat from Player 1\'s authoritative frame')
        client_remote_start = launcher.rfind(
            'if ($TestRemoteBoatBoarding) {', 0, client_remote_comment)
        player_client_remote_block = launcher[client_remote_start:].split(
            '\n        }', 1)[0]
        self.assertIn("$vars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '1'",
                      player_client_remote_block)
        self.assertIn("$vars.BLUEWAKE_TEST_PLAYER_NEAR_SHIP_OWNER = '2'",
                      player_client_remote_block)
        self.assertIn(
            'Do not synthesize a\n'
            '        # second boarding attempt on the headless owner simulator',
            launcher,
        )
        self.assertNotIn(
            '$simulatorVars.BLUEWAKE_TEST_PLAYER_NEAR_SHIP_OWNER', launcher)
        self.assertNotIn(
            '$simulatorVars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP', launcher)

        # Boarding is native on each rendered client. The owner simulators
        # prove relay assignment and native boat control/movement separately.
        for evidence in (
            "native=ride-init-succeeded",
            "promoted=1",
            "boatOwner=2 driver=1",
            "(before|after)",
            "shipMode=2",
            "$ownerPaddleModeLines.Count -eq 0",
            "HasDistinctOwnerTwoHorizontalPoses",
            'Distinct rendered-client owner=2 horizontal poses',
            "INCONCLUSIVE; required proof missing",
            "throw \"Remote boat boarding is INCONCLUSIVE.",
            "remote-boat-boarding-evidence.txt",
            "Get-PlayerOneRemoteBoatVisualEvidence",
            "RemoteCollisionLines",
            "HasRemoteCollisionRegistration",
            "HasRemoteBoatNativeDraw",
            "HasDistinctOwnerTwoHorizontalPoses",
            "Rendered Player 1 client:",
            "rendered-client owner=2 horizontal poses",
            "Rendered Player 1 client: its own native checkJumpRideShip result",
            "Player 1 rendered client did not prove its own native boarding success",
            "The relay did not record both Player 1 -> Player 2 boat binding",
            "$playerOneClientDiagnosticsPath",
            r"\[coop-boat-binding\] rider=1 owner=2",
            r"\[coop-boat-binding\] owner=2 driver=1",
            "Owner simulators: assigned rider control and native boat movement",
            "$playerOneClientLines",
            "Each client proves its own native boarding; the owner simulators are checked for rider assignment, native boat control, and changing boat positions.",
            "players\\Player-1\\logs",
            "session-*.log",
            "-replace '^\\d{2}:\\d{2}:\\d{2}\\.\\d{3} ', ''",
        ):
            self.assertIn(evidence, launcher)

    def test_teammate_boarding_logs_native_outcome_and_binding_promotion(self):
        start = self.source.index(
            'static void host_coop_finish_ship_board_binding(')
        end = self.source.index(
            'static void host_coop_abort_ship_board_binding(', start)
        finish = self.source[start:end]
        self.assertIn('const bool promoted = native_boarding_succeeded;',
                      finish)
        self.assertIn('native_result != NULL ? native_result : "unknown"',
                      finish)
        self.assertIn('promoted ? 1u : 0u', finish)
        self.assertIn('if (promoted)', finish)

    def test_owner_action_ship_flag_is_snapshotted_and_scoped_to_native_init(self):
        self.assertEqual(
            self.source.count("snapshot.ship_attention_flags ="), 2
        )
        self.assertGreaterEqual(
            self.source.count("mem_read32(cpu, actor + 0x280u) &"), 2
        )
        self.assertIn(
            ".owner_action_ship_active =\n"
            "                            (hit_snapshot->ship_attention_flags & 0x80u) != 0u",
            self.source,
        )

        action_start = self.source.index(
            "binding->action_ship_flag_overridden = true;"
        )
        action_start = self.source.rfind(
            "if (cpu->pc + 4u == 0x8013F968u)", 0, action_start
        )
        action_end = self.source.index(
            "bool selected_board_target = true;", action_start
        )
        native_call = self.source[action_start:action_end]
        for guard in (
            "binding->link_actor == link",
            "binding->hit_ship == current_ship",
            "binding->owner_player !=",
            "binding->hit_ship + 0x280u",
            "mem_write32(cpu, binding->hit_ship + 0x280u,",
            "attention | 0x80u",
        ):
            self.assertIn(guard, native_call)
        self.assertIn(
            "host_coop_restore_boarding_action_flag(cpu, attempt);",
            self.source[self.source.index(
                "static void host_coop_finish_ship_board_binding(",
                self.source.index("host_coop_restore_boarding_action_flag("),
            ):],
        )

    def test_boarding_probe_never_falls_or_repositions_link_after_ride_claim(self):
        start = self.source.index(
            "static void host_coop_test_player_position(CPUState* cpu, u32 actor)"
        )
        end = self.source.index(
            "static bool host_coop_slot_in_local_room", start
        )
        fixture = self.source[start:end]
        for proof in (
            "g_coop_simulator_boat_owner_override ==",
            "g_coop_local_boat_owner_override ==",
            "host_coop_player_ship_riding_process(procedure)",
            "g_coop_test_player_position_hold_until_retrace =\n"
            "                g_host_retrace_count",
            "g_coop_test_player_fall_init_pending = false;",
            "preserving native remote-boat ride",
            "return;",
        ):
            self.assertIn(proof, fixture)
        near_ship_start = fixture.index(
            "} else if (g_coop_test_player_near_ship_owner != 0u) {")
        near_ship = fixture[near_ship_start:]
        self.assertNotIn("candidate->room != link_room", near_ship)
        self.assertIn(
            "memcmp(candidate->stage_name, stage, sizeof(stage)) != 0",
            near_ship,
        )

    def test_remote_link_collision_redirect_keeps_retail_ship_geometry_gates(self):
        start = self.source.index(
            'if (hook_id == 37u && g_coop_enabled &&\n'
            '        cpu->pc + 4u == 0x8013F8E8u)'
        )
        end = self.source.index('const u32 owned = g_coop_local_ship_actor;', start)
        boarding = self.source[start:end]
        self.assertIn('(uint16_t)cpu->gpr[0] == COOP_GUEST_PLAYER_PROC', boarding)
        self.assertIn('host_coop_find_remote_actor_slot(', boarding)
        self.assertIn('candidate->owner_player == 0u', boarding)
        self.assertIn('nearest_distance_squared', boarding)
        self.assertIn('nearest_ship_ambiguous', boarding)
        self.assertNotIn('remote_link_slot + 1u', boarding)
        self.assertIn('host_coop_runtime_actor_seen_recently(', boarding)
        self.assertIn('host_coop_live_ship_snapshot(cpu, target_ship)', boarding)
        self.assertNotIn('candidate->room != link_room', boarding)
        self.assertIn('distance_squared <= 1000.0f * 1000.0f', boarding)
        self.assertIn('cpu->gpr[3] = target_ship;', boarding)
        self.assertIn('cpu->gpr[0] = BLUEWAKE_COOP_SHIP_PROFILE;', boarding)
        self.assertIn('(cpu->cr & ~0xF0000000u) |', boarding)

        native_checks = self.source.index(
            'if (cpu->pc + 4u == 0x8013F938u &&', end
        )
        self.assertLess(self.source.index('native height/radius checks', start),
                        end)
        self.assertGreater(native_checks, end)

    def test_unbound_nested_link_return_preserves_other_links_boat_scope(self):
        start = self.source.index(
            'if (ship_binding_result == HOST_COOP_SHIP_BINDING_NONE &&'
        )
        end = self.source.index(
            'const u32 remote_link = host_coop_start_remote_actor(', start
        )
        cleanup = self.source[start:end]
        self.assertIn('g_coop_ship_binding_tracker.count == 0u', cleanup)
        self.assertIn('same_link_scope_open', cleanup)
        self.assertIn('scopes[i].link_actor ==', cleanup)
        self.assertIn(
            'if (same_link_scope_open) {\n                    host_coop_mark_failed(__LINE__);',
            cleanup,
        )
        self.assertIn('unbound nested Link return left ', cleanup)
        self.assertIn('outer ship scope intact', cleanup)

    def test_menu_button_edges_are_not_queued_as_gameplay_events(self):
        start = self.source.index("static u16 host_coop_network_buttons(")
        end = self.source.index("static bool host_coop_sample_impl(", start)
        gate = self.source[start:end]
        sample_start = end
        sample_end = self.source.index("const bool exchanged =", sample_start)
        sample = self.source[sample_start:sample_end]
        input_start = self.source.index(
            "static const BlueWakeCoopInput* host_coop_input_for_channel("
        )
        input_end = self.source.index(
            "static void host_coop_combat_trace_pad_input(", input_start
        )
        input_for_channel = self.source[input_start:input_end]
        self.assertIn("if (!g_play_scene_reported)", gate)
        self.assertIn("return 0u;", gate)
        self.assertIn("release_required = local_buttons != 0u;", gate)
        self.assertIn("if (local_buttons == 0u)", gate)
        self.assertIn("g_coop_local_menu_input = host_coop_input(local_pad, local_buttons);", sample)
        self.assertIn("input.buttons = host_coop_network_buttons(local_buttons);", sample)
        self.assertIn("if (!g_play_scene_reported && channel == 0u)", input_for_channel)
        self.assertIn("return &g_coop_local_menu_input;", input_for_channel)

    @requires_boat_harness
    def test_position_fixture_is_applied_to_each_owner_simulator(self):
        update_start = self.source.index(
            "BlueWakeCoopInput input = g_coop_local_menu_input;"
        )
        update_end = self.source.index(
            "BlueWakeCoopProgress local_progress = {0};", update_start
        )
        update = self.source[update_start:update_end]
        self.assertIn("if (pose.joint_count != 0u)", update)
        self.assertIn("host_coop_test_player_position(", update)
        self.assertIn("transform = host_coop_transform(cpu);", update)
        self.assertIn("if (!g_coop_simulator_mode)", update)
        lifecycle = self.source.index(
            "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)")
        hook11 = self.source.index("if (hook_id == 11u) {", lifecycle)
        hook12 = self.source.index("} else if (hook_id == 12u) {", hook11)
        owner_execute = self.source[hook11:hook12]
        self.assertGreater(
            owner_execute.index("host_coop_test_player_position(cpu, actor)"),
            owner_execute.index("host_coop_apply_authoritative_transform("),
        )
        launcher = (ROOT / "windows" / "coop-launchers" / "TEST_ALL_LOCAL.ps1").read_text(
            encoding="utf-8"
        )
        self.assertIn("[switch]$TestBoatBoardingPositionFixture", launcher)
        self.assertIn("both Player 1 and Player 2 positions in sea", launcher)
        self.assertIn("with no ride/status injection", launcher)

    def test_native_boarding_trace_uses_verified_gzle01_sites_and_scoped_action_flag(self):
        options = (ROOT / "mods" / "betterww" / "options.txt").read_text(
            encoding="utf-8"
        )
        for site in (
            "0x8013F8AC",
            "0x8013F8E8",
            "0x8013F938",
            "0x8013F95C",
            "0x8013F968",
        ):
            self.assertIn(f"hook {site} coop_render before 37", options)
        self.assertIn("hook 0x8014105C coop_render before 37", options)
        self.assertIn("hook 0x8014113C coop_render before 37", options)
        self.assertIn('cpu->pc + 4u == 0x8014105Cu', self.source)
        self.assertIn('cpu->pc + 4u == 0x8014113Cu', self.source)
        self.assertIn('[coop-boat-init] phase=entry', self.source)
        self.assertIn('[coop-boat-init] phase=return', self.source)
        init_return_start = self.source.index(
            "cpu->pc + 4u == 0x8014113Cu) {"
        )
        init_return_end = self.source.index(
            "static u32 init_return_reports;", init_return_start
        )
        init_return = self.source[init_return_start:init_return_end]
        self.assertIn("cpu->gpr[0] == 0x8013F968u", init_return)
        self.assertIn("host_coop_finish_ship_board_binding(", init_return)
        self.assertIn("cpu->gpr[3] != 0u", init_return)
        self.assertIn("cpu->gpr[31]", init_return)

        entry_start = self.source.index(
            "if (hook_id == 37u && g_coop_enabled &&\n"
            "        (cpu->pc == 0x8013F8ACu || cpu->pc + 4u == 0x8013F8ACu))"
        )
        entry_end = self.source.index(
            "if (hook_id == 37u && g_coop_enabled &&\n"
            "        (cpu->pc + 4u == 0x8013F8E8u",
            entry_start,
        )
        entry_trace = self.source[entry_start:entry_end]
        self.assertIn('"[coop-boat-board] function-entry=%u', entry_trace)
        self.assertIn("coRPrm=0x%08X", entry_trace)
        self.assertIn("traceEnabled=%u localLink=0x%08X", entry_trace)
        self.assertIn("localMatch=%u", entry_trace)
        self.assertIn("joint4Valid=%u", entry_trace)
        self.assertIn("g_coop_test_player_position_applied", entry_trace)
        self.assertIn("host_coop_remote_ship_model_fields(", entry_trace)
        self.assertNotIn("mem_write", entry_trace)

        start = self.source.index(
            "if (hook_id == 37u && g_coop_enabled &&\n"
            "        (cpu->pc + 4u == 0x8013F8E8u"
        )
        end = self.source.index(
            "if (hook_id == 37u && g_coop_enabled && cpu->gpr[31] == 1u)",
            start,
        )
        trace = self.source[start:end]
        self.assertIn("cpu->pc + 4u == 0x8013F938u", trace)
        self.assertIn("cpu->pc + 4u == 0x8013F95Cu", trace)
        self.assertIn("cpu->pc + 4u == 0x8013F968u", trace)
        self.assertIn("preInitCallR3", trace)
        for evidence in (
            "cpu->gpr[31]",
            "cpu->gpr[3]",
            "cpu->gpr[0]",
            "cpu->fpr[2]",
            "cpu->fpr[1]",
            "cpu->cr",
            "BLUEWAKE_GUEST_SHIP_ACTOR",
            "g_coop_local_ship_actor",
            "profileBranchTaken",
            "heightPass",
            "radiusPass",
            "preInitCallR3",
            "(cpu->cr & 0x40000000u) == 0u",
            "(cpu->cr & 0x80000000u) == 0u",
        ):
            self.assertIn(evidence, trace)
        self.assertIn(
            "binding->action_ship_flag_overridden = true;", trace
        )
        self.assertIn("binding->hit_ship == current_ship", trace)
        self.assertIn("binding->owner_player !=", trace)
        self.assertIn("mem_write32(cpu, binding->hit_ship + 0x280u,", trace)
        self.assertIn("SHIP_BOARD_TRACE_MAX_ATTEMPTS = 16u", trace)
        self.assertIn("reported_attempts < SHIP_BOARD_TRACE_MAX_ATTEMPTS", trace)
        self.assertIn("++reported_attempts", trace)
        self.assertIn("memset(&attempt, 0, sizeof(attempt))", trace)
        self.assertIn("attempt.sequence = reported_attempts", trace)
        self.assertNotIn("attempt.reported", trace)
        # Every phase includes the same attempt sequence, so interleaved or
        # superseded attempts cannot be mistaken for one another in logs.
        for phase in ("collision", "height", "horizontal", "jumpRideInit"):
            self.assertIn(f'phase={phase}', trace)
        self.assertEqual(trace.count('"[coop-boat-board] attempt=%u phase='), 4)

    def test_remote_boat_collision_binds_only_authenticated_hit_snapshot(self):
        start = self.source.index(
            "if (hook_id == 37u && g_coop_enabled &&\n"
            "        cpu->pc + 4u == 0x8013F8E8u)"
        )
        end = self.source.index(
            "if (hook_id == 37u && g_coop_enabled &&\n"
            "        g_coop_ship_board_binding_attempt.active",
            start,
        )
        guard = self.source[start:end]
        for evidence in (
            "profile_is_ship",
            "owned_valid",
            "hit_valid",
            "hit_is_owned",
            "owned_valid && hit_valid && hit == owned",
            "hit_process == g_coop_local_ship_process_id",
            "host_coop_live_ship_snapshot(cpu, hit)",
            "hit_snapshot != NULL && enclosing_link_scope",
            "if (profile_is_ship && !hit_is_authorized)",
            "mem_write32(cpu, BLUEWAKE_GUEST_SHIP_ACTOR, hit)",
            "cpu->cr &= ~0x20000000u",
            "ignored unowned/unknown-boat boarding",
        ):
            self.assertIn(evidence, guard)

    def test_remote_boat_radius_exception_is_scoped_and_preserves_local_gate(self):
        start = self.source.index(
            'if (hook_id == 37u && g_coop_enabled &&\n'
            '        g_coop_ship_board_binding_attempt.active'
        )
        end = self.source.index(
            'if (hook_id == 37u && g_coop_enabled &&\n'
            '        (cpu->pc + 4u == 0x8013F8E8u',
            start,
        )
        gate = self.source[start:end]
        for evidence in (
            'cpu->pc + 4u == 0x8013F95Cu',
            'board_attempt->owner_player !=',
            '(u8)(board_attempt->player_slot + 1u)',
            '(cpu->cr & 0x80000000u) == 0u',
            '(cpu->cr & ~0xF0000000u) | 0x80000000u',
            'scoped remote collision passed local radius ',
            'gate player=%u owner=%u link=0x%08X ship=0x%08X ',
            'host_coop_finish_ship_board_binding(\n'
            '                cpu, cpu->gpr[31], false, "radius-rejected")',
        ):
            self.assertIn(evidence, gate)

    def test_boarding_diagnostic_records_link_facing(self):
        start = self.source.index(
            "static void host_coop_trace_ship_boarding("
        )
        end = self.source.index(
            "// cCcD_ObjHitInf::mObjCo", start
        )
        trace = self.source[start:end]
        self.assertIn("player + 0x20Eu", trace)
        self.assertIn('"linkYaw=%d "', trace)
        self.assertGreaterEqual(trace.count("(int)link_shape_yaw"), 2)

    def test_simulator_captures_local_ship_before_authoritative_snapshot(self):
        execute = self.source.index('if (hook_id == 30u) {')
        capture = self.source.index(
            'host_coop_capture_local_ship_actor(cpu);', execute
        )
        restore = self.source.index(
            'host_coop_restore_local_ship_actor(cpu);', execute
        )
        snapshot = self.source.index(
            'BlueWakeCoopActorSnapshot snapshot;', execute
        )
        self.assertLess(capture, restore)
        self.assertLess(capture, snapshot)

    def test_stage_global_boat_is_limited_to_players_at_open_sea(self):
        start = self.source.index(
            'static bool host_coop_actor_relevant_to_players(')
        end = self.source.index(
            'static void host_coop_simulator_record_actor_deletion(', start)
        relevance = self.source[start:end]
        self.assertIn('actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE',
                      relevance)
        self.assertIn('memcmp(actor->stage_name, "sea", sizeof("sea")) != 0',
                      relevance)
        self.assertIn('const BlueWakeCoopTransform* local_player =', relevance)
        self.assertIn('bluewake_coop_actor_snapshot_in_play_space(\n'
                      '            actor, local_player)', relevance)
        protocol = (ROOT / 'runtime' / 'host' / 'src' /
                    'coop_protocol.c').read_text(encoding='utf-8')
        start = protocol.index(
            'bool bluewake_coop_actor_snapshot_in_play_space(')
        end = protocol.index(
            'bool bluewake_coop_transforms_share_stage(', start)
        ship_routing = protocol[start:end]
        self.assertIn('!bluewake_coop_transform_is_at_sea(scene)',
                      ship_routing)

    def test_ship_snapshot_cannot_use_generic_same_room_relevance_on_land(self):
        start = self.source.index(
            "// A player publisher owns a complete independent game scene."
        )
        end = self.source.index(
            "const bool player_published_placed_door =", start
        )
        capture = self.source[start:end]
        self.assertIn(
            "const bool ship_snapshot_in_local_sea =", capture
        )
        self.assertIn(
            "bluewake_coop_transform_is_at_sea(&local_scene)", capture
        )
        self.assertIn(
            "snapshot.profile_name == BLUEWAKE_COOP_SHIP_PROFILE\n"
            "                        ? ship_snapshot_in_local_sea",
            capture,
        )
        self.assertIn(
            ": host_coop_actor_snapshot_matches_local_room(", capture
        )

    def test_simulator_refreshes_verified_singleton_boat_before_publish(self):
        start = self.source.index('g_coop_simulator_actor_revision =')
        end = self.source.index('bluewake_coop_simulator_publish_actors(', start)
        publish = self.source[start:end]
        self.assertIn('host_coop_capture_local_ship_actor(cpu);', publish)
        self.assertIn('host_coop_simulator_refresh_owned_ship_snapshot(cpu);',
                      publish)

        helper_start = self.source.index(
            'static void host_coop_simulator_refresh_owned_ship_snapshot(CPUState* cpu) {')
        helper_end = self.source.index(
            'static void host_coop_restore_local_ship_actor(', helper_start)
        helper = self.source[helper_start:helper_end]
        self.assertIn('mem_read32(cpu, actor + 4u) != g_coop_local_ship_process_id',
                      helper)
        self.assertIn('host_coop_simulator_ship_is_known_remote(actor)', helper)
        self.assertIn('snapshot.owner_player = (uint8_t)(owner_slot + 1u)',
                      helper)
        self.assertIn('snapshot.actor_id = bluewake_coop_runtime_actor_instance_id(',
                      helper)
        self.assertIn('bluewake_coop_actor_snapshot_valid(&snapshot)', helper)
        self.assertIn('publish this', helper)
        self.assertIn('stage-global snapshot', helper)
        self.assertNotIn('host_coop_actor_relevant_to_players(&snapshot)', helper)
        self.assertNotIn('snapshot-irrelevant', helper)

    def test_boat_and_player_scene_names_are_canonicalized_before_sync(self):
        normalize_start = self.source.index(
            'static void host_coop_normalize_stage_name(')
        normalize_end = self.source.index(
            'static BlueWakeCoopTransform host_coop_transform(',
            normalize_start)
        normalize = self.source[normalize_start:normalize_end]
        self.assertIn('if (terminated)', normalize)
        self.assertIn('stage_name[i] = 0u;', normalize)

        transform_start = self.source.index(
            'static BlueWakeCoopTransform host_coop_transform(')
        transform_end = self.source.index(
            'static void host_coop_trace_simulator_ship_source(',
            transform_start)
        transform = self.source[transform_start:transform_end]
        self.assertIn('host_coop_normalize_stage_name(transform.stage_name);',
                      transform)

        ship_start = self.source.index(
            'static void host_coop_simulator_refresh_owned_ship_snapshot(')
        ship_end = self.source.index(
            'static void host_coop_restore_local_ship_actor(', ship_start)
        ship = self.source[ship_start:ship_end]
        self.assertIn('host_coop_normalize_stage_name(snapshot.stage_name);',
                      ship)

    def test_simulator_only_assigns_owner_to_exact_local_ship_process(self):
        start = self.source.index(
            'if (snapshot.profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&\n'
            '                    bluewake_coop_ship_actor_matches_local_process('
        )
        end = self.source.index(
            'const bool snapshot_valid =', start
        )
        owner_assignment = self.source[start:end]
        self.assertIn("bluewake_coop_ship_actor_matches_local_process(",
                      owner_assignment)
        self.assertIn("g_coop_local_ship_actor", owner_assignment)
        self.assertIn("g_coop_local_ship_process_id", owner_assignment)
        self.assertIn("actor_publisher_owner_slot", owner_assignment)
        publisher_slot_start = self.source.index(
            "const uint8_t actor_publisher_owner_slot ="
        )
        publisher_slot_end = self.source.index(";", publisher_slot_start)
        publisher_slot = self.source[publisher_slot_start:publisher_slot_end]
        self.assertIn("g_coop_simulator_mode ? g_coop_simulator_follow_slot",
                      publisher_slot)
        self.assertIn("bluewake_coop_client_slot()", publisher_slot)
        self.assertNotIn("bluewake_coop_simulator_follow_slot(",
                         owner_assignment)
        self.assertIn("snapshot.owner_player = (uint8_t)(owner_slot + 1u)",
                      owner_assignment)

    def test_simulator_boat_identity_does_not_follow_disconnect_fallback(self):
        start = self.source.index(
            'if (snapshot.profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&\n'
            '                    bluewake_coop_ship_actor_matches_local_process('
        )
        end = self.source.index(
            'const bool snapshot_valid =', start
        )
        owner_assignment = self.source[start:end]
        self.assertIn("The simulator shard owns one stable player identity",
                      owner_assignment)
        self.assertIn("const uint8_t owner_slot =\n"
                      "                        actor_publisher_owner_slot;",
                      owner_assignment)
        self.assertNotIn("bluewake_coop_simulator_follow_slot(",
                         owner_assignment)

    def test_remote_ship_snapshot_cannot_overwrite_the_local_ship_process(self):
        start = self.source.index(
            "const bool snapshot_says_local_ship =\n"
            "            bluewake_coop_ship_snapshot_is_locally_owned(")
        end = self.source.index(
            "if (authoritative_actor != NULL && !locally_owned_ship &&",
            start,
        )
        ownership = self.source[start:end]
        self.assertIn("g_coop_simulator_mode &&", ownership)
        self.assertIn("host_coop_is_ship_actor(cpu, actor)", ownership)
        self.assertIn("bluewake_coop_ship_actor_matches_local_process(",
                      ownership)
        self.assertIn("snapshot_says_local_ship ||", ownership)
        self.assertIn('"[coop-boat] reject remote identity on local ship "',
                      ownership)

    def test_remote_ship_snapshot_cannot_overwrite_the_local_ship_process(self):
        start = self.source.index(
            "const bool snapshot_says_local_ship =\n"
            "            bluewake_coop_ship_snapshot_is_locally_owned(")
        end = self.source.index(
            "if (authoritative_actor != NULL && !locally_owned_ship &&",
            start,
        )
        ownership = self.source[start:end]
        self.assertIn("g_coop_simulator_mode &&", ownership)
        self.assertIn("host_coop_is_ship_actor(cpu, actor)", ownership)
        self.assertIn("bluewake_coop_ship_actor_matches_local_process(",
                      ownership)
        self.assertIn("snapshot_says_local_ship ||", ownership)
        self.assertIn('"[coop-boat] reject remote identity on local ship "',
                      ownership)

    def test_simulator_local_ship_identity_uses_only_its_owner_snapshot(self):
        identity = self.source.split(
            "static uint64_t host_coop_runtime_actor_identity(", 1)[1].split(
                "static ", 1)[0]
        local_ship = identity.split(
            "bluewake_coop_ship_actor_matches_local_process(", 1)[1].split(
                "observed = parent_actor_id == 0u", 1)[0]
        self.assertIn("bluewake_coop_actor_index_find_owned_ship(",
                      local_ship)
        self.assertIn("identity_owner_slot", local_ship)
        self.assertIn(
            "const uint8_t identity_owner_slot = g_coop_simulator_mode\n"
            "        ? g_coop_simulator_follow_slot : bluewake_coop_client_slot();",
            identity,
        )
        self.assertIn("local_slot + 1u", local_ship)
        self.assertIn("owned_ship->actor_id", local_ship)
        self.assertIn("BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE", local_ship)

    def test_authoritative_ship_identity_survives_mutable_signature_fields(self):
        helper = self.source.split(
            "static bool host_coop_runtime_bound_ship_identity_is_current(",
            1,
        )[1].split("static uint64_t host_coop_runtime_actor_identity(", 1)[0]
        self.assertIn("bluewake_coop_actor_parent_resolve_process(", helper)
        self.assertIn("mapped_guest_actor != actor_pointer", helper)
        self.assertIn("mapped_actor_id != identity->actor_id", helper)
        self.assertIn("bluewake_coop_actor_index_find_bound_ship(", helper)
        self.assertIn("identity->spawn_ordinal + 1u", helper)

        identity = self.source.split(
            "static uint64_t host_coop_runtime_actor_identity(", 1
        )[1].split("static ", 1)[0]
        stable_binding = identity.split(
            "identity->signature_id == signature_id ||", 1
        )[1].split(")) {", 1)[0]
        self.assertIn(
            "host_coop_runtime_bound_ship_identity_is_current(",
            stable_binding,
        )

    def test_boat_input_scope_pairs_actor_with_guest_return_stack(self):
        start = self.source.index(
            "static bool host_coop_begin_owned_ship_cpad("
        )
        end = self.source.index(
            "static void host_coop_capture_local_ship_actor(", start
        )
        scope = self.source[start:end]
        self.assertIn("actor, cpu->gpr[1]", scope)
        self.assertIn("bluewake_coop_actor_input_scope_pop(", scope)
        self.assertIn("actor, cpu->gpr[1], &outermost", scope)
        self.assertIn("if (!outermost)", scope)
        self.assertIn("return frame matched by stack", scope)
        self.assertIn("boat scope restored", scope)
        self.assertNotIn("g_coop_ship_cpad_scope_depth", scope)
        lifecycle = self.source.index(
            "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)"
        )
        cleanup = self.source.index(
            "host_coop_end_owned_ship_cpad(cpu, cpu->gpr[30]);", lifecycle
        )
        first_early_return = self.source.index(
            "if (hook_id == 31u && g_coop_guest_call_stage ==", lifecycle
        )
        self.assertLess(cleanup, first_early_return)

    def test_successful_tombstone_replace_and_append_are_both_logged(self):
        start = self.source.index(
            "static void host_coop_simulator_record_actor_deletion("
        )
        end = self.source.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_authoritative_actor(",
            start,
        )
        deletion = self.source[start:end]
        self.assertEqual(
            deletion.count("[coop-actor] published deletion tombstone"), 2
        )
        self.assertIn("g_coop_simulator_actors[i] = tombstone;", deletion)
        self.assertIn(
            "g_coop_simulator_actors[g_coop_simulator_actor_count++] = tombstone;",
            deletion,
        )

    def test_player_status0_is_isolated_across_link_actor_executes(self):
        begin_local = self.source.index(
            "static void host_coop_begin_local_player_status0("
        )
        begin_remote = self.source.index(
            "static void host_coop_begin_remote_player_status0(", begin_local
        )
        end_scope = self.source.index(
            "static void host_coop_end_link_player_status0(", begin_remote
        )
        lifecycle = self.source.index(
            "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)"
        )
        helpers = self.source[begin_local:end_scope]
        end_helper = self.source[end_scope:lifecycle]
        self.assertIn("g_coop_actor_player_status0[slot]", helpers)
        self.assertIn("mem_write32(cpu, BLUEWAKE_GUEST_PLAYER_STATUS0", helpers)
        self.assertIn("g_coop_actor_player_status0[slot] = 0u", helpers)
        self.assertIn("g_coop_remote_player_status0_before_execute", helpers)
        self.assertIn("g_coop_actor_player_status0[slot] =", end_helper)
        self.assertIn("g_coop_remote_player_status0_before_execute", end_helper)
        self.assertIn("g_coop_remote_player_status0_scoped = false", end_helper)

        local_entry = self.source.index(
            "g_coop_active_actor_slot = (u8)local_slot;", lifecycle
        )
        local_init = self.source.index(
            "host_coop_begin_local_player_status0(cpu, (u8)local_slot);",
            local_entry,
        )
        remote_init = self.source.index(
            "host_coop_begin_remote_player_status0(cpu, (u8)slot);",
            local_init,
        )
        return_scope = self.source.index(
            "host_coop_end_link_player_status0(cpu);", remote_init
        )
        self.assertLess(local_entry, local_init)
        self.assertLess(local_init, remote_init)
        self.assertLess(remote_init, return_scope)

    def test_simulator_scopes_link_ship_to_authorized_boat_owner(self):
        start = self.source.index(
            "static bool host_coop_begin_link_ship_binding_with_tracker("
        )
        end = self.source.index(
            "static HostCoopShipBindingEndResult host_coop_end_link_ship_binding(",
            start,
        )
        begin = self.source[start:end]
        for evidence in (
            "!g_coop_simulator_mode",
            "g_coop_frame.player_boat_owner[player_slot]",
            "candidate->owner_player != owner_player",
            "host_coop_runtime_actor_seen_recently(target_snapshot->actor_id)",
            "identity->actor_id != target_snapshot->actor_id",
            "host_coop_is_ship_actor(cpu, target_actor)",
            "bluewake_coop_ship_binding_begin(",
            "mem_write32(cpu, BLUEWAKE_GUEST_SHIP_ACTOR, target_actor)",
        ):
            self.assertIn(evidence, begin)

        lifecycle = self.source.index(
            "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)"
        )
        hook11 = self.source.index("if (hook_id == 11u) {", lifecycle)
        hook12 = self.source.index("} else if (hook_id == 12u) {", hook11)
        entry = self.source[hook11:hook12]
        returned = self.source[hook12:self.source.index(
            "const u32 remote_link =", hook12
        )]
        self.assertIn("host_coop_begin_link_ship_binding(cpu, actor, slot)", entry)
        self.assertIn("host_coop_end_link_ship_binding(", returned)
        self.assertIn("HOST_COOP_SHIP_BINDING_NONE", returned)

    def test_remote_boat_fixture_uses_retail_fall_instead_of_faking_a_ride(self):
        position_start = self.source.index(
            "static void host_coop_test_player_position(")
        position_end = self.source.index(
            "static bool host_coop_slot_in_local_room", position_start)
        position = self.source[position_start:position_end]
        self.assertIn("g_coop_test_player_fall_init_pending = true", position)
        self.assertIn("scheduled retail FALL setup", position)
        self.assertIn("Both the headless", position)
        self.assertIn("SWIM_MOVE", position)
        self.assertIn(
            "current_process == 0x89u || current_process == 0x90u)", position
        )
        self.assertNotIn("current_process == 0x27u", position)
        self.assertNotIn(
            "current_process == 0x27u && !hold_remote_boat_position",
            position,
        )
        self.assertIn("target_y + 160.0f", position)
        self.assertIn("g_coop_test_player_position_hold_until_retrace", position)
        self.assertIn("hold_remote_boat_position", position)
        self.assertIn("target_link_y", position)
        self.assertIn("target_y + 25.0f", position)
        self.assertIn("actor + 0x1E4u + axis * 4u", position)
        self.assertIn("body-matrix joint 4", position)
        control_wait = position.index(
            "host_coop_test_local_gameplay_ready(cpu, actor)")
        self.assertIn("before remote-boat fixture", position)
        self.assertLess(
            control_wait,
            position.index("g_coop_test_player_fall_init_pending = true"),
        )
        local_ready = self.source[
            self.source.index("static bool host_coop_test_local_gameplay_ready("):
            position_start
        ]
        for field in (
            "g_play_scene_reported",
            "host_coop_gameplay_stage(cpu, stage)",
            "const bool overlap_idle = host_coop_scene_overlap_idle(cpu)",
            "mem_read16(cpu, actor + 0x304u) == 0u",
            "mem_read32(cpu, actor + 0x314u) == 0u",
            "mem_read8(cpu, 0x803C9EA2u) == 0u",
        ):
            self.assertIn(field, local_ready)

        lifecycle = self.source.index(
            "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)")
        hook11 = self.source.index("if (hook_id == 11u) {", lifecycle)
        hook12 = self.source.index("} else if (hook_id == 12u) {", hook11)
        entry = self.source[hook11:hook12]
        self.assertIn("COOP_GUEST_PLAYER_FALL_INIT", entry)
        self.assertIn("COOP_GUEST_CALL_WAIT_TEST_SHIP_FALL_INIT", entry)
        self.assertIn("pending FALL dispatch actor=", entry)
        self.assertIn("waiting for guest-call stage", entry)
        self.assertIn("host_coop_guest_call8(", entry)
        self.assertIn("COOP_GUEST_ACTOR_EXECUTE_RETURN", entry)
        self.assertIn("previous_procedure", entry)
        self.assertIn("current_process == 0x27u || current_process == 0x89u", entry)
        self.assertIn("current_process == 0x90u", entry)
        self.assertNotIn("mem_write32(cpu, BLUEWAKE_GUEST_PLAYER_STATUS0", entry)

        self.assertIn('entered_fall ? "entered FALL"', self.source)
        self.assertIn("Continue through the ordinary Link execute-return cleanup",
                      self.source)
        self.assertIn("host_coop_end_link_player_status0(cpu)",
                      self.source[hook12:])

    def test_remote_boat_fixture_corrects_measured_root_offset_within_margin(self):
        position_start = self.source.index(
            "static void host_coop_test_player_position(")
        position_end = self.source.index(
            "static bool host_coop_slot_in_local_room", position_start)
        position = self.source[position_start:position_end]
        self.assertIn("COOP_TEST_BOARDING_AIM_MAX_CORRECTION = 200", position)
        self.assertIn("target_x - link_x", position)
        self.assertIn("target_z - link_z", position)
        self.assertIn("g_coop_test_remote_boat_aim_calibrated", position)
        self.assertIn("aim_x += g_coop_test_remote_boat_aim_correction[0]", position)
        self.assertIn("aim_z += g_coop_test_remote_boat_aim_correction[1]", position)
        self.assertIn("target_position[3] = {aim_x, target_link_y, aim_z}", position)
        self.assertIn("distance=%.1f gate=100 command=", position)
        self.assertIn("g_host_retrace_count + 60u", position)
        self.assertIn("g_coop_test_remote_boat_aim_calibrated = false", position)
        self.assertIn("COOP_TEST_BOARDING_AIM_MAX_CORRECTION", position)

    def test_remote_boat_aim_calibration_waits_for_fall_and_tracks_drift(self):
        position_start = self.source.index(
            "static void host_coop_test_player_position(")
        position_end = self.source.index(
            "static bool host_coop_slot_in_local_room", position_start)
        position = self.source[position_start:position_end]
        calibration_start = position.index(
            "// Do not finalize calibration during the initial placement.")
        calibration_end = position.index(
            "aim_x += g_coop_test_remote_boat_aim_correction[0]",
            calibration_start)
        calibration = position[calibration_start:calibration_end]

        # Initial placement may have zero offset before procFall drifts Link.
        # Therefore only FALL samples update the correction or mark it ready;
        # the correction is refreshed on each FALL pass, not frozen at zero.
        self.assertIn("current_procedure == 0x27u", calibration)
        self.assertLess(
            calibration.index("if (current_procedure == 0x27u)"),
            calibration.index(
                "g_coop_test_remote_boat_aim_calibrated = true"))
        self.assertIn("g_coop_test_remote_boat_aim_correction[0] = correction_x",
                      calibration)
        self.assertIn("g_coop_test_remote_boat_aim_correction[1] = correction_z",
                      calibration)
        self.assertIn("correction_length <= 500.0f", calibration)
        self.assertIn("waiting for Link near target before ", calibration)
        self.assertLess(
            calibration.index("if (correction_sample_valid)"),
            calibration.index(
                "g_coop_test_remote_boat_aim_correction[0] = correction_x"))
        self.assertIn(
            "if (correction_sample_valid &&\n                    !g_coop_test_remote_boat_aim_calibrated)",
            calibration)
        self.assertLess(
            calibration.index("g_coop_test_remote_boat_aim_correction[0] = correction_x"),
            calibration.index("if (!g_coop_test_remote_boat_aim_calibrated)"))
        self.assertIn("calibration started in FALL", calibration)

    def test_fall_near_teammate_boat_enables_only_retail_boarding_gate(self):
        start = self.source.index(
            "static void host_coop_enable_remote_ship_fall_boarding(")
        end = self.source.index(
            "static bool host_coop_control_admitted(", start)
        helper = self.source[start:end]
        self.assertIn("if (procedure != 0x27u)", helper)
        self.assertIn("local_player + 0x3574u", helper)
        self.assertIn("ship->owner_player == (u8)(local_slot + 1u)", helper)
        self.assertIn("ship->profile_name != BLUEWAKE_COOP_SHIP_PROFILE",
                      helper)
        self.assertNotIn("ship->room !=", helper)
        self.assertIn("memcmp(ship->stage_name, stage, sizeof(stage)) != 0",
                      helper)
        self.assertIn("distance > 2500.0", helper)
        self.assertIn("checkJumpRideShip", helper)
        lifecycle = self.source.index(
            "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)")
        hook11 = self.source.index("if (hook_id == 11u) {", lifecycle)
        hook12 = self.source.index("} else if (hook_id == 12u) {", hook11)
        entry = self.source[hook11:hook12]
        self.assertGreater(
            entry.index("host_coop_enable_remote_ship_fall_boarding(cpu, actor)"),
            entry.index("host_coop_apply_authoritative_transform("),
        )

    def test_local_control_waits_for_synchronized_destination_room(self):
        start = self.source.index(
            "static bool host_coop_control_admitted(CPUState* cpu) {"
        )
        end = self.source.index("\nstatic ", start + 1)
        gate = self.source[start:end]
        self.assertIn(
            "host_coop_loaded_scene_matches(cpu, synchronized_local)", gate
        )
        self.assertIn("gameplay_stage && synchronized_scene_loaded &&", gate)
        self.assertIn("sync_scene_loaded=%u", gate)

    def test_remote_boarding_fall_gate_logs_bounded_suppression_reason(self):
        start = self.source.index(
            "static void host_coop_trace_remote_ship_fall_gate(")
        end = self.source.index(
            "static bool host_coop_control_admitted(", start)
        gate = self.source[start:end]
        for reason in (
            '"procedure-not-FALL"',
            '"retail-fall-gate-enabled-near-remote-boat"',
            '"retail-fall-gate-enabled-outside-2500-unit-radius"',
            '"retail-fall-gate-enabled-no-remote-ship"',
            '"not-at-sea"',
            '"outside-2500-unit-radius"',
            '"no-remote-ship-snapshot-same-stage"',
        ):
            self.assertIn(reason, gate)
        self.assertIn("reports >= 32u", gate)
        self.assertIn("g_host_retrace_count + 120u", gate)
        self.assertIn("fixtureTargetOwner=%u boatOwner=%u", gate)

    def test_simulator_spawns_remote_link_without_owner_transform_activation(self):
        start = self.source.index(
            "static u32 host_coop_start_remote_actor(CPUState* cpu, u32 return_pc)"
        )
        end = self.source.index(
            "static bool host_coop_is_player_actor(", start
        )
        spawn = self.source[start:end]
        self.assertIn("const bool simulator_spawn_ready = g_coop_simulator_mode &&", spawn)
        self.assertIn(
            "host_coop_simulator_owner_input_admitted(\n"
            "            cpu, mem_read32(cpu, BLUEWAKE_GUEST_PLAYER),\n"
            "            local_gameplay_slot)",
            spawn,
        )
        self.assertIn(
            "g_coop_simulator_mode ? simulator_spawn_ready\n"
            "                               : host_coop_control_admitted(cpu)",
            spawn,
        )
        self.assertIn(
            "!host_coop_player_spawn_scene_compatible(slot)", spawn
        )
        compatibility = self.source[
            self.source.index(
                "static bool host_coop_player_spawn_scene_compatible(u8 slot) {"
            ):self.source.index("static bool host_coop_expire_pending_actor(")
        ]
        self.assertIn("host_coop_slot_in_local_room(slot)", compatibility)
        self.assertNotIn("g_coop_simulator_mode", compatibility)
        local_play_space_start = self.source.index(
            "static bool host_coop_transforms_share_local_play_space("
        )
        local_play_space = self.source[
            local_play_space_start:self.source.index(
                "static bool host_coop_slot_in_local_room(",
                local_play_space_start,
            )
        ]
        self.assertIn(
            "bluewake_coop_transforms_share_play_space(first, second)",
            local_play_space,
        )

    def test_open_sea_room_id_difference_does_not_retire_remote_link(self):
        start = self.source.index(
            "static void host_coop_link_scene_update(CPUState* cpu, u32 local_player) {"
        )
        end = self.source.index("// procFall normally enables", start)
        scene_update = self.source[start:end]
        stale_room_guard = scene_update[
            scene_update.index("if (actor == 0u ||"):scene_update.index(
                "if (g_coop_actor_trace_enabled || g_coop_combat_trace_enabled)",
                scene_update.index("if (actor == 0u ||"),
            )
        ]
        self.assertIn("host_coop_slot_in_local_room(slot)", stale_room_guard)
        self.assertLess(
            stale_room_guard.index("host_coop_slot_in_local_room(slot)"),
            scene_update.index(
                "if (g_coop_actor_trace_enabled || g_coop_combat_trace_enabled)",
                scene_update.index("if (actor == 0u ||"),
            ),
        )

    def test_link_model_reload_preserves_remote_actor_registration(self):
        start = self.source.index(
            "if (g_coop_model_data != 0u && g_coop_model_data != model_data) {"
        )
        end = self.source.index("g_coop_model_data = model_data;", start)
        refresh = self.source[start:end]
        self.assertIn("memset(g_coop_remote_models, 0", refresh)
        self.assertIn("memset(g_coop_model_owner_last, 0", refresh)
        self.assertNotIn("memset(g_coop_remote_actor_ids", refresh)
        self.assertNotIn("memset(g_coop_remote_actor_pointers", refresh)
        self.assertNotIn("g_coop_spawn_registration_pending = false", refresh)
        self.assertNotIn("g_coop_spawn_batch_active = false", refresh)

    def test_remote_actor_handles_are_cleared_on_stage_transition(self):
        start = self.source.index(
            "static void host_coop_link_scene_update(CPUState* cpu, u32 local_player) {"
        )
        end = self.source.index("// procFall normally enables", start)
        scene_update = self.source[start:end]
        stage_change = scene_update[
            scene_update.index("} else if (stage_changed) {"):scene_update.index(
                "} else if (room_changed) {"
            )
        ]
        self.assertIn("memset(g_coop_remote_actor_ids, 0", stage_change)
        self.assertIn("memset(g_coop_remote_actor_pointers, 0", stage_change)

    def test_link_execute_return_matches_verified_gzle01_stack_frame_delta(self):
        start = self.source.index(
            "static HostCoopShipBindingEndResult host_coop_end_link_ship_binding("
        )
        end = self.source.index(
            "static void host_coop_finish_ship_board_binding(", start
        )
        finish = self.source[start:end]
        self.assertIn("const u32 entry_stack_pointer = cpu->gpr[1] + 16u", finish)
        self.assertIn("scope->player_slot !=", finish)
        self.assertIn("candidate_count == 1u", finish)
        self.assertIn("matched_stack_pointer = entry_stack_pointer", finish)
        self.assertIn("bluewake_coop_ship_binding_end(", finish)
        self.assertIn(
            "bluewake_coop_ship_binding_force_unwind(\n"
            "            &g_coop_ship_binding_tracker, link_actor,\n"
            "            matched_stack_pointer,",
            finish,
        )

    def test_teammate_boarding_requires_live_owner_snapshot_and_promotes_on_success(self):
        guard_start = self.source.index(
            "if (hook_id == 37u && g_coop_enabled &&\n"
            "        cpu->pc + 4u == 0x8013F8E8u)"
        )
        guard_end = self.source.index(
            "if (hook_id == 37u && g_coop_enabled &&\n"
            "        (cpu->pc + 4u ==",
            guard_start,
        )
        guard = self.source[guard_start:guard_end]
        for evidence in (
            "host_coop_live_ship_snapshot(cpu, hit)",
            "enclosing_link_scope",
            "scope->player_slot ==",
            "bluewake_coop_ship_binding_begin(",
            "mem_write32(cpu, BLUEWAKE_GUEST_SHIP_ACTOR, hit)",
            "if (profile_is_ship && !hit_is_authorized)",
            "cpu->cr &= ~0x20000000u",
        ):
            self.assertIn(evidence, guard)

        finish_start = self.source.index(
            "static void host_coop_finish_ship_board_binding("
        )
        finish_end = self.source.index(
            "// Event-bit IDs use the high byte", finish_start
        )
        finish = self.source[finish_start:finish_end]
        self.assertIn("native_boarding_succeeded", finish)
        self.assertIn("bluewake_coop_ship_binding_promote_to_parent(", finish)
        self.assertIn("g_coop_simulator_boat_owner_override = attempt->owner_player", finish)
        self.assertIn("g_coop_local_boat_owner_override = attempt->owner_player", finish)
        exception = self.source.index("if (cpu->exception != 0u) {", finish_end)
        exception_scope = self.source[exception:exception + 7000]
        self.assertIn("host_coop_end_link_ship_binding(", exception_scope)
        self.assertIn("exception_ship_binding == HOST_COOP_SHIP_BINDING_NONE", exception_scope)

    def test_confirmed_boarding_survives_ship_jump_ride_transition(self):
        self.assertIn(
            "#define COOP_GUEST_PLAYER_PROC_SHIP_READY 0x86u",
            self.source,
        )
        self.assertIn(
            "#define COOP_GUEST_PLAYER_PROC_SHIP_CRANE 0x8Fu", self.source
        )
        self.assertNotIn("COOP_GUEST_PLAYER_PROC_SHIP_RIDE 0xAAu", self.source)
        ride_process_start = self.source.index(
            "static bool host_coop_player_ship_riding_process("
        )
        ride_process_end = self.source.index(
            "static bool host_coop_ship_board_claim_transition(",
            ride_process_start,
        )
        ride_process = self.source[ride_process_start:ride_process_end]
        self.assertIn("process >= COOP_GUEST_PLAYER_PROC_SHIP_READY", ride_process)
        self.assertIn("process <= COOP_GUEST_PLAYER_PROC_SHIP_CRANE", ride_process)
        self.assertIn("0x90 is GET_OFF", ride_process)
        transition_start = self.source.index(
            "static bool host_coop_ship_board_claim_transition("
        )
        transition_end = self.source.index(
            "static bool host_coop_ship_board_claim_pending(", transition_start
        )
        transition = self.source[transition_start:transition_end]
        self.assertIn("host_coop_player_ship_riding_process(process)", transition)
        self.assertNotIn("pending_until_retrace", transition)
        self.assertIn("followed_remote_boarding", self.source)
        self.assertIn("remote_boarding_transition", self.source)
        self.assertIn("COOP_SHIP_BOARD_CLAIM_GRACE_RETRACES 600u", self.source)
        self.assertIn("host_coop_ship_board_claim_transition(", self.source)
        self.assertIn("g_coop_simulator_boat_owner_pending_until", self.source)
        self.assertIn("g_coop_local_boat_owner_pending_until", self.source)
        self.assertIn("g_host_retrace_count <= pending_until_retrace", self.source)
        self.assertIn("returning_client_board_handoff_gap", self.source)
        self.assertIn(
            "host_coop_ship_board_claim_pending(\n"
            "                    g_coop_local_boat_owner_pending_until)",
            self.source,
        )
        self.assertIn("followed_claim_pending", self.source)
        self.assertIn(
            "!returning_link_riding && !returning_remote_boarding", self.source
        )
        self.assertIn("host_coop_player_ship_riding_process(followed_process)", self.source)
        binding_start = self.source.index(
            "static bool host_coop_begin_link_ship_binding_with_tracker("
        )
        binding_end = self.source.index(
            "static HostCoopShipBindingEndResult host_coop_end_link_ship_binding(",
            binding_start,
        )
        binding = self.source[binding_start:binding_end]
        confirmed_owner = binding.index("local_override != 0u")
        stale_server_owner = binding.index(
            "link_riding && reported_owner != 0u"
        )
        self.assertLess(confirmed_owner, stale_server_owner)

    def test_remote_rider_owner_report_validates_remote_ship_not_local_pointer(self):
        helper_start = self.source.index(
            "static bool host_coop_simulator_owner_has_live_ship(\n"
            "    CPUState* cpu, u8 owner_player) {"
        )
        helper_end = self.source.index(
            "static void host_coop_capture_local_ship_actor(", helper_start
        )
        helper = self.source[helper_start:helper_end]
        for evidence in (
            "g_coop_frame.connected_player_mask",
            "actor->owner_player != owner_player",
            "actor->profile_name != BLUEWAKE_COOP_SHIP_PROFILE",
            "memcmp(actor->stage_name, stage, sizeof(stage)) != 0",
            "if (match != NULL)",
        ):
            self.assertIn(evidence, helper)
        self.assertNotIn("actor->room", helper)
        self.assertNotIn("g_coop_local_player + 0x20Au", helper)

        start = self.source.index("uint8_t boat_owner_player = 0u;")
        end = self.source.index(
            "bluewake_coop_simulator_publish_boat_owner(boat_owner_player)",
            start,
        )
        report = self.source[start:end]
        self.assertIn("confirmed_owner == (u8)(followed_slot + 1u)", report)
        self.assertIn("if (local_ship_valid)", report)
        self.assertIn("host_coop_simulator_owner_has_live_ship(", report)
        self.assertIn("followed_claim_pending", report)
        self.assertIn("followed_ship_ride_process ||", report)
        self.assertIn("host_coop_player_ship_riding_process(followed_process)", report)
        self.assertIn("followed_board_handoff_gap ||", report)
        self.assertIn("followed_process == 0u", report)
        self.assertIn("FALL state still releases the shared boat assignment", report)
        self.assertIn("boat_owner_player = confirmed_owner;", report)
        self.assertIn("[coop-boat-owner-report]", report)

    def test_remote_boat_control_traces_relayed_driver_input(self):
        start = self.source.index("static bool host_coop_begin_owned_ship_cpad(")
        end = self.source.index("static void host_coop_end_owned_ship_cpad(", start)
        control = self.source[start:end]
        end_start = end
        end_end = self.source.index(
            "static void host_coop_abort_owned_ship_cpad(", end_start + 1
        )
        control_end = self.source[end_start:end_end]
        self.assertIn("g_coop_frame.players[driver_slot]", control)
        self.assertIn("[coop-boat-control-state]", control)
        self.assertIn("[coop-boat-driver-input]", control)
        self.assertIn("last_driver_stick_y[owner_slot]", control)
        self.assertIn("ship_control_scope_reports[report_owner][report_driver]",
                      control_end)
        self.assertIn("ship_control_scope_reports[report_owner][report_driver] < 8u",
                      control_end)
        self.assertIn("[coop-boat-driver-actor-rejected]", control)
        self.assertIn("driver_actor_identity_valid", control)

    def test_remote_boat_talk_input_routes_rider_buttons_to_retail_message_poll(self):
        helper_start = self.source.index(
            "static const BlueWakeCoopInput* host_coop_ship_talk_input("
        )
        helper_end = self.source.index(
            "static void host_coop_combat_trace_pad_input(", helper_start
        )
        helper = self.source[helper_start:helper_end]
        for evidence in (
            "default_input == NULL",
            "channel != 0u",
            "COOP_GUEST_SHIP_MODE_TALK",
            "g_coop_local_ship_process_id",
            "g_coop_frame.player_boat_driver[owner_slot]",
            "g_coop_frame.player_boat_owner[driver_slot]",
            "g_coop_frame.connected_player_mask",
            "COOP_GUEST_PLAYER_SHIP_RIDE_STATUS",
            "defaultButtons=0x%04X riderButtons=0x%04X",
            "msgStatus=%u activeEvent=%u",
            "BLUEWAKE_GUEST_MESG_STATUS",
            "0x803C9EB8u",
            "route=rider",
            "return rider_input;",
        ):
            self.assertIn(evidence, helper)

        transfer_start = self.source.index(
            "static void host_si_complete_pad_transfer(CPUState* cpu, u32 control)"
        )
        transfer_end = self.source.index(
            "static bool g_input_log_enabled", transfer_start
        )
        transfer = self.source[transfer_start:transfer_end]
        poll_start = self.source.index(
            "static void host_si_latch_pad_poll(CPUState* cpu)"
        )
        poll_end = self.source.index(
            "static void host_mmio_write(", poll_start
        )
        poll = self.source[poll_start:poll_end]
        self.assertIn("host_coop_ship_talk_input(cpu, channel, local_input)", transfer)
        self.assertIn("host_coop_ship_talk_input(cpu, channel, local_input)", poll)
        self.assertIn("host_coop_pad(local_input)", transfer)
        self.assertIn("host_coop_pad(local_input)", poll)
        self.assertIn("host_si_complete_pad_transfer(ctx, (u32)value)", self.source)


    def test_simulator_retains_owner_boat_identity_when_retail_rewrites_home(self):
        start = self.source.index("bool retained_owner_ship_identity = false;")
        end = self.source.index("const bool snapshot_valid =", start)
        recovery = self.source[start:end]
        for evidence in (
            "(g_coop_simulator_mode ||\n"
            "                     g_coop_player_actor_publishing) &&\n"
            "                    !runtime_birth_pending",
            "entry->guest_actor != actor",
            "previous->owner_player !=\n"
            "                                (uint8_t)(actor_publisher_owner_slot + 1u)",
            "previous->stage_name",
            "snapshot.actor_id = previous->actor_id",
            "retained_owner_ship_identity = true",
            "if (!retained_owner_ship_identity)",
        ):
            self.assertIn(evidence, recovery)
        self.assertNotIn("unowned_ship_count", recovery)
        self.assertNotIn('"claimed native Red Lions "', recovery)
        self.assertGreaterEqual(
            self.source.count(
                "(snapshot.ship_target_speed_bits & 0x7F800000u) =="
            ),
            2,
        )

    def test_test_fixture_retries_native_fall_only_after_target_ship_collision(self):
        start = self.source.index(
            "static void host_coop_test_retry_fall_on_remote_ship_hit("
        )
        end = self.source.index(
            "static void host_coop_enable_remote_ship_fall_boarding(", start
        )
        retry = self.source[start:end]
        for evidence in (
            "g_coop_test_player_near_ship_owner",
            "g_coop_test_player_position_applied",
            "g_coop_guest_call_stage != COOP_GUEST_CALL_IDLE",
            "retries >= 2u",
            "procedure != 0x04u",
            "(co_flags & 1u) == 0u",
            "host_coop_live_ship_snapshot(cpu, hit_ship)",
            "snapshot->owner_player != requested_owner",
            "g_coop_test_player_fall_init_pending = true",
        ):
            self.assertIn(evidence, retry)
        self.assertNotIn("COOP_GUEST_PLAYER_SHIP_RIDE_STATUS", retry)
        self.assertNotIn("mem_write32(cpu, local_player", retry)

        snapshot_start = self.source.index(
            "static const BlueWakeCoopActorSnapshot* host_coop_live_ship_snapshot(\n"
            "    CPUState* cpu, u32 ship_actor) {"
        )
        snapshot_end = self.source.index(
            "// Refresh and register the initialized Red Lions cylinders",
            snapshot_start,
        )
        snapshot = self.source[snapshot_start:snapshot_end]
        self.assertIn("g_coop_test_player_near_ship_owner != 0u", snapshot)
        self.assertIn(
            "(!g_coop_frame.simulator_active && !test_fixture_targeted)",
            snapshot,
        )
        self.assertIn(
            "memcmp(snapshot->stage_name, stage, sizeof(stage)) == 0",
            snapshot,
        )
        self.assertNotIn("snapshot->room !=", snapshot)

    def test_link_riding_joint_callback_binds_assigned_boat_only_for_callback(self):
        self.assertIn("hook 0x80103494 coop_render before 75", self.options)
        self.assertIn("hook 0x80103A84 coop_render before 76", self.options)
        self.assertIn("hook 0x801036F8 coop_render before 77", self.options)
        self.assertIn("hook 0x80103708 coop_render before 78", self.options)
        self.assertIn("hook 0x80103720 coop_render before 79", self.options)
        dispatcher = GAME_OPTIONS_C.read_text(encoding="utf-8")
        self.assertIn("HOOK_COOP_LINK_JOINT_BEFORE = 75", dispatcher)
        self.assertIn("HOOK_COOP_LINK_JOINT_BEFORE_RETURN = 76", dispatcher)
        self.assertIn("HOOK_COOP_LINK_ARM_SHIP_CREATE_GUARD = 77", dispatcher)
        self.assertIn("HOOK_COOP_LINK_ARM_SHIP_MODE_GUARD = 78", dispatcher)
        self.assertIn("HOOK_COOP_LINK_ARM_ANGLE_APPLIED = 79", dispatcher)
        self.assertIn("case HOOK_COOP_LINK_JOINT_BEFORE:", dispatcher)
        self.assertIn(
            "case HOOK_COOP_LINK_JOINT_BEFORE_RETURN:", dispatcher
        )

        lifecycle_start = self.source.index(
            "static u32 host_coop_lifecycle(CPUState* cpu, u32 hook_id)"
        )
        lifecycle_end = self.source.index(
            "if (hook_id == 74u", lifecycle_start
        )
        joint_scope = self.source[lifecycle_start:lifecycle_end]
        self.assertIn("if (hook_id == 75u && g_coop_enabled", joint_scope)
        self.assertIn("cpu->gpr[3] == g_coop_local_player", joint_scope)
        self.assertIn("host_coop_local_gameplay_slot()", joint_scope)
        self.assertIn("host_coop_begin_link_ship_binding(", joint_scope)
        self.assertIn("host_coop_player_ship_riding_process(", joint_scope)
        self.assertIn(
            "status | COOP_GUEST_PLAYER_SHIP_RIDE_STATUS", joint_scope
        )
        self.assertIn(
            "arm_status_scope_saved_value", joint_scope
        )
        self.assertIn(
            "[coop-boat-joint-transform] phase=before", joint_scope
        )
        self.assertIn("joint_number <= 12u", joint_scope)
        self.assertIn(
            "static HostCoopJointTransformTrace joint_transform_trace[13]",
            joint_scope,
        )
        self.assertIn("joint_transform_trace[joint_number].pending", joint_scope)
        self.assertIn("trace->next_retrace = g_host_retrace_count + 30u", joint_scope)
        self.assertIn("trace->pending = true", joint_scope)
        self.assertIn("trace->pending = false", joint_scope)
        self.assertIn("for (u32 joint = 10u; joint <= 12u; ++joint)", joint_scope)
        self.assertIn(
            "[coop-boat-arm-guard] phase=%s retrace=", self.source
        )
        self.assertIn('"angle-applied"', self.source)
        self.assertIn("trace->old_flag", joint_scope)
        self.assertIn("if (hook_id == 76u && g_coop_enabled", joint_scope)
        self.assertIn(
            "host_coop_end_link_ship_binding(cpu, link, false)", joint_scope
        )
        self.assertIn("!binding_started && slot < BLUEWAKE_COOP_PLAYERS", joint_scope)
        self.assertIn("assigned_owner != (u8)(slot + 1u)", joint_scope)
        self.assertIn(
            "status &\n                                ~COOP_GUEST_PLAYER_SHIP_RIDE_STATUS",
            joint_scope,
        )
        self.assertIn("arm_status_scope_saved_value = status", joint_scope)
        return_start = joint_scope.index(
            "if (hook_id == 76u && g_coop_enabled"
        )
        return_scope = joint_scope[return_start:]
        self.assertIn(
            "mem_write32(cpu, BLUEWAKE_GUEST_PLAYER_STATUS0,\n"
            "                        arm_status_scope_saved_value)",
            return_scope,
        )

if __name__ == "__main__":
    unittest.main()
