/* Social -> Hellhound. All transitions are made on the world server.
 * The lobby is streamed in Game, never reconstructed from client messages. */
#include "pre_inc.h"
#include <string.h>
#include "world_hellhound.h"
#include "game_legacy.h"
#include "creature_control.h"
#include "map_data.h"
#include "map_blocks.h"
#include "packets.h"
#include "player_instances.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "net_game.h"
#include "net_state.h"
#include "player_data.h"
#include "player_utils.h"
#include "power_hand.h"
#include "world_stream.h"
#include "post_inc.h"

#define MEMBERS game.hh_members

static uint32_t next_session(void)
{
    static uint32_t serial;
    serial = (serial % 0xffffffu) + 1;
    return serial;
}

void hh_forget_home(PlayerNumber home)
{
    if (home < 0 || home >= PLAYERS_MAX)
        return;
    for (int i = 0; i < PLAYERS_MAX; ++i)
        if (i == home || game.hh_dungeon[i] == home + 1) {
            game.hh_dungeon[i] = 0;
            game.hh_role[i] = 0;
        }
}

static void remember_role(NetUserId u)
{
    const struct HellhoundMember *m = &MEMBERS[u];
    if (m->home >= 0 && m->home < PLAYERS_COUNT && m->chosen && m->chosen < HH_KEEPER) {
        game.hh_dungeon[m->home] = get_net_user_player_number(u) + 1;
        game.hh_role[m->home] = m->chosen;
    }
}

static TbBool valid_user(NetUserId u)
{
    return u > SERVER_ID && u < MAX_NET_USERS;
}

/* Keep the chosen roles intact. A vacant role follows its partner first.
 * When both roles of a pair are vacant, split them between the other pair. */
TbBool hh_has_role(NetUserId u, enum HhRole role)
{
    if (role == HH_Any || !valid_user(u) || MEMBERS[u].state != HH_Playing)
        return true;
    const struct HellhoundMember *me = &MEMBERS[u];
    if (me->role == HH_KEEPER || me->role == role)
        return true;
    const int partner = ((role - 1) ^ 1) + 1;
    int backup = ((role - 1) ^ 2) + 1;
    for (NetUserId other = 1; other < MAX_NET_USERS; ++other) {
        const struct HellhoundMember *m = &MEMBERS[other];
        if (m->session != me->session || m->state != HH_Playing)
            continue;
        if (m->role == role)
            return false;
        if (m->role == partner)
            backup = partner;
    }
    return me->role == backup;
}

TbBool hh_may_carry(NetUserId u, const struct Thing *t)
{
    if (!valid_user(u) || MEMBERS[u].state != HH_Playing || get_user_view_type(u) != PVT_DungeonTop ||
        !thing_is_creature(t) || t->owner != get_net_user_player_number(u) || thing_is_picked_up(t) ||
        !(t->alloc_flags & TAlF_IsControlled))
        return false;
    const NetUserId rider = get_user_controlling_thing(t, UCT_Direct);
    if (!valid_user(rider) || rider == u || MEMBERS[rider].state != HH_Playing ||
        MEMBERS[rider].session != MEMBERS[u].session || get_net_user_player_number(rider) != t->owner ||
        get_user_view_type(rider) != PVT_CreatureContrl || get_user_state(rider)->controlled_thing_creatrn != t->creation_turn ||
        (creature_control_get_from_thing(t)->creature_state_flags & TF2_Spectator))
        return false;
    for (NetUserId v = 1; v < MAX_NET_USERS; ++v)
        if (v != rider && user_present(v) && user_controls_thing(v, t,
            UCT_Direct | UCT_Passenger | UCT_Other | UCT_PossessionEntryZoom))
            return false;
    return true;
}

/* Only a real cursor on known ground can move the carried view. Don't
 * follow GUI coordinates or interpolate a distant camera jump through fog. */
