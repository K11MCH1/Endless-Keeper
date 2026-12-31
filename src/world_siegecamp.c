/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_siegecamp.c
 *     Endless worlds: the camps a Siege makes round a dungeon it couldn't get into (see world_siegecamp.h).
 * @par Purpose:
 *     At the dawn after a Siege (world_daynight.c, dn_siege_settle), each group that found no way to the heart gets a
 *     camp: an 11x11 box of the heroes' fortified walls round their floor, a Lair and a Hatchery, one way in on the side
 *     facing the heart. The camps stand on one side or one corner of the dungeon (one of eight directions, seeded), in an
 *     arc round the heart, each at least SC_WALL_DIST slabs from any ground of the keeper's, SC_GAP apart, only on rock,
 *     earth, gold and unclaimed floor (nobody's rooms or walls, no water, lava or gems, no outpost's place). The group's
 *     heroes go into it in a puff of smoke; its Tunneller digs no more.
 *
 *     In the camp they amble about. Every SC_CHECK_TURNS a camp looks whether one of its heroes can walk to the heart
 *     (the creature's own path finding; the user, 2026-12-09: "Doors let them in". A keeper's door, locked or not, is a
 *     way through to heroes, as it is to every enemy in the game: they break it on the way. Only a secret door the heroes
 *     haven't found is a wall to them, as everywhere); when it can, the camp's heroes go for
 *     the heart as a raid does (they fight what they meet); when the way is shut again, they go back to their camp. A
 *     camp none of whose heroes is left (seen when its ground is loaded) is beaten: its walls and rooms stay, nobody's
 *     camp any more.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_siegecamp.h"

#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "world_stream.h"
#include "world_outpost.h"
#include "world_colours.h"
#include "game_legacy.h"
#include "game_merge.h"
#include "server_admin.h"
#include "player_data.h"
#include "player_instances.h"
#include "dungeon_data.h"
#include "slab_data.h"
#include "map_data.h"
#include "map_blocks.h"
#include "room_data.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_creature.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "thing_effects.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_states_hero.h"
#include "creature_groups.h"
#include "config_creature.h"
#include "config_crtrstates.h"
#include "config_terrain.h"
#include "config_effects.h"
#include "light_data.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
TbBool good_creature_setup_task_in_dungeon(struct Thing *creatng, PlayerNumber target_plyr_idx); /* creature_states_hero.c */

#define SC_MAX 64               /* camps in the world at most */
#define SC_N 11                 /* a camp's box: its walls round 9x9 slabs of floor */
#define SC_GAP 5                /* slabs between two camps at least */
#define SC_SPACING (SC_N + SC_GAP) /* the arc between two camps' middles */
#define SC_WALL_DIST 20         /* the user: "at least 20 slabs away from their walls" (any ground of the keeper's) */
#define SC_REACH 105            /* the ground looked at round the heart (the raids' landing search: read ahead by day) */
#define SC_SPREAD 1.2           /* radians a camp is turned at most from the side's middle (the camps stay on a side) */
#define SC_TALLY_REACH 160      /* a camp's hero belongs to the nearest camp this many slabs off at most (one on its way:
                                   anywhere in the dungeon) */
#define SC_CHECK_TURNS 64       /* how often a camp looks for a way to the heart */

struct SiegeCamp {
    uint8_t used, plyr, open, heroes; /* heroes: as counted last (logs, tests) */
    int32_t day;                      /* the world's day it was made */
    int64_t wx, wy;                   /* world slab of its box's top-left corner */
    int8_t ex, ey;                    /* its way in, from that corner */
    GameTurn made;                    /* (not saved: after a load, the turn of the load) */
};

static struct SiegeCamp sc[SC_MAX];
static int sc_tally[SC_MAX];
static ThingIndex sc_probe[SC_MAX];

struct ScRng {
    uint64_t s;
};

