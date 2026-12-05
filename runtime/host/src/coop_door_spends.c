#include "coop_door_spends.h"

#include <string.h>

static bool candidate_fresh(const BlueWakeCoopDoorSpendCandidate* candidate,
                            uint64_t retrace) {
    return candidate->active != 0u &&
        (candidate->confirmed != 0u ||
         (candidate->observed_retrace <= retrace &&
          retrace - candidate->observed_retrace <=
              BLUEWAKE_COOP_DOOR_SPEND_EXPIRY_RETRACES));
}

static void expire_candidates(BlueWakeCoopDoorSpends* queue,
                              uint64_t retrace) {
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i) {
        BlueWakeCoopDoorSpendCandidate* candidate = &queue->candidates[i];
        if (candidate->active != 0u && candidate->confirmed == 0u &&
            !candidate_fresh(candidate, retrace))
            memset(candidate, 0, sizeof(*candidate));
    }
}

void bluewake_coop_door_spends_reset(BlueWakeCoopDoorSpends* queue) {
    if (queue != NULL)
        memset(queue, 0, sizeof(*queue));
}

bool bluewake_coop_door_spends_note(
    BlueWakeCoopDoorSpends* queue, uint64_t actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t key_stage, uint64_t retrace) {
    return bluewake_coop_door_spends_note_with_switch(
        queue, actor_id, stage_name, room, key_stage,
        (uint16_t)BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(0u, 0u), retrace);
}

bool bluewake_coop_door_spends_note_with_switch(
    BlueWakeCoopDoorSpends* queue, uint64_t actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t key_stage, uint16_t switch_metadata, uint64_t retrace) {
    if (queue == NULL || actor_id == 0u || stage_name == NULL || retrace == 0u ||
        key_stage >= BLUEWAKE_COOP_PROGRESS_STAGES ||
        !BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID_VALUE(switch_metadata))
        return false;
    expire_candidates(queue, retrace);
    BlueWakeCoopDoorSpendCandidate* free_candidate = NULL;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i) {
        BlueWakeCoopDoorSpendCandidate* candidate = &queue->candidates[i];
        if (candidate->active == 0u) {
            if (free_candidate == NULL)
                free_candidate = candidate;
            continue;
        }
        if (candidate->actor_id == actor_id &&
            memcmp(candidate->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            // Stable actor identity denotes one placed door. Conflicting
            // room/key metadata must not create a second spend candidate for
            // that door (and thereby inflate a multi-key confirmation count).
            if (candidate->room != room || candidate->key_stage != key_stage ||
                candidate->switch_metadata != switch_metadata)
                return false;
            // Re-observing one placed door refreshes its age, never its count.
            candidate->observed_retrace = retrace;
            return true;
        }
    }
    if (free_candidate == NULL)
        return false;
    memset(free_candidate, 0, sizeof(*free_candidate));
    free_candidate->actor_id = actor_id;
    free_candidate->observed_retrace = retrace;
    free_candidate->key_stage = key_stage;
    free_candidate->switch_metadata = switch_metadata;
    free_candidate->room = room;
    free_candidate->active = 1u;
    memcpy(free_candidate->stage_name, stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    return true;
}

BlueWakeCoopDoorSpendMatch bluewake_coop_door_spends_confirm(
    BlueWakeCoopDoorSpends* queue, const uint8_t stage_name[
        BLUEWAKE_COOP_STAGE_NAME_SIZE], uint8_t key_stage,
    uint8_t spend_count, uint64_t retrace) {
    if (queue == NULL || stage_name == NULL ||
        key_stage >= BLUEWAKE_COOP_PROGRESS_STAGES || spend_count == 0u)
        return BLUEWAKE_COOP_DOOR_SPEND_MATCH_NONE;
    expire_candidates(queue, retrace);
    unsigned count = 0u;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i) {
        const BlueWakeCoopDoorSpendCandidate* candidate =
            &queue->candidates[i];
        if (candidate->active != 0u && candidate->confirmed == 0u &&
            candidate->key_stage == key_stage &&
            memcmp(candidate->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            ++count;
    }
    if (count == 0u)
        return BLUEWAKE_COOP_DOOR_SPEND_MATCH_NONE;
    if (count != spend_count)
        return BLUEWAKE_COOP_DOOR_SPEND_MATCH_AMBIGUOUS;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES; ++i) {
        BlueWakeCoopDoorSpendCandidate* candidate = &queue->candidates[i];
        if (candidate->active != 0u && candidate->confirmed == 0u &&
            candidate->key_stage == key_stage &&
            memcmp(candidate->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            candidate->confirmed = 1u;
    }
    return BLUEWAKE_COOP_DOOR_SPEND_MATCH_CONFIRMED;
}

const BlueWakeCoopDoorSpendCandidate* bluewake_coop_door_spends_get(
    const BlueWakeCoopDoorSpends* queue, unsigned index,
    uint64_t retrace) {
    if (queue == NULL || index >= BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES)
        return NULL;
    const BlueWakeCoopDoorSpendCandidate* candidate =
        &queue->candidates[index];
    return candidate->active != 0u && candidate_fresh(candidate, retrace)
        ? candidate : NULL;
}

void bluewake_coop_door_spends_submitted(
    BlueWakeCoopDoorSpends* queue, unsigned index, uint64_t actor_id) {
    if (queue == NULL || index >= BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES)
        return;
    BlueWakeCoopDoorSpendCandidate* candidate = &queue->candidates[index];
    if (candidate->active != 0u && candidate->confirmed != 0u &&
        candidate->actor_id == actor_id)
        memset(candidate, 0, sizeof(*candidate));
}
