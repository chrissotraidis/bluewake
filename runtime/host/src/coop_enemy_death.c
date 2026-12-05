// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_enemy_death.h"

#include <string.h>

#include "coop_protocol.h"

bool bluewake_coop_enemy_replica_death_allowed(
    bool replica_observed_zero_health,
    bool selected_source_death_valid) {
    return replica_observed_zero_health ||
        selected_source_death_valid;
}

bool bluewake_coop_moblin_tombstone_has_terminal_death(
    const BlueWakeCoopActorSnapshot* actor) {
    return actor != NULL && actor->active == 0u &&
        actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
        actor->runtime_created == 0u && actor->max_health > 0 &&
        actor->health == 0 &&
        (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) != 0u &&
        actor->moblin_action == 20;
}

bool bluewake_coop_enemy_tombstone_has_terminal_presentation(
    const BlueWakeCoopActorSnapshot* actor) {
    if (actor == NULL || actor->active != 0u || actor->max_health <= 0 ||
        actor->health != 0)
        return false;
    if (actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE)
        return (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION) != 0u &&
            (actor->bokoblin_action == 20 ||
             actor->bokoblin_action == 22 ||
             // Retail may omit the final action value when deletion follows
             // the zero-HP death reaction. The explicit reaction payload is
             // still sufficient proof to finish that presentation remotely.
             actor->bokoblin_action == 0) &&
            (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH) != 0u &&
            (actor->bokoblin_death_reaction_state == 1u ||
             actor->bokoblin_death_reaction_state == 2u);
    if (actor->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE)
        return actor->runtime_created == 0u &&
            (actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION) != 0u &&
            actor->chuchu_current_action == 4u &&
            actor->chuchu_state == 0x35u;
    // ReDead modeDeath is an explicit retail terminal state (d_a_rd.h).
    // The actor's placed spawn switch behavior is not used here: this proves
    // only the replicated death presentation and session tombstone.
    if (actor->profile_name == BLUEWAKE_COOP_REDEAD_PROFILE)
        return actor->runtime_created == 0u &&
            (actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE) != 0u &&
            actor->redead_mode == BLUEWAKE_COOP_REDEAD_MODE_DEATH;
    if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE)
        return bluewake_coop_stalfos_switch_proof_valid(actor);
    // ZeldaRET GZLE01 d_a_am2.cpp: ACTION_ITAI is 2; modes 22 through 25
    // are the zero-health death sequence. Mode 25 creates the disappear/drop
    // actor separately, so retain only the placed Armos death presentation.
    if (actor->profile_name == BLUEWAKE_COOP_ARMOS_PROFILE)
        return actor->runtime_created == 0u &&
            (actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION) != 0u &&
            actor->armos_action == 2u && actor->armos_mode >= 22u &&
            actor->armos_mode <= 25u;
    // Runtime Moblins have no placed spawn switch to persist, but the server
    // still admits their death when the exact runtime actor reaches zero HP
    // in the retail terminal action. Let replicas finish that presentation;
    // keep the placed-only predicate below for switch persistence.
    if (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE)
        return (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) != 0u &&
            actor->moblin_action == 20;
    // Runtime Darknuts have no placed spawn-switch value to persist, but
    // their terminal action is still sufficient for replicas to finish the
    // death presentation. Keep this separate from the placed-death predicate
    // below, which validates and projects a configured room switch.
    if (actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
        actor->runtime_created != 0u)
        return (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION) != 0u &&
            actor->darknut_action == 20;
    return bluewake_coop_moblin_tombstone_has_terminal_death(actor) ||
        bluewake_coop_darknut_tombstone_has_terminal_death(actor);
}

bool bluewake_coop_runtime_enemy_tombstone_death_allowed(
    bool same_cached_enemy, const BlueWakeCoopActorSnapshot* actor) {
    if (!same_cached_enemy || actor == NULL ||
        actor->runtime_created == 0u)
        return false;

    // Retail Keese enter their fail/death action as soon as health reaches
    // zero, then create a separate drop actor and delete the Keese. Do not
    // run that native action on replicas (which could duplicate the drop);
    // an exact cached runtime identity plus inactive zero-HP tombstone is
    // enough to persist its removal while the drop replicates independently.
    if (actor->profile_name == BLUEWAKE_COOP_KEESE_PROFILE)
        return actor->active == 0u && actor->max_health > 0 &&
            actor->health == 0;

    return (actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE ||
            actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE ||
            actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE) &&
        bluewake_coop_enemy_tombstone_has_terminal_presentation(actor);
}

bool bluewake_coop_scene_owner_terminal_death_may_apply(
    bool locally_authoritative_scene_actor,
    const BlueWakeCoopActorSnapshot* actor) {
    return locally_authoritative_scene_actor && actor != NULL &&
        actor->active == 0u &&
        bluewake_coop_actor_profile_has_shared_enemy_state(
            actor->profile_name) &&
        bluewake_coop_enemy_tombstone_has_terminal_presentation(actor);
}

