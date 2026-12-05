// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_parent.h"

#include <string.h>

static uint32_t parent_hash32(uint32_t value) {
    value ^= value >> 16u;
    value *= UINT32_C(0x7FEB352D);
    value ^= value >> 15u;
    value *= UINT32_C(0x846CA68B);
    value ^= value >> 16u;
    return value & (BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY - 1u);
}

static uint32_t parent_hash64(uint64_t value) {
    value ^= value >> 33u;
    value *= UINT64_C(0xFF51AFD7ED558CCD);
    value ^= value >> 33u;
    value *= UINT64_C(0xC4CEB9FE1A85EC53);
    value ^= value >> 33u;
    return (uint32_t)value &
        (BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY - 1u);
}

static uint32_t rejection_hash(uint32_t process_id, uint32_t guest_actor,
                               uint64_t actor_id) {
    uint32_t mixed = process_id ^ (guest_actor + UINT32_C(0x9E3779B9) +
        (process_id << 6u) + (process_id >> 2u));
    mixed ^= (uint32_t)actor_id + UINT32_C(0x85EBCA6B) +
        (mixed << 6u) + (mixed >> 2u);
    mixed ^= (uint32_t)(actor_id >> 32u) + UINT32_C(0xC2B2AE35) +
        (mixed << 6u) + (mixed >> 2u);
    return parent_hash32(mixed);
}

static uint16_t rejection_find(const BlueWakeCoopActorParentMap* map,
    uint32_t process_id, uint32_t guest_actor, uint64_t actor_id,
    uint16_t* bucket_out) {
    if (bucket_out != NULL)
        *bucket_out = UINT16_MAX;
    if (map == NULL || process_id == 0u || process_id == UINT32_MAX ||
        guest_actor == 0u || actor_id == 0u)
        return UINT16_MAX;
    uint32_t bucket = rejection_hash(process_id, guest_actor, actor_id);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_ACTOR_PARENT_REJECT_INDEX_CAPACITY; ++probe) {
        const uint16_t encoded = map->rejected_index[bucket];
        if (encoded == 0u)
            return UINT16_MAX;
        if (encoded != UINT16_MAX) {
            const uint16_t entry_index = (uint16_t)(encoded - 1u);
            if (entry_index >= BLUEWAKE_COOP_ACTOR_PARENT_REJECT_CACHE_CAPACITY)
                return UINT16_MAX;
            const BlueWakeCoopActorParentRejection* entry =
                &map->rejected[entry_index];
            if (entry->process_id == process_id &&
                entry->guest_actor == guest_actor &&
                entry->actor_id == actor_id) {
                if (bucket_out != NULL)
                    *bucket_out = (uint16_t)bucket;
                return entry_index;
            }
        }
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_ACTOR_PARENT_REJECT_INDEX_CAPACITY - 1u);
    }
    return UINT16_MAX;
}

static bool rejection_index_insert(BlueWakeCoopActorParentMap* map,
                                   uint16_t entry_index) {
    const BlueWakeCoopActorParentRejection* entry =
        &map->rejected[entry_index];
    uint32_t bucket = rejection_hash(entry->process_id, entry->guest_actor,
                                     entry->actor_id);
    uint16_t first_tombstone = UINT16_MAX;
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_ACTOR_PARENT_REJECT_INDEX_CAPACITY; ++probe) {
        const uint16_t encoded = map->rejected_index[bucket];
        if (encoded == UINT16_MAX && first_tombstone == UINT16_MAX)
            first_tombstone = (uint16_t)bucket;
        if (encoded == 0u) {
            const uint16_t target = first_tombstone == UINT16_MAX
                ? (uint16_t)bucket : first_tombstone;
            map->rejected_index[target] = (uint16_t)(entry_index + 1u);
            return true;
        }
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_ACTOR_PARENT_REJECT_INDEX_CAPACITY - 1u);
    }
    if (first_tombstone != UINT16_MAX) {
        map->rejected_index[first_tombstone] =
            (uint16_t)(entry_index + 1u);
        return true;
    }
    return false;
}

static void rejection_cache_reset(BlueWakeCoopActorParentMap* map) {
    memset(map->rejected, 0, sizeof(map->rejected));
    memset(map->rejected_index, 0, sizeof(map->rejected_index));
    map->rejected_count = 0u;
    map->rejected_next = 0u;
}

