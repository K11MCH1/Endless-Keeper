/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_social.c
 *     Endless worlds: the Social list's state and rules - players, the computer keepers each met, friends, requests.
 * @par Purpose:
 *     The user, 2026-12-01: "It is time to introduce the Social panel": a list of the enemy keepers met and the players
 *     of an online world (every player who has ever entered it, offline too), each with a portrait, name, level, its
 *     creatures, rooms, spells and traps, time played and when last online; right-click a player for Send Message,
 *     Friend Request (friends are allied both ways), Profile; Remove Friend "only possible once each Player's
 *     creatures are off each others claimed land"; Accept Friend Requests off by default; a request comes as a notice
 *     ("You have received a Friend Request.", their invitation icon) whose eye opens the Social screen.
 *
 *     Everything the list shows lives in struct Game (game.world_social), so a thin client has it with the rest of the
 *     game. The server (or the one machine) reads the seats' numbers once a second (a computer keeper's are also kept
 *     after it gives its seat up: it sleeps, or its ground leaves the window), notes the computer keepers each human
 *     player has met (its Heart or one of its creatures in that player's revealed ground) and answers the social
 *     packets. Players are told apart by seat: a freed seat's record goes (world_social_seat_freed).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "world_social.h"
#include "world_deathmatch.h"
#include "world_trade.h"
#include "world_social_icons.h"
#include "bflib_basics.h"
#include "game_legacy.h"
#include "player_data.h"
#include "player_utils.h"
#include "dungeon_data.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_doors.h"
#include "creature_control.h"
#include "room_data.h"
#include "config_terrain.h"
#include "config_magic.h"
#include "config_creature.h"
#include "config.h"
#include "map_data.h"
#include "slab_data.h"
#include "map_events.h"
#include "bflib_guibtns.h"
#include "kjm_input.h"
#include "frontend.h"
#include "bflib_datetm.h"
#include "gui_frontmenu.h"
#include "gui_frontbtns.h"
#include "local_camera.h"
#include "world_side_panel.h"
#include "custom_sprites.h"
#include "net_state.h"
#include "net_game.h"
#include "net_main.h"
#include "bflib_enet.h"
#include "world_stream.h"
#include "world_pages.h"
#include "world_undead.h"
#include "replay_rewind.h"
#include "world_progress.h"
#include "world_social_screen.h"
#include "gui_topmsg.h"
#include "server_admin.h"
#include "world_ping.h"
#include "post_inc.h"

#define WS (game.world_social)
#define WS_SAVE_VERSION 1
/* a notice's event: an Information event whose target says so (the kind in bits 8-15, the other player below) */
#define WS_EVENT_MASK 0xFFFF0000
#define WS_EVENT_BASE 0x534F0000
#define WS_UNFRIEND_MARK "\x01SU"
enum { WsN_Request = 1, WsN_Accepted = 2 };

static int ws_icon; /* the notice's first icon (0: none) */

/******************************************************************************/
static struct WorldSocialSeat *ws_seat(PlayerNumber p)
{
    return ((p >= 0) && (p < PLAYERS_MAX)) ? &WS.seats[p] : NULL;
}

const struct WorldSocial *world_social_state(void)
{
    return &WS;
}

TbBool world_social_friends(PlayerNumber a, PlayerNumber b)
{
    const struct WorldSocialSeat *s = ws_seat(a);
    return (s != NULL) && (a != b) && (b >= 0) && (b < PLAYERS_MAX) && pmask_has(s->friends, b);
}

/** Does any creature (Imps too) of `who` stand on ground claimed by `on`? */
static TbBool ws_creature_on_ground_of(PlayerNumber who, PlayerNumber on)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(who);
    if (dungeon_invalid(dungeon))
        return false;
    const short lists[2] = {dungeon->creatr_list_start, dungeon->digger_list_start};
    for (int l = 0; l < 2; l++)
    {
        long i = lists[l];
        for (int guard = 0; (i > 0) && (guard < THINGS_COUNT); guard++)
        {
            const struct Thing *thing = thing_get(i);
            if (!thing_exists(thing))
                break;
            const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            i = cctrl->players_next_creature_idx;
            if (slabmap_owner(get_slabmap_thing_is_on(thing)) == on)
                return true;
        }
    }
    return false;
}

TbBool world_social_apart(PlayerNumber a, PlayerNumber b)
{
    return !ws_creature_on_ground_of(a, b) && !ws_creature_on_ground_of(b, a);
}

