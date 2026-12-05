// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_client.h"
#include "coop_client_actor_ids.h"
#include "coop_beedle_outbox.h"
#include "coop_replay_capacity.h"
#include "coop_tbox_outbox.h"

#include <stdatomic.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <direct.h>
#else
#include <limits.h>
#include <sys/stat.h>
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
typedef SOCKET BwSocket;
typedef int BwSockLen;
#define BW_INVALID_SOCKET INVALID_SOCKET
static bool g_winsock_started;
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#if defined(__linux__)
#include <sys/random.h>
#endif
typedef int BwSocket;
typedef socklen_t BwSockLen;
#define BW_INVALID_SOCKET (-1)
#endif

static BwSocket g_socket = BW_INVALID_SOCKET;
static BwSocket g_simulator_socket = BW_INVALID_SOCKET;
static uint8_t g_slot;
static uint64_t g_next_frame;
static uint64_t g_last_host_frame;
static bool g_have_cached_frame;
static BlueWakeCoopFrame g_cached_frame;
static _Atomic(const char*) g_last_error = "connection failed";
static char g_exchange_error[192];
static unsigned g_transport_trace_count;
static uint64_t g_simulator_next_sequence;
static _Atomic bool g_simulator_failed;
static atomic_bool g_simulator_publish_failed;
static _Atomic bool g_simulator_worker_running;
static atomic_bool g_simulator_have_frame;
static BlueWakeCoopFrame g_simulator_frame;
static BlueWakeCoopActorSnapshot
    g_simulator_outgoing_actors[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
static uint16_t g_simulator_outgoing_actor_count;
static uint8_t g_simulator_boat_owner_player;
static uint8_t g_simulator_followed_player_slot =
    BLUEWAKE_COOP_SIMULATOR_SLOT;
static uint64_t g_simulator_input_event_acknowledged[BLUEWAKE_COOP_PLAYERS];
static uint64_t g_simulator_pig_hit_acknowledged[BLUEWAKE_COOP_PLAYERS];
static uint64_t g_simulator_pig_hit_ack_generation[BLUEWAKE_COOP_PLAYERS];
static char g_simulator_publish_error[192];
#if defined(_WIN32)
static bool g_simulator_winsock_started;
#endif


static atomic_flag g_mailbox_lock = ATOMIC_FLAG_INIT;
static atomic_bool g_worker_running;
static atomic_bool g_worker_failed;
static atomic_bool g_reconnect_in_progress;
static bool g_have_outgoing;
static BlueWakeCoopInput g_pending_input;
static BlueWakeCoopTransform g_pending_transform;
static BlueWakeCoopPose g_pending_pose;
static BlueWakeCoopProgress g_pending_progress;
static BlueWakeCoopActorSnapshot
    g_pending_player_actors[BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS];
static uint16_t g_pending_player_actor_count;
static uint64_t g_pending_player_actor_generation;
static uint64_t g_next_player_actor_generation;
static uint64_t g_next_player_actor_wire_sequence;
static bool g_player_actor_poll_pending;
static _Atomic uint8_t g_pending_boat_owner_player;
static uint64_t g_pending_hash;
static uint64_t g_pending_simulator_ack;
static BlueWakeCoopInputEventQueue g_input_event_queue;
static bool g_input_event_queue_initialized;
static bool g_input_event_queue_full;
static bool g_suppress_input_until_neutral;
static BlueWakeCoopWorldEvent g_pending_world_events[
    BLUEWAKE_COOP_CLIENT_REPLAY_EVENT_CAPACITY];
static uint8_t g_pending_world_event_count;
static uint64_t g_next_world_event_id;
enum { CLIENT_WORLD_EVENT_RESULT_HISTORY = 64u };
static uint64_t g_world_event_result_ids[CLIENT_WORLD_EVENT_RESULT_HISTORY];
static uint8_t g_world_event_result_values[CLIENT_WORLD_EVENT_RESULT_HISTORY];
static uint8_t g_world_event_result_next;
static uint64_t g_beedle_trade_result_operations[
    CLIENT_WORLD_EVENT_RESULT_HISTORY];
static uint8_t g_beedle_trade_result_values[
    CLIENT_WORLD_EVENT_RESULT_HISTORY];
static uint8_t g_beedle_trade_result_next;
static BlueWakeCoopBeedleOutbox g_beedle_outbox;
static char g_beedle_outbox_path[1024];
static BlueWakeCoopTboxOutbox g_tbox_outbox;
static char g_tbox_outbox_path[1024];
static _Atomic uint64_t g_connection_generation;
static char g_server_address[256];
static uint16_t g_server_port;
static BlueWakeCoopHello g_client_hello;
static bool g_client_hello_valid;
static BlueWakeCoopFrame g_network_frame;
#if defined(_WIN32)
static HANDLE g_network_thread;
static HANDLE g_simulator_thread;
#else
static pthread_t g_network_thread;
static bool g_network_thread_started;
static pthread_t g_simulator_thread;
static bool g_simulator_thread_started;
#endif

static bool send_all(BwSocket socket_value, const uint8_t* data, size_t size);
static bool recv_packet(BwSocket socket_value, uint8_t* packet,
                        size_t capacity, size_t* received_size);
static bool recv_packet_diagnostic(BwSocket socket_value, uint8_t* packet,
                                   size_t capacity, size_t* received_size,
                                   const char** failure_reason);
static bool recv_complete_frame(BwSocket socket_value, uint64_t expected_frame,
                               BlueWakeCoopFrame* frame_out,
                               const char** failure_reason);
static char g_simulator_poll_error[192];

static bool client_identity_nonzero(const uint8_t identity[16]) {
    uint8_t combined = 0u;
    for (size_t i = 0u; i < 16u; ++i)
        combined |= identity[i];
    return combined != 0u;
}

static bool client_identity_random(uint8_t identity[16]) {
#if defined(_WIN32)
    typedef NTSTATUS (WINAPI *BlueWakeBCryptGenRandom)(
        BCRYPT_ALG_HANDLE, PUCHAR, ULONG, ULONG);
    HMODULE bcrypt = LoadLibraryA("bcrypt.dll");
    if (bcrypt == NULL) return false;
    BlueWakeBCryptGenRandom generate = (BlueWakeBCryptGenRandom)
        (void*)GetProcAddress(bcrypt, "BCryptGenRandom");
    const bool ok = generate != NULL &&
        generate(NULL, identity, 16u, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
    FreeLibrary(bcrypt);
    return ok;
#elif defined(__linux__)
    size_t offset = 0u;
    while (offset < 16u) {
        const ssize_t count = getrandom(identity + offset, 16u - offset, 0);
        if (count < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (count == 0) return false;
        offset += (size_t)count;
    }
    return true;
#else
    // Do not silently fall back to a weak PRNG on unsupported platforms.
    (void)identity;
    return false;
#endif
}

static bool client_identity_read(const char* path, uint8_t identity[16]) {
#if defined(_WIN32)
    HANDLE file = CreateFileA(path, GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    DWORD received = 0u;
    const bool ok = GetFileSizeEx(file, &size) && size.QuadPart == 16 &&
        ReadFile(file, identity, 16u, &received, NULL) && received == 16u;
    CloseHandle(file);
#else
    const int file = open(path, O_RDONLY);
    if (file < 0) return false;
    struct stat info;
    size_t offset = 0u;
    bool ok = fstat(file, &info) == 0 && info.st_size == 16;
    while (ok && offset < 16u) {
        const ssize_t received = read(file, identity + offset, 16u - offset);
        if (received < 0 && errno == EINTR) continue;
        if (received <= 0) { ok = false; break; }
        offset += (size_t)received;
    }
    close(file);
#endif
    return ok && client_identity_nonzero(identity);
}

static bool client_identity_directory(char* directory, size_t capacity) {
    const char* override = getenv("BLUEWAKE_COOP_IDENTITY_DIR");
    if (override != NULL && override[0] != '\0') {
        const size_t length = strlen(override);
        if (length >= capacity) return false;
        memcpy(directory, override, length + 1u);
#if defined(_WIN32)
        if (!CreateDirectoryA(directory, NULL) &&
            GetLastError() != ERROR_ALREADY_EXISTS) return false;
        const DWORD attributes = GetFileAttributesA(directory);
        if (attributes == INVALID_FILE_ATTRIBUTES ||
            (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0u) return false;
#else
        if (mkdir(directory, 0700) != 0 && errno != EEXIST) return false;
        struct stat info;
        if (stat(directory, &info) != 0 || !S_ISDIR(info.st_mode)) return false;
#endif
        return true;
    }
#if defined(_WIN32)
    char appdata[MAX_PATH];
    const DWORD length = GetEnvironmentVariableA(
        "APPDATA", appdata, (DWORD)sizeof(appdata));
    const int directory_length = snprintf(
        directory, capacity, "%s\\BlueWake\\Coop", appdata);
    if (length == 0u || length >= sizeof(appdata) || directory_length < 0 ||
        (size_t)directory_length >= capacity) return false;
    char parent[MAX_PATH];
    if (snprintf(parent, sizeof(parent), "%s\\BlueWake", appdata) < 0 ||
        (!CreateDirectoryA(parent, NULL) &&
         GetLastError() != ERROR_ALREADY_EXISTS) ||
        (!CreateDirectoryA(directory, NULL) &&
         GetLastError() != ERROR_ALREADY_EXISTS)) return false;
    return true;
#else
    const char* home = getenv("HOME");
    if (home == NULL || home[0] == '\0') return false;
    const int directory_length = snprintf(directory, capacity,
                                          "%s/.bluewake/coop", home);
    if (directory_length < 0 || (size_t)directory_length >= capacity)
        return false;
    char parent[PATH_MAX];
    const int parent_length = snprintf(parent, sizeof(parent),
                                       "%s/.bluewake", home);
    if (parent_length < 0 || (size_t)parent_length >= sizeof(parent) ||
        (mkdir(parent, 0700) != 0 && errno != EEXIST) ||
        (mkdir(directory, 0700) != 0 && errno != EEXIST)) return false;
    struct stat info;
    return stat(directory, &info) == 0 && S_ISDIR(info.st_mode);
#endif
}

bool bluewake_coop_client_load_or_create_identity(
    uint8_t slot, uint8_t identity_out[16]) {
    if (slot >= BLUEWAKE_COOP_PLAYERS || identity_out == NULL) return false;
#if defined(_WIN32)
    char directory[MAX_PATH], path[MAX_PATH], temporary[MAX_PATH];
#else
    char directory[PATH_MAX], path[PATH_MAX], temporary[PATH_MAX];
#endif
    if (!client_identity_directory(directory, sizeof(directory))) return false;
    const int path_length = snprintf(path, sizeof(path),
#if defined(_WIN32)
        "%s\\player-%u.identity", directory, (unsigned)slot + 1u);
#else
        "%s/player-%u.identity", directory, (unsigned)slot + 1u);
#endif
    if (path_length < 0 || (size_t)path_length >= sizeof(path)) return false;

    uint8_t existing[16];
    if (client_identity_read(path, existing)) {
        memcpy(identity_out, existing, sizeof(existing));
        return true;
    }
    // A present malformed file is an error, never an invitation to replace
    // an identity that might already be referenced by a future handshake.
#if defined(_WIN32)
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return false;
#else
    if (access(path, F_OK) == 0 || errno != ENOENT) return false;
#endif

    uint8_t candidate[16];
    if (!client_identity_random(candidate) ||
        !client_identity_nonzero(candidate)) return false;
#if defined(_WIN32)
    static volatile LONG windows_temp_sequence;
#else
    static volatile uint32_t portable_temp_sequence;
#endif
    bool published = false;
    for (unsigned attempt = 0u; attempt < 32u; ++attempt) {
#if defined(_WIN32)
        const LONG sequence = InterlockedIncrement(&windows_temp_sequence);
        if (snprintf(temporary, sizeof(temporary),
                "%s\\player-%u.identity.%lu.%ld.tmp", directory,
                (unsigned)slot + 1u, (unsigned long)GetCurrentProcessId(),
                (long)sequence) < 0 || strlen(temporary) >= sizeof(temporary))
            return false;
        HANDLE file = CreateFileA(temporary, GENERIC_WRITE, 0, NULL,
            CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS ||
                GetLastError() == ERROR_ALREADY_EXISTS) continue;
            return false;
        }
        DWORD written = 0u;
        bool ok = WriteFile(file, candidate, 16u, &written, NULL) &&
            written == 16u && FlushFileBuffers(file);
        CloseHandle(file);
        if (ok && MoveFileExA(temporary, path, MOVEFILE_WRITE_THROUGH))
            published = true;
        else
            DeleteFileA(temporary);
        break;
#else
        const uint32_t sequence = __atomic_add_fetch(
            &portable_temp_sequence, 1u, __ATOMIC_RELAXED);
        if (snprintf(temporary, sizeof(temporary),
                "%s/player-%u.identity.%ld.%u.tmp", directory,
                (unsigned)slot + 1u, (long)getpid(), (unsigned)sequence) < 0 ||
            strlen(temporary) >= sizeof(temporary)) return false;
        const int file = open(temporary, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (file < 0) {
            if (errno == EEXIST) continue;
            return false;
        }
        size_t offset = 0u;
        bool ok = true;
        while (offset < 16u) {
            const ssize_t written = write(file, candidate + offset,
                                          16u - offset);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) { ok = false; break; }
            offset += (size_t)written;
        }
        if (ok) ok = fsync(file) == 0;
        close(file);
        int publish_error = 0;
        if (ok && link(temporary, path) == 0) published = true;
        else publish_error = errno;
        unlink(temporary);
        if (!published && publish_error != EEXIST) return false;
        break;
#endif
    }
    if (published) {
        memcpy(identity_out, candidate, sizeof(candidate));
        return true;
    }
    // Another launcher won the atomic publish. Its complete file is now the
    // stable identity for this slot; malformed contents still fail closed.
    if (!client_identity_read(path, existing)) return false;
    memcpy(identity_out, existing, sizeof(existing));
    return true;
}

static bool client_beedle_outbox_open(uint8_t slot,
                                      const uint8_t campaign_id[16]) {
    static const char hex[] = "0123456789abcdef";
    char campaign_hex[33];
    for (unsigned i = 0u; i < 16u; ++i) {
        campaign_hex[i * 2u] = hex[campaign_id[i] >> 4u];
        campaign_hex[i * 2u + 1u] = hex[campaign_id[i] & 0x0Fu];
    }
    campaign_hex[32] = '\0';
    const char* override_path = getenv("BLUEWAKE_COOP_BEEDLE_OUTBOX_FILE");
    if (override_path != NULL && override_path[0] != '\0') {
        if (strlen(override_path) >= sizeof(g_beedle_outbox_path)) return false;
        strcpy(g_beedle_outbox_path, override_path);
    } else {
#if defined(_WIN32)
        char appdata[MAX_PATH];
        const DWORD n = GetEnvironmentVariableA("APPDATA", appdata,
                                                 (DWORD)sizeof(appdata));
        if (n == 0u || n >= sizeof(appdata)) return false;
        char parent[MAX_PATH], directory[MAX_PATH];
        if (snprintf(parent, sizeof(parent), "%s\\BlueWake", appdata) < 0 ||
            snprintf(directory, sizeof(directory), "%s\\BlueWake\\Coop",
                     appdata) < 0 ||
            snprintf(g_beedle_outbox_path, sizeof(g_beedle_outbox_path),
                     "%s\\player-%u-beedle-%s.bin", directory,
                     (unsigned)slot + 1u, campaign_hex) < 0) return false;
        if (!CreateDirectoryA(parent, NULL) &&
            GetLastError() != ERROR_ALREADY_EXISTS) return false;
        if (!CreateDirectoryA(directory, NULL) &&
            GetLastError() != ERROR_ALREADY_EXISTS) return false;
#else
        const char* home = getenv("HOME");
        if (home == NULL || home[0] == '\0' ||
            snprintf(g_beedle_outbox_path, sizeof(g_beedle_outbox_path),
                     "%s/.bluewake/coop/player-%u-beedle-%s.bin",
                     home, (unsigned)slot + 1u, campaign_hex) < 0) return false;
        char directory[1024];
        if (snprintf(directory, sizeof(directory), "%s/.bluewake", home) < 0 ||
            (mkdir(directory, 0700) != 0 && errno != EEXIST)) return false;
        if (snprintf(directory, sizeof(directory), "%s/.bluewake/coop", home) < 0 ||
            (mkdir(directory, 0700) != 0 && errno != EEXIST)) return false;
#endif
    }
    return bluewake_coop_beedle_outbox_load(g_beedle_outbox_path, campaign_id,
                                             &g_beedle_outbox);
}

static bool client_beedle_outbox_persist(
    const BlueWakeCoopBeedleOutbox* candidate) {
    return g_beedle_outbox_path[0] != '\0' &&
        bluewake_coop_beedle_outbox_save(g_beedle_outbox_path, candidate);
}

static bool client_tbox_outbox_open(uint8_t slot,
                                    const uint8_t campaign_id[16]) {
    static const char hex[] = "0123456789abcdef";
    char campaign_hex[33];
    for (unsigned i = 0u; i < 16u; ++i) {
        campaign_hex[i * 2u] = hex[campaign_id[i] >> 4u];
        campaign_hex[i * 2u + 1u] = hex[campaign_id[i] & 0x0Fu];
    }
    campaign_hex[32] = '\0';
    const char* override_path = getenv("BLUEWAKE_COOP_TBOX_OUTBOX_FILE");
    if (override_path != NULL && override_path[0] != '\0') {
        if (strlen(override_path) >= sizeof(g_tbox_outbox_path)) return false;
        strcpy(g_tbox_outbox_path, override_path);
    } else {
#if defined(_WIN32)
        char appdata[MAX_PATH];
        const DWORD n = GetEnvironmentVariableA("APPDATA", appdata,
                                                 (DWORD)sizeof(appdata));
        if (n == 0u || n >= sizeof(appdata)) return false;
        char directory[MAX_PATH];
        if (snprintf(directory, sizeof(directory), "%s\\BlueWake\\Coop",
                     appdata) < 0 ||
            snprintf(g_tbox_outbox_path, sizeof(g_tbox_outbox_path),
                     "%s\\player-%u-tbox-%s.bin", directory,
                     (unsigned)slot + 1u, campaign_hex) < 0) return false;
        char parent[MAX_PATH];
        if (snprintf(parent, sizeof(parent), "%s\\BlueWake", appdata) < 0)
            return false;
        if (!CreateDirectoryA(parent, NULL) &&
            GetLastError() != ERROR_ALREADY_EXISTS) return false;
        if (!CreateDirectoryA(directory, NULL) &&
            GetLastError() != ERROR_ALREADY_EXISTS) return false;
#else
        const char* home = getenv("HOME");
        if (home == NULL || home[0] == '\0' ||
            snprintf(g_tbox_outbox_path, sizeof(g_tbox_outbox_path),
                     "%s/.bluewake/coop/player-%u-tbox-%s.bin",
                     home, (unsigned)slot + 1u, campaign_hex) < 0) return false;
        char directory[1024];
        if (snprintf(directory, sizeof(directory), "%s/.bluewake", home) < 0 ||
            (mkdir(directory, 0700) != 0 && errno != EEXIST)) return false;
        if (snprintf(directory, sizeof(directory), "%s/.bluewake/coop", home) < 0 ||
            (mkdir(directory, 0700) != 0 && errno != EEXIST)) return false;
#endif
    }
    return bluewake_coop_tbox_outbox_load(g_tbox_outbox_path, campaign_id,
                                           &g_tbox_outbox);
}

static bool client_tbox_outbox_persist(
    const BlueWakeCoopTboxOutbox* candidate) {
    return g_tbox_outbox_path[0] != '\0' &&
        bluewake_coop_tbox_outbox_save(g_tbox_outbox_path, candidate);
}

static bool client_queue_tbox_replay_locked(void) {
    for (uint8_t i = 0u; i < g_tbox_outbox.count; ++i) {
        if (g_pending_world_event_count >=
                sizeof(g_pending_world_events) /
                    sizeof(g_pending_world_events[0]) ||
            g_next_world_event_id == 0u || g_next_world_event_id == UINT64_MAX)
            return false;
        BlueWakeCoopWorldEvent event = g_tbox_outbox.events[i];
        event.event_id = g_next_world_event_id;
        event.origin_slot = g_slot;
        uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
        if (bluewake_coop_encode_world_event(validation, sizeof(validation),
                                             &event) == 0u)
            return false;
        g_pending_world_events[g_pending_world_event_count++] = event;
        ++g_next_world_event_id;
    }
    return true;
}

static bool client_world_event_result_locked(uint64_t event_id,
                                             uint8_t* result_out) {
    if (event_id == 0u || result_out == NULL)
        return false;
    for (uint8_t i = 0u; i < CLIENT_WORLD_EVENT_RESULT_HISTORY; ++i) {
        if (g_world_event_result_ids[i] != event_id)
            continue;
        *result_out = g_world_event_result_values[i];
        return true;
    }
    return false;
}

static bool client_world_event_is_durable_reward_receipt(uint8_t kind) {
    return kind == BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT ||
        kind == BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT ||
        kind == BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT ||
        kind == BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT ||
        kind == BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
}

static bool client_queue_beedle_replay_locked(void) {
    for (uint8_t i = 0u; i < g_beedle_outbox.count; ++i) {
        if (g_pending_world_event_count >=
            sizeof(g_pending_world_events) / sizeof(g_pending_world_events[0]) ||
            g_next_world_event_id == 0u || g_next_world_event_id == UINT64_MAX)
            return false;
        const BlueWakeCoopBeedleOperation* operation =
            &g_beedle_outbox.operations[i];
        BlueWakeCoopWorldEvent event = {0};
        event.event_id = g_next_world_event_id;
        event.entity_id = operation->operation_id;
        event.origin_slot = g_slot;
        memcpy(event.stage_name, "Beedle", 6u);
        if (operation->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_POINT_AWARD) {
            if (g_pending_world_event_count >=
                    sizeof(g_pending_world_events) /
                        sizeof(g_pending_world_events[0]) ||
                g_next_world_event_id == 0u ||
                g_next_world_event_id == UINT64_MAX)
                return false;
            event.kind = BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD;
            event.value = operation->delta;
            uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
            if (bluewake_coop_encode_world_event(validation,
                    sizeof(validation), &event) == 0u)
                return false;
            g_pending_world_events[g_pending_world_event_count++] = event;
            ++g_next_world_event_id;
        } else {
            const bool commit = operation->trade_phase ==
                BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_COMMIT_REQUESTED;
            const bool cancel = operation->trade_phase ==
                BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED;
            const bool replay_finish = commit || cancel;
            if (g_pending_world_event_count + (replay_finish ? 2u : 1u) >
                    sizeof(g_pending_world_events) /
                        sizeof(g_pending_world_events[0]) ||
                g_next_world_event_id == 0u ||
                g_next_world_event_id >= (replay_finish
                    ? UINT64_MAX - 1u : UINT64_MAX))
                return false;
            event.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE;
            event.value = BLUEWAKE_COOP_BEEDLE_TRADE_VALUE_WITH_UNIT_PRICE(
                operation->item_id, operation->quantity,
                operation->unit_price);
            event.source_parameters = BLUEWAKE_COOP_BEEDLE_TRADE_SOURCE(
                operation->message_id, operation->price);
            event.award_before_rupees =
                (uint16_t)operation->pre_transaction_rupees;
            const bool sale = operation->kind ==
                BLUEWAKE_COOP_BEEDLE_OPERATION_SELL;
            const uint32_t after = sale
                ? operation->pre_transaction_rupees + operation->price
                : operation->pre_transaction_rupees >= operation->price
                    ? operation->pre_transaction_rupees - operation->price
                    : UINT32_MAX;
            if (after > 5000u)
                return false;
            uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
            if (bluewake_coop_encode_world_event(validation,
                    sizeof(validation), &event) == 0u)
                return false;
            g_pending_world_events[g_pending_world_event_count++] = event;
            ++g_next_world_event_id;
            if (replay_finish) {
                BlueWakeCoopWorldEvent finish = {0};
                finish.event_id = g_next_world_event_id;
                finish.entity_id = operation->operation_id;
                finish.origin_slot = g_slot;
                finish.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH;
                memcpy(finish.stage_name, "Beedle", 6u);
                finish.value = commit ? 1u : 0u;
                finish.award_before_rupees =
                    (uint16_t)operation->pre_transaction_rupees;
                finish.award_after_rupees = commit
                    ? (uint16_t)after : 0u;
                if (bluewake_coop_encode_world_event(validation,
                        sizeof(validation), &finish) == 0u)
                    return false;
                g_pending_world_events[g_pending_world_event_count++] = finish;
                ++g_next_world_event_id;
            }
        }
    }
    return true;
}

static void client_ack_world_events_locked(uint64_t acknowledged) {
    BlueWakeCoopBeedleOutbox candidate = g_beedle_outbox;
    BlueWakeCoopTboxOutbox tbox_candidate = g_tbox_outbox;
    uint64_t point_operation = 0u;
    const uint64_t terminal_event_id =
        g_network_frame.world_event_result_id[g_slot];
    const uint8_t terminal_result =
        g_network_frame.world_event_result[g_slot];
    const bool have_terminal_result = terminal_result ==
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED ||
        terminal_result == BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
    bool outbox_changed = false;
    bool tbox_outbox_changed = false;
    bool beedle_durable_ack = true;
    bool reward_durable_ack = true;
    for (uint8_t i = 0u; i < g_pending_world_event_count; ++i) {
        const BlueWakeCoopWorldEvent* event = &g_pending_world_events[i];
        if (event->event_id > acknowledged) break;
        const bool durable_receipt =
            client_world_event_is_durable_reward_receipt(event->kind);
        if (durable_receipt) {
            uint8_t result = BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN;
            if (!client_world_event_result_locked(event->event_id, &result)) {
                reward_durable_ack = false;
            } else {
                if (!bluewake_coop_tbox_outbox_acknowledge(
                        &tbox_candidate, event)) {
                    reward_durable_ack = false;
                } else {
                    tbox_outbox_changed = true;
                }
            }
        }
        if (event->kind ==
                BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD &&
            event->entity_id > point_operation)
            point_operation = event->entity_id;
        const bool beedle_reserve = event->kind ==
            BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE;
        const bool beedle_terminal = event->kind ==
                BLUEWAKE_COOP_WORLD_BEEDLE_TRADE || event->kind ==
                BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH;
        if ((beedle_reserve || beedle_terminal) && have_terminal_result &&
            terminal_event_id == event->event_id) {
            if (beedle_reserve && terminal_result ==
                    BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED) {
                BlueWakeCoopBeedleTradePhase phase;
                if (bluewake_coop_beedle_outbox_get_trade_phase(
                        &candidate, event->entity_id, &phase) &&
                    phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING) {
                    if (!bluewake_coop_beedle_outbox_set_trade_phase(
                            &candidate, event->entity_id,
                            BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED)) {
                        point_operation = UINT64_MAX;
                        break;
                    }
                    outbox_changed = true;
                }
            } else if ((beedle_reserve && terminal_result ==
                            BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED) ||
                       beedle_terminal) {
                if (!bluewake_coop_beedle_outbox_acknowledge_trade(
                        &candidate, event->entity_id)) {
                    point_operation = UINT64_MAX;
                    break;
                }
                outbox_changed = true;
            }
        }
    }
    if (point_operation == UINT64_MAX) {
        beedle_durable_ack = false;
    } else if (point_operation != 0u) {
        // Point awards are complete when durably committed by the relay.
        beedle_durable_ack =
            bluewake_coop_beedle_outbox_acknowledge_points_through(
                &candidate, point_operation);
        outbox_changed = beedle_durable_ack || outbox_changed;
    }
    if (beedle_durable_ack && outbox_changed) {
        beedle_durable_ack = client_beedle_outbox_persist(&candidate);
        if (beedle_durable_ack) g_beedle_outbox = candidate;
    }
    if (reward_durable_ack && tbox_outbox_changed) {
        reward_durable_ack = client_tbox_outbox_persist(&tbox_candidate);
        if (reward_durable_ack) g_tbox_outbox = tbox_candidate;
    }
    uint8_t kept = 0u;
    for (uint8_t i = 0u; i < g_pending_world_event_count; ++i) {
        const BlueWakeCoopWorldEvent* event = &g_pending_world_events[i];
        const bool beedle_event = event->kind ==
                BLUEWAKE_COOP_WORLD_BEEDLE_TRADE || event->kind ==
                BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE || event->kind ==
                BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH;
        const bool beedle_event_terminal = beedle_event && have_terminal_result &&
            terminal_event_id == event->event_id;
        const bool durable_receipt =
            client_world_event_is_durable_reward_receipt(event->kind);
        uint8_t receipt_result = BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN;
        const bool receipt_result_known = !durable_receipt ||
            client_world_event_result_locked(event->event_id, &receipt_result);
        const bool event_durable_ack =
            beedle_event ? beedle_durable_ack :
            durable_receipt ? reward_durable_ack : true;
        const bool acknowledged_event = event->event_id <= acknowledged &&
            (!beedle_event || beedle_event_terminal) &&
            receipt_result_known &&
            event_durable_ack;
        if (!acknowledged_event)
            g_pending_world_events[kept++] = *event;
    }
    memset(g_pending_world_events + kept, 0,
           (size_t)(g_pending_world_event_count - kept) *
               sizeof(g_pending_world_events[0]));
    g_pending_world_event_count = kept;
}

// SWHEAVY events carry an absolute on/off value, so an unacknowledged update
// can be retried after transport reconnect without replaying a toggle edge.
// Keep only the newest value for each exact placed switch and assign fresh
// event IDs for the new connection generation. Other world events remain
// revision-bound one-shot actions and are intentionally discarded below.
static void client_requeue_swheavy_events_locked(void) {
    BlueWakeCoopWorldEvent retained[
        sizeof(g_pending_world_events) / sizeof(g_pending_world_events[0])];
    uint8_t retained_count = 0u;
    memset(retained, 0, sizeof(retained));
    for (uint8_t i = 0u; i < g_pending_world_event_count; ++i) {
        const BlueWakeCoopWorldEvent* pending = &g_pending_world_events[i];
        if (pending->kind != BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE)
            continue;
        uint8_t match = retained_count;
        for (uint8_t j = 0u; j < retained_count; ++j) {
            if (retained[j].entity_id == pending->entity_id &&
                retained[j].room == pending->room &&
                retained[j].source_parameters ==
                    pending->source_parameters &&
                memcmp(retained[j].stage_name, pending->stage_name,
                       sizeof(pending->stage_name)) == 0) {
                match = j;
                break;
            }
        }
        if (match == retained_count) {
            if (retained_count >=
                    sizeof(retained) / sizeof(retained[0]))
                continue;
            ++retained_count;
        }
        retained[match] = *pending;
    }
    memset(g_pending_world_events, 0, sizeof(g_pending_world_events));
    g_pending_world_event_count = 0u;
    g_next_world_event_id = 1u;
    for (uint8_t i = 0u; i < retained_count; ++i) {
        retained[i].event_id = g_next_world_event_id++;
        retained[i].origin_slot = g_slot;
        g_pending_world_events[g_pending_world_event_count++] = retained[i];
    }
}

static void client_cache_beedle_trade_result_locked(
    uint64_t operation_id, uint8_t result) {
    if (operation_id == 0u ||
        (result != BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED &&
         result != BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED))
        return;
    for (uint8_t i = 0u; i < CLIENT_WORLD_EVENT_RESULT_HISTORY; ++i) {
        if (g_beedle_trade_result_operations[i] != operation_id)
            continue;
        g_beedle_trade_result_values[i] = result;
        return;
    }
    g_beedle_trade_result_operations[g_beedle_trade_result_next] =
        operation_id;
    g_beedle_trade_result_values[g_beedle_trade_result_next] = result;
    g_beedle_trade_result_next = (uint8_t)(
        (g_beedle_trade_result_next + 1u) %
        CLIENT_WORLD_EVENT_RESULT_HISTORY);
}

static void client_clear_beedle_trade_result_locked(uint64_t operation_id) {
    if (operation_id == 0u) return;
    for (uint8_t i = 0u; i < CLIENT_WORLD_EVENT_RESULT_HISTORY; ++i) {
        if (g_beedle_trade_result_operations[i] != operation_id) continue;
        g_beedle_trade_result_values[i] =
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN;
        return;
    }
}

static void mailbox_lock(void) {
    while (atomic_flag_test_and_set_explicit(&g_mailbox_lock, memory_order_acquire)) {
#if defined(_WIN32)
        Sleep(0);
#else
        sched_yield();
#endif
    }
}
// Frame-facing code must not spin indefinitely behind a worker that was
// descheduled while holding the mailbox. Give short critical sections a
// chance to finish, then let the local game tick use its last cached view.
static bool mailbox_try_lock_bounded(void) {
    for (unsigned attempt = 0u; attempt < 64u; ++attempt) {
        if (!atomic_flag_test_and_set_explicit(&g_mailbox_lock,
                                                memory_order_acquire))
            return true;
    }
    return false;
}
static void mailbox_unlock(void) {
    atomic_flag_clear_explicit(&g_mailbox_lock, memory_order_release);
}

// A logical snapshot can span several independently bounded wire frames.
// Assemble it on the network worker and publish it only after every ordered
// page for the same server sequence has arrived and passed protocol validation.
static bool recv_complete_frame(BwSocket socket_value, uint64_t expected_frame,
                                BlueWakeCoopFrame* frame_out,
                                const char** failure_reason) {
    if (failure_reason != NULL)
        *failure_reason = "invalid paged frame";
    if (frame_out == NULL)
        return false;
    uint8_t packet[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
    size_t packet_size = 0u;
    BlueWakeCoopFrame page;
    if (!recv_packet_diagnostic(socket_value, packet, sizeof(packet),
                                 &packet_size, failure_reason))
        return false;
    if (!bluewake_coop_decode_frame(packet, packet_size, &page)) {
        if (failure_reason != NULL)
            *failure_reason = "first world-state page failed protocol validation";
        return false;
    }
    if (page.frame != expected_frame || page.world_object_page_index != 0u ||
        page.actor_page_index != 0u) {
        if (failure_reason != NULL)
            *failure_reason = "first world-state page has an unexpected sequence or index";
        return false;
    }

    const uint16_t world_total = page.world_object_total_count;
    const uint16_t world_page_count = page.world_object_page_count;
    const uint16_t actor_total = page.actor_total_count;
    const uint16_t actor_page_count = page.actor_page_count;
    const uint16_t kamome_target_count = page.kamome_target_count;
    const uint32_t total_pages =
        (uint32_t)world_page_count * actor_page_count;
    *frame_out = page;
    for (uint32_t next_page = 1u; next_page < total_pages; ++next_page) {
        packet_size = 0u;
        if (!recv_packet_diagnostic(socket_value, packet, sizeof(packet),
                                     &packet_size, failure_reason))
            return false;
        if (!bluewake_coop_decode_frame(packet, packet_size, &page)) {
            if (failure_reason != NULL)
                *failure_reason = "a later world-state page failed protocol validation";
            return false;
        }
        if (page.frame != expected_frame ||
            page.simulator_sequence != frame_out->simulator_sequence ||
            page.world_object_total_count != world_total ||
            page.world_object_page_count != world_page_count ||
            page.actor_total_count != actor_total ||
            page.actor_page_count != actor_page_count ||
            page.kamome_target_count != kamome_target_count ||
            page.world_object_page_index !=
                (uint16_t)(next_page / actor_page_count) ||
            page.actor_page_index !=
                (uint16_t)(next_page % actor_page_count)) {
            if (failure_reason != NULL)
                *failure_reason = "world-state pages are inconsistent or out of order";
            return false;
        }
        const size_t world_start =
            (size_t)page.world_object_page_index *
            BLUEWAKE_COOP_WORLD_MAX_ENTITIES;
        const size_t actor_start =
            (size_t)page.actor_page_index *
            BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES;
        memcpy(frame_out->world_objects + world_start, page.world_objects,
               (size_t)page.world_object_count *
                   sizeof(frame_out->world_objects[0]));
        memcpy(frame_out->actors + actor_start, page.actors,
               (size_t)page.actor_count * sizeof(frame_out->actors[0]));
    }
    // Locally assembled frames may contain more objects than one wire page.
    // Retain paging metadata for diagnostics while exposing the complete scene
    // list to the game thread's normal world-object reconciliation.
    frame_out->world_object_count = world_total;
    frame_out->actor_count = actor_total;
    frame_out->actor_total_count = actor_total;
    if (!bluewake_coop_actor_ids_unique(frame_out->actors, actor_total)) {
        if (failure_reason != NULL)
            *failure_reason =
                "assembled actor pages contain a duplicate identity";
        return false;
    }
    if (kamome_target_count != 0u) {
        packet_size = 0u;
        if (!recv_packet_diagnostic(socket_value, packet, sizeof(packet),
                                     &packet_size, failure_reason) ||
            !bluewake_coop_decode_kamome_target_sidecar(
                packet, packet_size, expected_frame, kamome_target_count,
                frame_out->actors, actor_total)) {
            if (failure_reason != NULL)
                *failure_reason = "seagull target sidecar failed validation";
            return false;
        }
    }
    return true;
}

static bool simulator_poll_socket(uint64_t sequence,
                                  const BlueWakeCoopActorSnapshot* actors,
                                  uint16_t actor_count,
                                  uint8_t boat_owner_player,
                                  BlueWakeCoopFrame* frame_out) {
    // This poll carries the full bounded actor snapshot. Keep it out of the
    // simulator worker's already-deep network-call stack.
    static BlueWakeCoopSimulatorPoll poll;
    memset(&poll, 0, sizeof(poll));
    poll.sequence = sequence;
    poll.actor_count = actor_count;
    poll.boat_owner_player = boat_owner_player;
    mailbox_lock();
    poll.followed_player_slot = g_simulator_followed_player_slot;
    mailbox_unlock();
    if (actor_count > BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES ||
        (actor_count != 0u && actors == NULL))
        return false;
    for (uint16_t i = 0u; i < actor_count; ++i)
        poll.kamome_target_count +=
            actors[i].kamome_target_valid != 0u ||
            actors[i].kamome_forward_target_valid != 0u ||
            actors[i].pig_target_valid != 0u ||
            actors[i].pig_feed_bait_actor_id != 0u;
    mailbox_lock();
    memcpy(poll.input_event_acknowledged,
           g_simulator_input_event_acknowledged,
           sizeof(poll.input_event_acknowledged));
    memcpy(poll.pig_hit_acknowledged,
           g_simulator_pig_hit_acknowledged,
           sizeof(poll.pig_hit_acknowledged));
    memcpy(poll.pig_hit_ack_generation,
           g_simulator_pig_hit_ack_generation,
           sizeof(poll.pig_hit_ack_generation));
    mailbox_unlock();
    if (actor_count != 0u)
        memcpy(poll.actors, actors,
               (size_t)actor_count * sizeof(poll.actors[0]));
    uint8_t packet[BLUEWAKE_COOP_SIMULATOR_POLL_MAX_PACKET_SIZE];
    const size_t packet_size = bluewake_coop_encode_simulator_poll(
        packet, sizeof(packet), &poll);
    // A scene may span multiple world-object pages. Each page is bounded by
    // BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE and the complete set is assembled
    // into frame_out before the simulator consumes it.
    if (packet_size == 0u) {
        snprintf(g_simulator_poll_error, sizeof(g_simulator_poll_error),
                 "poll encode failed (actors=%u sequence=%llu)",
                 (unsigned)actor_count, (unsigned long long)sequence);
        return false;
    }
    if (!send_all(g_simulator_socket, packet, packet_size)) {
#if defined(_WIN32)
        const int socket_error = WSAGetLastError();
#else
        const int socket_error = errno;
#endif
        snprintf(g_simulator_poll_error, sizeof(g_simulator_poll_error),
                 "poll send failed (socket_error=%d actors=%u sequence=%llu)",
                 socket_error, (unsigned)actor_count,
                 (unsigned long long)sequence);
        return false;
    }
    if (poll.kamome_target_count != 0u) {
        const size_t target_packet_size =
            bluewake_coop_encode_kamome_target_sidecar(
                packet, sizeof(packet), sequence, actors, actor_count);
        if (target_packet_size == 0u ||
            !send_all(g_simulator_socket, packet, target_packet_size)) {
            snprintf(g_simulator_poll_error, sizeof(g_simulator_poll_error),
                     "seagull target sidecar send failed (actors=%u sequence=%llu)",
                     (unsigned)actor_count, (unsigned long long)sequence);
            return false;
        }
    }
    const char* receive_error = NULL;
    if (!recv_complete_frame(g_simulator_socket, sequence, frame_out,
                             &receive_error)) {
        snprintf(g_simulator_poll_error, sizeof(g_simulator_poll_error),
                 "poll paged-frame receive failed: %s (page_capacity=%u actors=%u sequence=%llu)",
                 receive_error != NULL ? receive_error : "unknown",
                 (unsigned)BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE,
                 (unsigned)actor_count,
                 (unsigned long long)sequence);
        return false;
    }
    if (frame_out->frame != sequence) {
        snprintf(g_simulator_poll_error, sizeof(g_simulator_poll_error),
                 "poll sequence mismatch (reply=%llu expected=%llu)",
                 (unsigned long long)frame_out->frame,
                 (unsigned long long)sequence);
        return false;
    }
    g_simulator_poll_error[0] = '\0';
    return true;
}

#if defined(_WIN32)
static DWORD WINAPI simulator_network_worker(void* unused)
#else
static void* simulator_network_worker(void* unused)
#endif
{
    (void)unused;
#if defined(_WIN32)
    Sleep(33u);
#else
    const struct timespec startup_delay = {0, 33000000};
    nanosleep(&startup_delay, NULL);
#endif
    while (atomic_load_explicit(&g_simulator_worker_running,
                                memory_order_acquire)) {
        // Both buffers are large (full world frame + actor table). Static
        // storage avoids overflowing the Windows worker-thread stack.
        static BlueWakeCoopFrame snapshot;
        static BlueWakeCoopActorSnapshot
            actors[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
        uint16_t actor_count;
        uint8_t boat_owner_player;
        mailbox_lock();
        actor_count = g_simulator_outgoing_actor_count;
        boat_owner_player = g_simulator_boat_owner_player;
        if (actor_count != 0u)
            memcpy(actors, g_simulator_outgoing_actors,
                   (size_t)actor_count * sizeof(actors[0]));
        mailbox_unlock();
        if (!simulator_poll_socket(g_simulator_next_sequence, actors,
                                   actor_count, boat_owner_player, &snapshot)) {
            if (atomic_load_explicit(&g_simulator_worker_running,
                                     memory_order_acquire)) {
                g_last_error = "headless simulator lost its server connection";
                atomic_store_explicit(&g_simulator_failed, true,
                                      memory_order_release);
                fprintf(stderr, "[coop] %s: %s\n", g_last_error,
                        g_simulator_poll_error[0] != '\0'
                            ? g_simulator_poll_error : "poll validation failed");
            }
            break;
        }
        ++g_simulator_next_sequence;
        mailbox_lock();
        g_simulator_frame = snapshot;
        atomic_store_explicit(&g_simulator_have_frame, true,
                              memory_order_release);
        mailbox_unlock();
#if defined(_WIN32)
        Sleep(33u);
#else
        const struct timespec delay = {0, 33000000};
        nanosleep(&delay, NULL);
#endif
    }
#if defined(_WIN32)
    return 0u;
#else
    return NULL;
#endif
}

static void close_socket(BwSocket socket_value) {
#if defined(_WIN32)
    if (socket_value != BW_INVALID_SOCKET)
        closesocket(socket_value);
#else
    if (socket_value != BW_INVALID_SOCKET)
        close(socket_value);
#endif
}

static bool recv_all(BwSocket socket_value, uint8_t* data, size_t size) {
    size_t offset = 0;
    while (offset < size) {
#if defined(_WIN32)
        const int received = recv(socket_value, (char*)data + offset,
                                  (int)(size - offset), 0);
#else
        const ssize_t received = recv(socket_value, data + offset,
                                      size - offset, 0);
#endif
        if (received <= 0)
            return false;
        offset += (size_t)received;
    }
    return true;
}

static bool send_all(BwSocket socket_value, const uint8_t* data, size_t size) {
    size_t offset = 0;
    while (offset < size) {
#if defined(_WIN32)
        const int sent = send(socket_value, (const char*)data + offset,
                              (int)(size - offset), 0);
#else
        #ifdef MSG_NOSIGNAL
        const ssize_t sent = send(socket_value, data + offset, size - offset,
                                  MSG_NOSIGNAL);
        #else
        const ssize_t sent = send(socket_value, data + offset, size - offset, 0);
        #endif
#endif
        if (sent <= 0)
            return false;
        offset += (size_t)sent;
    }
    return true;
}

static bool recv_packet_diagnostic(BwSocket socket_value, uint8_t* packet,
                                   size_t capacity, size_t* received_size,
                                   const char** failure_reason) {
    if (!recv_all(socket_value, packet, 8)) {
#if defined(_WIN32)
        const int socket_error = WSAGetLastError();
#else
        const int socket_error = errno;
#endif
        if (failure_reason != NULL) {
            static char message[64];
            snprintf(message, sizeof(message), "header read failed (socket_error=%d)", socket_error);
            *failure_reason = message;
        }
        return false;
    }
    if (memcmp(packet, "BWCP", 4) != 0) {
        if (failure_reason != NULL) *failure_reason = "invalid frame magic";
        return false;
    }
    const size_t payload_size = ((size_t)packet[6] << 8) | packet[7];
    if (payload_size + 8 > capacity) {
        if (failure_reason != NULL) *failure_reason = "frame exceeds receive capacity";
        return false;
    }
    if (!recv_all(socket_value, packet + 8, payload_size)) {
#if defined(_WIN32)
        const int socket_error = WSAGetLastError();
#else
        const int socket_error = errno;
#endif
        if (failure_reason != NULL) {
            static char message[64];
            snprintf(message, sizeof(message), "body read failed (socket_error=%d)", socket_error);
            *failure_reason = message;
        }
        return false;
    }
    *received_size = payload_size + 8;
    return true;
}

static bool recv_packet(BwSocket socket_value, uint8_t* packet,
                        size_t capacity, size_t* received_size) {
    return recv_packet_diagnostic(socket_value, packet, capacity,
                                  received_size, NULL);
}

static bool set_timeouts(BwSocket socket_value, unsigned timeout_ms) {
#if defined(_WIN32)
    const DWORD timeout = (DWORD)timeout_ms;
    return setsockopt(socket_value, SOL_SOCKET, SO_RCVTIMEO,
                      (const char*)&timeout, sizeof(timeout)) == 0 &&
           setsockopt(socket_value, SOL_SOCKET, SO_SNDTIMEO,
                      (const char*)&timeout, sizeof(timeout)) == 0;
#else
    struct timeval timeout;
    timeout.tv_sec = (long)(timeout_ms / 1000u);
    timeout.tv_usec = (long)(timeout_ms % 1000u) * 1000L;
    return setsockopt(socket_value, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                      sizeof(timeout)) == 0 &&
           setsockopt(socket_value, SOL_SOCKET, SO_SNDTIMEO, &timeout,
                      sizeof(timeout)) == 0;
#endif
}

enum { BLUEWAKE_COOP_STARTUP_TIMEOUT_MS = 180000u,
       BLUEWAKE_COOP_FRAME_TIMEOUT_MS = 15000u,
       // A four-client session can have the server CPU-contended during
       // launch. Keep the initial READY read alive long enough to receive the
       // response instead of closing the reserved slot after a short retry.
       BLUEWAKE_COOP_RECONNECT_TIMEOUT_MS = 15000u,
       BLUEWAKE_COOP_RECONNECT_IO_TIMEOUT_MS = 3000u };

typedef enum ClientJoinResult {
    CLIENT_JOIN_OK,
    CLIENT_JOIN_RETRY,
    CLIENT_JOIN_PERMANENT
} ClientJoinResult;

static uint64_t client_now_ms(void) {
#if defined(_WIN32)
    return GetTickCount64();
#else
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u;
#endif
}

static uint64_t client_now_ns(void) {
#if defined(_WIN32)
    static LARGE_INTEGER frequency;
    LARGE_INTEGER ticks;
    if (frequency.QuadPart == 0)
        (void)QueryPerformanceFrequency(&frequency);
    if (frequency.QuadPart == 0 || !QueryPerformanceCounter(&ticks))
        return client_now_ms() * 1000000u;
    const uint64_t tick_value = (uint64_t)ticks.QuadPart;
    const uint64_t frequency_value = (uint64_t)frequency.QuadPart;
    return (tick_value / frequency_value) * 1000000000ull +
        ((tick_value % frequency_value) * 1000000000ull) / frequency_value;
#else
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return client_now_ms() * 1000000u;
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
#endif
}

typedef struct ClientExchangeProfile {
    uint64_t window_start_ns;
    uint64_t calls;
    uint64_t lock_wait_ns;
    uint64_t frame_copy_ns;
    uint64_t cache_copy_ns;
    uint64_t lock_misses;
    uint64_t actor_total;
    uint64_t world_object_total;
    uint16_t actor_max;
    uint16_t world_object_max;
} ClientExchangeProfile;

static int g_client_exchange_profile_enabled = -1;
static ClientExchangeProfile g_client_exchange_profile;

static bool client_exchange_profile_enabled(void) {
    if (g_client_exchange_profile_enabled < 0) {
        const char* setting = getenv("BLUEWAKE_COOP_PROFILE_EXCHANGE");
        g_client_exchange_profile_enabled =
            setting != NULL && strcmp(setting, "1") == 0;
        if (g_client_exchange_profile_enabled != 0)
            fprintf(stderr,
                    "[coop-exchange-perf] opt-in exchange timing enabled\n");
    }
    return g_client_exchange_profile_enabled != 0;
}

static void client_exchange_profile_record(uint64_t call_start_ns,
                                           uint64_t lock_end_ns,
                                           uint64_t frame_copy_ns,
                                           uint64_t cache_copy_ns,
                                           uint64_t end_ns,
                                           uint16_t actor_count,
                                           uint16_t world_object_count,
                                           bool lock_missed) {
    ClientExchangeProfile* profile = &g_client_exchange_profile;
    profile->lock_wait_ns += lock_end_ns - call_start_ns;
    profile->frame_copy_ns += frame_copy_ns;
    profile->cache_copy_ns += cache_copy_ns;
    profile->lock_misses += lock_missed ? 1u : 0u;
    profile->actor_total += actor_count;
    profile->world_object_total += world_object_count;
    if (actor_count > profile->actor_max) profile->actor_max = actor_count;
    if (world_object_count > profile->world_object_max)
        profile->world_object_max = world_object_count;
    ++profile->calls;
    if (profile->window_start_ns == 0u)
        profile->window_start_ns = end_ns;
    if (end_ns - profile->window_start_ns < 1000000000u)
        return;
    fprintf(stderr,
            "[coop-exchange-perf] slot=%u calls=%llu lock_avg_us=%.2f "
            "frame_copy_avg_us=%.2f cache_copy_avg_us=%.2f lock_miss=%llu "
            "frame_bytes=%zu actors_avg=%.1f actors_max=%u "
            "world_avg=%.1f world_max=%u\n",
            (unsigned)g_slot + 1u,
            (unsigned long long)profile->calls,
            (double)profile->lock_wait_ns / (double)profile->calls / 1000.0,
            (double)profile->frame_copy_ns / (double)profile->calls / 1000.0,
            (double)profile->cache_copy_ns / (double)profile->calls / 1000.0,
            (unsigned long long)profile->lock_misses,
            sizeof(BlueWakeCoopFrame),
            (double)profile->actor_total / (double)profile->calls,
            (unsigned)profile->actor_max,
            (double)profile->world_object_total / (double)profile->calls,
            (unsigned)profile->world_object_max);
    memset(profile, 0, sizeof(*profile));
    profile->window_start_ns = end_ns;
}

static void client_sleep_ms(unsigned milliseconds) {
#if defined(_WIN32)
    Sleep(milliseconds);
#else
    struct timespec delay = {(time_t)(milliseconds / 1000u),
                             (long)(milliseconds % 1000u) * 1000000L};
    nanosleep(&delay, NULL);
#endif
}

// A blocking connect can outlive the reconnect deadline on an unreachable
// LAN address. Use a short nonblocking connect and bound it with select.
static bool connect_socket_bounded(BwSocket socket_value,
                                   const struct sockaddr* address,
                                   BwSockLen address_size,
                                   unsigned timeout_ms) {
#if defined(_WIN32)
    u_long nonblocking = 1u;
    if (ioctlsocket(socket_value, FIONBIO, &nonblocking) != 0)
        return false;
    const int result = connect(socket_value, address, (int)address_size);
    if (result != 0 && WSAGetLastError() != WSAEWOULDBLOCK &&
        WSAGetLastError() != WSAEINPROGRESS)
        return false;
#else
    const int old_flags = fcntl(socket_value, F_GETFL, 0);
    if (old_flags < 0 || fcntl(socket_value, F_SETFL, old_flags | O_NONBLOCK) < 0)
        return false;
    const int result = connect(socket_value, address, address_size);
    if (result != 0 && errno != EINPROGRESS && errno != EWOULDBLOCK)
        return false;
#endif
    if (result != 0) {
        fd_set writable;
        FD_ZERO(&writable);
        FD_SET(socket_value, &writable);
        struct timeval timeout = {(long)(timeout_ms / 1000u),
                                  (long)(timeout_ms % 1000u) * 1000L};
#if defined(_WIN32)
        const int selected = select(0, NULL, &writable, NULL, &timeout);
#else
        const int selected = select(socket_value + 1, NULL, &writable, NULL,
                                    &timeout);
#endif
        int socket_error = 0;
#if defined(_WIN32)
        int error_size = sizeof(socket_error);
#else
        socklen_t error_size = sizeof(socket_error);
#endif
        if (selected <= 0 || getsockopt(socket_value, SOL_SOCKET, SO_ERROR,
#if defined(_WIN32)
                (char*)&socket_error,
#else
                &socket_error,
#endif
                &error_size) != 0 || socket_error != 0)
            return false;
    }
#if defined(_WIN32)
    nonblocking = 0u;
    return ioctlsocket(socket_value, FIONBIO, &nonblocking) == 0;
#else
    return fcntl(socket_value, F_SETFL, old_flags) == 0;
#endif
}

static ClientJoinResult join_server_once(const char* address, uint16_t port,
                                         const BlueWakeCoopHello* hello,
                                         BwSocket* socket_out,
                                         BlueWakeCoopReady* ready_out) {
    *socket_out = BW_INVALID_SOCKET;
    char service[6];
    (void)snprintf(service, sizeof(service), "%u", (unsigned)port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    struct addrinfo* results = NULL;
    if (getaddrinfo(address, service, &hints, &results) != 0)
        return CLIENT_JOIN_RETRY;
    BwSocket connected = BW_INVALID_SOCKET;
    for (struct addrinfo* item = results; item != NULL; item = item->ai_next) {
        BwSocket candidate = socket(item->ai_family, item->ai_socktype,
                                    item->ai_protocol);
        if (candidate == BW_INVALID_SOCKET)
            continue;
        if (connect_socket_bounded(candidate, item->ai_addr,
                (BwSockLen)item->ai_addrlen,
                BLUEWAKE_COOP_RECONNECT_IO_TIMEOUT_MS)) {
            connected = candidate;
            break;
        }
        close_socket(candidate);
    }
    freeaddrinfo(results);
    if (connected == BW_INVALID_SOCKET)
        return CLIENT_JOIN_RETRY;
    if (!set_timeouts(connected, BLUEWAKE_COOP_RECONNECT_IO_TIMEOUT_MS)) {
        close_socket(connected);
        return CLIENT_JOIN_RETRY;
    }
    const int no_delay = 1;
    (void)setsockopt(connected, IPPROTO_TCP, TCP_NODELAY,
                     (const char*)&no_delay, sizeof(no_delay));
    uint8_t packet[BLUEWAKE_COOP_HELLO_PACKET_SIZE];
    if (bluewake_coop_encode_hello(packet, sizeof(packet), hello) !=
            sizeof(packet) || !send_all(connected, packet, sizeof(packet))) {
        close_socket(connected);
        return CLIENT_JOIN_RETRY;
    }
    uint8_t response[BLUEWAKE_COOP_READY_PACKET_SIZE];
    size_t response_size = 0u;
    if (!recv_packet(connected, response, sizeof(response), &response_size)) {
        close_socket(connected);
        return CLIENT_JOIN_RETRY;
    }
    if (!bluewake_coop_decode_ready(response, response_size, ready_out)) {
        BlueWakeCoopRejectReason reason;
        if (bluewake_coop_decode_reject(response, response_size, &reason)) {
            g_last_error = bluewake_coop_reject_reason_string(reason);
            close_socket(connected);
            return reason == BLUEWAKE_COOP_REJECT_DUPLICATE_SLOT
                ? CLIENT_JOIN_RETRY : CLIENT_JOIN_PERMANENT;
        }
        g_last_error = "server sent an invalid join response";
        close_socket(connected);
        return CLIENT_JOIN_PERMANENT;
    }
    if (ready_out->slot != hello->slot ||
        ready_out->player_count != BLUEWAKE_COOP_PLAYERS ||
        ready_out->connection_generation == 0u) {
        g_last_error = "server returned a mismatched player assignment";
        close_socket(connected);
        return CLIENT_JOIN_PERMANENT;
    }
    *socket_out = connected;
    return CLIENT_JOIN_OK;
}

static ClientJoinResult join_server_bounded(
    const char* address, uint16_t port, const BlueWakeCoopHello* hello,
    uint64_t previous_generation, bool stop_when_worker_stops,
    BwSocket* socket_out,
    BlueWakeCoopReady* ready_out) {
    const uint64_t deadline = client_now_ms() +
        BLUEWAKE_COOP_RECONNECT_TIMEOUT_MS;
    unsigned backoff_ms = 100u;
    do {
        if (stop_when_worker_stops &&
            !atomic_load_explicit(&g_worker_running, memory_order_acquire))
            return CLIENT_JOIN_RETRY;
        const ClientJoinResult result = join_server_once(address, port, hello,
                                                         socket_out, ready_out);
        if (result == CLIENT_JOIN_OK) {
            if (ready_out->connection_generation <= previous_generation) {
                g_last_error = "server did not assign a newer connection generation";
                close_socket(*socket_out);
                *socket_out = BW_INVALID_SOCKET;
                return CLIENT_JOIN_PERMANENT;
            }
            return CLIENT_JOIN_OK;
        }
        if (result == CLIENT_JOIN_PERMANENT)
            return CLIENT_JOIN_PERMANENT;
        if (client_now_ms() >= deadline)
            break;
        const uint64_t remaining = deadline - client_now_ms();
        client_sleep_ms((unsigned)(remaining < backoff_ms ? remaining : backoff_ms));
        if (backoff_ms < 400u)
            backoff_ms *= 2u;
    } while (client_now_ms() < deadline);
    g_last_error = "server is temporarily unavailable or the player slot is occupied; reconnect timed out";
    return CLIENT_JOIN_RETRY;
}

static bool reconnect_client_transport(void) {
    if (!g_client_hello_valid || g_socket != BW_INVALID_SOCKET)
        return false;
    unsigned retry_backoff_ms = 500u;
    BwSocket reconnected = BW_INVALID_SOCKET;
    BlueWakeCoopReady ready;
    while (atomic_load_explicit(&g_worker_running, memory_order_acquire)) {
        const ClientJoinResult result = join_server_bounded(
            g_server_address, g_server_port, &g_client_hello,
            atomic_load_explicit(&g_connection_generation,
                                 memory_order_acquire),
            true, &reconnected, &ready);
        if (result == CLIENT_JOIN_PERMANENT)
            return false;
        if (result == CLIENT_JOIN_RETRY) {
            if (!atomic_load_explicit(&g_worker_running,
                                      memory_order_acquire))
                return false;
            fprintf(stderr,
                    "[coop] %s; keeping local play active and retrying\n",
                    bluewake_coop_client_last_error());
            client_sleep_ms(retry_backoff_ms);
            if (retry_backoff_ms < 4000u)
                retry_backoff_ms *= 2u;
            continue;
        }
        if (!set_timeouts(reconnected, BLUEWAKE_COOP_FRAME_TIMEOUT_MS)) {
            close_socket(reconnected);
            g_last_error = "could not restore frame timeouts after reconnect";
            client_sleep_ms(retry_backoff_ms);
            if (retry_backoff_ms < 4000u)
                retry_backoff_ms *= 2u;
            continue;
        }
        break;
    }
    if (!atomic_load_explicit(&g_worker_running, memory_order_acquire)) {
        if (reconnected != BW_INVALID_SOCKET)
            close_socket(reconnected);
        return false;
    }
    if (reconnected == BW_INVALID_SOCKET)
        return false;
    g_socket = reconnected;
    atomic_store_explicit(&g_connection_generation,
                          ready.connection_generation, memory_order_release);
    g_next_frame = 0u;
    mailbox_lock();
    memset(&g_network_frame, 0, sizeof(g_network_frame));
    memset(g_world_event_result_ids, 0, sizeof(g_world_event_result_ids));
    memset(g_world_event_result_values, 0,
           sizeof(g_world_event_result_values));
    g_world_event_result_next = 0u;
    memset(&g_input_event_queue, 0, sizeof(g_input_event_queue));
    g_input_event_queue_initialized = false;
    g_input_event_queue_full = false;
    // A fresh frame-zero baseline reconciles canonical progress/pose without
    // replaying button edges or revision-checked world actions.
    memset(&g_pending_input, 0, sizeof(g_pending_input));
    client_requeue_swheavy_events_locked();
    if (!client_queue_beedle_replay_locked()) {
        mailbox_unlock();
        return false;
    }
    if (!client_queue_tbox_replay_locked()) {
        mailbox_unlock();
        g_last_error = "durable TBOX receipts exceed the pending event queue";
        return false;
    }
    g_pending_simulator_ack = 0u;
    g_pending_player_actor_count = 0u;
    g_pending_player_actor_generation = 0u;
    g_next_player_actor_generation = 0u;
    g_next_player_actor_wire_sequence = 0u;
    g_player_actor_poll_pending = false;
    g_suppress_input_until_neutral = true;
    g_have_outgoing = true;
    atomic_store_explicit(&g_worker_failed, false, memory_order_release);
    atomic_store_explicit(&g_reconnect_in_progress, false,
                          memory_order_release);
    mailbox_unlock();
    fprintf(stderr,
            "[coop] reconnected as player %u with generation %llu; "
            "fresh state baseline requested\n",
            (unsigned)g_slot + 1u,
            (unsigned long long)ready.connection_generation);
    return true;
}


#if defined(_WIN32)
static DWORD WINAPI network_worker(void* unused)
#else
static void* network_worker(void* unused)
#endif
{
    (void)unused;
    while (atomic_load_explicit(&g_worker_running, memory_order_acquire)) {
        BlueWakeCoopInput input;
        BlueWakeCoopTransform transform;
        BlueWakeCoopPose pose;
        BlueWakeCoopProgress progress;
        uint8_t boat_owner_player;
        uint64_t simulator_ack;
        bool player_actor_poll_pending;
        uint64_t player_actor_generation;
        uint64_t player_actor_sequence;
        uint16_t player_actor_count;
        // Reuse one worker-owned poll buffer. The mailbox copy is still
        // required so encoding can happen after releasing the lock, but this
        // avoids zeroing the full snapshot structure on every network update.
        static BlueWakeCoopPlayerActorPoll actor_poll;
        static uint8_t player_actor_packet[
            BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE];
        static bool test_drop_setting_checked;
        static bool test_drop_done;
        static uint64_t test_drop_after_frames;
        if (!test_drop_setting_checked) {
            const char* test_drop =
                getenv("BLUEWAKE_COOP_TEST_DROP_AFTER_FRAMES");
            test_drop_setting_checked = true;
            if (test_drop != NULL && test_drop[0] != '\0') {
                char* end = NULL;
                const unsigned long long parsed =
                    strtoull(test_drop, &end, 10);
                if (end != test_drop && *end == '\0' && parsed != 0u) {
                    test_drop_after_frames = (uint64_t)parsed;
                    fprintf(stderr,
                            "[coop-test] client transport drop armed at "
                            "frame %llu\n",
                            test_drop_after_frames);
                } else {
                    fprintf(stderr,
                            "[coop-test] invalid "
                            "BLUEWAKE_COOP_TEST_DROP_AFTER_FRAMES value\n");
                }
            }
        }
        BlueWakeCoopWorldEvent world_events[BLUEWAKE_COOP_WORLD_EVENTS_PER_TICK];
        uint8_t world_event_count = 0u;
        uint64_t hash;
        mailbox_lock();
        const bool have_outgoing = g_have_outgoing;
        input = g_pending_input;
        transform = g_pending_transform;
        pose = g_pending_pose;
        progress = g_pending_progress;
        boat_owner_player = atomic_load_explicit(
            &g_pending_boat_owner_player, memory_order_acquire);
        hash = g_pending_hash;
        simulator_ack = g_pending_simulator_ack;
        player_actor_poll_pending = g_player_actor_poll_pending;
        player_actor_generation = g_pending_player_actor_generation;
        player_actor_sequence = g_next_player_actor_wire_sequence;
        player_actor_count = g_pending_player_actor_count;
        if (player_actor_poll_pending && player_actor_count != 0u)
            memcpy(actor_poll.actors, g_pending_player_actors,
                   (size_t)player_actor_count * sizeof(actor_poll.actors[0]));
        // One world event per exchange keeps its event-ID-bound server result
        // observable in the returned frame before a later proposal replaces it.
        world_event_count = g_pending_world_event_count != 0u ? 1u : 0u;
        if (world_event_count != 0u)
            memcpy(world_events, g_pending_world_events,
                   (size_t)world_event_count * sizeof(world_events[0]));
        mailbox_unlock();
        if (have_outgoing) {
            bool events_sent = true;
            bool event_encoding_ok = true;
            bool actor_poll_sent = true;
            bool actor_poll_encoding_ok = true;
            if (player_actor_poll_pending) {
                actor_poll.sequence = player_actor_sequence;
                actor_poll.actor_count = player_actor_count;
                const size_t actor_packet_size =
                    player_actor_sequence == UINT64_MAX ? 0u :
                        bluewake_coop_encode_player_actor_poll(
                            player_actor_packet, sizeof(player_actor_packet),
                            &actor_poll);
                actor_poll_encoding_ok = actor_packet_size != 0u;
                actor_poll_sent = actor_poll_encoding_ok &&
                    send_all(g_socket, player_actor_packet,
                             actor_packet_size);
                if (actor_poll_sent) {
                    mailbox_lock();
                    if (g_next_player_actor_wire_sequence ==
                        player_actor_sequence)
                        ++g_next_player_actor_wire_sequence;
                    if (g_player_actor_poll_pending &&
                        g_pending_player_actor_generation ==
                            player_actor_generation) {
                        g_player_actor_poll_pending = false;
                        g_pending_player_actor_count = 0u;
                    }
                    mailbox_unlock();
                }
            }
            for (uint8_t i = 0; i < world_event_count; ++i) {
                uint8_t event_packet[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
                const size_t event_size = bluewake_coop_encode_world_event(
                    event_packet, sizeof(event_packet), &world_events[i]);
                if (event_size == 0u) {
                    event_encoding_ok = false;
                    events_sent = false;
                    break;
                }
                if (!send_all(g_socket, event_packet, event_size)) {
                    events_sent = false;
                    break;
                }
            }
            uint8_t packet[BLUEWAKE_COOP_MAX_INPUT_PACKET_SIZE];
            const size_t size = bluewake_coop_encode_input(
                packet, sizeof(packet), g_next_frame, g_slot,
                &input, &transform, hash, &pose, &progress,
                simulator_ack, boat_owner_player);
            static uint8_t last_encoded_boat_owner = 0xFFu;
            const uint8_t encoded_boat_owner = size != 0u
                ? packet[size - 1u] : 0xFEu;
            if (boat_owner_player != last_encoded_boat_owner ||
                encoded_boat_owner != boat_owner_player) {
                fprintf(stderr,
                    "[coop-boat-network-encode] slot=%u sequence=%llu "
                    "argument=%u encoded=%u size=%llu\n",
                    (unsigned)g_slot + 1u,
                    (unsigned long long)g_next_frame,
                    (unsigned)boat_owner_player,
                    (unsigned)encoded_boat_owner,
                    (unsigned long long)size);
                last_encoded_boat_owner = boat_owner_player;
            }
            BlueWakeCoopFrame snapshot;
            const char* receive_error = NULL;
            const bool local_encoding_ok = event_encoding_ok && size != 0u &&
                actor_poll_encoding_ok;
            bool test_forced_disconnect = false;
            if (!test_drop_done && test_drop_after_frames != 0u &&
                g_next_frame >= test_drop_after_frames) {
                test_drop_done = true;
                test_forced_disconnect = true;
                fprintf(stderr,
                        "[coop-test] forcing one transport disconnect at "
                        "frame %llu\n",
                        (unsigned long long)g_next_frame);
            }
            const bool transport_ok = !test_forced_disconnect &&
                local_encoding_ok && actor_poll_sent &&
                events_sent &&
                send_all(g_socket, packet, size) &&
                recv_complete_frame(g_socket, g_next_frame, &snapshot,
                                    &receive_error);
            const bool valid_snapshot = transport_ok &&
                snapshot.frame == g_next_frame;
            if (!valid_snapshot) {
                if (atomic_load_explicit(&g_worker_running, memory_order_acquire)) {
                    snprintf(g_exchange_error, sizeof(g_exchange_error),
                        "player %u %s at network update %llu%s%s; local play continues",
                        (unsigned)g_slot + 1u,
                        transport_ok
                            ? "received an invalid, incomplete, or out-of-sequence server frame"
                            : local_encoding_ok
                                ? "lost its server connection"
                                : "could not encode its pending co-op packet",
                        (unsigned long long)g_next_frame,
                        receive_error != NULL ? ": " : "",
                        receive_error != NULL ? receive_error : "");
                    const char* transport_trace =
                        getenv("BLUEWAKE_COOP_TRACE_TRANSPORT");
                    if (!transport_ok && transport_trace != NULL &&
                        strcmp(transport_trace, "1") == 0 &&
                        g_transport_trace_count < 32u) {
                        ++g_transport_trace_count;
                        fprintf(stderr, "[coop-transport] %s\n",
                                g_exchange_error);
                    }
                    atomic_store_explicit(&g_reconnect_in_progress, true,
                                          memory_order_release);
                    mailbox_lock();
                    g_last_error = g_exchange_error;
                    memset(&g_network_frame, 0, sizeof(g_network_frame));
                    mailbox_unlock();
                    if (!transport_ok && !local_encoding_ok) {
                        atomic_store_explicit(&g_worker_failed, true,
                                              memory_order_release);
                        fprintf(stderr, "[coop] %s\n", g_exchange_error);
                        break;
                    }
                    if (transport_ok) {
                        atomic_store_explicit(&g_worker_failed, true,
                                              memory_order_release);
                        fprintf(stderr, "[coop] %s\n", g_exchange_error);
                        break;
                    }
                    // A frame or event may have been partially delivered.
                    // Never resend it: reconnect starts with a clean sequence
                    // and a state-only frame-zero baseline.
                    (void)shutdown(g_socket,
#if defined(_WIN32)
                                   SD_BOTH
#else
                                   SHUT_RDWR
#endif
                    );
                    close_socket(g_socket);
                    g_socket = BW_INVALID_SOCKET;
                    if (reconnect_client_transport()) {
                        if (!atomic_load_explicit(&g_worker_running,
                                                  memory_order_acquire)) {
                            close_socket(g_socket);
                            g_socket = BW_INVALID_SOCKET;
                            atomic_store_explicit(&g_reconnect_in_progress,
                                                  false,
                                                  memory_order_release);
                            break;
                        }
                        continue;
                    }
                    atomic_store_explicit(&g_reconnect_in_progress, false,
                                          memory_order_release);
                    atomic_store_explicit(&g_worker_failed, true,
                                          memory_order_release);
                    fprintf(stderr, "[coop] %s; local play continues\n",
                            bluewake_coop_client_last_error());
                }
                break;
            }
            mailbox_lock();
            const uint64_t result_id =
                snapshot.world_event_result_id[g_slot];
            const uint8_t result_value =
                snapshot.world_event_result[g_slot];
            bool result_already_cached = false;
            for (uint8_t i = 0u; i < CLIENT_WORLD_EVENT_RESULT_HISTORY; ++i)
                if (g_world_event_result_ids[i] == result_id) {
                    result_already_cached = true;
                    break;
                }
            if (result_id != 0u && result_value !=
                    BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN &&
                !result_already_cached) {
                g_world_event_result_ids[g_world_event_result_next] = result_id;
                g_world_event_result_values[g_world_event_result_next] =
                    result_value;
                g_world_event_result_next = (uint8_t)(
                    (g_world_event_result_next + 1u) %
                    CLIENT_WORLD_EVENT_RESULT_HISTORY);
            }
            if (result_id != 0u && result_value !=
                    BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN) {
                for (uint8_t i = 0u; i < g_pending_world_event_count; ++i) {
                    const BlueWakeCoopWorldEvent* event =
                        &g_pending_world_events[i];
                    if (event->event_id != result_id) continue;
                    if (event->kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE ||
                        event->kind ==
                            BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH) {
                        client_cache_beedle_trade_result_locked(
                            event->entity_id, result_value);
                    } else if (event->kind ==
                               BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE) {
                        BlueWakeCoopBeedleTradePhase phase;
                        const bool finish_already_requested =
                            bluewake_coop_beedle_outbox_get_trade_phase(
                                &g_beedle_outbox, event->entity_id, &phase) &&
                            (phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_COMMIT_REQUESTED ||
                             phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED);
                        if (result_value ==
                                BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED ||
                            !finish_already_requested)
                            client_cache_beedle_trade_result_locked(
                                event->entity_id, result_value);
                    }
                    break;
                }
            }
            (void)bluewake_coop_input_events_acknowledge(
                &g_input_event_queue,
                snapshot.input_event_acknowledged[g_slot]);
            g_input_event_queue_full =
                bluewake_coop_input_events_count(&g_input_event_queue) ==
                    BLUEWAKE_COOP_INPUT_EVENT_CAPACITY;
            const size_t queued_count = bluewake_coop_input_events_count(
                &g_input_event_queue);
            g_pending_input.event_count = (uint8_t)(queued_count <
                    BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY
                ? queued_count : BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY);
            memset(g_pending_input.events, 0, sizeof(g_pending_input.events));
            for (uint8_t i = 0u; i < g_pending_input.event_count; ++i)
                (void)bluewake_coop_input_events_get(&g_input_event_queue, i,
                    &g_pending_input.events[i]);
            g_network_frame = snapshot;
            const uint64_t world_event_ack =
                snapshot.world_event_acknowledged[g_slot];
            client_ack_world_events_locked(world_event_ack);
            mailbox_unlock();
            ++g_next_frame;
        }
#if defined(_WIN32)
        Sleep(33u);
#else
        const struct timespec delay = {0, 33000000};
        nanosleep(&delay, NULL);
#endif
    }
#if defined(_WIN32)
    return 0u;
#else
    return NULL;
#endif
}

bool bluewake_coop_client_connect(const char* address, uint16_t port,
                                  const BlueWakeCoopHello* hello) {
    g_last_error = "could not connect to the server";
    if (address == NULL || address[0] == '\0' || port == 0 || hello == NULL ||
        hello->slot >= BLUEWAKE_COOP_PLAYERS || g_socket != BW_INVALID_SOCKET)
        return false;
    g_slot = hello->slot;
#if defined(_WIN32)
    WSADATA winsock;
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0)
        return false;
    g_winsock_started = true;
#endif
    BlueWakeCoopReady ready;
    if (strlen(address) >= sizeof(g_server_address)) {
        g_last_error = "server address is too long";
        goto fail;
    }
    if (join_server_bounded(address, port, hello, 0u, false, &g_socket,
                            &ready) != CLIENT_JOIN_OK)
        goto fail;
    if (!client_beedle_outbox_open(g_slot, ready.campaign_id) ||
        !client_tbox_outbox_open(g_slot, ready.campaign_id)) {
        g_last_error = "could not open this campaign's durable reward outbox";
        goto fail;
    }
    memset(g_beedle_trade_result_operations, 0,
           sizeof(g_beedle_trade_result_operations));
    memset(g_beedle_trade_result_values, 0,
           sizeof(g_beedle_trade_result_values));
    g_beedle_trade_result_next = 0u;
    (void)snprintf(g_server_address, sizeof(g_server_address), "%s", address);
    g_server_port = port;
    g_client_hello = *hello;
    g_client_hello_valid = true;
    g_slot = hello->slot;
    atomic_store_explicit(&g_connection_generation,
                          ready.connection_generation, memory_order_release);
    g_next_frame = 0;
    g_have_cached_frame = false;
    g_have_outgoing = false;
    memset(&g_input_event_queue, 0, sizeof(g_input_event_queue));
    g_input_event_queue_initialized = false;
    g_input_event_queue_full = false;
    memset(&g_network_frame, 0, sizeof(g_network_frame));
    memset(g_world_event_result_ids, 0, sizeof(g_world_event_result_ids));
    memset(g_world_event_result_values, 0,
           sizeof(g_world_event_result_values));
    g_world_event_result_next = 0u;
    memset(&g_pending_input, 0, sizeof(g_pending_input));
    memset(&g_pending_transform, 0, sizeof(g_pending_transform));
    memset(&g_pending_pose, 0, sizeof(g_pending_pose));
    memset(&g_pending_progress, 0, sizeof(g_pending_progress));
    g_pending_hash = 0u;
    g_pending_simulator_ack = 0u;
    g_pending_player_actor_count = 0u;
    g_pending_player_actor_generation = 0u;
    g_next_player_actor_generation = 0u;
    g_next_player_actor_wire_sequence = 0u;
    g_player_actor_poll_pending = false;
    mailbox_lock();
    memset(g_pending_world_events, 0, sizeof(g_pending_world_events));
    g_pending_world_event_count = 0u;
    g_next_world_event_id = 1u;
    if (!client_queue_beedle_replay_locked()) {
        mailbox_unlock();
        g_last_error = "durable Beedle awards exceed the pending event queue";
        goto fail;
    }
    if (!client_queue_tbox_replay_locked()) {
        mailbox_unlock();
        g_last_error = "durable TBOX receipts exceed the pending event queue";
        goto fail;
    }
    mailbox_unlock();
    g_suppress_input_until_neutral = false;
    atomic_store_explicit(&g_reconnect_in_progress, false,
                          memory_order_release);
    if (!set_timeouts(g_socket, BLUEWAKE_COOP_FRAME_TIMEOUT_MS)) goto fail;
    atomic_store(&g_worker_failed, false);
    atomic_store(&g_worker_running, true);
#if defined(_WIN32)
    g_network_thread = CreateThread(NULL, 0u, network_worker, NULL, 0u, NULL);
    if (g_network_thread == NULL) goto fail;
#else
    if (pthread_create(&g_network_thread, NULL, network_worker, NULL) != 0) goto fail;
    g_network_thread_started = true;
#endif
    return true;

fail:
    bluewake_coop_client_stop();
    return false;
}

bool bluewake_coop_client_publish_actors(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count) {
    if ((actor_count != 0u && actors == NULL) ||
        actor_count > BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS) {
        g_last_error = "player actor snapshot exceeds the bounded poll limit";
        return false;
    }
    uint16_t valid_count = 0u;
    uint64_t actor_ids[BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS];
    uint64_t varying_bytes = 0u;
    for (; valid_count < actor_count; ++valid_count) {
        if (!bluewake_coop_actor_snapshot_valid(&actors[valid_count]))
            break;
        actor_ids[valid_count] = actors[valid_count].actor_id;
        if (valid_count != 0u)
            varying_bytes |= actor_ids[valid_count] ^ actor_ids[0];
    }
    // Sort copied IDs so radix passes read contiguous data rather than
    // repeatedly dereferencing snapshots. Constant byte positions cannot
    // distinguish IDs, so omit those passes. This remains an exact check over
    // all 64 bits without hash collisions or quadratic scans. Only sort the
    // valid prefix to preserve duplicate-before-invalid error precedence.
    if (valid_count > 1u) {
        uint64_t scratch[BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS];
        uint16_t buckets[256];
        uint64_t* sorted = actor_ids;
        uint64_t* output = scratch;
        for (unsigned byte = 0u; byte < sizeof(uint64_t); ++byte) {
            const unsigned shift = byte * 8u;
            if (((varying_bytes >> shift) & UINT64_C(0xFF)) == 0u)
                continue;
            memset(buckets, 0, sizeof(buckets));
            for (uint16_t i = 0u; i < valid_count; ++i)
                ++buckets[(uint8_t)(sorted[i] >> shift)];
            uint16_t offset = 0u;
            for (unsigned bucket = 0u; bucket < 256u; ++bucket) {
                const uint16_t count = buckets[bucket];
                buckets[bucket] = offset;
                offset = (uint16_t)(offset + count);
            }
            for (uint16_t i = 0u; i < valid_count; ++i) {
                const uint8_t bucket =
                    (uint8_t)(sorted[i] >> shift);
                output[buckets[bucket]++] = sorted[i];
            }
            uint64_t* const next = sorted;
            sorted = output;
            output = next;
        }
        for (uint16_t i = 1u; i < valid_count; ++i) {
            if (sorted[i - 1u] == sorted[i]) {
                g_last_error =
                    "player actor snapshot contains duplicate actor IDs";
                return false;
            }
        }
    }
    if (valid_count != actor_count) {
        g_last_error = "player actor snapshot failed protocol validation";
        return false;
    }
    if (!bluewake_coop_client_connected()) {
        g_last_error = "player actor snapshot requested without a connected client";
        return false;
    }
    if (!mailbox_try_lock_bounded()) {
        g_last_error = "player actor snapshot queue is busy; poll was not queued";
        return false;
    }
    if (g_next_player_actor_generation == UINT64_MAX) {
        mailbox_unlock();
        g_last_error = "player actor snapshot generation exhausted";
        return false;
    }
    if (actor_count != 0u)
        memcpy(g_pending_player_actors, actors,
               (size_t)actor_count * sizeof(g_pending_player_actors[0]));
    // Actor snapshots are state, not events: when the worker hasn't sent the
    // older snapshot yet, retain only the newest view. The worker's sequence
    // check when clearing the mailbox preserves this replacement if it raced
    // with an in-flight send.
    g_pending_player_actor_count = actor_count;
    g_pending_player_actor_generation = g_next_player_actor_generation++;
    g_player_actor_poll_pending = true;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_simulator_connect(const char* address, uint16_t port,
                                     const uint8_t session_token[16],
                                     const uint8_t game_build_id[32],
                                     uint8_t simulator_shard) {
    g_last_error = "could not connect the headless simulator to the server";
    if (address == NULL || address[0] == '\0' || port == 0u ||
        session_token == NULL || game_build_id == NULL ||
        simulator_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS ||
        g_simulator_socket != BW_INVALID_SOCKET)
        return false;
#if defined(_WIN32)
    WSADATA winsock;
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0)
        return false;
    g_simulator_winsock_started = true;
#endif
    char service[6];
    (void)snprintf(service, sizeof(service), "%u", (unsigned)port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    struct addrinfo* results = NULL;
    if (getaddrinfo(address, service, &hints, &results) != 0)
        goto simulator_fail;
    for (struct addrinfo* item = results; item != NULL; item = item->ai_next) {
        BwSocket candidate = socket(item->ai_family, item->ai_socktype,
                                    item->ai_protocol);
        if (candidate == BW_INVALID_SOCKET)
            continue;
        if (connect(candidate, item->ai_addr, (int)item->ai_addrlen) == 0 &&
            set_timeouts(candidate, BLUEWAKE_COOP_STARTUP_TIMEOUT_MS)) {
            const int no_delay = 1;
            (void)setsockopt(candidate, IPPROTO_TCP, TCP_NODELAY,
                             (const char*)&no_delay, sizeof(no_delay));
            g_simulator_socket = candidate;
            break;
        }
        close_socket(candidate);
    }
    freeaddrinfo(results);
    if (g_simulator_socket == BW_INVALID_SOCKET)
        goto simulator_fail;

    BlueWakeCoopHello hello = {0};
    hello.slot = BLUEWAKE_COOP_SIMULATOR_SLOT;
    hello.simulator_shard = simulator_shard;
    memcpy(hello.session_token, session_token, sizeof(hello.session_token));
    memcpy(hello.game_build_id, game_build_id, sizeof(hello.game_build_id));
    uint8_t packet[BLUEWAKE_COOP_HELLO_PACKET_SIZE];
    if (bluewake_coop_encode_hello(packet, sizeof(packet), &hello) !=
            sizeof(packet) ||
        !send_all(g_simulator_socket, packet, sizeof(packet)))
        goto simulator_fail;

    uint8_t response[BLUEWAKE_COOP_READY_PACKET_SIZE];
    size_t response_size = 0u;
    BlueWakeCoopReady ready;
    if (!recv_packet(g_simulator_socket, response, sizeof(response),
                     &response_size)) {
        g_last_error = "server closed before admitting the headless simulator";
        goto simulator_fail;
    }
    if (!bluewake_coop_decode_ready(response, response_size, &ready)) {
        BlueWakeCoopRejectReason reason;
        if (bluewake_coop_decode_reject(response, response_size, &reason))
            g_last_error = bluewake_coop_reject_reason_string(reason);
        else
            g_last_error = "server returned an invalid simulator admission response";
        goto simulator_fail;
    }
    if (ready.slot != BLUEWAKE_COOP_SIMULATOR_SLOT ||
        ready.player_count != BLUEWAKE_COOP_PLAYERS ||
        ready.connection_generation == 0u) {
        g_last_error = "server returned a mismatched simulator role";
        goto simulator_fail;
    }
    mailbox_lock();
    // Preserve historical one-shard-per-player behavior until the game loop
    // supplies its dynamically selected followed slot through the API.
    g_simulator_followed_player_slot = BLUEWAKE_COOP_SIMULATOR_SLOT;
    mailbox_unlock();
    if (!set_timeouts(g_simulator_socket, BLUEWAKE_COOP_FRAME_TIMEOUT_MS))
        goto simulator_fail;
    g_simulator_next_sequence = 0u;
    g_simulator_boat_owner_player = 0u;
    memset(g_simulator_input_event_acknowledged, 0,
           sizeof(g_simulator_input_event_acknowledged));
    memset(g_simulator_pig_hit_acknowledged, 0,
           sizeof(g_simulator_pig_hit_acknowledged));
    memset(g_simulator_pig_hit_ack_generation, 0,
           sizeof(g_simulator_pig_hit_ack_generation));
    g_simulator_poll_error[0] = '\0';
    g_simulator_publish_error[0] = '\0';
    atomic_store_explicit(&g_simulator_publish_failed, false,
                          memory_order_release);
    atomic_store_explicit(&g_simulator_failed, false, memory_order_release);
    atomic_store_explicit(&g_simulator_have_frame, false,
                          memory_order_release);
    if (!simulator_poll_socket(g_simulator_next_sequence, NULL, 0u, 0u,
                               &g_simulator_frame)) {
        g_last_error = g_simulator_poll_error[0] != '\0'
            ? g_simulator_poll_error
            : "headless simulator could not receive its initial server snapshot";
        goto simulator_fail;
    }
    ++g_simulator_next_sequence;
    atomic_store_explicit(&g_simulator_have_frame, true,
                          memory_order_release);
    atomic_store_explicit(&g_simulator_worker_running, true,
                          memory_order_release);
#if defined(_WIN32)
    g_simulator_thread = CreateThread(NULL, 0u, simulator_network_worker,
                                      NULL, 0u, NULL);
    if (g_simulator_thread == NULL)
        goto simulator_fail;
#else
    if (pthread_create(&g_simulator_thread, NULL,
                       simulator_network_worker, NULL) != 0)
        goto simulator_fail;
    g_simulator_thread_started = true;
#endif
    return true;

simulator_fail:
    bluewake_coop_simulator_stop();
    return false;
}

bool bluewake_coop_simulator_snapshot(BlueWakeCoopFrame* frame_out) {
    if (frame_out == NULL || g_simulator_socket == BW_INVALID_SOCKET ||
        atomic_load_explicit(&g_simulator_failed, memory_order_acquire) ||
        !atomic_load_explicit(&g_simulator_have_frame,
                              memory_order_acquire)) {
        g_last_error = "headless simulator is not connected";
        return false;
    }
    mailbox_lock();
    *frame_out = g_simulator_frame;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_simulator_publish_actors(
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count) {
    if (g_simulator_socket == BW_INVALID_SOCKET) {
        g_last_error = "headless simulator is not connected";
        return false;
    }
    if (atomic_load_explicit(&g_simulator_failed, memory_order_acquire)) {
        g_last_error = "headless simulator poll worker has failed";
        return false;
    }
    if (actor_count > BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES) {
        g_last_error = "actor snapshot exceeds the simulator entity limit";
        return false;
    }
    if (actors == NULL) {
        g_last_error = "actor snapshot pointer is null";
        return false;
    }
    if (actor_count == 0u) {
        mailbox_lock();
        g_simulator_outgoing_actor_count = 0u;
        mailbox_unlock();
        return true;
    }
    // Empty captures are complete scene snapshots only when the game loop
    // explicitly retired its previous scene cache. Ordinary per-frame capture
    // gaps never call this API with an empty array because actor state is
    // retained in the game-thread cache.
    static BlueWakeCoopSimulatorPoll validation;
    memset(&validation, 0, sizeof(validation));
    validation.actor_count = actor_count;
    if (actor_count != 0u)
        memcpy(validation.actors, actors,
               (size_t)actor_count * sizeof(validation.actors[0]));
    uint16_t valid_count = 0u;
    for (; valid_count < actor_count; ++valid_count) {
        const BlueWakeCoopActorSnapshot* actor =
            &validation.actors[valid_count];
        validation.kamome_target_count +=
            actor->kamome_target_valid != 0u ||
            actor->kamome_forward_target_valid != 0u ||
            actor->pig_target_valid != 0u ||
            actor->pig_feed_bait_actor_id != 0u;
        if (!bluewake_coop_actor_snapshot_valid(actor)) {
            snprintf(g_simulator_publish_error,
                     sizeof(g_simulator_publish_error),
                     "actor snapshot entry %u is invalid "
                     "(id=%016llX profile=0x%04X revision=%u "
                     "active=%u stage=%.8s room=%d flags=0x%02X)",
                     (unsigned)valid_count,
                     (unsigned long long)actor->actor_id,
                     (unsigned)actor->profile_name,
                     (unsigned)actor->revision, (unsigned)actor->active,
                     (const char*)actor->stage_name, (int)actor->room,
                     (unsigned)actor->state_flags);
            break;
        }
    }
    // Keep the historical error precedence: a duplicate in the valid prefix
    // is reported before an invalid later entry. The common valid path uses
    // the same exact radix check as assembled actor frames instead of doing
    // an O(n^2) scan on every simulator retrace.
    if (!bluewake_coop_actor_ids_unique(validation.actors, valid_count)) {
        // Preserve the useful pair of source indices in the error message.
        // This quadratic search is reached only for a rejected snapshot.
        for (uint16_t i = 0u; i < valid_count; ++i) {
            for (uint16_t previous = 0u; previous < i; ++previous) {
                if (validation.actors[previous].actor_id !=
                    validation.actors[i].actor_id)
                    continue;
                snprintf(g_simulator_publish_error,
                         sizeof(g_simulator_publish_error),
                         "actor snapshot entries %u and %u duplicate id %016llX",
                         (unsigned)previous, (unsigned)i,
                         (unsigned long long)
                             validation.actors[i].actor_id);
                atomic_store_explicit(&g_simulator_publish_failed, true,
                                      memory_order_release);
                return false;
            }
        }
    }
    if (valid_count != actor_count) {
        atomic_store_explicit(&g_simulator_publish_failed, true,
                              memory_order_release);
        return false;
    }
    uint8_t packet[BLUEWAKE_COOP_SIMULATOR_POLL_MAX_PACKET_SIZE];
    if (bluewake_coop_encode_simulator_poll(packet, sizeof(packet),
                                             &validation) == 0u) {
        g_last_error = "simulator poll failed packet-size or header validation";
        return false;
    }
    mailbox_lock();
    if (actor_count != 0u) {
        g_simulator_outgoing_actor_count = actor_count;
        memcpy(g_simulator_outgoing_actors, actors,
               (size_t)actor_count * sizeof(g_simulator_outgoing_actors[0]));
    }
    mailbox_unlock();
    return true;
}

bool bluewake_coop_simulator_publish_boat_owner(uint8_t owner_player) {
    if (g_simulator_socket == BW_INVALID_SOCKET ||
        atomic_load_explicit(&g_simulator_failed, memory_order_acquire) ||
        owner_player > BLUEWAKE_COOP_PLAYERS)
        return false;
    mailbox_lock();
    g_simulator_boat_owner_player = owner_player;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_simulator_set_followed_player_slot(uint8_t player_slot) {
    if ((player_slot >= BLUEWAKE_COOP_PLAYERS &&
         player_slot != BLUEWAKE_COOP_SIMULATOR_SLOT) ||
        g_simulator_socket == BW_INVALID_SOCKET ||
        atomic_load_explicit(&g_simulator_failed, memory_order_acquire))
        return false;
    mailbox_lock();
    g_simulator_followed_player_slot = player_slot;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_simulator_acknowledge_input_events(
    uint8_t player_slot, uint64_t sequence) {
    if (player_slot >= BLUEWAKE_COOP_PLAYERS ||
        g_simulator_socket == BW_INVALID_SOCKET ||
        atomic_load_explicit(&g_simulator_failed, memory_order_acquire))
        return false;
    mailbox_lock();
    if (sequence < g_simulator_input_event_acknowledged[player_slot]) {
        mailbox_unlock();
        return false;
    }
    g_simulator_input_event_acknowledged[player_slot] = sequence;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_simulator_acknowledge_pig_hits(
    uint8_t player_slot, uint64_t connection_generation,
    uint64_t event_id) {
    if (player_slot >= BLUEWAKE_COOP_PLAYERS ||
        connection_generation == 0u || event_id == 0u ||
        g_simulator_socket == BW_INVALID_SOCKET ||
        atomic_load_explicit(&g_simulator_failed, memory_order_acquire))
        return false;
    mailbox_lock();
    if (g_simulator_pig_hit_ack_generation[player_slot] !=
        connection_generation) {
        g_simulator_pig_hit_ack_generation[player_slot] =
            connection_generation;
        g_simulator_pig_hit_acknowledged[player_slot] = 0u;
    }
    if (event_id < g_simulator_pig_hit_acknowledged[player_slot]) {
        mailbox_unlock();
        return false;
    }
    g_simulator_pig_hit_acknowledged[player_slot] = event_id;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_simulator_connected(void) {
    return g_simulator_socket != BW_INVALID_SOCKET &&
        !atomic_load_explicit(&g_simulator_failed, memory_order_acquire);
}

void bluewake_coop_simulator_stop(void) {
    atomic_store_explicit(&g_simulator_worker_running, false,
                          memory_order_release);
    if (g_simulator_socket != BW_INVALID_SOCKET) {
#if defined(_WIN32)
        (void)shutdown(g_simulator_socket, SD_BOTH);
#else
        (void)shutdown(g_simulator_socket, SHUT_RDWR);
#endif
    }
#if defined(_WIN32)
    if (g_simulator_thread != NULL) {
        WaitForSingleObject(g_simulator_thread, INFINITE);
        CloseHandle(g_simulator_thread);
        g_simulator_thread = NULL;
    }
#else
    if (g_simulator_thread_started) {
        pthread_join(g_simulator_thread, NULL);
        g_simulator_thread_started = false;
    }
#endif
    close_socket(g_simulator_socket);
    g_simulator_socket = BW_INVALID_SOCKET;
#if defined(_WIN32)
    if (g_simulator_winsock_started) {
        WSACleanup();
        g_simulator_winsock_started = false;
    }
#endif
    atomic_store_explicit(&g_simulator_failed, false, memory_order_release);
    atomic_store_explicit(&g_simulator_have_frame, false,
                          memory_order_release);
    g_simulator_next_sequence = 0u;
    g_simulator_outgoing_actor_count = 0u;
    g_simulator_boat_owner_player = 0u;
    memset(g_simulator_input_event_acknowledged, 0,
           sizeof(g_simulator_input_event_acknowledged));
    memset(g_simulator_pig_hit_acknowledged, 0,
           sizeof(g_simulator_pig_hit_acknowledged));
    memset(g_simulator_pig_hit_ack_generation, 0,
           sizeof(g_simulator_pig_hit_ack_generation));
}

const char* bluewake_coop_client_last_error(void) {
    if (atomic_load_explicit(&g_simulator_publish_failed,
                             memory_order_acquire) &&
        g_simulator_publish_error[0] != '\0')
        return g_simulator_publish_error;
    // Preserve the network worker's specific failure across the game-thread
    // publish/snapshot path. The failed flag is released only after the
    // worker writes this buffer, so an acquire read is safe once polling ends.
    if (atomic_load_explicit(&g_simulator_failed, memory_order_acquire) &&
        g_simulator_poll_error[0] != '\0')
        return g_simulator_poll_error;
    return g_last_error;
}

bool bluewake_coop_client_exchange(uint64_t host_frame,
                                   const BlueWakeCoopInput* local_input,
                                   const BlueWakeCoopTransform* local_transform,
                                   uint64_t game_info_hash,
                                   const BlueWakeCoopPose* local_pose,
                                   const BlueWakeCoopProgress* local_progress,
                                   uint8_t boat_owner_player,
                                   BlueWakeCoopFrame* frame_out) {
    const bool profile_enabled = client_exchange_profile_enabled();
    if (local_input == NULL || local_transform == NULL || local_pose == NULL ||
        local_progress == NULL || frame_out == NULL ||
        (boat_owner_player > BLUEWAKE_COOP_PLAYERS &&
         boat_owner_player != BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED)) {
        g_last_error = "frame exchange requested without a connected client or complete state";
        return false;
    }
    /* Keep this tiny authoritative claim fresh even when the bounded
     * game-thread mailbox lock is busy. Otherwise the network worker can
     * resend an old owner-zero dismount while Link is still aboard. */
    atomic_store_explicit(&g_pending_boat_owner_player, boat_owner_player,
                          memory_order_release);
    // During the bounded reconnect handshake, keep the local game ticking but
    // publish no buttons, edge events, or world actions. Save only the latest
    // continuous state so the new connection starts from a clean baseline.
    if (atomic_load_explicit(&g_reconnect_in_progress, memory_order_acquire)) {
        BlueWakeCoopFrame local_frame = {0};
        local_frame.frame = host_frame;
        local_frame.players[g_slot] = *local_input;
        local_frame.transforms[g_slot] = *local_transform;
        local_frame.poses[g_slot] = *local_pose;
        local_frame.game_info_hashes[g_slot] = game_info_hash;
        if (mailbox_try_lock_bounded()) {
            memset(&g_pending_input, 0, sizeof(g_pending_input));
            g_pending_transform = *local_transform;
            g_pending_pose = *local_pose;
            g_pending_progress = *local_progress;
            g_pending_hash = game_info_hash;
            g_pending_simulator_ack = 0u;
            mailbox_unlock();
        }
        g_last_host_frame = host_frame;
        g_have_cached_frame = true;
        g_cached_frame = local_frame;
        *frame_out = local_frame;
        return true;
    }
    if (g_socket == BW_INVALID_SOCKET) {
        g_last_error = "co-op client is disconnected";
        return false;
    }
    if (g_have_cached_frame && host_frame == g_last_host_frame &&
        !atomic_load_explicit(&g_worker_failed, memory_order_acquire)) {
        *frame_out = g_cached_frame;
        return true;
    }
    if (g_have_cached_frame && host_frame < g_last_host_frame) {
        g_last_error = "local game retrace moved backwards during the session";
        return false;
    }
    // Only short memory copies occur on the game thread. Socket waits and
    // network pacing belong exclusively to network_worker.
    const uint64_t profile_call_start_ns = profile_enabled
        ? client_now_ns() : 0u;
    const bool mailbox_locked = mailbox_try_lock_bounded();
    const uint64_t profile_lock_end_ns = profile_enabled
        ? client_now_ns() : 0u;
    if (!mailbox_locked) {
        // The last remote snapshot belongs to the game thread. Do not block
        // this retrace; publish its local state on a later tick when the
        // worker releases the mailbox.
        if (g_have_cached_frame)
            *frame_out = g_cached_frame;
        else
            memset(frame_out, 0, sizeof(*frame_out));
        frame_out->frame = host_frame;
        frame_out->players[g_slot] = *local_input;
        frame_out->transforms[g_slot] = *local_transform;
        frame_out->poses[g_slot] = *local_pose;
        frame_out->game_info_hashes[g_slot] = game_info_hash;
        g_last_host_frame = host_frame;
        g_have_cached_frame = true;
        const uint64_t profile_cache_start_ns = profile_enabled
            ? client_now_ns() : 0u;
        g_cached_frame = *frame_out;
        if (profile_enabled) {
            const uint64_t profile_end_ns = client_now_ns();
            client_exchange_profile_record(
                profile_call_start_ns, profile_lock_end_ns, 0u,
                profile_end_ns - profile_cache_start_ns, profile_end_ns,
                g_network_frame.actor_count,
                g_network_frame.world_object_count, true);
        }
        return true;
    }
    if (!g_input_event_queue_initialized) {
        uint16_t sampled_buttons = local_input->buttons;
        if (g_suppress_input_until_neutral) {
            sampled_buttons = 0u;
            if (local_input->buttons == 0u)
                g_suppress_input_until_neutral = false;
        }
        if (!bluewake_coop_input_events_init(&g_input_event_queue,
                sampled_buttons, 1u)) {
            mailbox_unlock();
            g_last_error = "could not initialize player input-event queue";
            return false;
        }
        g_input_event_queue_initialized = true;
    }
    uint16_t sampled_buttons = local_input->buttons;
    if (g_suppress_input_until_neutral) {
        sampled_buttons = 0u;
        if (local_input->buttons == 0u)
            g_suppress_input_until_neutral = false;
    }
    (void)bluewake_coop_input_events_sample(&g_input_event_queue,
                                             sampled_buttons);
    g_input_event_queue_full =
        bluewake_coop_input_events_count(&g_input_event_queue) ==
            BLUEWAKE_COOP_INPUT_EVENT_CAPACITY;
    BlueWakeCoopInput input_with_events = *local_input;
    input_with_events.buttons = sampled_buttons;
    const size_t queued_count = bluewake_coop_input_events_count(
        &g_input_event_queue);
    input_with_events.event_count = (uint8_t)(queued_count <
            BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY
        ? queued_count : BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY);
    memset(input_with_events.events, 0, sizeof(input_with_events.events));
    for (uint8_t i = 0u; i < input_with_events.event_count; ++i)
        (void)bluewake_coop_input_events_get(&g_input_event_queue, i,
                                              &input_with_events.events[i]);
    g_pending_input = input_with_events;
    g_pending_transform = *local_transform;
    g_pending_pose = *local_pose;
    g_pending_progress = *local_progress;
    g_pending_hash = game_info_hash;
    // The game thread acknowledges only the newest simulator snapshot it
    // consumes; a paused/slow client therefore retains deletion tombstones.
    g_pending_simulator_ack = g_network_frame.simulator_sequence;
    g_have_outgoing = true;
    const uint64_t profile_frame_copy_start_ns = profile_enabled
        ? client_now_ns() : 0u;
    *frame_out = g_network_frame;
    const uint64_t profile_frame_copy_end_ns = profile_enabled
        ? client_now_ns() : 0u;
    mailbox_unlock();
    // The owner sees its current input and pose immediately, rather than
    // waiting for its own delayed network echo.
    frame_out->frame = host_frame;
    frame_out->players[g_slot] = input_with_events;
    frame_out->transforms[g_slot] = *local_transform;
    frame_out->poses[g_slot] = *local_pose;
    frame_out->game_info_hashes[g_slot] = game_info_hash;
    g_last_host_frame = host_frame;
    g_have_cached_frame = true;
    const uint64_t profile_cache_copy_start_ns = profile_enabled
        ? client_now_ns() : 0u;
    g_cached_frame = *frame_out;
    if (profile_enabled) {
        const uint64_t profile_end_ns = client_now_ns();
        client_exchange_profile_record(
            profile_call_start_ns, profile_lock_end_ns,
            profile_frame_copy_end_ns - profile_frame_copy_start_ns,
            profile_end_ns - profile_cache_copy_start_ns, profile_end_ns,
            g_network_frame.actor_count, g_network_frame.world_object_count,
            false);
    }
    return true;
}

bool bluewake_coop_client_connected(void) {
    return g_socket != BW_INVALID_SOCKET && !atomic_load(&g_worker_failed);
}

BlueWakeCoopWorldEventResult bluewake_coop_client_world_event_result(
    uint64_t event_id) {
    if (event_id == 0u) return BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN;
    BlueWakeCoopWorldEventResult result =
        BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN;
    // Hook callbacks run on the game thread; do not stall a game tick while
    // the network worker is descheduled inside the mailbox critical section.
    if (!mailbox_try_lock_bounded()) return result;
    for (uint8_t i = 0u; i < CLIENT_WORLD_EVENT_RESULT_HISTORY; ++i) {
        if (g_world_event_result_ids[i] == event_id) {
            result = (BlueWakeCoopWorldEventResult)
                g_world_event_result_values[i];
            break;
        }
    }
    mailbox_unlock();
    return result;
}

BlueWakeCoopWorldEventResult bluewake_coop_client_beedle_trade_result(
    uint64_t operation_id) {
    if (operation_id == 0u)
        return BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN;
    BlueWakeCoopWorldEventResult result =
        BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN;
    if (!mailbox_try_lock_bounded()) return result;
    for (uint8_t i = 0u; i < CLIENT_WORLD_EVENT_RESULT_HISTORY; ++i) {
        if (g_beedle_trade_result_operations[i] != operation_id)
            continue;
        result = (BlueWakeCoopWorldEventResult)
            g_beedle_trade_result_values[i];
        break;
    }
    mailbox_unlock();
    return result;
}

bool bluewake_coop_client_beedle_trade_phase(
    uint64_t operation_id, BlueWakeCoopBeedleTradePhase* phase_out) {
    if (operation_id == 0u || phase_out == NULL ||
        !mailbox_try_lock_bounded())
        return false;
    BlueWakeCoopBeedleTradePhase phase;
    const bool found = bluewake_coop_beedle_outbox_get_trade_phase(
        &g_beedle_outbox, operation_id, &phase);
    mailbox_unlock();
    if (found) *phase_out = phase;
    return found;
}

uint64_t bluewake_coop_client_connection_generation(void) {
    return atomic_load_explicit(&g_connection_generation,
                                memory_order_acquire);
}

bool bluewake_coop_client_input_events_full(void) {
    bool full;
    mailbox_lock();
    full = g_input_event_queue_full;
    mailbox_unlock();
    return full;
}

bool bluewake_coop_client_submit_world_event(
    const BlueWakeCoopWorldEvent* event) {
    return bluewake_coop_client_submit_world_event_with_id(event, NULL);
}

bool bluewake_coop_client_submit_world_event_with_id(
    const BlueWakeCoopWorldEvent* event, uint64_t* event_id_out) {
    if (event == NULL || !bluewake_coop_client_connected())
        return false;
    BlueWakeCoopWorldEvent queued = *event;
    queued.origin_slot = g_slot;
    mailbox_lock();
    if (g_pending_world_event_count >=
        sizeof(g_pending_world_events) / sizeof(g_pending_world_events[0])) {
        mailbox_unlock();
        return false;
    }
    if (queued.event_id == 0u) {
        if (g_next_world_event_id == 0u) {
            mailbox_unlock();
            return false;
        }
        queued.event_id = g_next_world_event_id++;
    }
    uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
    if (bluewake_coop_encode_world_event(validation, sizeof(validation),
                                         &queued) == 0u) {
        mailbox_unlock();
        return false;
    }
    g_pending_world_events[g_pending_world_event_count++] = queued;
    if (event_id_out != NULL) *event_id_out = queued.event_id;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_client_submit_tbox_reward_receipt(
    const BlueWakeCoopWorldEvent* event) {
    if (event == NULL ||
        (event->kind != BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT &&
         event->kind != BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT &&
         event->kind != BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT &&
         event->kind != BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT) ||
        !bluewake_coop_client_connected())
        return false;
    mailbox_lock();
    for (uint8_t i = 0u; i < g_pending_world_event_count; ++i) {
        const BlueWakeCoopWorldEvent* pending = &g_pending_world_events[i];
        if (pending->kind == event->kind &&
            pending->entity_id == event->entity_id &&
            pending->room == event->room && pending->value == event->value &&
            pending->observed_revision == event->observed_revision &&
            memcmp(pending->stage_name, event->stage_name,
                   sizeof(event->stage_name)) == 0) {
            mailbox_unlock();
            return true;
        }
    }
    if (g_pending_world_event_count >=
            sizeof(g_pending_world_events) / sizeof(g_pending_world_events[0]) ||
        g_next_world_event_id == 0u || g_next_world_event_id == UINT64_MAX) {
        mailbox_unlock();
        return false;
    }
    BlueWakeCoopTboxOutbox candidate = g_tbox_outbox;
    if (!bluewake_coop_tbox_outbox_append(&candidate, event) ||
        !client_tbox_outbox_persist(&candidate)) {
        mailbox_unlock();
        return false;
    }
    g_tbox_outbox = candidate;
    BlueWakeCoopWorldEvent queued = *event;
    queued.event_id = g_next_world_event_id++;
    queued.origin_slot = g_slot;
    uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
    if (bluewake_coop_encode_world_event(validation, sizeof(validation),
                                         &queued) == 0u) {
        mailbox_unlock();
        return false;
    }
    g_pending_world_events[g_pending_world_event_count++] = queued;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_client_submit_pickup_award_receipt(
    const BlueWakeCoopWorldEvent* event) {
    if (event == NULL ||
        event->kind != BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT ||
        !bluewake_coop_client_connected())
        return false;
    mailbox_lock();
    for (uint8_t i = 0u; i < g_pending_world_event_count; ++i) {
        const BlueWakeCoopWorldEvent* pending = &g_pending_world_events[i];
        if (pending->kind == event->kind &&
            pending->entity_id == event->entity_id &&
            pending->room == event->room && pending->value == event->value &&
            pending->observed_revision == event->observed_revision &&
            memcmp(pending->stage_name, event->stage_name,
                   sizeof(event->stage_name)) == 0) {
            mailbox_unlock();
            return true;
        }
    }
    if (g_pending_world_event_count >=
            sizeof(g_pending_world_events) / sizeof(g_pending_world_events[0]) ||
        g_next_world_event_id == 0u || g_next_world_event_id == UINT64_MAX) {
        mailbox_unlock();
        return false;
    }
    BlueWakeCoopTboxOutbox candidate = g_tbox_outbox;
    if (!bluewake_coop_tbox_outbox_append(&candidate, event) ||
        !client_tbox_outbox_persist(&candidate)) {
        mailbox_unlock();
        return false;
    }
    g_tbox_outbox = candidate;
    BlueWakeCoopWorldEvent queued = *event;
    queued.event_id = g_next_world_event_id++;
    queued.origin_slot = g_slot;
    uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
    if (bluewake_coop_encode_world_event(validation, sizeof(validation),
                                         &queued) == 0u) {
        mailbox_unlock();
        return false;
    }
    g_pending_world_events[g_pending_world_event_count++] = queued;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_client_submit_beedle_award(uint8_t positive_delta) {
    if (positive_delta == 0u || !bluewake_coop_client_connected())
        return false;
    mailbox_lock();
    if (g_pending_world_event_count >=
            sizeof(g_pending_world_events) / sizeof(g_pending_world_events[0]) ||
        g_next_world_event_id == 0u || g_next_world_event_id == UINT64_MAX) {
        mailbox_unlock();
        return false;
    }
    BlueWakeCoopBeedleOutbox candidate = g_beedle_outbox;
    BlueWakeCoopBeedleOperation operation;
    if (!bluewake_coop_beedle_outbox_append(
            &candidate, positive_delta, &operation)) {
        mailbox_unlock();
        return false;
    }
    BlueWakeCoopWorldEvent event = {0};
    event.event_id = g_next_world_event_id;
    event.entity_id = operation.operation_id;
    event.origin_slot = g_slot;
    event.kind = BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD;
    memcpy(event.stage_name, "Beedle", 6u);
    event.value = operation.delta;
    uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
    if (bluewake_coop_encode_world_event(validation, sizeof(validation),
                                         &event) == 0u ||
        !client_beedle_outbox_persist(&candidate)) {
        mailbox_unlock();
        return false;
    }
    // Publish to memory only after the operation ID and delta reached disk.
    g_beedle_outbox = candidate;
    ++g_next_world_event_id;
    g_pending_world_events[g_pending_world_event_count++] = event;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_client_submit_beedle_trade(
    uint8_t operation_kind, uint8_t item_id, uint8_t quantity,
    uint16_t message_id, uint16_t total_price,
    uint16_t pre_transaction_rupees, uint64_t* operation_id_out,
    uint64_t* event_id_out) {
    if (operation_kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) {
        g_last_error = "Beedle sale requires the unit-price submit API";
        return false;
    }
    return bluewake_coop_client_submit_beedle_trade_with_unit_price(
        operation_kind, item_id, quantity, message_id, total_price, 0u,
        pre_transaction_rupees, operation_id_out, event_id_out);
}

bool bluewake_coop_client_submit_beedle_trade_with_unit_price(
    uint8_t operation_kind, uint8_t item_id, uint8_t quantity,
    uint16_t message_id, uint16_t total_price, uint16_t unit_price,
    uint16_t pre_transaction_rupees, uint64_t* operation_id_out,
    uint64_t* event_id_out) {
    if ((operation_kind != BLUEWAKE_COOP_BEEDLE_OPERATION_BUY &&
         operation_kind != BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) ||
        (operation_kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL &&
         unit_price == 0u) ||
        !bluewake_coop_client_connected()) {
        g_last_error = "Beedle trade inputs are invalid or client is disconnected";
        return false;
    }
    mailbox_lock();
    if (g_pending_world_event_count + 1u >
            sizeof(g_pending_world_events) / sizeof(g_pending_world_events[0]) ||
        g_next_world_event_id == 0u ||
        g_next_world_event_id == UINT64_MAX) {
        mailbox_unlock();
        g_last_error = "Beedle trade event queue is full";
        return false;
    }
    for (uint8_t i = 0u; i < g_beedle_outbox.count; ++i) {
        const BlueWakeCoopBeedleOperation* pending =
            &g_beedle_outbox.operations[i];
        if (pending->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_BUY ||
            pending->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) {
            mailbox_unlock();
            g_last_error = "another Beedle transaction is still unresolved";
            return false;
        }
    }
    BlueWakeCoopBeedleOutbox candidate = g_beedle_outbox;
    BlueWakeCoopBeedleOperation operation;
    if (!bluewake_coop_beedle_outbox_append_transaction_with_unit_price(
            &candidate,
            (BlueWakeCoopBeedleOperationKind)operation_kind,
            item_id, quantity, message_id, total_price,
            unit_price, pre_transaction_rupees, &operation)) {
        mailbox_unlock();
        g_last_error = "Beedle trade outbox rejected transaction values";
        return false;
    }
    const bool sale = operation_kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL;
    const uint32_t after = sale
        ? (uint32_t)pre_transaction_rupees + total_price
        : pre_transaction_rupees >= total_price
            ? (uint32_t)pre_transaction_rupees - total_price : UINT32_MAX;
    if (after > 5000u) {
        mailbox_unlock();
        g_last_error = "Beedle trade result exceeds wallet bounds";
        return false;
    }
    BlueWakeCoopWorldEvent reserve = {0};
    reserve.event_id = g_next_world_event_id;
    reserve.entity_id = operation.operation_id;
    reserve.origin_slot = g_slot;
    reserve.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE;
    memcpy(reserve.stage_name, "Beedle", 6u);
    reserve.value = BLUEWAKE_COOP_BEEDLE_TRADE_VALUE_WITH_UNIT_PRICE(
        item_id, quantity, unit_price);
    reserve.source_parameters = BLUEWAKE_COOP_BEEDLE_TRADE_SOURCE(
        message_id, total_price);
    reserve.award_before_rupees = pre_transaction_rupees;
    uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
    if (bluewake_coop_encode_world_event(validation, sizeof(validation),
                                         &reserve) == 0u) {
        mailbox_unlock();
        g_last_error = "Beedle trade could not be encoded";
        return false;
    }
    if (!client_beedle_outbox_persist(&candidate)) {
        mailbox_unlock();
        g_last_error = "Beedle trade outbox could not be persisted";
        return false;
    }
    g_beedle_outbox = candidate;
    ++g_next_world_event_id;
    g_pending_world_events[g_pending_world_event_count++] = reserve;
    if (operation_id_out != NULL)
        *operation_id_out = operation.operation_id;
    if (event_id_out != NULL) *event_id_out = reserve.event_id;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_client_finish_beedle_trade(
    uint64_t operation_id, bool committed, uint64_t* event_id_out) {
    if (operation_id == 0u || !bluewake_coop_client_connected()) {
        g_last_error = "Beedle transaction is invalid or client is disconnected";
        return false;
    }
    mailbox_lock();
    BlueWakeCoopBeedleOutbox candidate = g_beedle_outbox;
    BlueWakeCoopBeedleOperation operation = {0};
    BlueWakeCoopBeedleTradePhase phase;
    bool found = false;
    for (uint8_t i = 0u; i < candidate.count; ++i) {
        if (candidate.operations[i].operation_id != operation_id) continue;
        operation = candidate.operations[i];
        found = true;
        break;
    }
    const BlueWakeCoopBeedleTradePhase requested_phase = committed
        ? BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_COMMIT_REQUESTED
        : BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED;
    if (!found || !bluewake_coop_beedle_outbox_get_trade_phase(
            &candidate, operation_id, &phase)) {
        mailbox_unlock();
        g_last_error = "Beedle transaction operation is not pending";
        return false;
    }
    if (phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING) {
        mailbox_unlock();
        g_last_error = "Beedle reservation has not been accepted yet";
        return false;
    }
    if (phase != BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED &&
        phase != requested_phase) {
        mailbox_unlock();
        g_last_error = "Beedle transaction already has a different outcome";
        return false;
    }
    for (uint8_t i = 0u; i < g_pending_world_event_count; ++i) {
        const BlueWakeCoopWorldEvent* pending = &g_pending_world_events[i];
        if (pending->kind != BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH ||
            pending->entity_id != operation_id)
            continue;
        if (event_id_out != NULL) *event_id_out = pending->event_id;
        mailbox_unlock();
        return true;
    }
    if (g_next_world_event_id == 0u || g_next_world_event_id == UINT64_MAX ||
        g_pending_world_event_count >=
            sizeof(g_pending_world_events) / sizeof(g_pending_world_events[0])) {
        mailbox_unlock();
        g_last_error = "Beedle trade event queue is full";
        return false;
    }
    const bool sale = operation.kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL;
    const uint32_t after = sale
        ? operation.pre_transaction_rupees + operation.price
        : operation.pre_transaction_rupees >= operation.price
            ? operation.pre_transaction_rupees - operation.price : UINT32_MAX;
    if (committed && after > 5000u) {
        mailbox_unlock();
        g_last_error = "Beedle trade result exceeds wallet bounds";
        return false;
    }
    if (phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED &&
        !bluewake_coop_beedle_outbox_set_trade_phase(
            &candidate, operation_id, requested_phase)) {
        mailbox_unlock();
        g_last_error = "Beedle outbox rejected the terminal trade phase";
        return false;
    }
    BlueWakeCoopWorldEvent finish = {0};
    finish.event_id = g_next_world_event_id;
    finish.entity_id = operation_id;
    finish.origin_slot = g_slot;
    finish.kind = BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH;
    memcpy(finish.stage_name, "Beedle", 6u);
    finish.value = committed ? 1u : 0u;
    finish.award_before_rupees =
        (uint16_t)operation.pre_transaction_rupees;
    finish.award_after_rupees = committed ? (uint16_t)after : 0u;
    uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
    if (bluewake_coop_encode_world_event(validation, sizeof(validation),
                                         &finish) == 0u) {
        mailbox_unlock();
        g_last_error = "Beedle finish event could not be encoded";
        return false;
    }
    if (!client_beedle_outbox_persist(&candidate)) {
        mailbox_unlock();
        g_last_error = "Beedle trade phase could not be persisted";
        return false;
    }
    g_beedle_outbox = candidate;
    client_clear_beedle_trade_result_locked(operation_id);
    ++g_next_world_event_id;
    g_pending_world_events[g_pending_world_event_count++] = finish;
    if (event_id_out != NULL) *event_id_out = finish.event_id;
    mailbox_unlock();
    return true;
}

static bool client_submit_bomb_transaction(
    uint64_t operation_id, bool reserve, bool committed,
    uint64_t before_sequence, uint8_t before_count,
    uint64_t after_sequence, uint8_t after_count,
    uint64_t* event_id_out) {
    if (operation_id == 0u || before_sequence == 0u || before_count == 0u ||
        !bluewake_coop_client_connected())
        return false;
    BlueWakeCoopWorldEvent event = {0};
    event.entity_id = operation_id;
    event.origin_slot = g_slot;
    event.kind = reserve ? BLUEWAKE_COOP_WORLD_BOMB_RESERVE
                         : BLUEWAKE_COOP_WORLD_BOMB_FINISH;
    memcpy(event.stage_name, "BOMB", 4u);
    event.award_before_sequence = before_sequence;
    event.award_before_resources[1] = before_count;
    if (!reserve) {
        event.value = committed ? 1u : 0u;
        event.award_after_sequence = after_sequence;
        event.award_after_resources[1] = after_count;
    }
    mailbox_lock();
    if (g_pending_world_event_count >=
            sizeof(g_pending_world_events) / sizeof(g_pending_world_events[0]) ||
        g_next_world_event_id == 0u || g_next_world_event_id == UINT64_MAX) {
        mailbox_unlock();
        return false;
    }
    event.event_id = g_next_world_event_id++;
    uint8_t validation[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
    if (bluewake_coop_encode_world_event(validation, sizeof(validation),
                                         &event) == 0u) {
        --g_next_world_event_id;
        mailbox_unlock();
        return false;
    }
    g_pending_world_events[g_pending_world_event_count++] = event;
    if (event_id_out != NULL) *event_id_out = event.event_id;
    mailbox_unlock();
    return true;
}

bool bluewake_coop_client_reserve_bomb(
    uint64_t operation_id, uint64_t before_inventory_sequence,
    uint8_t before_bomb_count, uint64_t* event_id_out) {
    return client_submit_bomb_transaction(operation_id, true, false,
        before_inventory_sequence, before_bomb_count, 0u, 0u, event_id_out);
}

bool bluewake_coop_client_finish_bomb(
    uint64_t operation_id, bool committed,
    uint64_t before_inventory_sequence, uint8_t before_bomb_count,
    uint64_t after_inventory_sequence, uint8_t after_bomb_count,
    uint64_t* event_id_out) {
    return client_submit_bomb_transaction(operation_id, false, committed,
        before_inventory_sequence, before_bomb_count,
        after_inventory_sequence, after_bomb_count, event_id_out);
}

bool bluewake_coop_client_wait_for_world_object(
    uint64_t entity_id, uint8_t kind,
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE], int8_t room,
    uint32_t timeout_ms, BlueWakeCoopWorldObject* object_out) {
    if (entity_id == 0u || kind == 0u || stage_name == NULL ||
        object_out == NULL ||
        !bluewake_coop_stage_name_valid(stage_name) ||
        !bluewake_coop_client_connected())
        return false;
    for (uint32_t elapsed = 0u;; ++elapsed) {
        mailbox_lock();
        for (uint16_t i = 0u; i < g_network_frame.world_object_count; ++i) {
            const BlueWakeCoopWorldObject* object =
                &g_network_frame.world_objects[i];
            if (object->entity_id == entity_id && object->kind == kind &&
                object->room == room &&
                memcmp(object->stage_name, stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0) {
                *object_out = *object;
                mailbox_unlock();
                return true;
            }
        }
        mailbox_unlock();
        if (elapsed >= timeout_ms || !bluewake_coop_client_connected())
            return false;
#if defined(_WIN32)
        Sleep(1u);
#else
        const struct timespec delay = {0, 1000000L};
        nanosleep(&delay, NULL);
#endif
    }
}

uint8_t bluewake_coop_client_slot(void) { return g_slot; }

void bluewake_coop_client_stop(void) {
    atomic_store_explicit(&g_reconnect_in_progress, false,
                          memory_order_release);
    atomic_store_explicit(&g_worker_running, false, memory_order_release);
    if (g_socket != BW_INVALID_SOCKET) {
#if defined(_WIN32)
        (void)shutdown(g_socket, SD_BOTH);
#else
        (void)shutdown(g_socket, SHUT_RDWR);
#endif
    }
#if defined(_WIN32)
    if (g_network_thread != NULL) {
        WaitForSingleObject(g_network_thread, INFINITE);
        CloseHandle(g_network_thread);
        g_network_thread = NULL;
    }
#else
    if (g_network_thread_started) {
        pthread_join(g_network_thread, NULL);
        g_network_thread_started = false;
    }
#endif
    close_socket(g_socket);
    g_socket = BW_INVALID_SOCKET;
    g_have_cached_frame = false;
    mailbox_lock();
    g_pending_world_event_count = 0u;
    g_pending_player_actor_count = 0u;
    g_player_actor_poll_pending = false;
    mailbox_unlock();
#if defined(_WIN32)
    if (g_winsock_started) {
        WSACleanup();
        g_winsock_started = false;
    }
#endif
}

void bluewake_coop_client_test_lock_mailbox(void) { mailbox_lock(); }
void bluewake_coop_client_test_unlock_mailbox(void) { mailbox_unlock(); }
