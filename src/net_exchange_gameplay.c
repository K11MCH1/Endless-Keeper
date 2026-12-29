/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file net_exchange_gameplay.c
 *     Gameplay packet exchange for Dungeon Keeper multiplayer.
 * @par Purpose:
 *     Packet redundancy and repair for multiplayer turns.
 * @author   KeeperFX Team
 * @date     30 Apr 2026
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/RendererManager.h"
#include "net_exchange_gameplay.h"
#include "chat_box.h"
#include "world_stream.h"
#include "bflib_enet.h"
#include "bflib_datetm.h"
#include "game_legacy.h"
#include "bflib_sound.h"
#include "bflib_video.h"
#include "config_sounds.h"
#include "config_keeperfx.h"
#include "console_cmd.h"
#include "engine_redraw.h"
#include "globals.h"
#include "gui_msgs.h"
#include "net_exchange_common.h"
#include "net_input_lag.h"
#include "net_lobby.h"
#include "net_main.h"
#include "net_spectator.h"
#include "player_data.h"
#include "net_game.h"
#include "packets.h"
#include "replay.h"
#include "roomspace_input.h"
#include "lua_triggers.h"
#include "keeperfx.hpp"
#include <zlib.h>
#include "net_state.h"
#include "builtin_server.h"
#include "world_rules.h"
#include "post_inc.h"

extern void network_yield_waiting_gameplay_packets(void);

/******************************************************************************/

int32_t multiplayer_speed_adjustment_ns;

/******************************************************************************/

// TURN_SYNC_MAX_ADJUSTMENT_NS being set too high causes stutters.
#define REPAIR_HISTORY_RESEND_INTERVAL 200
#define REPAIR_HISTORY_RECOVERY_INTERVAL 50
#define FINAL_RESORT_RESYNC_RECOVERY (PEER_TIMEOUT_MS * 2)
#define TURN_SYNC_INTERVAL_MS 250
#define TURN_SYNC_MAX_ADJUSTMENT_NS 1000000
#define TURN_SYNC_ADJUST_FACTOR 64
#define PEER_WAIT_MESSAGE_DELAY_MS 500

struct PacketHistory {
    struct Packet entries[PACKET_HISTORY_SIZE];
};

#pragma pack(1)
struct RedundantPacketBundle {
    unsigned char valid_count;
    struct Packet packets[PACKET_HISTORY_SIZE];
};

struct PacketHistoryHeader {
    unsigned char /*NetUserId*/ user;
    unsigned int compressed_length;
    unsigned int original_length;
    uint32_t gameplay_generation;
};
#pragma pack()

static struct PacketHistory packet_history[MAX_NET_USERS];
static TbClockMSec server_turn_received_at = 0;
static int64_t server_turn_position_ns = 0;
static TbClockMSec last_repair_history_send[MAX_NET_USERS];
static TbClockMSec last_turn_sync_send = 0;
static NetUserId next_repair_history_user = 0;
static TbClockMSec missing_packets_wait_start = 0;

static int64_t get_current_turn_position_ns(void)
{
    if (turns_per_second <= 0) {
        return 0;
    }
    int64_t nanoseconds_per_turn = (1000000000ULL + turns_per_second / 2) / turns_per_second;
    int64_t position_ns = (int64_t)get_gameturn() * (int64_t)nanoseconds_per_turn;
    if (is_feature_on(Ft_DeltaTime) == true && local_state.process_turn_time > 0) {
        int64_t turn_phase_ns = (int64_t)((local_state.process_turn_time - 1) * nanoseconds_per_turn + 0.5);
        if (turn_phase_ns >= nanoseconds_per_turn) {
            turn_phase_ns = nanoseconds_per_turn - 1;
        }
        position_ns += (int64_t)turn_phase_ns;
    }
    return position_ns;
}