static uint64_t sc_mix(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

static int sc_rand(struct ScRng *r, int n)
{
    r->s = sc_mix(r->s);
    return (n > 0) ? (int)(r->s % (uint64_t)n) : 0;
}

/******************************************************************************/
/* the heroes */

static unsigned char sc_mark(const struct Thing *thing)
{
    if (!world_endless_active() || thing_is_invalid(thing) || (thing->class_id != TCls_Creature) || (thing->owner != PLAYER_GOOD))
        return 0;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    return creature_control_invalid(cctrl) ? 0 : cctrl->party.original_objective;
}

TbBool world_siegecamp_hero(const struct Thing *thing)
{
    const unsigned char m = sc_mark(thing);
    return (m == WORLD_CAMP_WAIT) || (m == WORLD_CAMP_MARCH);
}

TbBool world_siegecamp_hidden(const struct Thing *thing)
{
    return sc_mark(thing) == WORLD_CAMP_WAIT;
}

/** A camp's box in engine slabs (whether loaded or not). */
static TbBool sc_box(int c, MapSlabCoord *x0, MapSlabCoord *y0)
{
    if (world_engine_slab_unloaded(sc[c].wx, sc[c].wy, x0, y0))
        return true;
    return world_engine_slab(sc[c].wx, sc[c].wy, x0, y0);
}

static TbBool sc_live(MapSlabCoord x, MapSlabCoord y)
{
    if ((x < 1) || (y < 1) || (x >= game.map_tiles_x - 1) || (y >= game.map_tiles_y - 1))
        return false;
    return !slabmap_block_invalid(get_slabmap_block(x, y));
}

static TbBool sc_box_loaded(MapSlabCoord x0, MapSlabCoord y0)
{
    return sc_live(x0, y0) && sc_live(x0 + SC_N - 1, y0) && sc_live(x0, y0 + SC_N - 1) && sc_live(x0 + SC_N - 1, y0 + SC_N - 1);
}

/** The camp this hero belongs to: the nearest one (SC_TALLY_REACH slabs at most); -1 none. */
static int sc_nearest(const struct Thing *thing)
{
    int64_t wx, wy;
    world_slab_to_world(subtile_slab(thing->mappos.x.stl.num), subtile_slab(thing->mappos.y.stl.num), &wx, &wy);
    int best = -1;
    int64_t bd = 0;
    for (int c = 0; c < SC_MAX; c++)
    {
        if (!sc[c].used)
            continue;
        const int64_t dx = wx - (sc[c].wx + SC_N / 2), dy = wy - (sc[c].wy + SC_N / 2);
        const int64_t d = max(llabs(dx), llabs(dy));
        if ((d <= SC_TALLY_REACH) && ((best < 0) || (d < bd)))
        {
            best = c;
            bd = d;
        }
    }
    return best;
}

static TbBool sc_in_box(const struct Thing *thing, MapSlabCoord x0, MapSlabCoord y0)
{
    const MapSlabCoord x = subtile_slab(thing->mappos.x.stl.num), y = subtile_slab(thing->mappos.y.stl.num);
    return (x > x0) && (y > y0) && (x < x0 + SC_N - 1) && (y < y0 + SC_N - 1);
}

static TbBool sc_fighting(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    return !creature_control_invalid(cctrl) && (cctrl->combat_flags != 0);
}

/** Every hero of the heroes' lists (creatures and diggers) once. */
static int sc_heroes(ThingIndex *out, int max_out)
{
    struct Dungeon *heroes = get_players_num_dungeon(PLAYER_GOOD);
    if (dungeon_invalid(heroes))
        return 0;
    int n = 0;
    const ThingIndex lists[2] = {heroes->creatr_list_start, heroes->digger_list_start};
    for (int l = 0; l < 2; l++)
    {
        long guard = 0;
        for (ThingIndex i = lists[l]; (i > 0) && (guard++ < CREATURES_COUNT);)
        {
            struct Thing *thing = thing_get(i);
            struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            if (thing_is_invalid(thing) || creature_control_invalid(cctrl))
                break;
            i = cctrl->players_next_creature_idx;
            if ((n < max_out) && world_siegecamp_hero(thing) && !creature_is_dying(thing))
                out[n++] = thing->index;
        }
    }
    return n;
}

/******************************************************************************/
/* where the camps go */

static TbBool sc_kind_ok(uint8_t k)
{
    return (k == SlbT_ROCK) || (k == SlbT_EARTH) || (k == SlbT_TORCHDIRT) || (k == SlbT_GOLD) || (k == SlbT_PATH);
}

struct ScArea {
    MapSlabCoord x1, y1;
    int w, h;
    uint8_t *kind, *mine;
    uint16_t *dist; /* slabs to the nearest ground of the keeper's (chessboard) */
};

static void sc_area_free(struct ScArea *a)
{
    free(a->kind);
    free(a->mine);
    free(a->dist);
    a->kind = a->mine = NULL;
    a->dist = NULL;
}

static TbBool sc_area_read(PlayerNumber p, MapSlabCoord hx, MapSlabCoord hy, struct ScArea *a)
{
    memset(a, 0, sizeof(*a));
    a->x1 = hx - SC_REACH;
    a->y1 = hy - SC_REACH;
    a->w = a->h = 2 * SC_REACH + 1;
    const size_t cells = (size_t)a->w * a->h;
    a->kind = (uint8_t *)malloc(cells);
    a->mine = (uint8_t *)malloc(cells);
    a->dist = (uint16_t *)malloc(cells * sizeof(uint16_t));
    if ((a->kind == NULL) || (a->mine == NULL) || (a->dist == NULL) ||
        !world_read_slab_box(a->x1, a->y1, a->x1 + a->w - 1, a->y1 + a->h - 1, a->kind, a->mine, p))
    {
        sc_area_free(a);
        return false;
    }
    /* the distance to the keeper's ground: two passes (chessboard) */
    for (size_t c = 0; c < cells; c++)
        a->dist[c] = a->mine[c] ? 0 : 0xFFFF;
    for (int y = 0; y < a->h; y++)
        for (int x = 0; x < a->w; x++)
        {
            uint16_t *d = &a->dist[(size_t)y * a->w + x];
            if ((x > 0) && (d[-1] + 1 < *d)) *d = d[-1] + 1;
            if (y > 0)
            {
                const uint16_t *u = d - a->w;
                if (u[0] + 1 < *d) *d = u[0] + 1;
                if ((x > 0) && (u[-1] + 1 < *d)) *d = u[-1] + 1;
                if ((x < a->w - 1) && (u[1] + 1 < *d)) *d = u[1] + 1;
            }
        }
    for (int y = a->h - 1; y >= 0; y--)
        for (int x = a->w - 1; x >= 0; x--)
        {
            uint16_t *d = &a->dist[(size_t)y * a->w + x];
            if ((x < a->w - 1) && (d[1] + 1 < *d)) *d = d[1] + 1;
            if (y < a->h - 1)
            {
                const uint16_t *b = d + a->w;
                if (b[0] + 1 < *d) *d = b[0] + 1;
                if ((x > 0) && (b[-1] + 1 < *d)) *d = b[-1] + 1;
                if ((x < a->w - 1) && (b[1] + 1 < *d)) *d = b[1] + 1;
            }
        }
    return true;
}

static TbBool sc_overlaps(MapSlabCoord x0, MapSlabCoord y0, const MapSlabCoord *bx, const MapSlabCoord *by, int nb)
{
    for (int k = 0; k < nb; k++)
        if ((x0 < bx[k] + SC_N + SC_GAP) && (bx[k] < x0 + SC_N + SC_GAP) && (y0 < by[k] + SC_N + SC_GAP) &&
            (by[k] < y0 + SC_N + SC_GAP))
            return true;
    int64_t wx0, wy0;
    world_slab_to_world(x0, y0, &wx0, &wy0);
    for (int c = 0; c < SC_MAX; c++)
        if (sc[c].used && (wx0 < sc[c].wx + SC_N + SC_GAP) && (sc[c].wx < wx0 + SC_N + SC_GAP) &&
            (wy0 < sc[c].wy + SC_N + SC_GAP) && (sc[c].wy < wy0 + SC_N + SC_GAP))
            return true;
    return false;
}

/** May a camp's box stand at (x0, y0)? Its nearest distance to the keeper's ground in *near. */
static TbBool sc_box_ok(const struct ScArea *a, MapSlabCoord x0, MapSlabCoord y0, const MapSlabCoord *bx,
    const MapSlabCoord *by, int nb, int *near)
{
    const int lx0 = x0 - a->x1, ly0 = y0 - a->y1;
    /* inside the ground read, SC_WALL_DIST in (a ground of the keeper's past the edge would be unseen) */
    if ((lx0 < SC_WALL_DIST) || (ly0 < SC_WALL_DIST) || (lx0 + SC_N > a->w - SC_WALL_DIST) || (ly0 + SC_N > a->h - SC_WALL_DIST))
        return false;
    if ((x0 < 2) || (y0 < 2) || (x0 + SC_N >= game.map_tiles_x - 2) || (y0 + SC_N >= game.map_tiles_y - 2))
        return false;
    int nearest = 0xFFFF;
    for (int y = 0; y < SC_N; y++)
        for (int x = 0; x < SC_N; x++)
        {
            const size_t c = (size_t)(ly0 + y) * a->w + (size_t)(lx0 + x);
            if (!sc_kind_ok(a->kind[c]) || (a->dist[c] < SC_WALL_DIST))
                return false;
            nearest = min(nearest, (int)a->dist[c]);
        }
    if (sc_overlaps(x0, y0, bx, by, nb))
        return false;
    int64_t wx0, wy0;
    world_slab_to_world(x0, y0, &wx0, &wy0);
    if (world_outpost_in_box(wx0, wy0, wx0 + SC_N - 1, wy0 + SC_N - 1))
        return false;
    *near = nearest;
    return true;
}

static const char *const sc_dir_names[8] = {"east", "south-east", "south", "south-west", "west", "north-west", "north",
    "north-east"};

/** The camps' places: in an arc round the heart on side or corner dir (0 east, then clockwise in 45 degrees), each as
 *  near the dungeon as it may stand. found[k]: camp k has a place (bx, by: its box's corner; nearv: its distance). */
static int sc_find(const struct ScArea *a, MapSlabCoord hx, MapSlabCoord hy, int dir, int n, MapSlabCoord *bx,
    MapSlabCoord *by, int *nearv, uint8_t *found)
{
    const double theta0 = dir * (3.14159265358979 / 4.0);
    MapSlabCoord pbx[64], pby[64];
    int np = 0, nfound = 0;
    for (int k = 0; k < n; k++)
    {
        found[k] = 0;
        const double o = k - (n - 1) / 2.0;
        for (int r = SC_N; (r <= SC_REACH) && !found[k]; r++)
        {
            for (int j = 0; (j < 5) && !found[k]; j++)
            {
                /* the side's middle, the camp's place in the arc (SC_SPACING apart at this distance), a little either way
                   when that won't do */
                double turn = o * SC_SPACING / r + ((j + 1) / 2) * ((j % 2) ? 4.0 : -4.0) / r;
                if (turn > SC_SPREAD) turn = SC_SPREAD;
                if (turn < -SC_SPREAD) turn = -SC_SPREAD;
                const double th = theta0 + turn;
                const MapSlabCoord cx = hx + (MapSlabCoord)lround(r * cos(th)), cy = hy + (MapSlabCoord)lround(r * sin(th));
                const MapSlabCoord x0 = cx - SC_N / 2, y0 = cy - SC_N / 2;
                int near = 0;
                if (sc_box_ok(a, x0, y0, pbx, pby, np, &near))
                {
                    found[k] = 1;
                    bx[k] = x0;
                    by[k] = y0;
                    nearv[k] = near;
                    if (np < 64)
                    {
                        pbx[np] = x0;
                        pby[np] = y0;
                        np++;
                    }
                    nfound++;
                }
            }
        }
    }
    return nfound;
}

/******************************************************************************/
/* making a camp */

static void sc_place(SlabKind kind, MapSlabCoord x, MapSlabCoord y)
{
    place_slab_type_on_map(kind, slab_subtile_center(x), slab_subtile_center(y), PLAYER_GOOD, 0);
}

/** The 3x3 room whose corner is (x0, y0): each of its slabs joined to it (create_room takes one slab, and links it to
 *  the room beside it; as a chunk's rooms are made when it loads). */
static void sc_room(MapSlabCoord x0, MapSlabCoord y0)
{
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 3; x++)
        {
            const struct SlabMap *slb = get_slabmap_block(x0 + x, y0 + y);
            const RoomKind rkind = slab_corresponding_room(slb->kind);
            if ((rkind <= 0) || (slb->room_index != 0))
                continue;
            struct Room *room = create_room(PLAYER_GOOD, rkind, slab_subtile_center(x0 + x), slab_subtile_center(y0 + y));
            if (!room_is_invalid(room))
                do_room_integration(room);
        }
}

