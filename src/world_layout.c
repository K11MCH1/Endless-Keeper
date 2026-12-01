/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_layout.c
 *     Endless worlds: a computer-run keeper's dungeon laid out round its Heart in one of several styles.
 * @par Purpose:
 *     The user, 2026-12-01: enemy keepers "build their Dungeon with no consistency and the layout is too chaotic. It
 *     should build a neat dungeon, much like how the original Campaign Keepers did with sizes in accordance to their
 *     creature count. If they started out with small rooms before waking, then they should just carve out bigger rooms
 *     in accordance to their creature count later on". KeeperFX's own room building put each room wherever a site fit,
 *     at the size of the moment, and its room expansion spread rooms into the halls beside them. Then: "lets come up
 *     with a dozen or so for Enemy Keepers to choose from randomly. Keep the 2 new layouts you just created", and four
 *     more: two defensive ones and one in layers, and an aggressive one.
 *
 *     Every style has plots (a room is a square of 3, 5, 7 or 9 slabs inside its plot, growing there by a ring), its
 *     corridor slabs, and an order of plots for each room kind. A room's way to the Heart is the shortest along its
 *     style's corridors (searched slab by slab) to the corridor ring 3 slabs round the Heart, then onto the Heart's floor.
 *     A plot is the best free one for the kind: earth, gold or open floor all over, no room, no other keeper's ground
 *     near, a way that can be dug. Rooms it had before stay as they are; a kind whose rooms are too small gets a room of
 *     the right size in a plot.
 *     - Grid: a plot every 11 slabs, its room in the middle, a stub east to the corridor lines between the plots.
 *     - Compact: corridor lines at 3, 13, 23 and 33 slabs from the Heart, each way and both axes (the first a ring round
 *       the Heart's floor); 9 x 9 plots between them (5 wide in the Heart's own row and column); a room pushed into its
 *       plot's corner nearest the Heart, against the corridor there.
 *     - Maze (defensive): Compact's corridor lines, but only the stretches of a maze carved through them from the ring
 *       round the Heart (a different maze for each keeper, from its record): one way in to the Heart and dead ends all
 *       round; rooms at most 7 so none joins two stretches; the Treasury in the innermost plots.
 *     - Walled (defensive): an enclosure of the two rings of plots round the Heart (room for every kind, those still to
 *       come too), its corridor lines dug and a wall (the earth beside its outer corridor, reinforced by its Imps) all
 *       round, one gate east (a trap and door place). When no plot inside fits, an annex: the next ring's plots east,
 *       then south, west, north; the wall moves out round it.
 *     - Layered (defensive): rings at 3, 13 and 23 joined by the four lines at 3 slabs from the Heart's axes; Treasury,
 *       Library, Hatchery, Lair and Workshop in the inner ring of plots, Training Room, Prison, Torture Chamber, Temple and
 *       Graveyard outside, where raids come first.
 *     - Open (aggressive): avenues three slabs wide from the Heart each way, every corridor line open, the plots in the
 *       Heart's row and column given to the avenues; Training Room, Lair, Hatchery and Temple beside the avenues, Treasury,
 *       Library and Workshop farther out.
 *
 *     In every style the Hatchery and the Treasury are the hub of the main rooms (the user, 2026-12-01: "The hatchery
 *     needs to be the center of every main rooms: Lair, Training Room, Library and Workshop. Travel between them must be
 *     as minimal as possible", then "the same for Treasury"): the Hatchery is placed first, on the free plot with the
 *     most free plots round it, the Treasury next to it, and each of the four main rooms takes the free plot with the
 *     least way to both (their plots', or the keeper's of before), whatever else the style likes.
 *
 *     A plot is dug only when its room can be paid for (keeping its reserve), and a plot dug before with no room in it is
 *     the first choice for the next room nearby (the user, 2026-12-01: "Does the enemy ai and the player assistant even
 *     memorize why they are carving out rooms? they're carving out rooms and doing nothing with them": the plan was not
 *     saved, it was dropped when the world's window moved under a keeper, and digging came before gold).
 *
 *     When the game reports a room too small or full (output_room_message: its creatures find no space in it; the user,
 *     2026-12-01: "Every room needs to get a new plot if the game reports the current one is too small"), its kind is
 *     wanted a step bigger than its largest room: the room grows a ring in its plot when the plot has the space, else the
 *     kind gets a new plot; the reports after that wait WL_SMALL_GAP turns, for the building.
 *
 *     A room once begun is finished down to half its keeper's reserve (the user, 2026-12-01: an enemy keeper's new Hatchery
 *     stood half built for days: its wages kept its gold under the whole reserve).
 *
 *     Game state: the simulating machine (lockstep machines alike: no randomness, only the game's state). The style of an
 *     enemy keeper comes from its record (world_layout_style_for); each seat's plan (its style, its maze's seed, where its
 *     Heart stands in the world, the kind each plot is for) is saved with the world (LAY1).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_layout.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "bflib_basics.h"
#include "config_terrain.h"
#include "dungeon_data.h"
#include "game_legacy.h"
#include "map_blocks.h"
#include "map_data.h"
#include "player_computer.h"
#include "player_data.h"
#include "player_instances.h"
#include "room_data.h"
#include "room_util.h"
#include "slab_data.h"
#include "tasks_list.h"
#include "thing_data.h"
#include "thing_list.h"
#include "world_rivals.h"
#include "world_stream.h"
#include "world_truce.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WL_RING 3                   /* the corridor ring round the Heart's floor, every style */
#define WL_STEP 10                  /* Compact's lines every this many slabs */
#define WL_RINGS 3                  /* plots out from the Heart each way */
#define WL_EXTENT 40                /* slabs from the Heart searched for ways (Grid's outer plots reach 37) */
#define WL_SIDE (2 * WL_EXTENT + 1)
#define WL_GRID_CELL 11             /* Grid: a plot every 11 slabs */
#define WL_KEEP_OUT 10              /* slabs: no plot this near another keeper's ground */
#define WL_PLACE_STEP 12            /* room slabs bought a step at most */
#define WL_MAZE_MAX 7               /* Maze: rooms at most this (a room never joins two rings) */
#define WL_MAXSLOTS 64
#define WL_WAY_MAX 240

static const char *const wl_style_names[WlS_COUNT] = {"Grid", "Compact", "Maze", "Walled", "Layered", "Open"};

struct WlSlot {
    int16_t x1, y1, x2, y2;  /* the plot, in slabs from the Heart */
    int8_t i, j;             /* its place in the ring of plots */
    uint8_t ring;
    uint8_t sector;          /* Walled: 0 the enclosure, 1-4 the annexes east, south, west, north */
};
static struct WlSlot wl_slots[WlS_COUNT][WL_MAXSLOTS];
static int wl_nslots[WlS_COUNT];
static TbBool wl_made;

static RoomKind wl_assign[PLAYERS_MAX][WL_MAXSLOTS]; /* the kind each plot was given (0: none) */
static uint8_t wl_target[PLAYERS_MAX][WL_MAXSLOTS];  /* the side its room was given (0: none yet): finished first */
static int64_t wl_wx[PLAYERS_MAX], wl_wy[PLAYERS_MAX];      /* the Heart they were given round (world slabs: the map's
                                                               window moving under it changes nothing) */
static uint32_t wl_seed[PLAYERS_MAX];                        /* the Maze's seed */
#define WL_SMALL_GAP (20 * 120)                              /* turns a "too small" report waits after the last one acted on */
static GameTurn wl_small_said[PLAYERS_MAX][256];             /* the last "too small" or "full" report of each room kind */
static GameTurn wl_small_done[PLAYERS_MAX][256];             /* when one was last acted on (not saved: reports come again) */

void world_layout_room_too_small(PlayerNumber plyr_idx, RoomKind rkind)
{
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || (rkind <= 0))
        return;
    wl_small_said[plyr_idx][rkind] = game.play_gameturn + 1; /* (+1: never 0) */
}

