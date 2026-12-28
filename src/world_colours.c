/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_colours.c
 *     Endless world: the colours each machine shows its player (see world_colours.h). Presentation only: nothing
 *     here is game state, so machines in a network game may show the same keeper in different colours.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_colours.h"

#include <string.h>

#include "world_stream.h"
#include "world_pages.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "dungeon_data.h"
#include "thing_data.h"
#include "thing_list.h"
#include "creature_control.h"
#include "config_cubes.h"
#include "map_data.h"
#include "slab_data.h"
#include "game_legacy.h"
#include "keeperfx.hpp"
#include "config_spritecolors.h"
#include "config_objects.h"
#include "thing_objects.h"
#include "frontmenu_ingame_map.h"
#include "gui_msgs.h"
#include "power_hand.h"
#include "packets.h"
#include "room_data.h"
#include "thing_effects.h"
#include "config_effects.h"
#include "engine_arrays.h"
#include "world_undead.h"
#include "world_crowns.h"
#include "post_inc.h"

/******************************************************************************/
/* Colour palette radial (2026-12-25):
 * - Self is always Red (hue 0 deg, stock 0).
 * - Allies (co-op or Friends) always use Red hues only (335..25 deg, stock 0).
 * - Use all five enemy colours before repeating one. Stock sprites share a colour within a family,
 *   so adjacent enemies need different families even when RGB markers can show different shades. */
#define COLOUR_RED 0
#define COLOUR_BLUE 1
#define COLOUR_GREEN 2
#define COLOUR_YELLOW 3
#define COLOUR_WHITE 4
#define COLOUR_PURPLE 6
#define COLOUR_ORANGE 8
static const unsigned char display_cycle[] = {
    COLOUR_BLUE, COLOUR_GREEN, COLOUR_YELLOW, COLOUR_ORANGE, COLOUR_PURPLE
};
#define DISPLAY_CYCLE_LEN ((int)(sizeof(display_cycle) / sizeof(display_cycle[0])))
static PlayerNumber coop_ally = PLAYER_NONE;

static void hsv_to_rgb(float h_deg, float s, float v, uint8_t *r, uint8_t *g, uint8_t *b)
{
    while (h_deg < 0.0f) h_deg += 360.0f;
    while (h_deg >= 360.0f) h_deg -= 360.0f;
    const float c = v * s;
    const float hp = h_deg / 60.0f;
    int hi = (int)hp;
    float frac = hp - (float)hi;
    if (hi & 1) frac = 1.0f - frac;
    const float x = c * frac;
    const float m = v - c;
    float rf = 0.0f, gf = 0.0f, bf = 0.0f;
    switch (hi % 6)
    {
    case 0: rf = c; gf = x; bf = 0.0f; break;
    case 1: rf = x; gf = c; bf = 0.0f; break;
    case 2: rf = 0.0f; gf = c; bf = x; break;
    case 3: rf = 0.0f; gf = x; bf = c; break;
    case 4: rf = x; gf = 0.0f; bf = c; break;
    default: rf = c; gf = 0.0f; bf = x; break;
    }
    int ri = (int)((rf + m) * 255.0f + 0.5f);
    int gi = (int)((gf + m) * 255.0f + 0.5f);
    int bi = (int)((bf + m) * 255.0f + 0.5f);
    *r = (uint8_t)((ri < 0) ? 0 : (ri > 255 ? 255 : ri));
    *g = (uint8_t)((gi < 0) ? 0 : (gi > 255 ? 255 : gi));
    *b = (uint8_t)((bi < 0) ? 0 : (bi > 255 ? 255 : bi));
}

