/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file net_exchange_common.c
 *     Shared multiplayer message exchange for Dungeon Keeper.
 * @par Purpose:
 *     Relay, dispatch and synchronized frame exchange routines.
 * @author   KeeperFX Team
 * @date     09 May 2026
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "net_exchange_common.h"
#include "chat_box.h"

#include "bflib_datetm.h"
#include "bflib_video.h"
#include "bflib_inputctrl.h"
#include "front_landview.h"
#include "frontend.h"
#include "game_legacy.h"
#include "gui_topmsg.h"
#include "keeperfx.hpp"
#include "kjm_input.h"
#include "net_game.h"
#include "net_spectator.h"
#include "net_exchange_gameplay.h"
#include "net_lobby.h"
#include "net_resync.h"
#include "packets.h"
#include "player_data.h"
#include <SDL3/SDL.h>
#include "config_keeperfx.h"
#include "config_strings.h"
#include "net_state.h"
#include "world_cards.h"
#include "dm_lobby.h"
#include "net_secure.h"
#include "world_stream.h"
#include "world_circles.h"
#include "server_admin.h"
#include "gui_msgs.h"
#include "server_roles.h"
#include "net_anticheat.h"
#include "world_misdeeds.h"
#include "world_game_menu.h"
#include "world_sword.h"
#include "world_social.h"
#include "world_faction_pick.h"
#include "world_progress.h"
#include "world_pentagram.h"
#include "builtin_server.h"
#include "world_rules.h"
#include "world_ping.h"
#include "post_inc.h"
/******************************************************************************/

// When set too high the downside is these increase bandwidth usage and possibly congestion. When set too low you get stutters (pay attention to "Stutter Avg").
#define SEND_DUPLICATE_PACKETS 3
#define REDUNDANT_PACKET_BUNDLE 3

// Tested at 10% packet loss:
// 4 duplicate and 4 redundant = Diminishing returns (no difference)
// 3 duplicate and 3 redundant = Good
// 2 duplicate and 3 redundant = Micro stutter
// 3 duplicate and 2 redundant = Micro stutter

extern void network_yield_draw_frontend(void);
extern long double host_packet_received;

void send_to_active_peers(int send_count, enum NetworkPeerSendMode send_mode, const char *buffer, size_t msg_size, NetUserMask user_mask)
{
    for (NetUserId id = 0; id < MAX_NET_CONNECTIONS; id += 1) {
        if (!numask_has(user_mask, id) || !can_send_to_peer(id)) {
            continue;
        }
        if (send_mode == NetSend_Reliable) {
            netstate.sp->sendmsg_single(id, buffer, msg_size);
            continue;
        }
        for (int i = 0; i < send_count; i += 1) {
            netstate.sp->sendmsg_single_unsequenced(id, buffer, msg_size);
        }
    }
}

static void send_exchange_message(enum NetMessageType message_type, size_t message_size, NetUserId skip_peer_id)
{
    NetUserMask user_mask = ALL_NET_USERS_MASK;
    int32_t send_count = 1;
    enum NetworkPeerSendMode send_mode = NetSend_Reliable;
    if (message_type == NETMSG_GAMEPLAY_UNSEQUENCED) {
        send_count = SEND_DUPLICATE_PACKETS;
        send_mode = NetSend_Unsequenced;
    }
    if (skip_peer_id >= 0 && skip_peer_id < MAX_NET_USERS) {
        numask_del(&user_mask, skip_peer_id);
    }
    send_to_active_peers(send_count, send_mode, netstate.msg_buffer, message_size, user_mask);
}