TbBool world_layout_room_small(PlayerNumber plyr_idx, RoomKind rkind)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || (rkind <= 0) || (wl_small_said[plyr_idx][rkind] == 0))
        return false;
    if (game.play_gameturn + 1 < wl_small_said[plyr_idx][rkind])
    {
        wl_small_said[plyr_idx][rkind] = wl_small_done[plyr_idx][rkind] = 0; /* (an earlier turn: a load) */
        return false;
    }
    return (wl_small_said[plyr_idx][rkind] > wl_small_done[plyr_idx][rkind]) &&
        ((wl_small_done[plyr_idx][rkind] == 0) || (game.play_gameturn + 1 - wl_small_done[plyr_idx][rkind] > WL_SMALL_GAP));
}

/** The side of the keeper's largest room of a kind (anywhere), 0 when none. */
static int wl_kind_biggest(PlayerNumber p, RoomKind rkind)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return 0;
    int best = 0;
    long guard = 0;
    for (long i = dungeon->room_list_start[rkind]; (i != 0) && (guard++ < ROOMS_COUNT);)
    {
        const struct Room *room = room_get(i);
        if (room_is_invalid(room))
            break;
        i = room->next_of_owner;
        MapSlabCoord x1 = INT32_MAX, y1 = INT32_MAX, x2 = -1, y2 = -1;
        unsigned long g2 = 0;
        for (SlabCodedCoords c = room->slabs_list; (c > 0) && (g2++ <= room->slabs_count); c = get_next_slab_number_in_room(c))
        {
            x1 = min(x1, (MapSlabCoord)slb_num_decode_x(c));
            y1 = min(y1, (MapSlabCoord)slb_num_decode_y(c));
            x2 = max(x2, (MapSlabCoord)slb_num_decode_x(c));
            y2 = max(y2, (MapSlabCoord)slb_num_decode_y(c));
        }
        if (x2 >= 0)
            best = max(best, (int)min(x2 - x1, y2 - y1) + 1);
    }
    return best;
}
static int8_t wl_style_of[PLAYERS_MAX];                     /* the style they were given in (-1: none yet) */
static uint8_t wl_open_sectors[PLAYERS_MAX];                /* Walled: the enclosure and the annexes opened (bits) */
#define WL_NODES 8                                             /* Maze: the line crossings each way */
static const int wl_node_at[WL_NODES] = {-33, -23, -13, -3, 3, 13, 23, 33};
static uint8_t wl_maze_h[PLAYERS_MAX][WL_NODES][WL_NODES];     /* Maze: stretch (a, b)-(a+1, b) open (along y = node b) */
static uint8_t wl_maze_v[PLAYERS_MAX][WL_NODES][WL_NODES];     /* Maze: stretch (a, b)-(a, b+1) open (along x = node a) */

/** Maze: a maze carved from the ring round the Heart through the line crossings (a depth-first walk in an order from the
 *  seed): every crossing joined, by one way only. */
static void wl_maze_make(PlayerNumber p, uint32_t seed)
{
    memset(wl_maze_h[p], 0, sizeof(wl_maze_h[p]));
    memset(wl_maze_v[p], 0, sizeof(wl_maze_v[p]));
    uint8_t seen[WL_NODES][WL_NODES];
    memset(seen, 0, sizeof(seen));
    int stack_a[WL_NODES * WL_NODES], stack_b[WL_NODES * WL_NODES], top = 0;
    /* the ring round the Heart: its four corners, joined */
    wl_maze_h[p][3][3] = wl_maze_h[p][3][4] = 1;
    wl_maze_v[p][3][3] = wl_maze_v[p][4][3] = 1;
    for (int a = 3; a <= 4; a++)
        for (int b = 3; b <= 4; b++)
        {
            seen[a][b] = 1;
            stack_a[top] = a;
            stack_b[top] = b;
            top++;
        }
    uint32_t r = seed | 1u;
    while (top > 0)
    {
        const int a = stack_a[top - 1], b = stack_b[top - 1];
        int na[4], nb[4], n = 0;
        static const int da[4] = {1, -1, 0, 0}, db[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++)
        {
            const int a2 = a + da[k], b2 = b + db[k];
            if ((a2 >= 0) && (a2 < WL_NODES) && (b2 >= 0) && (b2 < WL_NODES) && !seen[a2][b2])
            {
                na[n] = a2;
                nb[n] = b2;
                n++;
            }
        }
        if (n == 0)
        {
            top--;
            continue;
        }
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        const int k = (int)(r % (uint32_t)n);
        if (nb[k] == b)
            wl_maze_h[p][min(a, na[k])][b] = 1;
        else
            wl_maze_v[p][a][min(b, nb[k])] = 1;
        seen[na[k]][nb[k]] = 1;
        stack_a[top] = na[k];
        stack_b[top] = nb[k];
        top++;
    }
}

/** Maze: the crossing index of a line offset (-1: none), and of the stretch an offset lies on (the crossing before). */
static int wl_node_index(int d)
{
    for (int k = 0; k < WL_NODES; k++)
        if (wl_node_at[k] == d)
            return k;
    return -1;
}

static int wl_stretch_index(int d)
{
    for (int k = 0; k + 1 < WL_NODES; k++)
        if ((d > wl_node_at[k]) && (d < wl_node_at[k + 1]))
            return k;
    return -1;
}

static TbBool wl_maze_open(PlayerNumber p, int x, int y)
{
    if ((p < 0) || (p >= PLAYERS_MAX))
        return false;
    const int ax = wl_node_index(x), by = wl_node_index(y);
    if ((ax >= 0) && (by >= 0))
    {
        /* a crossing: open when a stretch from it is */
        return ((ax > 0) && wl_maze_h[p][ax - 1][by]) || ((ax + 1 < WL_NODES) && wl_maze_h[p][ax][by]) ||
            ((by > 0) && wl_maze_v[p][ax][by - 1]) || ((by + 1 < WL_NODES) && wl_maze_v[p][ax][by]);
    }
    if (by >= 0)
    {
        const int a = wl_stretch_index(x);
        return (a >= 0) && wl_maze_h[p][a][by];
    }
    if (ax >= 0)
    {
        const int b = wl_stretch_index(y);
        return (b >= 0) && wl_maze_v[p][ax][b];
    }
    return false;
}

const char *world_layout_style_name(int style)
{
    return ((style >= 0) && (style < WlS_COUNT)) ? wl_style_names[style] : "?";
}

int world_layout_style_for(uint32_t id_hash)
{
    uint32_t h = id_hash * 0x9E3779B1u;
    h ^= h >> 15;
    return (int)(h % WlS_COUNT);
}

void world_layout_forget(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return;
    memset(wl_assign[plyr_idx], 0, sizeof(wl_assign[plyr_idx]));
    memset(wl_target[plyr_idx], 0, sizeof(wl_target[plyr_idx]));
    wl_wx[plyr_idx] = wl_wy[plyr_idx] = 0;
    wl_seed[plyr_idx] = 0;
    memset(wl_small_said[plyr_idx], 0, sizeof(wl_small_said[plyr_idx]));
    memset(wl_small_done[plyr_idx], 0, sizeof(wl_small_done[plyr_idx]));
    wl_style_of[plyr_idx] = -1;
    wl_open_sectors[plyr_idx] = 0;
}

/******************************************************************************/
/* Geometry */

/** Compact's plot span along one axis (i: -WL_RINGS..WL_RINGS). */
static void wl_span(int i, int *lo, int *hi)
{
    if (i == 0)
    {
        *lo = -(WL_RING - 1);
        *hi = WL_RING - 1;
        return;
    }
    const int a = WL_RING + 1 + WL_STEP * (abs(i) - 1), b = a + WL_STEP - 2;
    *lo = (i > 0) ? a : -b;
    *hi = (i > 0) ? b : -a;
}