static void radial_enemy_hsv(int idx, float *h_out, float *s_out, float *v_out)
{
    /* 5 non-Red team families x 3 distinct hue offsets each:
       Blue (regular, azure, indigo) -> Green (regular, teal, lime) ->
       Yellow (regular, gold, lemon) -> Orange (regular, amber, apricot) ->
       Purple (regular, violet, orchid) */
    static const float base_hues[15] = {
        225.0f, 198.0f, 248.0f,  /* Blue team hues */
        130.0f, 164.0f,  96.0f,  /* Green team hues */
         60.0f,  50.0f,  72.0f,  /* Yellow team hues */
         36.0f,  30.0f,  42.0f,  /* Orange team hues (safely clear of Red) */
        280.0f, 264.0f, 308.0f   /* Purple team hues (safely clear of Red) */
    };
    static const float base_sats[15] = {
        0.86f, 0.80f, 0.78f,
        0.84f, 0.80f, 0.84f,
        0.88f, 0.90f, 0.76f,
        0.92f, 0.88f, 0.74f,
        0.80f, 0.74f, 0.76f
    };
    static const float base_vals[15] = {
        0.92f, 0.96f, 0.90f,
        0.88f, 0.90f, 0.92f,
        0.96f, 0.95f, 0.96f,
        0.95f, 0.86f, 0.96f,
        0.92f, 0.94f, 0.92f
    };
    const int team = idx % DISPLAY_CYCLE_LEN;
    if (idx < 15)
    {
        /* The tables group each family's three shades together. */
        const int shade = team * 3 + idx / DISPLAY_CYCLE_LEN;
        *h_out = base_hues[shade];
        *s_out = base_sats[shade];
        *v_out = base_vals[shade];
        return;
    }
    /* Further encounters (16+): cycle through Blue, Green, Yellow, Orange, Purple bands with offset hue/sat/val */
    static const float band_min[5] = {192.0f,  92.0f,  50.0f,  30.0f, 262.0f};
    static const float band_max[5] = {252.0f, 170.0f,  76.0f,  44.0f, 316.0f};
    const int lap = idx / 15;
    float u = (float)(idx + lap * 7) * 0.61803398875f;
    u -= (float)(int)u;
    *h_out = band_min[team] + u * (band_max[team] - band_min[team]);
    *s_out = ((lap & 1) == 0) ? 0.68f : 0.90f;
    *v_out = (((idx >> 1) & 1) == 0) ? 0.82f : 0.96f;
}

static void radial_ally_hsv(int rank, float *h_out, float *s_out, float *v_out)
{
    /* Red hues only, strictly within [335..25 deg] so allies are always Red-family and distinguishable from self (0 deg) */
    static const float ally_hues[6] = {345.0f, 14.0f, 336.0f, 22.0f, 352.0f, 8.0f};
    static const float ally_sats[6] = {0.80f,  0.86f, 0.76f,  0.84f, 0.68f,  0.72f};
    static const float ally_vals[6] = {0.94f,  0.96f, 0.86f,  0.92f, 0.96f,  0.88f};
    *h_out = ally_hues[rank % 6];
    *s_out = ally_sats[rank % 6];
    *v_out = ally_vals[rank % 6];
}

static TbBool is_local_ally(PlayerNumber plyr_idx)
{
    const PlayerNumber me = my_player_number;
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_COUNT) || (plyr_idx == me) ||
        (plyr_idx == PLAYER_GOOD) || (plyr_idx == PLAYER_NEUTRAL) || (plyr_idx == game.neutral_player_num))
        return false;
    return (plyr_idx == coop_ally) || players_are_mutual_allies(me, plyr_idx);
}

static int ally_rank_of(PlayerNumber plyr_idx)
{
    int rank = 0;
    for (PlayerNumber p = 0; p < plyr_idx; p++)
        if (is_local_ally(p))
            rank++;
    return rank;
}

static TbPixel cached_pal[PLAYERS_MAX];
static TbBool cached_pal_valid = false;
static PlayerNumber last_local_plyr = PLAYER_NONE;