static void rejection_store(BlueWakeCoopActorParentMap* map,
    uint32_t process_id, uint32_t guest_actor, uint64_t actor_id) {
    uint16_t entry_index = rejection_find(map, process_id, guest_actor,
                                         actor_id, NULL);
    if (entry_index != UINT16_MAX) {
        map->rejected[entry_index].retry_after_retrace = 0u;
        return;
    }

    if (map->rejected_count < BLUEWAKE_COOP_ACTOR_PARENT_REJECT_CACHE_CAPACITY) {
        for (uint16_t offset = 0u;
             offset < BLUEWAKE_COOP_ACTOR_PARENT_REJECT_CACHE_CAPACITY;
             ++offset) {
            const uint16_t candidate = (uint16_t)(
                (map->rejected_next + offset) &
                (BLUEWAKE_COOP_ACTOR_PARENT_REJECT_CACHE_CAPACITY - 1u));
            if (map->rejected[candidate].process_id != 0u)
                continue;
            entry_index = candidate;
            ++map->rejected_count;
            map->rejected_next = (uint16_t)((candidate + 1u) &
                (BLUEWAKE_COOP_ACTOR_PARENT_REJECT_CACHE_CAPACITY - 1u));
            break;
        }
    } else {
        entry_index = map->rejected_next;
        uint16_t old_bucket = UINT16_MAX;
        if (rejection_find(map, map->rejected[entry_index].process_id,
                           map->rejected[entry_index].guest_actor,
                           map->rejected[entry_index].actor_id,
                           &old_bucket) != UINT16_MAX &&
            old_bucket != UINT16_MAX)
            map->rejected_index[old_bucket] = UINT16_MAX;
        map->rejected_next = (uint16_t)((entry_index + 1u) &
            (BLUEWAKE_COOP_ACTOR_PARENT_REJECT_CACHE_CAPACITY - 1u));
    }
    if (entry_index == UINT16_MAX)
        return;
    map->rejected[entry_index] = (BlueWakeCoopActorParentRejection){
        .process_id = process_id,
        .guest_actor = guest_actor,
        .actor_id = actor_id,
        .retry_after_retrace = 0u,
    };
    (void)rejection_index_insert(map, entry_index);
}

static bool parent_index_insert(uint16_t* index, uint32_t bucket,
    uint16_t entry_index) {
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY; ++probe) {
        if (index[bucket] == 0u) {
            index[bucket] = (uint16_t)(entry_index + 1u);
            return true;
        }
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY - 1u);
    }
    return false;
}

static bool parent_indexes_rebuild(BlueWakeCoopActorParentMap* map) {
    memset(map->process_index, 0, sizeof(map->process_index));
    memset(map->guest_index, 0, sizeof(map->guest_index));
    memset(map->actor_index, 0, sizeof(map->actor_index));
    map->indexes_valid = false;
    map->indexed_count = map->count;
    if (map->count > BLUEWAKE_COOP_ACTOR_PARENT_CAPACITY)
        return false;
    for (uint16_t i = 0u; i < map->count; ++i) {
        const BlueWakeCoopActorParentEntry* entry = &map->entries[i];
        if (entry->process_id == 0u || entry->process_id == UINT32_MAX ||
            entry->guest_actor == 0u || entry->actor_id == 0u ||
            !parent_index_insert(map->process_index,
                                 parent_hash32(entry->process_id), i) ||
            !parent_index_insert(map->guest_index,
                                 parent_hash32(entry->guest_actor), i) ||
            !parent_index_insert(map->actor_index,
                                 parent_hash64(entry->actor_id), i))
            return false;
        // Duplicate keys make the canonical map ambiguous. Leave it on the
        // validated linear fallback path rather than trusting partial indexes.
        for (uint16_t j = 0u; j < i; ++j)
            if (map->entries[j].process_id == entry->process_id ||
                map->entries[j].guest_actor == entry->guest_actor ||
                map->entries[j].actor_id == entry->actor_id)
                return false;
    }
    map->indexes_valid = true;
    return true;
}

static bool parent_indexes_ready(const BlueWakeCoopActorParentMap* map) {
    return map->indexes_valid && map->indexed_count == map->count;
}

static uint16_t parent_index_find32(const BlueWakeCoopActorParentMap* map,
    const uint16_t* index, uint32_t key, uint32_t bucket,
    uint8_t key_kind) {
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY; ++probe) {
        const uint16_t encoded = index[bucket];
        if (encoded == 0u)
            return UINT16_MAX;
        const uint16_t entry_index = (uint16_t)(encoded - 1u);
        if (entry_index >= map->count)
            return UINT16_MAX;
        const BlueWakeCoopActorParentEntry* entry =
            &map->entries[entry_index];
        const uint32_t candidate = key_kind == 0u ? entry->process_id
            : key_kind == 1u ? entry->guest_actor : 0u;
        if (candidate == key)
            return entry_index;
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY - 1u);
    }
    return UINT16_MAX;
}