/** Compact's corridor line offsets: 3, 13, 23, 33. */
static TbBool wl_cline(int d)
{
    d = abs(d);
    return (d >= WL_RING) && (d <= WL_RING + WL_STEP * WL_RINGS) && (((d - WL_RING) % WL_STEP) == 0);
}

static int wl_mod(int a, int m)
{
    const int r = a % m;
    return (r < 0) ? r + m : r;
}

static void wl_make_slots(void)
{
    if (wl_made)
        return;
    for (int s = 0; s < WlS_COUNT; s++)
    {
        int n = 0;
        for (int ring = 1; ring <= WL_RINGS; ring++)
            for (int j = -ring; j <= ring; j++)
                for (int i = -ring; i <= ring; i++)
                {
                    if ((abs(i) != ring) && (abs(j) != ring))
                        continue;
                    struct WlSlot sl;
                    memset(&sl, 0, sizeof(sl));
                    sl.i = (int8_t)i;
                    sl.j = (int8_t)j;
                    sl.ring = (uint8_t)ring;
                    if (s == WlS_Grid)
                    {
                        sl.x1 = (int16_t)(i * WL_GRID_CELL - 4);
                        sl.x2 = (int16_t)(i * WL_GRID_CELL + 4);
                        sl.y1 = (int16_t)(j * WL_GRID_CELL - 4);
                        sl.y2 = (int16_t)(j * WL_GRID_CELL + 4);
                    } else
                    {
                        if ((s == WlS_Open) && ((i == 0) || (j == 0)))
                            continue; /* (the avenues) */
                        if ((s == WlS_Layered) && (ring > 2))
                            continue;
                        int lo, hi;
                        wl_span(i, &lo, &hi);
                        sl.x1 = (int16_t)lo;
                        sl.x2 = (int16_t)hi;
                        wl_span(j, &lo, &hi);
                        sl.y1 = (int16_t)lo;
                        sl.y2 = (int16_t)hi;
                        if (s == WlS_Walled)
                            sl.sector = (ring <= 2) ? 0 : (i == 3) ? 1 : (j == 3) ? 2 : (i == -3) ? 3 : 4;
                    }
                    if (n < WL_MAXSLOTS)
                        wl_slots[s][n++] = sl;
                }
        wl_nslots[s] = n;
    }
    wl_made = true;
}

static int wl_slot_max(int style, const struct WlSlot *sl)
{
    const int m = min(sl->x2 - sl->x1 + 1, sl->y2 - sl->y1 + 1);
    return (style == WlS_Maze) ? min(m, WL_MAZE_MAX) : m;
}

/** The room of side s in a plot, in slabs from the Heart: Grid's in the middle, the others pushed into the plot's
 *  corner nearest the Heart (its Heart's row or column: in the middle that way). */
static void wl_room_rect(int style, const struct WlSlot *sl, int s, int *x1, int *y1, int *x2, int *y2)
{
    if (style == WlS_Grid)
    {
        const int cx = (sl->x1 + sl->x2) / 2, cy = (sl->y1 + sl->y2) / 2;
        *x1 = cx - s / 2;
        *y1 = cy - s / 2;
    } else
    {
        *x1 = (sl->i > 0) ? sl->x1 : (sl->i < 0) ? sl->x2 - s + 1 : (sl->x1 + sl->x2) / 2 - s / 2;
        *y1 = (sl->j > 0) ? sl->y1 : (sl->j < 0) ? sl->y2 - s + 1 : (sl->y1 + sl->y2) / 2 - s / 2;
    }
    *x2 = *x1 + s - 1;
    *y2 = *y1 + s - 1;
}

/** Walled: is the slab inside a plot of an opened part of the enclosure? */
static TbBool wl_in_open_plot(PlayerNumber p, int x, int y)
{
    for (int k = 0; k < wl_nslots[WlS_Walled]; k++)
    {
        const struct WlSlot *sl = &wl_slots[WlS_Walled][k];
        if (((wl_open_sectors[p] >> sl->sector) & 1) && (x >= sl->x1) && (x <= sl->x2) && (y >= sl->y1) && (y <= sl->y2))
            return true;
    }
    return false;
}

/** Is the slab (from the Heart) one of the style's corridors? */
static TbBool wl_corridor(int style, PlayerNumber p, int x, int y)
{
    const int m = max(abs(x), abs(y));
    if (m == WL_RING)
        return true; /* (the ring round the Heart's floor: every style) */
    if ((m < WL_RING) || (m > WL_EXTENT))
        return false;
    switch (style)
    {
    case WlS_Grid:
        if ((wl_mod(x - 5, WL_GRID_CELL) == 0) || (wl_mod(y - 5, WL_GRID_CELL) == 0))
            return m <= WL_GRID_CELL * WL_RINGS + 5;
        return ((x == 0) || (y == 0)) && (m <= 5); /* (from the ring to the first lines) */
    case WlS_Compact:
        return wl_cline(x) || wl_cline(y);
    case WlS_Maze:
        return wl_maze_open(p, x, y);
    case WlS_Layered:
        return wl_cline(x) || wl_cline(y);
    case WlS_Open:
        return wl_cline(x) || wl_cline(y) || (abs(x) <= 1) || (abs(y) <= 1);
    case WlS_Walled:
    {
        if (!(wl_cline(x) || wl_cline(y)))
            return false;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                if (wl_in_open_plot(p, x + dx, y + dy))
                    return true;
        return false;
    }
    default:
        return false;
    }
}

/** Walled: is this corridor slab on the enclosure's outside edge (a slab beside it is neither a plot of it nor a
 *  corridor)? Its outside neighbour is the wall its Imps reinforce. */
static TbBool wl_walled_edge(PlayerNumber p, int x, int y)
{
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (!wl_in_open_plot(p, x + dx, y + dy) && !(wl_cline(x + dx) || wl_cline(y + dy)))
                return true;
    return false;
}

/******************************************************************************/
/* The ground */

static TbBool wl_wall_own(PlayerNumber p, const struct SlabMap *slb)
{
    return (slb->kind >= SlbT_WALLDRAPE) && (slb->kind <= SlbT_DAMAGEDWALL) && (slabmap_owner(slb) == p);
}

/** Its Imps can dig it out (earth, gold, its own walls). */
static TbBool wl_diggable(PlayerNumber p, const struct SlabMap *slb)
{
    return (slb->kind == SlbT_EARTH) || (slb->kind == SlbT_TORCHDIRT) || (slb->kind == SlbT_GOLD) || wl_wall_own(p, slb);
}

/** Open floor a room of its own may go on, once claimed: dug floor nobody holds, or its own claimed floor. */
static TbBool wl_floor(PlayerNumber p, const struct SlabMap *slb)
{
    if (slb->room_index > 0)
        return false;
    if (slb->kind == SlbT_PATH)
        return true;
    return (slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == p);
}

/** Its Imps can walk it (a way to a plot): floor, its own rooms, or what they dig. */
static TbBool wl_passable(PlayerNumber p, const struct SlabMap *slb)
{
    if (wl_diggable(p, slb) || wl_floor(p, slb) || (slb->kind == SlbT_DUNGHEART))
        return true;
    return (slb->room_index > 0) && (slabmap_owner(slb) == p);
}

static const struct SlabMap *wl_slab(MapSlabCoord x, MapSlabCoord y)
{
    if ((x < 1) || (y < 1) || (x >= game.map_tiles_x - 1) || (y >= game.map_tiles_y - 1))
        return NULL;
    const struct SlabMap *slb = get_slabmap_block(x, y);
    return slabmap_block_invalid(slb) ? NULL : slb;
}