void hh_track_hand(NetUserId u, const struct Packet *packet)
{
    if (!valid_user(u) || MEMBERS[u].state != HH_Playing || get_user_view_type(u) != PVT_DungeonTop ||
        (packet->control_flags & (PCtr_MapCoordsValid | PCtr_Gui)) != PCtr_MapCoordsValid ||
        (game.operation_flags & GOF_Paused))
        return;
    const PlayerNumber p = get_net_user_player_number(u);
    const int32_t x = packet->pos_x, y = packet->pos_y;
    if (x < 0 || y < 0 || coord_subtile(x) >= game.map_subtiles_x || coord_subtile(y) >= game.map_subtiles_y)
        return;
    for (NetUserId v = 1; v < MAX_NET_USERS; ++v) {
        struct HellhoundMember *m = &MEMBERS[v];
        if (m->carrier != u || m->state != HH_Playing || m->session != MEMBERS[u].session)
            continue;
        const struct Thing *t = thing_get(get_user_state(v)->controlled_thing_idx);
        if (!thing_exists(t) || !power_hand_contains(t, p) || !subtile_revealed(coord_subtile(x), coord_subtile(y), p))
            continue;
        m->hand_x = x;
        m->hand_y = y;
    }
}

TbBool hh_guest(NetUserId u)
{
    return valid_user(u) && game.hh_keeper[u] != 0;
}

TbBool hh_shared(PlayerNumber p)
{
    return p >= 0 && p < PLAYERS_MAX && game.hh_owner[p] != 0;
}

TbBool hh_building(PlayerNumber p)
{
    if (hh_shared(p))
        for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
            if (game.hh_keeper[u] == p + 1 && game.hh_build[u].is_active)
                return true;
    return false;
}

int hh_members(NetUserId leader, NetUserId *out)
{
    if (!valid_user(leader) || MEMBERS[leader].leader != leader)
        return 0;
    int n = 0;
    out[n++] = leader;
    for (NetUserId u = 1; u < MAX_NET_USERS && n < HH_TEAM; ++u)
        if (u != leader && MEMBERS[u].leader == leader && !MEMBERS[u].late)
            out[n++] = u;
    return n;
}

/* Votes, duties and chat count only seated players. The management list also
 * includes saved offline seats and pending invitations. Never use display names as IDs. */
TbBool hh_is_owner(NetUserId u)
{
    return valid_user(u) && MEMBERS[u].state == HH_Playing && MEMBERS[u].leader == u &&
        !hh_guest(u) && get_net_user_player_number(u) == MEMBERS[u].home;
}

int hh_roster(NetUserId leader, struct HhSeat *seats)
{
    if (!valid_user(leader) || MEMBERS[leader].state != HH_Playing || MEMBERS[leader].leader != leader)
        return 0;
    const PlayerNumber dungeon = get_net_user_player_number(leader);
    if (dungeon < 0 || dungeon >= PLAYERS_COUNT)
        return 0;
    int n = 0;
    /* Owner first, then stable home order even when someone reconnects. */
    for (int i = -1; i < PLAYERS_COUNT && n < HH_TEAM; ++i) {
        if (i == dungeon) continue;
        const PlayerNumber home = i < 0 ? dungeon : i;
        if (game.hh_dungeon[home] != dungeon + 1) continue;
        const NetUserId u = hh_home_user(home);
        if (valid_user(u) && MEMBERS[u].leader == leader && MEMBERS[u].state == HH_Playing)
            seats[n++] = (struct HhSeat){home, u, MEMBERS[u].chosen, HH_Playing};
        else
            seats[n++] = (struct HhSeat){home, 0, game.hh_role[home], HH_None};
    }
    for (NetUserId u = 1; u < MAX_NET_USERS && n < HH_TEAM; ++u)
        if (MEMBERS[u].leader == leader && MEMBERS[u].late)
            seats[n++] = (struct HhSeat){MEMBERS[u].home, u, MEMBERS[u].role, MEMBERS[u].state};
    return n;
}

int hh_open_slots(NetUserId owner)
{
    if (!hh_is_owner(owner) || MEMBERS[owner].request)
        return 0;
    struct HhSeat seats[HH_TEAM];
    return HH_TEAM - hh_roster(owner, seats);
}

