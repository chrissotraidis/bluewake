// SPDX-License-Identifier: GPL-3.0-or-later
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_client.h"
#include "coop_client_actor_ids.h"
#include "coop_beedle_outbox.h"
#include "coop_tbox_outbox.h"
#include "coop_actor_input.h"

// This focused executable's existing CMake target links only client/protocol;
// compile the two small dependency implementations here without changing its
// target list (the production BlueWake target compiles them normally).
#include "../runtime/host/src/coop_actor_input.c"
#include "../runtime/host/src/coop_input_events.c"

enum { kNetworkTimeoutMs = 5000 };

static SOCKET g_listener = INVALID_SOCKET;
static SOCKET g_simulator_listener = INVALID_SOCKET;
static SOCKET g_reject_listener = INVALID_SOCKET;
static BlueWakeCoopRejectReason g_reject_reason;
static bool g_reject_server_ok;
static HANDLE g_cache_probe_requested;
static HANDLE g_cache_probe_complete;
static HANDLE g_mailbox_held;
static HANDLE g_world_page_zero_sent;
static HANDLE g_world_page_one_allowed;
static HANDLE g_beedle_reserve_ack_sent;
static HANDLE g_beedle_finish_queued;
static bool g_cache_probe_ok;
static bool g_mock_server_ok;
static bool g_mock_simulator_ok;

static bool send_all(SOCKET socket_value, const uint8_t* bytes, size_t size);
static bool receive_packet(SOCKET socket_value, uint8_t* packet,
                           size_t capacity, size_t* packet_size);

static bool wait_for_beedle_phase(
    uint64_t operation_id, BlueWakeCoopBeedleTradePhase expected,
    DWORD timeout_ms) {
    const ULONGLONG deadline = GetTickCount64() + timeout_ms;
    do {
        BlueWakeCoopBeedleTradePhase phase;
        if (bluewake_coop_client_beedle_trade_phase(operation_id, &phase) &&
            phase == expected)
            return true;
        Sleep(1u);
    } while (GetTickCount64() < deadline);
    return false;
}

static DWORD WINAPI reject_server(void* unused) {
    (void)unused;
    SOCKET peer = accept(g_reject_listener, NULL, NULL);
    if (peer == INVALID_SOCKET)
        return 1u;
    uint8_t packet[BLUEWAKE_COOP_MAX_INPUT_PACKET_SIZE];
    size_t packet_size = 0u;
    BlueWakeCoopHello hello = {0};
    uint8_t reject[BLUEWAKE_COOP_REJECT_PACKET_SIZE];
    g_reject_server_ok = receive_packet(peer, packet, sizeof(packet),
            &packet_size) &&
        bluewake_coop_decode_hello(packet, packet_size, &hello) &&
        bluewake_coop_encode_reject(reject, sizeof(reject),
            g_reject_reason) == sizeof(reject) &&
        send_all(peer, reject, sizeof(reject));
    closesocket(peer);
    return g_reject_server_ok ? 0u : 1u;
}

static bool permanent_reject_fails_immediately(
    BlueWakeCoopRejectReason reason, const BlueWakeCoopHello* hello) {
    g_reject_listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_reject_listener == INVALID_SOCKET)
        return false;
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(g_reject_listener, (const struct sockaddr*)&address,
             sizeof(address)) == SOCKET_ERROR ||
        listen(g_reject_listener, 1) == SOCKET_ERROR)
        return false;
    int address_size = sizeof(address);
    if (getsockname(g_reject_listener, (struct sockaddr*)&address,
                    &address_size) == SOCKET_ERROR)
        return false;
    g_reject_reason = reason;
    g_reject_server_ok = false;
    HANDLE thread = CreateThread(NULL, 0u, reject_server, NULL, 0u, NULL);
    if (thread == NULL)
        return false;
    const ULONGLONG started = GetTickCount64();
    const bool rejected = !bluewake_coop_client_connect("127.0.0.1",
        ntohs(address.sin_port), hello);
    const ULONGLONG elapsed = GetTickCount64() - started;
    const bool server_done = WaitForSingleObject(thread,
        kNetworkTimeoutMs) == WAIT_OBJECT_0;
    CloseHandle(thread);
    closesocket(g_reject_listener);
    g_reject_listener = INVALID_SOCKET;
    return rejected && elapsed < 750u && server_done && g_reject_server_ok;
}

static DWORD WINAPI hold_client_mailbox_briefly(void* unused) {
    (void)unused;
    bluewake_coop_client_test_lock_mailbox();
    SetEvent(g_mailbox_held);
    Sleep(250u);
    bluewake_coop_client_test_unlock_mailbox();
    return 0u;
}

static bool send_all(SOCKET socket_value, const uint8_t* bytes, size_t size) {
    size_t offset = 0;
    while (offset < size) {
        const int sent = send(socket_value, (const char*)bytes + offset,
                              (int)(size - offset), 0);
        if (sent <= 0)
            return false;
        offset += (size_t)sent;
    }
    return true;
}

static bool receive_all(SOCKET socket_value, uint8_t* bytes, size_t size) {
    size_t offset = 0;
    while (offset < size) {
        const int received = recv(socket_value, (char*)bytes + offset,
                                  (int)(size - offset), 0);
        if (received <= 0)
            return false;
        offset += (size_t)received;
    }
    return true;
}

static bool receive_packet(SOCKET socket_value, uint8_t* packet,
                           size_t capacity, size_t* packet_size) {
    if (!receive_all(socket_value, packet, 8u) ||
        memcmp(packet, "BWCP", 4u) != 0)
        return false;
    const size_t size = 8u + ((size_t)packet[6] << 8) + packet[7];
    if (size > capacity || !receive_all(socket_value, packet + 8u, size - 8u))
        return false;
    *packet_size = size;
    return true;
}