/** Another keeper's ground (not an ally's) within r slabs. */
static TbBool wl_foreign_near(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int r)
{
    for (int dy = -r; dy <= r; dy += 2)
        for (int dx = -r; dx <= r; dx += 2)
        {
            const struct SlabMap *slb = wl_slab(x + dx, y + dy);
            if (slb == NULL)
                continue;
            const PlayerNumber o = slabmap_owner(slb);
            if ((o == p) || (o == game.neutral_player_num) || (o < 0) || (o >= PLAYERS_COUNT))
                continue;
            if (((slb->kind == SlbT_CLAIMED) || (slb->room_index > 0)) && ((o == PLAYER_GOOD) || !world_truce_allied(p, o)))
                return true;
        }
    return false;
}

/******************************************************************************/
/* Ways */

/** Where a room's way starts (in slabs from the Heart), and the stub dug to it from the room (Grid: east to its line;
 *  the others start on the corridor beside the room, on its side towards the Heart). Returns the stub's length. */
static int wl_way_start(int style, PlayerNumber p, const struct WlSlot *sl, int x1, int y1, int x2, int y2, int *sx,
    int *sy, int *stub_x, int *stub_y)
{
    int n = 0;
    if (style == WlS_Grid)
    {
        *sy = (y1 + y2) / 2;
        int x = x2 + 1;
        while ((wl_mod(x - 5, WL_GRID_CELL) != 0) && (n < WL_GRID_CELL))
        {
            stub_x[n] = x;
            stub_y[n] = *sy;
            n++;
            x++;
        }
        *sx = x;
        return n;
    }
    TbBool xside = (sl->i != 0) && ((abs(sl->i) >= abs(sl->j)) || (sl->j == 0));
    if ((sl->i != 0) && (sl->j != 0))
    {
        /* (the other side towards the Heart when this one is no corridor here: a Maze's closed stretch) */
        const int ax = (sl->i > 0) ? x1 - 1 : x2 + 1, ay = (y1 + y2) / 2;
        const int bx = (x1 + x2) / 2, by = (sl->j > 0) ? y1 - 1 : y2 + 1;
        if (xside && !wl_corridor(style, p, ax, ay) && wl_corridor(style, p, bx, by))
            xside = false;
        else if (!xside && !wl_corridor(style, p, bx, by) && wl_corridor(style, p, ax, ay))
            xside = true;
    }
    if (xside)
    {
        *sx = (sl->i > 0) ? x1 - 1 : x2 + 1;
        *sy = (y1 + y2) / 2;
    } else
    {
        *sx = (x1 + x2) / 2;
        *sy = (sl->j > 0) ? y1 - 1 : y2 + 1;
    }
    /* (a room in the Heart's row or column of a ringed style may stand short of the corridor towards the Heart: a stub) */
    while (!wl_corridor(style, p, *sx, *sy) && (n < WL_STEP) && (max(abs(*sx), abs(*sy)) > WL_RING))
    {
        stub_x[n] = *sx;
        stub_y[n] = *sy;
        n++;
        if (xside)
            *sx += (sl->i > 0) ? -1 : 1;
        else
            *sy += (sl->j > 0) ? -1 : 1;
    }
    return n;
}

/** The shortest way along the style's corridors from (sx, sy) to the ring round the Heart (beside its floor, not a
 *  corner), then the slab onto the Heart's floor; its slabs (from the Heart) in way_x/way_y, the count (0: none). */
static int wl_way(int style, PlayerNumber p, MapSlabCoord hx, MapSlabCoord hy, int sx, int sy, int *way_x, int *way_y)
{
    static int16_t prev[WL_SIDE * WL_SIDE];
    static int queue[WL_SIDE * WL_SIDE];
    if ((abs(sx) > WL_EXTENT) || (abs(sy) > WL_EXTENT) || !wl_corridor(style, p, sx, sy))
        return 0;
    for (int k = 0; k < WL_SIDE * WL_SIDE; k++)
        prev[k] = -2;
    int head = 0, tail = 0, goal = -1;
    const int start = (sy + WL_EXTENT) * WL_SIDE + (sx + WL_EXTENT);
    prev[start] = -1;
    queue[tail++] = start;
    static const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    while (head < tail)
    {
        const int c = queue[head++];
        const int cx = c % WL_SIDE - WL_EXTENT, cy = c / WL_SIDE - WL_EXTENT;
        if ((max(abs(cx), abs(cy)) == WL_RING) && (min(abs(cx), abs(cy)) < WL_RING))
        {
            goal = c;
            break;
        }
        for (int k = 0; k < 4; k++)
        {
            const int nx = cx + dx4[k], ny = cy + dy4[k];
            if ((abs(nx) > WL_EXTENT) || (abs(ny) > WL_EXTENT) || !wl_corridor(style, p, nx, ny))
                continue;
            const int n = (ny + WL_EXTENT) * WL_SIDE + (nx + WL_EXTENT);
            if (prev[n] != -2)
                continue;
            const struct SlabMap *slb = wl_slab(hx + nx, hy + ny);
            if ((slb == NULL) || !wl_passable(p, slb))
                continue;
            prev[n] = (int16_t)c;
            queue[tail++] = n;
        }
    }
    if (goal < 0)
        return 0;
    int n = 0;
    const int gx = goal % WL_SIDE - WL_EXTENT, gy = goal / WL_SIDE - WL_EXTENT;
    way_x[n] = (abs(gx) == WL_RING) ? gx - ((gx > 0) ? 1 : -1) : gx; /* (the slab onto the Heart's floor) */
    way_y[n] = (abs(gx) == WL_RING) ? gy : gy - ((gy > 0) ? 1 : -1);
    n++;
    for (int c = goal; (c >= 0) && (n < WL_WAY_MAX); c = prev[c])
    {
        way_x[n] = c % WL_SIDE - WL_EXTENT;
        way_y[n] = c / WL_SIDE - WL_EXTENT;
        n++;
    }
    return n;
}

/******************************************************************************/
/* Plots and rooms */

static TbBool wl_kind_is(RoomKind rkind, const char *name)
{
    return strcmp(room_code_name(rkind), name) == 0;
}

static TbBool wl_kind_main(RoomKind rkind)
{
    return wl_kind_is(rkind, "LAIR") || wl_kind_is(rkind, "TRAINING") || wl_kind_is(rkind, "RESEARCH") ||
        wl_kind_is(rkind, "WORKSHOP");
}

/** Where the keeper's room of a hub kind (GARDEN, TREASURE) is, in slabs from the Heart: its plot's middle, or the
 *  middle of its largest such room of before; false when it has none. */
static TbBool wl_hub_at(int style, PlayerNumber p, const char *kind, MapSlabCoord hx, MapSlabCoord hy, int *rx, int *ry)
{
    for (int k = 0; k < wl_nslots[style]; k++)
        if ((wl_assign[p][k] > 0) && wl_kind_is(wl_assign[p][k], kind))
        {
            const struct WlSlot *sl = &wl_slots[style][k];
            int x1, y1, x2, y2;
            wl_room_rect(style, sl, min(5, wl_slot_max(style, sl)), &x1, &y1, &x2, &y2);
            *rx = (x1 + x2) / 2;
            *ry = (y1 + y2) / 2;
            return true;
        }
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    const RoomKind rk = (RoomKind)get_id(room_desc, kind);
    if (dungeon_invalid(dungeon) || (rk <= 0))
        return false;
    long best = 0, guard = 0;
    for (long i = dungeon->room_list_start[rk]; (i != 0) && (guard++ < ROOMS_COUNT);)
    {
        const struct Room *room = room_get(i);
        if (room_is_invalid(room))
            break;
        i = room->next_of_owner;
        if ((long)room->slabs_count > best)
        {
            best = room->slabs_count;
            *rx = subtile_slab(room->central_stl_x) - hx;
            *ry = subtile_slab(room->central_stl_y) - hy;
        }
    }
    return best > 0;
}

struct WlHubs {
    TbBool hatchery, treasury;
    int hx, hy, tx, ty; /* (slabs from the Heart) */
};