static TbError handle_exchange_message(NetUserId source, void *server_buf, size_t frame_size, enum NetMessageType message_type, enum NetMessageType expected_message_type, NetUserId *frame_peer_id, char *read_pos, size_t message_size)
{
    if (message_type != expected_message_type) {
        return Lb_OK;
    }
    NetUserId peer_id;
    int32_t seq_nbr;
    if (message_size < (size_t)(read_pos - netstate.msg_buffer) + 1 + sizeof(seq_nbr)) {
        WARNLOG("Message type %d from %i is too short", (int)message_type, (int)source);
        return Lb_OK;
    }
    peer_id = (NetUserId)(uint8_t)read_pos[0];
    read_pos += 1;
    if (peer_id >= MAX_NET_USERS) {
        WARNLOG("Ignoring message type %d with invalid peer ID %i from peer %i", (int)message_type, peer_id, source);
        return Lb_OK;
    }
    memcpy(&seq_nbr, read_pos, sizeof(seq_nbr));
    read_pos += sizeof(seq_nbr);
    if (source != SERVER_ID && source != peer_id) {
        WARNLOG("Peer %i tried to send message type %d for peer %i", (int)source, (int)message_type, (int)peer_id);
        return Lb_OK;
    }
    char *player_frame = (char *)server_buf + peer_id * frame_size;
    size_t payload_size = message_size - (read_pos - netstate.msg_buffer);
    TbBool relay_message = true;
    if (message_type == NETMSG_GAMEPLAY_UNSEQUENCED) {
        if (frame_size != sizeof(struct Packet)) {
            WARNLOG("Gameplay frame size mismatch (%u != %u)", (unsigned)frame_size, (unsigned)sizeof(struct Packet));
            return Lb_OK;
        }
        if (payload_size < sizeof(uint32_t) + sizeof(unsigned char)) {
            WARNLOG("Invalid gameplay packet bundle from peer %i (%u bytes)", peer_id, (unsigned)payload_size);
            return Lb_OK;
        }
        uint32_t gameplay_generation;
        memcpy(&gameplay_generation, read_pos, sizeof(gameplay_generation));
        read_pos += sizeof(gameplay_generation);
        payload_size -= sizeof(gameplay_generation);
        if (gameplay_generation != netstate.gameplay_generation) {
            return Lb_OK;
        }
        unsigned char packet_count = (unsigned char)read_pos[0];
        read_pos += 1;
        if (packet_count < 1 || packet_count > REDUNDANT_PACKET_BUNDLE || payload_size != sizeof(unsigned char) + packet_count * sizeof(struct Packet)) {
            WARNLOG("Invalid gameplay packet bundle from peer %i (%u bytes)", peer_id, (unsigned)payload_size);
            return Lb_OK;
        }
        const struct Packet *packets = (const struct Packet *)read_pos;
        relay_message = netstate.users[peer_id].ack != seq_nbr;
        if (peer_id == SERVER_ID && packets[0].turn == get_gameturn() && get_history_packet((PlayerNumber)peer_id, packets[0].turn) == NULL) {
            host_packet_received = local_state.process_turn_time;
        }
        for (unsigned char i = 0; i < packet_count; i += 1) {
            if (is_packet_empty(&packets[i])) {
                MULTIPLAYER_LOG("process_network_message: Skipping empty packet for player %d turn %lu", peer_id, (unsigned long)packets[i].turn);
                continue;
            }
            store_packet_history((PlayerNumber)peer_id, &packets[i]);
        }
        struct Packet *frame_packet = (struct Packet *)player_frame;
        *frame_packet = packets[0];
    } else {
        if (payload_size != frame_size) {
            WARNLOG("Ignoring frame message type %d from peer %i with %u bytes, expected %u bytes",
                (int)message_type, peer_id, (unsigned)payload_size, (unsigned)frame_size);
            return Lb_OK;
        }
        memcpy(player_frame, read_pos, frame_size);
    }
    netstate.users[peer_id].ack = seq_nbr;
    if (frame_peer_id != NULL) {
        *frame_peer_id = peer_id;
    }
    if (netstate.my_id == SERVER_ID && relay_message && !(netstate_thin_mode() && (message_type == NETMSG_GAMEPLAY_UNSEQUENCED))) {
        send_exchange_message(message_type, message_size, peer_id);
    }
    return Lb_OK;
}

