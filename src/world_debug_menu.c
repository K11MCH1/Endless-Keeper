/******************************************************************************/
// Endless Keeper - the debug menu (with cheats on)
/******************************************************************************/
/** @file world_debug_menu.c
 *     The debug menu (the user, 2026-11-30: "a Debug version on PC and phone with a debug menu only for me"; since
 *     2026-12-17 in every build: "we will start shipping the Debug menu as well. Expose it along with the Cheats
 *     enabled"). It is there only while this machine's keeper may cheat (user_cheats_allowed: single player started
 *     with the launcher's Enable Cheats, -alex; an online world whose server allows cheats): without cheats there is
 *     no button, F11 does nothing, and the machine that runs the game refuses its packet (net_anticheat.c reports a
 *     changed game that sends it). F11, or the DEBUG button at the top of the screen (the phone has no F11), opens a
 *     window in the Molten look:
 *     - World Boss: start now - the countdown's end set to this moment, so the fight opens to join at the next turn;
 *     - Gold: an amount (typed, or - and +) given to the keeper;
 *     - Fog: off shows the whole map to this machine (only what this machine sees: nothing is revealed in the game,
 *       so turning it on again brings the fog back as it was; ground not loaded stays unloaded);
 *     - Spawn: any creature or hero, its level and its team; Place makes it a placer like a room's - the creature
 *       stands on the pointer, the mouse wheel goes through the creatures, the left button sets one down where the
 *       pointer is (again and again), the right button stops.
 *     Gold, the boss and the creatures are packets (PckA_WorldDebug), so the machine that runs the game does them.
 *     In a lockstep game (stock levels online) the fog stays: one machine that saw through it would part ways with
 *     the others. Test switch KFX_DEBUGMENU_TEST=1, with -alex (docs/test-settings.md).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/RendererManager.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_debug_menu.h"
#include "ui_edit.h"
#include "world_attract.h"

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_keybrd.h"
#include "bflib_mouse.h"
#include "bflib_planar.h"
#include "bflib_video.h"
#include "kjm_input.h"
#include "config.h"
#include "config_creature.h"
#include "config_strings.h"
#include "creature_control.h"
#include "creature_graphics.h"
#include "dungeon_data.h"
#include "engine_render.h"
#include "frontend.h"
#include "game_legacy.h"
#include "gui_msgs.h"
#include "map_data.h"
#include "net_game.h"
#include "net_state.h"
#include "observer.h"
#include "packets.h"
#include "player_data.h"
#include "player_instances.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "thing_stats.h"
#include "ui_molten.h"
#include "ui_paint.h"
#include "world_boss.h"
#include "world_colours.h"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "builtin_server.h"
#include "config_keeperfx.h"
#include "local_camera.h"
#include "keeperfx.hpp"
#include "frontmenu_ingame_map.h"
#include "gui_frontmenu.h"
#include "scrcapt.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

TbBool world_debug_fog_off = false;

/** The minimap's colours worked out again for the whole loaded map: its codes are kept per subtile and were made with
 *  the fog as it was (the user, 2026-12-01: "The minimap is still bugged, it doesn't update with what is visible for
 *  the camera" - ground shown by Fog: off stayed black on it). */
static void wdb_fog_redraw(void)
{
    panel_map_update(0, 0, game.map_subtiles_x + 1, game.map_subtiles_y + 1);
}

enum WdbWhat { WDbg_BossNow = 1, WDbg_Gold = 2, WDbg_Spawn = 3, WDbg_Fog = 4 };

/* The players whose machines turned the fog off (the machine that runs the game: a server streams them their area
   without the fog filter, net_state.c, else the raiders and every other thing on unrevealed ground were never sent and
   stayed invisible to a joined debug build - the user, 2026-12-06) */
static TbBool wdb_sees_all[PLAYERS_MAX];

/* F9 is a viewing aid for the owner of a private, offline DM only.
 * The built-in host still checks who requested the unfiltered view. */
static TbBool dm_fog_override;
static TbBool wdb_fog_told;

static TbBool dm_fog_owner(NetUserId user)
{
    return dm_match_active() && builtin_server_child() && !builtin_server_online() &&
        builtin_server_owner_user() >= 0 && user == builtin_server_owner_user();
}

static TbBool dm_fog_local(void)
{
    return dm_match_active() && (!network_is_active() ||
        (builtin_server_playing() && builtin_server_online_state() == 0));
}

void dm_debug_fog_reset(void)
{
    if (dm_fog_override)
    {
        world_debug_fog_off = false;
        wdb_fog_told = false;
        dm_fog_override = false;
    }
    if (dm_match_active())
        wdb_sees_all[PLAYER0] = false;
}

TbBool world_debug_player_sees_all(PlayerNumber plyr_idx)
{
    if (plyr_idx < 0 || plyr_idx >= PLAYERS_MAX || !wdb_sees_all[plyr_idx])
        return false;
    const NetUserId user = get_player_primary_user(get_player(plyr_idx));
    return user_cheats_allowed(user) || (plyr_idx == PLAYER0 && dm_fog_owner(user));
}

/* the window's controls */
enum WdbCtl {
    WC_None = 0, WC_Tab, WC_Close, WC_Boss, WC_GoldMinus, WC_GoldField, WC_GoldPlus, WC_GoldGive, WC_Fog,
    WC_KindPrev, WC_KindNext, WC_LevelMinus, WC_LevelField, WC_LevelPlus, WC_Team, WC_TeamPrev, WC_TeamNext, WC_Place,
    WC_Kind, WC_List, /* the creature's dropdown and its open list (2026-12-05; the arrows before are no longer laid out) */
    WC_Count
};

#define WDB_TEAMS_MAX 64

static TbBool wdb_open = false;
static TbBool wdb_placing = false;
/* the creature's dropdown (the user, 2026-12-05: "The creature selection for place creature should be a dropdown list") */
static TbBool wdb_list_open = false;
static int wdb_list_top = 0;             /* the first kind the open list shows */
#define WDB_LIST_ROWS 8
#define WDB_LIST_ROW 30.0f
/* its scroll bar (the user, 2026-12-08: "The scroll bar in the Debug panel cannot be clicked or dragged"): the list's
   right part kept for it, the track inside that */
#define WDB_BAR_LANE 20.0f
#define WDB_BAR_W 10.0f
static TbBool wdb_bar_drag = false;      /* its thumb held */
static int wdb_bar_grab_y, wdb_bar_grab_top;
static TbBool wdb_ground_loaded(MapSubtlCoord x, MapSubtlCoord y);
static int wdb_focus = WC_None;          /* the field being typed in */
static char wdb_typed[16] = "";
static long wdb_gold = 10000;
static int wdb_level = 10;               /* 1 .. CREATURE_MAX_LEVEL_LIMIT */
static int wdb_kind_at = 0;              /* index in wdb_kinds */
static int wdb_team_at = 0;              /* index in wdb_teams */
static ThingModel wdb_kinds[CREATURE_TYPES_MAX];
static int wdb_nkinds = 0;
static PlayerNumber wdb_teams[WDB_TEAMS_MAX];
static int wdb_nteams = 0;

/* where things are on the screen (pixels), from the last layout */
static int wdb_rect[WC_Count][4];
static int wdb_win[4];                   /* the window (and its list) */

/* A lockstep game (stock levels online, KFX_NET_LOCKSTEP): every machine plays the whole game from the same map, so
   one that saw through the fog would part ways with the others (a desync). The fog stays there. */
static TbBool wdb_fog_locked(void)
{
    return network_is_active() && !netstate_thin_mode();
}

/* The menu is the cheats' (the user, 2026-12-17: "Expose it along with the Cheats enabled"): only while this machine's
   keeper may cheat. Without cheats it closes, its placer stops and its fog override ends (the server's own check,
   world_debug_player_sees_all, stops the unfiltered stream). */
static TbBool wdb_allowed(void)
{
    const TbBool allowed = user_cheats_allowed(get_local_user());
    if (!allowed)
    {
        wdb_open = false;
        wdb_placing = false;
        wdb_list_open = false;
        wdb_bar_drag = false;
        if (wdb_focus!=WC_None) LbStopTextInput();
        wdb_focus = WC_None;
    }
    if (world_debug_fog_off && (wdb_fog_locked() ||
        (dm_fog_override ? !dm_fog_local() : !allowed)))
    {
        world_debug_fog_off = false;
        wdb_fog_redraw();
    }
    return allowed;
}
static int wdb_tab[4];                   /* the DEBUG button */

static struct UmHost wdb_host;
static struct UmHost wdb_tab_host;

/******************************************************************************/

static void wdb_kinds_make(void)
{
    if (wdb_nkinds > 0)
        return;
    for (ThingModel m = 1; m < game.conf.crtr_conf.model_count; m++)
    {
        const struct CreatureModelConfig *crconf = creature_stats_get(m);
        if ((crconf->model_flags & CMF_IsSpectator) != 0)
            continue;
        if (wdb_nkinds < CREATURE_TYPES_MAX)
            wdb_kinds[wdb_nkinds++] = m;
    }
}