/******************************************************************************/
/* The numbers */

static uint16_t ws_clamp16(long v)
{
    return (uint16_t)max(0L, min(v, 65535L));
}

static void ws_count(PlayerNumber p, uint16_t *creatures, uint16_t *rooms, uint16_t *spells, uint16_t *traps)
{
    *creatures = *rooms = *spells = *traps = 0;
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return;
    *creatures = ws_clamp16(dungeon->num_active_creatrs);
    long n = 0;
    for (int kind = 0; (kind < game.conf.slab_conf.room_types_count) && (kind < TERRAIN_ITEMS_MAX); kind++)
    {
        long i = dungeon->room_list_start[kind];
        for (int guard = 0; (i > 0) && (guard < ROOMS_COUNT); guard++)
        {
            const struct Room *room = room_get(i);
            if (room_is_invalid(room))
                break;
            n++;
            i = room->next_of_owner;
        }
    }
    *rooms = ws_clamp16(n);
    n = 0;
    for (PowerKind pw = 1; pw < game.conf.magic_conf.power_types_count; pw++)
        if (is_power_available(p, pw))
            n++;
    *spells = ws_clamp16(n);
    n = 0;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Trap);
    long i = (slist != NULL) ? slist->index : 0;
    for (int guard = 0; (i > 0) && (guard < THINGS_COUNT); guard++)
    {
        const struct Thing *thing = thing_get(i);
        if (!thing_exists(thing))
            break;
        i = thing->next_of_class;
        if (thing->owner == p)
            n++;
    }
    *traps = ws_clamp16(n);
}

/** A computer keeper's world index + 1 from the seat it holds (0: not a world keeper's seat). */
static int32_t ws_keeper_of_seat(PlayerNumber p)
{
    const int32_t id = world_player_identity(p);
    return (id >= 1000) ? id - 1000 + 1 : 0;
}

/* Per viewer, remember an ordinal for each permanent identity, independent of
 * friendships, current dungeon colour and temporary computer seats. Zero means
 * unseen. The thin-client stream includes rewindable statics. */
#define TEAM_COUNT (PLAYERS_MAX + WORLD_MAX_KEEPERS)
kfx_rewindable static uint16_t team_order[PLAYERS_MAX][TEAM_COUNT];

static int team_column(int32_t identity)
{
    if (identity >= 1000 && identity < 1000 + WORLD_MAX_KEEPERS)
        return PLAYERS_MAX + identity - 1000;
    return identity >= 0 && identity < PLAYERS_MAX ? identity : -1;
}

int world_social_team_index(PlayerNumber viewer, int32_t identity)
{
    const int col = team_column(identity);
    if (viewer < 0 || viewer >= PLAYERS_MAX || col < 0)
        return -1;
    return (int)team_order[viewer][col] - 1;
}

static void ws_assign_team(PlayerNumber viewer, int32_t identity)
{
    const int col = team_column(identity);
    if (viewer == identity || col < 0 || team_order[viewer][col])
        return;
    /* Reuse a permanently deleted seat's gap without renumbering survivors. */
    TbBool used[TEAM_COUNT + 1] = {0};
    for (int i = 0; i < TEAM_COUNT; ++i)
        used[team_order[viewer][i]] = true;
    for (int i = 1; i <= TEAM_COUNT; ++i)
        if (!used[i])
        {
            team_order[viewer][col] = i;
            return;
        }
}

/* A keeper's ground can be seen before its Heart or creatures. Collect all
 * viewers in one walk, only while a computer keeper still needs a colour.
 * This does not expose the keeper's statistics in Social. */
