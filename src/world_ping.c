/* Endless pings are transient messages. They never enter chat, replays,
 * replicated map state or saved worlds. Only the server chooses recipients. */
#include "pre_inc.h"
#include "world_ping.h"
#include <math.h>
#include <string.h>
#include "bflib_datetm.h"
#include "game_legacy.h"
#include "net_state.h"
#include "net_spectator.h"
#include "player_data.h"
#include "packets.h"
#include "thing_data.h"
#include "thing_creature.h"
#include "world_hellhound.h"
#include "world_social.h"
#include "world_stream.h"
#include "post_inc.h"

/* Reserve the full lifetime for every sender even during simultaneous
 * calls. Only active marks are inspected or drawn. */
enum { PING_INTERVAL = 250, PING_LIMIT = MAX_NET_USERS * (PING_LIFETIME / PING_INTERVAL) };
static struct PingMark marks[PING_LIMIT];
static int mark_count;
static uint32_t last_ping[MAX_NET_USERS];

void world_ping_reset(void)
{
    memset(last_ping,0,sizeof(last_ping));
    mark_count = 0;
}

/* Number slices clockwise from twelve o'clock. The whole disk inside
 * the selection threshold is the ordinary, unqualified ping. */
int world_ping_slice(int dx, int dy, int radius)
{
    if (dx*dx + dy*dy < radius*radius) return -1;
    return (int)floor(atan2((double)dx, -(double)dy) * (4.0/3.141592653589793) + 8.5) % 8;
}

int world_ping_kind(int slice, TbBool possessed)
{
    static const unsigned char layout[2][8] = {
        {Ping_Danger, Ping_Dig, Ping_Way, Ping_Attack, Ping_Fortify, Ping_Assist, Ping_Missing, Ping_Scout},
        {Ping_Danger, Ping_Dig, Ping_Attack, Ping_Buff, Ping_Fortify, Ping_Heal, Ping_Assist, Ping_Scout}
    };
    return slice >= 0 && slice < 8 ? layout[possessed ? 1 : 0][slice] : Ping_Here;
}

static TbBool playing(NetUserId u)
{
    if (u <= SERVER_ID || u >= MAX_NET_USERS) return false;
    const PlayerNumber p = game.user_states[u].player_id;
    if (p < 0 || p >= PLAYERS_COUNT) return false;
    const struct WorldSocialSeat *seat = &world_social_state()->seats[p];
    return game.hh_members[u].state == HH_Playing ||
        (seat->kind == WSoK_Human && seat->online && get_player_primary_user(get_player(p)) == u);
}

static uint32_t team_session(NetUserId u)
{
    return game.hh_members[u].state == HH_Playing ? game.hh_members[u].session : 0;
}

TbBool world_ping_link(NetUserId from, NetUserId to)
{
    if (!world_mode_active() || from == to || !playing(from) || !playing(to)) return false;
    const PlayerNumber a = game.user_states[from].player_id, b = game.user_states[to].player_id;
    if (a == b)
        return team_session(from) && team_session(from) == team_session(to) &&
            game.hh_members[from].leader == game.hh_members[to].leader;
    /* Party co-op maintains a locked mutual alliance. Friendship alone
     * or a computer-controlled Keeper must not unlock the wheel. */
    return players_are_mutual_allies(a,b);
}

TbBool world_ping_available(NetUserId user)
{
    if (!world_mode_active() || !playing(user)) return false;
    if (team_session(user) || world_coop_ally(game.user_states[user].player_id) != PLAYER_NONE) return true;
    for (NetUserId peer = SERVER_ID+1; peer < MAX_NET_USERS; ++peer)
        if (world_ping_link(user,peer)) return true;
    return false;
}

static TbBool in_map(const struct WorldPing *ping)
{
    return ping->x >= 0 && ping->y >= 0 && coord_subtile(ping->x) < game.map_subtiles_x &&
        coord_subtile(ping->y) < game.map_subtiles_y;
}

TbBool world_ping_resolve(NetUserId from, struct WorldPing *ping)
{
    if (ping->kind >= Ping_Count || ping->possessed > 1 ||
        !world_ping_available(from) || ping->session != team_session(from))
        return false;
    const struct UserState *u = get_user_state(from);
    if (ping->keeper != u->player_id) return false;
    if (ping->possessed) {
        if (u->view_type != PVT_CreatureContrl || ping->kind == Ping_Missing || ping->kind == Ping_Way)
            return false;
        const struct Thing *t = thing_get(u->controlled_thing_idx);
        if (!thing_exists(t) || !thing_is_creature(t) || t->creation_turn != u->controlled_thing_creatrn ||
            !(t->alloc_flags & TAlF_IsControlled)) return false;
        ping->x = t->mappos.x.val;
        ping->y = t->mappos.y.val;
    } else if (u->view_type != PVT_DungeonTop || ping->kind == Ping_Heal || ping->kind == Ping_Buff) {
        return false;
    }
    ping->sender = from;
    return in_map(ping);
}

void world_ping_send(const struct WorldPing *ping)
{
    if (!netstate_is_client() || !world_mode_active()) return; /* mp: net */
    char *out = begin_net_message(NETMSG_WORLD_PING);
    memcpy(out,ping,sizeof(*ping));
    send_message_buffer(SERVER_ID,out+sizeof(*ping));
}

static TbBool visible(const struct WorldPing *ping)
{
    const NetUserId me = get_local_user();
    return playing(ping->sender) && game.user_states[ping->sender].player_id == ping->keeper &&
        ping->session == team_session(ping->sender) &&
        (me == ping->sender ? world_ping_available(me) : world_ping_link(ping->sender,me));
}

void world_ping_message(NetUserId source, char *payload, size_t len)
{
    if (!world_mode_active() || len != sizeof(struct WorldPing)) return;
    struct WorldPing ping;
    memcpy(&ping,payload,sizeof(ping));
    const uint32_t now = LbTimerClock();
    if (netstate_is_server()) {
        if (!IsUserActive(source) || network_user_is_spectator(source) || !world_ping_resolve(source,&ping)) return;
        if (last_ping[source] && now-last_ping[source] < PING_INTERVAL) return;
        last_ping[source] = now;
        memcpy(payload,&ping,sizeof(ping));
        for (NetUserId dest = SERVER_ID+1; dest < MAX_NET_USERS; ++dest)
            if (IsUserActive(dest) && !network_user_is_spectator(dest) && (dest == source || world_ping_link(source,dest)))
                send_message_buffer(dest,payload+len);
    } else if (netstate_is_client() && source == SERVER_ID && ping.kind < Ping_Count && /* mp: net */
        in_map(&ping) && visible(&ping)) {
        if (mark_count == PING_LIMIT) {
            int active;
            world_ping_marks(now,&active);
            if (active == PING_LIMIT) return;
        }
        marks[mark_count++] = (struct PingMark){ping,now};
    }
}

const struct PingMark *world_ping_marks(uint32_t now, int *count)
{
    int active = 0;
    for (int i = 0; i < mark_count; ++i) {
        if (now-marks[i].started >= PING_LIFETIME || !visible(&marks[i].ping)) continue;
        if (active != i) marks[active] = marks[i];
        ++active;
    }
    *count = mark_count = active;
    return marks;
}
