// SPDX-License-Identifier: GPL-3.0-or-later
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_protocol.h"
#include "coop_session_store.h"
#include "coop_actor_lifecycle.h"

enum { kWaitMs = 10000 };
static wchar_t g_test_dir[MAX_PATH];
static PROCESS_INFORMATION g_server;
static int g_winsock_started;
static uint8_t g_session_token[16];
static uint8_t g_expected_campaign_id[16];
static uint64_t g_expected_runtime_reward_id;
static uint64_t g_expected_runtime_enemy_id;
static const uint64_t kExpectedMorthTombstoneId = UINT64_C(0xABCD0000000001CE);

static void remove_tree(const wchar_t* directory);
static void stop_server(PROCESS_INFORMATION* process);

static int send_packet(SOCKET socket_value, const uint8_t* packet,
                       size_t packet_size) {
    size_t offset = 0u;
    while (offset < packet_size) {
        const int sent = send(socket_value, (const char*)packet + offset,
                              (int)(packet_size - offset), 0);
        if (sent <= 0) return 0;
        offset += (size_t)sent;
    }
    return 1;
}

static int recv_packet(SOCKET socket_value, uint8_t* packet, size_t capacity,
                       size_t* packet_size) {
    size_t offset = 0u;
    while (offset < 8u) {
        const int received = recv(socket_value, (char*)packet + offset,
                                  (int)(8u - offset), 0);
        if (received <= 0) return 0;
        offset += (size_t)received;
    }
    if (memcmp(packet, "BWCP", 4u) != 0) return 0;
    const size_t total = 8u + ((size_t)packet[6] << 8u) + packet[7];
    if (total > capacity) return 0;
    while (offset < total) {
        const int received = recv(socket_value, (char*)packet + offset,
                                  (int)(total - offset), 0);
        if (received <= 0) return 0;
        offset += (size_t)received;
    }
    *packet_size = total;
    return 1;
}

static void cleanup(void) {
    stop_server(&g_server);
    (void)SetEnvironmentVariableW(L"BLUEWAKE_COOP_STATE_FILE", NULL);
    (void)SetEnvironmentVariableW(L"BLUEWAKE_COOP_SERVER_LOG", NULL);
    if (g_test_dir[0] != L'\0') remove_tree(g_test_dir);
    if (g_winsock_started) WSACleanup();
}

#undef assert
#define assert(expression) do { \
    if (!(expression)) { \
        fprintf(stderr, "Check failed at %s:%d: %s\n", __FILE__, __LINE__, \
                #expression); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static void join_path(wchar_t* out, size_t capacity, const wchar_t* dir,
                      const wchar_t* leaf) {
    const int n = _snwprintf_s(out, capacity, _TRUNCATE, L"%ls\\%ls", dir,
                               leaf);
    assert(n > 0 && (size_t)n < capacity);
}

static int write_bytes(const wchar_t* path, const uint8_t* bytes, size_t size) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    DWORD written = 0;
    const int ok = WriteFile(file, bytes, (DWORD)size, &written, NULL) &&
                   written == size && FlushFileBuffers(file);
    CloseHandle(file);
    return ok;
}

static int read_session_token(const wchar_t* path) {
    const ULONGLONG deadline = GetTickCount64() + kWaitMs;
    do {
        FILE* file = _wfopen(path, L"rb");
        if (file != NULL) {
            char text[8192];
            const size_t count = fread(text, 1u, sizeof(text) - 1u, file);
            fclose(file);
            text[count] = '\0';
            const char* marker = strstr(text, "Session token: ");
            if (marker != NULL && strlen(marker + 15u) >= 32u) {
                marker += 15u;
                for (unsigned i = 0u; i < 16u; ++i) {
                    unsigned value = 0u;
                    if (sscanf_s(marker + i * 2u, "%2x", &value) != 1)
                        return 0;
                    g_session_token[i] = (uint8_t)value;
                }
                return 1;
            }
        }
        Sleep(50u);
    } while (GetTickCount64() < deadline);
    return 0;
}

static unsigned unused_tcp_port(void) {
    SOCKET probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    assert(probe != INVALID_SOCKET);
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(bind(probe, (const struct sockaddr*)&address, sizeof(address)) == 0);
    int address_size = sizeof(address);
    assert(getsockname(probe, (struct sockaddr*)&address, &address_size) == 0);
    const unsigned port = ntohs(address.sin_port);
    closesocket(probe);
    return port;
}

