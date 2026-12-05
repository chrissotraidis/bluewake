// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_carry_binding.h"

#include <assert.h>
#include <stdint.h>

int main(void) {
    const uint32_t process = 0x122u;
    const uint32_t local_link = 0x80AB964Cu;
    const uint32_t held_prop = 0x80AA64ECu;

    assert(bluewake_coop_carry_binding_matches(
        process, process, held_prop, held_prop, local_link));
    assert(!bluewake_coop_carry_binding_has_partial_match(
        process, process, held_prop, held_prop, local_link));

    // This is the observed failure mode: process identity matched Link, but
    // the held actor pointer names a different object.
    assert(!bluewake_coop_carry_binding_matches(
        process, process, held_prop, local_link, local_link));
    // Process IDs can be shared by distinct actor instances. A process-only
    // match must never classify another rock as the object Link is holding.
    assert(!bluewake_coop_carry_binding_has_partial_match(
        process, process, 0u, held_prop, local_link));
    assert(bluewake_coop_carry_binding_has_partial_match(
        0u, process, held_prop, held_prop, local_link));
    assert(!bluewake_coop_carry_binding_has_partial_match(
        process, process, held_prop, local_link, local_link));
    assert(!bluewake_coop_carry_binding_matches(
        process, process, local_link, local_link, local_link));

    // The local Link pointer catches grab-startup frames before a canonical
    // carrier snapshot is published, without matching Link or null pointers.
    assert(bluewake_coop_carry_binding_is_locally_held(
        local_link, held_prop, held_prop));
    assert(!bluewake_coop_carry_binding_is_locally_held(
        local_link, held_prop, 0x80AA74ECu));
    assert(!bluewake_coop_carry_binding_is_locally_held(
        local_link, local_link, local_link));
    assert(!bluewake_coop_carry_binding_is_locally_held(
        0u, held_prop, held_prop));

    // A live capture scans many actors that share a process/type ID. Only the
    // held actor pointer is selected; same-type siblings and Link stay loose.
    const uint32_t rock_actors[] = {
        0x80AA64ECu, 0x80AA74ECu, 0x80AA84ECu, local_link};
    unsigned selected_rocks = 0u;
    for (unsigned i = 0u;
         i < sizeof(rock_actors) / sizeof(rock_actors[0]); ++i) {
        if (bluewake_coop_carry_binding_is_candidate(
                process, process, held_prop, rock_actors[i], local_link)) {
            assert(rock_actors[i] == held_prop);
            ++selected_rocks;
        }
    }
    assert(selected_rocks == 1u);

    // Actor/process bookkeeping may be invalid for the exact held prop during
    // native grab transitions. Pointer identity still selects only that rock.
    selected_rocks = 0u;
    for (unsigned i = 0u;
         i < sizeof(rock_actors) / sizeof(rock_actors[0]); ++i) {
        if (bluewake_coop_carry_binding_is_candidate(
                UINT32_MAX, UINT32_MAX, held_prop, rock_actors[i], local_link)) {
            assert(rock_actors[i] == held_prop);
            ++selected_rocks;
        }
    }
    assert(selected_rocks == 1u);

    // During the brief process-ID transition, the unique pointer still
    // identifies exactly one actor and must not fan out to sibling rocks.
    selected_rocks = 0u;
    for (unsigned i = 0u;
         i < sizeof(rock_actors) / sizeof(rock_actors[0]); ++i) {
        if (bluewake_coop_carry_binding_is_candidate(
                0u, process, held_prop, rock_actors[i], local_link)) {
            assert(rock_actors[i] == held_prop);
            ++selected_rocks;
        }
    }
    assert(selected_rocks == 1u);

    // Cached carry-room state follows the same stable actor incarnation, not
    // just a guest address that may be reused by another actor.
    assert(bluewake_coop_carry_binding_identity_matches(
        process, process, UINT64_C(0xAABBCCDD), UINT64_C(0xAABBCCDD)));
    assert(!bluewake_coop_carry_binding_identity_matches(
        process, process + 1u, UINT64_C(0xAABBCCDD),
        UINT64_C(0xAABBCCDD)));
    assert(!bluewake_coop_carry_binding_identity_matches(
        process, process, UINT64_C(0xAABBCCDD), UINT64_C(0x11223344)));
    assert(!bluewake_coop_carry_binding_identity_matches(
        0u, process, UINT64_C(0xAABBCCDD), UINT64_C(0xAABBCCDD)));
    assert(!bluewake_coop_carry_binding_identity_matches(
        process, UINT32_MAX, UINT64_C(0xAABBCCDD),
        UINT64_C(0xAABBCCDD)));

    assert(!bluewake_coop_carry_binding_matches(
        process, process + 1u, held_prop, held_prop, local_link));
    assert(bluewake_coop_carry_binding_has_partial_match(
        process, process + 1u, held_prop, held_prop, local_link));
    assert(!bluewake_coop_carry_binding_has_partial_match(
        process + 1u, process, local_link, held_prop, local_link));
    assert(!bluewake_coop_carry_binding_matches(
        0u, process, held_prop, held_prop, local_link));
    assert(!bluewake_coop_carry_binding_matches(
        UINT32_MAX, UINT32_MAX, held_prop, held_prop, local_link));
    assert(!bluewake_coop_carry_binding_matches(
        process, process, 0u, held_prop, local_link));
    assert(!bluewake_coop_carry_binding_matches(
        process, process, held_prop, held_prop, 0u));
    assert(!bluewake_coop_carry_binding_matches(
        process, process, UINT32_MAX, UINT32_MAX, local_link));
    assert(!bluewake_coop_carry_binding_has_partial_match(
        process, process, UINT32_MAX, UINT32_MAX, local_link));

    assert(bluewake_coop_local_carry_unwind_may_run(
        true, false, true, true, true, true, 2u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        false, false, true, true, true, true, 2u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        true, true, true, true, true, true, 2u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        true, false, false, true, true, true, 2u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        true, false, true, false, true, true, 2u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        true, false, true, true, false, true, 2u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        true, false, true, true, true, false, 2u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        true, false, true, true, true, true, 1u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        true, false, true, true, true, true, 0u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        true, false, true, true, true, true, 5u, 1u));
    assert(!bluewake_coop_local_carry_unwind_may_run(
        true, false, true, true, true, true, 2u, 0u));
    return 0;
}