static void ws_ground_viewers(const PlayerNumber *keepers, int nk, PlayerBitFlags *seen)
{
    PlayerBitFlags pending = pmask_none();
    for (int j = 0; j < nk; ++j)
    {
        const PlayerNumber p = keepers[j];
        if (undead_keeper(p)) continue;
        const int32_t id = world_player_identity(p);
        for (PlayerNumber h = 0; h < PLAYERS_COUNT; ++h)
            if (WS.seats[h].kind == WSoK_Human && WS.seats[h].online && world_social_team_index(h,id) < 0)
            {
                pmask_add(&pending,p);
                break;
            }
    }
    if (!pmask_any(pending)) return;
    if (world_paged)
    {
        for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
            for (int i = 0; i < WP_CHUNK_SLAB_CELLS; i++)
            {
                const PlayerNumber p = slabmap_owner(&pg->slab[i]);
                if (!pmask_has(pending,p)) continue;
                const int x = i % WP_CHUNK_SLABS, y = i / WP_CHUNK_SLABS;
                const int centre = (y * STL_PER_SLB + 1) * WP_CHUNK_STL + x * STL_PER_SLB + 1;
                seen[p] = pmask_or(seen[p],wp_visibility(pg,centre));
            }
    }
    else
    {
        for (MapSlabCoord y = 0; y < game.map_tiles_y; ++y)
            for (MapSlabCoord x = 0; x < game.map_tiles_x; ++x)
            {
                const PlayerNumber p = slabmap_owner(get_slabmap_block(x,y));
                if (pmask_has(pending,p))
                    seen[p] = pmask_or(seen[p],map_visibility(get_map_block_at(slab_subtile_center(x),slab_subtile_center(y))));
            }
    }
}

static struct WorldSocialKeeper *ws_keeper_entry(int32_t keeper, TbBool make)
{
    int free_at = -1, oldest = -1;
    for (int i = 0; i < WORLD_SOCIAL_KEEPERS; i++)
    {
        struct WorldSocialKeeper *k = &WS.keepers[i];
        if (k->keeper == keeper)
            return k;
        if ((k->keeper == 0) && (free_at < 0))
            free_at = i;
        if ((k->keeper != 0) && (k->seat < 0) && ((oldest < 0) || (k->touched < WS.keepers[oldest].touched)))
            oldest = i;
    }
    if (!make)
        return NULL;
    const int at = (free_at >= 0) ? free_at : oldest;
    if (at < 0)
        return NULL;
    struct WorldSocialKeeper *k = &WS.keepers[at];
    memset(k, 0, sizeof(*k));
    k->keeper = keeper;
    k->seat = -1;
    /* a portrait of its own, at random (from its index: the same keeper always shows the same face) */
    static const char *const faces[] = {"SORCEROR", "DARK_MISTRESS", "VAMPIRE", "BILE_DEMON", "DRAGON", "DEMONSPAWN",
        "HORNY", "TROLL", "ORC", "SKELETON", "GHOST", "SPIDER", "HELL_HOUND", "TENTACLE", "BUG", "FLY"};
    uint32_t h = (uint32_t)keeper * 0x9E3779B1u + 0x632BE5ABu;
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    for (int tries = 0; tries < 16; tries++)
    {
        const long model = get_id(creature_desc, faces[((h >> 8) + (uint32_t)tries) % (sizeof(faces) / sizeof(faces[0]))]);
        if (model > 0)
        {
            k->portrait = (uint16_t)model;
            break;
        }
    }
    return k;
}

void world_social_keeper_name(int32_t keeper, char *out, size_t len)
{
    static const char *const first[] = {"Mor", "Gor", "Vel", "Zar", "Kra", "Mal", "Thra", "Dra", "Sly", "Vor", "Bel", "Nar",
        "Grim", "Ash", "Rav", "Skar", "Ul", "Xa", "Ner", "Bal", "Hex", "Ost", "Cru", "Fen"};
    static const char *const last[] = {"thax", "gul", "moth", "rax", "dor", "vok", "zul", "grim", "mar", "thos", "rek",
        "vane", "drel", "kesh", "gor", "nath", "rok", "sar", "mire", "bane", "goth", "lix", "dun", "vex"};
    uint32_t h = (uint32_t)keeper * 0x9E3779B1u + 0x7F4A7C15u;
    h ^= h >> 13;
    h *= 0x85EBCA6Bu;
    h ^= h >> 16;
    snprintf(out, len, "%s%s", first[h % (sizeof(first) / sizeof(first[0]))], last[(h >> 8) % (sizeof(last) / sizeof(last[0]))]);
}

/******************************************************************************/
/* Meetings: a computer keeper's Heart or one of its creatures in a player's revealed ground */

