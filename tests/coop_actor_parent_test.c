// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_parent.h"

#include <assert.h>
#include <stdint.h>

int main(void) {
    BlueWakeCoopActorParentMap map = {0};
    uint64_t actor_id = UINT64_MAX;
    uint32_t process_id = UINT32_MAX;
    assert(!bluewake_coop_actor_parent_bind(&map, 0u, 0x1000u, 0xA1u));
    assert(!bluewake_coop_actor_parent_bind(&map, UINT32_MAX, 0x1000u, 0xA1u));
    assert(!bluewake_coop_actor_parent_bind(&map, 1u, 0x1000u, 0u));
    assert(bluewake_coop_actor_parent_bind(&map, 0x101u, 0x1000u, 0xA1u));
    assert(bluewake_coop_actor_parent_bind(&map, 0x202u, 0x2000u, 0xB2u));
    assert(bluewake_coop_actor_parent_id_for_process(&map, 0x101u,
                                                      &actor_id));
    assert(actor_id == 0xA1u);
    uint32_t guest_actor = UINT32_MAX;
    assert(bluewake_coop_actor_parent_resolve_process(
        &map, 0x101u, &guest_actor, &actor_id));
    assert(guest_actor == 0x1000u && actor_id == 0xA1u);
    assert(!bluewake_coop_actor_parent_resolve_process(
        &map, 0u, &guest_actor, &actor_id));
    assert(guest_actor == 0u && actor_id == 0u);
    assert(bluewake_coop_actor_parent_process_for_id(&map, 0xB2u,
                                                      &process_id));
    assert(process_id == 0x202u);
    assert(!bluewake_coop_actor_parent_bind(&map, 0x101u, 0x3000u, 0xC3u));
    assert(bluewake_coop_actor_parent_rejection_cached(
        &map, 0x101u, 0x3000u, 0xC3u));
    assert(!bluewake_coop_actor_parent_rejection_retry_due(
        &map, 0x101u, 0x3000u, 0xC3u, 10u, 120u));
    assert(!bluewake_coop_actor_parent_rejection_retry_due(
        &map, 0x101u, 0x3000u, 0xC3u, 129u, 120u));
    assert(bluewake_coop_actor_parent_rejection_retry_due(
        &map, 0x101u, 0x3000u, 0xC3u, 130u, 120u));
    assert(!bluewake_coop_actor_parent_rejection_retry_due(
        &map, 0x101u, 0x3000u, 0xC3u, 249u, 120u));
    // Per-frame actor hooks may repeat an unchanged conflict many times.
    // The exact rejection is memoized without making it valid.
    assert(!bluewake_coop_actor_parent_bind(&map, 0x101u, 0x3000u, 0xC3u));
    assert(map.rejected_count == 1u);
    // Unrelated new actors do not invalidate a conflict that remains present.
    assert(bluewake_coop_actor_parent_bind(&map, 0x404u, 0x4000u, 0xD4u));
    assert(!bluewake_coop_actor_parent_bind(&map, 0x101u, 0x3000u, 0xC3u));
    assert(map.rejected_count == 1u);
    assert(!bluewake_coop_actor_parent_bind(&map, 0x303u, 0x3000u, 0xA1u));
    assert(bluewake_coop_actor_parent_forget(&map, 0x1000u));
    assert(!bluewake_coop_actor_parent_rejection_cached(
        &map, 0x101u, 0x3000u, 0xC3u));
    assert(!bluewake_coop_actor_parent_rejection_retry_due(
        &map, 0x101u, 0x3000u, 0xC3u, 131u, 120u));
    assert(!bluewake_coop_actor_parent_id_for_process(&map, 0x101u,
                                                       &actor_id));
    assert(map.count == 2u);
    // Removing the conflicting owner invalidates cached rejections, so a
    // legitimate replacement binding can proceed immediately.
    assert(bluewake_coop_actor_parent_bind(&map, 0x101u, 0x3000u, 0xC3u));
    assert(bluewake_coop_actor_parent_id_for_process(&map, 0x101u,
                                                      &actor_id));
    assert(actor_id == 0xC3u);
    bluewake_coop_actor_parent_reset(&map);
    assert(map.count == 0u);
    assert(!bluewake_coop_actor_parent_rejection_cached(
        &map, 0x101u, 0x3000u, 0xC3u));

    // A real scene can contain far more independent stale conflicts than the
    // old 32-entry cache. All of them must remain cheap cache hits until their
    // retry interval expires.
    BlueWakeCoopActorParentMap scene_conflicts = {0};
    assert(bluewake_coop_actor_parent_bind(&scene_conflicts, 0x111u,
                                            0x1000u, 0xA11u));
    for (uint32_t i = 0u; i < 198u; ++i) {
        const uint32_t guest_actor = 0x10000u + i * 0x100u;
        const uint64_t conflicting_actor_id = 0x100000u + i;
        assert(!bluewake_coop_actor_parent_bind(
            &scene_conflicts, 0x111u, guest_actor,
            conflicting_actor_id));
        assert(bluewake_coop_actor_parent_rejection_cached(
            &scene_conflicts, 0x111u, guest_actor,
            conflicting_actor_id));
    }
    assert(scene_conflicts.rejected_count == 198u);
    assert(!bluewake_coop_actor_parent_rejection_retry_due(
        &scene_conflicts, 0x111u, 0x10000u, 0x100000u, 10u, 120u));
    assert(!bluewake_coop_actor_parent_rejection_retry_due(
        &scene_conflicts, 0x111u, 0x10000u, 0x100000u, 129u, 120u));
    assert(bluewake_coop_actor_parent_rejection_retry_due(
        &scene_conflicts, 0x111u, 0x10000u, 0x100000u, 130u, 120u));
    assert(bluewake_coop_actor_parent_rejection_forget(
        &scene_conflicts, 0x111u, 0x10000u, 0x100000u));
    assert(!bluewake_coop_actor_parent_rejection_cached(
        &scene_conflicts, 0x111u, 0x10000u, 0x100000u));
    assert(!bluewake_coop_actor_parent_rejection_retry_due(
        &scene_conflicts, 0x111u, 0x10000u, 0x100000u, 130u, 120u));

    BlueWakeCoopActorParentMap recycled = {0};
    assert(bluewake_coop_actor_parent_bind(&recycled, 0x101u, 0x1000u,
                                            0xA1u));
    assert(bluewake_coop_actor_parent_bind(&recycled, 0x303u, 0x1000u,
                                            0xA1u));
    assert(!bluewake_coop_actor_parent_id_for_process(&recycled, 0x101u,
                                                       &actor_id));
    assert(bluewake_coop_actor_parent_id_for_process(&recycled, 0x303u,
                                                      &actor_id));
    assert(actor_id == 0xA1u);
    assert(bluewake_coop_actor_parent_process_for_id(&recycled, 0xA1u,
                                                      &process_id));
    assert(process_id == 0x303u);
    assert(!bluewake_coop_actor_parent_bind(&recycled, 0x303u, 0x2000u,
                                             0xB2u));
    assert(!bluewake_coop_actor_parent_bind(&recycled, 0x404u, 0x1000u,
                                             0xB2u));
    // Corrupt/ambiguous maps fail closed even though the normal bind API
    // prevents creating this state.
    recycled.entries[recycled.count++] = recycled.entries[0];
    guest_actor = UINT32_MAX;
    actor_id = UINT64_MAX;
    assert(!bluewake_coop_actor_parent_resolve_process(
        &recycled, 0x303u, &guest_actor, &actor_id));
    assert(guest_actor == 0u && actor_id == 0u);

    // Pending children must obey the same ambiguity rule as direct process
    // resolution. A duplicate process mapping must not release a child for
    // binding against whichever parent entry happens to appear first.
    BlueWakeCoopActorParentMap ambiguous_parent = {0};
    BlueWakeCoopPendingActors ambiguous_pending = {0};
    assert(bluewake_coop_actor_parent_bind(&ambiguous_parent, 0x505u,
                                            0x5000u, 0xE5u));
    assert(bluewake_coop_actor_pending_add(&ambiguous_pending, 0x6000u,
                                           0x505u));
    ambiguous_parent.entries[ambiguous_parent.count++] =
        (BlueWakeCoopActorParentEntry){
            .process_id = 0x505u,
            .guest_actor = 0x5100u,
            .actor_id = 0xE6u,
        };
    guest_actor = UINT32_MAX;
    assert(!bluewake_coop_actor_pending_take_resolvable(
        &ambiguous_pending, &ambiguous_parent, &guest_actor));
    assert(guest_actor == 0u && ambiguous_pending.count == 1u);
    --ambiguous_parent.count;
    assert(bluewake_coop_actor_pending_take_resolvable(
        &ambiguous_pending, &ambiguous_parent, &guest_actor));
    assert(guest_actor == 0x6000u && ambiguous_pending.count == 0u);

    // A child registered before its parent identity is queued, then becomes
    // retryable as soon as the parent is bound. The same rule supports deeper
    // actor trees without depending on process registration order.
    BlueWakeCoopActorParentMap ordered = {0};
    BlueWakeCoopPendingActors pending = {0};
    guest_actor = 0u;
    assert(bluewake_coop_actor_pending_add(&pending, 0x2000u, 0x101u));
    assert(bluewake_coop_actor_pending_add(&pending, 0x2000u, 0x101u));
    // The parent process is identity input for descendants. A conflicting
    // registration for the same guest actor must not overwrite it.
    assert(!bluewake_coop_actor_pending_add(&pending, 0x2000u, 0x303u));
    assert(bluewake_coop_actor_pending_add(&pending, 0x3000u, 0x202u));
    assert(!bluewake_coop_actor_pending_add(&pending, 0x6000u, 0u));
    assert(!bluewake_coop_actor_pending_take_resolvable(
        &pending, &ordered, &guest_actor));
    assert(bluewake_coop_actor_parent_bind(&ordered, 0x101u, 0x1000u,
                                            0xA1u));
    assert(bluewake_coop_actor_pending_take_resolvable(
        &pending, &ordered, &guest_actor));
    assert(guest_actor == 0x2000u);
    assert(bluewake_coop_actor_parent_bind(&ordered, 0x202u, 0x2000u,
                                            0xB2u));
    assert(bluewake_coop_actor_pending_take_resolvable(
        &pending, &ordered, &guest_actor));
    assert(guest_actor == 0x3000u);
    assert(pending.count == 0u);
    assert(bluewake_coop_actor_pending_add(&pending, 0x4000u, 0x404u));
    assert(bluewake_coop_actor_pending_forget(&pending, 0x4000u));
    assert(pending.count == 0u);
    assert(bluewake_coop_actor_pending_add(
        &pending, 0x5000u, UINT32_MAX));
    assert(bluewake_coop_actor_pending_take_resolvable(
        &pending, &ordered, &guest_actor));
    assert(guest_actor == 0x5000u && pending.count == 0u);

    // Exercise every bucket chain at the parent map's supported capacity.
    // These lookups are used from actor execute hooks and must keep resolving
    // correctly after removals compact the canonical entry array.
    BlueWakeCoopActorParentMap full = {0};
    for (uint32_t i = 0u; i < BLUEWAKE_COOP_ACTOR_PARENT_CAPACITY; ++i)
        assert(bluewake_coop_actor_parent_bind(
            &full, 0x10000u + i, 0x100000u + i,
            UINT64_C(0x100000000) + i));
    assert(full.indexes_valid &&
           full.indexed_count == BLUEWAKE_COOP_ACTOR_PARENT_CAPACITY);
    for (uint32_t i = 0u; i < BLUEWAKE_COOP_ACTOR_PARENT_CAPACITY; ++i) {
        assert(bluewake_coop_actor_parent_id_for_process(
            &full, 0x10000u + i, &actor_id));
        assert(actor_id == UINT64_C(0x100000000) + i);
        assert(bluewake_coop_actor_parent_process_for_id(
            &full, UINT64_C(0x100000000) + i, &process_id));
        assert(process_id == 0x10000u + i);
        assert(bluewake_coop_actor_parent_resolve_process(
            &full, 0x10000u + i, &guest_actor, &actor_id));
        assert(guest_actor == 0x100000u + i);
        assert(actor_id == UINT64_C(0x100000000) + i);
    }
    assert(bluewake_coop_actor_parent_forget(&full, 0x100100u));
    assert(!bluewake_coop_actor_parent_id_for_process(
        &full, 0x10100u, &actor_id));
    assert(bluewake_coop_actor_parent_bind(
        &full, 0x20000u, 0x200000u, UINT64_C(0x200000000)));
    assert(bluewake_coop_actor_parent_id_for_process(
        &full, 0x20000u, &actor_id));
    assert(actor_id == UINT64_C(0x200000000));
    bluewake_coop_actor_parent_reset(&full);
    assert(full.count == 0u && full.indexes_valid);
    return 0;
}