static void update_turn_speed_adjustment(void)
{
    TbClockMSec sync_age_ms = LbTimerClock() - server_turn_received_at;
    multiplayer_speed_adjustment_ns = 0;
    if (local_state.fast_forward > 0 || netstate.my_id == SERVER_ID || server_turn_received_at == 0 || turns_per_second <= 0
        || sync_age_ms > TURN_SYNC_INTERVAL_MS * 3) {
        return;
    }
    int64_t server_position_now_ns = server_turn_position_ns + (int64_t)sync_age_ms * 1000000;
    int64_t target_adjustment_ns = (get_current_turn_position_ns() - server_position_now_ns) / TURN_SYNC_ADJUST_FACTOR;
    target_adjustment_ns = clamp(target_adjustment_ns, -TURN_SYNC_MAX_ADJUSTMENT_NS, TURN_SYNC_MAX_ADJUSTMENT_NS);
    multiplayer_speed_adjustment_ns = (int32_t)target_adjustment_ns;
}

static void send_turn_sync_if_due(void)
{
    if (netstate.my_id != SERVER_ID) {
        return;
    }
    multiplayer_speed_adjustment_ns = 0;
    TbClockMSec current_time = LbTimerClock();
    if (last_turn_sync_send != 0 && current_time - last_turn_sync_send < TURN_SYNC_INTERVAL_MS) {
        return;
    }
    last_turn_sync_send = current_time;
    int64_t position_ns = get_current_turn_position_ns();
    char *write_pos = begin_net_message(NETMSG_GAMEPLAY_TURN_SYNC);
    memcpy(write_pos, &position_ns, sizeof(position_ns));
    write_pos += sizeof(position_ns);
    size_t message_size = write_pos - netstate.msg_buffer;
    send_to_active_peers(1, NetSend_Unsequenced, netstate.msg_buffer, message_size, ALL_NET_USERS_MASK);
}

void LbNetwork_BroadcastUnpause(void)
{
    if (network_user_is_spectator(netstate.my_id)) {
        return;
    }
    MULTIPLAYER_LOG("LbNetwork_BroadcastUnpause");
    char *write_pos = begin_net_message(NETMSG_UNPAUSE);
    send_remote_buffer(write_pos);
}

TbError process_network_unpause_message(NetUserId source, size_t buffer_size)
{
    if (netstate_thin_mode())
        SYNCLOG("Server: user %d asks to end the pause (%u bytes; this machine user %d spectator %d client %d, owner %d, paused %d)",
            (int)source, (unsigned)buffer_size, (int)netstate.my_id, (int)network_user_is_spectator(netstate.my_id),
            (int)netstate_is_client(), builtin_server_owner_user(), (int)((game.operation_flags & GOF_Paused) != 0)); /* mp: log */
    if (buffer_size != 0) {
        WARNLOG("Invalid unpause message from peer %d", source);
        return Lb_OK;
    }
    if (network_user_is_spectator(netstate.my_id) || netstate_is_client()) { /* mp: D51 */
        return Lb_OK;
    }
    if (netstate_thin_mode() && (source != SERVER_ID) && !(world_rule_keeper_runs_world() && (source == builtin_server_owner_user()))) {
        return Lb_OK; /* a world its server alone runs: a player can't pause it, and can't end the server's pause
                         (single player's built-in server's owner can: Option B) */
    }
    if ((game.operation_flags & GOF_Paused) == 0) {
        MULTIPLAYER_LOG("ProcessMessage NETMSG_UNPAUSE: ignoring, not paused");
        return Lb_OK;
    }
    MULTIPLAYER_LOG("ProcessMessage NETMSG_UNPAUSE: applying unpause");
    unpausing_in_progress = 1;
    /* (stock drew and showed a frame here; the GPU renderers showed it empty, a green flash: packets_misc.c, 2026-12-09.
       The built-in server never drew: it has no screen, and drawing here crashed it; B2) */
    if (network_is_host()) {
        LbNetwork_BroadcastUnpause();
    }
    process_pause_packet(0, 0);
    unpausing_in_progress = 0;
    if (netstate_thin_mode())
        SYNCLOG("Server: the pause after the unpause: %d", (int)((game.operation_flags & GOF_Paused) != 0));
    return Lb_OK;
}

static struct QueuedGameplayChat gameplay_chat_queue[GAMEPLAY_CHAT_QUEUE_LEN];
static int32_t gameplay_chat_queue_count;