static ThingModel wdb_kind(void)
{
    wdb_kinds_make();
    if (wdb_nkinds <= 0)
        return 0;
    wdb_kind_at = ((wdb_kind_at % wdb_nkinds) + wdb_nkinds) % wdb_nkinds;
    return wdb_kinds[wdb_kind_at];
}

static const char *wdb_kind_name(ThingModel m)
{
    if (m <= 0)
        return "?";
    const struct CreatureModelConfig *crconf = creature_stats_get(m);
    const char *s = get_string(crconf->namestr_idx);
    return ((s != NULL) && (s[0] != '\0')) ? s : "?";
}

/** The rows the open list shows (up to WDB_LIST_ROWS; the wheel scrolls the rest). */
static int wdb_list_rows(void)
{
    wdb_kinds_make();
    return min(wdb_nkinds, WDB_LIST_ROWS);
}

static void wdb_list_clamp(void)
{
    wdb_list_top = max(0, min(wdb_list_top, wdb_nkinds - wdb_list_rows()));
}

/** The teams a creature can be put in (the user, 2026-11-30: "Each existing Keeper color is a Keeper"): the keeper,
 *  then every keeper colour (players 0-3 and 6-8: Red, Blue, Green, Yellow, Purple, Black, Orange) whether a keeper
 *  plays it now or not, the heroes (White), nobody's (Neutral), then an endless world's further keepers (players 10
 *  and up) that are in the game. */
static void wdb_teams_make(void)
{
    const PlayerNumber keep = (wdb_team_at < wdb_nteams) ? wdb_teams[wdb_team_at] : my_player_number;
    static const PlayerNumber colours[] = {PLAYER0, PLAYER1, PLAYER2, PLAYER3, PLAYER4, PLAYER5, PLAYER6, PLAYER_GOOD,
        PLAYER_NEUTRAL};
    wdb_nteams = 0;
    wdb_teams[wdb_nteams++] = my_player_number;
    for (int k = 0; k < (int)(sizeof(colours) / sizeof(colours[0])); k++)
        if ((colours[k] != my_player_number) && (colours[k] < PLAYERS_COUNT))
            wdb_teams[wdb_nteams++] = colours[k];
    for (PlayerNumber p = PLAYER7; (p < PLAYERS_COUNT) && (wdb_nteams < WDB_TEAMS_MAX); p++)
    {
        if (p == my_player_number)
            continue;
        if (is_active_keeper(get_player(p)) || player_has_heart(p))
            wdb_teams[wdb_nteams++] = p;
    }
    wdb_team_at = 0;
    for (int i = 0; i < wdb_nteams; i++)
        if (wdb_teams[i] == keep)
            wdb_team_at = i;
}

static const char *wdb_colour_name(PlayerNumber p)
{
    static const char *names[COLOURS_COUNT] = {"Red", "Blue", "Green", "Yellow", "White", "Neutral", "Purple", "Black",
        "Orange"};
    unsigned char c = world_display_colour(p);
    return (c < COLOURS_COUNT) ? names[c] : "?";
}

static void wdb_team_name(PlayerNumber p, char *out, size_t n)
{
    const char *colour = wdb_colour_name(p);
    if (p == my_player_number)
        snprintf(out, n, "%s (you)", colour);
    else if (p == PLAYER_GOOD)
        snprintf(out, n, "%s (heroes)", colour);
    else if ((p == PLAYER_NEUTRAL) || (p == game.neutral_player_num))
        snprintf(out, n, "Neutral");
    else
    {
        const TbBool playing = is_active_keeper(get_player(p)) || player_has_heart(p);
        if (p >= PLAYER7)
            snprintf(out, n, "%s (keeper %d)", colour, (int)p);
        else
            snprintf(out, n, "%s%s", colour, playing ? " (keeper)" : "");
    }
}

static PlayerNumber wdb_team(void)
{
    if ((wdb_team_at < 0) || (wdb_team_at >= wdb_nteams))
        return my_player_number;
    return wdb_teams[wdb_team_at];
}

static void wdb_send4(unsigned long par1, unsigned long par2, unsigned short par3, unsigned short par4)
{
    struct PlayerInfo *player = get_my_player();
    if (!player_invalid(player))
        set_players_packet_action(player, PckA_WorldDebug, par1, par2, par3, par4);
}

static void wdb_send(unsigned long par1, unsigned long par2)
{
    wdb_send4(par1, par2, 0, 0);
}

void world_debug_menu_test_gold(void)
{
    wdb_send((unsigned long)WDbg_Gold << 28, 5000);
}

static void wdb_spawn_at(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    const ThingModel m = wdb_kind();
    if (m <= 0)
        return;
    /* the place whole (an endless world's subtiles are world coordinates, about 1.5 million: the 16 bits each they had
       sent every creature to another, unloaded place, so nothing appeared - the user, 2026-12-05: "placing a creature
       does not work"); the kind, level and team in par3/par4 (packet_action_has_camera_position: none for this action) */
    const unsigned long par1 = ((unsigned long)WDbg_Spawn << 28) | ((unsigned long)stl_x & 0x0FFFFFFF);
    const unsigned short par3 = (unsigned short)(((unsigned)m & 0xFF) | (((unsigned)(wdb_level - 1) & 0x7F) << 8));
    wdb_send4(par1, (unsigned long)(uint32_t)stl_y, par3, (unsigned short)((unsigned)wdb_team() & 0xFF));
}

/******************************************************************************/
/* the machine that runs the game */

TbBool world_debug_packet_needs_cheats(NetUserId user, unsigned long par1, unsigned long par2)
{
    if (par1 == ((unsigned long)WDbg_Fog << 28) && par2 == 1 && dm_fog_owner(user))
        return false;
    return !(((int)(par1 >> 28) == WDbg_Fog) && (par2 == 0)); /* (the fog back on only takes back what it gave) */
}

void world_debug_menu_packet(NetUserId user, PlayerNumber plyr_idx, unsigned long par1, unsigned long par2,
    unsigned short par3, unsigned short par4)
{
    const int what = (int)(par1 >> 28);
    if (!user_cheats_allowed(user) && world_debug_packet_needs_cheats(user, par1, par2))
    {
        SYNCLOG("Debug menu: player %d's request %d refused: cheats are off", (int)plyr_idx, what);
        return;
    }
    switch (what)
    {
    case WDbg_BossNow:
        if (world_mode_active())
            world_boss_debug_now();
        break;
    case WDbg_Fog:
        if ((plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX) && (wdb_sees_all[plyr_idx] != (par2 != 0)))
        {
            wdb_sees_all[plyr_idx] = (par2 != 0);
            SYNCLOG("Debug menu: player %d's fog %s (its stream %s)", (int)plyr_idx, (par2 != 0) ? "off" : "on",
                (par2 != 0) ? "unfiltered" : "filtered again");
        }
        break;
    case WDbg_Gold:
    {
        const GoldAmount amount = (GoldAmount)min(par2, 999999999UL);
        if ((amount > 0) && player_has_heart_or_needs_none(plyr_idx))
        {
            player_add_offmap_gold(plyr_idx, amount);
            SYNCLOG("Debug menu: %ld gold to player %d", (long)amount, (int)plyr_idx);
        }
        break;
    }
    case WDbg_Spawn:
    {
        const ThingModel model = (ThingModel)(par3 & 0xFF);
        const CrtrExpLevel exp = (CrtrExpLevel)((par3 >> 8) & 0x7F);
        const PlayerNumber owner = (PlayerNumber)(par4 & 0xFF);
        const MapSubtlCoord stl_x = (MapSubtlCoord)(par1 & 0x0FFFFFFF), stl_y = (MapSubtlCoord)(int32_t)(uint32_t)par2;
        if ((model <= 0) || (model >= game.conf.crtr_conf.model_count) || (owner >= PLAYERS_MAX) || (stl_y < 0) ||
            (stl_x >= game.map_subtiles_x) || (stl_y >= game.map_subtiles_y))
        {
            SYNCLOG("Debug menu: creature %d for player %d at (%d,%d) refused (off the map or unknown)", (int)model,
                (int)owner, (int)stl_x, (int)stl_y);
            break;
        }
        if (forest_obstacle_at(stl_x,stl_y))
            break;
        if (!wdb_ground_loaded(stl_x, stl_y))
        {
            SYNCLOG("Debug menu: no %s at (%d,%d): that ground isn't loaded (page %d, block %d)",
                thing_class_and_model_name(TCls_Creature, model), (int)stl_x, (int)stl_y,
                (int)world_slab_loaded(subtile_slab(stl_x), subtile_slab(stl_y)), (int)!map_block_invalid(get_map_block_at(stl_x, stl_y)));
            break;
        }
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(stl_x);
        pos.y.val = subtile_coord_center(stl_y);
        pos.z.val = 0;
        struct Thing *thing = create_creature(&pos, model, owner);
        if (!thing_exists(thing))
        {
            SYNCLOG("Debug menu: no %s could be made", thing_class_and_model_name(TCls_Creature, model));
            break;
        }
        pos.z.val = get_thing_height_at(thing, &pos);
        move_thing_in_map(thing, &pos);
        if (thing_in_wall_at(thing, &thing->mappos))
            move_creature_to_nearest_valid_position(thing);
        if (((thing->alloc_flags & TAlF_IsInMapWho) == 0) || thing_in_wall_at(thing, &thing->mappos))
        {
            /* (in rock with no floor near, or off the loaded map: it would never be seen) */
            SYNCLOG("Debug menu: the %s at (%d,%d) had nowhere to stand; removed", thing_model_name(thing), (int)stl_x, (int)stl_y);
            delete_thing_structure(thing, 0);
            break;
        }
        set_creature_level(thing, exp);
        SYNCLOG("Debug menu: %s level %d for player %d at (%d,%d)", thing_model_name(thing),
            (int)creature_control_get_from_thing(thing)->exp_level + 1, (int)owner, (int)stl_x, (int)stl_y);
        break;
    }
    default:
        break;
    }
}