/** The camp's walls, floor, Lair and Hatchery; its way in on the side facing the heart (ex, ey: from the corner). */
static void sc_build(MapSlabCoord x0, MapSlabCoord y0, MapSlabCoord hx, MapSlabCoord hy, struct ScRng *rng, int *pex,
    int *pey)
{
    const int dx = hx - (x0 + SC_N / 2), dy = hy - (y0 + SC_N / 2);
    const int mid = SC_N / 2 + sc_rand(rng, 5) - 2;
    int ex, ey;
    if (abs(dx) >= abs(dy))
    {
        ex = (dx > 0) ? SC_N - 1 : 0;
        ey = mid;
    } else
    {
        ey = (dy > 0) ? SC_N - 1 : 0;
        ex = mid;
    }
    /* the rooms: 3x3 in the two corners of the floor farthest from the way in, a floor's slab round them */
    static const int corner[4][2] = {{2, 2}, {SC_N - 5, 2}, {2, SC_N - 5}, {SC_N - 5, SC_N - 5}};
    int order[4] = {0, 1, 2, 3}, far[4];
    for (int k = 0; k < 4; k++)
        far[k] = abs(corner[k][0] + 1 - ex) + abs(corner[k][1] + 1 - ey);
    for (int i = 0; i < 4; i++)
        for (int j = i + 1; j < 4; j++)
            if (far[order[j]] > far[order[i]])
            {
                const int t = order[i];
                order[i] = order[j];
                order[j] = t;
            }
    const int lair = order[sc_rand(rng, 2)], garden = (lair == order[0]) ? order[1] : order[0];
    for (int y = 0; y < SC_N; y++)
        for (int x = 0; x < SC_N; x++)
        {
            const TbBool ring = (x == 0) || (y == 0) || (x == SC_N - 1) || (y == SC_N - 1);
            if (ring && !((x == ex) && (y == ey)))
                continue;
            SlabKind kind = SlbT_CLAIMED;
            if ((x >= corner[lair][0]) && (x < corner[lair][0] + 3) && (y >= corner[lair][1]) && (y < corner[lair][1] + 3))
                kind = SlbT_LAIR;
            else if ((x >= corner[garden][0]) && (x < corner[garden][0] + 3) && (y >= corner[garden][1]) &&
                (y < corner[garden][1] + 3))
                kind = SlbT_GARDEN;
            sc_place(kind, x0 + x, y0 + y);
        }
    for (int y = 0; y < SC_N; y++)
        for (int x = 0; x < SC_N; x++)
        {
            const TbBool ring = (x == 0) || (y == 0) || (x == SC_N - 1) || (y == SC_N - 1);
            if (ring && !((x == ex) && (y == ey)))
                sc_place(choose_pretty_type(PLAYER_GOOD, x0 + x, y0 + y), x0 + x, y0 + y);
        }
    sc_room(x0 + corner[lair][0], y0 + corner[lair][1]);
    sc_room(x0 + corner[garden][0], y0 + corner[garden][1]);
    /* its light, now (a dedicated server works light out only round its own view: the camp's pages would go to the
       players with the rock's light, as a World Boss's arena did) */
    light_render_area_now(slab_subtile(x0 - 1, 0), slab_subtile(y0 - 1, 0), slab_subtile(x0 + SC_N, 2),
        slab_subtile(y0 + SC_N, 2));
    *pex = ex;
    *pey = ey;
}