void queue_gameplay_chat_message(NetUserId user, const char *message, MapCoord cursor_x, MapCoord cursor_y)
{
    if (gameplay_chat_queue_count >= GAMEPLAY_CHAT_QUEUE_LEN)
    {
        ERRORLOG("Chat message queue overflow (%d messages); clearing it", gameplay_chat_queue_count);
        stop_replay_recording("chat message queue overflow");
        gameplay_chat_queue_count = 0;
    }
    struct QueuedGameplayChat *queued = &gameplay_chat_queue[gameplay_chat_queue_count++];
    queued->user = user;
    queued->cursor_x = cursor_x;
    queued->cursor_y = cursor_y;
    copy_chat_message(queued->message, message);
}

void load_gameplay_chat_messages(const struct QueuedGameplayChat *messages, int32_t count)
{
    count = clamp(count, 0, GAMEPLAY_CHAT_QUEUE_LEN);
    memcpy(gameplay_chat_queue, messages, count * sizeof(messages[0]));
    for (int32_t i = 0; i < count; i++)
        gameplay_chat_queue[i].message[PLAYER_MP_MESSAGE_LEN - 1] = '\0';
    gameplay_chat_queue_count = count;
}

void process_queued_chat_messages(void)
{
    network_spectator_send_pending_turn(gameplay_chat_queue, gameplay_chat_queue_count);
    for (int i = 0; i < gameplay_chat_queue_count; i++)
        process_gameplay_chat_message(gameplay_chat_queue[i].user, gameplay_chat_queue[i].message,
            gameplay_chat_queue[i].cursor_x, gameplay_chat_queue[i].cursor_y);
    gameplay_chat_queue_count = 0;
}

void process_gameplay_chat_message(NetUserId user, const char *message, MapCoord cursor_x, MapCoord cursor_y)
{
    if (message[0] != '\0')
        replay_record_chat_message(user, message, cursor_x, cursor_y);
    PlayerNumber plyr_idx = get_net_user_player_number(user);
    struct UserState *ustate = get_user_state(user);
    /* The local send closes its own line. Its delayed echo must not close a new draft. */
    if (!user_state_invalid(ustate) && !(world_mode_active() && netstate_is_client() && user == get_local_user())) /* mp: D2 */
        ustate->init_flags &= ~UsrIF_NewMPMessage;
    if (message[0] != '\0') {
        char text[PLAYER_MP_MESSAGE_LEN];
        copy_chat_message(text, message);
        if (!netstate_is_client()) /* a joined game's level script is the server's (audit 2026-11-21) */ /* mp: D2 */
            lua_on_chatmsg(plyr_idx, text);
        TbBool shown = true;
        char message_type = MsgType_Local;
        if (world_rule_chat_box()) { /* (D1, a rule: a shared world's line has its sender; one keeper's is its own) */
            message_type = MsgType_Player;
        }
        if (text[0] == cmd_char) {
            const TbBool issued_here = (user == get_local_user()) && !replay.load_enable;
            const enum ConsoleCommandResult result = cmd_exec(plyr_idx, text + 1, cursor_x, cursor_y, issued_here);
            const TbBool succeeded = (result == CmdR_Succeeded) || (result == CmdR_SucceededLocally);
            shown = (result == CmdR_Unrecognised) || (succeeded && world_rule_chat_box()); /* (others see it: a shared world) */
            if (result == CmdR_SucceededLocally) {
                message_type = MsgType_Local;
            }
        }
        /* a typed line: the machine that typed it showed it at once (D2); a server's copy is not game logic's message,
           which single player's built-in server would send its owner again (Option B, D39) */
        const TbBool typed_line = shown && (text[0] != cmd_char);
        if (typed_line)
            builtin_server_local_code(true);
        if (shown) {
            world_client_test_chat_shown(text, (message_type == MsgType_Player) && chat_box_active()); /* (test switch) */
            if ((message_type == MsgType_Player) && chat_box_active()) {
                if ((plyr_idx < 0) && (user >= 0) && (user < MAX_NET_CONNECTIONS) && (netstate.users[user].name[0] != '\0')) {
                    /* someone without a seat (still coming in): its name in the line, as a keeper's is put before it */
                    char named[PLAYER_MP_MESSAGE_LEN + 40];
                    snprintf(named, sizeof(named), "%s: %s", netstate.users[user].name, text);
                    chat_box_add(-1, named);
                } else
                chat_box_add(hh_guest(user) ? game.hh_members[user].home : plyr_idx, text); /* an endless server's chat box, not the top of the screen */
            } else {
                message_add(message_type, plyr_idx, text);
                if ((message_type == MsgType_Player) && (text[0] != cmd_char))
                    message_set_chat_sender(plyr_idx);
            }
            play_non_3d_sample(snd_chat_message[user == get_local_user()]);
        }
        if (typed_line)
            builtin_server_local_code(false);
    }
}