TbBool hh_lobby_open(NetUserId user)
{
    if (!valid_user(user) || MEMBERS[user].state != HH_Lobby)
        return false;
    if (MEMBERS[user].leader != user)
        return true;
    /* Keep Social open until the first recipient accepts. */
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
        if (u != user && MEMBERS[u].leader == user && MEMBERS[u].state == HH_Lobby)
            return true;
    return false;
}

TbBool hh_in_team(NetUserId user)
{
    return valid_user(user) && !MEMBERS[user].late && (MEMBERS[user].state == HH_Playing || hh_lobby_open(user));
}

TbBool hh_can_start(NetUserId leader)
{
    NetUserId group[HH_TEAM];
    const int n = hh_members(leader, group);
    if (n < 2 || MEMBERS[leader].late)
        return false;
    unsigned roles = 0;
    for (int i = 0; i < n; ++i) {
        const struct HellhoundMember *m = &MEMBERS[group[i]];
        if (m->state != HH_Lobby || !m->ready || !m->role || m->role >= HH_KEEPER ||
            (roles & (1u << m->role)) || get_net_user_player_number(group[i]) != m->home)
            return false;
        roles |= 1u << m->role;
    }
    return true;
}

/* Keep the same connection, cursor light and preferences. Clear work and
 * possession targets so a delayed action cannot land in the other dungeon. */
static void switch_dungeon(NetUserId u, PlayerNumber p, NetUserId leader)
{
    struct UserState *s = get_user_state(u);
    delete_power_hand(u);
    const int light = s->cursor_light_idx;
    const unsigned jumps = s->camera_jumps;
    /* The host can change this user's seat before their already loaded
       input runs later in this same turn. Its wrapped position is stale. */
    game.packets[u] = (struct Packet){.turn = game.play_gameturn};
    UserPreferences prefs;
    memcpy(prefs, s->prefs, sizeof(prefs));
    const struct DungeonCamera camera = s->dungeon_camera;
    memset(s, 0, sizeof(*s));
    s->player_id = p;
    s->reconnect_player_id = MEMBERS[u].home;
    s->cursor_light_idx = light;
    s->camera_jumps = jumps;
    s->teleport_destination = 19;
    s->battleid = 1;
    memcpy(s->prefs, prefs, sizeof(prefs));
    init_user_controls(s);
    reset_user_view_type(u, PVT_DungeonTop);
    s->dungeon_camera = camera;
    if (leader != 0) {
        const struct DungeonCamera *view = &get_user_state(leader)->dungeon_camera;
        s->dungeon_camera.x = view->x;
        s->dungeon_camera.y = view->y;
        user_camera_jump(u, CJmp_KeepZoom);
    } else if (!world_camera_restore_user(u, p)) {
        const struct Thing *heart = find_players_dungeon_heart(p);
        if (thing_exists(heart)) {
            s->dungeon_camera.x = heart->mappos.x.val;
            s->dungeon_camera.y = heart->mappos.y.val;
            user_camera_jump(u, CJmp_KeepZoom);
        }
    }
    netstate_server_request_keyframe(u);
    SYNCLOG("Hellhound: user %d now controls Keeper %d, home %d", u, (int)p, (int)MEMBERS[u].home);
}

static void clear_hand(NetUserId u)
{
    if (game.hh_count[u] > MAX_THINGS_IN_HAND)
        game.hh_count[u] = MAX_THINGS_IN_HAND;
    release_partner_hand(u);
    game.hh_keeper[u] = 0;
    game.hh_count[u] = 0;
    memset(game.hh_items[u], 0, sizeof(game.hh_items[u]));
    memset(&game.hh_build[u], 0, sizeof(game.hh_build[u]));
}

void hh_after_load(void)
{
    if (!world_mode_active() || netstate_is_client()) /* mp: server */
        return;
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u) {
        if (hh_guest(u)) {
            struct UserState *s = get_user_state(u);
            if (s->player_id == game.hh_keeper[u] - 1)
                s->player_id = s->reconnect_player_id;
            clear_hand(u);
        }
    }
    /* A file can contain any connection numbers. Only authenticated
       returning seats may activate the saved roles again. */
    memset(MEMBERS, 0, sizeof(MEMBERS));
    memset(game.hh_owner, 0, sizeof(game.hh_owner));
    memset(game.hh_build, 0, sizeof(game.hh_build));
}

