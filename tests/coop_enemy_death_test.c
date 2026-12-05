// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_enemy_death.h"

#include <assert.h>
#include <stdio.h>

#include "coop_protocol.h"

int main(void) {
    assert(!bluewake_coop_enemy_replica_death_allowed(false, false));
    assert(bluewake_coop_enemy_replica_death_allowed(true, false));
    assert(bluewake_coop_enemy_replica_death_allowed(false, true));
    assert(bluewake_coop_enemy_replica_death_allowed(true, true));
    assert(bluewake_coop_enemy_tombstone_inheritance_supported(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE));
    assert(bluewake_coop_enemy_tombstone_inheritance_supported(
        BLUEWAKE_COOP_MOBLIN_PROFILE));
    assert(bluewake_coop_enemy_tombstone_inheritance_supported(
        BLUEWAKE_COOP_DARKNUT_PROFILE));
    assert(bluewake_coop_enemy_tombstone_inheritance_supported(
        BLUEWAKE_COOP_CHUCHU_PROFILE));
    assert(bluewake_coop_enemy_tombstone_inheritance_supported(
        BLUEWAKE_COOP_REDEAD_PROFILE));
    assert(bluewake_coop_enemy_tombstone_inheritance_supported(
        BLUEWAKE_COOP_ARMOS_PROFILE));
    assert(bluewake_coop_enemy_tombstone_inheritance_supported(
        BLUEWAKE_COOP_MORTH_PROFILE));
    assert(!bluewake_coop_enemy_tombstone_inheritance_supported(
        BLUEWAKE_COOP_STALFOS_PROFILE));
    BlueWakeCoopActorSnapshot moblin_tombstone = {0};
    moblin_tombstone.active = 0u;
    moblin_tombstone.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    moblin_tombstone.max_health = 10;
    moblin_tombstone.health = 0;
    moblin_tombstone.moblin_action = 20;
    moblin_tombstone.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION;
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &moblin_tombstone));
    assert(bluewake_coop_moblin_tombstone_has_terminal_death(
        &moblin_tombstone));
    moblin_tombstone.active = 1u;
    assert(!bluewake_coop_moblin_tombstone_has_terminal_death(
        &moblin_tombstone));
    moblin_tombstone.active = 0u;
    moblin_tombstone.runtime_created = 1u;
    assert(!bluewake_coop_moblin_tombstone_has_terminal_death(
        &moblin_tombstone));
    // Runtime Moblin deaths do not project a placed room switch, but a
    // verified zero-HP terminal action still needs its remote death pose.
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &moblin_tombstone));
    assert(bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &moblin_tombstone));
    assert(!bluewake_coop_runtime_enemy_tombstone_death_allowed(
        false, &moblin_tombstone));
    moblin_tombstone.moblin_action = 4;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &moblin_tombstone));
    moblin_tombstone.moblin_action = 20;
    moblin_tombstone.runtime_created = 0u;
    moblin_tombstone.moblin_action = 4;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &moblin_tombstone));
    assert(!bluewake_coop_moblin_tombstone_has_terminal_death(
        &moblin_tombstone));
    moblin_tombstone.moblin_action = 20;
    moblin_tombstone.health = 1;
    assert(!bluewake_coop_moblin_tombstone_has_terminal_death(
        &moblin_tombstone));
    moblin_tombstone.health = 0;
    moblin_tombstone.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    assert(!bluewake_coop_moblin_tombstone_has_terminal_death(
        &moblin_tombstone));
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &moblin_tombstone));

    // A runtime Darknut has no persistent placed-room switch, but peers must
    // still retain its verified terminal state long enough to animate death.
    BlueWakeCoopActorSnapshot runtime_darknut = {0};
    runtime_darknut.active = 0u;
    runtime_darknut.runtime_created = 1u;
    runtime_darknut.profile_name = BLUEWAKE_COOP_DARKNUT_PROFILE;
    runtime_darknut.max_health = 12;
    runtime_darknut.health = 0;
    runtime_darknut.darknut_action = 20;
    runtime_darknut.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION;
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &runtime_darknut));
    assert(bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &runtime_darknut));
    assert(!bluewake_coop_darknut_tombstone_has_terminal_death(
        &runtime_darknut));
    runtime_darknut.darknut_action = 21;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &runtime_darknut));
    assert(!bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &runtime_darknut));

    // Runtime Keese dies by zero health and then creates its drop as a
    // separate actor. Accept the exact inactive tombstone for persistence,
    // but do not classify it as a native terminal presentation to replay.
    BlueWakeCoopActorSnapshot runtime_keese = {0};
    runtime_keese.active = 0u;
    runtime_keese.runtime_created = 1u;
    runtime_keese.profile_name = BLUEWAKE_COOP_KEESE_PROFILE;
    runtime_keese.max_health = 4;
    runtime_keese.health = 0;
    assert(bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &runtime_keese));
    assert(!bluewake_coop_runtime_enemy_tombstone_death_allowed(
        false, &runtime_keese));
    runtime_keese.health = 1;
    assert(!bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &runtime_keese));
    runtime_keese.health = 0;
    runtime_keese.active = 1u;
    assert(!bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &runtime_keese));
    runtime_keese.active = 0u;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &runtime_keese));
    runtime_darknut.darknut_action = 20;
    runtime_darknut.runtime_created = 0u;
    assert(!bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &runtime_darknut));

    // Armos action 2, modes 22-25, is its retail zero-health death sequence.
    // Preserve its action/animation in the tombstone; its reward remains the
    // separately replicated disappear actor.
    BlueWakeCoopActorSnapshot previous_armos = {0};
    previous_armos.actor_id = UINT64_C(0xA24A000000000025);
    previous_armos.active = 1u;
    previous_armos.profile_name = BLUEWAKE_COOP_ARMOS_PROFILE;
    previous_armos.max_health = 2;
    previous_armos.health = 0;
    previous_armos.armos_action = 2u;
    previous_armos.armos_mode = 24u;
    previous_armos.armos_state = 3u;
    previous_armos.spawn_angles[2] = 0xE8;
    previous_armos.armos_animation_clip =
        BLUEWAKE_COOP_ARMOS_ANIMATION_DEAD2;
    previous_armos.armos_animation_speed_q4_4 = 16;
    previous_armos.armos_animation_morph_frames = 1u;
    previous_armos.animation_frame_bits = 0x3F800000u;
    previous_armos.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION |
        BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION |
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    BlueWakeCoopActorSnapshot deleted_armos = {0};
    deleted_armos.actor_id = previous_armos.actor_id;
    deleted_armos.profile_name = BLUEWAKE_COOP_ARMOS_PROFILE;
    assert(bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_armos, &deleted_armos));
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_armos));
    assert(deleted_armos.armos_action == 2u &&
           deleted_armos.armos_mode == 24u &&
           deleted_armos.armos_state == 3u &&
           deleted_armos.spawn_angles[2] == 0xE8);
    assert(deleted_armos.armos_animation_clip ==
               BLUEWAKE_COOP_ARMOS_ANIMATION_DEAD2 &&
           deleted_armos.animation_frame_bits == 0x3F800000u);
    previous_armos.armos_mode = 21u;
    deleted_armos = (BlueWakeCoopActorSnapshot){0};
    deleted_armos.actor_id = previous_armos.actor_id;
    deleted_armos.profile_name = BLUEWAKE_COOP_ARMOS_PROFILE;
    assert(!bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_armos, &deleted_armos));
    previous_armos.armos_mode = 25u;
    previous_armos.armos_action = 1u;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &previous_armos));
    previous_armos.armos_action = 2u;
    previous_armos.runtime_created = 1u;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &previous_armos));

    BlueWakeCoopActorSnapshot bokoblin_death = {0};
    bokoblin_death.active = 0u;
    bokoblin_death.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    bokoblin_death.max_health = 8;
    bokoblin_death.health = 0;
    bokoblin_death.bokoblin_action = 20;
    bokoblin_death.bokoblin_death_reaction_state = 1u;
    bokoblin_death.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION |
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH;
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &bokoblin_death));
    // Runtime Bokoblins use the same strict exact-identity server gate as
    // other summoned enemies, and their replicated death fields are explicit.
    bokoblin_death.runtime_created = 1u;
    assert(bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &bokoblin_death));
    assert(!bluewake_coop_runtime_enemy_tombstone_death_allowed(
        false, &bokoblin_death));
    bokoblin_death.bokoblin_death_reaction_state = 0u;
    assert(!bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &bokoblin_death));
    bokoblin_death.bokoblin_death_reaction_state = 1u;
    bokoblin_death.runtime_created = 0u;
    assert(!bluewake_coop_runtime_enemy_tombstone_death_allowed(
        true, &bokoblin_death));
    assert(bluewake_coop_scene_owner_terminal_death_may_apply(
        true, &bokoblin_death));
    assert(!bluewake_coop_scene_owner_terminal_death_may_apply(
        false, &bokoblin_death));
    BlueWakeCoopActorSnapshot unload_bokoblin = bokoblin_death;
    unload_bokoblin.bokoblin_action = 1;
    unload_bokoblin.bokoblin_death_reaction_state = 0u;
    assert(!bluewake_coop_scene_owner_terminal_death_may_apply(
        true, &unload_bokoblin));
    bokoblin_death.bokoblin_death_reaction_state = 0u;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &bokoblin_death));
    bokoblin_death.bokoblin_death_reaction_state = 2u;
    bokoblin_death.active = 1u;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &bokoblin_death));
    // A same-poll delete can omit the terminal action but retain the explicit
    // zero-HP death reaction. The server accepts this proof-carrying case, so
    // clients must preserve its remote death presentation too.
    bokoblin_death.active = 0u;
    bokoblin_death.bokoblin_action = 0;
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &bokoblin_death));
    bokoblin_death.bokoblin_death_reaction_state = 0u;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &bokoblin_death));

    BlueWakeCoopActorSnapshot previous_bokoblin = {0};
    previous_bokoblin.actor_id = UINT64_C(0xD4A4C0FFEE000125);
    previous_bokoblin.active = 1u;
    previous_bokoblin.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    previous_bokoblin.max_health = 8;
    previous_bokoblin.health = 0;
    previous_bokoblin.bokoblin_mode = 7;
    previous_bokoblin.bokoblin_action = 20;
    previous_bokoblin.bokoblin_death_reaction_state = 1u;
    previous_bokoblin.bokoblin_death_yaw = 0x1234;
    previous_bokoblin.bokoblin_death_joint_angle = -321;
    previous_bokoblin.bokoblin_death_knockback_bits = 0xC1000000u;
    previous_bokoblin.bokoblin_death_joint_phase = 0x3F800000u;
    previous_bokoblin.bokoblin_death_joint_random[3] = 4100;
    previous_bokoblin.animation_frame_bits = 0x41200000u;
    previous_bokoblin.spawn_angles[2] = 0xE4;
    previous_bokoblin.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION |
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH |
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    BlueWakeCoopActorSnapshot deleted_bokoblin = {0};
    deleted_bokoblin.actor_id = previous_bokoblin.actor_id;
    deleted_bokoblin.active = 0u;
    deleted_bokoblin.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    assert(bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_bokoblin, &deleted_bokoblin));
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_bokoblin));
    assert(deleted_bokoblin.bokoblin_mode == 7 &&
           deleted_bokoblin.bokoblin_action == 20 &&
           deleted_bokoblin.bokoblin_death_yaw == 0x1234 &&
           deleted_bokoblin.bokoblin_death_joint_angle == -321 &&
           deleted_bokoblin.bokoblin_death_knockback_bits == 0xC1000000u &&
           deleted_bokoblin.bokoblin_death_joint_phase == 0x3F800000u &&
           deleted_bokoblin.bokoblin_death_joint_random[3] == 4100 &&
           deleted_bokoblin.animation_frame_bits == 0x41200000u &&
           deleted_bokoblin.spawn_angles[2] == 0xE4);

    BlueWakeCoopActorSnapshot unproven_bokoblin = previous_bokoblin;
    unproven_bokoblin.bokoblin_death_reaction_state = 0u;
    deleted_bokoblin.max_health = 0;
    deleted_bokoblin.health = 0;
    deleted_bokoblin.state_flags = 0u;
    assert(!bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &unproven_bokoblin, &deleted_bokoblin));
    unproven_bokoblin = previous_bokoblin;
    unproven_bokoblin.health = 2;
    assert(!bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &unproven_bokoblin, &deleted_bokoblin));

    BlueWakeCoopActorSnapshot previous_chuchu = {0};
    previous_chuchu.actor_id = UINT64_C(0xD4A4C0FFEE000126);
    previous_chuchu.active = 1u;
    previous_chuchu.profile_name = BLUEWAKE_COOP_CHUCHU_PROFILE;
    previous_chuchu.max_health = 5;
    previous_chuchu.health = 0;
    previous_chuchu.chuchu_current_action = 4u;
    previous_chuchu.chuchu_state = 0x35u;
    previous_chuchu.chuchu_death_animation_frame_bits = 0x41200000u;
    previous_chuchu.chuchu_death_animation_frame_valid = 1u;
    previous_chuchu.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION;
    BlueWakeCoopActorSnapshot deleted_chuchu = {0};
    deleted_chuchu.actor_id = previous_chuchu.actor_id;
    deleted_chuchu.active = 0u;
    deleted_chuchu.profile_name = BLUEWAKE_COOP_CHUCHU_PROFILE;
    assert(bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_chuchu, &deleted_chuchu));
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_chuchu));
    assert(deleted_chuchu.max_health == 5 && deleted_chuchu.health == 0 &&
           deleted_chuchu.chuchu_current_action == 4u &&
           deleted_chuchu.chuchu_state == 0x35u &&
           deleted_chuchu.chuchu_death_animation_frame_valid == 1u &&
           deleted_chuchu.chuchu_death_animation_frame_bits == 0x41200000u);
    previous_chuchu.chuchu_state = 0x20u;
    assert(!bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_chuchu, &deleted_chuchu));
    deleted_chuchu.chuchu_state = 0x20u;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_chuchu));

    // ReDead modeDeath (mode 3) is explicit terminal evidence from retail
    // d_a_rd.h. It supports the remote presentation/session tombstone only;
    // no save-switch projection is inferred for ReDead.
    BlueWakeCoopActorSnapshot previous_redead = {0};
    previous_redead.actor_id = UINT64_C(0xD4A4C0FFEE000127);
    previous_redead.active = 1u;
    previous_redead.profile_name = BLUEWAKE_COOP_REDEAD_PROFILE;
    previous_redead.max_health = 8;
    previous_redead.health = 0;
    previous_redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_DEATH;
    previous_redead.state_flags = BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE;
    BlueWakeCoopActorSnapshot deleted_redead = {0};
    deleted_redead.actor_id = previous_redead.actor_id;
    deleted_redead.profile_name = BLUEWAKE_COOP_REDEAD_PROFILE;
    assert(bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_redead, &deleted_redead));
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_redead));
    assert(deleted_redead.max_health == 8 && deleted_redead.health == 0 &&
           deleted_redead.redead_mode == BLUEWAKE_COOP_REDEAD_MODE_DEATH);
    previous_redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_WAIT;
    assert(!bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_redead, &deleted_redead));
    deleted_redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_WAIT;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_redead));
    deleted_redead.redead_mode = BLUEWAKE_COOP_REDEAD_MODE_DEATH;
    deleted_redead.state_flags = 0u;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_redead));
    deleted_redead.state_flags = BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE;
    deleted_redead.runtime_created = 1u;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_redead));
    deleted_redead.runtime_created = 0u;
    deleted_redead.health = 1;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_redead));

    // Morth deletion can inherit the same placed actor's observed zero HP,
    // but no terminal action or death presentation is inferred from it.
    BlueWakeCoopActorSnapshot previous_morth = {0};
    previous_morth.actor_id = UINT64_C(0xD4A4C0FFEE000128);
    previous_morth.active = 1u;
    previous_morth.profile_name = BLUEWAKE_COOP_MORTH_PROFILE;
    previous_morth.max_health = 3;
    previous_morth.health = 0;
    BlueWakeCoopActorSnapshot deleted_morth = {0};
    deleted_morth.actor_id = previous_morth.actor_id;
    deleted_morth.profile_name = BLUEWAKE_COOP_MORTH_PROFILE;
    assert(bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_morth, &deleted_morth));
    assert(deleted_morth.max_health == 3 && deleted_morth.health == 0);
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &deleted_morth));
    previous_morth.health = 1;
    assert(!bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_morth, &deleted_morth));
    previous_morth.health = 0;
    deleted_morth.actor_id++;
    assert(!bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_morth, &deleted_morth));

    BlueWakeCoopActorSnapshot ordinary_moblin_unload = {0};
    ordinary_moblin_unload.active = 0u;
    ordinary_moblin_unload.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    ordinary_moblin_unload.max_health = 8;
    ordinary_moblin_unload.health = 5;
    ordinary_moblin_unload.moblin_action = 20;
    ordinary_moblin_unload.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION;
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &ordinary_moblin_unload));
    uint8_t death_switch = 0u;
    BlueWakeCoopActorSnapshot darknut_tombstone = {0};
    darknut_tombstone.active = 0u;
    darknut_tombstone.profile_name = BLUEWAKE_COOP_DARKNUT_PROFILE;
    darknut_tombstone.max_health = 10;
    darknut_tombstone.health = 0;
    darknut_tombstone.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION;
    darknut_tombstone.darknut_action = 20;
    darknut_tombstone.spawn_angles[2] = 0xE7;
    assert(bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &darknut_tombstone));
    darknut_tombstone.active = 1u;
    assert(!bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &darknut_tombstone));
    darknut_tombstone.active = 0u;
    darknut_tombstone.runtime_created = 1u;
    assert(!bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));
    // Runtime Darknuts do not latch a placed room switch, but their verified
    // terminal action still has a replica presentation to finish.
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &darknut_tombstone));
    darknut_tombstone.runtime_created = 0u;
    darknut_tombstone.max_health = 0;
    assert(!bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &darknut_tombstone));
    darknut_tombstone.max_health = 10;
    darknut_tombstone.health = 1;
    assert(!bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &darknut_tombstone));
    darknut_tombstone.health = 0;
    darknut_tombstone.state_flags = 0u;
    assert(!bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &darknut_tombstone));
    darknut_tombstone.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION;
    darknut_tombstone.darknut_action = 21;
    assert(!bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &darknut_tombstone));
    darknut_tombstone.darknut_action = 20;
    // Switch 0 is a valid room switch; only 0xFF means unconfigured.
    darknut_tombstone.spawn_angles[2] = 0u;
    assert(bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &darknut_tombstone));
    darknut_tombstone.spawn_angles[2] = 0xF0;
    assert(!bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &darknut_tombstone));
    darknut_tombstone.spawn_angles[2] = 0xE7;
    darknut_tombstone.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    assert(!bluewake_coop_darknut_tombstone_has_terminal_death(
        &darknut_tombstone));

    BlueWakeCoopActorSnapshot previous_darknut = {0};
    previous_darknut.actor_id = UINT64_C(0xD4A4C0FFEE000123);
    previous_darknut.active = 1u;
    previous_darknut.profile_name = BLUEWAKE_COOP_DARKNUT_PROFILE;
    previous_darknut.max_health = 12;
    previous_darknut.health = 0;
    previous_darknut.darknut_mode = 3;
    previous_darknut.darknut_action = 20;
    previous_darknut.spawn_angles[2] = 0xE7;
    previous_darknut.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION;
    BlueWakeCoopActorSnapshot deleted_darknut = {0};
    deleted_darknut.actor_id = previous_darknut.actor_id;
    deleted_darknut.active = 0u;
    deleted_darknut.profile_name = BLUEWAKE_COOP_DARKNUT_PROFILE;
    assert(bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_darknut, &deleted_darknut));
    assert(bluewake_coop_darknut_tombstone_has_terminal_death(
        &deleted_darknut));
    assert(deleted_darknut.darknut_mode == 3 &&
           deleted_darknut.spawn_angles[2] == 0xE7);

    BlueWakeCoopActorSnapshot ordinary_unload = previous_darknut;
    ordinary_unload.health = 4;
    deleted_darknut.max_health = 0;
    deleted_darknut.health = 0;
    deleted_darknut.darknut_action = 0;
    deleted_darknut.state_flags = 0u;
    assert(!bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &ordinary_unload, &deleted_darknut));
    assert(deleted_darknut.max_health == 0 && deleted_darknut.state_flags == 0u);

    BlueWakeCoopActorSnapshot unrelated_death = previous_darknut;
    unrelated_death.actor_id++;
    assert(!bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &unrelated_death, &deleted_darknut));

    BlueWakeCoopActorSnapshot previous_moblin = {0};
    previous_moblin.actor_id = UINT64_C(0xD4A4C0FFEE000124);
    previous_moblin.active = 1u;
    previous_moblin.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    previous_moblin.max_health = 8;
    previous_moblin.health = 0;
    previous_moblin.moblin_action = 20;
    previous_moblin.spawn_angles[2] = 0xE4;
    previous_moblin.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION;
    BlueWakeCoopActorSnapshot deleted_moblin = {0};
    deleted_moblin.actor_id = previous_moblin.actor_id;
    deleted_moblin.profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    assert(bluewake_coop_enemy_tombstone_inherit_terminal_death(
        &previous_moblin, &deleted_moblin));
    assert(bluewake_coop_moblin_tombstone_has_terminal_death(
        &deleted_moblin));

    BlueWakeCoopActorSnapshot stalfos_proof = {0};
    stalfos_proof.actor_id = UINT64_C(0xAC71000000000044);
    stalfos_proof.profile_name = BLUEWAKE_COOP_STALFOS_PROFILE;
    stalfos_proof.active = 0u;
    stalfos_proof.max_health = 12;
    stalfos_proof.health = 0;
    stalfos_proof.parent_is_root = 1u;
    stalfos_proof.room = 2;
    stalfos_proof.spawn_room = 2;
    stalfos_proof.spawn_angles[2] = 0xE4;
    stalfos_proof.stalfos_death_switch_proof = 1u;
    stalfos_proof.stalfos_death_switch_id = 0xE4u;
    stalfos_proof.stalfos_death_switch_room = 2u;
    assert(bluewake_coop_stalfos_switch_proof_valid(&stalfos_proof));
    assert(bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &stalfos_proof));
    stalfos_proof.health = 1;
    assert(!bluewake_coop_stalfos_switch_proof_valid(&stalfos_proof));
    assert(!bluewake_coop_enemy_tombstone_has_terminal_presentation(
        &stalfos_proof));
    stalfos_proof.health = 0;
    stalfos_proof.active = 1u;
    assert(!bluewake_coop_stalfos_switch_proof_valid(&stalfos_proof));
    stalfos_proof.active = 0u;
    stalfos_proof.stalfos_death_switch_proof = 0u;
    stalfos_proof.stalfos_death_switch_id = 0u;
    stalfos_proof.stalfos_death_switch_room = 0u;
    stalfos_proof.armos_action = 0x21u;
    stalfos_proof.state_flags = BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION;
    assert(!bluewake_coop_stalfos_switch_proof_valid(&stalfos_proof));
    stalfos_proof.stalfos_death_switch_proof = 1u;
    stalfos_proof.stalfos_death_switch_id = 0xE4u;
    stalfos_proof.stalfos_death_switch_room = 3u;
    assert(!bluewake_coop_stalfos_switch_proof_valid(&stalfos_proof));
    stalfos_proof.stalfos_death_switch_room = 2u;
    stalfos_proof.runtime_created = 1u;
    assert(!bluewake_coop_stalfos_switch_proof_valid(&stalfos_proof));
    stalfos_proof.runtime_created = 0u;
    stalfos_proof.parent_is_root = 0u;
    stalfos_proof.parent_actor_id = UINT64_C(0x1111);
    assert(!bluewake_coop_stalfos_switch_proof_valid(&stalfos_proof));
    assert(bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION, 20, 0, 0, 0x00E4,
        &death_switch));
    assert(death_switch == 0xE4u);
    assert(bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION, 22, 0, 0, 0x01E5,
        &death_switch));
    assert(death_switch == 0xE5u);
    assert(bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_MOBLIN_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION, 0, 20, 0, 0x00E6,
        &death_switch));
    assert(death_switch == 0xE6u);
    assert(bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_DARKNUT_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION, 0, 0, 20, 0x00E7,
        &death_switch));
    assert(death_switch == 0xE7u);
    assert(bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION, 20, 0, 0, 0,
        &death_switch));
    assert(death_switch == 0u);
    assert(bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_MOBLIN_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION, 0, 20, 0, 0,
        &death_switch));
    assert(death_switch == 0u);
    assert(bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_DARKNUT_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION, 0, 0, 20, 0,
        &death_switch));
    assert(death_switch == 0u);
    assert(!bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_DARKNUT_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION, 0, 0, 21, 0x00E7,
        &death_switch));
    assert(death_switch == 0u);
    assert(!bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_DARKNUT_PROFILE, 0, 0, 0, 0, 20, 0x00E7,
        &death_switch));
    assert(!bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_DARKNUT_PROFILE, 1,
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION, 0, 0, 20, 0x00E7,
        &death_switch));
    assert(death_switch == 0u);
    assert(!bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 1,
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION, 20, 0, 0, 0x00E4,
        &death_switch));
    assert(death_switch == 0u);
    // A rejected follow-up sample must not leave the preceding enemy's
    // switch available for accidental replay by a reused output buffer.
    assert(bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_MOBLIN_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION, 0, 20, 0, 0x00E6,
        &death_switch));
    assert(death_switch == 0xE6u);
    assert(!bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION, 7, 0, 0, 0x00E4,
        &death_switch));
    assert(death_switch == 0u);
    assert(!bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION, 7, 0, 0, 0x00E4,
        &death_switch));
    assert(!bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0,
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION, 20, 0, 0, 0x00FF,
        &death_switch));
    assert(!bluewake_coop_enemy_death_switch(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0, 0, 20, 0, 0, 0x00E4,
        &death_switch));
    puts("Enemy replica tombstone requires terminal evidence: PASS");
    return 0;
}