TbError process_network_turn_sync_message(NetUserId source, const char *buffer, size_t buffer_size)
{
    if (buffer_size != sizeof(int64_t)) {
        WARNLOG("Invalid gameplay turn sync message from peer %i (%u bytes)", source, (unsigned)buffer_size);
        return Lb_OK;
    }
    if (netstate.my_id == SERVER_ID) {
        multiplayer_speed_adjustment_ns = 0;
        return Lb_OK;
    }
    if (source != SERVER_ID) {
        WARNLOG("Ignoring gameplay turn sync message from peer %i", source);
        return Lb_OK;
    }
    int64_t received_position_ns;
    memcpy(&received_position_ns, buffer, sizeof(received_position_ns));
    int64_t one_way_latency_ns = (int64_t)(((uint64_t)GetPing(source) * 1000000 + 1) / 2);
    server_turn_position_ns = received_position_ns + one_way_latency_ns;
    server_turn_received_at = LbTimerClock();
    update_turn_speed_adjustment();
    return Lb_OK;
}

void store_packet_history(NetUserId user, const struct Packet *packet)
{
    if (user < 0 || user >= MAX_NET_USERS || is_packet_empty(packet)) {
        return;
    }
    struct Packet *entry = &packet_history[user].entries[packet->turn % PACKET_HISTORY_SIZE];
    if (!is_packet_empty(entry) && (GameTurnDelta)(entry->turn - packet->turn) > 0) {
        return;
    }
    if (user != netstate.my_id && network_user_active(user) && (is_packet_empty(entry) || entry->turn != packet->turn)) {
        input_lag_note_packet_arrival(packet->turn);
    }
    *entry = *packet;
}

const struct Packet *get_history_packet(NetUserId user, GameTurn turn)
{
    if (user < 0 || user >= MAX_NET_USERS) {
        return NULL;
    }
    const struct Packet *packet = &packet_history[user].entries[turn % PACKET_HISTORY_SIZE];
    if (is_packet_empty(packet) || packet->turn != turn) {
        return NULL;
    }
    return packet;
}

const struct Packet *get_latest_history_packet(NetUserId user)
{
    const struct Packet *latest = NULL;
    const struct PacketHistory *history = &packet_history[user];
    for (int32_t i = 0; i < PACKET_HISTORY_SIZE; i += 1) {
        const struct Packet *packet = &history->entries[i];
        if (!is_packet_empty(packet) && (latest == NULL || (GameTurnDelta)(packet->turn - latest->turn) > 0)) {
            latest = packet;
        }
    }
    return latest;
}

