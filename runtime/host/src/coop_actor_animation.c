// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_animation.h"

uint8_t bluewake_coop_stalfos_animation_morf_component(
    uint16_t profile, uint32_t morf, uint32_t body_morf, uint32_t head_morf) {
    if (profile != BLUEWAKE_COOP_STALFOS_PROFILE || morf == 0u)
        return BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_NONE;
    const bool is_body = morf == body_morf;
    const bool is_head = morf == head_morf;
    if (is_body && is_head)
        return BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_AMBIGUOUS;
    if (is_body)
        return BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_BODY;
    if (is_head)
        return BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_HEAD;
    return BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_NONE;
}

#include <string.h>

bool bluewake_coop_crab_motion_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead8 read8,
    BlueWakeCoopAnimationRead16 read16,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite8 write8,
    BlueWakeCoopAnimationWrite16 write16,
    BlueWakeCoopAnimationWrite32 write32) {
    if (context == NULL || actor == 0u || snapshot == NULL ||
        range_check == NULL || read8 == NULL || read16 == NULL ||
        read32 == NULL || write8 == NULL || write16 == NULL ||
        write32 == NULL ||
        snapshot->profile_name != BLUEWAKE_COOP_CRAB_PROFILE ||
        (snapshot->state_flags & BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION) == 0u ||
        actor > UINT32_MAX - 0x2D4u ||
        !range_check(context, actor + 0x2BDu, 4u) ||
        !range_check(context, actor + 0x2C2u, 8u) ||
        !range_check(context, actor + 0x2CCu, 4u) ||
        !range_check(context, actor + 0x2D0u, 4u))
        return false;

    const uint8_t values8[4] = {
        snapshot->crab_movement_mode, snapshot->crab_water_state,
        snapshot->crab_burrow_state, snapshot->crab_state};
    for (uint32_t i = 0u; i < 4u; ++i) {
        const uint32_t address = i == 3u ? actor + 0x2C0u
                                         : actor + 0x2BDu + i;
        if (!range_check(context, address, 1u))
            return false;
        if (read8(context, address) != values8[i])
            write8(context, address, values8[i]);
    }

    for (uint32_t i = 0u; i < 4u; ++i) {
        const uint32_t address = actor + 0x2C2u + i * 2u;
        const uint16_t value = (uint16_t)snapshot->crab_timers[i];
        if (read16(context, address) != value)
            write16(context, address, value);
    }
    if (read32(context, actor + 0x2CCu) !=
        snapshot->crab_vertical_offset_bits)
        write32(context, actor + 0x2CCu,
                snapshot->crab_vertical_offset_bits);
    const uint16_t target_yaw = (uint16_t)snapshot->crab_target_yaw;
    if (read16(context, actor + 0x2D0u) != target_yaw)
        write16(context, actor + 0x2D0u, target_yaw);
    const uint16_t turn_step = (uint16_t)snapshot->crab_turn_step;
    if (read16(context, actor + 0x2D2u) != turn_step)
        write16(context, actor + 0x2D2u, turn_step);
    return true;
}

enum {
    TBOX_CONTROLLER_POINTER = 0x2A4u,
    TBOX_FRAME_OFFSET = 0x10u,
    CHUCHU_MORF_POINTER = 0x2B4u,
    CHUCHU_DEATH_MORF_POINTER = 0x2BCu,
    BOKOBLIN_MORF_POINTER = 0x2BCu,
    MOBLIN_BODY_MORF_POINTER = 0x2C4u,
    DARKNUT_MORF_POINTER = 0x2C4u,
    // GZLE01 d_a_kb.h: kb_class::mpMorf.
    PIG_MORF_POINTER = 0x3FCu,
    MORTH_BODY_MORF_POINTER = 0x2B4u,
    REDEAD_MORF_POINTER = 0x2D0u,
    GYORG_MORF_POINTER = 0x2D4u,
    MOLGERA_HEAD_MORF_POINTER = 0x2C0u,
    // mDoExt_McaMorf::mFrameCtrl is at +0x58 and J3DFrameCtrl::mFrame at
    // +0x10. This is a process-local layout, not a wire-format address.
    MCA_MORF_FRAME_OFFSET = 0x68u,
};