static void seed_persisted_state(const wchar_t* path) {
    static BlueWakeCoopProgressReducer reducer;
    static BlueWakeCoopWorldState world;
    static BlueWakeCoopSessionKeyAuth key_auth;
    memset(&key_auth, 0, sizeof(key_auth));
    bluewake_coop_progress_reducer_init(&reducer);
    bluewake_coop_world_state_init(&world);
    reducer.canonical.ready = 1u;
    reducer.canonical.or_bytes[17] = 0xA5u;
    reducer.canonical.or_bytes[BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX] =
        7u;
    reducer.canonical.capacities[0] = 2u;
    reducer.canonical.rupees = 300u;
    reducer.canonical.bag_items[0] = 0x45u;
    reducer.canonical.bag_counts[0] = 2u;
    // Player 1's verified Cave02 key receipt is durable, but canonical was
    // initialized later from another player's frame. This leaves one exact
    // post-receipt sample to reconcile across the server restart below.
    reducer.stage_keys_seen[0] = (uint16_t)(1u << 12u);
    reducer.last_stage_keys[0][12] = 3u;
    reducer.inventory_key_sequence_seen_mask = 1u;
    reducer.last_inventory_key_sequence[0] =
        (UINT64_C(3) << 32u) | 2u;
    reducer.player_initialized_mask = 0x0Fu;
    world.object_count = 5u;
    BlueWakeCoopWorldObject* object = &world.objects[0];
    memset(object, 0, sizeof(*object));
    object->entity_id = UINT64_C(0xCAFE1234);
    object->revision = 9u;
    object->value = 0xBEEFu;
    object->kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
    memcpy(object->stage_name, "sea", 3u);
    BlueWakeCoopWorldObject* pickup = &world.objects[1];
    memset(pickup, 0, sizeof(*pickup));
    pickup->entity_id = UINT64_C(0xCAFE5678);
    pickup->revision = 1u;
    pickup->value = 0x108u; // Player 1 reservation, Heart Container item.
    pickup->kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    pickup->pickup_award_receipt_committed = true;
    memcpy(pickup->stage_name, "sea", 3u);
    BlueWakeCoopWorldObject* movebox = &world.objects[2];
    memset(movebox, 0, sizeof(*movebox));
    movebox->entity_id = UINT64_C(0xCAFE7890);
    movebox->revision = 4u;
    movebox->value = BLUEWAKE_COOP_MOVEBOX_PATH_PACK(1u, 0u, true);
    movebox->kind = BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE;
    memcpy(movebox->stage_name, "sea", 3u);
    movebox->source_parameters = 0x02001500u;
    BlueWakeCoopWorldObject* small_key_chest = &world.objects[3];
    memset(small_key_chest, 0, sizeof(*small_key_chest));
    small_key_chest->entity_id = UINT64_C(0xCAFE9100);
    small_key_chest->revision = 2u;
    small_key_chest->value = 0x15u;
    small_key_chest->kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    small_key_chest->tbox_small_key_receipt_committed = true;
    memcpy(small_key_chest->stage_name, "Cave02", 6u);
    small_key_chest->room = 0;
    BlueWakeCoopWorldObject* unlocked_door = &world.objects[4];
    memset(unlocked_door, 0, sizeof(*unlocked_door));
    unlocked_door->entity_id = UINT64_C(0xCAFEAABB);
    unlocked_door->revision = 2u;
    unlocked_door->value = BLUEWAKE_COOP_DOOR_EVENT_VALUE(12u, 1u) |
        BLUEWAKE_COOP_TBOX_CLAIMANT_ENCODE(0u);
    unlocked_door->kind = BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
    memcpy(unlocked_door->stage_name, "Cave02", 6u);
    unlocked_door->room = 0;
    unlocked_door->source_parameters =
        BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(7u, 0u);
    world.object_count = 6u;
    BlueWakeCoopWorldObject* swheavy_toggle = &world.objects[5];
    memset(swheavy_toggle, 0, sizeof(*swheavy_toggle));
    swheavy_toggle->entity_id = UINT64_C(0xCAFE0B08);
    swheavy_toggle->revision = 3u;
    swheavy_toggle->value = 1u;
    swheavy_toggle->kind = BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE;
    memcpy(swheavy_toggle->stage_name, "K_Test2", 7u);
    swheavy_toggle->room = 0;
    swheavy_toggle->source_parameters = 0x02000800u;
    reducer.canonical.stage_keys[12] = 3u;
    world.connection_generation[0] = 3u;
    world.last_committed_event_id[0] = 11u;
    world.committed_event_count[0] = 2u;
    BlueWakeCoopPendingPickupCommit* pending =
        &world.pending_pickup_commits[0];
    pending->active = true;
    pending->pickup_award_receipt_required = true;
    pending->heart_receipt_required = true;
    pending->heart_baseline_valid = true;
    pending->slot = 0u;
    pending->connection_generation = 3u;
    pending->heart_item_id = 0x08u;
    pending->heart_baseline_maximum_health = 36u;
    pending->heart_baseline_sequence = 0x30000005u;
    pending->event.event_id = 11u;
    pending->event.entity_id = pickup->entity_id;
    pending->event.observed_revision = 0u;
    pending->event.origin_slot = 0u;
    pending->event.kind = BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
    memcpy(pending->event.stage_name, "sea", 3u);
    pending->event.room = 0;
    pending->event.value = 0x08u;
    memcpy(key_auth.reward_stage_names[1][3], "M_Dai", 5u);
    key_auth.reward_counts[1][3] = 2u;
    key_auth.door_spend_counts[1][3] = 1u;
    key_auth.reward_after_sequences[1][3] =
        (UINT64_C(42) << 32) | 10u;
    key_auth.reward_after_stage_keys[1][3] = 3u;
    memset(key_auth.player_identity[0], 1,
           sizeof(key_auth.player_identity[0]));
    memcpy(key_auth.reward_stage_names[0][12], "Cave02", 6u);
    key_auth.reward_counts[0][12] = 1u;
    key_auth.reward_after_sequences[0][12] =
        (UINT64_C(3) << 32u) | 4u;
    key_auth.reward_after_stage_keys[0][12] = 4u;
    static BlueWakeCoopRuntimeIdentityLedger identities;
    static BlueWakeCoopRuntimeRewardLedger runtime_rewards;
    memset(&identities, 0, sizeof(identities));
    memset(&runtime_rewards, 0, sizeof(runtime_rewards));
    runtime_rewards.count = 1u;
    BlueWakeCoopActorSnapshot* runtime_drop = &runtime_rewards.records[0];
    runtime_drop->revision = 3u;
    runtime_drop->profile_name = BLUEWAKE_COOP_ITEM_PROFILE;
    runtime_drop->parameters = 1u; // green rupee
    memcpy(runtime_drop->stage_name, "Cave02", 6u);
    runtime_drop->room = 0;
    runtime_drop->position_bits[0] = UINT32_C(0x41200000);
    runtime_drop->active = 1u;
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        runtime_drop->scale_bits[axis] = UINT32_C(0x3F800000);
        runtime_drop->spawn_position_bits[axis] =
            axis == 0u ? UINT32_C(0x41200000) : 0u;
    }
    runtime_drop->parent_is_root = 1u;
    runtime_drop->spawn_room = 0;
    runtime_drop->runtime_created = 1u;
    runtime_drop->runtime_spawn_ordinal = 7u;
    const uint64_t drop_signature = bluewake_coop_runtime_actor_id(
        runtime_drop->stage_name, runtime_drop->spawn_room,
        runtime_drop->profile_name, runtime_drop->parameters,
        runtime_drop->spawn_position_bits);
    runtime_drop->actor_id = bluewake_coop_runtime_actor_instance_id(
        drop_signature, runtime_drop->runtime_spawn_ordinal);
    assert(drop_signature != 0u && runtime_drop->actor_id != 0u);
    g_expected_runtime_reward_id = runtime_drop->actor_id;
    identities.count = 2u;
    identities.records[0].signature_id = drop_signature;
    identities.records[0].spawn_ordinal = runtime_drop->runtime_spawn_ordinal;
    identities.records[0].actor_id = runtime_drop->actor_id;
    static BlueWakeCoopTerminalEnemyLedger enemy_tombstones;
    memset(&enemy_tombstones, 0, sizeof(enemy_tombstones));
    enemy_tombstones.count = 2u;
    BlueWakeCoopTerminalEnemyTombstone* dead_moblin =
        &enemy_tombstones.records[0];
    dead_moblin->actor_id = UINT64_C(0xABCD000000000120);
    memcpy(dead_moblin->stage_name, "Cave02", 6u);
    dead_moblin->spawn_position_bits[0] = 0x41200000u;
    dead_moblin->spawn_angle_z = 0xE5;
    dead_moblin->room = 0;
    dead_moblin->spawn_room = 0;
    dead_moblin->profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    dead_moblin->max_health = 5;
    dead_moblin->health = 0;
    dead_moblin->state_flags = BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION;
    dead_moblin->moblin_action = 20;
    // Generic shared-health enemies use the canonical zero-HP proof without
    // inventing a Moblin-specific terminal action or projecting a save bit.
    BlueWakeCoopTerminalEnemyTombstone* dead_morth =
        &enemy_tombstones.records[1];
    dead_morth->actor_id = kExpectedMorthTombstoneId;
    memcpy(dead_morth->stage_name, "Cave02", 6u);
    dead_morth->spawn_position_bits[0] = UINT32_C(0x41A00000);
    dead_morth->room = 0;
    dead_morth->spawn_room = 0;
    dead_morth->profile_name = BLUEWAKE_COOP_MORTH_PROFILE;
    dead_morth->max_health = 3;
    dead_morth->health = 0;
    dead_morth->death_proof_kind = 2u;
    // A confirmed runtime-created Moblin is durable only when its exact
    // server-issued identity survives alongside its tombstone.
    BlueWakeCoopTerminalEnemyTombstone* runtime_dead_moblin =
        &enemy_tombstones.records[2];
    runtime_dead_moblin->parameters = 0x15u;
    memcpy(runtime_dead_moblin->stage_name, "Cave02", 6u);
    runtime_dead_moblin->spawn_position_bits[0] = 0x41200000u;
    runtime_dead_moblin->room = 0;
    runtime_dead_moblin->spawn_room = 0;
    runtime_dead_moblin->profile_name = BLUEWAKE_COOP_MOBLIN_PROFILE;
    runtime_dead_moblin->max_health = 5;
    runtime_dead_moblin->health = 0;
    runtime_dead_moblin->death_proof_kind = 2u;
    runtime_dead_moblin->runtime_created = 1u;
    runtime_dead_moblin->parent_is_root = 1u;
    runtime_dead_moblin->runtime_spawn_ordinal = 8u;
    const uint64_t runtime_enemy_signature = bluewake_coop_runtime_actor_id(
        runtime_dead_moblin->stage_name, runtime_dead_moblin->spawn_room,
        runtime_dead_moblin->profile_name, runtime_dead_moblin->parameters,
        runtime_dead_moblin->spawn_position_bits);
    runtime_dead_moblin->actor_id = bluewake_coop_runtime_actor_instance_id(
        runtime_enemy_signature, runtime_dead_moblin->runtime_spawn_ordinal);
    g_expected_runtime_enemy_id = runtime_dead_moblin->actor_id;
    identities.records[1].signature_id = runtime_enemy_signature;
    identities.records[1].actor_id = runtime_dead_moblin->actor_id;
    identities.records[1].spawn_ordinal =
        runtime_dead_moblin->runtime_spawn_ordinal;
    enemy_tombstones.count = 3u;
    static uint8_t bytes[BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES];
    const size_t size = bluewake_coop_session_store_encode_with_runtime_rewards(
        &reducer, &world, &key_auth, &identities, &enemy_tombstones,
        &runtime_rewards, bytes, sizeof(bytes));
    assert(size != 0u);
    assert(write_bytes(path, bytes, size));
}