TbBool read_repair_packet_history(NetUserId source, const char *buffer, size_t buffer_size)
{
    size_t header_size = sizeof(struct PacketHistoryHeader);
    if (buffer_size < header_size) {
        WARNLOG("Gameplay repair history from peer %i was too small (%u bytes)", source, (unsigned)buffer_size);
        return false;
    }
    struct PacketHistoryHeader header;
    memcpy(&header, buffer, sizeof(header));
    if (header.gameplay_generation != netstate.gameplay_generation) {
        return false;
    }
    if (header.user >= netstate.max_users) {
        WARNLOG("Gameplay repair history from peer %i had invalid user %d", source, (int)header.user);
        return false;
    }
    if (source != SERVER_ID && source != header.user) {
        WARNLOG("Peer %i tried to send gameplay repair history for peer %i", source, (int)header.user);
        return false;
    }
    if (buffer_size != sizeof(struct PacketHistoryHeader) + header.compressed_length) {
        WARNLOG("Gameplay repair history from peer %i had size mismatch (%u != %u + %u)",
            source, (unsigned)buffer_size, (unsigned)sizeof(struct PacketHistoryHeader), header.compressed_length);
        return false;
    }
    if (header.original_length > sizeof(struct RedundantPacketBundle) || header.original_length < sizeof(unsigned char)) {
        WARNLOG("Gameplay repair history from peer %i had invalid original length %u", source, header.original_length);
        return false;
    }
    char packet_history_buffer[sizeof(struct RedundantPacketBundle)];
    uLongf packet_history_size = header.original_length;
    Bytef *packet_history_data = (Bytef *)packet_history_buffer;
    const Bytef *compressed_data = (const Bytef *)(buffer + header_size);
    int uncompress_result = uncompress(packet_history_data, &packet_history_size, compressed_data, header.compressed_length);
    if (uncompress_result != Z_OK || packet_history_size != header.original_length) {
        WARNLOG("Gameplay repair history decompression from peer %i failed: zlib error %d", source, uncompress_result);
        return false;
    }
    const struct RedundantPacketBundle *packet_bundle = (const struct RedundantPacketBundle *)packet_history_buffer;
    if (packet_bundle->valid_count < 1 || packet_bundle->valid_count > PACKET_HISTORY_SIZE) {
        WARNLOG("Gameplay repair history from peer %i had invalid packet count %u", source, (unsigned)packet_bundle->valid_count);
        return false;
    }
    if (header.original_length < sizeof(unsigned char) + packet_bundle->valid_count * sizeof(struct Packet)) {
        WARNLOG("Gameplay repair history from peer %i was truncated for user %d", source, (int)header.user);
        return false;
    }
    for (unsigned char i = 0; i < packet_bundle->valid_count; i += 1) {
        const struct Packet *packet = &packet_bundle->packets[i];
        if (is_packet_empty(packet)) {
            MULTIPLAYER_LOG("read_repair_packet_history: Skipping empty packet for user %d turn %lu", header.user, (unsigned long)packet->turn);
            continue;
        }
        store_packet_history(header.user, packet);
    }
    return true;
}

void clear_user_packet_history(NetUserId user)
{
    if ((user >= 0) && (user < MAX_NET_USERS))
        memset(&packet_history[user], 0, sizeof(packet_history[user]));
}

void initialize_packet_history(void)
{
    gameplay_chat_queue_count = 0;
    memset(packet_history, 0, sizeof(packet_history));
    server_turn_received_at = 0;
    server_turn_position_ns = 0;
    multiplayer_speed_adjustment_ns = 0;
    memset(last_repair_history_send, 0, sizeof(last_repair_history_send));
    last_turn_sync_send = 0;
    next_repair_history_user = 0;
    network_spectator_reset();
    input_lag_reset();
    reset_dig_prediction();
}

static TbBool user_has_required_turn_packets(NetUserId user)
{
    GameTurn expected_turn = get_gameturn() - game.input_lag_turns;
    if (get_history_packet(user, expected_turn) == NULL) {
        return false;
    }
    if (!input_lag_needs_lookahead()) {
        return true;
    }
    return get_history_packet(user, expected_turn + 1) != NULL;
}

static TbBool have_all_turn_packets(NetUserId local_user)
{
    for (NetUserId user = 0; user < MAX_NET_USERS; user += 1) {
        if (user != local_user && user_present(user) && !user_has_required_turn_packets(user)) {
            return false;
        }
    }
    return true;
}

TbBool is_waiting_on_user_packets(NetUserId user)
{
    if (missing_packets_wait_start == 0 || LbTimerClock() - missing_packets_wait_start < PEER_WAIT_MESSAGE_DELAY_MS) {
        return false;
    }
    return user != netstate.my_id && user_present(user) && !user_has_required_turn_packets(user);
}

TbClockMSec get_peer_timeout_remaining(void)
{
    return max(PEER_TIMEOUT_MS - (LbTimerClock() - missing_packets_wait_start), 0);
}

static TbBool host_lost(GameTurn turn, const char *state)
{
    if (netstate.my_id == SERVER_ID || netstate.users[SERVER_ID].progress != USER_UNUSED) {
        return false;
    }
    MULTIPLAYER_LOG("LbNetwork_ExchangeGameplay: Host disconnected while %s turn=%lu", state, (unsigned long)turn);
    netstate.seq_nbr += 1;
    return true;
}

