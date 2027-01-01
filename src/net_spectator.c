/** @file net_spectator.c: network spectators (icons, notices, chat, resyncs) and the server seating joiners, reconnects and co-op parties into keeper seats. */
#include "pre_inc.h"
#include "net_spectator.h"
#include "observer.h"

#include "bflib_datetm.h"
#include "bflib_inputctrl.h"
#include "config_strings.h"
#include "game_legacy.h"
#include "front_network.h"
#include "frontend.h"
#include "gui_frontmenu.h"
#include "gui_msgs.h"
#include "gui_topmsg.h"
#include "kjm_input.h"
#include "local_camera.h"
#include "net_exchange_common.h"
#include "net_exchange_gameplay.h"
#include "net_game.h"
#include "net_input_lag.h"
#include "net_lobby.h"
#include "net_resync.h"
#include "packets.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "replay.h"
#include "roomspace_input.h"
#include "sprites.h"
#include "keeperfx.hpp"
#include <stddef.h>
#include <SDL3/SDL.h>
#include "net_state.h"
#include "world_stream.h"
#include "bflib_enet.h"
#include "server_admin.h"
#include "net_anticheat.h"
#include "thing_list.h"
#include "thing_data.h"
#include "creature_control.h"
#include "chat_box.h"
#include "builtin_server.h"
#include "world_game_rules.h"
#include "world_faction_pick.h"
#include "world_progress.h"
#include "config_creature.h"
#include "thing_creature.h"
#include "engine_camera.h"
#include "world_text.h"
#include "dm_lobby.h"
#include "online_host.h"
#include "post_inc.h"

#define THIN_JOIN_LOAD_MS 120000
#define THIN_WATCHERS_MAX 8 /* seatless watchers an endless server keeps (each is sent the whole world) */


#ifdef __cplusplus
extern "C" {
#endif

struct SpectatorTurn {
    GameTurn turn;
    TbBigChecksum checksum;
    uint8_t input_lag_turns;
    uint16_t skip_initial_input_turns;
    uint8_t operation_flags;
    uint8_t chat_count;
    struct Packet packets[MAX_NET_USERS];
    struct QueuedGameplayChat chat[GAMEPLAY_CHAT_QUEUE_LEN];
};

#define SPECTATOR_TURN_BUFFER_SIZE 256
#define SPECTATOR_CONVERSION_REPLY_SIZE 2
#define SPECTATOR_SEAT_REPLY_SIZE 3

enum SpectatorNotice {
    SpectatorNotice_Left,
    SpectatorNotice_Joined,
    SpectatorNotice_BecameSpectator,
    SpectatorNotice_BecamePlayer,
    SpectatorNotice_PlayerLeft,
    SpectatorNotice_PlayerTimedOut,
    SpectatorNotice_Count,
};

static const TextStringId spectator_notice_strings[SpectatorNotice_Count] = {
    GUIStr_NetSpectatorLeft,
    GUIStr_NetSpectatorJoined,
    GUIStr_NetPlayerBecameSpectator,
    GUIStr_NetSpectatorBecamePlayer,
    GUIStr_NetPlayerLeftGame,
    GUIStr_NetPlayerTimedOut,
};

static struct SpectatorTurn spectator_turns[SPECTATOR_TURN_BUFFER_SIZE];
static int32_t spectator_turn_index;
static TbBool spectator_catching_up;
int32_t network_spectator_turn_count;
static struct SpectatorTurn spectator_send_turn;
static int32_t spectator_send_turn_pending;
static SDL_Thread *spectator_resync_thread;
static char *spectator_resync_message;
static size_t spectator_resync_size;
static struct SpectatorTurn spectator_resync_turns[SPECTATOR_TURN_BUFFER_SIZE];
static int32_t spectator_resync_turn_count;
TbBool network_spectator_desynced;
static NetUserMask network_spectators;
/* Seatless watchers of a full world (they are sent the world; a joiner not seated yet is sent nothing: audit
   2026-11-21, a joiner got the whole world unfogged, 60 s of it during a party wait). */
static NetUserMask thin_watching;
static NetUserMask full_noted;
TbBool network_spectator_resync_pending;
TbBool network_spectator_resync_requested;
TbBool network_spectator_chat_visible;
static TbBool seat_camera_pending;
static uint8_t seat_input_lag_turns;

#define SPECTATOR_ICON_COUNT ((GPS_creatr_icon_tentc_std - GPS_creatr_icon_wizrd_std) / 2 + 2)

static uint32_t spectator_icon_seed;
static char spectator_icon_names[SPECTATOR_ICON_COUNT][sizeof(netstate.users[0].name)];

void network_spectator_init_icons(uint32_t seed)
{
    if (!network_is_host()) {
        return;
    }
    memset(spectator_icon_names, 0, sizeof(spectator_icon_names));
    spectator_icon_seed = seed;
}

static void assign_spectator_icon(NetUserId sender)
{
    const char *name = netstate.users[sender].name;
    uint32_t used = 0;
    for (NetUserId id = MAX_NET_USERS; id < MAX_NET_CONNECTIONS; id++) {
        used |= UINT32_C(1) << netstate.users[id].spectator_icon;
    }
    int32_t available = 0;
    int32_t available_count = 0;
    for (int32_t icon = 1; icon <= SPECTATOR_ICON_COUNT; icon++) {
        if ((used & (UINT32_C(1) << icon)) != 0) {
            continue;
        }
        if (strcmp(spectator_icon_names[icon - 1], name) == 0) {
            available = icon;
            break;
        }
        if (spectator_icon_names[icon - 1][0] == '\0' && LB_RANDOM(++available_count, &spectator_icon_seed) == 0) {
            available = icon;
        }
    }
    netstate.users[sender].spectator_icon = available;
    if (available != 0) {
        snprintf(spectator_icon_names[available - 1], sizeof(spectator_icon_names[0]), "%s", name);
    }
}

TbBool network_user_is_spectator(NetUserId user_id)
{
    return user_id >= MAX_NET_USERS && user_id < MAX_NET_CONNECTIONS;
}

static void spectator_message_add(int32_t icon, const char *text)
{
    if (chat_box_active()) {
        chat_box_add(-1, text); /* Endless Keeper: the chat box, not the notification lines as well */
        return;
    }
    if (icon == 0) {
        message_add(MsgType_Blank, 0, text);
        return;
    }
    int32_t sprite = GPS_creatr_icon_wizrd_std + 2 * (icon - 1);
    if (icon == SPECTATOR_ICON_COUNT) {
        sprite = GPS_creatr_icon_orc_std;
    }
    message_add(MsgType_Spectator, sprite, text);
}

TbError process_network_spectator_notice(NetUserId source, const char *buffer, size_t size)
{
    if (source != SERVER_ID || size < 4 || size > 2 + sizeof(netstate.users[0].name)
     || (uint8_t)buffer[0] >= SpectatorNotice_Count || (uint8_t)buffer[1] > SPECTATOR_ICON_COUNT
     || buffer[size - 1] != '\0' || memchr(buffer + 2, '\0', size - 3) != NULL) {
        return Lb_FAIL;
    }
    replay_record_spectator_notice(buffer, size);
    char text[sizeof(game.messages[0].text)];
    snprintf(text, sizeof(text), get_string(spectator_notice_strings[(uint8_t)buffer[0]]), buffer + 2);
    if (((uint8_t)buffer[0] == SpectatorNotice_PlayerLeft) || ((uint8_t)buffer[0] == SpectatorNotice_PlayerTimedOut)) {
        message_add(MsgType_Blank, 0, text);
        return Lb_OK;
    }
    spectator_message_add((uint8_t)buffer[1], text);
    return Lb_OK;
}

static void send_spectator_notice(NetUserId user, enum SpectatorNotice notice, NetUserMask recipients)
{
    char *write_pos = begin_net_message(NETMSG_SPECTATOR_NOTICE);
    *write_pos++ = notice;
    *write_pos++ = netstate.users[user].spectator_icon;
    snprintf(write_pos, sizeof(netstate.users[user].name), "%s", netstate.users[user].name);
    write_pos += strlen(write_pos) + 1;
    process_network_spectator_notice(SERVER_ID, netstate.msg_buffer + 1, write_pos - netstate.msg_buffer - 1);
    send_to_active_peers(1, NetSend_Reliable, netstate.msg_buffer, write_pos - netstate.msg_buffer, recipients);
}

void network_spectator_notify(NetUserId user, TbBool joined)
{
    if (!network_is_host() || !network_user_is_spectator(user) || netstate.phase != NetPhase_InGame) {
        return;
    }
    /* A new connection can take this slot before the next seating pass. */
    numask_del(&thin_watching, user);
    numask_del(&full_noted, user);
    if (joined && netstate_thin_mode() && !netstate.users[user].spectator_conversion_requested) {
        return; /* an endless world: told when it is seated ("has joined the game"), or when no seat is free */
    }
    enum SpectatorNotice notice = SpectatorNotice_Left;
    if (joined && netstate.users[user].spectator_conversion_requested) {
        notice = SpectatorNotice_BecameSpectator;
    } else if (joined) {
        notice = SpectatorNotice_Joined;
    }
    NetUserMask recipients = ALL_NET_CONNECTIONS_MASK;
    if (!joined) {
        numask_del(&recipients, user);
    }
    send_spectator_notice(user, notice, recipients);
}

void network_player_left_notify(NetUserId user, const char *name, TbBool timed_out)
{
    if (!network_is_host() || !netstate_thin_mode() || (netstate.phase != NetPhase_InGame)) {
        return;
    }
    if ((user < 0) || (user >= MAX_NET_USERS)) {
        return;
    }
    const char *shown = ((name != NULL) && (name[0] != '\0')) ? name : netstate.users[user].name;
    if ((shown == NULL) || (shown[0] == '\0')) {
        return;
    }
    NetUserMask recipients = ALL_NET_CONNECTIONS_MASK;
    numask_del(&recipients, user);
    char *write_pos = begin_net_message(NETMSG_SPECTATOR_NOTICE);
    *write_pos++ = timed_out ? SpectatorNotice_PlayerTimedOut : SpectatorNotice_PlayerLeft;
    *write_pos++ = 0;
    snprintf(write_pos, sizeof(netstate.users[0].name), "%s", shown);
    write_pos += strlen(write_pos) + 1;
    process_network_spectator_notice(SERVER_ID, netstate.msg_buffer + 1, write_pos - netstate.msg_buffer - 1);
    send_to_active_peers(1, NetSend_Reliable, netstate.msg_buffer, write_pos - netstate.msg_buffer, recipients);
}

TbError process_network_spectator_chat(NetUserId source, const char *buffer, size_t size)
{
    if (size < 4) {
        return Lb_OK;
    }
    NetUserId sender = (uint8_t)buffer[0];
    if (sender < MAX_NET_USERS || sender >= MAX_NET_CONNECTIONS || (source != SERVER_ID && source != sender)) {
        return Lb_OK;
    }
    int32_t icon = (uint8_t)buffer[1];
    const char *message = buffer + 2;
    size_t remaining = size - 2;
    if (remaining < 2 || remaining > PLAYER_MP_MESSAGE_LEN || message[remaining - 1] != '\0' || memchr(message, '\0', remaining - 1) != NULL) {
        return Lb_OK;
    }
    if (network_is_host()) {
        if (!network_user_is_spectator(source) || netstate.users[source].spectator_state == NetSpectator_Loading) {
            return Lb_OK;
        }
        if (world_faction_pick_server_request((int)source, message)) {
            return Lb_OK; /* endless worlds: new online joiner's faction choice before dungeon creation; not chat */
        }
        /* the players' chat rules for watchers and joiners too (audit 2026-11-21: a muted player could talk to everyone
           as a spectator, with no rate limit) */
        if (!anticheat_chat_allowed(source) || server_admin_user_muted(source)) {
            return Lb_OK;
        }
        server_admin_chat(source, -1, netstate.users[source].name, message);
        icon = netstate.users[source].spectator_icon;
        netstate.msg_buffer[2] = icon;
        /* Endless Keeper: the line goes out with its sender's name (the others had no way to tell who said it) */
        {
            static char named[PLAYER_MP_MESSAGE_LEN];
            snprintf(named, sizeof(named), "%s: %s", netstate.users[source].name, message);
            const size_t nl = strlen(named) + 1;
            memcpy(netstate.msg_buffer + 3, named, nl);
            size = 2 + nl;
            message = named;
        }
        NetUserMask recipients = numask_andnot(ALL_NET_CONNECTIONS_MASK, ALL_NET_USERS_MASK);
        if (net_config_info.spectator_chat) {
            recipients = numask_or(recipients, ALL_NET_USERS_MASK);
        }
        numask_del(&recipients, source); /* (Endless Keeper: it showed its own line already; it came twice) */
        send_to_active_peers(1, NetSend_Reliable, netstate.msg_buffer, size + 1, recipients);
    } else if (source != SERVER_ID) {
        return Lb_OK;
    }
    if (icon > SPECTATOR_ICON_COUNT) {
        return Lb_OK;
    }
    if (!network_is_host() || net_config_info.spectator_chat) {
        spectator_message_add(icon, message);
    }
    return Lb_OK;
}

void network_spectator_update_roles(void)
{
    network_spectators = numask_none();
    for (NetUserId id = MAX_NET_USERS; id < MAX_NET_CONNECTIONS; id++) {
        if (IsUserActive(id) && netstate.users[id].spectator_state == NetSpectator_Streaming) {
            numask_add(&network_spectators, id);
        }
    }
}

void network_spectator_clear_roles(void)
{
    if (network_user_is_spectator(netstate.my_id)) {
        return_to_player_camera();
    }
    network_spectators = numask_none();
    thin_watching = numask_none();
    full_noted = numask_none();
    spectator_send_turn_pending = 0;
}

static int compress_spectator_resync(void *data)
{
    spectator_resync_message = encode_resync_message(data, spectator_resync_size, &spectator_resync_size);
    free(data);
    return 0;
}

static void begin_spectator_resync(void)
{
    char *data = build_resync_game_data(&spectator_resync_size);
    if (data == NULL) {
        return;
    }
    spectator_resync_turn_count = 0;
    spectator_resync_thread = SDL_CreateThread(compress_spectator_resync, "spectator_resync", data);
    if (spectator_resync_thread == NULL) {
        free(data);
    }
}

static char *take_spectator_resync(void)
{
    SDL_WaitThread(spectator_resync_thread, NULL);
    spectator_resync_thread = NULL;
    char *message = spectator_resync_message;
    spectator_resync_message = NULL;
    return message;
}

void network_spectator_reset(void)
{
    network_spectator_desynced = false;
    network_spectator_resync_pending = false;
    network_spectator_resync_requested = false;
    spectator_turn_index = 0;
    spectator_catching_up = false;
    network_spectator_turn_count = 0;
    spectator_send_turn_pending = 0;
    free(take_spectator_resync());
}

static TbBool seat_is_open(PlayerNumber plyr_idx)
{
    struct PlayerInfo *player = get_player(plyr_idx);
    return player_exists(player) && player_is_placeholder(player) && player->victory_state == VicS_Undecided;
}

static TbBool user_can_reconnect(NetUserId user, const struct NetUser *returning)
{
    const struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate) || netstate.reconnect_tokens[user] == 0) {
        return false;
    }
    if (returning != NULL && returning->reconnect_token != netstate.reconnect_tokens[user]) {
        return false;
    }
    if (netstate.users[user].progress != USER_UNUSED) {
        return is_waiting_on_user_packets(user);
    }
    return user_present(user) || (ustate->reconnect_player_id != PLAYER_NONE && seat_is_open(ustate->reconnect_player_id));
}

