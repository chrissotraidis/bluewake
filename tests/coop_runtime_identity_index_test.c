// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_runtime_identity_index.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

static void test_lookup_and_misses(void) {
    BlueWakeCoopRuntimeIdentityEntry entries[4] = {0};
    entries[0].guest_actor = UINT32_C(0x81001000);
    entries[0].actor_id = UINT64_C(0x1001);
    entries[1].guest_actor = UINT32_C(0x82002000);
    entries[1].actor_id = UINT64_C(0x1002);
    entries[2].guest_actor = UINT32_C(0x83003000);
    entries[2].actor_id = UINT64_C(0x1003);
    entries[3].guest_actor = UINT32_C(0x84004000);
    entries[3].actor_id = UINT64_C(0x1004);

    BlueWakeCoopRuntimeIdentityIndex index;
    assert(bluewake_coop_runtime_identity_index_build(
        &index, entries, 4u));
    for (size_t i = 0u; i < 4u; ++i) {
        const BlueWakeCoopRuntimeIdentityEntry* found =
            bluewake_coop_runtime_identity_index_find(
                &index, entries[i].guest_actor);
        assert(found == &entries[i]);
        assert(found->actor_id == entries[i].actor_id);
        assert(bluewake_coop_runtime_identity_index_find_actor_id(
                   &index, entries[i].actor_id) == &entries[i]);
    }
    assert(bluewake_coop_runtime_identity_index_find(&index, 0u) == NULL);
    assert(bluewake_coop_runtime_identity_index_find(
        &index, UINT32_C(0x85005000)) == NULL);
    assert(bluewake_coop_runtime_identity_index_find_actor_id(
        &index, UINT64_C(0xFFFF)) == NULL);

    entries[2].guest_actor = UINT32_C(0x99999000);
    assert(bluewake_coop_runtime_identity_index_find(
        &index, UINT32_C(0x83003000)) == NULL);
}

static void test_actor_id_lookup_omits_pending_and_rejects_duplicates(void) {
    BlueWakeCoopRuntimeIdentityEntry entries[4] = {0};
    entries[0].guest_actor = UINT32_C(0x81001000);
    entries[0].actor_id = UINT64_C(0x1001);
    entries[1].guest_actor = UINT32_C(0x82002000);
    // A locally observed actor remains pending until an authoritative server
    // birth grant assigns its canonical identity.
    entries[2].guest_actor = UINT32_C(0x83003000);
    entries[2].actor_id = UINT64_C(0x1001);
    entries[3].guest_actor = UINT32_C(0x84004000);
    entries[3].actor_id = UINT64_C(0x1003);

    BlueWakeCoopRuntimeIdentityIndex index;
    assert(bluewake_coop_runtime_identity_index_build(
        &index, entries, 4u));
    assert(bluewake_coop_runtime_identity_index_find_actor_id(
        &index, 0u) == NULL);
    assert(bluewake_coop_runtime_identity_index_find_actor_id(
        &index, UINT64_C(0x1001)) == NULL);
    assert(bluewake_coop_runtime_identity_index_find_actor_id(
        &index, UINT64_C(0x1003)) == &entries[3]);
    assert(bluewake_coop_runtime_identity_index_find(
        &index, entries[0].guest_actor) == &entries[0]);
}

static void test_invalid_builds_fail_closed(void) {
    BlueWakeCoopRuntimeIdentityIndex index;
    BlueWakeCoopRuntimeIdentityEntry entries[2] = {0};
    entries[0].guest_actor = UINT32_C(0x81001000);
    entries[1].guest_actor = UINT32_C(0x81001000);

    assert(!bluewake_coop_runtime_identity_index_build(
        &index, entries, 2u));
    assert(bluewake_coop_runtime_identity_index_find(
        &index, entries[0].guest_actor) == NULL);

    entries[1].guest_actor = 0u;
    assert(!bluewake_coop_runtime_identity_index_build(
        &index, entries, 2u));
    assert(bluewake_coop_runtime_identity_index_find(
        &index, entries[0].guest_actor) == NULL);

    assert(!bluewake_coop_runtime_identity_index_build(&index, NULL, 1u));
    assert(bluewake_coop_runtime_identity_index_find(&index, 1u) == NULL);
    assert(!bluewake_coop_runtime_identity_index_build(
        &index, entries, (uint16_t)(BLUEWAKE_COOP_RUNTIME_IDENTITY_CAPACITY +
                                    1u)));
    assert(bluewake_coop_runtime_identity_index_find(&index, 1u) == NULL);

    assert(bluewake_coop_runtime_identity_index_build(&index, NULL, 0u));
    assert(bluewake_coop_runtime_identity_index_find(&index, 1u) == NULL);
    assert(!bluewake_coop_runtime_identity_index_build(NULL, NULL, 0u));
    assert(bluewake_coop_runtime_identity_index_find(NULL, 1u) == NULL);
}

int main(void) {
    test_lookup_and_misses();
    test_actor_id_lookup_omits_pending_and_rejects_duplicates();
    test_invalid_builds_fail_closed();
    return 0;
}