static void sc_puff(struct Thing *thing)
{
    create_effect(&thing->mappos, ball_puff_effects[get_player_color_idx(thing->owner)], thing->owner);
}

/** A hero of the group into its camp: out of its group, marked, set down on the camp's floor. */
static void sc_move_in(struct Thing *thing, PlayerNumber p, MapSlabCoord x0, MapSlabCoord y0, struct ScRng *rng)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return;
    if (cctrl->group_leader_idx > 0)
        remove_creature_from_group(thing);
    cctrl->party.original_objective = WORLD_CAMP_WAIT;
    cctrl->party.objective = CHeroTsk_AttackEnemies;
    cctrl->party.target_plyr_idx = p;
    sc_puff(thing);
    struct Coord3d pos;
    const MapSlabCoord sx = x0 + 1 + sc_rand(rng, SC_N - 2), sy = y0 + 1 + sc_rand(rng, SC_N - 2);
    pos.x.val = subtile_coord_center(slab_subtile_center(sx));
    pos.y.val = subtile_coord_center(slab_subtile_center(sy));
    pos.z.val = 0;
    pos.z.val = get_thing_height_at(thing, &pos);
    move_thing_in_map(thing, &pos);
    reset_interpolation_of_thing(thing);
    sc_puff(thing);
    set_start_state(thing);
}

