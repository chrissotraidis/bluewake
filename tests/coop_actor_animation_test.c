// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_animation.h"

#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

enum { GUEST_BASE = 0x80000000u, GUEST_BYTES = 0x1000u };

typedef struct FakeGuest {
    uint8_t bytes[GUEST_BYTES];
    uint32_t reads;
    uint32_t writes;
} FakeGuest;

static bool range_check(void* context, uint32_t address, uint32_t size) {
    FakeGuest* guest = (FakeGuest*)context;
    if (guest == NULL || address < GUEST_BASE || size > GUEST_BYTES)
        return false;
    const uint32_t offset = address - GUEST_BASE;
    return offset <= GUEST_BYTES - size;
}

static uint32_t read32(void* context, uint32_t address) {
    FakeGuest* guest = (FakeGuest*)context;
    assert(range_check(context, address, 4u));
    const uint8_t* bytes = &guest->bytes[address - GUEST_BASE];
    ++guest->reads;
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) | bytes[3];
}

static uint8_t read8(void* context, uint32_t address) {
    FakeGuest* guest = (FakeGuest*)context;
    assert(range_check(context, address, 1u));
    ++guest->reads;
    return guest->bytes[address - GUEST_BASE];
}

static uint16_t read16(const FakeGuest* guest, uint32_t address) {
    assert(range_check((void*)guest, address, 2u));
    const uint8_t* bytes = &guest->bytes[address - GUEST_BASE];
    return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
}

static uint16_t read16_context(void* context, uint32_t address) {
    FakeGuest* guest = (FakeGuest*)context;
    assert(range_check(context, address, 2u));
    ++guest->reads;
    return read16(guest, address);
}

static void write8(void* context, uint32_t address, uint8_t value) {
    FakeGuest* guest = (FakeGuest*)context;
    assert(range_check(context, address, 1u));
    guest->bytes[address - GUEST_BASE] = value;
    ++guest->writes;
}

static void write16(void* context, uint32_t address, uint16_t value) {
    FakeGuest* guest = (FakeGuest*)context;
    assert(range_check(context, address, 2u));
    uint8_t* bytes = &guest->bytes[address - GUEST_BASE];
    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)value;
    ++guest->writes;
}

static void write32(void* context, uint32_t address, uint32_t value) {
    FakeGuest* guest = (FakeGuest*)context;
    assert(range_check(context, address, 4u));
    uint8_t* bytes = &guest->bytes[address - GUEST_BASE];
    bytes[0] = (uint8_t)(value >> 24);
    bytes[1] = (uint8_t)(value >> 16);
    bytes[2] = (uint8_t)(value >> 8);
    bytes[3] = (uint8_t)value;
    ++guest->writes;
}

static void test_pig_combat_to_unclassified_transition(void) {
    FakeGuest guest = {0};
    const uint32_t actor = GUEST_BASE + 0x100u;
    BlueWakeCoopActorSnapshot snapshot = {0};
    snapshot.profile_name = BLUEWAKE_COOP_PIG_PROFILE;

    write32(&guest, actor + 0x1C4u, 0xA5A50001u);
    write16(&guest, actor + 0x41Eu, 3u);
    write16(&guest, actor + 0x420u, 0x21u);
    write16(&guest, actor + 0x422u, 0x1234u);
    write16(&guest, actor + 0x426u, 42u);
    write32(&guest, actor + 0x45Cu, 0x447A1005u);
    write16(&guest, actor + 0x4F4u, 0x1357u);
    write16(&guest, actor + 0x4F8u, 0x2468u);

    const uint32_t before = guest.writes;
    assert(bluewake_coop_pig_unclassified_snapshot_apply(
        &guest, actor, &snapshot, range_check, read32, write16, write32));
    assert(read32(&guest, actor + 0x1C4u) == 0xA5A50001u);
    assert(guest.writes == before + 9u);
    assert(read16(&guest, actor + 0x41Eu) == 0u);
    assert(read16(&guest, actor + 0x420u) == 0u);
    assert(read16(&guest, actor + 0x422u) == 0u);
    assert(read16(&guest, actor + 0x426u) == 0u);
    assert(read32(&guest, actor + 0x45Cu) == 0u);
    assert(read16(&guest, actor + 0x4F4u) == 0u);
    assert(read16(&guest, actor + 0x4F8u) == 0u);

    const uint32_t after_transition = guest.writes;
    assert(bluewake_coop_pig_unclassified_snapshot_apply(
        &guest, actor, &snapshot, range_check, read32, write16, write32));
    assert(guest.writes == after_transition);
}