bool bluewake_coop_actor_animation_snapshot_should_apply(
    uint16_t profile, uint8_t state_flags) {
    if ((state_flags & BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME) == 0u)
        return false;
    // Bokoblin death presentation runs its own fall/frame integrator on each
    // client after the canonical death reaction has been seeded. The
    // simulator's render-side morf frame can lag that integrator, so applying
    // it every snapshot makes the replica's frame jump backward at the wrap.
    // Keep the shared death/action state, but let this terminal animation
    // advance locally just like Moblin's locally advanced clip path below.
    if (profile == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
        (state_flags & BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH) != 0u)
        return false;
    // Remote Darknut Execute is suppressed on clients, so its local MORF does
    // not reliably advance. Use the simulator's sampled frame for every
    // Darknut snapshot, whether or not clip metadata was captured. This keeps
    // the replica on the authoritative timeline without calling MORF::play
    // with guessed ABI arguments.
    return !(profile == BLUEWAKE_COOP_MOBLIN_PROFILE &&
             (state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION) != 0u &&
             (state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK) != 0u);
}

bool bluewake_coop_kamome_target_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationWrite32 write32) {
    if (context == NULL || actor == 0u || snapshot == NULL ||
        range_check == NULL || write32 == NULL ||
        snapshot->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
        snapshot->kamome_target_valid > 1u ||
        actor > UINT32_MAX - 0x2CCu ||
        !range_check(context, actor + 0x2C0u, 12u))
        return false;
    if (snapshot->kamome_target_valid != 0u) {
        for (uint8_t axis = 0u; axis < 3u; ++axis)
            if ((snapshot->kamome_target_position_bits[axis] &
                 0x7F800000u) == 0x7F800000u)
                return false;
    }

    for (uint8_t axis = 0u; axis < 3u; ++axis) {
        const uint32_t value = snapshot->kamome_target_valid != 0u
            ? snapshot->kamome_target_position_bits[axis] : 0u;
        write32(context, actor + 0x2C0u + axis * 4u, value);
    }
    return true;
}

bool bluewake_coop_kamome_motion_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationWrite8 write8,
    BlueWakeCoopAnimationWrite16 write16,
    BlueWakeCoopAnimationWrite32 write32) {
    const uint8_t required = BLUEWAKE_COOP_ACTOR_STATE_KAMOME;
    if (context == NULL || actor == 0u || snapshot == NULL ||
        range_check == NULL || write8 == NULL || write16 == NULL ||
        write32 == NULL ||
        snapshot->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
        (snapshot->state_flags & required) == 0u ||
        actor > UINT32_MAX - 0x2A8u ||
        !range_check(context, actor + 0x2A8u, 0x0Cu) ||
        (snapshot->kamome_forward_target_valid != 0u &&
         (!range_check(context, actor + 0x2CCu, 4u) ||
          (snapshot->kamome_forward_target_bits & 0x7F800000u) ==
              0x7F800000u)))
        return false;

    write16(context, actor + 0x2ACu,
            (uint16_t)snapshot->kamome_joint_rotations[0]);
    write16(context, actor + 0x2AEu,
            (uint16_t)snapshot->kamome_joint_rotations[1]);
    // These fields are persistent inside d_a_kamome. If an authoritative
    // snapshot leaves ACTION, retaining the previous action/targets on this
    // replica leaves its local behavior state stuck in the prior lifecycle.
    // The protocol zeroes these fields when ACTION is absent, so always
    // project them, including the transition back to the non-action state.
    write8(context, actor + 0x2A8u, snapshot->kamome_anim_state);
    write8(context, actor + 0x2A9u,
           (uint8_t)snapshot->kamome_move_state);
    write16(context, actor + 0x2B0u,
            (uint16_t)snapshot->kamome_joint_target_rotations[0]);
    write16(context, actor + 0x2B2u,
            (uint16_t)snapshot->kamome_joint_target_rotations[1]);
    // This optional field is authoritative too: retaining the last valid
    // speed target when a later snapshot omits it leaves the replica steering
    // from stale wildlife state. Zero is the protocol's absent-value default.
    write32(context, actor + 0x2CCu,
            snapshot->kamome_forward_target_valid != 0u
                ? snapshot->kamome_forward_target_bits : 0u);
    return true;
}