static NetUserId find_reconnecting_user(const struct NetUser *returning)
{
    for (NetUserId id = SERVER_ID + 1; id < (NetUserId)netstate.max_users; id++) {
        if (user_can_reconnect(id, returning)) {
            return id;
        }
    }
    return INVALID_USER_ID;
}

TbBool network_spectator_seat_open(const struct NetUser *returning)
{
    return find_reconnecting_user(returning) != INVALID_USER_ID;
}

void network_spectator_evict_stalled_user(const struct NetUser *returning)
{
    NetUserId user = find_reconnecting_user(returning);
    if (user == INVALID_USER_ID || netstate.users[user].progress == USER_UNUSED) {
        return;
    }
    NETLOG("User %d reconnected while stalled, dropping the stale connection", user);
    netstate.sp->drop_user(user, NetJoin_Accepted);
    netstate.users_timed_out[user] = true;
}

static void seat_spectator(NetUserId spectator_id, NetUserId player_id)
{
    PlayerNumber plyr_idx = get_user_state(player_id)->reconnect_player_id;
    NETLOG("Spectator %d takes over player %d as user %d", spectator_id, plyr_idx, player_id);
    netstate.users[spectator_id].spectator_icon = 0;
    /* (not a single player's own game joining its built-in server: nobody else is there to be told, and the player
       was told "<own name> has joined the game", 2026-12-10) */
    if (!builtin_server_child() || (builtin_server_owner_user() >= 0))
        send_spectator_notice(spectator_id, SpectatorNotice_BecamePlayer, ALL_NET_CONNECTIONS_MASK);
    struct NetUser *player = &netstate.users[player_id];
    *player = netstate.users[spectator_id];
    player->id = player_id;
    player->ack = -1;
    player->spectator_state = NetSpectator_Loading;
    player->seat_requested = false;
    netstate.users[spectator_id].spectator_state = NetSpectator_Loading;
    netstate.sp->reassign_user(spectator_id, player_id);
    char *write_pos = begin_net_message(NETMSG_SPECTATOR_SEAT);
    *write_pos++ = player_id;
    *write_pos++ = plyr_idx;
    *write_pos++ = game.input_lag_turns;
    send_message_buffer(player_id, write_pos);
    OnDroppedUser(spectator_id, NETDROP_MANUAL);
    SendNewUserUpdates(player_id);
    UpdateLocalPlayerInfo(player_id);
    seat_network_user(player_id, plyr_idx, player->seat_prefs);
    if (!netstate_thin_mode())
        netstate.resync_pending = true;
}

/** Thin-client play (a server people join and leave): a joiner that has loaded the level becomes a player. A
 *  returning player (the same name as a departed seat's keeper) gets that seat; a new one a free seat with a new start
 *  dungeon. With no free seat or user slot the joiner stays a spectator. */
static void reset_local_spectator(void);
static void start_spectating(PlayerNumber camera_player_number);

/** Dedicated server: the host plays no keeper. It watches as an observer, and its keeper (the world's first start)
 *  becomes a free seat for the first player who joins. */
