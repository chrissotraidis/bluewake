// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_ENEMY_DEATH_H
#define BLUEWAKE_COOP_ENEMY_DEATH_H

#include <stdbool.h>
#include <stdint.h>

#include "coop_protocol.h"

// Replica tombstones are admissible after local zero HP for ordinary shared
// enemies. Placed Moblin/Darknut tombstones need retail terminal-action proof
// at zero HP before the relay can project their configured death switch.
bool bluewake_coop_enemy_replica_death_allowed(
    bool replica_observed_zero_health,
    bool selected_source_death_valid);

// Validate terminal proof retained in an inactive placed Moblin snapshot.
bool bluewake_coop_moblin_tombstone_has_terminal_death(
    const BlueWakeCoopActorSnapshot* actor);

// A terminal death tombstone may continue through the retail enemy Execute
// path on replicas so its verified death action/presentation can finish. All
// other tombstones remain immediate deletions.
bool bluewake_coop_enemy_tombstone_has_terminal_presentation(
    const BlueWakeCoopActorSnapshot* actor);

// Runtime Moblin/Darknut deaths have no placed-room switch to validate, but a
// same-identity replica tombstone with terminal action and zero HP is valid
// cross-shard death evidence.
bool bluewake_coop_runtime_enemy_tombstone_death_allowed(
    bool same_cached_enemy, const BlueWakeCoopActorSnapshot* actor);
// A scene owner may drive its native enemy into the terminal death action
// only from a relay-confirmed tombstone for a profile with shared health.
bool bluewake_coop_scene_owner_terminal_death_may_apply(
    bool locally_authoritative_scene_actor,
    const BlueWakeCoopActorSnapshot* actor);

// Validate terminal proof and a configured death switch retained in an
// inactive placed Darknut snapshot.
bool bluewake_coop_darknut_tombstone_has_terminal_death(
    const BlueWakeCoopActorSnapshot* actor);

// Carry terminal proof from the last live placed-enemy snapshot into a
// same-identity deletion tombstone when actor memory is already unavailable.
bool bluewake_coop_enemy_tombstone_inherit_terminal_death(
    const BlueWakeCoopActorSnapshot* previous,
    BlueWakeCoopActorSnapshot* tombstone);

// True only for placed-enemy profiles implemented by the inheritance helper.
// The caller still checks identity, liveness, health, and non-runtime status.
bool bluewake_coop_enemy_tombstone_inheritance_supported(
    uint16_t profile_name);

bool bluewake_coop_stalfos_switch_proof_valid(
    const BlueWakeCoopActorSnapshot* actor);

// Return the persistent placed-enemy death switch only when a supported
// profile reports its retail terminal action at zero health. The returned
// switch is the low byte of the actor's immutable spawn angle.z. A rejected
// sample clears a non-null output byte so a reused buffer cannot replay a
// previous enemy's switch; NULL output is rejected without a write.
bool bluewake_coop_enemy_death_switch(
    uint16_t profile_name, int8_t health, uint8_t state_flags,
    int16_t bokoblin_action, int16_t moblin_action,
    int16_t darknut_action,
    int16_t spawn_angle_z, uint8_t* switch_out);

#endif