/** How much the style wants the kind in this plot (lower: better). */
static long wl_plot_score(int style, PlayerNumber p, RoomKind rkind, const struct WlSlot *sl, const struct WlHubs *hub,
    MapSlabCoord hx, MapSlabCoord hy)
{
    const int cx = (sl->x1 + sl->x2) / 2, cy = (sl->y1 + sl->y2) / 2;
    long score = (long)sl->ring * 1000 + abs(cx) + abs(cy);
    int x1, y1, x2, y2;
    wl_room_rect(style, sl, min(3, wl_slot_max(style, sl)), &x1, &y1, &x2, &y2);
    {
        /* a plot dug before with no room in it (its plan forgotten, or dug before its room could be paid for) is filled
           first: as good as six slabs nearer the hub */
        int open = 0;
        for (int y = y1; y <= y2; y++)
            for (int x = x1; x <= x2; x++)
            {
                const struct SlabMap *slb = wl_slab(hx + x, hy + y);
                if ((slb != NULL) && (slb->room_index <= 0) &&
                    ((slb->kind == SlbT_PATH) || ((slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == p))))
                    open++;
            }
        score -= 600000L * open / 9;
    }
    wl_room_rect(style, sl, 5, &x1, &y1, &x2, &y2);
    const int mx = (x1 + x2) / 2, my = (y1 + y2) / 2;
    const TbBool hatchery = wl_kind_is(rkind, "GARDEN"), treasury = wl_kind_is(rkind, "TREASURE");
    if (wl_kind_main(rkind) || treasury || hatchery)
    {
        /* (the hub before anything the style likes: the main rooms nearest the Hatchery and the Treasury, the Treasury
           beside the Hatchery, the Hatchery beside a Treasury of before) */
        if (hub->hatchery && !hatchery)
            score += 100000L * (abs(mx - hub->hx) + abs(my - hub->hy));
        if (hub->treasury && !treasury)
            score += 100000L * (abs(mx - hub->tx) + abs(my - hub->ty));
    }
    if (hatchery || treasury)
    {
        /* (where most plots round it are free: room for the main rooms beside it) */
        for (int k = 0; k < wl_nslots[style]; k++)
        {
            const struct WlSlot *o = &wl_slots[style][k];
            if ((o != sl) && (abs(o->i - sl->i) <= 1) && (abs(o->j - sl->j) <= 1) && (wl_assign[p][k] == 0))
                score -= 400;
        }
    }
    const TbBool inner = wl_kind_is(rkind, "TREASURE") || wl_kind_is(rkind, "RESEARCH") || wl_kind_is(rkind, "GARDEN") ||
        wl_kind_is(rkind, "LAIR") || wl_kind_is(rkind, "WORKSHOP");
    switch (style)
    {
    case WlS_Walled:
        score += (long)sl->sector * 10000; /* (the enclosure first, then the annexes in turn) */
        break;
    case WlS_Layered:
        if (inner != (sl->ring == 1))
            score += 5000; /* (the inner kinds inside, the others outside) */
        break;
    case WlS_Maze:
        if (!wl_kind_is(rkind, "TREASURE") && !wl_kind_is(rkind, "GARDEN") && !wl_kind_main(rkind) && (sl->ring == 1))
            score += 500; /* (the innermost plots kept for the hub and the main rooms) */
        break;
    default:
        break;
    }
    return score;
}

/** Is the plot free for a room that may grow to its plot's full size: open or diggable all over, no room, nobody near,
 *  a way to the Heart? */
static TbBool wl_plot_free(int style, PlayerNumber p, const struct WlSlot *sl, int s, MapSlabCoord hx, MapSlabCoord hy)
{
    const int cap = wl_slot_max(style, sl);
    if (cap < ((s <= 3) ? 3 : min(WORLD_LAYOUT_MAX_SIDE, (style == WlS_Maze) ? WL_MAZE_MAX : 9)))
        return false; /* (a room that may grow: a plot it can grow in) */
    for (int y = sl->y1; y <= sl->y2; y++)
        for (int x = sl->x1; x <= sl->x2; x++)
        {
            const struct SlabMap *slb = wl_slab(hx + x, hy + y);
            if ((slb == NULL) || !(wl_diggable(p, slb) || wl_floor(p, slb)))
                return false;
        }
    const MapSlabCoord mx = hx + (sl->x1 + sl->x2) / 2, my = hy + (sl->y1 + sl->y2) / 2;
    if (wl_foreign_near(p, mx, my, WL_KEEP_OUT) || !world_rivals_site_ok(p, mx, my))
        return false;
    int x1, y1, x2, y2, sx, sy;
    static int stx[WL_GRID_CELL + WL_STEP], sty[WL_GRID_CELL + WL_STEP];
    wl_room_rect(style, sl, min(s, cap), &x1, &y1, &x2, &y2);
    wl_way_start(style, p, sl, x1, y1, x2, y2, &sx, &sy, stx, sty);
    static int wx[WL_WAY_MAX], wy[WL_WAY_MAX];
    return wl_way(style, p, hx, hy, sx, sy, wx, wy) > 0;
}

/** The bounding square of a room. */
static void wl_room_box(const struct Room *room, MapSlabCoord *x1, MapSlabCoord *y1, MapSlabCoord *x2, MapSlabCoord *y2)
{
    *x1 = *y1 = INT32_MAX;
    *x2 = *y2 = -1;
    unsigned long guard = 0;
    for (SlabCodedCoords s = room->slabs_list; (s > 0) && (guard++ <= room->slabs_count); s = get_next_slab_number_in_room(s))
    {
        *x1 = min(*x1, (MapSlabCoord)slb_num_decode_x(s));
        *y1 = min(*y1, (MapSlabCoord)slb_num_decode_y(s));
        *x2 = max(*x2, (MapSlabCoord)slb_num_decode_x(s));
        *y2 = max(*y2, (MapSlabCoord)slb_num_decode_y(s));
    }
}

static TbBool wl_heart(PlayerNumber p, MapSlabCoord *hx, MapSlabCoord *hy)
{
    const struct Thing *heart = find_players_dungeon_heart(p);
    if (!thing_exists(heart))
        return false;
    *hx = subtile_slab(heart->mappos.x.stl.num);
    *hy = subtile_slab(heart->mappos.y.stl.num);
    return true;
}

static int wl_style_now(PlayerNumber p)
{
    return ((p >= 0) && (p < PLAYERS_MAX) && (wl_style_of[p] >= 0)) ? wl_style_of[p] : WlS_Compact;
}

TbBool world_layout_kind_planned(PlayerNumber plyr_idx, RoomKind rkind)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || (rkind <= 0))
        return false;
    for (int k = 0; k < WL_MAXSLOTS; k++)
        if (wl_assign[plyr_idx][k] == rkind)
            return true;
    return false;
}

int world_layout_room_side(PlayerNumber plyr_idx, RoomKind rkind)
{
    MapSlabCoord hx, hy;
    const struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    if ((rkind <= 0) || dungeon_invalid(dungeon) || !wl_heart(plyr_idx, &hx, &hy))
        return 0;
    wl_make_slots();
    const int style = wl_style_now(plyr_idx);
    int best = 0;
    long guard = 0;
    for (long i = dungeon->room_list_start[rkind]; (i != 0) && (guard++ < ROOMS_COUNT);)
    {
        const struct Room *room = room_get(i);
        if (room_is_invalid(room))
            break;
        i = room->next_of_owner;
        MapSlabCoord x1, y1, x2, y2;
        wl_room_box(room, &x1, &y1, &x2, &y2);
        for (int k = 0; k < wl_nslots[style]; k++)
        {
            const struct WlSlot *sl = &wl_slots[style][k];
            if ((x1 - hx >= sl->x1) && (x2 - hx <= sl->x2) && (y1 - hy >= sl->y1) && (y2 - hy <= sl->y2))
            {
                best = max(best, min(wl_slot_max(style, sl), (int)min(x2 - x1, y2 - y1) + 1));
                break;
            }
        }
    }
    return best;
}