int world_siegecamp_settle(PlayerNumber plyr_idx, long day, int ngroups, const int *gsize, const ThingIndex *members,
    uint8_t *settled)
{
    memset(settled, 0, (size_t)max(ngroups, 0));
    if (!world_endless_active() || (ngroups <= 0) || (ngroups > 64))
        return 0;
    struct Thing *heartng = find_players_dungeon_heart(plyr_idx);
    if (!thing_exists(heartng))
    {
        SYNCLOG("World: day %ld: the Siege on player %d can't make camps: no heart", day, (int)plyr_idx);
        return 0;
    }
    const MapSlabCoord hx = subtile_slab(heartng->mappos.x.stl.num), hy = subtile_slab(heartng->mappos.y.stl.num);
    struct ScArea area;
    if (!sc_area_read(plyr_idx, hx, hy, &area))
    {
        SYNCLOG("World: day %ld: the Siege on player %d can't make camps: the ground round its heart couldn't be read", day,
            (int)plyr_idx);
        return 0;
    }
    struct ScRng rng = {sc_mix(world_seed() ^ ((uint64_t)day << 20) ^ ((uint64_t)(plyr_idx + 1) * 0xC4A3C4A3C4A3ULL))};
    const int dir = sc_rand(&rng, 8);
    MapSlabCoord bx[64], by[64];
    int nearv[64];
    uint8_t found[64];
    const int places = sc_find(&area, hx, hy, dir, ngroups, bx, by, nearv, found);
    sc_area_free(&area);
    int made = 0;
    for (int g = 0, at = 0; g < ngroups; at += gsize[g], g++)
    {
        if ((gsize[g] <= 0) || !found[g])
            continue;
        int slot = -1;
        for (int c = 0; (c < SC_MAX) && (slot < 0); c++)
            if (!sc[c].used)
                slot = c;
        if (slot < 0)
        {
            SYNCLOG("World: day %ld: the Siege on player %d, group %d: no camp (the world's %d camps are all standing)", day,
                (int)plyr_idx, g + 1, SC_MAX);
            continue;
        }
        const MapSlabCoord x0 = bx[g], y0 = by[g];
        world_load_chunks_round(x0, y0, 0);
        world_load_chunks_round(x0 + SC_N - 1, y0, 0);
        world_load_chunks_round(x0, y0 + SC_N - 1, 0);
        world_load_chunks_round(x0 + SC_N - 1, y0 + SC_N - 1, 0);
        if (!sc_box_loaded(x0, y0))
        {
            SYNCLOG("World: day %ld: the Siege on player %d, group %d: no camp at engine slab (%d,%d): its ground couldn't"
                " be loaded", day, (int)plyr_idx, g + 1, (int)x0, (int)y0);
            continue;
        }
        int ex = 0, ey = 0;
        sc_build(x0, y0, hx, hy, &rng, &ex, &ey);
        struct SiegeCamp *cp = &sc[slot];
        memset(cp, 0, sizeof(*cp));
        cp->used = 1;
        cp->plyr = (uint8_t)plyr_idx;
        cp->day = (int32_t)day;
        world_slab_to_world(x0, y0, &cp->wx, &cp->wy);
        cp->ex = (int8_t)ex;
        cp->ey = (int8_t)ey;
        cp->made = game.play_gameturn;
        int moved = 0;
        for (int k = 0; k < gsize[g]; k++)
        {
            struct Thing *thing = thing_get(members[at + k]);
            if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || creature_is_dying(thing))
                continue;
            sc_move_in(thing, plyr_idx, x0, y0, &rng);
            moved++;
        }
        cp->heroes = (uint8_t)min(moved, 255);
        settled[g] = 1;
        made++;
        const long dist = (long)floor(sqrt((double)(x0 + SC_N / 2 - hx) * (x0 + SC_N / 2 - hx) +
            (double)(y0 + SC_N / 2 - hy) * (y0 + SC_N / 2 - hy)) + 0.5);
        SYNCLOG("World: day %ld: the Siege on player %d, group %d: %d heroes settle in a camp at engine slab (%d,%d)-(%d,%d),"
            " %ld slabs from the heart, %d from the dungeon's ground, its way in at (%d,%d)", day, (int)plyr_idx, g + 1,
            moved, (int)x0, (int)y0, (int)(x0 + SC_N - 1), (int)(y0 + SC_N - 1), dist, nearv[g], (int)(x0 + ex),
            (int)(y0 + ey));
    }
    SYNCLOG("World: day %ld: the Siege on player %d: %d of %d groups make camps on the %s of the dungeon (%d places found)",
        day, (int)plyr_idx, made, ngroups, sc_dir_names[dir], places);
    return made;
}