/** Floating spirits nobody controls (2026-12-09): a dedicated server's own user used to get the level's heart zoom, and
 *  its spirit stayed with the world's first keeper once the host watched, saved with the world and counted as one of
 *  that keeper's creatures (raids came for a dungeon of Imps alone with two Tunnellers). A spectator creature that no
 *  joined user controls is let go here, the host's own with it; game_loop.c gives the host no zoom any more. */
static void release_stray_spectators(void)
{
    int gone = 0;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    ThingIndex i = slist->index;
    long guard = 0;
    while ((i != 0) && (guard++ <= (long)slist->count))
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (creature_control_invalid(cctrl) || !flag_is_set(cctrl->creature_state_flags, TF2_Spectator))
            continue;
        TbBool held = false;
        for (NetUserId u = SERVER_ID + 1; (u < MAX_NET_USERS) && !held; u++)
            held = user_present(u) && (get_user_state(u)->controlled_thing_idx == thing->index);
        if (held)
            continue;
        struct UserState *host = get_user_state(SERVER_ID);
        if (!user_state_invalid(host) && (host->controlled_thing_idx == thing->index))
        {
            host->controlled_thing_idx = 0;
            host->controlled_thing_creatrn = 0;
        }
        SYNCLOG("Server: a %s of player %d that nobody controls (index %d, made at turn %ld) is let go",
            thing_model_name(thing), (int)thing->owner, (int)thing->index, (long)thing->creation_turn);
        thing->alloc_flags &= ~TAlF_IsControlled;
        delete_thing_structure(thing, 0);
        gone++;
    }
    if (gone > 0)
        SYNCLOG("Server: %d floating spirits nobody controlled are gone", gone);
}

void network_host_become_observer(void)
{
    release_stray_spectators();
    world_release_orphan_possessions(); /* (and creatures saved possessed by a player who had left) */
    const PlayerNumber camera = my_player_number;
    struct PlayerInfo *player = get_player(camera);
    set_net_user_player_number(SERVER_ID, PLAYER_NONE);
    player->allocflags |= PlaF_Placeholder;
    /* a new world: the first start is anyone's; a resumed world: its keeper waits for its player (by name) */
    if (game.play_gameturn < 100)
        player->player_name[0] = 0;
    reset_local_spectator();
    start_spectating(camera);
    SYNCLOG("Server: dedicated, the host watches; player %d is free for the first to join", (int)camera);
}

/* a seated player's connection quiet this long: a joiner with its name is that player coming back */
#define THIN_RECONNECT_QUIET_MS 10000

TbBool network_seat_stalled(NetUserId user)
{
    const int quiet = enet_user_ms_since_receive(user);
    return quiet < 0 || quiet >= THIN_RECONNECT_QUIET_MS;
}

/** Another joiner already has this name (a second window on the same PC shares its settings): a name of its own. */
static void thin_unique_name(NetUserId id)
{
    char base[NET_USER_NAME_SIZE];
    snprintf(base, sizeof(base), "%s", netstate.users[id].name);
    for (int k = 2; k < 100; k++) {
        char suffix[8];
        snprintf(suffix, sizeof(suffix), " (%d)", k);
        char candidate[NET_USER_NAME_SIZE];
        const int keep = (int)(sizeof(candidate) - 1 - strlen(suffix));
        snprintf(candidate, sizeof(candidate), "%.*s%s", keep, base, suffix);
        TbBool used = false;
        /* a dedicated server's own user plays no keeper: its name (the PC's settings) is not taken */
        for (NetUserId u = netstate_dedicated() ? SERVER_ID + 1 : 0; (u < MAX_NET_CONNECTIONS) && !used; u++) {
            used = (u != id) && IsUserActive(u) && (strcasecmp(netstate.users[u].name, candidate) == 0);
        }
        if (!used) {
            SYNCLOG("Server: %s is already here; the new one is %s", base, candidate);
            snprintf(netstate.users[id].name, sizeof(netstate.users[id].name), "%s", candidate);
            return;
        }
    }
}

/** A token's k-th variant: a second window with the same settings (one PC) is a player of its own. */
static uint64_t thin_token_variant(uint64_t token, int k)
{
    return (k <= 1) ? token : (token ^ (UINT64_C(0x9E3779B97F4A7C15) * (uint64_t)k));
}

/** The connected user playing the seat with this token, or INVALID_USER_ID. */
static NetUserId thin_token_holder(uint64_t token)
{
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++) { /* the players this world has */
        if (world_seat_token(p) != token) {
            continue;
        }
        const NetUserId u = hh_home_user(p);
        if ((u >= 0) && (u < MAX_NET_USERS) && IsUserActive(u)) {
            return u;
        }
    }
    return INVALID_USER_ID;
}

static void thin_drop_stale(NetUserId u, const char *name, int quiet_ms)
{
    NETLOG("User %d (%s) reconnected; dropping the old connection (quiet for %d ms)", u, name, quiet_ms);
    SYNCLOG("Server: %s reconnected; the old connection goes", name);
    netstate.sp->drop_user(u, NetJoin_Accepted);
    netstate.users_timed_out[u] = true;
}

/* Co-op (2026-11-10): two joiners who made a party in the World List bring its key in their logins, and become allied
   keepers (world_stream.c). Two new players start side by side: the first to be ready waits for the other, who is
   seated with a second seat made beside its own and held for the first. A new player whose partner has a dungeon
   starts near it. Two players who both have dungeons are allied where they are. */
#define PARTY_WAIT_MS 60000 /* a new player waits this long for its partner */
#define PARTY_GONE_MS 10000 /* a partner whose connection has been quiet this long has gone (its game stopped) */
#define THIN_LIVE_QUIET_MS 1500 /* a seat's connection heard from within this is live (another window, not a reconnect) */
static TbClockMSec party_wait_from[MAX_NET_CONNECTIONS]; /* when a new joiner began to wait for its partner (0: not) */

/** The seated player (its user) who came with this party key, or INVALID_USER_ID. */
static NetUserId party_seated_user(uint64_t key)
{
    for (NetUserId u = SERVER_ID + 1; u < MAX_NET_USERS; u++) {
        const PlayerNumber p = get_net_user_player_number(u);
        if (IsUserActive(u) && (netstate.users[u].party_key == key) && (p >= 0) && (p < PLAYERS_COUNT)) {
            return u;
        }
    }
    return INVALID_USER_ID;
}

/** Another joiner (not seated yet) who came with this party key, or INVALID_USER_ID. */
static NetUserId party_joiner(uint64_t key, NetUserId except)
{
    for (NetUserId c = MAX_NET_USERS; c < MAX_NET_CONNECTIONS; c++) {
        if ((c != except) && IsUserActive(c) && (netstate.users[c].party_key == key)) {
            return c;
        }
    }
    return INVALID_USER_ID;
}

/** A seat nobody has (fresh: one without a dungeon standing, as a party's new players need). */
static TbBool thin_seat_unused(PlayerNumber p)
{
    const struct PlayerInfo *player = get_player(p);
    return get_player_primary_user(player) < 0 && player->player_name[0] == 0 && !world_seat_token(p) &&
        player->victory_state == VicS_Undecided && !world_player_is_keeper(p) && !world_coop_held_key(p);
}

int network_free_world_seats(void)
{
    const PlayerNumber *seats = NULL;
    const int count = world_seat_players(&seats);
    int free_seats = 0;
    for (int i = 0; i < count; ++i)
        if (thin_seat_unused(seats[i])) ++free_seats;
    return free_seats;
}

static PlayerNumber thin_free_seat(TbBool fresh, PlayerNumber except)
{
    const PlayerNumber *seats = NULL;
    const int seat_count = world_seat_players(&seats);
    for (int s = 0; s < seat_count; s++) {
        const PlayerNumber p = seats[s];
        if (p == except || !thin_seat_unused(p)) {
            continue;
        }
        if (fresh && thing_exists(find_players_dungeon_heart(p))) {
            continue;
        }
        return p;
    }
    return PLAYER_NONE;
}

static void party_notice_pair(PlayerNumber a, PlayerNumber b, const char *how)
{
    for (int k = 0; k < 2; k++) {
        const PlayerNumber me = (k == 0) ? a : b, other = (k == 0) ? b : a;
        const NetUserId u = get_player_primary_user(get_player(me));
        if ((u <= SERVER_ID) || (u >= MAX_NET_USERS)) {
            continue;
        }
        char text[160];
        snprintf(text, sizeof(text), "You and %s are allied keepers%s", server_admin_player_name(other), how);
        server_admin_notice(u, text);
    }
    server_admin_player_event(a, "%s and %s are allied keepers (a party)", server_admin_player_name(a),
        server_admin_player_name(b));
}

/** The joiner's own seat of the kind (party dungeons: co-op or solo), or PLAYER_NONE: by its token; a solo seat from
 *  before the tokens, by the name. returning: it comes back to it (an away seat, or a defeated one: it can start again
 *  from there). A deleted seat is nobody's. */
