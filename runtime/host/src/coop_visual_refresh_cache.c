// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_visual_refresh_cache.h"

#include <string.h>

static uint32_t visual_pose_slot(uint32_t actor) {
    actor ^= actor >> 16;
    actor *= UINT32_C(0x7feb352d);
    actor ^= actor >> 15;
    actor *= UINT32_C(0x846ca68b);
    actor ^= actor >> 16;
    return actor & (BLUEWAKE_COOP_VISUAL_REFRESH_CACHE_CAPACITY - 1u);
}

static bool visual_pose_equal(const BlueWakeCoopVisualPose* left,
                              const BlueWakeCoopVisualPose* right) {
    return left->actor == right->actor &&
        left->process_id == right->process_id &&
        left->model == right->model && left->actor_id == right->actor_id &&
        memcmp(left->position_bits, right->position_bits,
               sizeof(left->position_bits)) == 0 &&
        memcmp(left->scale_bits, right->scale_bits,
               sizeof(left->scale_bits)) == 0 &&
        memcmp(left->shape_angles, right->shape_angles,
               sizeof(left->shape_angles)) == 0;
}

bool bluewake_coop_visual_refresh_cache_contains(
    const BlueWakeCoopVisualRefreshCache* cache,
    const BlueWakeCoopVisualPose* pose) {
    if (cache == NULL || pose == NULL || pose->actor == 0u ||
        pose->process_id == 0u || pose->process_id == UINT32_MAX ||
        pose->model == 0u || pose->actor_id == 0u)
        return false;
    const BlueWakeCoopVisualRefreshCacheEntry* entry =
        &cache->entries[visual_pose_slot(pose->actor)];
    return entry->valid && visual_pose_equal(&entry->pose, pose);
}

void bluewake_coop_visual_refresh_cache_store(
    BlueWakeCoopVisualRefreshCache* cache,
    const BlueWakeCoopVisualPose* pose) {
    if (cache == NULL || pose == NULL || pose->actor == 0u ||
        pose->process_id == 0u || pose->process_id == UINT32_MAX ||
        pose->model == 0u || pose->actor_id == 0u)
        return;
    BlueWakeCoopVisualRefreshCacheEntry* entry =
        &cache->entries[visual_pose_slot(pose->actor)];
    entry->pose = *pose;
    entry->valid = true;
}

void bluewake_coop_visual_refresh_cache_forget_actor(
    BlueWakeCoopVisualRefreshCache* cache, uint32_t actor) {
    if (cache == NULL || actor == 0u)
        return;
    BlueWakeCoopVisualRefreshCacheEntry* entry =
        &cache->entries[visual_pose_slot(actor)];
    if (entry->valid && entry->pose.actor == actor)
        memset(entry, 0, sizeof(*entry));
}