static TbBool user_has_relayable_history(NetUserId user)
{
    if (user < 0 || user >= MAX_NET_USERS) {
        return false;
    }
    const struct Packet *latest = get_latest_history_packet(user);
    return (latest != NULL) && ((GameTurnDelta)(get_gameturn() - latest->turn) < PACKET_HISTORY_SIZE);
}

static void send_user_repair_history(NetUserId user)
{
    if (!user_has_relayable_history(user)) {
        return;
    }
    struct RedundantPacketBundle packet_bundle;
    packet_bundle.valid_count = 0;
    const struct Packet *latest = get_latest_history_packet(user);
    const struct PacketHistory *history = &packet_history[user];
    GameTurn latest_turn = latest->turn;
    for (GameTurnDelta offset = 0; offset < PACKET_HISTORY_SIZE; offset += 1) {
        if ((GameTurn)offset > latest_turn) {
            break;
        }
        GameTurn turn = latest_turn - offset;
        const struct Packet *packet = &history->entries[turn % PACKET_HISTORY_SIZE];
        if (is_packet_empty(packet) || packet->turn != turn) {
            continue;
        }
        packet_bundle.packets[packet_bundle.valid_count] = *packet;
        packet_bundle.valid_count += 1;
    }
    size_t packet_history_size = sizeof(unsigned char) + packet_bundle.valid_count * sizeof(struct Packet);
    char *write_pos = begin_net_message(NETMSG_GAMEPLAY_REPAIR);
    char *header_pos = write_pos;
    write_pos += sizeof(struct PacketHistoryHeader);
    uLongf compressed_size = sizeof(netstate.msg_buffer) - (write_pos - netstate.msg_buffer);
    int compress_result = compress((Bytef *)write_pos, &compressed_size, (const Bytef *)&packet_bundle, packet_history_size);
    if (compress_result != Z_OK) {
        ERRORLOG("Gameplay repair history compression failed for user %d: zlib error %d", (int)user, compress_result);
        return;
    }
    struct PacketHistoryHeader header;
    header.user = user;
    header.compressed_length = (unsigned int)compressed_size;
    header.original_length = (unsigned int)packet_history_size;
    header.gameplay_generation = netstate.gameplay_generation;
    memcpy(header_pos, &header, sizeof(header));
    size_t message_size = (write_pos - netstate.msg_buffer) + compressed_size;
    if (netstate.my_id != SERVER_ID) {
        if (can_send_to_peer(SERVER_ID)) {
            MULTIPLAYER_LOG("Sending unreliable compressed gameplay repair history for user=%d to host (%lu -> %lu bytes)",
                (int)user, (unsigned long)packet_history_size, (unsigned long)compressed_size);
            netstate.sp->sendmsg_single_unsequenced(SERVER_ID, netstate.msg_buffer, message_size);
        }
        return;
    }
    MULTIPLAYER_LOG("Sending unreliable compressed gameplay repair history for user=%d to clients (%u -> %u bytes)", (int32_t)user, (uint32_t)packet_history_size, (uint32_t)compressed_size);
    send_to_active_peers(1, NetSend_Unsequenced, netstate.msg_buffer, message_size, numask_andnot(ALL_NET_USERS_MASK, numask_of(user)));
}

static void send_repair_history_if_due(int32_t resend_interval)
{
    TbClockMSec current_time = LbTimerClock();
    NetUserId user = netstate.my_id;
    if (user == SERVER_ID) {
        PlayerNumber offset;
        for (offset = 0; offset < netstate.max_users; offset += 1) {
            user = (next_repair_history_user + offset) % netstate.max_users;
            if (user_has_relayable_history(user) && (last_repair_history_send[user] == 0 || current_time - last_repair_history_send[user] >= resend_interval)) {
                break;
            }
        }
        if (offset == netstate.max_users) {
            return;
        }
        next_repair_history_user = (user + 1) % netstate.max_users;
    } else if (last_repair_history_send[user] != 0 && current_time - last_repair_history_send[user] < resend_interval) {
        return;
    }
    last_repair_history_send[user] = current_time;
    send_user_repair_history(user);
}