static TbPixel nearest_palette_pixel(uint8_t r, uint8_t g, uint8_t b)
{
    int best_i = 132;
    long best_d = 0x7FFFFFFFL;
    for (int i = 1; i < 255; i++)
    {
        const int pr = (int)engine_palette[i * 3 + 0] * 4;
        const int pg = (int)engine_palette[i * 3 + 1] * 4;
        const int pb = (int)engine_palette[i * 3 + 2] * 4;
        const long dr = (long)r - pr, dg = (long)g - pg, db = (long)b - pb;
        const long d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < best_d)
        {
            best_d = d;
            best_i = i;
        }
    }
    return (TbPixel)best_i;
}

/** The keeper a party made the local player's ally: allied both ways and locked (the server's doing). */
static PlayerNumber find_coop_ally(void)
{
    const PlayerNumber me = my_player_number;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if ((p == me) || (p == PLAYER_GOOD) || (p == PLAYER_NEUTRAL) || (p == game.neutral_player_num))
            continue;
        if (players_are_mutual_allies(me, p) && is_player_ally_locked(me, p) && is_player_ally_locked(p, me))
            return p;
    }
    return PLAYER_NONE;
}

#define MET_MAX 1024
static int32_t met_ids[MET_MAX];      /* world_player_identity of each keeper met, in order */
static int met_count = 0;
static TbBool table_on = false;       /* colour_table differs from the stock colours */
static unsigned char colour_table[COLOURS_COUNT];
static unsigned char owner_colours[PLAYERS_MAX]; /* indexed by seat, even if dungeon colours are shared */

static TbBool colours_active(void)
{
    /* nobody looks at a dedicated server's screen: its scan of every loaded slab was for nothing (audit 2026-11-21) */
    return world_mode_active() && !netstate_dedicated() && (my_player_number < PLAYERS_COUNT) &&
        (my_player_number != PLAYER_GOOD) && (my_player_number != PLAYER_NEUTRAL);
}

static int met_index(int32_t id)
{
    for (int i = 0; i < met_count; i++)
        if (met_ids[i] == id)
            return i;
    return -1;
}

/* the turn each keeper was first seen defeated (0: not defeated), for the player panel */
static GameTurn defeated_turn[PLAYERS_MAX];
#define PANEL_DEFEATED_TURNS 2400 /* a defeated keeper leaves the player panel 2 minutes after its defeat */
#define DEFEAT_WATCH_TURNS 64     /* the defeats a machine sees in its first turns of a world (a load, a join) are old */
static int defeat_watch;

void world_colours_reset(void)
{
    memset(defeated_turn, 0, sizeof(defeated_turn));
    defeat_watch = 0;
    met_count = 0;
    table_on = false;
    cached_pal_valid = false;
    last_local_plyr = PLAYER_NONE;
    coop_ally = PLAYER_NONE;
    for (int c = 0; c < COLOURS_COUNT; c++)
        colour_table[c] = (unsigned char)c;
}

TbBool world_display_colour_rgb(PlayerNumber plyr_idx, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (world_crown_colour(plyr_idx)) return false;
    if (!colours_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_COUNT) || undead_keeper(plyr_idx))
        return false;
    if (plyr_idx == my_player_number)
    {
        *r = 220; *g = 28; *b = 28;
        return true;
    }
    if ((plyr_idx == PLAYER_GOOD) || (plyr_idx == PLAYER_NEUTRAL) || (plyr_idx == game.neutral_player_num))
        return false;
    if (is_local_ally(plyr_idx))
    {
        float h, s, v;
        radial_ally_hsv(ally_rank_of(plyr_idx), &h, &s, &v);
        hsv_to_rgb(h, s, v, r, g, b);
        return true;
    }
    const int i = met_index(world_player_identity(plyr_idx));
    if (i < 0)
        return false;
    float h, s, v;
    radial_enemy_hsv(i, &h, &s, &v);
    hsv_to_rgb(h, s, v, r, g, b);
    return true;
}