int world_layout_fill_pct(PlayerNumber plyr_idx, RoomKind rkind)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    if ((rkind <= 0) || dungeon_invalid(dungeon))
        return 0;
    long used = 0, cap = 0, guard = 0;
    for (long i = dungeon->room_list_start[rkind]; (i != 0) && (guard++ < ROOMS_COUNT);)
    {
        const struct Room *room = room_get(i);
        if (room_is_invalid(room))
            break;
        i = room->next_of_owner;
        used += room->used_capacity;
        cap += room->total_capacity;
    }
    return (cap > 0) ? (int)(100 * used / cap) : 100;
}

/** Can the kind's room in this plot reach side s: every slab of that square its room of the kind, diggable or open floor
 *  (a room of before standing in a crowded plot can't: another room, a wall of rock, the Heart's floor in the way)? */
static TbBool wl_can_reach(int style, PlayerNumber p, RoomKind rkind, const struct WlSlot *sl, int s, MapSlabCoord hx,
    MapSlabCoord hy)
{
    if (s > wl_slot_max(style, sl))
        return false;
    int x1, y1, x2, y2;
    wl_room_rect(style, sl, s, &x1, &y1, &x2, &y2);
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x <= x2; x++)
        {
            const struct SlabMap *slb = wl_slab(hx + x, hy + y);
            if (slb == NULL)
                return false;
            if (slb->room_index > 0)
            {
                const struct Room *room = room_get(slb->room_index);
                if (room_is_invalid(room) || (room->kind != rkind) || (room->owner != p))
                    return false;
                continue;
            }
            if (!(wl_diggable(p, slb) || wl_floor(p, slb)))
                return false;
        }
    return true;
}

/** How many slabs of the plot's square of side s are its room of the kind. */
static int wl_square_done(int style, PlayerNumber p, RoomKind rkind, const struct WlSlot *sl, int s, MapSlabCoord hx,
    MapSlabCoord hy)
{
    int x1, y1, x2, y2, n = 0;
    wl_room_rect(style, sl, s, &x1, &y1, &x2, &y2);
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x <= x2; x++)
        {
            const struct Room *room = slab_room_get(hx + x, hy + y);
            if (!room_is_invalid(room) && (room->kind == rkind) && (room->owner == p))
                n++;
        }
    return n;
}

/** Its room of the kind standing in the plot, or NULL. */
static const struct Room *wl_plot_room(int style, PlayerNumber p, RoomKind rkind, const struct WlSlot *sl, MapSlabCoord hx,
    MapSlabCoord hy)
{
    int x1, y1, x2, y2;
    wl_room_rect(style, sl, 3, &x1, &y1, &x2, &y2); /* (its smallest square: every size covers it) */
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x <= x2; x++)
        {
            const struct Room *room = slab_room_get(hx + x, hy + y);
            if (!room_is_invalid(room) && (room->kind == rkind) && (room->owner == p))
                return room;
        }
    return NULL;
}

/** Dig (or, instant, open and claim) a slab. */
static int wl_open(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, TbBool instant)
{
    const struct SlabMap *slb = wl_slab(x, y);
    if (slb == NULL)
        return 0;
    if (instant)
    {
        if (wl_diggable(p, slb) || (slb->kind == SlbT_PATH))
        {
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(x), slab_subtile_center(y), p, 0);
            return 1;
        }
        return 0;
    }
    if (wl_diggable(p, slb) && (find_from_task_list(p, get_subtile_number(slab_subtile_center(x), slab_subtile_center(y))) < 0))
        return tag_blocks_for_digging_in_area(slab_subtile(x, 0), slab_subtile(y, 0), p) ? 1 : 0;
    return 0;
}

/** Build or grow the kind's room in its plot to side s: dig its square, its stub and its way, then buy room slabs on
 *  what its Imps have claimed. Returns the slabs placed or marked. */
static int wl_build(int style, struct Computer2 *comp, PlayerNumber p, RoomKind rkind, const struct WlSlot *sl, int s,
    MapSlabCoord hx, MapSlabCoord hy, TbBool instant, long keep_gold, int *placed)
{
    int done = 0;
    const struct RoomConfigStats *roomst = get_room_kind_stats(rkind);
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    int x1, y1, x2, y2, sx, sy;
    wl_room_rect(style, sl, s, &x1, &y1, &x2, &y2);
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x <= x2; x++)
            done += wl_open(p, hx + x, hy + y, instant);
    {
        /* (test switch KFX_AIH: an unfinished square, every 2,000 turns per seat) */
        static GameTurn said[PLAYERS_MAX];
        static int aih = -1;
        if (aih < 0)
            aih = (getenv("KFX_AIH") != NULL) ? 1 : 0;
        if (aih && !instant && ((said[p] == 0) || (game.play_gameturn < said[p]) || (game.play_gameturn - said[p] >= 2000)))
        {
            char row[100] = "";
            int n_room = 0;
            for (int y = y1; y <= y2; y++)
                for (int x = x1; x <= x2; x++)
                {
                    const struct SlabMap *slb = wl_slab(hx + x, hy + y);
                    char c = '?';
                    if (slb == NULL) c = 'x';
                    else if (slb->room_index > 0) { const struct Room *rm = room_get(slb->room_index); c = (rm->kind == rkind) ? 'R' : 'o'; if (rm->kind == rkind) n_room++; }
                    else if (slb->kind == SlbT_CLAIMED) c = (slabmap_owner(slb) == p) ? '-' : '+';
                    else if (slb->kind == SlbT_PATH) c = ' ';
                    else if (wl_diggable(p, slb)) c = '.';
                    else c = '#';
                    if (strlen(row) < sizeof(row) - 2) { row[strlen(row) + 1] = 0; row[strlen(row)] = c; }
                }
            if (n_room < s * s)
            {
                said[p] = game.play_gameturn;
                SYNCLOG("World layout: player %d's %s square %dx%d at %+d,%+d: [%s]", (int)p, room_code_name(rkind), s, s, x1, y1, row);
            }
        }
    }
    static int stx[WL_GRID_CELL + WL_STEP], sty[WL_GRID_CELL + WL_STEP];
    const int ns = wl_way_start(style, p, sl, x1, y1, x2, y2, &sx, &sy, stx, sty);
    for (int k = 0; k < ns; k++)
        done += wl_open(p, hx + stx[k], hy + sty[k], instant);
    static int wx[WL_WAY_MAX], wy[WL_WAY_MAX];
    const int n = wl_way(style, p, hx, hy, sx, sy, wx, wy);
    for (int k = 0; k < n; k++)
        done += wl_open(p, hx + wx[k], hy + wy[k], instant);
    for (int y = y1; y <= y2; y++)
        for (int x = x1; x <= x2; x++)
        {
            const MapSlabCoord ax = hx + x, ay = hy + y;
            const struct SlabMap *slb = wl_slab(ax, ay);
            if ((slb == NULL) || (slb->room_index > 0) || (slb->kind != SlbT_CLAIMED) || (slabmap_owner(slb) != p))
                continue;
            if (instant)
            {
                replace_slab_from_script(ax, ay, roomst->assigned_slab);
                done++;
                continue;
            }
            if ((*placed < WL_PLACE_STEP) && (dungeon->total_money_owned - roomst->cost < keep_gold))
            {
                static GameTurn told[PLAYERS_MAX];
                if ((told[p] == 0) || (game.play_gameturn < told[p]) || (game.play_gameturn - told[p] >= 2000))
                {
                    told[p] = game.play_gameturn;
                    SYNCLOG("World layout: player %d waits to pay its %s (gold %ld, kept back %ld, a slab %ld)", (int)p,
                        room_code_name(rkind), (long)dungeon->total_money_owned, keep_gold, (long)roomst->cost);
                }
            }
            if ((*placed >= WL_PLACE_STEP) || (dungeon->total_money_owned - roomst->cost < keep_gold))
                return done;
            if (!can_build_room_at_slab(p, rkind, ax, ay))
            {
                static GameTurn said[PLAYERS_MAX];
                if ((said[p] == 0) || (game.play_gameturn < said[p]) || (game.play_gameturn - said[p] >= 1000))
                {
                    said[p] = game.play_gameturn;
                    SYNCLOG("World layout: player %d's %s can't go on engine slab (%d,%d): revealed %d, trap %d, door %d, kind %d",
                        (int)p, room_code_name(rkind), (int)ax, (int)ay,
                        (int)subtile_revealed(slab_subtile_center(ax), slab_subtile_center(ay), p),
                        (int)slab_has_trap_on(ax, ay), (int)slab_has_door_thing_on(ax, ay), (int)slb->kind);
                }
                continue;
            }
            if (try_game_action(comp, p, GA_PlaceRoom, 0, slab_subtile_center(ax), slab_subtile_center(ay), 1, rkind) > Lb_OK)
            {
                (*placed)++;
                done++;
            }
        }
    return done;
}

