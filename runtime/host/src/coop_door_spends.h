#ifndef BLUEWAKE_COOP_DOOR_SPENDS_H
#define BLUEWAKE_COOP_DOOR_SPENDS_H

#include "coop_protocol.h"

#define BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES 16u
#define BLUEWAKE_COOP_DOOR_SPEND_EXPIRY_RETRACES 600u

typedef struct BlueWakeCoopDoorSpendCandidate {
    uint64_t actor_id;
    uint64_t observed_retrace;
    uint16_t switch_metadata;
    uint8_t key_stage;
    int8_t room;
    uint8_t confirmed;
    uint8_t active;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
} BlueWakeCoopDoorSpendCandidate;

typedef struct BlueWakeCoopDoorSpends {
    BlueWakeCoopDoorSpendCandidate candidates[
        BLUEWAKE_COOP_DOOR_SPEND_CANDIDATES];
} BlueWakeCoopDoorSpends;

typedef enum BlueWakeCoopDoorSpendMatch {
    BLUEWAKE_COOP_DOOR_SPEND_MATCH_NONE = 0,
    BLUEWAKE_COOP_DOOR_SPEND_MATCH_CONFIRMED = 1,
    BLUEWAKE_COOP_DOOR_SPEND_MATCH_AMBIGUOUS = 2
} BlueWakeCoopDoorSpendMatch;

void bluewake_coop_door_spends_reset(BlueWakeCoopDoorSpends* queue);
bool bluewake_coop_door_spends_note(
    BlueWakeCoopDoorSpends* queue, uint64_t actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t key_stage, uint64_t retrace);
bool bluewake_coop_door_spends_note_with_switch(
    BlueWakeCoopDoorSpends* queue, uint64_t actor_id,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint8_t key_stage, uint16_t switch_metadata, uint64_t retrace);
BlueWakeCoopDoorSpendMatch bluewake_coop_door_spends_confirm(
    BlueWakeCoopDoorSpends* queue, const uint8_t stage_name[
        BLUEWAKE_COOP_STAGE_NAME_SIZE], uint8_t key_stage,
    uint8_t spend_count, uint64_t retrace);
const BlueWakeCoopDoorSpendCandidate* bluewake_coop_door_spends_get(
    const BlueWakeCoopDoorSpends* queue, unsigned index,
    uint64_t retrace);
void bluewake_coop_door_spends_submitted(
    BlueWakeCoopDoorSpends* queue, unsigned index, uint64_t actor_id);

#endif
