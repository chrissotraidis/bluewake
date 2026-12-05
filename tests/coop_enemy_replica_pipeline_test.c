// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_animation.h"
#include "coop_actor_birth.h"
#include "coop_actor_lifecycle.h"
#include "coop_actor_transform.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { GUEST_MEMORY_SIZE = 0x5000u, ACTOR_ADDRESS = 0x1000u,
       RESPAWN_ACTOR_ADDRESS = 0x2000u, MORF_ADDRESS = 0x3000u,
       RESPAWN_MORF_ADDRESS = 0x3800u, PROCESS_ID = 0x1234u };

typedef struct FakeGuest {
    uint8_t memory[GUEST_MEMORY_SIZE];
} FakeGuest;

static bool guest_range(void* context, uint32_t address, uint32_t size) {
    (void)context;
    return address <= GUEST_MEMORY_SIZE &&
        size <= GUEST_MEMORY_SIZE - address;
}

static uint32_t guest_read32(void* context, uint32_t address) {
    uint32_t value = 0u;
    memcpy(&value, ((FakeGuest*)context)->memory + address, sizeof(value));
    return value;
}

static uint8_t guest_read8(void* context, uint32_t address) {
    return ((FakeGuest*)context)->memory[address];
}

static void guest_write8(void* context, uint32_t address, uint8_t value) {
    ((FakeGuest*)context)->memory[address] = value;
}

static void guest_write16(void* context, uint32_t address, uint16_t value) {
    memcpy(((FakeGuest*)context)->memory + address, &value, sizeof(value));
}

static void guest_write32(void* context, uint32_t address, uint32_t value) {
    memcpy(((FakeGuest*)context)->memory + address, &value, sizeof(value));
}

static uint32_t float_bits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static void build_transform(const BlueWakeCoopActorSnapshot* actor,
                            BlueWakeCoopTransform* transform) {
    memset(transform, 0, sizeof(*transform));
    memcpy(transform->position_bits, actor->position_bits,
           sizeof(transform->position_bits));
    memcpy(transform->speed_bits, actor->speed_bits,
           sizeof(transform->speed_bits));
    transform->speed_f_bits = actor->speed_f_bits;
    transform->yaw = actor->current_angles[1];
    transform->shape_yaw = actor->shape_angles[1];
    transform->room = actor->room;
    transform->active = actor->active;
    memcpy(transform->stage_name, actor->stage_name,
           sizeof(transform->stage_name));
}

static void apply_enemy_snapshot_at(
    FakeGuest* guest, BlueWakeCoopActorRevisionTracker* revisions,
    const BlueWakeCoopActorSnapshot* actor, uint32_t guest_actor) {
    assert(bluewake_coop_actor_revision_update(
        revisions, actor->actor_id, guest_actor, 1u,
        actor->revision, actor->active));
    BlueWakeCoopTransform transform;
    build_transform(actor, &transform);
    assert(bluewake_coop_actor_transform_apply(
        guest, guest_actor, &transform, guest_range,
        guest_write8, guest_write16, guest_write32));
    assert(bluewake_coop_actor_health_apply(
        guest, guest_actor, actor->max_health, actor->health,
        guest_range, guest_write8));
    assert((actor->state_flags &
            BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME) != 0u);
    assert(bluewake_coop_actor_animation_frame_write(
        guest, guest_actor, actor->profile_name,
        actor->animation_frame_bits, guest_range, guest_read32,
        guest_write32));
}

static void apply_enemy_snapshot(
    FakeGuest* guest, BlueWakeCoopActorRevisionTracker* revisions,
    const BlueWakeCoopActorSnapshot* actor) {
    apply_enemy_snapshot_at(guest, revisions, actor, ACTOR_ADDRESS);
}

