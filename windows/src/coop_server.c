// SPDX-License-Identifier: GPL-3.0-or-later
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <iphlpapi.h>

#include <errno.h>
#include <math.h>
#include <share.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "coop_protocol.h"
#include "coop_actor_cache_index.h"
#include "coop_enemy_death.h"
#include "coop_tbox_reward.h"
#include "coop_actor_lifecycle.h"
#include "coop_runtime_birth_authority.h"
#include "coop_session_store.h"
#include "coop_world_state.h"

#define BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY 4096u

enum {
    kDefaultPort = 24680,
    kHandshakeSize = BLUEWAKE_COOP_HELLO_PACKET_SIZE,
    // Four local game clients can leave a newly connected process unscheduled
    // for several seconds while graphics pipelines and game data initialize.
    // The client keeps its startup socket alive for up to three minutes, so
    // allow the relay enough time to receive the small hello packet instead
    // of permanently rejecting a valid, CPU-starved join as malformed.
    kHandshakeTimeoutMs = 15000,
    kFrameTimeoutMs = 15000,
    kMaximumAdmissionWorkers = 8,
    // Reserve part of every client scene frame for runtime actors that are
    // appended from publisher shards after the ordinary scene-authority list.
    // Four slots account for stage-global player boats; the remaining 96 are
    // split between combat/creature births and item/disappearance drops.
    // Placed enemies observed only by a non-selected player publisher get a
    // separate reserve below, so an incomplete scene cache cannot hide them.
    kSceneRuntimeBirthReserve = 64,
    kSceneRuntimeDropReserve = 32,
    kSceneCriticalActorReserve =
        kSceneRuntimeBirthReserve + kSceneRuntimeDropReserve,
    kSceneEnemyOverlayReserve = 64,
    kSceneOrdinaryActorLimit = BLUEWAKE_COOP_ACTOR_MAX_ENTITIES -
        BLUEWAKE_COOP_PLAYERS - kSceneCriticalActorReserve -
        kSceneEnemyOverlayReserve,
};

static FILE* g_server_log;
static unsigned g_ship_trace_reports[BLUEWAKE_COOP_SIMULATOR_SHARDS];
static uint64_t g_ship_ingress_trace_ids[128];
static unsigned g_ship_ingress_trace_reports;
static unsigned g_ship_projection_trace_reports;
static unsigned g_empty_actor_trace_reports[BLUEWAKE_COOP_SIMULATOR_SHARDS];
static uint64_t g_player_carry_relay_report_counts[BLUEWAKE_COOP_PLAYERS];
static uint64_t g_server_trace_carry_actor_id;

static bool server_ship_trace_enabled(void) {
    const char* value = getenv("BLUEWAKE_COOP_SERVER_TRACE_SHIPS");
    return value != NULL && value[0] == '1' && value[1] == '\0';
}

static bool server_ship_ingress_trace_once(uint64_t actor_id) {
    if (getenv("BLUEWAKE_COOP_TRACE_SHIPS") == NULL ||
        g_ship_ingress_trace_reports >= 128u)
        return false;
    for (size_t i = 0u; i < sizeof(g_ship_ingress_trace_ids) /
                                sizeof(g_ship_ingress_trace_ids[0]); ++i) {
        if (g_ship_ingress_trace_ids[i] == actor_id)
            return false;
    }
    g_ship_ingress_trace_ids[g_ship_ingress_trace_reports++] = actor_id;
    return true;
}

static bool server_tbox_trace_enabled(void) {
    const char* value = getenv("BLUEWAKE_TEST_TBOX_TRACE");
    return value != NULL && value[0] == '1' && value[1] == '\0';
}

static bool server_lifecycle_trace_enabled(void) {
    static bool initialized;
    static bool enabled;
    if (initialized)
        return enabled;
    const char* value = getenv("BLUEWAKE_COOP_SERVER_TRACE_LIFECYCLE");
    enabled = value != NULL && value[0] == '1' && value[1] == '\0';
    initialized = true;
    return enabled;
}

static bool server_carry_trace_enabled(void) {
    const char* value = getenv("BLUEWAKE_COOP_SERVER_TRACE_CARRY");
    return value != NULL && value[0] == '1' && value[1] == '\0';
}

static void server_log_message(FILE* console, const char* format, ...) {
    va_list args;
    va_start(args, format);
    va_list log_args;
    va_copy(log_args, args);
    vfprintf(console, format, args);
    fflush(console);
    if (g_server_log != NULL) {
        vfprintf(g_server_log, format, log_args);
        fflush(g_server_log);
    }
    va_end(log_args);
    va_end(args);
}

static void server_log_close(void) {
    if (g_server_log != NULL) {
        fclose(g_server_log);
        g_server_log = NULL;
    }
}

#define printf(...) server_log_message(stdout, __VA_ARGS__)
#define fprintf(stream, ...) server_log_message((stream), __VA_ARGS__)

static void close_socket(SOCKET socket_value) {
    if (socket_value != INVALID_SOCKET)
        closesocket(socket_value);
}

static int recv_all(SOCKET socket_value, uint8_t* data, size_t size,
                    size_t* received_size) {
    size_t offset = 0;
    while (offset < size) {
        const int received = recv(socket_value, (char*)data + offset,
                                  (int)(size - offset), 0);
        if (received <= 0) {
            if (received_size != NULL)
                *received_size = offset;
            return 0;
        }
        offset += (size_t)received;
    }
    if (received_size != NULL)
        *received_size = offset;
    return 1;
}

static int send_all(SOCKET socket_value, const uint8_t* data, size_t size,
                    size_t* sent_size) {
    size_t offset = 0;
    while (offset < size) {
        const int sent = send(socket_value, (const char*)data + offset,
                              (int)(size - offset), 0);
        if (sent <= 0) {
            if (sent_size != NULL)
                *sent_size = offset;
            return 0;
        }
        offset += (size_t)sent;
    }
    if (sent_size != NULL)
        *sent_size = offset;
    return 1;
}

static int recv_packet_diagnostic(SOCKET socket_value, uint8_t* packet,
                                  size_t capacity, size_t* received_size,
                                  size_t* expected_size, char* failure_reason,
                                  size_t failure_reason_capacity) {
    if (received_size != NULL)
        *received_size = 0u;
    if (expected_size != NULL)
        *expected_size = 8u;
    size_t header_size = 0u;
    if (!recv_all(socket_value, packet, 8, &header_size)) {
        if (received_size != NULL)
            *received_size = header_size;
        if (failure_reason != NULL && failure_reason_capacity != 0u) {
            const int socket_error = WSAGetLastError();
            snprintf(failure_reason, failure_reason_capacity,
                     "header receive failed (bytes=%zu/8 socket_error=%d)",
                     header_size, socket_error);
        }
        return 0;
    }
    if (received_size != NULL)
        *received_size = 8u;
    if (memcmp(packet, "BWCP", 4) != 0) {
        if (failure_reason != NULL && failure_reason_capacity != 0u)
            snprintf(failure_reason, failure_reason_capacity,
                     "invalid packet magic");
        return 0;
    }
    const size_t payload = ((size_t)packet[6] << 8) | packet[7];
    if (expected_size != NULL)
        *expected_size = payload + 8u;
    if (payload + 8 > capacity) {
        if (failure_reason != NULL && failure_reason_capacity != 0u)
            snprintf(failure_reason, failure_reason_capacity,
                     "packet length %zu exceeds capacity %zu",
                     payload + 8u, capacity);
        return 0;
    }
    const size_t packet_size = payload + 8u;
    if (expected_size != NULL)
        *expected_size = packet_size;
    size_t payload_size = 0u;
    if (!recv_all(socket_value, packet + 8, payload, &payload_size)) {
        if (received_size != NULL)
            *received_size = 8u + payload_size;
        if (failure_reason != NULL && failure_reason_capacity != 0u) {
            const int socket_error = WSAGetLastError();
            snprintf(failure_reason, failure_reason_capacity,
                     "payload receive failed (bytes=%zu/%zu socket_error=%d)",
                     payload_size, payload, socket_error);
        }
        return 0;
    }
    if (received_size != NULL)
        *received_size = packet_size;
    return 1;
}

static int recv_packet(SOCKET socket_value, uint8_t* packet, size_t capacity,
                       size_t* received_size, size_t* expected_size) {
    return recv_packet_diagnostic(socket_value, packet, capacity,
                                  received_size, expected_size, NULL, 0u);
}

static int recv_all_before_deadline(SOCKET socket_value, uint8_t* data,
                                    size_t size, ULONGLONG deadline) {
    size_t offset = 0u;
    while (offset < size) {
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline)
            return 0;
        const ULONGLONG remaining = deadline - now;
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(socket_value, &readable);
        struct timeval timeout;
        timeout.tv_sec = (long)(remaining / 1000u);
        timeout.tv_usec = (long)(remaining % 1000u) * 1000L;
        const int ready = select(0, &readable, NULL, NULL, &timeout);
        if (ready <= 0)
            return 0;
        const int received = recv(socket_value, (char*)data + offset,
                                  (int)(size - offset), 0);
        if (received <= 0)
            return 0;
        offset += (size_t)received;
    }
    return 1;
}

static int recv_packet_before_deadline(SOCKET socket_value, uint8_t* packet,
                                       size_t capacity, size_t* packet_size,
                                       ULONGLONG deadline) {
    if (packet_size != NULL)
        *packet_size = 0u;
    if (capacity < 8u ||
        !recv_all_before_deadline(socket_value, packet, 8u, deadline) ||
        memcmp(packet, "BWCP", 4u) != 0)
        return 0;
    const size_t payload = ((size_t)packet[6] << 8) | packet[7];
    const size_t total = payload + 8u;
    if (total > capacity ||
        !recv_all_before_deadline(socket_value, packet + 8u, payload,
                                  deadline))
        return 0;
    if (packet_size != NULL)
        *packet_size = total;
    return 1;
}

static int token_matches(const uint8_t* token, const uint8_t* expected) {
    uint8_t difference = 0;
    for (unsigned i = 0; i < 16; ++i)
        difference |= (uint8_t)(token[i] ^ expected[i]);
    return difference == 0;
}

static void print_token(const uint8_t token[16]) {
    static const char hex[] = "0123456789abcdef";
    char text[33];
    for (unsigned i = 0; i < 16; ++i) {
        text[i * 2] = hex[token[i] >> 4];
        text[i * 2 + 1] = hex[token[i] & 15];
    }
    text[32] = '\0';
    fputs("Session token: ", stdout);
    fputs(text, stdout);
    fputc('\n', stdout);
    fflush(stdout);
    if (g_server_log != NULL) {
        fputs("Session token: [redacted]\n", g_server_log);
        fflush(g_server_log);
    }
}

static void print_server_addresses(void) {
    ULONG address_buffer_size = 15000u;
    IP_ADAPTER_ADDRESSES* addresses =
        (IP_ADAPTER_ADDRESSES*)malloc(address_buffer_size);
    if (addresses == NULL) {
        printf("Could not detect the server's LAN address; run ipconfig to find it.\n");
        return;
    }
    ULONG result = GetAdaptersAddresses(
        AF_INET,
        GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
            GAA_FLAG_SKIP_DNS_SERVER,
        NULL, addresses, &address_buffer_size);
    if (result == ERROR_BUFFER_OVERFLOW) {
        IP_ADAPTER_ADDRESSES* larger_addresses =
            (IP_ADAPTER_ADDRESSES*)realloc(addresses, address_buffer_size);
        if (larger_addresses != NULL) {
            addresses = larger_addresses;
            result = GetAdaptersAddresses(
                AF_INET,
                GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                    GAA_FLAG_SKIP_DNS_SERVER,
                NULL, addresses, &address_buffer_size);
        } else {
            result = ERROR_NOT_ENOUGH_MEMORY;
        }
    }
    if (result != NO_ERROR) {
        free(addresses);
        printf("Could not detect the server's LAN address; run ipconfig to find it.\n");
        return;
    }

    unsigned printed = 0;
    for (const IP_ADAPTER_ADDRESSES* adapter = addresses; adapter != NULL;
         adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp ||
            adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
            continue;
        for (const IP_ADAPTER_UNICAST_ADDRESS* item =
                 adapter->FirstUnicastAddress;
             item != NULL; item = item->Next) {
            if (item->Address.lpSockaddr == NULL ||
                item->Address.lpSockaddr->sa_family != AF_INET ||
                item->Address.iSockaddrLength < (int)sizeof(struct sockaddr_in))
                continue;
            const struct sockaddr_in* address =
                (const struct sockaddr_in*)item->Address.lpSockaddr;
            if (address->sin_addr.s_addr == htonl(INADDR_LOOPBACK))
                continue;
            char text[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &address->sin_addr, text, sizeof(text)) !=
                NULL) {
                printf("Server IPv4 address: %s\n", text);
                ++printed;
            }
        }
    }
    free(addresses);
    if (printed == 0u)
        printf("No LAN IPv4 address detected; run ipconfig to find it.\n");
}

static unsigned parse_port(int argc, char** argv) {
    if (argc < 2)
        return kDefaultPort;
    char* end = NULL;
    errno = 0;
    const unsigned long value = strtoul(argv[1], &end, 10);
    if (errno != 0 || end == argv[1] || *end != '\0' || value == 0 || value > 65535)
        return 0;
    return (unsigned)value;
}


typedef struct PlayerConnection {
    SOCKET socket_value;
    uint8_t slot;
    uint8_t simulator_shard;
    uint64_t connection_generation;
    uint8_t player_identity[16];
} PlayerConnection;

typedef struct PeerAdmission {
    SOCKET socket_value;
    struct sockaddr_in address;
    ULONGLONG handshake_deadline;
} PeerAdmission;

// Each connection has its own I/O worker. No socket wait holds this lock.
static SRWLOCK g_state_lock = SRWLOCK_INIT;
static uint8_t g_build_id[32];
static bool g_have_identity;
static unsigned g_pending_identity_reservations;
static HANDLE g_admission_slots;
static LONG g_test_fail_connection_allocation_once;
static LONG g_test_fail_connection_thread_once;
static LONG g_test_fail_key_spend_checkpoint_once;
static uint8_t g_session_token[16];
static SOCKET g_clients[BLUEWAKE_COOP_PLAYERS] = {
    INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET};
static SOCKET g_simulators[BLUEWAKE_COOP_SIMULATOR_SHARDS] = {
    INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET};
static uint8_t g_simulator_followed_slots[BLUEWAKE_COOP_SIMULATOR_SHARDS] = {
    BLUEWAKE_COOP_SIMULATOR_SLOT, BLUEWAKE_COOP_SIMULATOR_SLOT,
    BLUEWAKE_COOP_SIMULATOR_SLOT, BLUEWAKE_COOP_SIMULATOR_SLOT};
static uint64_t g_simulator_generation;
static uint64_t g_simulator_connection_generation[
    BLUEWAKE_COOP_SIMULATOR_SHARDS];
// A player connection can also publish its local scene actor cache. Keep that
// authority distinct from legacy headless simulator sockets while both modes
// remain usable during migration.
static uint8_t g_player_actor_publisher_mask;
// A reconnecting player gets one private copy of its prior live actor cache
// before the new connection publishes. This seeds runtime actor identities
// without making stale records current authority or visible to peers.
static uint8_t g_player_actor_resume_seed_pending_mask;
typedef struct SceneActorCache {
    uint16_t actor_count;
    BlueWakeCoopActorSnapshot actors[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    // Last wire observation from this shard, before server-side health or
    // behavior reconciliation. The publisher still needs an echo whenever
    // the canonical actor differs from what its game last reported.
    BlueWakeCoopActorSnapshot published_actors[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    uint8_t publisher_kind[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    uint64_t revision_generation[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    // Server receipt order makes observations comparable across simulator
    // shards, whose game-local actor revisions are independent counters.
    uint64_t observation_sequence[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    // For placed Moveboxes, retain the last publisher observation that
    // actually changed the box position. Repeated stale polls from another
    // shard must not steal movement authority from the player who pushed it.
    uint64_t movebox_change_sequence[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    uint64_t tombstone_sequence[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    // Server receipt order for typed KAMOME behavior transitions. Per-shard
    // actor revisions are not comparable, so retain the newest observed
    // transition across shards independently of each simulator's revision.
    uint64_t kamome_state_sequence[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    // For shared enemies, retain the newest server-observed serialized actor
    // state change across shards. Publisher revisions are local counters and
    // cannot be compared between independent game instances.
    uint64_t enemy_state_sequence[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    uint8_t tombstone_ack_mask[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
    // A simulator disconnect is not proof that cached actors died. Keep this
    // bit distinct from gameplay deletion tombstones so a returning simulator
    // can reconcile live actors without exposing them as live to player PCs.
    uint8_t suspended[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY];
} SceneActorCache;
enum {
    kSceneActorPublisherNone = 0u,
    kSceneActorPublisherPlayer = 1u,
    kSceneActorPublisherSimulator = 2u,
};
static SceneActorCache g_scene_actor_caches[BLUEWAKE_COOP_SIMULATOR_SHARDS];
// Runtime reward actors are projected from every connected shard, but the
// frame reserves only a bounded number of slots for them. Keep independent
// round-robin positions so a busy earlier shard cannot starve later drops.
static uint32_t g_scene_runtime_drop_cursor[BLUEWAKE_COOP_PLAYERS];
static BlueWakeCoopTerminalEnemyLedger g_terminal_enemy_tombstones;
static BlueWakeCoopRuntimeRewardLedger g_runtime_reward_drops;

static bool runtime_shared_enemy_identity_is_canonical(
    const BlueWakeCoopActorSnapshot* actor);

static bool terminal_enemy_record_matches_actor(
    const BlueWakeCoopTerminalEnemyTombstone* record,
    const BlueWakeCoopActorSnapshot* actor) {
    return record != NULL && actor != NULL && actor->actor_id != 0u &&
        record->actor_id == actor->actor_id &&
        record->profile_name == actor->profile_name &&
        record->runtime_created == actor->runtime_created &&
        record->parameters == actor->parameters &&
        record->room == actor->room && record->spawn_room == actor->spawn_room &&
        record->spawn_angle_z == actor->spawn_angles[2] &&
        memcmp(record->stage_name, actor->stage_name,
               sizeof(record->stage_name)) == 0 &&
        memcmp(record->spawn_position_bits, actor->spawn_position_bits,
               sizeof(record->spawn_position_bits)) == 0 &&
        // Placed actors have the fixed room-root identity. Runtime enemies
        // instead require the server-issued ordinal and exact parent identity
        // so their durable death record still matches after cache retirement.
        ((actor->runtime_created == 0u &&
          actor->parent_is_root == 1u && actor->parent_actor_id == 0u) ||
         (actor->runtime_created == 1u &&
          record->runtime_spawn_ordinal == actor->runtime_spawn_ordinal &&
          record->parent_actor_id == actor->parent_actor_id &&
          record->parent_is_root == actor->parent_is_root));
}

static bool terminal_enemy_ledger_has_actor(
    const BlueWakeCoopActorSnapshot* actor) {
    for (uint16_t i = 0u; i < g_terminal_enemy_tombstones.count; ++i)
        if (terminal_enemy_record_matches_actor(
                &g_terminal_enemy_tombstones.records[i], actor))
            return true;
    return false;
}

static bool terminal_enemy_ledger_has_canonical_actor(
    const BlueWakeCoopActorSnapshot* actor) {
    for (uint16_t i = 0u; i < g_terminal_enemy_tombstones.count; ++i) {
        const BlueWakeCoopTerminalEnemyTombstone* record =
            &g_terminal_enemy_tombstones.records[i];
        if (record->death_proof_kind == 2u &&
            terminal_enemy_record_matches_actor(record, actor))
            return true;
    }
    return false;
}

static BlueWakeCoopActorSnapshot terminal_enemy_record_actor(
    const BlueWakeCoopTerminalEnemyTombstone* record) {
    BlueWakeCoopActorSnapshot actor = {0};
    actor.actor_id = record->actor_id;
    // Persisted deletion proofs contain stable placement/death data, not a
    // transient publisher revision. Give the reconstructed network snapshot
    // a valid nonzero revision before it is serialized to a joining client.
    actor.revision = 1u;
    actor.profile_name = record->profile_name;
    actor.parameters = record->parameters;
    memcpy(actor.stage_name, record->stage_name, sizeof(actor.stage_name));
    actor.room = record->room;
    actor.active = 0u;
    actor.max_health = record->max_health;
    actor.health = record->health;
    memcpy(actor.spawn_position_bits, record->spawn_position_bits,
           sizeof(actor.spawn_position_bits));
    actor.spawn_angles[2] = record->spawn_angle_z;
    actor.spawn_room = record->spawn_room;
    actor.runtime_created = 0u;
    actor.parent_is_root = 1u;
    actor.state_flags = record->state_flags;
    actor.bokoblin_action = record->bokoblin_action;
    actor.moblin_action = record->moblin_action;
    actor.darknut_action = record->darknut_action;
    actor.bokoblin_death_reaction_state =
        record->bokoblin_death_reaction_state;
    actor.stalfos_death_switch_proof =
        record->stalfos_death_switch_proof;
    actor.stalfos_death_switch_id = record->stalfos_death_switch_id;
    actor.stalfos_death_switch_room = record->stalfos_death_switch_room;
    actor.runtime_created = record->runtime_created;
    actor.runtime_spawn_ordinal = record->runtime_spawn_ordinal;
    actor.parent_actor_id = record->parent_actor_id;
    actor.parent_is_root = record->runtime_created != 0u
        ? record->parent_is_root : 1u;
    return actor;
}

static void restore_terminal_enemy_tombstones_to_scene_caches(
    const BlueWakeCoopTerminalEnemyLedger* ledger) {
    if (ledger == NULL) return;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < ledger->count; ++i) {
            if (cache->actor_count >=
                    BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY)
                return;
            const uint16_t index = cache->actor_count++;
            cache->actors[index] = terminal_enemy_record_actor(
                &ledger->records[i]);
            cache->published_actors[index] = cache->actors[index];
            cache->publisher_kind[index] = kSceneActorPublisherNone;
            cache->tombstone_sequence[index] = 1u;
            cache->tombstone_ack_mask[index] = 0u;
            cache->suspended[index] = 0u;
            cache->revision_generation[index] = 0u;
            cache->observation_sequence[index] = 0u;
            cache->movebox_change_sequence[index] = 0u;
            cache->kamome_state_sequence[index] = 0u;
            cache->enemy_state_sequence[index] = 0u;
        }
    }
}

static void restore_runtime_reward_drops_to_scene_caches(
    const BlueWakeCoopRuntimeRewardLedger* ledger) {
    if (ledger == NULL) return;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < ledger->count; ++i) {
            const BlueWakeCoopActorSnapshot* actor = &ledger->records[i];
            bool present = false;
            for (uint16_t j = 0u; j < cache->actor_count; ++j)
                if (cache->actors[j].actor_id == actor->actor_id) {
                    present = true;
                    break;
                }
            if (present || cache->actor_count >=
                    BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY)
                continue;
            const uint16_t index = cache->actor_count++;
            cache->actors[index] = *actor;
            cache->published_actors[index] = *actor;
            cache->publisher_kind[index] = kSceneActorPublisherNone;
            cache->tombstone_sequence[index] = 0u;
            cache->tombstone_ack_mask[index] = 0u;
            cache->suspended[index] = 0u;
            cache->revision_generation[index] = 0u;
            cache->observation_sequence[index] = 0u;
            cache->movebox_change_sequence[index] = 0u;
            cache->kamome_state_sequence[index] = 0u;
            cache->enemy_state_sequence[index] = 0u;
        }
    }
}
// Actor authority is currently selected per stage/room, not independently
// per actor. Retain the selected source and a fencing epoch for every scene
// so snapshots state that authority explicitly and transfers advance once.
typedef struct SceneActorAuthority {
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int8_t room;
    uint8_t owner_slot;
    uint64_t owner_generation;
    uint32_t epoch;
    bool valid;
} SceneActorAuthority;
#define BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY \
    (BLUEWAKE_COOP_SIMULATOR_SHARDS * BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
static SceneActorAuthority g_scene_actor_authorities[
    BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY];
// Carried pigs are the one placed actor whose transform can be authoritatively
// changed by a non-scene publisher. Keep that handoff separate from the
// scene-wide shard choice so carrying one pig cannot move authority for every
// actor in the room.
typedef struct PigCarryAuthority {
    BlueWakeCoopActorSnapshot actor;
    uint64_t publisher_generation;
    uint32_t ownership_epoch;
    uint32_t publisher_revision;
    uint32_t scene_epoch;
    uint8_t publisher_slot;
    uint8_t owner_slot;
    uint8_t held;
    uint8_t release_pending;
    bool valid;
} PigCarryAuthority;
static PigCarryAuthority g_pig_carry_authorities[
    BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY];
// A placed/runtime prop's scene copy can be stale after a player throws it.
// Keep the last authenticated carrier as that actor's publisher through the
// release so the room source cannot snap it back to its old ground position.
typedef struct ActorCarryAuthority {
    BlueWakeCoopActorSnapshot actor;
    uint64_t publisher_generation;
    uint32_t publisher_revision;
    uint32_t ownership_epoch;
    uint8_t publisher_slot;
    uint8_t publisher_kind;
    uint8_t held;
    uint8_t release_pending;
    bool valid;
} ActorCarryAuthority;
static ActorCarryAuthority g_actor_carry_authorities[
    BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY];
static ActorCarryAuthority* actor_carry_authority_find(uint64_t actor_id);
static uint64_t g_kamome_state_sequence;
static BlueWakeCoopFrame g_shared_frame;
typedef struct PendingPigHitCommand {
    BlueWakeCoopPigHitCommand command;
    uint64_t origin_connection_generation;
    uint8_t pending;
} PendingPigHitCommand;
static PendingPigHitCommand g_pending_pig_hit_commands[
    BLUEWAKE_COOP_SIMULATOR_SHARDS][
        BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY];
// A displaced rider may continue reporting a cached in-boat state for a few
// frames. Suppress that stale claim until their game reports an exit or a
// different boat.
static uint8_t g_player_boat_claim_revoked[BLUEWAKE_COOP_PLAYERS];
// Once a live player connection has supplied its own boarding state, that
// state outranks the corresponding simulator shard's stale local observation.
static bool g_player_boat_claim_from_client[BLUEWAKE_COOP_PLAYERS];

static bool actor_shard_connected(uint8_t shard) {
    return shard < BLUEWAKE_COOP_SIMULATOR_SHARDS &&
        (g_simulators[shard] != INVALID_SOCKET ||
         (g_player_actor_publisher_mask & (uint8_t)(1u << shard)) != 0u);
}

static bool any_actor_shard_connected(void) {
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard)
        if (actor_shard_connected(shard))
            return true;
    return false;
}

// Caller holds g_state_lock. Recompute the single active rider for a boat;
// normally there is none after a jump-off or disconnect.
static void refresh_boat_driver_locked(uint8_t boat_owner_player) {
    if (boat_owner_player == 0u ||
        boat_owner_player > BLUEWAKE_COOP_PLAYERS)
        return;
    const uint8_t boat_slot = (uint8_t)(boat_owner_player - 1u);
    if ((g_shared_frame.connected_player_mask &
         (uint8_t)(1u << boat_slot)) == 0u) {
        g_shared_frame.player_boat_driver[boat_slot] = 0u;
        return;
    }
    g_shared_frame.player_boat_driver[boat_slot] = 0u;
    for (uint8_t rider = 0u; rider < BLUEWAKE_COOP_PLAYERS; ++rider) {
        if ((g_shared_frame.connected_player_mask &
             (uint8_t)(1u << rider)) != 0u &&
            g_shared_frame.player_boat_owner[rider] == boat_owner_player) {
            g_shared_frame.player_boat_driver[boat_slot] =
                (uint8_t)(rider + 1u);
            return;
        }
    }
}

// Caller holds g_state_lock. A boat is a shared, single-rider resource:
// boarding claims it for the new rider, and leaving (owner 0) releases it.
static void set_player_boat_owner_locked(uint8_t slot,
                                         uint8_t boat_owner_player,
                                         const char* source) {
    if (slot >= BLUEWAKE_COOP_PLAYERS ||
        boat_owner_player > BLUEWAKE_COOP_PLAYERS)
        return;
    // The boat owner's simulator can report its locally cached SHIP_RIDE
    // state after a remote player has already claimed that boat. In
    // particular, its first poll can arrive late during startup, before the
    // server has ever seen the owner's local rider state. Do not let that
    // stale self-claim evict the currently assigned remote driver. Once the
    // active rider reports an exit, the owner can claim the boat normally.
    if (g_shared_frame.player_boat_owner[slot] == 0u &&
        boat_owner_player == (uint8_t)(slot + 1u) &&
        g_shared_frame.player_boat_driver[slot] != 0u &&
        g_shared_frame.player_boat_driver[slot] !=
            (uint8_t)(slot + 1u))
        return;
    if (g_player_boat_claim_revoked[slot] != 0u) {
        if (boat_owner_player == g_player_boat_claim_revoked[slot])
            return;
        // Zero is the jump-off release. A different boat report is also a
        // fresh state transition, rather than a stale pre-emption report.
        g_player_boat_claim_revoked[slot] = 0u;
    }
    const uint8_t previous = g_shared_frame.player_boat_owner[slot];
    if (previous == boat_owner_player)
        return;
    printf("[coop-boat-binding] source=%s rider=%u owner=%u previousOwner=%u "
           "previousDriver=%u connected=0x%02X revoked=%u\n",
           source != NULL ? source : "unknown",
           (unsigned)slot + 1u, (unsigned)boat_owner_player,
           (unsigned)previous,
           previous != 0u
               ? (unsigned)g_shared_frame.player_boat_driver[previous - 1u]
               : 0u,
           (unsigned)g_shared_frame.connected_player_mask,
           (unsigned)g_player_boat_claim_revoked[slot]);

    // There is only one active rider/driver per boat. If another player
    // boards it, revoke the prior rider's transient assignment first. The
    // underlying boat actor remains in the shared world and keeps its stable
    // network identity; only the rider relation changes.
    if (boat_owner_player != 0u) {
        for (uint8_t rider = 0u; rider < BLUEWAKE_COOP_PLAYERS; ++rider) {
            if (rider != slot &&
                g_shared_frame.player_boat_owner[rider] == boat_owner_player) {
                g_shared_frame.player_boat_owner[rider] = 0u;
                g_player_boat_claim_revoked[rider] = boat_owner_player;
            }
        }
    }
    g_shared_frame.player_boat_owner[slot] = boat_owner_player;
    if (boat_owner_player != 0u)
        g_shared_frame.player_boat_driver[boat_owner_player - 1u] =
            (uint8_t)(slot + 1u);
    if (previous != 0u && previous != boat_owner_player)
        refresh_boat_driver_locked(previous);
    if (boat_owner_player != 0u)
        printf("[coop-boat-binding] owner=%u driver=%u\n",
               (unsigned)boat_owner_player,
               (unsigned)g_shared_frame.player_boat_driver[
                   boat_owner_player - 1u]);
}

// Caller holds g_state_lock. A boarding relation is invalid as soon as its
// rider or target boat owner leaves or loses the authoritative simulator.
static void clear_boat_bindings_for_departed_player_locked(uint8_t slot) {
    if (slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    const uint8_t departed_player = (uint8_t)(slot + 1u);
    for (uint8_t owner_slot = 0u;
         owner_slot < BLUEWAKE_COOP_PLAYERS; ++owner_slot) {
        if (owner_slot == slot ||
            g_shared_frame.player_boat_driver[owner_slot] == departed_player)
            g_shared_frame.player_boat_driver[owner_slot] = 0u;
    }
    for (uint8_t rider = 0u; rider < BLUEWAKE_COOP_PLAYERS; ++rider) {
        if (rider == slot ||
            g_shared_frame.player_boat_owner[rider] == departed_player) {
            g_shared_frame.player_boat_owner[rider] = 0u;
            g_player_boat_claim_revoked[rider] = 0u;
        }
    }
    for (uint8_t owner_slot = 0u;
         owner_slot < BLUEWAKE_COOP_PLAYERS; ++owner_slot)
        if (owner_slot != slot &&
            g_shared_frame.player_boat_driver[owner_slot] == 0u)
            refresh_boat_driver_locked((uint8_t)(owner_slot + 1u));
}

// Actor execution and VI snapshot publication are not phase-locked. Keep an
// authoritative actor snapshot when it is absent from a poll: omission is not
// proof of despawn, and dropping it would make clients resume duplicate AI.
// Deletion tombstones are retained until each connected game's main loop has
// consumed a snapshot containing the delete. A poll-count grace alone can
// expire before a slow independent client sees it.
static uint64_t g_player_simulator_ack[BLUEWAKE_COOP_PLAYERS];
static uint64_t g_input_event_highest_relayed[BLUEWAKE_COOP_PLAYERS];
static uint64_t g_input_event_acknowledged[BLUEWAKE_COOP_PLAYERS];
static BlueWakeCoopWorldState g_world_state;
#define g_pending_pickup_commits (g_world_state.pending_pickup_commits)
static BlueWakeCoopProgressReducer g_progress_reducer;
static BlueWakeCoopSessionKeyAuth g_key_progress_auth;
// A typed TBOX key receipt may arrive after its progress poll was rejected.
// Permit at most the first post-receipt sample to reconcile that transition.
static bool g_key_reward_catchup_pending[BLUEWAKE_COOP_PLAYERS]
                                         [BLUEWAKE_COOP_PROGRESS_STAGES];

// The one-sample catch-up flag is an in-memory projection of a durable,
// unconsumed key-reward credit. Every path that consumes or retires a credit
// also clears its count, so a server restart can safely reconstruct this
// transient flag from the persisted authorization ledger.
static void rebuild_key_reward_catchup_pending_locked(void) {
    memset(g_key_reward_catchup_pending, 0,
           sizeof(g_key_reward_catchup_pending));
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        for (uint8_t stage = 0u; stage < BLUEWAKE_COOP_PROGRESS_STAGES;
             ++stage)
            g_key_reward_catchup_pending[slot][stage] =
                g_key_progress_auth.reward_counts[slot][stage] != 0u;
}

static bool player_identity_is_zero(const uint8_t identity[16]) {
    uint8_t combined = 0u;
    for (size_t i = 0u; i < 16u; ++i)
        combined |= identity[i];
    return combined == 0u;
}

static bool player_has_pending_key_auth_locked(uint8_t slot) {
    if (slot >= BLUEWAKE_COOP_PLAYERS) return false;
    for (uint8_t stage = 0u; stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage)
        if (g_key_progress_auth.reward_counts[slot][stage] != 0u ||
            g_key_progress_auth.door_spend_counts[slot][stage] != 0u ||
            g_key_reward_catchup_pending[slot][stage])
            return true;
    return false;
}

static void clear_player_key_auth_locked(uint8_t slot) {
    if (slot >= BLUEWAKE_COOP_PLAYERS) return;
    memset(g_key_progress_auth.reward_stage_names[slot], 0,
           sizeof(g_key_progress_auth.reward_stage_names[slot]));
    memset(g_key_progress_auth.reward_counts[slot], 0,
           sizeof(g_key_progress_auth.reward_counts[slot]));
    memset(g_key_progress_auth.reward_after_sequences[slot], 0,
           sizeof(g_key_progress_auth.reward_after_sequences[slot]));
    memset(g_key_progress_auth.reward_after_stage_keys[slot], 0,
           sizeof(g_key_progress_auth.reward_after_stage_keys[slot]));
    memset(g_key_reward_catchup_pending[slot], 0,
           sizeof(g_key_reward_catchup_pending[slot]));
    // A door spend is a durable one-use receipt bound to the stable player
    // identity above. Keep it across transport reconnects; admission rejects
    // a different identity while any such receipt remains pending.
}
static BlueWakeCoopRuntimeBirthAuthority g_runtime_birth_authority;
static BlueWakeCoopRuntimeBirthGrant
    g_pending_runtime_birth_grants[BLUEWAKE_COOP_PLAYERS]
                                   [BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_CAPACITY];
static uint8_t g_pending_runtime_birth_grant_counts[BLUEWAKE_COOP_PLAYERS];
static char g_session_store_path[MAX_PATH];
// Serialize the periodic store worker with the synchronous runtime-birth
// durability barrier. Callers acquire g_state_lock before this lock.
static SRWLOCK g_session_store_lock = SRWLOCK_INIT;
static uint64_t g_connection_generation[BLUEWAKE_COOP_PLAYERS];
static bool g_bomb_txn_persistence_failed;
static bool g_beedle_txn_persistence_failed;
static bool refresh_runtime_reward_ledger_locked(void);

// A shard cache may outlive its publisher connection. Only use records from
// the currently connected publisher and generation for cross-shard authority
// or reconciliation; old player/simulator generations can share numeric IDs.
static bool scene_actor_cache_record_is_current(
    uint8_t shard, uint16_t actor_index) {
    if (!actor_shard_connected(shard) ||
        actor_index >= g_scene_actor_caches[shard].actor_count)
        return false;
    const SceneActorCache* cache = &g_scene_actor_caches[shard];
    const bool simulator = g_simulators[shard] != INVALID_SOCKET;
    const uint8_t publisher_kind = simulator
        ? kSceneActorPublisherSimulator : kSceneActorPublisherPlayer;
    const uint64_t generation = simulator
        ? g_simulator_connection_generation[shard]
        : g_connection_generation[shard];
    return cache->suspended[actor_index] == 0u &&
        cache->publisher_kind[actor_index] == publisher_kind &&
        cache->revision_generation[actor_index] == generation;
}

static bool scene_actor_cache_record_is_durable_tombstone(
    const SceneActorCache* cache, uint16_t actor_index) {
    return cache != NULL && actor_index < cache->actor_count &&
        cache->publisher_kind[actor_index] == kSceneActorPublisherNone &&
        cache->tombstone_sequence[actor_index] != 0u &&
        cache->suspended[actor_index] == 0u &&
        cache->actors[actor_index].active == 0u;
}

static bool server_session_store_path(unsigned port) {
    g_session_store_path[0] = '\0';
    const char* override_path = getenv("BLUEWAKE_COOP_STATE_FILE");
    if (override_path != NULL && override_path[0] != '\0') {
        const size_t n = strlen(override_path);
        if (n >= sizeof(g_session_store_path)) return false;
        memcpy(g_session_store_path, override_path, n + 1u);
        return true;
    }
    char appdata[MAX_PATH];
    const DWORD n = GetEnvironmentVariableA("APPDATA", appdata,
                                             (DWORD)sizeof(appdata));
    if (n == 0u || n >= sizeof(appdata)) return false;
    const int written = snprintf(g_session_store_path,
        sizeof(g_session_store_path), "%s\\BlueWake\\Coop\\server-state-%u.bin",
        appdata, port);
    if (written < 0 || (size_t)written >= sizeof(g_session_store_path))
        return false;
    char directory[MAX_PATH];
    const int directory_len = snprintf(directory, sizeof(directory),
        "%s\\BlueWake\\Coop", appdata);
    if (directory_len < 0 || (size_t)directory_len >= sizeof(directory))
        return false;
    char parent[MAX_PATH];
    const int parent_len = snprintf(parent, sizeof(parent), "%s\\BlueWake", appdata);
    if (parent_len < 0 || (size_t)parent_len >= sizeof(parent)) return false;
    if (!CreateDirectoryA(parent, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    if (!CreateDirectoryA(directory, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    return true;
}

typedef struct ServerSessionStoreRestore {
    BlueWakeCoopProgressReducer reducer;
    BlueWakeCoopWorldState world;
    BlueWakeCoopSessionKeyAuth key_auth;
    BlueWakeCoopRuntimeIdentityLedger identities;
    BlueWakeCoopTerminalEnemyLedger enemy_tombstones;
    BlueWakeCoopRuntimeRewardLedger runtime_rewards;
} ServerSessionStoreRestore;

static void restore_terminal_enemy_tombstones_to_scene_caches(
    const BlueWakeCoopTerminalEnemyLedger* ledger);
static void restore_runtime_reward_drops_to_scene_caches(
    const BlueWakeCoopRuntimeRewardLedger* ledger);

// Return 1 when restored, 0 when no previous store exists, and -1 when an
// existing store cannot be safely read. Never turn corruption or an I/O error
// into an apparently fresh campaign that will overwrite player progress.
static int server_session_store_load(void) {
    HANDLE file = CreateFileA(g_session_store_path, GENERIC_READ,
        FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            return 0;
        printf("Could not open existing shared-state file (%lu); refusing to start a fresh session.\n",
               (unsigned long)error);
        return -1;
    }
    LARGE_INTEGER length;
    if (!GetFileSizeEx(file, &length) || length.QuadPart < 0 ||
        (uint64_t)length.QuadPart > bluewake_coop_session_store_max_size()) {
        CloseHandle(file);
        printf("Shared-state file has an invalid size; refusing to start a fresh session.\n");
        return -1;
    }
    const DWORD size = (DWORD)length.QuadPart;
    uint8_t* bytes = malloc(size == 0u ? 1u : size);
    if (bytes == NULL) {
        CloseHandle(file);
        printf("Could not allocate memory to read shared state; refusing to start a fresh session.\n");
        return -1;
    }
    DWORD received = 0u;
    const bool read_ok = ReadFile(file, bytes, size, &received, NULL) &&
                         received == size;
    CloseHandle(file);
    ServerSessionStoreRestore* restore = malloc(sizeof(*restore));
    if (restore == NULL) {
        free(bytes);
        printf("Could not allocate memory to restore shared state; refusing to start a fresh session.\n");
        return -1;
    }
    const bool decoded = read_ok &&
        bluewake_coop_session_store_decode_with_runtime_rewards(
            bytes, size, &restore->reducer, &restore->world,
            &restore->key_auth, &restore->identities,
            &restore->enemy_tombstones, &restore->runtime_rewards);
    free(bytes);
    const bool valid = decoded &&
        bluewake_coop_runtime_birth_authority_init(
            &g_runtime_birth_authority, &restore->identities);
    if (!valid) {
        free(restore);
        printf("Shared-state file failed validation or could not be read; refusing to start a fresh session. Preserve the file and inspect the server log.\n");
        return -1;
    }
    g_progress_reducer = restore->reducer;
    g_world_state = restore->world;
    g_key_progress_auth = restore->key_auth;
    rebuild_key_reward_catchup_pending_locked();
    g_terminal_enemy_tombstones = restore->enemy_tombstones;
    g_runtime_reward_drops = restore->runtime_rewards;
    (void)refresh_runtime_reward_ledger_locked();
    restore_terminal_enemy_tombstones_to_scene_caches(
        &g_terminal_enemy_tombstones);
    restore_runtime_reward_drops_to_scene_caches(&g_runtime_reward_drops);
    // Keep source epochs monotonic across server restarts. Pending reward
    // receipts retain their old progress-sequence baselines, so every
    // reconnect must receive a strictly newer generation.
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        g_connection_generation[slot] =
            restore->world.connection_generation[slot];
    uint32_t reward_credit_count = 0u;
    uint32_t door_spend_count = 0u;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        for (uint8_t stage = 0u; stage < BLUEWAKE_COOP_PROGRESS_STAGES;
             ++stage) {
            reward_credit_count += g_key_progress_auth.reward_counts[slot][stage];
            door_spend_count += g_key_progress_auth.door_spend_counts[slot][stage];
        }
    }
    printf("Restored shared progress, %u persistent world records, and "
           "%u runtime actor identities; key authorization "
           "reward-credits=%u door-spend=%u.\n",
           (unsigned)g_world_state.object_count,
           (unsigned)g_runtime_birth_authority.identities.count,
           (unsigned)reward_credit_count, (unsigned)door_spend_count);
    free(restore);
    return 1;
}

static bool server_session_store_write(const uint8_t* bytes, size_t size) {
    char temporary[MAX_PATH];
    const int n = snprintf(temporary, sizeof(temporary), "%s.tmp",
                           g_session_store_path);
    if (n < 0 || (size_t)n >= sizeof(temporary)) return false;
    HANDLE file = CreateFileA(temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0u;
    const bool ok = WriteFile(file, bytes, (DWORD)size, &written, NULL) &&
        written == size && FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok) { DeleteFileA(temporary); return false; }
    if (!MoveFileExA(temporary, g_session_store_path,
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(temporary);
        return false;
    }
    return true;
}

// Caller holds g_state_lock exclusively. A runtime birth ID must be durable
// before its accepted grant is included in a simulator reply; otherwise a
// crash in the one-second background-store window can make that ID reusable.
static const char* server_session_store_encode_error_name(
    BlueWakeCoopSessionStoreEncodeError error);

static bool server_session_store_flush_runtime_births_locked(void) {
    if (g_session_store_path[0] == '\0') return false;
    AcquireSRWLockExclusive(&g_session_store_lock);
    uint8_t* bytes = malloc(BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES);
    if (bytes == NULL) {
        ReleaseSRWLockExclusive(&g_session_store_lock);
        return false;
    }
    BlueWakeCoopRuntimeIdentityLedger identities;
    const bool exported =
        bluewake_coop_runtime_birth_authority_export_ledger(
            &g_runtime_birth_authority, &identities);
    if (!exported) {
        free(bytes);
        ReleaseSRWLockExclusive(&g_session_store_lock);
        printf("Could not export runtime identities for immediate shared-state save.\n");
        return false;
    }
    refresh_runtime_reward_ledger_locked();
    const size_t size = bluewake_coop_session_store_encode_with_runtime_rewards(
        &g_progress_reducer, &g_world_state, &g_key_progress_auth,
        &identities, &g_terminal_enemy_tombstones, &g_runtime_reward_drops, bytes,
        BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES);
    if (size == 0u) {
        const BlueWakeCoopSessionStoreEncodeError error =
            bluewake_coop_session_store_validate(
                &g_progress_reducer, &g_world_state, &g_key_progress_auth,
                &identities);
        free(bytes);
        ReleaseSRWLockExclusive(&g_session_store_lock);
        printf("Could not encode immediate shared-state save (%s; terminal enemies=%u).\n",
               server_session_store_encode_error_name(error),
               (unsigned)g_terminal_enemy_tombstones.count);
        return false;
    }
    const bool written = server_session_store_write(bytes, size);
    if (!written)
        printf("Could not write immediate shared-state save (%zu bytes).\n",
               size);
    free(bytes);
    ReleaseSRWLockExclusive(&g_session_store_lock);
    return written;
}

static bool terminal_enemy_records_same_identity(
    const BlueWakeCoopTerminalEnemyTombstone* first,
    const BlueWakeCoopTerminalEnemyTombstone* second) {
    return first->actor_id == second->actor_id &&
        first->profile_name == second->profile_name &&
        first->room == second->room && first->spawn_room == second->spawn_room &&
        first->parameters == second->parameters &&
        first->runtime_created == second->runtime_created &&
        first->runtime_spawn_ordinal == second->runtime_spawn_ordinal &&
        first->parent_actor_id == second->parent_actor_id &&
        first->parent_is_root == second->parent_is_root &&
        first->spawn_angle_z == second->spawn_angle_z &&
        memcmp(first->stage_name, second->stage_name,
               sizeof(first->stage_name)) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0;
}

static BlueWakeCoopTerminalEnemyTombstone terminal_enemy_record_from_proof(
    const BlueWakeCoopActorSnapshot* proof, bool canonical_zero_health) {
    BlueWakeCoopTerminalEnemyTombstone record = {0};
    record.actor_id = proof->actor_id;
    record.parameters = proof->parameters;
    memcpy(record.stage_name, proof->stage_name, sizeof(record.stage_name));
    memcpy(record.spawn_position_bits, proof->spawn_position_bits,
           sizeof(record.spawn_position_bits));
    record.spawn_angle_z = proof->spawn_angles[2];
    record.room = proof->room;
    record.spawn_room = proof->spawn_room;
    record.profile_name = proof->profile_name;
    if (proof->runtime_created != 0u) {
        record.runtime_created = proof->runtime_created;
        record.runtime_spawn_ordinal = proof->runtime_spawn_ordinal;
        record.parent_actor_id = proof->parent_actor_id;
        record.parent_is_root = proof->parent_is_root;
    }
    record.max_health = proof->max_health;
    record.health = proof->health;
    if (!canonical_zero_health) {
        record.state_flags = proof->state_flags;
        record.bokoblin_action = proof->bokoblin_action;
        record.moblin_action = proof->moblin_action;
        record.darknut_action = proof->darknut_action;
        record.bokoblin_death_reaction_state =
            proof->bokoblin_death_reaction_state;
        record.stalfos_death_switch_proof =
            proof->stalfos_death_switch_proof;
        record.stalfos_death_switch_id = proof->stalfos_death_switch_id;
        record.stalfos_death_switch_room = proof->stalfos_death_switch_room;
    }
    record.death_proof_kind = canonical_zero_health ? 2u : 1u;
    return record;
}

// The caller holds g_state_lock exclusively. Persist a confirmed placed-enemy
// deletion before allowing its tombstone to enter a reply frame. Project the
// save switch only when the production stage table has audited it as safe;
// otherwise keep the durable session tombstone authoritative without changing
// an ambiguous save bit. On I/O failure, roll back the tombstone and any
// switch projection.
static bool server_commit_terminal_enemy_death_locked(
    const BlueWakeCoopActorSnapshot* proof, bool canonical_zero_health) {
    const bool runtime_enemy = proof != NULL &&
        proof->runtime_created == 1u &&
        (proof->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE ||
         proof->profile_name == BLUEWAKE_COOP_KEESE_PROFILE ||
         proof->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE ||
         proof->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE) &&
        canonical_zero_health &&
        runtime_shared_enemy_identity_is_canonical(proof);
    if (proof == NULL || proof->actor_id == 0u ||
        (proof->runtime_created != 0u && !runtime_enemy) ||
        (proof->runtime_created == 0u &&
         (proof->parent_is_root != 1u || proof->parent_actor_id != 0u)))
        return false;
    const BlueWakeCoopTerminalEnemyTombstone record =
        terminal_enemy_record_from_proof(proof, canonical_zero_health);
    uint16_t upgrade_index = UINT16_MAX;
    for (uint16_t i = 0u; i < g_terminal_enemy_tombstones.count; ++i) {
        if (terminal_enemy_records_same_identity(
                &g_terminal_enemy_tombstones.records[i], &record)) {
            if (g_terminal_enemy_tombstones.records[i].death_proof_kind != 2u ||
                canonical_zero_health)
                return true;
            // A zero-HP observation can safely make the enemy disappear, but
            // it lacks the retail terminal action needed to project its save
            // switch. Upgrade that durable record if the real death proof
            // arrives on a later snapshot.
            upgrade_index = i;
            break;
        }
    }
    if (upgrade_index == UINT16_MAX &&
        g_terminal_enemy_tombstones.count >=
            BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY)
        return false;

    const BlueWakeCoopProgressReducer previous_progress = g_progress_reducer;
    const uint16_t previous_count = g_terminal_enemy_tombstones.count;
    BlueWakeCoopTerminalEnemyTombstone previous_record = {0};
    if (upgrade_index != UINT16_MAX)
        previous_record = g_terminal_enemy_tombstones.records[upgrade_index];
    uint8_t death_switch = 0u;
    uint8_t death_room = (uint8_t)proof->room;
    if (canonical_zero_health) {
        // This proof is only the source shard's cached health reaching zero.
        // It authorizes a session tombstone, never a guessed save bit.
        death_switch = 0u;
        death_room = (uint8_t)proof->room;
    } else if (runtime_enemy) {
        // Runtime enemies have no placed save switch. Their death is persisted
        // only as a stable-identity session tombstone.
        death_switch = 0u;
        death_room = (uint8_t)proof->room;
    } else if (proof->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE) {
        death_switch = proof->stalfos_death_switch_id;
        death_room = proof->stalfos_death_switch_room;
    } else if (!bluewake_coop_enemy_death_switch(
            proof->profile_name, proof->health, proof->state_flags,
            proof->bokoblin_action, proof->moblin_action,
            proof->darknut_action, proof->spawn_angles[2], &death_switch)) {
        return false;
    }
    const bool switch_projected = !runtime_enemy && !canonical_zero_health &&
        bluewake_coop_progress_reducer_project_latching_switch(
            &g_progress_reducer, proof->stage_name, death_switch,
            death_room);
    if (!switch_projected && !canonical_zero_health && !runtime_enemy) {
        // A terminal actor proof is enough to remove this enemy from the
        // shared session. An unaudited switch is not enough to mutate a save.
        g_progress_reducer = previous_progress;
        printf("Persisting terminal enemy %016llX as a session tombstone; "
               "switch %u in %.8s room %u is not save-allowlisted.\n",
               (unsigned long long)proof->actor_id,
               (unsigned)death_switch, (const char*)proof->stage_name,
               (unsigned)death_room);
    }
    const uint16_t record_index = upgrade_index != UINT16_MAX
        ? upgrade_index : previous_count;
    g_terminal_enemy_tombstones.records[record_index] = record;
    if (upgrade_index == UINT16_MAX)
        g_terminal_enemy_tombstones.count = (uint16_t)(previous_count + 1u);
    if (!server_session_store_flush_runtime_births_locked()) {
        printf("Could not persist terminal enemy death %016llX.\n",
               (unsigned long long)proof->actor_id);
        if (upgrade_index != UINT16_MAX)
            g_terminal_enemy_tombstones.records[upgrade_index] = previous_record;
        else {
            memset(&g_terminal_enemy_tombstones.records[previous_count], 0,
                   sizeof(g_terminal_enemy_tombstones.records[previous_count]));
            g_terminal_enemy_tombstones.count = previous_count;
        }
        g_progress_reducer = previous_progress;
        return false;
    }
    return true;
}

static const char* server_session_store_encode_error_name(
    BlueWakeCoopSessionStoreEncodeError error) {
    switch (error) {
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_OK: return "none";
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_ARGUMENT: return "arguments";
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_KEY_AUTH: return "key-auth";
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_IDENTITIES: return "identities";
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_TOO_MANY_SWITCH_STAGES: return "switch-stage-count";
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_TOO_MANY_WORLD_OBJECTS: return "world-object-count";
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_PIG_FEED: return "pig-feed-ledger";
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_WORLD_RECEIPT: return "world-receipt";
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_DUPLICATE_WORLD_OBJECT: return "duplicate-world-object";
    case BLUEWAKE_COOP_SESSION_STORE_ENCODE_DUPLICATE_SWITCH_STAGE: return "duplicate-switch-stage";
    default: return "unknown";
    }
}

static DWORD WINAPI server_session_store_worker(void* unused) {
    (void)unused;
    typedef struct SessionStoreWorkerSnapshot {
        BlueWakeCoopProgressReducer reducer;
        BlueWakeCoopWorldState world;
        BlueWakeCoopSessionKeyAuth key_auth;
        BlueWakeCoopRuntimeIdentityLedger identities;
        BlueWakeCoopTerminalEnemyLedger enemy_tombstones;
        BlueWakeCoopRuntimeRewardLedger runtime_rewards;
    } SessionStoreWorkerSnapshot;
    uint8_t* previous = malloc(BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES);
    SessionStoreWorkerSnapshot* snapshot =
        malloc(sizeof(*snapshot));
    size_t previous_size = 0u;
    bool have_previous = false;
    uint8_t* bytes = malloc(BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES);
    if (previous == NULL || snapshot == NULL || bytes == NULL) {
        free(previous);
        free(snapshot);
        free(bytes);
        printf("Could not allocate shared-state worker buffers; session persistence is disabled.\n");
        return 1u;
    }
    for (;;) {
        Sleep(1000u);
        AcquireSRWLockExclusive(&g_state_lock);
        AcquireSRWLockExclusive(&g_session_store_lock);
        refresh_runtime_reward_ledger_locked();
        snapshot->reducer = g_progress_reducer;
        snapshot->world = g_world_state;
        snapshot->key_auth = g_key_progress_auth;
        snapshot->enemy_tombstones = g_terminal_enemy_tombstones;
        snapshot->runtime_rewards = g_runtime_reward_drops;
        const bool identities_valid =
            bluewake_coop_runtime_birth_authority_export_ledger(
                &g_runtime_birth_authority, &snapshot->identities);
        ReleaseSRWLockExclusive(&g_state_lock);
        if (!identities_valid) {
            printf("Could not export runtime identities; will retry.\n");
            ReleaseSRWLockExclusive(&g_session_store_lock);
            continue;
        }
        const size_t size =
            bluewake_coop_session_store_encode_with_runtime_rewards(
            &snapshot->reducer, &snapshot->world, &snapshot->key_auth,
            &snapshot->identities, &snapshot->enemy_tombstones,
            &snapshot->runtime_rewards, bytes,
            BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES);
        if (size == 0u) {
            const BlueWakeCoopSessionStoreEncodeError error =
                bluewake_coop_session_store_validate(
                    &snapshot->reducer, &snapshot->world,
                    &snapshot->key_auth, &snapshot->identities);
            printf("Could not encode shared state (%s); will retry.\n",
                   server_session_store_encode_error_name(error));
            ReleaseSRWLockExclusive(&g_session_store_lock);
            continue;
        }
        if (have_previous && size == previous_size &&
            memcmp(bytes, previous, size) == 0) {
            ReleaseSRWLockExclusive(&g_session_store_lock);
            continue;
        }
        if (!server_session_store_write(bytes, size)) {
            printf("Could not save shared state; will retry.\n");
            ReleaseSRWLockExclusive(&g_session_store_lock);
            continue;
        }
        memcpy(previous, bytes, size);
        previous_size = size;
        have_previous = true;
        ReleaseSRWLockExclusive(&g_session_store_lock);
    }
}
// Keep the latest authenticated per-player sample as a reservation baseline.
// The canonical OR-merged state cannot establish that this particular player
// acquired a first-time bottle item.
static BlueWakeCoopProgress g_player_last_progress[BLUEWAKE_COOP_PLAYERS];
static uint8_t g_player_last_progress_seen_mask;
// Small-key item rewards are the only authority that permits a positive
// client key-count delta. Keep each one-shot credit tied to the simulator-
// verified stage name; a credit from one dungeon must not fund another.
enum { kWindWakerSmallKeyItem = 0x15u };
// Player/simulator workers assemble multiple maximum-sized protocol frames
// on their stack. The Windows executable's default 1 MiB stack is too small
// for that bounded worst case, causing an unhandled stack overflow on the
// first snapshot and a silent TCP reset. Reserve a larger stack per peer.
enum { kPeerWorkerStackBytes = 4u * 1024u * 1024u };

static void grant_small_key_reward_locked(
    uint8_t slot, uint8_t stage_slot,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint64_t before_sequence, uint8_t before_stage_keys,
    uint64_t after_sequence, uint8_t after_stage_keys) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || stage_name == NULL ||
        stage_slot >= BLUEWAKE_COOP_PROGRESS_STAGES ||
        !bluewake_coop_stage_name_valid(stage_name) || after_sequence == 0u ||
        after_sequence <= before_sequence || before_stage_keys == UINT8_MAX ||
        after_stage_keys != (uint8_t)(before_stage_keys + 1u))
        return;
    uint8_t* credit_stage =
        g_key_progress_auth.reward_stage_names[slot][stage_slot];
    uint16_t* count = &g_key_progress_auth.reward_counts[slot][stage_slot];
    static const uint8_t empty_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
    if (memcmp(credit_stage, empty_stage, sizeof(empty_stage)) != 0 &&
        memcmp(credit_stage, stage_name, BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return;
    memcpy(credit_stage, stage_name, BLUEWAKE_COOP_STAGE_NAME_SIZE);
    if (*count != 0u) {
        if (*count == UINT16_MAX ||
            before_sequence !=
                g_key_progress_auth.reward_after_sequences[slot][stage_slot] ||
            before_stage_keys !=
                g_key_progress_auth.reward_after_stage_keys[slot][stage_slot])
            return;
        ++*count;
    } else {
        *count = 1u;
    }
    g_key_progress_auth.reward_after_sequences[slot][stage_slot] =
        after_sequence;
    g_key_progress_auth.reward_after_stage_keys[slot][stage_slot] =
        after_stage_keys;
    g_key_reward_catchup_pending[slot][stage_slot] = true;
}

static void clear_small_key_reward_credit_locked(uint8_t slot, uint8_t index) {
    if (slot >= BLUEWAKE_COOP_PLAYERS ||
        index >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return;
    g_key_progress_auth.reward_counts[slot][index] = 0u;
    g_key_progress_auth.reward_after_sequences[slot][index] = 0u;
    g_key_progress_auth.reward_after_stage_keys[slot][index] = 0u;
    g_key_reward_catchup_pending[slot][index] = false;
    if (g_key_progress_auth.door_spend_counts[slot][index] == 0u)
        memset(g_key_progress_auth.reward_stage_names[slot][index], 0,
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
}

static void clear_small_key_door_spend_credit_locked(
    uint8_t slot, uint8_t index) {
    if (slot >= BLUEWAKE_COOP_PLAYERS ||
        index >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return;
    g_key_progress_auth.door_spend_counts[slot][index] = 0u;
    if (g_key_progress_auth.reward_counts[slot][index] == 0u)
        memset(g_key_progress_auth.reward_stage_names[slot][index], 0,
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
}

static void grant_door_key_spend_locked(
    uint8_t slot, uint32_t value,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE]) {
    const uint8_t stage = BLUEWAKE_COOP_DOOR_KEY_STAGE(value);
    if (slot >= BLUEWAKE_COOP_PLAYERS || stage_name == NULL ||
        !bluewake_coop_stage_name_valid(stage_name) ||
        stage >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return;
    uint8_t* name = g_key_progress_auth.reward_stage_names[slot][stage];
    static const uint8_t empty_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
    if (memcmp(name, empty_stage, sizeof(empty_stage)) == 0)
        memcpy(name, stage_name, BLUEWAKE_COOP_STAGE_NAME_SIZE);
    else if (memcmp(name, stage_name, BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return;
    uint8_t* credits = &g_key_progress_auth.door_spend_counts[slot][stage];
    if (*credits != UINT8_MAX)
        ++*credits;
}

typedef BlueWakeCoopPendingPickupCommit PendingPickupProgressCommit;

typedef struct RupeePickupBaseline {
    uint64_t entity_id;
    uint64_t progress_sequence;
    uint16_t rupees;
    uint16_t wallet_cap;
    uint8_t owner_slot;
    uint8_t item_id;
    int8_t room;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    bool active;
    bool award_receipt_seen;
    bool post_award_sample_seen;
} RupeePickupBaseline;

typedef struct ResourcePickupBaseline {
    uint64_t entity_id;
    uint64_t progress_sequence;
    uint8_t resource_value;
    uint8_t capacity;
    uint8_t owner_slot;
    uint8_t item_id;
    uint8_t resource_index;
    int8_t room;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    bool active;
    bool award_receipt_seen;
    bool post_award_sample_seen;
} ResourcePickupBaseline;

typedef struct HeartPickupBaseline {
    uint64_t entity_id;
    uint64_t progress_sequence;
    uint16_t maximum_health;
    uint8_t owner_slot;
    uint8_t item_id;
    int8_t room;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    bool active;
} HeartPickupBaseline;

// Keep reward baselines out of BlueWakeCoopWorldObject: that type is also
// embedded in large frame/snapshot arrays, and increasing it can exhaust the
// Windows test/client stack at the world-store capacity boundary.
static RupeePickupBaseline
    g_rupee_pickup_baselines[BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS];
static ResourcePickupBaseline
    g_resource_pickup_baselines[BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS];
static HeartPickupBaseline
    g_heart_pickup_baselines[BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS];

static void rupee_pickup_baseline_record_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    uint16_t reward_amount = 0u;
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL ||
        event->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
        !bluewake_coop_world_rupee_pickup_amount(
            (uint8_t)event->value, &reward_amount) ||
        (g_player_last_progress_seen_mask &
         (uint8_t)(1u << owner_slot)) == 0u)
        return;
    const BlueWakeCoopProgress* progress =
        &g_player_last_progress[owner_slot];
    const uint64_t sequence = progress->inventory_key_sequence[owner_slot];
    if (progress->ready != 1u || sequence == 0u)
        return;
    const uint8_t wallet = progress->capacities[0] > 2u
        ? 2u : progress->capacities[0];
    const uint16_t wallet_cap = wallet == 0u ? 200u
        : wallet == 1u ? 1000u : 5000u;
    int free_index = -1;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        RupeePickupBaseline* baseline = &g_rupee_pickup_baselines[i];
        if (!baseline->active) {
            if (free_index < 0)
                free_index = (int)i;
            continue;
        }
        if (baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            free_index = (int)i;
            break;
        }
    }
    if (free_index < 0)
        return;
    RupeePickupBaseline* baseline = &g_rupee_pickup_baselines[free_index];
    memset(baseline, 0, sizeof(*baseline));
    baseline->active = true;
    baseline->owner_slot = owner_slot;
    baseline->item_id = (uint8_t)event->value;
    baseline->entity_id = event->entity_id;
    baseline->room = event->room;
    baseline->rupees = progress->rupees;
    baseline->wallet_cap = wallet_cap;
    baseline->progress_sequence = sequence;
    memcpy(baseline->stage_name, event->stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
}

static const RupeePickupBaseline* rupee_pickup_baseline_find_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL)
        return NULL;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const RupeePickupBaseline* baseline = &g_rupee_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return baseline;
    }
    return NULL;
}

static void rupee_pickup_baseline_consume_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL)
        return;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        RupeePickupBaseline* baseline = &g_rupee_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            memset(baseline, 0, sizeof(*baseline));
            return;
        }
    }
}

static void rupee_pickup_baseline_release_player_locked(
    uint8_t owner_slot) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        RupeePickupBaseline* baseline = &g_rupee_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot)
            memset(baseline, 0, sizeof(*baseline));
    }
}

static uint16_t rupee_wallet_cap_from_progress(
    const BlueWakeCoopProgress* progress) {
    const uint8_t wallet = progress->capacities[0] > 2u
        ? 2u : progress->capacities[0];
    return wallet == 0u ? 200u : wallet == 1u ? 1000u : 5000u;
}

static void rupee_pickup_baselines_refresh_locked(
    uint8_t owner_slot, const BlueWakeCoopProgress* progress) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || progress == NULL ||
        progress->ready != 1u)
        return;
    const uint64_t sequence = progress->inventory_key_sequence[owner_slot];
    const uint16_t cap = rupee_wallet_cap_from_progress(progress);
    if (progress->rupees > cap)
        return;
    // A save-progress sample may reach the relay before the pickup claim and
    // typed award receipt. If its rupee delta exactly matches one reserved
    // pickup, retain that reservation's pre-award baseline. Assign the sample
    // to at most one reservation (oldest first), so duplicate same-value
    // pickups cannot all spend the same authenticated progress transition.
    int award_sample_index = -1;
    uint64_t oldest_baseline_sequence = UINT64_MAX;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const RupeePickupBaseline* baseline = &g_rupee_pickup_baselines[i];
        if (!baseline->active || baseline->owner_slot != owner_slot ||
            baseline->award_receipt_seen || baseline->post_award_sample_seen ||
            sequence <= baseline->progress_sequence)
            continue;
        uint16_t reward_amount = 0u;
        if (!bluewake_coop_world_rupee_pickup_amount(
                baseline->item_id, &reward_amount))
            continue;
        uint32_t expected = (uint32_t)baseline->rupees + reward_amount;
        if (expected > baseline->wallet_cap)
            expected = baseline->wallet_cap;
        if (progress->rupees == expected &&
            baseline->progress_sequence < oldest_baseline_sequence) {
            award_sample_index = (int)i;
            oldest_baseline_sequence = baseline->progress_sequence;
        }
    }
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        RupeePickupBaseline* baseline = &g_rupee_pickup_baselines[i];
        if (!baseline->active || baseline->owner_slot != owner_slot ||
            baseline->award_receipt_seen || baseline->post_award_sample_seen ||
            sequence <= baseline->progress_sequence)
            continue;
        if ((int)i == award_sample_index) {
            baseline->post_award_sample_seen = true;
            continue;
        }
        baseline->rupees = progress->rupees;
        baseline->wallet_cap = cap;
        baseline->progress_sequence = sequence;
    }
}

static const uint8_t kResourceCapacityIndices[3] = {2u, 3u, 1u};

static void resource_pickup_baseline_record_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    uint8_t resource_index = UINT8_MAX;
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL ||
        event->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
        !bluewake_coop_world_resource_pickup_amount(
            (uint8_t)event->value, &resource_index, NULL) ||
        (g_player_last_progress_seen_mask &
         (uint8_t)(1u << owner_slot)) == 0u)
        return;
    const BlueWakeCoopProgress* progress =
        &g_player_last_progress[owner_slot];
    const uint64_t sequence = progress->inventory_key_sequence[owner_slot];
    if (progress->ready != 1u || sequence == 0u ||
        resource_index >= 3u ||
        progress->capacities[kResourceCapacityIndices[resource_index]] == 0u ||
        progress->resources[resource_index] >
            progress->capacities[kResourceCapacityIndices[resource_index]])
        return;
    int free_index = -1;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        ResourcePickupBaseline* baseline = &g_resource_pickup_baselines[i];
        if (!baseline->active) {
            if (free_index < 0)
                free_index = (int)i;
            continue;
        }
        if (baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            free_index = (int)i;
            break;
        }
    }
    if (free_index < 0)
        return;
    ResourcePickupBaseline* baseline =
        &g_resource_pickup_baselines[free_index];
    memset(baseline, 0, sizeof(*baseline));
    baseline->active = true;
    baseline->owner_slot = owner_slot;
    baseline->item_id = (uint8_t)event->value;
    baseline->entity_id = event->entity_id;
    baseline->room = event->room;
    baseline->resource_index = resource_index;
    baseline->resource_value = progress->resources[resource_index];
    baseline->capacity =
        progress->capacities[kResourceCapacityIndices[resource_index]];
    baseline->progress_sequence = sequence;
    memcpy(baseline->stage_name, event->stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
}

static const ResourcePickupBaseline* resource_pickup_baseline_find_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL)
        return NULL;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const ResourcePickupBaseline* baseline =
            &g_resource_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return baseline;
    }
    return NULL;
}

static void resource_pickup_baseline_consume_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL)
        return;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        ResourcePickupBaseline* baseline = &g_resource_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            memset(baseline, 0, sizeof(*baseline));
            return;
        }
    }
}

static void resource_pickup_baseline_release_player_locked(uint8_t owner_slot) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        ResourcePickupBaseline* baseline = &g_resource_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot)
            memset(baseline, 0, sizeof(*baseline));
    }
}

static bool heart_pickup_item(uint8_t item_id) {
    return bluewake_coop_world_heart_pickup_item_supported(item_id);
}

static void heart_pickup_baseline_record_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL ||
        event->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
        !heart_pickup_item((uint8_t)event->value) ||
        (g_player_last_progress_seen_mask &
         (uint8_t)(1u << owner_slot)) == 0u)
        return;
    const BlueWakeCoopProgress* progress =
        &g_player_last_progress[owner_slot];
    const uint64_t sequence = progress->inventory_key_sequence[owner_slot];
    if (progress->ready != 1u || sequence == 0u)
        return;
    int free_index = -1;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        HeartPickupBaseline* baseline = &g_heart_pickup_baselines[i];
        if (!baseline->active) {
            if (free_index < 0)
                free_index = (int)i;
            continue;
        }
        if (baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            free_index = (int)i;
            break;
        }
    }
    if (free_index < 0)
        return;
    HeartPickupBaseline* baseline = &g_heart_pickup_baselines[free_index];
    memset(baseline, 0, sizeof(*baseline));
    baseline->active = true;
    baseline->owner_slot = owner_slot;
    baseline->item_id = (uint8_t)event->value;
    baseline->entity_id = event->entity_id;
    baseline->room = event->room;
    baseline->maximum_health = progress->maximum_health;
    baseline->progress_sequence = sequence;
    memcpy(baseline->stage_name, event->stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
}

static const HeartPickupBaseline* heart_pickup_baseline_find_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL)
        return NULL;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const HeartPickupBaseline* baseline = &g_heart_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return baseline;
    }
    return NULL;
}

static void heart_pickup_baseline_consume_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL)
        return;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        HeartPickupBaseline* baseline = &g_heart_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            memset(baseline, 0, sizeof(*baseline));
            return;
        }
    }
}

static void heart_pickup_baseline_release_player_locked(uint8_t owner_slot) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        HeartPickupBaseline* baseline = &g_heart_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot)
            memset(baseline, 0, sizeof(*baseline));
    }
}

// Keep the baseline adjacent to the actual award, rather than the earlier
// reservation. A player can spend arrows/bombs or magic while the server
// reservation is in flight. The award receipt freezes the latest sample so
// the post-award sample can be compared against it.
static void resource_pickup_baselines_refresh_locked(
    uint8_t owner_slot, const BlueWakeCoopProgress* progress) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || progress == NULL ||
        progress->ready != 1u)
        return;
    const uint64_t sequence = progress->inventory_key_sequence[owner_slot];
    int award_sample_index[BLUEWAKE_COOP_PROGRESS_RESOURCES];
    uint64_t oldest_baseline_sequence[
        BLUEWAKE_COOP_PROGRESS_RESOURCES];
    for (uint8_t i = 0u; i < BLUEWAKE_COOP_PROGRESS_RESOURCES; ++i) {
        award_sample_index[i] = -1;
        oldest_baseline_sequence[i] = UINT64_MAX;
    }
    // The retail game can publish the awarded resource before its pickup
    // receipt reaches the relay. Preserve the pre-award baseline for one
    // exact capped +amount sample per resource kind, just as the rupee path
    // does. Other reservations refresh from this sample so one balance delta
    // cannot authenticate multiple same-resource pickups.
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const ResourcePickupBaseline* baseline =
            &g_resource_pickup_baselines[i];
        if (!baseline->active || baseline->owner_slot != owner_slot ||
            baseline->award_receipt_seen ||
            baseline->post_award_sample_seen ||
            sequence <= baseline->progress_sequence ||
            baseline->resource_index >= BLUEWAKE_COOP_PROGRESS_RESOURCES)
            continue;
        uint8_t resource_index = UINT8_MAX;
        uint16_t reward_amount = 0u;
        if (!bluewake_coop_world_resource_pickup_amount(
                baseline->item_id, &resource_index, &reward_amount) ||
            resource_index != baseline->resource_index)
            continue;
        const uint8_t capacity = progress->capacities[
            kResourceCapacityIndices[resource_index]];
        const uint8_t current = progress->resources[resource_index];
        if (capacity == 0u || current > capacity)
            continue;
        uint16_t expected = (uint16_t)baseline->resource_value +
                            reward_amount;
        if (expected > capacity)
            expected = capacity;
        if (current == expected &&
            baseline->progress_sequence <
                oldest_baseline_sequence[resource_index]) {
            award_sample_index[resource_index] = (int)i;
            oldest_baseline_sequence[resource_index] =
                baseline->progress_sequence;
        }
    }
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        ResourcePickupBaseline* baseline = &g_resource_pickup_baselines[i];
        if (!baseline->active || baseline->owner_slot != owner_slot ||
            baseline->award_receipt_seen ||
            baseline->post_award_sample_seen ||
            sequence <= baseline->progress_sequence ||
            baseline->resource_index >= 3u)
            continue;
        if ((int)i == award_sample_index[baseline->resource_index]) {
            baseline->capacity = progress->capacities[
                kResourceCapacityIndices[baseline->resource_index]];
            baseline->post_award_sample_seen = true;
            continue;
        }
        const uint8_t capacity_index =
            kResourceCapacityIndices[baseline->resource_index];
        const uint8_t capacity = progress->capacities[capacity_index];
        const uint8_t value = progress->resources[baseline->resource_index];
        if (capacity == 0u || value > capacity)
            continue;
        baseline->resource_value = value;
        baseline->capacity = capacity;
        baseline->progress_sequence = sequence;
    }
}

static void resource_pickup_baseline_note_award_receipt_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL)
        return;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        ResourcePickupBaseline* baseline = &g_resource_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            baseline->award_receipt_seen = true;
            baseline->post_award_sample_seen = false;
            return;
        }
    }
}

static void pickup_baselines_note_award_receipt_locked(
    uint8_t owner_slot, const BlueWakeCoopWorldEvent* event) {
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS || event == NULL)
        return;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        RupeePickupBaseline* baseline = &g_rupee_pickup_baselines[i];
        if (baseline->active && baseline->owner_slot == owner_slot &&
            baseline->entity_id == event->entity_id &&
            baseline->room == event->room &&
            memcmp(baseline->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            baseline->award_receipt_seen = true;
            break;
        }
    }
    resource_pickup_baseline_note_award_receipt_locked(owner_slot, event);
}

static bool pickup_reservation_matches_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* event) {
    if (event == NULL || slot >= BLUEWAKE_COOP_PLAYERS)
        return false;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &g_world_state.objects[i];
        if (object->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
            object->entity_id != event->entity_id ||
            object->room != event->room ||
            memcmp(object->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        return ((object->value >> 8) & 0xFFu) == (uint32_t)slot + 1u &&
            BLUEWAKE_COOP_PICKUP_ITEM_VALUE(object->value) == event->value &&
            object->revision == event->observed_revision;
    }
    return false;
}

// World-state duplicate results are idempotent only for the slot that owns
// the pickup transaction. The world-state layer also uses DUPLICATE for a
// competing claimant, so do not report that race loser as accepted. This
// scans the bounded canonical object and pending-commit tables under the
// caller's state lock.
static bool pickup_duplicate_is_same_claim_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* event) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || event == NULL ||
        (event->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
         event->kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
         event->kind != BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT))
        return false;

    const BlueWakeCoopWorldObject* pickup = NULL;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* candidate = &g_world_state.objects[i];
        if (candidate->entity_id == event->entity_id &&
            candidate->room == event->room &&
            memcmp(candidate->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            pickup = candidate;
            break;
        }
    }
    if (pickup == NULL ||
        BLUEWAKE_COOP_PICKUP_CLAIMANT_SLOT(pickup->value) != slot ||
        BLUEWAKE_COOP_PICKUP_ITEM_VALUE(pickup->value) !=
            (uint8_t)event->value)
        return false;

    if (event->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED)
        return pickup->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
            pickup->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    if (event->kind == BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT)
        return pickup->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
            pickup->pickup_award_receipt_committed;
    if (pickup->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
        return true;

    // A final claim may be retried while waiting for a fresh save sample.
    // Keep that retry idempotent without allowing another slot to inherit it.
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const PendingPickupProgressCommit* pending =
            &g_pending_pickup_commits[i];
        if (pending->active && pending->slot == slot &&
            pending->event.kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
            pending->event.entity_id == event->entity_id &&
            pending->event.room == event->room &&
            pending->event.value == event->value &&
            pending->event.observed_revision == event->observed_revision &&
            memcmp(pending->event.stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return true;
    }
    return false;
}

static bool pickup_stage_save_slot_locked(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE],
    uint8_t* save_slot_out) {
    if (stage_name == NULL || save_slot_out == NULL)
        return false;
    bool found = false;
    uint8_t save_slot = 0u;
    for (uint16_t i = 0u; i < g_progress_reducer.switch_stage_count; ++i) {
        const BlueWakeCoopStageSwitchState* stage =
            &g_progress_reducer.switch_stages[i];
        if (memcmp(stage->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        if (!found) {
            save_slot = stage->save_slot;
            found = true;
        } else if (save_slot != stage->save_slot) {
            return false;
        }
    }
    if (!found || save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES)
        return false;
    *save_slot_out = save_slot;
    return true;
}

static void tbox_dungeon_item_baseline_record_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* committed_event) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || committed_event == NULL ||
        committed_event->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN)
        return;
    const uint8_t item_id = BLUEWAKE_COOP_TBOX_ITEM_VALUE(
        committed_event->value);
    if (bluewake_coop_tbox_reward_exact_receipt_supported(item_id)) {
        BlueWakeCoopPickupReceipt receipt = {0};
        const bool baseline_valid =
            bluewake_coop_world_pickup_receipt_begin(
                item_id, slot, 0u, &g_player_last_progress[slot], &receipt);
        for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
            BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
            if (chest->entity_id != committed_event->entity_id ||
                chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
                chest->revision != committed_event->observed_revision ||
                ((chest->value >> 8u) & 0xFFu) != (uint32_t)slot + 1u)
                continue;
            chest->tbox_exact_item_number = item_id;
            chest->tbox_exact_baseline_valid = baseline_valid;
            if (baseline_valid) {
                chest->tbox_exact_baseline_sequence =
                    receipt.baseline_sequence;
                chest->tbox_exact_flag_byte = receipt.flag_byte;
                chest->tbox_exact_flag_mask = receipt.flag_mask;
                chest->tbox_exact_kind = receipt.kind;
                chest->tbox_exact_baseline_item_slot =
                    receipt.baseline_item_slot;
                chest->tbox_exact_baseline_count = receipt.baseline_count;
                memcpy(chest->tbox_exact_baseline_bottle_slots,
                       receipt.baseline_bottle_slots,
                       sizeof(chest->tbox_exact_baseline_bottle_slots));
            }
            break;
        }
        return;
    }
    if (heart_pickup_item(item_id)) {
        const BlueWakeCoopProgress* baseline = &g_player_last_progress[slot];
        const bool baseline_valid = baseline->ready == 1u &&
            baseline->inventory_key_sequence[slot] != 0u;
        for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
            BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
            if (chest->entity_id != committed_event->entity_id ||
                chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
                chest->revision != committed_event->observed_revision ||
                ((chest->value >> 8u) & 0xFFu) != (uint32_t)slot + 1u)
                continue;
            chest->tbox_heart_item_number = item_id;
            chest->tbox_heart_baseline_valid = baseline_valid;
            if (baseline_valid) {
                chest->tbox_heart_baseline_sequence =
                    baseline->inventory_key_sequence[slot];
                chest->tbox_heart_baseline_maximum_health =
                    baseline->maximum_health;
            }
            break;
        }
        return;
    }
    if (item_id < 0x4Cu || item_id > 0x4Eu)
        return;

    uint8_t save_slot = UINT8_MAX;
    BlueWakeCoopPickupReceipt receipt = {0};
    bool baseline_valid = pickup_stage_save_slot_locked(
        committed_event->stage_name, &save_slot) &&
        bluewake_coop_world_pickup_receipt_begin(
            item_id, slot, save_slot, &g_player_last_progress[slot],
            &receipt);
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
        if (chest->entity_id != committed_event->entity_id ||
            chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            chest->revision != committed_event->observed_revision ||
            ((chest->value >> 8u) & 0xFFu) != (uint32_t)slot + 1u)
            continue;
        chest->tbox_dungeon_item_baseline_valid = baseline_valid;
        if (baseline_valid) {
            chest->tbox_dungeon_item_baseline_sequence =
                receipt.baseline_sequence;
            chest->tbox_dungeon_item_baseline_save_slot = save_slot;
        }
        break;
    }
}

static void tbox_dungeon_item_progress_observe_locked(
    uint8_t slot, const BlueWakeCoopProgress* progress) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || progress == NULL ||
        progress->ready != 1u)
        return;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
        if (chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            !chest->tbox_dungeon_item_receipt_pending ||
            !chest->tbox_dungeon_item_baseline_valid ||
            ((chest->value >> 8u) & 0xFFu) != (uint32_t)slot + 1u)
            continue;
        const uint8_t item_id = BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value);
        BlueWakeCoopPickupReceipt receipt = {0};
        receipt.baseline_sequence =
            chest->tbox_dungeon_item_baseline_sequence;
        receipt.item_id = item_id;
        receipt.owner_slot = slot;
        receipt.flag_byte = chest->tbox_dungeon_item_baseline_save_slot;
        receipt.flag_mask = (uint8_t)(1u << (item_id - 0x4Cu));
        receipt.kind = BLUEWAKE_COOP_PICKUP_RECEIPT_DUNGEON_ITEM;
        receipt.active = item_id >= 0x4Cu && item_id <= 0x4Eu;
        if (bluewake_coop_world_pickup_receipt_matches(
                &receipt, progress, slot)) {
            chest->tbox_dungeon_item_receipt_pending = false;
            chest->tbox_dungeon_item_receipt_committed = true;
            printf("Player %u confirmed TBOX %s progression in stage %.8s after receipt.\n",
                   (unsigned)slot + 1u,
                   item_id == 0x4Cu ? "Map" :
                   item_id == 0x4Du ? "Compass" : "Boss Key",
                   (const char*)chest->stage_name);
        }
    }
}

static void tbox_heart_progress_observe_locked(
    uint8_t slot, const BlueWakeCoopProgress* progress) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || progress == NULL ||
        progress->ready != 1u)
        return;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
        if (chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            !chest->tbox_heart_receipt_pending ||
            !chest->tbox_heart_baseline_valid ||
            ((chest->value >> 8u) & 0xFFu) != (uint32_t)slot + 1u)
            continue;
        if (bluewake_coop_world_tbox_heart_receipt_observe(
                chest, progress, slot)) {
            printf("Player %u confirmed TBOX %s maximum-health progression after receipt.\n",
                   (unsigned)slot + 1u,
                   chest->tbox_heart_item_number == 0x07u
                       ? "Heart Piece"
                       : chest->tbox_heart_item_number == 0x08u
                           ? "Heart Container" : "Triple Heart");
        }
    }
}

static void tbox_exact_progress_observe_locked(
    uint8_t slot, const BlueWakeCoopProgress* progress) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || progress == NULL ||
        progress->ready != 1u)
        return;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
        if (chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
            !chest->tbox_exact_receipt_pending ||
            !chest->tbox_exact_baseline_valid ||
            ((chest->value >> 8u) & 0xFFu) != (uint32_t)slot + 1u)
            continue;
        BlueWakeCoopPickupReceipt receipt = {0};
        receipt.baseline_sequence = chest->tbox_exact_baseline_sequence;
        receipt.item_id = chest->tbox_exact_item_number;
        receipt.owner_slot = slot;
        receipt.flag_byte = chest->tbox_exact_flag_byte;
        receipt.flag_mask = chest->tbox_exact_flag_mask;
        receipt.kind = chest->tbox_exact_kind;
        receipt.baseline_item_slot = chest->tbox_exact_baseline_item_slot;
        receipt.baseline_count = chest->tbox_exact_baseline_count;
        memcpy(receipt.baseline_bottle_slots,
               chest->tbox_exact_baseline_bottle_slots,
               sizeof(receipt.baseline_bottle_slots));
        receipt.active = true;
        if (bluewake_coop_world_pickup_receipt_matches(
                &receipt, progress, slot)) {
            chest->tbox_exact_receipt_pending = false;
            chest->tbox_exact_receipt_committed = true;
            printf("Player %u confirmed exact TBOX inventory/progression reward %02X after receipt.\n",
                   (unsigned)slot + 1u,
                   (unsigned)chest->tbox_exact_item_number);
        }
    }
}

static BlueWakeCoopWorldApplyResult stage_pickup_progress_commit_locked(
    uint8_t slot, uint64_t connection_generation,
    const BlueWakeCoopWorldEvent* event) {
    int free_index = -1;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &g_world_state.objects[i];
        if (object->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
            object->entity_id == event->entity_id &&
            object->room == event->room &&
            memcmp(object->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
            ((object->value >> 8) & 0xFFu) == (uint32_t)slot + 1u &&
            BLUEWAKE_COOP_PICKUP_ITEM_VALUE(object->value) == event->value)
            return BLUEWAKE_COOP_WORLD_DUPLICATE;
    }
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        PendingPickupProgressCommit* pending =
            &g_pending_pickup_commits[i];
        if (!pending->active) {
            if (free_index < 0)
                free_index = (int)i;
            continue;
        }
        if (pending->event.entity_id == event->entity_id &&
            pending->event.room == event->room &&
            memcmp(pending->event.stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            if (pending->slot != slot)
                return BLUEWAKE_COOP_WORLD_INVALID;
            if (pending->event.kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM) {
                // The client retries a final claim while waiting for the
                // post-award save sample that proves the reward. Those retries
                // get fresh transport event IDs, but are the same idempotent
                // claim and must not be reported as malformed world events.
                return pending->event.value == event->value &&
                        pending->event.observed_revision ==
                            event->observed_revision
                    ? BLUEWAKE_COOP_WORLD_DUPLICATE
                    : BLUEWAKE_COOP_WORLD_INVALID;
            }
            if (pending->event.kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
                event->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
                pending->event.value == event->value &&
                pickup_reservation_matches_locked(slot, event)) {
                // Preserve the captured reward baseline and receipt-time
                // connection generation. The claim event only advances this
                // transaction into the progress-confirmation phase.
                pending->event = *event;
                return BLUEWAKE_COOP_WORLD_APPLIED;
            }
            return BLUEWAKE_COOP_WORLD_INVALID;
        }
    }
    if (free_index < 0)
        return BLUEWAKE_COOP_WORLD_FULL;
    if (!pickup_reservation_matches_locked(slot, event))
        return BLUEWAKE_COOP_WORLD_INVALID;
    PendingPickupProgressCommit* pending =
        &g_pending_pickup_commits[free_index];
    memset(pending, 0, sizeof(*pending));
    pending->active = true;
    pending->slot = slot;
    pending->connection_generation = connection_generation;
    pending->event = *event;
    pending->pickup_award_receipt_required =
        bluewake_coop_world_pickup_award_receipt_required(
            (uint8_t)event->value);
    if (heart_pickup_item((uint8_t)event->value)) {
        pending->heart_receipt_required = true;
        pending->heart_item_id = (uint8_t)event->value;
        const HeartPickupBaseline* baseline =
            heart_pickup_baseline_find_locked(slot, event);
        if (baseline != NULL) {
            pending->heart_baseline_valid =
                baseline->item_id == pending->heart_item_id;
            pending->heart_baseline_maximum_health =
                baseline->maximum_health;
            pending->heart_baseline_sequence = baseline->progress_sequence;
            heart_pickup_baseline_consume_locked(slot, event);
        }
    }
    if (bluewake_coop_world_rupee_pickup_amount(
            (uint8_t)event->value, NULL)) {
        pending->rupee_receipt_required = true;
        pending->rupee_item_id = (uint8_t)event->value;
        const RupeePickupBaseline* baseline =
            rupee_pickup_baseline_find_locked(slot, event);
        if (baseline != NULL) {
            pending->rupee_baseline_valid =
                baseline->item_id == pending->rupee_item_id;
            pending->rupee_baseline = baseline->rupees;
            pending->rupee_wallet_cap = baseline->wallet_cap;
            pending->rupee_baseline_sequence =
                baseline->progress_sequence;
            rupee_pickup_baseline_consume_locked(slot, event);
        }
    }
    if (bluewake_coop_world_resource_pickup_amount(
            (uint8_t)event->value, NULL, NULL)) {
        pending->resource_receipt_required = true;
        pending->resource_item_id = (uint8_t)event->value;
        const ResourcePickupBaseline* baseline =
            resource_pickup_baseline_find_locked(slot, event);
        if (baseline != NULL) {
            pending->resource_baseline_valid =
                baseline->item_id == pending->resource_item_id;
            pending->resource_baseline = baseline->resource_value;
            pending->resource_capacity = baseline->capacity;
            pending->resource_baseline_sequence = baseline->progress_sequence;
            resource_pickup_baseline_consume_locked(slot, event);
        }
    }
    const uint8_t pickup_item_id = (uint8_t)event->value;
    const bool typed_receipt_supported =
        bluewake_coop_world_pickup_receipt_supported(pickup_item_id);
    const bool requires_typed_receipt =
        bluewake_coop_world_pickup_receipt_fail_closed(pickup_item_id);
    const bool has_other_exact_receipt =
        bluewake_coop_world_rupee_pickup_amount(pickup_item_id, NULL) ||
        bluewake_coop_world_resource_pickup_amount(
            pickup_item_id, NULL, NULL) ||
        heart_pickup_item(pickup_item_id) ||
        pickup_item_id == 0x1Eu ||
        pickup_item_id == 0x16u ||
        pickup_item_id == kWindWakerSmallKeyItem;
    // Unknown reward IDs must not fall through to the legacy "ready progress
    // sample" commit. Keep their world object reserved until a typed receipt
    // mapping is added; currency, resources, hearts, and small keys have their
    // own exact receipt paths below.
    if (!typed_receipt_supported && !has_other_exact_receipt)
        pending->typed_receipt_required = true;
    // Resource, rupee, heart, and small-key pickups already have dedicated
    // exact receipt baselines captured at reservation time. Building a second
    // generic typed receipt from the latest progress sample can shift its
    // baseline past an award sample that arrived before the receipt callback.
    if (typed_receipt_supported && !has_other_exact_receipt) {
        const uint8_t slot_bit = (uint8_t)(1u << slot);
        const bool have_baseline =
            (g_player_last_progress_seen_mask & slot_bit) != 0u;
        // Bottle effects use either a first-acquisition history bit or an
        // exact changed bottle-slot receipt for repeat uses. Every supported
        // receipt class fails closed when a baseline is unavailable.
        if (!have_baseline) {
            pending->typed_receipt_required = requires_typed_receipt;
        } else {
            uint8_t receipt_stage_save_slot = 0u;
            if ((event->value >= 0x4Cu && event->value <= 0x4Eu) &&
                !pickup_stage_save_slot_locked(event->stage_name,
                                                &receipt_stage_save_slot))
                receipt_stage_save_slot = UINT8_MAX;
            BlueWakeCoopPickupReceipt receipt;
            const bool receipt_began =
                bluewake_coop_world_pickup_receipt_begin(
                    (uint8_t)event->value, slot, receipt_stage_save_slot,
                    &g_player_last_progress[slot], &receipt);
            if (receipt_began) {
                pending->typed_receipt_required = true;
                pending->typed_receipt = receipt;
            } else if (requires_typed_receipt) {
                pending->typed_receipt_required = true;
            }
        }
    }
    if (event->value == kWindWakerSmallKeyItem) {
        bool found_mapping = false;
        uint8_t mapped_stage = 0u;
        bool mapping_ambiguous = false;
        for (uint16_t i = 0u;
             i < g_progress_reducer.switch_stage_count; ++i) {
            const BlueWakeCoopStageSwitchState* stage =
                &g_progress_reducer.switch_stages[i];
            if (memcmp(stage->stage_name, event->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
                continue;
            if (!found_mapping) {
                mapped_stage = stage->save_slot;
                found_mapping = true;
            } else if (mapped_stage != stage->save_slot) {
                mapping_ambiguous = true;
            }
        }
        if (found_mapping && !mapping_ambiguous &&
            mapped_stage < BLUEWAKE_COOP_PROGRESS_STAGES &&
            (g_progress_reducer.stage_keys_seen[slot] &
             (uint16_t)(1u << mapped_stage)) != 0u) {
            pending->key_receipt_context_valid = true;
            pending->key_receipt_stage = mapped_stage;
            pending->key_receipt_baseline =
                g_progress_reducer.last_stage_keys[slot][mapped_stage];
            const uint8_t sequence_bit = (uint8_t)(1u << slot);
            if ((g_progress_reducer.inventory_key_sequence_seen_mask &
                 sequence_bit) != 0u)
                pending->key_receipt_sequence =
                    g_progress_reducer.last_inventory_key_sequence[slot];
        }
    }
    if (pending->typed_receipt_required && !pending->typed_receipt.active) {
        // A fail-closed pickup without a usable baseline is still reserved in
        // world state, but it cannot own a malformed durable commit record.
        // A later retry with a valid baseline can stage the receipt then.
        memset(pending, 0, sizeof(*pending));
    }
    return BLUEWAKE_COOP_WORLD_APPLIED;
}

static PendingPickupProgressCommit* pending_pickup_for_award_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* receipt) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || receipt == NULL)
        return NULL;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        PendingPickupProgressCommit* pending = &g_pending_pickup_commits[i];
        if (pending->active && pending->slot == slot &&
            pending->event.entity_id == receipt->entity_id &&
            pending->event.room == receipt->room &&
            pending->event.value == receipt->value &&
            memcmp(pending->event.stage_name, receipt->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return pending;
    }
    return NULL;
}

// Placed currency and maximum-health receipts carry the immediately-before
// and immediately-after game values. Validate the exact pickup delta before
// committing the world receipt; the subsequent progress sample remains the
// authority for applying shared inventory/progression.
static bool pickup_award_progress_valid_locked(
    uint8_t slot, uint64_t generation,
    const BlueWakeCoopWorldEvent* receipt) {
    if (receipt == NULL)
        return false;
    if (receipt->kind != BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT)
        return true;
    if (receipt->award_before_sequence == 0u &&
        receipt->award_after_sequence == 0u)
        return !heart_pickup_item((uint8_t)receipt->value);
    if (receipt->award_before_sequence == 0u ||
        receipt->award_after_sequence <= receipt->award_before_sequence)
        return false;
    uint16_t rupee_amount = 0u;
    if (bluewake_coop_world_rupee_pickup_amount(
            (uint8_t)receipt->value, &rupee_amount)) {
        uint16_t wallet_cap = 0u;
        uint16_t baseline_rupees = 0u;
        uint64_t baseline_sequence = 0u;
        bool baseline_valid = false;
        PendingPickupProgressCommit* pending =
            pending_pickup_for_award_locked(slot, receipt);
        if (pending != NULL) {
            baseline_valid = pending->rupee_receipt_required &&
                pending->rupee_baseline_valid &&
                pending->rupee_item_id == (uint8_t)receipt->value;
            wallet_cap = pending->rupee_wallet_cap;
            baseline_rupees = pending->rupee_baseline;
            baseline_sequence = pending->rupee_baseline_sequence;
        } else {
            // The client queues the award receipt before its final claim. At
            // that point the pending-commit record does not exist yet; the
            // reservation-time baseline is the same exact evidence and must
            // authorize the receipt so the following claim can create the
            // pending record and wait for a ready save-progress sample.
            const RupeePickupBaseline* baseline =
                rupee_pickup_baseline_find_locked(slot, receipt);
            if (baseline != NULL &&
                baseline->item_id == (uint8_t)receipt->value) {
                baseline_valid = true;
                wallet_cap = baseline->wallet_cap;
                baseline_rupees = baseline->rupees;
                baseline_sequence = baseline->progress_sequence;
            }
        }
        if (!baseline_valid ||
            receipt->award_after_sequence <= baseline_sequence ||
            receipt->award_before_rupees != baseline_rupees ||
            receipt->award_before_rupees > wallet_cap)
            return false;
        uint32_t expected = (uint32_t)receipt->award_before_rupees +
                            rupee_amount;
        if (expected > wallet_cap)
            expected = wallet_cap;
        return receipt->award_after_rupees == expected;
    }

    uint8_t resource_index = UINT8_MAX;
    uint16_t resource_amount = 0u;
    if (bluewake_coop_world_resource_pickup_amount(
            (uint8_t)receipt->value, &resource_index, &resource_amount)) {
        uint8_t capacity = 0u;
        uint8_t baseline_resource = 0u;
        uint64_t baseline_sequence = 0u;
        bool baseline_valid = false;
        PendingPickupProgressCommit* pending =
            pending_pickup_for_award_locked(slot, receipt);
        if (pending != NULL) {
            baseline_valid = pending->resource_receipt_required &&
                pending->resource_baseline_valid &&
                pending->resource_item_id == (uint8_t)receipt->value;
            capacity = pending->resource_capacity;
            baseline_resource = pending->resource_baseline;
            baseline_sequence = pending->resource_baseline_sequence;
        } else {
            const ResourcePickupBaseline* baseline =
                resource_pickup_baseline_find_locked(slot, receipt);
            if (baseline != NULL &&
                baseline->item_id == (uint8_t)receipt->value) {
                baseline_valid = true;
                capacity = baseline->capacity;
                baseline_resource = baseline->resource_value;
                baseline_sequence = baseline->progress_sequence;
            }
        }
        if (!baseline_valid ||
            receipt->award_after_sequence <= baseline_sequence ||
            resource_index >= BLUEWAKE_COOP_PROGRESS_RESOURCES ||
            receipt->award_before_resources[resource_index] !=
                baseline_resource ||
            receipt->award_before_resources[resource_index] >
                capacity)
            return false;
        uint16_t expected = (uint16_t)
            (receipt->award_before_resources[resource_index] +
             resource_amount);
        if (expected > capacity)
            expected = capacity;
        return receipt->award_after_resources[resource_index] == expected;
    }
    if (heart_pickup_item((uint8_t)receipt->value)) {
        uint16_t baseline_maximum_health = 0u;
        uint64_t baseline_sequence = 0u;
        bool baseline_valid = false;
        PendingPickupProgressCommit* pending =
            pending_pickup_for_award_locked(slot, receipt);
        if (pending != NULL) {
            baseline_valid = pending->heart_receipt_required &&
                pending->heart_baseline_valid &&
                pending->heart_item_id == (uint8_t)receipt->value;
            baseline_maximum_health =
                pending->heart_baseline_maximum_health;
            baseline_sequence = pending->heart_baseline_sequence;
        } else {
            const HeartPickupBaseline* baseline =
                heart_pickup_baseline_find_locked(slot, receipt);
            if (baseline != NULL &&
                baseline->item_id == (uint8_t)receipt->value) {
                baseline_valid = true;
                baseline_maximum_health = baseline->maximum_health;
                baseline_sequence = baseline->progress_sequence;
            }
        }
        return baseline_valid &&
            bluewake_coop_world_heart_award_event_matches(
                receipt, (uint8_t)receipt->value,
                baseline_maximum_health, baseline_sequence);
    }
    // Event-time snapshots are defined only for verified placed pickup
    // classes. Do not let unrelated reward receipts advance the watermark.
    return false;
}

static void pickup_award_progress_apply_locked(
    uint8_t slot, uint64_t generation,
    const BlueWakeCoopWorldEvent* receipt) {
    if (receipt == NULL || receipt->award_before_sequence == 0u ||
        receipt->award_after_sequence == 0u)
        return;
    PendingPickupProgressCommit* pending =
        pending_pickup_for_award_locked(slot, receipt);
    // A receipt from a new connection may finish an older pending pickup, but
    // its canonical delta is credited by the fresh progress sample below.
    // Applying the event-time delta here as well would double-credit it when
    // commit_pending_pickup_progress_locked rebases the restarted reducer.
    if (pending == NULL || pending->connection_generation != generation)
        return;
    BlueWakeCoopProgress* canonical = &g_progress_reducer.canonical;
    const uint8_t slot_bit = (uint8_t)(1u << slot);
    if (bluewake_coop_world_rupee_pickup_amount(
            (uint8_t)receipt->value, NULL)) {
        if ((g_progress_reducer.rupees_seen_mask & slot_bit) != 0u) {
            const int pre_delta = (int)receipt->award_before_rupees -
                (int)g_progress_reducer.last_rupees[slot];
            int total = (int)canonical->rupees + pre_delta;
            const uint8_t wallet = canonical->capacities[0] > 2u
                ? 2u : canonical->capacities[0];
            const int cap = wallet == 0u ? 200 : wallet == 1u ? 1000 : 5000;
            if (total < 0)
                total = 0;
            if (total > cap)
                total = cap;
            canonical->rupees = (uint16_t)total;
        }
        int total = (int)canonical->rupees +
            (int)receipt->award_after_rupees -
            (int)receipt->award_before_rupees;
        const uint8_t wallet = canonical->capacities[0] > 2u
            ? 2u : canonical->capacities[0];
        const int cap = wallet == 0u ? 200 : wallet == 1u ? 1000 : 5000;
        if (total < 0)
            total = 0;
        if (total > cap)
            total = cap;
        canonical->rupees = (uint16_t)total;
        g_progress_reducer.last_rupees[slot] = receipt->award_after_rupees;
        g_progress_reducer.rupees_seen_mask |= slot_bit;
        g_progress_reducer.last_inventory_key_sequence[slot] =
            receipt->award_after_sequence;
        g_progress_reducer.inventory_key_sequence_seen_mask |= slot_bit;
        pending->rupee_receipt_required = false;
    }

    uint8_t resource_index = UINT8_MAX;
    if (bluewake_coop_world_resource_pickup_amount(
            (uint8_t)receipt->value, &resource_index, NULL) &&
        resource_index < BLUEWAKE_COOP_PROGRESS_RESOURCES) {
        const uint8_t resource_bit = (uint8_t)(1u << resource_index);
        const uint8_t capacity_index =
            kResourceCapacityIndices[resource_index];
        if ((g_progress_reducer.resources_seen_mask[slot] & resource_bit) != 0u) {
            const int pre_delta =
                (int)receipt->award_before_resources[resource_index] -
                (int)g_progress_reducer.last_resources[slot][resource_index];
            int total = (int)canonical->resources[resource_index] + pre_delta;
            const int cap = canonical->capacities[capacity_index];
            if (total < 0)
                total = 0;
            if (total > cap)
                total = cap;
            canonical->resources[resource_index] = (uint8_t)total;
        }
        int total = (int)canonical->resources[resource_index] +
            (int)receipt->award_after_resources[resource_index] -
            (int)receipt->award_before_resources[resource_index];
        const int cap = canonical->capacities[capacity_index];
        if (total < 0)
            total = 0;
        if (total > cap)
            total = cap;
        canonical->resources[resource_index] = (uint8_t)total;
        g_progress_reducer.last_resources[slot][resource_index] =
            receipt->award_after_resources[resource_index];
        g_progress_reducer.resources_seen_mask[slot] |= resource_bit;
        if (resource_index == 1u) {
            g_progress_reducer.last_bomb_sequence[slot] =
                receipt->award_after_sequence;
            g_progress_reducer.last_bomb_count[slot] =
                receipt->award_after_resources[resource_index];
            g_progress_reducer.bomb_sequence_seen_mask |= slot_bit;
        }
        g_progress_reducer.last_inventory_key_sequence[slot] =
            receipt->award_after_sequence;
        g_progress_reducer.inventory_key_sequence_seen_mask |= slot_bit;
        pending->resource_receipt_required = false;
    }
}

// Apply eligible pending claims to a candidate so a failed world-state
// transition cannot partially publish them. Small-key claims are eligible
// only with a verified key-count receipt. The caller holds g_state_lock and
// merges progress immediately after this returns true.
static bool commit_pending_pickup_progress_locked(
    uint8_t slot, uint64_t generation,
    const BlueWakeCoopProgress* progress,
    bool* finalized_pickup_out) {
    if (finalized_pickup_out != NULL)
        *finalized_pickup_out = false;
    if (progress == NULL)
        return false;
    bool found = false;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const PendingPickupProgressCommit* pending =
            &g_pending_pickup_commits[i];
        if (!pending->active || pending->slot != slot ||
            pending->event.kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
            continue;
        found = true;
    }
    if (!found)
        return true;
    const uint8_t sequence_bit = (uint8_t)(1u << slot);
    const uint64_t sample_sequence =
        progress->inventory_key_sequence[slot];
    const bool sample_is_newer = sample_sequence != 0u &&
        (((g_progress_reducer.inventory_key_sequence_seen_mask &
           sequence_bit) == 0u) ||
         sample_sequence >
             g_progress_reducer.last_inventory_key_sequence[slot]);
    uint16_t proven_key_receipts[BLUEWAKE_COOP_PROGRESS_STAGES] = {0};
    if (sample_is_newer) {
        for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
            const PendingPickupProgressCommit* pending =
                &g_pending_pickup_commits[i];
            if (!pending->active || pending->slot != slot ||
                pending->event.kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM ||
                pending->event.value != kWindWakerSmallKeyItem ||
                !pending->key_receipt_context_valid)
                continue;
            const uint8_t stage = pending->key_receipt_stage;
            if (stage >= BLUEWAKE_COOP_PROGRESS_STAGES ||
                pending->key_receipt_sequence >= sample_sequence ||
                (progress->stage_key_dirty_mask &
                 (uint16_t)(1u << stage)) == 0u ||
                progress->stage_keys[stage] <=
                    pending->key_receipt_baseline ||
                progress->stage_keys[stage] <=
                    g_progress_reducer.last_stage_keys[slot][stage])
                continue;
            ++proven_key_receipts[stage];
        }
        for (uint8_t stage = 0u;
             stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
            if (proven_key_receipts[stage] >
                (uint16_t)(progress->stage_keys[stage] -
                    g_progress_reducer.last_stage_keys[slot][stage]))
                proven_key_receipts[stage] = (uint16_t)(
                    progress->stage_keys[stage] -
                    g_progress_reducer.last_stage_keys[slot][stage]);
        }
    }
    BlueWakeCoopWorldState candidate = g_world_state;
    bool commit_pending[BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS] = {false};
    bool rebase_rupees = false;
    uint16_t rebase_rupee_baseline = 0u;
    uint8_t rebase_resources = 0u;
    uint8_t rebase_resource_baseline[BLUEWAKE_COOP_PROGRESS_RESOURCES] = {0};
    bool rupee_receipt_selected = false;
    uint8_t resource_receipt_selected_mask = 0u;
    uint32_t spoil_count_receipt_selected_mask = 0u;
    uint32_t item_slot_receipt_selected_mask = 0u;
    uint8_t bottle_content_receipt_selected_mask = 0u;
    struct {
        uint8_t kind;
        uint8_t flag_byte;
        uint8_t flag_mask;
    } selected_typed_receipts[BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS];
    uint16_t selected_typed_receipt_count = 0u;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const PendingPickupProgressCommit* pending =
            &g_pending_pickup_commits[i];
        if (!pending->active || pending->slot != slot ||
            pending->event.kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
            continue;
        if (pending->pickup_award_receipt_required) {
            bool receipt_seen = false;
            for (uint16_t object_index = 0u;
                 object_index < g_world_state.object_count; ++object_index) {
                const BlueWakeCoopWorldObject* object =
                    &g_world_state.objects[object_index];
                if (object->entity_id == pending->event.entity_id &&
                    object->room == pending->event.room &&
                    memcmp(object->stage_name, pending->event.stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
                    receipt_seen = object->kind ==
                            BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
                        object->pickup_award_receipt_committed;
                    break;
                }
            }
            if (!receipt_seen)
                continue;
        }
        if (pending->rupee_receipt_required &&
            (!sample_is_newer || !pending->rupee_baseline_valid ||
             !bluewake_coop_world_rupee_receipt_matches(
                 pending->rupee_item_id, pending->rupee_baseline,
                 pending->rupee_wallet_cap,
                 pending->rupee_baseline_sequence, progress, slot)))
            continue;
        if (pending->resource_receipt_required) {
            if (!sample_is_newer || !pending->resource_baseline_valid ||
                !bluewake_coop_world_resource_receipt_matches(
                    pending->resource_item_id, pending->resource_baseline,
                    pending->resource_capacity,
                    pending->resource_baseline_sequence, progress, slot))
                continue;
        }
        if (pending->heart_receipt_required &&
            (!sample_is_newer || !pending->heart_baseline_valid ||
             !bluewake_coop_world_heart_receipt_matches(
                 pending->heart_item_id,
                 pending->heart_baseline_maximum_health,
                 pending->heart_baseline_sequence, progress, slot))) {
            continue;
        }
        if (pending->event.value == kWindWakerSmallKeyItem) {
            if (!pending->key_receipt_context_valid ||
                proven_key_receipts[pending->key_receipt_stage] == 0u)
                continue;
            --proven_key_receipts[pending->key_receipt_stage];
            commit_pending[i] = true;
        } else if (pending->typed_receipt_required) {
            const bool receipt_matches =
                bluewake_coop_world_pickup_receipt_matches(
                    &pending->typed_receipt, progress, slot);
            if (!receipt_matches)
                continue;
            if (pending->typed_receipt.kind ==
                    BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT) {
                const uint8_t item_slot = pending->typed_receipt.flag_byte;
                if (item_slot >= BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS)
                    continue;
                const uint32_t item_slot_bit = (uint32_t)1u << item_slot;
                if ((item_slot_receipt_selected_mask & item_slot_bit) != 0u)
                    continue;
                item_slot_receipt_selected_mask |= item_slot_bit;
            }
            if (pending->typed_receipt.kind ==
                    BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT) {
                uint8_t changed_bottle = UINT8_MAX;
                for (uint8_t bottle = 0u; bottle < 4u; ++bottle) {
                    const uint8_t bottle_slot = (uint8_t)(14u + bottle);
                    const uint8_t bottle_bit = (uint8_t)(1u << bottle);
                    if ((bottle_content_receipt_selected_mask &
                         bottle_bit) == 0u &&
                        ((progress->item_slot_dirty_mask >> bottle_slot) &
                         1u) != 0u &&
                        progress->item_slots[bottle_slot] ==
                            pending->typed_receipt.item_id &&
                        progress->item_slots[bottle_slot] !=
                            pending->typed_receipt
                                .baseline_bottle_slots[bottle]) {
                        changed_bottle = bottle;
                        break;
                    }
                }
                if (changed_bottle == UINT8_MAX)
                    continue;
                bottle_content_receipt_selected_mask |=
                    (uint8_t)(1u << changed_bottle);
            }
            if (pending->typed_receipt.kind ==
                    BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT) {
                const uint8_t count_slot =
                    pending->typed_receipt.flag_byte;
                if (count_slot >= BLUEWAKE_COOP_PROGRESS_BAG_ITEMS)
                    continue;
                const uint32_t count_bit = (uint32_t)1u << count_slot;
                // One +1 count delta proves one Joy Pendant. Multiple world
                // claims may share a baseline, but cannot all consume the
                // same saved-count increment.
                if ((spoil_count_receipt_selected_mask & count_bit) != 0u)
                    continue;
                spoil_count_receipt_selected_mask |= count_bit;
            } else if (pending->typed_receipt.kind !=
                           BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT &&
                       pending->typed_receipt.kind !=
                           BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT) {
                bool already_selected = false;
                for (uint16_t selected = 0u;
                     selected < selected_typed_receipt_count; ++selected) {
                    if (selected_typed_receipts[selected].kind ==
                            pending->typed_receipt.kind &&
                        selected_typed_receipts[selected].flag_byte ==
                            pending->typed_receipt.flag_byte &&
                        selected_typed_receipts[selected].flag_mask ==
                            pending->typed_receipt.flag_mask) {
                        already_selected = true;
                        break;
                    }
                }
                if (already_selected)
                    continue;
                selected_typed_receipts[selected_typed_receipt_count].kind =
                    pending->typed_receipt.kind;
                selected_typed_receipts[selected_typed_receipt_count]
                    .flag_byte = pending->typed_receipt.flag_byte;
                selected_typed_receipts[selected_typed_receipt_count]
                    .flag_mask = pending->typed_receipt.flag_mask;
                ++selected_typed_receipt_count;
            }
            commit_pending[i] = true;
        } else {
            commit_pending[i] = true;
        }
        // A single mutable-balance sample can prove at most one pending
        // receipt for each currency. Independent receipts need independent
        // progress samples; otherwise two same-baseline pickups could both
        // be committed from evidence of only one reward.
        if (pending->rupee_receipt_required) {
            if (rupee_receipt_selected) {
                commit_pending[i] = false;
                continue;
            }
            rupee_receipt_selected = true;
        }
        if (pending->resource_receipt_required) {
            uint8_t resource_index = UINT8_MAX;
            if (bluewake_coop_world_resource_pickup_amount(
                    pending->resource_item_id, &resource_index, NULL) &&
                resource_index < BLUEWAKE_COOP_PROGRESS_RESOURCES) {
                const uint8_t resource_bit =
                    (uint8_t)(1u << resource_index);
                if ((resource_receipt_selected_mask & resource_bit) != 0u) {
                    commit_pending[i] = false;
                    continue;
                }
                resource_receipt_selected_mask |= resource_bit;
            }
        }
        // A restarted game process resets its local delta baseline. Once an
        // exact post-award sample proves that a reward survived the restart,
        // seed the reducer from the pre-award value so the immediately
        // following merge credits that delta into canonical shared progress.
        // Without this, reset_player() treats the awarded balance as a fresh
        // baseline and progress_apply() can overwrite it with the old balance.
        if (pending->connection_generation != generation) {
            if (pending->rupee_receipt_required) {
                rebase_rupees = true;
                rebase_rupee_baseline = pending->rupee_baseline;
            }
            if (pending->resource_receipt_required) {
                uint8_t resource_index = UINT8_MAX;
                if (bluewake_coop_world_resource_pickup_amount(
                        pending->resource_item_id, &resource_index, NULL) &&
                    resource_index < BLUEWAKE_COOP_PROGRESS_RESOURCES) {
                    const uint8_t resource_bit =
                        (uint8_t)(1u << resource_index);
                    rebase_resources |= resource_bit;
                    rebase_resource_baseline[resource_index] =
                        pending->resource_baseline;
                }
            }
        }
        BlueWakeCoopWorldEvent committed;
        if (bluewake_coop_world_state_commit_pickup_claim(
                &candidate, slot, &pending->event,
                &committed) != BLUEWAKE_COOP_WORLD_APPLIED)
            return false;
    }
    // Non-key legacy pickups still finalize on a ready sample. A small-key
    // claim is committed only when this sample proves its stage's key gain.
    g_world_state = candidate;
    if (rebase_rupees) {
        g_progress_reducer.last_rupees[slot] = rebase_rupee_baseline;
        g_progress_reducer.rupees_seen_mask |= sequence_bit;
    }
    for (uint8_t resource = 0u;
         resource < BLUEWAKE_COOP_PROGRESS_RESOURCES; ++resource) {
        const uint8_t bit = (uint8_t)(1u << resource);
        if ((rebase_resources & bit) == 0u)
            continue;
        g_progress_reducer.last_resources[slot][resource] =
            rebase_resource_baseline[resource];
        g_progress_reducer.resources_seen_mask[slot] |= bit;
        if (resource == 1u) {
            const uint64_t incoming_sequence =
                progress->inventory_key_sequence[slot];
            g_progress_reducer.last_bomb_sequence[slot] =
                incoming_sequence == 0u ? 0u : incoming_sequence - 1u;
            g_progress_reducer.last_bomb_count[slot] =
                rebase_resource_baseline[resource];
            g_progress_reducer.bomb_sequence_seen_mask |= sequence_bit;
        }
    }
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        PendingPickupProgressCommit* pending =
            &g_pending_pickup_commits[i];
        if (pending->active && pending->slot == slot &&
            pending->event.kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM &&
            pending->typed_receipt_required &&
            pending->typed_receipt.kind ==
                BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT &&
            !commit_pending[i] && sample_is_newer &&
            pending->typed_receipt.flag_byte <
                BLUEWAKE_COOP_PROGRESS_BAG_ITEMS) {
            // Keep a still-reserved second pickup eligible for a later
            // one-item count increase. Its claim remains pending; only its
            // receipt baseline advances past this already-consumed sample.
            pending->typed_receipt.baseline_count =
                progress->bag_counts[pending->typed_receipt.flag_byte];
            pending->typed_receipt.baseline_sequence = sample_sequence;
        }
        if (pending->active && pending->slot == slot &&
            !commit_pending[i] && sample_is_newer) {
            if (rupee_receipt_selected && pending->rupee_receipt_required &&
                pending->rupee_baseline_valid &&
                pending->rupee_baseline_sequence < sample_sequence) {
                pending->rupee_baseline = progress->rupees;
                pending->rupee_wallet_cap =
                    rupee_wallet_cap_from_progress(progress);
                pending->rupee_baseline_sequence = sample_sequence;
            }
            if (pending->resource_receipt_required &&
                pending->resource_baseline_valid) {
                uint8_t resource_index = UINT8_MAX;
                uint8_t capacity_index = UINT8_MAX;
                if (bluewake_coop_world_resource_pickup_amount(
                        pending->resource_item_id, &resource_index, NULL) &&
                    resource_index < BLUEWAKE_COOP_PROGRESS_RESOURCES &&
                    (resource_receipt_selected_mask &
                     (uint8_t)(1u << resource_index)) != 0u &&
                    pending->resource_baseline_sequence < sample_sequence &&
                    resource_index < 3u) {
                    capacity_index = kResourceCapacityIndices[resource_index];
                    pending->resource_baseline =
                        progress->resources[resource_index];
                    pending->resource_capacity =
                        progress->capacities[capacity_index];
                    pending->resource_baseline_sequence = sample_sequence;
                }
            }
            if (pending->typed_receipt_required &&
                pending->typed_receipt.active) {
                BlueWakeCoopPickupReceipt* receipt =
                    &pending->typed_receipt;
                if (receipt->kind ==
                        BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT &&
                    receipt->flag_byte <
                        BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS &&
                    (item_slot_receipt_selected_mask &
                     ((uint32_t)1u << receipt->flag_byte)) != 0u) {
                    receipt->baseline_item_slot =
                        progress->item_slots[receipt->flag_byte];
                    receipt->baseline_sequence = sample_sequence;
                } else if (receipt->kind ==
                               BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT &&
                           bottle_content_receipt_selected_mask != 0u) {
                    memcpy(receipt->baseline_bottle_slots,
                           &progress->item_slots[14u],
                           sizeof(receipt->baseline_bottle_slots));
                    receipt->baseline_sequence = sample_sequence;
                } else if (receipt->kind !=
                               BLUEWAKE_COOP_PICKUP_RECEIPT_ITEM_SLOT &&
                           receipt->kind !=
                               BLUEWAKE_COOP_PICKUP_RECEIPT_BOTTLE_CONTENT &&
                           receipt->kind !=
                               BLUEWAKE_COOP_PICKUP_RECEIPT_SPOIL_COUNT) {
                    for (uint16_t selected = 0u;
                         selected < selected_typed_receipt_count; ++selected) {
                        if (selected_typed_receipts[selected].kind ==
                                receipt->kind &&
                            selected_typed_receipts[selected].flag_byte ==
                                receipt->flag_byte &&
                            selected_typed_receipts[selected].flag_mask ==
                                receipt->flag_mask) {
                            // This one-shot flag was consumed by another
                            // pickup's exact receipt; it cannot prove this
                            // still-pending duplicate as well.
                            receipt->active = false;
                            break;
                        }
                    }
                }
            }
        }
        if (pending->active && pending->slot == slot && commit_pending[i]) {
            if (finalized_pickup_out != NULL)
                *finalized_pickup_out = true;
            if (pending->event.value == kWindWakerSmallKeyItem) {
                const uint8_t stage = pending->key_receipt_stage;
                grant_small_key_reward_locked(
                    slot, stage, pending->event.stage_name,
                    pending->key_receipt_sequence,
                    pending->key_receipt_baseline, sample_sequence,
                    progress->stage_keys[stage]);
            }
            memset(pending, 0, sizeof(*pending));
        }
    }
    return true;
}

// Clamp fabricated key changes before the save-progress reducer sees them.
// Positive deltas require a one-shot, simulator-verified key reward; negative
// deltas require a live-door unlock claim for the same key stage.
static bool authorize_small_key_progress_locked(
    uint8_t slot, BlueWakeCoopProgress* progress) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || progress == NULL ||
        progress->ready != 1u)
        return false;
    bool door_spend_consumed = false;
    const uint64_t sequence = progress->inventory_key_sequence[slot];
    const uint8_t sequence_bit = (uint8_t)(1u << slot);
    if ((g_progress_reducer.inventory_key_sequence_seen_mask & sequence_bit) != 0u &&
        (sequence == 0u ||
         sequence <= g_progress_reducer.last_inventory_key_sequence[slot]))
    {
        return false;
    }
    const bool progress_stage_mapping_valid =
        progress->switch_sample_ready == 1u &&
        bluewake_coop_progress_stage_mapping_is_valid(
            progress->switch_stage_name, progress->switch_save_slot);

    // A reconnect or server restart can reset stage_keys_seen. When a durable
    // one-use spend receipt remains, the canonical key count is still the
    // pre-spend balance because the debit and receipt consumption are saved
    // atomically. Use that authoritative count as the player's baseline only
    // when the fresh sample is exactly unchanged or lower by the authorized
    // amount. An unchanged count remains eligible for a later sample; any
    // conflicting transition retires the receipt.
    if (progress_stage_mapping_valid &&
        progress->switch_save_slot < BLUEWAKE_COOP_PROGRESS_STAGES) {
        const uint8_t stage = progress->switch_save_slot;
        const uint16_t bit = (uint16_t)(1u << stage);
        const uint8_t spend_credit =
            g_key_progress_auth.door_spend_counts[slot][stage];
        if (spend_credit != 0u) {
            static unsigned reconnect_key_trace_reports;
            if (reconnect_key_trace_reports++ < 24u)
                printf("[key-spend-reconnect] slot=%u stage=%u ready=%u mapped=%u dirty=%u seen=%u baseline=%u sample=%u credit=%u receipt-stage=%.8s sample-stage=%.8s seq=%llu\n",
                       (unsigned)slot, (unsigned)stage,
                       (unsigned)progress->switch_sample_ready,
                       progress_stage_mapping_valid ? 1u : 0u,
                       (progress->stage_key_dirty_mask & bit) != 0u ? 1u : 0u,
                       (g_progress_reducer.stage_keys_seen[slot] & bit) != 0u
                           ? 1u : 0u,
                       (unsigned)g_progress_reducer.last_stage_keys[slot][stage],
                       (unsigned)progress->stage_keys[stage],
                       (unsigned)spend_credit,
                       (const char*)g_key_progress_auth.reward_stage_names[slot][stage],
                       (const char*)progress->switch_stage_name,
                       (unsigned long long)sequence);
        }
        if ((g_progress_reducer.stage_keys_seen[slot] & bit) == 0u &&
            (progress->stage_key_dirty_mask & bit) != 0u &&
            spend_credit != 0u &&
            g_progress_reducer.canonical.ready == 1u &&
            memcmp(progress->switch_stage_name,
                   g_key_progress_auth.reward_stage_names[slot][stage],
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            const uint8_t pre_spend_keys =
                g_progress_reducer.canonical.stage_keys[stage];
            const int delta = (int)progress->stage_keys[stage] -
                (int)pre_spend_keys;
            if (delta < 0 && (uint32_t)(-delta) <= spend_credit) {
                g_progress_reducer.last_stage_keys[slot][stage] =
                    pre_spend_keys;
                g_progress_reducer.stage_keys_seen[slot] |= bit;
            } else if (delta > 0 || delta < -(int)spend_credit) {
                clear_small_key_door_spend_credit_locked(slot, stage);
            }
        }
    }
    // A delayed-receipt catch-up window applies to the first fresh sample at
    // or after its proven award sequence. If this sample cannot identify that
    // reward's stage, retire it now; an even later stage sample must not reuse
    // the one-shot authorization.
    for (uint8_t i = 0u; i < BLUEWAKE_COOP_PROGRESS_STAGES; ++i) {
        if (!g_key_reward_catchup_pending[slot][i] ||
            sequence < g_key_progress_auth.reward_after_sequences[slot][i])
            continue;
        if (!progress_stage_mapping_valid ||
            memcmp(progress->switch_stage_name,
                   g_key_progress_auth.reward_stage_names[slot][i],
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            clear_small_key_reward_credit_locked(slot, i);
    }

    uint8_t authorized_stage = UINT8_MAX;
    uint8_t stage_credit_index = UINT8_MAX;
    uint16_t* stage_credit_count = NULL;
    uint64_t expected_after_sequence = 0u;
    uint8_t expected_after_stage_keys = 0u;
    if (progress_stage_mapping_valid &&
        progress->switch_save_slot < BLUEWAKE_COOP_PROGRESS_STAGES &&
        bluewake_coop_stage_name_valid(progress->switch_stage_name)) {
        authorized_stage = progress->switch_save_slot;
        for (uint8_t i = 0u; i < BLUEWAKE_COOP_PROGRESS_STAGES; ++i) {
            uint16_t count = g_key_progress_auth.reward_counts[slot][i];
            if (count != 0u &&
                memcmp(g_key_progress_auth.reward_stage_names[slot][i],
                       progress->switch_stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
                stage_credit_count =
                    &g_key_progress_auth.reward_counts[slot][i];
                stage_credit_index = i;
                expected_after_sequence =
                    g_key_progress_auth.reward_after_sequences[slot][i];
                expected_after_stage_keys =
                    g_key_progress_auth.reward_after_stage_keys[slot][i];
                break;
            }
        }
    }
    const bool catchup_pending = stage_credit_index <
            BLUEWAKE_COOP_PROGRESS_STAGES &&
        g_key_reward_catchup_pending[slot][stage_credit_index];
    bool first_sample_reward_baseline = false;
    if (stage_credit_count != NULL &&
        authorized_stage < BLUEWAKE_COOP_PROGRESS_STAGES &&
        (g_progress_reducer.stage_keys_seen[slot] &
         (uint16_t)(1u << authorized_stage)) == 0u &&
        g_key_progress_auth.door_spend_counts[slot][authorized_stage] == 0u &&
        *stage_credit_count != 0u &&
        expected_after_sequence != 0u &&
        sequence >= expected_after_sequence &&
        expected_after_stage_keys >= *stage_credit_count &&
        progress->stage_keys[authorized_stage] ==
            expected_after_stage_keys) {
        // The exact TBOX receipt is sufficient to reconstruct the pre-reward
        // key baseline when it arrives before this player's first accepted
        // progress sample. Seed that baseline so the reducer counts only the
        // verified reward delta, not the player's pre-existing dungeon keys.
        g_progress_reducer.last_stage_keys[slot][authorized_stage] =
            (uint8_t)(expected_after_stage_keys - *stage_credit_count);
        g_progress_reducer.stage_keys_seen[slot] |=
            (uint16_t)(1u << authorized_stage);
        g_progress_reducer.pending_door_key_refunds[slot][authorized_stage] =
            0u;
        progress->stage_key_dirty_mask |=
            (uint16_t)(1u << authorized_stage);
        first_sample_reward_baseline = true;
    }
    uint16_t positive_delta = 0u;
    uint16_t canonical_sync_mask = 0u;
    bool positive_in_wrong_stage = false;
    for (uint8_t stage = 0u; stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
        const uint16_t bit = (uint16_t)(1u << stage);
        if ((progress->stage_key_dirty_mask & bit) == 0u)
            continue;
        const bool stage_seen =
            (g_progress_reducer.stage_keys_seen[slot] & bit) != 0u;
        if (g_progress_reducer.canonical.ready == 1u &&
            progress->stage_keys[stage] ==
                g_progress_reducer.canonical.stage_keys[stage] &&
            (!stage_seen || progress->stage_keys[stage] >
                g_progress_reducer.last_stage_keys[slot][stage])) {
            // Seed this player's baseline from the exact canonical value,
            // including on its first report of this stage. No key reward is
            // minted: canonical already contains the verified team award.
            g_progress_reducer.last_stage_keys[slot][stage] =
                progress->stage_keys[stage];
            g_progress_reducer.stage_keys_seen[slot] |= bit;
            canonical_sync_mask |= bit;
            continue;
        }
        if (!stage_seen)
            continue;
        const int delta = (int)progress->stage_keys[stage] -
            (int)g_progress_reducer.last_stage_keys[slot][stage];
        if (delta > 0) {
            // A teammate may have earned this key through a verified chest
            // receipt and the server may already have projected that value
            // into this player's save. Accept only an exact match to the
            // canonical count; this syncs shared inventory without creating
            // another reward credit or permitting a client increase beyond
            // what the server has already authorized.
            if (g_progress_reducer.canonical.ready == 1u &&
                progress->stage_keys[stage] ==
                    g_progress_reducer.canonical.stage_keys[stage]) {
                canonical_sync_mask |= bit;
                continue;
            }
            if (stage != authorized_stage || stage_credit_count == NULL) {
                positive_in_wrong_stage = true;
                continue;
            }
            if ((uint32_t)positive_delta + (uint32_t)delta > UINT16_MAX) {
                positive_delta = UINT16_MAX;
                break;
            }
            positive_delta = (uint16_t)(positive_delta + (uint16_t)delta);
        }
    }
    // A progress poll can beat its typed TBOX receipt to the server. That
    // sample is clamped below, but its sequence still advances. Permit a
    // later sequence only for the first post-receipt sample; a mismatch then
    // retires the credit, so it cannot authorize a future unrelated change.
    const bool exact_reward_transition = stage_credit_count != NULL &&
        (sequence == expected_after_sequence ||
         (catchup_pending && sequence > expected_after_sequence) ||
         (first_sample_reward_baseline &&
          sequence >= expected_after_sequence)) &&
        authorized_stage < BLUEWAKE_COOP_PROGRESS_STAGES &&
        progress->stage_keys[authorized_stage] ==
            expected_after_stage_keys;
    const bool exact_reward_accepted = positive_delta != 0u &&
        exact_reward_transition && stage_credit_count != NULL &&
        positive_delta == *stage_credit_count;
    if (exact_reward_accepted) {
        *stage_credit_count =
            (uint16_t)(*stage_credit_count - positive_delta);
        if (*stage_credit_count == 0u)
            clear_small_key_reward_credit_locked(slot, stage_credit_index);
    } else if (positive_delta != 0u || positive_in_wrong_stage) {
        if (stage_credit_count != NULL)
            printf("Player %u small-key exact receipt mismatch: sequence=%llu expected_sequence=%llu stage=%u keys=%u expected_keys=%u delta=%u credits=%u exact=%u wrong_stage=%u catchup=%u first_baseline=%u dirty=%04X prior=%u.\n",
                   (unsigned)slot + 1u, (unsigned long long)sequence,
                   (unsigned long long)expected_after_sequence,
                   (unsigned)authorized_stage,
                   (unsigned)progress->stage_keys[authorized_stage],
                   (unsigned)expected_after_stage_keys,
                   (unsigned)positive_delta, (unsigned)*stage_credit_count,
                   exact_reward_transition ? 1u : 0u,
                   positive_in_wrong_stage ? 1u : 0u,
                   catchup_pending ? 1u : 0u,
                   first_sample_reward_baseline ? 1u : 0u,
                   (unsigned)progress->stage_key_dirty_mask,
                   (unsigned)g_progress_reducer.last_stage_keys[slot][authorized_stage]);
        if (stage_credit_count != NULL &&
            expected_after_sequence != 0u &&
            (sequence > expected_after_sequence ||
             progress->stage_keys[authorized_stage] >
                 expected_after_stage_keys)) {
            clear_small_key_reward_credit_locked(slot, stage_credit_index);
        }
    }
    if (catchup_pending && stage_credit_count != NULL &&
        sequence >= expected_after_sequence &&
        *stage_credit_count != 0u) {
        // The first fresh sample after the receipt did not match its exact
        // post-award transition (including a spend or unchanged count).
        // Retire this credit rather than letting a later count reuse it.
        clear_small_key_reward_credit_locked(slot, stage_credit_index);
    }
    for (uint8_t stage = 0u; stage < BLUEWAKE_COOP_PROGRESS_STAGES; ++stage) {
        const uint16_t bit = (uint16_t)(1u << stage);
        if ((g_progress_reducer.stage_keys_seen[slot] & bit) == 0u ||
            (progress->stage_key_dirty_mask & bit) == 0u)
            continue;
        const int delta = (int)progress->stage_keys[stage] -
            (int)g_progress_reducer.last_stage_keys[slot][stage];
        if (delta > 0 &&
            !(exact_reward_accepted && stage == authorized_stage) &&
            (canonical_sync_mask & bit) == 0u) {
            progress->stage_keys[stage] =
                g_progress_reducer.last_stage_keys[slot][stage];
            printf("Player %u submitted an unverified small-key increase for stage %u; rejected.\n",
                   (unsigned)slot + 1u, (unsigned)stage);
            continue;
        }
        if (delta < 0) {
            const uint16_t spend = (uint16_t)(-delta);
            uint8_t* credits =
                &g_key_progress_auth.door_spend_counts[slot][stage];
            if (spend <= *credits) {
                *credits = (uint8_t)(*credits - spend);
                door_spend_consumed = true;
                if (*credits == 0u &&
                    g_key_progress_auth.reward_counts[slot][stage] == 0u)
                    clear_small_key_reward_credit_locked(slot, stage);
                continue;
            }
            progress->stage_keys[stage] =
                g_progress_reducer.last_stage_keys[slot][stage];
            printf("Player %u submitted an unbacked key spend for stage %u; rejected.\n",
                   (unsigned)slot + 1u, (unsigned)stage);
        }
    }
    return door_spend_consumed;
}

static bool pickup_finalization_pending_locked(
    uint8_t slot, const BlueWakeCoopWorldObject* object) {
    if (object == NULL)
        return false;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS; ++i) {
        const PendingPickupProgressCommit* pending =
            &g_pending_pickup_commits[i];
        if (pending->active && pending->slot == slot &&
            pending->event.entity_id == object->entity_id &&
            pending->event.room == object->room &&
            memcmp(pending->event.stage_name, object->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return true;
    }
    return false;
}

// Disconnect releases reservations whose reward was not finalized. A
// finalized reservation remains owned by its slot until that slot reconnects
// and submits a ready progress sample, or until the server process exits.
static void release_unfinalized_pickups_locked(uint8_t slot) {
    for (uint16_t i = 0u; i < g_world_state.object_count;) {
        const BlueWakeCoopWorldObject* object = &g_world_state.objects[i];
        const uint32_t claimant = (object->value >> 8) & 0xFFu;
        if (object->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
            claimant != (uint32_t)slot + 1u ||
            object->pickup_award_receipt_committed ||
            pickup_finalization_pending_locked(slot, object)) {
            ++i;
            continue;
        }
        --g_world_state.object_count;
        if (i < g_world_state.object_count)
            memmove(&g_world_state.objects[i], &g_world_state.objects[i + 1u],
                    (g_world_state.object_count - i) *
                        sizeof(g_world_state.objects[0]));
        memset(&g_world_state.objects[g_world_state.object_count], 0,
               sizeof(g_world_state.objects[0]));
    }
}

// Capture one coherent scene view while g_state_lock is held. A wire frame
// carries one page, while the authoritative store may hold up to
// BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS records for this scene.
static bool project_world_objects_for_scene_locked(
    const BlueWakeCoopTransform* transform,
    BlueWakeCoopWorldObject* objects, uint16_t* matching_count_out) {
    if (matching_count_out != NULL)
        *matching_count_out = 0u;
    if (transform == NULL || objects == NULL || matching_count_out == NULL)
        return false;
    if (transform->active == 0u ||
        !bluewake_coop_stage_name_valid(transform->stage_name))
        return true;

    uint16_t matching_count = 0u;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &g_world_state.objects[i];
        if ((object->room == transform->room ||
             object->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED) &&
            memcmp(object->stage_name, transform->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            ++matching_count;
    }
    if (matching_count > BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS)
        return false;

    uint16_t copied = 0u;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &g_world_state.objects[i];
        if ((object->room != transform->room &&
             object->kind != BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED) ||
            memcmp(object->stage_name, transform->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        objects[copied++] = *object;
    }
    *matching_count_out = matching_count;
    return true;
}

static uint16_t world_object_page_count(uint16_t total_count) {
    const uint16_t count = (uint16_t)(
        (total_count + BLUEWAKE_COOP_WORLD_MAX_ENTITIES - 1u) /
        BLUEWAKE_COOP_WORLD_MAX_ENTITIES);
    return count == 0u ? 1u : count;
}

static uint16_t actor_snapshot_page_count(uint16_t total_count) {
    const uint16_t count = (uint16_t)(
        (total_count + BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES - 1u) /
        BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
    return count == 0u ? 1u : count;
}

static uint16_t actor_kamome_target_count(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count) {
    uint16_t count = 0u;
    for (uint16_t i = 0u; actors != NULL && i < actor_count; ++i)
        count += actors[i].kamome_target_valid != 0u ||
            actors[i].kamome_forward_target_valid != 0u ||
            actors[i].pig_target_valid != 0u ||
            actors[i].pig_feed_bait_actor_id != 0u;
    return count;
}

static bool tombstone_acknowledged_by_scene_players(
    const SceneActorCache* cache, uint16_t actor_index) {
    if (cache == NULL || actor_index >= cache->actor_count)
        return false;
    const uint8_t required_ack_mask = g_shared_frame.connected_player_mask;
    // A player elsewhere in the world must still receive this deletion when
    // they eventually enter the room. Acknowledging only current room
    // occupants lets a stale simulator copy resurrect the actor for that
    // connected player after the tombstone is retired.
    return required_ack_mask != 0u &&
        (cache->tombstone_ack_mask[actor_index] & required_ack_mask) ==
            required_ack_mask;
}

static bool scene_cache_has_actor(const SceneActorCache* cache,
                                  uint8_t shard,
                                  const uint8_t stage_name[8], int8_t room,
                                  bool active_only) {
    if (cache == NULL || stage_name == NULL)
        return false;
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        if ((!active_only || actor->active != 0u) &&
            actor->room == room &&
            memcmp(actor->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return true;
    }
    return false;
}

static bool scene_cache_has_actor_in_play_space(
    const SceneActorCache* cache, uint8_t shard,
    const uint8_t stage_name[8], int8_t room, bool active_only) {
    if (cache == NULL || stage_name == NULL)
        return false;
    BlueWakeCoopTransform scene = {0};
    scene.active = 1u;
    scene.room = room;
    memcpy(scene.stage_name, stage_name, sizeof(scene.stage_name));
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(shard, i) &&
            !scene_actor_cache_record_is_durable_tombstone(cache, i))
            continue;
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        // Boats are fanned out independently across the whole sea stage. They
        // must not make their publishing shard authoritative for ordinary
        // room-local actors in a different sea room.
        if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE)
            continue;
        if ((!active_only || actor->active != 0u) &&
            bluewake_coop_actor_snapshot_in_play_space(actor, &scene))
            return true;
    }
    return false;
}

// Find one duplicate identity for the reply-encoding diagnostic without
// reordering the actor snapshot. A fixed-width radix pass keeps this bounded
// and linear even for the largest supported frame.
static bool frame_find_duplicate_actor_id(const BlueWakeCoopFrame* frame,
                                          uint64_t* duplicate_id) {
    if (frame == NULL || duplicate_id == NULL ||
        frame->actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
        return false;

    uint64_t ids[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
    uint64_t scratch[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
    uint16_t counts[256];
    uint16_t offsets[256];
    uint64_t* source = ids;
    uint64_t* destination = scratch;
    for (uint16_t i = 0u; i < frame->actor_count; ++i)
        ids[i] = frame->actors[i].actor_id;

    for (unsigned byte = 0u; byte < sizeof(uint64_t); ++byte) {
        memset(counts, 0, sizeof(counts));
        const unsigned shift = byte * 8u;
        for (uint16_t i = 0u; i < frame->actor_count; ++i)
            ++counts[(source[i] >> shift) & 0xFFu];
        uint16_t offset = 0u;
        for (unsigned bucket = 0u; bucket < 256u; ++bucket) {
            offsets[bucket] = offset;
            offset = (uint16_t)(offset + counts[bucket]);
        }
        for (uint16_t i = 0u; i < frame->actor_count; ++i) {
            const unsigned bucket = (unsigned)((source[i] >> shift) & 0xFFu);
            destination[offsets[bucket]++] = source[i];
        }
        uint64_t* temporary = source;
        source = destination;
        destination = temporary;
    }

    for (uint16_t i = 1u; i < frame->actor_count; ++i) {
        if (source[i - 1u] == source[i]) {
            *duplicate_id = source[i];
            return true;
        }
    }
    return false;
}

// Cross-shard runtime rewards and their short-lived disappearance effects are
// accepted only when their actor ID can be recomputed from the simulator-
// reported creation identity. This prevents an unrelated local actor from
// being mistaken for the same shared birth.
static bool runtime_drop_identity_matches(
    const BlueWakeCoopActorSnapshot* actor) {
    if (actor == NULL || actor->actor_id == 0u ||
        (actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE &&
         actor->profile_name != BLUEWAKE_COOP_DISAPPEAR_PROFILE) ||
        actor->runtime_created != 1u || actor->parent_is_root > 1u ||
        actor->parent_is_root != (actor->parent_actor_id == 0u))
        return false;

    const uint64_t signature = actor->parent_is_root != 0u
        ? bluewake_coop_runtime_actor_id(
              actor->stage_name, actor->spawn_room, actor->profile_name,
              actor->parameters, actor->spawn_position_bits)
        : bluewake_coop_runtime_child_signature_id(
              actor->parent_actor_id, actor->stage_name, actor->spawn_room,
              actor->profile_name, actor->parameters,
              actor->spawn_position_bits);
    return signature != 0u && actor->actor_id ==
        bluewake_coop_runtime_actor_instance_id(
            signature, actor->runtime_spawn_ordinal);
}

// Only actual item actors can back pickup claims. Keep this narrower than
// the cross-shard presentation relay, which also carries DISAPPEAR effects.
static bool runtime_item_identity_matches(
    const BlueWakeCoopActorSnapshot* actor) {
    return actor != NULL &&
        actor->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
        runtime_drop_identity_matches(actor);
}

// Caller holds g_state_lock. Keep restored drops until a durable pickup claim
// is committed; transient publisher disconnects and missing actor polls do not
// erase them.
static bool runtime_reward_has_committed_pickup_locked(
    const BlueWakeCoopActorSnapshot* actor);

static bool refresh_runtime_reward_ledger_locked(void) {
    bool added_reward = false;
    for (uint16_t i = 0u; i < g_runtime_reward_drops.count;) {
        if (!runtime_reward_has_committed_pickup_locked(
                &g_runtime_reward_drops.records[i])) {
            ++i;
            continue;
        }
        --g_runtime_reward_drops.count;
        if (i < g_runtime_reward_drops.count)
            memmove(&g_runtime_reward_drops.records[i],
                    &g_runtime_reward_drops.records[i + 1u],
                    (g_runtime_reward_drops.count - i) *
                        sizeof(g_runtime_reward_drops.records[0]));
        memset(&g_runtime_reward_drops.records[g_runtime_reward_drops.count],
               0, sizeof(g_runtime_reward_drops.records[0]));
    }

    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t actor_index = 0u;
             actor_index < cache->actor_count; ++actor_index) {
            const BlueWakeCoopActorSnapshot* actor =
                &cache->actors[actor_index];
            if (actor->active == 0u || actor->profile_name !=
                    BLUEWAKE_COOP_ITEM_PROFILE ||
                actor->carrier_player != 0u || actor->carry_prop != 0u ||
                actor->carrier_offset_valid != 0u ||
                !bluewake_coop_actor_snapshot_valid(actor) ||
                !runtime_item_identity_matches(actor) ||
                runtime_reward_has_committed_pickup_locked(actor))
                continue;
            uint16_t existing = 0u;
            for (; existing < g_runtime_reward_drops.count; ++existing)
                if (g_runtime_reward_drops.records[existing].actor_id ==
                        actor->actor_id)
                    break;
            if (existing == g_runtime_reward_drops.count) {
                if (g_runtime_reward_drops.count >=
                        BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY) {
                    printf("Runtime reward persistence ledger is full; drop %016llX is not durable.\n",
                           (unsigned long long)actor->actor_id);
                    continue;
                }
                ++g_runtime_reward_drops.count;
                added_reward = true;
            }
            g_runtime_reward_drops.records[existing] = *actor;
            g_runtime_reward_drops.records[existing].runtime_birth_token = 0u;
        }
    }
    return added_reward;
}

static bool runtime_reward_has_committed_pickup_locked(
    const BlueWakeCoopActorSnapshot* actor) {
    if (actor == NULL) return false;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &g_world_state.objects[i];
        if ((object->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM ||
             (object->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
              object->pickup_award_receipt_committed)) &&
            object->entity_id == actor->actor_id &&
            object->room == actor->room &&
            memcmp(object->stage_name, actor->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return true;
    }
    return false;
}

static bool frame_has_actor_id(const BlueWakeCoopFrame* frame,
                               uint64_t actor_id) {
    if (frame == NULL || actor_id == 0u)
        return false;
    for (uint16_t i = 0u; i < frame->actor_count; ++i)
        if (frame->actors[i].actor_id == actor_id)
            return true;
    return false;
}

static void append_scene_runtime_drops(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform,
    uint8_t source_shard, uint8_t player_slot) {
    if (frame == NULL || transform == NULL || transform->active == 0u ||
        source_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS ||
        player_slot >= BLUEWAKE_COOP_PLAYERS ||
        frame->actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
        return;

    uint32_t total_slots = 0u;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (actor_shard_connected(shard))
            total_slots += g_scene_actor_caches[shard].actor_count;
    }
    if (total_slots == 0u)
        return;

    uint32_t cursor = g_scene_runtime_drop_cursor[player_slot] % total_slots;
    uint32_t next_cursor = cursor;
    uint16_t appended_drops = 0u;
    // Scene authority remains unchanged for ordinary AI actors. Runtime
    // rewards and disappearance effects are exceptions: an enemy may die on
    // another player's shard, which alone creates those actors.
    for (uint32_t visited = 0u; visited < total_slots; ++visited) {
        uint32_t flat_slot = (cursor + visited) % total_slots;
        uint8_t shard = 0u;
        for (; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
            if (!actor_shard_connected(shard))
                continue;
            const uint32_t shard_count =
                g_scene_actor_caches[shard].actor_count;
            if (flat_slot < shard_count)
                break;
            flat_slot -= shard_count;
        }
        if (shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS)
            break;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        const uint16_t i = (uint16_t)flat_slot;
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        const bool restored_reward =
            cache->publisher_kind[i] == kSceneActorPublisherNone &&
            actor->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
            actor->carrier_player == 0u && actor->carry_prop == 0u &&
            actor->carrier_offset_valid == 0u &&
            runtime_item_identity_matches(actor) &&
            !runtime_reward_has_committed_pickup_locked(actor);
        if (!scene_actor_cache_record_is_current(shard, i) &&
            !restored_reward)
            continue;
        if (actor->active == 0u || cache->suspended[i] != 0u ||
            (actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE &&
             actor->profile_name != BLUEWAKE_COOP_DISAPPEAR_PROFILE) ||
            actor->runtime_created != 1u ||
            actor->room != transform->room ||
            memcmp(actor->stage_name, transform->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            !runtime_drop_identity_matches(actor) ||
            (actor->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
             (actor->carrier_player != 0u || actor->carry_prop != 0u ||
              actor->carrier_offset_valid != 0u)) ||
            frame_has_actor_id(frame, actor->actor_id) ||
            frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
            continue;
        frame->actors[frame->actor_count++] = *actor;
        ++appended_drops;
        next_cursor = (cursor + visited + 1u) % total_slots;
        if (appended_drops >= kSceneRuntimeDropReserve)
            break;
    }
    if (appended_drops != 0u)
        g_scene_runtime_drop_cursor[player_slot] = next_cursor;
}

// A pickup reservation is the server's first shared indication that a
// runtime reward is being collected. The creating shard can keep reporting
// its cached item as active until its next actor publication; without this
// projection, another player's outgoing frame can resurrect the drop between
// the pickup event and that publication. Emit an inactive actor snapshot for
// every reserved/claimed runtime item so replicas observe the removal at the
// same time as the shared pickup state.
static void append_world_runtime_pickup_tombstones_locked(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform,
    uint8_t scene_owner_slot, uint32_t scene_ownership_epoch) {
    if (frame == NULL || transform == NULL || transform->active == 0u)
        return;

    for (uint16_t object_index = 0u;
         object_index < g_world_state.object_count; ++object_index) {
        const BlueWakeCoopWorldObject* object =
            &g_world_state.objects[object_index];
        if ((object->kind != BLUEWAKE_COOP_WORLD_PICKUP_RESERVED &&
             object->kind != BLUEWAKE_COOP_WORLD_PICKUP_CLAIM) ||
            object->entity_id == 0u || object->room != transform->room ||
            memcmp(object->stage_name, transform->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;

        const uint8_t item_id =
            (uint8_t)BLUEWAKE_COOP_PICKUP_ITEM_VALUE(object->value);
        const BlueWakeCoopActorSnapshot* cached_item = NULL;
        for (uint8_t shard = 0u;
             shard < BLUEWAKE_COOP_SIMULATOR_SHARDS && cached_item == NULL;
             ++shard) {
            if (!actor_shard_connected(shard))
                continue;
            const SceneActorCache* cache = &g_scene_actor_caches[shard];
            for (uint16_t actor_index = 0u;
                 actor_index < cache->actor_count; ++actor_index) {
                if (!scene_actor_cache_record_is_current(shard, actor_index) ||
                    cache->suspended[actor_index] != 0u)
                    continue;
                const BlueWakeCoopActorSnapshot* actor =
                    &cache->actors[actor_index];
                if (actor->actor_id == object->entity_id &&
                    actor->active != 0u &&
                    actor->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
                    actor->runtime_created == 1u &&
                    actor->room == object->room &&
                    (actor->parameters & 0xFFu) == item_id &&
                    runtime_item_identity_matches(actor) &&
                    memcmp(actor->stage_name, object->stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
                    cached_item = actor;
                    break;
                }
            }
        }
        if (cached_item == NULL)
            continue;

        uint16_t frame_index = 0u;
        while (frame_index < frame->actor_count &&
               frame->actors[frame_index].actor_id != object->entity_id)
            ++frame_index;
        const bool frame_actor_found = frame_index < frame->actor_count;
        // Preserve the epoch already assigned to this frame actor. The helper
        // runs after the general owner/epoch pass, while cached scene copies
        // may still carry epoch zero (or an older epoch). If the actor was not
        // otherwise projected, derive metadata from its per-actor carry owner
        // or the current scene authority below.
        uint8_t owner_slot = scene_owner_slot;
        uint32_t ownership_epoch = scene_ownership_epoch;
        if (frame_actor_found) {
            owner_slot = frame->actors[frame_index].owner_slot;
            ownership_epoch = frame->actors[frame_index].ownership_epoch;
        } else {
            const ActorCarryAuthority* carried =
                actor_carry_authority_find(object->entity_id);
            if (carried != NULL) {
                owner_slot = carried->publisher_slot;
                ownership_epoch = carried->ownership_epoch;
            }
        }
        if (frame_index == frame->actor_count &&
            frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
            continue;
        if (frame_index == frame->actor_count)
            ++frame->actor_count;

        BlueWakeCoopActorSnapshot tombstone = *cached_item;
        tombstone.active = 0u;
        tombstone.carrier_player = 0u;
        tombstone.carrier_offset_valid = 0u;
        tombstone.owner_slot = owner_slot;
        tombstone.ownership_epoch = ownership_epoch;
        if (tombstone.revision != UINT32_MAX)
            ++tombstone.revision;
        frame->actors[frame_index] = tombstone;
    }
}

// Carrying changes a placed actor's live transform, but the ordinary scene
// source can still hold another player's untouched ground copy. Prefer the
// authenticated carrier's snapshot for this exact scene, replacing that
// stale copy (or adding the actor if the source did not have it).
static bool actor_snapshot_shares_play_space(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* transform) {
    if (actor == NULL || transform == NULL)
        return false;
    BlueWakeCoopTransform actor_scene = {0};
    actor_scene.active = 1u;
    actor_scene.room = actor->room;
    memcpy(actor_scene.stage_name, actor->stage_name,
           sizeof(actor_scene.stage_name));
    return bluewake_coop_transforms_share_play_space(
        &actor_scene, transform);
}

static void append_scene_carried_actors(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform) {
    if (frame == NULL || transform == NULL || transform->active == 0u)
        return;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_PLAYERS; ++shard) {
        if (!actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i) ||
                cache->suspended[i] != 0u ||
                cache->publisher_kind[i] != kSceneActorPublisherPlayer ||
                cache->revision_generation[i] !=
                    g_connection_generation[shard])
                continue;
            const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
            if (actor->active == 0u || actor->actor_id == 0u ||
                actor->carrier_player != (uint8_t)(shard + 1u) ||
                actor->room != transform->room ||
                memcmp(actor->stage_name, transform->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
                continue;

            bool projected = false;
            for (uint16_t j = 0u; j < frame->actor_count; ++j) {
                if (frame->actors[j].actor_id != actor->actor_id)
                    continue;
                frame->actors[j] = *actor;
                projected = true;
                break;
            }
            if (!projected && frame->actor_count <
                    BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
                frame->actors[frame->actor_count++] = *actor;
        }
    }

    // Keep the last holder's live pose authoritative after release as well.
    // The cache overlay above covers active grabs; this retained handoff is
    // what prevents a stale placed scene copy from restoring the old pose.
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY; ++i) {
        const ActorCarryAuthority* authority =
            &g_actor_carry_authorities[i];
        const BlueWakeCoopActorSnapshot* actor = &authority->actor;
        if (g_server_trace_carry_actor_id != 0u &&
            server_carry_trace_enabled() &&
            actor->actor_id == g_server_trace_carry_actor_id) {
            static unsigned projection_trace_reports;
            if (projection_trace_reports < 64u) {
                ++projection_trace_reports;
                uint8_t destination_slot = UINT8_MAX;
                for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
                    if (transform == &g_shared_frame.transforms[slot]) {
                        destination_slot = slot;
                        break;
                    }
                server_log_message(stdout,
                    "[player-carry-project] destination=%u "
                    "player-scene=%.8s/%d actor=%.8s/%d id=%016llX "
                    "active=%u carrier=%u authority=%u held=%u\n",
                    destination_slot == UINT8_MAX ? 0u
                        : (unsigned)destination_slot + 1u,
                    transform->stage_name, (int)transform->room,
                    actor->stage_name, (int)actor->room,
                    (unsigned long long)actor->actor_id,
                    (unsigned)actor->active,
                    (unsigned)actor->carrier_player,
                    authority->valid ? 1u : 0u, (unsigned)authority->held);
            }
        }
        if (!authority->valid || actor->active == 0u ||
            actor->actor_id == 0u ||
            !actor_snapshot_shares_play_space(actor, transform))
            continue;
        bool projected = false;
        for (uint16_t j = 0u; j < frame->actor_count; ++j) {
            if (frame->actors[j].actor_id != actor->actor_id)
                continue;
            frame->actors[j] = *actor;
            projected = true;
            break;
        }
        if (!projected && frame->actor_count <
                BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
            frame->actors[frame->actor_count++] = *actor;
    }
}

static bool scene_cache_has_owned_ship(const SceneActorCache* cache,
                                       uint8_t shard, uint8_t owner_player) {
    static const uint8_t sea_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', 0u};
    if (cache == NULL || owner_player == 0u ||
        owner_player > BLUEWAKE_COOP_PLAYERS)
        return false;
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
            actor->active != 0u && actor->owner_player == owner_player &&
            actor->runtime_created == 1u &&
            actor->runtime_spawn_ordinal == (uint16_t)(owner_player - 1u) &&
            memcmp(actor->stage_name, sea_stage, sizeof(sea_stage)) == 0)
            return true;
    }
    return false;
}

static bool scene_cache_has_owned_ship_in_room(
    const SceneActorCache* cache, uint8_t shard, uint8_t owner_player,
    const BlueWakeCoopTransform* rider) {
    static const uint8_t sea_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', 0u};
    if (cache == NULL || !bluewake_coop_transform_is_at_sea(rider) ||
        owner_player == 0u || owner_player > BLUEWAKE_COOP_PLAYERS)
        return false;
    float rider_x = 0.0f;
    float rider_z = 0.0f;
    memcpy(&rider_x, &rider->position_bits[0], sizeof(rider_x));
    memcpy(&rider_z, &rider->position_bits[2], sizeof(rider_z));
    if (!isfinite(rider_x) || !isfinite(rider_z))
        return false;
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
            actor->active != 0u && actor->owner_player == owner_player &&
            actor->runtime_created == 1u &&
            actor->runtime_spawn_ordinal ==
                (uint16_t)(owner_player - 1u) &&
            memcmp(actor->stage_name, sea_stage, sizeof(sea_stage)) == 0 &&
            memcmp(actor->stage_name, rider->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            float ship_x = 0.0f;
            float ship_z = 0.0f;
            memcpy(&ship_x, &actor->position_bits[0], sizeof(ship_x));
            memcpy(&ship_z, &actor->position_bits[2], sizeof(ship_z));
            if (!isfinite(ship_x) || !isfinite(ship_z))
                continue;
            const double dx = (double)rider_x - ship_x;
            const double dz = (double)rider_z - ship_z;
            // Match the rendered client's remote-boat boarding candidate
            // radius. A same-stage boat elsewhere cannot authorize a ride.
            if (dx * dx + dz * dz <= 1000.0 * 1000.0)
                return true;
        }
    }
    return false;
}

static bool actor_has_shared_enemy_state(uint16_t profile_name) {
    return bluewake_coop_actor_profile_has_shared_enemy_state(profile_name);
}

static bool actor_has_shared_kamome_behavior_state(
    const BlueWakeCoopActorSnapshot* actor) {
    return actor != NULL && actor->active != 0u &&
        actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        actor->runtime_created == 0u && actor->parent_is_root == 1u &&
        actor->parent_actor_id == 0u &&
        (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION) != 0u;
}

// Several independent game shards may observe the same placed enemy. Only
// one shard supplies its transform/AI state, but a hit on another player's
// copy must still lower canonical health. Merge only a stable, set-file actor
// identity; runtime-created actors can have ambiguous birth ordinals.
static bool same_placed_shared_enemy(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL && first->actor_id != 0u &&
        first->actor_id == second->actor_id &&
        actor_has_shared_enemy_state(first->profile_name) &&
        first->profile_name == second->profile_name &&
        first->runtime_created == 0u && second->runtime_created == 0u &&
        first->parent_is_root == 1u && second->parent_is_root == 1u &&
        first->parent_actor_id == 0u && second->parent_actor_id == 0u &&
        first->parameters == second->parameters &&
        first->spawn_room == second->spawn_room &&
        first->room == second->room &&
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0;
}

static bool same_placed_enemy_identity(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL && first->actor_id != 0u &&
        first->actor_id == second->actor_id &&
        actor_has_shared_enemy_state(first->profile_name) &&
        first->profile_name == second->profile_name &&
        first->runtime_created == 0u && second->runtime_created == 0u &&
        first->parent_is_root == 1u && second->parent_is_root == 1u &&
        first->parent_actor_id == 0u && second->parent_actor_id == 0u &&
        first->parameters == second->parameters &&
        first->spawn_room == second->spawn_room &&
        first->room == second->room &&
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0;
}

static bool placed_bokoblin_tombstone_has_terminal_death(
    const BlueWakeCoopActorSnapshot* actor) {
    return actor != NULL && actor->active == 0u &&
        actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
        actor->runtime_created == 0u && actor->max_health > 0 &&
        actor->health == 0 &&
        (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION) != 0u &&
        (actor->bokoblin_action == 20 || actor->bokoblin_action == 22 ||
         actor->bokoblin_action == 0) &&
        (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH) != 0u &&
        (actor->bokoblin_death_reaction_state == 1u ||
         actor->bokoblin_death_reaction_state == 2u);
}

static bool same_placed_shared_kamome(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    BlueWakeCoopTransform first_scene = {0};
    if (first != NULL) {
        first_scene.active = 1u;
        first_scene.room = first->room;
        memcpy(first_scene.stage_name, first->stage_name,
               sizeof(first_scene.stage_name));
    }
    return first != NULL && second != NULL && first->actor_id != 0u &&
        first->actor_id == second->actor_id &&
        first->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        second->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        first->runtime_created == 0u && second->runtime_created == 0u &&
        first->parent_is_root == 1u && second->parent_is_root == 1u &&
        first->parent_actor_id == 0u && second->parent_actor_id == 0u &&
        first->parameters == second->parameters &&
        first->spawn_room == second->spawn_room &&
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0 &&
        bluewake_coop_actor_snapshot_in_play_space(second, &first_scene);
}

static bool same_placed_shared_pig(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL && first->actor_id != 0u &&
        first->actor_id == second->actor_id &&
        first->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
        second->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
        first->runtime_created == 0u && second->runtime_created == 0u &&
        first->parent_is_root == 1u && second->parent_is_root == 1u &&
        first->parent_actor_id == 0u && second->parent_actor_id == 0u &&
        first->parameters == second->parameters &&
        first->spawn_room == second->spawn_room &&
        first->room == second->room &&
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0;
}

static bool same_placed_shared_pig_feed_bait(
    const BlueWakeCoopActorSnapshot* incoming_bait,
    const BlueWakeCoopActorSnapshot* cached_bait,
    const SceneActorCache* cached_scene, uint8_t cached_scene_shard,
    const BlueWakeCoopActorSnapshot* incoming_actors,
    uint16_t incoming_actor_count) {
    if (incoming_bait == NULL || cached_bait == NULL ||
        cached_scene == NULL || incoming_actors == NULL ||
        incoming_bait->active == 0u || cached_bait->active == 0u ||
        incoming_bait->profile_name != BLUEWAKE_COOP_ESA_PROFILE ||
        cached_bait->profile_name != BLUEWAKE_COOP_ESA_PROFILE ||
        incoming_bait->actor_id == 0u ||
        incoming_bait->actor_id != cached_bait->actor_id ||
        incoming_bait->runtime_created != 0u ||
        cached_bait->runtime_created != 0u ||
        incoming_bait->parent_is_root != 1u ||
        cached_bait->parent_is_root != 1u ||
        incoming_bait->parent_actor_id != 0u ||
        cached_bait->parent_actor_id != 0u ||
        incoming_bait->parameters != cached_bait->parameters ||
        incoming_bait->room != cached_bait->room ||
        incoming_bait->spawn_room != cached_bait->spawn_room ||
        memcmp(incoming_bait->stage_name, cached_bait->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
        memcmp(incoming_bait->spawn_position_bits,
               cached_bait->spawn_position_bits,
               sizeof(incoming_bait->spawn_position_bits)) != 0)
        return false;

    for (uint16_t incoming_index = 0u;
         incoming_index < incoming_actor_count; ++incoming_index) {
        const BlueWakeCoopActorSnapshot* incoming_pig =
            &incoming_actors[incoming_index];
        if (incoming_pig->active == 0u ||
            incoming_pig->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
            incoming_pig->pig_feed_bait_actor_id != incoming_bait->actor_id)
            continue;
        for (uint16_t cached_index = 0u;
             cached_index < cached_scene->actor_count; ++cached_index) {
            if (!scene_actor_cache_record_is_current(
                    cached_scene_shard, cached_index))
                continue;
            const BlueWakeCoopActorSnapshot* cached_pig =
                &cached_scene->actors[cached_index];
            if (cached_scene->suspended[cached_index] == 0u &&
                cached_pig->active != 0u &&
                cached_pig->pig_feed_bait_actor_id == incoming_bait->actor_id &&
                same_placed_shared_pig(incoming_pig, cached_pig))
                return true;
        }
    }
    return false;
}

static bool scene_has_pig_tombstone(const BlueWakeCoopActorSnapshot* pig) {
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (candidate->active == 0u && cache->suspended[i] == 0u &&
                cache->tombstone_sequence[i] != 0u &&
                candidate->actor_id == pig->actor_id &&
                candidate->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
                candidate->room == pig->room &&
                memcmp(candidate->stage_name, pig->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
                return true;
        }
    }
    return false;
}

static void merge_placed_pig_state(
    BlueWakeCoopActorSnapshot* authoritative, uint8_t source_shard) {
    if (authoritative == NULL || authoritative->active == 0u ||
        authoritative->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
        authoritative->runtime_created != 0u ||
        source_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS ||
        scene_has_pig_tombstone(authoritative))
        return;
    const SceneActorCache* source = &g_scene_actor_caches[source_shard];
    uint64_t newest_sequence = 0u;
    for (uint16_t i = 0u; i < source->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(source_shard, i))
            continue;
        if (source->actors[i].actor_id == authoritative->actor_id) {
            if (source->suspended[i] != 0u || source->actors[i].active == 0u)
                return;
            newest_sequence = source->observation_sequence[i];
            break;
        }
    }
    const BlueWakeCoopActorSnapshot* newest = authoritative;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (cache->suspended[i] != 0u || candidate->active == 0u ||
                !same_placed_shared_pig(authoritative, candidate) ||
                cache->observation_sequence[i] <= newest_sequence)
                continue;
            newest = candidate;
            newest_sequence = cache->observation_sequence[i];
        }
    }
    if (newest != authoritative) {
        // Actor id and spawn signature are identical; use the newest complete
        // valid pig snapshot so movement and pig-specific behavior stay paired.
        *authoritative = *newest;
    }
}

static bool same_placed_movebox(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL &&
        first->active != 0u && second->active != 0u &&
        first->runtime_created == 0u && second->runtime_created == 0u &&
        first->profile_name == BLUEWAKE_COOP_MOVEBOX_PROFILE &&
        second->profile_name == BLUEWAKE_COOP_MOVEBOX_PROFILE &&
        first->parent_is_root == 1u && second->parent_is_root == 1u &&
        first->parent_actor_id == 0u && second->parent_actor_id == 0u &&
        first->actor_id == second->actor_id &&
        first->parameters == second->parameters &&
        first->room == second->room && first->spawn_room == second->spawn_room &&
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0;
}

static bool server_movebox_trace_enabled(void) {
    const char* value = getenv("BLUEWAKE_COOP_TRACE_MOVEBOX");
    return value != NULL && value[0] == '1' && value[1] == '\0';
}

static uint8_t scene_actor_publisher_player(
    uint8_t shard, uint8_t publisher_kind) {
    if (shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS)
        return 0u;
    if (publisher_kind == kSceneActorPublisherPlayer &&
        shard < BLUEWAKE_COOP_PLAYERS)
        return (uint8_t)(shard + 1u);
    if (publisher_kind == kSceneActorPublisherSimulator &&
        g_simulator_followed_slots[shard] < BLUEWAKE_COOP_PLAYERS)
        return (uint8_t)(g_simulator_followed_slots[shard] + 1u);
    return 0u;
}

static bool placed_movebox_transform_changed(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL &&
        (memcmp(first->position_bits, second->position_bits,
                sizeof(first->position_bits)) != 0 ||
         memcmp(first->speed_bits, second->speed_bits,
                sizeof(first->speed_bits)) != 0 ||
         first->speed_f_bits != second->speed_f_bits ||
         memcmp(first->current_angles, second->current_angles,
                sizeof(first->current_angles)) != 0 ||
         memcmp(first->shape_angles, second->shape_angles,
                sizeof(first->shape_angles)) != 0 ||
         first->movebox_mode != second->movebox_mode ||
         first->movebox_afloat_phase != second->movebox_afloat_phase ||
         first->movebox_path_x != second->movebox_path_x ||
         first->movebox_path_z != second->movebox_path_z ||
         first->movebox_walk_rate_bits != second->movebox_walk_rate_bits ||
         first->movebox_walk_direction != second->movebox_walk_direction ||
         first->movebox_walk_frames != second->movebox_walk_frames ||
         first->movebox_land_delay != second->movebox_land_delay);
}

// Movebox movement is driven by the local Link's retail push callback. A
// room-level scene owner may not be the player who just pushed this exact
// placed box, so publish the newest authenticated observation for that stable
// placement while leaving authority for every other room actor unchanged.
static void merge_placed_movebox_transform(
    BlueWakeCoopActorSnapshot* authoritative, uint8_t source_shard) {
    if (authoritative == NULL || authoritative->active == 0u ||
        authoritative->profile_name != BLUEWAKE_COOP_MOVEBOX_PROFILE ||
        authoritative->runtime_created != 0u ||
        authoritative->parent_is_root != 1u ||
        authoritative->parent_actor_id != 0u ||
        source_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS)
        return;

    const SceneActorCache* source = &g_scene_actor_caches[source_shard];
    uint64_t newest_change_sequence = 0u;
    uint8_t newest_owner_player = authoritative->owner_player;
    for (uint16_t i = 0u; i < source->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(source_shard, i))
            continue;
        if (source->actors[i].actor_id == authoritative->actor_id) {
            if (source->suspended[i] != 0u ||
                source->actors[i].active == 0u)
                return;
            newest_change_sequence = source->movebox_change_sequence[i];
            if (newest_change_sequence != 0u)
                newest_owner_player = scene_actor_publisher_player(
                    (uint8_t)source_shard, source->publisher_kind[i]);
            break;
        }
    }

    const BlueWakeCoopActorSnapshot* newest = authoritative;
    uint8_t newest_shard = (uint8_t)source_shard;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (!actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i) ||
                cache->suspended[i] != 0u)
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (!same_placed_movebox(authoritative, candidate) ||
                cache->movebox_change_sequence[i] <=
                    newest_change_sequence)
                continue;
            newest = candidate;
            newest_shard = shard;
            newest_change_sequence = cache->movebox_change_sequence[i];
            newest_owner_player = scene_actor_publisher_player(
                shard, cache->publisher_kind[i]);
        }
    }
    if (newest != authoritative) {
        static unsigned movebox_projection_reports;
        if (server_movebox_trace_enabled() &&
            movebox_projection_reports < 128u) {
            ++movebox_projection_reports;
            printf("[coop-movebox-relay] event=project source=%u changed=%u "
                   "id=%016llX seq=%llu stage=%.8s room=%u "
                   "base=%08X,%08X,%08X out=%08X,%08X,%08X\n",
                   (unsigned)source_shard + 1u,
                   (unsigned)newest_shard + 1u,
                   (unsigned long long)authoritative->actor_id,
                   (unsigned long long)newest_change_sequence,
                   (const char*)authoritative->stage_name,
                   (unsigned)authoritative->room,
                   (unsigned)authoritative->position_bits[0],
                   (unsigned)authoritative->position_bits[1],
                   (unsigned)authoritative->position_bits[2],
                   (unsigned)newest->position_bits[0],
                   (unsigned)newest->position_bits[1],
                   (unsigned)newest->position_bits[2]);
        }
        // Keep the room authority's identity/revision fence. Only the actual
        // movable pose and velocity come from the player that changed it.
        memcpy(authoritative->position_bits, newest->position_bits,
               sizeof(authoritative->position_bits));
        memcpy(authoritative->speed_bits, newest->speed_bits,
               sizeof(authoritative->speed_bits));
        authoritative->speed_f_bits = newest->speed_f_bits;
        memcpy(authoritative->current_angles, newest->current_angles,
               sizeof(authoritative->current_angles));
        memcpy(authoritative->shape_angles, newest->shape_angles,
               sizeof(authoritative->shape_angles));
        authoritative->state_flags = (uint8_t)(
            (authoritative->state_flags &
             (uint8_t)~BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME) |
            (newest->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME));
        authoritative->movebox_mode = newest->movebox_mode;
        authoritative->movebox_afloat_phase =
            newest->movebox_afloat_phase;
        authoritative->movebox_path_x = newest->movebox_path_x;
        authoritative->movebox_path_z = newest->movebox_path_z;
        authoritative->movebox_walk_rate_bits =
            newest->movebox_walk_rate_bits;
        authoritative->movebox_walk_direction =
            newest->movebox_walk_direction;
        authoritative->movebox_walk_frames = newest->movebox_walk_frames;
        authoritative->movebox_land_delay = newest->movebox_land_delay;
    }
    // Once a player moves a placed box, make that publisher the sole idle
    // MoveBG executor on every replica. Other clients still execute retail
    // push/pull while their own Link is in contact, but otherwise apply this
    // pose instead of advancing a second independent box simulation.
    if (newest_change_sequence != 0u && newest_owner_player != 0u) {
        authoritative->owner_player = newest_owner_player;
        static unsigned movebox_owner_reports;
        if (server_movebox_trace_enabled() &&
            movebox_owner_reports < 128u) {
            ++movebox_owner_reports;
            printf("[coop-movebox-relay] event=owner source=%u changed=%u "
                   "seq=%llu player=%u id=%016llX stage=%.8s room=%u "
                   "pos=%08X,%08X,%08X\n",
                   (unsigned)source_shard + 1u,
                   (unsigned)newest_shard + 1u,
                   (unsigned long long)newest_change_sequence,
                   (unsigned)newest_owner_player,
                   (unsigned long long)authoritative->actor_id,
                   (const char*)authoritative->stage_name,
                   (unsigned)authoritative->room,
                   (unsigned)authoritative->position_bits[0],
                   (unsigned)authoritative->position_bits[1],
                   (unsigned)authoritative->position_bits[2]);
        }
    }
}

static uint64_t next_kamome_state_sequence(void) {
    if (g_kamome_state_sequence != UINT64_MAX)
        ++g_kamome_state_sequence;
    if (g_kamome_state_sequence == 0u)
        g_kamome_state_sequence = 1u;
    return g_kamome_state_sequence;
}

static void copy_shared_enemy_behavior_state(
    BlueWakeCoopActorSnapshot* destination,
    const BlueWakeCoopActorSnapshot* source) {
    if (destination == NULL || source == NULL)
        return;
    const uint32_t revision = destination->revision;
    uint32_t position_bits[3];
    uint32_t speed_bits[3];
    int16_t current_angles[3];
    int16_t shape_angles[3];
    const uint32_t speed_f_bits = destination->speed_f_bits;
    const int8_t max_health = destination->max_health;
    const int8_t health = destination->health;
    memcpy(position_bits, destination->position_bits, sizeof(position_bits));
    memcpy(speed_bits, destination->speed_bits, sizeof(speed_bits));
    memcpy(current_angles, destination->current_angles,
           sizeof(current_angles));
    memcpy(shape_angles, destination->shape_angles, sizeof(shape_angles));
    *destination = *source;
    destination->revision = revision;
    memcpy(destination->position_bits, position_bits, sizeof(position_bits));
    memcpy(destination->speed_bits, speed_bits, sizeof(speed_bits));
    memcpy(destination->current_angles, current_angles, sizeof(current_angles));
    memcpy(destination->shape_angles, shape_angles, sizeof(shape_angles));
    destination->speed_f_bits = speed_f_bits;
    destination->max_health = max_health;
    destination->health = health;
}

static void merge_placed_shared_enemy_behavior(
    BlueWakeCoopActorSnapshot* authoritative, uint8_t source_shard) {
    if (authoritative == NULL || authoritative->active == 0u ||
        authoritative->runtime_created != 0u ||
        !actor_has_shared_enemy_state(authoritative->profile_name) ||
        source_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS)
        return;

    SceneActorCache* source_cache = &g_scene_actor_caches[source_shard];
    uint64_t newest_sequence = 0u;
    for (uint16_t i = 0u; i < source_cache->actor_count; ++i) {
        if (scene_actor_cache_record_is_current(source_shard, i) &&
            same_placed_shared_enemy(authoritative,
                                     &source_cache->actors[i])) {
            newest_sequence = source_cache->enemy_state_sequence[i];
            break;
        }
    }

    const BlueWakeCoopActorSnapshot* newest = authoritative;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (shard == source_shard || !actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (candidate->active == 0u ||
                !same_placed_shared_enemy(authoritative, candidate) ||
                candidate->max_health != authoritative->max_health ||
                candidate->max_health <= 0 || candidate->health < 0 ||
                candidate->health > candidate->max_health ||
                cache->enemy_state_sequence[i] <= newest_sequence)
                continue;
            newest = candidate;
            newest_sequence = cache->enemy_state_sequence[i];
        }
    }

    if (newest != authoritative) {
        // Share the newest action/animation/combat observation but retain the
        // selected scene authority's transform and publisher-local revision.
        // Independent copies can drift in pose while still reporting useful
        // hits or behavior transitions.
        BlueWakeCoopActorSnapshot chosen_state = *newest;
        copy_shared_enemy_behavior_state(authoritative, &chosen_state);
        // Persist this independent-shard observation in the scene cache. The
        // raw publisher snapshot remains separate so a later real behavior
        // transition from the authority can supersede it, while unchanged
        // stale polls cannot immediately undo the merge.
        for (uint16_t i = 0u; i < source_cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(source_shard, i) ||
                !same_placed_shared_enemy(authoritative,
                                          &source_cache->actors[i]))
                continue;
            copy_shared_enemy_behavior_state(&source_cache->actors[i],
                                             &chosen_state);
            source_cache->enemy_state_sequence[i] = newest_sequence;
            break;
        }
    }
}

static void merge_placed_kamome_behavior(
    BlueWakeCoopActorSnapshot* authoritative, uint8_t source_shard) {
    if (!actor_has_shared_kamome_behavior_state(authoritative) ||
        source_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS)
        return;
    const SceneActorCache* source_cache =
        &g_scene_actor_caches[source_shard];
    uint64_t newest_sequence = 0u;
    for (uint16_t i = 0u; i < source_cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(source_shard, i))
            continue;
        if (source_cache->actors[i].actor_id == authoritative->actor_id) {
            newest_sequence = source_cache->kamome_state_sequence[i];
            break;
        }
    }
    const BlueWakeCoopActorSnapshot* newest = authoritative;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (shard == source_shard)
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (!actor_has_shared_kamome_behavior_state(candidate) ||
                !same_placed_shared_kamome(authoritative, candidate) ||
                cache->kamome_state_sequence[i] <= newest_sequence)
                continue;
            newest = candidate;
            newest_sequence = cache->kamome_state_sequence[i];
        }
    }
    if (newest != authoritative) {
        // Keep the visible pose coherent with the selected behavior sample.
        // Previously only action/joint data was merged, so clients could get
        // one shard's animation over the scene authority's stale position.
        memcpy(authoritative->position_bits, newest->position_bits,
               sizeof(authoritative->position_bits));
        // Position and orientation come from one observation. Preserve the
        // matching actor velocity too; otherwise a newer bird pose is relayed
        // with the room authority's stale momentum for this frame.
        memcpy(authoritative->speed_bits, newest->speed_bits,
               sizeof(authoritative->speed_bits));
        authoritative->speed_f_bits = newest->speed_f_bits;
        memcpy(authoritative->current_angles, newest->current_angles,
               sizeof(authoritative->current_angles));
        memcpy(authoritative->shape_angles, newest->shape_angles,
               sizeof(authoritative->shape_angles));
        authoritative->animation_frame_bits = newest->animation_frame_bits;
        authoritative->kamome_animation_clip = newest->kamome_animation_clip;
        authoritative->kamome_animation_loop_mode =
            newest->kamome_animation_loop_mode;
        authoritative->kamome_animation_speed_q4_4 =
            newest->kamome_animation_speed_q4_4;
        authoritative->kamome_animation_morph_frames =
            newest->kamome_animation_morph_frames;
        authoritative->kamome_sound_animation = newest->kamome_sound_animation;
        const uint8_t animation_flags =
            BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION |
            BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME;
        authoritative->state_flags = (uint8_t)(
            (authoritative->state_flags & (uint8_t)~animation_flags) |
            (newest->state_flags & animation_flags));
        authoritative->kamome_anim_state = newest->kamome_anim_state;
        authoritative->kamome_move_state = newest->kamome_move_state;
        authoritative->kamome_joint_rotations[0] =
            newest->kamome_joint_rotations[0];
        authoritative->kamome_joint_rotations[1] =
            newest->kamome_joint_rotations[1];
        authoritative->kamome_joint_target_rotations[0] =
            newest->kamome_joint_target_rotations[0];
        authoritative->kamome_joint_target_rotations[1] =
            newest->kamome_joint_target_rotations[1];
        authoritative->kamome_target_valid =
            newest->kamome_target_valid;
        memcpy(authoritative->kamome_target_position_bits,
               newest->kamome_target_position_bits,
               sizeof(authoritative->kamome_target_position_bits));
        authoritative->kamome_forward_target_valid =
            newest->kamome_forward_target_valid;
        authoritative->kamome_forward_target_bits =
            newest->kamome_forward_target_bits;
        authoritative->state_flags |=
            BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION;
    }
}

static bool same_runtime_shared_enemy_signature(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL && first->active != 0u &&
        second->active != 0u && first->runtime_created != 0u &&
        second->runtime_created != 0u &&
        actor_has_shared_enemy_state(first->profile_name) &&
        first->profile_name == second->profile_name &&
        first->parent_is_root == 1u && second->parent_is_root == 1u &&
        first->parent_actor_id == 0u && second->parent_actor_id == 0u &&
        first->parameters == second->parameters &&
        first->spawn_room == second->spawn_room && first->room == second->room &&
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0;
}

static bool same_runtime_shared_enemy_tombstone(
    const BlueWakeCoopActorSnapshot* tombstone,
    const BlueWakeCoopActorSnapshot* active) {
    return tombstone != NULL && active != NULL && active->active != 0u &&
        tombstone->active == 0u && tombstone->actor_id != 0u &&
        tombstone->actor_id == active->actor_id &&
        tombstone->runtime_created != 0u &&
        active->runtime_created != 0u &&
        tombstone->runtime_spawn_ordinal == active->runtime_spawn_ordinal &&
        actor_has_shared_enemy_state(tombstone->profile_name) &&
        tombstone->profile_name == active->profile_name &&
        tombstone->parent_is_root == 1u && active->parent_is_root == 1u &&
        tombstone->parent_actor_id == 0u && active->parent_actor_id == 0u &&
        tombstone->parameters == active->parameters &&
        tombstone->spawn_room == active->spawn_room &&
        tombstone->room == active->room &&
        memcmp(tombstone->stage_name, active->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(tombstone->spawn_position_bits, active->spawn_position_bits,
               sizeof(tombstone->spawn_position_bits)) == 0;
}

static bool scene_has_terminal_runtime_enemy_tombstone(
    const BlueWakeCoopActorSnapshot* active) {
    if (active == NULL || active->active == 0u ||
        active->runtime_created == 0u || active->max_health <= 0)
        return false;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            const BlueWakeCoopActorSnapshot* tombstone = &cache->actors[i];
            if ((scene_actor_cache_record_is_current(shard, i) ||
                 scene_actor_cache_record_is_durable_tombstone(cache, i)) &&
                tombstone->health == 0 && tombstone->max_health > 0 &&
                same_runtime_shared_enemy_tombstone(tombstone, active))
                return true;
        }
    }
    return false;
}

static bool same_runtime_shared_kamome_signature(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    if (first == NULL || second == NULL || first->active == 0u ||
        second->active == 0u || first->runtime_created == 0u ||
        second->runtime_created == 0u ||
        first->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
        second->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
        first->parent_is_root != 1u || second->parent_is_root != 1u ||
        first->parent_actor_id != 0u || second->parent_actor_id != 0u ||
        first->parameters != second->parameters ||
        first->spawn_room != second->spawn_room ||
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) != 0)
        return false;

    BlueWakeCoopTransform scene = {0};
    scene.active = 1u;
    scene.room = first->room;
    memcpy(scene.stage_name, first->stage_name, sizeof(scene.stage_name));
    return bluewake_coop_actor_snapshot_in_play_space(second, &scene);
}

static bool same_runtime_shared_kamome_tombstone(
    const BlueWakeCoopActorSnapshot* tombstone,
    const BlueWakeCoopActorSnapshot* active) {
    return tombstone != NULL && active != NULL && tombstone->active == 0u &&
        active->active != 0u && tombstone->actor_id != 0u &&
        tombstone->actor_id == active->actor_id &&
        tombstone->runtime_created == 1u && active->runtime_created == 1u &&
        tombstone->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        active->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        tombstone->runtime_spawn_ordinal == active->runtime_spawn_ordinal &&
        tombstone->parent_is_root == 1u && active->parent_is_root == 1u &&
        tombstone->parent_actor_id == 0u && active->parent_actor_id == 0u &&
        tombstone->parameters == active->parameters &&
        tombstone->spawn_room == active->spawn_room &&
        memcmp(tombstone->stage_name, active->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(tombstone->spawn_position_bits, active->spawn_position_bits,
               sizeof(tombstone->spawn_position_bits)) == 0;
}

// Moblin spears are runtime child actors. Share only the known thrown-spear
// subtype, and only while its parent Moblin is present in the publisher cache.
static bool same_runtime_moblin_spear_signature(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL && first->active != 0u &&
        second->active != 0u && first->runtime_created == 1u &&
        second->runtime_created == 1u &&
        first->profile_name == BLUEWAKE_COOP_BOKO_PROFILE &&
        second->profile_name == BLUEWAKE_COOP_BOKO_PROFILE &&
        first->parameters == BLUEWAKE_COOP_BOKO_TYPE_MOBLIN_SPEAR &&
        second->parameters == BLUEWAKE_COOP_BOKO_TYPE_MOBLIN_SPEAR &&
        first->parent_is_root == 0u &&
        second->parent_is_root == 0u && first->parent_actor_id != 0u &&
        first->parent_actor_id == second->parent_actor_id &&
        first->runtime_spawn_ordinal == second->runtime_spawn_ordinal &&
        first->spawn_room == second->spawn_room &&
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0;
}

static bool same_runtime_shared_birth_signature(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    if (same_runtime_shared_enemy_signature(first, second))
        return true;
    return same_runtime_shared_kamome_signature(first, second) ||
        same_runtime_moblin_spear_signature(first, second);
}

static bool same_owned_ship_tombstone_respawn(
    const BlueWakeCoopActorSnapshot* tombstone,
    const BlueWakeCoopActorSnapshot* active, uint8_t owner_player) {
    return tombstone != NULL && active != NULL && owner_player >= 1u &&
        owner_player <= BLUEWAKE_COOP_PLAYERS && tombstone->active == 0u &&
        active->active != 0u && tombstone->actor_id != 0u &&
        tombstone->actor_id == active->actor_id &&
        tombstone->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
        active->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
        tombstone->runtime_created == 1u && active->runtime_created == 1u &&
        tombstone->owner_player == owner_player &&
        active->owner_player == owner_player &&
        tombstone->runtime_spawn_ordinal == (uint16_t)(owner_player - 1u) &&
        active->runtime_spawn_ordinal == (uint16_t)(owner_player - 1u) &&
        tombstone->parent_is_root == 1u && active->parent_is_root == 1u &&
        tombstone->parent_actor_id == 0u && active->parent_actor_id == 0u &&
        tombstone->revision < active->revision &&
        tombstone->parameters == active->parameters &&
        tombstone->spawn_room == active->spawn_room &&
        memcmp(tombstone->stage_name, active->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(tombstone->spawn_position_bits, active->spawn_position_bits,
               sizeof(tombstone->spawn_position_bits)) == 0;
}

static bool runtime_enemy_distance_squared(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second, double* distance_squared_out) {
    if (first == NULL || second == NULL || distance_squared_out == NULL)
        return false;
    double distance_squared = 0.0;
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        float first_position = 0.0f;
        float second_position = 0.0f;
        const uint32_t first_bits = first->position_bits[axis];
        const uint32_t second_bits = second->position_bits[axis];
        if ((first_bits & 0x7F800000u) == 0x7F800000u ||
            (second_bits & 0x7F800000u) == 0x7F800000u)
            return false;
        memcpy(&first_position, &first_bits, sizeof(first_position));
        memcpy(&second_position, &second_bits, sizeof(second_position));
        const double delta = (double)first_position - second_position;
        distance_squared += delta * delta;
    }
    *distance_squared_out = distance_squared;
    return isfinite(distance_squared);
}

// Cross-shard runtime identity is only inferred when exact creation metadata
// agrees and the actors are a unique, mutual nearest-neighbour pair. The
// simulator-local ordinal is deliberately ignored here: independently created
// replicas can observe equivalent births in different orders.
static bool runtime_enemy_has_current_cache_record(
    const BlueWakeCoopActorSnapshot* actor, const SceneActorCache* cache,
    uint8_t shard) {
    if (actor == NULL || cache == NULL || actor->active == 0u ||
        actor->runtime_created == 0u)
        return false;
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* cached = &cache->actors[i];
        if (cached->active != 0u &&
            cached->actor_id == actor->actor_id &&
            cached->runtime_spawn_ordinal == actor->runtime_spawn_ordinal &&
            same_runtime_shared_enemy_signature(actor, cached))
            return true;
    }
    return false;
}

static bool runtime_shared_enemy_identity_is_canonical(
    const BlueWakeCoopActorSnapshot* actor) {
    if (actor == NULL || actor->actor_id == 0u ||
        actor->runtime_created != 1u || actor->parent_is_root != 1u ||
        actor->parent_actor_id != 0u)
        return false;
    const uint64_t signature = bluewake_coop_runtime_actor_id(
        actor->stage_name, actor->spawn_room, actor->profile_name,
        actor->parameters, actor->spawn_position_bits);
    if (signature == 0u || actor->actor_id !=
            bluewake_coop_runtime_actor_instance_id(
                signature, actor->runtime_spawn_ordinal))
        return false;
    const BlueWakeCoopRuntimeIdentityLedger* ledger =
        &g_runtime_birth_authority.identities;
    for (uint16_t i = 0u; i < ledger->count; ++i) {
        const BlueWakeCoopRuntimeIdentityRecord* identity =
            &ledger->records[i];
        if (identity->signature_id == signature &&
            identity->spawn_ordinal == actor->runtime_spawn_ordinal &&
            identity->actor_id == actor->actor_id)
            return true;
    }
    return false;
}

static bool runtime_shared_birth_has_current_cache_record(
    const BlueWakeCoopActorSnapshot* actor, const SceneActorCache* cache,
    uint8_t shard) {
    if (actor == NULL || cache == NULL || actor->active == 0u ||
        actor->runtime_created == 0u)
        return false;
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* cached = &cache->actors[i];
        if (cached->active != 0u &&
            cached->actor_id == actor->actor_id &&
            cached->runtime_spawn_ordinal == actor->runtime_spawn_ordinal &&
            same_runtime_shared_birth_signature(actor, cached))
            return true;
    }
    return false;
}

static bool runtime_shared_enemy_pair(
    const BlueWakeCoopActorSnapshot* first,
    const SceneActorCache* first_cache, uint8_t first_shard,
    const BlueWakeCoopActorSnapshot* second,
    const SceneActorCache* second_cache, uint8_t second_shard) {
    if (!same_runtime_shared_enemy_signature(first, second) ||
        !runtime_enemy_has_current_cache_record(
            first, first_cache, first_shard) ||
        !runtime_enemy_has_current_cache_record(
            second, second_cache, second_shard))
        return false;

    // A matching server-issued identity is stronger than spatial proximity.
    // This handles overlapping/tied replicas without confusing two distinct
    // runtime births that merely share a spawn signature and position.
    if (first->actor_id == second->actor_id &&
        first->runtime_spawn_ordinal == second->runtime_spawn_ordinal &&
        runtime_shared_enemy_identity_is_canonical(first) &&
        runtime_shared_enemy_identity_is_canonical(second))
        return true;

    // A later actor can share the same retail spawn signature and position
    // after the previous instance dies. A live copy on one shard must not
    // make that new ordinal look like a replica of the terminal instance.
    if (first->actor_id != second->actor_id &&
        (scene_has_terminal_runtime_enemy_tombstone(first) ||
         scene_has_terminal_runtime_enemy_tombstone(second)))
        return false;

    const double max_distance =
        (double)BLUEWAKE_COOP_RUNTIME_MATCH_MAX_DISTANCE;
    const double max_distance_squared = max_distance * max_distance;
    double first_best = max_distance_squared;
    double second_best = max_distance_squared;
    const BlueWakeCoopActorSnapshot* first_nearest = NULL;
    const BlueWakeCoopActorSnapshot* second_nearest = NULL;
    bool first_tied = false;
    bool second_tied = false;

    for (uint16_t i = 0u; i < second_cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(second_shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* candidate = &second_cache->actors[i];
        if (!same_runtime_shared_enemy_signature(first, candidate))
            continue;
        double distance = 0.0;
        if (!runtime_enemy_distance_squared(first, candidate, &distance) ||
            distance > first_best)
            continue;
        if (distance == first_best) {
            first_tied = true;
            continue;
        }
        first_best = distance;
        first_nearest = candidate;
        first_tied = false;
    }
    for (uint16_t i = 0u; i < first_cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(first_shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* candidate = &first_cache->actors[i];
        if (!same_runtime_shared_enemy_signature(second, candidate))
            continue;
        double distance = 0.0;
        if (!runtime_enemy_distance_squared(second, candidate, &distance) ||
            distance > second_best)
            continue;
        if (distance == second_best) {
            second_tied = true;
            continue;
        }
        second_best = distance;
        second_nearest = candidate;
        second_tied = false;
    }
    return !first_tied && !second_tied && first_nearest != NULL &&
        second_nearest != NULL &&
        first_nearest->actor_id == second->actor_id &&
        first_nearest->runtime_spawn_ordinal == second->runtime_spawn_ordinal &&
        second_nearest->actor_id == first->actor_id &&
        second_nearest->runtime_spawn_ordinal == first->runtime_spawn_ordinal &&
        first_best <= max_distance_squared &&
        second_best <= max_distance_squared;
}

static bool runtime_shared_enemy_unique_cache_match(
    const BlueWakeCoopActorSnapshot* actor, const SceneActorCache* cache,
    uint8_t cache_shard) {
    if (actor == NULL || cache == NULL || actor->active == 0u ||
        actor->runtime_created == 0u)
        return false;
    const double max_distance =
        (double)BLUEWAKE_COOP_RUNTIME_MATCH_MAX_DISTANCE;
    const double max_distance_squared = max_distance * max_distance;
    double best_distance = max_distance_squared;
    const BlueWakeCoopActorSnapshot* nearest = NULL;
    bool tied = false;
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(cache_shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
        // This helper is only used to decide whether an actor-ID collision
        // across shards is a replica. A nearby same-signature actor with a
        // different ID must not legitimize that collision.
        if (candidate->actor_id != actor->actor_id)
            continue;
        if (!same_runtime_shared_enemy_signature(actor, candidate))
            continue;
        double distance = 0.0;
        if (!runtime_enemy_distance_squared(actor, candidate, &distance) ||
            distance > best_distance)
            continue;
        if (distance == best_distance) {
            tied = true;
            continue;
        }
        best_distance = distance;
        nearest = candidate;
        tied = false;
    }
    return nearest != NULL && !tied &&
        best_distance <= max_distance_squared;
}

static void merge_placed_shared_enemy_health(
    BlueWakeCoopActorSnapshot* authoritative, uint8_t source_shard) {
    if (authoritative == NULL || authoritative->active == 0u ||
        authoritative->runtime_created != 0u ||
        !actor_has_shared_enemy_state(authoritative->profile_name) ||
        authoritative->max_health <= 0 || authoritative->health < 0 ||
        authoritative->health > authoritative->max_health)
        return;

    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (shard == source_shard || !actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (candidate->active == 0u ||
                !same_placed_shared_enemy(authoritative, candidate) ||
                candidate->max_health != authoritative->max_health ||
                candidate->health < 0 ||
                candidate->health > candidate->max_health)
                continue;
            if (candidate->health < authoritative->health)
                authoritative->health = candidate->health;
        }
    }

    // The merged value is canonical for this active scene lifetime, not just
    // for one recipient frame. Retain it in the selected authority cache so a
    // stale higher-HP poll cannot restore health after the damaged shard's
    // duplicate actor disappears or disconnects.
    SceneActorCache* authority_cache = &g_scene_actor_caches[source_shard];
    for (uint16_t i = 0u; i < authority_cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(source_shard, i))
            continue;
        BlueWakeCoopActorSnapshot* cached = &authority_cache->actors[i];
        if (same_placed_shared_enemy(authoritative, cached) &&
            cached->max_health == authoritative->max_health &&
            cached->health >= 0 && cached->health <= cached->max_health &&
            cached->health > authoritative->health) {
            cached->health = authoritative->health;
            break;
        }
    }
}

static void merge_runtime_shared_enemy_health(
    BlueWakeCoopActorSnapshot* authoritative, uint8_t source_shard) {
    if (authoritative == NULL || source_shard >=
            BLUEWAKE_COOP_SIMULATOR_SHARDS || authoritative->active == 0u ||
        authoritative->runtime_created == 0u ||
        !actor_has_shared_enemy_state(authoritative->profile_name) ||
        authoritative->max_health <= 0 || authoritative->health < 0 ||
        authoritative->health > authoritative->max_health)
        return;

    const SceneActorCache* source_cache =
        &g_scene_actor_caches[source_shard];
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (shard == source_shard || !actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (candidate->max_health != authoritative->max_health ||
                candidate->health < 0 ||
                candidate->health > candidate->max_health ||
                !runtime_shared_enemy_pair(authoritative, source_cache,
                                           source_shard, candidate, cache,
                                           shard))
                continue;
            if (candidate->health < authoritative->health)
                authoritative->health = candidate->health;
        }
    }

    // Keep a cross-shard damage merge in the selected runtime actor's cache.
    // Otherwise a stale owner poll can restore higher HP after the damaged
    // duplicate has left the room or its simulator disconnects.
    SceneActorCache* authority_cache =
        &g_scene_actor_caches[source_shard];
    for (uint16_t i = 0u; i < authority_cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(source_shard, i))
            continue;
        BlueWakeCoopActorSnapshot* cached = &authority_cache->actors[i];
        if (cached->actor_id == authoritative->actor_id &&
            cached->runtime_spawn_ordinal ==
                authoritative->runtime_spawn_ordinal &&
            same_runtime_shared_enemy_signature(authoritative, cached) &&
            cached->max_health == authoritative->max_health &&
            cached->health >= 0 && cached->health <= cached->max_health &&
            cached->health > authoritative->health) {
            cached->health = authoritative->health;
            break;
        }
    }
}

static void merge_runtime_shared_enemy_behavior(
    BlueWakeCoopActorSnapshot* authoritative, uint8_t source_shard) {
    if (authoritative == NULL || source_shard >=
            BLUEWAKE_COOP_SIMULATOR_SHARDS || authoritative->active == 0u ||
        authoritative->runtime_created == 0u ||
        !actor_has_shared_enemy_state(authoritative->profile_name))
        return;

    SceneActorCache* source_cache = &g_scene_actor_caches[source_shard];
    uint16_t source_index = UINT16_MAX;
    uint64_t newest_sequence = 0u;
    for (uint16_t i = 0u; i < source_cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(source_shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* cached = &source_cache->actors[i];
        if (cached->active != 0u && cached->actor_id == authoritative->actor_id &&
            cached->runtime_spawn_ordinal ==
                authoritative->runtime_spawn_ordinal &&
            same_runtime_shared_enemy_signature(authoritative, cached)) {
            source_index = i;
            newest_sequence = source_cache->enemy_state_sequence[i];
            break;
        }
    }
    if (source_index == UINT16_MAX)
        return;

    const BlueWakeCoopActorSnapshot* newest = authoritative;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (shard == source_shard || !actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (candidate->active == 0u ||
                candidate->max_health != authoritative->max_health ||
                candidate->max_health <= 0 || candidate->health < 0 ||
                candidate->health > candidate->max_health ||
                cache->enemy_state_sequence[i] <= newest_sequence ||
                !runtime_shared_enemy_pair(
                    authoritative, source_cache, source_shard,
                    candidate, cache, shard))
                continue;
            newest = candidate;
            newest_sequence = cache->enemy_state_sequence[i];
        }
    }
    if (newest == authoritative)
        return;

    // Duplicate runtime actors can have different local IDs/ordinals. Copy
    // behavior and animation, while keeping the selected scene authority's
    // actor identity, motion, health and ownership metadata.
    const uint64_t actor_id = authoritative->actor_id;
    const uint16_t runtime_spawn_ordinal =
        authoritative->runtime_spawn_ordinal;
    const uint32_t revision = authoritative->revision;
    const int8_t health = authoritative->health;
    const int8_t max_health = authoritative->max_health;
    const uint8_t owner_player = authoritative->owner_player;
    const uint8_t owner_slot = authoritative->owner_slot;
    const uint32_t ownership_epoch = authoritative->ownership_epoch;
    const uint64_t parent_actor_id = authoritative->parent_actor_id;
    uint32_t position_bits[3];
    uint32_t speed_bits[3];
    int16_t current_angles[3];
    int16_t shape_angles[3];
    memcpy(position_bits, authoritative->position_bits, sizeof(position_bits));
    memcpy(speed_bits, authoritative->speed_bits, sizeof(speed_bits));
    memcpy(current_angles, authoritative->current_angles,
           sizeof(current_angles));
    memcpy(shape_angles, authoritative->shape_angles, sizeof(shape_angles));
    const uint32_t speed_f_bits = authoritative->speed_f_bits;
    *authoritative = *newest;
    authoritative->actor_id = actor_id;
    authoritative->runtime_spawn_ordinal = runtime_spawn_ordinal;
    authoritative->revision = revision;
    authoritative->health = health;
    authoritative->max_health = max_health;
    authoritative->owner_player = owner_player;
    authoritative->owner_slot = owner_slot;
    authoritative->ownership_epoch = ownership_epoch;
    authoritative->parent_actor_id = parent_actor_id;
    memcpy(authoritative->position_bits, position_bits, sizeof(position_bits));
    memcpy(authoritative->speed_bits, speed_bits, sizeof(speed_bits));
    memcpy(authoritative->current_angles, current_angles,
           sizeof(current_angles));
    memcpy(authoritative->shape_angles, shape_angles, sizeof(shape_angles));
    authoritative->speed_f_bits = speed_f_bits;

    BlueWakeCoopActorSnapshot* cached = &source_cache->actors[source_index];
    copy_shared_enemy_behavior_state(cached, authoritative);
    source_cache->enemy_state_sequence[source_index] = newest_sequence;
}

// Only one simulator may publish a scene at a time. Multiple headless
// simulators can be useful when players are in different rooms, but if two
// copies of the game simulate the same room, their runtime-spawn ordinals can
// diverge and make unrelated enemies look like the same actor. Prefer the
// lowest connected shard with current live state; retain a current-generation
// tombstone-only source when no shard has a live actor in the scene.
static int scene_actor_source_shard(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room) {
    // A persisted terminal death is authoritative even before any player or
    // simulator has published this scene in the new server process.
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard)
        if (scene_cache_has_actor_in_play_space(
                &g_scene_actor_caches[shard], shard,
                stage_name, room, false)) {
            const SceneActorCache* cache = &g_scene_actor_caches[shard];
            for (uint16_t i = 0u; i < cache->actor_count; ++i)
                if (scene_actor_cache_record_is_durable_tombstone(cache, i) &&
                    cache->actors[i].room == room &&
                    memcmp(cache->actors[i].stage_name, stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
                    return (int)shard;
        }
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard)
        if (actor_shard_connected(shard) &&
            scene_cache_has_actor_in_play_space(
                &g_scene_actor_caches[shard], shard,
                stage_name, room, true))
            return (int)shard;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard)
        if (actor_shard_connected(shard) &&
            scene_cache_has_actor_in_play_space(
                &g_scene_actor_caches[shard], shard,
                stage_name, room, false))
            return (int)shard;
    return -1;
}

// Door authorization is tied to one exact placed actor. In a player-publisher
// session, another connected PC can be the first live publisher for the room
// while the door itself has only arrived in a different PC's actor cache.
// Find the exact current-generation actor rather than selecting a room source
// based on an unrelated actor and then searching only that shard.
static int scene_actor_source_shard_for_live_actor(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint64_t actor_id) {
    if (stage_name == NULL || actor_id == 0u)
        return -1;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (!actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i) ||
                cache->suspended[i] != 0u)
                continue;
            const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
            if (actor->active != 0u && actor->actor_id == actor_id &&
                actor->room == room &&
                memcmp(actor->stage_name, stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
                return (int)shard;
        }
    }
    return -1;
}

// Caller holds g_state_lock. Door claims can arrive while a room is loading;
// if no current source is found, print enough cache state to distinguish a
// disconnected/stale publisher from a publisher whose current scene simply
// has not included the target room yet.
static void trace_missing_scene_actor_source_locked(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room) {
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        const bool simulator = g_simulators[shard] != INVALID_SOCKET;
        const bool player_publisher =
            (g_player_actor_publisher_mask & (uint8_t)(1u << shard)) != 0u;
        unsigned current_count = 0u;
        unsigned matching_count = 0u;
        unsigned matching_active = 0u;
        uint64_t sample_id = 0u;
        uint16_t sample_profile = 0u;
        int sample_room = -1;
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
            const bool current = scene_actor_cache_record_is_current(shard, i);
            if (current)
                ++current_count;
            const bool same_scene = actor->room == room &&
                memcmp(actor->stage_name, stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
            if (same_scene) {
                ++matching_count;
                if (current && actor->active != 0u)
                    ++matching_active;
            }
            if (sample_id == 0u && (current || same_scene)) {
                sample_id = actor->actor_id;
                sample_profile = actor->profile_name;
                sample_room = actor->room;
            }
        }
        printf("Door source miss shard=%u connected=%u simulator=%u "
               "player-publisher=%u generation=%llu actors=%u current=%u "
               "matching=%u active-matching=%u sample=%016llX/0x%04X/room%d.\n",
               (unsigned)shard, actor_shard_connected(shard) ? 1u : 0u,
               simulator ? 1u : 0u, player_publisher ? 1u : 0u,
               (unsigned long long)(simulator
                   ? g_simulator_connection_generation[shard]
                   : g_connection_generation[shard]),
               (unsigned)cache->actor_count, current_count, matching_count,
               matching_active, (unsigned long long)sample_id,
               (unsigned)sample_profile, sample_room);
    }
}

static bool is_wizzrobe_summon_door_actor(
    const BlueWakeCoopActorSnapshot* actor) {
    return actor != NULL && actor->active != 0u &&
        actor->runtime_created == 1u && actor->parent_is_root == 0u &&
        actor->parent_actor_id != 0u &&
        actor->profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE &&
        actor->parameters == UINT32_C(0xFFFFFF0C);
}

// A Wizzrobe's action-100 factory can create the same type-12 child on every
// simulator running that scene. The parent scene source owns that birth; a
// replica shard must not mint a second runtime ordinal for the same portal.
// Resolve against the exact parent actor so unrelated actors in the room do
// not authorize a child with a fabricated parent ID.
static bool wizzrobe_summon_door_parent_is_authoritative(
    const BlueWakeCoopActorSnapshot* actor, uint8_t publisher_shard) {
    if (!is_wizzrobe_summon_door_actor(actor) ||
        publisher_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS)
        return false;
    const int source_shard = scene_actor_source_shard(
        actor->stage_name, actor->room);
    if (source_shard < 0 || source_shard != (int)publisher_shard)
        return false;
    const SceneActorCache* cache = &g_scene_actor_caches[source_shard];
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current((uint8_t)source_shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* parent = &cache->actors[i];
        if (parent->actor_id == actor->parent_actor_id &&
            parent->profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE &&
            parent->active != 0u &&
            memcmp(parent->stage_name, actor->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
            parent->room == actor->room)
            return true;
    }
    return false;
}

// A rejected live chest claim needs enough detail to tell whether the
// simulator missed the chest, saw a different placement, or disagreed about
// its reward. Keep this diagnostic limited to the failed claim path.
static void trace_rejected_tbox_claim_locked(
    const BlueWakeCoopWorldEvent* proposal) {
    if (proposal == NULL ||
        proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN)
        return;
    unsigned candidates = 0u;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS;
         ++shard) {
        if (!actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count && candidates < 12u;
             ++i) {
            const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
            if (actor->profile_name != BLUEWAKE_COOP_TBOX_PROFILE)
                continue;
            const int8_t chest_room = bluewake_coop_tbox_scene_room(
                actor->room, actor->spawn_angles[0]);
            const uint64_t entity_id = bluewake_coop_tbox_world_entity_id(
                actor->stage_name, chest_room, actor->parameters);
            const uint8_t reward = (uint8_t)(
                (uint16_t)actor->spawn_angles[2] >> 8u);
            printf("[coop-tbox-claim] candidate shard=%u active=%u "
                   "suspended=%u stage=%.8s entity=%016llX params=%08X "
                   "item=%u runtime-room=%d home-angle-x=%04X scene-room=%d "
                   "publisher=%u generation=%llu "
                   "proposal=%016llX/%08X/%u\n",
                   (unsigned)shard, (unsigned)actor->active,
                   (unsigned)cache->suspended[i],
                   (const char*)actor->stage_name,
                   (unsigned long long)entity_id, actor->parameters,
                   (unsigned)reward,
                   (int)actor->room,
                   (unsigned)(uint16_t)actor->spawn_angles[0],
                   (int)chest_room,
                   (unsigned)cache->publisher_kind[i],
                   (unsigned long long)cache->revision_generation[i],
                   (unsigned long long)proposal->entity_id,
                   proposal->source_parameters, (unsigned)proposal->value);
            ++candidates;
        }
    }
    if (candidates == 0u)
        printf("[coop-tbox-claim] no connected-shard chest candidates "
               "stage=%.8s room=%d entity=%016llX params=%08X item=%u\n",
               (const char*)proposal->stage_name, (int)proposal->room,
               (unsigned long long)proposal->entity_id,
               proposal->source_parameters, (unsigned)proposal->value);
}

// Caller holds g_state_lock. Player-owned actor publication has a player
// slot; the dedicated headless simulator has a distinct protocol owner value.
// The epoch fences stale snapshots when the selected scene source changes.
static bool scene_actor_authority_locked(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    int source_shard, uint8_t* owner_slot_out, uint32_t* epoch_out) {
    if (stage_name == NULL || owner_slot_out == NULL || epoch_out == NULL)
        return false;
    uint8_t owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    uint64_t owner_generation = 0u;
    if (source_shard >= 0 &&
        source_shard < (int)BLUEWAKE_COOP_SIMULATOR_SHARDS) {
        const uint8_t shard = (uint8_t)source_shard;
        if (g_simulators[shard] != INVALID_SOCKET) {
            owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR;
            owner_generation = g_simulator_connection_generation[shard];
        } else if ((g_player_actor_publisher_mask &
                    (uint8_t)(1u << shard)) != 0u) {
            owner_slot = shard;
            owner_generation = g_connection_generation[shard];
        }
    }
    int free_index = -1;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY; ++i) {
        SceneActorAuthority* authority = &g_scene_actor_authorities[i];
        if (!authority->valid) {
            if (free_index < 0)
                free_index = (int)i;
            continue;
        }
        if (authority->room != room ||
            memcmp(authority->stage_name, stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        if (authority->owner_slot != owner_slot ||
            authority->owner_generation != owner_generation) {
            if (authority->epoch == UINT32_MAX)
                return false;
            ++authority->epoch;
            if (authority->epoch == 0u)
                return false;
            authority->owner_slot = owner_slot;
            authority->owner_generation = owner_generation;
        }
        *owner_slot_out = authority->owner_slot;
        *epoch_out = authority->epoch;
        return true;
    }
    if (free_index < 0 || owner_slot == BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED)
        return false;
    SceneActorAuthority* authority = &g_scene_actor_authorities[free_index];
    memcpy(authority->stage_name, stage_name, sizeof(authority->stage_name));
    authority->room = room;
    authority->owner_slot = owner_slot;
    authority->owner_generation = owner_generation;
    authority->epoch = 1u;
    authority->valid = true;
    *owner_slot_out = authority->owner_slot;
    *epoch_out = authority->epoch;
    return true;
}

static bool same_placed_pig_identity(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL && first->actor_id != 0u &&
        first->actor_id == second->actor_id &&
        first->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
        second->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
        first->runtime_created == 0u && second->runtime_created == 0u &&
        first->parent_is_root == 1u && second->parent_is_root == 1u &&
        first->parent_actor_id == 0u && second->parent_actor_id == 0u &&
        first->parameters == second->parameters &&
        first->spawn_room == second->spawn_room &&
        first->room == second->room &&
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0;
}

static bool pig_feed_bait_was_consumed(uint64_t bait_actor_id) {
    if (bait_actor_id == 0u)
        return false;
    const BlueWakeCoopPigFeedTxnStore* store = &g_world_state.pig_feed_txns;
    for (uint32_t i = 0u; i < store->count; ++i) {
        const BlueWakeCoopPigFeedRecord* record = &store->records[i];
        if (record->bait_actor_id == bait_actor_id && record->state == 2u)
            return true;
    }
    return false;
}

static const BlueWakeCoopActorSnapshot* find_polled_actor(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count,
    uint64_t actor_id) {
    if (actors == NULL || actor_id == 0u)
        return NULL;
    for (uint16_t i = 0u; i < actor_count; ++i)
        if (actors[i].actor_id == actor_id)
            return &actors[i];
    return NULL;
}

static uint8_t pig_feed_authenticated_slot(uint8_t expected_ship_owner,
                                          uint8_t followed_player_slot) {
    if (expected_ship_owner >= 1u &&
        expected_ship_owner <= BLUEWAKE_COOP_PLAYERS)
        return expected_ship_owner;
    if (followed_player_slot < BLUEWAKE_COOP_PLAYERS)
        return (uint8_t)(followed_player_slot + 1u);
    return 0u;
}

// Pig food is committed only from the server-selected source shard for the
// room. Per-player game publishers are authenticated by their player slot;
// simulator publishers are tied to the player their shard follows.
static bool observe_pig_feed_transaction(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopActorSnapshot* previous,
    const BlueWakeCoopActorSnapshot* polled_actors, uint16_t actor_count,
    uint8_t simulator_shard, uint8_t expected_ship_owner,
    uint8_t followed_player_slot) {
    if (actor == NULL || actor->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
        simulator_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS)
        return false;
    const int source_shard = scene_actor_source_shard(
        actor->stage_name, actor->room);
    const bool is_source_shard = source_shard < 0 ||
        source_shard == (int)simulator_shard;
    if (!is_source_shard) {
        if (source_shard >= (int)BLUEWAKE_COOP_SIMULATOR_SHARDS)
            return false;
        const SceneActorCache* source_cache =
            &g_scene_actor_caches[source_shard];
        const BlueWakeCoopActorSnapshot* source_actor = NULL;
        for (uint16_t i = 0u; i < source_cache->actor_count; ++i) {
            if (scene_actor_cache_record_is_current(
                    (uint8_t)source_shard, i) &&
                source_cache->actors[i].actor_id == actor->actor_id) {
                source_actor = &source_cache->actors[i];
                break;
            }
        }
        if (source_actor == NULL || source_actor->active == 0u ||
            source_actor->pig_behavior !=
                BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL ||
            source_actor->pig_mode > actor->pig_mode ||
            source_actor->pig_feed_bait_actor_id !=
                actor->pig_feed_bait_actor_id ||
            source_actor->room != actor->room ||
            memcmp(source_actor->stage_name, actor->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            return false;
    }
    const uint8_t authenticated_slot = pig_feed_authenticated_slot(
        expected_ship_owner, followed_player_slot);
    if (authenticated_slot == 0u)
        return false;

    if (actor->active != 0u && actor->pig_behavior ==
            BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL &&
        actor->pig_mode >= 0x28 && actor->pig_mode <= 0x2B &&
        actor->pig_feed_bait_actor_id != 0u) {
        const BlueWakeCoopActorSnapshot* bait = find_polled_actor(
            polled_actors, actor_count, actor->pig_feed_bait_actor_id);
        if (bait == NULL || bait->active == 0u ||
            bait->profile_name != BLUEWAKE_COOP_ESA_PROFILE ||
            bait->room != actor->room ||
            memcmp(bait->stage_name, actor->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            return false;
        if (is_source_shard) {
            BlueWakeCoopPigFeedStartEvidence evidence = {0};
            evidence.pig_actor_id = actor->actor_id;
            evidence.bait_actor_id = bait->actor_id;
            evidence.revision = actor->revision;
            memcpy(evidence.stage_name, actor->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE);
            evidence.room_id = actor->room;
            evidence.pig_active = actor->active;
            evidence.bait_active = bait->active;
            evidence.pig_feed_mode = actor->pig_behavior;
            evidence.pig_feed_substate = (uint8_t)actor->pig_mode;
            evidence.bait_is_esa = 1u;
            evidence.pig_authority_slot = authenticated_slot;
            evidence.authenticated_slot = authenticated_slot;
            const BlueWakeCoopPigFeedResult result =
                bluewake_coop_pig_feed_txn_start(
                    &g_world_state.pig_feed_txns, &evidence);
            if (result != BLUEWAKE_COOP_PIG_FEED_ACCEPTED &&
                result != BLUEWAKE_COOP_PIG_FEED_DUPLICATE)
                return false;
        }
        return bluewake_coop_pig_feed_txn_snapshot_authorized(
            &g_world_state.pig_feed_txns, actor->actor_id,
            actor->pig_feed_bait_actor_id, actor->revision, actor->stage_name,
            actor->room, (uint8_t)actor->pig_mode,
            is_source_shard ? authenticated_slot : 0u);
    }

    if (actor->active == 0u)
        return false;
    if (actor->pig_mode >= 0x2Cu && actor->pig_mode <= 0x31 &&
        actor->pig_feed_bait_actor_id == 0u) {
        if (bluewake_coop_pig_feed_txn_snapshot_authorized(
            &g_world_state.pig_feed_txns, actor->actor_id, 0u,
            actor->revision, actor->stage_name, actor->room,
            (uint8_t)actor->pig_mode,
            is_source_shard ? authenticated_slot : 0u))
            return true;
    }
    if (!is_source_shard)
        return false;
    if (actor->pig_mode >= 0x2Du)
        return false;

    if (previous == NULL || previous->active == 0u ||
        previous->pig_behavior !=
            BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL ||
        previous->pig_mode != 0x2B || previous->pig_feed_bait_actor_id == 0u ||
        actor->pig_behavior != BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL ||
        actor->pig_mode != 0x2C || actor->pig_feed_bait_actor_id != 0u)
        return false;
    const BlueWakeCoopActorSnapshot* bait = find_polled_actor(
        polled_actors, actor_count, previous->pig_feed_bait_actor_id);
    if (bait == NULL || bait->active != 0u ||
        bait->profile_name != BLUEWAKE_COOP_ESA_PROFILE ||
        bait->room != actor->room ||
        memcmp(bait->stage_name, actor->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return false;
    BlueWakeCoopPigFeedCompleteEvidence evidence = {0};
    evidence.pig_actor_id = actor->actor_id;
    evidence.bait_actor_id = previous->pig_feed_bait_actor_id;
    evidence.revision = actor->revision;
    memcpy(evidence.stage_name, actor->stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    evidence.room_id = actor->room;
    evidence.pig_active = actor->active;
    evidence.bait_active = bait->active;
    evidence.pig_mode_before = (uint8_t)previous->pig_mode;
    evidence.pig_mode_after = (uint8_t)actor->pig_mode;
    evidence.pig_authority_slot = authenticated_slot;
    evidence.authenticated_slot = authenticated_slot;
    const BlueWakeCoopPigFeedResult result =
        bluewake_coop_pig_feed_txn_complete(
            &g_world_state.pig_feed_txns, &evidence);
    if (result != BLUEWAKE_COOP_PIG_FEED_ACCEPTED &&
        result != BLUEWAKE_COOP_PIG_FEED_DUPLICATE)
        return false;
    return bluewake_coop_pig_feed_txn_snapshot_authorized(
        &g_world_state.pig_feed_txns, actor->actor_id, 0u, actor->revision,
        actor->stage_name, actor->room, (uint8_t)actor->pig_mode,
        authenticated_slot);
}

static PigCarryAuthority* pig_carry_authority_find(uint64_t actor_id) {
    if (actor_id == 0u)
        return NULL;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY; ++i)
        if (g_pig_carry_authorities[i].valid &&
            g_pig_carry_authorities[i].actor.actor_id == actor_id)
            return &g_pig_carry_authorities[i];
    return NULL;
}

static const BlueWakeCoopActorSnapshot* pig_canonical_placed_actor(
    const BlueWakeCoopActorSnapshot* report) {
    if (report == NULL || report->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
        report->runtime_created != 0u || report->parent_is_root != 1u ||
        report->parent_actor_id != 0u || report->active == 0u ||
        scene_has_pig_tombstone(report))
        return NULL;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i)
            if (scene_actor_cache_record_is_current(shard, i) &&
                cache->actors[i].active != 0u &&
                same_placed_pig_identity(report, &cache->actors[i]))
                return &cache->actors[i];
    }
    return NULL;
}

static bool pig_carry_authority_advance_epoch(PigCarryAuthority* authority) {
    if (authority == NULL || authority->ownership_epoch == UINT32_MAX)
        return false;
    ++authority->ownership_epoch;
    return authority->ownership_epoch != 0u;
}

static bool pig_carry_authority_next_revision(
    PigCarryAuthority* authority, uint32_t publisher_revision) {
    if (authority == NULL || authority->actor.revision == UINT32_MAX)
        return false;
    const uint32_t next = authority->actor.revision + 1u;
    authority->actor.revision = publisher_revision > next
        ? publisher_revision : next;
    return authority->actor.revision != 0u;
}

static bool pig_carry_authority_release(PigCarryAuthority* authority) {
    if (authority == NULL || !authority->valid || authority->held == 0u)
        return false;
    BlueWakeCoopActorSnapshot released = authority->actor;
    (void)bluewake_coop_actor_snapshot_release_disconnected_pig_carrier(
        &released, 0u);
    // A normal release carries the same bounded field cleanup as a disconnect
    // release, even though the player is still connected.
    released.pig_behavior = 0u;
    released.pig_carrier_player = 0u;
    released.pig_mode = 0;
    released.pig_target_yaw = 0;
    released.pig_wander_timer = 0;
    released.pig_swim_phase = 0;
    released.pig_swim_timer = 0;
    released.pig_swim_surface_state = 0u;
    released.pig_swim_animation_clip = 0u;
    released.pig_swim_animation_loop_mode = 0u;
    released.pig_swim_animation_speed_q4_4 = 0;
    released.pig_swim_animation_morph_frames = 0u;
    released.pig_swim_animation_aux_clip = 0;
    released.pig_swim_animation_valid = 0u;
    released.pig_target_valid = 0u;
    released.pig_feed_bait_actor_id = 0u;
    memset(released.pig_target_position_bits, 0,
           sizeof(released.pig_target_position_bits));
    released.pig_carrier_sample_id = 0u;
    memset(released.pig_carrier_position_bits, 0,
           sizeof(released.pig_carrier_position_bits));
    released.pig_carrier_shape_yaw = 0;
    if (authority->actor.revision != UINT32_MAX)
        released.revision = authority->actor.revision + 1u;
    if (!pig_carry_authority_advance_epoch(authority))
        return false;
    authority->actor = released;
    authority->held = 0u;
    authority->release_pending = 1u;
    authority->owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    return true;
}

static void pig_carry_authorities_release_player(uint8_t player_slot) {
    if (player_slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY; ++i) {
        PigCarryAuthority* authority = &g_pig_carry_authorities[i];
        if (authority->valid && authority->held != 0u &&
            authority->publisher_slot == player_slot)
            (void)pig_carry_authority_release(authority);
    }
}

// Returns true when this report is a pig handoff/update and must not pass
// through ordinary per-shard actor reconciliation. expected_carrier_slot is
// derived from the authenticated player connection or its followed simulator.
static bool reconcile_pig_carry_report(
    const BlueWakeCoopActorSnapshot* actor, uint8_t shard,
    uint8_t expected_carrier_slot, uint64_t publisher_generation,
    uint64_t server_sequence) {
    if (actor == NULL || actor->profile_name != BLUEWAKE_COOP_PIG_PROFILE)
        return false;
    PigCarryAuthority* authority = pig_carry_authority_find(actor->actor_id);
    const bool carried = actor->pig_behavior == 1u;
    if (authority != NULL && actor->active == 0u) {
        const int source = scene_actor_source_shard(
            actor->stage_name, actor->room);
        if (authority->held == 0u && shard == source &&
            same_placed_pig_identity(actor, &authority->actor)) {
            memset(authority, 0, sizeof(*authority));
            return false;
        }
        return true;
    }
    if (carried) {
        if (expected_carrier_slot >= BLUEWAKE_COOP_PLAYERS ||
            actor->pig_carrier_player !=
                (uint8_t)(expected_carrier_slot + 1u) ||
            actor->active == 0u || actor->runtime_created != 0u ||
            actor->parent_is_root != 1u || actor->parent_actor_id != 0u ||
            pig_canonical_placed_actor(actor) == NULL)
            return true;
        if (authority != NULL && authority->held != 0u &&
            (authority->publisher_slot != expected_carrier_slot ||
             authority->publisher_generation != publisher_generation ||
             actor->revision <= authority->publisher_revision))
            return true;
        if (authority != NULL && authority->release_pending != 0u)
            return true;
        if (authority == NULL) {
            const BlueWakeCoopActorSnapshot* canonical =
                pig_canonical_placed_actor(actor);
            if (canonical == NULL)
                return true;
            for (uint16_t i = 0u; i < BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY;
                 ++i) {
                if (g_pig_carry_authorities[i].valid)
                    continue;
                authority = &g_pig_carry_authorities[i];
                memset(authority, 0, sizeof(*authority));
                authority->valid = true;
                authority->actor = *canonical;
                const int source = scene_actor_source_shard(
                    actor->stage_name, actor->room);
                uint8_t source_owner = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
                uint32_t source_epoch = 0u;
                if (source < 0 || !scene_actor_authority_locked(
                        actor->stage_name, actor->room, source,
                        &source_owner, &source_epoch)) {
                    memset(authority, 0, sizeof(*authority));
                    return true;
                }
                authority->ownership_epoch = source_epoch;
                authority->scene_epoch = source_epoch;
                authority->owner_slot = source_owner;
                break;
            }
            if (authority == NULL)
                return true;
        }
        if (authority->publisher_slot != expected_carrier_slot ||
            authority->publisher_generation != publisher_generation) {
            if (!pig_carry_authority_advance_epoch(authority))
                return true;
        }
        const uint32_t prior_revision = authority->actor.revision;
        authority->actor = *actor;
        authority->actor.revision = prior_revision;
        if (!pig_carry_authority_next_revision(authority, actor->revision))
            return true;
        authority->publisher_slot = expected_carrier_slot;
        authority->publisher_generation = publisher_generation;
        authority->publisher_revision = actor->revision;
        authority->held = 1u;
        authority->release_pending = 0u;
        authority->owner_slot = expected_carrier_slot;
        (void)server_sequence;
        return true;
    }
    if (authority == NULL)
        return false;
    if (authority->held != 0u) {
        if (expected_carrier_slot != authority->publisher_slot ||
            publisher_generation != authority->publisher_generation ||
            actor->revision <= authority->publisher_revision ||
            !same_placed_pig_identity(actor, &authority->actor))
            return true;
        authority->actor = *actor;
        authority->publisher_revision = actor->revision;
        if (!pig_carry_authority_next_revision(authority, actor->revision))
            return true;
        (void)pig_carry_authority_release(authority);
        return true;
    }

    const int source = scene_actor_source_shard(actor->stage_name, actor->room);
    if (source < 0 || source != (int)shard ||
        !same_placed_pig_identity(actor, &authority->actor))
        return true;
    if (authority->release_pending != 0u &&
        memcmp(actor->position_bits, authority->actor.position_bits,
               sizeof(actor->position_bits)) != 0)
        return true;
    uint8_t source_owner = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    uint32_t source_epoch = 0u;
    if (!scene_actor_authority_locked(actor->stage_name, actor->room, source,
                                      &source_owner, &source_epoch))
        return true;
    if (authority->owner_slot != source_owner ||
        authority->scene_epoch != source_epoch) {
        if (!pig_carry_authority_advance_epoch(authority))
            return true;
    }
    authority->owner_slot = source_owner;
    authority->scene_epoch = source_epoch;
    const uint32_t prior_revision = authority->actor.revision;
    authority->actor = *actor;
    authority->actor.revision = prior_revision;
    if (!pig_carry_authority_next_revision(authority, actor->revision))
        return true;
    authority->release_pending = 0u;
    authority->publisher_slot = expected_carrier_slot;
    authority->publisher_generation = publisher_generation;
    authority->publisher_revision = actor->revision;
    (void)source_epoch;
    (void)server_sequence;
    return true;
}

static ActorCarryAuthority* actor_carry_authority_find(uint64_t actor_id) {
    if (actor_id == 0u)
        return NULL;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY; ++i)
        if (g_actor_carry_authorities[i].valid &&
            g_actor_carry_authorities[i].actor.actor_id == actor_id)
            return &g_actor_carry_authorities[i];
    return NULL;
}

static bool actor_carry_identity_matches(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopActorSnapshot* identity) {
    const bool parameters_match = actor != NULL && identity != NULL &&
        bluewake_coop_runtime_actor_parameters_match(
            actor->profile_name, actor->parameters, identity->parameters,
            actor->runtime_created, identity->runtime_created,
            true, false, identity->actor_id, actor->actor_id);
    return actor != NULL && identity != NULL && actor->actor_id != 0u &&
        actor->actor_id == identity->actor_id &&
        actor->profile_name == identity->profile_name &&
        parameters_match &&
        actor->spawn_room == identity->spawn_room &&
        actor->runtime_created == identity->runtime_created &&
        actor->runtime_spawn_ordinal == identity->runtime_spawn_ordinal &&
        actor->parent_is_root == identity->parent_is_root &&
        actor->parent_actor_id == identity->parent_actor_id &&
        memcmp(actor->stage_name, identity->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(actor->spawn_position_bits, identity->spawn_position_bits,
               sizeof(actor->spawn_position_bits)) == 0;
}

static bool actor_carry_authority_next_revision(
    ActorCarryAuthority* authority, uint32_t publisher_revision) {
    if (authority == NULL || authority->actor.revision == UINT32_MAX)
        return false;
    const uint32_t next = authority->actor.revision + 1u;
    authority->actor.revision = publisher_revision > next
        ? publisher_revision : next;
    return authority->actor.revision != 0u;
}

// Some retail carryable props keep a constant actor revision while their
// physics updates position and velocity every frame. Once a player releases
// one, the authenticated carrier remains its publisher, so accept a repeated
// publisher revision only when its replicated dynamic state actually changed.
static bool actor_carry_dynamic_state_changed(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL &&
        (first->active != second->active || first->room != second->room ||
         memcmp(first->position_bits, second->position_bits,
                sizeof(first->position_bits)) != 0 ||
         memcmp(first->speed_bits, second->speed_bits,
                sizeof(first->speed_bits)) != 0 ||
         first->speed_f_bits != second->speed_f_bits ||
         memcmp(first->current_angles, second->current_angles,
                sizeof(first->current_angles)) != 0 ||
         memcmp(first->shape_angles, second->shape_angles,
                sizeof(first->shape_angles)) != 0 ||
         first->state_flags != second->state_flags ||
         first->animation_frame_bits != second->animation_frame_bits ||
         first->health != second->health ||
         first->carrier_player != second->carrier_player ||
         first->carrier_offset_valid != second->carrier_offset_valid ||
         memcmp(first->carrier_offset_position_bits,
                second->carrier_offset_position_bits,
                sizeof(first->carrier_offset_position_bits)) != 0 ||
         first->carrier_offset_yaw != second->carrier_offset_yaw);
}

static bool actor_carry_capability_authorized_locked(
    const BlueWakeCoopActorSnapshot* actor, uint8_t publisher_slot,
    uint8_t publisher_kind) {
    // DRC THROWSTONE (0x01CC) is a normal throwable rock. The Power Bracelet
    // gate applies only to Stone2 (0x01CD), the heavy liftable boulder.
    const bool heavy_stone = actor != NULL &&
        actor->profile_name == BLUEWAKE_COOP_STONE2_PROFILE;
    if (!heavy_stone || actor->carrier_player == 0u)
        return true;
    const uint8_t required =
        BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_OWNED |
        BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_EQUIPPED;
    if (publisher_kind != kSceneActorPublisherPlayer ||
        publisher_slot >= BLUEWAKE_COOP_PLAYERS ||
        actor->carrier_player != (uint8_t)(publisher_slot + 1u) ||
        (actor->carry_capability_flags & required) != required ||
        (g_player_last_progress_seen_mask &
         (uint8_t)(1u << publisher_slot)) == 0u ||
        g_player_last_progress[publisher_slot].ready != 1u ||
        (g_player_last_progress[publisher_slot].collectible_flags[2] &
         0x01u) == 0u) {
        return false;
    }
    return true;
}

// Returns true when a carry/throw update belongs to the per-actor authority
// and must bypass ordinary room-source reconciliation. After release, the
// current publisher keeps authority until another player takes the actor or
// the actor is deleted by its scene source.
static bool reconcile_actor_carry_report(
    const BlueWakeCoopActorSnapshot* actor, uint8_t shard,
    uint8_t publisher_kind, uint8_t expected_carrier_slot,
    uint64_t publisher_generation) {
    if (actor == NULL || actor->actor_id == 0u ||
        actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE)
        return false;

    // Player Link snapshots are pose replicas, not world props. Reject any
    // client claim that turns a player actor into a carried object.
    if (actor->profile_name == BLUEWAKE_COOP_PLAYER_PROFILE &&
        actor->carrier_player != 0u)
        return true;

    // A player carry snapshot is the only source allowed to claim a heavy
    // Stone2 boulder. Require both live-save facts captured by the host, then
    // corroborate ownership against that player's latest server-observed
    // progress sample. Retail checks the equipped Bracelet; possession alone
    // is insufficient. Treat a failed claim as handled so it cannot fall
    // through into the ordinary scene cache as a fake carried copy.
    if (publisher_kind == kSceneActorPublisherPlayer &&
        actor->carrier_player != 0u &&
        !actor_carry_capability_authorized_locked(
            actor, shard, publisher_kind)) {
        if (server_carry_trace_enabled() &&
            (actor->profile_name == BLUEWAKE_COOP_DRC_STONE_PROFILE ||
             actor->profile_name == BLUEWAKE_COOP_STONE2_PROFILE)) {
            const bool progress_seen = shard < BLUEWAKE_COOP_PLAYERS &&
                (g_player_last_progress_seen_mask &
                 (uint8_t)(1u << shard)) != 0u;
            server_log_message(stdout,
                "[player-carry-capability] reject slot=%u id=%016llX "
                "profile=%04X flags=%02X progress-seen=%u ready=%u "
                "bracelet-flag=%u carrier=%u publisher=%u\n",
                shard < BLUEWAKE_COOP_PLAYERS ? (unsigned)shard + 1u : 0u,
                (unsigned long long)actor->actor_id,
                (unsigned)actor->profile_name,
                (unsigned)actor->carry_capability_flags,
                progress_seen ? 1u : 0u,
                progress_seen
                    ? (unsigned)g_player_last_progress[shard].ready : 0u,
                progress_seen
                    ? (unsigned)(g_player_last_progress[shard]
                                     .collectible_flags[2] & 0x01u) : 0u,
                (unsigned)actor->carrier_player,
                (unsigned)publisher_kind);
        }
        return true;
    }

    ActorCarryAuthority* authority =
        actor_carry_authority_find(actor->actor_id);
    if (actor->active == 0u) {
        if (authority == NULL ||
            !actor_carry_identity_matches(actor, &authority->actor))
            return authority != NULL;
        const int source = scene_actor_source_shard(
            actor->stage_name, actor->room);
        const bool current_holder =
            shard == authority->publisher_slot &&
            publisher_kind == authority->publisher_kind &&
            publisher_generation == authority->publisher_generation;
        if (current_holder) {
            memset(authority, 0, sizeof(*authority));
            return false;
        }
        if (source == (int)shard) {
            // A scene publisher can echo an inactive copy from before a
            // player's newer carry/release epoch. Consume that stale report
            // without clearing the per-actor authority or caching its
            // tombstone. A source deletion is eligible only after it has
            // observed the current actor epoch.
            if (actor->ownership_epoch < authority->ownership_epoch)
                return true;
            memset(authority, 0, sizeof(*authority));
            return false;
        }
        return true;
    }

    if (actor->carrier_player != 0u) {
        if (publisher_kind != kSceneActorPublisherPlayer ||
            expected_carrier_slot >= BLUEWAKE_COOP_PLAYERS ||
            actor->carrier_player !=
                (uint8_t)(expected_carrier_slot + 1u)) {
            // A nonzero carrier is carry state even when the publisher does
            // not have a usable relative attachment pose. The replicated
            // world pose remains authoritative and receivers can use it as a
            // fallback. Never let a mismatched claimant fall through to the
            // ordinary scene cache, where it could create a duplicate held
            // copy or block the real carrier.
            return true;
        }
        if (authority != NULL &&
            !actor_carry_identity_matches(actor, &authority->actor))
            return true;
        if (authority != NULL && authority->held != 0u &&
            (authority->publisher_slot != expected_carrier_slot ||
             authority->publisher_generation != publisher_generation))
            return true;
        if (authority == NULL) {
            for (uint16_t i = 0u;
                 i < BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY; ++i) {
                if (g_actor_carry_authorities[i].valid)
                    continue;
                authority = &g_actor_carry_authorities[i];
                memset(authority, 0, sizeof(*authority));
                authority->valid = true;
                authority->actor = *actor;
                const int source = scene_actor_source_shard(
                    actor->stage_name, actor->room);
                uint8_t source_owner = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
                uint32_t source_epoch = 0u;
                if (source >= 0)
                    (void)scene_actor_authority_locked(
                        actor->stage_name, actor->room, source,
                        &source_owner, &source_epoch);
                authority->ownership_epoch = source_epoch < UINT32_MAX
                    ? source_epoch + 1u : 1u;
                authority->publisher_slot = expected_carrier_slot;
                authority->publisher_kind = kSceneActorPublisherPlayer;
                authority->publisher_generation = publisher_generation;
                authority->publisher_revision = actor->revision;
                authority->held = 1u;
                authority->actor.owner_slot = expected_carrier_slot;
                if (authority->actor.profile_name ==
                        BLUEWAKE_COOP_ITEM_PROFILE ||
                    authority->actor.profile_name ==
                        BLUEWAKE_COOP_DRC_STONE_PROFILE ||
                    authority->actor.profile_name ==
                        BLUEWAKE_COOP_STONE2_PROFILE ||
                    authority->actor.profile_name ==
                        BLUEWAKE_COOP_BOMB_PROFILE)
                    authority->actor.carry_prop = 1u;
                return true;
            }
            // Without a slot, don't let the ordinary scene source broadcast a
            // stale copy as though it were the carried actor.
            return true;
        }
        if (authority->publisher_slot != expected_carrier_slot ||
            authority->publisher_generation != publisher_generation) {
            if (authority->ownership_epoch == UINT32_MAX)
                return true;
            ++authority->ownership_epoch;
        } else if (actor->revision <= authority->publisher_revision) {
            return true;
        }
        const uint32_t prior_revision = authority->actor.revision;
        authority->actor = *actor;
        authority->actor.revision = prior_revision;
        if (authority->actor.profile_name == BLUEWAKE_COOP_ITEM_PROFILE ||
            authority->actor.profile_name == BLUEWAKE_COOP_DRC_STONE_PROFILE ||
            authority->actor.profile_name == BLUEWAKE_COOP_STONE2_PROFILE ||
            authority->actor.profile_name == BLUEWAKE_COOP_BOMB_PROFILE)
            authority->actor.carry_prop = 1u;
        if (!actor_carry_authority_next_revision(authority,
                                                  actor->revision))
            return true;
        authority->publisher_slot = expected_carrier_slot;
        authority->publisher_kind = kSceneActorPublisherPlayer;
        authority->publisher_generation = publisher_generation;
        authority->publisher_revision = actor->revision;
        authority->held = 1u;
        authority->release_pending = 0u;
        authority->actor.owner_slot = expected_carrier_slot;
        return true;
    }

    if (authority == NULL)
        return false;
    if (!actor_carry_identity_matches(actor, &authority->actor))
        return true;
    if (publisher_kind != authority->publisher_kind ||
        shard != authority->publisher_slot ||
        publisher_generation != authority->publisher_generation ||
        actor->revision < authority->publisher_revision ||
        (actor->revision == authority->publisher_revision &&
         !actor_carry_dynamic_state_changed(actor, &authority->actor)))
        return true;
    if (authority->release_pending != 0u &&
        memcmp(actor->position_bits, authority->actor.position_bits,
               sizeof(actor->position_bits)) != 0)
        return true;

    const uint32_t prior_revision = authority->actor.revision;
    const uint8_t prior_carry_prop = authority->actor.carry_prop;
    authority->actor = *actor;
    authority->actor.revision = prior_revision;
    if (prior_carry_prop != 0u)
        authority->actor.carry_prop = prior_carry_prop;
    authority->actor.carrier_player = 0u;
    authority->actor.carrier_offset_valid = 0u;
    memset(authority->actor.carrier_offset_position_bits, 0,
           sizeof(authority->actor.carrier_offset_position_bits));
    authority->actor.carrier_offset_yaw = 0;
    if (!actor_carry_authority_next_revision(authority, actor->revision))
        return true;
    authority->publisher_revision = actor->revision;
    authority->held = 0u;
    authority->release_pending = 0u;
    authority->actor.owner_slot = publisher_kind == kSceneActorPublisherSimulator
        ? BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR : authority->publisher_slot;
    return true;
}

// A headless simulator owns the shard's ordinary scene cache, while the
// rendered player's game is the source of truth for that player's immediate
// grab/release action. Accept only carry snapshots that identify an active
// canonical actor and are reported by the player named as carrier. Keep these
// updates in the separate carry authority; never merge a second actor poll
// stream into the simulator-owned scene cache.
static bool player_carry_report_matches_simulator_identity_locked(
    const BlueWakeCoopActorSnapshot* report, uint8_t player_slot) {
    static unsigned trace_reports;
    const bool trace = server_carry_trace_enabled() &&
        report != NULL && report->carrier_player != 0u &&
        trace_reports < 32u;
    if (trace)
        ++trace_reports;
    if (report == NULL || player_slot >= BLUEWAKE_COOP_PLAYERS ||
        report->active == 0u || report->actor_id == 0u ||
        !bluewake_coop_actor_profile_can_be_carried(report->profile_name) ||
        report->carrier_player != (uint8_t)(player_slot + 1u) ||
        report->carry_prop == 0u) {
        if (trace)
            server_log_message(stdout,
                "[player-carry-check] reject=report slot=%u id=%016llX "
                "active=%u profile=%04X carrier=%u prop=%u\n",
                (unsigned)player_slot + 1u,
                (unsigned long long)report->actor_id,
                (unsigned)report->active, (unsigned)report->profile_name,
                (unsigned)report->carrier_player,
                (unsigned)report->carry_prop);
        return false;
    }
    const BlueWakeCoopTransform* player =
        &g_shared_frame.transforms[player_slot];
    if (player->active == 0u || report->room != player->room ||
        memcmp(report->stage_name, player->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0) {
        if (trace)
            server_log_message(stdout,
                "[player-carry-check] reject=scene slot=%u id=%016llX "
                "player-active=%u player=%.8s/%d report=%.8s/%d\n",
                (unsigned)player_slot + 1u,
                (unsigned long long)report->actor_id,
                (unsigned)player->active, player->stage_name,
                (int)player->room, report->stage_name, (int)report->room);
        return false;
    }

    bool actor_id_seen = false;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (g_simulators[shard] == INVALID_SOCKET)
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i) ||
                cache->publisher_kind[i] != kSceneActorPublisherSimulator)
                continue;
            const BlueWakeCoopActorSnapshot* canonical = &cache->actors[i];
            if (canonical->actor_id == report->actor_id)
                actor_id_seen = true;
            if (canonical->active != 0u &&
                bluewake_coop_actor_profile_can_be_carried(
                    canonical->profile_name) &&
                actor_carry_identity_matches(report, canonical)) {
                if (trace)
                    server_log_message(stdout,
                        "[player-carry-check] accept slot=%u id=%016llX "
                        "shard=%u cache-index=%u\n",
                        (unsigned)player_slot + 1u,
                        (unsigned long long)report->actor_id,
                        (unsigned)shard, (unsigned)i);
                if (trace)
                    g_server_trace_carry_actor_id = report->actor_id;
                return true;
            }
        }
    }
    if (trace)
        server_log_message(stdout,
            "[player-carry-check] reject=identity slot=%u id=%016llX "
            "profile=%04X actor-id-seen=%u\n",
            (unsigned)player_slot + 1u,
            (unsigned long long)report->actor_id,
            (unsigned)report->profile_name, actor_id_seen ? 1u : 0u);
    return false;
}

// Process only authenticated carry/release reports while a simulator owns a
// player's shard. Full player actor polls remain ignored in this mode so they
// cannot replace simulator AI or scene state.
static uint16_t reconcile_simulator_shard_player_carries_locked(
    const BlueWakeCoopPlayerActorPoll* poll, uint8_t player_slot,
    uint64_t connection_generation) {
    static unsigned trace_loose_reports;
    if (poll == NULL || player_slot >= BLUEWAKE_COOP_PLAYERS)
        return 0u;
    uint16_t accepted = 0u;
    for (uint16_t i = 0u; i < poll->actor_count; ++i) {
        const BlueWakeCoopActorSnapshot* report = &poll->actors[i];
        if (!bluewake_coop_actor_profile_can_be_carried(
                report->profile_name) || report->actor_id == 0u)
            continue;
        const ActorCarryAuthority* authority =
            actor_carry_authority_find(report->actor_id);
        const bool current_carry_publisher = authority != NULL &&
            authority->publisher_slot == player_slot &&
            authority->publisher_kind == kSceneActorPublisherPlayer &&
            authority->publisher_generation == connection_generation;
        if (report->carrier_player == (uint8_t)(player_slot + 1u)) {
            if (!player_carry_report_matches_simulator_identity_locked(
                    report, player_slot))
                continue;
        } else if (report->carrier_player != 0u ||
                   !current_carry_publisher) {
            continue;
        }
        const bool reconciled = reconcile_actor_carry_report(
            report, player_slot, kSceneActorPublisherPlayer,
            player_slot, connection_generation);
        if (reconciled && accepted != UINT16_MAX)
            ++accepted;
        if (reconciled && report->carrier_player == 0u &&
            report->actor_id == g_server_trace_carry_actor_id &&
            server_carry_trace_enabled() && trace_loose_reports < 12u) {
            ++trace_loose_reports;
            const ActorCarryAuthority* authority =
                actor_carry_authority_find(report->actor_id);
            server_log_message(stdout,
                "[player-carry-loose-report] slot=%u id=%016llX "
                "revision=%u report-pos=%08X,%08X,%08X "
                "authority-held=%u authority-pos=%08X,%08X,%08X\n",
                (unsigned)player_slot + 1u,
                (unsigned long long)report->actor_id,
                (unsigned)report->revision,
                (unsigned)report->position_bits[0],
                (unsigned)report->position_bits[1],
                (unsigned)report->position_bits[2],
                authority != NULL ? (unsigned)authority->held : 0u,
                authority != NULL
                    ? (unsigned)authority->actor.position_bits[0] : 0u,
                authority != NULL
                    ? (unsigned)authority->actor.position_bits[1] : 0u,
                authority != NULL
                    ? (unsigned)authority->actor.position_bits[2] : 0u);
        }
    }
    return accepted;
}

static void actor_carry_authorities_release_player(uint8_t player_slot) {
    if (player_slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY; ++i) {
        ActorCarryAuthority* authority = &g_actor_carry_authorities[i];
        if (!authority->valid ||
            authority->publisher_kind != kSceneActorPublisherPlayer ||
            authority->publisher_slot != player_slot)
            continue;
        if (authority->held != 0u) {
            authority->actor.carrier_player = 0u;
            authority->actor.carrier_offset_valid = 0u;
            authority->actor.carry_capability_flags = 0u;
            memset(authority->actor.carrier_offset_position_bits, 0,
                   sizeof(authority->actor.carrier_offset_position_bits));
            authority->actor.carrier_offset_yaw = 0;
            authority->held = 0u;
            if (authority->actor.revision != UINT32_MAX)
                ++authority->actor.revision;
        }

        // If another connected shard has a live copy of this exact actor,
        // hand pose publication to it. This also covers a prop the departing
        // player already released: its in-flight trajectory still belongs to
        // that publisher until another live scene shard confirms the release
        // pose. The replacement may cache an older pose, so retain the
        // canonical pose until that confirmation arrives.
        const int source = scene_actor_source_shard_for_live_actor(
            authority->actor.stage_name, authority->actor.room,
            authority->actor.actor_id);
        if (source < 0 || source == (int)player_slot ||
            source >= (int)BLUEWAKE_COOP_SIMULATOR_SHARDS)
            continue;
        const uint8_t source_shard = (uint8_t)source;
        const SceneActorCache* cache = &g_scene_actor_caches[source_shard];
        for (uint16_t actor_index = 0u;
             actor_index < cache->actor_count; ++actor_index) {
            if (!scene_actor_cache_record_is_current(source_shard,
                                                     actor_index))
                continue;
            const BlueWakeCoopActorSnapshot* cached =
                &cache->actors[actor_index];
            if (cached->active == 0u ||
                !actor_carry_identity_matches(cached, &authority->actor))
                continue;
            const bool simulator =
                g_simulators[source_shard] != INVALID_SOCKET;
            authority->publisher_slot = source_shard;
            authority->publisher_kind = simulator
                ? kSceneActorPublisherSimulator : kSceneActorPublisherPlayer;
            authority->publisher_generation = simulator
                ? g_simulator_connection_generation[source_shard]
                : g_connection_generation[source_shard];
            authority->publisher_revision = cached->revision;
            authority->release_pending = 1u;
            authority->actor.owner_slot = simulator
                ? BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR : source_shard;
            if (authority->ownership_epoch != UINT32_MAX)
                ++authority->ownership_epoch;
            break;
        }
    }
}

static bool scene_actor_has_active_copy_on_other_shard(
    uint8_t tombstone_shard, const BlueWakeCoopActorSnapshot* tombstone) {
    if (tombstone == NULL || tombstone_shard >=
            BLUEWAKE_COOP_SIMULATOR_SHARDS)
        return false;
    BlueWakeCoopTransform tombstone_scene = {0};
    tombstone_scene.active = 1u;
    tombstone_scene.room = tombstone->room;
    memcpy(tombstone_scene.stage_name, tombstone->stage_name,
           sizeof(tombstone_scene.stage_name));
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (shard == tombstone_shard)
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (candidate->active != 0u &&
                candidate->actor_id == tombstone->actor_id &&
                bluewake_coop_actor_snapshot_in_play_space(
                    candidate, &tombstone_scene))
                return true;
        }
    }
    return false;
}

static bool placed_tbox_tombstone_is_pending_claim(
    const BlueWakeCoopActorSnapshot* actor) {
    if (actor == NULL || actor->active != 0u ||
        actor->profile_name != BLUEWAKE_COOP_TBOX_PROFILE ||
        actor->runtime_created != 0u || actor->spawn_room != -1 ||
        !bluewake_coop_stage_name_valid(actor->stage_name))
        return false;
    const int8_t room = bluewake_coop_tbox_scene_room(
        actor->room, actor->spawn_angles[0]);
    const uint64_t entity_id = bluewake_coop_tbox_world_entity_id(
        actor->stage_name, room, actor->parameters);
    if (entity_id == 0u)
        return false;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &g_world_state.objects[i];
        if (object->entity_id == entity_id &&
            object->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
            object->room == room &&
            memcmp(object->stage_name, actor->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return false;
    }
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        const BlueWakeCoopTransform* transform =
            &g_shared_frame.transforms[slot];
        if ((g_shared_frame.connected_player_mask &
             (uint8_t)(1u << slot)) != 0u && transform->active != 0u &&
            transform->room == room &&
            memcmp(transform->stage_name, actor->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
            return true;
    }
    return false;
}

static void retire_scene_tombstones(uint8_t shard) {
    if (shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS)
        return;
    SceneActorCache* cache = &g_scene_actor_caches[shard];
    for (uint16_t i = 0u; i < cache->actor_count;) {
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        const int source_shard = scene_actor_source_shard(
            actor->stage_name, actor->room);
        const bool hidden_by_live_source = source_shard >= 0 &&
            source_shard != (int)shard &&
            actor_shard_connected((uint8_t)source_shard) &&
            scene_cache_has_actor_in_play_space(
                &g_scene_actor_caches[source_shard],
                (uint8_t)source_shard, actor->stage_name, actor->room, true);
        const bool pending_placed_tbox_claim =
            placed_tbox_tombstone_is_pending_claim(actor);
        const bool durable_terminal_enemy =
            actor->active == 0u && terminal_enemy_ledger_has_actor(actor);
        const bool retired = cache->actors[i].active == 0u &&
            cache->tombstone_sequence[i] != 0u &&
            !durable_terminal_enemy &&
            !pending_placed_tbox_claim &&
            ((cache->suspended[i] != 0u && hidden_by_live_source) ||
             (cache->suspended[i] == 0u &&
              g_shared_frame.simulator_sequence >=
                  cache->tombstone_sequence[i] &&
              g_shared_frame.simulator_sequence -
                  cache->tombstone_sequence[i] >= 2u &&
              tombstone_acknowledged_by_scene_players(cache, i) &&
              !scene_actor_has_active_copy_on_other_shard(
                  shard, actor)));
        if (!retired) {
            ++i;
            continue;
        }
        --cache->actor_count;
        cache->actors[i] = cache->actors[cache->actor_count];
        cache->published_actors[i] =
            cache->published_actors[cache->actor_count];
        cache->publisher_kind[i] =
            cache->publisher_kind[cache->actor_count];
        cache->tombstone_sequence[i] =
            cache->tombstone_sequence[cache->actor_count];
        cache->tombstone_ack_mask[i] =
            cache->tombstone_ack_mask[cache->actor_count];
        cache->suspended[i] = cache->suspended[cache->actor_count];
        cache->revision_generation[i] =
            cache->revision_generation[cache->actor_count];
        cache->observation_sequence[i] =
            cache->observation_sequence[cache->actor_count];
        cache->movebox_change_sequence[i] =
            cache->movebox_change_sequence[cache->actor_count];
        cache->kamome_state_sequence[i] =
            cache->kamome_state_sequence[cache->actor_count];
        cache->enemy_state_sequence[i] =
            cache->enemy_state_sequence[cache->actor_count];
        memset(&cache->actors[cache->actor_count], 0,
               sizeof(cache->actors[0]));
        memset(&cache->published_actors[cache->actor_count], 0,
               sizeof(cache->published_actors[0]));
        cache->publisher_kind[cache->actor_count] =
            kSceneActorPublisherNone;
        cache->revision_generation[cache->actor_count] = 0u;
        cache->observation_sequence[cache->actor_count] = 0u;
        cache->movebox_change_sequence[cache->actor_count] = 0u;
        cache->kamome_state_sequence[cache->actor_count] = 0u;
        cache->enemy_state_sequence[cache->actor_count] = 0u;
        cache->tombstone_sequence[cache->actor_count] = 0u;
        cache->tombstone_ack_mask[cache->actor_count] = 0u;
        cache->suspended[cache->actor_count] = 0u;
    }
}

static void append_scene_tombstones(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform,
    uint8_t excluded_shard) {
    if (frame == NULL || transform == NULL || transform->active == 0u)
        return;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            const BlueWakeCoopActorSnapshot* tombstone = &cache->actors[i];
            const bool durable =
                scene_actor_cache_record_is_durable_tombstone(cache, i);
            if (tombstone->active != 0u || cache->suspended[i] != 0u ||
                cache->tombstone_sequence[i] == 0u ||
                (!durable && !scene_actor_cache_record_is_current(shard, i)) ||
                !bluewake_coop_actor_snapshot_in_play_space(tombstone,
                                                             transform))
                continue;
            // Player-owned Red Lions can be deleted by the very shard that
            // owns the scene. The owner still needs the tombstone in its
            // frame so every connected peer can acknowledge the despawn
            // before a later sea transition recreates that same boat ID.
            if (!durable && shard == excluded_shard &&
                (tombstone->profile_name != BLUEWAKE_COOP_SHIP_PROFILE ||
                 tombstone->runtime_created != 1u ||
                 tombstone->owner_player == 0u))
                continue;
            // A bird cleanup can be reported by a shard that never cached
            // its live copy (for example, a room transition during initial
            // observation). Do not let either placed or runtime KAMOME
            // tombstones erase the same still-live sea actor. Once every
            // shard has dropped that identity, the tombstone can flow.
            if (tombstone->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
                scene_actor_has_active_copy_on_other_shard(shard, tombstone))
                continue;
            uint16_t existing = 0u;
            while (existing < frame->actor_count &&
                   frame->actors[existing].actor_id != tombstone->actor_id)
                ++existing;
            if (existing < frame->actor_count) {
                // Observation sequence only says when this active copy was
                // sampled. It does not prove a new actor lifetime, so a
                // retained deletion remains authoritative until tombstone
                // acknowledgement/retirement removes it.
                frame->actors[existing] = *tombstone;
                uint8_t owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
                uint32_t ownership_epoch = 0u;
                const int source_shard = scene_actor_source_shard(
                    transform->stage_name, transform->room);
                (void)scene_actor_authority_locked(
                    transform->stage_name, transform->room, source_shard,
                    &owner_slot, &ownership_epoch);
                frame->actors[existing].owner_slot = owner_slot;
                frame->actors[existing].ownership_epoch =
                    tombstone->ownership_epoch > ownership_epoch
                        ? tombstone->ownership_epoch : ownership_epoch;
                continue;
            }
            if (frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
                return;
            frame->actors[frame->actor_count] = *tombstone;
            uint8_t owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
            uint32_t ownership_epoch = 0u;
            const int source_shard = scene_actor_source_shard(
                transform->stage_name, transform->room);
            (void)scene_actor_authority_locked(
                transform->stage_name, transform->room, source_shard,
                &owner_slot, &ownership_epoch);
            frame->actors[frame->actor_count].owner_slot = owner_slot;
            frame->actors[frame->actor_count].ownership_epoch =
                tombstone->ownership_epoch > ownership_epoch
                    ? tombstone->ownership_epoch : ownership_epoch;
            ++frame->actor_count;
        }
    }
}

static bool queue_runtime_birth_grant_locked(
    uint8_t slot, const BlueWakeCoopRuntimeBirthGrant* grant) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || grant == NULL || grant->token == 0u)
        return false;
    for (uint8_t i = 0u;
         i < g_pending_runtime_birth_grant_counts[slot]; ++i) {
        if (g_pending_runtime_birth_grants[slot][i].token == grant->token) {
            g_pending_runtime_birth_grants[slot][i] = *grant;
            return true;
        }
    }
    if (g_pending_runtime_birth_grant_counts[slot] >=
        BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_CAPACITY)
        return false;
    g_pending_runtime_birth_grants[slot]
        [g_pending_runtime_birth_grant_counts[slot]++] = *grant;
    return true;
}

static bool runtime_birth_grant_queue_has_capacity_locked(
    uint8_t slot, uint32_t token) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || token == 0u)
        return false;
    for (uint8_t i = 0u;
         i < g_pending_runtime_birth_grant_counts[slot]; ++i)
        if (g_pending_runtime_birth_grants[slot][i].token == token)
            return true;
    return g_pending_runtime_birth_grant_counts[slot] <
           BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_CAPACITY;
}

static BlueWakeCoopBombTxnRecord* bomb_transaction_find_locked(
    uint8_t slot, uint64_t operation_id) {
    for (uint16_t i = 0u;
         i < g_key_progress_auth.bomb_transaction_count; ++i) {
        BlueWakeCoopBombTxnRecord* txn =
            &g_key_progress_auth.bomb_transactions[i];
        if (txn->slot == slot && txn->operation_id == operation_id)
            return txn;
    }
    return NULL;
}

static uint16_t bomb_reservation_count_locked(void) {
    uint16_t count = 0u;
    for (uint16_t i = 0u;
         i < g_key_progress_auth.bomb_transaction_count; ++i)
        if (g_key_progress_auth.bomb_transactions[i].state ==
                BLUEWAKE_COOP_BOMB_TXN_RESERVED)
            ++count;
    return count;
}

static bool player_has_bomb_reservation_locked(uint8_t slot) {
    for (uint16_t i = 0u;
         i < g_key_progress_auth.bomb_transaction_count; ++i) {
        const BlueWakeCoopBombTxnRecord* txn =
            &g_key_progress_auth.bomb_transactions[i];
        if (txn->slot == slot && txn->state ==
                BLUEWAKE_COOP_BOMB_TXN_RESERVED)
            return true;
    }
    return false;
}

// Authenticated slot comes only from serve_player's TCP connection. All
// checks, canonical updates, and durable operation recording run under the
// caller-held exclusive state lock.
static bool bomb_transaction_apply_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* request) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || request == NULL ||
        g_bomb_txn_persistence_failed || g_session_store_path[0] == '\0' ||
        g_progress_reducer.canonical.ready != 1u)
        return false;
    BlueWakeCoopBombTxnRecord* existing =
        bomb_transaction_find_locked(slot, request->entity_id);
    if (request->kind == BLUEWAKE_COOP_WORLD_BOMB_RESERVE) {
        if (existing != NULL) {
            return existing->before_sequence ==
                       request->award_before_sequence &&
                   existing->before_count ==
                       request->award_before_resources[1] &&
                   existing->state == BLUEWAKE_COOP_BOMB_TXN_RESERVED;
        }
        const uint8_t slot_bit = (uint8_t)(1u << slot);
        const bool source_current =
            (g_progress_reducer.inventory_key_sequence_seen_mask &
             slot_bit) != 0u &&
            g_progress_reducer.last_inventory_key_sequence[slot] ==
                request->award_before_sequence &&
            (g_progress_reducer.bomb_sequence_seen_mask & slot_bit) != 0u &&
            g_progress_reducer.last_bomb_sequence[slot] ==
                request->award_before_sequence &&
            g_progress_reducer.last_bomb_count[slot] ==
                request->award_before_resources[1];
        // One unresolved transaction per player makes the exact before/after
        // source transition unambiguous. Other players may reserve in parallel.
        bool slot_has_reservation = false;
        for (uint16_t i = 0u;
             i < g_key_progress_auth.bomb_transaction_count; ++i) {
            const BlueWakeCoopBombTxnRecord* txn =
                &g_key_progress_auth.bomb_transactions[i];
            if (txn->slot == slot && txn->state ==
                    BLUEWAKE_COOP_BOMB_TXN_RESERVED)
                slot_has_reservation = true;
        }
        const uint16_t reserved = bomb_reservation_count_locked();
        const bool available = g_progress_reducer.canonical.resources[1] >
            reserved;
        if (g_key_progress_auth.bomb_transaction_count >=
                BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY)
            return false;
        BlueWakeCoopBombTxnRecord* txn =
            &g_key_progress_auth.bomb_transactions[
                g_key_progress_auth.bomb_transaction_count++];
        *txn = (BlueWakeCoopBombTxnRecord){
            .operation_id = request->entity_id,
            .before_sequence = request->award_before_sequence,
            .before_count = request->award_before_resources[1],
            .slot = slot,
            .state = source_current && available && !slot_has_reservation
                ? BLUEWAKE_COOP_BOMB_TXN_RESERVED
                : BLUEWAKE_COOP_BOMB_TXN_REJECTED,
        };
        if (!server_session_store_flush_runtime_births_locked()) {
            --g_key_progress_auth.bomb_transaction_count;
            memset(txn, 0, sizeof(*txn));
            g_bomb_txn_persistence_failed = true;
            return false;
        }
        return txn->state == BLUEWAKE_COOP_BOMB_TXN_RESERVED;
    }

    if (request->kind != BLUEWAKE_COOP_WORLD_BOMB_FINISH || existing == NULL)
        return false;
    const bool committed = request->value == 1u;
    if (existing->before_sequence != request->award_before_sequence ||
        existing->before_count != request->award_before_resources[1])
        return false;
    if (existing->state == BLUEWAKE_COOP_BOMB_TXN_COMMITTED)
        return committed && existing->after_sequence ==
                   request->award_after_sequence &&
               existing->after_count == request->award_after_resources[1];
    if (existing->state == BLUEWAKE_COOP_BOMB_TXN_CANCELLED)
        return !committed;
    if (existing->state != BLUEWAKE_COOP_BOMB_TXN_RESERVED)
        return false;

    const uint8_t slot_bit = (uint8_t)(1u << slot);
    const BlueWakeCoopBombTxnRecord prior_txn = *existing;
    const uint8_t prior_canonical_bombs =
        g_progress_reducer.canonical.resources[1];
    const uint64_t prior_bomb_sequence =
        g_progress_reducer.last_bomb_sequence[slot];
    const uint8_t prior_bomb_count =
        g_progress_reducer.last_bomb_count[slot];
    const uint8_t prior_last_resource =
        g_progress_reducer.last_resources[slot][1];
    const uint8_t prior_resource_seen =
        g_progress_reducer.resources_seen_mask[slot];
    const uint8_t prior_bomb_seen =
        g_progress_reducer.bomb_sequence_seen_mask;
    if (!committed) {
        if ((g_progress_reducer.bomb_sequence_seen_mask & slot_bit) != 0u &&
            g_progress_reducer.last_bomb_count[slot] !=
                request->award_before_resources[1])
            return false;
        existing->state = BLUEWAKE_COOP_BOMB_TXN_CANCELLED;
    } else {
        const uint64_t after_sequence = request->award_after_sequence;
        const uint8_t after_count = request->award_after_resources[1];
        if (after_sequence <= existing->before_sequence ||
            (uint16_t)after_count + 1u != existing->before_count ||
            g_progress_reducer.canonical.resources[1] == 0u ||
            (g_progress_reducer.bomb_sequence_seen_mask & slot_bit) == 0u ||
            (g_progress_reducer.last_bomb_sequence[slot] >= after_sequence &&
             g_progress_reducer.last_bomb_count[slot] != after_count) ||
            (g_progress_reducer.last_bomb_sequence[slot] >
                 existing->before_sequence &&
             g_progress_reducer.last_bomb_sequence[slot] < after_sequence &&
             g_progress_reducer.last_bomb_count[slot] !=
                 existing->before_count &&
             g_progress_reducer.last_bomb_count[slot] != after_count))
            return false;
        // Bomb deltas from this player are held while its reservation exists.
        // Apply the one canonical debit here, then seed the bomb-only source
        // baseline so the next ordinary sample cannot charge it again.
        --g_progress_reducer.canonical.resources[1];
        if (g_progress_reducer.last_bomb_sequence[slot] < after_sequence)
            g_progress_reducer.last_bomb_sequence[slot] = after_sequence;
        g_progress_reducer.last_bomb_count[slot] = after_count;
        g_progress_reducer.last_resources[slot][1] = after_count;
        g_progress_reducer.resources_seen_mask[slot] |= 0x02u;
        existing->after_sequence = after_sequence;
        existing->after_count = after_count;
        existing->state = BLUEWAKE_COOP_BOMB_TXN_COMMITTED;
    }
    if (!server_session_store_flush_runtime_births_locked()) {
        *existing = prior_txn;
        g_progress_reducer.canonical.resources[1] = prior_canonical_bombs;
        g_progress_reducer.last_bomb_sequence[slot] = prior_bomb_sequence;
        g_progress_reducer.last_bomb_count[slot] = prior_bomb_count;
        g_progress_reducer.last_resources[slot][1] = prior_last_resource;
        g_progress_reducer.resources_seen_mask[slot] = prior_resource_seen;
        g_progress_reducer.bomb_sequence_seen_mask = prior_bomb_seen;
        g_bomb_txn_persistence_failed = true;
        return false;
    }
    return true;
}

static BlueWakeCoopBeedleTxnRecord* beedle_transaction_find_locked(
    uint8_t slot, uint64_t operation_id) {
    for (uint16_t i = 0u;
         i < g_key_progress_auth.beedle_transaction_count; ++i) {
        BlueWakeCoopBeedleTxnRecord* txn =
            &g_key_progress_auth.beedle_transactions[i];
        if (txn->slot == slot && txn->operation_id == operation_id)
            return txn;
    }
    return NULL;
}

static uint32_t beedle_reserved_buy_rupees_locked(void) {
    uint32_t total = 0u;
    for (uint16_t i = 0u;
         i < g_key_progress_auth.beedle_transaction_count; ++i) {
        const BlueWakeCoopBeedleTxnRecord* txn =
            &g_key_progress_auth.beedle_transactions[i];
        if (txn->state == BLUEWAKE_COOP_BEEDLE_TXN_RESERVED &&
            txn->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_BUY)
            total += txn->price;
    }
    return total;
}

static uint32_t beedle_reserved_sale_rupees_locked(void) {
    uint32_t total = 0u;
    for (uint16_t i = 0u;
         i < g_key_progress_auth.beedle_transaction_count; ++i) {
        const BlueWakeCoopBeedleTxnRecord* txn =
            &g_key_progress_auth.beedle_transactions[i];
        if (txn->state == BLUEWAKE_COOP_BEEDLE_TXN_RESERVED &&
            txn->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL)
            total += txn->price;
    }
    return total;
}

static bool player_has_beedle_reservation_locked(uint8_t slot) {
    for (uint16_t i = 0u;
         i < g_key_progress_auth.beedle_transaction_count; ++i) {
        const BlueWakeCoopBeedleTxnRecord* txn =
            &g_key_progress_auth.beedle_transactions[i];
        if (txn->slot == slot &&
            txn->state == BLUEWAKE_COOP_BEEDLE_TXN_RESERVED)
            return true;
    }
    return false;
}

static bool player_has_beedle_sale_reservation_locked(
    uint8_t slot, uint8_t* item_id_out) {
    for (uint16_t i = 0u;
         i < g_key_progress_auth.beedle_transaction_count; ++i) {
        const BlueWakeCoopBeedleTxnRecord* txn =
            &g_key_progress_auth.beedle_transactions[i];
        if (txn->slot != slot ||
            txn->state != BLUEWAKE_COOP_BEEDLE_TXN_RESERVED ||
            txn->kind != BLUEWAKE_COOP_BEEDLE_OPERATION_SELL)
            continue;
        if (item_id_out != NULL)
            *item_id_out = txn->item_id;
        return true;
    }
    return false;
}

static bool beedle_transaction_apply_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* request) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || request == NULL ||
        g_beedle_txn_persistence_failed || g_session_store_path[0] == '\0' ||
        g_progress_reducer.canonical.ready != 1u)
        return false;
    BlueWakeCoopBeedleTxnRecord* existing =
        beedle_transaction_find_locked(slot, request->entity_id);
    if (request->kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE) {
        const uint16_t message =
            BLUEWAKE_COOP_BEEDLE_TRADE_MESSAGE(request->source_parameters);
        const bool sale = bluewake_coop_beedle_trade_message_is_sale(message);
        const uint8_t item = BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(request->value);
        const uint8_t quantity =
            BLUEWAKE_COOP_BEEDLE_TRADE_QUANTITY(request->value);
        const uint16_t unit_price =
            BLUEWAKE_COOP_BEEDLE_TRADE_UNIT_PRICE(request->value);
        const uint16_t price =
            BLUEWAKE_COOP_BEEDLE_TRADE_RUPEES(request->source_parameters);
        const uint16_t before = request->award_before_rupees;
        uint8_t expected_sale_item = 0u;
        if (sale &&
            (unit_price == 0u || unit_price > 5000u ||
             !bluewake_coop_beedle_sale_item(message, &expected_sale_item) ||
             item != expected_sale_item))
            return false;
        if (!sale && unit_price != 0u)
            return false;
        if (existing != NULL)
            return (existing->state == BLUEWAKE_COOP_BEEDLE_TXN_RESERVED ||
                    existing->state == BLUEWAKE_COOP_BEEDLE_TXN_COMMITTED) &&
                existing->price == price && existing->before_rupees == before &&
                existing->message_id == message && existing->item_id == item &&
                existing->quantity == quantity &&
                existing->unit_price == unit_price;
        if (g_key_progress_auth.beedle_transaction_count >=
            BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY)
            return false;
        for (uint16_t i = 0u;
             i < g_key_progress_auth.beedle_transaction_count; ++i) {
            const BlueWakeCoopBeedleTxnRecord* txn =
                &g_key_progress_auth.beedle_transactions[i];
            if (txn->slot == slot && txn->state ==
                    BLUEWAKE_COOP_BEEDLE_TXN_RESERVED)
                return false;
        }

        const BlueWakeCoopProgress* progress =
            &g_progress_reducer.canonical;
        const uint32_t wallet_cap = progress->capacities[0] == 0u ? 200u :
            progress->capacities[0] == 1u ? 1000u : 5000u;
        const bool wallet_current =
            (g_player_last_progress_seen_mask & (uint8_t)(1u << slot)) != 0u
                ? g_player_last_progress[slot].rupees == before
                : before == progress->rupees;
        bool affordable = false;
        if (!sale) {
            affordable = wallet_current && before >= price &&
                (uint32_t)price <= progress->rupees &&
                beedle_reserved_buy_rupees_locked() + price <= progress->rupees;
        } else {
            const uint8_t bag = item == 0x1Fu ||
                (item >= 0x45u && item <= 0x4Bu) ? 0u : UINT8_MAX;
            uint16_t owned = 0u;
            if (wallet_current && bag < BLUEWAKE_COOP_PROGRESS_BAGS) {
                for (uint32_t i = 0u;
                     i < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++i) {
                    const uint32_t index = bag *
                        BLUEWAKE_COOP_PROGRESS_BAG_SLOTS + i;
                    if (progress->bag_items[index] == item)
                        owned = (uint16_t)(owned + progress->bag_counts[index]);
                }
                uint16_t reserved = 0u;
                for (uint16_t i = 0u;
                     i < g_key_progress_auth.beedle_transaction_count; ++i) {
                    const BlueWakeCoopBeedleTxnRecord* txn =
                        &g_key_progress_auth.beedle_transactions[i];
                    if (txn->state == BLUEWAKE_COOP_BEEDLE_TXN_RESERVED &&
                        txn->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL &&
                        txn->item_id == item)
                        reserved = (uint16_t)(reserved + txn->quantity);
                }
                const uint32_t wallet_room = wallet_cap > before
                    ? wallet_cap - before : 0u;
                const uint64_t uncapped_payout =
                    (uint64_t)unit_price * quantity;
                const uint32_t expected_payout =
                    (uint32_t)(uncapped_payout < wallet_room
                        ? uncapped_payout : wallet_room);
                affordable = price == expected_payout && reserved <= owned &&
                    quantity <= owned - reserved &&
                    (uint32_t)progress->rupees +
                        beedle_reserved_sale_rupees_locked() + price <=
                        wallet_cap;
            }
        }
        BlueWakeCoopBeedleTxnRecord* txn =
            &g_key_progress_auth.beedle_transactions[
                g_key_progress_auth.beedle_transaction_count++];
        *txn = (BlueWakeCoopBeedleTxnRecord){
            .operation_id = request->entity_id,
            .price = price,
            .before_rupees = before,
            .message_id = message,
            .unit_price = unit_price,
            .item_id = item,
            .quantity = quantity,
            .kind = sale ? BLUEWAKE_COOP_BEEDLE_OPERATION_SELL
                         : BLUEWAKE_COOP_BEEDLE_OPERATION_BUY,
            .slot = slot,
            .state = affordable ? BLUEWAKE_COOP_BEEDLE_TXN_RESERVED
                                : BLUEWAKE_COOP_BEEDLE_TXN_REJECTED,
        };
        if (!server_session_store_flush_runtime_births_locked()) {
            --g_key_progress_auth.beedle_transaction_count;
            memset(txn, 0, sizeof(*txn));
            g_beedle_txn_persistence_failed = true;
            return false;
        }
        return affordable;
    }

    if (request->kind != BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH ||
        existing == NULL || existing->before_rupees !=
            request->award_before_rupees)
        return false;
    const bool committed = request->value == 1u;
    const uint32_t expected_after = existing->kind ==
            BLUEWAKE_COOP_BEEDLE_OPERATION_SELL
        ? (uint32_t)existing->before_rupees + existing->price
        : existing->before_rupees >= existing->price
            ? (uint32_t)existing->before_rupees - existing->price
            : UINT32_MAX;
    if (existing->state == BLUEWAKE_COOP_BEEDLE_TXN_COMMITTED)
        return committed && request->award_after_rupees ==
            existing->after_rupees;
    if (existing->state == BLUEWAKE_COOP_BEEDLE_TXN_CANCELLED)
        return !committed;
    if (existing->state != BLUEWAKE_COOP_BEEDLE_TXN_RESERVED)
        return false;
    if (committed && (expected_after > 5000u ||
        request->award_after_rupees != expected_after))
        return false;
    const BlueWakeCoopProgressReducer prior_reducer = g_progress_reducer;
    const BlueWakeCoopBeedleTxnRecord prior_txn = *existing;
    if (!committed) {
        existing->state = BLUEWAKE_COOP_BEEDLE_TXN_CANCELLED;
    } else {
        const bool sale = existing->kind ==
            BLUEWAKE_COOP_BEEDLE_OPERATION_SELL;
        if (!bluewake_coop_progress_reducer_apply_beedle_trade(
                &g_progress_reducer, slot, sale, existing->item_id,
                existing->quantity, existing->price,
                existing->before_rupees))
            return false;
        existing->after_rupees = (uint16_t)expected_after;
        existing->state = BLUEWAKE_COOP_BEEDLE_TXN_COMMITTED;
    }
    if (!server_session_store_flush_runtime_births_locked()) {
        g_progress_reducer = prior_reducer;
        *existing = prior_txn;
        g_beedle_txn_persistence_failed = true;
        return false;
    }
    return true;
}

static void copy_runtime_birth_grants_locked(
    uint8_t slot, BlueWakeCoopFrame* frame) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || frame == NULL)
        return;
    frame->runtime_birth_grant_count =
        g_pending_runtime_birth_grant_counts[slot];
    if (frame->runtime_birth_grant_count != 0u)
        memcpy(frame->runtime_birth_grants,
               g_pending_runtime_birth_grants[slot],
               (size_t)frame->runtime_birth_grant_count *
                   sizeof(frame->runtime_birth_grants[0]));
}

static void clear_runtime_birth_grants_locked(uint8_t slot) {
    if (slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    memset(g_pending_runtime_birth_grants[slot], 0,
           sizeof(g_pending_runtime_birth_grants[slot]));
    g_pending_runtime_birth_grant_counts[slot] = 0u;
}

// Validate stable runtime snapshots against persisted server-issued identity
// rows. Snapshots from pre-grant publishers can carry a process-local ID that
// is not derivable from the creation signature; keep relaying those transient
// IDs for compatibility, but never persist them as restart-stable identities.
// New births use the request/grant path in reconcile below.
static bool record_runtime_actor_identity_locked(
    const BlueWakeCoopActorSnapshot* actor) {
    if (actor == NULL || actor->runtime_created == 0u)
        return true;
    if (actor->runtime_created != 1u || actor->parent_is_root > 1u ||
        actor->parent_is_root != (actor->parent_actor_id == 0u))
        return false;

    const uint64_t signature = actor->parent_is_root != 0u
        ? bluewake_coop_runtime_actor_id(
              actor->stage_name, actor->spawn_room, actor->profile_name,
              actor->parameters, actor->spawn_position_bits)
        : bluewake_coop_runtime_child_signature_id(
              actor->parent_actor_id, actor->stage_name, actor->spawn_room,
              actor->profile_name, actor->parameters,
              actor->spawn_position_bits);
    const uint64_t expected_actor_id = signature != 0u
        ? bluewake_coop_runtime_actor_instance_id(
              signature, actor->runtime_spawn_ordinal)
        : 0u;
    if (signature == 0u || expected_actor_id == 0u)
        return false;
    if (actor->actor_id != expected_actor_id)
        return true;

    BlueWakeCoopRuntimeIdentityLedger* ledger =
        &g_runtime_birth_authority.identities;
    for (uint16_t i = 0u; i < ledger->count; ++i) {
        const BlueWakeCoopRuntimeIdentityRecord* known =
            &ledger->records[i];
        if (known->actor_id == actor->actor_id ||
            (known->signature_id == signature &&
             known->spawn_ordinal == actor->runtime_spawn_ordinal))
            return known->actor_id == actor->actor_id &&
                   known->signature_id == signature &&
                   known->spawn_ordinal == actor->runtime_spawn_ordinal;
    }

    if (ledger->count >=
        BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY) {
        static unsigned overflow_reports;
        if (overflow_reports < 4u) {
            ++overflow_reports;
            printf("Runtime actor identity ledger is full; new identity "
                   "will not survive a server restart.\n");
        }
        return true;
    }
    BlueWakeCoopRuntimeIdentityRecord* record =
        &ledger->records[ledger->count++];
    record->signature_id = signature;
    record->actor_id = actor->actor_id;
    record->spawn_ordinal = actor->runtime_spawn_ordinal;
    return true;
}

// A single live player may carry a placed/runtime actor at a time. Actor
// snapshots are received under g_state_lock, so the first authenticated
// carrier claim wins until that publisher sends a release or disconnects.
static bool actor_carrier_claim_conflicts_locked(
    uint8_t publisher_slot, uint64_t actor_id) {
    if (publisher_slot >= BLUEWAKE_COOP_PLAYERS || actor_id == 0u)
        return true;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_PLAYERS; ++shard) {
        if (shard == publisher_slot || !actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i) ||
                cache->suspended[i] != 0u ||
                cache->publisher_kind[i] != kSceneActorPublisherPlayer ||
                cache->revision_generation[i] !=
                    g_connection_generation[shard])
                continue;
            const BlueWakeCoopActorSnapshot* carried = &cache->actors[i];
            if (carried->active != 0u && carried->actor_id == actor_id &&
                carried->carrier_player == (uint8_t)(shard + 1u))
                return true;
        }
    }
    return false;
}

static bool same_shared_item_identity(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL && first->actor_id != 0u &&
        first->actor_id == second->actor_id &&
        first->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
        second->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
        first->parameters == second->parameters &&
        first->runtime_created == second->runtime_created &&
        first->runtime_spawn_ordinal == second->runtime_spawn_ordinal &&
        first->parent_is_root == second->parent_is_root &&
        first->parent_actor_id == second->parent_actor_id &&
        first->room == second->room && first->spawn_room == second->spawn_room &&
        memcmp(first->stage_name, second->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
        memcmp(first->spawn_position_bits, second->spawn_position_bits,
               sizeof(first->spawn_position_bits)) == 0;
}

static void reconcile_simulator_actors(
                                       const BlueWakeCoopActorSnapshot* actors,
                                       uint16_t actor_count,
                                       uint8_t simulator_shard,
                                       uint8_t expected_ship_owner,
                                       uint8_t expected_pig_carrier_slot,
                                       uint64_t server_sequence,
                                       uint64_t connection_generation) {
    SceneActorCache* cache = &g_scene_actor_caches[simulator_shard];
    // Cache reconciliation receives actor polls repeatedly. Build one bounded
    // ID index per poll rather than scanning the full retained cache for each
    // incoming actor (up to 4,096 x 1,023 comparisons per publisher poll).
    BlueWakeCoopActorCacheIndex actor_id_index;
    bool actor_id_index_ready = bluewake_coop_actor_cache_index_build(
        &actor_id_index, cache->actors, cache->actor_count);
    const uint8_t publisher_kind =
        g_simulators[simulator_shard] != INVALID_SOCKET
            ? kSceneActorPublisherSimulator : kSceneActorPublisherPlayer;
    if (server_tbox_trace_enabled()) {
        static unsigned poll_trace_reports;
        unsigned incoming_tboxes = 0u;
        unsigned incoming_empty_markers = 0u;
        unsigned cached_tboxes = 0u;
        for (uint16_t i = 0u; i < actor_count; ++i) {
            incoming_tboxes += actors[i].profile_name ==
                BLUEWAKE_COOP_TBOX_PROFILE ? 1u : 0u;
            incoming_empty_markers += actors[i].actor_id == 0u ? 1u : 0u;
        }
        for (uint16_t i = 0u; i < cache->actor_count; ++i)
            cached_tboxes += cache->actors[i].profile_name ==
                BLUEWAKE_COOP_TBOX_PROFILE ? 1u : 0u;
        if ((incoming_tboxes != 0u || incoming_empty_markers != 0u) &&
            poll_trace_reports < 40u) {
            ++poll_trace_reports;
            printf("[coop-tbox-poll] shard=%u publisher=%u sequence=%llu "
                   "incoming=%u tboxes=%u empty-markers=%u "
                   "cache-before=%u cached-tboxes=%u\n",
                   (unsigned)simulator_shard, (unsigned)publisher_kind,
                   (unsigned long long)server_sequence,
                   (unsigned)actor_count, incoming_tboxes,
                   incoming_empty_markers, (unsigned)cache->actor_count,
                   cached_tboxes);
        }
    }
    for (uint16_t incoming = 0u; incoming < actor_count; ++incoming) {
        const BlueWakeCoopActorSnapshot* actor = &actors[incoming];
        const bool trace_ship_ingress =
            publisher_kind == kSceneActorPublisherSimulator &&
            actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
            server_ship_ingress_trace_once(actor->actor_id);
        if (trace_ship_ingress)
            printf("[coop-ship-ingress] shard=%u publisher=%u seq=%llu "
                   "id=%016llX owner=%u runtime=%u parent=%016llX root=%u "
                   "stage=%.8s room=%d spawn-room=%d active=%u\n",
                   (unsigned)simulator_shard, (unsigned)publisher_kind,
                   (unsigned long long)server_sequence,
                   (unsigned long long)actor->actor_id,
                   (unsigned)actor->owner_player,
                   (unsigned)actor->runtime_created,
                   (unsigned long long)actor->parent_actor_id,
                   (unsigned)actor->parent_is_root,
                   (const char*)actor->stage_name, (int)actor->room,
                   (int)actor->spawn_room, (unsigned)actor->active);
        if (reconcile_actor_carry_report(
                actor, simulator_shard, publisher_kind,
                publisher_kind == kSceneActorPublisherPlayer
                    ? simulator_shard : BLUEWAKE_COOP_PLAYERS,
                connection_generation)) {
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=omitted reason=consumed-by-carry-reconciliation\n");
            // The pickup reservation may be accepted just before this
            // authoritative carry snapshot arrives. Once this exact actor is
            // confirmed held, release only its uncommitted pickup reservation
            // so it cannot enter the synthetic reward path on another client.
            if (actor->active != 0u && actor->carrier_player != 0u &&
                actor->profile_name == BLUEWAKE_COOP_ITEM_PROFILE &&
                actor->actor_id != 0u) {
                const ActorCarryAuthority* authority =
                    actor_carry_authority_find(actor->actor_id);
                if (authority != NULL && authority->held != 0u &&
                    actor_carry_identity_matches(actor, &authority->actor) &&
                    authority->actor.carrier_player == actor->carrier_player &&
                    bluewake_coop_world_state_cancel_carried_pickup(
                        &g_world_state, actor->actor_id,
                        actor->stage_name)) {
                    printf("Cancelled pending pickup reservation for carried "
                           "item %016llX stage=%.8s.\n",
                           (unsigned long long)actor->actor_id,
                           actor->stage_name);
                }
            }
            continue;
        }
        // A player may claim only its own physical carry relationship.
        // Carrier zero is a release and is valid from any publisher. A
        // headless simulator has no authenticated player identity, so it may
        // relay actor poses/releases but cannot claim an actor for a player.
        if (actor->carrier_player != 0u &&
            (publisher_kind != kSceneActorPublisherPlayer ||
             expected_ship_owner == 0u ||
             actor->carrier_player != expected_ship_owner)) {
            static unsigned invalid_actor_carrier_reports;
            if (invalid_actor_carrier_reports < 16u) {
                ++invalid_actor_carrier_reports;
                printf("Rejected actor carrier claim: publisher=%u slot=%u "
                       "claim=%u actor=%016llX.\n",
                       (unsigned)publisher_kind,
                       (unsigned)expected_ship_owner,
                       (unsigned)actor->carrier_player,
                       (unsigned long long)actor->actor_id);
            }
            // A stale cached claim from this same authenticated publisher
            // must not survive a spoof attempt. Clear just its claim while
            // retaining the last canonical pose/object state.
            if (publisher_kind == kSceneActorPublisherPlayer) {
                for (uint16_t cached = 0u; cached < cache->actor_count;
                     ++cached) {
                    if (cache->actors[cached].actor_id == actor->actor_id &&
                        cache->publisher_kind[cached] == publisher_kind &&
                        cache->revision_generation[cached] ==
                            connection_generation) {
                        cache->actors[cached].carrier_player = 0u;
                        memset(cache->actors[cached]
                                   .carrier_offset_position_bits,
                               0, sizeof(cache->actors[cached]
                                   .carrier_offset_position_bits));
                        cache->actors[cached].carrier_offset_yaw = 0;
                        cache->actors[cached].carrier_offset_valid = 0u;
                        cache->published_actors[cached].carrier_player =
                            0u;
                        memset(cache->published_actors[cached]
                                   .carrier_offset_position_bits,
                               0, sizeof(cache->published_actors[cached]
                                   .carrier_offset_position_bits));
                        cache->published_actors[cached]
                            .carrier_offset_yaw = 0;
                        cache->published_actors[cached]
                            .carrier_offset_valid = 0u;
                        break;
                    }
                }
            }
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=rejected reason=invalid-carrier-claim claim=%u\n",
                       (unsigned)actor->carrier_player);
            continue;
        }
        if (actor->carrier_player != 0u &&
            actor_carrier_claim_conflicts_locked(
                simulator_shard, actor->actor_id)) {
            static unsigned competing_actor_carrier_reports;
            if (competing_actor_carrier_reports < 16u) {
                ++competing_actor_carrier_reports;
                printf("Rejected competing actor carrier claim: player=%u "
                       "actor=%016llX.\n",
                       (unsigned)expected_ship_owner,
                       (unsigned long long)actor->actor_id);
            }
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=rejected reason=competing-carrier-claim claim=%u\n",
                       (unsigned)actor->carrier_player);
            continue;
        }
        if (getenv("BLUEWAKE_COOP_TRACE_ENEMY_HEALTH") != NULL &&
            actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
            actor->active == 0u) {
            static struct {
                uint8_t shard;
                uint8_t publisher;
                uint64_t actor_id;
            } moblin_tombstone_trace_keys[128];
            bool already_reported = false;
            size_t free_trace_index =
                sizeof(moblin_tombstone_trace_keys) /
                sizeof(moblin_tombstone_trace_keys[0]);
            for (size_t trace_index = 0u;
                 trace_index < sizeof(moblin_tombstone_trace_keys) /
                                   sizeof(moblin_tombstone_trace_keys[0]);
                 ++trace_index) {
                if (moblin_tombstone_trace_keys[trace_index].actor_id == 0u &&
                    free_trace_index ==
                        sizeof(moblin_tombstone_trace_keys) /
                            sizeof(moblin_tombstone_trace_keys[0]))
                    free_trace_index = trace_index;
                if (moblin_tombstone_trace_keys[trace_index].actor_id ==
                        actor->actor_id &&
                    moblin_tombstone_trace_keys[trace_index].shard ==
                        simulator_shard &&
                    moblin_tombstone_trace_keys[trace_index].publisher ==
                        publisher_kind) {
                    already_reported = true;
                    break;
                }
            }
            if (!already_reported) {
                if (free_trace_index <
                    sizeof(moblin_tombstone_trace_keys) /
                        sizeof(moblin_tombstone_trace_keys[0])) {
                    moblin_tombstone_trace_keys[free_trace_index].actor_id =
                        actor->actor_id;
                    moblin_tombstone_trace_keys[free_trace_index].shard =
                        simulator_shard;
                    moblin_tombstone_trace_keys[free_trace_index].publisher =
                        publisher_kind;
                }
                uint16_t cached_index = 0u;
                while (cached_index < cache->actor_count &&
                       cache->actors[cached_index].actor_id != actor->actor_id)
                    ++cached_index;
                const BlueWakeCoopActorSnapshot* cached =
                    cached_index < cache->actor_count
                        ? &cache->actors[cached_index] : NULL;
                printf("[coop-moblin-ingress] shard=%u publisher=%u "
                       "id=%016llX active=0 health=%d/%d flags=%02X "
                       "action=%d switch=%d room=%d stage=%.8s "
                       "cache-index=%u cache-count=%u cached-active=%u "
                       "cached-hp=%d/%d cached-action=%d\n",
                       (unsigned)simulator_shard,
                       (unsigned)publisher_kind,
                       (unsigned long long)actor->actor_id,
                       (int)actor->health, (int)actor->max_health,
                       (unsigned)actor->state_flags,
                       (int)actor->moblin_action,
                       (int)actor->spawn_angles[2], (int)actor->room,
                       (const char*)actor->stage_name,
                       (unsigned)cached_index, (unsigned)cache->actor_count,
                       cached != NULL ? (unsigned)cached->active : 0u,
                       cached != NULL ? (int)cached->health : -1,
                       cached != NULL ? (int)cached->max_health : -1,
                       cached != NULL ? (int)cached->moblin_action : -1);
            }
        }
        if (actor->profile_name == BLUEWAKE_COOP_BOMB_PROFILE &&
            (actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL) != 0u) {
            static unsigned bomb_visual_receive_reports;
            if (bomb_visual_receive_reports++ < 32u)
                printf("[coop-bomb-relay] ingress shard=%u seq=%llu "
                       "id=%016llX active=%u rest=%d kind=%u flags=%02X\n",
                       (unsigned)simulator_shard + 1u,
                       (unsigned long long)server_sequence,
                       (unsigned long long)actor->actor_id,
                       (unsigned)actor->active,
                       (int)actor->bomb_rest_time,
                       (unsigned)actor->bomb_explosion_visual_kind,
                       (unsigned)actor->state_flags);
        }
        static unsigned tbox_receive_reports[BLUEWAKE_COOP_SIMULATOR_SHARDS];
        if (actor->profile_name == BLUEWAKE_COOP_TBOX_PROFILE &&
            simulator_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS &&
            tbox_receive_reports[simulator_shard] < 16u) {
            ++tbox_receive_reports[simulator_shard];
            printf("[coop-tbox-receive] shard=%u publisher=%u sequence=%llu "
                   "id=%016llX active=%u stage=%.8s runtime-room=%d "
                   "home-angle-x=%04X params=%08X item=%04X\n",
                   (unsigned)simulator_shard, (unsigned)publisher_kind,
                   (unsigned long long)server_sequence,
                   (unsigned long long)actor->actor_id,
                   (unsigned)actor->active, (const char*)actor->stage_name,
                   (int)actor->room,
                   (unsigned)(uint16_t)actor->spawn_angles[0],
                   actor->parameters,
                   (unsigned)(uint16_t)actor->spawn_angles[2]);
        }
        BlueWakeCoopActorSnapshot granted_actor;
        if (reconcile_pig_carry_report(
                actor, simulator_shard, expected_pig_carrier_slot,
                connection_generation, server_sequence))
            continue;
        // Actor snapshots returned in a player's next poll can include
        // replicas from the previous server frame. A foreign owner may report
        // a correction for an identity already known on another shard (for
        // example shared enemy health), but cannot introduce another actor ID
        // into this shard's cache. Carry reports and boats use their own
        // per-actor ownership rules above/below.
        bool foreign_owner_echo = false;
        if (publisher_kind == kSceneActorPublisherPlayer &&
            actor->profile_name != BLUEWAKE_COOP_SHIP_PROFILE &&
            actor->owner_slot != BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED &&
            actor->owner_slot != simulator_shard) {
            for (uint8_t owner_shard = 0u;
                 owner_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS;
                 ++owner_shard) {
                const bool simulator_connected =
                    g_simulators[owner_shard] != INVALID_SOCKET;
                const bool is_owner_cache =
                    actor->owner_slot ==
                        BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR
                        ? simulator_connected
                        : (simulator_connected
                            ? g_simulator_followed_slots[owner_shard] ==
                                  actor->owner_slot
                            : owner_shard == actor->owner_slot);
                if (!is_owner_cache || owner_shard == simulator_shard ||
                    !actor_shard_connected(owner_shard))
                    continue;
                const SceneActorCache* owner_cache =
                    &g_scene_actor_caches[owner_shard];
                for (uint16_t cached = 0u;
                     cached < owner_cache->actor_count; ++cached) {
                    if (scene_actor_cache_record_is_current(
                            owner_shard, cached) &&
                        owner_cache->actors[cached].actor_id ==
                            actor->actor_id) {
                        foreign_owner_echo = true;
                        break;
                    }
                }
                if (foreign_owner_echo)
                    break;
            }
        }
        if (publisher_kind == kSceneActorPublisherPlayer &&
            actor->profile_name != BLUEWAKE_COOP_SHIP_PROFILE &&
            actor->owner_slot != BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED &&
            actor->owner_slot != simulator_shard && !foreign_owner_echo) {
            static unsigned foreign_actor_owner_reports;
            if (foreign_actor_owner_reports++ < 32u)
                printf("Rejected foreign-owned actor echo with no known "
                       "authority identity: "
                       "publisher=%u owner=%u actor=%016llX profile=%04X "
                       "stage=%.8s room=%d.\n",
                       (unsigned)simulator_shard,
                       (unsigned)actor->owner_slot,
                       (unsigned long long)actor->actor_id,
                       (unsigned)actor->profile_name,
                       (const char*)actor->stage_name, (int)actor->room);
            continue;
        }
        BlueWakeCoopActorSnapshot released_pig;
        if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
            actor->pig_behavior == 1u) {
            released_pig = *actor;
            if (!bluewake_coop_actor_snapshot_release_disconnected_pig_carrier(
                    &released_pig,
                    g_shared_frame.connected_player_mask))
                continue;
            actor = &released_pig;
        }
        const bool trace_ship = server_ship_trace_enabled() &&
            simulator_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS &&
            actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
            g_ship_trace_reports[simulator_shard] < 12u;
        if (trace_ship) {
            ++g_ship_trace_reports[simulator_shard];
            printf("[coop-server-ship] receive shard=%u id=%016llX owner=%u "
                   "active=%u stage=%.8s room=%d spawn-room=%d runtime=%u "
                   "ordinal=%u revision=%u cache-before=%u\n",
                   (unsigned)simulator_shard,
                   (unsigned long long)actor->actor_id,
                   (unsigned)actor->owner_player, (unsigned)actor->active,
                   (const char*)actor->stage_name, (int)actor->room,
                   (int)actor->spawn_room, (unsigned)actor->runtime_created,
                   (unsigned)actor->runtime_spawn_ordinal,
                   (unsigned)actor->revision, (unsigned)cache->actor_count);
        }
        if (actor->actor_id == 0u) {
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=omitted reason=zero-actor-id\n");
            // actor_id zero is reserved for an unavailable/out-of-scope
            // cache marker, never a gameplay entity. Retire the shard's
            // previously active room-scoped records without manufacturing
            // delete tombstones; only nonzero-ID inactive snapshots are real
            // deaths. A player's owned stage-global Red Lions is different:
            // scene startup/transition can temporarily produce this marker.
            // Preserve the last sample for an unknown/loading scope and while
            // the owner remains in sea, but retire it when a valid marker says
            // the owner has entered another stage.
            unsigned retained_stage_global_ships = 0u;
            unsigned retained_stage_tboxes = 0u;
            unsigned retired_scene_actors = 0u;
            unsigned retired_tboxes = 0u;
            const uint8_t followed_slot =
                simulator_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS
                    ? g_simulator_followed_slots[simulator_shard]
                    : BLUEWAKE_COOP_SIMULATOR_SLOT;
            const bool marker_has_room_scope =
                bluewake_coop_stage_name_valid(actor->stage_name) &&
                actor->room >= 0 && actor->room < 64;
            static const uint8_t sea_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
                's', 'e', 'a'};
            const bool marker_is_sea_stage =
                memcmp(actor->stage_name, sea_stage, sizeof(sea_stage)) == 0;
            static unsigned cache_marker_trace_reports;
            if (getenv("BLUEWAKE_COOP_TRACE_ENEMY_HEALTH") != NULL &&
                cache_marker_trace_reports < 32u) {
                ++cache_marker_trace_reports;
                unsigned active_moblins = 0u;
                for (uint16_t i = 0u; i < cache->actor_count; ++i) {
                    const BlueWakeCoopActorSnapshot* cached =
                        &cache->actors[i];
                    if (cached->active != 0u &&
                        cached->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
                        memcmp(cached->stage_name, actor->stage_name,
                               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
                        (!marker_has_room_scope ||
                         cached->room == actor->room))
                        ++active_moblins;
                }
                printf("[coop-enemy-cache-marker] shard=%u publisher=%u "
                       "sequence=%llu stage=%.8s room=%d room-scope=%u "
                       "cache-before=%u matching-active-moblins=%u\n",
                       (unsigned)simulator_shard, (unsigned)publisher_kind,
                       (unsigned long long)server_sequence,
                       (const char*)actor->stage_name, (int)actor->room,
                       marker_has_room_scope ? 1u : 0u,
                       (unsigned)cache->actor_count, active_moblins);
            }
            for (uint16_t i = 0u; i < cache->actor_count;) {
                const BlueWakeCoopActorSnapshot* cached = &cache->actors[i];
                // Simulator and rendered-player actor capture can both emit
                // only this unavailable marker between native actor passes.
                // For a simulator, preserve room-local records only when the
                // marker still identifies the same stage and room. A room
                // change is an intentional scope reset; explicit nonzero-ID
                // tombstones remain the only evidence of an enemy death.
                // A player publisher's transition marker carries its new
                // room when known. Retiring its old room records prevents a
                // stale copy in that cache from pinning a placed-actor
                // tombstone forever. An unavailable Link transform uses
                // room -1 and deliberately keeps all same-stage records.
                if (cached->active != 0u &&
                    ((publisher_kind == kSceneActorPublisherPlayer &&
                      memcmp(cached->stage_name, actor->stage_name,
                             BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
                      (!marker_has_room_scope ||
                       cached->room == actor->room)) ||
                     (publisher_kind == kSceneActorPublisherSimulator &&
                      bluewake_coop_stage_name_valid(actor->stage_name) &&
                      cached->room == actor->room &&
                      memcmp(cached->stage_name, actor->stage_name,
                             BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0))) {
                    ++i;
                    continue;
                }
                if (cached->active != 0u &&
                    cached->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
                    followed_slot < BLUEWAKE_COOP_PLAYERS &&
                    cached->owner_player == (uint8_t)(followed_slot + 1u) &&
                    (!marker_has_room_scope || marker_is_sea_stage)) {
                    ++retained_stage_global_ships;
                    ++i;
                    continue;
                }
                // A room-scope marker can be emitted while the publisher
                // moves between rooms in one stage. Placed TBOX actors are
                // stage-authored objects whose room lives in home.angle.x;
                // they remain valid in their authored room even when absent
                // from the publisher's current room snapshot. Keep those
                // same-stage placements so a later room claim can still be
                // checked against the live chest identity.
                if (cached->active != 0u &&
                    cached->runtime_created == 0u &&
                    cached->profile_name == BLUEWAKE_COOP_TBOX_PROFILE &&
                    cached->spawn_room == -1 &&
                    memcmp(cached->stage_name, actor->stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
                    ++retained_stage_tboxes;
                    ++i;
                    continue;
                }
                if (cache->actors[i].active == 0u &&
                    cache->suspended[i] == 0u) {
                    ++i;
                    continue;
                }
                ++retired_scene_actors;
                retired_tboxes += cached->profile_name ==
                    BLUEWAKE_COOP_TBOX_PROFILE ? 1u : 0u;
                --cache->actor_count;
                cache->actors[i] = cache->actors[cache->actor_count];
                cache->published_actors[i] =
                    cache->published_actors[cache->actor_count];
                cache->publisher_kind[i] =
                    cache->publisher_kind[cache->actor_count];
                cache->revision_generation[i] =
                    cache->revision_generation[cache->actor_count];
                cache->observation_sequence[i] =
                    cache->observation_sequence[cache->actor_count];
                cache->movebox_change_sequence[i] =
                    cache->movebox_change_sequence[cache->actor_count];
                cache->kamome_state_sequence[i] =
                    cache->kamome_state_sequence[cache->actor_count];
                cache->enemy_state_sequence[i] =
                    cache->enemy_state_sequence[cache->actor_count];
                cache->tombstone_sequence[i] =
                    cache->tombstone_sequence[cache->actor_count];
                cache->tombstone_ack_mask[i] =
                    cache->tombstone_ack_mask[cache->actor_count];
                cache->suspended[i] = cache->suspended[cache->actor_count];
                memset(&cache->actors[cache->actor_count], 0,
                       sizeof(cache->actors[0]));
                memset(&cache->published_actors[cache->actor_count], 0,
                       sizeof(cache->published_actors[0]));
                cache->publisher_kind[cache->actor_count] =
                    kSceneActorPublisherNone;
                cache->movebox_change_sequence[cache->actor_count] = 0u;
                cache->revision_generation[cache->actor_count] = 0u;
                cache->observation_sequence[cache->actor_count] = 0u;
                cache->kamome_state_sequence[cache->actor_count] = 0u;
                cache->enemy_state_sequence[cache->actor_count] = 0u;
                cache->tombstone_sequence[cache->actor_count] = 0u;
                cache->tombstone_ack_mask[cache->actor_count] = 0u;
                cache->suspended[cache->actor_count] = 0u;
            }
            if (server_ship_trace_enabled() &&
                simulator_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS &&
                g_empty_actor_trace_reports[simulator_shard] < 8u) {
                ++g_empty_actor_trace_reports[simulator_shard];
                printf("[coop-server-empty] shard=%u retained-owned-global-ships=%u "
                       "retired-scene-actors=%u remaining=%u\n",
                       (unsigned)simulator_shard,
                       retained_stage_global_ships, retired_scene_actors,
                       (unsigned)cache->actor_count);
            }
            if (server_tbox_trace_enabled() &&
                (retained_stage_tboxes != 0u || retired_tboxes != 0u))
                printf("[coop-tbox-retire] shard=%u marker-sequence=%llu "
                       "retained-same-stage=%u retired-tboxes=%u "
                       "remaining-cache=%u\n",
                       (unsigned)simulator_shard,
                       (unsigned long long)server_sequence,
                       retained_stage_tboxes, retired_tboxes,
                       (unsigned)cache->actor_count);
            // Marker handling compacts the cache by swapping its final entry
            // into each retired slot. The index was built before this poll,
            // so its positions are no longer valid for later actors in the
            // same poll. Rebuild before continuing; if rebuilding fails, the
            // normal linear lookup below remains correct.
            actor_id_index_ready = bluewake_coop_actor_cache_index_build(
                &actor_id_index, cache->actors, cache->actor_count);
            continue;
        }
        if (is_wizzrobe_summon_door_actor(actor) &&
            !wizzrobe_summon_door_parent_is_authoritative(
                actor, simulator_shard)) {
            if (actor->runtime_birth_token != 0u &&
                runtime_birth_grant_queue_has_capacity_locked(
                    simulator_shard, actor->runtime_birth_token)) {
                const uint64_t signature =
                    bluewake_coop_runtime_child_signature_id(
                        actor->parent_actor_id, actor->stage_name,
                        actor->spawn_room, actor->profile_name,
                        actor->parameters, actor->spawn_position_bits);
                if (signature != 0u) {
                    const BlueWakeCoopRuntimeBirthGrant rejected_grant = {
                        .token = actor->runtime_birth_token,
                        .signature_id = signature,
                        .status =
                            BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_REJECTED,
                    };
                    (void)queue_runtime_birth_grant_locked(
                        simulator_shard, &rejected_grant);
                }
            }
            {
                if (trace_ship_ingress)
                    printf("[coop-ship-ingress] result=rejected reason=unauthorized-runtime-parent\n");
                continue;
            }
        }
        if (actor->runtime_birth_token != 0u) {
            if (actor->runtime_created != 1u || actor->active == 0u ||
                actor->parent_is_root > 1u ||
                actor->parent_is_root != (actor->parent_actor_id == 0u)) {
                if (trace_ship_ingress)
                    printf("[coop-ship-ingress] result=rejected reason=invalid-birth-fields\n");
                continue;
            }
            const uint64_t signature = actor->parent_is_root != 0u
                ? bluewake_coop_runtime_actor_id(
                      actor->stage_name, actor->spawn_room,
                      actor->profile_name, actor->parameters,
                      actor->spawn_position_bits)
                : bluewake_coop_runtime_child_signature_id(
                      actor->parent_actor_id, actor->stage_name,
                      actor->spawn_room, actor->profile_name,
                      actor->parameters, actor->spawn_position_bits);
            if (signature == 0u ||
                !runtime_birth_grant_queue_has_capacity_locked(
                    simulator_shard, actor->runtime_birth_token)) {
                if (trace_ship_ingress)
                    printf("[coop-ship-ingress] result=rejected reason=invalid-birth-signature-or-queue\n");
                continue;
            }
            uint16_t ordinal = 0u;
            uint64_t actor_id = 0u;
            const BlueWakeCoopRuntimeBirthResult birth_result =
                bluewake_coop_runtime_birth_authority_grant(
                    &g_runtime_birth_authority, simulator_shard,
                    connection_generation, actor->runtime_birth_token,
                    signature, &ordinal, &actor_id);
            const bool birth_grant_accepted =
                birth_result == BLUEWAKE_COOP_RUNTIME_BIRTH_GRANTED ||
                birth_result == BLUEWAKE_COOP_RUNTIME_BIRTH_REPLAYED;
            // This function runs under g_state_lock exclusively. Serialize
            // with the store worker and flush the new ordinal before this
            // snapshot can expose the actor or its accepted grant.
            const bool birth_grant_durable = birth_grant_accepted &&
                server_session_store_flush_runtime_births_locked();
            BlueWakeCoopRuntimeBirthGrant grant = {
                .token = actor->runtime_birth_token,
                .signature_id = signature,
                .actor_id = 0u,
                .spawn_ordinal = 0u,
                .status = BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_REJECTED,
            };
            if (birth_grant_durable) {
                grant.actor_id = actor_id;
                grant.spawn_ordinal = ordinal;
                grant.status = BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_ACCEPTED;
            }
            if (!queue_runtime_birth_grant_locked(simulator_shard, &grant)) {
                if (trace_ship_ingress)
                    printf("[coop-ship-ingress] result=rejected reason=birth-grant-queue-full\n");
                continue;
            }
            if (grant.status !=
                    BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_ACCEPTED) {
                printf("Rejected runtime birth token %u for player %u: "
                       "authority result=%u durable=%u.\n",
                       (unsigned)grant.token,
                       (unsigned)simulator_shard + 1u,
                       (unsigned)birth_result,
                       birth_grant_durable ? 1u : 0u);
                if (trace_ship_ingress)
                    printf("[coop-ship-ingress] result=rejected reason=birth-grant-not-durable status=%u\n",
                           (unsigned)grant.status);
                continue;
            }
            granted_actor = *actor;
            granted_actor.actor_id = grant.actor_id;
            granted_actor.runtime_spawn_ordinal = grant.spawn_ordinal;
            granted_actor.runtime_birth_token = 0u;
            actor = &granted_actor;
        } else if (!record_runtime_actor_identity_locked(actor)) {
            static unsigned identity_reject_reports;
            if (identity_reject_reports < 12u) {
                ++identity_reject_reports;
                printf("Rejected runtime actor with conflicting creation "
                       "identity: id=%016llX stage=%.8s room=%d.\n",
                       (unsigned long long)actor->actor_id,
                       actor->stage_name, (int)actor->room);
            }
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=rejected reason=runtime-identity-conflict\n");
            continue;
        }
        // Player actor polls are authenticated by their TCP slot. Do not let
        // one connected client overwrite or tombstone another player's
        // Red Lions by simply changing owner_player in the snapshot. Legacy
        // headless simulator polls keep their existing multi-owner semantics.
        if (expected_ship_owner != 0u &&
            actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
            actor->owner_player != expected_ship_owner) {
            if (trace_ship)
                printf("[coop-server-ship] reject shard=%u reason=publisher-owner-mismatch expected=%u received=%u\n",
                       (unsigned)simulator_shard,
                       (unsigned)expected_ship_owner,
                       (unsigned)actor->owner_player);
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=rejected reason=publisher-owner-mismatch expected=%u received=%u\n",
                       (unsigned)expected_ship_owner,
                       (unsigned)actor->owner_player);
            continue;
        }
        // An active Red Lions without a known owner cannot be routed to any
        // player. Do not cache it: besides silently dropping it during
        // fan-out, doing so could replace a previously authoritative,
        // owner-tagged snapshot. Keep inactive snapshots flowing so an
        // owner-zero tombstone can still remove a boat.
        if (actor->active != 0u &&
            actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
            actor->owner_player == 0u) {
            if (trace_ship)
                printf("[coop-server-ship] reject shard=%u reason=unknown-owner\n",
                       (unsigned)simulator_shard);
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=rejected reason=unknown-owner\n");
            continue;
        }
        bool owned_by_other_shard = false;
        for (uint8_t owner = 0u; owner < BLUEWAKE_COOP_SIMULATOR_SHARDS &&
             !owned_by_other_shard; ++owner) {
            if (owner == simulator_shard)
                continue;
            const SceneActorCache* other = &g_scene_actor_caches[owner];
            for (uint16_t i = 0u; i < other->actor_count; ++i) {
                if (!scene_actor_cache_record_is_current(owner, i))
                    continue;
                if (other->actors[i].actor_id == actor->actor_id) {
                    if (!same_placed_shared_enemy(
                            actor, &other->actors[i]) &&
                        !same_placed_shared_kamome(
                            actor, &other->actors[i]) &&
                        !same_placed_movebox(
                            actor, &other->actors[i]) &&
                        !same_placed_shared_pig(
                            actor, &other->actors[i]) &&
                        !same_placed_shared_pig_feed_bait(
                            actor, &other->actors[i], other, owner, actors,
                            actor_count) &&
                        !same_shared_item_identity(
                            actor, &other->actors[i]) &&
                        !runtime_shared_enemy_unique_cache_match(
                            actor, other, owner) &&
                        !same_runtime_shared_enemy_tombstone(
                            actor, &other->actors[i]) &&
                        !(actor->profile_name == BLUEWAKE_COOP_ESA_PROFILE &&
                          pig_feed_bait_was_consumed(actor->actor_id))) {
                        owned_by_other_shard = true;
                        break;
                    }
                }
            }
        }
        if (owned_by_other_shard) {
            if (trace_ship)
                printf("[coop-server-ship] reject shard=%u reason=identity-owned-by-other-shard id=%016llX\n",
                       (unsigned)simulator_shard,
                       (unsigned long long)actor->actor_id);
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=rejected reason=identity-owned-by-other-shard\n");
            continue;
        }
        uint16_t index = actor_id_index_ready && actor->actor_id != 0u
            ? bluewake_coop_actor_cache_index_find(
                  &actor_id_index, cache->actors, cache->actor_count,
                  actor->actor_id)
            : UINT16_MAX;
        if (!actor_id_index_ready || actor->actor_id == 0u) {
            index = 0u;
            while (index < cache->actor_count &&
                   cache->actors[index].actor_id != actor->actor_id)
                ++index;
        }
        if (index == UINT16_MAX)
            index = cache->actor_count;
        const bool cache_entry_new = index == cache->actor_count;
        if (getenv("BLUEWAKE_COOP_TRACE_ENEMY_HEALTH") != NULL &&
            actor->active == 0u &&
            actor_has_shared_enemy_state(actor->profile_name)) {
            const BlueWakeCoopActorSnapshot* cached =
                index < cache->actor_count ? &cache->actors[index] : NULL;
            printf("[coop-enemy-health] event=tombstone-ingress "
                   "shard=%u publisher=%u seq=%llu id=%016llX "
                   "profile=0x%04X cached-active=%u cached-health=%d/%d "
                   "incoming-health=%d/%d action=%d flags=%02X "
                   "source=%d stage=%.8s room=%d\n",
                   (unsigned)simulator_shard, (unsigned)publisher_kind,
                   (unsigned long long)server_sequence,
                   (unsigned long long)actor->actor_id,
                   (unsigned)actor->profile_name,
                   cached != NULL ? (unsigned)cached->active : 0u,
                   cached != NULL ? (int)cached->health : -1,
                   cached != NULL ? (int)cached->max_health : -1,
                   (int)actor->health, (int)actor->max_health,
                   (int)actor->bokoblin_action,
                   (unsigned)actor->state_flags,
                   scene_actor_source_shard(actor->stage_name, actor->room),
                   (const char*)actor->stage_name, (int)actor->room);
        }
        if (actor->active == 0u && actor->runtime_created == 0u &&
            actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
            index < cache->actor_count &&
            cache->actors[index].active != 0u &&
            same_placed_shared_kamome(actor, &cache->actors[index])) {
            // A placed sea bird's native delete callback also runs as its
            // local room is torn down. Preserve the authoritative copy so
            // one simulator's room transition cannot despawn it for every
            // player. The publisher omits these teardown tombstones too;
            // this is a defensive guard for clients using an older build.
            cache->published_actors[index] = cache->actors[index];
            if (getenv("BLUEWAKE_COOP_WILDLIFE_TRACE") != NULL)
                printf("[coop-kamome-tombstone] event=kept-placed-live-cache "
                       "shard=%u id=%016llX room=%d\n",
                       (unsigned)simulator_shard,
                       (unsigned long long)actor->actor_id,
                       (int)cache->actors[index].room);
            continue;
        }
        if (actor->active == 0u && actor->runtime_created == 1u &&
            actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE) {
            const BlueWakeCoopActorSnapshot* cached =
                index < cache->actor_count ? &cache->actors[index] : NULL;
            if (same_runtime_shared_kamome_tombstone(actor, cached)) {
                // Keep this shard's cleanup report as a tombstone. The
                // outgoing-frame path withholds it while another current
                // shard still has a live copy. Discarding it here would make
                // a runtime bird immortal: every shard could report cleanup
                // while each one kept its old live cache forever.
                if (getenv("BLUEWAKE_COOP_WILDLIFE_TRACE") != NULL)
                    printf("[coop-kamome-tombstone] event=retained-shard-delete "
                           "shard=%u id=%016llX room=%d\n",
                           (unsigned)simulator_shard,
                           (unsigned long long)actor->actor_id,
                           (int)cached->room);
            }
        }
        bool project_moblin_death_switch = false;
        const BlueWakeCoopActorSnapshot* moblin_death_evidence = NULL;
        uint8_t moblin_death_switch_id = 0u;
        bool project_bokoblin_death_switch = false;
        const BlueWakeCoopActorSnapshot* bokoblin_death_evidence = NULL;
        uint8_t bokoblin_death_switch_id = 0u;
        uint8_t bokoblin_death_switch_room = 0u;
        uint8_t bokoblin_death_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
        bool project_darknut_death_switch = false;
        const BlueWakeCoopActorSnapshot* darknut_death_evidence = NULL;
        uint8_t darknut_death_switch_id = 0u;
        uint8_t darknut_death_switch_room = 0u;
        uint8_t darknut_death_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
        bool project_stalfos_death_switch = false;
        uint8_t stalfos_death_switch_id = 0u;
        uint8_t stalfos_death_switch_room = 0u;
        uint8_t stalfos_death_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
        uint8_t moblin_death_switch_room = 0u;
        uint8_t moblin_death_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {0};
        if (actor->active == 0u &&
            actor_has_shared_enemy_state(actor->profile_name) &&
            index < cache->actor_count &&
            (cache->actors[index].active != 0u ||
             (terminal_enemy_ledger_has_canonical_actor(actor) &&
              (bluewake_coop_enemy_tombstone_has_terminal_presentation(actor) ||
               placed_bokoblin_tombstone_has_terminal_death(actor) ||
               bluewake_coop_moblin_tombstone_has_terminal_death(actor) ||
               bluewake_coop_darknut_tombstone_has_terminal_death(actor) ||
               (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
                bluewake_coop_stalfos_switch_proof_valid(actor)))))) {
            const BlueWakeCoopActorSnapshot* cached =
                &cache->actors[index];
            const bool same_enemy = actor->runtime_created != 0u
                ? same_runtime_shared_enemy_tombstone(actor, cached)
                : same_placed_shared_enemy(actor, cached);
            const bool terminal_moblin_tombstone_proof = same_enemy &&
                bluewake_coop_moblin_tombstone_has_terminal_death(actor);
            const bool terminal_darknut_tombstone_proof = same_enemy &&
                bluewake_coop_darknut_tombstone_has_terminal_death(actor);
            // Runtime Keese can be evicted from the bounded scene cache
            // before its inactive zero-HP poll arrives. Its server-issued
            // runtime identity is durable birth authority, so use that exact
            // ledger entry as the identity proof for this profile only.
            const bool canonical_runtime_keese_identity =
                actor->profile_name == BLUEWAKE_COOP_KEESE_PROFILE &&
                runtime_shared_enemy_identity_is_canonical(actor);
            const bool terminal_runtime_enemy_tombstone_proof =
                bluewake_coop_runtime_enemy_tombstone_death_allowed(
                    same_enemy || canonical_runtime_keese_identity, actor);
            const bool terminal_chuchu_tombstone_proof = same_enemy &&
                actor->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE &&
                bluewake_coop_enemy_tombstone_has_terminal_presentation(
                    actor);
            const bool terminal_stalfos_switch_proof = same_enemy &&
                actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
                bluewake_coop_stalfos_switch_proof_valid(actor) &&
                (uint8_t)actor->spawn_angles[2] ==
                    (uint8_t)cached->spawn_angles[2];
            const int source_shard = scene_actor_source_shard(
                actor->stage_name, actor->room);
            if (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE) {
                static unsigned moblin_tombstone_trace_reports;
                if (moblin_tombstone_trace_reports++ < 32u)
                    printf("[coop-moblin-death-gate] shard=%u publisher=%u "
                           "id=%016llX runtime=%u same=%u source=%d "
                           "cached-active=%u cached-health=%d/%d "
                           "cached-flags=%02X cached-action=%d "
                           "cached-switch=%d tombstone-terminal=%u "
                           "spawn-switch=%d room=%d stage=%.8s\n",
                           (unsigned)simulator_shard,
                           (unsigned)publisher_kind,
                           (unsigned long long)actor->actor_id,
                           (unsigned)actor->runtime_created,
                           same_enemy ? 1u : 0u, source_shard,
                           (unsigned)cached->active, (int)cached->health,
                           (int)cached->max_health,
                           (unsigned)cached->state_flags,
                           (int)cached->moblin_action,
                           (int)cached->spawn_angles[2],
                           terminal_moblin_tombstone_proof ? 1u : 0u,
                           (int)actor->spawn_angles[2], (int)actor->room,
                           (const char*)actor->stage_name);
            }
            if (same_enemy && source_shard >= 0 &&
                source_shard != (int)simulator_shard &&
                (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE ||
                 actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE ||
                 actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE) &&
                actor->runtime_created == 0u && cached->runtime_created == 0u) {
                const SceneActorCache* source_cache =
                    &g_scene_actor_caches[(uint8_t)source_shard];
                for (uint16_t source_index = 0u;
                     source_index < source_cache->actor_count; ++source_index) {
                    if (!scene_actor_cache_record_is_current(
                            (uint8_t)source_shard, source_index))
                        continue;
                    const BlueWakeCoopActorSnapshot* source_actor =
                        &source_cache->actors[source_index];
                    if (source_actor->active == 0u ||
                        !same_placed_shared_enemy(source_actor, cached) ||
                        source_actor->max_health <= 0)
                        continue;
                    if (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
                        bluewake_coop_enemy_death_switch(
                            source_actor->profile_name,
                            source_actor->health, source_actor->state_flags,
                            source_actor->bokoblin_action,
                            source_actor->moblin_action,
                            source_actor->darknut_action,
                            source_actor->spawn_angles[2],
                            &moblin_death_switch_id)) {
                        moblin_death_evidence = source_actor;
                        break;
                    }
                    if (actor->profile_name ==
                            BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
                        bluewake_coop_enemy_death_switch(
                            source_actor->profile_name,
                            source_actor->health, source_actor->state_flags,
                            source_actor->bokoblin_action,
                            source_actor->moblin_action,
                            source_actor->darknut_action,
                            source_actor->spawn_angles[2],
                            &bokoblin_death_switch_id)) {
                        bokoblin_death_evidence = source_actor;
                        break;
                    }
                    if (actor->profile_name ==
                            BLUEWAKE_COOP_DARKNUT_PROFILE &&
                        bluewake_coop_enemy_death_switch(
                            source_actor->profile_name,
                            source_actor->health, source_actor->state_flags,
                            source_actor->bokoblin_action,
                            source_actor->moblin_action,
                            source_actor->darknut_action,
                            source_actor->spawn_angles[2],
                            &darknut_death_switch_id)) {
                        darknut_death_evidence = source_actor;
                        break;
                    }
                }
            }
            if (same_enemy && source_shard >= 0 &&
                source_shard != (int)simulator_shard) {
                const bool terminal_tombstone_proof =
                    placed_bokoblin_tombstone_has_terminal_death(actor);
                const bool terminal_redead_tombstone_proof = same_enemy &&
                    actor->profile_name == BLUEWAKE_COOP_REDEAD_PROFILE &&
                    bluewake_coop_enemy_tombstone_has_terminal_presentation(
                        actor);
                const bool observed_terminal_health =
                    (cached->max_health > 0 && cached->health == 0) ||
                    terminal_tombstone_proof ||
                    terminal_redead_tombstone_proof ||
                    terminal_moblin_tombstone_proof ||
                    terminal_darknut_tombstone_proof ||
                    terminal_runtime_enemy_tombstone_proof ||
                    terminal_chuchu_tombstone_proof ||
                    terminal_stalfos_switch_proof;
                // Runtime-created Moblins have a server-validated instance
                // identity (including spawn ordinal), but no placed spawn
                // switch to project. Accept their secondary-shard death only
                // after this exact cached instance reached zero HP in the
                // retail terminal action. Placed Moblins remain gated by the
                // selected source's death-switch evidence below.
                const bool runtime_moblin_death_valid =
                    actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
                    actor->runtime_created != 0u &&
                    terminal_runtime_enemy_tombstone_proof;
                const bool replica_death_allowed =
                    bluewake_coop_enemy_replica_death_allowed(
                        (actor->profile_name !=
                             BLUEWAKE_COOP_MOBLIN_PROFILE &&
                         observed_terminal_health) ||
                            runtime_moblin_death_valid ||
                            terminal_moblin_tombstone_proof,
                        moblin_death_evidence != NULL ||
                            bokoblin_death_evidence != NULL ||
                            darknut_death_evidence != NULL);
                if (getenv("BLUEWAKE_COOP_TRACE_ENEMY_HEALTH") != NULL &&
                    observed_terminal_health)
                    printf("[coop-enemy-health] event=replica-death-accepted "
                           "shard=%u source=%u id=%016llX profile=0x%04X "
                           "health=%d/%d\n",
                           (unsigned)simulator_shard,
                           (unsigned)source_shard,
                           (unsigned long long)actor->actor_id,
                           (unsigned)actor->profile_name,
                           (int)cached->health, (int)cached->max_health);
                if (!replica_death_allowed) {
                    // A replica's early deletion must not override the scene
                    // authority's live enemy. Once this authenticated shard
                    // has already reported zero HP, however, keeping the
                    // authority's stale live copy would resurrect the enemy
                    // and prevent its deletion from converging. Moblin and
                    // Bokoblin source deaths are admitted only after that
                    // selected source reports a terminal retail action at
                    // zero HP.
                    cache->published_actors[index] = *actor;
                    continue;
                }
                if (terminal_tombstone_proof &&
                    actor->runtime_created == 0u &&
                    cached->runtime_created == 0u)
                    bokoblin_death_evidence = actor;
                if (terminal_moblin_tombstone_proof)
                    moblin_death_evidence = actor;
                if (terminal_darknut_tombstone_proof)
                    darknut_death_evidence = actor;
                if (terminal_stalfos_switch_proof) {
                    project_stalfos_death_switch = true;
                    stalfos_death_switch_id =
                        actor->stalfos_death_switch_id;
                    stalfos_death_switch_room =
                        actor->stalfos_death_switch_room;
                    memcpy(stalfos_death_stage, actor->stage_name,
                           sizeof(stalfos_death_stage));
                }
            }
            if (moblin_death_evidence == NULL && same_enemy &&
                source_shard == (int)simulator_shard)
                moblin_death_evidence = cached;
            if (same_enemy &&
                source_shard == (int)simulator_shard &&
                placed_bokoblin_tombstone_has_terminal_death(actor))
                bokoblin_death_evidence = actor;
            if (terminal_moblin_tombstone_proof)
                moblin_death_evidence = actor;
            if (terminal_stalfos_switch_proof &&
                source_shard == (int)simulator_shard) {
                project_stalfos_death_switch = true;
                stalfos_death_switch_id =
                    actor->stalfos_death_switch_id;
                stalfos_death_switch_room =
                    actor->stalfos_death_switch_room;
                memcpy(stalfos_death_stage, actor->stage_name,
                       sizeof(stalfos_death_stage));
            }
            if (same_enemy && source_shard == (int)simulator_shard &&
                actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
                actor->runtime_created == 0u && cached->runtime_created == 0u &&
                cached->max_health > 0 &&
                bluewake_coop_enemy_death_switch(
                    cached->profile_name, cached->health,
                    cached->state_flags, cached->bokoblin_action,
                    cached->moblin_action, cached->darknut_action,
                    cached->spawn_angles[2],
                    &bokoblin_death_switch_id))
                bokoblin_death_evidence = cached;
            if (same_enemy && source_shard == (int)simulator_shard &&
                actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
                actor->runtime_created == 0u && cached->runtime_created == 0u &&
                cached->max_health > 0 &&
                bluewake_coop_enemy_death_switch(
                    cached->profile_name, cached->health,
                    cached->state_flags, cached->bokoblin_action,
                    cached->moblin_action, cached->darknut_action,
                    cached->spawn_angles[2], &darknut_death_switch_id))
                darknut_death_evidence = cached;
            if (same_enemy && source_shard == (int)simulator_shard &&
                actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
                actor->runtime_created == 0u && cached->runtime_created == 0u &&
                actor->max_health > 0 &&
                bluewake_coop_enemy_death_switch(
                    actor->profile_name, actor->health, actor->state_flags,
                    actor->bokoblin_action, actor->moblin_action,
                    actor->darknut_action, actor->spawn_angles[2],
                    &darknut_death_switch_id))
                darknut_death_evidence = actor;
            if (same_enemy && moblin_death_evidence != NULL &&
                scene_actor_cache_record_is_current(simulator_shard, index) &&
                actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
                actor->runtime_created == 0u &&
                moblin_death_evidence->runtime_created == 0u &&
                moblin_death_evidence->max_health > 0 &&
                (moblin_death_evidence->state_flags &
                 BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) != 0u &&
                moblin_death_evidence->moblin_action == 20 &&
                moblin_death_evidence->health == 0) {
                // A placed Moblin's death switch is its immutable spawn
                // angle.z, not a value recovered from the inactive poll.
                // Require the cached live actor to have reached its observed
                // retail death action at zero health. This keeps room unloads
                // and other non-death removals from setting the switch.
                const uint8_t death_switch =
                    (uint8_t)moblin_death_evidence->spawn_angles[2];
                // Switch zero is valid. The progress reducer applies the
                // stage/save allowlist and rejects unconfigured values.
                if (death_switch < 0xF0u) {
                    project_moblin_death_switch = true;
                    moblin_death_switch_id = death_switch;
                    moblin_death_switch_room =
                        (uint8_t)moblin_death_evidence->room;
                    memcpy(moblin_death_stage,
                           moblin_death_evidence->stage_name,
                           sizeof(moblin_death_stage));
                }
            }
            if (same_enemy && bokoblin_death_evidence != NULL &&
                scene_actor_cache_record_is_current(simulator_shard, index) &&
                actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
                actor->runtime_created == 0u &&
                bokoblin_death_evidence->runtime_created == 0u &&
                bokoblin_death_evidence->max_health > 0 &&
                bluewake_coop_enemy_death_switch(
                    bokoblin_death_evidence->profile_name,
                    bokoblin_death_evidence->health,
                    bokoblin_death_evidence->state_flags,
                    bokoblin_death_evidence->bokoblin_action,
                    bokoblin_death_evidence->moblin_action,
                    bokoblin_death_evidence->darknut_action,
                    bokoblin_death_evidence->spawn_angles[2],
                    &bokoblin_death_switch_id)) {
                project_bokoblin_death_switch = true;
                bokoblin_death_switch_room =
                    (uint8_t)bokoblin_death_evidence->room;
                memcpy(bokoblin_death_stage,
                       bokoblin_death_evidence->stage_name,
                       sizeof(bokoblin_death_stage));
            }
            if (same_enemy && darknut_death_evidence != NULL &&
                scene_actor_cache_record_is_current(simulator_shard, index) &&
                actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
                actor->runtime_created == 0u &&
                darknut_death_evidence->runtime_created == 0u &&
                darknut_death_evidence->max_health > 0 &&
                bluewake_coop_enemy_death_switch(
                    darknut_death_evidence->profile_name,
                    darknut_death_evidence->health,
                    darknut_death_evidence->state_flags,
                    darknut_death_evidence->bokoblin_action,
                    darknut_death_evidence->moblin_action,
                    darknut_death_evidence->darknut_action,
                    darknut_death_evidence->spawn_angles[2],
                    &darknut_death_switch_id)) {
                project_darknut_death_switch = true;
                darknut_death_switch_room =
                    (uint8_t)darknut_death_evidence->room;
                memcpy(darknut_death_stage,
                       darknut_death_evidence->stage_name,
                       sizeof(darknut_death_stage));
            }
        }
        const bool had_kamome_behavior = index < cache->actor_count &&
            actor_has_shared_kamome_behavior_state(&cache->actors[index]);
        const uint8_t old_kamome_anim_state = had_kamome_behavior
            ? cache->actors[index].kamome_anim_state : 0u;
        const int8_t old_kamome_move_state = had_kamome_behavior
            ? cache->actors[index].kamome_move_state : 0;
        const int16_t old_kamome_joint_y = had_kamome_behavior
            ? cache->actors[index].kamome_joint_rotations[0] : 0;
        const int16_t old_kamome_joint_z = had_kamome_behavior
            ? cache->actors[index].kamome_joint_rotations[1] : 0;
        const int16_t old_kamome_joint_target_y = had_kamome_behavior
            ? cache->actors[index].kamome_joint_target_rotations[0] : 0;
        const int16_t old_kamome_joint_target_z = had_kamome_behavior
            ? cache->actors[index].kamome_joint_target_rotations[1] : 0;
        const uint32_t old_kamome_position_bits[3] = {
            index < cache->actor_count
                ? cache->actors[index].position_bits[0] : 0u,
            index < cache->actor_count
                ? cache->actors[index].position_bits[1] : 0u,
            index < cache->actor_count
                ? cache->actors[index].position_bits[2] : 0u};
        const int16_t old_kamome_current_angles[3] = {
            index < cache->actor_count
                ? cache->actors[index].current_angles[0] : 0,
            index < cache->actor_count
                ? cache->actors[index].current_angles[1] : 0,
            index < cache->actor_count
                ? cache->actors[index].current_angles[2] : 0};
        const int16_t old_kamome_shape_angles[3] = {
            index < cache->actor_count
                ? cache->actors[index].shape_angles[0] : 0,
            index < cache->actor_count
                ? cache->actors[index].shape_angles[1] : 0,
            index < cache->actor_count
                ? cache->actors[index].shape_angles[2] : 0};
        const uint32_t old_kamome_animation_frame =
            index < cache->actor_count
                ? cache->actors[index].animation_frame_bits : 0u;
        const uint16_t old_kamome_animation_clip = index < cache->actor_count
            ? cache->actors[index].kamome_animation_clip : 0u;
        const uint8_t old_kamome_animation_flags = index < cache->actor_count
            ? (uint8_t)(cache->actors[index].state_flags &
                (BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION |
                 BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME)) : 0u;
        const uint8_t old_kamome_animation_loop_mode =
            index < cache->actor_count
                ? cache->actors[index].kamome_animation_loop_mode : 0u;
        const int8_t old_kamome_animation_speed = index < cache->actor_count
            ? cache->actors[index].kamome_animation_speed_q4_4 : 0u;
        const uint8_t old_kamome_animation_morph = index < cache->actor_count
            ? cache->actors[index].kamome_animation_morph_frames : 0u;
        const uint8_t old_kamome_sound_animation = index < cache->actor_count
            ? cache->actors[index].kamome_sound_animation : 0u;
        const uint8_t old_kamome_target_valid = index < cache->actor_count
            ? cache->actors[index].kamome_target_valid : 0u;
        const uint8_t old_kamome_forward_target_valid =
            index < cache->actor_count
                ? cache->actors[index].kamome_forward_target_valid : 0u;
        const uint32_t old_kamome_forward_target_bits =
            index < cache->actor_count
                ? cache->actors[index].kamome_forward_target_bits : 0u;
        const uint32_t old_kamome_target_bits[3] = {
            index < cache->actor_count
                ? cache->actors[index].kamome_target_position_bits[0] : 0u,
            index < cache->actor_count
                ? cache->actors[index].kamome_target_position_bits[1] : 0u,
            index < cache->actor_count
                ? cache->actors[index].kamome_target_position_bits[2] : 0u};
        const uint64_t old_kamome_sequence = index < cache->actor_count
            ? cache->kamome_state_sequence[index] : 0u;
        const uint8_t actor_owner_player =
            simulator_shard < BLUEWAKE_COOP_PLAYERS
                ? (uint8_t)(simulator_shard + 1u) : 0u;
        const bool acknowledged_owned_ship_respawn =
            index < cache->actor_count &&
            publisher_kind == kSceneActorPublisherPlayer &&
            same_owned_ship_tombstone_respawn(
                &cache->actors[index], actor, actor_owner_player) &&
            cache->tombstone_sequence[index] != 0u &&
            cache->suspended[index] == 0u;
        const bool retained_tombstone = index < cache->actor_count &&
            cache->actors[index].active == 0u && actor->active != 0u &&
            cache->tombstone_sequence[index] != 0u &&
            cache->suspended[index] == 0u &&
            (cache->actors[index].runtime_created != 0u ||
             !actor_has_shared_enemy_state(actor->profile_name) ||
             same_placed_enemy_identity(actor, &cache->actors[index])) &&
            !acknowledged_owned_ship_respawn;
        if (retained_tombstone) {
            // A later actor revision is not proof of a respawn. The exact
            // authenticated boat owner may revive its own stable boat identity
            // with a newer active observation; all other actor tombstones
            // remain until connected players acknowledge them. Suspended
            // records created solely by disconnect may seed a fresh poll.
            cache->published_actors[index] = *actor;
            if (trace_ship)
                printf("[coop-server-ship] reject shard=%u reason=tombstone id=%016llX revision=%u tombstone=%llu ack-mask=%u connected=%u seq=%llu identity=%u\n",
                       (unsigned)simulator_shard,
                       (unsigned long long)actor->actor_id,
                       (unsigned)actor->revision,
                       (unsigned long long)cache->tombstone_sequence[index],
                       (unsigned)cache->tombstone_ack_mask[index],
                       (unsigned)g_shared_frame.connected_player_mask,
                       (unsigned long long)g_shared_frame.simulator_sequence,
                       same_owned_ship_tombstone_respawn(
                           &cache->actors[index], actor, actor_owner_player)
                           ? 1u : 0u);
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=omitted reason=retained-tombstone index=%u\n",
                       (unsigned)index);
            continue;
        }
        if (acknowledged_owned_ship_respawn && trace_ship)
            printf("[coop-server-ship] revive-after-ack shard=%u id=%016llX "
                   "owner=%u tombstone-revision=%u active-revision=%u\n",
                   (unsigned)simulator_shard,
                   (unsigned long long)actor->actor_id,
                   (unsigned)actor_owner_player,
                   (unsigned)cache->actors[index].revision,
                   (unsigned)actor->revision);
        // Enemy revision numbers identify one captured retrace. A second
        // enemy payload at that revision is a duplicate/stale observation,
        // not a newer HP or death result; same-tick deaths publish a bumped
        // revision. Preserve existing equal-revision handling for other actors.
        if (index < cache->actor_count &&
            cache->publisher_kind[index] == publisher_kind &&
            cache->revision_generation[index] == connection_generation &&
            (actor->revision < cache->actors[index].revision ||
             (actor->revision == cache->actors[index].revision &&
              actor_has_shared_enemy_state(actor->profile_name)) ||
             (cache->actors[index].active == 0u && actor->active != 0u &&
              actor->revision <= cache->actors[index].revision))) {
            // A rejected stale poll is still the publisher's current view.
            // Keep echoing the canonical correction until it catches up.
            cache->published_actors[index] = *actor;
            if (trace_ship)
                printf("[coop-server-ship] reject shard=%u reason=stale id=%016llX revision=%u cached=%u\n",
                       (unsigned)simulator_shard,
                       (unsigned long long)actor->actor_id,
                       (unsigned)actor->revision,
                       (unsigned)cache->actors[index].revision);
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=omitted reason=stale-revision index=%u incoming=%u cached=%u\n",
                       (unsigned)index, (unsigned)actor->revision,
                       (unsigned)cache->actors[index].revision);
            continue;
        }
        const bool invalid_shared_enemy_health = actor->active != 0u &&
            actor_has_shared_enemy_state(actor->profile_name) &&
            !(actor->max_health == 0 && actor->health == 0) &&
            (actor->max_health <= 0 || actor->health < 0 ||
             actor->health > actor->max_health);
        const bool previous_cache_record_current =
            scene_actor_cache_record_is_current(simulator_shard, index);
        if (invalid_shared_enemy_health) {
            // Keep this publisher's newer transform, but never let an
            // untrusted HP pair poison the canonical actor or make the whole
            // outgoing scene frame unencodable. A new enemy with no valid
            // cached health baseline is ignored until it reports one.
            if (!previous_cache_record_current) {
                if (trace_ship_ingress)
                    printf("[coop-ship-ingress] result=omitted reason=invalid-health-without-current-cache\n");
                continue;
            }
            const BlueWakeCoopActorSnapshot* cached = &cache->actors[index];
            const bool same_enemy =
                actor->runtime_created != 0u
                    ? same_runtime_shared_enemy_signature(actor, cached)
                    : same_placed_shared_enemy(actor, cached);
            if (!same_enemy || cached->active == 0u ||
                cached->max_health <= 0 || cached->health < 0 ||
                cached->health > cached->max_health) {
                if (trace_ship_ingress)
                    printf("[coop-ship-ingress] result=omitted reason=invalid-health-no-valid-baseline\n");
                continue;
            }
        }
        const BlueWakeCoopActorSnapshot* previous_actor =
            index < cache->actor_count ? &cache->actors[index] : NULL;
        if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
            actor->pig_behavior ==
                BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL &&
            !observe_pig_feed_transaction(
                actor, previous_actor, actors, actor_count, simulator_shard,
                expected_ship_owner, expected_pig_carrier_slot)) {
            if (trace_ship_ingress)
                printf("[coop-ship-ingress] result=omitted reason=pig-feed-transaction-not-authorized\n");
            continue;
        }
        if (index == cache->actor_count) {
            if (cache->actor_count >=
                    BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY) {
                if (trace_ship)
                    printf("[coop-server-ship] reject shard=%u reason=cache-capacity id=%016llX\n",
                           (unsigned)simulator_shard,
                           (unsigned long long)actor->actor_id);
                if (trace_ship_ingress)
                    printf("[coop-ship-ingress] result=omitted reason=cache-capacity count=%u\n",
                           (unsigned)cache->actor_count);
                continue;
            }
            ++cache->actor_count;
        }
        BlueWakeCoopActorSnapshot reconciled_actor = *actor;
        if (reconciled_actor.profile_name == BLUEWAKE_COOP_TBOX_PROFILE &&
            reconciled_actor.active == 0u && index < cache->actor_count) {
            const BlueWakeCoopActorSnapshot* previous =
                &cache->actors[index];
            if (previous->profile_name == BLUEWAKE_COOP_TBOX_PROFILE &&
                (previous->active != 0u ||
                 cache->tombstone_sequence[index] != 0u) &&
                previous->runtime_created == 0u &&
                previous->spawn_room == -1 &&
                memcmp(previous->stage_name, reconciled_actor.stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
                previous->parameters == reconciled_actor.parameters) {
                // Retail placed chests encode authored room and reward in
                // home.angle.x and home.angle.z. The game can clear those
                // fields while destroying the actor, before its open event
                // reaches the server. Keep the last live authored values on
                // the tombstone so the exact room/reward claim can still be
                // validated; actor_id, stage, profile, and params bind this
                // to the same placed chest lifetime.
                reconciled_actor.spawn_angles[0] = previous->spawn_angles[0];
                reconciled_actor.spawn_angles[2] = previous->spawn_angles[2];
                reconciled_actor.spawn_room = previous->spawn_room;
            }
        }
        if (invalid_shared_enemy_health) {
            reconciled_actor.max_health = cache->actors[index].max_health;
            reconciled_actor.health = cache->actors[index].health;
        }
        if (reconciled_actor.profile_name == BLUEWAKE_COOP_ESA_PROFILE &&
            reconciled_actor.active != 0u &&
            pig_feed_bait_was_consumed(reconciled_actor.actor_id))
            reconciled_actor.active = 0u;
        if (previous_cache_record_current && actor->active != 0u &&
            cache->actors[index].active != 0u &&
            (same_placed_shared_enemy(actor, &cache->actors[index]) ||
             same_runtime_shared_enemy_signature(
                 actor, &cache->actors[index])) &&
            cache->actors[index].max_health == actor->max_health &&
            cache->actors[index].health >= 0 &&
            cache->actors[index].health <= cache->actors[index].max_health &&
            actor->health >= 0 && actor->health <= actor->max_health &&
            cache->actors[index].health < reconciled_actor.health) {
            // Shared-enemy damage is monotonic while the matched cached actor
            // remains active in this scene. Room-scope retirement clears this
            // record when a later spawn should begin a fresh health lifetime.
            reconciled_actor.health = cache->actors[index].health;
        }
        if (getenv("BLUEWAKE_COOP_TRACE_ENEMY_HEALTH") != NULL &&
            actor->active != 0u &&
            actor_has_shared_enemy_state(actor->profile_name) &&
            (previous_actor == NULL ||
             previous_actor->health != actor->health ||
             reconciled_actor.health != actor->health)) {
            static unsigned health_trace_reports;
            if (health_trace_reports < 512u) {
                ++health_trace_reports;
                const int source_shard = scene_actor_source_shard(
                    actor->stage_name, actor->room);
                printf("[coop-enemy-health] event=publisher-snapshot "
                       "shard=%u publisher=%u seq=%llu source=%d "
                       "id=%016llX profile=0x%04X stage=%.8s room=%d "
                       "prev=%d incoming=%d canonical=%d max=%d "
                       "revision=%u prev-revision=%u cache-index=%u "
                       "cache-count=%u current=%u\n",
                       (unsigned)simulator_shard, (unsigned)publisher_kind,
                       (unsigned long long)server_sequence, source_shard,
                       (unsigned long long)actor->actor_id,
                       (unsigned)actor->profile_name,
                       (const char*)actor->stage_name, (int)actor->room,
                       previous_actor != NULL
                           ? (int)previous_actor->health : -1,
                       (int)actor->health, (int)reconciled_actor.health,
                       (int)reconciled_actor.max_health,
                       (unsigned)actor->revision,
                       previous_actor != NULL
                           ? (unsigned)previous_actor->revision : 0u,
                       (unsigned)index, (unsigned)cache->actor_count,
                       previous_cache_record_current ? 1u : 0u);
            }
        }
        if (same_placed_movebox(actor, previous_actor)) {
            if (placed_movebox_transform_changed(actor, previous_actor)) {
                bool movebox_echo = false;
                for (uint8_t shard = 0u;
                     shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
                    if (shard == simulator_shard ||
                        !actor_shard_connected(shard))
                        continue;
                    const SceneActorCache* other =
                        &g_scene_actor_caches[shard];
                    for (uint16_t other_index = 0u;
                         other_index < other->actor_count; ++other_index) {
                        if (other->movebox_change_sequence[other_index] == 0u ||
                            !scene_actor_cache_record_is_current(
                                shard, other_index))
                            continue;
                        const BlueWakeCoopActorSnapshot* other_actor =
                            &other->actors[other_index];
                        if (same_placed_movebox(actor, other_actor) &&
                            !placed_movebox_transform_changed(
                                actor, other_actor)) {
                            movebox_echo = true;
                            break;
                        }
                    }
                    if (movebox_echo)
                        break;
                }
                if (!movebox_echo)
                    cache->movebox_change_sequence[index] = server_sequence;
                static unsigned movebox_receive_reports;
                if (server_movebox_trace_enabled() &&
                    movebox_receive_reports < 128u) {
                    ++movebox_receive_reports;
                    printf("[coop-movebox-relay] event=receive shard=%u "
                           "publisher=%u seq=%llu echo=%u id=%016llX "
                           "stage=%.8s "
                           "room=%u before=%08X,%08X,%08X "
                           "after=%08X,%08X,%08X\n",
                           (unsigned)simulator_shard + 1u,
                           (unsigned)publisher_kind,
                           (unsigned long long)server_sequence,
                           movebox_echo ? 1u : 0u,
                           (unsigned long long)actor->actor_id,
                           (const char*)actor->stage_name,
                           (unsigned)actor->room,
                           previous_actor != NULL
                               ? (unsigned)previous_actor->position_bits[0] : 0u,
                           previous_actor != NULL
                               ? (unsigned)previous_actor->position_bits[1] : 0u,
                           previous_actor != NULL
                               ? (unsigned)previous_actor->position_bits[2] : 0u,
                           (unsigned)actor->position_bits[0],
                           (unsigned)actor->position_bits[1],
                           (unsigned)actor->position_bits[2]);
                }
            }
        } else {
            cache->movebox_change_sequence[index] = 0u;
        }
        const bool confirmed_placed_terminal_enemy_death =
            reconciled_actor.active == 0u &&
            (project_moblin_death_switch || project_bokoblin_death_switch ||
             project_darknut_death_switch || project_stalfos_death_switch ||
             bluewake_coop_enemy_tombstone_has_terminal_presentation(actor) ||
             bluewake_coop_moblin_tombstone_has_terminal_death(actor) ||
             bluewake_coop_darknut_tombstone_has_terminal_death(actor));
        const bool confirmed_runtime_terminal_enemy_death =
            reconciled_actor.active == 0u && actor->runtime_created != 0u &&
            previous_actor != NULL &&
            same_runtime_shared_enemy_tombstone(actor, previous_actor) &&
            bluewake_coop_enemy_tombstone_has_terminal_presentation(actor);
        const bool confirmed_runtime_keese_zero_health_death =
            reconciled_actor.active == 0u && actor->active == 0u &&
            actor->runtime_created == 1u &&
            actor->profile_name == BLUEWAKE_COOP_KEESE_PROFILE &&
            actor->max_health > 0 && actor->health == 0 &&
            runtime_shared_enemy_identity_is_canonical(actor);
        const bool incoming_placed_zero_health_tombstone =
            reconciled_actor.active == 0u && actor->active == 0u &&
            previous_actor != NULL && previous_actor->active != 0u &&
            same_placed_shared_enemy(actor, previous_actor) &&
            actor_has_shared_enemy_state(actor->profile_name) &&
            actor->max_health > 0 &&
            actor->max_health == previous_actor->max_health &&
            actor->health == 0;
        const bool placed_shared_enemy_zero_health_death =
            reconciled_actor.active == 0u && actor->active == 0u &&
            previous_actor != NULL && previous_actor->active != 0u &&
            same_placed_shared_enemy(actor, previous_actor) &&
            actor_has_shared_enemy_state(actor->profile_name) &&
            (previous_actor->health == 0 ||
             incoming_placed_zero_health_tombstone ||
             bluewake_coop_enemy_tombstone_has_terminal_presentation(actor) ||
             placed_bokoblin_tombstone_has_terminal_death(actor) ||
             bluewake_coop_moblin_tombstone_has_terminal_death(actor) ||
             bluewake_coop_darknut_tombstone_has_terminal_death(actor));
        const bool placed_enemy_unload_without_death_proof =
            actor->active == 0u && actor->runtime_created == 0u &&
            actor_has_shared_enemy_state(actor->profile_name) &&
            previous_actor != NULL && previous_actor->active != 0u &&
            same_placed_shared_enemy(actor, previous_actor) &&
            !confirmed_placed_terminal_enemy_death &&
            !placed_shared_enemy_zero_health_death;
        if (placed_enemy_unload_without_death_proof) {
            // A placed enemy's native delete callback also runs when its
            // room unloads. Without a terminal action or a canonical zero-HP
            // observation, this is only a local lifecycle event; retain the
            // live canonical actor so one shard cannot erase it for peers.
            cache->published_actors[index] = *actor;
            printf("[coop-enemy-health] event=kept-live-after-unproven-tombstone "
                   "shard=%u id=%016llX profile=0x%04X health=%d/%d\n",
                   (unsigned)simulator_shard + 1u,
                   (unsigned long long)actor->actor_id,
                   (unsigned)actor->profile_name,
                   (int)previous_actor->health,
                   (int)previous_actor->max_health);
            continue;
        }
        if (confirmed_placed_terminal_enemy_death ||
            confirmed_runtime_terminal_enemy_death ||
            confirmed_runtime_keese_zero_health_death ||
            placed_shared_enemy_zero_health_death) {
            BlueWakeCoopActorSnapshot canonical_zero_proof;
            const BlueWakeCoopActorSnapshot* terminal_proof =
                project_moblin_death_switch ? moblin_death_evidence :
                project_bokoblin_death_switch ? bokoblin_death_evidence :
                project_darknut_death_switch ? darknut_death_evidence : actor;
            const bool use_canonical_zero_proof =
                (incoming_placed_zero_health_tombstone ||
                 placed_shared_enemy_zero_health_death ||
                 confirmed_runtime_keese_zero_health_death ||
                 bluewake_coop_moblin_tombstone_has_terminal_death(actor) ||
                 bluewake_coop_darknut_tombstone_has_terminal_death(actor) ||
                 bluewake_coop_enemy_tombstone_has_terminal_presentation(actor)) &&
                !project_moblin_death_switch &&
                !project_bokoblin_death_switch &&
                !project_darknut_death_switch &&
                !project_stalfos_death_switch;
            if (use_canonical_zero_proof) {
                // A placed enemy may be deleted in the same coalesced poll
                // that exposes canonical zero health. Preserve the incoming
                // tombstone when it carries a matching positive maximum and
                // zero current health; otherwise use the cached zero-health
                // snapshot. Neither path guesses a save switch.
                canonical_zero_proof =
                    (incoming_placed_zero_health_tombstone ||
                     confirmed_runtime_keese_zero_health_death ||
                     placed_bokoblin_tombstone_has_terminal_death(actor) ||
                     bluewake_coop_moblin_tombstone_has_terminal_death(actor) ||
                     bluewake_coop_darknut_tombstone_has_terminal_death(actor) ||
                     bluewake_coop_enemy_tombstone_has_terminal_presentation(actor))
                        ? *actor : *previous_actor;
                canonical_zero_proof.active = 0u;
                terminal_proof = &canonical_zero_proof;
            }
            // Runtime enemy tombstones also enter the durable ledger when the
            // server-issued runtime identity and terminal proof are canonical.
            if (terminal_proof == NULL ||
                !server_commit_terminal_enemy_death_locked(
                    terminal_proof, use_canonical_zero_proof)) {
                // Persistence failure is fail-closed: do not expose or ACK a
                // death that cannot survive the next server restart.
                cache->published_actors[index] = *actor;
                continue;
            }
        }
        const bool same_enemy_observation =
            actor->active != 0u &&
            actor_has_shared_enemy_state(actor->profile_name) &&
            index < cache->actor_count &&
            cache->published_actors[index].active != 0u &&
            cache->published_actors[index].actor_id == actor->actor_id &&
            cache->published_actors[index].profile_name ==
                actor->profile_name &&
            bluewake_coop_actor_snapshot_equal_except_pose(
                &cache->published_actors[index], actor);
        if (same_enemy_observation &&
            cache->enemy_state_sequence[index] != 0u &&
            cache->actors[index].active != 0u &&
            cache->actors[index].actor_id == actor->actor_id &&
            cache->actors[index].profile_name == actor->profile_name &&
            actor->max_health == cache->actors[index].max_health)
            copy_shared_enemy_behavior_state(&reconciled_actor,
                                             &cache->actors[index]);
        cache->actors[index] = reconciled_actor;
        if (cache_entry_new && actor_id_index_ready)
            (void)bluewake_coop_actor_cache_index_insert(
                &actor_id_index, cache->actors, cache->actor_count,
                reconciled_actor.actor_id, index);
        if (actor->active != 0u &&
            actor_has_shared_enemy_state(actor->profile_name)) {
            cache->enemy_state_sequence[index] = same_enemy_observation
                ? cache->enemy_state_sequence[index]
                : (server_sequence != 0u ? server_sequence : 1u);
        } else {
            cache->enemy_state_sequence[index] = 0u;
        }
        cache->published_actors[index] = *actor;
        if (project_moblin_death_switch && reconciled_actor.active == 0u) {
            if (bluewake_coop_progress_reducer_project_latching_switch(
                    &g_progress_reducer, moblin_death_stage,
                    moblin_death_switch_id, moblin_death_switch_room)) {
                printf("Accepted placed Moblin death %016llX from scene source %u; shared latching switch %u is set in %.8s room %u.\n",
                       (unsigned long long)actor->actor_id,
                       (unsigned)simulator_shard + 1u,
                       (unsigned)moblin_death_switch_id,
                       (const char*)moblin_death_stage,
                       (unsigned)moblin_death_switch_room);
            }
        }
        if (project_bokoblin_death_switch && reconciled_actor.active == 0u) {
            if (bluewake_coop_progress_reducer_project_latching_switch(
                    &g_progress_reducer, bokoblin_death_stage,
                    bokoblin_death_switch_id, bokoblin_death_switch_room)) {
                printf("Accepted placed Bokoblin death %016llX from scene source %u; shared latching switch %u is set in %.8s room %u.\n",
                       (unsigned long long)actor->actor_id,
                       (unsigned)simulator_shard + 1u,
                       (unsigned)bokoblin_death_switch_id,
                       (const char*)bokoblin_death_stage,
                       (unsigned)bokoblin_death_switch_room);
            }
        }
        if (project_darknut_death_switch && reconciled_actor.active == 0u) {
            if (bluewake_coop_progress_reducer_project_latching_switch(
                    &g_progress_reducer, darknut_death_stage,
                    darknut_death_switch_id, darknut_death_switch_room)) {
                printf("Accepted placed Darknut death %016llX from scene source %u; shared latching switch %u is set in %.8s room %u.\n",
                       (unsigned long long)actor->actor_id,
                       (unsigned)simulator_shard + 1u,
                       (unsigned)darknut_death_switch_id,
                       (const char*)darknut_death_stage,
                       (unsigned)darknut_death_switch_room);
            }
        }
        if (project_stalfos_death_switch && reconciled_actor.active == 0u) {
            if (bluewake_coop_progress_reducer_project_latching_switch(
                    &g_progress_reducer, stalfos_death_stage,
                    stalfos_death_switch_id, stalfos_death_switch_room)) {
                printf("Accepted placed Stalfos death proof %016llX from scene shard %u; shared latching switch %u is set in %.8s room %u.\n",
                       (unsigned long long)actor->actor_id,
                       (unsigned)simulator_shard + 1u,
                       (unsigned)stalfos_death_switch_id,
                       (const char*)stalfos_death_stage,
                       (unsigned)stalfos_death_switch_room);
            }
        }
        cache->publisher_kind[index] = publisher_kind;
        cache->revision_generation[index] = connection_generation;
        cache->observation_sequence[index] = server_sequence;
        if (actor_has_shared_kamome_behavior_state(actor)) {
            const bool same_kamome_state = had_kamome_behavior &&
                old_kamome_anim_state == actor->kamome_anim_state &&
                old_kamome_move_state == actor->kamome_move_state &&
                old_kamome_joint_y == actor->kamome_joint_rotations[0] &&
                old_kamome_joint_z == actor->kamome_joint_rotations[1] &&
                old_kamome_joint_target_y ==
                    actor->kamome_joint_target_rotations[0] &&
                old_kamome_joint_target_z ==
                    actor->kamome_joint_target_rotations[1] &&
                memcmp(old_kamome_position_bits, actor->position_bits,
                       sizeof(old_kamome_position_bits)) == 0 &&
                memcmp(old_kamome_current_angles, actor->current_angles,
                       sizeof(old_kamome_current_angles)) == 0 &&
                memcmp(old_kamome_shape_angles, actor->shape_angles,
                       sizeof(old_kamome_shape_angles)) == 0 &&
                old_kamome_animation_frame == actor->animation_frame_bits &&
                old_kamome_animation_clip == actor->kamome_animation_clip &&
                old_kamome_animation_flags == (uint8_t)(actor->state_flags &
                    (BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION |
                     BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME)) &&
                old_kamome_animation_loop_mode ==
                    actor->kamome_animation_loop_mode &&
                old_kamome_animation_speed ==
                    actor->kamome_animation_speed_q4_4 &&
                old_kamome_animation_morph ==
                    actor->kamome_animation_morph_frames &&
                old_kamome_sound_animation == actor->kamome_sound_animation &&
                old_kamome_target_valid == actor->kamome_target_valid &&
                old_kamome_forward_target_valid ==
                    actor->kamome_forward_target_valid &&
                old_kamome_forward_target_bits ==
                    actor->kamome_forward_target_bits &&
                memcmp(old_kamome_target_bits,
                       actor->kamome_target_position_bits,
                       sizeof(old_kamome_target_bits)) == 0;
            cache->kamome_state_sequence[index] = same_kamome_state
                ? old_kamome_sequence : next_kamome_state_sequence();
        } else {
            cache->kamome_state_sequence[index] = 0u;
        }
        cache->tombstone_sequence[index] = reconciled_actor.active == 0u
            ? server_sequence : 0u;
        cache->tombstone_ack_mask[index] = 0u;
        cache->suspended[index] = 0u;
        if (trace_ship_ingress)
            printf("[coop-ship-ingress] result=cached index=%u new=%u canonical-id=%016llX canonical-owner=%u\n",
                   (unsigned)index, cache_entry_new ? 1u : 0u,
                   (unsigned long long)reconciled_actor.actor_id,
                   (unsigned)reconciled_actor.owner_player);
        if (trace_ship)
            printf("[coop-server-ship] cached shard=%u id=%016llX owner=%u "
                   "active=%u cache-after=%u\n",
                   (unsigned)simulator_shard,
                   (unsigned long long)actor->actor_id,
                   (unsigned)actor->owner_player, (unsigned)actor->active,
                   (unsigned)cache->actor_count);
    }
    retire_scene_tombstones(simulator_shard);
}

static const SceneActorCache* scene_cache_for_ship_owner(
    uint8_t owner_slot, uint8_t* shard_out);

static void append_scene_ship_actors(BlueWakeCoopFrame* frame,
                                     const BlueWakeCoopTransform* transform,
                                     uint8_t excluded_owner) {
    if (frame == NULL || transform == NULL || transform->active == 0u)
        return;
    // Red Lions are projected only while the recipient is in the exact sea
    // stage. Do not let a sea-prefixed custom stage inherit boat snapshots.
    if (!bluewake_coop_transform_is_at_sea(transform))
        return;

    // Resolve each boat from the cache of the simulator currently following
    // that boat's owner (or that owner's player-published cache). Searching
    // every connected shard can resurrect an old boat record after a shard
    // switches to follow a different player.
    const BlueWakeCoopActorSnapshot* ships[BLUEWAKE_COOP_PLAYERS] = {0};
    const bool trace_projection = server_ship_trace_enabled() &&
        excluded_owner == UINT8_MAX &&
        g_ship_projection_trace_reports < 24u;
    if (trace_projection) {
        ++g_ship_projection_trace_reports;
        printf("[coop-server-ship-projection-scan] exclude=%u stage=%.8s room=%d shards=",
               (unsigned)excluded_owner, (const char*)transform->stage_name,
               (int)transform->room);
    }
    for (uint8_t owner = 0u; owner < BLUEWAKE_COOP_PLAYERS; ++owner) {
        uint8_t ship_shard = UINT8_MAX;
        const SceneActorCache* ship_cache =
            scene_cache_for_ship_owner(owner, &ship_shard);
        if (ship_cache == NULL || ship_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS ||
            !actor_shard_connected(ship_shard)) {
            if (trace_projection)
                printf("%sowner%u[no-authority-cache]",
                       owner == 0u ? "" : ",", (unsigned)owner + 1u);
            continue;
        }
        bool first_ship = true;
        if (trace_projection)
            printf("%sowner%u[shard=%u sim=%u follow=%u publisher=%u gen=%llu count=%u:",
                   owner == 0u ? "" : ",", (unsigned)owner + 1u,
                   (unsigned)ship_shard,
                   g_simulators[ship_shard] != INVALID_SOCKET ? 1u : 0u,
                   (unsigned)g_simulator_followed_slots[ship_shard],
                   g_simulators[ship_shard] != INVALID_SOCKET
                       ? (unsigned)kSceneActorPublisherSimulator
                       : (unsigned)kSceneActorPublisherPlayer,
                   (unsigned long long)(g_simulators[ship_shard] != INVALID_SOCKET
                       ? g_simulator_connection_generation[ship_shard]
                       : g_connection_generation[ship_shard]),
                   (unsigned)ship_cache->actor_count);
        for (uint16_t i = 0u; i < ship_cache->actor_count; ++i) {
            const BlueWakeCoopActorSnapshot* actor = &ship_cache->actors[i];
            if (actor->profile_name != BLUEWAKE_COOP_SHIP_PROFILE)
                continue;
            const bool current =
                scene_actor_cache_record_is_current(ship_shard, i);
            const bool stage_match =
                memcmp(actor->stage_name, "sea", sizeof("sea")) == 0 &&
                memcmp(actor->stage_name, transform->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
            const bool owner_valid = actor->owner_player != 0u &&
                actor->owner_player <= BLUEWAKE_COOP_PLAYERS;
            const bool runtime_valid = actor->runtime_created == 1u;
            const uint8_t actor_owner = owner_valid
                ? (uint8_t)(actor->owner_player - 1u) : UINT8_MAX;
            const bool ordinal_valid = owner_valid && actor_owner == owner &&
                actor->runtime_spawn_ordinal == actor_owner;
            if (trace_projection)
                printf("%s%u:%016llX/o%u/a%u/c%u/s%u/r%u/n%u/ord%u/%u/%.8s/%d/%d",
                       first_ship ? "" : ";", (unsigned)i,
                       (unsigned long long)actor->actor_id,
                       (unsigned)actor->owner_player,
                       (unsigned)actor->active, current ? 1u : 0u,
                       (unsigned)ship_cache->suspended[i],
                       actor->runtime_created,
                       stage_match ? 1u : 0u, (unsigned)actor->runtime_spawn_ordinal,
                       (unsigned)actor->revision, (const char*)actor->stage_name,
                       (int)actor->room, (int)actor->spawn_room);
            first_ship = false;
            if (!current || actor->active == 0u || !owner_valid ||
                !runtime_valid || !stage_match || !ordinal_valid)
                continue;
            if (ships[owner] == NULL ||
                actor->actor_id < ships[owner]->actor_id)
                ships[owner] = actor;
        }
        if (trace_projection)
            printf("]");
    }
    if (trace_projection) {
        printf(" selected=");
        for (uint8_t owner = 0u; owner < BLUEWAKE_COOP_PLAYERS; ++owner)
            if (ships[owner] != NULL)
                printf("%s%u:%016llX", owner == 0u ? "" : ",",
                       (unsigned)owner + 1u,
                       (unsigned long long)ships[owner]->actor_id);
        printf("\n");
    }

    for (uint8_t owner = 0u; owner < BLUEWAKE_COOP_PLAYERS; ++owner) {
        const bool owner_connected = bluewake_coop_ship_owner_connected(
            g_shared_frame.connected_player_mask, (uint8_t)(owner + 1u));
        if (trace_projection)
            printf("[coop-server-ship-projection-emit] owner=%u excluded=%u selected=%u connected=%u frame=%u\n",
                   (unsigned)owner + 1u, owner == excluded_owner ? 1u : 0u,
                   ships[owner] != NULL ? 1u : 0u,
                   owner_connected ? 1u : 0u, (unsigned)frame->actor_count);
        if (owner == excluded_owner || ships[owner] == NULL ||
            !owner_connected ||
            frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
            continue;
        bool already_present = false;
        for (uint16_t i = 0u; i < frame->actor_count; ++i)
            if (frame->actors[i].profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
                frame->actors[i].owner_player == (uint8_t)(owner + 1u)) {
                already_present = true;
                break;
            }
        if (already_present)
            continue;

        BlueWakeCoopActorSnapshot outgoing = *ships[owner];
        // Owned Red Lions snapshots may inherit a room-local spawn_room from
        // the retail actor's current scene. In co-op each owner's boat is
        // stage-global, so normalize every projection to room -1 and give the
        // recipient a local room for the replica scheduler.
        outgoing.spawn_room = -1;
        outgoing.room = transform->room;
        outgoing.runtime_created = 1u;
        outgoing.runtime_spawn_ordinal = owner;
        const uint64_t signature = bluewake_coop_runtime_actor_id(
            outgoing.stage_name, outgoing.spawn_room,
            outgoing.profile_name, outgoing.parameters,
            outgoing.spawn_position_bits);
        outgoing.actor_id = bluewake_coop_runtime_actor_instance_id(
            signature, owner);
        if (outgoing.actor_id == 0u) {
            if (trace_projection)
                printf("[coop-server-ship-projection-emit] owner=%u zero-projected-id signature=%016llX\n",
                       (unsigned)owner + 1u,
                       (unsigned long long)signature);
            continue;
        }
        bool actor_identity_present = false;
        for (uint16_t i = 0u; i < frame->actor_count; ++i) {
            BlueWakeCoopActorSnapshot* present = &frame->actors[i];
            if (present->actor_id != outgoing.actor_id ||
                present->profile_name != BLUEWAKE_COOP_SHIP_PROFILE)
                continue;
            // A previous unowned ship tombstone may retain the pre-owner
            // identity that the authoritative boat now uses. The live,
            // owner-tagged source is stronger evidence than that stale
            // tombstone; replace it instead of emitting a duplicate actor ID
            // (the frame codec correctly rejects duplicate identities).
            if (present->active == 0u && present->owner_player == 0u &&
                outgoing.active != 0u && outgoing.owner_player != 0u) {
                *present = outgoing;
            }
            actor_identity_present = true;
            break;
        }
        const uint16_t before_append_count = frame->actor_count;
        if (trace_projection)
            printf("[coop-server-ship-projection-emit] owner=%u signature=%016llX projected-id=%016llX existing=%u before=%u\n",
                   (unsigned)owner + 1u, (unsigned long long)signature,
                   (unsigned long long)outgoing.actor_id,
                   actor_identity_present ? 1u : 0u,
                   (unsigned)before_append_count);
        if (!actor_identity_present &&
            frame->actor_count < BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
            frame->actors[frame->actor_count++] = outgoing;
        if (trace_projection)
            printf("[coop-server-ship-projection-emit] owner=%u appended=%u frame=%u\n",
                   (unsigned)owner + 1u,
                   frame->actor_count > before_append_count ? 1u : 0u,
                   (unsigned)frame->actor_count);
    }
}

static bool runtime_kamome_birth_parent_is_current(
    const BlueWakeCoopActorSnapshot* actor, const SceneActorCache* cache,
    uint8_t shard) {
    if (actor == NULL || cache == NULL || shard >=
            BLUEWAKE_COOP_SIMULATOR_SHARDS || actor->active == 0u ||
        actor->runtime_created != 1u ||
        actor->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
        actor->parent_is_root != (actor->parent_actor_id == 0u))
        return false;
    const uint64_t signature = actor->parent_actor_id == 0u
        ? bluewake_coop_runtime_actor_id(
              actor->stage_name, actor->spawn_room, actor->profile_name,
              actor->parameters, actor->spawn_position_bits)
        : bluewake_coop_runtime_child_signature_id(
              actor->parent_actor_id, actor->stage_name, actor->spawn_room,
              actor->profile_name, actor->parameters,
              actor->spawn_position_bits);
    if (signature == 0u ||
        actor->actor_id != bluewake_coop_runtime_actor_instance_id(
                               signature, actor->runtime_spawn_ordinal))
        return false;
    if (actor->parent_actor_id == 0u)
        return actor->parent_is_root == 1u;

    BlueWakeCoopTransform actor_scope = {0};
    actor_scope.active = 1u;
    actor_scope.room = actor->room;
    memcpy(actor_scope.stage_name, actor->stage_name,
           sizeof(actor_scope.stage_name));
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* parent = &cache->actors[i];
        if (parent->actor_id == actor->parent_actor_id &&
            parent->active != 0u &&
            bluewake_coop_actor_snapshot_in_play_space(parent,
                                                       &actor_scope))
            return true;
    }
    return false;
}

static bool runtime_actor_has_current_birth_grant_locked(
    const BlueWakeCoopActorSnapshot* actor, uint8_t shard,
    uint64_t signature) {
    if (actor == NULL || shard >= BLUEWAKE_COOP_PLAYERS || signature == 0u)
        return false;
    const bool simulator = g_simulators[shard] != INVALID_SOCKET;
    const uint64_t generation = simulator
        ? g_simulator_connection_generation[shard]
        : g_connection_generation[shard];
    if (generation == 0u)
        return false;
    const BlueWakeCoopRuntimeBirthAuthority* authority =
        &g_runtime_birth_authority;
    for (uint16_t i = 0u; i < authority->token_count; ++i) {
        const BlueWakeCoopRuntimeBirthToken* grant = &authority->tokens[i];
        if (grant->occupied && grant->slot == shard &&
            grant->connection_generation == generation &&
            grant->signature_id == signature &&
            grant->actor_id == actor->actor_id &&
            grant->spawn_ordinal == actor->runtime_spawn_ordinal)
            return true;
    }
    return false;
}

static bool runtime_moblin_spear_birth_parent_is_current(
    const BlueWakeCoopActorSnapshot* actor, const SceneActorCache* cache,
    uint8_t shard) {
    if (actor == NULL || cache == NULL || shard >=
            BLUEWAKE_COOP_SIMULATOR_SHARDS || actor->active == 0u ||
        actor->runtime_created != 1u ||
        actor->profile_name != BLUEWAKE_COOP_BOKO_PROFILE ||
        actor->parameters != BLUEWAKE_COOP_BOKO_TYPE_MOBLIN_SPEAR ||
        actor->parent_is_root > 1u ||
        actor->parent_is_root != (actor->parent_actor_id == 0u))
        return false;
    const uint64_t signature = actor->parent_is_root != 0u
        ? bluewake_coop_runtime_actor_id(
              actor->stage_name, actor->spawn_room, actor->profile_name,
              actor->parameters, actor->spawn_position_bits)
        : bluewake_coop_runtime_child_signature_id(
              actor->parent_actor_id, actor->stage_name, actor->spawn_room,
              actor->profile_name, actor->parameters,
              actor->spawn_position_bits);
    if (signature == 0u || actor->actor_id !=
            bluewake_coop_runtime_actor_instance_id(
                signature, actor->runtime_spawn_ordinal))
        return false;
    // Retail yari_off_check creates thrown spears as root actors. Their
    // current-generation grant authenticates the birth; a deterministic ID
    // alone can be reproduced by a publisher and is not proof of a grant.
    // Scene scope is checked by the caller before projecting it to a shard.
    if (actor->parent_is_root != 0u)
        return runtime_actor_has_current_birth_grant_locked(
            actor, shard, signature);
    BlueWakeCoopTransform actor_scope = {0};
    actor_scope.active = 1u;
    actor_scope.room = actor->room;
    memcpy(actor_scope.stage_name, actor->stage_name,
           sizeof(actor_scope.stage_name));
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current(shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* parent = &cache->actors[i];
        if (parent->actor_id == actor->parent_actor_id &&
            parent->active != 0u &&
            parent->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
            bluewake_coop_actor_snapshot_in_play_space(parent,
                                                       &actor_scope))
            return true;
    }
    return false;
}

// Supported runtime enemies, KAMOME births, Moblin spear children, and player-created bombs can
// originate on a shard that is not the selected scene authority. Include root
// birds and children whose stable parent is live in the same shard and scene.
// Other runtime actors remain single-scene-source controlled.
static void append_scene_runtime_actor_births(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform,
    uint8_t source_shard) {
    if (frame == NULL || transform == NULL || transform->active == 0u ||
        source_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS ||
        frame->actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
        return;

    const SceneActorCache* source_cache =
        &g_scene_actor_caches[source_shard];
    uint16_t appended_births = 0u;
    uint8_t frame_actor_shards[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
    for (uint16_t i = 0u; i < frame->actor_count; ++i) {
        frame_actor_shards[i] =
            runtime_shared_birth_has_current_cache_record(
                &frame->actors[i], source_cache, source_shard)
                ? source_shard : UINT8_MAX;
    }
    // Project the selected scene authority first. Runtime enemies beyond the
    // ordinary actor budget are materialized by this overlay, so preserving
    // shard order here is necessary for stable identity and behavior merging.
    for (uint8_t shard_pass = 0u;
         shard_pass < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard_pass) {
        const uint8_t shard = shard_pass == 0u
            ? source_shard
            : (shard_pass <= source_shard
                ? (uint8_t)(shard_pass - 1u) : shard_pass);
        if (!actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (appended_births >= kSceneRuntimeBirthReserve)
                return;
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            const bool shared_enemy =
                actor_has_shared_enemy_state(candidate->profile_name);
            const bool runtime_kamome =
                candidate->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
                runtime_kamome_birth_parent_is_current(candidate, cache,
                                                       shard);
            const bool runtime_moblin_spear =
                candidate->profile_name == BLUEWAKE_COOP_BOKO_PROFILE &&
                runtime_moblin_spear_birth_parent_is_current(
                    candidate, cache, shard);
            const bool runtime_bomb =
                candidate->profile_name == BLUEWAKE_COOP_BOMB_PROFILE;
            if (candidate->profile_name == BLUEWAKE_COOP_BOKO_PROFILE &&
                candidate->parameters ==
                    BLUEWAKE_COOP_BOKO_TYPE_MOBLIN_SPEAR &&
                getenv("BLUEWAKE_COOP_TRACE_MOBLIN_SPEAR") != NULL) {
                static unsigned spear_route_trace_reports;
                if (spear_route_trace_reports++ < 48u) {
                    const uint64_t signature =
                        candidate->parent_actor_id != 0u
                            ? bluewake_coop_runtime_child_signature_id(
                                  candidate->parent_actor_id,
                                  candidate->stage_name,
                                  candidate->spawn_room,
                                  candidate->profile_name,
                                  candidate->parameters,
                                  candidate->spawn_position_bits)
                            : bluewake_coop_runtime_actor_id(
                                  candidate->stage_name,
                                  candidate->spawn_room,
                                  candidate->profile_name,
                                  candidate->parameters,
                                  candidate->spawn_position_bits);
                    const uint64_t expected_id = signature != 0u
                        ? bluewake_coop_runtime_actor_instance_id(
                              signature,
                              candidate->runtime_spawn_ordinal)
                        : 0u;
                    printf("[coop-moblin-spear-route] server shard=%u "
                           "id=%016llX expected=%016llX active=%u "
                           "runtime=%u root=%u parent=%016llX ordinal=%u "
                           "room=%d spawn-room=%d stage=%.8s "
                           "parent-current=%u in-view=%u shared-birth=%u\n",
                           (unsigned)shard,
                           (unsigned long long)candidate->actor_id,
                           (unsigned long long)expected_id,
                           (unsigned)candidate->active,
                           (unsigned)candidate->runtime_created,
                           (unsigned)candidate->parent_is_root,
                           (unsigned long long)candidate->parent_actor_id,
                           (unsigned)candidate->runtime_spawn_ordinal,
                           (int)candidate->room,
                           (int)candidate->spawn_room,
                           candidate->stage_name,
                           runtime_moblin_spear ? 1u : 0u,
                           bluewake_coop_actor_snapshot_in_play_space(
                               candidate, transform) ? 1u : 0u,
                           (shared_enemy || runtime_kamome ||
                            runtime_moblin_spear || runtime_bomb) ? 1u : 0u);
                }
            }
            if (candidate->active == 0u || candidate->runtime_created == 0u ||
                (!shared_enemy && !runtime_kamome &&
                 !runtime_moblin_spear && !runtime_bomb) ||
                !bluewake_coop_actor_snapshot_in_play_space(candidate,
                                                             transform))
                continue;

            bool represented = false;
            for (uint16_t j = 0u; j < frame->actor_count; ++j) {
                const BlueWakeCoopActorSnapshot* present = &frame->actors[j];
                if (present->actor_id != 0u &&
                    present->actor_id == candidate->actor_id) {
                    // Keep the selected scene copy so a reused ID cannot
                    // invalidate the whole frame. Record incompatible
                    // identities explicitly: equality of the numeric ID by
                    // itself must not make a different actor look equivalent.
                    const bool same_identity =
                        present->profile_name == candidate->profile_name &&
                        present->parameters == candidate->parameters &&
                        present->parent_actor_id ==
                            candidate->parent_actor_id &&
                        present->runtime_spawn_ordinal ==
                            candidate->runtime_spawn_ordinal &&
                        present->spawn_room == candidate->spawn_room &&
                        memcmp(present->stage_name, candidate->stage_name,
                               sizeof(present->stage_name)) == 0 &&
                        memcmp(present->spawn_position_bits,
                               candidate->spawn_position_bits,
                               sizeof(present->spawn_position_bits)) == 0;
                    if (!same_identity) {
                        static unsigned actor_id_collision_reports;
                        if (actor_id_collision_reports++ < 64u) {
                            printf("[coop-actor-id-collision] id=%016llX "
                                   "kept-profile=%04X candidate-profile=%04X "
                                   "kept-params=%08X candidate-params=%08X "
                                   "kept-parent=%016llX candidate-parent=%016llX "
                                   "kept-ordinal=%u candidate-ordinal=%u "
                                   "kept-stage=%.8s candidate-stage=%.8s\n",
                                   (unsigned long long)candidate->actor_id,
                                   (unsigned)present->profile_name,
                                   (unsigned)candidate->profile_name,
                                   (unsigned)present->parameters,
                                   (unsigned)candidate->parameters,
                                   (unsigned long long)present->parent_actor_id,
                                   (unsigned long long)candidate->parent_actor_id,
                                   (unsigned)present->runtime_spawn_ordinal,
                                   (unsigned)candidate->runtime_spawn_ordinal,
                                   present->stage_name, candidate->stage_name);
                        }
                    }
                    represented = true;
                    break;
                }
                if (runtime_kamome || runtime_moblin_spear ||
                    present->profile_name == BLUEWAKE_COOP_BOKO_PROFILE ||
                    present->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE)
                    continue;
                const uint8_t present_shard = frame_actor_shards[j];
                if (present_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS &&
                    present_shard != shard &&
                    present->active != 0u && present->runtime_created != 0u &&
                    runtime_shared_enemy_pair(
                        present, &g_scene_actor_caches[present_shard],
                        present_shard,
                        candidate, cache, shard)) {
                    represented = true;
                    break;
                }
            }
            if (represented || frame->actor_count >=
                    BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
                continue;
            BlueWakeCoopActorSnapshot outgoing = *candidate;
            if (shared_enemy) {
                merge_runtime_shared_enemy_behavior(&outgoing, shard);
                merge_runtime_shared_enemy_health(&outgoing, shard);
            }
            frame_actor_shards[frame->actor_count] = shard;
            frame->actors[frame->actor_count++] = outgoing;
            ++appended_births;
        }
    }
}

// Resolve a boat owner's live actor cache using the simulator's followed-player
// mapping. Simulator shard indices are independent of player slots. If no
// simulator follows this owner, only player-owned actor publication keyed by
// the owner slot is a valid fallback. Another player's shard is not claim
// authority just because its shard index matches the requested owner slot.
static const SceneActorCache* scene_cache_for_ship_owner(
    uint8_t owner_slot, uint8_t* shard_out) {
    if (shard_out != NULL)
        *shard_out = UINT8_MAX;
    if (owner_slot >= BLUEWAKE_COOP_PLAYERS)
        return NULL;
    if (g_simulators[owner_slot] != INVALID_SOCKET &&
        g_simulator_followed_slots[owner_slot] == owner_slot) {
        if (shard_out != NULL)
            *shard_out = owner_slot;
        return &g_scene_actor_caches[owner_slot];
    }
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard)
        if (g_simulators[shard] != INVALID_SOCKET &&
            g_simulator_followed_slots[shard] == owner_slot) {
            if (shard_out != NULL)
                *shard_out = shard;
            return &g_scene_actor_caches[shard];
        }
    // A connected simulator occupies this cache shard even when it follows a
    // different player. In that case the slot-indexed player-publisher cache
    // is stale/suppressed and must not become an authority fallback.
    if (g_simulators[owner_slot] == INVALID_SOCKET &&
        (g_player_actor_publisher_mask &
         (uint8_t)(1u << owner_slot)) != 0u) {
        if (shard_out != NULL)
            *shard_out = owner_slot;
        return &g_scene_actor_caches[owner_slot];
    }
    return NULL;
}

// A simulator reply has three reserved identities for other owners' boats.
// Some busy scenes can fill the full 257-entry shard cache, so blindly copying
// that cache leaves append_scene_ship_actors no room and silently hides every
// teammate boat from the authoritative collision/boarding shard. Preserve the
// local boat and pending deletions first, then spend the remaining local-cache
// budget on ordinary live actors; the scene-global boat fan-out fills the
// reserved slots afterward.
static void copy_simulator_actor_cache(
    BlueWakeCoopFrame* frame, const SceneActorCache* cache,
    uint8_t shard, const BlueWakeCoopTransform* followed_transform) {
    if (frame == NULL)
        return;
    frame->actor_count = 0u;
    if (cache == NULL)
        return;

    bool copied[BLUEWAKE_COOP_SCENE_ACTOR_CACHE_CAPACITY] = {false};
    for (unsigned pass = 0u; pass < 3u; ++pass) {
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
            const bool suspended_resume_candidate =
                cache->suspended[i] != 0u && actor->active == 0u &&
                cache->tombstone_sequence[i] != 0u;
            if ((cache->suspended[i] != 0u &&
                 !suspended_resume_candidate) ||
                (!suspended_resume_candidate &&
                 (actor->active != 0u
                    ? !scene_actor_cache_record_is_current(shard, i)
                    : cache->tombstone_sequence[i] == 0u)))
                continue;
            const bool local_boat =
                actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE;
            // A simulator may retain a cached Red Lions actor after its
            // followed player leaves the water. Do not echo that stale actor
            // back into an island/indoor simulator frame; it must be
            // rediscovered from the live sea scene when the player returns.
            if (local_boat &&
                (followed_transform == NULL ||
                 !bluewake_coop_transform_is_at_sea(followed_transform) ||
                 memcmp(actor->stage_name, "sea", sizeof("sea")) != 0 ||
                 memcmp(actor->stage_name, followed_transform->stage_name,
                        BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0))
                continue;
            // On a reconnect, the new simulator needs the prior live actor
            // identity as a seed so it can rebind the same local process.
            // Keep the suspended tombstone hidden from player frames; only
            // this simulator reply presents a temporary live resume candidate.
            const bool deletion = actor->active == 0u &&
                !suspended_resume_candidate;
            const bool selected = pass == 0u ? local_boat
                : pass == 1u ? (!local_boat && deletion)
                             : (!local_boat && !deletion);
            if (!selected || copied[i] ||
                frame->actor_count >=
                    BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES)
                continue;
            frame->actors[frame->actor_count] = *actor;
            if (suspended_resume_candidate)
                frame->actors[frame->actor_count].active = 1u;
            ++frame->actor_count;
            copied[i] = true;
        }
    }
}

// A headless scene simulator must have live remote-player bombs in its guest
// actor list so the scene's retail AI (for example, a rat catching a bomb) can
// interact with the real actor. The player publisher remains the origin, but
// only the simulator selected as this exact scene's authority receives the
// actor for gameplay execution. Player clients continue to receive the normal
// scene projection and keep their bomb replicas presentation-only.
static void append_scene_player_bombs_to_simulator(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform,
    uint8_t simulator_shard) {
    if (frame == NULL || transform == NULL || transform->active == 0u ||
        simulator_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS ||
        g_simulators[simulator_shard] == INVALID_SOCKET ||
        scene_actor_source_shard(transform->stage_name, transform->room) !=
            (int)simulator_shard)
        return;

    for (uint8_t owner_slot = 0u; owner_slot < BLUEWAKE_COOP_PLAYERS;
         ++owner_slot) {
        const uint8_t owner_bit = (uint8_t)(1u << owner_slot);
        if ((g_shared_frame.connected_player_mask & owner_bit) == 0u ||
            (g_player_actor_publisher_mask & owner_bit) == 0u ||
            g_simulators[owner_slot] != INVALID_SOCKET)
            continue;

        const BlueWakeCoopTransform* owner_transform =
            &g_shared_frame.transforms[owner_slot];
        if (owner_transform->active == 0u ||
            owner_transform->room != transform->room ||
            memcmp(owner_transform->stage_name, transform->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;

        const SceneActorCache* cache = &g_scene_actor_caches[owner_slot];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(owner_slot, i) ||
                cache->suspended[i] != 0u ||
                cache->publisher_kind[i] != kSceneActorPublisherPlayer ||
                cache->revision_generation[i] !=
                    g_connection_generation[owner_slot])
                continue;

            const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
            if (actor->active == 0u || actor->runtime_created != 1u ||
                actor->profile_name != BLUEWAKE_COOP_BOMB_PROFILE ||
                actor->actor_id == 0u || actor->parent_is_root != 1u ||
                actor->parent_actor_id != 0u ||
                actor->room != transform->room ||
                memcmp(actor->stage_name, transform->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
                frame_has_actor_id(frame, actor->actor_id) ||
                frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
                continue;

            frame->actors[frame->actor_count++] = *actor;
        }
    }
}

static void append_scene_placed_kamome(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform,
    int source_shard) {
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if ((source_shard >= 0 && shard == (uint8_t)source_shard) ||
            !actor_shard_connected(shard))
            continue;
        const SceneActorCache* other_cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < other_cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* actor = &other_cache->actors[i];
            if (actor->active == 0u || actor->runtime_created != 0u ||
                actor->actor_id == 0u ||
                actor->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
                actor->parent_is_root != 1u || actor->parent_actor_id != 0u ||
                !bluewake_coop_actor_snapshot_in_play_space(actor, transform))
                continue;

            bool represented = false;
            for (uint16_t j = 0u; j < frame->actor_count; ++j) {
                if (frame->actors[j].profile_name ==
                        BLUEWAKE_COOP_KAMOME_PROFILE &&
                    frame->actors[j].actor_id == actor->actor_id) {
                    represented = true;
                    break;
                }
            }
            if (represented || frame->actor_count >=
                    BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
                continue;

            BlueWakeCoopActorSnapshot outgoing = *actor;
            merge_placed_kamome_behavior(&outgoing, shard);
            frame->actors[frame->actor_count++] = outgoing;
        }
    }
}

// A player publisher can temporarily report an incomplete local actor list
// while loading, even though another player in the same scene has the enemy.
// The selected scene source remains authoritative for actors it contains;
// merge only missing placed enemies from other current publishers. Runtime
// enemy births are reconciled separately by append_scene_runtime_actor_births
// because their identity includes a per-scene spawn ordinal.
static void append_scene_missing_placed_enemies(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform,
    int source_shard) {
    if (frame == NULL || transform == NULL || transform->active == 0u ||
        source_shard < 0 ||
        source_shard >= (int)BLUEWAKE_COOP_SIMULATOR_SHARDS)
        return;

    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (shard == (uint8_t)source_shard || !actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i) ||
                cache->suspended[i] != 0u)
                continue;
            const BlueWakeCoopActorSnapshot* candidate = &cache->actors[i];
            if (candidate->active == 0u || candidate->actor_id == 0u ||
                candidate->runtime_created != 0u ||
                candidate->parent_is_root != 1u ||
                candidate->parent_actor_id != 0u ||
                !actor_has_shared_enemy_state(candidate->profile_name) ||
                !bluewake_coop_actor_snapshot_in_play_space(
                    candidate, transform) ||
                frame_has_actor_id(frame, candidate->actor_id))
                continue;
            if (frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
                frame->actor_count >=
                    BLUEWAKE_COOP_ACTOR_MAX_ENTITIES -
                        BLUEWAKE_COOP_PLAYERS - kSceneCriticalActorReserve)
                return;

            BlueWakeCoopActorSnapshot outgoing = *candidate;
            merge_placed_shared_enemy_behavior(&outgoing, shard);
            merge_placed_shared_enemy_health(&outgoing, shard);
            frame->actors[frame->actor_count++] = outgoing;
        }
    }
}

// These wildlife actors can be observed on different client/simulator
// publishers while the ordinary room list comes from one selected source.
// Merge their active room-local observations from every connected shard so
// actors absent from that selected copy are still visible to all players.
// Keep the selected source's copy when stable actor IDs overlap.
static void append_scene_wildlife_observations(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform,
    uint8_t player_slot) {
    if (frame == NULL || transform == NULL)
        return;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (!actor_shard_connected(shard))
            continue;
        const SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
            const bool placed_pig =
                actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
                actor->runtime_created == 0u &&
                actor->parent_is_root == 1u &&
                actor->parent_actor_id == 0u;
            if (actor->active == 0u ||
                (actor->profile_name != BLUEWAKE_COOP_CRAB_PROFILE &&
                 actor->profile_name != BLUEWAKE_COOP_RAT_PROFILE &&
                 !placed_pig) ||
                !bluewake_coop_actor_snapshot_in_play_space(actor, transform))
                continue;
            // A placed pig may be absent from the selected room publisher's
            // ordinary actor list. Admit the same stable placed actor from
            // another shard, but never let an active copy undo a pig
            // tombstone already recorded by any connected publisher.
            if (placed_pig && scene_has_pig_tombstone(actor))
                continue;
            // The player's own unchanged observation must stay local. The
            // selected-source pass suppresses this echo too; keep the same
            // rule here because wildlife can also arrive from a nonselected
            // source shard through this fan-out loop.
            if (shard == player_slot &&
                g_simulators[player_slot] == INVALID_SOCKET &&
                cache->suspended[i] == 0u &&
                cache->publisher_kind[i] == kSceneActorPublisherPlayer &&
                cache->revision_generation[i] ==
                    g_connection_generation[player_slot] &&
                memcmp(actor, &cache->published_actors[i],
                       sizeof(*actor)) == 0)
                continue;
            bool already_projected = false;
            for (uint16_t projected = 0u;
                 projected < frame->actor_count; ++projected) {
                if (frame->actors[projected].actor_id == actor->actor_id) {
                    already_projected = true;
                    // Per-shard actor revisions are independent counters.
                    // Use relay receipt order to keep the newest live wildlife
                    // observation when a late-join frame combines publishers.
                    // A tombstone is projected separately and must never be
                    // replaced by an active copy from another shard.
                    if (frame->actors[projected].active != 0u) {
                        const BlueWakeCoopActorSnapshot* newest_actor = actor;
                        uint64_t newest_sequence =
                            cache->observation_sequence[i];
                        uint8_t newest_shard = shard;
                        for (uint8_t prior_shard = 0u;
                             prior_shard <
                                 BLUEWAKE_COOP_SIMULATOR_SHARDS;
                             ++prior_shard) {
                            const SceneActorCache* prior_cache =
                                &g_scene_actor_caches[prior_shard];
                            for (uint16_t prior_index = 0u;
                                 prior_index < prior_cache->actor_count;
                                 ++prior_index) {
                                if (scene_actor_cache_record_is_current(
                                        prior_shard, prior_index) &&
                                    prior_cache->actors[prior_index].actor_id ==
                                        actor->actor_id &&
                                    prior_cache->actors[prior_index].active !=
                                        0u &&
                                    prior_cache->observation_sequence[
                                        prior_index] > newest_sequence) {
                                    newest_sequence =
                                        prior_cache->observation_sequence[
                                            prior_index];
                                    newest_actor =
                                        &prior_cache->actors[prior_index];
                                    newest_shard = prior_shard;
                                }
                            }
                        }
                        if (newest_actor != &frame->actors[projected]) {
                            BlueWakeCoopActorSnapshot outgoing = *newest_actor;
                            if (placed_pig)
                                merge_placed_pig_state(&outgoing,
                                                       newest_shard);
                            frame->actors[projected] = outgoing;
                        }
                    }
                    break;
                }
            }
            if (already_projected)
                continue;
            if (frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
                return;
            BlueWakeCoopActorSnapshot outgoing = *actor;
            if (placed_pig)
                merge_placed_pig_state(&outgoing, shard);
            frame->actors[frame->actor_count++] = outgoing;
        }
    }
}

static void append_scene_actors(BlueWakeCoopFrame* frame,
                                const BlueWakeCoopTransform* transform,
                                uint8_t player_slot,
                                int* source_shard_out,
                                uint16_t* self_echo_suppressed_out) {
    frame->actor_count = 0u;
    if (source_shard_out != NULL)
        *source_shard_out = -1;
    if (self_echo_suppressed_out != NULL)
        *self_echo_suppressed_out = 0u;
    if (transform->active == 0u || player_slot >= BLUEWAKE_COOP_PLAYERS)
        return;
    // Stage-global boats are independent of the room's ordinary actor
    // authority. Fan them out even when no shard currently has a cache entry
    // for this exact room (for example, an empty open-sea room).
    append_scene_ship_actors(frame, transform, UINT8_MAX);
    const int source_shard = scene_actor_source_shard(
        transform->stage_name, transform->room);
    if (source_shard_out != NULL)
        *source_shard_out = source_shard;
    if (source_shard < 0) {
        // A carried item belongs to its authenticated player publisher, so it
        // must still reach peers when the room has no headless simulator/source.
        append_scene_carried_actors(frame, transform);
        // Stage-global sea actors do not establish ordinary room authority.
        // Still relay their deletion tombstones in an otherwise empty sea
        // room, so clients can acknowledge a despawn and a later boat respawn
        // with the same stable identity is not rejected forever.
        append_scene_tombstones(frame, transform, UINT8_MAX);
        // Placed KAMOME birds share the open-sea play space even when no
        // connected simulator currently follows this exact retail room.
        append_scene_placed_kamome(frame, transform, -1);
        append_scene_wildlife_observations(frame, transform, player_slot);
        return;
    }
    uint8_t scene_owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    uint32_t scene_ownership_epoch = 0u;
    (void)scene_actor_authority_locked(
        transform->stage_name, transform->room, source_shard,
        &scene_owner_slot, &scene_ownership_epoch);

    // Keep ordinary actors on the established single scene authority. Ship
    // ownership is independent of that authority, so collect one active boat
    // per owner from all connected shards after this pass.
    const SceneActorCache* cache = &g_scene_actor_caches[source_shard];
    uint16_t ordinary_overflow_start = cache->actor_count;
    uint16_t ordinary_actor_count = 0u;
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current((uint8_t)source_shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE ||
            !bluewake_coop_actor_snapshot_in_play_space(actor, transform))
            continue;
        if (ordinary_actor_count >= kSceneOrdinaryActorLimit) {
            ordinary_overflow_start = i;
            break;
        }
        BlueWakeCoopActorSnapshot outgoing = *actor;
        merge_placed_movebox_transform(&outgoing,
                                       (uint8_t)source_shard);
        merge_placed_kamome_behavior(&outgoing,
                                     (uint8_t)source_shard);
        merge_placed_pig_state(&outgoing, (uint8_t)source_shard);
        // Pig behavior reconciliation can replace the full actor snapshot
        // with a newer observation from another shard. Merge combat health
        // after that selection so the chosen behavior state cannot restore
        // HP from a stale copy.
        merge_placed_shared_enemy_behavior(&outgoing,
                                           (uint8_t)source_shard);
        merge_placed_shared_enemy_health(&outgoing,
                                         (uint8_t)source_shard);
        merge_runtime_shared_enemy_behavior(&outgoing,
                                            (uint8_t)source_shard);
        merge_runtime_shared_enemy_health(&outgoing,
                                          (uint8_t)source_shard);
        // The first frame after reconnect still returns this shard's cached
        // runtime actors so the client can seed its per-signature ordinal
        // high-watermarks. After a fresh publication of an identical actor,
        // echoing it back only suppresses this player's native simulation.
        // Peers still receive the full scene; server corrections, tombstones,
        // and boats are never suppressed here.
        if (source_shard == (int)player_slot && actor->active != 0u &&
            cache->suspended[i] == 0u &&
            g_simulators[player_slot] == INVALID_SOCKET &&
            (g_player_actor_publisher_mask &
             (uint8_t)(1u << player_slot)) != 0u &&
            cache->publisher_kind[i] == kSceneActorPublisherPlayer &&
            cache->revision_generation[i] ==
                g_connection_generation[player_slot] &&
            memcmp(&outgoing, &cache->published_actors[i],
                   sizeof(outgoing)) == 0) {
            if (self_echo_suppressed_out != NULL &&
                *self_echo_suppressed_out != UINT16_MAX)
                ++*self_echo_suppressed_out;
            continue;
        }
        if (outgoing.profile_name == BLUEWAKE_COOP_BOMB_PROFILE &&
            (outgoing.state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL) != 0u) {
            static unsigned bomb_visual_projection_reports;
            if (bomb_visual_projection_reports++ < 32u)
                printf("[coop-bomb-relay] egress player=%u source=%d "
                       "id=%016llX active=%u rest=%d kind=%u flags=%02X\n",
                       (unsigned)player_slot + 1u, source_shard,
                       (unsigned long long)outgoing.actor_id,
                       (unsigned)outgoing.active,
                       (int)outgoing.bomb_rest_time,
                       (unsigned)outgoing.bomb_explosion_visual_kind,
                       (unsigned)outgoing.state_flags);
        }
        frame->actors[frame->actor_count++] = outgoing;
        ++ordinary_actor_count;
    }

    // Claim the bounded runtime-birth/drop budget before optional scene
    // overlays (wildlife, doors, and placed birds) can consume the tail of the
    // 1,023-entry logical actor frame. This also scans the selected shard for qualifying
    // runtime actors omitted by the ordinary-list cap above.
    append_scene_runtime_actor_births(frame, transform,
                                      (uint8_t)source_shard);
    append_scene_runtime_drops(frame, transform, (uint8_t)source_shard,
                               player_slot);
    append_scene_carried_actors(frame, transform);
    append_scene_missing_placed_enemies(frame, transform, source_shard);

    append_scene_wildlife_observations(frame, transform, player_slot);

    // Door claims are validated against the exact live placed door across
    // connected actor-publisher shards. Project those same room-local doors to
    // every client even when a different shard won ordinary scene authority;
    // otherwise the server can authorize a door event whose actor is missing
    // from the claimant's current frame. Keep the selected scene source's copy
    // when present and collapse duplicate observations by stable actor ID.
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        if (!actor_shard_connected(shard))
            continue;
        const SceneActorCache* door_cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < door_cache->actor_count; ++i) {
            if (!scene_actor_cache_record_is_current(shard, i))
                continue;
            const BlueWakeCoopActorSnapshot* door = &door_cache->actors[i];
            if (door->active == 0u ||
                !bluewake_coop_door_profile_supported(door->profile_name) ||
                !bluewake_coop_actor_snapshot_in_play_space(door, transform))
                continue;
            bool already_projected = false;
            for (uint16_t projected = 0u;
                 projected < frame->actor_count; ++projected) {
                if (frame->actors[projected].actor_id == door->actor_id) {
                    already_projected = true;
                    break;
                }
            }
            if (already_projected)
                continue;
            if (frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
                break;
            frame->actors[frame->actor_count++] = *door;
        }
    }

    // Placed Kamome can be observed in different retail sea rooms by
    // different shards even though the open sea is one play space. The
    // ordinary scene authority above is room-scoped, so include placed root
    // birds from the other shards as well. Keep the exact source-shard copy
    // preferred and collapse repeated observations by stable actor ID.
    append_scene_placed_kamome(frame, transform, source_shard);

    // A carried pig is projected from its authenticated holder's per-actor
    // authority. This replaces the scene shard's stale pig copy without
    // selecting the holder as source for any other actor in the room.
    for (uint16_t p = 0u; p < BLUEWAKE_COOP_SCENE_AUTHORITY_CAPACITY; ++p) {
        PigCarryAuthority* pig = &g_pig_carry_authorities[p];
        if (!pig->valid || pig->actor.active == 0u ||
            pig->actor.room != transform->room ||
            memcmp(pig->actor.stage_name, transform->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        uint16_t index = 0u;
        while (index < frame->actor_count &&
               frame->actors[index].actor_id != pig->actor.actor_id)
            ++index;
        if (index == frame->actor_count && index <
                BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
            ++frame->actor_count;
        if (index >= frame->actor_count)
            continue;
        const uint8_t pig_owner_slot = pig->held != 0u
            ? pig->publisher_slot : scene_owner_slot;
        if (pig->held == 0u &&
            (pig->owner_slot != pig_owner_slot ||
             pig->scene_epoch != scene_ownership_epoch) &&
            pig->ownership_epoch != UINT32_MAX)
            ++pig->ownership_epoch;
        pig->owner_slot = pig_owner_slot;
        if (pig->held == 0u)
            pig->scene_epoch = scene_ownership_epoch;
        frame->actors[index] = pig->actor;
        frame->actors[index].owner_slot = pig_owner_slot;
        frame->actors[index].ownership_epoch = pig->ownership_epoch;
    }

    // Keep deletion authority ahead of best-effort ordinary overflow actors.
    // This pass also replaces any stale active copy already in the frame.
    if (ordinary_overflow_start < cache->actor_count)
        append_scene_tombstones(frame, transform, (uint8_t)source_shard);

    // The fixed ordinary-actor budget reserves space for runtime births and
    // drops. If those critical actors and the other overlays did not use all
    // of that reserve, spend the remaining frame capacity on ordinary actors
    // that were skipped above. This keeps the critical additions while
    // avoiding an unnecessarily incomplete scene when the reserve is sparse.
    uint32_t ordinary_overflow_omitted = 0u;
    for (uint16_t i = ordinary_overflow_start;
         i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current((uint8_t)source_shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE ||
            !bluewake_coop_actor_snapshot_in_play_space(actor, transform))
            continue;

        BlueWakeCoopActorSnapshot outgoing = *actor;
        merge_placed_movebox_transform(&outgoing,
                                       (uint8_t)source_shard);
        merge_placed_kamome_behavior(&outgoing,
                                     (uint8_t)source_shard);
        merge_placed_pig_state(&outgoing, (uint8_t)source_shard);
        merge_placed_shared_enemy_behavior(&outgoing,
                                           (uint8_t)source_shard);
        merge_placed_shared_enemy_health(&outgoing,
                                         (uint8_t)source_shard);
        // Keep runtime enemy action/animation state consistent with the
        // ordinary pass above. This fallback emits actors skipped by the
        // ordinary-list budget after critical overlays have been projected.
        merge_runtime_shared_enemy_behavior(&outgoing,
                                            (uint8_t)source_shard);
        merge_runtime_shared_enemy_health(&outgoing,
                                          (uint8_t)source_shard);
        if (source_shard == (int)player_slot && actor->active != 0u &&
            cache->suspended[i] == 0u &&
            g_simulators[player_slot] == INVALID_SOCKET &&
            (g_player_actor_publisher_mask &
             (uint8_t)(1u << player_slot)) != 0u &&
            cache->publisher_kind[i] == kSceneActorPublisherPlayer &&
            cache->revision_generation[i] ==
                g_connection_generation[player_slot] &&
            memcmp(&outgoing, &cache->published_actors[i],
                   sizeof(outgoing)) == 0)
            continue;

        bool already_projected = false;
        for (uint16_t projected = 0u;
             projected < frame->actor_count; ++projected) {
            if (frame->actors[projected].actor_id == outgoing.actor_id) {
                already_projected = true;
                break;
            }
        }
        if (already_projected)
            continue;
        if (frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES) {
            ++ordinary_overflow_omitted;
            continue;
        }
        frame->actors[frame->actor_count++] = outgoing;
    }
    if (ordinary_overflow_omitted != 0u) {
        static unsigned ordinary_overflow_reports;
        if (ordinary_overflow_reports < 16u) {
            ++ordinary_overflow_reports;
            printf("Scene actor capacity reached: player=%u stage=%.8s "
                   "room=%u omitted-ordinary=%u frame-capacity=%u.\n",
                   (unsigned)player_slot + 1u,
                   (const char*)transform->stage_name,
                   (unsigned)transform->room,
                   (unsigned)ordinary_overflow_omitted,
                   (unsigned)BLUEWAKE_COOP_ACTOR_MAX_ENTITIES);
        }
    }

    // Add metadata after the exact publisher-echo check. Otherwise the
    // server's authority fields would make an unchanged owner snapshot look
    // corrected and suppress that owner's native actor simulation. Include
    // runtime item drops added by the helper; boats keep their own ownership.
    for (uint16_t i = 0u; i < frame->actor_count; ++i) {
        if (frame->actors[i].profile_name == BLUEWAKE_COOP_SHIP_PROFILE)
            continue;
        ActorCarryAuthority* carried =
            frame->actors[i].profile_name == BLUEWAKE_COOP_PIG_PROFILE
                ? NULL
                : actor_carry_authority_find(frame->actors[i].actor_id);
        if (carried != NULL) {
            frame->actors[i].owner_slot = carried->publisher_slot;
            frame->actors[i].ownership_epoch = carried->ownership_epoch;
            continue;
        }
        PigCarryAuthority* pig = frame->actors[i].profile_name ==
                BLUEWAKE_COOP_PIG_PROFILE
            ? pig_carry_authority_find(frame->actors[i].actor_id) : NULL;
        if (pig != NULL) {
            frame->actors[i].owner_slot = pig->owner_slot;
            frame->actors[i].ownership_epoch = pig->ownership_epoch;
            continue;
        }
        if (frame->actors[i].profile_name ==
                BLUEWAKE_COOP_MOVEBOX_PROFILE) {
            // Movebox owner_player is intentionally omitted by the protocol
            // codec for non-ship actors. Recover authority from the server's
            // per-shard changed-transform sequence and use that same shard's
            // snapshot as the pose source. Otherwise room-scene authority can
            // keep broadcasting its stale box position while the mover's
            // updates are merely observed in the cache.
            uint64_t newest_movebox_change = 0u;
            uint8_t movebox_owner_slot = BLUEWAKE_COOP_PLAYERS;
            const BlueWakeCoopActorSnapshot* newest_movebox = NULL;
            for (uint8_t shard = 0u;
                 shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
                if (!actor_shard_connected(shard))
                    continue;
                const SceneActorCache* candidate_cache =
                    &g_scene_actor_caches[shard];
                for (uint16_t candidate = 0u;
                     candidate < candidate_cache->actor_count; ++candidate) {
                    const uint64_t change_sequence =
                        candidate_cache->movebox_change_sequence[candidate];
                    const BlueWakeCoopActorSnapshot* candidate_actor =
                        &candidate_cache->actors[candidate];
                    if (change_sequence <= newest_movebox_change ||
                        !scene_actor_cache_record_is_current(shard,
                                                             candidate) ||
                        !same_placed_movebox(&frame->actors[i],
                                             candidate_actor))
                        continue;
                    newest_movebox_change = change_sequence;
                    movebox_owner_slot = shard;
                    newest_movebox = candidate_actor;
                }
            }
            if (newest_movebox != NULL) {
                frame->actors[i] = *newest_movebox;
                frame->actors[i].owner_slot = movebox_owner_slot;
                frame->actors[i].ownership_epoch = scene_ownership_epoch;
            } else {
                frame->actors[i].owner_slot = scene_owner_slot;
                frame->actors[i].ownership_epoch = scene_ownership_epoch;
            }
            static unsigned movebox_wire_owner_reports;
            if (server_movebox_trace_enabled() &&
                movebox_wire_owner_reports < 128u) {
                ++movebox_wire_owner_reports;
                printf("[coop-movebox-relay] event=wire-owner player=%u "
                       "scene-owner=%u id=%016llX stage=%.8s room=%u\n",
                       (unsigned)frame->actors[i].owner_player,
                       (unsigned)frame->actors[i].owner_slot,
                       (unsigned long long)frame->actors[i].actor_id,
                       (const char*)frame->actors[i].stage_name,
                       (unsigned)frame->actors[i].room);
            }
        }
        if (frame->actors[i].profile_name !=
                BLUEWAKE_COOP_MOVEBOX_PROFILE) {
            frame->actors[i].owner_slot = scene_owner_slot;
            // A source tombstone can arrive only after the scene publisher
            // has observed a newer per-actor carry epoch. The carry authority
            // is cleared when that tombstone is accepted, so keep its
            // validated epoch while projecting the now-canonical deletion;
            // otherwise this metadata pass would downgrade it to the older
            // room epoch and clients could reject the despawn as stale.
            if (frame->actors[i].active != 0u ||
                frame->actors[i].ownership_epoch <= scene_ownership_epoch)
                frame->actors[i].ownership_epoch = scene_ownership_epoch;
        }
        if (frame->actors[i].profile_name ==
                BLUEWAKE_COOP_MOVEBOX_PROFILE &&
            server_movebox_trace_enabled()) {
            static unsigned movebox_frame_owner_reports;
            if (movebox_frame_owner_reports < 256u) {
                ++movebox_frame_owner_reports;
                printf("[coop-movebox-relay] event=frame-owner request=%u "
                       "source=%u scene-owner=%u sent-owner=%u marker=%u "
                       "id=%016llX stage=%.8s room=%u\n",
                       (unsigned)player_slot + 1u,
                       (unsigned)source_shard + 1u,
                       (unsigned)scene_owner_slot,
                       (unsigned)frame->actors[i].owner_slot,
                       (unsigned)frame->actors[i].owner_player,
                       (unsigned long long)frame->actors[i].actor_id,
                       (const char*)frame->actors[i].stage_name,
                       (unsigned)frame->actors[i].room);
            }
        }
    }

    // Reassert deletion snapshots after owner/pose metadata reconciliation:
    // a stale active Movebox observation must not overwrite its tombstone.
    append_scene_tombstones(frame, transform, (uint8_t)source_shard);
    append_world_runtime_pickup_tombstones_locked(
        frame, transform, scene_owner_slot, scene_ownership_epoch);
}

// Caller holds g_state_lock. A world claim is valid only while a connected
// actor publisher reports the corresponding live actor in that exact scene.
// For pickups, compare the item number encoded in daItem actor params.
static bool world_claim_matches_simulator_actor_locked(
    uint8_t claimant_slot, const BlueWakeCoopWorldEvent* proposal) {
    if (claimant_slot >= BLUEWAKE_COOP_PLAYERS || proposal == NULL ||
        proposal->entity_id == 0u)
        return false;
    const bool is_door_unlock =
        proposal->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
    const bool is_tbox_open =
        proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    const bool is_mutable_state =
        proposal->kind == BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
    const bool is_transient_switch =
        proposal->kind == BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH;
    const bool is_swheavy_toggle =
        proposal->kind == BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE;
    const bool is_movebox_path_node =
        proposal->kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE;
    const bool is_fairy_pickup =
        (proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
         proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM) &&
        proposal->value == 0x16u;
    const uint16_t expected_profile =
        is_swheavy_toggle ? BLUEWAKE_COOP_SWHEAVY_PROFILE :
        is_transient_switch ? BLUEWAKE_COOP_SWPUSH_PROFILE :
        (proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
         proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM)
            ? (is_fairy_pickup ? BLUEWAKE_COOP_FAIRY_PROFILE
                               : BLUEWAKE_COOP_ITEM_PROFILE) : 0u;
    if ((!is_door_unlock && !is_tbox_open && !is_mutable_state &&
         !is_transient_switch &&
         !is_swheavy_toggle && !is_movebox_path_node &&
         expected_profile == 0u) ||
        ((proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
          proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM) &&
         proposal->value > UINT8_MAX) ||
        (is_transient_switch && proposal->value > 1u))
        return false;
    if (is_movebox_path_node) {
        const uint8_t switch1 = (uint8_t)(
            (proposal->source_parameters >> 8u) & 0xFFu);
        if (proposal->value > 7u || switch1 >= 0xF0u ||
            (switch1 >= 0xC0u &&
             (proposal->room < 0 || proposal->room >= 64)))
            return false;
        bool found_live_movebox = false;
        for (uint8_t shard = 0u;
             shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
            if (!actor_shard_connected(shard))
                continue;
            const SceneActorCache* actor_cache =
                &g_scene_actor_caches[shard];
            for (uint16_t i = 0u; i < actor_cache->actor_count; ++i) {
                if (!scene_actor_cache_record_is_current(shard, i) ||
                    actor_cache->suspended[i] != 0u)
                    continue;
                const BlueWakeCoopActorSnapshot* actor =
                    &actor_cache->actors[i];
                if (actor->actor_id != proposal->entity_id)
                    continue;
                const uint16_t path_angle =
                    (uint16_t)actor->spawn_angles[2];
                const uint8_t placed_switch2 = (uint8_t)(path_angle >> 8u);
                const bool has_switch2 = placed_switch2 != 0xFFu;
                const uint8_t path_id = (uint8_t)path_angle;
                const uint8_t movebox_type =
                    (uint8_t)((actor->parameters >> 24u) & 0x0Fu);
                const bool placed_path_movebox = actor->active != 0u &&
                    actor->runtime_created == 0u &&
                    actor->parent_is_root == 1u &&
                    actor->parent_actor_id == 0u &&
                    actor->profile_name == BLUEWAKE_COOP_MOVEBOX_PROFILE &&
                    actor->parameters == proposal->source_parameters &&
                    actor->room == proposal->room &&
                    memcmp(actor->stage_name, proposal->stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
                    ((actor->parameters >> 30u) & 1u) == 0u &&
                    movebox_type != 0x0Bu && path_id != 0xFFu &&
                    has_switch2 == BLUEWAKE_COOP_MOVEBOX_PATH_HAS_SWITCH2(
                        proposal->value) &&
                    (!has_switch2 ||
                     (placed_switch2 < 0xF0u &&
                      placed_switch2 != switch1)) &&
                    (switch1 < 0xC0u ||
                     (actor->room >= 0 && actor->room < 64)) &&
                    (!has_switch2 || placed_switch2 < 0xC0u ||
                     (actor->room >= 0 && actor->room < 64)) &&
                    actor->actor_id != 0u;
                if (!placed_path_movebox)
                    return false;
                found_live_movebox = true;
            }
        }
        return found_live_movebox;
    }
    if (is_swheavy_toggle) {
        bool found_live_actor = false;
        for (uint8_t shard = 0u;
             shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
            if (!actor_shard_connected(shard))
                continue;
            const SceneActorCache* actor_cache =
                &g_scene_actor_caches[shard];
            for (uint16_t i = 0u; i < actor_cache->actor_count; ++i) {
                if (!scene_actor_cache_record_is_current(shard, i) ||
                    actor_cache->suspended[i] != 0u)
                    continue;
                const BlueWakeCoopActorSnapshot* actor =
                    &actor_cache->actors[i];
                if (actor->actor_id != proposal->entity_id)
                    continue;
                if (!bluewake_coop_world_swheavy_toggle_actor_matches(
                        proposal, actor))
                    return false;
                found_live_actor = true;
            }
        }
        return found_live_actor;
    }
    if (is_tbox_open) {
        const BlueWakeCoopTransform* claimant =
            &g_shared_frame.transforms[claimant_slot];
        if ((g_shared_frame.connected_player_mask &
             (uint8_t)(1u << claimant_slot)) == 0u ||
            claimant->active == 0u || claimant->room != proposal->room ||
            memcmp(claimant->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            return false;
        // In a multi-PC session, any connected simulator may hold the live
        // chest snapshot first. Require both the claimant's current scene and
        // an exact active chest in a connected shard to avoid authorizing a
        // stale chest cached from a room the claimant has already left.
        bool found_live_chest = false;
        for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS;
             ++shard) {
            if (!actor_shard_connected(shard))
                continue;
            const SceneActorCache* chest_cache =
                &g_scene_actor_caches[shard];
            const uint64_t shard_generation =
                g_simulators[shard] != INVALID_SOCKET
                    ? g_simulator_connection_generation[shard]
                    : g_connection_generation[shard];
            const uint8_t shard_publisher_kind =
                g_simulators[shard] != INVALID_SOCKET
                    ? kSceneActorPublisherSimulator
                    : kSceneActorPublisherPlayer;
            for (uint16_t i = 0u; i < chest_cache->actor_count; ++i) {
                const BlueWakeCoopActorSnapshot* actor =
                    &chest_cache->actors[i];
                const int8_t chest_room = bluewake_coop_tbox_scene_room(
                    actor->room, actor->spawn_angles[0]);
                if (server_tbox_trace_enabled() &&
                    actor->profile_name == BLUEWAKE_COOP_TBOX_PROFILE &&
                    memcmp(actor->stage_name, proposal->stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
                    actor->parameters == proposal->source_parameters) {
                    printf("[coop-tbox-match] shard=%u actor=%016llX "
                           "active=%u suspended=%u runtime-room=%d "
                           "home-angle-x=%04X scene-room=%d params=%08X "
                           "reward=%u entity=%016llX expected=%u "
                           "publisher=%u/%u generation=%llu/%llu\n",
                           (unsigned)shard,
                           (unsigned long long)actor->actor_id,
                           (unsigned)actor->active,
                           (unsigned)chest_cache->suspended[i],
                           (int)actor->room,
                           (unsigned)(uint16_t)actor->spawn_angles[0],
                           (int)chest_room, actor->parameters,
                           (unsigned)((uint16_t)actor->spawn_angles[2] >> 8u),
                           (unsigned long long)
                               bluewake_coop_tbox_world_entity_id(
                                   actor->stage_name, chest_room,
                                   actor->parameters),
                           (unsigned)proposal->value,
                           (unsigned)chest_cache->publisher_kind[i],
                           (unsigned)shard_publisher_kind,
                           (unsigned long long)
                               chest_cache->revision_generation[i],
                           (unsigned long long)shard_generation);
                }
                if (actor->profile_name != BLUEWAKE_COOP_TBOX_PROFILE ||
                    chest_room != proposal->room ||
                    memcmp(actor->stage_name, proposal->stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
                    bluewake_coop_tbox_world_entity_id(
                        actor->stage_name, chest_room, actor->parameters) !=
                        proposal->entity_id)
                    continue;
                if (chest_cache->publisher_kind[i] !=
                        shard_publisher_kind ||
                    chest_cache->revision_generation[i] != shard_generation)
                    continue;
                const uint8_t expected_item =
                    (uint8_t)((uint16_t)actor->spawn_angles[2] >> 8u);
                if (actor->parameters != proposal->source_parameters ||
                    proposal->value != expected_item)
                    return false;
                if (actor->active == 0u) {
                    // A current deletion from any connected publisher wins
                    // over another shard's stale active copy. A suspended
                    // tombstone from an older connection generation is not
                    // current evidence after that publisher reconnects. One
                    // exception is the simulator following this claimant: it
                    // can consume the same A-button input and delete the
                    // placed chest before the player's TBOX_OPEN packet gets
                    // here. The exact current-generation placed TBOX
                    // tombstone is evidence of that same open, not a stale
                    // competing copy.
                    if (chest_cache->tombstone_sequence[i] != 0u &&
                        chest_cache->revision_generation[i] ==
                            shard_generation) {
                        const bool claimant_simulator_tombstone =
                            g_simulators[shard] != INVALID_SOCKET &&
                            g_simulator_followed_slots[shard] ==
                                claimant_slot &&
                            actor->runtime_created == 0u &&
                            actor->spawn_room == -1 &&
                            chest_cache->suspended[i] == 0u;
                        if (!claimant_simulator_tombstone)
                            return false;
                        found_live_chest = true;
                    }
                    continue;
                }
                if (chest_cache->suspended[i] != 0u)
                    continue;
                found_live_chest = true;
            }
        }
        return found_live_chest;
    }
    const bool is_pickup =
        proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
        proposal->kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
    // Room authority is not enough for a pickup: multiple connected shards
    // may have current caches for this same room, while the exact live item
    // exists on only one of them. Resolve its stable actor ID first so a
    // valid claim is not rejected merely because an unrelated shard happened
    // to become the general source for the room.
    const int source_shard = (is_door_unlock || is_pickup)
        ? scene_actor_source_shard_for_live_actor(
              proposal->stage_name, proposal->room, proposal->entity_id)
        : scene_actor_source_shard(proposal->stage_name, proposal->room);
    if (source_shard < 0) {
        // A runtime reward restored from the durable session ledger is already
        // authoritative even before a simulator republishes it into a scene
        // cache. Keep that drop collectible across a server restart; the same
        // ledger is retired only after its pickup receipt commits.
        if (is_pickup) {
            const ActorCarryAuthority* carry =
                actor_carry_authority_find(proposal->entity_id);
            if (carry == NULL ||
                (carry->held == 0u && carry->actor.carry_prop == 0u)) {
                for (uint16_t i = 0u;
                     i < g_runtime_reward_drops.count; ++i) {
                    const BlueWakeCoopActorSnapshot* reward =
                        &g_runtime_reward_drops.records[i];
                    if (reward->actor_id != proposal->entity_id ||
                        reward->active == 0u ||
                        reward->profile_name != BLUEWAKE_COOP_ITEM_PROFILE ||
                        reward->room != proposal->room ||
                        memcmp(reward->stage_name, proposal->stage_name,
                               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
                        !runtime_item_identity_matches(reward) ||
                        (reward->parameters & 0xFFu) != proposal->value ||
                        runtime_reward_has_committed_pickup_locked(reward))
                        continue;
                    return true;
                }
            }
        }
        if (is_door_unlock) {
            printf("Door claim %016llX has no live simulator source for %.8s room %d.\n",
                   (unsigned long long)proposal->entity_id,
                   (const char*)proposal->stage_name, (int)proposal->room);
            trace_missing_scene_actor_source_locked(proposal->stage_name,
                                                    proposal->room);
        }
        return false;
    }
    const SceneActorCache* cache = &g_scene_actor_caches[source_shard];
    if (is_pickup) {
        // Physical props can be represented by a stale ordinary scene copy
        // while another player holds the authoritative actor. Never accept
        // an item-get pickup against that copy; it can duplicate the held
        // rock and drive the local Link through the wrong pickup transition.
        const ActorCarryAuthority* carry =
            actor_carry_authority_find(proposal->entity_id);
        if (carry != NULL &&
            (carry->held != 0u || carry->actor.carry_prop != 0u))
            return false;

        bool found_cross_shard_drop = false;
        for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS;
             ++shard) {
            if (shard == (uint8_t)source_shard ||
                !actor_shard_connected(shard))
                continue;
            const SceneActorCache* other = &g_scene_actor_caches[shard];
            for (uint16_t i = 0u; i < other->actor_count; ++i) {
                if (!scene_actor_cache_record_is_current(shard, i))
                    continue;
                const BlueWakeCoopActorSnapshot* actor = &other->actors[i];
                if (actor->actor_id != proposal->entity_id ||
                    other->suspended[i] != 0u)
                    continue;
                // A delete on any live shard wins over a stale active copy.
                if (actor->active == 0u &&
                    other->tombstone_sequence[i] != 0u)
                    return false;
                if (actor->active == 0u)
                    continue;
                if (actor->room != proposal->room ||
                    memcmp(actor->stage_name, proposal->stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
                    (is_fairy_pickup
                        ? (actor->profile_name !=
                               BLUEWAKE_COOP_FAIRY_PROFILE ||
                           actor->parameters != 1u)
                        : (!runtime_item_identity_matches(actor) ||
                           (actor->parameters & 0xFFu) != proposal->value)))
                    return false;
                found_cross_shard_drop = true;
            }
        }
        if (found_cross_shard_drop)
            return true;
    }
    bool matching_door_id_seen = false;
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current((uint8_t)source_shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        const bool expected_actor = is_mutable_state || (is_door_unlock
            ? bluewake_coop_door_profile_supported(actor->profile_name)
            : actor->profile_name == expected_profile);
        if (actor->active == 0u || !expected_actor ||
            actor->room != proposal->room ||
            memcmp(actor->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        if (is_door_unlock) {
            // A scene may contain several keyed doors in the same stage and
            // room. Skip other placements; only reject when the exact target
            // actor exists but its own parameters are not a keyed type.
            if (actor->actor_id != proposal->entity_id)
                continue;
            matching_door_id_seen = true;
            const bool keyed = bluewake_coop_door_type_is_keyed(
                actor->profile_name, actor->parameters);
            if (!keyed)
                return false;
            const uint32_t expected_switch_metadata =
                BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(
                    (uint8_t)actor->parameters,
                    (uint8_t)actor->spawn_angles[0] & 0x3Fu);
            if (!BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID_VALUE(
                    proposal->source_parameters) ||
                proposal->source_parameters != expected_switch_metadata)
                return false;
            // A locked actor is sufficient evidence for the first claim. An
            // unlocked static scene door may be ahead because its local save
            // switch was merged before its door event arrived. A different
            // player's shard can publish that same immutable scene actor, so
            // authorize the interaction against the claimant's own exact key
            // sample instead of requiring the actor publisher to be claimant.
            if (actor->door_lock_state == BLUEWAKE_COOP_DOOR_LOCK_LOCKED)
                return true;
            if (actor->door_lock_state != BLUEWAKE_COOP_DOOR_LOCK_UNLOCKED)
                return false;
            for (uint16_t object_index = 0u;
                 object_index < g_world_state.object_count; ++object_index) {
                const BlueWakeCoopWorldObject* object =
                    bluewake_coop_world_state_object(
                        &g_world_state, object_index);
                if (object != NULL &&
                    object->entity_id == proposal->entity_id &&
                    object->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED &&
                    object->room == proposal->room &&
                    memcmp(object->stage_name, proposal->stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
                    return true;
            }
            BlueWakeCoopProgress stage_progress =
                g_progress_reducer.canonical;
            bluewake_coop_progress_reducer_select_stage_switches(
                &g_progress_reducer, proposal->stage_name, &stage_progress);
            const uint8_t switch_id = (uint8_t)(actor->parameters & 0xFFu);
            const uint8_t switch_room =
                (uint8_t)actor->spawn_angles[0] & 0x3Fu;
            const bool canonical_switch =
                bluewake_coop_progress_switch_is_set(
                    &stage_progress, switch_id, switch_room);
            if (!canonical_switch &&
                cache->publisher_kind[i] == kSceneActorPublisherPlayer &&
                actor->runtime_created == 0u &&
                BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(proposal->value) == 1u) {
                const uint8_t encoded_key_slot =
                    BLUEWAKE_COOP_DOOR_KEY_STAGE(proposal->value);
                const uint8_t claimant_progress_bit =
                    (uint8_t)(1u << claimant_slot);
                const bool claimant_key_stage_matches =
                    (g_player_last_progress_seen_mask &
                     claimant_progress_bit) != 0u &&
                    g_player_last_progress[claimant_slot]
                        .switch_sample_ready == 1u &&
                    g_player_last_progress[claimant_slot].switch_save_slot ==
                        encoded_key_slot &&
                    memcmp(g_player_last_progress[claimant_slot]
                               .switch_stage_name,
                           proposal->stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
                if (claimant_key_stage_matches &&
                    g_progress_reducer.canonical.stage_keys[
                        encoded_key_slot] != 0u) {
                    printf("Player %u published the exact unlocked door with a canonical small key; accepting relay-only door claim %.16llX.\n",
                           (unsigned)claimant_slot + 1u,
                           (unsigned long long)proposal->entity_id);
                    return true;
                }
                printf("Relay-only door claim %.16llX rejected: claimant key sample match=%u ready=%u stage=%.8s slot=%u expected=%.8s/%u canonical_keys=%u.\n",
                       (unsigned long long)proposal->entity_id,
                       claimant_key_stage_matches ? 1u : 0u,
                       (unsigned)g_player_last_progress[claimant_slot]
                           .switch_sample_ready,
                       (const char*)g_player_last_progress[claimant_slot]
                           .switch_stage_name,
                       (unsigned)g_player_last_progress[claimant_slot]
                           .switch_save_slot,
                       (const char*)proposal->stage_name,
                       (unsigned)encoded_key_slot,
                       encoded_key_slot < BLUEWAKE_COOP_PROGRESS_STAGES
                           ? (unsigned)g_progress_reducer.canonical
                                 .stage_keys[encoded_key_slot] : 0u);
            }
            if (!canonical_switch)
                printf("Door claim %016llX is unlocked in simulator state but exact canonical switch is unset (stage %.8s room %u switch %u).\n",
                       (unsigned long long)proposal->entity_id,
                       (const char*)proposal->stage_name,
                       (unsigned)switch_room, (unsigned)switch_id);
            return canonical_switch;
        }
        if (is_mutable_state) {
            if (actor->actor_id == proposal->entity_id)
                return true;
            continue;
        }
        if (is_transient_switch) {
            if (actor->actor_id != proposal->entity_id)
                continue;
            return actor->parameters == proposal->source_parameters &&
                ((actor->parameters >> 24u) & 3u) == 1u;
        }
        if (actor->actor_id == proposal->entity_id) {
            if (is_fairy_pickup)
                return actor->parameters == 1u;
            // Secondary-shard drops are admitted only when their runtime ID
            // matches the reported birth identity. Apply the same proof to
            // the selected scene shard: record_runtime_actor_identity_locked
            // deliberately retains pre-grant transient IDs for compatibility,
            // and those IDs must not authorize a shared pickup claim.
            return (actor->parameters & 0xFFu) == proposal->value &&
                (actor->runtime_created == 0u ||
                 runtime_item_identity_matches(actor));
        }
    }
    if (is_door_unlock)
        printf("Door claim %016llX absent from simulator shard %d scene %.8s room %d (cache=%u, matching_id=%u).\n",
               (unsigned long long)proposal->entity_id, source_shard,
               (const char*)proposal->stage_name, (int)proposal->room,
               (unsigned)cache->actor_count,
               matching_door_id_seen ? 1u : 0u);
    return false;
}

// Pig-hit proposals are transient: authorize only a current, live pig snapshot
// from its selected simulator shard and the authenticated player's exact
// stage/room/revision. This admission check does not apply damage; the
// simulator command channel is a separate protocol step.
static bool pig_hit_proposal_matches_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* proposal) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || proposal == NULL ||
        proposal->kind != BLUEWAKE_COOP_WORLD_PIG_HIT ||
        proposal->source_parameters != (uint32_t)slot + 1u ||
        proposal->value != 0u)
        return false;
    const BlueWakeCoopTransform* player = &g_shared_frame.transforms[slot];
    if ((g_shared_frame.connected_player_mask & (uint8_t)(1u << slot)) == 0u ||
        player->active == 0u || player->room != proposal->room ||
        memcmp(player->stage_name, proposal->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return false;
    const int source = scene_actor_source_shard(proposal->stage_name,
                                                proposal->room);
    if (source < 0 || source >= (int)BLUEWAKE_COOP_SIMULATOR_SHARDS ||
        !actor_shard_connected((uint8_t)source))
        return false;
    const SceneActorCache* cache = &g_scene_actor_caches[source];
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current((uint8_t)source, i))
            continue;
        const BlueWakeCoopActorSnapshot* pig = &cache->actors[i];
        if (pig->actor_id != proposal->entity_id)
            continue;
        if (pig->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
            pig->active == 0u || pig->revision != proposal->observed_revision ||
            pig->health <= 0 || pig->room != proposal->room ||
            memcmp(pig->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            return false;
        return true;
    }
    return false;
}

// Admit only a completed retail hit observation. The owning simulator
// receives the result state and applies it once to its stable pig actor; it
// never replays the attack collision. Lethal hits are the exact retail
// reset-to-10 / behavior-3 / mode-0x21 transition.
static bool pig_hit_result_command_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* event,
    BlueWakeCoopPigHitCommand* command_out, uint8_t* source_shard_out) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || event == NULL ||
        command_out == NULL || source_shard_out == NULL ||
        event->kind != BLUEWAKE_COOP_WORLD_PIG_HIT_RESULT ||
        event->source_parameters == 0u ||
        event->source_parameters > BLUEWAKE_COOP_PLAYERS) {
        return false;
    }
    const uint8_t health_before = (uint8_t)(event->value & 0xFFu);
    const uint8_t health_after = (uint8_t)((event->value >> 8u) & 0xFFu);
    const uint8_t behavior_after =
        (uint8_t)((event->value >> 16u) & 0xFFu);
    const int16_t mode_after = (int16_t)(uint8_t)(event->value >> 24u);
    const bool lethal = health_after == 10u && behavior_after == 3u &&
        mode_after == 0x21;
    const bool nonlethal = health_after > 0u &&
        health_after < health_before && behavior_after == 0u &&
        (mode_after == 4 || mode_after == 5);
    const BlueWakeCoopTransform* player = &g_shared_frame.transforms[slot];
    const uint8_t attacker_slot =
        (uint8_t)(event->source_parameters - 1u);
    const BlueWakeCoopTransform* attacker =
        &g_shared_frame.transforms[attacker_slot];
    if ((g_shared_frame.connected_player_mask & (uint8_t)(1u << slot)) == 0u ||
        player->active == 0u || player->room != event->room ||
        memcmp(player->stage_name, event->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
        (g_shared_frame.connected_player_mask &
         (uint8_t)(1u << attacker_slot)) == 0u ||
        attacker->active == 0u || attacker->room != event->room ||
        memcmp(attacker->stage_name, event->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0) {
        return false;
    }
    const int source = scene_actor_source_shard_for_live_actor(
        event->stage_name, event->room, event->entity_id);
    if (source < 0 || source >= (int)BLUEWAKE_COOP_SIMULATOR_SHARDS ||
        !actor_shard_connected((uint8_t)source))
        return false;
    const SceneActorCache* cache = &g_scene_actor_caches[source];
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current((uint8_t)source, i))
            continue;
        const BlueWakeCoopActorSnapshot* pig = &cache->actors[i];
        if (pig->actor_id != event->entity_id)
            continue;
        if (pig->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
            pig->active == 0u || pig->revision < event->observed_revision ||
            pig->max_health <= 0 || health_before == 0u ||
            health_before > (uint8_t)pig->max_health ||
            health_after > (uint8_t)pig->max_health ||
            (!nonlethal && !lethal) ||
            (nonlethal && behavior_after != pig->pig_behavior) ||
            pig->pig_behavior != 0u ||
            pig->room != event->room ||
            memcmp(pig->stage_name, event->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            return false;
        BlueWakeCoopActorSnapshot canonical_pig = *pig;
        merge_placed_shared_enemy_health(&canonical_pig,
                                         (uint8_t)source);
        if (canonical_pig.health != (int8_t)health_before)
            return false;
        BlueWakeCoopActorSnapshot player_actor = {0};
        memcpy(player_actor.position_bits, attacker->position_bits,
               sizeof(player_actor.position_bits));
        double distance_squared = 0.0;
        if (!runtime_enemy_distance_squared(
                &player_actor, pig, &distance_squared) ||
            distance_squared > 640.0 * 640.0)
            return false;
        memset(command_out, 0, sizeof(*command_out));
        command_out->event_id = event->event_id;
        command_out->actor_id = event->entity_id;
        command_out->observed_revision = event->observed_revision;
        command_out->origin_slot = slot;
        command_out->attacker_slot = attacker_slot;
        memcpy(command_out->stage_name, event->stage_name,
               sizeof(command_out->stage_name));
        command_out->room = event->room;
        command_out->health_before = (int8_t)health_before;
        command_out->health_after = (int8_t)health_after;
        command_out->pig_behavior = behavior_after;
        command_out->pig_mode = mode_after;
        *source_shard_out = (uint8_t)source;
        return true;
    }
    return false;
}

static bool queue_pig_hit_command_locked(
    uint8_t source_shard, const BlueWakeCoopPigHitCommand* command) {
    if (source_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS || command == NULL)
        return false;
    PendingPigHitCommand* free_entry = NULL;
    for (uint8_t i = 0u; i < BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY; ++i) {
        PendingPigHitCommand* pending =
            &g_pending_pig_hit_commands[source_shard][i];
        if (!pending->pending) {
            if (free_entry == NULL)
                free_entry = pending;
            continue;
        }
        if (pending->command.origin_slot == command->origin_slot &&
            pending->command.event_id == command->event_id &&
            pending->origin_connection_generation ==
                g_connection_generation[command->origin_slot])
            return true;
    }
    if (free_entry == NULL)
        return false;
    free_entry->command = *command;
    free_entry->origin_connection_generation =
        g_connection_generation[command->origin_slot];
    free_entry->command.origin_connection_generation =
        free_entry->origin_connection_generation;
    free_entry->pending = 1u;
    return true;
}

static void acknowledge_pig_hit_commands_locked(
    uint8_t source_shard, const BlueWakeCoopSimulatorPoll* poll) {
    if (source_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS || poll == NULL)
        return;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        const uint64_t ack_generation =
            poll->pig_hit_ack_generation[slot];
        if (ack_generation == 0u)
            continue;
        const uint64_t ack = poll->pig_hit_acknowledged[slot];
        for (uint8_t i = 0u; i < BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY; ++i) {
            PendingPigHitCommand* pending =
                &g_pending_pig_hit_commands[source_shard][i];
            if (pending->pending && pending->command.origin_slot == slot &&
                pending->origin_connection_generation ==
                    ack_generation &&
                pending->command.event_id <= ack)
                memset(pending, 0, sizeof(*pending));
        }
    }
}

static void append_pig_hit_commands_locked(
    uint8_t source_shard, BlueWakeCoopFrame* frame) {
    if (source_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS || frame == NULL)
        return;
    frame->pig_hit_command_count = 0u;
    // A simulator's compact per-player ACK carries only one connection
    // generation at a time. Drain accepted commands in generation order so a
    // reconnect cannot discard an older hit or overwrite its ACK with a newer
    // generation before the old command is acknowledged.
    uint64_t oldest_generation[BLUEWAKE_COOP_PLAYERS] = {0};
    for (uint8_t i = 0u; i < BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY; ++i) {
        const PendingPigHitCommand* pending =
            &g_pending_pig_hit_commands[source_shard][i];
        if (!pending->pending)
            continue;
        const uint8_t slot = pending->command.origin_slot;
        if (slot >= BLUEWAKE_COOP_PLAYERS ||
            pending->origin_connection_generation == 0u)
            continue;
        if (oldest_generation[slot] == 0u ||
            pending->origin_connection_generation < oldest_generation[slot])
            oldest_generation[slot] =
                pending->origin_connection_generation;
    }
    for (uint8_t i = 0u; i < BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY; ++i) {
        const PendingPigHitCommand* pending =
            &g_pending_pig_hit_commands[source_shard][i];
        if (!pending->pending ||
            pending->command.origin_slot >= BLUEWAKE_COOP_PLAYERS ||
            pending->origin_connection_generation !=
                oldest_generation[pending->command.origin_slot])
            continue;
        frame->pig_hit_commands[frame->pig_hit_command_count++] =
            pending->command;
    }
}

// Return the retail actor's door type from the simulator cache. Door10/12
// type 1 is boss-key gated and does not consume a small key; the other keyed
// types consume one dungeon key. Keep this tied to the same exact live actor
// identity used to authorize the world claim.
static bool world_door_type_locked(
    const BlueWakeCoopWorldEvent* proposal, uint8_t* door_type_out) {
    if (proposal == NULL || door_type_out == NULL ||
        proposal->kind != BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED)
        return false;
    const int source_shard = scene_actor_source_shard_for_live_actor(
        proposal->stage_name, proposal->room, proposal->entity_id);
    if (source_shard < 0)
        return false;
    const SceneActorCache* cache = &g_scene_actor_caches[source_shard];
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        if (!scene_actor_cache_record_is_current((uint8_t)source_shard, i))
            continue;
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        if (actor->active != 0u && actor->actor_id == proposal->entity_id &&
            actor->room == proposal->room &&
            bluewake_coop_door_profile_supported(actor->profile_name) &&
            memcmp(actor->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
            *door_type_out = (uint8_t)((actor->parameters >> 8u) & 0x0Fu);
            return true;
        }
    }
    return false;
}

// A boss-key claim must name the save-stage record that actually belongs to
// this world stage. The reducer only records stage_name/save_slot pairs after
// they pass the generated stage-switch whitelist, so do not trust the client's
// key_stage nibble by itself. Fail closed if the mapping is absent or
// ambiguous (including conflicting cached mappings).
static bool world_boss_key_owned_locked(
    const BlueWakeCoopWorldEvent* proposal) {
    if (proposal == NULL ||
        BLUEWAKE_COOP_DOOR_KEY_STAGE(proposal->value) >=
            BLUEWAKE_COOP_PROGRESS_STAGES)
        return false;

    bool found_mapping = false;
    uint8_t mapped_stage = 0u;
    for (uint16_t i = 0u; i < g_progress_reducer.switch_stage_count; ++i) {
        const BlueWakeCoopStageSwitchState* stage =
            &g_progress_reducer.switch_stages[i];
        if (memcmp(stage->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        if (!found_mapping) {
            mapped_stage = stage->save_slot;
            found_mapping = true;
        } else if (mapped_stage != stage->save_slot) {
            return false;
        }
    }
    if (!found_mapping || mapped_stage !=
            BLUEWAKE_COOP_DOOR_KEY_STAGE(proposal->value))
        return false;

    // Progress OR bytes use the protocol's stage-flags base, then 33 bytes
    // per save stage; field 32 of that record is mDungeonItem (boss key is bit 2).
    const uint32_t boss_key_index =
        BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
        (uint32_t)mapped_stage * 33u + 32u;
    return boss_key_index < BLUEWAKE_COOP_PROGRESS_OR_BYTES &&
        (g_progress_reducer.canonical.or_bytes[boss_key_index] & 0x04u) != 0u;
}

static bool world_tbox_identity_valid(const BlueWakeCoopWorldEvent* proposal) {
    if (proposal == NULL)
        return false;
    if (proposal->kind == BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE)
        return proposal->entity_id != 0u && proposal->value <= 1u &&
            ((proposal->source_parameters >> 24u) & 3u) == 2u;
    if (proposal->kind == BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE)
        return proposal->entity_id != 0u && proposal->value <= 7u &&
            ((proposal->source_parameters >> 8u) & 0xFFu) < 0xF0u;
    if (proposal->kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED)
        return proposal->entity_id != 0u &&
            BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID_VALUE(
                proposal->source_parameters);
    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN)
        return proposal->value <= UINT8_MAX &&
            proposal->entity_id == bluewake_coop_tbox_world_entity_id(
                proposal->stage_name, proposal->room,
                proposal->source_parameters);
    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT)
        return proposal->value == 0x15u &&
            proposal->entity_id == bluewake_coop_tbox_world_entity_id(
                proposal->stage_name, proposal->room,
                proposal->source_parameters);
    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT)
        return proposal->value >= 0x4Cu && proposal->value <= 0x4Eu &&
            proposal->entity_id == bluewake_coop_tbox_world_entity_id(
                proposal->stage_name, proposal->room,
                proposal->source_parameters);
    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT)
        return proposal->value <= UINT8_MAX &&
            bluewake_coop_world_heart_pickup_item_supported(
                (uint8_t)proposal->value) &&
            proposal->entity_id == bluewake_coop_tbox_world_entity_id(
                proposal->stage_name, proposal->room,
                proposal->source_parameters);
    if (proposal->kind == BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT)
        return proposal->value <= UINT8_MAX &&
            bluewake_coop_tbox_reward_exact_receipt_supported(
                (uint8_t)proposal->value) &&
            proposal->entity_id == bluewake_coop_tbox_world_entity_id(
                proposal->stage_name, proposal->room,
                proposal->source_parameters);
    return proposal->source_parameters == 0u;
}

// The simulator verified the live chest and its reward when TBOX_OPEN was
// first committed. A later receipt must name that exact chest/reward/revision
// and be submitted by its original claimant; the game-side hook independently
// binds the receipt to the returned Demo_Item PID and post-award callback.
static bool world_tbox_small_key_receipt_matches_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* proposal) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || proposal == NULL ||
        proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT ||
        proposal->value != 0x15u ||
        proposal->award_stage_slot >= BLUEWAKE_COOP_PROGRESS_STAGES ||
        proposal->award_before_sequence == 0u ||
        proposal->award_after_sequence <= proposal->award_before_sequence ||
        proposal->award_before_stage_keys == UINT8_MAX ||
        proposal->award_after_stage_keys !=
            (uint8_t)(proposal->award_before_stage_keys + 1u))
        return false;
    uint8_t mapped_stage_slot = UINT8_MAX;
    if (!pickup_stage_save_slot_locked(proposal->stage_name,
                                       &mapped_stage_slot) ||
        mapped_stage_slot != proposal->award_stage_slot)
        return false;
    const uint8_t slot_bit = (uint8_t)(1u << slot);
    if ((g_player_last_progress_seen_mask & slot_bit) == 0u ||
        g_player_last_progress[slot].switch_sample_ready != 1u ||
        g_player_last_progress[slot].switch_save_slot !=
            proposal->award_stage_slot ||
        memcmp(g_player_last_progress[slot].switch_stage_name,
               proposal->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
        g_player_last_progress[slot].stage_keys[proposal->award_stage_slot] !=
            proposal->award_before_stage_keys)
        return false;
    for (uint8_t i = 0u; i < BLUEWAKE_COOP_PROGRESS_STAGES; ++i) {
        if (g_key_progress_auth.reward_counts[slot][i] != 0u &&
            memcmp(g_key_progress_auth.reward_stage_names[slot][i],
                   proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0 &&
            (g_key_progress_auth.reward_counts[slot][i] == UINT16_MAX ||
             proposal->award_before_sequence !=
                 g_key_progress_auth.reward_after_sequences[slot][i] ||
             proposal->award_before_stage_keys !=
                 g_key_progress_auth.reward_after_stage_keys[slot][i]))
            return false;
    }
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
        if (chest->entity_id != proposal->entity_id ||
            chest->room != proposal->room ||
            memcmp(chest->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        return chest->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
            chest->revision == proposal->observed_revision &&
            chest->source_parameters == proposal->source_parameters &&
            BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value) == 0x15u &&
            ((chest->value >> 8u) & 0xFFu) == (uint32_t)slot + 1u;
    }
    return false;
}

static bool world_tbox_dungeon_item_receipt_matches_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* proposal) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || proposal == NULL ||
        proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT ||
        (proposal->value < 0x4Cu || proposal->value > 0x4Eu))
        return false;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
        if (chest->entity_id != proposal->entity_id ||
            chest->room != proposal->room ||
            memcmp(chest->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        return chest->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
            chest->revision == proposal->observed_revision &&
            chest->source_parameters == proposal->source_parameters &&
            BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value) == proposal->value &&
            chest->tbox_dungeon_item_baseline_valid &&
            !chest->tbox_dungeon_item_receipt_pending &&
            !chest->tbox_dungeon_item_receipt_committed &&
            ((chest->value >> 8u) & 0xFFu) == (uint32_t)slot + 1u;
    }
    return false;
}

static bool world_tbox_heart_receipt_matches_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* proposal) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || proposal == NULL ||
        proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT ||
        proposal->value > UINT8_MAX ||
        !bluewake_coop_world_heart_pickup_item_supported(
            (uint8_t)proposal->value))
        return false;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
        if (chest->entity_id != proposal->entity_id ||
            chest->room != proposal->room ||
            memcmp(chest->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        return chest->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
            chest->revision == proposal->observed_revision &&
            chest->source_parameters == proposal->source_parameters &&
            BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value) == proposal->value &&
            chest->tbox_heart_baseline_valid &&
            chest->tbox_heart_item_number == proposal->value &&
            !chest->tbox_heart_receipt_pending &&
            !chest->tbox_heart_receipt_committed &&
            ((chest->value >> 8u) & 0xFFu) == (uint32_t)slot + 1u;
    }
    return false;
}

static bool world_tbox_exact_receipt_matches_locked(
    uint8_t slot, const BlueWakeCoopWorldEvent* proposal) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || proposal == NULL ||
        proposal->kind != BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT ||
        proposal->value > UINT8_MAX ||
        !bluewake_coop_tbox_reward_exact_receipt_supported(
            (uint8_t)proposal->value))
        return false;
    for (uint16_t i = 0u; i < g_world_state.object_count; ++i) {
        const BlueWakeCoopWorldObject* chest = &g_world_state.objects[i];
        if (chest->entity_id != proposal->entity_id ||
            chest->room != proposal->room ||
            memcmp(chest->stage_name, proposal->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
            continue;
        return chest->kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
            chest->revision == proposal->observed_revision &&
            chest->source_parameters == proposal->source_parameters &&
            BLUEWAKE_COOP_TBOX_ITEM_VALUE(chest->value) == proposal->value &&
            chest->tbox_exact_baseline_valid &&
            chest->tbox_exact_item_number == proposal->value &&
            !chest->tbox_exact_receipt_pending &&
            !chest->tbox_exact_receipt_committed &&
            ((chest->value >> 8u) & 0xFFu) == (uint32_t)slot + 1u;
    }
    return false;
}

static void acknowledge_scene_tombstones(
    uint8_t slot, const BlueWakeCoopTransform* previously_received_scene,
    uint64_t acknowledged_sequence, const uint64_t* sent_tombstone_ids,
    uint16_t sent_tombstone_count) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || previously_received_scene == NULL ||
        previously_received_scene->active == 0u ||
        sent_tombstone_ids == NULL || sent_tombstone_count == 0u)
        return;
    // Stage-global actors may have tombstones in scenes with no ordinary
    // actor authority. An explicit frame acknowledgement is enough to find
    // and acknowledge those identities.
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
            if (actor->active != 0u || cache->tombstone_sequence[i] == 0u ||
                cache->tombstone_sequence[i] > acknowledged_sequence ||
                // Kamome is stage-global in the open sea; the matching
                // tombstone may have a different room ID than this frame.
                !bluewake_coop_actor_snapshot_in_play_space(
                    actor, previously_received_scene))
                continue;
            if (bluewake_coop_actor_tombstone_was_sent(
                    actor->actor_id, sent_tombstone_ids,
                    sent_tombstone_count)) {
                const uint8_t player_bit = (uint8_t)(1u << slot);
                if ((cache->tombstone_ack_mask[i] & player_bit) == 0u) {
                    // This is emitted only after the client's ACK matched the
                    // exact frame sequence and this actor ID was present in
                    // that frame's sent-tombstone list.
                    if (server_lifecycle_trace_enabled()) {
                        printf("[coop-lifecycle-proof] event=tombstone_acknowledged "
                               "id=%016llX profile=0x%04X snapshot=%llu "
                               "tombstone=%llu revision=%08X player=%u\n",
                               (unsigned long long)actor->actor_id,
                               (unsigned)actor->profile_name,
                               (unsigned long long)acknowledged_sequence,
                               (unsigned long long)cache->tombstone_sequence[i],
                               (unsigned)actor->revision, (unsigned)slot + 1u);
                    }
                    cache->tombstone_ack_mask[i] |= player_bit;
                }
            }
        }
    }
}

// The reconnecting owner needs its prior live actor identities in the first
// active frame so it can match already-running native actors before sending a
// new-generation poll. These records are private to that player's first frame
// and never enter the canonical scene cache or peer projections.
static bool append_player_resume_actor_seeds_locked(
    BlueWakeCoopFrame* frame, const BlueWakeCoopTransform* transform,
    uint8_t player_slot) {
    if (frame == NULL || transform == NULL || player_slot >=
            BLUEWAKE_COOP_PLAYERS || transform->active == 0u ||
        (g_player_actor_resume_seed_pending_mask &
         (uint8_t)(1u << player_slot)) == 0u)
        return false;

    const SceneActorCache* cache = &g_scene_actor_caches[player_slot];
    const uint64_t generation = g_connection_generation[player_slot];
    for (uint16_t i = 0u; i < cache->actor_count; ++i) {
        const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
        if (actor->active == 0u || actor->actor_id == 0u ||
            cache->suspended[i] != 0u ||
            cache->publisher_kind[i] != kSceneActorPublisherPlayer ||
            cache->revision_generation[i] >= generation ||
            !bluewake_coop_actor_snapshot_in_play_space(actor, transform) ||
            frame_has_actor_id(frame, actor->actor_id) ||
            frame->actor_count >= BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
            continue;
        BlueWakeCoopActorSnapshot seed = *actor;
        seed.owner_slot = player_slot;
        seed.ownership_epoch = 0u;
        frame->actors[frame->actor_count++] = seed;
    }
    return true;
}

static void forget_tombstone_acknowledgements_outside_scene(
    uint8_t slot, const BlueWakeCoopTransform* next_scene) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || next_scene == NULL)
        return;
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i) {
            const BlueWakeCoopActorSnapshot* actor = &cache->actors[i];
            const bool remains_in_scene = next_scene->active != 0u &&
                bluewake_coop_actor_snapshot_in_play_space(actor,
                                                            next_scene);
            if (!remains_in_scene)
                cache->tombstone_ack_mask[i] &= (uint8_t)~(1u << slot);
        }
    }
}

static DWORD WINAPI serve_simulator(void* argument) {
    PlayerConnection connection = *(PlayerConnection*)argument;
    free(argument);
    const SOCKET peer = connection.socket_value;
    const uint8_t simulator_shard = connection.simulator_shard;
    BlueWakeCoopReady ready = {0};
    uint8_t ready_packet[BLUEWAKE_COOP_READY_PACKET_SIZE];
    AcquireSRWLockExclusive(&g_state_lock);
    if (g_simulator_generation == UINT64_MAX) {
        ReleaseSRWLockExclusive(&g_state_lock);
        goto disconnected;
    }
    ready.slot = BLUEWAKE_COOP_SIMULATOR_SLOT;
    ready.player_count = BLUEWAKE_COOP_PLAYERS;
    ready.connection_generation = ++g_simulator_generation;
    memcpy(ready.campaign_id, g_world_state.campaign_id,
           sizeof(ready.campaign_id));
    g_simulator_connection_generation[simulator_shard] =
        ready.connection_generation;
    g_shared_frame.simulator_active = 1u;
    ReleaseSRWLockExclusive(&g_state_lock);
    if (bluewake_coop_encode_ready(ready_packet, sizeof(ready_packet), &ready) !=
            sizeof(ready_packet) ||
        !send_all(peer, ready_packet, sizeof(ready_packet), NULL))
        goto disconnected;
    printf("Headless simulator shard %u admitted.\n",
           (unsigned)simulator_shard);

    uint64_t expected_sequence = 0u;
    unsigned unavailable_boat_reports = 0u;
    const char* disconnect_reason = "peer closed";
    char receive_failure[128] = {0};
    for (;;) {
        uint8_t packet[BLUEWAKE_COOP_SIMULATOR_POLL_MAX_PACKET_SIZE];
        size_t packet_size = 0u;
        BlueWakeCoopSimulatorPoll poll = {0};
        if (!recv_packet_diagnostic(peer, packet, sizeof(packet),
                                    &packet_size, NULL, receive_failure,
                                    sizeof(receive_failure))) {
            disconnect_reason = receive_failure[0] != '\0'
                ? receive_failure : "simulator poll receive failed";
            break;
        }
        if (!bluewake_coop_decode_simulator_poll(
                packet, packet_size, &poll)) {
            disconnect_reason = "invalid simulator poll packet";
            break;
        }
        if (poll.sequence != expected_sequence) {
            fprintf(stderr,
                    "Simulator shard %u sent poll sequence %llu; expected %llu.\n",
                    (unsigned)simulator_shard,
                    (unsigned long long)poll.sequence,
                    (unsigned long long)expected_sequence);
            disconnect_reason = "simulator poll sequence mismatch";
            break;
        }
        const uint8_t followed_slot = poll.followed_player_slot;
        if (poll.kamome_target_count != 0u) {
            packet_size = 0u;
            if (!recv_packet_diagnostic(peer, packet, sizeof(packet),
                                        &packet_size, NULL, receive_failure,
                                        sizeof(receive_failure)) ||
                !bluewake_coop_decode_kamome_target_sidecar(
                    packet, packet_size, poll.sequence,
                    poll.kamome_target_count, poll.actors,
                    poll.actor_count)) {
                disconnect_reason =
                    "invalid simulator actor target sidecar";
                break;
            }
        }

        BlueWakeCoopFrame snapshot;
        BlueWakeCoopWorldObject scene_world_objects[
            BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS];
        uint16_t scene_world_object_count = 0u;
        uint64_t server_sequence = 0u;
        AcquireSRWLockExclusive(&g_state_lock);
        if (followed_slot >= BLUEWAKE_COOP_PLAYERS &&
            followed_slot != BLUEWAKE_COOP_SIMULATOR_SLOT) {
            ReleaseSRWLockExclusive(&g_state_lock);
            disconnect_reason = "simulator followed slot is invalid";
            break;
        }
        g_simulator_followed_slots[simulator_shard] = followed_slot;
        if (g_shared_frame.simulator_sequence == UINT64_MAX) {
            ReleaseSRWLockExclusive(&g_state_lock);
            disconnect_reason = "server simulator sequence exhausted";
            break;
        }
        uint8_t reported_boat_owner = poll.boat_owner_player;
        const bool followed_player_connected =
            followed_slot < BLUEWAKE_COOP_PLAYERS &&
            (g_shared_frame.connected_player_mask &
             (uint8_t)(1u << followed_slot)) != 0u;
        bool apply_boat_owner_report = followed_player_connected &&
            bluewake_coop_transform_is_at_sea(
                &g_shared_frame.transforms[followed_slot]) &&
            !g_player_boat_claim_from_client[followed_slot];
        // A valid active land scene is authoritative evidence that this
        // followed player is no longer riding a sea boat. Clear only this
        // player's transient binding; leave inactive/loading transforms alone
        // because they do not prove a dismount.
        const bool followed_player_active = followed_player_connected &&
            g_shared_frame.transforms[followed_slot].active != 0u;
        const bool followed_player_at_sea = followed_player_connected &&
            bluewake_coop_transform_is_at_sea(
                &g_shared_frame.transforms[followed_slot]);
        if (followed_player_active && !followed_player_at_sea) {
            set_player_boat_owner_locked(
                followed_slot, 0u, "simulator-off-sea");
            g_player_boat_claim_from_client[followed_slot] = false;
        }
        if (reported_boat_owner != 0u) {
            const uint8_t owner_slot = (uint8_t)(reported_boat_owner - 1u);
            uint8_t owner_shard = UINT8_MAX;
            const SceneActorCache* owner_cache =
                owner_slot < BLUEWAKE_COOP_PLAYERS
                    ? scene_cache_for_ship_owner(owner_slot, &owner_shard)
                    : NULL;
            const bool owner_connected =
                owner_slot < BLUEWAKE_COOP_PLAYERS &&
                (g_shared_frame.connected_player_mask &
                 (uint8_t)(1u << owner_slot)) != 0u &&
                owner_cache != NULL && owner_shard <
                    BLUEWAKE_COOP_SIMULATOR_SHARDS &&
                scene_cache_has_owned_ship(owner_cache, owner_shard,
                                           reported_boat_owner);
            if (!owner_connected) {
                if (unavailable_boat_reports < 4u) {
                    printf("Simulator shard %u reported boarding unavailable boat owner %u; connected=0x%02X ownerShard=%u ownerSocket=%u cacheActors=%u ships=",
                           (unsigned)simulator_shard,
                           (unsigned)reported_boat_owner,
                           (unsigned)g_shared_frame.connected_player_mask,
                           (unsigned)owner_shard,
                           owner_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS &&
                                   actor_shard_connected(owner_shard)
                               ? 1u : 0u,
                           owner_cache != NULL
                               ? (unsigned)owner_cache->actor_count : 0u);
                    if (owner_cache != NULL) {
                        bool first_ship = true;
                        for (uint16_t i = 0u; i < owner_cache->actor_count; ++i) {
                            const BlueWakeCoopActorSnapshot* actor =
                                &owner_cache->actors[i];
                            if (actor->profile_name !=
                                    BLUEWAKE_COOP_SHIP_PROFILE)
                                continue;
                            printf("%s{id=%016llX owner=%u active=%u stage=%.8s room=%d pos=%08X,%08X,%08X}",
                                   first_ship ? "" : ",",
                                   (unsigned long long)actor->actor_id,
                                   (unsigned)actor->owner_player,
                                   (unsigned)actor->active,
                                   actor->stage_name, (int)actor->room,
                                   actor->position_bits[0],
                                   actor->position_bits[1],
                                   actor->position_bits[2]);
                            first_ship = false;
                        }
                    }
                    puts("");
                }
                ++unavailable_boat_reports;
                // A failed validation is not a dismount. The target boat may
                // be temporarily absent from its owner's cache while that
                // simulator remains connected, so retain the rider's last
                // authoritative assignment until an explicit owner-zero
                // report or a disconnect clears it.
                apply_boat_owner_report = false;
            }
        }
        server_sequence = ++g_shared_frame.simulator_sequence;
        if (apply_boat_owner_report)
            set_player_boat_owner_locked(followed_slot,
                                         reported_boat_owner,
                                         "simulator");
        acknowledge_pig_hit_commands_locked(simulator_shard, &poll);
        reconcile_simulator_actors(poll.actors, poll.actor_count,
                                   simulator_shard, 0u, followed_slot,
                                   server_sequence,
                                   ready.connection_generation);
        if (refresh_runtime_reward_ledger_locked() &&
            !server_session_store_flush_runtime_births_locked())
            printf("Could not immediately persist a newly published runtime reward.\n");
        // Each simulator shard follows the corresponding player's game
        // clock. Only that player's shard may acknowledge its queued input
        // edges, and a simulator cannot acknowledge an event never relayed.
        for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
            const uint64_t acknowledged = poll.input_event_acknowledged[slot];
            if (followed_slot == slot &&
                acknowledged > g_input_event_acknowledged[slot] &&
                acknowledged <= g_input_event_highest_relayed[slot])
                g_input_event_acknowledged[slot] = acknowledged;
        }
        memcpy(g_shared_frame.input_event_acknowledged,
               g_input_event_acknowledged,
               sizeof(g_shared_frame.input_event_acknowledged));
        snapshot = g_shared_frame;
        copy_runtime_birth_grants_locked(simulator_shard, &snapshot);
        append_pig_hit_commands_locked(simulator_shard, &snapshot);
        const SceneActorCache* cache =
            &g_scene_actor_caches[simulator_shard];
        copy_simulator_actor_cache(
            &snapshot, cache, simulator_shard,
            followed_slot < BLUEWAKE_COOP_PLAYERS
                ? &g_shared_frame.transforms[followed_slot] : NULL);
        append_scene_player_bombs_to_simulator(
            &snapshot,
            followed_slot < BLUEWAKE_COOP_PLAYERS
                ? &g_shared_frame.transforms[followed_slot] : NULL,
            simulator_shard);
        append_scene_tombstones(
            &snapshot, followed_slot < BLUEWAKE_COOP_PLAYERS
                ? &g_shared_frame.transforms[followed_slot] : NULL,
            simulator_shard);
        // A shard still owns only its own simulation and publishes its own
        // actors, but its local collision/boarding hooks need live snapshots
        // of the other connected players' stage-global boats. Append those
        // replicas without replacing this shard's native actor cache.
        append_scene_ship_actors(
            &snapshot, followed_slot < BLUEWAKE_COOP_PLAYERS
                ? &g_shared_frame.transforms[followed_slot] : NULL,
            followed_slot);
        const BlueWakeCoopTransform simulator_transform =
            followed_slot < BLUEWAKE_COOP_PLAYERS
                ? g_shared_frame.transforms[followed_slot]
                : (BlueWakeCoopTransform){0};
        if (followed_slot < BLUEWAKE_COOP_PLAYERS &&
            !project_world_objects_for_scene_locked(
                &simulator_transform, scene_world_objects,
                &scene_world_object_count)) {
            ReleaseSRWLockExclusive(&g_state_lock);
            disconnect_reason = "authoritative world store exceeds capacity";
            printf("Simulator shard %u scene world snapshot exceeded store capacity %u; connection remains subject to shutdown.\n",
                   (unsigned)simulator_shard,
                   (unsigned)BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS);
            break;
        }
        ReleaseSRWLockExclusive(&g_state_lock);
        // The simulator runs on its own clock. A poll observes the latest
        // independent player states and never waits for a player retrace.
        snapshot.frame = poll.sequence;
        snapshot.simulator_sequence = server_sequence;
        snapshot.actor_total_count = snapshot.actor_count;
        snapshot.kamome_target_count = actor_kamome_target_count(
            snapshot.actors, snapshot.actor_count);
        const uint16_t page_count =
            world_object_page_count(scene_world_object_count);
        const uint16_t actor_pages =
            actor_snapshot_page_count(snapshot.actor_count);
        uint8_t reply[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
        BlueWakeCoopFramePageEncoder page_encoder;
        bool sent_all_pages = bluewake_coop_frame_page_encoder_init(
            &page_encoder, &snapshot, scene_world_objects,
            scene_world_object_count);
        const char* reply_failure_kind = "encode";
        uint16_t failed_world_page = 0u;
        uint16_t failed_actor_page = 0u;
        int reply_send_error = 0;
        if (!sent_all_pages)
            printf("Simulator shard %u could not validate actor snapshot for frame %llu (actors=%u).\n",
                   (unsigned)simulator_shard,
                   (unsigned long long)snapshot.frame,
                   (unsigned)snapshot.actor_count);
        for (uint16_t page_index = 0u;
             sent_all_pages && page_index < page_count;
             ++page_index) {
            for (uint16_t actor_page = 0u;
                 sent_all_pages && actor_page < actor_pages;
                 ++actor_page) {
                const size_t reply_size = bluewake_coop_encode_frame_page(
                    reply, sizeof(reply), &page_encoder, page_index,
                    actor_page);
                if (reply_size == 0u) {
                    failed_world_page = (uint16_t)(page_index + 1u);
                    failed_actor_page = (uint16_t)(actor_page + 1u);
                    printf("Simulator shard %u frame-page encode failed: world-page=%u/%u actor-page=%u/%u (actors=%u kamome_targets=%u).\n",
                           (unsigned)simulator_shard,
                           (unsigned)failed_world_page, (unsigned)page_count,
                           (unsigned)failed_actor_page, (unsigned)actor_pages,
                           (unsigned)snapshot.actor_count,
                           (unsigned)snapshot.kamome_target_count);
                    sent_all_pages = false;
                    break;
                }
                if (!send_all(peer, reply, reply_size, NULL)) {
                    reply_failure_kind = "send";
                    failed_world_page = (uint16_t)(page_index + 1u);
                    failed_actor_page = (uint16_t)(actor_page + 1u);
                    reply_send_error = WSAGetLastError();
                    printf("Simulator shard %u frame-page socket send failed: world-page=%u/%u actor-page=%u/%u wsa=%d.\n",
                           (unsigned)simulator_shard,
                           (unsigned)failed_world_page, (unsigned)page_count,
                           (unsigned)failed_actor_page, (unsigned)actor_pages,
                           reply_send_error);
                    sent_all_pages = false;
                    break;
                }
            }
            if (!sent_all_pages)
                break;
        }
        if (sent_all_pages && snapshot.kamome_target_count != 0u) {
            const size_t target_size =
                bluewake_coop_encode_kamome_target_sidecar(
                    reply, sizeof(reply), snapshot.frame, snapshot.actors,
                    snapshot.actor_count);
            if (target_size == 0u) {
                reply_failure_kind = "encode";
                printf("Simulator shard %u could not encode Kamome sidecar: actors=%u targets=%u.\n",
                       (unsigned)simulator_shard,
                       (unsigned)snapshot.actor_count,
                       (unsigned)snapshot.kamome_target_count);
                sent_all_pages = false;
            } else if (!send_all(peer, reply, target_size, NULL)) {
                reply_failure_kind = "send";
                reply_send_error = WSAGetLastError();
                printf("Simulator shard %u could not send Kamome sidecar: wsa=%d.\n",
                       (unsigned)simulator_shard, reply_send_error);
                sent_all_pages = false;
            }
        }
        if (!sent_all_pages) {
            printf("Simulator shard %u reply %s failed: world-page=%u/%u "
                   "actor-page=%u/%u wsa=%d actors=%u "
                   "world_total=%u pages=%u connected=0x%02X active=%u packet_capacity=%u "
                   "pose_joints=%u,%u,%u,%u.\n",
                   (unsigned)simulator_shard,
                   reply_failure_kind,
                   (unsigned)failed_world_page, (unsigned)page_count,
                   (unsigned)failed_actor_page, (unsigned)actor_pages,
                   reply_send_error,
                   (unsigned)snapshot.actor_count,
                   (unsigned)scene_world_object_count,
                   (unsigned)page_count,
                   (unsigned)snapshot.connected_player_mask,
                   (unsigned)snapshot.simulator_active,
                   (unsigned)sizeof(reply),
                   (unsigned)snapshot.poses[0].joint_count,
                   (unsigned)snapshot.poses[1].joint_count,
                   (unsigned)snapshot.poses[2].joint_count,
                   (unsigned)snapshot.poses[3].joint_count);
            for (uint16_t i = 0u; i < snapshot.actor_count; ++i) {
                if (!bluewake_coop_actor_snapshot_valid(
                        &snapshot.actors[i])) {
                    const BlueWakeCoopActorSnapshot* actor =
                        &snapshot.actors[i];
                    printf("Invalid reply actor[%u] id=%016llX revision=%u "
                           "profile=0x%04X owner=%u active=%u stage=%.8s "
                           "room=%d params=0x%08X.\n",
                           (unsigned)i,
                           (unsigned long long)actor->actor_id,
                           (unsigned)actor->revision,
                           (unsigned)actor->profile_name,
                           (unsigned)actor->owner_player,
                           (unsigned)actor->active,
                           actor->stage_name, (int)actor->room,
                           (unsigned)actor->parameters);
                }
            }
            uint64_t duplicate_actor_id = 0u;
            if (frame_find_duplicate_actor_id(&snapshot,
                                              &duplicate_actor_id)) {
                uint16_t first = UINT16_MAX;
                uint16_t second = UINT16_MAX;
                for (uint16_t i = 0u; i < snapshot.actor_count; ++i) {
                    if (snapshot.actors[i].actor_id != duplicate_actor_id)
                        continue;
                    if (first == UINT16_MAX)
                        first = i;
                    else {
                        second = i;
                        break;
                    }
                }
                if (second != UINT16_MAX)
                    printf("Duplicate reply actor id=%016llX "
                           "indices=%u,%u profiles=0x%04X,0x%04X "
                           "owners=%u,%u.\n",
                           (unsigned long long)duplicate_actor_id,
                           (unsigned)first, (unsigned)second,
                           (unsigned)snapshot.actors[first].profile_name,
                           (unsigned)snapshot.actors[second].profile_name,
                           (unsigned)snapshot.actors[first].owner_player,
                           (unsigned)snapshot.actors[second].owner_player);
            }
            disconnect_reason = "could not encode simulator reply";
            break;
        }
        if (snapshot.runtime_birth_grant_count != 0u) {
            AcquireSRWLockExclusive(&g_state_lock);
            clear_runtime_birth_grants_locked(simulator_shard);
            ReleaseSRWLockExclusive(&g_state_lock);
        }
        ++expected_sequence;
        if (expected_sequence % 300u == 0u)
            printf("Headless simulator: %llu independent snapshots.\n",
                   (unsigned long long)expected_sequence);
    }

disconnected:
    (void)shutdown(peer, SD_BOTH);
    close_socket(peer);
    AcquireSRWLockExclusive(&g_state_lock);
    if (simulator_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS &&
        g_simulators[simulator_shard] == peer) {
        g_simulators[simulator_shard] = INVALID_SOCKET;
        g_simulator_connection_generation[simulator_shard] = 0u;
        const uint8_t followed_slot =
            g_simulator_followed_slots[simulator_shard];
        g_simulator_followed_slots[simulator_shard] =
            BLUEWAKE_COOP_SIMULATOR_SLOT;
        if (followed_slot < BLUEWAKE_COOP_PLAYERS)
            clear_boat_bindings_for_departed_player_locked(followed_slot);
        g_shared_frame.simulator_active =
            any_actor_shard_connected() ? 1u : 0u;
        if (g_shared_frame.simulator_sequence != UINT64_MAX) {
            const uint64_t tombstone_sequence =
                ++g_shared_frame.simulator_sequence;
            SceneActorCache* cache = &g_scene_actor_caches[simulator_shard];
            for (uint16_t i = 0u; i < cache->actor_count; ++i) {
                if (cache->actors[i].active == 0u)
                    continue;
                cache->actors[i].active = 0u;
                cache->tombstone_sequence[i] = tombstone_sequence;
                cache->tombstone_ack_mask[i] = 0u;
                cache->suspended[i] = 1u;
            }
        }
    }
    ReleaseSRWLockExclusive(&g_state_lock);
    printf("Headless simulator shard %u disconnected: %s.\n",
           (unsigned)simulator_shard, disconnect_reason);
    fflush(stdout);
    return 0u;
}

static DWORD WINAPI serve_player(void* argument) {
    PlayerConnection connection = *(PlayerConnection*)argument;
    free(argument);
    const uint8_t slot = connection.slot;
    const SOCKET peer = connection.socket_value;
    BlueWakeCoopReady ready;
    uint8_t ready_packet[BLUEWAKE_COOP_READY_PACKET_SIZE];
    uint64_t next_sequence = 0u;
    uint64_t next_actor_sequence = 0u;
    uint64_t last_sent_simulator_sequence = 0u;
    uint64_t last_sent_tombstone_ids[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES] = {0};
    uint16_t last_sent_tombstone_count = 0u;
    BlueWakeCoopTransform last_sent_scene = {0};
    BlueWakeCoopInput last_reported_input = {0};
    bool have_reported_input = false;
    char player_disconnect_reason[128] = "peer closed";
    ready.slot = slot;
    ready.player_count = BLUEWAKE_COOP_PLAYERS;
    ready.connection_generation = connection.connection_generation;
    AcquireSRWLockShared(&g_state_lock);
    memcpy(ready.campaign_id, g_world_state.campaign_id,
           sizeof(ready.campaign_id));
    ReleaseSRWLockShared(&g_state_lock);
    if (bluewake_coop_encode_ready(ready_packet, sizeof(ready_packet), &ready) !=
            sizeof(ready_packet) ||
        !send_all(peer, ready_packet, sizeof(ready_packet), NULL))
        goto disconnected;
    printf("Player %u admitted immediately; other players keep running.\n",
           (unsigned)slot + 1u);

    // The admission worker reserves the slot and generation before this
    // thread starts. Reply before waiting for the global-state lock or
    // scanning simulator actor caches; a busy four-shard session must not
    // consume the client's short handshake deadline. This worker does not
    // read its first frame until cleanup finishes.
    AcquireSRWLockExclusive(&g_state_lock);
    g_player_simulator_ack[slot] = 0u;
    g_shared_frame.world_event_acknowledged[slot] = 0u;
    g_shared_frame.world_event_result_id[slot] = 0u;
    g_shared_frame.world_event_result[slot] =
        BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN;
    g_shared_frame.player_boat_owner[slot] = 0u;
    g_player_boat_claim_from_client[slot] = false;
    bluewake_coop_world_state_set_connection_generation(
        &g_world_state, slot, ready.connection_generation);
    for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard) {
        SceneActorCache* cache = &g_scene_actor_caches[shard];
        for (uint16_t i = 0u; i < cache->actor_count; ++i)
            cache->tombstone_ack_mask[i] &= (uint8_t)~(1u << slot);
    }
    bluewake_coop_progress_reducer_reset_player(&g_progress_reducer, slot);
    g_player_last_progress_seen_mask &= (uint8_t)~(1u << slot);
    memset(&g_player_last_progress[slot], 0,
           sizeof(g_player_last_progress[slot]));
    // Admission has already checked the stable identity against any pending
    // reward/spend authorization. Same-player reconnects retain it; a new
    // identity could only reach this point after stale authorization was
    // cleared under the admission lock.
    ReleaseSRWLockExclusive(&g_state_lock);

    for (;;) {
        uint8_t packet[BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE];
        uint64_t sequence = 0u, hash = 0u, simulator_ack = 0u;
        uint8_t submitted_slot = 0u;
        uint8_t boat_owner_player = 0u;
        BlueWakeCoopInput input;
        BlueWakeCoopTransform transform;
        BlueWakeCoopPose pose;
        BlueWakeCoopProgress progress;
        bool got_input = false;
        while (!got_input) {
            size_t size = 0u;
            BlueWakeCoopWorldEvent proposal;
            char receive_failure[128] = {0};
            if (!recv_packet_diagnostic(peer, packet, sizeof(packet),
                                         &size, NULL, receive_failure,
                                         sizeof(receive_failure))) {
                snprintf(player_disconnect_reason,
                         sizeof(player_disconnect_reason), "%s",
                         receive_failure[0] != '\0' ? receive_failure
                                                     : "player packet receive failed");
                break;
            }
            if (bluewake_coop_decode_world_event(packet, size, &proposal)) {
                if (proposal.origin_slot != slot) {
                    AcquireSRWLockExclusive(&g_state_lock);
                    if (proposal.event_id >
                        g_shared_frame.world_event_acknowledged[slot])
                        g_shared_frame.world_event_acknowledged[slot] =
                            proposal.event_id;
                    g_shared_frame.world_event_result_id[slot] =
                        proposal.event_id;
                    g_shared_frame.world_event_result[slot] =
                        BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
                    ReleaseSRWLockExclusive(&g_state_lock);
                    printf("Player %u submitted world event %llu with a mismatched claimed owner; rejected and acknowledged.\n",
                           (unsigned)slot + 1u,
                           (unsigned long long)proposal.event_id);
                    continue;
                }
                if (proposal.kind == BLUEWAKE_COOP_WORLD_BOMB_RESERVE ||
                    proposal.kind == BLUEWAKE_COOP_WORLD_BOMB_FINISH) {
                    AcquireSRWLockExclusive(&g_state_lock);
                    const bool accepted = bomb_transaction_apply_locked(
                        slot, &proposal);
                    if (proposal.event_id >
                        g_shared_frame.world_event_acknowledged[slot])
                        g_shared_frame.world_event_acknowledged[slot] =
                            proposal.event_id;
                    g_shared_frame.world_event_result_id[slot] =
                        proposal.event_id;
                    g_shared_frame.world_event_result[slot] = accepted
                        ? BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED
                        : BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
                    ReleaseSRWLockExclusive(&g_state_lock);
                    continue;
                }
                if (proposal.kind ==
                        BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE ||
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH) {
                    AcquireSRWLockExclusive(&g_state_lock);
                    const bool accepted = beedle_transaction_apply_locked(
                        slot, &proposal);
                    if (proposal.event_id >
                        g_shared_frame.world_event_acknowledged[slot])
                        g_shared_frame.world_event_acknowledged[slot] =
                            proposal.event_id;
                    g_shared_frame.world_event_result_id[slot] =
                        proposal.event_id;
                    g_shared_frame.world_event_result[slot] = accepted
                        ? BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED
                        : BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
                    ReleaseSRWLockExclusive(&g_state_lock);
                    continue;
                }
                if (proposal.kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE) {
                    // Legacy one-step trades can mutate canonical inventory
                    // without a durable reservation and retail completion.
                    // The current protocol requires the reserve/finish pair; reject
                    // this old event explicitly instead of letting it fall
                    // through the generic world reducer.
                    AcquireSRWLockExclusive(&g_state_lock);
                    if (proposal.event_id >
                        g_shared_frame.world_event_acknowledged[slot])
                        g_shared_frame.world_event_acknowledged[slot] =
                            proposal.event_id;
                    g_shared_frame.world_event_result_id[slot] =
                        proposal.event_id;
                    g_shared_frame.world_event_result[slot] =
                        BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
                    ReleaseSRWLockExclusive(&g_state_lock);
                    printf("Player %u submitted deprecated one-step Beedle trade %llu; rejected (reserve/finish required).\n",
                           (unsigned)slot + 1u,
                           (unsigned long long)proposal.event_id);
                    continue;
                }
                if (proposal.kind ==
                    BLUEWAKE_COOP_WORLD_PIG_HIT_RESULT) {
                    uint8_t target_shard = UINT8_MAX;
                    BlueWakeCoopPigHitCommand command = {0};
                    AcquireSRWLockExclusive(&g_state_lock);
                    const uint64_t acknowledged =
                        g_shared_frame.world_event_acknowledged[slot];
                    const bool duplicate = proposal.event_id <= acknowledged;
                    const bool valid = duplicate ||
                        (pig_hit_result_command_locked(
                             slot, &proposal, &command, &target_shard) &&
                         queue_pig_hit_command_locked(target_shard,
                                                      &command));
                    if (!duplicate && valid &&
                        command.health_after == 10 &&
                        command.pig_behavior == 3u &&
                        command.pig_mode == 0x21)
                        g_shared_frame.pig_all_anger_active = 1u;
                    // Rejected observations are terminal so an invalid hit
                    // cannot pin the client's retained event FIFO. Accepted
                    // commands remain separately queued until the target
                    // simulator applies and acknowledges them.
                    if (!duplicate)
                        g_shared_frame.world_event_acknowledged[slot] =
                            proposal.event_id;
                    g_shared_frame.world_event_result_id[slot] =
                        proposal.event_id;
                    g_shared_frame.world_event_result[slot] = valid
                        ? BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED
                        : BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
                    ReleaseSRWLockExclusive(&g_state_lock);
                    printf("Player %u pig-hit result %llu %s (pig=%016llX revision=%u shard=%u); authority command %s.\n",
                           (unsigned)slot + 1u,
                           (unsigned long long)proposal.event_id,
                           duplicate ? "deduplicated" :
                               valid ? "accepted" : "rejected",
                           (unsigned long long)proposal.entity_id,
                           (unsigned)proposal.observed_revision,
                           target_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS
                               ? (unsigned)target_shard : 0u,
                           valid ? "queued" : "not queued");
                    continue;
                }
                if (proposal.kind == BLUEWAKE_COOP_WORLD_PIG_HIT) {
                    AcquireSRWLockExclusive(&g_state_lock);
                    const uint64_t acknowledged =
                        g_shared_frame.world_event_acknowledged[slot];
                    const bool duplicate = proposal.event_id <= acknowledged;
                    const bool accepted = duplicate ||
                        (proposal.source_parameters ==
                             (uint32_t)slot + 1u &&
                         pig_hit_proposal_matches_locked(slot, &proposal));
                    // Invalid proposals are terminal too, so they cannot pin
                    // the client's FIFO. A duplicate at/below this watermark
                    // is acknowledged without repeating any side effect.
                    if (!duplicate)
                        g_shared_frame.world_event_acknowledged[slot] =
                            proposal.event_id;
                    g_shared_frame.world_event_result_id[slot] =
                        proposal.event_id;
                    g_shared_frame.world_event_result[slot] = accepted
                        ? BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED
                        : BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
                    ReleaseSRWLockExclusive(&g_state_lock);
                    printf("Player %u pig-hit proximity proposal %llu %s (pig=%016llX revision=%u); waiting for the retail hit-result event before authority relay.\n",
                           (unsigned)slot + 1u,
                           (unsigned long long)proposal.event_id,
                           duplicate ? "deduplicated" :
                               accepted ? "admitted" : "rejected",
                           (unsigned long long)proposal.entity_id,
                           (unsigned)proposal.observed_revision);
                    continue;
                }
                BlueWakeCoopWorldEvent committed;
                AcquireSRWLockExclusive(&g_state_lock);
                const BlueWakeCoopTransform* owner_transform =
                    &g_shared_frame.transforms[slot];
                const bool beedle_award = proposal.kind ==
                    BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD;
                const bool beedle_trade = proposal.kind ==
                    BLUEWAKE_COOP_WORLD_BEEDLE_TRADE;
                const bool beedle_operation = beedle_award || beedle_trade;
                const bool in_owner_scope = beedle_operation ||
                    (owner_transform->active != 0u &&
                    owner_transform->room == proposal.room &&
                    memcmp(owner_transform->stage_name, proposal.stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0);
                const bool needs_live_actor =
                    proposal.kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
                    proposal.kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
                    proposal.kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED ||
                    proposal.kind == BLUEWAKE_COOP_WORLD_MUTABLE_STATE ||
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH ||
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE ||
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE;
                const bool world_actor_valid = !needs_live_actor ||
                    world_claim_matches_simulator_actor_locked(
                        slot, &proposal);
                if (proposal.kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN &&
                    !world_actor_valid)
                    trace_rejected_tbox_claim_locked(&proposal);
                const bool tbox_receipt_valid =
                    proposal.kind !=
                        BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT ||
                    world_tbox_small_key_receipt_matches_locked(
                        slot, &proposal);
                const bool dungeon_tbox_receipt_valid =
                    proposal.kind !=
                        BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT ||
                    world_tbox_dungeon_item_receipt_matches_locked(
                        slot, &proposal);
                const bool heart_tbox_receipt_valid =
                    proposal.kind !=
                        BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT ||
                    world_tbox_heart_receipt_matches_locked(slot, &proposal);
                const bool exact_tbox_receipt_valid =
                    proposal.kind !=
                        BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT ||
                    world_tbox_exact_receipt_matches_locked(slot, &proposal);
                const bool pickup_award_progress_valid =
                    pickup_award_progress_valid_locked(
                        slot, ready.connection_generation, &proposal);
                if (proposal.kind ==
                        BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT &&
                    !pickup_award_progress_valid) {
                    const RupeePickupBaseline* rupee_baseline =
                        rupee_pickup_baseline_find_locked(slot, &proposal);
                    printf("Pickup award receipt rejected: player=%u event=%llu item=%u before=%u/%llu after=%u/%llu baseline=%s%u/%llu cap=%u last-sequence=%llu.\n",
                           (unsigned)slot + 1u,
                           (unsigned long long)proposal.event_id,
                           (unsigned)proposal.value,
                           (unsigned)proposal.award_before_rupees,
                           (unsigned long long)
                               proposal.award_before_sequence,
                           (unsigned)proposal.award_after_rupees,
                           (unsigned long long)
                               proposal.award_after_sequence,
                           rupee_baseline != NULL ? "" : "missing/",
                           rupee_baseline != NULL
                               ? (unsigned)rupee_baseline->rupees : 0u,
                           (unsigned long long)(rupee_baseline != NULL
                               ? rupee_baseline->progress_sequence : 0u),
                           rupee_baseline != NULL
                               ? (unsigned)rupee_baseline->wallet_cap : 0u,
                           (unsigned long long)
                               g_progress_reducer.last_inventory_key_sequence[
                                   slot]);
                }
                uint8_t door_type = 0u;
                uint8_t door_save_slot = UINT8_MAX;
                const bool door_type_valid =
                    proposal.kind != BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED ||
                    world_door_type_locked(&proposal, &door_type);
                const bool door_stage_mapping_valid =
                    proposal.kind != BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED ||
                    (pickup_stage_save_slot_locked(proposal.stage_name,
                                                   &door_save_slot) &&
                     door_save_slot ==
                         BLUEWAKE_COOP_DOOR_KEY_STAGE(proposal.value));
                const bool door_claim_shape_valid =
                    proposal.kind != BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED ||
                    (BLUEWAKE_COOP_DOOR_KEY_STAGE(proposal.value) <
                         BLUEWAKE_COOP_PROGRESS_STAGES &&
                     door_stage_mapping_valid &&
                     door_type_valid &&
                     BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(proposal.value) ==
                         (door_type == 1u ? 0u : 1u));
                const bool boss_key_owned =
                    proposal.kind != BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED ||
                    !door_type_valid || door_type != 1u ||
                    world_boss_key_owned_locked(&proposal);
                const bool world_identity_valid = beedle_operation ||
                    world_tbox_identity_valid(&proposal);
                const bool proposal_authorized = in_owner_scope &&
                    world_actor_valid && tbox_receipt_valid &&
                    dungeon_tbox_receipt_valid && heart_tbox_receipt_valid &&
                    exact_tbox_receipt_valid &&
                    pickup_award_progress_valid &&
                    door_claim_shape_valid &&
                    boss_key_owned &&
                    world_identity_valid;
                bool beedle_trade_prevalidated = false;
                if (proposal_authorized &&
                    proposal.kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE) {
                    const bool sale = bluewake_coop_beedle_trade_message_is_sale(
                        BLUEWAKE_COOP_BEEDLE_TRADE_MESSAGE(
                            proposal.source_parameters));
                    const BlueWakeCoopProgressReducer* reducer =
                        &g_progress_reducer;
                    const uint8_t item =
                        BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(proposal.value);
                    const uint8_t quantity =
                        BLUEWAKE_COOP_BEEDLE_TRADE_QUANTITY(proposal.value);
                    const uint8_t bag = item == 0x1Fu ||
                        (item >= 0x45u && item <= 0x4Bu) ? 0u : UINT8_MAX;
                    bool inventory_valid = !sale;
                    if (sale && bag < BLUEWAKE_COOP_PROGRESS_BAGS) {
                        const BlueWakeCoopProgress* progress =
                            &reducer->canonical;
                        inventory_valid = false;
                        for (uint32_t i = 0u;
                             i < BLUEWAKE_COOP_PROGRESS_BAG_SLOTS; ++i) {
                            const uint32_t index = bag *
                                BLUEWAKE_COOP_PROGRESS_BAG_SLOTS + i;
                            if (progress->bag_items[index] == item &&
                                progress->bag_counts[index] >= quantity) {
                                inventory_valid = true;
                                break;
                            }
                        }
                    }
                    const uint16_t price =
                        BLUEWAKE_COOP_BEEDLE_TRADE_RUPEES(
                            proposal.source_parameters);
                    const uint16_t wallet_cap =
                        reducer->canonical.capacities[0] == 0u ? 200u :
                        reducer->canonical.capacities[0] == 1u ? 1000u :
                        5000u;
                    const uint32_t expected_wallet = sale
                        ? (uint32_t)proposal.award_before_rupees + price
                        : proposal.award_before_rupees >= price
                            ? (uint32_t)proposal.award_before_rupees - price
                            : UINT32_MAX;
                    beedle_trade_prevalidated =
                        g_player_last_progress_seen_mask &
                            (uint8_t)(1u << slot) ?
                        g_player_last_progress[slot].rupees ==
                            proposal.award_before_rupees :
                        proposal.award_before_rupees ==
                            reducer->canonical.rupees;
                    beedle_trade_prevalidated =
                        beedle_trade_prevalidated && inventory_valid &&
                        expected_wallet <= wallet_cap &&
                        (sale ? (uint32_t)reducer->canonical.rupees + price <=
                            wallet_cap
                              : price <= reducer->canonical.rupees);
                }
                const bool pickup_finalization =
                    proposal.kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
                const bool durable_door_unlock =
                    proposal.kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
                const bool durable_world_update =
                    proposal.kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT ||
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT ||
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT ||
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT ||
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT ||
                    pickup_finalization;
                const BlueWakeCoopWorldState previous_world_state =
                    (beedle_operation || durable_door_unlock ||
                     durable_world_update)
                        ? g_world_state : (BlueWakeCoopWorldState){0};
                const BlueWakeCoopProgressReducer previous_progress_reducer =
                    (beedle_operation || durable_door_unlock ||
                     durable_world_update)
                        ? g_progress_reducer :
                          (BlueWakeCoopProgressReducer){0};
                const BlueWakeCoopSessionKeyAuth previous_key_progress_auth =
                    (durable_door_unlock || durable_world_update)
                        ? g_key_progress_auth :
                        (BlueWakeCoopSessionKeyAuth){0};
                BlueWakeCoopWorldApplyResult apply_result =
                    (!proposal_authorized ||
                     (proposal.kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE &&
                      !beedle_trade_prevalidated))
                        ? BLUEWAKE_COOP_WORLD_INVALID
                    : pickup_finalization
                        ? stage_pickup_progress_commit_locked(
                              slot, ready.connection_generation, &proposal)
                        : bluewake_coop_world_state_apply(
                              &g_world_state, slot,
                              ready.connection_generation, &proposal,
                              &committed);
                if (apply_result == BLUEWAKE_COOP_WORLD_DUPLICATE &&
                    (proposal.kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED ||
                     proposal.kind == BLUEWAKE_COOP_WORLD_PICKUP_CLAIM ||
                     proposal.kind ==
                         BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT) &&
                    !pickup_duplicate_is_same_claim_locked(slot, &proposal))
                    apply_result = BLUEWAKE_COOP_WORLD_INVALID;
                bool durable_commit_failure = false;
                if (durable_door_unlock &&
                    apply_result == BLUEWAKE_COOP_WORLD_APPLIED) {
                    const bool switch_projected =
                        bluewake_coop_progress_reducer_project_latching_switch(
                            &g_progress_reducer, proposal.stage_name,
                            BLUEWAKE_COOP_DOOR_SWITCH_ID(
                                proposal.source_parameters),
                            BLUEWAKE_COOP_DOOR_SWITCH_ROOM(
                                proposal.source_parameters));
                    if (!switch_projected) {
                        // A door and its save switch are one world action.
                        // Reject a door claim whose switch is not allowlisted
                        // or cannot be represented in canonical progression.
                        g_world_state = previous_world_state;
                        g_progress_reducer = previous_progress_reducer;
                        apply_result = BLUEWAKE_COOP_WORLD_INVALID;
                    } else {
                        if (BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(
                                proposal.value) != 0u)
                            grant_door_key_spend_locked(
                                slot, proposal.value, proposal.stage_name);
                        if (!server_session_store_flush_runtime_births_locked()) {
                            g_world_state = previous_world_state;
                            g_progress_reducer = previous_progress_reducer;
                            g_key_progress_auth =
                                previous_key_progress_auth;
                            rebuild_key_reward_catchup_pending_locked();
                            apply_result = BLUEWAKE_COOP_WORLD_INVALID;
                            durable_commit_failure = true;
                        }
                    }
                }
                if (beedle_award &&
                    apply_result == BLUEWAKE_COOP_WORLD_APPLIED) {
                    bluewake_coop_progress_reducer_add_beedle_points(
                        &g_progress_reducer, (uint8_t)proposal.value);
                    // The ACK is not exposed until both the operation
                    // watermark and canonical capped balance are atomically
                    // persisted. A failed write rolls back and drops this
                    // peer so its durable outbox can safely replay.
                    if (!server_session_store_flush_runtime_births_locked()) {
                        g_world_state = previous_world_state;
                        g_progress_reducer = previous_progress_reducer;
                        apply_result = BLUEWAKE_COOP_WORLD_INVALID;
                        durable_commit_failure = true;
                    }
                }
                if (beedle_trade &&
                    apply_result == BLUEWAKE_COOP_WORLD_APPLIED) {
                    const uint16_t message =
                        BLUEWAKE_COOP_BEEDLE_TRADE_MESSAGE(
                            proposal.source_parameters);
                    const bool sale =
                        bluewake_coop_beedle_trade_message_is_sale(message);
                    const bool trade_applied =
                        bluewake_coop_progress_reducer_apply_beedle_trade(
                            &g_progress_reducer, slot, sale,
                            BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(proposal.value),
                            BLUEWAKE_COOP_BEEDLE_TRADE_QUANTITY(proposal.value),
                            BLUEWAKE_COOP_BEEDLE_TRADE_RUPEES(
                                proposal.source_parameters),
                            proposal.award_before_rupees);
                    if (!trade_applied ||
                        !server_session_store_flush_runtime_births_locked()) {
                        g_world_state = previous_world_state;
                        g_progress_reducer = previous_progress_reducer;
                        apply_result = BLUEWAKE_COOP_WORLD_INVALID;
                        durable_commit_failure = true;
                    }
                }
                if (proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT &&
                    apply_result != BLUEWAKE_COOP_WORLD_APPLIED) {
                    const uint8_t key_slot = proposal.award_stage_slot;
                    const bool have_last_progress = slot <
                            BLUEWAKE_COOP_PLAYERS &&
                        (g_player_last_progress_seen_mask &
                         (uint8_t)(1u << slot)) != 0u;
                    printf("Player %u TBOX Small Key receipt rejected: "
                           "result=%u owner=%u actor=%u receipt=%u "
                           "dungeon=%u heart=%u exact=%u pickup=%u "
                           "identity=%u progress=%u event=%016llX "
                           "revision=%u source=%08X item=%02X "
                           "keys=%u->%u seq=%llu->%llu last=%u/%u/%.8s/"
                           "%04X/%u.\n",
                           (unsigned)slot + 1u, (unsigned)apply_result,
                           in_owner_scope ? 1u : 0u,
                           world_actor_valid ? 1u : 0u,
                           tbox_receipt_valid ? 1u : 0u,
                           dungeon_tbox_receipt_valid ? 1u : 0u,
                           heart_tbox_receipt_valid ? 1u : 0u,
                           exact_tbox_receipt_valid ? 1u : 0u,
                           pickup_award_progress_valid ? 1u : 0u,
                           world_identity_valid ? 1u : 0u,
                           proposal_authorized ? 1u : 0u,
                           (unsigned long long)proposal.entity_id,
                           (unsigned)proposal.observed_revision,
                           (unsigned)proposal.source_parameters,
                           (unsigned)proposal.value,
                           (unsigned)proposal.award_before_stage_keys,
                           (unsigned)proposal.award_after_stage_keys,
                           (unsigned long long)proposal.award_before_sequence,
                           (unsigned long long)proposal.award_after_sequence,
                           have_last_progress ? 1u : 0u,
                           have_last_progress
                               ? (unsigned)g_player_last_progress[slot]
                                     .switch_sample_ready : 0u,
                           have_last_progress
                               ? (const char*)g_player_last_progress[slot]
                                     .switch_stage_name : "--------",
                           have_last_progress && key_slot <
                                   BLUEWAKE_COOP_PROGRESS_STAGES
                               ? (unsigned)g_player_last_progress[slot]
                                     .stage_key_dirty_mask : 0u,
                           have_last_progress && key_slot <
                                   BLUEWAKE_COOP_PROGRESS_STAGES
                               ? (unsigned)g_player_last_progress[slot]
                                     .stage_keys[key_slot] : 0u);
                }
                if (apply_result == BLUEWAKE_COOP_WORLD_APPLIED &&
                    proposal.kind == BLUEWAKE_COOP_WORLD_TBOX_OPEN)
                    tbox_dungeon_item_baseline_record_locked(
                        slot, &committed);
                if (apply_result == BLUEWAKE_COOP_WORLD_APPLIED &&
                    proposal.kind == BLUEWAKE_COOP_WORLD_PICKUP_RESERVED) {
                    rupee_pickup_baseline_record_locked(slot, &proposal);
                    resource_pickup_baseline_record_locked(slot, &proposal);
                    heart_pickup_baseline_record_locked(slot, &proposal);
                }
                if (apply_result == BLUEWAKE_COOP_WORLD_APPLIED &&
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT) {
                    // The award receipt can be accepted before the client's
                    // final PICKUP_CLAIM arrives. Capture its tracked,
                    // award-adjacent item baseline now, so a disconnect in
                    // that window retains the recoverable transaction.
                    if (pending_pickup_for_award_locked(slot, &proposal) ==
                        NULL) {
                        BlueWakeCoopWorldEvent reservation = proposal;
                        reservation.kind =
                            BLUEWAKE_COOP_WORLD_PICKUP_RESERVED;
                        const BlueWakeCoopWorldApplyResult staged =
                            stage_pickup_progress_commit_locked(
                                slot, ready.connection_generation,
                                &reservation);
                        if (staged != BLUEWAKE_COOP_WORLD_APPLIED)
                            printf("Player %u pickup award receipt %016llX committed but its progress transaction could not be staged (result=%u).\n",
                                   (unsigned)slot + 1u,
                                   (unsigned long long)proposal.entity_id,
                                   (unsigned)staged);
                    }
                    pickup_award_progress_apply_locked(
                        slot, ready.connection_generation, &proposal);
                    // Version-77 rupee/resource receipts include a strictly
                    // newer event-time sequence and exact capped before/after
                    // values. When this receipt belongs to the current
                    // connection, that is already the complete reward proof;
                    // finalize the placement now instead of leaving it
                    // reserved until a later periodic save sample.
                    PendingPickupProgressCommit* currency_pending =
                        pending_pickup_for_award_locked(slot, &proposal);
                    const bool exact_currency_receipt =
                        proposal.award_before_sequence != 0u &&
                        proposal.award_after_sequence >
                            proposal.award_before_sequence &&
                        (bluewake_coop_world_rupee_pickup_amount(
                             (uint8_t)proposal.value, NULL) ||
                         bluewake_coop_world_resource_pickup_amount(
                             (uint8_t)proposal.value, NULL, NULL));
                    if (exact_currency_receipt && currency_pending != NULL &&
                        currency_pending->connection_generation ==
                            ready.connection_generation) {
                        BlueWakeCoopWorldEvent claim = proposal;
                        claim.kind = BLUEWAKE_COOP_WORLD_PICKUP_CLAIM;
                        const BlueWakeCoopWorldApplyResult claim_result =
                            bluewake_coop_world_state_commit_pickup_claim(
                                &g_world_state, slot, &claim, &committed);
                        if (claim_result == BLUEWAKE_COOP_WORLD_APPLIED) {
                            memset(currency_pending, 0,
                                   sizeof(*currency_pending));
                        } else {
                            printf("Player %u exact currency pickup receipt validated but its immediate claim transition was rejected (result=%u).\n",
                                   (unsigned)slot + 1u,
                                   (unsigned)claim_result);
                        }
                    }
                }
                if (apply_result == BLUEWAKE_COOP_WORLD_DUPLICATE &&
                    proposal.kind == BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED) {
                    bool refund = false;
                    const BlueWakeCoopWorldApplyResult spend_result =
                        bluewake_coop_world_state_note_door_spend(
                            &g_world_state, slot, &proposal, &refund);
                    if (spend_result == BLUEWAKE_COOP_WORLD_APPLIED) {
                        if (BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(
                                proposal.value) != 0u)
                            grant_door_key_spend_locked(
                                slot, proposal.value, proposal.stage_name);
                        printf("Player %u's key spend authorized for an already unlocked door.\n",
                               (unsigned)slot + 1u);
                    } else if (refund) {
                        if (BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(
                                proposal.value) != 0u)
                            grant_door_key_spend_locked(
                                slot, proposal.value, proposal.stage_name);
                        bluewake_coop_progress_reducer_refund_door_key_spend(
                            &g_progress_reducer, slot,
                            BLUEWAKE_COOP_DOOR_KEY_STAGE(proposal.value),
                            BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(proposal.value));
                    }
                }
                if (apply_result == BLUEWAKE_COOP_WORLD_APPLIED &&
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT) {
                    grant_small_key_reward_locked(
                        slot, proposal.award_stage_slot, proposal.stage_name,
                        proposal.award_before_sequence,
                        proposal.award_before_stage_keys,
                        proposal.award_after_sequence,
                        proposal.award_after_stage_keys);
                    // The accepted receipt is already tied to the simulator-
                    // verified chest and the client's exact post-award save
                    // evidence. Project it now: waiting for a later progress
                    // sample lets an old canonical snapshot overwrite the
                    // newly awarded local key before that sample reaches us.
                    if (proposal.award_stage_slot <
                            BLUEWAKE_COOP_PROGRESS_STAGES &&
                        g_progress_reducer.canonical.ready == 1u) {
                        const uint8_t stage = proposal.award_stage_slot;
                        const uint16_t bit = (uint16_t)(1u << stage);
                        uint8_t* canonical_keys =
                            &g_progress_reducer.canonical.stage_keys[stage];
                        if (*canonical_keys != UINT8_MAX)
                            ++*canonical_keys;
                        g_progress_reducer.last_stage_keys[slot][stage] =
                            proposal.award_after_stage_keys;
                        g_progress_reducer.stage_keys_seen[slot] |= bit;
                        g_progress_reducer.pending_door_key_refunds[slot]
                            [stage] = 0u;
                        clear_small_key_reward_credit_locked(
                            slot, stage);
                        printf("Player %u accepted Small Key receipt projected immediately: stage=%u canonical=%u player=%u.\n",
                               (unsigned)slot + 1u, (unsigned)stage,
                               (unsigned)*canonical_keys,
                               (unsigned)proposal.award_after_stage_keys);
                    }
                    printf("Player %u submitted accepted post-award TBOX Small Key receipt for %.8s room %d.\n",
                           (unsigned)slot + 1u,
                           (const char*)proposal.stage_name,
                           (int)proposal.room);
                }
                if (apply_result == BLUEWAKE_COOP_WORLD_APPLIED &&
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT)
                    printf("Player %u submitted accepted post-award TBOX %s receipt for %.8s room %d.\n",
                           (unsigned)slot + 1u,
                           proposal.value == 0x4Cu ? "Map" :
                           proposal.value == 0x4Du ? "Compass" : "Boss Key",
                           (const char*)proposal.stage_name,
                           (int)proposal.room);
                if (apply_result == BLUEWAKE_COOP_WORLD_APPLIED &&
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT)
                    printf("Player %u submitted accepted post-award TBOX %s receipt for %.8s room %d; waiting for exact max-health proof.\n",
                           (unsigned)slot + 1u,
                           proposal.value == 0x07u
                               ? "Heart Piece"
                               : proposal.value == 0x08u
                                   ? "Heart Container" : "Triple Heart",
                           (const char*)proposal.stage_name,
                           (int)proposal.room);
                if (apply_result == BLUEWAKE_COOP_WORLD_APPLIED &&
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT)
                    printf("Player %u submitted accepted post-award exact TBOX receipt for item %02X in %.8s room %d; waiting for fresh progress proof.\n",
                           (unsigned)slot + 1u, (unsigned)proposal.value,
                           (const char*)proposal.stage_name,
                           (int)proposal.room);
                if (durable_world_update &&
                    apply_result == BLUEWAKE_COOP_WORLD_APPLIED &&
                    g_session_store_path[0] != '\0' &&
                    !server_session_store_flush_runtime_births_locked()) {
                    // Persist the world/progress transition before exposing
                    // its event ACK. A client whose durable outbox retries
                    // after disconnect can safely submit the same event.
                    g_world_state = previous_world_state;
                    g_progress_reducer = previous_progress_reducer;
                    g_key_progress_auth = previous_key_progress_auth;
                    rebuild_key_reward_catchup_pending_locked();
                    apply_result = BLUEWAKE_COOP_WORLD_INVALID;
                    durable_commit_failure = true;
                }
                if (durable_world_update && !durable_commit_failure &&
                    apply_result == BLUEWAKE_COOP_WORLD_APPLIED &&
                    proposal.kind ==
                        BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT)
                    pickup_baselines_note_award_receipt_locked(slot,
                                                               &proposal);
                // Protocol v60 retires queued world events by this per-slot
                // watermark. Advance only after all validation, state updates,
                // and rejection side-effects above have completed. Rejections
                // are terminal too, otherwise one bad proposal wedges FIFO.
                if (!durable_commit_failure && proposal.event_id >
                    g_shared_frame.world_event_acknowledged[slot])
                    g_shared_frame.world_event_acknowledged[slot] =
                        proposal.event_id;
                if (!durable_commit_failure) {
                    g_shared_frame.world_event_result_id[slot] =
                        proposal.event_id;
                    g_shared_frame.world_event_result[slot] =
                        (apply_result == BLUEWAKE_COOP_WORLD_APPLIED ||
                         apply_result == BLUEWAKE_COOP_WORLD_DUPLICATE)
                            ? BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED
                            : BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
                }
        // A TBOX_OPEN claim establishes only the shared chest state. It is
        // not a Small Key receipt: the retail chest reward runs through a
        // later Demo_Item get-demo completion path. Do not authorize key
        // progress until that claimant-bound award evidence is available.
                ReleaseSRWLockExclusive(&g_state_lock);
                if (durable_commit_failure) {
                    snprintf(player_disconnect_reason,
                             sizeof(player_disconnect_reason),
                             "could not durably save shared world/progression update before ACK");
                    break;
                }
                if (apply_result == BLUEWAKE_COOP_WORLD_APPLIED) {
                    if (pickup_finalization)
                        printf("Player %u finalized pickup %llu; waiting for its next ready progress sample.\n",
                               (unsigned)slot + 1u,
                               (unsigned long long)proposal.entity_id);
                    else
                        printf("Player %u changed world object %llu to revision %u.\n",
                               (unsigned)slot + 1u,
                               (unsigned long long)committed.entity_id,
                               (unsigned)committed.observed_revision);
                } else if (apply_result == BLUEWAKE_COOP_WORLD_DUPLICATE &&
                         pickup_finalization)
                    printf("Player %u replayed an already-pending or committed pickup finalization.\n",
                           (unsigned)slot + 1u);
                else if (apply_result == BLUEWAKE_COOP_WORLD_CONFLICT)
                    printf("Player %u submitted a stale world-object revision.\n",
                           (unsigned)slot + 1u);
                else if (apply_result == BLUEWAKE_COOP_WORLD_FULL)
                    printf("World-state object capacity reached; proposal rejected.\n");
                else if (apply_result == BLUEWAKE_COOP_WORLD_INVALID &&
                         proposal_authorized)
                    printf("Player %u submitted invalid world event %llu; rejected and acknowledged: kind=%u entity=%016llX stage=%.8s room=%d value=%08X revision=%u source=%08X owner=%u actor=%u identity=%u pickup=%u.\n",
                           (unsigned)slot + 1u,
                           (unsigned long long)proposal.event_id,
                           (unsigned)proposal.kind,
                           (unsigned long long)proposal.entity_id,
                           (const char*)proposal.stage_name,
                           (int)proposal.room,
                           (unsigned)proposal.value,
                           (unsigned)proposal.observed_revision,
                           (unsigned)proposal.source_parameters,
                           in_owner_scope ? 1u : 0u,
                           world_actor_valid ? 1u : 0u,
                           world_identity_valid ? 1u : 0u,
                           pickup_award_progress_valid ? 1u : 0u);
                else if (!in_owner_scope)
                    printf("Player %u proposed an object outside their active stage/room; proposal rejected.\n",
                           (unsigned)slot + 1u);
                else if (!world_actor_valid)
                    printf("Player %u proposed a world claim not present in the authoritative simulator state; proposal rejected.\n",
                           (unsigned)slot + 1u);
                else if (!door_claim_shape_valid)
                    printf("Player %u proposed invalid keyed-door type=%u spend=%u stage=%u; rejected.\n",
                           (unsigned)slot + 1u, (unsigned)door_type,
                           (unsigned)BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(
                               proposal.value),
                           (unsigned)BLUEWAKE_COOP_DOOR_KEY_STAGE(
                               proposal.value));
                else if (!boss_key_owned)
                    printf("Player %u boss-door claim lacks canonical boss key: stage=%.8s requested-slot=%u canonical-item=0x%02X mappings=%u.\n",
                           (unsigned)slot + 1u,
                           (const char*)proposal.stage_name,
                           (unsigned)BLUEWAKE_COOP_DOOR_KEY_STAGE(
                               proposal.value),
                           (unsigned)g_progress_reducer.canonical.or_bytes[
                               BLUEWAKE_COOP_PROGRESS_STAGE_FLAGS_OFFSET +
                               (uint32_t)BLUEWAKE_COOP_DOOR_KEY_STAGE(
                                   proposal.value) * 33u + 32u],
                           (unsigned)g_progress_reducer.switch_stage_count);
                else if (!world_tbox_identity_valid(&proposal))
                    printf("Player %u proposed a chest identity inconsistent with its stage/room parameters; proposal rejected.\n",
                           (unsigned)slot + 1u);
                continue;
            }
            BlueWakeCoopPlayerActorPoll actor_poll = {0};
            if (bluewake_coop_decode_player_actor_poll(
                    packet, size, &actor_poll)) {
                if (actor_poll.sequence != next_actor_sequence) {
                    printf("Player %u sent an invalid actor poll sequence: "
                           "expected=%llu received=%llu.\n",
                           (unsigned)slot + 1u,
                           (unsigned long long)next_actor_sequence,
                           (unsigned long long)actor_poll.sequence);
                    break;
                }
                if (next_actor_sequence == UINT64_MAX) {
                    printf("Player %u actor poll sequence exhausted.\n",
                           (unsigned)slot + 1u);
                    break;
                }
                ++next_actor_sequence;
                AcquireSRWLockExclusive(&g_state_lock);
                if (g_simulators[slot] != INVALID_SOCKET) {
                    // Keep the simulator as the sole ordinary actor-cache
                    // publisher for this shard, but accept the rendered
                    // player's separately authenticated carry/release report.
                    // This preserves native grab timing without allowing a
                    // second full actor stream to replace simulator state.
                    const uint16_t carried_reports =
                        reconcile_simulator_shard_player_carries_locked(
                            &actor_poll, slot,
                            ready.connection_generation);
                    if (carried_reports != 0u) {
                        uint64_t report_count =
                            ++g_player_carry_relay_report_counts[slot];
                        if (report_count <= 4u || report_count % 120u == 0u)
                            server_log_message(stdout,
                                "[player-carry-relay] slot=%u poll=%llu "
                                "accepted=%u total=%llu simulator-shard=1\n",
                                (unsigned)slot + 1u,
                                (unsigned long long)actor_poll.sequence,
                                (unsigned)carried_reports,
                                (unsigned long long)report_count);
                    }
                    ReleaseSRWLockExclusive(&g_state_lock);
                    continue;
                }
                if (g_shared_frame.simulator_sequence == UINT64_MAX) {
                    ReleaseSRWLockExclusive(&g_state_lock);
                    printf("Server actor sequence exhausted.\n");
                    break;
                }
                g_player_actor_publisher_mask |= (uint8_t)(1u << slot);
                g_shared_frame.simulator_active = 1u;
                const uint64_t actor_server_sequence =
                    ++g_shared_frame.simulator_sequence;
                reconcile_simulator_actors(
                    actor_poll.actors, actor_poll.actor_count, slot,
                    (uint8_t)(slot + 1u),
                    slot,
                    actor_server_sequence, ready.connection_generation);
                if (refresh_runtime_reward_ledger_locked() &&
                    !server_session_store_flush_runtime_births_locked())
                    printf("Could not immediately persist a newly published runtime reward.\n");
                static unsigned player_door_publish_reports;
                for (uint16_t actor_index = 0u;
                     actor_index < actor_poll.actor_count &&
                         player_door_publish_reports < 32u;
                     ++actor_index) {
                    const BlueWakeCoopActorSnapshot* published =
                        &actor_poll.actors[actor_index];
                    if (!bluewake_coop_door_profile_supported(
                            published->profile_name))
                        continue;
                    bool cached_current = false;
                    for (uint8_t cache_shard = 0u;
                         cache_shard < BLUEWAKE_COOP_SIMULATOR_SHARDS &&
                             !cached_current;
                         ++cache_shard) {
                        const SceneActorCache* cache =
                            &g_scene_actor_caches[cache_shard];
                        for (uint16_t cache_index = 0u;
                             cache_index < cache->actor_count;
                             ++cache_index) {
                            if (cache->actors[cache_index].actor_id ==
                                    published->actor_id &&
                                scene_actor_cache_record_is_current(
                                    cache_shard, cache_index) &&
                                cache->suspended[cache_index] == 0u &&
                                cache->actors[cache_index].active != 0u) {
                                cached_current = true;
                                break;
                            }
                        }
                    }
                    ++player_door_publish_reports;
                    printf("[player-door-publish] slot=%u poll=%llu id=%016llX "
                           "profile=0x%04X stage=%.8s room=%d active=%u "
                           "cached-current=%u\n",
                           (unsigned)slot + 1u,
                           (unsigned long long)actor_poll.sequence,
                           (unsigned long long)published->actor_id,
                           (unsigned)published->profile_name,
                           (const char*)published->stage_name,
                           (int)published->room,
                           (unsigned)published->active,
                           cached_current ? 1u : 0u);
                }
                if (actor_poll.sequence == 0u ||
                    actor_poll.sequence % 300u == 0u)
                    printf("Player %u actor publisher active: poll=%llu "
                           "actors=%u scene=%.8s room=%d.\n",
                           (unsigned)slot + 1u,
                           (unsigned long long)actor_poll.sequence,
                           (unsigned)actor_poll.actor_count,
                           (const char*)g_shared_frame.transforms[slot].stage_name,
                           (int)g_shared_frame.transforms[slot].room);
                for (uint8_t shard = 0u;
                     shard < BLUEWAKE_COOP_SIMULATOR_SHARDS; ++shard)
                    retire_scene_tombstones(shard);
                ReleaseSRWLockExclusive(&g_state_lock);
                continue;
            }
            got_input = bluewake_coop_decode_input(
                packet, size, &sequence, &submitted_slot, &input,
                &transform, &hash, &pose, &progress, &simulator_ack,
                &boat_owner_player);
            if (!got_input || submitted_slot != slot ||
                sequence != next_sequence ||
                (progress.switch_sample_ready != 0u &&
                 memcmp(progress.switch_stage_name, transform.stage_name,
                        BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)) {
                printf("Player %u sent an invalid input frame: decoded=%u submitted_slot=%u expected_sequence=%llu received_sequence=%llu switch_ready=%u switch_stage=%.8s scene=%.8s.\n",
                       (unsigned)slot + 1u, got_input ? 1u : 0u,
                       (unsigned)submitted_slot,
                       (unsigned long long)next_sequence,
                       (unsigned long long)sequence,
                       (unsigned)progress.switch_sample_ready,
                       (const char*)progress.switch_stage_name,
                       (const char*)transform.stage_name);
                snprintf(player_disconnect_reason,
                         sizeof(player_disconnect_reason),
                         "invalid or out-of-sequence player input frame");
                break;
            }
        }
        if (!got_input)
            break;
        const bool gameplay_scene =
            bluewake_coop_transform_has_gameplay_scene(&transform);

        const bool input_changed = !have_reported_input ||
            input.buttons != last_reported_input.buttons ||
            input.stick_x != last_reported_input.stick_x ||
            input.stick_y != last_reported_input.stick_y ||
            input.substick_x != last_reported_input.substick_x ||
            input.substick_y != last_reported_input.substick_y ||
            input.trigger_left != last_reported_input.trigger_left ||
            input.trigger_right != last_reported_input.trigger_right ||
            input.analog_a != last_reported_input.analog_a ||
            input.analog_b != last_reported_input.analog_b;
        const bool input_active = input.buttons != 0u || input.stick_x != 0 ||
            input.stick_y != 0 || input.substick_x != 0 ||
            input.substick_y != 0 || input.trigger_left != 0u ||
            input.trigger_right != 0u || input.analog_a != 0u ||
            input.analog_b != 0u;
        const bool previous_input_active =
            last_reported_input.buttons != 0u ||
            last_reported_input.stick_x != 0 ||
            last_reported_input.stick_y != 0 ||
            last_reported_input.substick_x != 0 ||
            last_reported_input.substick_y != 0 ||
            last_reported_input.trigger_left != 0u ||
            last_reported_input.trigger_right != 0u ||
            last_reported_input.analog_a != 0u ||
            last_reported_input.analog_b != 0u;
        if (input_changed && (input_active || previous_input_active))
            printf("Player %u input changed at snapshot %llu: "
                   "buttons=%04X stick=%d,%d cstick=%d,%d "
                   "stage=%.8s room=%d pos=%08X,%08X,%08X\n",
                   (unsigned)slot + 1u, (unsigned long long)next_sequence,
                   (unsigned)input.buttons, (int)input.stick_x,
                   (int)input.stick_y, (int)input.substick_x,
                   (int)input.substick_y, (const char*)transform.stage_name,
                   (int)transform.room,
                   (unsigned)transform.position_bits[0],
                   (unsigned)transform.position_bits[1],
                   (unsigned)transform.position_bits[2]);
        last_reported_input = input;
        have_reported_input = true;

        BlueWakeCoopFrame snapshot;
        BlueWakeCoopWorldObject scene_world_objects[
            BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS];
        uint16_t scene_world_object_count = 0u;
        AcquireSRWLockExclusive(&g_state_lock);
        bool finalized_pickup = false;
        if (gameplay_scene) {
            rupee_pickup_baselines_refresh_locked(slot, &progress);
            resource_pickup_baselines_refresh_locked(slot, &progress);
        }
        if (gameplay_scene && progress.ready == 1u &&
            !commit_pending_pickup_progress_locked(slot,
                ready.connection_generation, &progress,
                &finalized_pickup)) {
            ReleaseSRWLockExclusive(&g_state_lock);
            printf("Player %u pickup/progress transaction could not be reconciled; disconnecting without releasing its finalized reservation.\n",
                   (unsigned)slot + 1u);
            break;
        }
        const bool door_key_spend_consumed = gameplay_scene &&
            authorize_small_key_progress_locked(slot, &progress);
        for (uint8_t event = 0u; event < input.event_count; ++event)
            if (input.events[event].sequence >
                g_input_event_highest_relayed[slot])
                g_input_event_highest_relayed[slot] =
                    input.events[event].sequence;
        g_shared_frame.players[slot] = input;
        // The authenticated connection determines the rider identity. A
        // nonzero claim is accepted only for a connected owner with a live,
        // nearby ship in the rider's current stage. Zero is an explicit
        // dismount report from the native Link state on this PC.
        if (boat_owner_player == 0u) {
            // A sequenced owner-zero input is an explicit dismount from this
            // authenticated player's rendered Link, not a missing sample.
            // Clear client precedence as well: only a validated active client
            // boat claim should suppress the simulator's later owner report.
            g_player_boat_claim_from_client[slot] = false;
            set_player_boat_owner_locked(slot, 0u, "client-zero");
        } else if (boat_owner_player != BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED) {
            const uint8_t owner_slot = (uint8_t)(boat_owner_player - 1u);
            uint8_t owner_cache_shard = UINT8_MAX;
            const SceneActorCache* owner_cache =
                scene_cache_for_ship_owner(owner_slot, &owner_cache_shard);
            const bool rider_at_sea =
                bluewake_coop_transform_is_at_sea(&transform);
            const bool owner_connected = rider_at_sea &&
                owner_slot < BLUEWAKE_COOP_PLAYERS &&
                (g_shared_frame.connected_player_mask &
                 (uint8_t)(1u << owner_slot)) != 0u &&
                owner_cache != NULL &&
                scene_cache_has_owned_ship_in_room(owner_cache,
                    owner_cache_shard,
                    boat_owner_player, &transform);
            if (owner_connected) {
                // Only a claim validated against a live authoritative boat
                // can take precedence over this player's simulator shard.
                g_player_boat_claim_from_client[slot] = true;
                set_player_boat_owner_locked(slot, boat_owner_player,
                                             "client-claim");
            } else {
                static unsigned rejected_client_boat_claims;
                if (rejected_client_boat_claims++ < 16u)
                    printf("Player %u client boat claim %u rejected: no nearby owner boat in %.8s room %d.\n",
                           (unsigned)slot + 1u,
                           (unsigned)boat_owner_player,
                           (const char*)transform.stage_name,
                           (int)transform.room);
            }
        }
        g_shared_frame.game_info_hashes[slot] = hash;
        // A transition can temporarily publish an inactive player transform
        // while the client still has its previous scene's Link rig cached.
        // Do not relay that stale avatar pose into shared state; the next
        // active frame will publish a fresh pose with its destination scene.
        bluewake_coop_player_pose_clear_if_inactive(&pose, &transform);
        g_shared_frame.poses[slot] = pose;
        // The title/name scene reports a valid but temporary zeroed save.
        // Name is a temporary zeroed save view. Ignore it even after the
        // canonical state is ready, or it can debit shared rupees; for a late
        // joiner, accepting it first can also make the loaded save look like
        // newly acquired progress. The first gameplay scene seeds that
        // player's reducer baseline and subsequent gameplay snapshots merge.
        if (gameplay_scene) {
            BlueWakeCoopProgress merge_progress = progress;
            if (player_has_bomb_reservation_locked(slot))
                merge_progress.resource_dirty_mask &= (uint8_t)~0x02u;
            if (player_has_beedle_reservation_locked(slot))
                merge_progress.rupees_dirty = 0u;
            uint8_t reserved_sale_item = 0xFFu;
            if (player_has_beedle_sale_reservation_locked(
                    slot, &reserved_sale_item))
                bluewake_coop_progress_suppress_reserved_beedle_sale(
                    &g_progress_reducer, slot, reserved_sale_item,
                    &merge_progress);
            bluewake_coop_progress_reducer_merge(&g_progress_reducer, slot,
                                                 &merge_progress);
            const bool injected_key_spend_checkpoint_failure =
                door_key_spend_consumed &&
                InterlockedExchange(
                    &g_test_fail_key_spend_checkpoint_once, 0) != 0;
            if (injected_key_spend_checkpoint_failure)
                printf("Test hook forcing keyed-door checkpoint failure.\n");
            if (door_key_spend_consumed &&
                g_session_store_path[0] != '\0' &&
                (injected_key_spend_checkpoint_failure ||
                 !server_session_store_flush_runtime_births_locked())) {
                // Do not acknowledge a one-use receipt consumption until the
                // canonical key debit and spent-receipt state are durable.
                // In-memory state stays committed and the peer is dropped
                // without a reply. The atomic store still has either the
                // previous pending receipt (safe to replay after restart) or
                // the complete consumed state; it can never contain only one
                // half of the key debit transaction.
                snprintf(player_disconnect_reason,
                         sizeof(player_disconnect_reason),
                         "could not durably checkpoint keyed-door spend");
                ReleaseSRWLockExclusive(&g_state_lock);
                printf("Player %u keyed-door spend checkpoint failed; disconnecting before reply.\n",
                       (unsigned)slot + 1u);
                break;
            }
            const uint16_t held_bombs = bomb_reservation_count_locked();
            if (g_progress_reducer.canonical.resources[1] < held_bombs)
                g_progress_reducer.canonical.resources[1] =
                    held_bombs > UINT8_MAX ? UINT8_MAX : (uint8_t)held_bombs;
        }
        if (gameplay_scene && progress.ready == 1u) {
            g_player_last_progress[slot] = progress;
            g_player_last_progress_seen_mask |= (uint8_t)(1u << slot);
            tbox_dungeon_item_progress_observe_locked(slot, &progress);
            tbox_heart_progress_observe_locked(slot, &progress);
            tbox_exact_progress_observe_locked(slot, &progress);
        }
        // A confirmed pickup becomes a stable world tombstone and may update
        // canonical progression. Do not send this input's resulting snapshot
        // if its transaction could not be checkpointed; the periodic worker
        // alone leaves a crash window in which another player could reclaim
        // the placement.
        if (finalized_pickup && g_session_store_path[0] != '\0' &&
            !server_session_store_flush_runtime_births_locked()) {
            snprintf(player_disconnect_reason,
                     sizeof(player_disconnect_reason),
                     "could not durably save shared pickup/progression update before snapshot");
            ReleaseSRWLockExclusive(&g_state_lock);
            printf("Player %u pickup checkpoint failed; disconnecting before publishing its snapshot.\n",
                   (unsigned)slot + 1u);
            break;
        }
        if (simulator_ack > g_shared_frame.simulator_sequence)
            simulator_ack = g_shared_frame.simulator_sequence;
        if (simulator_ack != 0u &&
            simulator_ack == last_sent_simulator_sequence) {
            if (server_ship_trace_enabled())
                printf("[coop-server-ship] frame-ack slot=%u ack=%llu sent-seq=%llu tombstones=%u scene=%.8s room=%d\n",
                       (unsigned)slot, (unsigned long long)simulator_ack,
                       (unsigned long long)last_sent_simulator_sequence,
                       (unsigned)last_sent_tombstone_count,
                       (const char*)last_sent_scene.stage_name,
                       (int)last_sent_scene.room);
            acknowledge_scene_tombstones(
                slot, &last_sent_scene, simulator_ack,
                last_sent_tombstone_ids, last_sent_tombstone_count);
        }
        forget_tombstone_acknowledgements_outside_scene(slot, &transform);
        bluewake_coop_world_state_release_transient_switches(
            &g_world_state, slot,
            transform.active != 0u ? transform.stage_name : NULL,
            transform.room);
        g_shared_frame.transforms[slot] = transform;
        // An active player marker in a land/indoor scene is authoritative
        // evidence that this player is no longer riding a sea boat. Release
        // immediately even if the client is between ride states and reports
        // BOAT_OWNER_UNREPORTED; otherwise a stale rider/driver assignment
        // can survive until the next simulator poll.
        if (transform.active != 0u &&
            !bluewake_coop_transform_is_at_sea(&transform)) {
            set_player_boat_owner_locked(slot, 0u, "player-marker-off-sea");
            g_player_boat_claim_from_client[slot] = false;
        }
        bluewake_coop_world_state_reclaim_unoccupied_transient_switches(
            &g_world_state, g_shared_frame.connected_player_mask,
            g_shared_frame.transforms);
        if (g_shared_frame.sea_spawn_anchor.active == 0u &&
            transform.active != 0u &&
            memcmp(transform.stage_name, "sea", sizeof("sea")) == 0) {
            g_shared_frame.sea_spawn_anchor = transform;
            printf("Captured immutable sea spawn anchor from player %u.\n",
                   (unsigned)slot + 1u);
        }
        if (simulator_ack > g_player_simulator_ack[slot])
            g_player_simulator_ack[slot] = simulator_ack;
        for (uint8_t shard = 0u; shard < BLUEWAKE_COOP_SIMULATOR_SHARDS;
             ++shard)
            retire_scene_tombstones(shard);
        g_shared_frame.progress = g_progress_reducer.canonical;
        snapshot = g_shared_frame;
        if (!project_world_objects_for_scene_locked(
                &transform, scene_world_objects,
                &scene_world_object_count)) {
            ReleaseSRWLockExclusive(&g_state_lock);
            printf("Player %u scene %.8s room %d world snapshot exceeds authoritative store limit %u; records retained and connection closed.\n",
                   (unsigned)slot + 1u,
                   (const char*)transform.stage_name, (int)transform.room,
                   (unsigned)BLUEWAKE_COOP_WORLD_STORE_MAX_OBJECTS);
            break;
        }
        // Keep a separate 256-actor cache per headless scene simulator, then
        // send only the requesting player's stage/room within the bounded wire
        // frame. Tombstones are scene-scoped as well, so unrelated rooms do not
        // consume this player's actor budget.
        int actor_source_shard = -1;
        uint16_t self_echo_suppressed = 0u;
        append_scene_actors(&snapshot, &transform, slot,
                            &actor_source_shard,
                            &self_echo_suppressed);
        if (transform.active != 0u &&
            (g_player_actor_resume_seed_pending_mask &
             (uint8_t)(1u << slot)) != 0u) {
            (void)append_player_resume_actor_seeds_locked(
                &snapshot, &transform, slot);
            // The first active reconnect frame is the sole identity-seed
            // opportunity. Subsequent frames use the new publisher generation.
            g_player_actor_resume_seed_pending_mask &=
                (uint8_t)~(1u << slot);
        }
        if (server_ship_trace_enabled() &&
            (next_sequence + 1u) % 300u == 0u) {
            unsigned ship_count = 0u;
            printf("[coop-server-ship-projection] player=%u "
                   "stage=%.8s room=%d active=%u connected=0x%02X "
                   "simulators=0x%02X owners=",
                   (unsigned)slot + 1u, (const char*)transform.stage_name,
                   (int)transform.room, (unsigned)transform.active,
                   (unsigned)g_shared_frame.connected_player_mask,
                   (unsigned)g_shared_frame.simulator_active);
            bool first_owner = true;
            for (uint16_t i = 0u; i < snapshot.actor_count; ++i) {
                const BlueWakeCoopActorSnapshot* actor =
                    &snapshot.actors[i];
                if (actor->active == 0u || actor->profile_name !=
                        BLUEWAKE_COOP_SHIP_PROFILE)
                    continue;
                ++ship_count;
                printf("%s%u:%016llX",
                       first_owner ? "" : ",",
                       (unsigned)actor->owner_player,
                       (unsigned long long)actor->actor_id);
                first_owner = false;
            }
            printf(" ships=%u cache(ownerActive/stageMatch)=", ship_count);
            for (uint8_t owner = 0u; owner < BLUEWAKE_COOP_PLAYERS; ++owner) {
                const SceneActorCache* ship_cache =
                    &g_scene_actor_caches[owner];
                unsigned owned = 0u;
                unsigned matching = 0u;
                for (uint16_t i = 0u; i < ship_cache->actor_count; ++i) {
                    const BlueWakeCoopActorSnapshot* actor =
                        &ship_cache->actors[i];
                    if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
                        actor->active != 0u &&
                        actor->owner_player == (uint8_t)(owner + 1u)) {
                        ++owned;
                        if (actor->spawn_room == -1 &&
                            memcmp(actor->stage_name, transform.stage_name,
                                   BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0)
                            ++matching;
                    }
                }
                printf("%s%u:%u/%u", owner == 0u ? "" : ",",
                       (unsigned)owner + 1u, owned, matching);
            }
            printf(" detail=");
            for (uint8_t owner = 0u; owner < BLUEWAKE_COOP_PLAYERS; ++owner) {
                const SceneActorCache* ship_cache =
                    &g_scene_actor_caches[owner];
                printf("%s%u[socket=%u", owner == 0u ? "" : ";",
                       (unsigned)owner + 1u,
                       actor_shard_connected(owner) ? 1u : 0u);
                for (uint16_t i = 0u; i < ship_cache->actor_count; ++i) {
                    const BlueWakeCoopActorSnapshot* actor =
                        &ship_cache->actors[i];
                    if (actor->active == 0u || actor->profile_name !=
                            BLUEWAKE_COOP_SHIP_PROFILE ||
                        actor->owner_player != (uint8_t)(owner + 1u))
                        continue;
                    printf(",id=%016llX:%.8s/r%d/s%d",
                           (unsigned long long)actor->actor_id,
                           (const char*)actor->stage_name,
                           (int)actor->room, (int)actor->spawn_room);
                }
                printf("]");
            }
            printf("\n");
        }
        uint64_t sent_tombstone_ids[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
        uint16_t sent_tombstone_count = 0u;
        for (uint16_t i = 0u; i < snapshot.actor_count; ++i) {
            const BlueWakeCoopActorSnapshot* actor = &snapshot.actors[i];
            if (actor->actor_id != 0u && actor->active == 0u &&
                sent_tombstone_count < BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
                sent_tombstone_ids[sent_tombstone_count++] = actor->actor_id;
        }
        // Switch state is stage-scoped. Return only the canonical switches for
        // the requesting game's current stage; clients can be in different
        // stages without mixing identically numbered room switches.
        bluewake_coop_progress_reducer_select_stage_switches(
            &g_progress_reducer, transform.stage_name, &snapshot.progress);
        ReleaseSRWLockExclusive(&g_state_lock);
        // Sequence numbers belong to each connection, not a shared simulation
        // barrier. A late join starts at zero while other clients keep playing.
        // All object pages share this sequence and the same locked base frame.
        snapshot.frame = sequence;
        snapshot.actor_total_count = snapshot.actor_count;
        snapshot.kamome_target_count = actor_kamome_target_count(
            snapshot.actors, snapshot.actor_count);
        const uint16_t page_count =
            world_object_page_count(scene_world_object_count);
        const uint16_t actor_pages =
            actor_snapshot_page_count(snapshot.actor_count);
        uint8_t reply[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
        BlueWakeCoopFramePageEncoder page_encoder;
        bool sent_all_pages = bluewake_coop_frame_page_encoder_init(
            &page_encoder, &snapshot, scene_world_objects,
            scene_world_object_count);
        if (!sent_all_pages) {
            static unsigned frame_init_failure_reports;
            if (frame_init_failure_reports++ < 8u) {
                printf("Frame init validation state: actor-total=%u actor-max=%u "
                       "world-total=%u world-max=%u world-ptr=%p "
                       "connected=0x%02X.\n",
                       (unsigned)snapshot.actor_count,
                       (unsigned)BLUEWAKE_COOP_ACTOR_MAX_ENTITIES,
                       (unsigned)scene_world_object_count,
                       (unsigned)BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES,
                       (const void*)scene_world_objects,
                       (unsigned)snapshot.connected_player_mask);
                for (uint16_t actor_index = 0u;
                     actor_index < snapshot.actor_count; ++actor_index) {
                    const BlueWakeCoopActorSnapshot* actor =
                        &snapshot.actors[actor_index];
                    if (!bluewake_coop_actor_snapshot_valid(actor))
                        printf("Frame init invalid actor[%u] id=%016llX "
                               "profile=%04X active=%u runtime=%u "
                               "carrier=%u offset=%u cap=%02X prop=%u "
                               "stage=%.8s room=%d revision=%u.\n",
                               (unsigned)actor_index,
                               (unsigned long long)actor->actor_id,
                               (unsigned)actor->profile_name,
                               (unsigned)actor->active,
                               (unsigned)actor->runtime_created,
                               (unsigned)actor->carrier_player,
                               (unsigned)actor->carrier_offset_valid,
                               (unsigned)actor->carry_capability_flags,
                               (unsigned)actor->carry_prop,
                               (const char*)actor->stage_name,
                               (int)actor->room,
                               (unsigned)actor->revision);
                    for (uint16_t prior = 0u; prior < actor_index; ++prior)
                        if (snapshot.actors[prior].actor_id == actor->actor_id) {
                            const BlueWakeCoopActorSnapshot* first =
                                &snapshot.actors[prior];
                            printf("Frame init duplicate id=%016llX indexes=%u,%u "
                                   "first={profile=%04X active=%u runtime=%u "
                                   "owner=%u params=%08X stage=%.8s room=%d "
                                   "spawn-room=%d parent=%016llX ordinal=%u rev=%u} "
                                   "second={profile=%04X active=%u runtime=%u "
                                   "owner=%u params=%08X stage=%.8s room=%d "
                                   "spawn-room=%d parent=%016llX ordinal=%u rev=%u}.\n",
                                   (unsigned long long)actor->actor_id,
                                   (unsigned)prior, (unsigned)actor_index,
                                   (unsigned)first->profile_name,
                                   (unsigned)first->active,
                                   (unsigned)first->runtime_created,
                                   (unsigned)first->owner_player,
                                   (unsigned)first->parameters,
                                   (const char*)first->stage_name,
                                   (int)first->room, (int)first->spawn_room,
                                   (unsigned long long)first->parent_actor_id,
                                   (unsigned)first->runtime_spawn_ordinal,
                                   (unsigned)first->revision,
                                   (unsigned)actor->profile_name,
                                   (unsigned)actor->active,
                                   (unsigned)actor->runtime_created,
                                   (unsigned)actor->owner_player,
                                   (unsigned)actor->parameters,
                                   (const char*)actor->stage_name,
                                   (int)actor->room, (int)actor->spawn_room,
                                   (unsigned long long)actor->parent_actor_id,
                                   (unsigned)actor->runtime_spawn_ordinal,
                                   (unsigned)actor->revision);
                        }
                }
                if (snapshot.actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
                    scene_world_object_count >
                        BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES)
                    printf("Frame init bounds/pointer check failed.\n");
            }
            snprintf(player_disconnect_reason,
                     sizeof(player_disconnect_reason),
                     "could not validate frame actor set seq=%llu actors=%u",
                     (unsigned long long)sequence,
                     (unsigned)snapshot.actor_count);
            printf("Player %u reply encode failed: %s.\n",
                   (unsigned)slot + 1u, player_disconnect_reason);
        }
        for (uint16_t page_index = 0u;
             sent_all_pages && page_index < page_count;
             ++page_index) {
            for (uint16_t actor_page = 0u;
                 sent_all_pages && actor_page < actor_pages;
                 ++actor_page) {
                const size_t reply_size = bluewake_coop_encode_frame_page(
                    reply, sizeof(reply), &page_encoder, page_index,
                    actor_page);
                if (reply_size == 0u) {
                    snprintf(player_disconnect_reason,
                             sizeof(player_disconnect_reason),
                             "frame-page encode failed seq=%llu actors=%u world-page=%u/%u actor-page=%u/%u",
                             (unsigned long long)sequence,
                             (unsigned)snapshot.actor_count,
                             (unsigned)page_index + 1u,
                             (unsigned)page_count,
                             (unsigned)actor_page + 1u,
                             (unsigned)actor_pages);
                    printf("Player %u %s.\n",
                           (unsigned)slot + 1u, player_disconnect_reason);
                    printf("Frame encode state: world-total=%u page-count=%u actor-total=%u kamome-targets=%u birth-grants=%u pig-commands=%u connected=0x%02X simulator-active=%u.\n",
                           (unsigned)scene_world_object_count,
                           (unsigned)page_count,
                           (unsigned)snapshot.actor_count,
                           (unsigned)snapshot.kamome_target_count,
                           (unsigned)snapshot.runtime_birth_grant_count,
                           (unsigned)snapshot.pig_hit_command_count,
                           (unsigned)snapshot.connected_player_mask,
                           (unsigned)snapshot.simulator_active);
                    for (uint16_t actor_index = 0u;
                         actor_index < snapshot.actor_count; ++actor_index) {
                        const BlueWakeCoopActorSnapshot* failed_actor =
                            &snapshot.actors[actor_index];
                        if (!bluewake_coop_actor_snapshot_valid(failed_actor))
                            printf("Invalid actor[%u] id=%016llX profile=%04X active=%u runtime=%u stage=%.8s room=%d spawn-room=%d revision=%u.\n",
                                   (unsigned)actor_index,
                                   (unsigned long long)failed_actor->actor_id,
                                   (unsigned)failed_actor->profile_name,
                                   (unsigned)failed_actor->active,
                                   (unsigned)failed_actor->runtime_created,
                                   (const char*)failed_actor->stage_name,
                                   (int)failed_actor->room,
                                   (int)failed_actor->spawn_room,
                                   (unsigned)failed_actor->revision);
                        for (uint16_t prior = 0u; prior < actor_index; ++prior)
                            if (snapshot.actors[prior].actor_id ==
                                    failed_actor->actor_id)
                                printf("Duplicate actor id=%016llX at indexes %u and %u.\n",
                                       (unsigned long long)failed_actor->actor_id,
                                       (unsigned)prior,
                                       (unsigned)actor_index);
                    }
                    sent_all_pages = false;
                    break;
                }
                size_t sent_bytes = 0u;
                if (!send_all(peer, reply, reply_size, &sent_bytes)) {
                    const int send_error = WSAGetLastError();
                    snprintf(player_disconnect_reason,
                             sizeof(player_disconnect_reason),
                             "frame-page socket send failed seq=%llu world-page=%u/%u actor-page=%u/%u wsa=%d",
                             (unsigned long long)sequence,
                             (unsigned)page_index + 1u,
                             (unsigned)page_count,
                             (unsigned)actor_page + 1u,
                             (unsigned)actor_pages, send_error);
                    printf("Player %u %s.\n",
                           (unsigned)slot + 1u, player_disconnect_reason);
                    sent_all_pages = false;
                    break;
                }
            }
            if (!sent_all_pages)
                break;
        }
        if (sent_all_pages && snapshot.kamome_target_count != 0u) {
            const size_t target_size =
                bluewake_coop_encode_kamome_target_sidecar(
                    reply, sizeof(reply), snapshot.frame, snapshot.actors,
                    snapshot.actor_count);
            if (target_size == 0u) {
                snprintf(player_disconnect_reason,
                         sizeof(player_disconnect_reason),
                         "could not encode kamome target sidecar seq=%llu actors=%u",
                         (unsigned long long)sequence,
                         (unsigned)snapshot.actor_count);
                printf("Player %u sidecar encode failed: %s.\n",
                       (unsigned)slot + 1u, player_disconnect_reason);
                sent_all_pages = false;
            } else {
                size_t sent_bytes = 0u;
                if (!send_all(peer, reply, target_size, &sent_bytes)) {
                    const int send_error = WSAGetLastError();
                    snprintf(player_disconnect_reason,
                             sizeof(player_disconnect_reason),
                             "send sidecar failed seq=%llu wsa=%d",
                             (unsigned long long)sequence, send_error);
                    printf("Player %u sidecar send failed: %s.\n",
                           (unsigned)slot + 1u, player_disconnect_reason);
                    sent_all_pages = false;
                }
            }
        }
        if (!sent_all_pages)
            break;
        last_sent_simulator_sequence = snapshot.simulator_sequence;
        last_sent_scene = transform;
        last_sent_tombstone_count = sent_tombstone_count;
        if (sent_tombstone_count != 0u)
            memcpy(last_sent_tombstone_ids, sent_tombstone_ids,
                   (size_t)sent_tombstone_count *
                       sizeof(last_sent_tombstone_ids[0]));
        ++next_sequence;
        if (next_sequence % 300u == 0u) {
            unsigned ship_count = 0u;
            for (uint16_t i = 0u; i < snapshot.actor_count; ++i)
                if (snapshot.actors[i].active != 0u &&
                    snapshot.actors[i].profile_name ==
                        BLUEWAKE_COOP_SHIP_PROFILE)
                    ++ship_count;
            printf("Player %u: %llu independent snapshots; "
                   "stage=%.8s room=%d active=%u "
                   "pos=%08X,%08X,%08X input=%04X,%d,%d "
                   "actors=%u source-shard=%d source-cache=%u "
                   "echo-suppressed=%u ships=%u.\n",
                   (unsigned)slot + 1u, (unsigned long long)next_sequence,
                   (const char*)transform.stage_name, (int)transform.room,
                   (unsigned)transform.active,
                   (unsigned)transform.position_bits[0],
                   (unsigned)transform.position_bits[1],
                   (unsigned)transform.position_bits[2],
                   (unsigned)input.buttons, (int)input.stick_x,
                   (int)input.stick_y, (unsigned)snapshot.actor_count,
                   actor_source_shard,
                   actor_source_shard >= 0 &&
                           actor_source_shard <
                               BLUEWAKE_COOP_SIMULATOR_SHARDS
                       ? (unsigned)g_scene_actor_caches[
                             (uint8_t)actor_source_shard].actor_count
                       : 0u,
                   (unsigned)self_echo_suppressed, ship_count);
        }
    }

disconnected:
    (void)shutdown(peer, SD_BOTH);
    close_socket(peer);
    AcquireSRWLockExclusive(&g_state_lock);
    release_unfinalized_pickups_locked(slot);
    rupee_pickup_baseline_release_player_locked(slot);
    resource_pickup_baseline_release_player_locked(slot);
    bool released_bomb_reservation = false;
    for (uint16_t i = 0u;
         i < g_key_progress_auth.bomb_transaction_count; ++i) {
        BlueWakeCoopBombTxnRecord* txn =
            &g_key_progress_auth.bomb_transactions[i];
        if (txn->slot == slot && txn->state ==
                BLUEWAKE_COOP_BOMB_TXN_RESERVED) {
            txn->state = BLUEWAKE_COOP_BOMB_TXN_CANCELLED;
            released_bomb_reservation = true;
        }
    }
    if (released_bomb_reservation &&
        !server_session_store_flush_runtime_births_locked())
        g_bomb_txn_persistence_failed = true;
    // Keep an in-flight Beedle reservation across disconnect. The player's
    // durable outbox replays the same operation ID and its finish event after
    // reconnect; cancelling here could lose an already completed retail sale.
    heart_pickup_baseline_release_player_locked(slot);
    bluewake_coop_world_state_release_transient_switches(
        &g_world_state, slot, NULL, 0);
    g_clients[slot] = INVALID_SOCKET;
    // Remove this publisher before carry handoff chooses a replacement scene
    // source; otherwise the departing player's cache can select itself.
    if ((g_player_actor_publisher_mask & (uint8_t)(1u << slot)) != 0u) {
        g_player_actor_publisher_mask &= (uint8_t)~(1u << slot);
        g_shared_frame.simulator_active =
            any_actor_shard_connected() ? 1u : 0u;
    }
    pig_carry_authorities_release_player(slot);
    actor_carry_authorities_release_player(slot);
    g_shared_frame.connected_player_mask &= (uint8_t)~(1u << slot);
    clear_boat_bindings_for_departed_player_locked(slot);
    g_player_boat_claim_from_client[slot] = false;
    memset(&g_shared_frame.players[slot], 0, sizeof(g_shared_frame.players[slot]));
    memset(&g_shared_frame.transforms[slot], 0, sizeof(g_shared_frame.transforms[slot]));
    bluewake_coop_world_state_reclaim_unoccupied_transient_switches(
        &g_world_state, g_shared_frame.connected_player_mask,
        g_shared_frame.transforms);
    memset(&g_shared_frame.poses[slot], 0, sizeof(g_shared_frame.poses[slot]));
    g_shared_frame.game_info_hashes[slot] = 0u;
    g_player_simulator_ack[slot] = 0u;
    g_input_event_highest_relayed[slot] = 0u;
    g_input_event_acknowledged[slot] = 0u;
    g_shared_frame.input_event_acknowledged[slot] = 0u;
    ReleaseSRWLockExclusive(&g_state_lock);
    printf("Player %u disconnected (%s); slot available for joining again.\n",
           (unsigned)slot + 1u, player_disconnect_reason);
    return 0u;
}

static DWORD WINAPI serve_peer_admission(void* argument) {
    PeerAdmission admission = *(PeerAdmission*)argument;
    free(argument);
    const SOCKET peer = admission.socket_value;
    char peer_ip[INET_ADDRSTRLEN] = "unknown";
    if (InetNtopA(AF_INET, &admission.address.sin_addr, peer_ip,
                  sizeof(peer_ip)) == NULL)
        (void)strcpy(peer_ip, "unknown");
    const unsigned peer_port = ntohs(admission.address.sin_port);
    printf("TCP connection from %s:%u.\n", peer_ip, peer_port);

    const BOOL no_delay = TRUE;
    DWORD timeout_ms = kHandshakeTimeoutMs;
    (void)setsockopt(peer, IPPROTO_TCP, TCP_NODELAY,
                     (const char*)&no_delay, sizeof(no_delay));
    (void)setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO,
                     (const char*)&timeout_ms, sizeof(timeout_ms));
    (void)setsockopt(peer, SOL_SOCKET, SO_SNDTIMEO,
                     (const char*)&timeout_ms, sizeof(timeout_ms));

    uint8_t packet[kHandshakeSize];
    size_t packet_size = 0u;
    BlueWakeCoopHello hello = {0};
    BlueWakeCoopRejectReason reason = BLUEWAKE_COOP_REJECT_INVALID_HANDSHAKE;
    const bool received_hello = recv_packet_before_deadline(
        peer, packet, sizeof(packet), &packet_size,
        admission.handshake_deadline);
    const bool decoded_hello = received_hello &&
        bluewake_coop_decode_hello(packet, packet_size, &hello);
    bool valid = decoded_hello;
    if (!received_hello) {
        fprintf(stderr,
                "Handshake receive failed for %s:%u (bytes=%zu).\n",
                peer_ip, peer_port, packet_size);
    } else if (!decoded_hello) {
        fprintf(stderr,
                "Malformed handshake from %s:%u (bytes=%zu "
                "magic=%02X%02X%02X%02X version=%u type=%u length=%u).\n",
                peer_ip, peer_port, packet_size,
                packet[0], packet[1], packet[2], packet[3],
                packet_size > 4u ? (unsigned)packet[4] : 0u,
                packet_size > 5u ? (unsigned)packet[5] : 0u,
                packet_size > 7u
                    ? (unsigned)(((unsigned)packet[6] << 8) | packet[7])
                    : 0u);
    }
    if (valid && !token_matches(hello.session_token, g_session_token)) {
        valid = false;
        reason = BLUEWAKE_COOP_REJECT_SESSION_TOKEN;
    }

    const bool is_simulator = valid &&
        hello.slot == BLUEWAKE_COOP_SIMULATOR_SLOT;
    bool pending_identity_reservation = false;
    bool resume_seed_pending_before_admission = false;
    uint64_t connection_generation = 0u;
    char expected_identity_hex[65] = {0};
    char received_identity_hex[65] = {0};
    if (valid) {
        // Build identity and slot reservation must be checked atomically
        // across concurrent handshakes. No socket I/O occurs while locked.
        AcquireSRWLockExclusive(&g_state_lock);
        if ((g_have_identity || g_pending_identity_reservations != 0u) &&
            memcmp(g_build_id, hello.game_build_id, sizeof(g_build_id)) != 0) {
            valid = false;
            reason = BLUEWAKE_COOP_REJECT_BUILD_MISMATCH;
            for (size_t i = 0; i < sizeof(g_build_id); ++i) {
                (void)snprintf(expected_identity_hex + i * 2u,
                    sizeof(expected_identity_hex) - i * 2u, "%02x",
                    (unsigned)g_build_id[i]);
                (void)snprintf(received_identity_hex + i * 2u,
                    sizeof(received_identity_hex) - i * 2u, "%02x",
                    (unsigned)hello.game_build_id[i]);
            }
        } else if (is_simulator
                       ? g_simulators[hello.simulator_shard] != INVALID_SOCKET
                       : g_clients[hello.slot] != INVALID_SOCKET) {
            valid = false;
            reason = BLUEWAKE_COOP_REJECT_DUPLICATE_SLOT;
        } else if ((is_simulator &&
                    !player_identity_is_zero(hello.player_identity)) ||
                   (!is_simulator &&
                    player_identity_is_zero(hello.player_identity))) {
            valid = false;
            reason = BLUEWAKE_COOP_REJECT_INVALID_HANDSHAKE;
        } else if (!is_simulator &&
                   player_has_pending_key_auth_locked(hello.slot) &&
                   !player_identity_is_zero(
                       g_key_progress_auth.player_identity[hello.slot]) &&
                   memcmp(g_key_progress_auth.player_identity[hello.slot],
                          hello.player_identity,
                          sizeof(hello.player_identity)) != 0) {
            valid = false;
            reason = BLUEWAKE_COOP_REJECT_PLAYER_IDENTITY_MISMATCH;
        } else if (!is_simulator &&
                   g_connection_generation[hello.slot] == UINT64_MAX) {
            valid = false;
            reason = BLUEWAKE_COOP_REJECT_INVALID_HANDSHAKE;
        } else {
            if (!g_have_identity) {
                if (g_pending_identity_reservations == 0u)
                    memcpy(g_build_id, hello.game_build_id, sizeof(g_build_id));
                ++g_pending_identity_reservations;
                pending_identity_reservation = true;
            }
            if (is_simulator)
                g_simulators[hello.simulator_shard] = peer;
            else {
                // If the slot identity changed, no outstanding key award or
                // door spend may cross the ownership boundary. An old store
                // with pending credits but no identity is treated as unsafe
                // and its credits are discarded before binding this player.
                if (memcmp(g_key_progress_auth.player_identity[hello.slot],
                           hello.player_identity,
                           sizeof(hello.player_identity)) != 0)
                    clear_player_key_auth_locked(hello.slot);
                memcpy(g_key_progress_auth.player_identity[hello.slot],
                       hello.player_identity, sizeof(hello.player_identity));
                const uint8_t player_bit = (uint8_t)(1u << hello.slot);
                resume_seed_pending_before_admission =
                    (g_player_actor_resume_seed_pending_mask & player_bit) != 0u;
                connection_generation =
                    ++g_connection_generation[hello.slot];
                bool has_resume_seed = false;
                const SceneActorCache* cache =
                    &g_scene_actor_caches[hello.slot];
                for (uint16_t i = 0u; i < cache->actor_count; ++i) {
                    if (cache->actors[i].active != 0u &&
                        cache->actors[i].actor_id != 0u &&
                        cache->suspended[i] == 0u &&
                        cache->publisher_kind[i] ==
                            kSceneActorPublisherPlayer &&
                        cache->revision_generation[i] <
                            connection_generation) {
                        has_resume_seed = true;
                        break;
                    }
                }
                if (has_resume_seed)
                    g_player_actor_resume_seed_pending_mask |= player_bit;
                else
                    g_player_actor_resume_seed_pending_mask &=
                        (uint8_t)~player_bit;
                g_clients[hello.slot] = peer;
                g_shared_frame.connected_player_mask |=
                    (uint8_t)(1u << hello.slot);
            }
        }
        ReleaseSRWLockExclusive(&g_state_lock);
    }

    if (!valid) {
        uint8_t rejection[BLUEWAKE_COOP_REJECT_PACKET_SIZE];
        const size_t size = bluewake_coop_encode_reject(
            rejection, sizeof(rejection), reason);
        if (reason == BLUEWAKE_COOP_REJECT_BUILD_MISMATCH) {
            fprintf(stderr,
                "Rejected client %s:%u: %s. Session identity SHA-256=%s; "
                "client identity SHA-256=%s.\n", peer_ip, peer_port,
                bluewake_coop_reject_reason_string(reason),
                expected_identity_hex, received_identity_hex);
        } else {
            fprintf(stderr, "Rejected client %s:%u: %s.\n", peer_ip,
                    peer_port, bluewake_coop_reject_reason_string(reason));
        }
        if (size != 0u) (void)send_all(peer, rejection, size, NULL);
        close_socket(peer);
        return 0u;
    }

    PlayerConnection* connection =
        InterlockedExchange(&g_test_fail_connection_allocation_once, 0) != 0
            ? NULL : malloc(sizeof(*connection));
    if (connection == NULL) {
        AcquireSRWLockExclusive(&g_state_lock);
        if (is_simulator) {
            if (g_simulators[hello.simulator_shard] == peer)
                g_simulators[hello.simulator_shard] = INVALID_SOCKET;
        } else if (g_clients[hello.slot] == peer) {
            g_clients[hello.slot] = INVALID_SOCKET;
            g_shared_frame.connected_player_mask &=
                (uint8_t)~(1u << hello.slot);
            if (resume_seed_pending_before_admission)
                g_player_actor_resume_seed_pending_mask |=
                    (uint8_t)(1u << hello.slot);
            else
                g_player_actor_resume_seed_pending_mask &=
                    (uint8_t)~(1u << hello.slot);
            clear_boat_bindings_for_departed_player_locked(hello.slot);
        }
        if (pending_identity_reservation &&
            g_pending_identity_reservations != 0u) {
            --g_pending_identity_reservations;
            if (!g_have_identity && g_pending_identity_reservations == 0u)
                memset(g_build_id, 0, sizeof(g_build_id));
        }
        ReleaseSRWLockExclusive(&g_state_lock);
        close_socket(peer);
        return 0u;
    }
    connection->slot = hello.slot;
    connection->socket_value = peer;
    connection->simulator_shard = hello.simulator_shard;
    connection->connection_generation = connection_generation;
    memcpy(connection->player_identity, hello.player_identity,
           sizeof(connection->player_identity));
    timeout_ms = kFrameTimeoutMs;
    (void)setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO,
                     (const char*)&timeout_ms, sizeof(timeout_ms));
    (void)setsockopt(peer, SOL_SOCKET, SO_SNDTIMEO,
                     (const char*)&timeout_ms, sizeof(timeout_ms));
    HANDLE worker = InterlockedExchange(
        &g_test_fail_connection_thread_once, 0) != 0
        ? NULL
        : CreateThread(NULL, kPeerWorkerStackBytes,
            is_simulator ? serve_simulator : serve_player,
            connection, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (worker == NULL) {
        AcquireSRWLockExclusive(&g_state_lock);
        if (is_simulator) {
            if (g_simulators[hello.simulator_shard] == peer)
                g_simulators[hello.simulator_shard] = INVALID_SOCKET;
        } else if (g_clients[hello.slot] == peer) {
            g_clients[hello.slot] = INVALID_SOCKET;
            g_shared_frame.connected_player_mask &=
                (uint8_t)~(1u << hello.slot);
            if (resume_seed_pending_before_admission)
                g_player_actor_resume_seed_pending_mask |=
                    (uint8_t)(1u << hello.slot);
            else
                g_player_actor_resume_seed_pending_mask &=
                    (uint8_t)~(1u << hello.slot);
            clear_boat_bindings_for_departed_player_locked(hello.slot);
        }
        if (pending_identity_reservation &&
            g_pending_identity_reservations != 0u) {
            --g_pending_identity_reservations;
            if (!g_have_identity && g_pending_identity_reservations == 0u)
                memset(g_build_id, 0, sizeof(g_build_id));
        }
        ReleaseSRWLockExclusive(&g_state_lock);
        free(connection);
        close_socket(peer);
        return 0u;
    }
    AcquireSRWLockExclusive(&g_state_lock);
    if (pending_identity_reservation) {
        g_have_identity = true;
        if (g_pending_identity_reservations != 0u)
            --g_pending_identity_reservations;
    }
    ReleaseSRWLockExclusive(&g_state_lock);
    CloseHandle(worker);
    if (is_simulator)
        printf("Admitted headless simulator shard %u from %s:%u.\n",
               (unsigned)hello.simulator_shard, peer_ip, peer_port);
    else
        printf("Admitted player %u from %s:%u.\n",
               (unsigned)hello.slot + 1u, peer_ip, peer_port);
    return 0u;
}

static DWORD WINAPI serve_peer_admission_bounded(void* argument) {
    (void)serve_peer_admission(argument);
    (void)ReleaseSemaphore(g_admission_slots, 1L, NULL);
    return 0u;
}

int main(int argc, char** argv) {
    g_test_fail_connection_allocation_once =
        getenv("BLUEWAKE_COOP_TEST_FAIL_CONNECTION_ALLOC_ONCE") != NULL;
    g_test_fail_connection_thread_once =
        getenv("BLUEWAKE_COOP_TEST_FAIL_CONNECTION_THREAD_ONCE") != NULL;
    g_test_fail_key_spend_checkpoint_once =
        getenv("BLUEWAKE_COOP_TEST_FAIL_KEY_SPEND_CHECKPOINT_ONCE") != NULL;
    const char* log_path = getenv("BLUEWAKE_COOP_SERVER_LOG");
    if (log_path != NULL && log_path[0] != '\0') {
        g_server_log = _fsopen(log_path, "ab", _SH_DENYNO);
        if (g_server_log == NULL)
            fputs("Could not open the co-op server log file; continuing with console output only.\n",
                  stderr);
        else {
            (void)atexit(server_log_close);
            printf("BlueWake server diagnostics; session tokens are redacted.\n");
        }
    }
    const unsigned port = parse_port(argc, argv);
    if (port == 0) {
        fprintf(stderr, "Usage: BlueWakeServer.exe [port 1-65535]\n");
        return 2;
    }
    WSADATA winsock;
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0) {
        fprintf(stderr, "Could not initialize Windows networking.\n");
        return 1;
    }
    bluewake_coop_world_state_init(&g_world_state);
    bluewake_coop_progress_reducer_init(&g_progress_reducer);
    const BlueWakeCoopRuntimeIdentityLedger empty_runtime_identities = {0};
    (void)bluewake_coop_runtime_birth_authority_init(
        &g_runtime_birth_authority, &empty_runtime_identities);
    if (server_session_store_path(port)) {
        const int store_result = server_session_store_load();
        if (store_result < 0) {
            WSACleanup();
            return 1;
        }
        if (store_result == 0)
            printf("No previous shared-state file found; starting a new session.\n");
    } else {
        printf("Shared-state persistence path unavailable; session is memory-only.\n");
    }

    // A reservation cannot survive the connection that requested it. On a
    // restart, durably mark every restored in-flight operation cancelled
    // before accepting clients, returning its canonical availability.
    bool recovered_bomb_reservation = false;
    for (uint16_t i = 0u;
         i < g_key_progress_auth.bomb_transaction_count; ++i) {
        BlueWakeCoopBombTxnRecord* txn =
            &g_key_progress_auth.bomb_transactions[i];
        if (txn->state == BLUEWAKE_COOP_BOMB_TXN_RESERVED) {
            txn->state = BLUEWAKE_COOP_BOMB_TXN_CANCELLED;
            recovered_bomb_reservation = true;
        }
    }
    if (recovered_bomb_reservation) {
        AcquireSRWLockExclusive(&g_state_lock);
        const bool recovered =
            server_session_store_flush_runtime_births_locked();
        ReleaseSRWLockExclusive(&g_state_lock);
        if (!recovered) {
            fprintf(stderr,
                "Could not durably release interrupted bomb reservations; refusing to start.\n");
            WSACleanup();
            return 1;
        }
    }

    // Restored Beedle reservations remain locked until the owning player's
    // durable outbox replays and finishes the same operation after reconnect.

    static const uint8_t zero_campaign[16] = {0};
    if (memcmp(g_world_state.campaign_id, zero_campaign,
               sizeof(zero_campaign)) == 0 &&
        BCryptGenRandom(NULL, g_world_state.campaign_id,
                        sizeof(g_world_state.campaign_id),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        fprintf(stderr, "Could not create a stable campaign identity.\n");
        WSACleanup();
        return 1;
    }
    if (g_session_store_path[0] != '\0') {
        AcquireSRWLockExclusive(&g_state_lock);
        const bool campaign_saved =
            server_session_store_flush_runtime_births_locked();
        ReleaseSRWLockExclusive(&g_state_lock);
        if (!campaign_saved)
            printf("Campaign identity is not durable; Beedle awards will be rejected until persistence works.\n");
    }

    if (BCryptGenRandom(NULL, g_session_token, sizeof(g_session_token),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        fprintf(stderr, "Could not create a secure session token.\n");
        WSACleanup();
        return 1;
    }

    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) {
        fprintf(stderr, "Could not create the server socket (%d).\n", WSAGetLastError());
        WSACleanup();
        return 1;
    }
    g_admission_slots = CreateSemaphoreW(NULL, kMaximumAdmissionWorkers,
                                         kMaximumAdmissionWorkers, NULL);
    if (g_admission_slots == NULL) {
        fprintf(stderr, "Could not initialize bounded handshake workers (%lu).\n",
                (unsigned long)GetLastError());
        close_socket(listener);
        WSACleanup();
        return 1;
    }
    BOOL reuse = TRUE;
    (void)setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons((u_short)port);
    if (bind(listener, (const struct sockaddr*)&address, sizeof(address)) == SOCKET_ERROR ||
        listen(listener, 8) == SOCKET_ERROR) {
        fprintf(stderr, "Could not listen on TCP port %u (%d).\n", port, WSAGetLastError());
        close_socket(listener);
        CloseHandle(g_admission_slots);
        WSACleanup();
        return 1;
    }
    if (g_session_store_path[0] != '\0') {
        HANDLE store_worker = CreateThread(NULL, 0u,
            server_session_store_worker, NULL, 0u, NULL);
        if (store_worker != NULL)
            CloseHandle(store_worker);
        else
            printf("Could not start shared-state persistence; session is memory-only.\n");
    }

    printf("BlueWake drop-in four-player server\n");
    printf("TCP port: %u\n", port);
    print_server_addresses();
    print_token(g_session_token);
    printf("Join any free player slot (1-4) whenever ready. Keep this window open.\n");
    for (;;) {
        struct sockaddr_in peer_address;
        int peer_address_size = sizeof(peer_address);
        memset(&peer_address, 0, sizeof(peer_address));
        SOCKET peer = accept(listener,
            (struct sockaddr*)&peer_address, &peer_address_size);
        if (peer == INVALID_SOCKET) {
            fprintf(stderr, "Accept failed (%d).\n", WSAGetLastError());
            continue;
        }
        if (WaitForSingleObject(g_admission_slots, 0u) != WAIT_OBJECT_0) {
            // Keep the accept loop available for completed workers and reject
            // excess unauthenticated sockets without creating another thread.
            close_socket(peer);
            continue;
        }
        PeerAdmission* admission = malloc(sizeof(*admission));
        if (admission == NULL) {
            close_socket(peer);
            (void)ReleaseSemaphore(g_admission_slots, 1L, NULL);
            continue;
        }
        admission->socket_value = peer;
        admission->address = peer_address;
        admission->handshake_deadline =
            GetTickCount64() + kHandshakeTimeoutMs;
        HANDLE worker = CreateThread(NULL, 0u, serve_peer_admission_bounded,
                                     admission, 0u, NULL);
        if (worker == NULL) {
            free(admission);
            close_socket(peer);
            (void)ReleaseSemaphore(g_admission_slots, 1L, NULL);
            continue;
        }
        CloseHandle(worker);
    }
}