/******************************************************************************/
/* layout: one function for the painting and the clicks */

struct WdbLayout {
    float u;
    int m;          /* the window's margin (its shadow) */
    int x, y;       /* the canvas's top left on the screen */
    int cw, ch;     /* the canvas */
};

#define WDB_W 380.0f
#define WDB_ROW 44.0f
#define WDB_PAD 16.0f

static float wdb_u(void)
{
    return max(0.62f, min(1.8f, (float)MyScreenHeight / 1080.0f));
}

static void wdb_set(int id, int x, int y, int w, int h)
{
    if ((id <= WC_None) || (id >= WC_Count))
        return;
    wdb_rect[id][0] = x; wdb_rect[id][1] = y; wdb_rect[id][2] = w; wdb_rect[id][3] = h;
}

/** The tab (DEBUG) at the top middle of the screen; the window under it. */
static void wdb_layout(struct WdbLayout *l)
{
    l->u = wdb_u();
    struct UmStyle st = {l->u, um_host_flat()};
    l->m = (int)ceilf(um_window_margin(&st));
    const float u = l->u;
    const int tab_w = (int)(96 * u), tab_h = (int)(30 * u);
    wdb_tab[0] = (MyScreenWidth - tab_w) / 2;
    wdb_tab[1] = (int)(6 * u);
    wdb_tab[2] = tab_w;
    wdb_tab[3] = tab_h;
    memset(wdb_rect, 0, sizeof(wdb_rect));
    wdb_set(WC_Tab, wdb_tab[0], wdb_tab[1], wdb_tab[2], wdb_tab[3]);
    const float list_h = wdb_list_open ? (wdb_list_rows() * WDB_LIST_ROW + 8) : 0.0f;
    const float body_h = WDB_PAD + 34 + 6 * WDB_ROW + WDB_ROW + WDB_PAD + list_h;
    l->cw = (int)(WDB_W * u) + 2 * l->m;
    l->ch = (int)(body_h * u) + 2 * l->m;
    l->x = (MyScreenWidth - l->cw) / 2;
    l->y = wdb_tab[1] + tab_h + (int)(4 * u) - l->m;
    wdb_win[0] = l->x + l->m; wdb_win[1] = l->y + l->m; wdb_win[2] = l->cw - 2 * l->m; wdb_win[3] = l->ch - 2 * l->m;
    if (!wdb_open)
        return;
    /* the rows (design units from the window's top left) */
#define R(id, ux, uy, uw, uh) wdb_set((id), wdb_win[0] + (int)((ux) * u), wdb_win[1] + (int)((uy) * u), (int)((uw) * u), (int)((uh) * u))
    float y = WDB_PAD;
    R(WC_Close, WDB_W - WDB_PAD - 28, y, 28, 28);
    y += 34;
    /* World Boss */
    R(WC_Boss, 150, y + 6, WDB_W - 150 - WDB_PAD, 32);
    y += WDB_ROW;
    /* Gold */
    R(WC_GoldMinus, 90, y + 6, 32, 32);
    R(WC_GoldField, 126, y + 6, 118, 32);
    R(WC_GoldPlus, 248, y + 6, 32, 32);
    R(WC_GoldGive, 288, y + 6, WDB_W - 288 - WDB_PAD, 32);
    y += WDB_ROW;
    /* Fog */
    R(WC_Fog, 90, y + 6, WDB_W - 90 - WDB_PAD, 32);
    y += WDB_ROW;
    /* Creature: a dropdown (its picture and name); open, its list lies under it and the rows below move down */
    R(WC_Kind, 90, y + 4, WDB_W - 90 - WDB_PAD, 36);
    y += WDB_ROW;
    if (wdb_list_open)
    {
        R(WC_List, 90, y, WDB_W - 90 - WDB_PAD, wdb_list_rows() * WDB_LIST_ROW);
        y += list_h;
    }
    /* Level */
    R(WC_LevelMinus, 90, y + 6, 32, 32);
    R(WC_LevelField, 126, y + 6, 70, 32);
    R(WC_LevelPlus, 200, y + 6, 32, 32);
    y += WDB_ROW;
    /* Team: the arrows either side go through the teams (the user, 2026-11-30: "Arrows only, no list") */
    R(WC_TeamPrev, 90, y + 6, 32, 32);
    R(WC_Team, 126, y + 6, WDB_W - 126 - WDB_PAD - 36, 32);
    R(WC_TeamNext, WDB_W - WDB_PAD - 32, y + 6, 32, 32);
    y += WDB_ROW;
    /* Place */
    R(WC_Place, WDB_PAD, y + 4, WDB_W - 2 * WDB_PAD, 36);
#undef R
}

static int wdb_hit(int qx, int qy)
{
    for (int id = WC_Count - 1; id > WC_None; id--)
    {
        const int *r = wdb_rect[id];
        if ((r[2] > 0) && (qx >= r[0]) && (qy >= r[1]) && (qx < r[0] + r[2]) && (qy < r[1] + r[3]))
            return id;
    }
    return WC_None;
}

static TbBool wdb_in(const int *r, int qx, int qy)
{
    return (r[2] > 0) && (qx >= r[0]) && (qy >= r[1]) && (qx < r[0] + r[2]) && (qy < r[1] + r[3]);
}

/** The open list's scroll bar on the screen (pixels): its track (x, y, w, h), its thumb's top (from the track's top)
 *  and height; false while the list shows every kind. */
static TbBool wdb_bar(int *t, float *thumb_y, float *thumb_h)
{
    const int *r = wdb_rect[WC_List];
    const int rows = wdb_list_rows();
    if (!wdb_list_open || (r[2] <= 0) || (rows <= 0) || (wdb_nkinds <= rows))
        return false;
    const float u = wdb_u();
    t[2] = max(4, (int)(WDB_BAR_W * u));
    t[0] = r[0] + r[2] - (int)(5 * u) - t[2];
    t[1] = r[1] + (int)(4 * u);
    t[3] = max(1, r[3] - (int)(8 * u));
    *thumb_h = max((float)t[3] * (float)rows / (float)wdb_nkinds, min((float)t[3], 20.0f * u));
    *thumb_y = ((float)t[3] - *thumb_h) * (float)max(0, min(wdb_list_top, wdb_nkinds - rows)) / (float)(wdb_nkinds - rows);
    return true;
}

/** The pointer on the bar's lane (the list's right part: the track and a margin either side). */
static TbBool wdb_on_bar(int qx, int qy)
{
    int t[4];
    float ty, th;
    if (!wdb_bar(t, &ty, &th))
        return false;
    const int *r = wdb_rect[WC_List];
    return (qx >= r[0] + r[2] - (int)(WDB_BAR_LANE * wdb_u())) && (qx < r[0] + r[2]) && (qy >= r[1]) && (qy < r[1] + r[3]);
}

/** The kind (index in wdb_kinds) of the open list's row at the pointer, -1 off it (or on its scroll bar). */
static int wdb_list_row_at(int qx, int qy)
{
    const int *r = wdb_rect[WC_List];
    const int rows = wdb_list_rows();
    if (!wdb_list_open || (rows <= 0) || !wdb_in(r, qx, qy) || wdb_on_bar(qx, qy))
        return -1;
    const int i = min(rows - 1, (qy - r[1]) * rows / max(r[3], 1));
    const int k = wdb_list_top + i;
    return (k < wdb_nkinds) ? k : -1;
}

/** A small arrow pointing down, its top edge `w` wide (pixel rows: no triangle in the canvas). */
static void wdb_chevron(struct UiCanvas *c, float cx, float cy, float w, UiColour col)
{
    const int n = max(2, (int)(w / 2));
    for (int i = 0; i < n; i++)
    {
        const float half = (w / 2) * (float)(n - i) / (float)n;
        ui_fill_rrect(c, cx - half, cy - n / 2 + i, cx + half, cy - n / 2 + i + 1, 0, col, col, false);
    }
}

/******************************************************************************/
/* painting */