static TbBool ws_met(PlayerNumber h, PlayerNumber k)
{
    const struct Thing *heart = find_players_dungeon_heart(k);
    if (thing_exists(heart) && thing_revealed(heart, h))
        return true;
    const struct Dungeon *dungeon = get_players_num_dungeon(k);
    if (dungeon_invalid(dungeon))
        return false;
    const short lists[2] = {dungeon->creatr_list_start, dungeon->digger_list_start};
    for (int l = 0; l < 2; l++)
    {
        long i = lists[l];
        for (int guard = 0; (i > 0) && (guard < 400); guard++)
        {
            const struct Thing *thing = thing_get(i);
            if (!thing_exists(thing))
                break;
            i = creature_control_get_from_thing(thing)->players_next_creature_idx;
            if (thing_revealed(thing, h))
                return true;
        }
    }
    return false;
}

/** Test switch KFX_WORLD_SOCIALMET=1: every computer keeper holding a seat counts as met. */
static TbBool ws_test_met(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_WORLD_SOCIALMET") != NULL) ? 1 : 0;
    return (on == 1);
}

static void ws_note_meeting(PlayerNumber h, int32_t keeper)
{
    struct WorldSocialSeat *s = ws_seat(h);
    int oldest = 0;
    for (int i = 0; i < WORLD_SOCIAL_SEEN; i++)
    {
        if (s->seen[i].keeper == keeper)
            return;
        if (s->seen[i].keeper == 0)
        {
            oldest = i;
            break;
        }
        if (s->seen[i].turn < s->seen[oldest].turn)
            oldest = i;
    }
    s->seen[oldest].keeper = keeper;
    s->seen[oldest].turn = (uint32_t)max(game.play_gameturn, (GameTurn)1);
    char name[32];
    world_social_keeper_name(keeper, name, sizeof(name));
    SYNCLOG("World social: player %d met the computer keeper %s (world keeper %d)", (int)h, name, (int)keeper - 1);
}

/******************************************************************************/
/* Once a second: who is here, online, their numbers, meetings */

static TbBool ws_online(PlayerNumber p, const struct PlayerInfo *player)
{
    if (player_is_placeholder(player))
        return false;
    if (network_is_active())
    {
        const NetUserId u = hh_home_user(p);
        return (u >= 0) && (u < MAX_NET_USERS) && !(netstate_dedicated() && (u == SERVER_ID));
    }
    return (p == my_player_number);
}

/* (2026-12-12, "In the Social panel, add a "Ping" in 'ms' to the right of the 'Last Online' column"): the world's
   server measures each player's connection (ENet's round trip) and the Social list carries it to everyone */
static uint8_t ws_ping(const struct PlayerInfo *player)
{
    if (!network_is_active())
        return 0;
    const NetUserId u = hh_home_user(player->id_number);
    int rtt = -1, loss = 0;
    if (u == SERVER_ID)
        rtt = 0; /* (the hosting machine's own keeper) */
    else if ((u <= SERVER_ID) || (u >= MAX_NET_USERS) || (enet_user_link(u, &rtt, &loss) != 0))
        rtt = -1;
    if (rtt < 0)
        return 0;
    if (rtt <= 200)
        return (uint8_t)(rtt + 1);
    return (uint8_t)min(255, 201 + (rtt - 200 + 19) / 20);
}

int world_social_ping_ms(const struct WorldSocialSeat *s)
{
    if ((s == NULL) || (s->ping == 0))
        return -1;
    if (s->ping <= 201)
        return (int)s->ping - 1;
    return 200 + ((int)s->ping - 201) * 20;
}