static PlayerNumber thin_own_seat(uint64_t token, const char *name, TbBool coop, TbBool *returning)
{
    const PlayerNumber *seats = NULL;
    const int seat_count = world_seat_players(&seats);
    *returning = false;
    for (int s = 0; s < seat_count; s++) {
        const PlayerNumber p = seats[s];
        struct PlayerInfo *player = get_player(p);
        if (world_seat_deleted(p) || (world_seat_is_coop(p) != coop) || (world_coop_held_key(p) != 0)) {
            continue; /* (a seat held for a party's second player is taken as that, not as its own yet) */
        }
        if (coop && (player->victory_state == VicS_LostLevel)) {
            continue; /* a defeated co-op dungeon is gone (coop_upkeep deletes it): its player starts a new one, or plays
                         solo; it came back into the dead dungeon (co-op audit 2026-11-15) */
        }
        const TbBool mine = ((token != 0) && (world_seat_token(p) == token))
            || (!online_host_enabled() && !coop && (world_seat_token(p) == 0) && (strcmp(player->player_name, name) == 0));
        if (!mine) {
            continue;
        }
        /* The inviter's real token can come back while the team is still
           playing. A guest's connection never claims the inviter's token. */
        if (token && hh_shared(p) && hh_home_user(p) == INVALID_USER_ID) {
            *returning = true;
            return p;
        }
        /* a defeated seat too (2026-11-08): its player comes back to it, and can start again from there */
        if (player_exists(player) && player_is_placeholder(player)
         && ((player->victory_state == VicS_Undecided) || (player->victory_state == VicS_LostLevel))
         && (get_player_primary_user(player) < 0)) {
            *returning = true;
            return p;
        }
        if (token != 0) {
            /* its own seat, which it can't take back: said once a second at most, with why */
            static TbClockMSec said_at = 0;
            if (LbTimerClock() - said_at >= 1000) {
                said_at = LbTimerClock();
                SYNCLOG("Server: %s can't take seat %d back: exists %d, placeholder %d, victory state %d, its user %d", name,
                    (int)p, (int)player_exists(player), (int)player_is_placeholder(player), (int)player->victory_state,
                    (int)get_player_primary_user(player));
            }
        }
    }
    return PLAYER_NONE;
}

TbBool thin_user_watching(NetUserId user)
{
    return (user >= MAX_NET_USERS) && (user < MAX_NET_CONNECTIONS) && numask_has(thin_watching, user) && IsUserActive(user);
}

