// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_ACTOR_ANIMATION_H
#define BLUEWAKE_COOP_ACTOR_ANIMATION_H

#include <stdbool.h>
#include <stdint.h>
#include "coop_protocol.h"

typedef bool (*BlueWakeCoopAnimationRangeCheck)(void* context,
                                                uint32_t address,
                                                uint32_t size);
typedef uint32_t (*BlueWakeCoopAnimationRead32)(void* context,
                                               uint32_t address);
typedef uint16_t (*BlueWakeCoopAnimationRead16)(void* context,
                                               uint32_t address);
typedef uint8_t (*BlueWakeCoopAnimationRead8)(void* context,
                                             uint32_t address);
typedef void (*BlueWakeCoopAnimationWrite8)(void* context,
                                            uint32_t address,
                                            uint8_t value);
typedef void (*BlueWakeCoopAnimationWrite16)(void* context,
                                             uint32_t address,
                                             uint16_t value);
typedef void (*BlueWakeCoopAnimationWrite32)(void* context,
                                             uint32_t address,
                                             uint32_t value);

enum {
    BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_NONE = 0,
    BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_BODY = 1,
    BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_HEAD = 2,
    BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_AMBIGUOUS = 3
};

// Identifies which Stalfos component owns a shared mDoExt_McaMorf pointer.
// Ambiguous matches are rejected so a recycled/aliased pointer cannot update
// the wrong component's animation cache.
uint8_t bluewake_coop_stalfos_animation_morf_component(
    uint16_t profile, uint32_t morf, uint32_t body_morf, uint32_t head_morf);

// Applies the crab movement fields that are stable actor state. Values are
// written only when they differ from guest memory, avoiding redundant guest
// writes on every relay update. Animation callbacks and one-shot effects stay
// in the caller because they have asynchronous lifecycle behavior.
bool bluewake_coop_crab_motion_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead8 read8,
    BlueWakeCoopAnimationRead16 read16,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite8 write8,
    BlueWakeCoopAnimationWrite16 write16,
    BlueWakeCoopAnimationWrite32 write32);

// Frame snapshots are authoritative for most actor types. Moblin replicas
// with both clip and playback metadata and Bokoblin death replicas advance
// locally; repeatedly writing the headless simulator's render-stale frame
// would pin or rewind those animations. Playback settings without clip
// metadata do not replace the frame.
bool bluewake_coop_actor_animation_snapshot_should_apply(
    uint16_t profile, uint8_t state_flags);

// Applies a Kamome's authoritative steering target. An absent target clears
// all three local coordinates so a previous local target cannot persist.
bool bluewake_coop_kamome_target_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationWrite32 write32);

// Applies the process-local Kamome action/pose values carried by one
// authoritative snapshot. All memory accesses are range-checked and no guest
// pointers are serialized. Returns false if the snapshot or memory is invalid.
bool bluewake_coop_kamome_motion_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationWrite8 write8,
    BlueWakeCoopAnimationWrite16 write16,
    BlueWakeCoopAnimationWrite32 write32);

// Applies ordinary roaming or the bounded swimming visual state. Carry,
// anger, and feeding/event states require actor relationships and side-effect
// authority that this scalar snapshot does not provide.
bool bluewake_coop_pig_behavior_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite16 write16,
    BlueWakeCoopAnimationWrite32 write32);

// Clears previously projected pig behavior when the authority cannot
// classify the next state. Unrelated actor-status bits are preserved.
bool bluewake_coop_pig_unclassified_snapshot_apply(
    void* context, uint32_t actor,
    const BlueWakeCoopActorSnapshot* snapshot,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite16 write16,
    BlueWakeCoopAnimationWrite32 write32);

// True only when an initialized local Kamome animation cache exactly matches
// the authoritative clip/playback/resource metadata. A false result means
// the client apply path should schedule local animation initialization.
bool bluewake_coop_kamome_animation_matches(
    bool local_cache_valid, uint16_t local_clip, uint8_t local_loop_mode,
    int8_t local_speed_q4_4, uint8_t local_morph_frames,
    uint8_t local_sound_animation,
    const BlueWakeCoopActorSnapshot* authoritative);

// Reads/writes the profile-specific animation frame through pointers owned by
// the current guest process. The pointers are never returned or serialized.
bool bluewake_coop_actor_animation_frame_read(
    void* context, uint32_t actor, uint16_t profile, uint32_t* frame_bits_out,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32);
bool bluewake_coop_actor_animation_frame_write(
    void* context, uint32_t actor, uint16_t profile, uint32_t frame_bits,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite32 write32);

// ChuChu's death BCK is played by its secondary mDoExt_McaMorf at actor
// +0x2BC. This remains a local pointer and is only exposed as finite frame bits.
bool bluewake_coop_chuchu_death_animation_frame_read(
    void* context, uint32_t actor, uint32_t* frame_bits_out,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32);
bool bluewake_coop_chuchu_death_animation_frame_write(
    void* context, uint32_t actor, uint32_t frame_bits,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite32 write32);

// Peahat has independent body (+0x2BC) and propeller (+0x2B8) morfs. The
// ordinary actor frame helpers track the body; these track the propeller.
bool bluewake_coop_peahat_propeller_frame_read(
    void* context, uint32_t actor, uint32_t* frame_bits_out,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32);
bool bluewake_coop_peahat_propeller_frame_write(
    void* context, uint32_t actor, uint32_t frame_bits,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite32 write32);

bool bluewake_coop_stalfos_head_animation_frame_read(
    void* context, uint32_t actor, uint32_t* frame_bits_out,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32);
bool bluewake_coop_stalfos_head_animation_frame_write(
    void* context, uint32_t actor, uint32_t frame_bits,
    BlueWakeCoopAnimationRangeCheck range_check,
    BlueWakeCoopAnimationRead32 read32,
    BlueWakeCoopAnimationWrite32 write32);

#endif