unsigned char world_display_colour(PlayerNumber plyr_idx)
{
    if (world_crown_colour(plyr_idx)) return world_crown_colour(plyr_idx);
    if (undead_keeper(plyr_idx))
        return 7;
    if (!colours_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_COUNT))
        return get_player_color_idx(plyr_idx);
    if (plyr_idx == my_player_number)
        return COLOUR_RED;
    if ((plyr_idx == PLAYER_GOOD) || (plyr_idx == PLAYER_NEUTRAL) || (plyr_idx == game.neutral_player_num))
        return get_player_color_idx(plyr_idx);
    if (is_local_ally(plyr_idx))
        return COLOUR_RED; /* red hues are only for self and allies */
    const int i = met_index(world_player_identity(plyr_idx));
    if (i < 0)
        return COLOUR_WHITE; /* Unmet keeper. Neutral cycles on flowers and is red on the room palette. */
    return display_cycle[i % DISPLAY_CYCLE_LEN];
}

unsigned char world_display_palette_colour(PlayerNumber plyr_idx)
{
    if (!colours_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || undead_keeper(plyr_idx))
        return player_room_colours[world_display_colour(plyr_idx)];
    if (cached_pal_valid && last_local_plyr == my_player_number)
        return cached_pal[plyr_idx];
    uint8_t r, g, b;
    if (world_display_colour_rgb(plyr_idx, &r, &g, &b))
        return nearest_palette_pixel(r, g, b);
    return player_room_colours[world_display_colour(plyr_idx)];
}

static void refresh_table(void)
{
    unsigned char before[COLOURS_COUNT];
    memcpy(before, colour_table, sizeof(before));
    const TbBool was_on = table_on;
    for (int c = 0; c < COLOURS_COUNT; c++)
        colour_table[c] = (unsigned char)c;
    table_on = colours_active();
    if (!table_on)
        return;
    /* a true colour belongs to the player that has it (dungeon->color_idx), the first one when shared: the local
       player first, then its ally */
    TbBool done[COLOURS_COUNT];
    memset(done, 0, sizeof(done));
    const PlayerNumber first[2] = {my_player_number, coop_ally};
    for (int k = 0; k < 2; k++)
    {
        if ((first[k] < 0) || (first[k] >= PLAYERS_COUNT))
            continue;
        const unsigned char c = get_player_color_idx(first[k]);
        if ((c >= COLOURS_COUNT) || done[c])
            continue;
        done[c] = true;
        colour_table[c] = world_display_colour(first[k]);
    }
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        const unsigned char c = get_player_color_idx(p);
        if ((c >= COLOURS_COUNT) || done[c])
            continue;
        done[c] = true;
        colour_table[c] = world_display_colour(p);
    }
    /* cache nearest 8-bit palette pixel per player for minimap/parchment/bars */
    TbPixel prev_pal[PLAYERS_MAX];
    const TbBool had_pal = cached_pal_valid;
    if (had_pal)
        memcpy(prev_pal, cached_pal, sizeof(prev_pal));
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        owner_colours[p] = p < PLAYERS_COUNT ? world_display_colour(p) : COLOUR_WHITE;
        uint8_t r, g, b;
        if (p < PLAYERS_COUNT && world_display_colour_rgb(p, &r, &g, &b))
            cached_pal[p] = nearest_palette_pixel(r, g, b);
        else
            cached_pal[p] = player_room_colours[owner_colours[p]];
    }
    cached_pal_valid = true;
    /* the minimap's player colours follow */
    const TbBool seat_changed = (last_local_plyr != my_player_number);
    last_local_plyr = my_player_number;
    if (seat_changed || (was_on != table_on) || (memcmp(before, colour_table, sizeof(before)) != 0) ||
        !had_pal || (memcmp(prev_pal, cached_pal, sizeof(prev_pal)) != 0))
        setup_panel_colors();
}

