"""Regression checks for the enemy-only HP snapshot apply path in main.c."""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
MAIN_C = ROOT / "runtime" / "host" / "src" / "main.c"
PROTOCOL_C = ROOT / "runtime" / "host" / "src" / "coop_protocol.c"
ENEMY_DEATH_C = ROOT / "runtime" / "host" / "src" / "coop_enemy_death.c"


def c_block(source: str, opening_brace: int) -> str:
    depth = 0
    for index in range(opening_brace, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening_brace + 1 : index]
    raise AssertionError("unterminated C block")


class EnemySnapshotTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = MAIN_C.read_text(encoding="utf-8")
        cls.protocol_source = PROTOCOL_C.read_text(encoding="utf-8")

    def test_supported_enemy_profiles_share_one_authoritative_allowlist(self):
        start = self.protocol_source.index(
            "bool bluewake_coop_actor_profile_has_shared_enemy_state("
        )
        opening = self.protocol_source.index("{", start)
        body = c_block(self.protocol_source, opening)
        profiles = set(
            re.findall(
                r"profile_name == (BLUEWAKE_COOP_\w+_PROFILE|0x[0-9A-Fa-f]+u)",
                body,
            )
        )
        self.assertEqual(
            profiles,
            {
                "BLUEWAKE_COOP_BOKOBLIN_PROFILE",
                "BLUEWAKE_COOP_KARGAROC_PROFILE",
                "BLUEWAKE_COOP_BOKO_BABA_PROFILE",
                "BLUEWAKE_COOP_PEAHAT_PROFILE",
                "BLUEWAKE_COOP_MOBLIN_PROFILE",
                "BLUEWAKE_COOP_STALFOS_PROFILE",
                "BLUEWAKE_COOP_CHUCHU_PROFILE",
                "BLUEWAKE_COOP_KEESE_PROFILE",
                "BLUEWAKE_COOP_DARKNUT_PROFILE",
                "BLUEWAKE_COOP_ARMOS_PROFILE",
                "BLUEWAKE_COOP_WIZZROBE_PROFILE",
                "BLUEWAKE_COOP_PIG_PROFILE",
                "BLUEWAKE_COOP_MORTH_PROFILE",
                "BLUEWAKE_COOP_REDEAD_PROFILE",
                "BLUEWAKE_COOP_MAGTAIL_PROFILE",
                "BLUEWAKE_COOP_GYORG_PROFILE",
                "BLUEWAKE_COOP_MOLGERA_PROFILE",
            },
        )
        self.assertIn("#define BLUEWAKE_COOP_CHUCHU_PROFILE 0x00CFu",
                      (ROOT / "runtime" / "host" / "src" / "coop_protocol.h").read_text(encoding="utf-8"))
        self.assertIn("#define BLUEWAKE_COOP_KARGAROC_PROFILE 0x00B6u",
                      (ROOT / "runtime" / "host" / "src" / "coop_protocol.h").read_text(encoding="utf-8"))
        self.assertIn("#define BLUEWAKE_COOP_BOKO_BABA_PROFILE 0x00D7u",
                      (ROOT / "runtime" / "host" / "src" / "coop_protocol.h").read_text(encoding="utf-8"))
        self.assertIn("#define BLUEWAKE_COOP_PEAHAT_PROFILE 0x00D2u",
                      (ROOT / "runtime" / "host" / "src" / "coop_protocol.h").read_text(encoding="utf-8"))
        self.assertIn("#define BLUEWAKE_COOP_KEESE_PROFILE 0x00D8u",
                      (ROOT / "runtime" / "host" / "src" / "coop_protocol.h").read_text(encoding="utf-8"))
        self.assertIn("#define BLUEWAKE_COOP_ARMOS_PROFILE 0x00CCu",
                      (ROOT / "runtime" / "host" / "src" / "coop_protocol.h").read_text(encoding="utf-8"))
        self.assertIn("#define BLUEWAKE_COOP_WIZZROBE_PROFILE 0x00D1u",
                      (ROOT / "runtime" / "host" / "src" / "coop_protocol.h").read_text(encoding="utf-8"))
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.h").read_text(encoding="utf-8")
        self.assertIn("#define BLUEWAKE_COOP_MORTH_PROFILE 0x00CEu",
                      protocol)
        self.assertNotIn("BLUEWAKE_COOP_KAMOME_PROFILE", profiles)
        self.assertNotIn("BLUEWAKE_COOP_TBOX_PROFILE", profiles)
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.h").read_text(encoding="utf-8")
        self.assertIn("#define BLUEWAKE_COOP_GYORG_PROFILE 0x00E5u",
                      protocol)
        self.assertIn("#define BLUEWAKE_COOP_MOLGERA_PROFILE 0x00DAu",
                      protocol)

    def test_peahat_captures_and_applies_both_morf_frames(self):
        self.assertIn("BLUEWAKE_COOP_PEAHAT_PROFILE", self.source)
        self.assertIn("bluewake_coop_peahat_propeller_frame_read(",
                      self.source)
        self.assertIn("bluewake_coop_peahat_propeller_frame_write(",
                      self.source)
        animation = (ROOT / "runtime" / "host" / "src" /
                     "coop_actor_animation.c").read_text(encoding="utf-8")
        self.assertIn("ph_class::mpBodyMorf is at actor +0x2BC", animation)
        self.assertIn("const uint32_t morf_offset = 0x2B8u", animation)

    def test_magtail_profile_uses_common_enemy_health_layout(self):
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.h").read_text(encoding="utf-8")
        self.assertIn("#define BLUEWAKE_COOP_MAGTAIL_PROFILE 0x00D9u",
                      protocol)
        start = self.protocol_source.index(
            "bool bluewake_coop_actor_profile_has_shared_enemy_state("
        )
        body = c_block(self.protocol_source,
                       self.protocol_source.index("{", start))
        self.assertIn(
            "profile_name == BLUEWAKE_COOP_MAGTAIL_PROFILE", body
        )
        self.assertIn("actor + 0x284u", self.source)
        self.assertIn("actor + 0x285u", self.source)

    def test_stalfos_profile_uses_common_enemy_health_allowlist(self):
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.h").read_text(encoding="utf-8")
        self.assertIn("#define BLUEWAKE_COOP_STALFOS_PROFILE 0x00BFu",
                      protocol)
        start = self.protocol_source.index(
            "bool bluewake_coop_actor_profile_has_shared_enemy_state("
        )
        body = c_block(self.protocol_source,
                       self.protocol_source.index("{", start))
        self.assertIn("profile_name == BLUEWAKE_COOP_STALFOS_PROFILE", body)
        self.assertIn("actor + 0x284u", self.source)
        self.assertIn("actor + 0x285u", self.source)

    def test_stalfos_same_frame_delete_retains_health_for_switch_proof(self):
        delete_start = self.source.index(
            "static void host_coop_simulator_record_actor_deletion("
        )
        stalfos_start = self.source.index(
            "if (tombstone.profile_name == BLUEWAKE_COOP_STALFOS_PROFILE",
            delete_start,
        )
        stalfos_end = self.source.index(
            "// A native delete can arrive after the actor memory has already",
            stalfos_start,
        )
        capture = self.source[stalfos_start:stalfos_end]
        self.assertIn("tombstone.spawn_angles[2]", capture)
        self.assertIn("actor + 0x284u", capture)
        self.assertIn("actor + 0x285u", capture)
        self.assertIn("max_health > 0 && health == 0", capture)
        self.assertIn("tombstone.max_health = max_health", capture)
        self.assertIn("tombstone.health = 0", capture)
        self.assertIn(
            "host_coop_stalfos_switch_proof_apply(&tombstone)",
            self.source[stalfos_end:],
        )

    def test_morth_profile_is_gated_for_common_health_capture_and_apply(self):
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.h").read_text(encoding="utf-8")
        self.assertIn(
            "#define BLUEWAKE_COOP_MORTH_PROFILE 0x00CEu", protocol
        )
        gate_start = self.protocol_source.index(
            "bool bluewake_coop_actor_profile_has_shared_enemy_state("
        )
        gate = c_block(
            self.protocol_source,
            self.protocol_source.index("{", gate_start),
        )
        self.assertIn(
            "profile_name == BLUEWAKE_COOP_MORTH_PROFILE", gate
        )

        capture_start = self.source.index("snapshot.max_health =")
        capture_end = self.source.index(
            "snapshot.health = (int8_t)mem_read8(cpu, actor + 0x285u);",
            capture_start,
        ) + len("snapshot.health = (int8_t)mem_read8(cpu, actor + 0x285u);")
        capture = self.source[capture_start:capture_end]
        self.assertIn("actor + 0x284u", capture)
        self.assertIn("actor + 0x285u", capture)
        self.assertIn(
            "host_coop_actor_has_shared_combat_health(snapshot.profile_name)",
            self.source[:capture_start],
        )

        apply_start = self.source.rfind(
            "if (host_coop_actor_has_shared_combat_health("
        )
        apply = c_block(self.source, self.source.index("{", apply_start))
        self.assertIn("bluewake_coop_actor_health_apply(", apply)

    def test_redead_uses_only_common_enemy_health_metadata(self):
        capture_start = self.source.index("snapshot.max_health =")
        capture = self.source[capture_start : self.source.index(
            "snapshot.health =", capture_start
        ) + len("snapshot.health = (int8_t)mem_read8(cpu, actor + 0x285u);")]
        self.assertIn("actor + 0x284u", capture)
        self.assertIn("actor + 0x285u", capture)

        apply_start = self.source.rfind(
            "if (host_coop_actor_has_shared_combat_health("
        )
        apply = c_block(self.source, self.source.index("{", apply_start))
        self.assertIn("bluewake_coop_actor_health_apply(", apply)
        self.assertNotIn("0x00E1u", apply)

    def test_moblin_invincibility_countdown_is_captured_and_applied(self):
        capture_start = self.source.index(
            "snapshot.moblin_invincible_timer ="
        )
        capture = self.source[capture_start - 280:capture_start + 240]
        self.assertIn("actor + 0xAE2u", capture)
        self.assertIn("host_coop_guest_address(cpu, actor + 0xAE2u, 2u)",
                      self.source[self.source.index(
                          "if (snapshot.profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&\n"
                          "                    host_coop_guest_address(cpu, actor + 0x618u, 4u)"):
                          capture_start])
        self.assertIn("mem_read16(cpu, actor + 0xAE2u)", capture)
        self.assertIn("invincible_timer > 0", capture)

        apply_start = self.source.index(
            "authoritative_actor->moblin_invincible_timer"
        )
        apply = self.source[apply_start - 240:apply_start + 260]
        self.assertIn("mem_write16(cpu, actor + 0xAE2u", apply)
        self.assertIn("authoritative_actor->moblin_invincible_timer > 0", apply)

    def test_redead_mode_uses_profile_gated_init_only_guest_call(self):
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.h").read_text(encoding="utf-8")
        protocol_impl = (ROOT / "runtime" / "host" / "src" /
                         "coop_protocol.c").read_text(encoding="utf-8")
        self.assertIn("BLUEWAKE_COOP_REDEAD_PROFILE 0x00E1u", protocol)
        self.assertIn("bluewake_coop_redead_mode_valid", protocol_impl)
        self.assertIn("BLUEWAKE_COOP_REDEAD_MODE_CRY_WAIT", protocol_impl)
        self.assertIn("BLUEWAKE_COOP_REDEAD_MODE_KANOKE", protocol_impl)
        self.assertIn("case BLUEWAKE_COOP_REDEAD_MODE_DAMAGE:", protocol_impl)
        self.assertNotIn("case BLUEWAKE_COOP_REDEAD_MODE_CRY:", protocol_impl)
        self.assertNotIn("case BLUEWAKE_COOP_REDEAD_MODE_ATTACK:", protocol_impl)
        capture = self.source[self.source.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_REDEAD_PROFILE"):]
        self.assertIn("actor + 0x2ACu", capture)
        self.assertIn("snapshot.redead_mode", capture)
        apply_start = self.source.index(
            "if (!g_coop_simulator_mode &&\n                (authoritative_actor->state_flags &\n                 BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE)")
        apply_end = self.source.index(
            "BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION) != 0u &&", apply_start
        )
        apply = self.source[apply_start:apply_end]
        self.assertIn("COOP_GUEST_REDEAD_MODE_PROC_OFFSET", apply)
        self.assertIn("COOP_GUEST_REDEAD_MODE_PROC_INIT", apply)
        self.assertIn("COOP_GUEST_WORLD_ACTOR_EXECUTE_RETURN", apply)
        self.assertIn("host_coop_guest_call8(", apply)
        self.assertNotIn("COOP_GUEST_REDEAD_MODE_PROC_EXEC", apply)
        self.assertIn("COOP_GUEST_CALL_WAIT_REDEAD_MODE_INIT", self.source)

    def test_redead_death_uses_silent_presentation_only_helpers(self):
        protocol_impl = (ROOT / "runtime" / "host" / "src" /
                         "coop_protocol.c").read_text(encoding="utf-8")
        self.assertIn("case BLUEWAKE_COOP_REDEAD_MODE_DEATH:", protocol_impl)
        self.assertIn("actor->health == 0", protocol_impl)
        self.assertIn("COOP_GUEST_REDEAD_SET_ANM_OFFSET = 0x3B3Cu",
                      self.source)
        self.assertIn("COOP_GUEST_REDEAD_SET_COLLISION_OFFSET = 0x1650u",
                      self.source)
        capture_start = self.source.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_REDEAD_PROFILE")
        capture_end = self.source.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_ARMOS_PROFILE",
            capture_start)
        self.assertIn("snapshot.health = 0",
                      self.source[capture_start:capture_end])
        death_path = self.source[self.source.index(
            "authoritative_actor->redead_mode ==\n"
            "                    BLUEWAKE_COOP_REDEAD_MODE_DEATH"):]
        death_path = death_path[:death_path.index(
            "if (!g_coop_simulator_mode &&", 10)]
        self.assertIn("COOP_GUEST_REDEAD_SET_ANM_OFFSET", death_path)
        self.assertIn("COOP_GUEST_CALL_WAIT_REDEAD_DEATH_ANM_INIT",
                      death_path)
        self.assertIn("COOP_GUEST_CALL_WAIT_REDEAD_DEATH_COLLISION",
                      self.source)
        self.assertIn("remote death animation", self.source)
        self.assertIn("modeDeathInit's sound/timer", self.source)

    def test_bokoblin_death_reaction_is_zero_hp_gated_and_replicated(self):
        capture_start = self.source.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&"
        )
        capture_end = self.source.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE",
            capture_start,
        )
        capture = self.source[capture_start:capture_end]
        self.assertIn("snapshot.health == 0", capture)
        self.assertIn("death_reaction + 0x488u", capture)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH", capture)
        self.assertIn("death_reaction + 0x478u", capture)
        self.assertIn("death_reaction + 0x4A8u", capture)
        apply_start = self.source.index(
            "// Only a server frame with canonical zero HP may install the"
        )
        apply_end = self.source.index(
            "if ((authoritative_actor->state_flags &\n"
            "                 BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION)",
            apply_start,
        )
        apply = self.source[apply_start:apply_end]
        self.assertIn("authoritative_actor->health == 0", apply)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH", apply)
        self.assertIn("death_reaction + 0x488u", apply)
        self.assertIn("death_reaction + 0x478u", apply)
        self.assertIn("death_reaction + 0x4A8u", apply)

    def test_armos_action_and_animation_state_are_captured_and_applied(self):
        start = self.source.index(
            "if (snapshot.profile_name == BLUEWAKE_COOP_ARMOS_PROFILE"
        )
        capture = c_block(self.source, self.source.index("{", start))
        self.assertIn("const u8 action = mem_read8(cpu, actor + 0x2CCu)",
                      capture)
        self.assertIn("const u8 mode = mem_read8(cpu, actor + 0x2CDu)",
                      capture)
        self.assertIn("const u8 state = mem_read8(cpu, actor + 0x2CEu)",
                      capture)
        self.assertIn("bluewake_coop_armos_action_valid(action, mode, state)",
                      capture)
        self.assertLess(capture.index("BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION"),
                        capture.index("host_coop_armos_animation_cache_get"))
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION", capture)
        self.assertIn("snapshot.armos_action = action", capture)
        self.assertIn("snapshot.armos_mode = mode", capture)
        self.assertIn("snapshot.armos_state = state", capture)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION", capture)
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.c").read_text(encoding="utf-8")
        self.assertIn("bool bluewake_coop_armos_action_valid(", protocol)
        self.assertIn("action <= 4u && mode <= 42u && state <= 8u", protocol)
        self.assertIn("COOP_GUEST_CALL_WAIT_ARMOS_ANM_INIT", self.source)
        self.assertIn("host_coop_guest_call_armos_anm_init(", self.source)
        animation = (ROOT / "runtime" / "host" / "src" /
                     "coop_actor_animation.c").read_text(encoding="utf-8")
        self.assertIn("BLUEWAKE_COOP_ARMOS_PROFILE", animation)
        self.assertIn("pointer_offset = 0x2B8u", animation)

    def test_wizzrobe_base_health_and_animation_frame_are_enabled(self):
        gate = self.protocol_source[
            self.protocol_source.index(
                "bool bluewake_coop_actor_profile_has_shared_enemy_state("
            ):]
        self.assertIn(
            "profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE", gate
        )
        self.assertIn(
            "return bluewake_coop_actor_profile_has_shared_enemy_state(profile_name);",
            self.source,
        )
        server = (ROOT / "windows" / "src" / "coop_server.c").read_text(
            encoding="utf-8"
        )
        self.assertIn(
            "return bluewake_coop_actor_profile_has_shared_enemy_state(profile_name);",
            server,
        )
        animation = (ROOT / "runtime" / "host" / "src" /
                     "coop_actor_animation.c").read_text(encoding="utf-8")
        self.assertIn("profile == BLUEWAKE_COOP_MORTH_PROFILE", animation)
        self.assertIn("MORTH_BODY_MORF_POINTER = 0x2B4u", animation)
        self.assertIn("profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE",
                      server)
        animation = (ROOT / "runtime" / "host" / "src" /
                     "coop_actor_animation.c").read_text(encoding="utf-8")
        self.assertIn("pointer_offset = 0x2B4u", animation)

    def test_wizzrobe_animation_clip_is_replicated_without_sound_or_local_ai(self):
        self.assertIn("host_rel_alias_linked_function(module_id, 1u,", self.source)
        self.assertIn("g_coop_wizzrobe_anm_init_pc", self.source)
        self.assertIn("host_coop_wizzrobe_animation_from_call(", self.source)
        self.assertIn("snapshot.wizzrobe_animation_clip = animation.clip", self.source)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_WIZZROBE_ANIMATION", self.source)
        self.assertIn("host_coop_guest_call_wizzrobe_anm_init(", self.source)
        self.assertIn("cpu->gpr[6] = UINT32_MAX", self.source)
        self.assertIn("g_coop_wizzrobe_reconcile_frame_bits", self.source)
        self.assertIn("host_coop_wizzrobe_animation_cache_forget(actor)", self.source)
        self.assertIn("host_coop_wizzrobe_animation_cache_forget(", self.source)

    def test_enemy_removal_is_an_inactive_simulator_tombstone(self):
        start = self.source.index(
            "static void host_coop_simulator_record_actor_deletion("
        )
        opening = self.source.index("{", start)
        body = c_block(self.source, opening)
        self.assertIn("BlueWakeCoopActorSnapshot tombstone = {0};", body)
        self.assertIn("tombstone.active = 0u;", body)
        self.assertIn("tombstone.revision = bluewake_coop_actor_next_revision(", body)
        self.assertIn("g_coop_simulator_actors[i] = tombstone;", body)
        self.assertIn("g_coop_simulator_actors[g_coop_simulator_actor_count++] = tombstone;", body)
        # Retain terminal proof only for confirmed placed enemy deaths; generic
        # actor deletion still publishes no invented health value.
        self.assertIn("tombstone.health = 0;", body)
        self.assertIn("tombstone.max_health = max_health;", body)
        self.assertIn("health == 0", body)
        self.assertIn("action == 20 || action == 22", body)
        self.assertIn("tombstone.profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE", body)
        self.assertIn("bluewake_coop_enemy_tombstone_inherit_terminal_death(", body)
        self.assertIn(
            "bluewake_coop_enemy_tombstone_inheritance_supported(\n"
            "            tombstone.profile_name)", body
        )
        # Darknut deletion must preserve confirmed ACTION_FAIL proof both when
        # actor memory is live and when the last live snapshot is the only copy.
        self.assertIn("tombstone.profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE", body)
        self.assertIn("action == 20", body)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION", body)
        death_source = ENEMY_DEATH_C.read_text(encoding="utf-8")
        inherit_start = death_source.index(
            "bool bluewake_coop_enemy_tombstone_inherit_terminal_death("
        )
        inherit_body = c_block(
            death_source, death_source.index("{", inherit_start)
        )
        self.assertIn("previous->actor_id != tombstone->actor_id", inherit_body)
        self.assertIn("previous->active == 0u", inherit_body)
        self.assertIn("previous->health != 0", inherit_body)
        self.assertIn("previous->moblin_action != 20", inherit_body)
        self.assertIn("previous->darknut_action != 20", inherit_body)
        self.assertIn("previous->bokoblin_action != 20", inherit_body)
        self.assertIn("previous->bokoblin_death_reaction_state != 1u", inherit_body)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH", inherit_body)

    def test_remote_hp_writes_are_inside_supported_enemy_profile_gate(self):
        start = self.source.rfind(
            "if (host_coop_actor_has_shared_combat_health("
        )
        opening = self.source.index("{", start)
        body = c_block(self.source, opening)
        self.assertIn("bluewake_coop_actor_health_apply(", body)
        self.assertNotIn("BLUEWAKE_COOP_KAMOME_PROFILE", body)

    def test_authoritative_replica_snapshot_skips_duplicate_local_actor_ai(self):
        options = (ROOT / "mods" / "betterww" / "options.txt").read_text(
            encoding="utf-8"
        )
        self.assertIn("hook 0x8002362C coop_render before 30", options)
        self.assertIn("hook 0x80023BD8 coop_render before 31", options)
        hook_start = self.source.index("if (hook_id == 30u) {")
        hook_body = c_block(self.source, self.source.index("{", hook_start))
        local_authority_start = hook_body.index(
            "const bool locally_authoritative_scene_actor ="
        )
        local_authority_end = hook_body.index(";", local_authority_start)
        local_authority = hook_body[local_authority_start:local_authority_end]
        self.assertIn("!g_coop_simulator_mode", local_authority)
        self.assertIn("g_coop_player_actor_publishing", local_authority)
        self.assertIn("authoritative_actor->owner_slot == local_slot",
                      local_authority)
        authoritative_start = hook_body.index(
            "if (authoritative_actor != NULL && !locally_owned_ship &&"
            "\n            !locally_authoritative_scene_actor) {"
        )
        authoritative_body = c_block(
            hook_body, hook_body.index("{", authoritative_start)
        )

        # The elected owner of a local scene runs native actor AI so its own
        # moving props/enemies keep advancing. Other clients apply its snapshots
        # and skip duplicate AI, except explicitly whitelisted switch actors.
        self.assertIn(
            "bluewake_coop_actor_should_run_local_event_logic(",
            authoritative_body,
        )
        self.assertIn("host_coop_actor_has_shared_combat_health(",
                      authoritative_body)
        self.assertIn("mem_write32(cpu, actor + 0x1F8u + axis * 4u",
                      authoritative_body)
        self.assertIn("host_coop_start_runtime_actor(", authoritative_body)
        self.assertIn(
            "return runtime_spawn != 0u ? runtime_spawn : cpu->lr;",
            authoritative_body,
        )

    def test_secondary_shard_runtime_enemy_reaches_client_spawn_gate(self):
        start = self.source.index(
            "static u32 host_coop_start_runtime_actor(CPUState* cpu, u32 return_pc)"
        )
        opening = self.source.index("{", start)
        body = c_block(self.source, opening)
        no_simulator_gate = body.index(
            "if (!g_coop_frame.simulator_active &&"
        )
        no_simulator_gate_end = body.index("continue;", no_simulator_gate)
        no_simulator_gate_body = body[no_simulator_gate:no_simulator_gate_end]
        self.assertIn(
            "bluewake_coop_runtime_render_only_profile_allowed(",
            no_simulator_gate_body,
        )
        lifecycle = (ROOT / "runtime/host/src/coop_actor_lifecycle.c").read_text(
            encoding="utf-8"
        )
        profile_gate = lifecycle.split(
            "bool bluewake_coop_runtime_render_only_profile_allowed(", 1
        )[1].split("bool bluewake_coop_tbox_is_open(", 1)[0]
        self.assertIn("bluewake_coop_actor_profile_has_shared_enemy_state(",
                      profile_gate)

        simulator_filter = body.index("if (g_coop_simulator_mode &&")
        filter_end = body.index("continue;", simulator_filter)
        filter_body = body[simulator_filter:filter_end]
        self.assertIn(
            "actor->profile_name != BLUEWAKE_COOP_SHIP_PROFILE",
            filter_body,
        )
        self.assertIn(
            "bluewake_coop_ship_snapshot_is_locally_owned( actor, local_slot)",
            " ".join(filter_body.split()),
        )

        # The per-client materializer must require an identity-validated,
        # runtime-created snapshot, but must not require its publishing shard
        # to own the recipient's local player slot. That permits an enemy born
        # on any simulator shard to materialize on every rendering client.
        candidate_start = body.index("if (!actor->active ||")
        candidate_end = body.index(
            "if (signature_id == 0u ||", candidate_start
        )
        candidate_gate = body[candidate_start:candidate_end]
        self.assertIn(
            "(!actor->runtime_created &&\n"
            "             actor->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE)",
            candidate_gate,
        )
        self.assertIn("!root_consistent", candidate_gate)
        self.assertIn("!scene_room_match", candidate_gate)
        self.assertIn("!stage_match", candidate_gate)
        self.assertNotIn(
            "actor->owner_player != (uint8_t)(local_slot + 1u)",
            candidate_gate,
        )

    def test_client_enemy_apply_orders_revision_health_and_animation_guards(self):
        hook_start = self.source.index("if (hook_id == 30u) {")
        hook_body = c_block(self.source, self.source.index("{", hook_start))
        authoritative_start = hook_body.index(
            "if (authoritative_actor != NULL && !locally_owned_ship &&"
            "\n            !locally_authoritative_scene_actor) {"
        )
        # The revision guard is deliberately outside the nested snapshot
        # application block, but still inside the actor Execute hook.
        revision_guard = hook_body.index(
            "bluewake_coop_actor_revision_update("
        )
        transform_write = hook_body.index(
            "mem_write32(cpu, actor + 0x1F8u + axis * 4u"
        )
        health_apply = hook_body.index(
            "bluewake_coop_actor_health_apply("
        )
        animation_apply = hook_body.index(
            "bluewake_coop_actor_animation_frame_write("
        )
        self.assertLess(revision_guard, transform_write)
        self.assertLess(transform_write, health_apply)
        self.assertLess(health_apply, animation_apply)

        # The scene owner keeps its own transform/AI, but must still accept
        # monotonic shared damage from the relay without being healed by a
        # delayed snapshot.
        owner_health = hook_body.index(
            "bluewake_coop_actor_health_reduce_to_canonical("
        )
        owner_gate = hook_body.index(
            "const bool locally_authoritative_scene_actor ="
        )
        self.assertLess(owner_gate, owner_health)
        self.assertIn(
            "locally_authoritative_shared_enemy &&",
            hook_body[owner_gate:owner_health],
        )
        self.assertIn(
            "authoritative_actor->active != 0u",
            hook_body[owner_gate:owner_health],
        )
        self.assertIn(
            "bluewake_coop_scene_owner_terminal_death_may_apply(",
            hook_body[owner_gate:owner_health],
        )
        self.assertIn(
            "confirmed_terminal_owner_death",
            hook_body[owner_gate:owner_health],
        )

        # The local regression composes these exact production helpers over
        # fake guest memory. This source gate ties that composition to the
        # host's live actor hook and prevents it silently drifting away.
        pipeline_test = (ROOT / "tests" /
                         "coop_enemy_replica_pipeline_test.c").read_text(
                             encoding="utf-8")
        self.assertIn("bluewake_coop_actor_revision_update(", pipeline_test)
        self.assertIn("bluewake_coop_actor_transform_apply(", pipeline_test)
        self.assertIn("bluewake_coop_actor_health_apply(", pipeline_test)
        self.assertIn("bluewake_coop_actor_animation_frame_write(",
                      pipeline_test)

    def test_runtime_enemy_behavior_merges_in_both_scene_frame_passes(self):
        server = (ROOT / "windows" / "src" / "coop_server.c").read_text(
            encoding="utf-8")
        start = server.index("static void append_scene_actors(")
        body = c_block(server, server.index("{", start))
        normal_start = body.index(
            "for (uint16_t i = 0u; i < cache->actor_count; ++i) {")
        overflow_start = body.index(
            "for (uint16_t i = ordinary_overflow_start;",
            normal_start,
        )
        normal_pass = body[normal_start:overflow_start]
        overflow_pass = body[overflow_start:]

        for name, actor_pass in (("ordinary", normal_pass),
                                 ("overflow", overflow_pass)):
            with self.subTest(pass_name=name):
                behavior = actor_pass.index(
                    "merge_runtime_shared_enemy_behavior(&outgoing,")
                health = actor_pass.index(
                    "merge_runtime_shared_enemy_health(&outgoing,", behavior)
                self.assertLess(behavior, health)

    def test_verified_terminal_enemy_death_runs_before_replica_delete(self):
        hook_start = self.source.index("if (hook_id == 30u) {")
        hook_body = c_block(self.source, self.source.index("{", hook_start))
        predicate = hook_body.index(
            "if (!bluewake_coop_enemy_tombstone_has_terminal_presentation("
        )
        delete = hook_body.index("host_coop_start_authoritative_actor_delete(", predicate)
        self.assertLess(predicate, delete)
        self.assertIn(
            "if (!bluewake_coop_enemy_tombstone_has_terminal_presentation(",
            hook_body[predicate:predicate + 100],
        )
        self.assertIn(
            "bluewake_coop_actor_revision_update(", hook_body[:predicate]
        )

    def test_unclassified_authoritative_pig_snapshot_releases_stale_carry(self):
        start = self.source.index(
            "if (authoritative_actor->profile_name ==\n"
            "                    BLUEWAKE_COOP_PIG_PROFILE) {")
        body = c_block(self.source, self.source.index("{", start))
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION", body)
        self.assertIn("bluewake_coop_pig_behavior_snapshot_apply(", body)
        self.assertIn(
            "bluewake_coop_pig_unclassified_snapshot_apply(", body)

    def test_chuchu_action_bytes_are_captured_and_applied_to_replicas(self):
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION", self.source)
        self.assertIn("snapshot.chuchu_current_action =", self.source)
        self.assertIn("mem_read8(cpu, actor + 0x2F4u)", self.source)
        self.assertIn("snapshot.chuchu_state = mem_read8(cpu, actor + 0x2F5u)",
                      self.source)
        self.assertIn("mem_write8(cpu, actor + 0x2F4u,", self.source)
        self.assertIn("mem_write8(cpu, actor + 0x2F5u,", self.source)

    def test_bokoblin_invincibility_countdown_is_captured_and_applied(self):
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.c").read_text(encoding="utf-8")
        self.assertIn("actor + 0x83Eu", self.source)
        self.assertIn("snapshot.bokoblin_invincible_timer =\n"
                      "                            timer > 0 ? timer : 0;",
                      self.source)
        self.assertIn("mem_write16(cpu, actor + 0x83Eu", self.source)
        self.assertIn("actor->bokoblin_invincible_timer == 0", protocol)
        self.assertIn("write_u16(out + 128u,", protocol)
        self.assertIn("read_u16(in + 128u)", protocol)

    def test_bokoblin_negative_invincibility_countdown_expires_safely(self):
        capture = self.source.index(
            "snapshot.bokoblin_invincible_timer =\n"
            "                            timer > 0 ? timer : 0;"
        )
        self.assertGreater(capture, 0)
        self.assertIn(
            "(u16)(authoritative_actor->bokoblin_invincible_timer > 0\n"
            "                            ? authoritative_actor->bokoblin_invincible_timer\n"
            "                            : 0)",
            self.source,
        )

    def test_protocol_rejects_negative_bokoblin_invincibility_countdown(self):
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.c").read_text(encoding="utf-8")
        bokoblin_branch = protocol[protocol.index(
            "((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION)") :]
        bokoblin_branch = bokoblin_branch[:bokoblin_branch.index(
            "((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION)")]
        self.assertIn("actor->bokoblin_invincible_timer >= 0", bokoblin_branch)

    def test_moblin_eye_animation_uses_bounded_visual_snapshot(self):
        protocol = (ROOT / "runtime" / "host" / "src" /
                    "coop_protocol.h").read_text(encoding="utf-8")
        protocol_impl = (ROOT / "runtime" / "host" / "src" /
                         "coop_protocol.c").read_text(encoding="utf-8")
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES", protocol_impl)
        self.assertIn("actor->moblin_eye_frame <= actor->moblin_eye_max_frame",
                      protocol_impl)
        self.assertIn("out[128] = actor->moblin_eye_frame", protocol_impl)
        self.assertIn("actor->moblin_eye_timer = in[131]", protocol_impl)
        self.assertIn("mem_read8(cpu, actor + 0x2DCu)", self.source)
        self.assertIn("mem_read16(cpu, actor + 0x2E0u)", self.source)
        self.assertIn("BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES", self.source)
        self.assertIn("g_coop_moblin_module_id, 1u, 0xECu", self.source)
        self.assertIn("COOP_GUEST_CALL_WAIT_MOBLIN_EYE_INIT", self.source)
        self.assertIn("host_coop_moblin_eye_state_write(", self.source)
        self.assertIn("host_coop_moblin_eye_texture_is_initialized(actor)",
                      self.source)
        self.assertIn("if (state_written)", self.source)
        self.assertIn("host_coop_moblin_eye_texture_set_initialized(actor, true)",
                      self.source)

    def test_combat_trace_points_toward_enemy_not_away(self):
        start = self.source.index(
            "static void host_coop_combat_trace_link_input(\n"
            "    u8 player_slot, const BlueWakeCoopInput* input) {"
        )
        opening = self.source.index("{", start)
        body = c_block(self.source, opening)
        # nearest_dx/dz are player-minus-enemy deltas, so desired-facing
        # requires negating both before atan2.
        self.assertIn("atan2(-nearest_dx, -nearest_dz)", body)


if __name__ == "__main__":
    unittest.main()