/******************************************************************************/
/* the camps' heroes */

TbBool world_siegecamp_hero_idle(struct Thing *creatng)
{
    if (!world_siegecamp_hero(creatng))
        return false;
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    const int c = sc_nearest(creatng);
    if (c < 0)
    {
        /* its camp is gone (or far off): it roams as an outpost's hero does */
        cctrl->party.original_objective = CHeroTsk_DefendRooms;
        cctrl->party.objective = CHeroTsk_DefendRooms;
        return false;
    }
    const PlayerNumber p = (PlayerNumber)sc[c].plyr;
    const CrtrStateId idle = (creatng->active_state == CrSt_TunnellerDoingNothing) ? CrSt_TunnellerDoingNothing :
        CrSt_GoodDoingNothing;
    cctrl->party.target_plyr_idx = p;
    cctrl->party.objective = CHeroTsk_AttackEnemies;
    if (sc[c].open)
    {
        /* the way is open: for the heart, as a raid goes */
        cctrl->party.original_objective = WORLD_CAMP_MARCH;
        if (good_creature_setup_task_in_dungeon(creatng, p))
            return true;
        cctrl->party.objective = CHeroTsk_AttackEnemies;
        struct Thing *heartng = get_player_soul_container(p);
        if (thing_exists(heartng) && setup_person_move_to_coord(creatng, &heartng->mappos, NavRtF_Default))
        {
            creatng->continue_state = idle;
            return true;
        }
    } else
    {
        cctrl->party.original_objective = WORLD_CAMP_WAIT;
    }
    /* in the camp: somewhere on its floor; out of it: back in */
    MapSlabCoord x0, y0;
    if (sc_box(c, &x0, &y0))
    {
        MapSlabCoord sx = x0 + SC_N / 2, sy = y0 + SC_N / 2;
        if (sc_in_box(creatng, x0, y0))
        {
            sx = x0 + 1 + (MapSlabCoord)THING_RANDOM(creatng, SC_N - 2);
            sy = y0 + 1 + (MapSlabCoord)THING_RANDOM(creatng, SC_N - 2);
        }
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(sx));
        pos.y.val = subtile_coord_center(slab_subtile_center(sy));
        pos.z.val = 0;
        if (sc_live(sx, sy) && setup_person_move_to_coord(creatng, &pos, NavRtF_Default))
        {
            creatng->continue_state = idle;
            cctrl->wait_to_turn = game.play_gameturn + 100 + THING_RANDOM(creatng, 300);
            return true;
        }
    }
    cctrl->wait_to_turn = game.play_gameturn + 100 + THING_RANDOM(creatng, 200);
    if (creature_choose_random_destination_on_valid_adjacent_slab(creatng))
        creatng->continue_state = idle;
    return true;
}