static void thin_seat_joiners(void)
{
    if ((game.play_gameturn % 100) == 0) {
        full_noted = numask_none(); /* seats free up: try again */
    }
    {
        /* co-op: a seat held for a party's second player who has gone stays that player's co-op dungeon (it was made with
           its token), away like any player's who has left: it comes back to it with its party */
        const PlayerNumber *seats = NULL;
        const int seat_count = world_seat_players(&seats);
        for (int s = 0; s < seat_count; s++) {
            const uint64_t key = world_coop_held_key(seats[s]);
            if ((key != 0) && (party_joiner(key, INVALID_USER_ID) == INVALID_USER_ID)) {
                world_coop_hold_seat(seats[s], 0);
                struct PlayerInfo *player = get_player(seats[s]);
                if (world_seat_is_coop(seats[s]) && (world_seat_token(seats[s]) != 0)) {
                    SYNCLOG("Server: the player co-op seat %d was held for has gone: its dungeon waits for it", (int)seats[s]);
                    player->allocflags |= PlaF_Placeholder;
                } else {
                    SYNCLOG("Server: the player seat %d was held for has gone: it is a free seat", (int)seats[s]);
                    world_coop_unbond(seats[s]);
                }
            }
        }
    }
    for (NetUserId spectator_id = MAX_NET_USERS; spectator_id < MAX_NET_CONNECTIONS; spectator_id++) {
        struct NetUser *spectator = &netstate.users[spectator_id];
        if (!IsUserActive(spectator_id)) {
            numask_del(&full_noted, spectator_id);
            numask_del(&thin_watching, spectator_id);
            party_wait_from[spectator_id] = 0;
            world_faction_pick_server_clear(spectator_id);
            continue;
        }
        if ((spectator->spectator_state != NetSpectator_Streaming) || spectator->seat_requested || numask_has(full_noted, spectator_id)) {
            continue;
        }
        /* who this is: its reconnect token (the login's, kept in its settings.toml), whatever its name is now. The token
           on a seat whose connection has gone quiet is this joiner's old connection (gone but not yet timed out), and
           goes; on a live one (the host, or another window on the same PC with the same settings) the next variant */
        const uint64_t base_token = spectator->reconnect_token;
        uint64_t token = 0;
        TbBool stale = false;
        if (base_token != 0) {
            for (int k = 1; (k < 64) && (token == 0) && !stale; k++) {
                const uint64_t candidate = thin_token_variant(base_token, k);
                const NetUserId holder = thin_token_holder(candidate);
                if (holder == INVALID_USER_ID) {
                    token = candidate;
                    break;
                }
                const int quiet_ms = (holder == SERVER_ID) ? 0 : enet_user_ms_since_receive(holder);
                if ((holder != SERVER_ID) && ((quiet_ms < 0) || (quiet_ms >= THIN_RECONNECT_QUIET_MS))) {
                    thin_drop_stale(holder, spectator->name, quiet_ms);
                    stale = true;
                } else if (online_host_enabled()) {
                    /* A signed-in player always owns exactly one dungeon. */
                    netstate.sp->drop_user(spectator_id, NetJoin_Full);
                    stale = true;
                } else if ((holder != SERVER_ID) && (quiet_ms >= THIN_LIVE_QUIET_MS)) {
                    /* its old connection, gone quiet (a crash, a restart): this is the same player, who waits for it to
                       go (THIN_RECONNECT_QUIET_MS). It took the next variant and became a second player: a new seat,
                       and its own listed twice (co-op audit 2026-11-15). Only a live one is another window */
                    stale = true;
                }
            }
        } else {
            /* no token (an older game): the name, as before */
            for (NetUserId u = SERVER_ID + 1; u < MAX_NET_USERS; u++) {
                if (!IsUserActive(u) || (strcmp(netstate.users[u].name, spectator->name) != 0)) {
                    continue;
                }
                const int quiet_ms = enet_user_ms_since_receive(u);
                if ((quiet_ms < 0) || (quiet_ms >= THIN_RECONNECT_QUIET_MS)) {
                    thin_drop_stale(u, spectator->name, quiet_ms);
                    stale = true;
                }
            }
        }
        if (stale) {
            continue; /* seated once the old connection has left the game */
        }
        /* a name another live user has (another window on the same PC): one of its own, for everyone to tell apart */
        /* (not a dedicated server's own user: it plays no keeper, and has the name of the PC it runs on, often the
           player's own: they became "<name> (2)") */
        TbBool renamed_here = false; /* "<name> (2)": not a name for its seats to keep */
        for (NetUserId u = netstate_dedicated() ? SERVER_ID + 1 : SERVER_ID; u < MAX_NET_CONNECTIONS; u++) {
            if ((u != spectator_id) && IsUserActive(u) && (strcasecmp(netstate.users[u].name, spectator->name) == 0) /* any case: "ALICE" is not told apart from "Alice" (audit 2026-11-21) */) {
                thin_unique_name(spectator_id);
                renamed_here = true;
                break;
            }
        }
        const PlayerNumber *seats = NULL;
        const int seat_count = world_seat_players(&seats);
        /* party dungeons (the user, 2026-11-10): a player has a solo dungeon and a co-op dungeon. Alone it comes to its
           solo one; with a party, to its co-op one (one a player: an older party's, when it has one). Two players without
           one start a new pair side by side, far out; one of the two who still has one keeps it until deleted (!delete
           dungeon), and the other plays its solo dungeon. */
        const uint64_t party_key = spectator->party_key;
        PlayerNumber seat = PLAYER_NONE;
        TbBool returning = false;
        TbBool held = false;
        PlayerNumber pair_seat = PLAYER_NONE; /* co-op: a second new seat, beside this one, for the partner who waits */
        NetUserId pair_conn = INVALID_USER_ID;
        const char *party_note = NULL;
        if (dm_room.active) {
            seat = dm_ticket_player(party_key);
            returning = !dm_room.loading;
            if (seat == PLAYER_NONE || (player_exists(get_player(seat)) && get_player_primary_user(get_player(seat)) >= 0)) continue;
        } else if (party_key != 0 && !online_host_enabled()) {
            const NetUserId puser = party_seated_user(party_key);
            const NetUserId pconn = party_joiner(party_key, spectator_id);
            const uint64_t partner_base = (puser != INVALID_USER_ID) ? netstate.users[puser].reconnect_token
                : ((pconn != INVALID_USER_ID) ? netstate.users[pconn].reconnect_token : 0);
            seat = thin_own_seat(token, spectator->name, true, &returning);
            if (seat != PLAYER_NONE) {
                const uint64_t had = world_seat_partner_token(seat);
                if (had == COOP_SEAT_ORPHAN) {
                    party_note = "Your co-op dungeon's party has ended: you play it on your own. For a new co-op dungeon with "
                        "your party, delete this one first (!delete dungeon).";
                } else if ((partner_base != 0) && (had != partner_base)) {
                    party_note = "This is your co-op dungeon with another party: you have one co-op dungeon. For a new one with "
                        "this party, delete it first (!delete dungeon).";
                }
            } else {
                seat = world_coop_held_seat(party_key);
                /* only the player it was made for (its token): by the party key alone a partner who reconnected with
                   another token variant, or a third member, took it (co-op audit 2026-11-15) */
                if ((seat != PLAYER_NONE) && (world_seat_token(seat) != base_token) && (world_seat_token(seat) != token))
                    seat = PLAYER_NONE;
                held = (seat != PLAYER_NONE);
            }
            if (seat == PLAYER_NONE) {
                const TbClockMSec now = LbTimerClock();
                if (puser != INVALID_USER_ID) {
                    const PlayerNumber pseat = get_net_user_player_number(puser);
                    party_note = world_seat_is_coop(pseat)
                        ? "Your party partner plays a co-op dungeon from another party: you play your own dungeon."
                        : "Your party partner is already playing their own dungeon: you play yours. Enter the world together "
                          "for a co-op dungeon.";
                } else if ((pconn != INVALID_USER_ID) && (party_wait_from[pconn] != 0)) {
                    if ((base_token == 0) || (partner_base == 0)) {
                        party_note = "A co-op dungeon needs both games up to date: you play your own dungeon.";
                    } else if (world_coop_seat_of(partner_base) != PLAYER_NONE) {
                        party_note = "Your party partner still has a co-op dungeon from an earlier party: you play your own "
                            "dungeon. To start one together, they delete theirs first (!delete dungeon).";
                    } else {
                        seat = thin_free_seat(true, PLAYER_NONE);
                        pair_seat = (seat != PLAYER_NONE) ? thin_free_seat(true, seat) : PLAYER_NONE;
                        if (pair_seat == PLAYER_NONE) {
                            seat = PLAYER_NONE;
                            party_note = "There is no room for a co-op dungeon in this world now: you play your own dungeon.";
                        } else {
                            pair_conn = pconn;
                        }
                    }
                } else if ((pconn != INVALID_USER_ID) && (enet_user_ms_since_receive(pconn) >= PARTY_GONE_MS)) {
                    /* the partner's game stopped answering (it crashed while it came in): no wait for its timeout */
                    party_note = "Your party partner's game stopped answering: you play your own dungeon.";
                    SYNCLOG("Server: %s's party partner stopped answering", spectator->name);
                } else if ((party_wait_from[spectator_id] == 0) || (now - party_wait_from[spectator_id] < PARTY_WAIT_MS)) {
                    if (party_wait_from[spectator_id] == 0) {
                        party_wait_from[spectator_id] = (now != 0) ? now : 1;
                        SYNCLOG("Server: %s waits for its party partner", spectator->name);
                        server_admin_notice(spectator_id, "Waiting for your party partner to come in (up to a minute); "
                            "then you play your own dungeon.");
                    }
                    continue;
                } else {
                    party_note = "Your party partner didn't come: you play your own dungeon.";
                    SYNCLOG("Server: %s's party partner didn't come in %d s", spectator->name, PARTY_WAIT_MS / 1000);
                }
            }
        }
        if (seat == PLAYER_NONE) {
            /* its solo dungeon; or a new player (a free seat: one with a dungeon standing will do, as the first start of a
               dedicated server) */
            seat = thin_own_seat(token, spectator->name, false, &returning);
            if ((seat == PLAYER_NONE) && (builtin_server_owner_user() < 0)) {
                /* single player's built-in server (Option B): its owner plays the loaded save's own keeper, as before */
                const int own = builtin_server_owner_seat();
                if ((own >= 0) && (own < PLAYERS_COUNT) && player_exists(get_player(own))) {
                    seat = (PlayerNumber)own;
                    returning = true;
                    SYNCLOG("Server: %s owns this built-in server: it takes the save's own keeper, player %d", spectator->name, own);
                }
            }
            if (seat == PLAYER_NONE) {
                seat = thin_free_seat(false, PLAYER_NONE);
            }
        }
        NetUserId user = INVALID_USER_ID;
        for (NetUserId u = SERVER_ID + 1; (u < (NetUserId)min((unsigned)MAX_NET_USERS, netstate.max_users)) && (user == INVALID_USER_ID); u++) {
            if ((netstate.users[u].progress == USER_UNUSED) && (get_user_state(u)->player_id == PLAYER_NONE)) {
                user = u;
            }
        }
        if ((seat == PLAYER_NONE) || (user == INVALID_USER_ID)) {
            int watchers = 0;
            for (NetUserId w = MAX_NET_USERS; w < MAX_NET_CONNECTIONS; w++) {
                if ((w != spectator_id) && IsUserActive(w) && numask_has(full_noted, w)) {
                    watchers++;
                }
            }
            if (watchers >= THIN_WATCHERS_MAX) {
                SYNCLOG("Server: %s can't watch: no free seat and %d watch already", spectator->name, watchers);
                netstate.sp->drop_user(spectator_id, NetJoin_SpectatorsFull);
                continue;
            }
            /* Retrying a seat is silent. A new watcher in the same slot gets its own notice. */
            if (!numask_has(thin_watching, spectator_id)) {
                SYNCLOG("Server: %s watches for now (no free seat)", spectator->name);
                server_admin_log("warn", "%s waits: no free seat", spectator->name);
                server_admin_notice(spectator_id, "This world has no free seat now: you watch until one frees up.");
                send_spectator_notice(spectator_id, SpectatorNotice_Joined, ALL_NET_CONNECTIONS_MASK); /* as a spectator */
            }
            numask_add(&thin_watching, spectator_id);
            numask_add(&full_noted, spectator_id);
            continue;
        }
        numask_del(&thin_watching, spectator_id);
        party_wait_from[spectator_id] = 0;
        int chosen_faction = dm_room.active ? dm_room.roster.member[dm_seat(seat)].faction : -1;
        /* Faction choice is multiplayer-only: single player (built-in server offline, or its owner on initial join)
           already picked their faction on the Create World screen. */
        const TbBool multiplayer_join = (!builtin_server_child()) ||
            (builtin_server_online() && (builtin_server_owner_user() >= 0));
        if (!returning && !held && world_mode_active() && netstate_thin_mode() &&
            !dm_room.active && multiplayer_join && !world_faction_pick_bypass()) {
            chosen_faction = world_faction_pick_server_choice(spectator_id);
            if (chosen_faction < 0) {
                world_faction_pick_server_ask(spectator_id);
                continue;
            }
        }
        world_faction_pick_server_clear(spectator_id);
        SYNCLOG("Server: %s %s as player %d (user %d)%s", spectator->name, returning ? "comes back" : "joins", (int)seat, (int)user,
            (pair_seat != PLAYER_NONE) ? ": a new pair of co-op dungeons" : (world_seat_is_coop(seat) ? " (its co-op dungeon)" : ""));
        if (!returning && !held) {
            /* a seat of that name stays behind: said with why (its login isn't the seat's owner) */
            for (int s = 0; s < seat_count; s++) {
                const struct PlayerInfo *other = get_player(seats[s]);
                if ((seats[s] != seat) && player_exists(other) && (strcmp(other->player_name, spectator->name) == 0)
                 && !world_seat_is_coop(seats[s])) {
                    SYNCLOG("Server: seat %d is %s's too, but another login's (the seat's ends ...%04x, this login's ...%04x)", (int)seats[s],
                        spectator->name, (unsigned)(world_seat_token(seats[s]) & 0xFFFF), (unsigned)(token & 0xFFFF));
                }
            }
        }
        get_user_state(user)->reconnect_player_id = seat;
        netstate_server_user_reset(user);
        if (!returning && !held) {
            /* an unused seat is a non-existing keeper: it becomes a human seat */
            struct PlayerInfo *player = get_player(seat);
            player->id_number = seat;
            player->allocflags |= PlaF_Allocated | PlaF_Seat;
            player->allocflags &= ~(PlaF_CompCtrl | PlaF_Placeholder);
            player->victory_state = VicS_Undecided;
        }
        if (pair_seat != PLAYER_NONE) {
            /* and the partner's, held for it until its own turn here (the next); its token and name already, so it stays
               the partner's co-op dungeon if it goes before taking it */
            struct PlayerInfo *player = get_player(pair_seat);
            player->id_number = pair_seat;
            player->allocflags |= PlaF_Allocated | PlaF_Seat | PlaF_Placeholder; /* away until its player takes it (it
                was an online keeper nobody played: raids could kill it, and it was deleted and given to someone else) */
            player->allocflags &= ~PlaF_CompCtrl;
            player->victory_state = VicS_Undecided;
            snprintf(player->player_name, sizeof(player->player_name), "%s", netstate.users[pair_conn].name);
            world_set_seat_token(pair_seat, netstate.users[pair_conn].reconnect_token);
            world_set_seat_partner_token(pair_seat, base_token);
            world_set_seat_partner_token(seat, netstate.users[pair_conn].reconnect_token);
            world_coop_hold_seat(pair_seat, party_key);
            SYNCLOG("Server: seat %d is held for %s's party partner", (int)pair_seat, spectator->name);
        }
        world_set_seat_token(seat, token);
        seat_spectator(spectator_id, user);
        if (returning)
            hh_rejoin(user, seat);
        builtin_server_child_user_joined(user); /* (the first: the built-in server's owner) */
        if (!renamed_here)
            world_seats_rename(token, netstate.users[user].name); /* its other seat takes the name it plays under now */
        if (!dm_room.active && returning && !hh_shared(seat) && (get_player(seat)->victory_state == VicS_LostLevel) && !world_seat_is_coop(seat)
         && world_seat_can_respawn(seat)) {
            /* its dungeon fell while it was away: it starts again at once ("people spawn dead", the user 2026-11-15) */
            SYNCLOG("Server: %s's dungeon fell while it was away: it starts again", netstate.users[user].name);
            if (world_seat_respawn(seat)) {
                server_admin_notice(user, "Your dungeon fell while you were away: you start again with a new dungeon.");
            }
        }
        {
            char ip[64] = "";
            enet_user_address(user, ip, sizeof(ip));
            server_admin_log("join", "%s %s (seat %d%s%s%s)", netstate.users[user].name,
                returning ? "came back to the world" : "joined the world", (int)seat, world_seat_is_coop(seat) ? ", co-op" : "",
                (ip[0] != '\0') ? ", " : "", ip);
        }
        if (held) {
            /* its dungeon stands beside its partner's */
            world_coop_seat_taken(seat);
            const PlayerNumber mate = world_coop_partner(seat);
            if (mate != PLAYER_NONE) {
                party_notice_pair(seat, mate, ": your co-op dungeons are side by side.");
            }
        } else if (!returning) {
            if (chosen_faction >= 0) {
                /* After choosing a faction for a brand-new multiplayer dungeon, start at the KeeperFX default zoom. */
                struct UserState *joined_ustate = get_user_state(user);
                if (!user_state_invalid(joined_ustate)) {
                    joined_ustate->dungeon_camera.zoom[false] = CAMERA_ZOOM_DEFAULT;
                    joined_ustate->dungeon_camera.zoom[true] = FRONTVIEW_CAMERA_ZOOM_MAX;
                }
                world_set_player_faction(seat, chosen_faction);
                if (seat == PLAYER0) {
                    /* A fresh dedicated server pre-initialises PLAYER0 with the world's default faction kit and
                       workers before the first joiner arrives; update both to match the joiner's chosen faction. */
                    world_progress_reapply_kit(seat);
                    const ThingModel want_digger = get_players_special_digger_model(seat);
                    if (want_digger > 0) {
                        const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
                        long guard = 0;
                        ThingIndex swapped[32];
                        int nswapped = 0;
                        for (ThingIndex ti = slist->index; (ti > 0) && (guard++ <= (long)slist->count);) {
                            struct Thing *t = thing_get(ti);
                            if (thing_is_invalid(t))
                                break;
                            ti = t->next_of_class;
                            if ((t->owner == seat) && thing_is_creature_special_digger(t) && (t->model != want_digger)
                             && (nswapped < (int)(sizeof(swapped) / sizeof(swapped[0])))) {
                                swapped[nswapped++] = t->index;
                            }
                        }
                        for (int k = 0; k < nswapped; k++) {
                            struct Thing *old_t = thing_get(swapped[k]);
                            if (!thing_exists(old_t))
                                continue;
                            struct Coord3d pos = old_t->mappos;
                            delete_thing_structure(old_t, 0);
                            create_creature(&pos, want_digger, seat);
                        }
                    }
                }
            }
            if (pair_seat != PLAYER_NONE) {
                if (chosen_faction >= 0) {
                    world_set_player_faction(pair_seat, chosen_faction);
                }
                world_seats_joined_coop(seat, pair_seat);
            } else {
                world_seat_joined(seat);
            }
        }
        if (party_note != NULL) {
            server_admin_notice(user, party_note);
        }
    }
}