static void wdb_boss_text(char *out, size_t n, TbBool *can)
{
    *can = false;
    if (!world_mode_active())
    {
        snprintf(out, n, "World Boss: not here");
        return;
    }
    switch (game.world_boss_phase)
    {
    case WBP_Waiting:
    {
        const long secs = max(0L, (long)((GameTurnDelta)(game.world_boss_until - game.play_gameturn)) / 20); /* (the countdown counts 20 turns a second, as world_boss.c) */
        if (secs >= 3600)
            snprintf(out, n, "Next in %ld:%02ld:%02ld", secs / 3600, (secs / 60) % 60, secs % 60);
        else
            snprintf(out, n, "Next in %ld:%02ld", secs / 60, secs % 60);
        *can = true;
        break;
    }
    case WBP_Open:
        snprintf(out, n, "Open: join it");
        break;
    case WBP_Fight:
        snprintf(out, n, "Fight on");
        break;
    default:
        snprintf(out, n, "Ending");
        break;
    }
}

static int wdb_state(int id, int hot_id, TbBool off)
{
    if (off)
        return UmS_Off;
    return (id == hot_id) ? ((lbDisplay.MLeftButton != 0) ? UmS_Down : UmS_Hot) : UmS_Normal;
}

static void wdb_field(struct UiCanvas *c, const struct UmStyle *st, int id, const char *text, int hot_id)
{
    const float u = st->u;
    const int *r = wdb_rect[id];
    const float x0 = (float)(r[0] - wdb_host.shown_x), y0 = (float)(r[1] - wdb_host.shown_y);
    const TbBool focus = (wdb_focus == id);
    um_well(c, st, x0, y0, x0 + r[2], y0 + r[3], 6 * u);
    ui_stroke_rrect(c, x0, y0, x0 + r[2], y0 + r[3], 6 * u, max(1.0f, (focus ? 2.0f : 1.0f) * u),
        focus ? UM_GOLD_HI : ((id == hot_id) ? UM_GOLD : UIC(255, 214, 170, 60)));
    char buf[40];
    snprintf(buf, sizeof(buf), "%s%s", text, (focus && ((LbTimerClock() / 500) % 2 == 0)) ? "_" : "");
    ui_text_box(c, UiF_Num, 17 * u, x0, y0, (float)r[2], (float)r[3], 1, focus ? UM_BRIGHT : UM_TEXT, 0, !st->flat, buf);
}

static void wdb_btn(struct UiCanvas *c, const struct UmStyle *st, int id, int kind, int state, const char *label)
{
    const int *r = wdb_rect[id];
    const float x0 = (float)(r[0] - wdb_host.shown_x), y0 = (float)(r[1] - wdb_host.shown_y);
    um_button(c, st, x0, y0, x0 + r[2], y0 + r[3], kind, state, 15 * st->u, label);
}

static void wdb_label(struct UiCanvas *c, const struct UmStyle *st, float uy, const char *text)
{
    const float u = st->u;
    ui_text_box(c, UiF_Body, 15 * u, (float)(wdb_win[0] - wdb_host.shown_x) + WDB_PAD * u,
        (float)(wdb_win[1] - wdb_host.shown_y) + (uy + 6) * u, 80 * u, 32 * u, 0, UM_SOFT, 0, !st->flat, text);
}

static void wdb_draw_tab(const struct WdbLayout *l)
{
    const int qx = GetMouseX(), qy = GetMouseY();
    const TbBool hot = wdb_in(wdb_tab, qx, qy);
    struct UmStyle st = {l->u, um_host_flat()};
    const int m = l->m;
    char key[64];
    snprintf(key, sizeof(key), "%d %d %d %d %d", wdb_tab[2], wdb_tab[3], (int)hot, (int)wdb_open, (int)st.flat);
    wdb_tab_host.name = "debugtab";
    wdb_tab_host.slot = UmSl_DebugTag;
    if (um_host_begin(&wdb_tab_host, wdb_tab[2] + 2 * m, wdb_tab[3] + 2 * m, key))
    {
        um_button(&wdb_tab_host.canvas, &st, (float)m, (float)m, (float)(m + wdb_tab[2]), (float)(m + wdb_tab[3]),
            UmB_Danger, wdb_open ? UmS_Armed : (hot ? UmS_Hot : UmS_Normal), 14 * l->u, "DEBUG");
        um_host_painted(&wdb_tab_host, LbTimerClock());
    }
    um_host_show(&wdb_tab_host, wdb_tab[0] - m, wdb_tab[1] - m);
}