bool bluewake_coop_darknut_tombstone_has_terminal_death(
    const BlueWakeCoopActorSnapshot* actor) {
    uint8_t death_switch = 0u;
    return actor != NULL && actor->active == 0u &&
        actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
        actor->runtime_created == 0u && actor->max_health > 0 &&
        bluewake_coop_enemy_death_switch(
            actor->profile_name, actor->health, actor->state_flags,
            actor->bokoblin_action, actor->moblin_action,
            actor->darknut_action, actor->spawn_angles[2], &death_switch);
}

bool bluewake_coop_enemy_tombstone_inherit_terminal_death(
    const BlueWakeCoopActorSnapshot* previous,
    BlueWakeCoopActorSnapshot* tombstone) {
    if (previous == NULL || tombstone == NULL ||
        previous->actor_id == 0u ||
        previous->actor_id != tombstone->actor_id ||
        previous->active == 0u || tombstone->active != 0u ||
        previous->runtime_created != 0u ||
        tombstone->runtime_created != 0u ||
        previous->profile_name != tombstone->profile_name ||
        previous->max_health <= 0 || previous->health != 0)
        return false;

    if (previous->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE) {
        if ((previous->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) == 0u ||
            previous->moblin_action != 20)
            return false;
        tombstone->max_health = previous->max_health;
        tombstone->health = 0;
        tombstone->moblin_mode = previous->moblin_mode;
        tombstone->moblin_action = previous->moblin_action;
        tombstone->spawn_angles[2] = previous->spawn_angles[2];
        tombstone->state_flags |=
            BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION;
        return true;
    }

    if (previous->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE) {
        if ((previous->state_flags &
             (BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION |
              BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH)) !=
                (BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION |
                 BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH) ||
            (previous->bokoblin_action != 20 &&
             previous->bokoblin_action != 22) ||
            (previous->bokoblin_death_reaction_state != 1u &&
             previous->bokoblin_death_reaction_state != 2u))
            return false;
        tombstone->max_health = previous->max_health;
        tombstone->health = 0;
        tombstone->bokoblin_mode = previous->bokoblin_mode;
        tombstone->bokoblin_action = previous->bokoblin_action;
        tombstone->bokoblin_death_reaction_state =
            previous->bokoblin_death_reaction_state;
        tombstone->bokoblin_death_yaw = previous->bokoblin_death_yaw;
        tombstone->bokoblin_death_joint_angle =
            previous->bokoblin_death_joint_angle;
        tombstone->bokoblin_death_knockback_bits =
            previous->bokoblin_death_knockback_bits;
        tombstone->bokoblin_death_joint_phase =
            previous->bokoblin_death_joint_phase;
        memcpy(tombstone->bokoblin_death_joint_random,
               previous->bokoblin_death_joint_random,
               sizeof(tombstone->bokoblin_death_joint_random));
        if ((previous->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME) != 0u) {
            tombstone->animation_frame_bits =
                previous->animation_frame_bits;
            tombstone->state_flags |=
                BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
        }
        tombstone->spawn_angles[2] = previous->spawn_angles[2];
        tombstone->state_flags |=
            BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION |
            BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH;
        return true;
    }

    if (previous->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE) {
        if ((previous->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION) == 0u ||
            previous->chuchu_current_action != 4u ||
            previous->chuchu_state != 0x35u)
            return false;
        tombstone->max_health = previous->max_health;
        tombstone->health = 0;
        tombstone->chuchu_current_action =
            previous->chuchu_current_action;
        tombstone->chuchu_state = previous->chuchu_state;
        tombstone->state_flags |=
            BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION;
        if (previous->chuchu_death_animation_frame_valid != 0u) {
            tombstone->chuchu_death_animation_frame_bits =
                previous->chuchu_death_animation_frame_bits;
            tombstone->chuchu_death_animation_frame_valid = 1u;
        }
        return true;
    }

    if (previous->profile_name == BLUEWAKE_COOP_REDEAD_PROFILE) {
        if ((previous->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE) == 0u ||
            previous->redead_mode != BLUEWAKE_COOP_REDEAD_MODE_DEATH)
            return false;
        tombstone->max_health = previous->max_health;
        tombstone->health = 0;
        tombstone->redead_mode = previous->redead_mode;
        tombstone->state_flags |=
            BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE;
        return true;
    }

    if (previous->profile_name == BLUEWAKE_COOP_ARMOS_PROFILE) {
        if ((previous->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION) == 0u ||
            previous->armos_action != 2u || previous->armos_mode < 22u ||
            previous->armos_mode > 25u)
            return false;
        tombstone->max_health = previous->max_health;
        tombstone->health = 0;
        tombstone->armos_action = previous->armos_action;
        tombstone->armos_mode = previous->armos_mode;
        tombstone->armos_state = previous->armos_state;
        tombstone->spawn_angles[2] = previous->spawn_angles[2];
        tombstone->state_flags |=
            BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION;
        if ((previous->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION) != 0u) {
            tombstone->armos_animation_clip =
                previous->armos_animation_clip;
            tombstone->armos_animation_loop_mode =
                previous->armos_animation_loop_mode;
            tombstone->armos_animation_speed_q4_4 =
                previous->armos_animation_speed_q4_4;
            tombstone->armos_animation_morph_frames =
                previous->armos_animation_morph_frames;
            tombstone->state_flags |=
                BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION;
        }
        if ((previous->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME) != 0u) {
            tombstone->animation_frame_bits =
                previous->animation_frame_bits;
            tombstone->state_flags |=
                BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
        }
        return true;
    }

    // Morth has no verified shared terminal-action payload yet. Preserve only
    // the exact placed actor's already observed zero-health state so deletion
    // cannot erase health evidence during a same-poll actor teardown.
    if (previous->profile_name == BLUEWAKE_COOP_MORTH_PROFILE) {
        tombstone->max_health = previous->max_health;
        tombstone->health = 0;
        return true;
    }

    if (previous->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE) {
        uint8_t death_switch = 0u;
        if ((previous->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION) == 0u ||
            previous->darknut_action != 20 ||
            !bluewake_coop_enemy_death_switch(
                previous->profile_name, previous->health,
                previous->state_flags, previous->bokoblin_action,
                previous->moblin_action, previous->darknut_action,
                previous->spawn_angles[2], &death_switch))
            return false;
        tombstone->max_health = previous->max_health;
        tombstone->health = 0;
        tombstone->darknut_mode = previous->darknut_mode;
        tombstone->darknut_action = previous->darknut_action;
        tombstone->spawn_angles[2] = previous->spawn_angles[2];
        tombstone->state_flags |=
            BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION;
        return true;
    }

    return false;
}