static uint16_t parent_index_find64(const BlueWakeCoopActorParentMap* map,
    uint64_t key) {
    uint32_t bucket = parent_hash64(key);
    for (uint32_t probe = 0u;
         probe < BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY; ++probe) {
        const uint16_t encoded = map->actor_index[bucket];
        if (encoded == 0u)
            return UINT16_MAX;
        const uint16_t entry_index = (uint16_t)(encoded - 1u);
        if (entry_index >= map->count)
            return UINT16_MAX;
        if (map->entries[entry_index].actor_id == key)
            return entry_index;
        bucket = (bucket + 1u) &
            (BLUEWAKE_COOP_ACTOR_PARENT_INDEX_CAPACITY - 1u);
    }
    return UINT16_MAX;
}

bool bluewake_coop_actor_parent_rejection_cached(
    const BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint32_t guest_actor, uint64_t actor_id) {
    return rejection_find(map, process_id, guest_actor, actor_id, NULL) !=
        UINT16_MAX;
}

bool bluewake_coop_actor_parent_rejection_retry_due(
    BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint32_t guest_actor, uint64_t actor_id, uint64_t retrace,
    uint64_t retry_interval) {
    const uint16_t entry_index = rejection_find(
        map, process_id, guest_actor, actor_id, NULL);
    if (entry_index == UINT16_MAX)
        return false;
    BlueWakeCoopActorParentRejection* entry = &map->rejected[entry_index];
    if (entry->retry_after_retrace == 0u) {
        entry->retry_after_retrace = UINT64_MAX - retrace < retry_interval
            ? UINT64_MAX : retrace + retry_interval;
        return false;
    }
    if (retrace < entry->retry_after_retrace)
        return false;
    entry->retry_after_retrace = UINT64_MAX - retrace < retry_interval
        ? UINT64_MAX : retrace + retry_interval;
    return true;
}

bool bluewake_coop_actor_parent_rejection_forget(
    BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint32_t guest_actor, uint64_t actor_id) {
    uint16_t bucket = UINT16_MAX;
    const uint16_t entry_index = rejection_find(
        map, process_id, guest_actor, actor_id, &bucket);
    if (entry_index == UINT16_MAX || bucket == UINT16_MAX)
        return false;
    map->rejected_index[bucket] = UINT16_MAX;
    memset(&map->rejected[entry_index], 0,
           sizeof(map->rejected[entry_index]));
    if (map->rejected_count != 0u)
        --map->rejected_count;
    return true;
}

bool bluewake_coop_actor_parent_bind(BlueWakeCoopActorParentMap* map,
    uint32_t process_id, uint32_t guest_actor, uint64_t actor_id) {
    if (map == NULL || process_id == 0u || process_id == UINT32_MAX ||
        guest_actor == 0u || actor_id == 0u)
        return false;
    if (bluewake_coop_actor_parent_rejection_cached(
            map, process_id, guest_actor, actor_id))
        return false;
    if (map->indexed_count != map->count ||
        (map->count == 0u && !map->indexes_valid))
        (void)parent_indexes_rebuild(map);
    if (parent_indexes_ready(map)) {
        const uint16_t guest_index = parent_index_find32(
            map, map->guest_index, guest_actor,
            parent_hash32(guest_actor), 1u);
        if (guest_index != UINT16_MAX) {
            BlueWakeCoopActorParentEntry* entry =
                &map->entries[guest_index];
            if (entry->actor_id != actor_id)
                goto reject;
            if (entry->process_id != process_id) {
                const uint16_t process_index = parent_index_find32(
                    map, map->process_index, process_id,
                    parent_hash32(process_id), 0u);
                if (process_index != UINT16_MAX &&
                    process_index != guest_index)
                    goto reject;
                entry->process_id = process_id;
                rejection_cache_reset(map);
                (void)parent_indexes_rebuild(map);
            }
            return true;
        }
        if (parent_index_find32(map, map->process_index, process_id,
                                parent_hash32(process_id), 0u) != UINT16_MAX ||
            parent_index_find64(map, actor_id) != UINT16_MAX)
            goto reject;
        if (map->count >= BLUEWAKE_COOP_ACTOR_PARENT_CAPACITY)
            goto reject;
        const uint16_t new_index = map->count;
        map->entries[map->count++] = (BlueWakeCoopActorParentEntry){
            .process_id = process_id,
            .guest_actor = guest_actor,
            .actor_id = actor_id,
        };
        if (!parent_index_insert(map->process_index,
                parent_hash32(process_id), new_index) ||
            !parent_index_insert(map->guest_index,
                parent_hash32(guest_actor), new_index) ||
            !parent_index_insert(map->actor_index,
                parent_hash64(actor_id), new_index)) {
            (void)parent_indexes_rebuild(map);
        } else {
            map->indexed_count = map->count;
        }
        return true;
    }
    for (uint16_t i = 0u; i < map->count; ++i) {
        BlueWakeCoopActorParentEntry* entry = &map->entries[i];
        if (entry->guest_actor == guest_actor) {
            if (entry->actor_id != actor_id)
                goto reject;
            if (entry->process_id != process_id) {
                // Wind Waker can keep an actor object alive while its fpc
                // process record is recycled. Refresh the process mapping
                // only for the exact same guest object and network identity;
                // never let a new process steal another actor's mapping.
                for (uint16_t j = 0u; j < map->count; ++j)
                    if (j != i && map->entries[j].process_id == process_id)
                        goto reject;
                entry->process_id = process_id;
                rejection_cache_reset(map);
                (void)parent_indexes_rebuild(map);
            }
            return true;
        }
        if (entry->process_id == process_id || entry->actor_id == actor_id)
            goto reject;
    }
    if (map->count >= BLUEWAKE_COOP_ACTOR_PARENT_CAPACITY)
        goto reject;
    map->entries[map->count++] = (BlueWakeCoopActorParentEntry){
        .process_id = process_id,
        .guest_actor = guest_actor,
        .actor_id = actor_id,
    };
    (void)parent_indexes_rebuild(map);
    return true;

reject:
    rejection_store(map, process_id, guest_actor, actor_id);
    return false;
}