static TbError handle_chat_message(NetUserId source, char *read_pos, size_t message_size, enum NetMessageType expected_frame_type)
{
    if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID) && (source < MAX_NET_USERS) && world_mode_active()
     && ((NetUserId)(unsigned char)read_pos[0] != source)) {
        /* an endless world: a client's chat is its own, whoever it names (as the host it could run commands); the
           others get it so too */
        NETMSG("User %d sent chat as user %d: it is user %d's", (int)source, (int)(unsigned char)read_pos[0], (int)source);
        read_pos[0] = (char)source;
    }
    NetUserId sender = (NetUserId)read_pos[0];
    const unsigned char sender_byte = (unsigned char)read_pos[0];
    read_pos += 1;
    const char *message;
    if (!read_network_message_text(&read_pos, &message, sizeof(netstate.msg_buffer) - 1)) {
        ERRORLOG("Chat message too long or not null-terminated");
        return Lb_OK;
    }
    if ((source == SERVER_ID) && (netstate.my_id != SERVER_ID)
     && ((sender_byte == SERVER_NOTICE_SENDER) || (sender_byte == SERVER_FAREWELL_SENDER))) {
        /* the server's own words: a notice (to everyone, or to this player only), or its last words before it
           drops this player (kicked, banned), which the menu shows */
        if (sender_byte == SERVER_FAREWELL_SENDER) {
            server_farewell_set(message);
        } else if (world_circles_net_notice(message)) {
            /* endless worlds: this player breached a circle (world_circles.c); not chat */
        } else if (world_misdeeds_net_notice(message)) {
            /* endless worlds: one of this player's creatures melted its vices into a sin (world_misdeeds.c) */
        } else if (world_imp_net_notice(message)) {
            /* endless worlds: this player's Create Imp was refused (world_progress.c); not chat */
        } else if (world_pentagram_net_notice(message)) {
            /* endless worlds: this player declared a Day of Rest (world_pentagram.c); not chat */
        } else if (builtin_server_pause_notice(message)) {
            /* the server's pause started or ended (B2) */
        } else if (builtin_server_message_notice(message)) {
            /* Option B: a message single player's game logic added, from the built-in server (D39); not chat */
        } else if (builtin_server_save_notice(message)) {
            /* Option B: the built-in server saved the game, or could not (the Save this game asked for, D55) */
        } else if (builtin_server_online_notice(message)) {
            /* Option B: the built-in server went Online or offline, or moved its port (the pause menu's Online) */
        } else if (world_game_menu_assist_notice(message)) {
            /* The requesting Keeper only. A status reply is never chat. */
        } else if (world_sword_net_notice(message)) {
            /* endless worlds: the server puts this player into a raid's hero (world_sword.c); not chat */
        } else if (world_social_net_notice(message)) {
            /* endless worlds: top-of-screen notice from Social rules (e.g. unfriend blocked while on ally's land) */
        } else if (world_faction_pick_net_notice(message)) {
            /* endless worlds: server asks new online joiner to choose Keeper or Undead before generating a dungeon */
        } else {
            world_client_test_notice(message); /* (test switch) */
            char buf[640];
            const char *shown = world_mode_active() ? world_game_menu_notice_text(message, buf, sizeof(buf)) : message;
            if (chat_box_active())
                chat_box_add(-1, shown);
            else
                message_add(MsgType_Blank, 0, shown);
        }
        return Lb_OK;
    }
    if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID) && (source < MAX_NET_CONNECTIONS)
     && world_faction_pick_server_request((int)source, message)) {
        return Lb_OK; /* endless worlds: new joiner's faction choice before dungeon creation; not chat */
    }
    if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID) && (source < MAX_NET_USERS)
     && builtin_server_save_request((int)source, message)) {
        return Lb_OK; /* Option B: its owner's Save (D55); not chat */
    }
    if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID) && (source < MAX_NET_USERS)
     && builtin_server_online_request((int)source, message)) {
        return Lb_OK; /* Option B: its owner's Online (the pause menu); not chat */
    }
    if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID) && (source < MAX_NET_USERS) && !anticheat_chat_allowed(source)) {
        server_admin_notice(source, "You are sending messages too fast.");
        return Lb_OK;
    }
    if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID) && netstate_dedicated() && world_rule_roles()
     && (source < MAX_NET_USERS)) {
        /* roles (server_roles.c; D62, a rule: not on single player's built-in server): a command a role gives runs here (or is refused, with a notice) and goes no further;
           chat needs the chat permission */
        if ((message[0] == cmd_char) && server_admin_player_command(source, message + 1))
            return Lb_OK;
        if ((message[0] == '/') && world_mode_active()) {
            /* endless worlds (2026-11-10): "/" commands as in Keeper Server's console, never chat; /help lists them */
            if (!server_admin_player_command_as(source, message + 1, '/')) {
                char msg[160];
                snprintf(msg, sizeof(msg), "Unknown command: %.40s. Type /help for yours.", message);
                server_admin_notice(source, msg);
            }
            return Lb_OK;
        }
        if ((message[0] != cmd_char) && !server_roles_user_can(source, RolP_Chat)) {
            server_admin_notice(source, "You can't chat on this server.");
            return Lb_OK;
        }
    }
    if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID) && (source < MAX_NET_USERS) && !world_rule_roles()
     && (message[0] == cmd_char) && server_admin_world_command(source, message + 1)) {
        return Lb_OK; /* a world's own command where the server has no roles (single player's built-in server, 2026-12-09) */
    }
    if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID) && !netstate_dedicated() && (source < MAX_NET_USERS)
     && (message[0] == '/') && world_mode_active()) {
        /* a hosted endless world has no roles: its "/" lines aren't chat either */
        server_admin_notice(source, "Server commands work on a dedicated server (Keeper Server), not in a hosted world.");
        return Lb_OK;
    }
    if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID) && netstate_dedicated() && world_rule_roles()
     && (message[0] != cmd_char)) {
        const PlayerNumber plyr = (source < MAX_NET_USERS) ? get_user_state(source)->player_id : PLAYER_NONE;
        if (server_admin_user_muted(source)) {
            /* only this player hears it; the others never get the line */
            server_admin_notice(source, "You were muted.");
            server_admin_log("muted", "%s (muted): %s", netstate.users[source].name, message);
            return Lb_OK;
        }
        server_admin_chat(source, plyr, netstate.users[source].name, message);
    }
    if ((expected_frame_type == NETMSG_GAMEPLAY_UNSEQUENCED) && netstate_is_client()) { /* mp: D2 */
        /* thin client: nothing is simulated here, so chat shows at once (console commands run on the server) */
        if (message[0] != cmd_char)
            process_gameplay_chat_message(sender, message, -1, -1);
        return Lb_OK;
    }
    if (expected_frame_type == NETMSG_GAMEPLAY_UNSEQUENCED) {
        int32_t pos[2] = {-1, -1};
        if ((size_t)(read_pos - netstate.msg_buffer) + sizeof(pos) <= message_size)
            memcpy(pos, read_pos, sizeof(pos));
        queue_gameplay_chat_message(sender, message, pos[0], pos[1]);
    } else {
        process_frontend_chat_message(sender, message);
    }
    if (netstate.my_id == SERVER_ID && source != SERVER_ID) {
        send_to_active_peers(1, NetSend_Reliable, netstate.msg_buffer, message_size, numask_andnot(ALL_NET_USERS_MASK, numask_of(source)));
    }
    return Lb_OK;
}