bool bluewake_coop_pig_behavior_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite16 write16,
    BlueWakeCoopAnimationWrite32 write32) {
    if (context == NULL || actor == 0u || snapshot == NULL ||
        range_check == NULL || read32 == NULL || write16 == NULL ||
        snapshot->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
        (snapshot->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) == 0u ||
        actor > UINT32_MAX - 0x4F8u ||
        !range_check(context, actor + 0x45Cu, 12u) ||
        !range_check(context, actor + 0x422u, 2u) ||
        !range_check(context, actor + 0x426u, 2u) ||
        !range_check(context, actor + 0x4F4u, 2u) ||
        !range_check(context, actor + 0x4F8u, 2u))
        return false;

    // GZLE01 f_op actor_status is at +0x1C4; CARRY is 0x00002000.
    // Validate this field before any state writes, then preserve other flags.
    if (!range_check(context, actor + 0x1C4u, 4u))
        return false;

    if (snapshot->pig_behavior == 0u) {
        if (snapshot->pig_mode < 0 || snapshot->pig_mode > 6 ||
            snapshot->pig_wander_timer < 0 ||
            snapshot->pig_wander_timer > 100 ||
            (snapshot->pig_mode == 6 &&
             snapshot->pig_wander_timer != 0) ||
            snapshot->pig_swim_phase != 0 ||
            snapshot->pig_swim_timer != 0 ||
            snapshot->pig_swim_surface_state != 0u ||
            !range_check(context, actor + 0x41Eu, 2u) ||
            !range_check(context, actor + 0x420u, 8u))
            return false;
    } else if (snapshot->pig_behavior == 1u) {
        if (!bluewake_coop_pig_carry_mode_valid(snapshot->pig_mode) ||
            snapshot->pig_carrier_player < 1u ||
            snapshot->pig_carrier_player > BLUEWAKE_COOP_PLAYERS ||
            snapshot->pig_wander_timer != 0 ||
            snapshot->pig_swim_phase != 0 ||
            snapshot->pig_swim_timer != 0 ||
            snapshot->pig_swim_surface_state != 0u ||
            !range_check(context, actor + 0x41Eu, 4u))
            return false;
    } else if (snapshot->pig_behavior == 2u) {
        if (snapshot->pig_mode < 0x14 || snapshot->pig_mode > 0x19 ||
            snapshot->pig_carrier_player != 0u ||
            snapshot->pig_target_yaw != 0 ||
            snapshot->pig_wander_timer != 0 ||
            snapshot->pig_swim_timer < 0 ||
            snapshot->pig_swim_timer > 30 ||
            snapshot->pig_swim_surface_state > 1u ||
            snapshot->pig_target_valid != 0u ||
            snapshot->pig_target_position_bits[0] != 0u ||
            snapshot->pig_target_position_bits[1] != 0u ||
            snapshot->pig_target_position_bits[2] != 0u ||
            !range_check(context, actor + 0x41Eu, 4u) ||
            !range_check(context, actor + 0x432u, 2u) ||
            !range_check(context, actor + 0x436u, 2u) ||
            !range_check(context, actor + 0x440u, 2u))
            return false;
    } else if (snapshot->pig_behavior == 3u) {
        if (!bluewake_coop_pig_combat_mode_valid(snapshot->pig_mode) ||
            snapshot->pig_carrier_player != 0u ||
            snapshot->pig_target_yaw != 0 ||
            snapshot->pig_wander_timer != 0 ||
            snapshot->pig_swim_phase != 0 ||
            snapshot->pig_swim_timer != 0 ||
            snapshot->pig_swim_surface_state != 0u ||
            snapshot->pig_combat_flash_blend_q8_8 > 256u ||
            snapshot->pig_target_valid != 0u ||
            actor > UINT32_MAX - 0x4B4u || write32 == NULL ||
            !range_check(context, actor + 0x41Eu, 4u) ||
            !range_check(context, actor + 0x44Cu, 2u) ||
            !range_check(context, actor + 0x4B0u, 4u))
            return false;
    } else if (snapshot->pig_behavior ==
               BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL) {
        if (snapshot->pig_mode < 0x28 || snapshot->pig_mode > 0x31 ||
            snapshot->pig_carrier_player != 0u ||
            snapshot->pig_target_valid != 0u ||
            snapshot->pig_swim_phase != 0 ||
            snapshot->pig_swim_timer != 0 ||
            snapshot->pig_swim_surface_state != 0u ||
            snapshot->pig_combat_flash_phase != 0 ||
            snapshot->pig_combat_flash_blend_q8_8 != 0u ||
            (snapshot->pig_mode <= 0x2B &&
             snapshot->pig_feed_bait_actor_id == 0u) ||
            (snapshot->pig_mode >= 0x2C &&
             snapshot->pig_feed_bait_actor_id != 0u) ||
            !range_check(context, actor + 0x41Eu, 4u))
            return false;
    } else {
        return false;
    }

    if (snapshot->pig_behavior == 0u &&
        snapshot->pig_target_valid != 0u) {
        if (write32 == NULL)
            return false;
        for (unsigned axis = 0u; axis < 3u; ++axis)
            if ((snapshot->pig_target_position_bits[axis] & 0x7F800000u) ==
                0x7F800000u)
                return false;
    }

    // Validate all destinations and values before the first write. A replica
    // receives bounded pig state but doesn't run carry_move or swim_move,
    // which consult local-player relationships and local collision/effects.
    const uint32_t actor_status = read32(context, actor + 0x1C4u);
    const uint32_t projected_status = snapshot->pig_behavior == 1u
        ? actor_status | 0x00002000u
        : actor_status & ~0x00002000u;
    write32(context, actor + 0x1C4u, projected_status);
    write16(context, actor + 0x41Eu,
            snapshot->pig_behavior ==
                BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL
                    ? 4u : snapshot->pig_behavior);
    write16(context, actor + 0x420u, (uint16_t)snapshot->pig_mode);
    // These two values belong to normal roaming. Clear them in other states
    // so an old roam target/timer cannot leak through a replica transition.
    write16(context, actor + 0x422u,
            snapshot->pig_behavior == 0u
                ? (uint16_t)snapshot->pig_target_yaw : 0u);
    write16(context, actor + 0x426u,
            snapshot->pig_behavior == 0u
                ? (uint16_t)snapshot->pig_wander_timer : 0u);
    // draw_SUB always applies these model tilts, including after Link releases
    // the pig. Replicas skip retail AI, so project their values for every pig
    // behavior rather than leaving the previous carried pose stuck locally.
    write16(context, actor + 0x4F4u,
            (uint16_t)snapshot->pig_carry_tilt_x);
    write16(context, actor + 0x4F8u,
            (uint16_t)snapshot->pig_carry_tilt_z);
    if (snapshot->pig_behavior == 0u) {
        // Mode 6 is valid only with a zero wander timer, already projected
        // above along with the normal-mode-only yaw.
    } else if (snapshot->pig_behavior == 1u) {
        // pig draw_SUB applies m4F4.x/z after the actor transform. Project
        // only those visual angles; never invoke native carry logic or write
        // Link's process-local held-actor record on this replica.
    } else if (snapshot->pig_behavior == 2u) {
        write16(context, actor + 0x432u,
                (uint16_t)snapshot->pig_swim_timer);
        write16(context, actor + 0x436u,
                (uint16_t)snapshot->pig_swim_phase);
        write16(context, actor + 0x440u,
                snapshot->pig_swim_surface_state);
    } else if (snapshot->pig_behavior == 3u) {
        const float blend = (float)snapshot->pig_combat_flash_blend_q8_8 /
                            256.0f;
        uint32_t blend_bits;
        memcpy(&blend_bits, &blend, sizeof(blend_bits));
        write16(context, actor + 0x44Cu,
                (uint16_t)snapshot->pig_combat_flash_phase);
        write32(context, actor + 0x4B0u, blend_bits);
    } else if (snapshot->pig_behavior ==
               BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL) {
        // m41E/m420 and the animation frame provide visual projection only.
        // Native esa_demo_move, camera/events, bait deletion, and rewards are
        // deliberately never executed on replica clients.
    }
    // m45C is the pig's roaming destination. Keep it aligned with the
    // authoritative optional field: retaining a previous destination when
    // the current snapshot omits it lets stale local state survive a mode
    // transition or a temporarily invalid source value.
    for (unsigned axis = 0u; axis < 3u; ++axis)
        write32(context, actor + 0x45Cu + axis * 4u,
                snapshot->pig_behavior == 0u &&
                        snapshot->pig_target_valid != 0u
                    ? snapshot->pig_target_position_bits[axis] : 0u);
    return true;
}