NetUserId hh_home_user(PlayerNumber p)
{
    if (p < 0 || p >= PLAYERS_COUNT)
        return INVALID_USER_ID;
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
        if (MEMBERS[u].state == HH_Playing && MEMBERS[u].home == p)
            return u;
    const NetUserId u = get_player_primary_user(get_player(p));
    return hh_guest(u) ? INVALID_USER_ID : u;
}

static void detach(NetUserId u)
{
    struct HellhoundMember *m = &MEMBERS[u];
    if (hh_guest(u)) {
        world_user_leaves_creature(u);
        clear_hand(u);
        if (m->home >= 0 && m->home < PLAYERS_COUNT)
            switch_dungeon(u, m->home, 0);
    } else if (m->leader == u && m->home >= 0 && m->home < PLAYERS_COUNT) {
        if (m->state == HH_Playing) {
            get_player(m->home)->roomspace.is_active = false;
            release_hellhound_owner_hand(m->home);
        }
        game.hh_owner[m->home] = 0;
    }
    memset(m, 0, sizeof(*m));
}

/* While playing, a disconnect is not a lobby cancellation. The dungeon
 * stays put even when the inviter goes offline. A temporary primary user
 * never takes ownership of the dungeon or its saved reconnect identity. */
static void update_team(PlayerNumber p, uint32_t session)
{
    int count = 0;
    NetUserId primary = 0;
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u) {
        if (MEMBERS[u].session == session && MEMBERS[u].state == HH_Playing) {
            ++count;
            if (!primary || MEMBERS[u].home == p)
                primary = u;
        }
    }
    game.hh_owner[p] = primary;
    if (!count)
        return;
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u) {
        struct HellhoundMember *m = &MEMBERS[u];
        if (m->session != session || m->state != HH_Playing)
            continue;
        /* Any change of voter or role invalidates pending answers. */
        m->request = m->answer = m->proposer = m->target = 0;
        m->request_id = m->expires = 0;
        m->leader = primary;
        m->role = count == 1 ? HH_KEEPER : m->chosen;
    }
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
        if (MEMBERS[u].session == session && MEMBERS[u].state == HH_Playing)
            hh_change_duties(u);
    if (count == 1)
        SYNCLOG("Hellhound: last online user %d is Keeper of dungeon %d", primary, (int)p);
}

static void cancel_candidates(NetUserId owner)
{
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
        if (MEMBERS[u].leader == owner && MEMBERS[u].late)
            detach(u);
}

/* Use the camera jump channel, never the interpolated travel action. */
static void home_jump(NetUserId user, PlayerNumber p)
{
    if (p < 0 || p >= PLAYERS_COUNT || get_net_user_player_number(user) != p) return;
    game.packets[user] = (struct Packet){.turn = game.play_gameturn};
    struct Thing *heart = find_players_dungeon_heart(p);
    if (thing_exists(heart)) {
        struct UserState *s = get_user_state(user);
        s->dungeon_camera.x = heart->mappos.x.val;
        s->dungeon_camera.y = heart->mappos.y.val;
        user_camera_jump(user, CJmp_KeepZoom);
    }
}

static void leave_play(NetUserId u, TbBool disconnected)
{
    const struct HellhoundMember m = MEMBERS[u];
    const PlayerNumber p = get_net_user_player_number(u);
    if (m.leader == u)
        cancel_candidates(u);
    if (disconnected)
        remember_role(u);
    else
        hh_forget_home(m.home);
    detach(u);
    if (!disconnected)
        home_jump(u, m.home);
    if (p < 0 || p >= PLAYERS_COUNT)
        return;
    update_team(p, m.session);
    if (!hh_shared(p) && m.home != p && m.home >= 0 && get_player_primary_user(get_player(p)) < 0)
        get_player(p)->allocflags |= PlaF_Placeholder;
    SYNCLOG("Hellhound: user %d left dungeon %d", u, (int)p);
}