void world_social_turn(void)
{
    if (!world_endless_active() || netstate_is_client() || ((game.play_gameturn % 20) != 7)) /* mp: server */
        return;
    WS.now = (uint32_t)time(NULL);
    PlayerNumber keepers[PLAYERS_MAX];
    int nk = 0;
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
        struct WorldSocialSeat *s = &WS.seats[p];
        const struct PlayerInfo *player = get_player(p);
        const TbBool here = player_exists(player) && !world_seat_deleted(p);
        uint8_t kind = WSoK_None;
        if (here && world_player_is_human(p))
            kind = WSoK_Human;
        else if (here && world_player_is_keeper(p) && (ws_keeper_of_seat(p) > 0))
            kind = WSoK_Keeper;
        s->kind = kind;
        s->online = 0;
        s->ping = 0;
        if (kind == WSoK_None)
        {
            WS.heart_x[p] = 0;
            WS.heart_y[p] = 0;
            continue;
        }
        ws_count(p, &s->creatures, &s->rooms, &s->spells, &s->traps);
        if (kind == WSoK_Human)
        {
            const struct Thing *heartng = get_player_soul_container(p);
            if (thing_exists(heartng))
            {
                WS.heart_x[p] = (int32_t)heartng->mappos.x.val;
                WS.heart_y[p] = (int32_t)heartng->mappos.y.val;
            } else
            {
                WS.heart_x[p] = 0;
                WS.heart_y[p] = 0;
            }
            if (s->joined == 0)
            {
                s->joined = ++WS.next_join;
                SYNCLOG("World social: player %d (%s) is in the Social list (number %lu)", (int)p, player->player_name,
                    (unsigned long)s->joined);
            }
            s->online = ws_online(p, player) ? 1 : 0;
            s->ping = s->online ? ws_ping(player) : 0;
            if (s->online)
                s->last_online = WS.now;
            continue;
        }
        struct WorldSocialKeeper *k = ws_keeper_entry(ws_keeper_of_seat(p), true);
        if (k != NULL)
        {
            k->seat = (int16_t)p;
            k->undead = undead_keeper(p);
            k->level = (uint16_t)world_player_level(p);
            k->creatures = s->creatures;
            k->rooms = s->rooms;
            k->spells = s->spells;
            k->traps = s->traps;
            k->touched = (uint32_t)game.play_gameturn;
        }
        keepers[nk++] = p;
    }
    /* a computer keeper that has given its seat up keeps its last numbers */
    for (int i = 0; i < WORLD_SOCIAL_KEEPERS; i++)
    {
        struct WorldSocialKeeper *k = &WS.keepers[i];
        if ((k->keeper != 0) && (k->seat >= 0) &&
            ((k->seat >= PLAYERS_MAX) || (WS.seats[k->seat].kind != WSoK_Keeper) || (ws_keeper_of_seat(k->seat) != k->keeper)))
            k->seat = -1;
    }
    PlayerBitFlags ground[PLAYERS_MAX] = {0};
    ws_ground_viewers(keepers,nk,ground);
    for (PlayerNumber h = 0; (h < PLAYERS_COUNT) && (h < PLAYERS_MAX); h++)
    {
        if (WS.seats[h].kind != WSoK_Human)
            continue;
        /* Humans are visible in Social from the start. A sleeping computer
         * keeps its slot in the cycle even when its temporary seat is reused. */
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
            if (WS.seats[p].kind == WSoK_Human)
                ws_assign_team(h,p);
        for (int j = 0; j < nk; j++)
        {
            const int32_t keeper = ws_keeper_of_seat(keepers[j]);
            TbBool known = false;
            for (int i = 0; (i < WORLD_SOCIAL_SEEN) && !known; i++)
                known = (WS.seats[h].seen[i].keeper == keeper);
            if (!known && (ws_met(h, keepers[j]) || ws_test_met()))
            {
                ws_note_meeting(h, keeper);
                known = true;
            }
            if ((known || pmask_has(ground[keepers[j]],h)) && !undead_keeper(keepers[j]))
                ws_assign_team(h,1000 + keeper - 1);
        }
    }
}

/******************************************************************************/
/* Friends */

static void ws_notice(PlayerNumber to, int kind, PlayerNumber from)
{
    struct Event *event = event_create_event(0, 0, EvKind_Information, to, (int32_t)(WS_EVENT_BASE + kind * 256 + from));
    if (!event_is_invalid(event) && (ws_icon > 0))
        event->icon_idx = (short)ws_icon;
}

static void ws_tell_unfriend_blocked_here(void)
{
    show_onscreen_msg(4 * turns_per_second, "%s",
        world_text("You can only unfriend when all creatures are off each other's claimed land."));
}

static void ws_tell_unfriend_blocked(PlayerNumber p)
{
    if ((p == my_player_number) && !netstate_dedicated())
    {
        ws_tell_unfriend_blocked_here();
        return;
    }
    if (netstate_is_server())
    {
        for (NetUserId u = SERVER_ID + 1; u < MAX_NET_USERS; u++)
        {
            if (get_net_user_player_number(u) == p)
                server_admin_notice(u, WS_UNFRIEND_MARK);
        }
    }
}

TbBool world_social_net_notice(const char *text)
{
    if ((text == NULL) || (strncmp(text, WS_UNFRIEND_MARK, sizeof(WS_UNFRIEND_MARK) - 1) != 0))
        return false;
    ws_tell_unfriend_blocked_here();
    return true;
}