void world_debug_menu_draw(void)
{
    if (netstate_dedicated() || world_attract_active())
        return; /* (2026-12-07: not on the main menu's scenery, a debug build's too; 2026-12-08: nor the launcher's) */
    if (!wdb_allowed())
        return; /* (cheats off: no DEBUG button) */
    const unsigned char view = get_local_view_type();
    if (view != PVT_DungeonTop)
    {
        wdb_placing = false;
        return;
    }
    wdb_kinds_make();
    if (wdb_open && ((LbTimerClock() / 1000) % 2 == 0))
        wdb_teams_make();
    struct WdbLayout l;
    wdb_layout(&l);
    wdb_draw_tab(&l);
    if (!wdb_open)
        return;
    const int qx = GetMouseX(), qy = GetMouseY();
    const int hot_id = wdb_hit(qx, qy);
    struct UmStyle st = {l.u, um_host_flat()};
    const float u = l.u;
    char boss[48];
    TbBool boss_can;
    wdb_boss_text(boss, sizeof(boss), &boss_can);
    const ThingModel kind = wdb_kind();
    char team[48];
    wdb_team_name(wdb_team(), team, sizeof(team));
    char gold_s[24], level_s[16];
    if (wdb_focus == WC_GoldField)
        snprintf(gold_s, sizeof(gold_s), "%s", wdb_typed);
    else
        snprintf(gold_s, sizeof(gold_s), "%ld", wdb_gold);
    if (wdb_focus == WC_LevelField)
        snprintf(level_s, sizeof(level_s), "%s", wdb_typed);
    else
        snprintf(level_s, sizeof(level_s), "%d", wdb_level);
    const int list_hover = wdb_list_row_at(qx, qy);
    const TbBool bar_hot = wdb_on_bar(qx, qy);
    char key[512];
    snprintf(key, sizeof(key), "%d %d %d|%s|%s|%s|%d|%d|%d|%d %d|%s|%d %d %d|%d %d|%d %d %d|%d %d", l.cw, l.ch, (int)st.flat, boss, gold_s,
        level_s, (int)kind, (int)world_debug_fog_off, (int)wdb_placing, wdb_team_at, wdb_nteams, team, hot_id,
        (int)(lbDisplay.MLeftButton != 0), wdb_focus, (wdb_focus != WC_None) ? (int)((LbTimerClock() / 500) % 2) : 0, wdb_nteams,
        (int)wdb_list_open, wdb_list_top, list_hover, (int)bar_hot, (int)wdb_bar_drag);
    wdb_host.name = "debugmenu";
    wdb_host.slot = UmSl_Debug;
    wdb_host.shown_x = l.x;
    wdb_host.shown_y = l.y;
    if (um_host_begin(&wdb_host, l.cw, l.ch, key))
    {
        struct UiCanvas *c = &wdb_host.canvas;
        const float wx0 = (float)l.m, wy0 = (float)l.m, wx1 = (float)(l.cw - l.m), wy1 = (float)(l.ch - l.m);
        um_window(c, &st, wx0, wy0, wx1, wy1);
        um_heading(c, &st, wx0 + WDB_PAD * u, wy0 + WDB_PAD * u, 28 * u, 20 * u, "Debug");
        wdb_btn(c, &st, WC_Close, UmB_Normal, wdb_state(WC_Close, hot_id, false), "X");
        float y = WDB_PAD + 34;
        /* World Boss */
        wdb_label(c, &st, y, "World Boss");
        ui_text_box(c, UiF_Body, 13 * u, wx0 + 90 * u, wy0 + (y + 6) * u, 60 * u, 32 * u, 0, UM_DIM, 0, !st.flat, "");
        {
            char lbl[64];
            snprintf(lbl, sizeof(lbl), "%s%s", boss_can ? "Start now - " : "", boss);
            wdb_btn(c, &st, WC_Boss, UmB_Primary, wdb_state(WC_Boss, hot_id, !boss_can), lbl);
        }
        y += WDB_ROW;
        /* Gold */
        wdb_label(c, &st, y, "Gold");
        wdb_btn(c, &st, WC_GoldMinus, UmB_Normal, wdb_state(WC_GoldMinus, hot_id, false), "-");
        wdb_field(c, &st, WC_GoldField, gold_s, hot_id);
        wdb_btn(c, &st, WC_GoldPlus, UmB_Normal, wdb_state(WC_GoldPlus, hot_id, false), "+");
        wdb_btn(c, &st, WC_GoldGive, UmB_Primary, wdb_state(WC_GoldGive, hot_id, false), "Give");
        y += WDB_ROW;
        /* Fog */
        wdb_label(c, &st, y, "Map");
        wdb_btn(c, &st, WC_Fog, world_debug_fog_off ? UmB_Primary : UmB_Normal, world_debug_fog_off ? UmS_Armed :
            wdb_state(WC_Fog, hot_id, wdb_fog_locked()), world_debug_fog_off ? "Fog: off (whole map shown)" : "Fog: on");
        y += WDB_ROW;
        /* Creature */
        wdb_label(c, &st, y, "Creature");
        {
            /* the dropdown: the creature's picture and name, an arrow at the right; a click opens the list */
            const int *r = wdb_rect[WC_Kind];
            const float x0 = (float)(r[0] - l.x), y0 = (float)(r[1] - l.y), x1 = x0 + r[2], y1 = y0 + r[3];
            um_well(c, &st, x0, y0, x1, y1, 6 * u);
            ui_stroke_rrect(c, x0, y0, x1, y1, 6 * u, max(1.0f, (wdb_list_open ? 2.0f : 1.0f) * u),
                wdb_list_open ? UM_GOLD_HI : ((hot_id == WC_Kind) ? UM_GOLD : UIC(255, 214, 170, 60)));
            const float is = (float)r[3] - 6 * u;
            const long spr = (kind > 0) ? get_creature_model_graphics(kind, CGI_HandSymbol) : 0;
            if (spr > 0)
                um_icon_draw(c, spr, x0 + 4 * u, y0 + 3 * u, x0 + 4 * u + is, y0 + 3 * u + is, 1.0f, 1.0f);
            const float nx = x0 + 10 * u + is, nw = (x1 - 28 * u) - nx;
            const char *name = wdb_kind_name(kind);
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 16 * u, 0, nw, name), nx, y0, nw, (float)r[3], 0, UM_BRIGHT, 0, !st.flat, name);
            wdb_chevron(c, x1 - 15 * u, (y0 + y1) / 2, 10 * u, (hot_id == WC_Kind) || wdb_list_open ? UM_GOLD_HI : UM_SOFT);
        }
        y += WDB_ROW;
        if (wdb_list_open)
        {
            /* the list: every creature, its picture and name; the chosen one gold, the one under the pointer lit */
            const int *r = wdb_rect[WC_List];
            const float x0 = (float)(r[0] - l.x), y0 = (float)(r[1] - l.y), x1 = x0 + r[2], y1 = y0 + r[3];
            const int rows = wdb_list_rows();
            const float rh = (rows > 0) ? (float)r[3] / rows : 1.0f;
            const TbBool scrolls = (wdb_nkinds > rows);
            const float bar = scrolls ? WDB_BAR_LANE * u : 0;
            um_well(c, &st, x0, y0, x1, y1, 6 * u);
            ui_stroke_rrect(c, x0, y0, x1, y1, 6 * u, max(1.0f, u), UIC(255, 214, 170, 60));
            for (int i = 0; i < rows; i++)
            {
                const int k = wdb_list_top + i;
                if (k >= wdb_nkinds)
                    break;
                const float ry0 = y0 + i * rh, ry1 = ry0 + rh;
                if (k == wdb_kind_at)
                    ui_fill_rrect(c, x0 + 3 * u, ry0 + 1 * u, x1 - 3 * u - bar, ry1 - 1 * u, 4 * u, UIC(222, 178, 88, 90),
                        UIC(222, 178, 88, 50), false);
                else if (k == list_hover)
                    ui_fill_rrect(c, x0 + 3 * u, ry0 + 1 * u, x1 - 3 * u - bar, ry1 - 1 * u, 4 * u, UIC(255, 240, 210, 40),
                        UIC(255, 240, 210, 24), false);
                const ThingModel m = wdb_kinds[k];
                const float is = rh - 6 * u;
                const long spr = get_creature_model_graphics(m, CGI_HandSymbol);
                if (spr > 0)
                    um_icon_draw(c, spr, x0 + 6 * u, ry0 + 3 * u, x0 + 6 * u + is, ry0 + 3 * u + is, 1.0f, 1.0f);
                const float nx = x0 + 12 * u + is, nw = (x1 - 6 * u - bar) - nx;
                const char *nm = wdb_kind_name(m);
                ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 15 * u, 0, nw, nm), nx, ry0, nw, rh, 0,
                    (k == wdb_kind_at) ? UM_GOLD_HI : ((k == list_hover) ? UM_BRIGHT : UM_TEXT), 0, !st.flat, nm);
            }
            int bt[4];
            float bty, bth;
            if (scrolls && wdb_bar(bt, &bty, &bth))
            {
                /* the bar: its track, its thumb where the shown rows are in the whole list (the thumb drags; a click on
                   the track above or below it goes a page) */
                const float tx0 = (float)(bt[0] - l.x), ty0 = (float)(bt[1] - l.y), tx1 = tx0 + (float)bt[2], ty1 = ty0 + (float)bt[3];
                const float rr = st.flat ? 0.0f : (float)bt[2] * 0.5f;
                ui_fill_rrect(c, tx0, ty0, tx1, ty1, rr, UIC(255, 236, 214, 30), UIC(255, 236, 214, 30), false);
                ui_fill_rrect(c, tx0, ty0 + bty, tx1, ty0 + bty + bth, rr, (bar_hot || wdb_bar_drag) ? UM_GOLD_HI : UM_GOLD,
                    UIC(150, 104, 44, 255), false);
            }
            y += rows * WDB_LIST_ROW + 8;
        }
        /* Level */
        wdb_label(c, &st, y, "Level");
        wdb_btn(c, &st, WC_LevelMinus, UmB_Normal, wdb_state(WC_LevelMinus, hot_id, wdb_level <= 1), "-");
        wdb_field(c, &st, WC_LevelField, level_s, hot_id);
        wdb_btn(c, &st, WC_LevelPlus, UmB_Normal, wdb_state(WC_LevelPlus, hot_id, wdb_level >= CREATURE_MAX_LEVEL_LIMIT), "+");
        y += WDB_ROW;
        /* Team */
        wdb_label(c, &st, y, "Team");
        {
            /* the team between its arrows, as the creature (the user, 2026-11-30: "Arrows only, no list") */
            const int *r = wdb_rect[WC_Team];
            const float x0 = (float)(r[0] - l.x), y0 = (float)(r[1] - l.y);
            um_well(c, &st, x0, y0, x0 + r[2], y0 + r[3], 6 * u);
            char lbl[64];
            if (wdb_nteams > 1)
                snprintf(lbl, sizeof(lbl), "%s  (%d/%d)", team, wdb_team_at + 1, wdb_nteams);
            else
                snprintf(lbl, sizeof(lbl), "%s", team);
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 16 * u, 0, (float)r[2] - 12 * u, lbl), x0 + 6 * u, y0, (float)r[2] - 12 * u,
                (float)r[3], 1, UM_BRIGHT, 0, !st.flat, lbl);
            wdb_btn(c, &st, WC_TeamPrev, UmB_Normal, wdb_state(WC_TeamPrev, hot_id, wdb_nteams < 2), "<");
            wdb_btn(c, &st, WC_TeamNext, UmB_Normal, wdb_state(WC_TeamNext, hot_id, wdb_nteams < 2), ">");
        }
        y += WDB_ROW;
        /* Place */
        wdb_btn(c, &st, WC_Place, wdb_placing ? UmB_Danger : UmB_Primary, wdb_placing ? UmS_Armed : wdb_state(WC_Place, hot_id, kind <= 0),
            wdb_placing ? "Placing: wheel = creature, left = place, right = stop" : "Place creature");
        um_host_painted(&wdb_host, LbTimerClock());
    }
    um_host_show(&wdb_host, l.x, l.y);
}

/******************************************************************************/
/* inputs */

static void wdb_eat_wheel(void)
{
    wheel_scrolled_up = false;
    wheel_scrolled_down = false;
    clear_key_pressed(KC_MOUSEWHEEL_UP);
    clear_key_pressed(KC_MOUSEWHEEL_DOWN);
}

static void wdb_eat_clicks(void)
{
    left_button_clicked = 0;
    left_button_released = 0;
    right_button_clicked = 0;
    right_button_released = 0;
}

static void wdb_commit_field(void)
{
    if (wdb_focus == WC_GoldField)
    {
        const long v = atol(wdb_typed);
        if (wdb_typed[0] != '\0')
            wdb_gold = max(1L, min(999999999L, v));
    } else if (wdb_focus == WC_LevelField)
    {
        const long v = atol(wdb_typed);
        if (wdb_typed[0] != '\0')
            wdb_level = (int)max(1L, min((long)CREATURE_MAX_LEVEL_LIMIT, v));
    }
    LbStopTextInput();
    wdb_focus = WC_None;
    wdb_typed[0] = '\0';
}

static long wdb_gold_step(long v, int dir)
{
    long step = 100;
    while ((step * 10 <= v) && (step < 100000000L))
        step *= 10;
    if ((dir < 0) && (v <= step) && (step > 100))
        step /= 10;
    return max(100L, min(999999999L, v + dir * step));
}