static void test_runtime_enemy_snapshot_to_guest_replica(void) {
    const uint8_t stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] =
        {'M','_','N','e','w','D','2',' '};
    const uint32_t home[3] = {
        float_bits(128.0f), float_bits(0.0f), float_bits(256.0f)};
    const uint16_t profile = BLUEWAKE_COOP_BOKOBLIN_PROFILE;
    const uint32_t parameters = 0x12345678u;
    const uint16_t ordinal = 2u;
    const uint64_t signature = bluewake_coop_runtime_actor_id(
        stage, 3, profile, parameters, home);
    const uint64_t actor_id =
        bluewake_coop_runtime_actor_instance_id(signature, ordinal);
    assert(signature != 0u && actor_id != 0u);
    assert(bluewake_coop_runtime_render_only_profile_allowed(profile,
                                                              0x0128u));

    // Exercise the same stable identity and birth-ticket helpers used when a
    // remote runtime enemy is locally created and registered.
    BlueWakeCoopRuntimeIdentityTracker identities = {0};
    uint64_t local_actor_id = 0u;
    assert(bluewake_coop_runtime_identity_resolve(
        &identities, signature, ACTOR_ADDRESS, ordinal, true,
        &local_actor_id) == BLUEWAKE_COOP_RUNTIME_IDENTITY_UNIQUE);
    assert(local_actor_id == actor_id);
    BlueWakeCoopActorBirthTickets tickets = {0};
    BlueWakeCoopActorBirthTicket ticket = {
        .process_id = PROCESS_ID,
        .fast_create_actor_pointer = ACTOR_ADDRESS,
        .parent_process_id = UINT32_MAX,
        .created_retrace = 10u,
        .signature_id = signature,
        .profile_name = profile,
    };
    assert(bluewake_coop_actor_birth_record(&tickets, &ticket));
    BlueWakeCoopActorBirthTicket registered = {0};
    assert(bluewake_coop_actor_birth_consume(
        &tickets, PROCESS_ID, &registered));
    assert(bluewake_coop_actor_birth_matches(
        &registered, PROCESS_ID, UINT32_MAX, profile, signature, 0u,
        ACTOR_ADDRESS));

    FakeGuest guest = {0};
    guest_write32(&guest, ACTOR_ADDRESS + 0x2BCu, MORF_ADDRESS);
    BlueWakeCoopActorRevisionTracker revisions = {0};
    BlueWakeCoopActorSnapshot actor = {0};
    actor.actor_id = actor_id;
    actor.revision = 1u;
    actor.profile_name = profile;
    actor.parameters = parameters;
    memcpy(actor.stage_name, stage, sizeof(stage));
    actor.room = 3;
    actor.spawn_room = 3;
    actor.active = 1u;
    actor.runtime_created = 1u;
    actor.parent_is_root = 1u;
    memcpy(actor.spawn_position_bits, home, sizeof(home));
    actor.position_bits[0] = float_bits(140.0f);
    actor.position_bits[1] = float_bits(8.0f);
    actor.position_bits[2] = float_bits(270.0f);
    actor.speed_bits[0] = float_bits(1.0f);
    actor.speed_bits[1] = float_bits(0.0f);
    actor.speed_bits[2] = float_bits(-2.0f);
    actor.speed_f_bits = float_bits(3.0f);
    actor.current_angles[1] = 0x1000;
    actor.shape_angles[1] = 0x1100;
    actor.max_health = 6;
    actor.health = 5;
    actor.state_flags = BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
    actor.animation_frame_bits = float_bits(4.0f);
    apply_enemy_snapshot(&guest, &revisions, &actor);
    assert(guest_read32(&guest, ACTOR_ADDRESS + 0x1F8u) ==
           actor.position_bits[0]);
    assert(guest_read32(&guest, ACTOR_ADDRESS + 0x1FCu) ==
           actor.position_bits[1]);
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x285u) == 5u);
    assert(guest_read32(&guest, MORF_ADDRESS + 0x68u) ==
           actor.animation_frame_bits);

    // A newer relay frame updates the existing replica. A delayed older frame
    // cannot roll its transform, health, or animation back.
    actor.revision = 2u;
    actor.position_bits[0] = float_bits(150.0f);
    actor.health = 3;
    actor.animation_frame_bits = float_bits(7.0f);
    apply_enemy_snapshot(&guest, &revisions, &actor);
    assert(guest_read32(&guest, ACTOR_ADDRESS + 0x1F8u) ==
           actor.position_bits[0]);
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x285u) == 3u);
    assert(guest_read32(&guest, MORF_ADDRESS + 0x68u) ==
           actor.animation_frame_bits);
    assert(!bluewake_coop_actor_revision_update(
        &revisions, actor.actor_id, ACTOR_ADDRESS, 1u, 1u, 1u));
    assert(guest_read32(&guest, ACTOR_ADDRESS + 0x1F8u) ==
           float_bits(150.0f));
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x285u) == 3u);

    // The terminal zero-health active revision reaches guest memory before
    // the tombstone. A delayed old active frame cannot restore its health or
    // transform after that death has been applied.
    actor.revision = 3u;
    actor.health = 0;
    actor.animation_frame_bits = float_bits(9.0f);
    apply_enemy_snapshot(&guest, &revisions, &actor);
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x285u) == 0u);
    assert(guest_read32(&guest, MORF_ADDRESS + 0x68u) ==
           actor.animation_frame_bits);

    assert(bluewake_coop_actor_revision_update(
        &revisions, actor.actor_id, ACTOR_ADDRESS, 1u, 4u, 0u));
    assert(!bluewake_coop_actor_revision_update(
        &revisions, actor.actor_id, ACTOR_ADDRESS, 1u, 3u, 1u));
    assert(guest_read32(&guest, ACTOR_ADDRESS + 0x1F8u) ==
           float_bits(150.0f));
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x285u) == 0u);

    // A retail respawn can recreate the same network enemy at a new guest
    // address on the exact revision the previous actor used for its
    // tombstone. The newly allocated replica must receive live state while
    // delayed state for the deleted address remains rejected.
    actor.revision = 4u;
    actor.active = 1u;
    actor.health = 6;
    actor.position_bits[0] = float_bits(200.0f);
    actor.position_bits[1] = float_bits(12.0f);
    actor.position_bits[2] = float_bits(320.0f);
    guest_write32(&guest, RESPAWN_ACTOR_ADDRESS + 0x2BCu,
                  RESPAWN_MORF_ADDRESS);
    apply_enemy_snapshot_at(&guest, &revisions, &actor,
                            RESPAWN_ACTOR_ADDRESS);
    assert(guest_read32(&guest, RESPAWN_ACTOR_ADDRESS + 0x1F8u) ==
           actor.position_bits[0]);
    assert(guest_read32(&guest, RESPAWN_ACTOR_ADDRESS + 0x1FCu) ==
           actor.position_bits[1]);
    assert(guest_read8(&guest, RESPAWN_ACTOR_ADDRESS + 0x285u) == 6u);
    assert(guest_read32(&guest, RESPAWN_MORF_ADDRESS + 0x68u) ==
           actor.animation_frame_bits);
    assert(!bluewake_coop_actor_revision_update(
        &revisions, actor.actor_id, ACTOR_ADDRESS, 1u, 3u, 1u));
    assert(!bluewake_coop_actor_revision_update(
        &revisions, actor.actor_id, ACTOR_ADDRESS, 1u, 4u, 0u));
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x285u) == 0u);
    assert(guest_read8(&guest, RESPAWN_ACTOR_ADDRESS + 0x285u) == 6u);

    puts("Runtime enemy identity, registration, transform/health/animation apply, death, new-address respawn, and stale-frame rejection: PASS");
}