unsigned char world_display_colour_of_colour(unsigned char colour_idx)
{
    if (!table_on || (colour_idx >= COLOURS_COUNT))
        return colour_idx;
    return colour_table[colour_idx];
}

unsigned short world_display_cube(unsigned short cube_id, MapSubtlCoord x, MapSubtlCoord y)
{
    if (!table_on)
        return cube_id;
    const struct CubeConfigStats *cube = get_cube_model_stats(cube_id);
    if ((cube->ownershipGroup == 0) || (cube->ownershipGroup >= CUBE_OWNERSHIP_GROUPS) || (cube->owner < 0) ||
        (cube->owner >= COLOURS_COUNT))
        return cube_id;
    /* The cube records a colour, not a seat. Use the slab when that colour
       belongs to its keeper. Decorative or borrowed cubes retain their mapping. */
    unsigned char shown = colour_table[(unsigned char)cube->owner];
    const PlayerNumber owner = slabmap_owner(get_slabmap_for_subtile(x, y));
    if (owner >= 0 && owner < PLAYERS_COUNT && get_player_color_idx(owner) == cube->owner)
        shown = owner_colours[owner];
    if (shown == (unsigned char)cube->owner)
        return cube_id;
    const unsigned short other = game.conf.cube_conf.cube_bits[cube->ownershipGroup][shown];
    return (other != 0) ? other : cube_id;
}

/** The keepers of open whose creatures the local player can see. From the creature list, which every machine has: a
 *  joined machine's keepers' own lists can be empty, and a keeper whose creatures came from far away (a raid) stayed
 *  nobody's, with no health flower over them (2026-12-14, the user: "There is a bug with the health flowers from team
 *  colors after Green. They do not show up."). A keeper's seat need not be in use: its creatures can outlive it. */
static PlayerBitFlags creatures_seen(PlayerBitFlags open)
{
    PlayerBitFlags found = pmask_none();
    if (!pmask_any(open))
        return found;
    long i = game.thing_lists[TngList_Creatures].index;
    long guard = 0;
    while ((i > 0) && (guard++ < THINGS_COUNT))
    {
        const struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        const PlayerNumber o = thing->owner;
        if ((o < 0) || (o >= PLAYERS_COUNT) || !pmask_has(open, o) || pmask_has(found, o))
            continue;
        if (thing_revealed(thing, my_player_number))
            pmask_add(&found, o);
    }
    return found;
}

/** Has the local player met this keeper (its colour shows)? Always outside endless worlds. */
TbBool world_player_met(PlayerNumber plyr_idx)
{
    if (!colours_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_COUNT) || (plyr_idx == my_player_number)
     || (plyr_idx == PLAYER_GOOD) || (plyr_idx == PLAYER_NEUTRAL) || (plyr_idx == game.neutral_player_num))
        return true;
    return met_index(world_player_identity(plyr_idx)) >= 0;
}

/** Is this keeper in the player panel? A defeated one leaves it 2 minutes after its defeat (endless worlds). */
TbBool world_player_listed(PlayerNumber plyr_idx)
{
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || (plyr_idx == my_player_number))
        return true;
    return (defeated_turn[plyr_idx] == 0) || ((GameTurnDelta)(game.play_gameturn - defeated_turn[plyr_idx]) < PANEL_DEFEATED_TURNS);
}

/** A keeper's defeat, on every machine (2026-11-07): the dead face, then "<nickname> was defeated!". */
static void announce_defeat(PlayerNumber plyr_idx)
{
    if ((plyr_idx == PLAYER_GOOD) || (plyr_idx == PLAYER_NEUTRAL) || (plyr_idx == game.neutral_player_num) || !player_is_keeper(plyr_idx))
        return;
    const struct PlayerInfo *player = get_player(plyr_idx);
    if (player->player_name[0] != '\0')
        message_add_fmt(MsgType_Player, plyr_idx, world_text("%s was defeated!"), player->player_name);
    else
        message_add_fmt(MsgType_Player, plyr_idx, world_text("Keeper %d was defeated!"), (int)plyr_idx + 1);
}