void hh_disconnect(NetUserId u)
{
    if (!valid_user(u) || netstate_is_client() || !MEMBERS[u].leader) /* mp: server */
        return;
    if (MEMBERS[u].state == HH_Playing)
        leave_play(u, true);
    else
        hh_leave(u);
}

void hh_rejoin(NetUserId u, PlayerNumber home)
{
    /* Called only after normal login has reclaimed this particular seat. */
    if (!valid_user(u) || home < 0 || home >= PLAYERS_COUNT || !game.hh_dungeon[home] ||
        get_net_user_player_number(u) != home || !world_seat_token(home) || MEMBERS[u].state != HH_None)
        return;
    const PlayerNumber p = game.hh_dungeon[home] - 1;
    const uint8_t role = game.hh_role[home];
    if (p < 0 || p >= PLAYERS_COUNT || game.hh_dungeon[p] != p + 1 || !world_seat_token(p) ||
        !player_exists(get_player(p)) || world_seat_deleted(p) || !role || role >= HH_KEEPER)
        return;
    const NetUserId leader = game.hh_owner[p];
    if (leader) {
        NetUserId group[HH_TEAM];
        const int n = hh_members(leader, group);
        if (!n || n >= HH_TEAM || MEMBERS[leader].state != HH_Playing)
            return;
        for (int i = 0; i < n; ++i)
            if (MEMBERS[group[i]].home == home || MEMBERS[group[i]].chosen == role)
                return;
    } else if (home != p && get_player_primary_user(get_player(p)) >= 0) {
        return; /* never take over a different live dungeon */
    }
    const uint32_t session = leader ? MEMBERS[leader].session : next_session();
    MEMBERS[u] = (struct HellhoundMember){.session=session, .home=home, .state=HH_Playing,
        .chosen=role, .role=role, .leader=leader ? leader : u, .ready=1, .syncing=1};
    if (home != p) {
        world_camera_remember_user(u);
        game.hh_keeper[u] = p + 1;
        get_player(p)->allocflags &= ~(PlaF_Placeholder | PlaF_CompCtrl);
        switch_dungeon(u, p, leader);
    }
    update_team(p, session);
    SYNCLOG("Hellhound: user %d rejoined Keeper %d with role %d", u, (int)p, role);
}

void hh_leave(NetUserId u)
{
    if (!valid_user(u) || !MEMBERS[u].leader || netstate_is_client()) /* mp: server */
        return;
    if (MEMBERS[u].late) {
        detach(u);
        return;
    }
    if (MEMBERS[u].state == HH_Playing && hh_guest(u)) {
        leave_play(u, false);
        return;
    }
    const NetUserId leader = MEMBERS[u].leader;
    NetUserId group[HH_TEAM];
    const int n = hh_members(leader, group);
    if (u == leader || n <= 2) {
        const TbBool playing = MEMBERS[leader].state == HH_Playing;
        if (playing) {
            cancel_candidates(leader);
            hh_forget_home(MEMBERS[leader].home);
            world_user_leaves_creature(leader);
        }
        /* Guests return before the owner's primary connection is released. */
        for (int i = n - 1; i >= 0; --i) {
            const PlayerNumber home = MEMBERS[group[i]].home;
            detach(group[i]);
            if (playing)
                home_jump(group[i], home);
        }
    } else {
        detach(u);
    }
    SYNCLOG("Hellhound: user %d left group %d", u, leader);
}

static TbBool eligible(NetUserId u)
{
    if (!valid_user(u) || MEMBERS[u].state != HH_None)
        return false;
    const PlayerNumber p = get_net_user_player_number(u);
    /* Co-op placement has its own confirmation and moves a whole dungeon. */
    if (p < 0 || p >= PLAYERS_COUNT || game.world_social.invite[p])
        return false;
    for (PlayerNumber q = 0; q < PLAYERS_COUNT; ++q)
        if (game.world_social.invite[q] == p + 1)
            return false;
    return !game.hh_dungeon[p] && game.world_social.seats[p].kind == WSoK_Human &&
        game.world_social.seats[p].online && get_player_primary_user(get_player(p)) == u &&
        get_player(p)->victory_state == VicS_Undecided;
}