/** The camp's heroes marked waiting or on their way; those not fighting think again now. */
static void sc_mark_heroes(int c, TbBool open, const ThingIndex *list, int n)
{
    for (int k = 0; k < n; k++)
    {
        struct Thing *thing = thing_get(list[k]);
        if (!thing_exists(thing) || (sc_nearest(thing) != c))
            continue;
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        cctrl->party.original_objective = open ? WORLD_CAMP_MARCH : WORLD_CAMP_WAIT;
        cctrl->party.objective = CHeroTsk_AttackEnemies;
        cctrl->party.target_plyr_idx = (PlayerNumber)sc[c].plyr;
        if (!sc_fighting(thing))
            set_start_state(thing);
    }
}

void world_siegecamps_turn(void)
{
    if (!world_endless_active() || ((game.play_gameturn % 16) != 11))
        return;
    int used = 0;
    for (int c = 0; c < SC_MAX; c++)
        used += sc[c].used;
    if (used == 0)
        return;
    static ThingIndex list[CREATURES_COUNT];
    const int n = sc_heroes(list, CREATURES_COUNT);
    memset(sc_tally, 0, sizeof(sc_tally));
    memset(sc_probe, 0, sizeof(sc_probe));
    uint8_t probe_good[SC_MAX];
    memset(probe_good, 0, sizeof(probe_good));
    for (int k = 0; k < n; k++)
    {
        struct Thing *thing = thing_get(list[k]);
        const int c = sc_nearest(thing);
        if (c < 0)
            continue; /* (its idle state makes it an outpost's roaming hero) */
        sc_tally[c]++;
        MapSlabCoord x0, y0;
        const TbBool good = sc_box(c, &x0, &y0) && sc_in_box(thing, x0, y0) &&
            ((get_creature_model_flags(thing) & CMF_IsSpecDigger) == 0) && !sc_fighting(thing);
        if ((sc_probe[c] == 0) || (good && !probe_good[c]))
        {
            sc_probe[c] = thing->index;
            probe_good[c] = good ? 1 : 0;
        }
    }
    for (int c = 0; c < SC_MAX; c++)
    {
        if (!sc[c].used)
            continue;
        MapSlabCoord x0, y0;
        const TbBool loaded = sc_box(c, &x0, &y0) && sc_box_loaded(x0, y0);
        sc[c].heroes = (uint8_t)min(sc_tally[c], 255);
        if (loaded && (sc_tally[c] == 0) && ((GameTurnDelta)(game.play_gameturn - sc[c].made) > 200))
        {
            SYNCLOG("World: the Siege camp at engine slab (%d,%d) round player %d's dungeon (made on day %d) is beaten: none"
                " of its heroes are left", (int)x0, (int)y0, (int)sc[c].plyr, (int)sc[c].day);
            server_admin_log("world", "A Siege camp round player %d's dungeon is beaten", (int)sc[c].plyr);
            memset(&sc[c], 0, sizeof(sc[c]));
            continue;
        }
        if (!loaded || (sc_tally[c] == 0) || ((((game.play_gameturn / 16) + (GameTurn)c) % (SC_CHECK_TURNS / 16)) != 0))
            continue;
        struct Thing *probe = thing_get(sc_probe[c]);
        if (!thing_exists(probe))
            continue;
        const TbBool open = creature_can_get_to_dungeon_heart(probe, (PlayerNumber)sc[c].plyr);
        if (open == (sc[c].open != 0))
            continue;
        sc[c].open = open ? 1 : 0;
        if (open)
            SYNCLOG("World: the Siege camp at engine slab (%d,%d) finds a way to player %d's heart: its %d heroes go for it",
                (int)x0, (int)y0, (int)sc[c].plyr, sc_tally[c]);
        else
            SYNCLOG("World: the way from the Siege camp at engine slab (%d,%d) to player %d's heart is shut: its %d heroes go"
                " back", (int)x0, (int)y0, (int)sc[c].plyr, sc_tally[c]);
        sc_mark_heroes(c, open, list, n);
    }
}