static void track_defeats(void)
{
    const TbBool news = (defeat_watch >= DEFEAT_WATCH_TURNS);
    if (!news)
        defeat_watch++;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        /* only the players this world has (9, or 16 with players 10-15) */
        const TbBool defeated = (p < PLAYERS_COUNT) && player_exists(get_player(p)) && (get_player(p)->victory_state == VicS_LostLevel);
        if (!defeated)
            defeated_turn[p] = 0;
        else if (defeated_turn[p] == 0)
        {
            defeated_turn[p] = (game.play_gameturn != 0) ? game.play_gameturn : 1;
            if (news)
                announce_defeat(p);
        }
    }
}

void world_colours_turn(void)
{
    if (world_mode_active())
        track_defeats();
    if (!colours_active())
    {
        if (table_on)
            refresh_table();
        return;
    }
    if ((game.play_gameturn % 8) != 0 && my_player_number == last_local_plyr)
    {
        if (!table_on)
            refresh_table();
        return;
    }
    {
        const PlayerNumber ally = find_coop_ally();
        if (ally != coop_ally)
        {
            coop_ally = ally;
            if (ally != PLAYER_NONE)
                SYNCLOG("World colours: player %d's allied keeper is player %d, shown in a red shade", (int)my_player_number, (int)ally);
            else
                SYNCLOG("World colours: player %d has no allied keeper any more", (int)my_player_number);
        }
    }
    /* the keepers not met yet: by a creature of theirs seen (any seat), or by their ground (the seats in use) */
    PlayerBitFlags unmet = pmask_none();
    PlayerBitFlags open = pmask_none();
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if ((p == my_player_number) || (p == PLAYER_GOOD) || (p == PLAYER_NEUTRAL) || (p == game.neutral_player_num))
            continue;
        if (met_index(world_player_identity(p)) >= 0)
            continue;
        pmask_add(&unmet, p);
        if (player_exists(get_player(p)))
            pmask_add(&open, p);
    }
    PlayerBitFlags found = creatures_seen(unmet);
    /* their ground: a slab of theirs whose centre the local player has seen */
    if (pmask_any(pmask_andnot(open, found)))
    {
        const int mine = my_player_number;
        if (world_paged)
        {
            for (struct WorldPage *pg = wp_first(); (pg != NULL) && (pmask_any(pmask_andnot(open, found))); pg = pg->next)
            {
                for (int i = 0; i < WP_CHUNK_SLAB_CELLS; i++)
                {
                    const PlayerNumber o = slabmap_owner(&pg->slab[i]);
                    if ((o < 0) || (o >= PLAYERS_COUNT) || !pmask_has(pmask_andnot(open, found), o))
                        continue;
                    const int sx = i % WP_CHUNK_SLABS, sy = i / WP_CHUNK_SLABS;
                    int centre = (sy * STL_PER_SLB + 1) * WP_CHUNK_STL + sx * STL_PER_SLB + 1;
                    if (pmask_has(wp_visibility(pg, centre), mine))
                        pmask_add(&found, o);
                }
            }
        } else
        {
            for (MapSlabCoord sy = 0; (sy < game.map_tiles_y) && (pmask_any(pmask_andnot(open, found))); sy++)
            {
                for (MapSlabCoord sx = 0; sx < game.map_tiles_x; sx++)
                {
                    const PlayerNumber o = slabmap_owner(get_slabmap_block(sx, sy));
                    if ((o < 0) || (o >= PLAYERS_COUNT) || !pmask_has(pmask_andnot(open, found), o))
                        continue;
                    if (subtile_revealed(slab_subtile_center(sx), slab_subtile_center(sy), my_player_number))
                        pmask_add(&found, o);
                }
            }
        }
    }
    /* met now, in player order */
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (met_count < MET_MAX); p++)
    {
        if (!pmask_has(found, p))
            continue;
        met_ids[met_count++] = world_player_identity(p);
        SYNCLOG("World colours: player %d met %s, shown as colour %d", (int)my_player_number,
            player_code_name(p), (int)world_display_colour(p));
    }
    refresh_table();
}

