#include "coop_save_progress.h"

#include <assert.h>
#include <string.h>

int main(void) {
    const uint8_t dragon_roost[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'M', '_', 'N', 'e', 'w', 'D', '2', 0u,
    };
    const uint8_t outset[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', 0u, 0u, 0u, 0u, 0u,
    };
    const uint8_t cave02[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'C', 'a', 'v', 'e', '0', '2', 0u, 0u,
    };
    const uint8_t dragon_roost_boss[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'M', '_', 'D', 'r', 'a', 'g', 'B', 0u,
    };
    const uint8_t dragon_roost_intro[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'M', '_', 'D', 'r', 'a', '0', '9', 0u,
    };
    BlueWakeCoopProgress progress = {0};

    assert(bluewake_coop_progress_switch_is_latching(
        dragon_roost, 0x3Cu, 0u));
    assert(bluewake_coop_progress_switch_is_latching(
        dragon_roost, 0x3Fu, 6u));
    assert(bluewake_coop_progress_switch_is_latching(
        dragon_roost, 0x40u, 10u));
    // M_Dra09 and M_DragB share M_NewD2's save table 3, but their
    // placements have not admitted these memory switches for co-op.
    assert(!bluewake_coop_progress_switch_is_latching(
        dragon_roost_boss, 0x3Cu, 0u));
    assert(!bluewake_coop_progress_switch_is_latching(
        dragon_roost_boss, 0x3Fu, 6u));
    assert(!bluewake_coop_progress_switch_is_latching(
        dragon_roost_boss, 0x40u, 10u));
    assert(!bluewake_coop_progress_switch_is_latching(
        dragon_roost_intro, 0x3Cu, 0u));
    assert(!bluewake_coop_progress_switch_is_latching(
        dragon_roost_intro, 0x3Fu, 6u));
    assert(!bluewake_coop_progress_switch_is_latching(
        dragon_roost_intro, 0x40u, 10u));
    assert(!bluewake_coop_progress_switch_is_latching(
        dragon_roost, 0x3Bu, 0u));
    assert(!bluewake_coop_progress_switch_is_latching(
        dragon_roost, 0x3Eu, 6u));
    assert(!bluewake_coop_progress_switch_is_latching(
        dragon_roost, 0x41u, 10u));
    assert(!bluewake_coop_progress_switch_is_latching(
        outset, 0x3Cu, 0u));
    // Cave02 is mapped from retail STAG data, but no Cave02 switches are
    // admitted until its actual room switch writers are audited.
    assert(!bluewake_coop_progress_switch_is_latching(
        cave02, 0xE4u, 0u));
    assert(!bluewake_coop_progress_switch_is_latching(
        cave02, 0xE6u, 0u));

    progress.ready = 1u;
    progress.switch_sample_ready = 1u;
    progress.switch_save_slot = 3u;
    memcpy(progress.switch_stage_name, dragon_roost, sizeof(dragon_roost));
    assert(bluewake_coop_progress_project_authoritative_switch(
        &progress, 0x3Cu, 0u));
    assert(bluewake_coop_progress_switch_is_set(&progress, 0x3Cu, 0u));
    assert(bluewake_coop_progress_project_authoritative_switch(
        &progress, 0x3Fu, 6u));
    assert(bluewake_coop_progress_switch_is_set(&progress, 0x3Fu, 6u));
    assert(bluewake_coop_progress_project_authoritative_switch(
        &progress, 0x40u, 10u));
    assert(bluewake_coop_progress_switch_is_set(&progress, 0x40u, 10u));
    assert(!bluewake_coop_progress_project_authoritative_switch(
        &progress, 0x3Bu, 0u));
    assert(!bluewake_coop_progress_project_authoritative_switch(
        &progress, 0x3Eu, 6u));
    return 0;
}