bool bluewake_coop_pig_unclassified_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite16 write16,
    BlueWakeCoopAnimationWrite32 write32) {
    // When the authority cannot classify a pig state it publishes neutral
    // action fields. Replicas skip pig AI, so any previously projected
    // behavior (not only CARRY) must be cleared or the old action remains
    // stuck indefinitely. Leave unrelated, unrecognized local values alone.
    if (context == NULL || actor == 0u || snapshot == NULL ||
        snapshot->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
        (snapshot->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u ||
        range_check == NULL || read32 == NULL || write16 == NULL ||
        write32 == NULL || actor > UINT32_MAX - 0x4F8u ||
        !range_check(context, actor + 0x1C4u, 4u) ||
        !range_check(context, actor + 0x41Eu, 4u))
        return false;
    const uint32_t actor_status = read32(context, actor + 0x1C4u);
    const uint16_t previous_behavior = (uint16_t)(
        read32(context, actor + 0x41Eu) >> 16u);
    const bool was_carried = (actor_status & 0x00002000u) != 0u;
    if (!was_carried && (previous_behavior == 0u ||
            previous_behavior >
                BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL))
        return true;
    if (!range_check(context, actor + 0x41Eu, 4u) ||
        !range_check(context, actor + 0x422u, 2u) ||
        !range_check(context, actor + 0x426u, 2u) ||
        !range_check(context, actor + 0x45Cu, 12u) ||
        !range_check(context, actor + 0x4F4u, 2u) ||
        !range_check(context, actor + 0x4F8u, 2u))
        return false;
    if (was_carried)
        write32(context, actor + 0x1C4u, actor_status & ~0x00002000u);
    // Project the same neutral state used by the authority for any
    // unclassified transition, including combat/swim/feed -> unknown.
    write16(context, actor + 0x41Eu, 0u);
    write16(context, actor + 0x420u, 0u);
    write16(context, actor + 0x422u, 0u);
    write16(context, actor + 0x426u, 0u);
    for (unsigned axis = 0u; axis < 3u; ++axis)
        write32(context, actor + 0x45Cu + axis * 4u, 0u);
    write16(context, actor + 0x4F4u,
            (uint16_t)snapshot->pig_carry_tilt_x);
    write16(context, actor + 0x4F8u,
            (uint16_t)snapshot->pig_carry_tilt_z);
    return true;
}


bool bluewake_coop_kamome_animation_matches(
    bool local_cache_valid, uint16_t local_clip, uint8_t local_loop_mode,
    int8_t local_speed_q4_4, uint8_t local_morph_frames,
    uint8_t local_sound_animation,
    const BlueWakeCoopActorSnapshot* authoritative) {
    return local_cache_valid && authoritative != NULL &&
           authoritative->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
           (authoritative->state_flags &
            BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION) != 0u &&
           local_clip == authoritative->kamome_animation_clip &&
           local_loop_mode == authoritative->kamome_animation_loop_mode &&
           local_speed_q4_4 ==
               authoritative->kamome_animation_speed_q4_4 &&
           local_morph_frames ==
               authoritative->kamome_animation_morph_frames &&
           local_sound_animation == authoritative->kamome_sound_animation;
}

static bool resolve_frame_address(void* context, uint32_t actor,
                                  uint16_t profile,
                                  BlueWakeCoopAnimationRangeCheck range_check,
                                  BlueWakeCoopAnimationRead32 read32,
                                  uint32_t* frame_address_out) {
    if (actor == 0u || range_check == NULL || read32 == NULL ||
        frame_address_out == NULL)
        return false;

    uint32_t pointer_offset;
    uint32_t frame_offset;
    if (profile == BLUEWAKE_COOP_TBOX_PROFILE) {
        pointer_offset = TBOX_CONTROLLER_POINTER;
        frame_offset = TBOX_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_KEESE_PROFILE) {
        // GZLE01 ki_class::mpMorf is at actor +0x2B4 and uses the standard
        // mDoExt_McaMorf/J3DFrameCtrl layout.
        pointer_offset = 0x2B4u;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_MORTH_PROFILE) {
        // GZLE01 ks_class::mpBodyMorf is at actor +0x2B4 and uses the same
        // mDoExt_McaMorf/J3DFrameCtrl layout.
        pointer_offset = MORTH_BODY_MORF_POINTER;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_CHUCHU_PROFILE) {
        // d_a_cc.h: cc_class::m2B4 is its primary mDoExt_McaMorf.
        pointer_offset = CHUCHU_MORF_POINTER;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_BOKOBLIN_PROFILE) {
        pointer_offset = BOKOBLIN_MORF_POINTER;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_KARGAROC_PROFILE) {
        // ZeldaRET GZLE01 d_a_bb.h: bb_class::mpMorf is at actor +0x2B4.
        pointer_offset = 0x2B4u;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_PEAHAT_PROFILE) {
        // ZeldaRET d_a_ph.h: ph_class::mpBodyMorf is at actor +0x2BC.
        pointer_offset = 0x2BCu;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_MOBLIN_PROFILE) {
        // ZeldaRET GZLE01 d_a_mo2.h: mo2_class::mpMorf is at actor +0x2C4.
        pointer_offset = MOBLIN_BODY_MORF_POINTER;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_DARKNUT_PROFILE) {
        // ZeldaRET GZLE01 d_a_tn.h: tn_class::mpBodyMorf is at actor +0x2C4.
        pointer_offset = DARKNUT_MORF_POINTER;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_KAMOME_PROFILE) {
        // d_a_kamome.h: kamome_class::mpMorf at actor +0x298.
        pointer_offset = 0x298u;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_RAT_PROFILE) {
        // Retail d_a_nz::CreateInit uses actor +0x2B8 as its morf object.
        pointer_offset = 0x2B8u;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_CRAB_PROFILE) {
        // Retail d_a_kn uses mDoExt_McaMorf at actor +0x2B8.
        pointer_offset = 0x2B8u;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_PIG_PROFILE) {
        // GZLE01 f_pc_name.h names profile 0x00DD KB (Pig); d_a_kb.h
        // places its mDoExt_McaMorf at actor +0x3FC.
        pointer_offset = PIG_MORF_POINTER;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_ARMOS_PROFILE) {
        // d_a_am2.h: am2_class::mpMorf at actor +0x2B8.
        pointer_offset = 0x2B8u;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_WIZZROBE_PROFILE) {
        // d_a_wz.h: wz_class::m2B4 is its primary mDoExt_McaMorf.
        pointer_offset = 0x2B4u;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_REDEAD_PROFILE) {
        // GZLE01 d_a_rd.h: daRd_c::mpMorf is at actor +0x2D0 and uses the
        // standard mDoExt_McaMorf/J3DFrameCtrl layout below.
        pointer_offset = REDEAD_MORF_POINTER;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_GYORG_PROFILE) {
        // ZeldaRET GZLE01 d_a_gy.h: daGy_c::mpMorf is at actor +0x2D4.
        pointer_offset = GYORG_MORF_POINTER;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_MOLGERA_PROFILE) {
        // ZeldaRET GZLE01 d_a_bwd.h: bwd_class::mpHeadMorf is at +0x2C0.
        // The boss's segmented body has separate controllers and is not
        // represented by this head-frame projection.
        pointer_offset = MOLGERA_HEAD_MORF_POINTER;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else if (profile == BLUEWAKE_COOP_STALFOS_PROFILE) {
        // ZeldaRET GZLE01 st_class::mpMorf is the body controller at +0x2BC.
        pointer_offset = 0x2BCu;
        frame_offset = MCA_MORF_FRAME_OFFSET;
    } else {
        return false;
    }
    if (actor > UINT32_MAX - pointer_offset ||
        !range_check(context, actor + pointer_offset, sizeof(uint32_t)))
        return false;
    const uint32_t controller = read32(context, actor + pointer_offset);
    if (controller == 0u || controller > UINT32_MAX - frame_offset)
        return false;
    const uint32_t frame_address = controller + frame_offset;
    if (!range_check(context, frame_address, sizeof(uint32_t)))
        return false;
    *frame_address_out = frame_address;
    return true;
}

bool bluewake_coop_actor_animation_frame_read(
    void* context, uint32_t actor, uint16_t profile, uint32_t* frame_bits_out,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32) {
    uint32_t frame_address;
    if (frame_bits_out == NULL ||
        !resolve_frame_address(context, actor, profile, range_check, read32,
                               &frame_address))
        return false;
    const uint32_t frame_bits = read32(context, frame_address);
    if ((frame_bits & 0x7F800000u) == 0x7F800000u)
        return false;
    *frame_bits_out = frame_bits;
    return true;
}

bool bluewake_coop_actor_animation_frame_write(
    void* context, uint32_t actor, uint16_t profile, uint32_t frame_bits,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite32 write32) {
    uint32_t frame_address;
    if ((frame_bits & 0x7F800000u) == 0x7F800000u || write32 == NULL ||
        !resolve_frame_address(context, actor, profile, range_check, read32,
                               &frame_address))
        return false;
    write32(context, frame_address, frame_bits);
    return true;
}

static bool resolve_peahat_propeller_frame_address(
    void* context, uint32_t actor,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32, uint32_t* frame_address_out) {
    const uint32_t morf_offset = 0x2B8u;
    if (context == NULL || actor == 0u || range_check == NULL ||
        read32 == NULL || frame_address_out == NULL ||
        actor > UINT32_MAX - morf_offset ||
        !range_check(context, actor + morf_offset, 4u))
        return false;
    const uint32_t morf = read32(context, actor + morf_offset);
    if (morf == 0u || morf > UINT32_MAX - MCA_MORF_FRAME_OFFSET ||
        !range_check(context, morf + MCA_MORF_FRAME_OFFSET, 4u))
        return false;
    *frame_address_out = morf + MCA_MORF_FRAME_OFFSET;
    return true;
}

bool bluewake_coop_peahat_propeller_frame_read(
    void* context, uint32_t actor, uint32_t* frame_bits_out,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32) {
    uint32_t address;
    if (frame_bits_out == NULL ||
        !resolve_peahat_propeller_frame_address(context, actor, range_check,
                                                read32, &address))
        return false;
    const uint32_t bits = read32(context, address);
    if ((bits & 0x7F800000u) == 0x7F800000u)
        return false;
    *frame_bits_out = bits;
    return true;
}

bool bluewake_coop_peahat_propeller_frame_write(
    void* context, uint32_t actor, uint32_t frame_bits,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite32 write32) {
    uint32_t address;
    if ((frame_bits & 0x7F800000u) == 0x7F800000u || write32 == NULL ||
        !resolve_peahat_propeller_frame_address(context, actor, range_check,
                                                read32, &address))
        return false;
    write32(context, address, frame_bits);
    return true;
}

static bool resolve_chuchu_death_frame_address(
    void* context, uint32_t actor,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32, uint32_t* frame_address_out) {
    if (context == NULL || actor == 0u || range_check == NULL ||
        read32 == NULL || frame_address_out == NULL ||
        actor > UINT32_MAX - CHUCHU_DEATH_MORF_POINTER ||
        !range_check(context, actor + CHUCHU_DEATH_MORF_POINTER, 4u))
        return false;
    const uint32_t morf =
        read32(context, actor + CHUCHU_DEATH_MORF_POINTER);
    if (morf == 0u || morf > UINT32_MAX - MCA_MORF_FRAME_OFFSET ||
        !range_check(context, morf + MCA_MORF_FRAME_OFFSET, 4u))
        return false;
    *frame_address_out = morf + MCA_MORF_FRAME_OFFSET;
    return true;
}

bool bluewake_coop_chuchu_death_animation_frame_read(
    void* context, uint32_t actor, uint32_t* frame_bits_out,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32) {
    uint32_t address;
    if (frame_bits_out == NULL ||
        !resolve_chuchu_death_frame_address(context, actor, range_check,
                                            read32, &address))
        return false;
    const uint32_t bits = read32(context, address);
    if ((bits & 0x7F800000u) == 0x7F800000u)
        return false;
    *frame_bits_out = bits;
    return true;
}

bool bluewake_coop_chuchu_death_animation_frame_write(
    void* context, uint32_t actor, uint32_t frame_bits,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite32 write32) {
    uint32_t address;
    if ((frame_bits & 0x7F800000u) == 0x7F800000u || write32 == NULL ||
        !resolve_chuchu_death_frame_address(context, actor, range_check,
                                            read32, &address))
        return false;
    write32(context, address, frame_bits);
    return true;
}

static bool resolve_stalfos_head_frame_address(
    void* context, uint32_t actor,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32, uint32_t* address_out) {
    if (context == NULL || actor == 0u || range_check == NULL ||
        read32 == NULL || address_out == NULL ||
        actor > UINT32_MAX - 0x2C0u ||
        !range_check(context, actor + 0x2C0u, 4u))
        return false;
    const uint32_t morf = read32(context, actor + 0x2C0u);
    if (morf == 0u || morf > UINT32_MAX - MCA_MORF_FRAME_OFFSET ||
        !range_check(context, morf + MCA_MORF_FRAME_OFFSET, 4u))
        return false;
    *address_out = morf + MCA_MORF_FRAME_OFFSET;
    return true;
}

bool bluewake_coop_stalfos_head_animation_frame_read(
    void* context, uint32_t actor, uint32_t* frame_bits_out,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32) {
    uint32_t address;
    if (frame_bits_out == NULL ||
        !resolve_stalfos_head_frame_address(context, actor, range_check,
                                            read32, &address))
        return false;
    const uint32_t bits = read32(context, address);
    if ((bits & 0x7F800000u) == 0x7F800000u)
        return false;
    *frame_bits_out = bits;
    return true;
}

bool bluewake_coop_stalfos_head_animation_frame_write(
    void* context, uint32_t actor, uint32_t frame_bits,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite32 write32) {
    uint32_t address;
    if ((frame_bits & 0x7F800000u) == 0x7F800000u || write32 == NULL ||
        !resolve_stalfos_head_frame_address(context, actor, range_check,
                                            read32, &address))
        return false;
    write32(context, address, frame_bits);
    return true;
}