/** Test hook (KFX_NET_TESTSAY "#drop"): on this machine, can the local player drop a creature on its ally's floor (the
 *  hand's box is green there)? */
void world_colours_test_drop(void)
{
    const struct Thing *heartng = find_players_dungeon_heart(coop_ally);
    if ((coop_ally == PLAYER_NONE) || !thing_exists(heartng))
    {
        SYNCLOG("World co-op test (this machine): player %d has no ally's heart in sight (ally %d)", (int)my_player_number, (int)coop_ally);
        return;
    }
    const MapSlabCoord sx = subtile_slab(heartng->mappos.x.stl.num) - 3, sy = subtile_slab(heartng->mappos.y.stl.num);
    const struct Thing *held = get_first_thing_in_power_hand(get_my_player());
    SYNCLOG("World co-op test (this machine): player %d sees ally %d's floor: %d; with %s in the hand the box there is %s",
        (int)my_player_number, (int)coop_ally, (int)subtile_revealed(slab_subtile_center(sx), slab_subtile_center(sy), my_player_number),
        thing_is_creature(held) ? "a creature" : (thing_exists(held) ? "a thing" : "nothing"),
        can_drop_thing_here(slab_subtile_center(sx), slab_subtile_center(sy), my_player_number, 0) ? "green" : "red");
}

void world_colours_test_meet(PlayerNumber plyr_idx)
{
    if ((met_index(world_player_identity(plyr_idx)) < 0) && (met_count < MET_MAX))
    {
        met_ids[met_count++] = world_player_identity(plyr_idx);
        SYNCLOG("World colours (test): player %d met %s, shown as colour %d", (int)my_player_number,
            player_code_name(plyr_idx), (int)world_display_colour(plyr_idx));
    }
    refresh_table();
}

/** Test hook (KFX_NET_TESTSAY "#grab"): the local player picks up its first imp. */
void world_colours_test_grab(void)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(my_player_number);
    const struct Thing *imp = dungeon_invalid(dungeon) ? INVALID_THING : thing_get(dungeon->digger_list_start);
    if (!thing_exists(imp))
    {
        SYNCLOG("World co-op test (this machine): player %d has no imp to pick up", (int)my_player_number);
        return;
    }
    set_players_packet_action(get_my_player(), PckA_UsePwrHandPick, imp->index, 0, 0, 0);
    SYNCLOG("World co-op test (this machine): player %d picks up its imp %d", (int)my_player_number, (int)imp->index);
}

/* (2026-12-12, a joined game: "their dungeon aura is shown in the colours of join order", then "the claiming tile
   effect that is in the wrong color") effect elements that come one a keeper colour (a room's edge flames, an Imp's
   claiming and reinforcing sparkles, a new Imp's puff, the ball puffs, the Heart's twinkles and lightning) are made by
   the world's machine in their keeper's own colour; here they show in the colour this machine shows that keeper in,
   as its rooms' flags do. The colour comes from the element's own model (its place in its family). */
#define WC_FX_COLOURS 9

/** The element a colour's effect makes (an effect that makes a single kind), or TngEffElm_None. */
static ThingModel wc_effect_element(ThingModel effmodel)
{
    if (effmodel <= 0)
        return TngEffElm_None;
    const struct EffectConfigStats *est = get_effect_model_stats(effmodel);
    if ((est == NULL) || (est->kind_min <= 0) || (est->kind_min != est->kind_max))
        return TngEffElm_None;
    return est->kind_min;
}