static void test_scene_owner_applies_shared_damage_without_healing(void) {
    FakeGuest guest = {0};
    guest_write8(&guest, ACTOR_ADDRESS + 0x284u, 6u);
    guest_write8(&guest, ACTOR_ADDRESS + 0x285u, 6u);

    // A teammate's accepted damage lowers owner-local health, leaving native
    // max health untouched so the owner continues to run its own enemy AI.
    assert(bluewake_coop_actor_health_reduce_to_canonical(
        &guest, ACTOR_ADDRESS, 6, 4, guest_range, guest_read8,
        guest_write8));
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x284u) == 6u);
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x285u) == 4u);

    // Delayed higher-health samples cannot heal the local enemy or undo its
    // own damage after the canonical relay value has advanced.
    assert(!bluewake_coop_actor_health_reduce_to_canonical(
        &guest, ACTOR_ADDRESS, 6, 5, guest_range, guest_read8,
        guest_write8));
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x285u) == 4u);

    // The production actor hook calls this same zero-health correction only
    // for an inactive tombstone with verified terminal-death evidence.
    assert(bluewake_coop_actor_health_reduce_to_canonical(
        &guest, ACTOR_ADDRESS, 6, 0, guest_range, guest_read8,
        guest_write8));
    assert(guest_read8(&guest, ACTOR_ADDRESS + 0x285u) == 0u);
}

int main(void) {
    test_runtime_enemy_snapshot_to_guest_replica();
    test_scene_owner_applies_shared_damage_without_healing();
    return 0;
}