static bool send_frame(SOCKET socket_value, uint64_t frame_index,
                       const BlueWakeCoopInput* owner_input,
                       const BlueWakeCoopProgress* progress) {
    static BlueWakeCoopFrame frame;
    memset(&frame, 0, sizeof(frame));
    frame.frame = frame_index;
    frame.players[1] = *owner_input;
    // The mock withholds the pickup receipt's terminal result across a
    // disconnect, then accepts its replay under a fresh event ID.
    frame.world_event_acknowledged[2] = frame_index >= 3u ? 3u :
        frame_index >= 2u ? 2u :
        frame_index >= 1u ? 1u : 0u;
    if (frame_index == 1u) {
        frame.world_event_result_id[2] = 1u;
        frame.world_event_result[2] =
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED;
    } else if (frame_index == 2u) {
        frame.world_event_result_id[2] = 2u;
        frame.world_event_result[2] =
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED;
    } else if (frame_index >= 3u) {
        // The transport ACK covers pickup receipt 3 and finish 4, but this
        // connection drops before the pickup receives a terminal result.
        frame.world_event_result_id[2] = 2u;
        frame.world_event_result[2] =
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED;
    }
    if (frame_index >= 1u) {
        frame.players[1].event_count = 1u;
        frame.players[1].events[0] = (BlueWakeCoopInputEvent){
            1u, 0x0200u, 0u, 0x1000u};
    }
    if (frame_index >= 2u)
        frame.input_event_acknowledged[2] = 1u;
    frame.transforms[1].active = 1u;
    frame.game_info_hashes[1] = UINT64_C(0x9988776655443300) + frame_index;
    memcpy(frame.transforms[1].stage_name, "Outset  ",
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    frame.poses[1].joint_count = 1u;
    frame.poses[1].matrices[0][0] = 0x3F800000u + (uint32_t)frame_index;
    frame.progress = *progress;
    frame.world_object_count = 1u;
    frame.world_objects[0].entity_id = 0xAA55u;
    frame.world_objects[0].revision = 1u;
    frame.world_objects[0].value = 0x355u;
    frame.world_objects[0].kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    frame.world_objects[0].room = 4;
    memcpy(frame.world_objects[0].stage_name, "Outset  ",
           BLUEWAKE_COOP_STAGE_NAME_SIZE);

    static uint8_t packet[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
    const size_t size = bluewake_coop_encode_frame(packet, sizeof(packet), &frame);
    return size != 0u && send_all(socket_value, packet, size);
}

static DWORD WINAPI mock_server(void* unused) {
    (void)unused;
    SOCKET peer = accept(g_listener, NULL, NULL);
    if (peer == INVALID_SOCKET)
        return 1u;
    DWORD timeout = kNetworkTimeoutMs;
    (void)setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO,
                     (const char*)&timeout, sizeof(timeout));

    bool ok = false;
    uint8_t packet[BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE];
    size_t packet_size = 0;
    BlueWakeCoopHello hello = {0};
    if (!receive_packet(peer, packet, sizeof(packet), &packet_size) ||
        !bluewake_coop_decode_hello(packet, packet_size, &hello) ||
        hello.slot != 2u)
        goto done;

    // Simulate an old connection still holding this player's slot. This is a
    // retryable admission rejection; the next handshake should be accepted.
    uint8_t occupied[BLUEWAKE_COOP_REJECT_PACKET_SIZE];
    if (bluewake_coop_encode_reject(occupied, sizeof(occupied),
            BLUEWAKE_COOP_REJECT_DUPLICATE_SLOT) != sizeof(occupied) ||
        !send_all(peer, occupied, sizeof(occupied)))
        goto done;
    closesocket(peer);
    peer = accept(g_listener, NULL, NULL);
    if (peer == INVALID_SOCKET)
        return 1u;
    (void)setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO,
                     (const char*)&timeout, sizeof(timeout));
    BlueWakeCoopHello retry_hello = {0};
    if (!receive_packet(peer, packet, sizeof(packet), &packet_size) ||
        !bluewake_coop_decode_hello(packet, packet_size, &retry_hello) ||
        retry_hello.slot != hello.slot ||
        memcmp(retry_hello.session_token, hello.session_token,
               sizeof(hello.session_token)) != 0)
        goto done;
    hello = retry_hello;

    BlueWakeCoopReady ready = {2u, BLUEWAKE_COOP_PLAYERS, 1u};
    memcpy(ready.campaign_id, "BW-CLIENT-TEST01", 16u);
    uint8_t ready_packet[BLUEWAKE_COOP_READY_PACKET_SIZE];
    if (bluewake_coop_encode_ready(ready_packet, sizeof(ready_packet), &ready) !=
            sizeof(ready_packet) ||
        !send_all(peer, ready_packet, sizeof(ready_packet)))
        goto done;

    BlueWakeCoopPlayerActorPoll actor_poll = {0};
    if (!receive_packet(peer, packet, sizeof(packet), &packet_size) ||
        !bluewake_coop_decode_player_actor_poll(packet, packet_size,
                                                 &actor_poll) ||
        actor_poll.sequence != 0u || actor_poll.actor_count != 1u ||
        actor_poll.actors[0].actor_id != UINT64_C(0xA11CE00000000001))
        goto done;


    for (uint64_t frame_index = 0u; frame_index < 5u; ++frame_index) {
        BlueWakeCoopInput input = {0};
        BlueWakeCoopTransform transform = {0};
        BlueWakeCoopPose pose = {0};
        BlueWakeCoopProgress progress = {0};
        uint64_t sequence = UINT64_MAX, hash = 0u;
        uint64_t simulator_ack = UINT64_MAX;
        uint8_t slot = UINT8_MAX;
        uint8_t boat_owner = UINT8_MAX;
        if (!receive_packet(peer, packet, sizeof(packet), &packet_size))
            goto done;
        if (frame_index == 0u) {
            BlueWakeCoopWorldEvent event = {0};
            if (!bluewake_coop_decode_world_event(packet, packet_size, &event) ||
                event.event_id != 1u || event.entity_id != 0xAA55u ||
                event.origin_slot != 2u || event.value != 0x55u ||
                !receive_packet(peer, packet, sizeof(packet), &packet_size))
                goto done;
        }
        if (frame_index == 1u) {
            BlueWakeCoopPlayerActorPoll latest_actor_poll = {0};
            if (!bluewake_coop_decode_player_actor_poll(
                    packet, packet_size, &latest_actor_poll) ||
                latest_actor_poll.sequence != 1u ||
                latest_actor_poll.actor_count != 1u ||
                latest_actor_poll.actors[0].actor_id !=
                    UINT64_C(0xA11CE00000000003) ||
                !receive_packet(peer, packet, sizeof(packet), &packet_size)) {
                fprintf(stderr, "coalesced actor poll mismatch: type=%u size=%zu sequence=%llu count=%u id=%llx\n",
                        packet_size > 5u ? (unsigned)packet[5] : 0u,
                        packet_size,
                        (unsigned long long)latest_actor_poll.sequence,
                        (unsigned)latest_actor_poll.actor_count,
                        (unsigned long long)(latest_actor_poll.actor_count != 0u
                            ? latest_actor_poll.actors[0].actor_id : 0u));
                goto done;
            }
            BlueWakeCoopWorldEvent retry = {0};
            if (!bluewake_coop_decode_world_event(packet, packet_size, &retry) ||
                retry.event_id != 1u || retry.entity_id != 0xAA55u ||
                retry.origin_slot != 2u || retry.value != 0x55u ||
                !receive_packet(peer, packet, sizeof(packet), &packet_size))
                goto done;
        }
        if (frame_index == 2u) {
            BlueWakeCoopWorldEvent reserve = {0};
            if (!bluewake_coop_decode_world_event(
                    packet, packet_size, &reserve) ||
                reserve.event_id != 2u ||
                reserve.kind !=
                    BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE ||
                reserve.origin_slot != 2u ||
                BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(reserve.value) != 0x31u ||
                BLUEWAKE_COOP_BEEDLE_TRADE_QUANTITY(reserve.value) != 1u ||
                !receive_packet(peer, packet, sizeof(packet), &packet_size))
                goto done;
        }
        if (frame_index == 3u) {
            BlueWakeCoopWorldEvent pickup = {0};
            if (!bluewake_coop_decode_world_event(packet, packet_size,
                    &pickup) || pickup.event_id != 3u ||
                pickup.kind != BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT ||
                pickup.entity_id != UINT64_C(0xBB66000000000001) ||
                pickup.origin_slot != 2u || pickup.value != 0x10u ||
                !receive_packet(peer, packet, sizeof(packet), &packet_size))
                goto done;
            if (!bluewake_coop_decode_input(packet, packet_size, &sequence,
                    &slot, &input, &transform, &hash, &pose, &progress,
                    &simulator_ack, &boat_owner) || sequence != frame_index ||
                slot != 2u)
                goto done;
            if (!send_frame(peer, frame_index, &input, &progress)) goto done;
            Sleep(150u);
            continue;
        }
        if (frame_index == 4u) {
            BlueWakeCoopWorldEvent pickup_retry = {0};
            if (!bluewake_coop_decode_world_event(
                    packet, packet_size, &pickup_retry) ||
                pickup_retry.event_id != 3u ||
                pickup_retry.entity_id != UINT64_C(0xBB66000000000001) ||
                pickup_retry.kind !=
                    BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT ||
                !receive_packet(peer, packet, sizeof(packet), &packet_size))
                goto done;
        }
        if (!bluewake_coop_decode_input(packet, packet_size, &sequence,
                                        &slot, &input, &transform, &hash, &pose,
                                        &progress, &simulator_ack,
                                        &boat_owner) ||
            sequence != frame_index || slot != 2u ||
            boat_owner != (frame_index == 0u ? 2u : 0u) ||
            input.buttons != (frame_index == 0u ? 0x1200u : 0x0200u) ||
            transform.active != 1u || pose.joint_count != 1u ||
            pose.matrices[0][0] != 0x41200000u || simulator_ack != 0u)
            goto done;
        if ((frame_index == 0u && input.event_count != 0u) ||
            (frame_index >= 1u && frame_index <= 2u &&
             (input.event_count != 1u || input.events[0].sequence != 1u ||
              input.events[0].buttons_released != 0x1000u)))
            goto done;
        if (frame_index == 3u && input.event_count != 0u)
            goto done;
        if (frame_index == 0u) {
            SetEvent(g_cache_probe_requested);
            if (WaitForSingleObject(g_cache_probe_complete, kNetworkTimeoutMs) !=
                WAIT_OBJECT_0) goto done;
        }
        if (!send_frame(peer, frame_index, &input, &progress)) goto done;
        if (frame_index == 2u) {
            SetEvent(g_beedle_reserve_ack_sent);
        }
        if (frame_index == 4u) {
            // Drop after a cumulative ACK for the pickup but before its exact
            // result; the client must replay the durable receipt on reconnect.
            ok = true;
            goto done;
        }
        Sleep(150u);
    }
    ok = true;

done:
    closesocket(peer);
    if (!ok)
        return 1u;

    // The client must rejoin with a new server generation and frame sequence
    // zero. The interrupted chest action and input edges must not be replayed.
    peer = accept(g_listener, NULL, NULL);
    if (peer == INVALID_SOCKET)
        return 1u;
    timeout = kNetworkTimeoutMs;
    (void)setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO,
                     (const char*)&timeout, sizeof(timeout));
    BlueWakeCoopHello reconnect_hello = {0};
    if (!receive_packet(peer, packet, sizeof(packet), &packet_size) ||
        !bluewake_coop_decode_hello(packet, packet_size, &reconnect_hello) ||
        reconnect_hello.slot != 2u ||
        memcmp(reconnect_hello.session_token, hello.session_token,
               sizeof(hello.session_token)) != 0)
        goto reconnect_done;
    BlueWakeCoopReady reconnect_ready = {2u, BLUEWAKE_COOP_PLAYERS, 2u};
    memcpy(reconnect_ready.campaign_id, "BW-CLIENT-TEST01", 16u);
    uint8_t reconnect_ready_packet[BLUEWAKE_COOP_READY_PACKET_SIZE];
    if (bluewake_coop_encode_ready(reconnect_ready_packet,
                                   sizeof(reconnect_ready_packet),
                                   &reconnect_ready) !=
            sizeof(reconnect_ready_packet) ||
        !send_all(peer, reconnect_ready_packet,
                  sizeof(reconnect_ready_packet))) {
        fprintf(stderr, "mock failed sending reconnect READY\n");
        goto reconnect_done;
    }
    BlueWakeCoopWorldEvent replayed_trade = {0};
    if (!receive_packet(peer, packet, sizeof(packet), &packet_size) ||
        !bluewake_coop_decode_world_event(packet, packet_size,
                                          &replayed_trade) ||
        replayed_trade.event_id != 1u || replayed_trade.entity_id != 1u ||
        replayed_trade.kind !=
            BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE ||
        replayed_trade.origin_slot != 2u ||
        !receive_packet(peer, packet, sizeof(packet), &packet_size)) {
        fprintf(stderr, "mock did not receive durable Beedle replay after reconnect\n");
        goto reconnect_done;
    }
    uint64_t sequence = UINT64_MAX, hash = 0u, simulator_ack = UINT64_MAX;
    uint8_t slot = UINT8_MAX;
    uint8_t boat_owner = UINT8_MAX;
    BlueWakeCoopInput input = {0};
    BlueWakeCoopTransform transform = {0};
    BlueWakeCoopPose pose = {0};
    BlueWakeCoopProgress progress = {0};
    if (!bluewake_coop_decode_input(packet, packet_size, &sequence, &slot,
            &input, &transform, &hash, &pose, &progress, &simulator_ack,
            &boat_owner) ||
        sequence != 0u || slot != 2u || input.buttons != 0u ||
        boat_owner != 0u ||
        input.event_count != 0u || transform.active != 1u ||
        pose.joint_count != 1u || progress.maximum_health != 12u) {
        fprintf(stderr, "reconnect baseline mismatch: seq=%llu slot=%u buttons=%04x events=%u transform=%u joints=%u hp=%u\n",
                (unsigned long long)sequence, (unsigned)slot, input.buttons,
                (unsigned)input.event_count, (unsigned)transform.active,
                (unsigned)pose.joint_count,
                (unsigned)progress.maximum_health);
        goto reconnect_done;
    }
    // The durable operation replays its reservation first. Its transport ACK
    // is nonterminal; the following finish event carries the actual result.
    BlueWakeCoopFrame reserve_ack_frame = {0};
    reserve_ack_frame.frame = 0u;
    reserve_ack_frame.world_event_acknowledged[2] = 1u;
    reserve_ack_frame.world_event_result_id[2] = 1u;
    reserve_ack_frame.world_event_result[2] =
        BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED;
    uint8_t trade_result_packet[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
    size_t trade_result_size = bluewake_coop_encode_frame(
        trade_result_packet, sizeof(trade_result_packet), &reserve_ack_frame);
    if (trade_result_size == 0u ||
        !send_all(peer, trade_result_packet, trade_result_size)) {
        fprintf(stderr, "mock could not send reservation ACK\n");
        goto reconnect_done;
    }
    BlueWakeCoopWorldEvent replayed_trade_finish = {0};
    if (!receive_packet(peer, packet, sizeof(packet), &packet_size) ||
        !bluewake_coop_decode_world_event(packet, packet_size,
            &replayed_trade_finish) || replayed_trade_finish.event_id != 2u ||
        replayed_trade_finish.entity_id != replayed_trade.entity_id ||
        replayed_trade_finish.kind !=
            BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH ||
        replayed_trade_finish.award_after_rupees != 450u ||
        !receive_packet(peer, packet, sizeof(packet), &packet_size)) {
        fprintf(stderr, "mock did not receive Beedle finish replay\n");
        goto reconnect_done;
    }
    if (!bluewake_coop_decode_input(packet, packet_size, &sequence, &slot,
            &input, &transform, &hash, &pose, &progress, &simulator_ack,
            &boat_owner) || sequence != 1u || slot != 2u) {
        fprintf(stderr, "replayed Beedle finish input frame mismatch\n");
        goto reconnect_done;
    }
    BlueWakeCoopFrame trade_result_frame = {0};
    trade_result_frame.frame = 1u;
    trade_result_frame.world_event_acknowledged[2] = 2u;
    trade_result_frame.world_event_result_id[2] = 2u;
    trade_result_frame.world_event_result[2] =
        BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED;
    trade_result_size = bluewake_coop_encode_frame(
        trade_result_packet, sizeof(trade_result_packet), &trade_result_frame);
    if (trade_result_size == 0u ||
        !send_all(peer, trade_result_packet, trade_result_size)) {
        fprintf(stderr, "mock could not send replay terminal result\n");
        goto reconnect_done;
    }
    // A distinct marker proves the client reconciled a snapshot from the new
    // connection rather than exposing its stale pre-disconnect cache. This
    // reconnect snapshot deliberately spans multiple bounded wire frames.
    static BlueWakeCoopFrame fresh;
    memset(&fresh, 0, sizeof(fresh));
    // The frame-2 snapshot below contains the terminal result for this receipt.
    fresh.players[1].buttons = 0x5A5Au;
    fresh.players[1].event_count = 1u;
    fresh.players[1].events[0] = (BlueWakeCoopInputEvent){
        1u, 0x0200u, 0u, 0x1000u};
    fresh.input_event_acknowledged[2] = 1u;
    fresh.transforms[1].active = 1u;
    memcpy(fresh.transforms[1].stage_name, "Outset  ",
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    fresh.poses[1].joint_count = 1u;
    fresh.poses[1].matrices[0][0] = 0x3F800001u;
    fresh.progress = progress;
    fresh.frame = 2u;
    fresh.world_event_acknowledged[2] = 3u;
    fresh.world_event_result_id[2] = 3u;
    fresh.world_event_result[2] =
        BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED;
    fresh.world_object_total_count =
        BLUEWAKE_COOP_WORLD_MAX_ENTITIES + 1u;
    fresh.world_object_page_count = 2u;
    fresh.world_object_count = BLUEWAKE_COOP_WORLD_MAX_ENTITIES;
    for (uint16_t i = 0u; i < fresh.world_object_count; ++i) {
        BlueWakeCoopWorldObject* object = &fresh.world_objects[i];
        object->entity_id = UINT64_C(0xA000000000000000) + i + 1u;
        object->revision = 1u;
        object->kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
        object->room = 4;
        object->value = i;
        memcpy(object->stage_name, "Outset  ",
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
    }
    // Consume frame 2's durable receipt and input before responding to that
    // frame. Sending the snapshot first would shift the mock one frame ahead.
    BlueWakeCoopWorldEvent replayed_pickup = {0};
    if (!receive_packet(peer, packet, sizeof(packet), &packet_size) ||
        !bluewake_coop_decode_world_event(packet, packet_size,
                                          &replayed_pickup) ||
        replayed_pickup.event_id != 3u ||
        replayed_pickup.kind != BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT ||
        replayed_pickup.entity_id != UINT64_C(0xBB66000000000001) ||
        replayed_pickup.origin_slot != 2u || replayed_pickup.value != 0x10u ||
        !receive_packet(peer, packet, sizeof(packet), &packet_size) ||
        !bluewake_coop_decode_input(packet, packet_size, &sequence, &slot,
            &input, &transform, &hash, &pose, &progress, &simulator_ack,
            &boat_owner) || sequence != 2u || slot != 2u ||
        input.event_count != 0u) {
        fprintf(stderr, "mock did not receive pickup replay with frame-2 input\n");
        goto reconnect_done;
    }
    static uint8_t fresh_packet[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
    size_t fresh_size = bluewake_coop_encode_frame(
        fresh_packet, sizeof(fresh_packet), &fresh);
    if (fresh_size == 0u || !send_all(peer, fresh_packet, fresh_size)) {
        fprintf(stderr, "mock could not send first reconnect page (size=%zu)\n",
                fresh_size);
        goto reconnect_done;
    }
    SetEvent(g_world_page_zero_sent);
    if (WaitForSingleObject(g_world_page_one_allowed,
                            kNetworkTimeoutMs) != WAIT_OBJECT_0)
        goto reconnect_done;
    fresh.world_object_page_index = 1u;
    fresh.world_object_count = 1u;
    fresh.world_objects[0].entity_id = 0xAA55u;
    fresh.world_objects[0].revision = 1u;
    fresh.world_objects[0].kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    fresh.world_objects[0].room = 4;
    fresh.world_objects[0].value = 0x355u;
    memcpy(fresh.world_objects[0].stage_name, "Outset  ",
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    fresh.world_objects[0].entity_id = 0xAA55u;
    fresh.world_objects[0].revision = 1u;
    fresh.world_objects[0].value = 0x355u;
    fresh.world_objects[0].kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    fresh.world_objects[0].room = 4;
    memcpy(fresh.world_objects[0].stage_name, "Outset  ",
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    fresh_size = bluewake_coop_encode_frame(
        fresh_packet, sizeof(fresh_packet), &fresh);
    if (fresh_size == 0u || !send_all(peer, fresh_packet, fresh_size)) {
        fprintf(stderr, "mock could not send second reconnect page (size=%zu)\n",
                fresh_size);
        goto reconnect_done;
    }
    // Subsequent replies are complete single-page snapshots.
    fresh.world_object_page_index = 0u;
    fresh.world_object_page_count = 1u;
    fresh.world_object_total_count = 1u;
    g_mock_server_ok = true;
    for (uint64_t next_sequence = 3u; next_sequence < 100u; ++next_sequence) {
        if (!receive_packet(peer, packet, sizeof(packet), &packet_size))
            break; // Client shutdown after observing the accepted receipt.
        if (!bluewake_coop_decode_input(packet, packet_size, &sequence, &slot,
                &input, &transform, &hash, &pose, &progress, &simulator_ack,
                &boat_owner) || sequence != next_sequence || slot != 2u ||
            input.event_count != 0u) {
            g_mock_server_ok = false;
            break;
        }
        fresh.frame = next_sequence;
        const size_t next_size = bluewake_coop_encode_frame(
            fresh_packet, sizeof(fresh_packet), &fresh);
        if (next_size == 0u || !send_all(peer, fresh_packet, next_size))
            break;
    }

reconnect_done:
    closesocket(peer);
    return g_mock_server_ok ? 0u : 1u;
}

static DWORD WINAPI mock_simulator_server(void* unused) {
    (void)unused;
    SOCKET peer = accept(g_simulator_listener, NULL, NULL);
    if (peer == INVALID_SOCKET)
        return 1u;
    DWORD timeout = kNetworkTimeoutMs;
    (void)setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO,
                     (const char*)&timeout, sizeof(timeout));
    static uint8_t packet[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
    size_t packet_size = 0u;
    BlueWakeCoopHello hello = {0};
    bool ok = receive_packet(peer, packet, sizeof(packet), &packet_size) &&
        bluewake_coop_decode_hello(packet, packet_size, &hello) &&
        hello.slot == BLUEWAKE_COOP_SIMULATOR_SLOT;
    BlueWakeCoopReady ready = {
        BLUEWAKE_COOP_SIMULATOR_SLOT, BLUEWAKE_COOP_PLAYERS, 7u};
    memcpy(ready.campaign_id, "BW-CLIENT-TEST01", 16u);
    uint8_t response[BLUEWAKE_COOP_READY_PACKET_SIZE];
    if (!ok || bluewake_coop_encode_ready(response, sizeof(response), &ready) !=
                   sizeof(response) || !send_all(peer, response, sizeof(response)))
        goto done;

    for (uint64_t sequence = 0u; sequence < 2u; ++sequence) {
        static BlueWakeCoopSimulatorPoll poll;
        memset(&poll, 0, sizeof(poll));
        if (!receive_packet(peer, packet, sizeof(packet), &packet_size) ||
            !bluewake_coop_decode_simulator_poll(packet, packet_size, &poll) ||
            poll.sequence != sequence ||
            (sequence == 0u && poll.actor_count != 0u) ||
            (sequence == 1u &&
             (poll.actor_count !=
                  BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES ||
              poll.actors[0].actor_id != UINT64_C(0xC001000000000001) ||
              poll.actors[poll.actor_count - 1u].actor_id !=
                  UINT64_C(0xC001000000000001) +
                      BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES - 1u ||
              poll.input_event_acknowledged[0] != 1u)))
            goto done;
        static BlueWakeCoopFrame frame;
        memset(&frame, 0, sizeof(frame));
        frame.frame = sequence;
        frame.actor_count = BLUEWAKE_COOP_ACTOR_MAX_ENTITIES;
        frame.actor_total_count = BLUEWAKE_COOP_ACTOR_MAX_ENTITIES;
        frame.actor_page_count = (uint16_t)(
            (frame.actor_count + BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES - 1u) /
            BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
        if (poll.actor_count != 0u)
            frame.actors[0] = poll.actors[0];
        for (uint16_t i = poll.actor_count != 0u ? 1u : 0u;
             i < frame.actor_count; ++i) {
            frame.actors[i].actor_id = UINT64_C(0xD000000000000000) + i;
            frame.actors[i].revision = 1u;
            frame.actors[i].profile_name = 0x2345u;
            memcpy(frame.actors[i].stage_name, "Outset  ",
                   BLUEWAKE_COOP_STAGE_NAME_SIZE);
            frame.actors[i].active = 1u;
        }
        frame.players[0].buttons = (uint16_t)(0x2200u + sequence);
        frame.players[3].buttons = (uint16_t)(0x3300u + sequence);
        frame.transforms[0].active = 1u;
        frame.transforms[3].active = 1u;
        memcpy(frame.transforms[0].stage_name, "Outset  ",
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        memcpy(frame.transforms[3].stage_name, "Outset  ",
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        frame.poses[0].joint_count = 1u;
        frame.poses[3].joint_count = 1u;
        frame.poses[0].matrices[0][0] = 0x3F000000u + (uint32_t)sequence;
        frame.poses[3].matrices[0][0] = 0x3F100000u + (uint32_t)sequence;
        const size_t size = bluewake_coop_encode_frame(
            packet, sizeof(packet), &frame);
        if (size == 0u || !send_all(peer, packet, size))
            goto done;
        for (uint16_t page = 1u; page < frame.actor_page_count; ++page) {
            frame.actor_page_index = page;
            const size_t page_size = bluewake_coop_encode_frame(
                packet, sizeof(packet), &frame);
            if (page_size == 0u || !send_all(peer, packet, page_size))
                goto done;
        }
    }
    ok = true;

done:
    g_mock_simulator_ok = ok;
    closesocket(peer);
    return ok ? 0u : 1u;
}

static bool expect_actor_poll_error(const BlueWakeCoopActorSnapshot* actors,
                                    uint16_t count, const char* expected) {
    if (!bluewake_coop_client_publish_actors(actors, count) &&
        strcmp(bluewake_coop_client_last_error(), expected) == 0)
        return true;
    fprintf(stderr, "actor poll validation: expected '%s', got '%s'\n",
            expected, bluewake_coop_client_last_error());
    return false;
}

static bool actor_poll_identity_validation(void) {
    static BlueWakeCoopActorSnapshot
        actors[BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS];
    const uint16_t count = BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS;
    const char* const disconnected =
        "player actor snapshot requested without a connected client";
    const char* const duplicate =
        "player actor snapshot contains duplicate actor IDs";
    const char* const invalid =
        "player actor snapshot failed protocol validation";
    for (uint16_t i = 0u; i < count; ++i) {
        actors[i].actor_id = ((uint64_t)i << 48) |
                             UINT64_C(0x0000123456789ABC);
        actors[i].revision = 1u;
        actors[i].profile_name = BLUEWAKE_COOP_TBOX_PROFILE;
        actors[i].active = 1u;
        memcpy(actors[i].stage_name, "Outset  ",
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
    }
    actors[0].actor_id = 0u;
    actors[0].profile_name = 0u;
    actors[0].active = 0u;
    actors[count - 1u].actor_id = UINT64_MAX;
    if (!expect_actor_poll_error(actors, count, disconnected) ||
        !expect_actor_poll_error(NULL, 0u, disconnected))
        return false;

    const BlueWakeCoopActorSnapshot last = actors[count - 1u];
    actors[count - 1u].actor_id = actors[1].actor_id;
    if (!expect_actor_poll_error(actors, count, duplicate))
        return false;
    actors[count - 1u] = actors[0];
    if (!expect_actor_poll_error(actors, count, duplicate))
        return false;
    actors[count - 1u] = last;

    actors[2].actor_id = actors[1].actor_id;
    actors[3].revision = 0u;
    if (!expect_actor_poll_error(actors, count, duplicate))
        return false;
    actors[2].actor_id = actors[4].actor_id;
    if (!expect_actor_poll_error(actors, count, invalid))
        return false;
    actors[3].revision = 1u;
    actors[2].actor_id = ((uint64_t)2u << 48) |
                          UINT64_C(0x0000123456789ABC);
    actors[0].active = 1u;
    if (!expect_actor_poll_error(actors, count, invalid))
        return false;
    actors[0].active = 0u;

    // Exercise the common-prefix case: only the low ID byte varies, so the
    // exact duplicate check can skip seven constant radix byte passes.
    actors[0].active = 1u;
    actors[0].profile_name = BLUEWAKE_COOP_TBOX_PROFILE;
    for (uint16_t i = 0u; i < 16u; ++i)
        actors[i].actor_id = UINT64_C(0xA1B2C3D4E5F60700) + i;
    if (!expect_actor_poll_error(actors, 16u, disconnected))
        return false;
    actors[15].actor_id = actors[4].actor_id;
    if (!expect_actor_poll_error(actors, 16u, duplicate))
        return false;
    actors[15].actor_id = UINT64_C(0xA1B2C3D4E5F6070F);
    actors[7].revision = 0u;
    if (!expect_actor_poll_error(actors, 16u, invalid))
        return false;
    actors[7].revision = 1u;

    if (!expect_actor_poll_error(actors, count, disconnected) ||
        !expect_actor_poll_error(actors, (uint16_t)(count + 1u),
            "player actor snapshot exceeds the bounded poll limit"))
        return false;
    puts("Player actor poll IDs validate at capacity, including zero and shared-bit identities: PASS");
    return true;
}

static bool assembled_actor_page_identity_validation(void) {
    static BlueWakeCoopActorSnapshot actors[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_ACTOR_MAX_ENTITIES; ++i)
        actors[i].actor_id = UINT64_C(0xA500000000000000) + i;
    const uint64_t first_id = actors[0].actor_id;
    const uint64_t next_page_id = actors[BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES].actor_id;
    if (!bluewake_coop_actor_ids_unique(actors,
                                       BLUEWAKE_COOP_ACTOR_MAX_ENTITIES) ||
        actors[0].actor_id != first_id ||
        actors[BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES].actor_id !=
            next_page_id)
        return false;
    // A duplicate on page two must be caught against the ID from page one;
    // validation must leave the assembled actor order untouched.
    actors[BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES].actor_id = first_id;
    const bool rejected = !bluewake_coop_actor_ids_unique(
        actors, BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES + 1u);
    const bool order_preserved = actors[0].actor_id == first_id &&
        actors[BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES].actor_id == first_id;
    if (!rejected || !order_preserved)
        return false;
    puts("Assembled actor IDs detect cross-page duplicates without reordering: PASS");
    return true;
}

static bool stable_player_identity_persistence(void) {
    char temp_directory[MAX_PATH] = {0};
    char identity_directory[MAX_PATH] = {0};
    char identity_path[MAX_PATH] = {0};
    const DWORD temp_length = GetTempPathA(
        (DWORD)sizeof(temp_directory), temp_directory);
    if (temp_length == 0u || temp_length >= sizeof(temp_directory) ||
        snprintf(identity_directory, sizeof(identity_directory),
            "%sbluewake-identity-%lu", temp_directory,
            (unsigned long)GetCurrentProcessId()) < 0 ||
        !CreateDirectoryA(identity_directory, NULL) ||
        _putenv_s("BLUEWAKE_COOP_IDENTITY_DIR", identity_directory) != 0)
        return false;

    uint8_t first[16], first_reload[16], second_slot[16];
    const bool created =
        bluewake_coop_client_load_or_create_identity(0u, first);
    const bool reloaded =
        bluewake_coop_client_load_or_create_identity(0u, first_reload);
    const bool isolated =
        bluewake_coop_client_load_or_create_identity(1u, second_slot);
    if (!created || !reloaded || !isolated ||
        memcmp(first, first_reload, sizeof(first)) != 0 ||
        memcmp(first, second_slot, sizeof(first)) == 0) {
        fprintf(stderr, "Stable player identity create/reload/slot isolation failed.\n");
        goto fail;
    }
    snprintf(identity_path, sizeof(identity_path), "%s\\player-1.identity",
             identity_directory);
    remove(identity_path);
    snprintf(identity_path, sizeof(identity_path), "%s\\player-2.identity",
             identity_directory);
    remove(identity_path);
    snprintf(identity_path, sizeof(identity_path), "%s\\player-3.identity",
             identity_directory);
    const HANDLE malformed = CreateFileA(identity_path, GENERIC_WRITE, 0,
        NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (malformed == INVALID_HANDLE_VALUE) goto fail;
    const uint8_t malformed_identity[15] = {1u};
    DWORD written = 0u;
    const bool malformed_written = WriteFile(malformed, malformed_identity,
        sizeof(malformed_identity), &written, NULL) &&
        written == sizeof(malformed_identity);
    CloseHandle(malformed);
    uint8_t rejected_output[16];
    memset(rejected_output, 0xA5, sizeof(rejected_output));
    if (!malformed_written ||
        bluewake_coop_client_load_or_create_identity(2u, rejected_output)) {
        fprintf(stderr, "Truncated identity file was not rejected.\n");
        goto fail;
    }
    const uint8_t zero_identity[16] = {0};
    const HANDLE zero_file = CreateFileA(identity_path, GENERIC_WRITE, 0,
        NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (zero_file == INVALID_HANDLE_VALUE) goto fail;
    written = 0u;
    const bool zero_written = WriteFile(zero_file, zero_identity,
        sizeof(zero_identity), &written, NULL) && written == sizeof(zero_identity);
    CloseHandle(zero_file);
    if (!zero_written ||
        bluewake_coop_client_load_or_create_identity(2u, rejected_output)) {
        fprintf(stderr, "Zero identity file was not rejected.\n");
        goto fail;
    }
    remove(identity_path);
    _putenv_s("BLUEWAKE_COOP_IDENTITY_DIR", "");
    if (!RemoveDirectoryA(identity_directory)) return false;
    puts("Stable player identities persist per slot and reject malformed files: PASS");
    return true;

fail:
    snprintf(identity_path, sizeof(identity_path), "%s\\player-1.identity",
             identity_directory);
    remove(identity_path);
    snprintf(identity_path, sizeof(identity_path), "%s\\player-2.identity",
             identity_directory);
    remove(identity_path);
    snprintf(identity_path, sizeof(identity_path), "%s\\player-3.identity",
             identity_directory);
    remove(identity_path);
    _putenv_s("BLUEWAKE_COOP_IDENTITY_DIR", "");
    RemoveDirectoryA(identity_directory);
    return false;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    WSADATA winsock;
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0)
        return 1;
    if (!stable_player_identity_persistence() ||
        !actor_poll_identity_validation() ||
        !assembled_actor_page_identity_validation()) {
        WSACleanup();
        return 1;
    }

    int result = 1;
    char beedle_outbox_path[MAX_PATH] = {0};
    char receipt_outbox_path[MAX_PATH] = {0};
    char temp_directory[MAX_PATH] = {0};
    const DWORD temp_length = GetTempPathA(
        (DWORD)sizeof(temp_directory), temp_directory);
    if (temp_length == 0u || temp_length >= sizeof(temp_directory) ||
        snprintf(beedle_outbox_path, sizeof(beedle_outbox_path),
            "%sbluewake-client-beedle-%lu.bin", temp_directory,
            (unsigned long)GetCurrentProcessId()) < 0 ||
        snprintf(receipt_outbox_path, sizeof(receipt_outbox_path),
            "%sbluewake-client-receipts-%lu.bin", temp_directory,
            (unsigned long)GetCurrentProcessId()) < 0 ||
        _putenv_s("BLUEWAKE_COOP_BEEDLE_OUTBOX_FILE",
                  beedle_outbox_path) != 0 ||
        _putenv_s("BLUEWAKE_COOP_TBOX_OUTBOX_FILE",
                  receipt_outbox_path) != 0)
        goto cleanup;
    remove(beedle_outbox_path);
    remove(receipt_outbox_path);
    // These frame snapshots are large. Keeping them in main's stack frame
    // leaves that storage committed through worker shutdown and Winsock
    // teardown, where Windows can otherwise exhaust the test thread's stack.
    static BlueWakeCoopFrame event_frame;
    memset(&event_frame, 0, sizeof(event_frame));
    BlueWakeCoopInputEvent consumed_event = {0};
    uint64_t consumed_sequence = 0u;
    event_frame.players[0].event_count = 1u;
    event_frame.players[0].events[0] = (BlueWakeCoopInputEvent){
        1u, 0x0100u, 0x0100u, 0u};
    if (!bluewake_coop_simulator_consume_input_event(&event_frame, 0u,
            &consumed_sequence, &consumed_event) ||
        consumed_sequence != 1u || consumed_event.buttons_pressed != 0x0100u ||
        bluewake_coop_simulator_consume_input_event(&event_frame, 0u,
            &consumed_sequence, &consumed_event))
        goto cleanup;
    puts("Simulator consumes each retransmitted input edge once: PASS");
    HANDLE thread = NULL;
    HANDLE simulator_thread = NULL;
    g_cache_probe_requested = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_cache_probe_complete = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_mailbox_held = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_world_page_zero_sent = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_world_page_one_allowed = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_beedle_reserve_ack_sent = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_beedle_finish_queued = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (g_cache_probe_requested == NULL || g_cache_probe_complete == NULL ||
        g_mailbox_held == NULL || g_world_page_zero_sent == NULL ||
        g_world_page_one_allowed == NULL ||
        g_beedle_reserve_ack_sent == NULL || g_beedle_finish_queued == NULL)
        goto cleanup;

    g_listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_listener == INVALID_SOCKET)
        goto cleanup;
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(g_listener, (const struct sockaddr*)&address, sizeof(address)) ==
            SOCKET_ERROR ||
        listen(g_listener, 1) == SOCKET_ERROR)
        goto cleanup;
    int address_size = sizeof(address);
    if (getsockname(g_listener, (struct sockaddr*)&address, &address_size) ==
        SOCKET_ERROR)
        goto cleanup;

    thread = CreateThread(NULL, 0, mock_server, NULL, 0, NULL);
    if (thread == NULL)
        goto cleanup;

    g_simulator_listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (g_simulator_listener == INVALID_SOCKET)
        goto cleanup;
    struct sockaddr_in simulator_address = {0};
    simulator_address.sin_family = AF_INET;
    simulator_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    simulator_address.sin_port = 0;
    if (bind(g_simulator_listener,
             (const struct sockaddr*)&simulator_address,
             sizeof(simulator_address)) == SOCKET_ERROR ||
        listen(g_simulator_listener, 1) == SOCKET_ERROR)
        goto cleanup;
    int simulator_address_size = sizeof(simulator_address);
    if (getsockname(g_simulator_listener,
                    (struct sockaddr*)&simulator_address,
                    &simulator_address_size) == SOCKET_ERROR)
        goto cleanup;
    simulator_thread = CreateThread(NULL, 0, mock_simulator_server,
                                    NULL, 0, NULL);
    if (simulator_thread == NULL)
        goto cleanup;

    BlueWakeCoopHello hello = {0};
    hello.slot = 2u;
    memset(hello.session_token, 0x51, sizeof(hello.session_token));
    memset(hello.game_build_id, 0x62, sizeof(hello.game_build_id));
    memset(hello.starting_save_id, 0x73, sizeof(hello.starting_save_id));
    if (!bluewake_coop_client_connect("127.0.0.1", ntohs(address.sin_port),
                                      &hello)) {
        fprintf(stderr, "Client handshake failed: %s\n",
                bluewake_coop_client_last_error());
        goto cleanup;
    }
    BlueWakeCoopActorSnapshot local_actor = {0};
    local_actor.actor_id = UINT64_C(0xA11CE00000000001);
    local_actor.revision = 1u;
    local_actor.profile_name = BLUEWAKE_COOP_TBOX_PROFILE;
    memcpy(local_actor.stage_name, "Outset  ", BLUEWAKE_COOP_STAGE_NAME_SIZE);
    local_actor.active = 1u;
    if (!bluewake_coop_client_publish_actors(&local_actor, 1u)) {
        fprintf(stderr, "initial player actor snapshot did not queue\n");
        goto cleanup;
    }
    puts("Initial player actor snapshot queues: PASS");

    BlueWakeCoopInput input = {0};
    input.buttons = 0x1200u;
    BlueWakeCoopTransform transform = {0};
    transform.active = 1u;
    memcpy(transform.stage_name, "Outset  ", BLUEWAKE_COOP_STAGE_NAME_SIZE);
    BlueWakeCoopPose pose = {0};
    BlueWakeCoopProgress progress = {0};
    memset(progress.item_slots, 0xFF, sizeof(progress.item_slots));
    progress.or_bytes[4] = 0x40u;
    progress.maximum_health = 12u;
    progress.capacities[1] = 32u;
    progress.item_slots[0] = 0x20u;
    progress.ready = 1u;
    pose.joint_count = 1u;
    pose.matrices[0][0] = 0x41200000u;

    BlueWakeCoopWorldEvent world_event = {0};
    world_event.entity_id = 0xAA55u;
    world_event.kind = BLUEWAKE_COOP_WORLD_TBOX_OPEN;
    memcpy(world_event.stage_name, "Outset  ", BLUEWAKE_COOP_STAGE_NAME_SIZE);
    world_event.room = 4;
    world_event.value = 0x55u;
    uint64_t world_event_id = 0u;
    if (!bluewake_coop_client_submit_world_event_with_id(
            &world_event, &world_event_id) || world_event_id != 1u)
        goto cleanup;
    uint64_t trade_operation_id = 0u;
    uint64_t trade_event_id = 0u;
    if (!bluewake_coop_client_submit_beedle_trade(
            BLUEWAKE_COOP_BEEDLE_OPERATION_BUY, 0x31u, 1u, 0x0F45u,
            50u, 500u, &trade_operation_id, &trade_event_id) ||
        trade_operation_id == 0u || trade_event_id != 2u) {
        fprintf(stderr, "could not queue durable Beedle transaction: %s\n",
                bluewake_coop_client_last_error());
        goto cleanup;
    }
    if (!wait_for_beedle_phase(trade_operation_id,
            BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING, 1000u)) {
        fprintf(stderr, "Beedle trade phase was not reserve-pending after submit.\n");
        goto cleanup;
    }

    static BlueWakeCoopFrame frame;
    memset(&frame, 0, sizeof(frame));
    if (!bluewake_coop_client_exchange(10u, &input, &transform,
            UINT64_C(0x9988776655443300), &pose, &progress, 2u, &frame) ||
        frame.players[2].buttons != input.buttons ||
        frame.poses[2].matrices[0][0] != pose.matrices[0][0])
        goto cleanup;
    // Ensure the worker transmitted the claim before queuing the explicit
    // dismount in the following frame; the mock server holds its reply here.
    if (WaitForSingleObject(g_cache_probe_requested, kNetworkTimeoutMs) !=
        WAIT_OBJECT_0) goto cleanup;

    HANDLE lock_thread = CreateThread(NULL, 0,
        hold_client_mailbox_briefly, NULL, 0, NULL);
    if (lock_thread == NULL ||
        WaitForSingleObject(g_mailbox_held, kNetworkTimeoutMs) != WAIT_OBJECT_0)
        goto cleanup;
    const ULONGLONG exchange_started = GetTickCount64();
    if (!bluewake_coop_client_exchange(11u, &input, &transform,
            UINT64_C(0x9988776655443300), &pose, &progress, 0u, &frame) ||
        GetTickCount64() - exchange_started >= 100u || frame.frame != 11u ||
        frame.players[2].buttons != input.buttons) {
        bluewake_coop_client_test_unlock_mailbox();
        WaitForSingleObject(lock_thread, kNetworkTimeoutMs);
        CloseHandle(lock_thread);
        goto cleanup;
    }
    WaitForSingleObject(lock_thread, kNetworkTimeoutMs);
    CloseHandle(lock_thread);
    puts("Frame exchange remains responsive under mailbox contention: PASS");

    // The mock server now holds its reply. Thousands of game ticks must still
    // complete, with current local input rather than a network echo.
    const ULONGLONG started = GetTickCount64();
    uint64_t host_frame = 11u;
    for (; host_frame < 2011u; ++host_frame) {
        if (!bluewake_coop_client_exchange(host_frame, &input, &transform,
                UINT64_C(0x9988776655443300), &pose, &progress, 0u, &frame) ||
            frame.frame != host_frame || frame.players[2].buttons != input.buttons ||
            frame.poses[2].matrices[0][0] != pose.matrices[0][0])
            goto cleanup;
    }
    if (GetTickCount64() - started > 1000u) {
        fprintf(stderr, "Game thread waited for the deliberately stalled server.\n");
        goto cleanup;
    }
    puts("2000 local game ticks continue while the server withholds its reply: PASS");
    BlueWakeCoopActorSnapshot stale_actor = local_actor;
    stale_actor.actor_id = UINT64_C(0xA11CE00000000002);
    stale_actor.revision = 2u;
    BlueWakeCoopActorSnapshot stale_actor_tail = stale_actor;
    stale_actor_tail.actor_id = UINT64_C(0xA11CE00000000004);
    BlueWakeCoopActorSnapshot latest_actor = local_actor;
    latest_actor.actor_id = UINT64_C(0xA11CE00000000003);
    latest_actor.revision = 3u;
    const BlueWakeCoopActorSnapshot stale_snapshot[] = {
        stale_actor, stale_actor_tail
    };
    if (!bluewake_coop_client_publish_actors(stale_snapshot, 2u) ||
        !bluewake_coop_client_publish_actors(&latest_actor, 1u)) {
        fprintf(stderr, "actor snapshot mailbox failed to accept/coalesce a shorter newer state: %s\n",
                bluewake_coop_client_last_error());
        goto cleanup;
    }
    puts("Pending actor snapshots coalesce to the latest shorter state: PASS");
    input.buttons = 0x0200u; // Generate release edge while the queue is pending.
    if (!bluewake_coop_client_exchange(host_frame++, &input, &transform,
            UINT64_C(0x9988776655443300), &pose, &progress, 0u, &frame))
        goto cleanup;
    SetEvent(g_cache_probe_complete);
    BlueWakeCoopWorldObject claimed_chest = {0};
    if (!bluewake_coop_client_wait_for_world_object(
            world_event.entity_id, BLUEWAKE_COOP_WORLD_TBOX_OPEN,
            world_event.stage_name, world_event.room, 1000u,
            &claimed_chest) ||
        claimed_chest.value != 0x355u ||
        BLUEWAKE_COOP_TBOX_ITEM_VALUE(claimed_chest.value) != 0x55u ||
        BLUEWAKE_COOP_TBOX_CLAIMANT_SLOT(claimed_chest.value) != 2u)
        goto cleanup;
    puts("Chest claim wait returns the server's accepted claimant and reward: PASS");
    if (WaitForSingleObject(g_beedle_reserve_ack_sent,
                            kNetworkTimeoutMs) != WAIT_OBJECT_0)
        goto cleanup;
    BlueWakeCoopWorldEvent pickup_receipt = {0};
    pickup_receipt.entity_id = UINT64_C(0xBB66000000000001);
    pickup_receipt.observed_revision = 5u;
    pickup_receipt.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
    memcpy(pickup_receipt.stage_name, "Outset  ",
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    pickup_receipt.room = 4;
    pickup_receipt.value = 0x10u;
    pickup_receipt.award_before_sequence = 70u;
    pickup_receipt.award_after_sequence = 71u;
    if (!bluewake_coop_client_submit_pickup_award_receipt(&pickup_receipt)) {
        fprintf(stderr,
            "could not persist pickup award receipt before relay send\n");
        goto cleanup;
    }
    static const uint8_t test_campaign_for_receipt[16] = "BW-CLIENT-TEST01";
    BlueWakeCoopTboxOutbox submitted_receipts;
    if (!bluewake_coop_tbox_outbox_load(receipt_outbox_path,
            test_campaign_for_receipt, &submitted_receipts) ||
        submitted_receipts.count != 1u) {
        fprintf(stderr, "pickup receipt was not durably stored before send\n");
        goto cleanup;
    }
    const ULONGLONG reserve_deadline = GetTickCount64() + 2000u;
    while (bluewake_coop_client_beedle_trade_result(trade_operation_id) ==
               BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN &&
           GetTickCount64() < reserve_deadline) {
        if (!bluewake_coop_client_exchange(host_frame++, &input, &transform,
                UINT64_C(0x9988776655443300), &pose, &progress, 0u, &frame))
            goto cleanup;
        Sleep(5u);
    }
    if (bluewake_coop_client_beedle_trade_result(trade_operation_id) !=
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED ||
        !wait_for_beedle_phase(trade_operation_id,
            BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED, 1000u)) {
        fprintf(stderr, "Beedle trade reservation was not accepted before retail completion.\n");
        goto cleanup;
    }
    uint64_t trade_finish_event_id = 0u;
    if (!bluewake_coop_client_finish_beedle_trade(
            trade_operation_id, true, &trade_finish_event_id) ||
        trade_finish_event_id != 4u) {
        fprintf(stderr, "Could not queue Beedle commit after reservation: %s\n",
                bluewake_coop_client_last_error());
        goto cleanup;
    }
    if (!wait_for_beedle_phase(trade_operation_id,
            BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_COMMIT_REQUESTED, 1000u)) {
        fprintf(stderr, "Beedle commit phase was not durable after finish request.\n");
        goto cleanup;
    }
    SetEvent(g_beedle_finish_queued);
    puts("Beedle retail commit queues only after reservation acceptance: PASS");
    const ULONGLONG result_deadline = GetTickCount64() + 2000u;
    while ((bluewake_coop_client_beedle_trade_result(trade_operation_id) ==
                BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN) &&
           GetTickCount64() < result_deadline) {
        if (!bluewake_coop_client_exchange(host_frame++, &input, &transform,
                UINT64_C(0x9988776655443300), &pose, &progress, 0u, &frame))
            goto cleanup;
        Sleep(5u);
    }
    if (bluewake_coop_client_world_event_result(trade_finish_event_id) !=
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN ||
        bluewake_coop_client_beedle_trade_result(trade_operation_id) !=
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED) {
        fprintf(stderr,
            "Beedle replay outcome mismatch: transport=%u operation=%llu "
            "mock=%u\n",
            (unsigned)bluewake_coop_client_world_event_result(
                trade_finish_event_id),
            (unsigned long long)bluewake_coop_client_beedle_trade_result(
                trade_operation_id),
            g_mock_server_ok ? 1u : 0u);
        goto cleanup;
    }
    puts("Beedle trade result survives reconnect under its durable operation ID: PASS");
    BlueWakeCoopBeedleOutbox durable_outbox;
    static const uint8_t test_campaign[16] = "BW-CLIENT-TEST01";
    const bool durable_outbox_loaded = bluewake_coop_beedle_outbox_load(
        beedle_outbox_path, test_campaign, &durable_outbox);
    if (!durable_outbox_loaded || durable_outbox.count != 0u ||
        durable_outbox.next_operation_id != 2u) {
        fprintf(stderr,
            "terminal rejected trade was not durably retired: loaded=%u count=%u next=%llu file=%s\n",
            durable_outbox_loaded ? 1u : 0u,
            (unsigned)durable_outbox.count,
            (unsigned long long)durable_outbox.next_operation_id,
            beedle_outbox_path);
        goto cleanup;
    }
    puts("Terminal rejected Beedle trade durably retires only after result: PASS");
    bool observed_remote = false;
    bool observed_world = false;
    bool observed_progress = false;
    bool observed_event_roundtrip = false;
    bool observed_event_ack = false;
    bool checked_no_partial_world_frame = false;
    bool observed_paged_world_frame = false;
    const ULONGLONG deadline = GetTickCount64() + 4000u;
    while (GetTickCount64() < deadline) {
        if (!bluewake_coop_client_exchange(host_frame++, &input, &transform,
                UINT64_C(0x9988776655443300), &pose, &progress, 0u, &frame)) {
            fprintf(stderr, "reconnect polling exchange failed: %s (mock=%u)\n",
                    bluewake_coop_client_last_error(), g_mock_server_ok);
            goto cleanup;
        }
        if (frame.players[1].buttons == 0x5A5Au)
            observed_remote = true;
        if (frame.transforms[1].active && frame.poses[1].joint_count == 1u)
            observed_remote = true;
        for (uint16_t i = 0u; i < frame.world_object_count; ++i) {
            if (frame.world_objects[i].entity_id == world_event.entity_id &&
                frame.world_objects[i].value == claimed_chest.value) {
                observed_world = true;
                break;
            }
        }
        if (frame.progress.or_bytes[4] == 0x40u &&
            frame.progress.maximum_health == 12u)
            observed_progress = true;
        if (frame.players[1].event_count == 1u &&
            frame.players[1].events[0].sequence == 1u &&
            frame.players[1].events[0].buttons_released == 0x1000u)
            observed_event_roundtrip = true;
        if (frame.input_event_acknowledged[2] == 1u)
            observed_event_ack = true;
        if (!checked_no_partial_world_frame &&
            WaitForSingleObject(g_world_page_zero_sent, 0u) == WAIT_OBJECT_0) {
            // The fake server holds page 1 until this check completes. Give
            // the network worker time to consume page 0; it must not publish
            // that partial list through the game-facing API.
            Sleep(30u);
            if (!bluewake_coop_client_exchange(host_frame++, &input, &transform,
                    UINT64_C(0x9988776655443300), &pose, &progress, 0u, &frame) ||
                frame.world_object_count ==
                    BLUEWAKE_COOP_WORLD_MAX_ENTITIES) {
                fprintf(stderr,
                        "client exposed the first page before snapshot completion (count=%u)\n",
                        (unsigned)frame.world_object_count);
                goto cleanup;
            }
            checked_no_partial_world_frame = true;
            SetEvent(g_world_page_one_allowed);
        }
        if (frame.world_object_count ==
                BLUEWAKE_COOP_WORLD_MAX_ENTITIES + 1u) {
            observed_paged_world_frame =
                frame.world_object_total_count ==
                    BLUEWAKE_COOP_WORLD_MAX_ENTITIES + 1u &&
                frame.world_object_page_index == 0u &&
                frame.world_object_page_count == 2u;
            for (uint16_t i = 0u;
                 observed_paged_world_frame &&
                 i < BLUEWAKE_COOP_WORLD_MAX_ENTITIES; ++i) {
                const BlueWakeCoopWorldObject* object =
                    &frame.world_objects[i];
                if (object->entity_id !=
                        UINT64_C(0xA000000000000000) + i + 1u ||
                    object->revision != 1u ||
                    object->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
                    object->room != 4 || object->value != i ||
                    memcmp(object->stage_name, "Outset  ",
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
                    observed_paged_world_frame = false;
            }
            const BlueWakeCoopWorldObject* chest =
                &frame.world_objects[BLUEWAKE_COOP_WORLD_MAX_ENTITIES];
            if (chest->entity_id != 0xAA55u || chest->revision != 1u ||
                chest->kind != BLUEWAKE_COOP_WORLD_TBOX_OPEN ||
                chest->room != 4 || chest->value != 0x355u)
                observed_paged_world_frame = false;
        }
        if (frame.players[1].buttons == 0x5A5Au) break;
        Sleep(5u);
    }
    BlueWakeCoopTboxOutbox receipts_after_reconnect;
    const bool receipts_loaded_after_reconnect =
        bluewake_coop_tbox_outbox_load(receipt_outbox_path,
            test_campaign_for_receipt, &receipts_after_reconnect);
    fprintf(stderr,
        "pickup outbox after reconnect: loaded=%u count=%u marker=%u connected=%u\n",
        receipts_loaded_after_reconnect ? 1u : 0u,
        receipts_loaded_after_reconnect
            ? (unsigned)receipts_after_reconnect.count : 0u,
        observed_remote ? 1u : 0u,
        bluewake_coop_client_connected() ? 1u : 0u);
    if (!observed_remote || !observed_world || !observed_progress ||
        !observed_event_roundtrip || !observed_event_ack ||
        !checked_no_partial_world_frame || !observed_paged_world_frame ||
        !bluewake_coop_client_connected()) {
        fprintf(stderr, "reconnect assertions: fresh=%u world=%u progress=%u edges=%u ack=%u no-partial=%u paged=%u connected=%u mock=%u\n",
                observed_remote, observed_world, observed_progress,
                observed_event_roundtrip, observed_event_ack,
                checked_no_partial_world_frame, observed_paged_world_frame,
                bluewake_coop_client_connected(), g_mock_server_ok);
        goto cleanup;
    }
    puts("Transport reconnect applies a fresh snapshot; paged world state stays hidden until all 257 ordered objects arrive: PASS");
    BlueWakeCoopTboxOutbox durable_receipts;
    const bool durable_receipts_loaded = bluewake_coop_tbox_outbox_load(
        receipt_outbox_path, test_campaign, &durable_receipts);
    if (!durable_receipts_loaded || durable_receipts.count != 0u) {
        fprintf(stderr,
            "accepted pickup receipt replay was not durably retired: loaded=%u count=%u file=%s\n",
            durable_receipts_loaded ? 1u : 0u,
            durable_receipts_loaded ? (unsigned)durable_receipts.count : 0u,
            receipt_outbox_path);
        goto cleanup;
    }
    puts("Pickup award receipt persists through reconnect and retires after relay result: PASS");
    bluewake_coop_client_stop();
    if (!permanent_reject_fails_immediately(
            BLUEWAKE_COOP_REJECT_SESSION_TOKEN, &hello) ||
        !permanent_reject_fails_immediately(
            BLUEWAKE_COOP_REJECT_BUILD_MISMATCH, &hello)) {
        fprintf(stderr, "Permanent token/build rejection was delayed or retried.\n");
        goto cleanup;
    }
    puts("Invalid session token and build mismatch fail immediately: PASS");
    if (!bluewake_coop_simulator_connect("127.0.0.1",
            ntohs(simulator_address.sin_port), hello.session_token,
            hello.game_build_id, 0u)) {
        fprintf(stderr, "Simulator handshake failed: %s\n",
                bluewake_coop_client_last_error());
        goto cleanup;
    }
    static BlueWakeCoopActorSnapshot published_actors[
        BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES];
    for (uint16_t i = 0u;
         i < BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES; ++i) {
        published_actors[i].actor_id =
            UINT64_C(0xC001000000000001) + i;
        published_actors[i].revision = 1u;
        published_actors[i].profile_name = 0x2345u;
        memcpy(published_actors[i].stage_name, "Outset  ",
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        published_actors[i].active = 1u;
        published_actors[i].position_bits[0] = 0x41200000u;
    }
    if (!bluewake_coop_simulator_publish_actors(
            published_actors, BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES)) {
        fprintf(stderr, "Simulator actor publish failed: %s\n",
                bluewake_coop_client_last_error());
        goto cleanup;
    }
    if (!bluewake_coop_simulator_snapshot(&frame) || frame.frame != 0u ||
        frame.players[0].buttons != 0x2200u ||
        frame.players[3].buttons != 0x3300u ||
        frame.poses[0].matrices[0][0] != 0x3F000000u ||
        frame.poses[3].matrices[0][0] != 0x3F100000u) {
        fprintf(stderr, "Simulator initial snapshot mismatch: frame=%llu buttons0=%04x buttons3=%04x pose0=%08x pose3=%08x\n",
                (unsigned long long)frame.frame, frame.players[0].buttons,
                frame.players[3].buttons, frame.poses[0].matrices[0][0],
                frame.poses[3].matrices[0][0]);
        goto cleanup;
    }
    if (!bluewake_coop_simulator_acknowledge_input_events(0u, 1u)) {
        fprintf(stderr, "Simulator input-event acknowledgement failed: %s\n",
                bluewake_coop_client_last_error());
        goto cleanup;
    }
    const ULONGLONG simulator_deadline = GetTickCount64() + 1000u;
    do {
        if (!bluewake_coop_simulator_snapshot(&frame)) {
            fprintf(stderr, "Simulator snapshot poll failed: %s\n",
                    bluewake_coop_client_last_error());
            goto cleanup;
        }
        if (frame.frame == 1u)
            break;
        Sleep(5u);
    } while (GetTickCount64() < simulator_deadline);
    if (frame.frame != 1u ||
        frame.actor_count != BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
        frame.actors[0].actor_id != published_actors[0].actor_id ||
        frame.players[0].buttons != 0x2201u ||
        frame.players[3].buttons != 0x3301u ||
        frame.poses[0].matrices[0][0] != 0x3F000001u ||
        frame.poses[3].matrices[0][0] != 0x3F100001u ||
        !bluewake_coop_simulator_connected()) {
        fprintf(stderr, "Simulator second snapshot mismatch: frame=%llu actor_count=%u first_actor=%llx buttons0=%04x buttons3=%04x connected=%u\n",
                (unsigned long long)frame.frame, (unsigned)frame.actor_count,
                (unsigned long long)frame.actors[0].actor_id,
                frame.players[0].buttons, frame.players[3].buttons,
                bluewake_coop_simulator_connected());
        goto cleanup;
    }
    // Duplicate validation must report a duplicate in the valid prefix before
    // an invalid later entry, matching the simulator API's historic contract.
    published_actors[1].actor_id = published_actors[0].actor_id;
    published_actors[2].revision = 0u;
    char expected_error[128];
    snprintf(expected_error, sizeof(expected_error),
             "actor snapshot entries 0 and 1 duplicate id %016llX",
             (unsigned long long)published_actors[0].actor_id);
    if (bluewake_coop_simulator_publish_actors(
            published_actors, BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES) ||
        strcmp(bluewake_coop_client_last_error(), expected_error) != 0) {
        fprintf(stderr, "Simulator duplicate validation mismatch: %s\n",
                bluewake_coop_client_last_error());
        goto cleanup;
    }
    // A duplicate beyond the first invalid entry is ignored; the invalid
    // entry remains the first error, as before the linear-time check.
    published_actors[1].actor_id = UINT64_C(0xC001000000000002);
    published_actors[2].actor_id = UINT64_C(0xC001000000000003);
    published_actors[BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES - 1u].actor_id =
        published_actors[0].actor_id;
    if (bluewake_coop_simulator_publish_actors(
            published_actors, BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES) ||
        strstr(bluewake_coop_client_last_error(),
               "actor snapshot entry 2 is invalid") == NULL) {
        fprintf(stderr, "Simulator invalid-entry precedence mismatch: %s\n",
                bluewake_coop_client_last_error());
        goto cleanup;
    }
    puts("Headless simulator polls asynchronously; game-thread snapshots are nonblocking: PASS");
    bluewake_coop_simulator_stop();
    result = 0;

cleanup:
    SetEvent(g_cache_probe_complete);
    bluewake_coop_simulator_stop();
    bluewake_coop_client_stop();
    if (beedle_outbox_path[0] != '\0') {
        (void)_putenv_s("BLUEWAKE_COOP_BEEDLE_OUTBOX_FILE", "");
        remove(beedle_outbox_path);
        char temporary_path[MAX_PATH];
        if (snprintf(temporary_path, sizeof(temporary_path), "%s.tmp",
                     beedle_outbox_path) > 0)
            remove(temporary_path);
    }
    if (receipt_outbox_path[0] != '\0') {
        (void)_putenv_s("BLUEWAKE_COOP_TBOX_OUTBOX_FILE", "");
        remove(receipt_outbox_path);
        char temporary_path[MAX_PATH];
        if (snprintf(temporary_path, sizeof(temporary_path), "%s.tmp",
                     receipt_outbox_path) > 0)
            remove(temporary_path);
    }
    if (thread != NULL) {
        if (WaitForSingleObject(thread, kNetworkTimeoutMs) != WAIT_OBJECT_0)
            result = 1;
        CloseHandle(thread);
    }
    if (!g_mock_server_ok)
        result = 1;
    if (simulator_thread != NULL) {
        if (WaitForSingleObject(simulator_thread, kNetworkTimeoutMs) != WAIT_OBJECT_0)
            result = 1;
        CloseHandle(simulator_thread);
    }
    if (!g_mock_simulator_ok)
        result = 1;
    if (g_listener != INVALID_SOCKET)
        closesocket(g_listener);
    if (g_simulator_listener != INVALID_SOCKET)
        closesocket(g_simulator_listener);
    if (g_reject_listener != INVALID_SOCKET)
        closesocket(g_reject_listener);
    if (g_cache_probe_requested != NULL)
        CloseHandle(g_cache_probe_requested);
    if (g_cache_probe_complete != NULL)
        CloseHandle(g_cache_probe_complete);
    if (g_mailbox_held != NULL)
        CloseHandle(g_mailbox_held);
    if (g_world_page_zero_sent != NULL)
        CloseHandle(g_world_page_zero_sent);
    if (g_world_page_one_allowed != NULL)
        CloseHandle(g_world_page_one_allowed);
    if (g_beedle_reserve_ack_sent != NULL)
        CloseHandle(g_beedle_reserve_ack_sent);
    if (g_beedle_finish_queued != NULL)
        CloseHandle(g_beedle_finish_queued);
    WSACleanup();
    return result;
}