static PROCESS_INFORMATION launch_server(const wchar_t* executable,
                                         unsigned port,
                                         const wchar_t* state_path,
                                         const wchar_t* log_path,
                                         const wchar_t* console_path) {
    wchar_t port_text[16], command[32768];
    _snwprintf_s(port_text, _countof(port_text), _TRUNCATE, L"%u", port);
    _snwprintf_s(command, _countof(command), _TRUNCATE, L"\"%ls\" %ls",
                 executable, port_text);
    assert(SetEnvironmentVariableW(L"BLUEWAKE_COOP_STATE_FILE", state_path));
    assert(SetEnvironmentVariableW(L"BLUEWAKE_COOP_SERVER_LOG", log_path));
    HANDLE console = CreateFileW(console_path, GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    assert(console != INVALID_HANDLE_VALUE);
    assert(SetHandleInformation(console, HANDLE_FLAG_INHERIT,
                                HANDLE_FLAG_INHERIT));
    STARTUPINFOW startup = {0};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = console;
    startup.hStdError = console;
    startup.hStdInput = console;
    PROCESS_INFORMATION process = {0};
    assert(CreateProcessW(executable, command, NULL, NULL, TRUE,
        CREATE_NO_WINDOW, NULL, NULL, &startup, &process));
    CloseHandle(console);
    assert(read_session_token(console_path));
    return process;
}

static SOCKET connect_player_and_read_ready(unsigned port,
                                             BlueWakeCoopReady* ready_out) {
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons((u_short)port);
    BlueWakeCoopHello hello = {0};
    hello.slot = 0u;
    memcpy(hello.session_token, g_session_token, sizeof(g_session_token));
    memset(hello.game_build_id, 0x42, sizeof(hello.game_build_id));
    memset(hello.starting_save_id, 0x24, sizeof(hello.starting_save_id));
    memset(hello.player_identity, 1, sizeof(hello.player_identity));
    uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
    const size_t hello_size = bluewake_coop_encode_hello(
        packet, sizeof(packet), &hello);
    if (hello_size != BLUEWAKE_COOP_HELLO_PACKET_SIZE)
        return INVALID_SOCKET;
    const ULONGLONG deadline = GetTickCount64() + kWaitMs;
    do {
        SOCKET client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (client == INVALID_SOCKET) return INVALID_SOCKET;
        DWORD timeout = kWaitMs;
        (void)setsockopt(client, SOL_SOCKET, SO_RCVTIMEO,
                         (const char*)&timeout, sizeof(timeout));
        (void)setsockopt(client, SOL_SOCKET, SO_SNDTIMEO,
                         (const char*)&timeout, sizeof(timeout));
        if (connect(client, (const struct sockaddr*)&address, sizeof(address)) ==
            0) {
            size_t received_size = 0u;
            if (send_packet(client, packet, hello_size) &&
                recv_packet(client, packet, sizeof(packet), &received_size) &&
                bluewake_coop_decode_ready(packet, received_size, ready_out))
                return client;
        }
        closesocket(client);
        Sleep(50u);
    } while (GetTickCount64() < deadline);
    return INVALID_SOCKET;
}

static SOCKET connect_simulator_and_read_ready(unsigned port,
                                                BlueWakeCoopReady* ready_out) {
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons((u_short)port);
    BlueWakeCoopHello hello = {0};
    hello.slot = BLUEWAKE_COOP_SIMULATOR_SLOT;
    memcpy(hello.session_token, g_session_token, sizeof(g_session_token));
    memset(hello.game_build_id, 0x42, sizeof(hello.game_build_id));
    memset(hello.starting_save_id, 0x24, sizeof(hello.starting_save_id));
    uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
    const size_t hello_size = bluewake_coop_encode_hello(
        packet, sizeof(packet), &hello);
    if (hello_size != BLUEWAKE_COOP_HELLO_PACKET_SIZE)
        return INVALID_SOCKET;
    const ULONGLONG deadline = GetTickCount64() + kWaitMs;
    do {
        SOCKET client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (client == INVALID_SOCKET) return INVALID_SOCKET;
        DWORD timeout = kWaitMs;
        (void)setsockopt(client, SOL_SOCKET, SO_RCVTIMEO,
                         (const char*)&timeout, sizeof(timeout));
        (void)setsockopt(client, SOL_SOCKET, SO_SNDTIMEO,
                         (const char*)&timeout, sizeof(timeout));
        uint8_t response[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
        size_t received_size = 0u;
        if (connect(client, (const struct sockaddr*)&address, sizeof(address)) ==
                0 &&
            send_packet(client, packet, hello_size) &&
            recv_packet(client, response, sizeof(response), &received_size) &&
            bluewake_coop_decode_ready(response, received_size, ready_out) &&
            ready_out->slot == BLUEWAKE_COOP_SIMULATOR_SLOT)
            return client;
        closesocket(client);
        Sleep(50u);
    } while (GetTickCount64() < deadline);
    return INVALID_SOCKET;
}

static int send_player_frame_in_stage_with_progress(
    SOCKET client, uint64_t sequence, uint16_t maximum_health,
    uint64_t inventory_key_sequence, const char* stage_name,
    BlueWakeCoopFrame* frame_out) {
    BlueWakeCoopInput input = {0};
    BlueWakeCoopTransform transform = {0};
    BlueWakeCoopProgress progress = {0};
    BlueWakeCoopPose pose = {0};
    transform.active = 1u;
    const size_t stage_length = strlen(stage_name);
    if (stage_length >= sizeof(transform.stage_name)) return 0;
    memcpy(transform.stage_name, stage_name, stage_length);
    progress.ready = 1u;
    progress.maximum_health = maximum_health;
    progress.inventory_key_sequence[0] = inventory_key_sequence;
    uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
    const size_t input_size = bluewake_coop_encode_input(
        packet, sizeof(packet), sequence, 0u, &input, &transform, 0u,
        &pose, &progress, 0u, BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED);
    size_t received_size = 0u;
    if (input_size == 0u || !send_packet(client, packet, input_size)) {
        fprintf(stderr, "Could not send player frame %llu (wsa=%d).\n",
                (unsigned long long)sequence, WSAGetLastError());
        return 0;
    }
    if (!recv_packet(client, packet, sizeof(packet), &received_size)) {
        fprintf(stderr, "Could not receive player frame %llu (wsa=%d).\n",
                (unsigned long long)sequence, WSAGetLastError());
        return 0;
    }
    if (!bluewake_coop_decode_frame(packet, received_size, frame_out)) {
        fprintf(stderr, "Could not decode player frame %llu (%zu bytes).\n",
                (unsigned long long)sequence, received_size);
        return 0;
    }
    return 1;
}

static int send_player_frame_with_progress(
    SOCKET client, uint64_t sequence, uint16_t maximum_health,
    uint64_t inventory_key_sequence, BlueWakeCoopFrame* frame_out) {
    return send_player_frame_in_stage_with_progress(
        client, sequence, maximum_health, inventory_key_sequence, "sea",
        frame_out);
}

static int send_player_frame(SOCKET client, uint64_t sequence,
                             BlueWakeCoopFrame* frame_out) {
    return send_player_frame_with_progress(client, sequence, 0u, 0u,
                                           frame_out);
}

static int send_player_frame_in_stage_with_sample(
    SOCKET client, uint64_t sequence, const char* stage_name,
    const BlueWakeCoopProgress* progress, BlueWakeCoopFrame* frame_out) {
    if (progress == NULL || frame_out == NULL) return 0;
    BlueWakeCoopInput input = {0};
    BlueWakeCoopTransform transform = {0};
    BlueWakeCoopPose pose = {0};
    transform.active = 1u;
    const size_t stage_length = strlen(stage_name);
    if (stage_length >= sizeof(transform.stage_name)) return 0;
    memcpy(transform.stage_name, stage_name, stage_length);
    uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
    const size_t input_size = bluewake_coop_encode_input(
        packet, sizeof(packet), sequence, 0u, &input, &transform, 0u,
        &pose, progress, 0u, BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED);
    size_t received_size = 0u;
    if (input_size == 0u || !send_packet(client, packet, input_size) ||
        !recv_packet(client, packet, sizeof(packet), &received_size) ||
        !bluewake_coop_decode_frame(packet, received_size, frame_out))
        return 0;
    return 1;
}

static int send_player_frame_with_sample(
    SOCKET client, uint64_t sequence,
    const BlueWakeCoopProgress* progress, BlueWakeCoopFrame* frame_out) {
    return send_player_frame_in_stage_with_sample(
        client, sequence, "sea", progress, frame_out);
}

static int frame_has_seeded_state(const BlueWakeCoopFrame* frame,
                                  uint8_t beedle_points,
                                  uint8_t pickup_kind,
                                  uint32_t pickup_revision) {
    if (frame->progress.or_bytes[17] != 0xA5u ||
        frame->progress.or_bytes[BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX] !=
            beedle_points) {
        fprintf(stderr, "Restored progress mismatch: marker=0x%02X "
                        "Beedle=%u expected=%u.\n",
                (unsigned)frame->progress.or_bytes[17],
                (unsigned)frame->progress.or_bytes[
                    BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX],
                (unsigned)beedle_points);
        return 0;
    }
    for (uint16_t i = 0u; i < frame->world_object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &frame->world_objects[i];
        if (object->entity_id == UINT64_C(0xCAFE1234) &&
            object->kind == BLUEWAKE_COOP_WORLD_MUTABLE_STATE &&
            object->revision == 9u && object->value == 0xBEEFu) {
            for (uint16_t j = 0u; j < frame->world_object_count; ++j) {
                const BlueWakeCoopWorldObject* pickup =
                    &frame->world_objects[j];
                if (pickup->entity_id == UINT64_C(0xCAFE5678) &&
                    pickup->kind == pickup_kind &&
                    pickup->revision == pickup_revision &&
                    pickup->value == 0x108u)
                    return 1;
            }
        }
    }
    for (uint16_t i = 0u; i < frame->world_object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &frame->world_objects[i];
        if (object->entity_id == UINT64_C(0xCAFE7890) &&
            object->kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE &&
            object->revision == 4u &&
            object->value == BLUEWAKE_COOP_MOVEBOX_PATH_PACK(1u, 0u, true) &&
            object->source_parameters == 0x02001500u)
            return 1;
    }
    fprintf(stderr, "Restarted first frame omitted the persisted Movebox path switch.\n");
    fprintf(stderr, "First player frame omitted the seeded stable world "
                    "object (count=%u).\n",
            (unsigned)frame->world_object_count);
    return 0;
}

static int send_beedle_operation(SOCKET client, uint64_t event_id,
                                 uint64_t operation_id) {
    BlueWakeCoopWorldEvent event = {0};
    event.event_id = event_id;
    event.entity_id = operation_id;
    event.origin_slot = 0u;
    event.kind = BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD;
    memcpy(event.stage_name, "Beedle", 6u);
    event.room = 0;
    event.value = 1u;
    uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
    const size_t event_size = bluewake_coop_encode_world_event(
        packet, sizeof(packet), &event);
    return event_size == BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE &&
        send_packet(client, packet, event_size);
}

static int send_beedle_sale(SOCKET client, uint64_t reserve_event_id,
                            uint64_t finish_event_id,
                            uint64_t operation_id,
                            uint64_t in_flight_progress_sequence) {
    BlueWakeCoopWorldEvent reserve = {0};
    reserve.event_id = reserve_event_id;
    reserve.entity_id = operation_id;
    reserve.origin_slot = 0u;
    reserve.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE;
    memcpy(reserve.stage_name, "Beedle", 6u);
    reserve.value = BLUEWAKE_COOP_BEEDLE_TRADE_VALUE_WITH_UNIT_PRICE(
        0x45u, 1u, 50u);
    reserve.source_parameters =
        BLUEWAKE_COOP_BEEDLE_TRADE_SOURCE(0x0F84u, 50u);
    BlueWakeCoopWorldEvent finish = {0};
    finish.event_id = finish_event_id;
    finish.entity_id = operation_id;
    finish.origin_slot = 0u;
    finish.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH;
    memcpy(finish.stage_name, "Beedle", 6u);
    finish.value = 1u;
    finish.award_before_rupees = 0u;
    finish.award_after_rupees = 50u;
    uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
    const size_t reserve_size = bluewake_coop_encode_world_event(
        packet, sizeof(packet), &reserve);
    if (reserve_size != BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE ||
        !send_packet(client, packet, reserve_size))
        return 0;
    if (in_flight_progress_sequence != UINT64_MAX) {
        // Retail has already decreased the local bag count and credited the
        // wallet before the explicit transaction finish reaches the server.
        // This frame must not apply either half of the reserved sale early.
        BlueWakeCoopProgress sale_sample = {0};
        sale_sample.ready = 1u;
        sale_sample.rupees = 350u;
        sale_sample.rupees_dirty = 1u;
        sale_sample.bag_items[0] = 0x45u;
        sale_sample.bag_counts[0] = 1u;
        sale_sample.bag_dirty_mask = 1u;
        BlueWakeCoopFrame in_flight_frame;
        if (!send_player_frame_with_sample(
                client, in_flight_progress_sequence, &sale_sample,
                &in_flight_frame))
            return 0;
    }
    const size_t finish_size = bluewake_coop_encode_world_event(
        packet, sizeof(packet), &finish);
    return finish_size == BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE &&
        send_packet(client, packet, finish_size);
}

static int send_legacy_beedle_sale(SOCKET client, uint64_t event_id,
                                   uint64_t operation_id) {
    BlueWakeCoopWorldEvent event = {0};
    event.event_id = event_id;
    event.entity_id = operation_id;
    event.origin_slot = 0u;
    event.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE;
    memcpy(event.stage_name, "Beedle", 6u);
    event.value = BLUEWAKE_COOP_BEEDLE_TRADE_VALUE(0x45u, 1u);
    event.source_parameters =
        BLUEWAKE_COOP_BEEDLE_TRADE_SOURCE(0x0F84u, 50u);
    event.award_before_rupees = 300u;
    uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
    const size_t event_size = bluewake_coop_encode_world_event(
        packet, sizeof(packet), &event);
    return event_size == BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE &&
        send_packet(client, packet, event_size);
}

static int send_persisted_pickup_claim(SOCKET client, uint64_t event_id) {
    BlueWakeCoopWorldEvent event = {0};
    event.event_id = event_id;
    event.entity_id = UINT64_C(0xCAFE5678);
    event.origin_slot = 0u;
    event.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    memcpy(event.stage_name, "sea", 3u);
    event.room = 0;
    event.value = 0x08u;
    event.observed_revision = 1u;
    uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
    const size_t event_size = bluewake_coop_encode_world_event(
        packet, sizeof(packet), &event);
    return event_size == BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE &&
        send_packet(client, packet, event_size);
}

static int send_runtime_reward_event(
    SOCKET client, uint64_t event_id, uint8_t kind,
    uint64_t actor_id, uint32_t value, uint32_t observed_revision,
    uint64_t award_before_sequence, uint64_t award_after_sequence,
    uint16_t award_before_rupees, uint16_t award_after_rupees) {
    BlueWakeCoopWorldEvent event = {0};
    event.event_id = event_id;
    event.entity_id = actor_id;
    event.origin_slot = 0u;
    event.kind = kind;
    memcpy(event.stage_name, "Cave02", 6u);
    event.room = 0;
    event.value = value;
    event.observed_revision = observed_revision;
    event.award_before_sequence = award_before_sequence;
    event.award_after_sequence = award_after_sequence;
    event.award_before_rupees = award_before_rupees;
    event.award_after_rupees = award_after_rupees;
    uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
    const size_t event_size = bluewake_coop_encode_world_event(
        packet, sizeof(packet), &event);
    return event_size == BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE &&
        send_packet(client, packet, event_size);
}

static int verify_restarted_server_first_frame(unsigned port) {
    BlueWakeCoopReady ready;
    SOCKET client = connect_player_and_read_ready(port, &ready);
    if (client == INVALID_SOCKET) {
        fprintf(stderr, "Could not connect a test player to restarted server on port %u.\n", port);
        return 0;
    }
    if (ready.slot != 0u) {
        fprintf(stderr, "Restarted server assigned test player slot %u, expected 0.\n",
                (unsigned)ready.slot);
        closesocket(client);
        return 0;
    }
    memcpy(g_expected_campaign_id, ready.campaign_id,
           sizeof(g_expected_campaign_id));

    BlueWakeCoopFrame frame;
    if (!send_player_frame_in_stage_with_progress(
            client, 0u, 0u, 0u, "Cave02", &frame)) {
        fprintf(stderr,
                "Restarted server did not return the Cave02 actor frame.\n");
        closesocket(client);
        return 0;
    }
    int small_key_chest_restored = 0;
    int unlocked_door_restored = 0;
    for (uint16_t i = 0u; i < frame.world_object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &frame.world_objects[i];
        if (object->entity_id == UINT64_C(0xCAFE9100) &&
            object->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
            object->revision == 2u && object->value == 0x15u)
            small_key_chest_restored = 1;
        if (object->entity_id == UINT64_C(0xCAFEAABB) &&
            object->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED &&
            object->revision == 2u &&
            object->value == (BLUEWAKE_COOP_DOOR_EVENT_VALUE(12u, 1u) |
                BLUEWAKE_COOP_TBOX_CLAIMANT_ENCODE(0u)) &&
            object->source_parameters ==
                BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(7u, 0u))
            unlocked_door_restored = 1;
    }
    if (!small_key_chest_restored || !unlocked_door_restored ||
        frame.progress.stage_keys[12] != 3u) {
        fprintf(stderr,
                "Restarted peer did not receive the opened Small Key chest, unlocked door, and canonical key count (chest=%d door=%d keys=%u).\n",
                small_key_chest_restored ? 1 : 0,
                unlocked_door_restored ? 1 : 0,
                (unsigned)frame.progress.stage_keys[12]);
        for (uint16_t i = 0u; i < frame.world_object_count; ++i) {
            const BlueWakeCoopWorldObject* object = &frame.world_objects[i];
            fprintf(stderr,
                    "Restored world[%u] id=%016llX kind=%u revision=%u value=%08X stage=%.8s room=%d.\n",
                    (unsigned)i, (unsigned long long)object->entity_id,
                    (unsigned)object->kind, (unsigned)object->revision,
                    (unsigned)object->value,
                    object->stage_name, (int)object->room);
        }
        closesocket(client);
        return 0;
    }
    // The accepted small-key receipt was stored before its delayed progress
    // sample. Its new connection generation makes this exact sample's
    // sequence newer than the receipt; restoring only the credit ledger must
    // also reconstruct the transient one-sample catch-up authorization.
    BlueWakeCoopProgress key_baseline_sample = {0};
    key_baseline_sample.ready = 1u;
    key_baseline_sample.switch_sample_ready = 1u;
    key_baseline_sample.switch_save_slot = 12u;
    memcpy(key_baseline_sample.switch_stage_name, "Cave02", 6u);
    key_baseline_sample.stage_keys[12] = 3u;
    key_baseline_sample.stage_key_dirty_mask = (uint16_t)(1u << 12u);
    key_baseline_sample.inventory_key_sequence[0] =
        (UINT64_C(3) << 32u) | 3u;
    if (!send_player_frame_in_stage_with_sample(
            client, 1u, "Cave02", &key_baseline_sample, &frame)) {
        fprintf(stderr, "Restarted player could not restore its Cave02 baseline.\n");
        closesocket(client);
        return 0;
    }
    BlueWakeCoopProgress delayed_key_sample = {0};
    delayed_key_sample.ready = 1u;
    delayed_key_sample.switch_sample_ready = 1u;
    delayed_key_sample.switch_save_slot = 12u;
    memcpy(delayed_key_sample.switch_stage_name, "Cave02", 6u);
    delayed_key_sample.stage_keys[12] = 4u;
    delayed_key_sample.stage_key_dirty_mask = (uint16_t)(1u << 12u);
    delayed_key_sample.inventory_key_sequence[0] =
        (UINT64_C(4) << 32u) | 1u;
    if (!send_player_frame_in_stage_with_sample(
            client, 2u, "Cave02", &delayed_key_sample, &frame) ||
        frame.progress.stage_keys[12] != 4u) {
        fprintf(stderr,
                "Restarted server did not reconcile the exact delayed Cave02 Small Key receipt (keys=%u switch-ready=%u switch-stage=%.8s switch-slot=%u dirty=%04X key-sequence=%llu).\n",
                (unsigned)frame.progress.stage_keys[12],
                (unsigned)frame.progress.switch_sample_ready,
                (const char*)frame.progress.switch_stage_name,
                (unsigned)frame.progress.switch_save_slot,
                (unsigned)frame.progress.stage_key_dirty_mask,
                (unsigned long long)
                    frame.progress.inventory_key_sequence[0]);
        closesocket(client);
        return 0;
    }
    const BlueWakeCoopActorSnapshot* dead_moblin = NULL;
    for (uint16_t i = 0u; i < frame.actor_count; ++i)
        if (frame.actors[i].actor_id == UINT64_C(0xABCD000000000120))
            dead_moblin = &frame.actors[i];
    if (dead_moblin == NULL || dead_moblin->active != 0u ||
        dead_moblin->health != 0 || dead_moblin->moblin_action != 20) {
        fprintf(stderr,
                "Restarted Cave02 snapshot omitted the persisted Moblin tombstone.\n");
        closesocket(client);
        return 0;
    }
    const BlueWakeCoopActorSnapshot* dead_morth = NULL;
    for (uint16_t i = 0u; i < frame.actor_count; ++i)
        if (frame.actors[i].actor_id == kExpectedMorthTombstoneId)
            dead_morth = &frame.actors[i];
    if (dead_morth == NULL || dead_morth->active != 0u ||
        dead_morth->health != 0 ||
        dead_morth->profile_name != BLUEWAKE_COOP_MORTH_PROFILE) {
        fprintf(stderr,
                "Restarted Cave02 snapshot omitted or altered the generic Morth tombstone.\n");
        closesocket(client);
        return 0;
    }
    const BlueWakeCoopActorSnapshot* runtime_dead_moblin = NULL;
    for (uint16_t i = 0u; i < frame.actor_count; ++i)
        if (frame.actors[i].actor_id == g_expected_runtime_enemy_id)
            runtime_dead_moblin = &frame.actors[i];
    if (runtime_dead_moblin == NULL || runtime_dead_moblin->active != 0u ||
        runtime_dead_moblin->health != 0 ||
        runtime_dead_moblin->runtime_created != 1u ||
        runtime_dead_moblin->runtime_spawn_ordinal != 8u ||
        runtime_dead_moblin->parent_is_root != 1u) {
        fprintf(stderr,
                "Restarted Cave02 snapshot omitted or altered the runtime Moblin tombstone.\n");
        closesocket(client);
        return 0;
    }
    const BlueWakeCoopActorSnapshot* runtime_drop = NULL;
    for (uint16_t i = 0u; i < frame.actor_count; ++i)
        if (frame.actors[i].actor_id == g_expected_runtime_reward_id)
            runtime_drop = &frame.actors[i];
    if (runtime_drop == NULL || runtime_drop->active == 0u ||
        runtime_drop->profile_name != BLUEWAKE_COOP_ITEM_PROFILE ||
        runtime_drop->runtime_created != 1u ||
        runtime_drop->parameters != 1u ||
        memcmp(runtime_drop->stage_name, "Cave02", 6u) != 0) {
        fprintf(stderr,
                "Restarted Cave02 snapshot omitted or altered the unclaimed runtime rupee drop %016llX.\n",
                (unsigned long long)g_expected_runtime_reward_id);
        closesocket(client);
        return 0;
    }
    if (!send_player_frame(client, 3u, &frame)) {
        closesocket(client);
        return 0;
    }
    if (!frame_has_seeded_state(&frame, 7u,
            BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, 1u)) {
        closesocket(client);
        return 0;
    }
    // The persisted award receipt arrived before the final pickup claim. A
    // fresh server process must accept that later claim using the restored
    // receipt and keep it pending until the matching health sample arrives.
    if (!send_persisted_pickup_claim(client, 12u) ||
        !send_player_frame(client, 4u, &frame) ||
        frame.world_event_acknowledged[0] != 12u ||
        !frame_has_seeded_state(&frame, 7u,
            BLUEWAKE_COOP_WORLD_PICKUP_RESERVED, 1u)) {
        fprintf(stderr,
                "Receipt-before-claim pickup did not resume after server restart: ack=%llu.\n",
                (unsigned long long)frame.world_event_acknowledged[0]);
        closesocket(client);
        return 0;
    }
    // The fresh process must also reconcile the persisted receipt with the
    // exact post-award progress sample. The new-generation sequence is newer
    // than the receipt's durable baseline, and the Heart Container adds 4.
    if (!send_player_frame_with_progress(
            client, 5u, 40u, (UINT64_C(4) << 32u) | 2u, &frame) ||
        frame.world_event_acknowledged[0] != 12u ||
        frame.progress.maximum_health != 40u ||
        frame.progress.or_bytes[17] != 0xA5u ||
        frame.progress.or_bytes[
            BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX] != 7u) {
        fprintf(stderr,
                "Restarted pickup did not finalize from the exact +4 health receipt: ack=%llu max-health=%u.\n",
                (unsigned long long)frame.world_event_acknowledged[0],
                (unsigned)frame.progress.maximum_health);
        closesocket(client);
        return 0;
    }
    int pickup_claimed = 0;
    for (uint16_t i = 0u; i < frame.world_object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &frame.world_objects[i];
        if (object->entity_id == UINT64_C(0xCAFE5678) &&
            object->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
            object->revision == 2u && object->value == 0x108u)
            pickup_claimed = 1;
    }
    if (!pickup_claimed) {
        fprintf(stderr,
                "Restarted Heart Container receipt did not commit its shared pickup claim.\n");
        for (uint16_t i = 0u; i < frame.world_object_count; ++i) {
            const BlueWakeCoopWorldObject* object = &frame.world_objects[i];
            if (object->entity_id == UINT64_C(0xCAFE5678))
                fprintf(stderr,
                        "Pickup after receipt: kind=%u revision=%u value=%08X receipt=%u max-health=%u inventory-sequence=%llu ack=%llu.\n",
                        (unsigned)object->kind, (unsigned)object->revision,
                        (unsigned)object->value,
                        object->pickup_award_receipt_committed ? 1u : 0u,
                        (unsigned)frame.progress.maximum_health,
                        (unsigned long long)
                            frame.progress.inventory_key_sequence[0],
                        (unsigned long long)
                            frame.world_event_acknowledged[0]);
        }
        closesocket(client);
        return 0;
    }
    // Replay the same claim and send another exact-looking sample. It must
    // remain idempotent and cannot apply a second Heart Container award.
    if (!send_persisted_pickup_claim(client, 12u) ||
        !send_player_frame_with_progress(
            client, 6u, 40u, (UINT64_C(4) << 32u) | 3u, &frame) ||
        frame.world_event_acknowledged[0] != 12u ||
        frame.progress.maximum_health != 40u ||
        !frame_has_seeded_state(&frame, 7u,
            BLUEWAKE_COOP_WORLD_PICKUP_CLAIM, 2u)) {
        fprintf(stderr,
                "Duplicate post-restart pickup claim changed the award result.\n");
        closesocket(client);
        return 0;
    }
    // This award must be durably committed before its ACK frame is exposed.
    const int beedle_sent = send_beedle_operation(client, 20u, 1u);
    const int beedle_frame = beedle_sent && send_player_frame(client, 7u, &frame);
    if (!beedle_sent || !beedle_frame) {
        fprintf(stderr, "Beedle points request/frame failed: sent=%d frame=%d.\n",
                beedle_sent, beedle_frame);
        wchar_t diagnostic_path[MAX_PATH];
        join_path(diagnostic_path, _countof(diagnostic_path), g_test_dir,
                  L"restart-console.log");
        FILE* diagnostic = _wfopen(diagnostic_path, L"rb");
        if (diagnostic != NULL) {
            char text[8192];
            const size_t count = fread(text, 1u, sizeof(text) - 1u,
                                       diagnostic);
            text[count] = '\0';
            fprintf(stderr, "Restart server console:\n%s\n", text);
            fclose(diagnostic);
        }
        closesocket(client);
        return 0;
    }
    if (frame.world_event_acknowledged[0] != 20u ||
        frame.progress.or_bytes[BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX] !=
            8u) {
        fprintf(stderr, "Server did not ACK and apply Beedle award: ack=%llu "
                        "points=%u.\n",
                (unsigned long long)frame.world_event_acknowledged[0],
                (unsigned)frame.progress.or_bytes[
                    BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX]);
        closesocket(client);
        return 0;
    }
    if (!send_beedle_sale(client, 21u, 22u, 2u,
            (UINT64_C(4) << 32u) | 4u) ||
        !send_player_frame(client, 9u, &frame) ||
        frame.world_event_acknowledged[0] != 22u ||
        frame.progress.rupees != 350u || frame.progress.bag_counts[0] != 1u) {
        fprintf(stderr, "Beedle sale was not committed exactly once: "
                        "ack=%llu rupees=%u spoils=%u.\n",
                (unsigned long long)frame.world_event_acknowledged[0],
                (unsigned)frame.progress.rupees,
                (unsigned)frame.progress.bag_counts[0]);
        closesocket(client);
        return 0;
    }
    // Protocol 128 trades require a durable reserve followed by an explicit
    // retail-completion result. A legacy one-step sale must be terminally
    // rejected without changing the already committed shared inventory.
    if (!send_legacy_beedle_sale(client, 23u, 3u) ||
        !send_player_frame(client, 10u, &frame) ||
        frame.world_event_acknowledged[0] != 23u ||
        frame.world_event_result_id[0] != 23u ||
        frame.world_event_result[0] !=
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED ||
        frame.progress.rupees != 350u || frame.progress.bag_counts[0] != 1u) {
        fprintf(stderr,
                "Deprecated Beedle sale was not rejected without mutation: ack=%llu result-id=%llu result=%u rupees=%u spoils=%u.\n",
                (unsigned long long)frame.world_event_acknowledged[0],
                (unsigned long long)frame.world_event_result_id[0],
                (unsigned)frame.world_event_result[0],
                (unsigned)frame.progress.rupees,
                (unsigned)frame.progress.bag_counts[0]);
        closesocket(client);
        return 0;
    }

    // A title/name scene publishes a temporary empty save. That sample must
    // not replace the live player's pickup/key baselines or debit canonical
    // rupees, even when its dirty bit is set during a scene transition.
    BlueWakeCoopProgress gameplay_wallet = {0};
    gameplay_wallet.ready = 1u;
    gameplay_wallet.capacities[0] = 2u;
    gameplay_wallet.rupees = 350u;
    gameplay_wallet.inventory_key_sequence[0] =
        (UINT64_C(4) << 32u) | 6u;
    if (!send_player_frame_in_stage_with_sample(
            client, 11u, "sea", &gameplay_wallet, &frame) ||
        frame.progress.rupees != 350u) {
        fprintf(stderr, "Could not establish gameplay rupee baseline: %u.\n",
                (unsigned)frame.progress.rupees);
        closesocket(client);
        return 0;
    }
    BlueWakeCoopProgress title_wallet = {0};
    title_wallet.ready = 1u;
    title_wallet.rupees_dirty = 1u;
    title_wallet.inventory_key_sequence[0] =
        (UINT64_C(4) << 32u) | 7u;
    if (!send_player_frame_in_stage_with_sample(
            client, 12u, "Name", &title_wallet, &frame) ||
        frame.progress.rupees != 350u) {
        fprintf(stderr,
                "Title/name save sample changed the canonical wallet to %u.\n",
                (unsigned)frame.progress.rupees);
        closesocket(client);
        return 0;
    }
    // A persisted type-2 SWHEAVY toggle must be projected to the joining
    // player after the process restart, with its exact placement metadata.
    if (!send_player_frame_in_stage_with_progress(
            client, 13u, 0u, 0u, "K_Test2", &frame)) {
        fprintf(stderr,
                "Could not enter the persisted SWHEAVY fixture stage.\n");
        closesocket(client);
        return 0;
    }
    int swheavy_toggle_restored = 0;
    for (uint16_t i = 0u; i < frame.world_object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &frame.world_objects[i];
        if (object->entity_id == UINT64_C(0xCAFE0B08) &&
            object->kind == BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE &&
            object->revision == 3u && object->value == 1u &&
            object->room == 0 &&
            object->source_parameters == 0x02000800u &&
            memcmp(object->stage_name, "K_Test2", 7u) == 0)
            swheavy_toggle_restored = 1;
    }
    if (!swheavy_toggle_restored) {
        fprintf(stderr,
                "Restarted peer did not receive the exact SWHEAVY toggle state.\n");
        closesocket(client);
        return 0;
    }

    // Collect the restored runtime Green rupee, commit its exact +1 wallet
    // receipt, then let main() restart the server once more. A new join must
    // see the claim and must not recreate the collected actor.
    BlueWakeCoopProgress rupee_before = {0};
    rupee_before.ready = 1u;
    rupee_before.rupees_dirty = 1u;
    rupee_before.capacities[0] = 2u;
    rupee_before.rupees = 350u;
    rupee_before.inventory_key_sequence[0] = (UINT64_C(4) << 32u) | 20u;
    if (!send_player_frame_in_stage_with_sample(
            client, 14u, "Cave02", &rupee_before, &frame) ||
        !send_runtime_reward_event(
            client, 30u, BLUEWAKE_COOP_WORLD_PICKUP_RESERVED,
            g_expected_runtime_reward_id, 1u, 0u, 0u, 0u, 0u, 0u) ||
        !send_player_frame_in_stage_with_sample(
            client, 15u, "Cave02", &rupee_before, &frame)) {
        fprintf(stderr,
                "Could not reserve the restored runtime rupee.\n");
        closesocket(client);
        return 0;
    }
    int reserved_drop = 0;
    for (uint16_t i = 0u; i < frame.world_object_count; ++i)
        if (frame.world_objects[i].entity_id == g_expected_runtime_reward_id &&
            frame.world_objects[i].kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED)
            reserved_drop = 1;
    const BlueWakeCoopActorSnapshot* reserved_actor = NULL;
    for (uint16_t i = 0u; i < frame.actor_count; ++i)
        if (frame.actors[i].actor_id == g_expected_runtime_reward_id)
            reserved_actor = &frame.actors[i];
    if (!reserved_drop || reserved_actor == NULL) {
        fprintf(stderr,
                "Runtime rupee reservation did not retain its actor state: world=%u actor=%u active=%u id=%016llX count=%u ack=%llu result=%u.\n",
                (unsigned)reserved_drop, reserved_actor != NULL ? 1u : 0u,
                reserved_actor != NULL ? (unsigned)reserved_actor->active : 0u,
                (unsigned long long)g_expected_runtime_reward_id,
                (unsigned)frame.actor_count,
                (unsigned long long)frame.world_event_acknowledged[0],
                (unsigned)frame.world_event_result[0]);
        for (uint16_t i = 0u; i < frame.world_object_count; ++i)
            if (frame.world_objects[i].entity_id ==
                    g_expected_runtime_reward_id)
                fprintf(stderr,
                        "Runtime pickup world: kind=%u revision=%u value=%08X stage=%.8s room=%d.\n",
                        (unsigned)frame.world_objects[i].kind,
                        (unsigned)frame.world_objects[i].revision,
                        (unsigned)frame.world_objects[i].value,
                        (const char*)frame.world_objects[i].stage_name,
                        (int)frame.world_objects[i].room);
        closesocket(client);
        return 0;
    }
    BlueWakeCoopProgress rupee_after = rupee_before;
    rupee_after.rupees = 351u;
    rupee_after.inventory_key_sequence[0] =
        (UINT64_C(4) << 32u) | 21u;
    if (!send_player_frame_in_stage_with_sample(
            client, 16u, "Cave02", &rupee_after, &frame) ||
        !send_runtime_reward_event(
            client, 31u, BLUEWAKE_COOP_WORLD_PICKUP_CLAIM,
            g_expected_runtime_reward_id, 1u, 1u, 0u, 0u, 0u, 0u) ||
        !send_player_frame_in_stage_with_sample(
            client, 17u, "Cave02", &rupee_after, &frame) ||
        !send_runtime_reward_event(
            client, 32u, BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT,
            g_expected_runtime_reward_id, 1u, 1u,
            (UINT64_C(4) << 32u) | 20u,
            (UINT64_C(4) << 32u) | 21u, 350u, 351u) ||
        !send_player_frame_in_stage_with_sample(
            client, 18u, "Cave02", &rupee_after, &frame)) {
        fprintf(stderr,
                "Could not commit runtime rupee award receipt.\n");
        closesocket(client);
        return 0;
    }
    int committed_drop_claim = 0;
    for (uint16_t i = 0u; i < frame.world_object_count; ++i)
        if (frame.world_objects[i].entity_id == g_expected_runtime_reward_id &&
            frame.world_objects[i].kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
            committed_drop_claim = 1;
    const BlueWakeCoopActorSnapshot* claimed_actor = NULL;
    for (uint16_t i = 0u; i < frame.actor_count; ++i)
        if (frame.actors[i].actor_id == g_expected_runtime_reward_id)
            claimed_actor = &frame.actors[i];
    if (!committed_drop_claim ||
        (claimed_actor != NULL && claimed_actor->active != 0u) ||
        frame.progress.rupees != 351u) {
        fprintf(stderr,
                "Runtime rupee claim did not commit its reward and tombstone: claim=%u actor=%u active=%u rupees=%u ack=%llu result=%u.\n",
                (unsigned)committed_drop_claim,
                claimed_actor != NULL ? 1u : 0u,
                claimed_actor != NULL ? (unsigned)claimed_actor->active : 0u,
                (unsigned)frame.progress.rupees,
                (unsigned long long)frame.world_event_acknowledged[0],
                (unsigned)frame.world_event_result[0]);
        for (uint16_t i = 0u; i < frame.world_object_count; ++i)
            if (frame.world_objects[i].entity_id ==
                    g_expected_runtime_reward_id)
                fprintf(stderr,
                        "Runtime pickup world after receipt: kind=%u revision=%u value=%08X receipt=%u.\n",
                        (unsigned)frame.world_objects[i].kind,
                        (unsigned)frame.world_objects[i].revision,
                        (unsigned)frame.world_objects[i].value,
                        frame.world_objects[i].pickup_award_receipt_committed
                            ? 1u : 0u);
        closesocket(client);
        return 0;
    }
    puts("Runtime reward claim and exact wallet receipt committed before restart: PASS");
    closesocket(client);
    return 1;
}

static int verify_beedle_replay_after_restart(unsigned port) {
    BlueWakeCoopReady ready;
    SOCKET client = connect_player_and_read_ready(port, &ready);
    if (client == INVALID_SOCKET || ready.slot != 0u ||
        memcmp(ready.campaign_id, g_expected_campaign_id,
               sizeof(g_expected_campaign_id)) != 0) {
        if (client != INVALID_SOCKET) closesocket(client);
        fprintf(stderr, "Server campaign ID changed across restart.\n");
        return 0;
    }
    BlueWakeCoopFrame frame;
    if (!send_player_frame(client, 0u, &frame) ||
        !frame_has_seeded_state(&frame, 8u,
            BLUEWAKE_COOP_WORLD_PICKUP_CLAIM, 2u)) {
        closesocket(client);
        return 0;
    }
    if (!send_player_frame_in_stage_with_progress(
            client, 1u, 0u, 0u, "Cave02", &frame)) {
        closesocket(client);
        return 0;
    }
    int runtime_reward_claim_restored = 0;
    int active_runtime_reward = 0;
    for (uint16_t i = 0u; i < frame.world_object_count; ++i)
        if (frame.world_objects[i].entity_id == g_expected_runtime_reward_id &&
            frame.world_objects[i].kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
            runtime_reward_claim_restored = 1;
    for (uint16_t i = 0u; i < frame.actor_count; ++i)
        if (frame.actors[i].actor_id == g_expected_runtime_reward_id &&
            frame.actors[i].active != 0u)
            active_runtime_reward = 1;
    if (!runtime_reward_claim_restored || active_runtime_reward) {
        fprintf(stderr,
                "Late join after restart did not preserve the runtime-drop claim (claim=%u active=%u).\n",
                (unsigned)runtime_reward_claim_restored,
                (unsigned)active_runtime_reward);
        closesocket(client);
        return 0;
    }
    puts("Late join after restart restores the runtime-drop claim without recreating the actor: PASS");
    // Simulate a process restart after the award was committed but before
    // the player's durable outbox received/recorded its ACK. The same
    // campaign-scoped operation ID must be acknowledged without adding twice.
    if (!send_beedle_operation(client, 20u, 1u) ||
        !send_player_frame(client, 1u, &frame) ||
        !send_beedle_sale(client, 21u, 22u, 2u, UINT64_MAX) ||
        !send_player_frame(client, 2u, &frame)) {
        closesocket(client);
        return 0;
    }
    closesocket(client);
    if (frame.world_event_acknowledged[0] != 22u ||
        frame.progress.or_bytes[BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX] !=
            8u ||
        frame.progress.rupees != 351u || frame.progress.bag_counts[0] != 1u) {
        fprintf(stderr, "Beedle replay after restart was not idempotent: "
                        "ack=%llu points=%u rupees=%u spoils=%u.\n",
                (unsigned long long)frame.world_event_acknowledged[0],
                (unsigned)frame.progress.or_bytes[
                    BLUEWAKE_COOP_PROGRESS_BEEDLE_POINTS_INDEX],
                (unsigned)frame.progress.rupees,
                (unsigned)frame.progress.bag_counts[0]);
        return 0;
    }
    return 1;
}

static void stop_server(PROCESS_INFORMATION* process) {
    if (process->hProcess != NULL &&
        WaitForSingleObject(process->hProcess, 0u) == WAIT_TIMEOUT) {
        (void)TerminateProcess(process->hProcess, 0u);
        assert(WaitForSingleObject(process->hProcess, kWaitMs) == WAIT_OBJECT_0);
    }
    if (process->hThread != NULL) CloseHandle(process->hThread);
    if (process->hProcess != NULL) CloseHandle(process->hProcess);
    memset(process, 0, sizeof(*process));
}

static int log_contains(const wchar_t* path, const char* needle) {
    const ULONGLONG deadline = GetTickCount64() + kWaitMs;
    do {
        FILE* file = _wfopen(path, L"rb");
        if (file != NULL) {
            char text[8192];
            const size_t count = fread(text, 1u, sizeof(text) - 1u, file);
            fclose(file);
            text[count] = '\0';
            if (strstr(text, needle) != NULL) return 1;
        }
        Sleep(50u);
    } while (GetTickCount64() < deadline);
    return 0;
}

static void remove_tree(const wchar_t* directory) {
    wchar_t pattern[MAX_PATH];
    join_path(pattern, _countof(pattern), directory, L"*");
    WIN32_FIND_DATAW entry;
    HANDLE find = FindFirstFileW(pattern, &entry);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(entry.cFileName, L".") == 0 ||
                wcscmp(entry.cFileName, L"..") == 0) continue;
            wchar_t child[MAX_PATH];
            join_path(child, _countof(child), directory, entry.cFileName);
            if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
                remove_tree(child);
            } else {
                (void)SetFileAttributesW(child, FILE_ATTRIBUTE_NORMAL);
                (void)DeleteFileW(child);
            }
        } while (FindNextFileW(find, &entry));
        FindClose(find);
    }
    (void)RemoveDirectoryW(directory);
}