bool bluewake_coop_actor_parent_id_for_process(
    const BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint64_t* actor_id_out) {
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    if (map == NULL || process_id == 0u || process_id == UINT32_MAX)
        return false;
    if (parent_indexes_ready(map)) {
        const uint16_t index = parent_index_find32(
            map, map->process_index, process_id,
            parent_hash32(process_id), 0u);
        if (index == UINT16_MAX)
            return false;
        if (actor_id_out != NULL)
            *actor_id_out = map->entries[index].actor_id;
        return true;
    }
    for (uint16_t i = 0u; i < map->count; ++i)
        if (map->entries[i].process_id == process_id) {
            if (actor_id_out != NULL)
                *actor_id_out = map->entries[i].actor_id;
            return true;
        }
    return false;
}

bool bluewake_coop_actor_parent_resolve_process(
    const BlueWakeCoopActorParentMap* map, uint32_t process_id,
    uint32_t* guest_actor_out, uint64_t* actor_id_out) {
    if (guest_actor_out != NULL)
        *guest_actor_out = 0u;
    if (actor_id_out != NULL)
        *actor_id_out = 0u;
    if (map == NULL || process_id == 0u || process_id == UINT32_MAX)
        return false;
    if (parent_indexes_ready(map)) {
        const uint16_t index = parent_index_find32(
            map, map->process_index, process_id,
            parent_hash32(process_id), 0u);
        if (index == UINT16_MAX)
            return false;
        if (guest_actor_out != NULL)
            *guest_actor_out = map->entries[index].guest_actor;
        if (actor_id_out != NULL)
            *actor_id_out = map->entries[index].actor_id;
        return true;
    }
    uint16_t matches = 0u;
    uint32_t guest_actor = 0u;
    uint64_t actor_id = 0u;
    for (uint16_t i = 0u; i < map->count; ++i) {
        const BlueWakeCoopActorParentEntry* entry = &map->entries[i];
        if (entry->process_id != process_id)
            continue;
        ++matches;
        guest_actor = entry->guest_actor;
        actor_id = entry->actor_id;
    }
    if (matches != 1u || guest_actor == 0u || actor_id == 0u)
        return false;
    if (guest_actor_out != NULL)
        *guest_actor_out = guest_actor;
    if (actor_id_out != NULL)
        *actor_id_out = actor_id;
    return true;
}

bool bluewake_coop_actor_parent_process_for_id(
    const BlueWakeCoopActorParentMap* map, uint64_t actor_id,
    uint32_t* process_id_out) {
    if (process_id_out != NULL)
        *process_id_out = 0u;
    if (map == NULL || actor_id == 0u)
        return false;
    if (parent_indexes_ready(map)) {
        const uint16_t index = parent_index_find64(map, actor_id);
        if (index == UINT16_MAX)
            return false;
        if (process_id_out != NULL)
            *process_id_out = map->entries[index].process_id;
        return true;
    }
    for (uint16_t i = 0u; i < map->count; ++i)
        if (map->entries[i].actor_id == actor_id) {
            if (process_id_out != NULL)
                *process_id_out = map->entries[i].process_id;
            return true;
        }
    return false;
}