static void ws_befriend(PlayerNumber a, PlayerNumber b)
{
    if (dm_match_active())
        return;
    if ((a < 0) || (b < 0) || (a >= PLAYERS_MAX) || (b >= PLAYERS_MAX))
        return;
    pmask_add(&WS.seats[a].friends, b);
    pmask_add(&WS.seats[b].friends, a);
    pmask_del(&WS.seats[a].requests, b);
    pmask_del(&WS.seats[b].requests, a);
    set_ally_with_player(a, b, true);
    set_ally_with_player(b, a, true);
    update_navigation_around_all_doors(); /* (an ally's doors let the other's creatures through) */
    SYNCLOG("World social: players %d (%s) and %d (%s) are friends now, allied both ways", (int)a, get_player(a)->player_name,
        (int)b, get_player(b)->player_name);
}

static void ws_unfriend(PlayerNumber a, PlayerNumber b)
{
    if ((a < 0) || (b < 0) || (a >= PLAYERS_MAX) || (b >= PLAYERS_MAX))
        return;
    if (WS.invite[a] == b+1) WS.invite[a] = WS.placement[a].host = 0;
    if (WS.invite[b] == a+1) WS.invite[b] = WS.placement[b].host = 0;
    pmask_del(&WS.seats[a].friends, b);
    pmask_del(&WS.seats[b].friends, a);
    if (!world_coop_allies(a, b)) /* (a party's alliance is the party's, until a dungeon reset) */
    {
        set_ally_with_player(a, b, false);
        set_ally_with_player(b, a, false);
        update_navigation_around_all_doors();
    }
    SYNCLOG("World social: players %d (%s) and %d (%s) are friends no more", (int)a, get_player(a)->player_name, (int)b,
        get_player(b)->player_name);
}

void world_social_packet(PlayerNumber p, int what, long target)
{
    if (!world_endless_active() || netstate_is_client()) /* mp: server */
        return;
    struct WorldSocialSeat *s = ws_seat(p);
    if ((s == NULL) || (p >= PLAYERS_COUNT) || (s->kind != WSoK_Human))
        return;
    if (what == WSoA_AcceptToggle)
    {
        s->accept = (target != 0) ? 1 : 0;
        SYNCLOG("World social: player %d %s Friend Requests", (int)p, s->accept ? "accepts" : "does not accept");
        return;
    }
    if (target < 0 || target >= PLAYERS_COUNT || target >= PLAYERS_MAX)
        return;
    const PlayerNumber q = (PlayerNumber)target;
    struct WorldSocialSeat *o = ws_seat(q);
    if ((o == NULL) || (q == p) || (q >= PLAYERS_COUNT) || (o->kind != WSoK_Human))
        return;
    switch (what)
    {
    case WSoA_Invite:
    case WSoA_Withdraw:
    case WSoA_Decline:
    case WSoA_Relocate:
        world_residence_request(p, q, what);
        return;
    case WSoA_Request:
        if (pmask_has(s->friends, q))
            return;
        if (pmask_has(s->requests, q))
        {
            /* (they asked first: asking back is a yes) */
            ws_befriend(p, q);
            ws_notice(q, WsN_Accepted, p);
            return;
        }
        if (!o->accept)
        {
            SYNCLOG("World social: player %d's Friend Request to player %d refused: that player does not accept them", (int)p, (int)q);
            return;
        }
        if (pmask_has(o->requests, p))
            return;
        pmask_add(&o->requests, p);
        ws_notice(q, WsN_Request, p);
        SYNCLOG("World social: player %d (%s) sent player %d (%s) a Friend Request", (int)p, get_player(p)->player_name, (int)q,
            get_player(q)->player_name);
        return;
    case WSoA_Accept:
        if (!pmask_has(s->requests, q))
            return;
        ws_befriend(p, q);
        ws_notice(q, WsN_Accepted, p);
        return;
    case WSoA_Refuse:
        if (pmask_has(s->requests, q))
        {
            pmask_del(&s->requests, q);
            SYNCLOG("World social: player %d refused player %d's Friend Request", (int)p, (int)q);
        }
        return;
    case WSoA_Remove:
        if (!pmask_has(s->friends, q))
            return;
        if (!world_social_apart(p, q))
        {
            SYNCLOG("World social: players %d and %d stay friends: a creature of one is on the other's claimed ground", (int)p, (int)q);
            ws_tell_unfriend_blocked(p);
            return;
        }
        ws_unfriend(p, q);
        return;
    default:
        return;
    }
}