void network_spectator_seat_users(void)
{
    if (!network_is_host()) {
        return;
    }
    if (netstate_is_server()) {
        thin_seat_joiners();
    }
    for (NetUserId spectator_id = MAX_NET_USERS; spectator_id < MAX_NET_CONNECTIONS; spectator_id++) {
        struct NetUser *spectator = &netstate.users[spectator_id];
        if (!IsUserActive(spectator_id) || !spectator->seat_requested) {
            continue;
        }
        if (!user_can_reconnect(spectator->seat_user, spectator)) {
            spectator->seat_requested = false;
            enum NetJoinRejection reason = net_lobby_spectator_rejection(spectator_id);
            if (reason != NetJoin_Accepted) {
                netstate.sp->drop_user(spectator_id, reason);
            }
            continue;
        }
        if (!user_present(spectator->seat_user)) {
            spectator->seat_requested = false;
            seat_spectator(spectator_id, spectator->seat_user);
        }
    }
    net_lobby_refresh_rejoin_open();
}

/* thin-client play: a joiner spectates only until its seat comes (a second or two); 'spectating' is said when none came */
static TbClockMSec thin_spectate_notice_at = 0;

static void join_seat(NetUserId player_id, PlayerNumber plyr_idx, uint8_t input_lag_turns)
{
    NETLOG("Joining the game as user %d, player %d", player_id, plyr_idx);
    NetUserId spectator_id = netstate.my_id;
    return_to_player_camera();
    netstate.users[player_id] = netstate.users[spectator_id];
    netstate.users[player_id].id = player_id;
    netstate.my_id = player_id;
    OnDroppedUser(spectator_id, NETDROP_MANUAL);
    UpdateLocalPlayerInfo(player_id);
    net_join_role = NetRole_Player;
    my_player_number = plyr_idx;
    seat_input_lag_turns = input_lag_turns;
    seat_camera_pending = true;
    turn_off_all_menus();
    local_state.show_gui = false;
    LbStopTextInput();
    network_spectator_reset();
    UserPreferences prefs;
    build_local_user_preferences(prefs);
    seat_network_user(player_id, plyr_idx, prefs);
    if (!netstate_thin_mode())
        netstate.resync_pending = true;
    else
        netstate_client_await_keyframe(); /* the seat comes with a keyframe; no inputs before it */
}

TbError process_network_spectator_seat(NetUserId source, const char *buffer, size_t size)
{
    if (source != SERVER_ID || size != SPECTATOR_SEAT_REPLY_SIZE || !network_user_is_spectator(netstate.my_id)) {
        return Lb_OK;
    }
    NetUserId player_id = (uint8_t)buffer[0];
    PlayerNumber plyr_idx = (PlayerNumber)buffer[1];
    uint8_t input_lag_turns = (uint8_t)buffer[2];
    if (player_id <= SERVER_ID || player_id >= MAX_NET_USERS || plyr_idx < 0 || plyr_idx >= PLAYERS_MAX || input_lag_turns > MAXIMUM_INPUT_LAG_TURNS) {
        return Lb_OK;
    }
    join_seat(player_id, plyr_idx, input_lag_turns);
    return Lb_OK;
}

void network_spectator_finish_seat(void)
{
    if (!seat_camera_pending) {
        return;
    }
    seat_camera_pending = false;
    game.input_lag_turns = seat_input_lag_turns;
    /* the player's cameras, now as a player: a spectator who had no one to watch (the first to join a dedicated
       server) was in the free observer camera, which join_seat's return entered again while it still spectated */
    return_to_player_camera();
    local_state.show_gui = true;
    local_state.show_panel = true;
    reinit_all_menus();
    if (netstate_thin_mode())
    {
        thin_spectate_notice_at = 0;
        net_party_key = 0; /* co-op: the party's key was for this entry (a later join by another menu brings none) */
        show_onscreen_msg(3 * turns_per_second, "%s", world_text("You have joined the world")); /* "Joining the world..." was up */
    }
}

TbError process_network_spectator_ready(NetUserId source, const char *buffer, size_t size)
{
    /* thin-client play: a client that has loaded the level (a spectator, or a player taking a seat back) starts from
       the whole state */
    if ((netstate.my_id == SERVER_ID) && IsUserActive(source) && netstate_is_server()) {
        netstate_server_request_keyframe(source);
    }
    if (netstate.my_id != SERVER_ID || !network_user_is_spectator(source) || !IsUserActive(source) || size != sizeof(UserPreferences)) {
        return Lb_OK;
    }
    struct NetUser *user = &netstate.users[source];
    if ((user->spectator_state == NetSpectator_Streaming) && netstate_is_server()) {
        return Lb_OK; /* thin-client play: its keyframe is on the way */
    }
    if (user->spectator_state == NetSpectator_Streaming) {
        if (user->spectator_resync_requested_at != 0 && LbTimerClock() - user->spectator_resync_requested_at < RESYNC_COOLDOWN_MS) {
            NETLOG("Spectator %d desynced again within the resync cooldown, dropping", source);
            netstate.sp->drop_user(source, NetJoin_SpectatorDesynced);
            return Lb_OK;
        }
        NETLOG("Spectator %d requested a resync", source);
        user->spectator_resync_requested = true;
        user->spectator_resync_requested_at = LbTimerClock();
    } else if (user->spectator_state == NetSpectator_Loading) {
        enum NetJoinRejection reason = net_lobby_spectator_rejection(source);
        if (reason != NetJoin_Accepted) {
            netstate.sp->drop_user(source, reason);
            return Lb_OK;
        }
        user->spectator_state = NetSpectator_SnapshotPending;
        memcpy(user->seat_prefs, buffer, sizeof(user->seat_prefs));
        assign_spectator_icon(source);
        user->seat_user = netstate_thin_mode() ? INVALID_USER_ID : find_reconnecting_user(user);
        user->seat_requested = user->seat_user != INVALID_USER_ID;
    }
    return Lb_OK;
}

void network_spectator_request_resync(void)
{
    NETLOG("Spectator: requesting resync from host");
    UserPreferences prefs;
    build_local_user_preferences(prefs);
    char *write_pos = begin_net_message(NETMSG_SPECTATOR_READY);
    memcpy(write_pos, prefs, sizeof(prefs));
    write_pos += sizeof(prefs);
    send_message_buffer(SERVER_ID, write_pos);
    network_spectator_resync_requested = true;
}

static void spectator_mark_desynced(void)
{
    network_spectator_desynced = true;
    network_spectator_turn_count = 0;
    set_flag(local_system_flags, GSF_NetGameNoSync);
    clear_flag(local_system_flags, GSF_NetSeedNoSync);
}