static void invite(NetUserId leader, uint32_t targets)
{
    const TbBool late = hh_is_owner(leader);
    const int free_slots = late ? hh_open_slots(leader) : HH_GUESTS;
    if (!free_slots || (!late && !eligible(leader)))
        return;
    const uint32_t serial = late ? MEMBERS[leader].session : next_session();
    const uint32_t expires = game.play_gameturn + 60 * turns_per_second;
    int count = 0;
    for (int i = 0; i < HH_GUESTS && count < free_slots; ++i, targets >>= 8) {
        /* Each byte is a Social seat + 1. Resolve to a connection here,
         * never a name or an ID asserted by the sending client. */
        const int p = (int)(targets & 255u) - 1;
        if (p < 0 || p >= PLAYERS_COUNT)
            continue;
        const NetUserId u = get_player_primary_user(get_player(p));
        if (u == leader || !eligible(u))
            continue;
        MEMBERS[u] = (struct HellhoundMember){.leader=leader, .session=serial, .home=p,
            .state=HH_Invited, .expires=expires, .late=late};
        ++count;
    }
    if (count && !late) {
        MEMBERS[leader] = (struct HellhoundMember){.leader=leader, .session=serial,
            .home=get_net_user_player_number(leader), .state=HH_Lobby};
        SYNCLOG("Hellhound: group %d invited %d", leader, count);
    }
}

static void start(NetUserId leader)
{
    const PlayerNumber p = MEMBERS[leader].home;
    game.hh_owner[p] = leader;
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u) {
        if (MEMBERS[u].leader != leader)
            continue;
        MEMBERS[u].state = HH_Playing;
        MEMBERS[u].chosen = MEMBERS[u].role;
        if (u != leader) {
            world_camera_remember_user(u);
            game.hh_keeper[u] = p + 1;
            switch_dungeon(u, p, leader);
        }
        remember_role(u);
    }
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
        if (MEMBERS[u].leader == leader)
            hh_change_duties(u);
    SYNCLOG("Hellhound: group %d started on Keeper %d", leader, (int)p);
}

static void clear_request(NetUserId leader)
{
    NetUserId group[HH_TEAM];
    const int n = hh_members(leader, group);
    for (int i = 0; i < n; ++i)
        MEMBERS[group[i]].answer = 0;
    struct HellhoundMember *q = &MEMBERS[leader];
    q->request = q->proposer = q->target = 0;
    q->expires = q->request_id = 0;
}

static void begin_request(NetUserId u, enum HhRequest kind, NetUserId target)
{
    static uint32_t serial;
    const NetUserId leader = MEMBERS[u].leader;
    struct HellhoundMember *q = &MEMBERS[leader];
    if (q->request)
        return;
    if (++serial == 0)
        ++serial;
    q->request = kind;
    q->request_id = serial;
    q->proposer = u;
    q->target = target;
    q->expires = game.play_gameturn + 45 * turns_per_second;
    MEMBERS[u].answer = HH_Yes;
}

/* True means the normal immediate action must stop here. The original
   dungeon owner is the only person who can initiate it, even as Keeper. */
TbBool hh_request_dungeon(NetUserId u, enum HhRequest kind)
{
    if (!valid_user(u) || MEMBERS[u].state != HH_Playing)
        return false;
    const PlayerNumber p = get_net_user_player_number(u);
    if (hh_guest(u) || MEMBERS[u].home != p || MEMBERS[u].leader != u ||
        (kind == HH_Restart && !world_seat_can_respawn(p)))
        return true;
    NetUserId group[HH_TEAM];
    if (hh_members(u, group) <= 1)
        return false;
    if (netstate_is_server())
        begin_request(u, kind, 0);
    return true;
}