void world_social_seat_freed(PlayerNumber p)
{
    world_trade_seat_freed(p);
    struct WorldSocialSeat *s = ws_seat(p);
    if (s == NULL)
        return;
    memset(s, 0, sizeof(*s));
    memset(team_order[p], 0, sizeof(team_order[p]));
    for (PlayerNumber q = 0; q < PLAYERS_MAX; q++)
    {
        team_order[q][p] = 0;
        pmask_del(&WS.seats[q].friends, p);
        pmask_del(&WS.seats[q].requests, p);
    }
}

/******************************************************************************/
/* The notices */

TbBool world_social_is_event(const struct Event *event)
{
    return (event != NULL) && (event->kind == EvKind_Information) && world_endless_active() &&
        (((uint32_t)event->target & WS_EVENT_MASK) == WS_EVENT_BASE);
}

TbBool world_social_event_text(const struct Event *event, char *out, size_t len)
{
    if (!world_social_is_event(event))
        return false;
    const int kind = (int)(((uint32_t)event->target >> 8) & 0xFF);
    const PlayerNumber from = (PlayerNumber)((uint32_t)event->target & 0xFF);
    const struct PlayerInfo *player = get_player(from);
    const char *name = ((player != NULL) && (player->player_name[0] != 0)) ? player->player_name : world_text("A player");
    if (kind == WsN_Accepted)
        snprintf(out, len, world_text("%s accepted your Friend Request."), name);
    else
        snprintf(out, len, "%s", world_text("You have received a Friend Request."));
    return true;
}

TbBool world_social_event_eye(const struct Event *event)
{
    if (!world_social_is_event(event))
        return false;
    world_social_screen_show();
    return true;
}

void world_social_register_icons(void)
{
    const unsigned char *pngs[3] = {wsi_plain, wsi_lit, wsi_blink};
    const unsigned int lens[3] = {wsi_plain_len, wsi_lit_len, wsi_blink_len};
    ws_icon = custom_sprites_add_builtin_icon("ENDLESS_FRIEND_REQUEST", pngs, lens, 3);
}

/******************************************************************************/
/* Saves (SOC1) */

/******************************************************************************/
void world_social_reset(void)
{
    memset(&WS, 0, sizeof(WS));
    memset(team_order, 0, sizeof(team_order));
    world_trade_reset();
    world_ping_reset();
}

size_t world_social_save_size(void)
{
    return 5 + offsetof(struct WorldSocial, invite) + 4 + sizeof(team_order);
}

void world_social_save(uint8_t *buf)
{
    /* Social invites and placement grants are live only. SLP1 stores dormancy. */
    const uint32_t n = (uint32_t)offsetof(struct WorldSocial, invite);
    buf[0] = WS_SAVE_VERSION;
    memcpy(buf + 1, &n, 4);
    memcpy(buf + 5, &WS, n);
    /* The optional tail leaves the original SOC1 record readable by older builds. */
    memcpy(buf + 5 + n, "COL1", 4);
    memcpy(buf + 9 + n, team_order, sizeof(team_order));
}

TbBool world_social_load(const uint8_t *buf, size_t len)
{
    world_social_reset();
    uint32_t n = 0;
    if (len >= 5)
        memcpy(&n, buf + 1, 4);
    const size_t prev_size = offsetof(struct WorldSocial, heart_x);
    if ((len < 5) || (buf[0] != WS_SAVE_VERSION) || ((n != sizeof(struct WorldSocial)) && (n != offsetof(struct WorldSocial, invite)) && (n != prev_size)) || (len < 5 + (size_t)n))
        return false;
    if (len > 5 + (size_t)n)
    {
        if (len != 9 + (size_t)n + sizeof(team_order) || memcmp(buf + 5 + n,"COL1",4) != 0)
            return false;
        memcpy(team_order, buf + 9 + n, sizeof(team_order));
        for (int v = 0; v < PLAYERS_MAX; ++v)
            for (int i = 0; i < TEAM_COUNT; ++i)
                if (team_order[v][i] > TEAM_COUNT)
                {
                    memset(team_order, 0, sizeof(team_order));
                    return false;
                }
    }
    memcpy(&WS, buf + 5, (size_t)n);
    memset(WS.placement, 0, sizeof(WS.placement));
    memset(WS.invite, 0, sizeof(WS.invite));
    memset(WS.dormant, 0, sizeof(WS.dormant));
    return true;
}