/** Walled: its enclosure's outside corridor dug all round (its Imps reinforce the wall beside it), the gate east made a
 *  trap and door place. */
static int wl_walled_ring(struct Computer2 *comp, PlayerNumber p, MapSlabCoord hx, MapSlabCoord hy, TbBool instant)
{
    int done = 0;
    for (int y = -WL_EXTENT; (y <= WL_EXTENT) && (done < 40); y++)
        for (int x = -WL_EXTENT; (x <= WL_EXTENT) && (done < 40); x++)
        {
            if (!(wl_cline(x) || wl_cline(y)) || (max(abs(x), abs(y)) <= WL_RING))
                continue;
            if (!wl_corridor(WlS_Walled, p, x, y) || !wl_walled_edge(p, x, y))
                continue;
            done += wl_open(p, hx + x, hy + y, instant);
        }
    /* the gate: the slab past the east corridor on the Heart's row */
    for (int x = WL_RING + WL_STEP; x <= WL_RING + WL_STEP * WL_RINGS; x += WL_STEP)
        if (!wl_in_open_plot(p, x + 1, 0))
        {
            x++;
            const int k = wl_open(p, hx + x, hy, instant);
            if ((k > 0) && !computer_player_invalid(comp))
            {
                struct Coord3d pos;
                pos.x.val = subtile_coord_center(slab_subtile_center(hx + x));
                pos.y.val = subtile_coord_center(slab_subtile_center(hy));
                pos.z.val = 0;
                add_to_trap_locations(comp, &pos);
            }
            done += k;
            break;
        }
    return done;
}

int world_layout_step(struct Computer2 *comp, PlayerNumber plyr_idx, int style, uint32_t seed,
    const struct WorldLayoutWant *wants, int count, TbBool instant, long keep_gold)
{
    const PlayerNumber p = plyr_idx;
    MapSlabCoord hx, hy;
    if (!world_mode_active() || (p < 0) || (p >= PLAYERS_MAX) || (style < 0) || (style >= WlS_COUNT) || !wl_heart(p, &hx, &hy))
        return 0;
    wl_make_slots();
    int64_t wx, wy;
    world_slab_to_world(hx, hy, &wx, &wy);
    if ((wl_wx[p] != wx) || (wl_wy[p] != wy) || (wl_style_of[p] != style))
    {
        /* a new Heart (another keeper in the seat, or its Heart moved), or another style: new plots */
        memset(wl_assign[p], 0, sizeof(wl_assign[p]));
        memset(wl_target[p], 0, sizeof(wl_target[p]));
        wl_wx[p] = wx;
        wl_wy[p] = wy;
        wl_style_of[p] = (int8_t)style;
        wl_seed[p] = seed;
        if (style == WlS_Maze)
            wl_maze_make(p, seed);
        SYNCLOG("World layout: player %d's dungeon is laid out %s", (int)p, wl_style_names[style]);
    }
    const int nslots = wl_nslots[style];
    /* the opened parts of a Walled enclosure: the enclosure, and each annex with a room in it */
    wl_open_sectors[p] = 1;
    for (int k = 0; k < nslots; k++)
        if (wl_assign[p][k] != 0)
            wl_open_sectors[p] |= (uint8_t)(1u << wl_slots[style][k].sector);
    int done = 0, placed = 0;
    TbBool started = false; /* one new plot a step */
    /* the Hatchery first, then the Treasury (the hub of the main rooms), the rest in the order wanted */
    int order[64], on = 0;
    static const char *const first[2] = {"GARDEN", "TREASURE"};
    for (int f = 0; f < 2; f++)
        for (int w = 0; (w < count) && (on < 64); w++)
            if ((wants[w].kind > 0) && wl_kind_is(wants[w].kind, first[f]))
                order[on++] = w;
    for (int w = 0; (w < count) && (on < 64); w++)
        if (!((wants[w].kind > 0) && (wl_kind_is(wants[w].kind, "GARDEN") || wl_kind_is(wants[w].kind, "TREASURE"))))
            order[on++] = w;
    for (int o = 0; o < on; o++)
    {
        const int w = order[o];
        const RoomKind rkind = wants[w].kind;
        if ((rkind <= 0) || (wants[w].side <= 0) || !is_room_available(p, rkind))
            continue;
        /* the game said its room is too small (or full): a step bigger than its largest room */
        const TbBool small = !instant && world_layout_room_small(p, rkind);
        const int side = small ? max(3, min(WORLD_LAYOUT_MAX_SIDE, max(wants[w].side, wl_kind_biggest(p, rkind) + 2)) | 1) :
            max(3, min(WORLD_LAYOUT_MAX_SIDE, wants[w].side | 1));
        /* its plot: one given before, or one with its room in it already, where its room is big enough or can still grow
           to the size wanted (the user, 2026-12-01: a keeper with 37 creatures kept the mini Hatchery of its first
           dungeon - it stood in a crowded plot that could not grow, and a kind with a plot got no other: such a room
           stays, and the kind gets another plot at its size) */
        for (int k = 0; k < nslots; k++)
            if ((wl_assign[p][k] == 0) && (wl_plot_room(style, p, rkind, &wl_slots[style][k], hx, hy) != NULL))
                wl_assign[p][k] = rkind;
        /* a plot whose room is short of the side it was given is finished first (the user, 2026-12-01: a new Hatchery
           stood half built for days - another room of its kind, of the size wanted, counted as enough and stopped it) */
        {
            int unfinished = -1;
            for (int k = 0; (k < nslots) && (unfinished < 0); k++)
            {
                if ((wl_assign[p][k] != rkind) || (wl_target[p][k] == 0))
                    continue;
                const struct WlSlot *ks = &wl_slots[style][k];
                const int t = min((int)wl_target[p][k], wl_slot_max(style, ks));
                if (wl_square_done(style, p, rkind, ks, t, hx, hy) >= t * t)
                    continue;
                if (!wl_can_reach(style, p, rkind, ks, t, hx, hy))
                {
                    wl_target[p][k] = 0; /* (its square can't be had any more: no longer held to it) */
                    continue;
                }
                unfinished = k;
            }
            if (unfinished >= 0)
            {
                const struct WlSlot *ks = &wl_slots[style][unfinished];
                const int t = min((int)wl_target[p][unfinished], wl_slot_max(style, ks));
                done += wl_build(style, comp, p, rkind, ks, t, hx, hy, instant, keep_gold / 2, &placed);
                continue;
            }
        }
        int slot = -1;
        TbBool satisfied = false;
        for (int k = 0; (k < nslots) && (slot < 0) && !satisfied; k++)
        {
            if (wl_assign[p][k] != rkind)
                continue;
            const struct WlSlot *ks = &wl_slots[style][k];
            const int kcap = wl_slot_max(style, ks);
            const int kwant = min(side, kcap - (((kcap & 1) == 0) ? 1 : 0));
            const struct Room *kroom = wl_plot_room(style, p, rkind, ks, hx, hy);
            if (kroom == NULL)
            {
                slot = k; /* (a plot given before, not built yet) */
                break;
            }
            MapSlabCoord bx1, by1, bx2, by2;
            wl_room_box(kroom, &bx1, &by1, &bx2, &by2);
            const int khave = (int)min(bx2 - bx1, by2 - by1) + 1;
            if (small)
            {
                /* (a ring more where its plot has the space; at its plot's size or crowded: another plot) */
                if ((khave < kwant) && wl_can_reach(style, p, rkind, ks, kwant, hx, hy))
                    slot = k;
                continue;
            }
            if ((khave >= side) && ((long)kroom->slabs_count >= (long)khave * khave))
                satisfied = true; /* (a room of the size wanted, whole) */
            else if (wl_can_reach(style, p, rkind, ks, max(kwant, min(khave, kcap) | 1), hx, hy))
                slot = k;
        }
        if (satisfied)
            continue;
        if (small && (slot >= 0))
        {
            wl_small_done[p][rkind] = game.play_gameturn + 1;
            SYNCLOG("World layout: player %d's %s is too small: it grows to %dx%d in its plot", (int)p, room_code_name(rkind),
                side, side);
        }
        if (slot < 0)
        {
            /* a new plot: the free one the style likes best for it */
            if (started)
                continue;
            long best = LONG_MAX;
            struct WlHubs hub;
            memset(&hub, 0, sizeof(hub));
            hub.hatchery = wl_hub_at(style, p, "GARDEN", hx, hy, &hub.hx, &hub.hy);
            hub.treasury = wl_hub_at(style, p, "TREASURE", hx, hy, &hub.tx, &hub.ty);
            for (int k = 0; k < nslots; k++)
            {
                if (wl_assign[p][k] != 0)
                    continue;
                const struct WlSlot *sl = &wl_slots[style][k];
                const long score = wl_plot_score(style, p, rkind, sl, &hub, hx, hy);
                if ((score < best) && wl_plot_free(style, p, sl, side, hx, hy))
                {
                    best = score;
                    slot = k;
                }
            }
            if (slot < 0)
                continue; /* no plot left for it */
            if (!instant)
            {
                const struct RoomConfigStats *rst = get_room_kind_stats(rkind);
                const struct Dungeon *gd = get_players_num_dungeon(p);
                const int first_side = min(side, wl_slot_max(style, &wl_slots[style][slot]));
                if (dungeon_invalid(gd) || (gd->total_money_owned < keep_gold + (long)rst->cost * first_side * first_side))
                    continue; /* (no digging before its room can be paid for) */
            }
            wl_assign[p][slot] = rkind;
            wl_open_sectors[p] |= (uint8_t)(1u << wl_slots[style][slot].sector);
            started = true;
            if (small)
            {
                wl_small_done[p][rkind] = game.play_gameturn + 1;
                SYNCLOG("World layout: player %d's %s is too small: a new plot for a %dx%d one", (int)p, room_code_name(rkind),
                    side, side);
            }
            SYNCLOG("World layout: player %d (%s) gives its %s the plot %+d,%+d of its Heart (a %dx%d room)", (int)p,
                wl_style_names[style], room_code_name(rkind), (int)wl_slots[style][slot].i, (int)wl_slots[style][slot].j,
                side, side);
        }
        const struct WlSlot *sl = &wl_slots[style][slot];
        const int cap = wl_slot_max(style, sl);
        const int want = min(side, cap - (((cap & 1) == 0) ? 1 : 0));
        const struct Room *room = wl_plot_room(style, p, rkind, sl, hx, hy);
        int have = 0;
        if (room != NULL)
        {
            MapSlabCoord x1, y1, x2, y2;
            wl_room_box(room, &x1, &y1, &x2, &y2);
            have = min(cap, (int)min(x2 - x1, y2 - y1) + 1);
            if ((have >= want) && ((long)room->slabs_count >= (long)have * have))
                continue; /* (its square is whole and big enough) */
        }
        if (!instant && (room != NULL) && (have < want))
        {
            /* a ring more only when the ring can be paid for (what it has of its square now is kept) */
            const struct RoomConfigStats *rst = get_room_kind_stats(rkind);
            const struct Dungeon *gd = get_players_num_dungeon(p);
            if (dungeon_invalid(gd) || (gd->total_money_owned < keep_gold + (long)rst->cost * (want * want - (long)room->slabs_count)))
            {
                wl_target[p][slot] = (uint8_t)max((int)wl_target[p][slot], have);
                done += wl_build(style, comp, p, rkind, sl, have, hx, hy, instant, keep_gold / 2, &placed);
                continue;
            }
        }
        wl_target[p][slot] = (uint8_t)max((int)wl_target[p][slot], max(want, min(have, cap)));
        done += wl_build(style, comp, p, rkind, sl, max(want, min(have, cap)), hx, hy, instant, keep_gold / 2, &placed);
    }
    if (style == WlS_Walled)
        done += wl_walled_ring(comp, p, hx, hy, instant);
    return done;
}