/** Family f's element of colour c (TngEffElm_None: none). */
static ThingModel wc_family_element(int f, int c)
{
    switch (f)
    {
    case 0: return room_effect_elements[c];
    case 1: return birth_effect_element[c];
    case 2: return twinkle_eff_elements[c];
    case 3: return lightning_spangles[c];
    case 4: return wc_effect_element(imp_spangle_effects[c]);
    case 5: return wc_effect_element(ball_puff_effects[c]);
    default: return TngEffElm_None;
    }
}
#define WC_FX_FAMILIES 6

static unsigned short world_colour_effect_element_sprite(const struct Thing *thing)
{
    if ((thing->owner == game.neutral_player_num) || (thing->owner >= PLAYERS_COUNT) ||
        (thing->owner == PLAYER_GOOD))
        return thing->anim_sprite;
    for (int f = 0; f < WC_FX_FAMILIES; f++)
    {
        for (int c = 0; c < WC_FX_COLOURS; c++)
        {
            const ThingModel m = wc_family_element(f, c);
            if ((m == TngEffElm_None) || (thing->model != m))
                continue;
            /* The family identifies the effect. Several keepers can share its source colour. */
            const unsigned char shown = world_display_colour(thing->owner);
            if ((shown == c) || (shown >= WC_FX_COLOURS))
                return thing->anim_sprite;
            const ThingModel to = wc_family_element(f, shown);
            if ((to == TngEffElm_None) || (to == m))
                return thing->anim_sprite;
            const struct EffectElementConfigStats *eest = get_effect_element_model_stats(to);
            return ((eest != NULL) && (eest->sprite_idx != 0)) ? (unsigned short)get_td_animation_sprite(eest->sprite_idx) :
                thing->anim_sprite;
        }
    }
    return thing->anim_sprite;
}

unsigned short world_display_thing_sprite(const struct Thing *thing)
{
    if (!table_on)
        return thing->anim_sprite;
    if (thing->class_id == TCls_EffectElem)
        return world_colour_effect_element_sprite(thing);
    if (thing->class_id != TCls_Object)
        return thing->anim_sprite;
    if (thing->owner >= PLAYERS_COUNT)
        return thing->anim_sprite;
    if (thing->model == ObjMdl_CTAEnsign)
    {
        /* The banner changes animation as it appears, waves and leaves. */
        const unsigned char source = get_player_color_idx(thing->owner);
        const unsigned char shown = world_display_colour(thing->owner);
        if (source >= COLOURS_COUNT || shown >= COLOURS_COUNT || source == shown)
            return thing->anim_sprite;
        const struct CallToArmsGraphics *from = &call_to_arms_graphics[source];
        const struct CallToArmsGraphics *to = &call_to_arms_graphics[shown];
        int anim = 0;
        if (thing->anim_sprite == get_td_animation_sprite(from->birth_anim_idx))
            anim = to->birth_anim_idx;
        else if (thing->anim_sprite == get_td_animation_sprite(from->alive_anim_idx))
            anim = to->alive_anim_idx;
        else if (thing->anim_sprite == get_td_animation_sprite(from->leave_anim_idx))
            anim = to->leave_anim_idx;
        return anim > 0 ? get_td_animation_sprite(anim) : thing->anim_sprite;
    }
    const ThingModel base = get_coloured_object_base_model(thing->model);
    if (base == 0)
        return thing->anim_sprite;
    const unsigned char shown = world_display_colour(thing->owner);
    if (shown >= COLOURS_COUNT)
        return thing->anim_sprite;
    const ThingModel model = get_coloured_object_model_for_colour(base, shown);
    if ((model <= 0) || (model == thing->model))
        return thing->anim_sprite;
    const struct ObjectConfigStats *objst = get_object_model_stats(model);
    return (objst->sprite_anim_idx != 0) ? get_td_animation_sprite(objst->sprite_anim_idx) : thing->anim_sprite;
}