bool bluewake_coop_actor_parent_forget(BlueWakeCoopActorParentMap* map,
    uint32_t guest_actor) {
    if (map == NULL || guest_actor == 0u)
        return false;
    if (map->indexed_count != map->count ||
        (map->count == 0u && !map->indexes_valid))
        (void)parent_indexes_rebuild(map);
    if (parent_indexes_ready(map)) {
        const uint16_t index = parent_index_find32(
            map, map->guest_index, guest_actor,
            parent_hash32(guest_actor), 1u);
        if (index == UINT16_MAX)
            return false;
        --map->count;
        if (index != map->count)
            map->entries[index] = map->entries[map->count];
        memset(&map->entries[map->count], 0,
               sizeof(map->entries[map->count]));
        rejection_cache_reset(map);
        (void)parent_indexes_rebuild(map);
        return true;
    }
    for (uint16_t i = 0u; i < map->count; ++i)
        if (map->entries[i].guest_actor == guest_actor) {
            --map->count;
            if (i != map->count)
                map->entries[i] = map->entries[map->count];
            memset(&map->entries[map->count], 0,
                   sizeof(map->entries[map->count]));
            rejection_cache_reset(map);
            (void)parent_indexes_rebuild(map);
            return true;
        }
    return false;
}

void bluewake_coop_actor_parent_reset(BlueWakeCoopActorParentMap* map) {
    if (map != NULL) {
        memset(map, 0, sizeof(*map));
        map->indexes_valid = true;
    }
}

bool bluewake_coop_actor_pending_add(BlueWakeCoopPendingActors* pending,
    uint32_t guest_actor, uint32_t parent_process_id) {
    if (pending == NULL || guest_actor == 0u || parent_process_id == 0u)
        return false;
    for (uint16_t i = 0u; i < pending->count; ++i)
        if (pending->entries[i].guest_actor == guest_actor) {
            // A pending actor's parent is part of its eventual stable
            // identity. Repeated registration may be idempotent, but do not
            // silently re-parent the same guest object when its process
            // address is reused or its metadata is inconsistent.
            return pending->entries[i].parent_process_id == parent_process_id;
        }
    if (pending->count >= BLUEWAKE_COOP_ACTOR_PENDING_CAPACITY)
        return false;
    pending->entries[pending->count++] = (BlueWakeCoopPendingActor){
        .guest_actor = guest_actor,
        .parent_process_id = parent_process_id,
    };
    return true;
}

bool bluewake_coop_actor_pending_take_resolvable(
    BlueWakeCoopPendingActors* pending,
    const BlueWakeCoopActorParentMap* parents, uint32_t* guest_actor_out) {
    if (guest_actor_out != NULL)
        *guest_actor_out = 0u;
    if (pending == NULL || parents == NULL)
        return false;
    for (uint16_t i = 0u; i < pending->count; ++i) {
        if (pending->entries[i].parent_process_id != UINT32_MAX) {
            uint32_t parent_guest_actor = 0u;
            uint64_t parent_actor_id = 0u;
            if (!bluewake_coop_actor_parent_resolve_process(
                    parents, pending->entries[i].parent_process_id,
                    &parent_guest_actor, &parent_actor_id))
                continue;
        }
        if (guest_actor_out != NULL)
            *guest_actor_out = pending->entries[i].guest_actor;
        --pending->count;
        if (i != pending->count)
            pending->entries[i] = pending->entries[pending->count];
        memset(&pending->entries[pending->count], 0,
               sizeof(pending->entries[pending->count]));
        return true;
    }
    return false;
}

bool bluewake_coop_actor_pending_forget(BlueWakeCoopPendingActors* pending,
    uint32_t guest_actor) {
    if (pending == NULL || guest_actor == 0u)
        return false;
    for (uint16_t i = 0u; i < pending->count; ++i)
        if (pending->entries[i].guest_actor == guest_actor) {
            --pending->count;
            if (i != pending->count)
                pending->entries[i] = pending->entries[pending->count];
            memset(&pending->entries[pending->count], 0,
                   sizeof(pending->entries[pending->count]));
            return true;
        }
    return false;
}

void bluewake_coop_actor_pending_reset(BlueWakeCoopPendingActors* pending) {
    if (pending != NULL)
        memset(pending, 0, sizeof(*pending));
}