/******************************************************************************/
/* Saved with the world: LAY1 (each seat's plan) */
#define WL_SAVE_VERSION 2
struct WlSaved1 {
    int8_t style;
    uint8_t pad[3];
    uint32_t seed;
    int64_t wx, wy;
    RoomKind assign[WL_MAXSLOTS];
};
struct WlSaved {
    int8_t style;
    uint8_t pad[3];
    uint32_t seed;
    int64_t wx, wy;
    RoomKind assign[WL_MAXSLOTS];
    uint8_t target[WL_MAXSLOTS];
};

void world_layout_reset(void)
{
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        world_layout_forget(p);
}

size_t world_layout_save_size(void)
{
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        if (wl_style_of[p] >= 0)
            return 8 + PLAYERS_MAX * sizeof(struct WlSaved);
    return 0;
}

void world_layout_save(uint8_t *buf)
{
    const uint32_t hdr[2] = {WL_SAVE_VERSION, (uint32_t)PLAYERS_MAX};
    memcpy(buf, hdr, 8);
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        struct WlSaved w;
        memset(&w, 0, sizeof(w));
        w.style = wl_style_of[p];
        w.seed = wl_seed[p];
        w.wx = wl_wx[p];
        w.wy = wl_wy[p];
        memcpy(w.assign, wl_assign[p], sizeof(w.assign));
        memcpy(w.target, wl_target[p], sizeof(w.target));
        memcpy(buf + 8 + p * sizeof(w), &w, sizeof(w));
    }
}

TbBool world_layout_load(const uint8_t *buf, size_t len)
{
    world_layout_reset();
    if (len < 8)
        return false;
    uint32_t hdr[2];
    memcpy(hdr, buf, 8);
    const size_t each = (hdr[0] == 1) ? sizeof(struct WlSaved1) : sizeof(struct WlSaved);
    if (((hdr[0] != 1) && (hdr[0] != WL_SAVE_VERSION)) || (len < 8 + (size_t)hdr[1] * each))
        return false;
    const int n = min((int)hdr[1], PLAYERS_MAX);
    for (PlayerNumber p = 0; p < n; p++)
    {
        struct WlSaved w;
        memset(&w, 0, sizeof(w));
        memcpy(&w, buf + 8 + p * each, each); /* (version 1: no sizes, they are 0) */
        if ((w.style < 0) || (w.style >= WlS_COUNT))
            continue;
        wl_style_of[p] = w.style;
        wl_seed[p] = w.seed;
        wl_wx[p] = w.wx;
        wl_wy[p] = w.wy;
        memcpy(wl_assign[p], w.assign, sizeof(wl_assign[p]));
        memcpy(wl_target[p], w.target, sizeof(wl_target[p]));
        if (w.style == WlS_Maze)
            wl_maze_make(p, w.seed);
    }
    return true;
}

#ifdef __cplusplus
}
#endif