static void wdb_typing(void)
{
    if (wdb_focus == WC_None)
        return;
    if (lbInkey!=KC_ESCAPE && lbInkey!=KC_RETURN && lbInkey!=KC_NUMPADENTER)
        ui_edit_number(wdb_typed,wdb_focus==WC_GoldField ? 9 : 3);
    if (is_key_pressed(KC_RETURN, KMod_DONTCARE) || is_key_pressed(KC_NUMPADENTER, KMod_DONTCARE))
    {
        clear_key_pressed(KC_RETURN);
        clear_key_pressed(KC_NUMPADENTER);
        wdb_commit_field();
    }
    if (is_key_pressed(KC_ESCAPE, KMod_DONTCARE))
    {
        clear_key_pressed(KC_ESCAPE);
        if (wdb_focus!=WC_None) LbStopTextInput();
        wdb_focus = WC_None;
        wdb_typed[0] = '\0';
    }
}

static void wdb_click(int id)
{
    if ((wdb_focus != WC_None) && (id != wdb_focus))
        wdb_commit_field();
    if ((id != WC_Kind) && (id != WC_List))
        wdb_list_open = false;
    switch (id)
    {
    case WC_Kind:
        wdb_list_open = !wdb_list_open;
        if (wdb_list_open)
        {
            /* the chosen creature shown in the list's middle */
            wdb_kind();
            wdb_list_top = wdb_kind_at - wdb_list_rows() / 2;
            wdb_list_clamp();
        }
        break;
    case WC_Tab:
        wdb_open = !wdb_open;
        if (!wdb_open)
            wdb_placing = false;
        break;
    case WC_Close:
        wdb_open = false;
        wdb_placing = false;
        break;
    case WC_Boss:
    {
        char s[48];
        TbBool can;
        wdb_boss_text(s, sizeof(s), &can);
        if (can)
            wdb_send((unsigned long)WDbg_BossNow << 28, 0);
        break;
    }
    case WC_GoldMinus:
        wdb_gold = wdb_gold_step(wdb_gold, -1);
        break;
    case WC_GoldPlus:
        wdb_gold = wdb_gold_step(wdb_gold, 1);
        break;
    case WC_GoldField:
    case WC_LevelField:
        wdb_focus = id;
        LbStartNumberInput();
        wdb_typed[0] = '\0';
        break;
    case WC_GoldGive:
        wdb_send((unsigned long)WDbg_Gold << 28, (unsigned long)wdb_gold);
        break;
    case WC_Fog:
        if (!world_debug_fog_off && wdb_fog_locked())
            break; /* (a lockstep game: the fog stays) */
        world_debug_fog_off = !world_debug_fog_off;
        wdb_fog_redraw();
        break;
    case WC_KindPrev:
        wdb_kind_at--;
        wdb_kind();
        break;
    case WC_KindNext:
        wdb_kind_at++;
        wdb_kind();
        break;
    case WC_LevelMinus:
        wdb_level = max(1, wdb_level - 1);
        break;
    case WC_LevelPlus:
        wdb_level = min(CREATURE_MAX_LEVEL_LIMIT, wdb_level + 1);
        break;
    case WC_TeamPrev:
    case WC_TeamNext:
        wdb_teams_make();
        if (wdb_nteams > 0)
            wdb_team_at = (wdb_team_at + ((id == WC_TeamNext) ? 1 : -1) + wdb_nteams) % wdb_nteams;
        break;
    case WC_Place:
        if (wdb_kind() > 0)
            wdb_placing = !wdb_placing;
        break;
    default:
        break;
    }
}

TbBool world_debug_menu_mouse_over(void)
{
    if (!wdb_allowed())
        return false;
    const unsigned char view = get_local_view_type();
    if (view != PVT_DungeonTop)
        return false;
    const int qx = GetMouseX(), qy = GetMouseY();
    return wdb_in(wdb_tab, qx, qy) || (wdb_open && wdb_in(wdb_win, qx, qy));
}

/** The subtile's ground is in the map: an endless world's chunk there is loaded. */
static TbBool wdb_ground_loaded(MapSubtlCoord x, MapSubtlCoord y)
{
    return world_slab_loaded(subtile_slab(x), subtile_slab(y)) && !map_block_invalid(get_map_block_at(x, y));
}

/** The slab under the pointer, false off the map. */
static TbBool wdb_pointed(MapSubtlCoord *x, MapSubtlCoord *y)
{
    if ((block_pointed_at_x < 0) || (block_pointed_at_y < 0) || (block_pointed_at_x >= game.map_subtiles_x) ||
        (block_pointed_at_y >= game.map_subtiles_y))
        return false;
    *x = block_pointed_at_x;
    *y = block_pointed_at_y;
    return true;
}

static void wdb_test_turn(void);

/** A joined game: the fog's state goes to the server (at the toggle, then every 5 seconds while off, in a turn whose
 *  packet has no other action), so it sends this player everything round its view. */
/* Test switch KFX_DEBUGMENU_FOGTEST=<turn> (a joined debug build): the fog goes off at that turn and on again 200 turns
   later; the other keepers' and the heroes' creatures this machine knows are counted before, during and after. */
static void wdb_fog_test(void)
{
    static long at = -2;
    static GameTurn last = 0;
    if (at == -2)
    {
        const char *v = getenv("KFX_DEBUGMENU_FOGTEST");
        /* A played session starts with the same toggle as the debug menu. Leave it
         * under the player's control afterwards. Only reached with cheats allowed. */
        if (v && strcmp(v, "off") == 0 && !wdb_fog_locked())
        {
            world_debug_fog_off = true;
            wdb_fog_redraw();
            SYNCLOG("Debug menu: fog off for this play session");
            at = -1;
        }
        else
            at = (v != NULL) ? atol(v) : -1;
    }
    if ((at < 0) || (game.play_gameturn == last))
        return;
    last = game.play_gameturn;
    const long t = (long)game.play_gameturn - at;
    if ((t == 0) || (t == 200))
        world_debug_fog_off = (t == 0);
    if ((t == -1) || (t == 100) || (t == 199) || (t == 400))
    {
        int others = 0, heroes = 0;
        for (ThingIndex i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *th = thing_get(i);
            if (!thing_exists(th) || !thing_is_creature(th) || ((th->alloc_flags & TAlF_IsInLimbo) != 0))
                continue;
            if (th->owner == PLAYER_GOOD)
                heroes++;
            else if (th->owner != my_player_number)
                others++;
        }
        SYNCLOG("Debug menu fog test: turn %+ld (fog %s): this machine knows %d heroes and %d other creatures", t,
            world_debug_fog_off ? "off" : "on", heroes, others);
    }
}

static void wdb_fog_tell_server(void)
{
    static TbClockMSec told_at = 0;
    if (!netstate_is_client()) /* mp: test */
        return;
    const TbClockMSec now = LbTimerClock();
    if ((wdb_fog_told == world_debug_fog_off) && (!world_debug_fog_off || (now - told_at < 5000)))
        return;
    struct Packet *pckt = get_packet(my_player_number);
    if ((pckt == NULL) || (pckt->action != PckA_None))
        return;
    wdb_send((unsigned long)WDbg_Fog << 28, world_debug_fog_off ? 1 : 0);
    wdb_fog_told = world_debug_fog_off;
    told_at = now;
}

