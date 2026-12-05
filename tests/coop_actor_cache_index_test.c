// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_cache_index.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

enum { TEST_ACTOR_COUNT = 4096u };

int main(void) {
    BlueWakeCoopActorSnapshot* actors = calloc(TEST_ACTOR_COUNT + 1u,
                                                sizeof(*actors));
    assert(actors != NULL);
    for (uint16_t i = 0u; i < TEST_ACTOR_COUNT; ++i)
        actors[i].actor_id = UINT64_C(0xC001000000000000) +
                             (uint64_t)i * UINT64_C(0x100000001B3);

    BlueWakeCoopActorCacheIndex index;
    assert(bluewake_coop_actor_cache_index_build(
        &index, actors, TEST_ACTOR_COUNT - 1u));
    for (uint16_t i = 0u; i < TEST_ACTOR_COUNT - 1u; ++i)
        assert(bluewake_coop_actor_cache_index_find(
            &index, actors, TEST_ACTOR_COUNT - 1u,
            actors[i].actor_id) == i);
    assert(bluewake_coop_actor_cache_index_find(
        &index, actors, TEST_ACTOR_COUNT - 1u, UINT64_C(0xDEADBEEF)) ==
        UINT16_MAX);

    // Add the cache's final supported entry to the already-built index.
    actors[TEST_ACTOR_COUNT - 1u].actor_id =
        UINT64_C(0x123456789ABCDEF0);
    assert(bluewake_coop_actor_cache_index_insert(
        &index, actors, TEST_ACTOR_COUNT,
        actors[TEST_ACTOR_COUNT - 1u].actor_id,
        TEST_ACTOR_COUNT - 1u));
    assert(bluewake_coop_actor_cache_index_find(
        &index, actors, TEST_ACTOR_COUNT,
        actors[TEST_ACTOR_COUNT - 1u].actor_id) ==
        TEST_ACTOR_COUNT - 1u);

    // Duplicate IDs retain the cache's previous first-match behavior.
    actors[1].actor_id = actors[0].actor_id;
    assert(bluewake_coop_actor_cache_index_build(
        &index, actors, TEST_ACTOR_COUNT));
    assert(bluewake_coop_actor_cache_index_find(
        &index, actors, TEST_ACTOR_COUNT, actors[0].actor_id) == 0u);

    // Room-marker reconciliation removes entries by swapping the final cache
    // item into the removed slot. The old index then points past the new
    // actor_count, which previously made reconciliation append a duplicate.
    actors[0].actor_id = UINT64_C(0xA001);
    actors[1].actor_id = UINT64_C(0xA002);
    actors[2].actor_id = UINT64_C(0xA003);
    assert(bluewake_coop_actor_cache_index_build(&index, actors, 3u));
    actors[1] = actors[2];
    const uint16_t compacted_count = 2u;
    assert(bluewake_coop_actor_cache_index_find(
        &index, actors, compacted_count, actors[1].actor_id) == UINT16_MAX);
    assert(bluewake_coop_actor_cache_index_build(
        &index, actors, compacted_count));
    assert(bluewake_coop_actor_cache_index_find(
        &index, actors, compacted_count, actors[1].actor_id) == 1u);

    memset(&index, 0xA5, sizeof(index));
    assert(!bluewake_coop_actor_cache_index_build(
        &index, actors, TEST_ACTOR_COUNT + 1u));
    assert(bluewake_coop_actor_cache_index_find(
        &index, actors, TEST_ACTOR_COUNT + 1u,
        actors[TEST_ACTOR_COUNT].actor_id) == UINT16_MAX);
    free(actors);
    return 0;
}