TbBool read_network_message_text(char **read_pos, const char **text, size_t max_len)
{
    size_t max_read = sizeof(netstate.msg_buffer) - (*read_pos - netstate.msg_buffer);
    size_t len = strnlen(*read_pos, max_read);
    if (len >= max_read || len > max_len) {
        return false;
    }
    *text = *read_pos;
    *read_pos += len + 1;
    return true;
}

// safe copy + nul terminator
void copy_chat_message(char *dst, const char *src)
{
    const size_t len = strnlen(src, PLAYER_MP_MESSAGE_LEN - 1);
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/* This channel never enters broadcast chat, command handling, the public
 * history, or the game-state stream. Only the server supplies a sender ID. */
void send_hellhound_chat(uint32_t session, const char *text)
{
    if (!netstate_is_client() || !session || !text || !text[0]) /* mp: net */
        return;
    char *out = begin_net_message(NETMSG_HELLHOUND_CHAT);
    memcpy(out, &session, sizeof(session));
    out += sizeof(session);
    *out++ = 0;
    copy_chat_message(out, text);
    send_message_buffer(SERVER_ID, out + strlen(out) + 1);
}

static TbError handle_hellhound_chat(NetUserId source, char *payload, size_t len)
{
    const size_t head = sizeof(uint32_t) + 1;
    if (!world_mode_active() || netstate.phase != NetPhase_InGame || len < head + 2 ||
        len > head + PLAYER_MP_MESSAGE_LEN || memchr(payload + head, 0, len - head) != payload + len - 1)
        return Lb_OK;
    const char *text = payload + head;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
        if (*p < 32)
            return Lb_OK;
    uint32_t session;
    memcpy(&session, payload, sizeof(session));
    if (netstate_is_server()) {
        if (source <= SERVER_ID || source >= MAX_NET_USERS || !hh_in_team(source) ||
            !session || game.hh_members[source].session != session || !anticheat_chat_allowed(source) ||
            (netstate_dedicated() && world_rule_roles() && !server_roles_user_can(source, RolP_Chat)))
            return Lb_OK;
        /* The inbound message is still in msg_buffer. Echo privately to the
           author too, so a rejected send is never displayed as delivered. */
        payload[sizeof(session)] = (char)source;
        NetUserId team[HH_TEAM];
        const int n = hh_members(game.hh_members[source].leader, team);
        for (int i = 0; i < n; ++i) {
            const NetUserId dest = team[i];
            if (IsUserActive(dest) && game.hh_members[dest].state == game.hh_members[source].state &&
                game.hh_members[dest].session == session)
                send_message_buffer(dest, payload + len);
        }
    } else if (netstate_is_client() && source == SERVER_ID) { /* mp: net */
        if (getenv("KFX_HH_TEST"))
            SYNCLOG("Hellhound test: private packet delivered from user %d", (unsigned char)payload[sizeof(session)]);
        hh_team_receive((unsigned char)payload[sizeof(session)], session, text);
    }
    return Lb_OK;
}

void send_network_chat_message(NetUserId sender, const char *message)
{
    send_network_chat_message_at(sender, message, -1, -1);
}

void send_network_chat_message_at(NetUserId sender, const char *message, int32_t cursor_x, int32_t cursor_y)
{
    if (network_user_is_spectator(netstate.my_id)) {
        if (netstate.phase == NetPhase_InGame && message[0] != '\0' && message[0] != '\x01' && !network_spectator_chat_visible) {
            show_onscreen_msg(5 * turns_per_second, get_string(GUIStr_NetSpectatorChatDisabled));
        }
        char *write_pos = begin_net_message(NETMSG_SPECTATOR_CHAT);
        *write_pos++ = netstate.my_id;
        *write_pos++ = 0;
        snprintf(write_pos, PLAYER_MP_MESSAGE_LEN, "%s", message);
        write_pos += strlen(write_pos) + 1;
        send_remote_buffer(write_pos);
        return;
    }
    char *write_pos = begin_net_message(NETMSG_CHATMESSAGE);
    *write_pos = sender;
    write_pos += 1;
    strcpy(write_pos, message);
    write_pos += strlen(message) + 1;
    if (message[0] == cmd_char)
    {
        const int32_t pos[2] = {cursor_x, cursor_y};
        memcpy(write_pos, pos, sizeof(pos));
        write_pos += sizeof(pos);
    }
    send_remote_buffer(write_pos);
}


TbBool can_send_to_peer(NetUserId peer_id)
{
    return (peer_id != netstate.my_id) &&
        (netstate.users[peer_id].progress != USER_UNUSED) &&
        (network_is_host() || peer_id == SERVER_ID);
}

TbBool all_expected_exchange_frames_received(const TbBool has_received_frame[MAX_NET_USERS], TbBool is_host)
{
    for (NetUserId peer_id = 0; peer_id < netstate.max_users; peer_id += 1) {
        if (is_host && !can_send_to_peer(peer_id)) {
            continue;
        }
        if (!is_host && (peer_id == netstate.my_id || !IsUserActive(peer_id))) {
            continue;
        }
        if (!has_received_frame[peer_id]) {
            return false;
        }
    }
    return true;
}

TbError exchange_frame_message(void *send_buf, void *server_buf, size_t frame_size, enum NetMessageType msg_type)
{
    if (netstate.my_id < 0 || netstate.my_id >= netstate.max_users) {
        ERRORLOG("Invalid my_id %i in network exchange (disconnected?)", netstate.my_id);
        return Lb_FAIL;
    }
    netstate.sp->update(OnNewUser);
    char *my_frame = (char *)server_buf + netstate.my_id * frame_size;
    memcpy(my_frame, send_buf, frame_size);
    char *write_pos = begin_net_message(msg_type);
    *write_pos = (char)netstate.my_id;
    write_pos += 1;
    memcpy(write_pos, &netstate.seq_nbr, sizeof(netstate.seq_nbr));
    write_pos += sizeof(netstate.seq_nbr);
    if (msg_type == NETMSG_GAMEPLAY_UNSEQUENCED) {
        memcpy(write_pos, &netstate.gameplay_generation, sizeof(netstate.gameplay_generation));
        write_pos += sizeof(netstate.gameplay_generation);
        const struct Packet *current_packet = (const struct Packet *)send_buf;
        unsigned char *packet_count = (unsigned char *)write_pos;
        *packet_count = 1;
        write_pos += 1;
        memcpy(write_pos, current_packet, sizeof(struct Packet));
        write_pos += sizeof(struct Packet);
        for (GameTurnDelta offset = 1; offset < PACKET_HISTORY_SIZE && *packet_count < REDUNDANT_PACKET_BUNDLE; offset += 1) {
            if ((GameTurn)offset > current_packet->turn) {
                break;
            }
            const struct Packet *history_packet = get_history_packet((PlayerNumber)netstate.my_id, current_packet->turn - offset);
            if (history_packet == NULL) {
                continue;
            }
            memcpy(write_pos, history_packet, sizeof(struct Packet));
            write_pos += sizeof(struct Packet);
            *packet_count += 1;
        }
    } else {
        memcpy(write_pos, send_buf, frame_size);
        write_pos += frame_size;
    }
    size_t message_size = write_pos - netstate.msg_buffer;
    send_exchange_message(msg_type, message_size, INVALID_USER_ID);
    return Lb_OK;
}

TbError process_network_message(NetUserId source, void *server_buf, size_t frame_size, enum NetMessageType expected_frame_type, NetUserId *frame_peer_id)
{
    if (frame_peer_id != NULL) {
        *frame_peer_id = INVALID_USER_ID;
    }
    const char *message_buffer;
    size_t message_size = netstate.sp->peekmsg(source, &message_buffer);
    if (message_size == 0) {
        ERRORLOG("Problem reading message from %u", source);
        return Lb_FAIL;
    }
    if (source == SERVER_ID && network_user_is_spectator(netstate.my_id) && message_buffer[0] == NETMSG_RESYNC_DATA) {
        TbError result = Lb_FAIL;
        if (expected_frame_type != NETMSG_SPECTATOR_BOOTSTRAP && message_size <= 16 * 1024 * 1024 && apply_recorded_resync(message_buffer, message_size)) {
            result = Lb_OK;
        }
        netstate.sp->readmsg(source, netstate.msg_buffer, 0);
        return result;
    }
    if (source == SERVER_ID && message_buffer[0] == NETMSG_STATE_TURN) {
        if (netstate_is_client()) { /* mp: net */
            netstate_client_receive(message_buffer + 1, message_size - 1);
        }
        netstate.sp->readmsg(source, netstate.msg_buffer, 0);
        return Lb_OK;
    }
    if (source == SERVER_ID && netstate_is_client() && !network_user_is_spectator(netstate.my_id) && message_buffer[0] == NETMSG_RESYNC_DATA) { /* mp: net */
        netstate.sp->readmsg(source, netstate.msg_buffer, 0);
        return Lb_OK;
    }
    if (source == SERVER_ID && !network_is_host() && !network_user_is_spectator(netstate.my_id) && expected_frame_type == NETMSG_GAMEPLAY_UNSEQUENCED && message_buffer[0] == NETMSG_RESYNC_DATA) {
        netstate.resync_pending = true;
        return Lb_OK;
    }
    size_t read_size = netstate.sp->readmsg(source, netstate.msg_buffer, sizeof(netstate.msg_buffer));
    if (read_size == 0) {
        ERRORLOG("Problem reading message from %u", source);
        return Lb_FAIL;
    }
    if (message_size > sizeof(netstate.msg_buffer)) {
        return Lb_OK;
    }
    message_size = read_size;
    netstate.msg_buffer_null = '\0';
    if (message_size < sizeof(netstate.msg_buffer)) {
        netstate.msg_buffer[message_size] = '\0';
    }
    char *read_pos = netstate.msg_buffer;
    enum NetMessageType message_type = (enum NetMessageType)read_pos[0];
    read_pos += 1;
    size_t payload_size = message_size - 1;
    if (netstate.my_id == SERVER_ID && source != SERVER_ID && !IsUserActive(source) && message_type != NETMSG_LOGIN && message_type != NETMSG_KEYREQ) {
        return Lb_OK;
    }
    if (netstate.my_id == SERVER_ID && source != SERVER_ID && network_user_is_spectator(source) && message_type != NETMSG_LOGIN && message_type != NETMSG_SPECTATOR_READY && message_type != NETMSG_SPECTATOR_CHAT && message_type != NETMSG_STATE_CAPS && message_type != NETMSG_KEYREQ) {
        WARNLOG("Rejecting message type %d from spectator %d", (int)message_type, source);
        return Lb_OK;
    }
    switch (message_type) {
    case NETMSG_LOGIN:
        return process_login_message(source, read_pos, netstate.msg_buffer + message_size);
    case NETMSG_USERUPDATE:
        return process_user_update_message(source, read_pos, netstate.msg_buffer + message_size);
    case NETMSG_FRONTEND:
    case NETMSG_STARTUP_SYNC:
    case NETMSG_GAMEPLAY_UNSEQUENCED:
        if (message_type == NETMSG_GAMEPLAY_UNSEQUENCED && (network_user_is_spectator(netstate.my_id) || netstate_is_client())) { /* mp: net */
            return Lb_OK;
        }
        return handle_exchange_message(source, server_buf, frame_size, message_type, expected_frame_type, frame_peer_id, read_pos, message_size);
    case NETMSG_UNPAUSE:
        return process_network_unpause_message(source, payload_size);
    case NETMSG_ARENA:
        if (netstate.phase == NetPhase_InGame && dm_room.online)
            dm_online_message(source,read_pos,payload_size);
        return Lb_OK;
    case NETMSG_PROFILE:
        if (netstate.phase == NetPhase_InGame)
            world_cards_message(source,read_pos,payload_size);
        return Lb_OK;
    case NETMSG_WORLD_PING:
        if (netstate.phase == NetPhase_InGame)
            world_ping_message(source,read_pos,payload_size);
        return Lb_OK;
    case NETMSG_HELLHOUND_CHAT:
        return handle_hellhound_chat(source, read_pos, payload_size);
    case NETMSG_CHATMESSAGE:
        if (network_user_is_spectator(netstate.my_id)
         && !((source == SERVER_ID) && (message_size > 1)
          && (((unsigned char)read_pos[0] == SERVER_NOTICE_SENDER) || ((unsigned char)read_pos[0] == SERVER_FAREWELL_SENDER)))) {
            /* (players' chat isn't a watcher's; the server's notices are: Endless Keeper 2026-11-15, a joiner waiting for
               its party partner saw a black view and none of the server's reasons) */
            return Lb_OK;
        }
        return handle_chat_message(source, read_pos, message_size, expected_frame_type);
    case NETMSG_GAMEPLAY_REPAIR:
        /* a thin-client server has no lockstep packets to repair: it was relayed to every player, a 99-fold amplifier
           for one client (audit 2026-11-21) */
        if (netstate_thin_mode() && (netstate.my_id == SERVER_ID))
            return Lb_OK;
        if (read_repair_packet_history(source, read_pos, message_size - (read_pos - netstate.msg_buffer)) && netstate.my_id == SERVER_ID && source != SERVER_ID) {
            send_to_active_peers(1, NetSend_Unsequenced, netstate.msg_buffer, message_size, numask_andnot(ALL_NET_USERS_MASK, numask_or(numask_of(source), numask_of(netstate.my_id))));
        }
        return Lb_OK;
    case NETMSG_GAMEPLAY_TURN_SYNC:
        if (network_user_is_spectator(netstate.my_id)) {
            return Lb_OK;
        }
        return process_network_turn_sync_message(source, read_pos, payload_size);
    case NETMSG_SPECTATOR_TURN:
        return process_network_spectator_turn_message(source, read_pos, payload_size);
    case NETMSG_SPECTATOR_BOOTSTRAP:
        return process_network_spectator_bootstrap(source, read_pos, payload_size);
    case NETMSG_SPECTATOR_READY:
        return process_network_spectator_ready(source, read_pos, payload_size);
    case NETMSG_SPECTATOR_CHAT:
        return process_network_spectator_chat(source, read_pos, payload_size);
    case NETMSG_SPECTATOR_NOTICE:
        return process_network_spectator_notice(source, read_pos, payload_size);
    case NETMSG_SPECTATOR_CONVERSION:
        return process_network_spectator_conversion(source, read_pos, payload_size);
    case NETMSG_LOBBY_SETTINGS:
        return process_lobby_settings_message(source, read_pos, payload_size);
    case NETMSG_SPECTATOR_SEAT:
        return process_network_spectator_seat(source, read_pos, payload_size);
    case NETMSG_STATE_CAPS:
        if (netstate_is_server())
            netstate_server_caps(source, read_pos, payload_size);
        return Lb_OK;
    case NETMSG_KEYREQ:
        if ((netstate.my_id == SERVER_ID) && (source != SERVER_ID))
            netsec_server_keyreq(source, read_pos, payload_size);
        return Lb_OK;
    case NETMSG_KEYINFO:
        if ((source == SERVER_ID) && (netstate.my_id != SERVER_ID))
            netsec_client_keyinfo(read_pos, payload_size);
        return Lb_OK;
    case NETMSG_ROLES:
        if ((source == SERVER_ID) && (netstate.my_id != SERVER_ID))
            roles_client_receive(read_pos, payload_size);
        return Lb_OK;
    default:
        return Lb_OK;
    }
}

TbError exchange_frame_block(enum NetMessageType msg_type, void *send_buf, void *server_buf, size_t frame_size)
{
    TbBool frontend_exchange;
    TbClockMSec exchange_timeout;
    if (msg_type == NETMSG_FRONTEND) {
        frontend_exchange = true;
        exchange_timeout = TIMEOUT_LOBBY_EXCHANGE;
    } else if (msg_type == NETMSG_STARTUP_SYNC) {
        frontend_exchange = false;
        exchange_timeout = PEER_TIMEOUT_MS;
    } else {
        ERRORLOG("exchange_frame_block unsupported message type %d", (int)msg_type);
        return Lb_FAIL;
    }
    if (exchange_frame_message(send_buf, server_buf, frame_size, msg_type) != Lb_OK) {
        return Lb_FAIL;
    }

    const struct ScreenPacket *screen_packets = (const struct ScreenPacket *)server_buf;
    TbBool has_received_frame[MAX_NET_USERS] = {false};
    TbBool is_host = network_is_host();
    TbClockMSec wait_start_time = LbTimerClock();
    TbBool stop_waiting = false;
    while (LbTimerClock() - wait_start_time < exchange_timeout) {
        if (frontend_exchange && frontend_menu_state == FeSt_START_MPLEVEL) {
            break;
        }
        if (frontend_exchange && frame_size == sizeof(struct ScreenPacket)) {
            for (NetUserId peer_id = 0; peer_id < netstate.max_users; peer_id += 1) {
                const struct ScreenPacket *packet = &screen_packets[peer_id];
                if ((packet->networkstatus_flags & NetStat_PlayerConnected) == 0) {
                    continue;
                }
                unsigned char action = screen_packet_action(packet);
                if (action == NetAct_OpenLandView || (action == NetAct_HostStartLevel && packet->action_par1 > 0)) {
                    stop_waiting = true;
                    break;
                }
            }
        }
        for (int pass = 0; pass < 2 && !stop_waiting; pass += 1) {
            if (pass > 0) {
                netstate.sp->update(OnNewUser);
            }
            for (NetUserId peer_id = 0; peer_id < netstate.max_users && !stop_waiting; peer_id += 1) {
                if (!can_send_to_peer(peer_id)) {
                    continue;
                }
                while (netstate.sp->msgready(peer_id, 0)) {
                    NetUserId frame_peer_id;
                    process_network_message(peer_id, server_buf, frame_size, msg_type, &frame_peer_id);
                    if (frame_peer_id != INVALID_USER_ID) {
                        has_received_frame[frame_peer_id] = true;
                    }
                    if (frontend_exchange && frontend_menu_state == FeSt_START_MPLEVEL) {
                        stop_waiting = true;
                        break;
                    }
                }
            }
        }
        if (stop_waiting) {
            break;
        }
        if (all_expected_exchange_frames_received(has_received_frame, is_host)) {
            break;
        }
        if (frontend_exchange) {
            network_yield_draw_frontend();
        } else {
            if (!poll_inputs()) {
                exit_keeper = 1;
            }
            if (quit_game || exit_keeper) {
                break;
            }
        }
        SDL_Delay(1);
    }
    TbBool frames_received = all_expected_exchange_frames_received(has_received_frame, is_host);
    netstate.seq_nbr += 1;
    if (!frontend_exchange && !frames_received) {
        return Lb_FAIL;
    }
    return Lb_OK;
}

void process_peer_msgs(NetUserId peer_id, void *server_buf, size_t frame_size)
{
    if (peer_id == SERVER_ID && network_user_is_spectator(netstate.my_id) && !netstate_is_client()) { /* mp: net */
        network_spectator_receive_turns(server_buf, frame_size);
        return;
    }
    while (!netstate.resync_pending && netstate.pending_spectator_id == INVALID_USER_ID && netstate.sp->msgready(peer_id, 0)) {
        if (!anticheat_message_allowed(peer_id))
            break; /* a flood: the rest waits in the connection's queue */
        process_network_message(peer_id, server_buf, frame_size, NETMSG_GAMEPLAY_UNSEQUENCED, NULL);
    }
}

void wait_for_all_players(void)
{
    if (!network_is_active() || net_join_role == NetRole_Spectator) {
        return;
    }

    const TbClockMSec resend_interval = 50;
    uint32_t sync_generation = netstate.gameplay_generation;
    TbBool has_received_frame[MAX_NET_USERS] = {false};
    TbBool is_host = network_is_host();
    enum NetMessageType send_message_type;
    enum NetMessageType expected_message_type;
    if (is_host) {
        send_message_type = NETMSG_HOST_DECLARES_START;
        expected_message_type = NETMSG_CLIENT_IS_READY;
    } else {
        send_message_type = NETMSG_CLIENT_IS_READY;
        expected_message_type = NETMSG_HOST_DECLARES_START;
    }
    TbClockMSec wait_start_time = LbTimerClock();
    TbClockMSec last_send_time = wait_start_time - resend_interval;
    TbError result = Lb_FAIL;
    while (result != Lb_OK && LbTimerClock() - wait_start_time < PEER_TIMEOUT_MS) {
        TbClockMSec now = LbTimerClock();
        if (now - last_send_time >= resend_interval) {
            if (!is_host || all_expected_exchange_frames_received(has_received_frame, is_host)) {
                netstate.msg_buffer[0] = send_message_type;
                memcpy(netstate.msg_buffer + 1, &sync_generation, sizeof(sync_generation));
                if (!is_host) {
                    if (!can_send_to_peer(SERVER_ID)) {
                        ERRORLOG("Network synchronization wait failed: could not send NETMSG_CLIENT_IS_READY packet");
                        return;
                    }
                    netstate.sp->sendmsg_single_unsequenced(SERVER_ID, netstate.msg_buffer, 1 + sizeof(sync_generation));
                } else {
                    send_to_active_peers(1, NetSend_Reliable, netstate.msg_buffer, 1 + sizeof(sync_generation), numask_andnot(ALL_NET_USERS_MASK, numask_of(netstate.my_id)));
                    result = Lb_OK;
                }
            }
            last_send_time = now;
        }
        netstate.sp->update(OnNewUser);
        for (NetUserId peer_id = 0; peer_id < netstate.max_users && result != Lb_OK; peer_id += 1) {
            if (!can_send_to_peer(peer_id)) {
                continue;
            }
            while (result != Lb_OK && netstate.sp->msgready(peer_id, 0)) {
                size_t message_size = netstate.sp->msgready(peer_id, 0);
                if (process_network_message(peer_id, NULL, 0, expected_message_type, NULL) != Lb_OK) {
                    ERRORLOG("Network synchronization wait failed: could not process wait packet from peer %d", (int)peer_id);
                    return;
                }
                enum NetMessageType message_type = (enum NetMessageType)netstate.msg_buffer[0];
                if (message_type != expected_message_type || message_size != 1 + sizeof(sync_generation)) {
                    continue;
                }
                uint32_t received_generation;
                memcpy(&received_generation, netstate.msg_buffer + 1, sizeof(received_generation));
                if (received_generation != sync_generation) {
                    continue;
                }
                if (is_host) {
                    if (peer_id == SERVER_ID) {
                        WARNLOG("Peer %i sent invalid NETMSG_CLIENT_IS_READY", (int)peer_id);
                        continue;
                    }
                    has_received_frame[peer_id] = true;
                    continue;
                }
                if (peer_id != SERVER_ID) {
                    WARNLOG("Peer %i sent invalid NETMSG_HOST_DECLARES_START", (int)peer_id);
                    continue;
                }
                result = Lb_OK;
            }
        }
        if (result != Lb_OK) {
            if (!poll_inputs()) {
                exit_keeper = 1;
                return;
            }
            SDL_Delay(1);
        }
    }
    netstate.seq_nbr += 1;
    if (result != Lb_OK) {
        ERRORLOG("Network synchronization wait failed: PEER_TIMEOUT_MS expired after %d ms", PEER_TIMEOUT_MS);
    }
}