TbBool world_debug_menu_inputs(void)
{
    if (netstate_dedicated())
        return false;
    const TbBool allowed = wdb_allowed();
    if (is_key_pressed(KC_F9, KMod_NONE) && dm_fog_local() && !wdb_fog_locked() &&
        !(get_local_user_state()->init_flags & UsrIF_NewMPMessage) && wdb_focus == WC_None)
    {
        clear_key_pressed(KC_F9);
        dm_fog_override = true;
        world_debug_fog_off = !world_debug_fog_off;
        wdb_fog_redraw();
        wdb_fog_tell_server();
        const TbBool es = install_info.lang_id == Lang_Spanish;
        message_add(MsgType_Blank, 0, world_debug_fog_off ?
            (es ? "DM: mapa visible (F9)" : "DM: map visible (F9)") :
            (es ? "DM: niebla restaurada (F9)" : "DM: fog restored (F9)"));
        return true;
    }
    if (!allowed)
    {
        if (dm_fog_override)
            wdb_fog_tell_server();
        return false;
    }
    wdb_test_turn();
    wdb_fog_test();
    wdb_fog_tell_server();
    const unsigned char view = get_local_view_type();
    if (view != PVT_DungeonTop)
    {
        wdb_placing = false;
        return false;
    }
    if (is_key_pressed(KC_F11, KMod_NONE))
    {
        clear_key_pressed(KC_F11);
        wdb_click(WC_Tab);
        return true;
    }
    if (right_button_clicked)
    {
        int field=wdb_hit(GetMouseX(),GetMouseY());
        if (field!=wdb_focus && (field==WC_GoldField || field==WC_LevelField)) wdb_click(field);
    }
    if (wdb_focus!=WC_None && ui_edit_input(wdb_typed,wdb_focus==WC_GoldField ? 10 : 4,EditNumber)) return true;
    wdb_typing();
    if (wdb_focus != WC_None)
    {
        /* typing: the keys are the field's (the camera and the hotkeys get none) */
        for (int k = 1; k < 256; k++)
            if ((k != KC_F11) && (k != KC_MOUSEWHEEL_UP) && (k != KC_MOUSEWHEEL_DOWN))
                clear_key_pressed(k);
    }
    const int qx = GetMouseX(), qy = GetMouseY();
    const TbBool over = world_debug_menu_mouse_over();
    if (wdb_bar_drag)
    {
        /* the list's thumb held: it follows the pointer (off the window too) until the button is let go */
        int t[4];
        float ty, th;
        if ((lbDisplay.MLeftButton || left_button_held) && wdb_bar(t, &ty, &th)) /* (held: the release not seen yet) */
        {
            const float track = (float)t[3] - th;
            if (track > 0.0f)
                wdb_list_top = wdb_bar_grab_top + (int)floorf((float)(qy - wdb_bar_grab_y) * (float)(wdb_nkinds - wdb_list_rows()) / track + 0.5f);
            wdb_list_clamp();
        } else
            wdb_bar_drag = false;
        wdb_eat_clicks(); /* (its release is no click on a row, nor on the ground) */
        return true;
    }
    if (over)
    {
        const int id = wdb_hit(qx, qy);
        if (left_button_clicked && wdb_on_bar(qx, qy))
        {
            /* pressed on the list's bar: on the thumb it is taken; above or below it, a page */
            int t[4];
            float ty, th;
            wdb_bar(t, &ty, &th);
            const float at = (float)(qy - t[1]);
            if ((at >= ty) && (at < ty + th))
            {
                wdb_bar_drag = true;
                wdb_bar_grab_y = qy;
                wdb_bar_grab_top = wdb_list_top;
            } else
            {
                wdb_list_top += (at < ty) ? -wdb_list_rows() : wdb_list_rows();
                wdb_list_clamp();
            }
            wdb_eat_clicks();
            return true;
        }
        if (wheel_scrolled_up || wheel_scrolled_down)
        {
            const int dir = wheel_scrolled_down ? 1 : -1;
            if ((id == WC_KindPrev) || (id == WC_KindNext) || (id == WC_Kind))
            {
                wdb_kind_at += dir;
                wdb_kind();
            } else if (id == WC_List)
            {
                wdb_list_top += dir;
                wdb_list_clamp();
            } else if ((id == WC_TeamPrev) || (id == WC_TeamNext) || (id == WC_Team))
                wdb_click(dir > 0 ? WC_TeamNext : WC_TeamPrev);
            else if (id == WC_LevelField)
                wdb_level = max(1, min(CREATURE_MAX_LEVEL_LIMIT, wdb_level - dir));
            else if (id == WC_GoldField)
                wdb_gold = wdb_gold_step(wdb_gold, -dir);
            wdb_eat_wheel();
        }
        if (left_button_released)
        {
            if (id == WC_List)
            {
                const int k = wdb_list_row_at(qx, qy);
                if (k >= 0)
                {
                    wdb_kind_at = k;
                    wdb_kind();
                    wdb_list_open = false;
                }
            } else
                wdb_click(id);
        }
        if (right_button_released && wdb_placing)
            wdb_placing = false;
        wdb_eat_clicks();
        return true;
    }
    if (left_button_released && (wdb_focus != WC_None))
        wdb_commit_field();
    if (left_button_released)
        wdb_list_open = false; /* (a click outside the window closes the list) */
    if (!wdb_placing || (view != PVT_DungeonTop))
        return false;
    /* the placer: the wheel goes through the creatures, left sets one down, right stops */
    if (wheel_scrolled_up || wheel_scrolled_down)
    {
        wdb_kind_at += wheel_scrolled_down ? 1 : -1;
        wdb_kind();
        wdb_eat_wheel();
    }
    if (right_button_clicked || right_button_released || right_button_held)
    {
        if (right_button_released)
            wdb_placing = false;
        right_button_clicked = 0;
        right_button_released = 0;
        return true;
    }
    if (left_button_clicked || left_button_held || left_button_released)
    {
        if (left_button_released)
        {
            update_busy_doing_gui_on_menu(); /* (the GUI pass that sets it is skipped while the placer takes clicks) */
            MapSubtlCoord x, y;
            if (gameplay_cursor_is_over_gui())
                SYNCLOG("Debug menu: placer click on a menu: nothing placed");
            else if (!wdb_pointed(&x, &y))
                SYNCLOG("Debug menu: placer click off the map: nothing placed");
            else if (forest_obstacle_at(x,y))
                message_add(MsgType_Blank, 0, "Choose open ground beside the obstacle.");
            else if (!wdb_ground_loaded(x, y))
            {
                /* an endless world draws ground the camera saw that isn't loaded (the camera loads none): a creature
                   made there would not be in the map at all (place_thing_in_mapwho) - nothing seen, nothing placed */
                SYNCLOG("Debug menu: placer click at (%d,%d): that ground isn't loaded; nothing placed", (int)x, (int)y);
                message_add(MsgType_Blank, 0, "Debug: that ground isn't loaded - place creatures near your own dungeon or creatures");
            } else
            {
                SYNCLOG("Debug menu: placer click at (%d,%d): sent", (int)x, (int)y);
                wdb_spawn_at(x, y);
            }
        }
        left_button_clicked = 0;
        left_button_released = 0;
        return true;
    }
    return false;
}

TbBool world_debug_menu_draw_hand(long cursor_x, long cursor_y)
{
    if (!wdb_placing || !wdb_allowed())
        return false;
    const ThingModel kind = wdb_kind();
    if (kind <= 0)
        return false;
    const int32_t anim = get_creature_model_graphics(kind, CGI_Stand);
    const unsigned char frames = keepersprite_frames((unsigned short)anim);
    const unsigned char frame = (frames > 0) ? (unsigned char)((game.play_gameturn / 2) % frames) : 0;
    /* (its feet on the pointer, about the size of a creature in the Hand) */
    RendererSubmitKeeperHandSprite((short)(cursor_x + scale_ui_value(4)), (short)(cursor_y + scale_ui_value(10)),
        (unsigned short)anim, 0, frame, scale_ui_value(16), RendererGetDrawFlags());
    return true;
}

void world_debug_menu_cursor_box(void)
{
    static TbBool shown = false;
    MapSubtlCoord x, y;
    if (!wdb_placing || !wdb_allowed() || gameplay_cursor_is_over_gui() || !wdb_pointed(&x, &y))
    {
        if (shown)
        {
            map_volume_box.visible = 0;
            shown = false;
        }
        return;
    }
    shown = true;
    map_volume_box.visible = 1;
    map_volume_box.color = wdb_ground_loaded(x, y) && !forest_obstacle_at(x,y) ? SLC_GREEN : SLC_RED;
    map_volume_box.beg_x = subtile_coord(x, 0);
    map_volume_box.beg_y = subtile_coord(y, 0);
    map_volume_box.end_x = subtile_coord(x + 1, 0);
    map_volume_box.end_y = subtile_coord(y + 1, 0);
    map_volume_box.floor_height_z = 1;
}

/******************************************************************************/
/* KFX_DEBUGMENU_TEST=1: at turn 40 the window opens; 60 the boss starts now; 80 5,000 gold; 100-140 creatures placed
   round the Heart (the first kind at level 12 for the keeper, a hero at level 5, one for nobody); 160 the fog off;
   200 the fog on and the Team list open; the log says what each did (grep "Debug menu"). */

/* KFX_DEBUGMENU_TEST=2: the same through the game's own mouse feed, a step every 20 turns from turn 40: the DEBUG
   button, Gold +, Give, the fog off and on, the creature's dropdown and its list's third row, Place, the pointer onto the ground below the window, the wheel down, two
   left clicks there, the right button (the placer stops). */