static void answer_request(NetUserId u, unsigned action, uint32_t id)
{
    struct HellhoundMember *me = &MEMBERS[u];
    const NetUserId leader = me->leader;
    struct HellhoundMember *q = &MEMBERS[leader];
    if (action == HH_Swap) {
        if (!id || id >= HH_KEEPER || me->role == id || me->role == HH_KEEPER)
            return;
        for (NetUserId v = 1; v < MAX_NET_USERS; ++v)
            if (MEMBERS[v].state == HH_Playing && MEMBERS[v].session == me->session && MEMBERS[v].role == id) {
                begin_request(u, HH_Exchange, v);
                return;
            }
        return;
    }
    if ((action != HH_Yes && action != HH_No) || !q->request || id != q->request_id ||
        (int32_t)(game.play_gameturn - q->expires) >= 0)
        return;
    if (u == q->proposer && action == HH_No) {
        clear_request(leader);
        return;
    }
    if (me->answer)
        return;
    if (q->request == HH_Exchange) {
        if (u != q->target)
            return;
        if (action == HH_Yes) {
            struct HellhoundMember *other = &MEMBERS[q->proposer];
            const uint8_t role = me->role;
            me->role = me->chosen = other->role;
            other->role = other->chosen = role;
            remember_role(u);
            remember_role(q->proposer);
            for (NetUserId v = 1; v < MAX_NET_USERS; ++v)
                if (MEMBERS[v].leader == leader)
                    hh_change_duties(v);
        }
        clear_request(leader);
    } else {
        me->answer = action;
    }
}

/* Finish only after all disconnects have been processed, outside the
   answering guest's input packet. Silence never counts as agreement. */
static void resolve_request(NetUserId leader)
{
    const struct HellhoundMember *q = &MEMBERS[leader];
    if ((int32_t)(game.play_gameturn - q->expires) >= 0) {
        clear_request(leader);
        return;
    }
    if (q->request == HH_Exchange)
        return;
    NetUserId group[HH_TEAM];
    const int n = hh_members(leader, group);
    int yes = 0, no = 0;
    for (int i = 0; i < n; ++i) {
        yes += MEMBERS[group[i]].answer == HH_Yes;
        no += MEMBERS[group[i]].answer == HH_No;
    }
    if (yes <= n / 2 && n - no > n / 2)
        return;
    const PlayerNumber p = q->home;
    const int kind = q->request;
    clear_request(leader);
    if (n < 2 || yes <= n / 2 || hh_guest(leader) || get_net_user_player_number(leader) != p)
        return;
    if (kind == HH_Delete)
        world_seat_delete_by_player(p);
    else if (kind == HH_Restart)
        world_seat_respawn(p);
}

static TbBool late_role_free(NetUserId u, unsigned role)
{
    const NetUserId leader = MEMBERS[u].leader;
    if (!hh_is_owner(leader) || MEMBERS[u].session != MEMBERS[leader].session || !role || role >= HH_KEEPER)
        return false;
    struct HhSeat seats[HH_TEAM];
    const int n = hh_roster(leader, seats);
    TbBool found = false;
    for (int i = 0; i < n; ++i) {
        if (seats[i].user == u) found = true;
        else if (seats[i].role == role) return false;
    }
    return found;
}

static void seat_late_member(NetUserId u)
{
    struct HellhoundMember *m = &MEMBERS[u];
    if (!late_role_free(u, m->role) || m->home != get_net_user_player_number(u) ||
        game.hh_dungeon[m->home] || get_user_view_type(u) != PVT_DungeonTop ||
        get_user_player(u)->victory_state != VicS_Undecided || get_user_player(m->leader)->victory_state != VicS_Undecided)
        return;
    const PlayerNumber dungeon = MEMBERS[m->leader].home;
    world_camera_remember_user(u);
    m->late = 0;
    m->expires = 0;
    m->state = HH_Playing;
    m->chosen = m->role;
    m->ready = 1;
    game.hh_keeper[u] = dungeon + 1;
    switch_dungeon(u, dungeon, m->leader);
    remember_role(u);
    update_team(dungeon, m->session);
    SYNCLOG("Hellhound: late user %d joined Keeper %d with role %d", u, (int)dungeon, m->role);
}

static void remove_member(NetUserId u, uint32_t key)
{
    if (!hh_is_owner(u)) return;
    struct HhSeat seats[HH_TEAM];
    const int n = hh_roster(u, seats);
    for (int i = 0; i < n; ++i) {
        const struct HhSeat s = seats[i];
        if (s.home == MEMBERS[u].home || key != ((uint32_t)(s.home+1) | ((uint32_t)s.user << 8))) continue;
        if (s.user) hh_leave(s.user);
        else hh_forget_home(s.home);
        return;
    }
}