void network_spectator_service(void)
{
    if (netstate.my_id != SERVER_ID) {
        return;
    }
    for (NetUserId id = 1; id < MAX_NET_CONNECTIONS; id++) {
        struct NetUser *user = &netstate.users[id];
        if (user->progress == USER_UNUSED || (user->progress == USER_LOGGEDIN && (id < MAX_NET_USERS || user->spectator_state == NetSpectator_Streaming))) {
            continue;
        }
        /* an endless world's joiner loads the level first: a phone or a big world takes longer than 15 s */
        if (LbTimerClock() - user->connected_at >= (netstate_thin_mode() ? THIN_JOIN_LOAD_MS : PEER_TIMEOUT_MS)) {
            netstate.sp->drop_user(id, NetJoin_Locked);
        }
    }
}

static void remove_spectator_turn(void)
{
    spectator_turn_index = (spectator_turn_index + 1) % SPECTATOR_TURN_BUFFER_SIZE;
    network_spectator_turn_count -= 1;
}

static void reset_local_spectator(void)
{
    my_player_number = PLAYER_NEUTRAL;
    memset(&local_observer_player, 0, sizeof(local_observer_player));
    memset(&local_observer_user_state, 0, sizeof(local_observer_user_state));
    init_local_player_state();
    local_observer_player.id_number = my_player_number;
    local_observer_player.allocflags = PlaF_Allocated;
    local_observer_user_state.teleport_destination = 19;
    local_observer_user_state.battleid = 1;
    memset(get_local_packet(), 0, sizeof(struct Packet));
    network_spectator_reset();
}

static void start_spectating(PlayerNumber camera_player_number)
{
    observer_init(camera_player_number);
    if (netstate_thin_mode())
    {
        if (net_party_key != 0)
        {
            /* co-op: a new player waits for its party partner (up to a minute) before its seat comes */
            show_onscreen_msg(10 * turns_per_second, "%s", world_text("Joining the world with your party..."));
            thin_spectate_notice_at = LbTimerClock() + 70000;
            return;
        }
        show_onscreen_msg(5 * turns_per_second, "%s", world_text("Joining the world..."));
        thin_spectate_notice_at = LbTimerClock() + 8000;
        return;
    }
    show_onscreen_msg(10 * turns_per_second, "%s", get_string(GUIStr_NetYouAreSpectating));
}

/** Each thin client turn: a joiner still without a seat after 8 s is told it spectates (every seat is taken). */
void network_spectator_thin_notice(void)
{
    if ((thin_spectate_notice_at == 0) || (LbTimerClock() < thin_spectate_notice_at))
        return;
    if (world_faction_pick_open()) {
        thin_spectate_notice_at = LbTimerClock() + 8000;
        return;
    }
    thin_spectate_notice_at = 0;
    if (network_user_is_spectator(netstate.my_id))
        show_onscreen_msg(10 * turns_per_second, "%s", get_string(GUIStr_NetYouAreSpectating));
}

TbBool network_spectator_start(void)
{
    PlayerNumber camera_player_number = my_player_number;
    reset_local_spectator();
    network_spectator_request_resync();
    if (!network_spectator_wait(NETMSG_GAMEPLAY_UNSEQUENCED)) {
        return false;
    }
    if (network_user_is_spectator(netstate.my_id)) {
        start_spectating(camera_player_number);
    }
    return true;
}

static TbBool user_can_become_spectator(NetUserId user)
{
    return (!user_present(user) || (player_has_lost(get_net_user_player_number(user)) && network_human_contenders_remain()))
        && net_versions_match(&netstate.users[SERVER_ID].version, &net_current_version)
        && net_versions_match(&netstate.users[user].version, &net_current_version);
}

TbBool network_spectator_request_conversion(void)
{
    if (!network_is_active() || network_is_host() || netstate_thin_mode() || !user_can_become_spectator(netstate.my_id)) {
        return false; /* an endless world: a thin client never finished a conversion and froze (audit 2026-11-09) */
    }
    struct NetUser *user = &netstate.users[netstate.my_id];
    if (!user->spectator_conversion_requested) {
        NETLOG("Asking the host to spectate the rest of the game");
        send_message_buffer(SERVER_ID, begin_net_message(NETMSG_SPECTATOR_CONVERSION));
        user->spectator_conversion_requested = true;
    }
    return true;
}

void network_spectator_convert_requested_users(void)
{
    if (!network_is_host()) {
        return;
    }
    for (NetUserId player_id = SERVER_ID + 1; player_id < MAX_NET_USERS; player_id++) {
        if (!netstate.users[player_id].spectator_conversion_requested || !user_can_become_spectator(player_id)
         || (user_present(player_id) && !player_defeat_settled(get_net_user_player_number(player_id)))) {
            continue;
        }
        NetUserId spectator_id = find_unused_user_id(MAX_NET_USERS, MAX_NET_CONNECTIONS);
        if (spectator_id == INVALID_USER_ID) {
            return;
        }
        NETLOG("User %d is now spectator %d", player_id, spectator_id);
        struct NetUser *spectator = &netstate.users[spectator_id];
        *spectator = netstate.users[player_id];
        spectator->id = spectator_id;
        spectator->connected_at = LbTimerClock();
        spectator->spectator_state = NetSpectator_SnapshotPending;
        assign_spectator_icon(spectator_id);
        netstate.sp->reassign_user(player_id, spectator_id);
        char *write_pos = begin_net_message(NETMSG_SPECTATOR_CONVERSION);
        *write_pos++ = spectator_id;
        *write_pos++ = net_config_info.spectator_chat;
        send_message_buffer(spectator_id, write_pos);
        OnDroppedUser(player_id, NETDROP_MANUAL);
        SendNewUserUpdates(spectator_id);
    }
}

TbError process_network_spectator_conversion(NetUserId source, const char *buffer, size_t size)
{
    if (network_is_host()) {
        if ((size == 0) && !netstate_thin_mode()) { /* an endless server: a seat isn't given up this way */
            netstate.users[source].spectator_conversion_requested = true;
        }
        return Lb_OK;
    }
    if (source != SERVER_ID || size != SPECTATOR_CONVERSION_REPLY_SIZE || network_user_is_spectator(netstate.my_id)
     || !netstate.users[netstate.my_id].spectator_conversion_requested || !network_user_is_spectator((uint8_t)buffer[0])) {
        return Lb_OK;
    }
    netstate.pending_spectator_id = (uint8_t)buffer[0];
    network_spectator_chat_visible = buffer[1] != 0;
    return Lb_OK;
}

static void adopt_pending_spectator_id(void)
{
    NetUserId spectator_id = netstate.pending_spectator_id;
    NetUserId player_id = netstate.my_id;
    NETLOG("Spectating the rest of the game as user %d", spectator_id);
    netstate.pending_spectator_id = INVALID_USER_ID;
    netstate.users[spectator_id] = netstate.users[player_id];
    netstate.users[spectator_id].id = spectator_id;
    netstate.my_id = spectator_id;
    OnDroppedUser(player_id, NETDROP_MANUAL);
    net_join_role = NetRole_Spectator;
    my_player_number = PLAYER_NEUTRAL;
    netstate.phase = NetPhase_InGame;
}

TbBool network_spectator_convert_seatless_users(void)
{
    if (network_is_host()) {
        network_spectator_convert_requested_users();
        for (NetUserId player_id = SERVER_ID + 1; player_id < MAX_NET_USERS; player_id++) {
            if (network_user_active(player_id) && !user_present(player_id)) {
                netstate.sp->drop_user(player_id, NetJoin_Full);
            }
        }
        return true;
    }
    if (user_present(netstate.my_id)) {
        return true;
    }
    if (!network_spectator_wait(NETMSG_SPECTATOR_CONVERSION)) {
        return false;
    }
    adopt_pending_spectator_id();
    return true;
}

void network_spectator_finish_conversion(void)
{
    if (netstate.pending_spectator_id == INVALID_USER_ID) {
        return;
    }
    PlayerNumber camera_player_number = my_player_number;
    adopt_pending_spectator_id();
    stop_replay_recording("spectating the rest of the game");
    turn_off_all_menus();
    LbStopTextInput();
    reset_dig_prediction();
    reset_local_spectator();
    start_spectating(camera_player_number);
}

TbBool network_spectator_wait(enum NetMessageType message_type)
{
    TbClockMSec timeout = PEER_TIMEOUT_MS;
    if (message_type == NETMSG_SPECTATOR_BOOTSTRAP) {
        netstate.phase = NetPhase_Unknown;
        timeout = TIMEOUT_JOIN_LOBBY;
    }
    TbClockMSec started = LbTimerClock();
    while (LbTimerClock() - started < timeout && net_join_rejection == NetJoin_Accepted) {
        netstate.sp->update(NULL);
        if (!poll_inputs()) {
            exit_keeper = 1;
            return false;
        }
        if (attempting_to_join_cancel_requested() || netstate.users[SERVER_ID].progress == USER_UNUSED) {
            return false;
        }
        if (netstate.sp->msgready(SERVER_ID, 0)) {
            if (process_network_message(SERVER_ID, NULL, 0, message_type, NULL) != Lb_OK) {
                return false;
            }
        } else {
            SDL_Delay(1);
        }
        if ((message_type == NETMSG_SPECTATOR_BOOTSTRAP && netstate.phase == NetPhase_InGame)
         || (message_type == NETMSG_SPECTATOR_CONVERSION && netstate.pending_spectator_id != INVALID_USER_ID)
         || (message_type == NETMSG_GAMEPLAY_UNSEQUENCED && (network_spectator_resync_pending || !network_user_is_spectator(netstate.my_id)))) {
            return true;
        }
    }
    return false;
}