static void wdb_mouse_test(GameTurn t)
{
    static const char steps[] = "TGVFFKDJIPMWLLR";
    /* (counted from the session's first turn, so that a loaded save runs it too: KFX_TEST_LOADSLOT) */
    static GameTurn base = 0;
    if (base == 0)
        base = max((GameTurn)1, t) - 1;
    t -= base;
    if (t < 40)
        return;
    const long i = (long)(t - 40) / 20, ph = (long)(t - 40) % 20;
    if (i >= (long)(sizeof(steps) - 1))
        return;
    const char what = steps[i];
    struct TbPoint none = {0, 0};
    if ((what == 'D') || (what == 'J'))
    {
        /* the list's scroll bar (2026-12-08): its thumb taken and dragged down past the bar's foot (D), then a click on
           its track above the thumb (J: a page up) */
        int bt[4];
        float ty, th;
        if (!wdb_bar(bt, &ty, &th))
        {
            if (ph == 0)
                SYNCLOG("Debug menu mouse test: step %c: no scroll bar (list open %d, %d kinds, %d rows)", what, (int)wdb_list_open,
                    wdb_nkinds, wdb_list_rows());
            return;
        }
        const int bx = bt[0] + bt[2] / 2;
        static int grab_y = 0;
        const int ps = max((int)pixel_size, 1);
        if (ph == 0)
        {
            grab_y = (what == 'D') ? bt[1] + (int)(ty + th / 2) : bt[1] + max(1, (int)(ty / 2));
            LbMouseSetPositionInitial(bx / ps, grab_y / ps);
            mouseControl(MActn_LBUTTONDOWN, &none);
            SYNCLOG("Debug menu mouse test: step %c at (%d,%d): bar x %d..%d y %d..%d, thumb %d..%d, list top %d of %d", what, bx, grab_y,
                bt[0], bt[0] + bt[2], bt[1], bt[1] + bt[3], bt[1] + (int)ty, bt[1] + (int)(ty + th), wdb_list_top, wdb_nkinds - wdb_list_rows());
        }
        if ((what == 'D') && ((ph == 3) || (ph == 6)))
        {
            const int y = (ph == 3) ? grab_y + bt[3] / 4 : bt[1] + bt[3] + (int)(30 * wdb_u());
            LbMouseSetPositionInitial(bx / ps, y / ps);
            SYNCLOG("Debug menu mouse test: dragging to y %d: list top %d, held %d", y, wdb_list_top, (int)wdb_bar_drag);
        }
        if ((what == 'D') && (ph == 8))
            take_screenshot("scrshots/debugmenu_drag.png");
        if ((what == 'J') && (ph == 14))
            take_screenshot("scrshots/debugmenu_bar.png");
        if (ph == ((what == 'D') ? 9 : 3))
            mouseControl(MActn_LBUTTONUP, &none);
        if (ph == 15)
            SYNCLOG("Debug menu mouse test: after %c: list open %d, top %d, held %d, kind %s", what, (int)wdb_list_open, wdb_list_top,
                (int)wdb_bar_drag, wdb_kind_name(wdb_kind()));
        return;
    }
    int id = WC_None;
    switch (what)
    {
    case 'T': id = WC_Tab; break;
    case 'G': id = WC_GoldPlus; break;
    case 'V': id = WC_GoldGive; break;
    case 'F': id = WC_Fog; break;
    case 'P': id = WC_Place; break;
    case 'K': id = WC_Kind; break;  /* the dropdown opens */
    case 'I': id = WC_List; break;  /* its third row is picked */
    default: break;
    }
    if (ph == 0)
    {
        int x, y;
        if (id != WC_None)
        {
            x = wdb_rect[id][0] + wdb_rect[id][2] / 2;
            y = wdb_rect[id][1] + wdb_rect[id][3] / 2;
            if (id == WC_List)
                y = wdb_rect[id][1] + wdb_rect[id][3] * 5 / (2 * max(wdb_list_rows(), 1));
        } else
        {
            x = MyScreenWidth / 2 + ((what == 'L') ? (int)(i % 2) * 40 : 0);
            y = MyScreenHeight * 62 / 100;
        }
        LbMouseSetPositionInitial(x / max((int)pixel_size, 1), y / max((int)pixel_size, 1));
        SYNCLOG("Debug menu mouse test: step %c at (%d,%d), gold field %ld, placing %d, kind %s", what, x, y, wdb_gold,
            (int)wdb_placing, wdb_kind_name(wdb_kind()));
        if ((id != WC_None) || (what == 'L'))
            mouseControl(MActn_LBUTTONDOWN, &none);
        else if (what == 'R')
            mouseControl(MActn_RBUTTONDOWN, &none);
        else if (what == 'W')
            mouseControl(MActn_WHEELMOVEDOWN, &none);
    }
    if (ph == 3)
    {
        if ((id != WC_None) || (what == 'L'))
            mouseControl(MActn_LBUTTONUP, &none);
        else if (what == 'R')
            mouseControl(MActn_RBUTTONUP, &none);
    }
    if (ph == 12)
        SYNCLOG("Debug menu mouse test: after %c: open %d, gold field %ld, fog off %d, placing %d, kind %s (list %d, top %d), "
            "treasury %ld", what, (int)wdb_open, wdb_gold, (int)world_debug_fog_off, (int)wdb_placing, wdb_kind_name(wdb_kind()),
            (int)wdb_list_open, wdb_list_top, (long)get_my_dungeon()->total_money_owned);
}

static void wdb_test_turn(void)
{
    static int on = -1;
    static GameTurn last = 0;
    if (on < 0)
    {
        const char *v = getenv("KFX_DEBUGMENU_TEST");
        on = (v != NULL) ? max(1, atoi(v)) : 0;
    }
    if (!on || (game.play_gameturn == last))
        return;
    last = game.play_gameturn;
    const GameTurn t = game.play_gameturn;
    if (on == 2)
    {
        wdb_mouse_test(t);
        return;
    }
    if ((t > 140) && (t < 2000) && (((t % 100) == 0)))
    {
        for (ThingIndex i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *th = thing_get(i);
            if (!thing_exists(th) || !thing_is_creature(th) || ((th->owner != PLAYER1) && (th->owner != PLAYER2)))
                continue;
            SYNCLOG("Debug menu test: turn %lu: player %d's %s index %d state %d at (%d,%d) health %ld", (unsigned long)t,
                (int)th->owner, thing_model_name(th), (int)i, (int)th->active_state, (int)th->mappos.x.stl.num,
                (int)th->mappos.y.stl.num, (long)th->health);
        }
    }
    if ((t > 240) && ((t % 2000) == 0))
    {
        /* what became of the creatures made for teams without a Heart: each owner's count, its lowest health */
        int n[256] = {0};
        int low[256];
        for (int k = 0; k < 256; k++)
            low[k] = 100;
        for (ThingIndex i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *th = thing_get(i);
            if (!thing_exists(th) || !thing_is_creature(th))
                continue;
            n[th->owner]++;
            const struct CreatureControl *cc = creature_control_get_from_thing(th);
            const long full = max(1L, (long)cc->max_health);
            low[th->owner] = min(low[th->owner], (int)(100L * th->health / full));
        }
        SYNCLOG("Debug menu test: turn %lu creatures: you %d (low %d%%), blue %d (low %d%%), green %d (low %d%%), heroes %d, neutral %d",
            (unsigned long)t, n[PLAYER0], low[PLAYER0], n[PLAYER1], low[PLAYER1], n[PLAYER2], low[PLAYER2], n[PLAYER_GOOD], n[PLAYER_NEUTRAL]);
    }
    struct Thing *heart = find_players_dungeon_heart(my_player_number);
    const struct Dungeon *dungeon = get_my_dungeon();
    switch (t)
    {
    case 40:
        wdb_open = true;
        SYNCLOG("Debug menu test: open; gold %ld, boss phase %d, until %lu (now %lu)", (long)dungeon->total_money_owned,
            (int)game.world_boss_phase, (unsigned long)game.world_boss_until, (unsigned long)game.play_gameturn);
        break;
    case 60:
        wdb_click(WC_Boss);
        if (getenv("KFX_DEBUGMENU_ALLY") != NULL)
        {
            /* (the heartless test: Blue and Green allied with the keeper, so nobody fights the creatures made for them) */
            for (PlayerNumber q = PLAYER1; q <= PLAYER2; q++)
            {
                set_ally_with_player(my_player_number, q, true);
                set_ally_with_player(q, my_player_number, true);
            }
            SYNCLOG("Debug menu test: Blue and Green allied with the keeper");
        }
        break;
    case 70:
        SYNCLOG("Debug menu test: boss phase %d after Start now", (int)game.world_boss_phase);
        break;
    case 80:
        wdb_gold = 5000;
        wdb_click(WC_GoldGive);
        break;
    case 90:
        SYNCLOG("Debug menu test: gold %ld after Give 5000", (long)dungeon->total_money_owned);
        break;
    case 100:
    case 120:
    case 140:
        if (thing_exists(heart))
        {
            wdb_teams_make();
            wdb_team_at = (t == 100) ? 0 : (t == 120) ? 1 : 2;
            wdb_level = (t == 100) ? 12 : (t == 120) ? 5 : 1;
            wdb_kind_at = (t == 100) ? 0 : (t == 120) ? 3 : 7;
            wdb_spawn_at(heart->mappos.x.stl.num + (t - 100) / 10 - 2, heart->mappos.y.stl.num + 6);
        }
        break;
    case 160:
        world_debug_fog_off = true;
        wdb_fog_redraw();
        SYNCLOG("Debug menu test: fog off");
        break;
    case 200:
        world_debug_fog_off = false;
        wdb_fog_redraw();
        wdb_teams_make();
        SYNCLOG("Debug menu test: fog on, %d teams in the list", wdb_nteams);
        for (int i = 0; i < wdb_nteams; i++)
        {
            char nm[48];
            wdb_team_name(wdb_teams[i], nm, sizeof(nm));
            SYNCLOG("Debug menu test: team %d: player %d, %s", i, (int)wdb_teams[i], nm);
        }
        break;
    case 210:
    case 215:
    case 220:
    case 225:
        wdb_click((t == 225) ? WC_TeamPrev : WC_TeamNext);
        {
            char nm[48];
            wdb_team_name(wdb_team(), nm, sizeof(nm));
            SYNCLOG("Debug menu test: team arrow %s: %s", (t == 225) ? "<" : ">", nm);
        }
        break;
    case 240:
        wdb_placing = true;
        SYNCLOG("Debug menu test: placing %s", wdb_kind_name(wdb_kind()));
        break;
    default:
        break;
    }
}

#ifdef __cplusplus
}
#endif
