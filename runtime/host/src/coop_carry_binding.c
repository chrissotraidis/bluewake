// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_carry_binding.h"
#include "coop_protocol.h"

bool bluewake_coop_carry_binding_matches(
    uint32_t held_process_id, uint32_t actor_process_id,
    uint32_t held_actor, uint32_t actor, uint32_t local_link) {
    return held_process_id != 0u && held_process_id != UINT32_MAX &&
        held_process_id == actor_process_id && held_actor != 0u &&
        held_actor != UINT32_MAX && held_actor == actor && actor != 0u &&
        actor != UINT32_MAX && local_link != 0u &&
        local_link != UINT32_MAX &&
        actor != local_link;
}

bool bluewake_coop_carry_binding_has_partial_match(
    uint32_t held_process_id, uint32_t actor_process_id,
    uint32_t held_actor, uint32_t actor, uint32_t local_link) {
    if (actor_process_id == 0u || actor_process_id == UINT32_MAX ||
        actor == 0u || local_link == 0u || actor == local_link)
        return false;

    // A process ID names an actor implementation/type, not a unique actor
    // instance. Treating a process-only match as a transition can therefore
    // bind every instance of that type (for example, multiple rocks) to Link.
    // Only the unique actor pointer is strong enough to bridge a short-lived
    // process-ID update; never infer identity from process ID alone.
    const bool process_matches =
        held_process_id != 0u && held_process_id != UINT32_MAX &&
        held_process_id == actor_process_id;
    const bool pointer_matches = held_actor != 0u &&
        held_actor != UINT32_MAX && actor != UINT32_MAX &&
        held_actor == actor;
    return pointer_matches && !process_matches;
}

bool bluewake_coop_carry_binding_is_candidate(
    uint32_t held_process_id, uint32_t actor_process_id,
    uint32_t held_actor, uint32_t actor, uint32_t local_link) {
    // The exact actor pointer stored in Link's held slot is stronger than
    // process IDs, which can be zero/invalid while an actor changes state.
    // Never use a process-only match: many same-type props share one process.
    (void)held_process_id;
    (void)actor_process_id;
    return bluewake_coop_carry_binding_is_locally_held(
        local_link, held_actor, actor);
}

bool bluewake_coop_carry_binding_is_locally_held(
    uint32_t local_link, uint32_t held_actor, uint32_t actor) {
    return local_link != 0u && local_link != UINT32_MAX &&
        held_actor != 0u && held_actor != UINT32_MAX &&
        actor != 0u && actor != UINT32_MAX && actor != local_link &&
        held_actor == actor;
}

bool bluewake_coop_carry_binding_identity_matches(
    uint32_t cached_process_id, uint32_t process_id,
    uint64_t cached_actor_id, uint64_t actor_id) {
    return cached_process_id != 0u && cached_process_id != UINT32_MAX &&
        process_id != 0u && process_id != UINT32_MAX &&
        cached_process_id == process_id && cached_actor_id != 0u &&
        cached_actor_id == actor_id;
}

bool bluewake_coop_local_carry_unwind_may_run(
    bool coop_enabled, bool simulator_mode, bool live_local_link,
    bool exact_actor_identity, bool carry_profile, bool canonical_active,
    uint8_t canonical_carrier, uint8_t local_player) {
    return coop_enabled && !simulator_mode && live_local_link &&
        exact_actor_identity && carry_profile && canonical_active &&
        local_player >= 1u && local_player <= BLUEWAKE_COOP_PLAYERS &&
        canonical_carrier >= 1u &&
        canonical_carrier <= BLUEWAKE_COOP_PLAYERS &&
        canonical_carrier != local_player;
}