void hh_packet(NetUserId u, uint32_t command, uint32_t value)
{
    if (!valid_user(u))
        return;
    const unsigned action = command & 255u;
    if (action == HH_Invite) {
        if (MEMBERS[u].state == HH_None ? !(command >> 8) :
            (hh_is_owner(u) && (command >> 8) == MEMBERS[u].session))
            invite(u, value);
        return;
    }
    struct HellhoundMember *m = &MEMBERS[u];
    if (!m->leader || (command >> 8) != m->session)
        return; /* late answer from a previous invitation */
    if (action == HH_Leave) {
        hh_leave(u);
        return;
    }
    if (m->state == HH_Playing) {
        if (action == HH_Remove)
            remove_member(u, value);
        else
            answer_request(u, action, value);
        return;
    }
    if (m->state == HH_Invited && action == HH_Accept && get_user_view_type(u) == PVT_DungeonTop &&
        (int32_t)(game.play_gameturn - m->expires) < 0) {
        m->state = HH_Lobby;
        m->expires = m->late ? game.play_gameturn + 60 * turns_per_second : 0;
        SYNCLOG("Hellhound: user %d accepted group %d", u, m->leader);
        return;
    }
    if (!hh_lobby_open(u))
        return;
    if (m->late) {
        if ((int32_t)(game.play_gameturn - m->expires) >= 0) return;
        if (action == HH_Select && late_role_free(u, value)) m->role = value;
        if (action == HH_Clear) m->role = 0;
        if (action == HH_Ready) seat_late_member(u);
        return;
    }
    switch (action) {
    case HH_Select:
        if (m->ready || value == 0 || value >= HH_KEEPER)
            return;
        for (NetUserId other = 1; other < MAX_NET_USERS; ++other)
            if (MEMBERS[other].leader == m->leader && MEMBERS[other].role == value)
                return;
        m->role = value;
        break;
    case HH_Clear:
        if (!m->ready)
            m->role = 0;
        break;
    case HH_Ready:
    case HH_Unready:
        m->ready = (action == HH_Ready && m->role != 0);
        break;
    case HH_Start:
        if (hh_can_start(u))
            start(u);
        break;
    }
}

void hh_turn(void)
{
    if (!netstate_is_server())
        return;
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u) {
        const struct HellhoundMember *m = &MEMBERS[u];
        if (!m->leader)
            continue;
        if (m->denied_role && (int32_t)(m->denied_until - game.play_gameturn) <= 0)
            MEMBERS[u].denied_role = HH_Any;
        if (m->alert.kind && (int32_t)(m->alert.until - game.play_gameturn) <= 0)
            MEMBERS[u].alert = (struct HhSignal){0};
        if (m->carrier) {
            /* Death, a scripted removal or a cancelled transition can bypass
               both normal releases. Do not attach a future creature by index. */
            const struct UserState *state = get_user_state(u);
            const struct Thing *t = thing_get(state->controlled_thing_idx);
            if (!valid_user(m->carrier) || MEMBERS[m->carrier].session != m->session ||
                !thing_exists(t) || state->controlled_thing_creatrn != t->creation_turn ||
                !thing_is_picked_up(t) || !(t->alloc_flags & TAlF_IsControlled))
                MEMBERS[u].carrier = 0;
        }
        if (!user_present(u))
            hh_disconnect(u);
        else if (((m->state == HH_Invited || m->late) && (int32_t)(game.play_gameturn - m->expires) >= 0) ||
            (get_user_player(u)->victory_state != VicS_Undecided &&
             !(m->state == HH_Playing && get_user_player(u)->victory_state == VicS_LostLevel)))
            hh_leave(u);
    }
    for (NetUserId u = 1; u < MAX_NET_USERS; ++u)
        if (MEMBERS[u].state == HH_Playing && MEMBERS[u].leader == u && MEMBERS[u].request)
            resolve_request(u);
}