TbBool network_spectator_is_catching_up(void)
{
    if (network_spectator_turn_count > 100) {
        spectator_catching_up = true;
    } else if (network_spectator_turn_count == 0 && !network_spectator_resync_pending && !netstate.sp->msgready(SERVER_ID, 0)) {
        spectator_catching_up = false;
    }
    return spectator_catching_up;
}

enum PacketExchangeResult network_spectator_load_turn(TbBigChecksum checksum)
{
    if (network_spectator_resync_pending) {
        network_spectator_resync_pending = false;
        spectator_catching_up = true;
        clear_packets();
        return PExR_Advance;
    }
    while (network_spectator_turn_count > 0 && (GameTurnDelta)(spectator_turns[spectator_turn_index].turn - get_gameturn()) < 0) {
        remove_spectator_turn();
    }
    if (network_spectator_desynced || network_spectator_turn_count == 0) {
        return PExR_Wait;
    }
    const struct SpectatorTurn *snapshot = &spectator_turns[spectator_turn_index];
    if (snapshot->turn != get_gameturn() || snapshot->checksum != checksum) {
        ERRORLOG("Spectator desync: host turn=%u checksum=%08x local turn=%u checksum=%08x", (uint32_t)snapshot->turn, (uint32_t)snapshot->checksum, (uint32_t)get_gameturn(), (uint32_t)checksum);
        spectator_mark_desynced();
        return PExR_Wait;
    }
    if ((game.operation_flags & GOF_Paused) != (snapshot->operation_flags & GOF_Paused)) {
        process_pause_packet(snapshot->operation_flags & GOF_Paused, snapshot->operation_flags & GOF_WorldInfluence);
    }
    game.input_lag_turns = snapshot->input_lag_turns;
    game.skip_initial_input_turns = snapshot->skip_initial_input_turns;
    clear_packets();
    memcpy(game.packets, snapshot->packets, sizeof(snapshot->packets));
    load_gameplay_chat_messages(snapshot->chat, snapshot->chat_count);
    remove_spectator_turn();
    return PExR_Advance;
}

static void send_spectator_turn(const struct SpectatorTurn *snapshot, NetUserMask recipients)
{
    char *write_pos = begin_net_message(NETMSG_SPECTATOR_TURN);
    size_t snapshot_size = offsetof(struct SpectatorTurn, chat) + snapshot->chat_count * sizeof(snapshot->chat[0]);
    memcpy(write_pos, snapshot, snapshot_size);
    write_pos += snapshot_size;
    send_to_active_peers(1, NetSend_Reliable, netstate.msg_buffer, write_pos - netstate.msg_buffer, recipients);
}

void network_spectator_send_pending_turn(const struct QueuedGameplayChat *messages, int32_t count)
{
    if (netstate.my_id != SERVER_ID || spectator_send_turn_pending == 0) {
        return;
    }
    struct SpectatorTurn *snapshot = &spectator_send_turn;
    snapshot->chat_count = count;
    memcpy(snapshot->chat, messages, count * sizeof(messages[0]));
    send_spectator_turn(snapshot, network_spectators);
    if (spectator_resync_thread != NULL && spectator_resync_turn_count < SPECTATOR_TURN_BUFFER_SIZE) {
        spectator_resync_turns[spectator_resync_turn_count++] = *snapshot;
    }
    spectator_send_turn_pending = 0;
}

void network_spectator_prepare_turn(TbBigChecksum checksum)
{
    /* thin-client play: spectators get the state stream, not turns to simulate */
    if (netstate.my_id != SERVER_ID || netstate_is_server() || (!numask_any(network_spectators) && spectator_resync_thread == NULL)) {
        return;
    }
    struct SpectatorTurn *snapshot = &spectator_send_turn;
    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->turn = get_gameturn();
    snapshot->checksum = checksum;
    snapshot->input_lag_turns = game.input_lag_turns;
    snapshot->skip_initial_input_turns = game.skip_initial_input_turns;
    snapshot->operation_flags = game.operation_flags;
    memcpy(snapshot->packets, game.packets, sizeof(snapshot->packets));
    spectator_send_turn_pending = 1;
}

void network_spectator_send_snapshots(void)
{
    if (netstate.my_id != SERVER_ID || SDL_GetThreadState(spectator_resync_thread) == SDL_THREAD_ALIVE) {
        return;
    }
    if (netstate_is_server()) {
        /* thin-client play: a spectator gets the state stream and a keyframe, not a lockstep snapshot */
        TbBool changed = false;
        for (NetUserId id = MAX_NET_USERS; id < MAX_NET_CONNECTIONS; id++) {
            struct NetUser *spec = &netstate.users[id];
            if (!IsUserActive(id) || spec->seat_requested) {
                continue;
            }
            spec->spectator_resync_requested = false;
            if (spec->spectator_state == NetSpectator_SnapshotPending) {
                spec->spectator_state = NetSpectator_Streaming;
                network_spectator_notify(id, true);
                changed = true;
            }
        }
        if (changed) {
            network_spectator_update_roles();
        }
        return;
    }
    NetUserMask recipients = numask_none();
    for (NetUserId id = MAX_NET_USERS; id < MAX_NET_CONNECTIONS; id++) {
        if (IsUserActive(id) && !netstate.users[id].seat_requested && (netstate.users[id].spectator_state == NetSpectator_SnapshotPending || netstate.users[id].spectator_resync_requested)) {
            numask_add(&recipients, id);
        }
    }
    if (spectator_resync_thread == NULL) {
        if (numask_any(recipients)) {
            begin_spectator_resync();
        }
        return;
    }
    char *message = take_spectator_resync();
    if (message != NULL) {
        send_to_active_peers(1, NetSend_Reliable, message, spectator_resync_size, recipients);
        for (int32_t i = 0; i < spectator_resync_turn_count; i++) {
            send_spectator_turn(&spectator_resync_turns[i], recipients);
        }
        for (NetUserId id = MAX_NET_USERS; id < MAX_NET_CONNECTIONS; id++) {
            if (numask_has(recipients, id)) {
                netstate.users[id].spectator_resync_requested = false;
                if (netstate.users[id].spectator_state == NetSpectator_SnapshotPending) {
                    netstate.users[id].spectator_state = NetSpectator_Streaming;
                    network_spectator_notify(id, true);
                }
            }
        }
        network_spectator_update_roles();
    }
    free(message);
}

void network_spectator_receive_turns(void *server_buf, size_t frame_size)
{
    for (int32_t messages = 0; messages < 32; messages++) {
        const char *message_buffer;
        size_t message_size = netstate.sp->peekmsg(SERVER_ID, &message_buffer);
        if (message_size == 0) {
            break;
        }
        if (message_buffer[0] == NETMSG_SPECTATOR_TURN && network_spectator_turn_count >= SPECTATOR_TURN_BUFFER_SIZE) {
            break;
        }
        if (process_network_message(SERVER_ID, server_buf, frame_size, NETMSG_GAMEPLAY_UNSEQUENCED, NULL) != Lb_OK) {
            break;
        }
        if (network_spectator_resync_pending || !network_user_is_spectator(netstate.my_id)) {
            break;
        }
    }
}

TbError process_network_spectator_turn_message(NetUserId source, const char *buffer, size_t buffer_size)
{
    if (source != SERVER_ID || netstate.phase != NetPhase_InGame || buffer_size == 0 || buffer_size >= sizeof(netstate.msg_buffer) || network_spectator_desynced) {
        return Lb_OK;
    }
    size_t header_size = offsetof(struct SpectatorTurn, chat);
    struct SpectatorTurn snapshot = {0};
    if (buffer_size < header_size || buffer_size > sizeof(snapshot)) {
        return Lb_OK;
    }
    memcpy(&snapshot, buffer, buffer_size);
    size_t snapshot_size = header_size + snapshot.chat_count * sizeof(snapshot.chat[0]);
    if (snapshot.input_lag_turns > MAXIMUM_INPUT_LAG_TURNS || snapshot.chat_count > GAMEPLAY_CHAT_QUEUE_LEN || snapshot_size != buffer_size) {
        return Lb_OK;
    }
    for (int32_t i = 0; i < snapshot.chat_count; i += 1) {
        const struct QueuedGameplayChat *chat = &snapshot.chat[i];
        if (chat->user < 0 || chat->user >= MAX_NET_USERS || memchr(chat->message, '\0', sizeof(chat->message)) == NULL) {
            return Lb_OK;
        }
    }
    if (network_spectator_turn_count >= SPECTATOR_TURN_BUFFER_SIZE) {
        ERRORLOG("Spectator fell %d turns behind the host", network_spectator_turn_count);
        spectator_mark_desynced();
        return Lb_OK;
    }
    int32_t index = (spectator_turn_index + network_spectator_turn_count) % SPECTATOR_TURN_BUFFER_SIZE;
    spectator_turns[index] = snapshot;
    network_spectator_turn_count += 1;
    for (NetUserId user = 0; user < MAX_NET_USERS; user += 1) {
        store_packet_history(user, &snapshot.packets[user]);
    }
    return Lb_OK;
}

#ifdef __cplusplus
}
#endif