int wmain(int argc, wchar_t** argv) {
    WSADATA winsock;
    assert(WSAStartup(MAKEWORD(2, 2), &winsock) == 0);
    g_winsock_started = 1;
    assert(atexit(cleanup) == 0);

    wchar_t executable[MAX_PATH], state_path[MAX_PATH];
    wchar_t load_log[MAX_PATH], restart_log[MAX_PATH], replay_log[MAX_PATH];
    wchar_t first_console[MAX_PATH], restart_console[MAX_PATH], replay_console[MAX_PATH];
    wchar_t module_path[MAX_PATH];
    assert(GetTempPathW(_countof(g_test_dir), g_test_dir) != 0u);
    wchar_t unique[MAX_PATH];
    _snwprintf_s(unique, _countof(unique), _TRUNCATE,
                 L"BlueWakeCoopPersist-%lu-%llu", GetCurrentProcessId(),
                 GetTickCount64());
    wchar_t temp_root[MAX_PATH];
    wcscpy_s(temp_root, _countof(temp_root), g_test_dir);
    join_path(g_test_dir, _countof(g_test_dir), temp_root, unique);
    assert(CreateDirectoryW(g_test_dir, NULL));
    join_path(state_path, _countof(state_path), g_test_dir, L"server-state.bin");
    join_path(load_log, _countof(load_log), g_test_dir, L"load.log");
    join_path(restart_log, _countof(restart_log), g_test_dir, L"restart.log");
    join_path(replay_log, _countof(replay_log), g_test_dir, L"replay.log");
    join_path(first_console, _countof(first_console), g_test_dir,
              L"first-console.log");
    join_path(restart_console, _countof(restart_console), g_test_dir,
              L"restart-console.log");
    join_path(replay_console, _countof(replay_console), g_test_dir,
              L"replay-console.log");

    if (argc > 1) {
        assert(wcsnlen_s(argv[1], _countof(executable)) <
               _countof(executable));
        wcscpy_s(executable, _countof(executable), argv[1]);
    } else {
        DWORD module_size = GetModuleFileNameW(NULL, module_path,
                                               _countof(module_path));
        assert(module_size != 0u && module_size < _countof(module_path));
        wchar_t* separator = wcsrchr(module_path, L'\\');
        assert(separator != NULL);
        *separator = L'\0';
        join_path(executable, _countof(executable), module_path,
                  L"BlueWakeServer.exe");
    }

    seed_persisted_state(state_path);
    const unsigned port = unused_tcp_port();
    g_server = launch_server(executable, port, state_path, load_log,
                             first_console);
    assert(log_contains(load_log,
        "Restored shared progress, 6 persistent world records, and "
        "2 runtime actor identities"));
    assert(log_contains(load_log,
        "key authorization reward-credits=3 door-spend=1."));
    stop_server(&g_server);

    // Restart against the same persisted store, then authenticate a socket
    // player and require the restored canonical state in its first exchange.
    g_server = launch_server(executable, port, state_path, restart_log,
                             restart_console);
    assert(log_contains(restart_log,
        "Restored shared progress, 6 persistent world records, and "
        "2 runtime actor identities"));
    BlueWakeCoopReady simulator_ready;
    SOCKET simulator = connect_simulator_and_read_ready(port, &simulator_ready);
    assert(simulator != INVALID_SOCKET);
    if (!verify_restarted_server_first_frame(port)) {
        FILE* console = _wfopen(restart_console, L"rb");
        if (console != NULL) {
            char text[8192];
            const size_t count = fread(text, 1u, sizeof(text) - 1u, console);
            text[count] = '\0';
            fprintf(stderr, "Restart console:\n%s\n", text);
            fclose(console);
        }
        FILE* server_log = _wfopen(restart_log, L"rb");
        if (server_log != NULL) {
            char text[16384];
            const size_t count = fread(text, 1u, sizeof(text) - 1u,
                                       server_log);
            text[count] = '\0';
            fprintf(stderr, "Restart server log:\n%s\n", text);
            fclose(server_log);
        }
        assert(!"restarted server actor restore verification failed");
    }
    closesocket(simulator);
    stop_server(&g_server);

    // The first award was ACKed only after the server forced it to the same
    // durable store. Restart again and verify a lost-ACK replay is harmless.
    g_server = launch_server(executable, port, state_path, replay_log,
                             replay_console);
    assert(log_contains(replay_log,
        "Restored shared progress, 7 persistent world records, and "
        "2 runtime actor identities"));
    assert(verify_beedle_replay_after_restart(port));
    stop_server(&g_server);

    cleanup();
    g_test_dir[0] = L'\0';
    g_winsock_started = 0;
    puts("BlueWakeServer persistence integration: restart restored canonical progress/world state; Beedle points and sale operations survived restart without double application; child processes and temporary files cleaned.");
    return 0;
}
