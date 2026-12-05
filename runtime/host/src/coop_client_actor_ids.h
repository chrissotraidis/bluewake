// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_CLIENT_ACTOR_IDS_H
#define BLUEWAKE_COOP_CLIENT_ACTOR_IDS_H

#include <string.h>
#include "coop_protocol.h"

// Check the flattened actor list after page assembly without changing its
// ordering. Radix-sort actor indices in O(8n) time with bounded scratch sized
// to the protocol's maximum logical frame.
static inline bool bluewake_coop_actor_ids_unique(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count) {
    if (actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
        (actor_count != 0u && actors == NULL))
        return false;
    uint16_t indices[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
    uint16_t scratch[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
    uint16_t buckets[256];
    for (uint16_t i = 0u; i < actor_count; ++i)
        indices[i] = i;
    uint16_t* sorted = indices;
    uint16_t* output = scratch;
    for (unsigned byte = 0u; byte < sizeof(uint64_t); ++byte) {
        memset(buckets, 0, sizeof(buckets));
        const unsigned shift = byte * 8u;
        for (uint16_t i = 0u; i < actor_count; ++i)
            ++buckets[(uint8_t)(actors[sorted[i]].actor_id >> shift)];
        uint16_t offset = 0u;
        for (unsigned bucket = 0u; bucket < 256u; ++bucket) {
            const uint16_t count = buckets[bucket];
            buckets[bucket] = offset;
            offset = (uint16_t)(offset + count);
        }
        for (uint16_t i = 0u; i < actor_count; ++i) {
            const uint8_t bucket =
                (uint8_t)(actors[sorted[i]].actor_id >> shift);
            output[buckets[bucket]++] = sorted[i];
        }
        uint16_t* const previous = sorted;
        sorted = output;
        output = previous;
    }
    for (uint16_t i = 1u; i < actor_count; ++i) {
        if (actors[sorted[i - 1u]].actor_id ==
            actors[sorted[i]].actor_id)
            return false;
    }
    return true;
}

#endif