int world_siegecamp_count(PlayerNumber plyr_idx)
{
    int n = 0;
    for (int c = 0; c < SC_MAX; c++)
        if (sc[c].used && ((plyr_idx < 0) || (sc[c].plyr == plyr_idx)))
            n++;
    return n;
}

TbBool world_siegecamp_seen_gate(PlayerNumber p,int n,MapSlabCoord *x,MapSlabCoord *y)
{
    MapSlabCoord x1,y1,x2,y2,ex,ey;
    TbBool open;
    if (!world_siegecamp_get(p,n,&x1,&y1,&x2,&y2,&ex,&ey,&open) || !world_slab_loaded(ex,ey) ||
        !subtile_revealed(slab_subtile_center(ex),slab_subtile_center(ey),p)) return false;
    *x=ex;
    *y=ey;
    return true;
}

TbBool world_siegecamp_get(PlayerNumber plyr_idx, int n, MapSlabCoord *x1, MapSlabCoord *y1, MapSlabCoord *x2,
    MapSlabCoord *y2, MapSlabCoord *ex, MapSlabCoord *ey, TbBool *open)
{
    for (int c = 0; c < SC_MAX; c++)
    {
        if (!sc[c].used || (sc[c].plyr != plyr_idx) || (n-- > 0))
            continue;
        MapSlabCoord x0, y0;
        if (!sc_box(c, &x0, &y0))
            return false;
        *x1 = x0;
        *y1 = y0;
        *x2 = x0 + SC_N - 1;
        *y2 = y0 + SC_N - 1;
        *ex = x0 + sc[c].ex;
        *ey = y0 + sc[c].ey;
        *open = sc[c].open != 0;
        return true;
    }
    return false;
}

/******************************************************************************/
/* saving: SCP1 */
#pragma pack(1)
struct ScSaved {
    uint8_t plyr, open;
    int32_t day;
    int64_t wx, wy;
    int8_t ex, ey;
};
#pragma pack()

size_t world_siegecamps_save_size(void)
{
    const int n = world_siegecamp_count(-1);
    return (n > 0) ? 4 + (size_t)n * sizeof(struct ScSaved) : 0;
}

void world_siegecamps_save(uint8_t *buf)
{
    uint32_t n = 0;
    uint8_t *at = buf + 4;
    for (int c = 0; c < SC_MAX; c++)
    {
        if (!sc[c].used)
            continue;
        struct ScSaved s;
        memset(&s, 0, sizeof(s));
        s.plyr = sc[c].plyr;
        s.open = sc[c].open;
        s.day = sc[c].day;
        s.wx = sc[c].wx;
        s.wy = sc[c].wy;
        s.ex = sc[c].ex;
        s.ey = sc[c].ey;
        memcpy(at, &s, sizeof(s));
        at += sizeof(s);
        n++;
    }
    memcpy(buf, &n, 4);
}

TbBool world_siegecamps_load(const uint8_t *buf, size_t len)
{
    world_siegecamps_reset();
    uint32_t n = 0;
    if (len < 4)
        return false;
    memcpy(&n, buf, 4);
    if ((n > SC_MAX) || (len < 4 + (size_t)n * sizeof(struct ScSaved)))
        return false;
    for (uint32_t k = 0; k < n; k++)
    {
        struct ScSaved s;
        memcpy(&s, buf + 4 + (size_t)k * sizeof(s), sizeof(s));
        if ((s.plyr >= PLAYERS_MAX) || (s.ex < 0) || (s.ex >= SC_N) || (s.ey < 0) || (s.ey >= SC_N))
            continue;
        struct SiegeCamp *cp = &sc[k];
        cp->used = 1;
        cp->plyr = s.plyr;
        cp->open = s.open ? 1 : 0;
        cp->day = s.day;
        cp->wx = s.wx;
        cp->wy = s.wy;
        cp->ex = s.ex;
        cp->ey = s.ey;
        cp->made = game.play_gameturn;
    }
    return true;
}

void world_siegecamps_reset(void)
{
    memset(sc, 0, sizeof(sc));
    memset(sc_tally, 0, sizeof(sc_tally));
    memset(sc_probe, 0, sizeof(sc_probe));
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