int main(int argc, char** argv) {
    test_pig_combat_to_unclassified_transition();
    if (argc == 2 && strcmp(argv[1], "--pig-unclassified-transition") == 0) {
        return 0;
    }
    assert(bluewake_coop_stalfos_animation_morf_component(
        BLUEWAKE_COOP_STALFOS_PROFILE, 0x80001000u, 0x80001000u,
        0x80002000u) == BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_BODY);
    assert(bluewake_coop_stalfos_animation_morf_component(
        BLUEWAKE_COOP_STALFOS_PROFILE, 0x80002000u, 0x80001000u,
        0x80002000u) == BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_HEAD);
    assert(bluewake_coop_stalfos_animation_morf_component(
        BLUEWAKE_COOP_STALFOS_PROFILE, 0x80003000u, 0x80001000u,
        0x80002000u) == BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_NONE);
    assert(bluewake_coop_stalfos_animation_morf_component(
        BLUEWAKE_COOP_STALFOS_PROFILE, 0x80001000u, 0x80001000u,
        0x80001000u) == BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_AMBIGUOUS);
    assert(bluewake_coop_stalfos_animation_morf_component(
        BLUEWAKE_COOP_RAT_PROFILE, 0x80001000u, 0x80001000u,
        0x80002000u) == BLUEWAKE_COOP_STALFOS_ANIMATION_MORF_NONE);

    {
        FakeGuest guest = {0};
        const uint32_t actor = GUEST_BASE + 0x100u;
        BlueWakeCoopActorSnapshot crab = {0};
        crab.profile_name = BLUEWAKE_COOP_CRAB_PROFILE;
        crab.state_flags = BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION;
        crab.crab_movement_mode = 4u;
        crab.crab_water_state = 1u;
        crab.crab_burrow_state = 0u;
        crab.crab_state = 7u;
        crab.crab_timers[0] = 10;
        crab.crab_timers[1] = -3;
        crab.crab_target_yaw = 120;
        crab.crab_turn_step = 8;
        crab.crab_vertical_offset_bits = 0x41200000u;
        assert(bluewake_coop_crab_motion_snapshot_apply(
            &guest, actor, &crab, range_check, read8, read16_context, read32,
            write8, write16, write32));
        const uint32_t changed_writes = guest.writes;
        assert(changed_writes == 8u);
        assert(bluewake_coop_crab_motion_snapshot_apply(
            &guest, actor, &crab, range_check, read8, read16_context, read32,
            write8, write16, write32));
        assert(guest.writes == changed_writes);
        crab.crab_movement_mode = 5u;
        assert(bluewake_coop_crab_motion_snapshot_apply(
            &guest, actor, &crab, range_check, read8, read16_context, read32,
            write8, write16, write32));
        assert(guest.writes == changed_writes + 1u);
        const uint32_t writes_before_invalid = guest.writes;
        crab.state_flags = 0u;
        crab.crab_movement_mode = 6u;
        assert(!bluewake_coop_crab_motion_snapshot_apply(
            &guest, actor, &crab, range_check, read8, read16_context, read32,
            write8, write16, write32));
        assert(guest.writes == writes_before_invalid);
        crab.state_flags = BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION;
        crab.profile_name = BLUEWAKE_COOP_PIG_PROFILE;
        assert(!bluewake_coop_crab_motion_snapshot_apply(
            &guest, actor, &crab, range_check, read8, read16_context, read32,
            write8, write16, write32));
        assert(guest.writes == writes_before_invalid);

        // The final target-yaw range check fails after earlier actor fields
        // would individually fit. Rejection must happen before any write.
        crab.profile_name = BLUEWAKE_COOP_CRAB_PROFILE;
        const uint32_t near_end_actor =
            GUEST_BASE + GUEST_BYTES - 0x2D2u;
        assert(!bluewake_coop_crab_motion_snapshot_apply(
            &guest, near_end_actor, &crab, range_check, read8,
            read16_context, read32, write8, write16, write32));
        assert(guest.writes == writes_before_invalid);
    }
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_CHUCHU_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME));
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_KEESE_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME));
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_MORTH_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME));
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_STALFOS_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME));
    // Kamome's motion is authoritative, but its body animation still needs
    // the replicated frame when a clip has already been initialized.
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_KAMOME_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME));
    // GZLE01's Pig profile (KB, 0x00DD) uses the generic authoritative
    // animation-frame path once its profile-specific morf pointer is valid.
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_PIG_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME));
    assert(!bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_MOBLIN_PROFILE, 0u));
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_MOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME));
    // Playback settings can be present without the separate clip metadata
    // flag. In that protocol-valid case the authoritative frame is still
    // needed, because the replica has no clip metadata to advance locally.
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_MOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
            BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK));
    assert(!bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_MOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
            BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION |
            BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK));
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
            BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK));
    // Bokoblin and Darknut carry action state separately from their body
    // frame. Their supported frame snapshots must remain applicable when
    // the corresponding action flag is present; action-only snapshots do
    // not authorize a frame write.
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
            BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION));
    // A terminal Bokoblin death carries the seeded shared reaction state,
    // while each client advances its local death morf. Do not overwrite that
    // local frame with the simulator's render-stale frame on every snapshot.
    assert(!bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
            BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION |
            BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH));
    assert(!bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION));

    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_DARKNUT_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
            BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION));
    // Remote Darknut Execute is suppressed, so sampled authoritative frames
    // must apply both with and without captured clip metadata.
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_DARKNUT_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
            BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION));
    assert(bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_DARKNUT_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
            BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION |
            BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION));
    assert(!bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_DARKNUT_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION));
    assert(!bluewake_coop_actor_animation_snapshot_should_apply(
        BLUEWAKE_COOP_BOKOBLIN_PROFILE,
        BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION));

    FakeGuest guest = {0};
    const uint32_t actor = GUEST_BASE + 0x100u;
    const uint32_t controller = GUEST_BASE + 0x500u;
    const uint32_t tbox_pointer = actor + 0x2A4u;
    const uint32_t chuchu_pointer = actor + 0x2B4u;
    const uint32_t chuchu_death_pointer = actor + 0x2BCu;
    const uint32_t bokoblin_pointer = actor + 0x2BCu;
    const uint32_t moblin_pointer = actor + 0x2C4u;
    const uint32_t darknut_pointer = actor + 0x2C4u;
    const uint32_t rat_pointer = actor + 0x2B8u;
    const uint32_t darknut_adjacent_field = actor + 0x2C8u;
    const uint32_t kamome_pointer = actor + 0x298u;
    const uint32_t pig_pointer = actor + 0x3FCu;
    const uint32_t redead_pointer = actor + 0x2D0u;
    const uint32_t gyorg_pointer = actor + 0x2D4u;
    const uint32_t molgera_head_pointer = actor + 0x2C0u;
    const uint32_t stalfos_body_pointer = actor + 0x2BCu;
    const uint32_t stalfos_head_pointer = actor + 0x2C0u;
    write32(&guest, tbox_pointer, controller);
    write32(&guest, controller + 0x10u, 0x422A0000u);

    uint32_t frame = 0u;
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_TBOX_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x422A0000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_TBOX_PROFILE, 0x41A00000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x10u) == 0x41A00000u);

    // ChuChu's primary m2B4 is also an mDoExt_McaMorf, at +0x2B4.
    write32(&guest, chuchu_pointer, controller);
    write32(&guest, controller + 0x68u, 0x41C80000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_CHUCHU_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41C80000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_CHUCHU_PROFILE, 0x41D00000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41D00000u);

    // GZLE01 Stalfos body/head morfs are per-process pointers at +0x2BC/+0x2C0.
    write32(&guest, stalfos_body_pointer, controller);
    write32(&guest, stalfos_head_pointer, controller + 0x100u);
    write32(&guest, controller + 0x68u, 0x41F00000u);
    write32(&guest, controller + 0x100u + 0x68u, 0x42080000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_STALFOS_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41F00000u);
    assert(bluewake_coop_stalfos_head_animation_frame_read(
        &guest, actor, &frame, range_check, read32));
    assert(frame == 0x42080000u);
    assert(bluewake_coop_stalfos_head_animation_frame_write(
        &guest, actor, 0x42100000u, range_check, read32, write32));
    assert(read32(&guest, controller + 0x100u + 0x68u) == 0x42100000u);

    // The death BCK uses ChuChu's secondary morf at actor +0x2BC.
    write32(&guest, chuchu_death_pointer, controller);
    write32(&guest, controller + 0x68u, 0x42000000u);
    assert(bluewake_coop_chuchu_death_animation_frame_read(
        &guest, actor, &frame, range_check, read32));
    assert(frame == 0x42000000u);
    assert(bluewake_coop_chuchu_death_animation_frame_write(
        &guest, actor, 0x42100000u, range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x42100000u);

    // GZLE01 ki_class::mpMorf is at actor +0x2B4 and uses the same frame
    // controller layout as the other mDoExt_McaMorf-backed actors.
    write32(&guest, actor + 0x2B4u, controller);
    write32(&guest, controller + 0x68u, 0x41E00000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_KEESE_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41E00000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_KEESE_PROFILE, 0x41E80000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41E80000u);

    // GZLE01 ks_class::mpBodyMorf is also at actor +0x2B4; only its body
    // controller is shared, never the process-local eye/model pointers.
    write32(&guest, actor + 0x2B4u, controller);
    write32(&guest, controller + 0x68u, 0x41EA0000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_MORTH_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41EA0000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_MORTH_PROFILE, 0x41EC0000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41EC0000u);

    // Retail d_a_nz::CreateInit stores its mDoExt_McaMorf at actor +0x2B8.
    write32(&guest, rat_pointer, controller);
    write32(&guest, controller + 0x68u, 0x41F40000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_RAT_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41F40000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_RAT_PROFILE, 0x41F80000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41F80000u);

    // Retail d_a_kn::mpMorf is at actor +0x2B8, matching the audited
    // GZLE01 actor layout. Frame projection must use that controller.
    write32(&guest, rat_pointer, controller);
    write32(&guest, controller + 0x68u, 0x41FA0000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_CRAB_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41FA0000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_CRAB_PROFILE, 0x41FC0000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41FC0000u);

    // The Bokoblin uses a different actor field and its own mDoExt_McaMorf.
    write32(&guest, bokoblin_pointer, controller);
    write32(&guest, controller + 0x68u, 0x41400000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_BOKOBLIN_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41400000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0x41800000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41800000u);

    // The Moblin's body uses its own actor member but the same McaMorf frame
    // control layout; never copy its process-local pointer to the wire.
    write32(&guest, moblin_pointer, controller);
    write32(&guest, controller + 0x68u, 0x420C0000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_MOBLIN_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x420C0000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_MOBLIN_PROFILE, 0x42200000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x42200000u);

    const uint32_t writes_before_null_moblin = guest.writes;
    write32(&guest, moblin_pointer, 0u);
    const uint32_t writes_after_null_moblin_pointer = guest.writes;
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_MOBLIN_PROFILE, &frame,
        range_check, read32));
    assert(!bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_MOBLIN_PROFILE, 0x42280000u,
        range_check, read32, write32));
    assert(guest.writes == writes_after_null_moblin_pointer);
    assert(writes_after_null_moblin_pointer == writes_before_null_moblin + 1u);

    const uint32_t moblin_frame_out_of_range =
        GUEST_BASE + GUEST_BYTES - 4u;
    write32(&guest, moblin_pointer, moblin_frame_out_of_range);
    const uint32_t writes_before_out_of_range_moblin = guest.writes;
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_MOBLIN_PROFILE, &frame,
        range_check, read32));
    assert(!bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_MOBLIN_PROFILE, 0x42300000u,
        range_check, read32, write32));
    assert(guest.writes == writes_before_out_of_range_moblin);

    // GZLE01 d_a_tn stores the Darknut body animation object at +0x2C4;
    // verify that a nearby unrelated field is not treated as a pointer.
    write32(&guest, darknut_pointer, controller);
    write32(&guest, darknut_adjacent_field, GUEST_BASE + 0x600u);
    write32(&guest, controller + 0x68u, 0x42000000u);
    write32(&guest, GUEST_BASE + 0x600u + 0x68u, 0x41F00000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_DARKNUT_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x42000000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_DARKNUT_PROFILE, 0x42100000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x42100000u);
    assert(read32(&guest, GUEST_BASE + 0x600u + 0x68u) == 0x41F00000u);

    // The ordinary seagull stores its mDoExt_McaMorf at actor +0x298.
    write32(&guest, kamome_pointer, controller);
    write32(&guest, controller + 0x68u, 0x41A80000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_KAMOME_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41A80000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_KAMOME_PROFILE, 0x41B00000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41B00000u);

    // d_a_kb.h: kb_class::mpMorf is at +0x3FC; serialize only its frame,
    // never the process-local McaMorf pointer.
    write32(&guest, pig_pointer, controller);
    write32(&guest, controller + 0x68u, 0x41B80000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_PIG_PROFILE, &frame, range_check,
        read32));
    assert(frame == 0x41B80000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_PIG_PROFILE, 0x41C00000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41C00000u);

    BlueWakeCoopActorSnapshot pig_behavior = {0};
    pig_behavior.profile_name = BLUEWAKE_COOP_PIG_PROFILE;
    pig_behavior.state_flags = BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION;
    pig_behavior.pig_mode = 4;
    pig_behavior.pig_target_yaw = -1234;
    pig_behavior.pig_wander_timer = 42;
    pig_behavior.pig_target_valid = 1u;
    pig_behavior.pig_target_position_bits[0] = 0x447A1005u;
    pig_behavior.pig_target_position_bits[1] = 0xC1200000u;
    pig_behavior.pig_target_position_bits[2] = 0x42A00000u;
    write32(&guest, actor + 0x1C4u, 0xA5A50001u);
    assert(bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(read32(&guest, actor + 0x1C4u) == 0xA5A50001u);
    assert(read16(&guest, actor + 0x420u) == 4u);
    assert(read16(&guest, actor + 0x422u) == (uint16_t)-1234);
    assert(read16(&guest, actor + 0x426u) == 42u);
    assert(read32(&guest, actor + 0x45Cu) == 0x447A1005u);
    assert(read32(&guest, actor + 0x460u) == 0xC1200000u);
    assert(read32(&guest, actor + 0x464u) == 0x42A00000u);

    // Mode 6 requires a zero wander timer. Applying it after a nonzero
    // roaming timer must clear the replica's previous countdown.
    pig_behavior.pig_mode = 6;
    pig_behavior.pig_wander_timer = 0;
    assert(bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(read16(&guest, actor + 0x426u) == 0u);
    pig_behavior.pig_mode = 4;
    pig_behavior.pig_wander_timer = 42;

    const uint32_t pig_writes_before_invalid_target = guest.writes;
    const uint16_t pig_mode_before_invalid_target =
        read16(&guest, actor + 0x420u);
    pig_behavior.pig_target_position_bits[1] = 0x7FC00000u;
    assert(!bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(guest.writes == pig_writes_before_invalid_target);
    assert(read16(&guest, actor + 0x420u) == pig_mode_before_invalid_target);
    pig_behavior.pig_target_position_bits[1] = 0xC1200000u;

    const uint32_t short_guest_actor =
        GUEST_BASE + GUEST_BYTES - 0x428u;
    const uint32_t pig_writes_before_short_target = guest.writes;
    assert(!bluewake_coop_pig_behavior_snapshot_apply(
        &guest, short_guest_actor, &pig_behavior, range_check, read32,
        write16, write32));
    assert(guest.writes == pig_writes_before_short_target);

    pig_behavior.pig_mode = 10;
    assert(!bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    pig_behavior.pig_behavior = 2u;
    pig_behavior.pig_mode = 0x16;
    pig_behavior.pig_target_yaw = 0;
    pig_behavior.pig_wander_timer = 0;
    pig_behavior.pig_target_valid = 0u;
    memset(pig_behavior.pig_target_position_bits, 0,
           sizeof(pig_behavior.pig_target_position_bits));
    pig_behavior.pig_swim_phase = -1234;
    pig_behavior.pig_swim_timer = 18;
    pig_behavior.pig_swim_surface_state = 1u;
    write32(&guest, actor + 0x1C4u, 0xA5A52001u);
    assert(bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(read32(&guest, actor + 0x1C4u) == 0xA5A50001u);
    assert(read32(&guest, actor + 0x1C4u) == 0xA5A50001u);
    assert(read16(&guest, actor + 0x41Eu) == 2u);
    assert(read16(&guest, actor + 0x420u) == 0x16u);
    assert(read16(&guest, actor + 0x432u) == 18u);
    assert(read16(&guest, actor + 0x436u) == (uint16_t)-1234);
    assert(read16(&guest, actor + 0x440u) == 1u);
    // Entering swim from roam must not leave roam-only yaw/countdown behind
    // in the replica's actor memory. The incoming swim snapshot requires both
    // fields to be zero, just as it clears the roam destination below.
    assert(read16(&guest, actor + 0x422u) == 0u);
    assert(read16(&guest, actor + 0x426u) == 0u);
    // A non-roaming authoritative state must clear the previous roaming
    // destination instead of leaving stale m45C values on the replica.
    assert(read32(&guest, actor + 0x45Cu) == 0u);
    assert(read32(&guest, actor + 0x460u) == 0u);
    assert(read32(&guest, actor + 0x464u) == 0u);
    pig_behavior.pig_behavior = 1u;
    pig_behavior.pig_mode = 10;
    pig_behavior.pig_carrier_player = 2u;
    pig_behavior.pig_carry_tilt_x = (int16_t)0xD234u;
    pig_behavior.pig_carry_tilt_z = (int16_t)0x2345u;
    pig_behavior.pig_swim_phase = 0;
    pig_behavior.pig_swim_timer = 0;
    pig_behavior.pig_swim_surface_state = 0u;
    assert(bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(read32(&guest, actor + 0x1C4u) == 0xA5A52001u);
    assert(read16(&guest, actor + 0x41Eu) == 1u);
    assert(read16(&guest, actor + 0x420u) == 10u);
    assert(read16(&guest, actor + 0x4F4u) == 0xD234u);
    assert(read16(&guest, actor + 0x4F8u) == 0x2345u);
    pig_behavior.pig_behavior = 3u;
    pig_behavior.pig_mode = 0x21;
    pig_behavior.pig_carrier_player = 0u;
    // Retail draw_SUB still applies m4F4 after carry has ended; the
    // authoritative transition must replace the replica's carried tilt.
    pig_behavior.pig_carry_tilt_x = 0x0456;
    pig_behavior.pig_carry_tilt_z = -789;
    pig_behavior.pig_combat_flash_phase = (int16_t)0xD234u;
    pig_behavior.pig_combat_flash_blend_q8_8 = 192u;
    write32(&guest, actor + 0x1C4u, 0xA5A52001u);
    write16(&guest, actor + 0x432u, 0x1357u);
    write16(&guest, actor + 0x436u, 0x2468u);
    write16(&guest, actor + 0x440u, 0x369Au);
    write16(&guest, actor + 0x44Cu, 0x5555u);
    write32(&guest, actor + 0x4B0u, 0x3F000000u);
    assert(bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(read32(&guest, actor + 0x1C4u) == 0xA5A50001u);
    assert(read16(&guest, actor + 0x41Eu) == 3u);
    assert(read16(&guest, actor + 0x420u) == 0x21u);
    assert(read16(&guest, actor + 0x4F4u) == 0x0456u);
    assert(read16(&guest, actor + 0x4F8u) == (uint16_t)-789);
    assert(read16(&guest, actor + 0x432u) == 0x1357u);
    assert(read16(&guest, actor + 0x436u) == 0x2468u);
    assert(read16(&guest, actor + 0x440u) == 0x369Au);
    assert(read16(&guest, actor + 0x44Cu) == 0xD234u);
    assert(read32(&guest, actor + 0x4B0u) == 0x3F400000u);
    pig_behavior.pig_behavior =
        BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL;
    pig_behavior.pig_mode = 0x2Au;
    pig_behavior.pig_feed_bait_actor_id = UINT64_C(0x1122334455667788);
    pig_behavior.pig_combat_flash_phase = 0;
    pig_behavior.pig_combat_flash_blend_q8_8 = 0u;
    assert(bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(read16(&guest, actor + 0x41Eu) == 4u);
    assert(read16(&guest, actor + 0x420u) == 0x2Au);
    pig_behavior.pig_mode = 0x32;
    const uint32_t writes_before_unsupported_feed_mode = guest.writes;
    assert(!bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(guest.writes == writes_before_unsupported_feed_mode);
    pig_behavior.pig_mode = 0x2C;
    pig_behavior.pig_feed_bait_actor_id = 0u;
    assert(bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(read16(&guest, actor + 0x41Eu) == 4u);
    assert(read16(&guest, actor + 0x420u) == 0x2Cu);
    pig_behavior.pig_mode = 0x2A;
    pig_behavior.pig_feed_bait_actor_id = 0u;
    const uint32_t writes_before_unlinked_feed = guest.writes;
    assert(!bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(guest.writes == writes_before_unlinked_feed);
    pig_behavior.pig_combat_flash_blend_q8_8 = 257u;
    const uint32_t writes_before_bad_combat_blend = guest.writes;
    assert(!bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(guest.writes == writes_before_bad_combat_blend);
    pig_behavior.pig_combat_flash_blend_q8_8 = 192u;
    pig_behavior.pig_mode = 0x25;
    const uint32_t writes_before_bad_combat = guest.writes;
    assert(!bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(guest.writes == writes_before_bad_combat);
    pig_behavior.pig_behavior = 1u;
    pig_behavior.pig_mode = 10;
    pig_behavior.pig_carrier_player = 2u;
    pig_behavior.pig_mode = 0x21;
    pig_behavior.pig_mode = 10;
    pig_behavior.pig_carrier_player = 0u;
    assert(!bluewake_coop_pig_behavior_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));

    // If the authority cannot classify the next pig mode, clear only its
    // stale CARRY status from a previous valid carried snapshot.
    write32(&guest, actor + 0x1C4u, 0xA5A52001u);
    pig_behavior.state_flags = 0u;
    pig_behavior.pig_carry_tilt_x = 0;
    pig_behavior.pig_carry_tilt_z = 0;
    write16(&guest, actor + 0x41Eu, 1u);
    write16(&guest, actor + 0x420u, 10u);
    write16(&guest, actor + 0x422u, 0x1234u);
    write16(&guest, actor + 0x426u, 42u);
    write32(&guest, actor + 0x45Cu, 0x447A1005u);
    const uint32_t pig_unclassified_status_writes = guest.writes;
    assert(bluewake_coop_pig_unclassified_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(read32(&guest, actor + 0x1C4u) == 0xA5A50001u);
    assert(guest.writes == pig_unclassified_status_writes + 10u);
    assert(read16(&guest, actor + 0x41Eu) == 0u);
    assert(read16(&guest, actor + 0x420u) == 0u);
    assert(read16(&guest, actor + 0x422u) == 0u);
    assert(read16(&guest, actor + 0x426u) == 0u);
    assert(read32(&guest, actor + 0x45Cu) == 0u);
    const uint32_t pig_writes_after_release = guest.writes;
    assert(bluewake_coop_pig_unclassified_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    assert(guest.writes == pig_writes_after_release);

    pig_behavior.state_flags = BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION;
    assert(!bluewake_coop_pig_unclassified_snapshot_apply(
        &guest, actor, &pig_behavior, range_check, read32, write16, write32));
    pig_behavior.state_flags = 0u;
    assert(!bluewake_coop_pig_unclassified_snapshot_apply(
        &guest, GUEST_BASE + GUEST_BYTES - 0x1C6u, &pig_behavior,
        range_check, read32, write16, write32));

    write32(&guest, pig_pointer, 0u);
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_PIG_PROFILE, &frame, range_check,
        read32));

    // ReDead's GZLE01 mpMorf at actor +0x2D0 uses the same frame controller.
    write32(&guest, redead_pointer, controller);
    write32(&guest, controller + 0x68u, 0x42080000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_REDEAD_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x42080000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_REDEAD_PROFILE, 0x42140000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x42140000u);

    // ZeldaRET GZLE01 d_a_gy.h places Gyorg's mpMorf at actor +0x2D4.
    write32(&guest, gyorg_pointer, controller);
    write32(&guest, controller + 0x68u, 0x42200000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_GYORG_PROFILE, &frame, range_check,
        read32));
    assert(frame == 0x42200000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_GYORG_PROFILE, 0x42280000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x42280000u);

    // Molgera's head morph is a valid controller; the segment body has
    // separate controllers and is intentionally outside this scalar bridge.
    write32(&guest, molgera_head_pointer, controller + 0x100u);
    write32(&guest, controller + 0x100u + 0x68u, 0x42300000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_MOLGERA_PROFILE, &frame, range_check,
        read32));
    assert(frame == 0x42300000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_MOLGERA_PROFILE, 0x42380000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x100u + 0x68u) == 0x42380000u);

    const uint32_t writes_before_null_redead = guest.writes;
    write32(&guest, redead_pointer, 0u);
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_REDEAD_PROFILE, &frame,
        range_check, read32));
    assert(!bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_REDEAD_PROFILE, 0x42200000u,
        range_check, read32, write32));
    assert(guest.writes == writes_before_null_redead + 1u);

    write32(&guest, redead_pointer, GUEST_BASE + GUEST_BYTES - 4u);
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_REDEAD_PROFILE, &frame,
        range_check, read32));
    assert(!bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_REDEAD_PROFILE, 0x42200000u,
        range_check, read32, write32));
    assert(guest.writes == writes_before_null_redead + 2u);

    // Behavioral coverage of the actual Kamome client state projection:
    // current pose and action lifecycle state are projected, including the
    // transition that clears a previously active action.
    BlueWakeCoopActorSnapshot kamome = {0};
    kamome.profile_name = BLUEWAKE_COOP_KAMOME_PROFILE;
    kamome.state_flags = BLUEWAKE_COOP_ACTOR_STATE_KAMOME |
                         BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION;
    kamome.kamome_anim_state = 4u;
    kamome.kamome_move_state = -3;
    kamome.kamome_joint_rotations[0] = -12;
    kamome.kamome_joint_rotations[1] = 345;
    kamome.kamome_joint_target_rotations[0] = 500;
    kamome.kamome_joint_target_rotations[1] = -900;
    kamome.kamome_forward_target_valid = 1u;
    kamome.kamome_forward_target_bits = 0x41A00000u; // 20.0f
    kamome.kamome_target_valid = 1u;
    kamome.kamome_target_position_bits[0] = 0x41200000u; // 10.0f
    kamome.kamome_target_position_bits[1] = 0xC1200000u; // -10.0f
    kamome.kamome_target_position_bits[2] = 0x41A00000u; // 20.0f
    assert(bluewake_coop_kamome_target_snapshot_apply(
        &guest, actor, &kamome, range_check, write32));
    assert(read32(&guest, actor + 0x2C0u) == 0x41200000u);
    assert(read32(&guest, actor + 0x2C4u) == 0xC1200000u);
    assert(read32(&guest, actor + 0x2C8u) == 0x41A00000u);
    kamome.kamome_target_valid = 0u;
    assert(bluewake_coop_kamome_target_snapshot_apply(
        &guest, actor, &kamome, range_check, write32));
    assert(read32(&guest, actor + 0x2C0u) == 0u);
    assert(read32(&guest, actor + 0x2C4u) == 0u);
    assert(read32(&guest, actor + 0x2C8u) == 0u);
    const uint32_t writes_before_invalid_kamome_target = guest.writes;
    kamome.kamome_target_valid = 1u;
    kamome.kamome_target_position_bits[1] = 0x7FC00000u; // NaN
    assert(!bluewake_coop_kamome_target_snapshot_apply(
        &guest, actor, &kamome, range_check, write32));
    assert(guest.writes == writes_before_invalid_kamome_target);
    kamome.kamome_target_valid = 1u;
    kamome.kamome_target_position_bits[1] = 0xC1200000u;
    assert(bluewake_coop_kamome_motion_snapshot_apply(
        &guest, actor, &kamome, range_check, write8, write16, write32));
    assert(guest.bytes[actor + 0x2A8u - GUEST_BASE] == 4u);
    assert((int8_t)guest.bytes[actor + 0x2A9u - GUEST_BASE] == -3);
    assert((int16_t)read16(&guest, actor + 0x2ACu) == -12);
    assert((int16_t)read16(&guest, actor + 0x2AEu) == 345);
    assert((int16_t)read16(&guest, actor + 0x2B0u) == 500);
    assert((int16_t)read16(&guest, actor + 0x2B2u) == -900);
    assert(read32(&guest, actor + 0x2CCu) == 0x41A00000u);

    kamome.state_flags = BLUEWAKE_COOP_ACTOR_STATE_KAMOME;
    kamome.kamome_joint_rotations[0] = 77;
    kamome.kamome_anim_state = 0u;
    kamome.kamome_move_state = 0;
    kamome.kamome_joint_target_rotations[0] = 0;
    kamome.kamome_joint_target_rotations[1] = 0;
    assert(bluewake_coop_kamome_motion_snapshot_apply(
        &guest, actor, &kamome, range_check, write8, write16, write32));
    assert((int16_t)read16(&guest, actor + 0x2ACu) == 77);
    assert(guest.bytes[actor + 0x2A8u - GUEST_BASE] == 0u);
    assert((int8_t)guest.bytes[actor + 0x2A9u - GUEST_BASE] == 0);
    assert(read16(&guest, actor + 0x2B0u) == 0u);
    assert(read16(&guest, actor + 0x2B2u) == 0u);
    const uint32_t writes_before_invalid = guest.writes;
    kamome.profile_name = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    assert(!bluewake_coop_kamome_motion_snapshot_apply(
        &guest, actor, &kamome, range_check, write8, write16, write32));
    assert(guest.writes == writes_before_invalid);

    BlueWakeCoopActorSnapshot kamome_animation = {0};
    kamome_animation.profile_name = BLUEWAKE_COOP_KAMOME_PROFILE;
    kamome_animation.state_flags =
        BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION;
    kamome_animation.kamome_animation_clip = 12u;
    kamome_animation.kamome_animation_loop_mode = 1u;
    kamome_animation.kamome_animation_speed_q4_4 = -8;
    kamome_animation.kamome_animation_morph_frames = 3u;
    kamome_animation.kamome_sound_animation = 2u;
    assert(bluewake_coop_kamome_animation_matches(
        true, 12u, 1u, -8, 3u, 2u, &kamome_animation));
    assert(!bluewake_coop_kamome_animation_matches(
        true, 11u, 1u, -8, 3u, 2u, &kamome_animation));
    assert(!bluewake_coop_kamome_animation_matches(
        true, 12u, 0u, -8, 3u, 2u, &kamome_animation));
    assert(!bluewake_coop_kamome_animation_matches(
        true, 12u, 1u, 0, 3u, 2u, &kamome_animation));
    assert(!bluewake_coop_kamome_animation_matches(
        true, 12u, 1u, -8, 2u, 2u, &kamome_animation));
    assert(!bluewake_coop_kamome_animation_matches(
        false, 12u, 1u, -8, 3u, 2u, &kamome_animation));
    assert(!bluewake_coop_kamome_animation_matches(
        true, 12u, 1u, -8, 3u, 1u, &kamome_animation));
    kamome_animation.state_flags = 0u;
    assert(!bluewake_coop_kamome_animation_matches(
        true, 12u, 1u, -8, 3u, 2u, &kamome_animation));

    // AM2's primary mDoExt_McaMorf is at actor +0x2B8.
    write32(&guest, actor + 0x2B8u, controller);
    write32(&guest, controller + 0x68u, 0x41B80000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_ARMOS_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41B80000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_ARMOS_PROFILE, 0x41C00000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41C00000u);

    // zeldaret d_a_wz.h: wz_class::m2B4 is the primary body morf.
    write32(&guest, actor + 0x2B4u, controller);
    write32(&guest, controller + 0x68u, 0x41A00000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_WIZZROBE_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41A00000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_WIZZROBE_PROFILE, 0x41B00000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41B00000u);
    // ZeldaRET GZLE01 d_a_bb.h: Kargaroc body mpMorf is at actor +0x2B4.
    write32(&guest, actor + 0x2B4u, controller);
    write32(&guest, controller + 0x68u, 0x41000000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_KARGAROC_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41000000u);
    assert(bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_KARGAROC_PROFILE, 0x41200000u,
        range_check, read32, write32));
    assert(read32(&guest, controller + 0x68u) == 0x41200000u);
    const uint32_t reads_before_unverified_baba = guest.reads;
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_BOKO_BABA_PROFILE, &frame,
        range_check, read32));
    assert(guest.reads == reads_before_unverified_baba);
    // Peahat body and propeller are independent morf controllers.
    write32(&guest, actor + 0x2BCu, controller);
    write32(&guest, actor + 0x2B8u, controller + 0x100u);
    write32(&guest, controller + 0x68u, 0x41400000u);
    write32(&guest, controller + 0x100u + 0x68u, 0x41A00000u);
    assert(bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_PEAHAT_PROFILE, &frame,
        range_check, read32));
    assert(frame == 0x41400000u);
    assert(bluewake_coop_peahat_propeller_frame_read(
        &guest, actor, &frame, range_check, read32));
    assert(frame == 0x41A00000u);
    assert(bluewake_coop_peahat_propeller_frame_write(
        &guest, actor, 0x41C00000u, range_check, read32, write32));
    assert(read32(&guest, controller + 0x100u + 0x68u) == 0x41C00000u);
    assert(!bluewake_coop_peahat_propeller_frame_write(
        &guest, actor, 0x7FC00000u, range_check, read32, write32));
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_WIZZROBE_PROFILE, NULL,
        range_check, read32));
    write32(&guest, controller + 0x68u, 0x7FC00000u);
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_WIZZROBE_PROFILE, &frame,
        range_check, read32));
    write32(&guest, actor + 0x2B4u, UINT32_MAX - 0x67u);
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_WIZZROBE_PROFILE, &frame,
        range_check, read32));

    const uint32_t reads_before_invalid = guest.reads;
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, 0x1234u, &frame, range_check, read32));
    assert(guest.reads == reads_before_invalid);
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_BOKOBLIN_PROFILE, NULL,
        range_check, read32));
    write32(&guest, bokoblin_pointer, UINT32_MAX - 4u);
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_BOKOBLIN_PROFILE, &frame,
        range_check, read32));
    write32(&guest, bokoblin_pointer, controller);
    write32(&guest, controller + 0x68u, 0x7FC00000u);
    assert(!bluewake_coop_actor_animation_frame_read(
        &guest, actor, BLUEWAKE_COOP_BOKOBLIN_PROFILE, &frame,
        range_check, read32));
    assert(!bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0x7F800000u,
        range_check, read32, write32));
    assert(!bluewake_coop_actor_animation_frame_write(
        &guest, actor, BLUEWAKE_COOP_BOKOBLIN_PROFILE, 0x3F800000u,
        range_check, read32, NULL));
    assert(guest.writes >= 5u);
    return 0;
}