static TbError wait_for_missing_packets(void *server_buf, size_t frame_size, NetUserId local_user)
{
    GameTurn expected_turn = get_gameturn() - game.input_lag_turns;
    TbBool turn_complete = false;
    TbBool wait_timed_out = false;
    MULTIPLAYER_LOG("LbNetwork_ExchangeGameplay: Missing packets for turn=%lu, collecting...", (unsigned long)expected_turn);
    while (!turn_complete) {
        send_turn_sync_if_due();
        send_repair_history_if_due(REPAIR_HISTORY_RECOVERY_INTERVAL);
        netstate.sp->update(OnNewUser);
        host_spoof_dropped_user_packets();
        net_lobby_refresh_rejoin_open();
        if (host_lost(expected_turn, "waiting for")) {
            return Lb_OK;
        }
        turn_complete = have_all_turn_packets(local_user);
        for (NetUserId peer_id = 0; peer_id < MAX_NET_CONNECTIONS && !turn_complete; peer_id += 1) {
            if (!can_send_to_peer(peer_id)) {
                continue;
            }
            process_peer_msgs(peer_id, server_buf, frame_size);
            if (host_lost(expected_turn, "collecting")) {
                return Lb_OK;
            }
            turn_complete = have_all_turn_packets(local_user);
        }
        if (turn_complete || netstate.resync_pending || netstate.pending_spectator_id != INVALID_USER_ID) {
            break;
        }
        if (LbTimerClock() - missing_packets_wait_start >= FINAL_RESORT_RESYNC_RECOVERY) {
            set_flag(local_system_flags, GSF_NetGameNoSync);
            clear_flag(local_system_flags, GSF_NetSeedNoSync);
            wait_timed_out = true;
            break;
        }
        update_turn_speed_adjustment();
        network_yield_waiting_gameplay_packets();
        if (quit_game || exit_keeper) {
            netstate.seq_nbr += 1;
            return Lb_OK;
        }
    }
    TbClockMSec wait_time = LbTimerClock() - missing_packets_wait_start;
    input_lag_note_wait(wait_time);
    if (wait_timed_out) {
        WARNLOG("LbNetwork_ExchangeGameplay: Timed out waiting for turn=%lu after %dms; continuing so resync can recover",
            (unsigned long)expected_turn, (int32_t)wait_time);
    } else {
        MULTIPLAYER_LOG("LbNetwork_ExchangeGameplay: Completed wait for turn=%lu after %dms", (unsigned long)expected_turn, (int32_t)wait_time);
    }
    netstate.seq_nbr += 1;
    return Lb_OK;
}

void network_update(void *server_buf, size_t frame_size)
{
    if (netstate.sp == NULL) {
        return;
    }
    netstate.sp->update(OnNewUser);
    network_spectator_service();
    for (NetUserId peer_id = 0; peer_id < MAX_NET_CONNECTIONS; peer_id += 1) {
        if (can_send_to_peer(peer_id)) {
            process_peer_msgs(peer_id, server_buf, frame_size);
        }
    }
}

TbError LbNetwork_ExchangeGameplay(void *send_buf, void *server_buf, size_t frame_size)
{
    if (network_user_is_spectator(netstate.my_id)) {
        network_update(server_buf, frame_size);
        return Lb_OK;
    }
    if (exchange_frame_message(send_buf, server_buf, frame_size, NETMSG_GAMEPLAY_UNSEQUENCED) != Lb_OK) {
        return Lb_FAIL;
    }
    send_turn_sync_if_due();
    int32_t repair_interval = REPAIR_HISTORY_RESEND_INTERVAL;
    if (game.skip_initial_input_turns > 0) {
        repair_interval = REPAIR_HISTORY_RECOVERY_INTERVAL;
    }
    send_repair_history_if_due(repair_interval);
    network_update(server_buf, frame_size);
    update_turn_speed_adjustment();
    if (game.skip_initial_input_turns <= 0 && !netstate.resync_pending && netstate.pending_spectator_id == INVALID_USER_ID
        && !netstate_thin_mode()) {
        struct PlayerInfo *my_player = get_my_player();
        if (player_exists(my_player)) {
            NetUserId local_user = netstate.my_id;
            if (!have_all_turn_packets(local_user)) {
                missing_packets_wait_start = LbTimerClock();
                TbError result = wait_for_missing_packets(server_buf, frame_size, local_user);
                missing_packets_wait_start = 0;
                return result;
            }
        }
    }
    netstate.seq_nbr += 1;
    return Lb_OK;
}