bool bluewake_coop_enemy_tombstone_inheritance_supported(
    uint16_t profile_name) {
    return profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE ||
        profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE ||
        profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE ||
        profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE ||
        profile_name == BLUEWAKE_COOP_REDEAD_PROFILE ||
        profile_name == BLUEWAKE_COOP_ARMOS_PROFILE ||
        profile_name == BLUEWAKE_COOP_MORTH_PROFILE;
}

bool bluewake_coop_stalfos_switch_proof_valid(
    const BlueWakeCoopActorSnapshot* actor) {
    return actor != NULL && actor->profile_name ==
            BLUEWAKE_COOP_STALFOS_PROFILE &&
        actor->stalfos_death_switch_proof == 1u &&
        actor->active == 0u && actor->max_health > 0 &&
        actor->health == 0 &&
        actor->runtime_created == 0u && actor->parent_is_root == 1u &&
        actor->parent_actor_id == 0u && actor->actor_id != 0u &&
        actor->stalfos_death_switch_id != 0xFFu &&
        actor->stalfos_death_switch_id < 0xF0u &&
        actor->stalfos_death_switch_room < 64u &&
        actor->room == (int8_t)actor->stalfos_death_switch_room &&
        (uint8_t)actor->spawn_angles[2] ==
            actor->stalfos_death_switch_id;
}

bool bluewake_coop_enemy_death_switch(
    uint16_t profile_name, int8_t health, uint8_t state_flags,
    int16_t bokoblin_action, int16_t moblin_action,
    int16_t darknut_action,
    int16_t spawn_angle_z, uint8_t* switch_out) {
    if (switch_out == NULL)
        return false;
    // Do not let a caller reusing its output buffer accidentally replay the
    // previous actor's death switch after this sample is rejected.
    *switch_out = 0u;
    if (health != 0)
        return false;

    bool terminal_action = false;
    if (profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
        (state_flags & BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION) != 0u) {
        // Normal death calls fail() (action 20); drowning uses water_fail()
        // (action 22), which latches the same configured switch after its
        // retail disappearance delay.
        terminal_action = bokoblin_action == 20 || bokoblin_action == 22;
    } else if (profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
               (state_flags & BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) != 0u) {
        terminal_action = moblin_action == 20;
    } else if (profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
               (state_flags & BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION) != 0u) {
        // GZLE01 d_a_tn.cpp's ACTION_FAIL (20) sets the configured death
        // switch. Lava-fail (ACTION_YOGAN_FAIL, 21) is deliberately excluded:
        // its switch behavior is not established by this evidence.
        terminal_action = darknut_action == 20;
    }
    if (!terminal_action)
        return false;

    const uint8_t death_switch = (uint8_t)spawn_angle_z;
    // Room switch 0 is a valid configured switch. The game's absent-switch
    // sentinel is 0xFF; values in the reserved 0xF0..0xFE range are invalid.
    if (death_switch == 0xFFu || death_switch >= 0xF0u)
        return false;
    *switch_out = death_switch;
    return true;
}
