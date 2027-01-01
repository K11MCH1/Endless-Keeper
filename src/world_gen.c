/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_gen.c
 *     Endless-world chunk generator.
 * @par Purpose:
 *     C port of the generation part of the Python reference generator (worldgen.py)
 *     (GENERATOR_VERSION 2): hashing, random numbers, noise, climate and biomes,
 *     terrain, gems, structure placement (random spread) and structure layouts.
 *     A chunk is a pure function of (seed, chunk x, chunk y).
 * @par Comment:
 *     C standard library only, so tests/world_gen/ can build it natively and
 *     compare it with the Python reference chunk by chunk.
 *     Every floating point operation is one IEEE double operation in the same
 *     order as in Python: SSE2 math on 32-bit x86, no x87, no FMA contraction.
 *     Python ints are emulated with uint64_t wrap-around (hashes) and int64_t
 *     (coordinates), with Python's floor division, floor shifts and round().
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "world_gen.h"
#include "world_dm_arena.h"
#include "world_vault_plan.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Python floats: IEEE doubles, every operation rounded on its own. */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("fp-contract=off")
#if defined(__i386__)
#pragma GCC target ("sse2,fpmath=sse")
#endif
#elif defined(__clang__)
#pragma clang fp contract(off)
#endif

/* (GCC does not update __SSE2_MATH__ for the pragma, but it does switch the code generation) */
#if defined(__i386__) && !defined(__SSE2_MATH__) && !(defined(__GNUC__) && !defined(__clang__))
#error "world_gen.c must use SSE2 double math (-msse2 -mfpmath=sse), not x87, to match worldgen.py"
#endif

/******************************************************************************/
#define WG_GOLDEN 0x9E3779B97F4A7C15ULL
#define WG_P1 0x9E3779B97F4A7C15ULL
#define WG_P2 0xC2B2AE3D27D4EB4FULL
#define WG_P3 0xD6E8FEB86659FD93ULL
#define WG_OCTAVE 0x632BE59BD9B4E019ULL
#define WG_I32_MIN (-2147483647LL - 1)
#define WG_I32_MAX 2147483647LL
#define START_X 8 /* worldgen.PLAYER_START */
#define START_Y 8
/* worldgen.START_GOLD_FREE: no gold this close (square distance) to the player's heart; the heart room and its
 * walls reach 4 slabs out, so 15 slabs of space are left between the dungeon and the nearest gold */
#define START_GOLD_FREE (4 + 15)
/* worldgen.START_PATH_FREE: no dirt path (unclaimed path) this close to the heart (square distance): 30 slabs
 * round the dungeon. Other structures never reach in this far. */
#define START_PATH_FREE (4 + 30)
/* worldgen.SEAM_*: gold seams (generator version 6). One possible seam in every SEAM_CELL x SEAM_CELL square: a
 * bent ellipse with a lumpy edge, half of them with a second lobe, a third with a dense core. They fill earth,
 * liquids and rock; caves cut them; only the pieces you can reach are kept. */
#define SEAM_CELL 24
#define SEAM_CHANCE 0.45
#define SEAM_HALF_LENGTH_MIN 3.5
#define SEAM_HALF_LENGTH_EXTRA 6.5
#define SEAM_ASPECT_MIN 1.3
#define SEAM_ASPECT_EXTRA 3.2
#define SEAM_MIN_HALF_WIDTH 1.4
#define SEAM_LOBE_CHANCE 0.5
#define SEAM_DENSE_CHANCE 0.35
#define SEAM_EDGE 0.6
/* worldgen.REACH_CELLS: reachable ground is open (not rock) and a flood through open ground from it reaches this
 * many slabs (the pockets inside rock masses are far smaller) */
#define REACH_CELLS 400
#define REACH_SET_CAP 4096 /* the flood's hash set: up to REACH_CELLS open slabs and their rock neighbours */
#define GEMS_TRIES 4       /* worldgen.GEMS_TRIES */
#define STRUCTURE_TRIES 8  /* worldgen.STRUCTURE_TRIES: the first where it always was, the others anywhere in the chunk */
/* Structures only exist in chunks inside the int32 range, so boxes can be clamped to this. */
#define BOX_LIMIT (1LL << 40)

/* Caches (results never depend on them). Cleared at the next call once over the CLEAR size;
 * past MAX_FILL (a single huge wg_structures_in), results are computed without being cached.
 * CAPs are powers of two. The test overrides them with tiny ones (WG_SMALL_CACHES). */
#ifdef WG_SMALL_CACHES
#define CAND_CAP 64
#define CAND_CLEAR 8
#define CAND_MAX_FILL 16
#define LAY_CAP 16
#define LAY_CLEAR 2
#define LAY_MAX_FILL 3
#define SEAM_CAP 32 /* holds the 3x3 squares round a slab; emptied every 16 seams */
#else
#define CAND_CAP 16384
#define CAND_CLEAR 6144
#define CAND_MAX_FILL 12288
#define LAY_CAP 4096
#define LAY_CLEAR 1536
#define LAY_MAX_FILL 3072
#define SEAM_CAP 1024
#endif
#define LAY_MAX_BYTES ((size_t)24 << 20)

#define MAX_LTHINGS 64  /* things of one structure: a keeper has at most 6 imps and 12 creatures; a rival pair two
                           keepers, their skirmishers and the battlefield's prize */
#define MAX_FOUND 64    /* structures touching one chunk, before the WG_MAX_CHUNK_STRUCTS check */

#define COUNT_OF(a) ((int)(sizeof(a) / sizeof((a)[0])))

enum { D_N = 0, D_E, D_S, D_W }; /* worldgen.DIRS order */
static const int dir_x[4] = {0, 1, 0, -1};
static const int dir_y[4] = {-1, 0, 1, 0};

static const char *const slab_names[WgS_COUNT] = {
    "HARD", "GOLD", "DENSE_GOLD", "GEMS", "DIRT", "PATH", "PRETTY_PATH", "LAVA", "WATER", "WALL",
    "ENTRANCE_ZONE", "HEART_PEDESTAL", "TREASURY_AREA", "LAIR_AREA", "HATCHERY", "TRAINING_AREA",
    "BOOK_SHELVES", "DOOR_WOODEN", "DOOR_BRACE", "ICE"};

static const char *const type_names[WgT_COUNT] = {"start", "keeper", "fortress", "portal", "reward", "rival"};

enum {
    N_WX, N_WY, N_HARD, N_ROCK, N_CAVE, N_CAVEM, N_TUN, N_TUNM, N_LAVA, N_LRIV, N_LRIVM, N_WATER,
    N_GOLD, N_GOLDB,
    N_HEAT, N_MOIST, N_HARDC, N_WEIRD, N_BWX, N_BWY, N_WRIV, N_WRIVM, N_COUNT
};
static const char *const noise_names[N_COUNT] = {
    "wx", "wy", "hard", "rock", "cave", "cavem", "tun", "tunm", "lava", "lriv", "lrivm", "water",
    "gold", "goldb",
    "heat", "moist", "hardness", "weird", "bwx", "bwy", "wriv", "wrivm"};

/* worldgen.BIOMES: name, climate point (heat, moisture, hardness, weirdness), texture pack id */
static const char *const biome_names[WgB_COUNT] = {
    "earthen", "rocky", "volcanic", "flooded", "frozen", "sandstone", "crystal", "ruins",
    "lava_ocean", "flooded_ocean", "lava_rivers", "flooded_rivers", "deadmans_land", "dark_forest"};
static const double biome_point[WgB_COUNT][4] = {
    {0.00, 0.00, 0.00, 0.00},   /* earthen */
    {0.00, 0.00, 0.34, 0.00},   /* rocky */
    {0.34, -0.07, 0.09, 0.00},  /* volcanic */
    {-0.04, 0.34, -0.09, 0.00}, /* flooded */
    {-0.34, 0.09, 0.07, 0.00},  /* frozen */
    {0.23, -0.32, -0.20, 0.00}, /* sandstone */
    {0.00, 0.00, 0.14, 0.62},   /* crystal */
    {0.00, 0.00, -0.14, -0.62}, /* ruins */
    [WgB_DarkForest] = {0.04, 0.18, -0.20, 0.24},
};
static const int biome_texture[WgB_COUNT] = {1, 7, 13, 12, 3, 9, 10, 2, 13, 12, 13, 12, 1, 15};

/** worldgen.BIOME_CREATURES: weight multipliers (1 when not listed) */
struct BiomeMult {
    uint8_t biome;
    const char *name;
    int mult;
};
static const struct BiomeMult biome_creatures[] = {
    {WgB_Volcanic, "HELL_HOUND", 3}, {WgB_Volcanic, "DEMONSPAWN", 2}, {WgB_Volcanic, "DRAGON", 2},
    {WgB_Flooded, "TENTACLE", 3}, {WgB_Flooded, "BUG", 2}, {WgB_Flooded, "FLY", 2}, {WgB_Flooded, "SPIDER", 2},
    {WgB_Frozen, "GHOST", 3}, {WgB_Frozen, "SKELETON", 3}, {WgB_Frozen, "VAMPIRE", 2},
    {WgB_Sandstone, "ORC", 2}, {WgB_Sandstone, "TROLL", 2}, {WgB_Sandstone, "BILE_DEMON", 2}};

/* worldgen._GX / _GY (math.cos / math.sin of i*pi/8), bit for bit */
static const double grad_x[16] = {
    0x1.0000000000000p+0, 0x1.d906bcf328d46p-1, 0x1.6a09e667f3bcdp-1, 0x1.87de2a6aea964p-2,
    0x1.1a62633145c07p-54, -0x1.87de2a6aea962p-2, -0x1.6a09e667f3bccp-1, -0x1.d906bcf328d46p-1,
    -0x1.0000000000000p+0, -0x1.d906bcf328d47p-1, -0x1.6a09e667f3bcep-1, -0x1.87de2a6aea96dp-2,
    -0x1.a79394c9e8a0ap-53, 0x1.87de2a6aea967p-2, 0x1.6a09e667f3bcbp-1, 0x1.d906bcf328d44p-1};
static const double grad_y[16] = {
    0x0.0p+0, 0x1.87de2a6aea963p-2, 0x1.6a09e667f3bccp-1, 0x1.d906bcf328d46p-1,
    0x1.0000000000000p+0, 0x1.d906bcf328d46p-1, 0x1.6a09e667f3bcdp-1, 0x1.87de2a6aea965p-2,
    0x1.1a62633145c07p-53, -0x1.87de2a6aea961p-2, -0x1.6a09e667f3bccp-1, -0x1.d906bcf328d44p-1,
    -0x1.0000000000000p+0, -0x1.d906bcf328d45p-1, -0x1.6a09e667f3bcep-1, -0x1.87de2a6aea96ep-2};

/* math.radians(x) is x * (pi / 180.0) in CPython */
static const double deg_to_rad = 0x1.1df46a2529d39p-6;

struct Weighted {
    const char *name;
    int weight;
    int min_dist;
};

static const struct Weighted keeper_creatures[] = {
    {"FLY", 4, 0}, {"BUG", 4, 0}, {"SPIDER", 3, 0}, {"DEMONSPAWN", 3, 0}, {"TROLL", 3, 0}, {"ORC", 3, 0},
    {"SORCEROR", 2, 200}, {"HELL_HOUND", 2, 200}, {"DARK_MISTRESS", 2, 260}, {"BILE_DEMON", 2, 260},
    {"TENTACLE", 1, 260}, {"VAMPIRE", 1, 400}, {"DRAGON", 1, 450}};
static const struct Weighted hero_types[] = {
    {"ARCHER", 4, 0}, {"DWARFA", 3, 0}, {"THIEF", 2, 0}, {"BARBARIAN", 3, 120}, {"MONK", 2, 160},
    {"WIZARD", 2, 200}, {"WITCH", 1, 260}, {"SAMURAI", 1, 320}, {"GIANT", 1, 320}, {"KNIGHT", 1, 400}};
/* no Resurrect, Transfer, Hidden World or Get Gold boxes in endless worlds (2026-11-08) */
static const struct Weighted special_boxes[] = {
    {"SPECBOX_REVMAP", 3, 0}, {"SPECBOX_STEALHR", 2, 0}, {"SPECBOX_MULTPLY", 1, 0}, {"SPECBOX_INCLEV", 3, 0},
    {"SPECBOX_MKSAFE", 1, 0}, {"SPECBOX_HEALALL", 2, 0}};
static const struct Weighted neutral_creatures[] = {
    {"FLY", 3, 0}, {"BUG", 3, 0}, {"SPIDER", 2, 0}, {"DEMONSPAWN", 2, 0}, {"TROLL", 2, 60}, {"ORC", 2, 60},
    {"SORCEROR", 1, 150}, {"DARK_MISTRESS", 1, 200}, {"BILE_DEMON", 1, 200}, {"HELL_HOUND", 1, 150},
    {"VAMPIRE", 1, 350}, {"DRAGON", 1, 400}};

/** worldgen.BIOME_EXTRA_CREATURES: appended to a biome's keeper and neutral creature pools */
struct BiomeExtra {
    uint8_t biome;
    struct Weighted w;
};
static const struct BiomeExtra biome_extra_creatures[] = {
    {WgB_Frozen, {"GHOST", 1, 0}}, {WgB_Frozen, {"SKELETON", 1, 0}}};

/** worldgen.BIOME_GEMS / GEMS_DEFAULT: gem cluster chance per chunk and max extra cells (default 0.01, 1):
 *  gems are very rare and come as 1-2 slabs */
static const double biome_gem_chance[WgB_COUNT] = {0.01, 0.01, 0.015, 0.01, 0.01, 0.01, 0.04, 0.01, 0.01, 0.01, 0.01, 0.01, 0.0, 0.01};
static const int biome_gem_extra[WgB_COUNT] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1};
#define MAX_GEM_CELLS 9

/* version 7's noises (salted "v7:<name>") */
enum {
    V7_BWX, V7_BWY, V7_RHEAT, V7_RMOIST, V7_RHARD, V7_FINE, V7_HEAT, V7_MOIST, V7_HARD, V7_WEIRD, V7_OCEAN,
    V7_RIVERP, V7_DMLW, V7_DMLCELL, V7_DITHER, V7_RIB, V7_RIDGE, V7_RIDGEON, V7_RIDGEP, V7_OPEN, V7_LLAKEM,
    V7_LLAKE, V7_LRIV, V7_LRIVM, V7_WLAKEM, V7_WLAKE, V7_WRIV, V7_WRIVM, V7_RUINS, V7_CAVERN, V7_PILLAR,
    V7_MOUNT, V7_MOUNTM, V7_MOUNTW, V7_PASS, V7_GRIVER, V7_GRIVERM, V7_GFORD, V7_ISLAND, V7_ISLET, V7_RIV1,
    V7_RIV2, V7_RIV3, V7_RIVM, V7_FORD, V7_SEAM, V7_DMLSTART, V7_LIQTYPE, V7_ARCH, V7_ISLET2, V7_ISLET3, V7_COUNT
};
static const char *const v7_names[V7_COUNT] = {
    "bwx", "bwy", "rheat", "rmoist", "rhard", "fine", "heat", "moist", "hard", "weird", "ocean",
    "riverp", "dmlw", "dmlcell", "dither", "rib", "ridge", "ridgeon", "ridgep", "open", "llakem",
    "llake", "lriv", "lrivm", "wlakem", "wlake", "wriv", "wrivm", "ruins", "cavern", "pillar",
    "mount", "mountm", "mountw", "pass", "griver", "griverm", "gford", "island", "islet", "riv1",
    "riv2", "riv3", "rivm", "ford", "seam", "dmlstart", "liqtype", "arch", "islet2", "islet3"};

/** worldgen.Spec (random spread placement); indexed by WgStructType. */
struct Spec {
    int spacing, separation;
    double chance;
    int min_dist, radius, priority, margin;
};
static const struct Spec specs[WgT_COUNT] = {
    {1, 0, 1.0, 0, 32, 99, 3},     /* start: the portal's path ring reaches 32 slabs out */
    {24, 10, 0.45, 150, 24, 4, 8}, /* keeper */
    {14, 5, 0.6, 90, 10, 3, 3},    /* fortress */
    {7, 2, 0.75, 40, 6, 2, 3},     /* portal */
    {4, 1, 0.495, 26, 6, 1, 3},    /* reward: 10% rarer than 0.55 (2026-11-08) */
    {28, 8, 0.0, 170, 60, 5, 8},   /* rival pair: none before version 9 (structs_in never asks for them); its size,
                                      priority (above every other kind) and margin hold in every version */
};
/* Version 8: the same structures packed tighter, about 2.5 times as many in the same ground (spacing and chance), and
   nearer the start: hero fortresses from 40 slabs (90), computer keepers from 80 (150); portals and caves as before.
   Their sizes, margins and priorities are version 7's. */
static const struct Spec specs_v8[WgT_COUNT] = {
    {1, 0, 1.0, 0, 32, 99, 3},     /* start */
    {15, 6, 0.45, 80, 24, 4, 8},   /* keeper: 24 -> 15 chunks */
    {9, 3, 0.6, 40, 10, 3, 3},     /* fortress: 14 -> 9 */
    {4, 1, 0.6, 40, 6, 2, 3},      /* portal: 7 -> 4, chance 0.75 -> 0.6 */
    {3, 1, 0.7, 26, 6, 1, 3},      /* reward: 4 -> 3, chance 0.495 -> 0.7 */
    {28, 8, 0.0, 170, 60, 5, 8},   /* rival pair: none */
};
/* Version 9 (2026-11-24, the user: portals "too close together", reward caves up to make up for it, enemy keepers
   allowed from 50 slabs): version 8 with portals on a wider grid (8 chunks, at least 4 apart: about 40 in 1000x1000
   slabs instead of 114, the nearest usually ~110 slabs away instead of ~54), reward caves 0.7 -> 0.95 (about 300 in
   1000x1000 instead of 208) and computer keepers from 50 slabs (80). */
static const struct Spec specs_v9[WgT_COUNT] = {
    {1, 0, 1.0, 0, 32, 99, 3},     /* start */
    {15, 6, 0.45, 50, 24, 4, 8},   /* keeper: from 80 -> 50 slabs */
    {9, 3, 0.6, 40, 10, 3, 3},     /* fortress */
    {8, 4, 0.85, 40, 6, 2, 3},     /* portal: 4 -> 8 chunks, separation 1 -> 4, chance 0.6 -> 0.85 */
    {3, 1, 0.95, 26, 6, 1, 3},     /* reward: chance 0.7 -> 0.95 */
    {28, 8, 0.55, 220, 60, 5, 8},  /* rival pair (2026-11-25): one region of 28 x 28 chunks in two has one, its middle
                                      220+ slabs from the start (its nearer heart 180+): not crowding the start */
};
/* worldgen.SPECS (highest priority first) is keeper, fortress, portal, reward: the enum order */
#define PLACED_MASK ((1u << WgT_Keeper) | (1u << WgT_Fortress) | (1u << WgT_Portal) | (1u << WgT_Reward) | (1u << WgT_Rival))

enum { OP_NONE = 0, OP_SOFT, OP_SET };

/** A structure start: worldgen.Structure without its pieces. */
struct Cand {
    uint8_t type;
    int32_t ccx, ccy;        /* start chunk */
    int64_t ox, oy;          /* origin slab */
    int64_t x1, y1, x2, y2;  /* bbox */
    uint64_t seed;
    double distance;
    uint8_t biome;           /* Structure.biome: the biome at the origin */
};

struct LThing {
    uint8_t is_creature, owner, level, has_gate;
    const char *name;
    int64_t sx, sy;          /* slab */
    double x, y;             /* subtiles */
};

/** A built structure: worldgen.Structure.pieces() as a grid over the bbox, plus its ref. */
struct Layout {
    struct Cand st;
    struct WgStructRef ref;
    struct WgStructRef ref2; /* a rival pair: the second keeper (ref is the first) */
    uint8_t pair;            /* a rival pair: its chunks and wg_structures_in report ref and ref2 */
    int side;
    int nthings;
    int overflow;
    size_t bytes;
    struct LThing things[MAX_LTHINGS];
    uint8_t *op, *slab, *own;
    uint8_t cells[];
};

/** A gold seam's slabs, kept in a direct-mapped cache: the grid over their bounding box (0, WgS_Gold or
 *  WgS_DenseGold); w = 0 when the square has none. */
struct SeamEntry {
    uint8_t valid;
    uint8_t stage;     /* version 7 (seam_gold): 0 when the seam is finished, else SEAM_BOX or SEAM_RAW */
    int64_t cx, cy;
    int64_t x0, y0;
    int w, h;
    uint8_t *cells;
};

/* Version 7 works a square's deposit out in three steps, each only when a slab asked for lies inside what the step
 * before left (the same slabs of gold in the end as doing it all at once, which is how it was until 2026-11-13: a
 * deposit that is drawn, cut and tested never has gold outside the box of what was drawn, and that never outside the
 * box of what the drawing visits): SEAM_BOX: measured only: the box of every slab its drawing would visit, no cells;
 * SEAM_RAW: drawn: the gold as drawn, before caves, lava and water cut it and the pieces out of reach go; 0: finished. */
#define SEAM_BOX 1
#define SEAM_RAW 2

/** The reachability flood's scratch: an open-addressing set of slabs (0 empty, 1 rock, 2 open, 3 open and seen;
 *  version 7 also 4: next to the flood, its ground not worked out yet). */
struct ReachSet {
    int64_t x[REACH_SET_CAP], y[REACH_SET_CAP];
    uint8_t st[REACH_SET_CAP];
    int64_t stack[REACH_CELLS + 8][2];
    int32_t pend[REACH_SET_CAP]; /* version 7: the slots of slabs next to the flood that are not worked out yet (st 4) */
};

struct CandEntry {
    uint32_t gen;
    uint8_t type;
    uint8_t exists;
    int64_t rx, ry;
    struct Cand c;
};

/* Record additions from a small blocking query, including recursive
   placement checks. The simulation thread publishes them in scan order. */
enum { ScanEntries = 256 };
struct CandidateWrites {
    int count;
    struct CandEntry entries[ScanEntries];
};

struct WgRange wg_range(int id)
{
    switch (id) {
    case WoSize: return (struct WgRange){25,100,500};
    case WoRock: return (struct WgRange){0,100,300};
    case WoRiverWidth: case WoSeam: return (struct WgRange){10,100,500};
    case WoSingle: case WoHome: return (struct WgRange){0,0,WgB_COUNT};
    case WoCluster: return (struct WgRange){1,2,9};
    case WoGemMode: return (struct WgRange){0,0,1};
    case WoFirst: return (struct WgRange){1,4,9};
    case WoLast: return (struct WgRange){1,9,9};
    case WoMoney: return (struct WgRange){0,10000,40000};
    case WoImps: return (struct WgRange){1,8,13};
    case WoPortalDist: return (struct WgRange){0,0,26}; /* 0 selects the original 8-14 roll */
    case WoDungeon: return (struct WgRange){3,3,6}; /* floor radius */
    case WoTreasury: return (struct WgRange){0,0,2};
    case WoEnemyDist: return (struct WgRange){50,50,2000};
    case WoFortDist: return (struct WgRange){40,40,2000};
    case WoSpacing: return (struct WgRange){1000,1000,5000};
    default: return (struct WgRange){id >= WoCircle ? 10 : 0,100,500};
    }
}

int wg_value(const struct WgOptions *o, int id)
{
    const struct WgRange r = wg_range(id);
    const int v = r.def + (o ? o->delta[id] : 0);
    return v < r.low ? r.low : v > r.high ? r.high : v;
}

void wg_set(struct WgOptions *o, int id, int value)
{
    const struct WgRange r = wg_range(id);
    const int n = value < r.low ? r.low : value > r.high ? r.high : value;
    o->delta[id] = (int16_t)(n - r.def);
    if (id == WoFirst && n > wg_value(o,WoLast)) o->delta[WoLast] = n - 9;
    if (id == WoLast && n < wg_value(o,WoFirst)) o->delta[WoFirst] = n - 4;
}

int wg_circle_end(const struct WgOptions *o, int circle)
{
    int end = 0;
    for (int i = 1; i <= circle && i <= 8; i++)
        end += (250*i*wg_value(o,WoCircle+i-1)+50)/100;
    return end;
}

int wg_circle(const struct WgOptions *o, double distance)
{
    int end = 0;
    for (int i = 1; i <= 8; i++) {
        end += (250*i*wg_value(o,WoCircle+i-1)+50)/100;
        if (distance < end) return i;
    }
    return 9;
}

int wg_gems_allowed(const struct WgOptions *o, int circle)
{
    if (!wg_value(o,WoGems)) return 0;
    if (!wg_value(o,WoGemMode)) return circle >= 4;
    return circle >= wg_value(o,WoFirst) && circle <= wg_value(o,WoLast);
}

struct WgWorld {
    struct WfCache *forest;
    int dm_realms;
    unsigned dm_humans;
    int dm_classic;
    const struct DmBoard *dm_board;
    const struct DmArena *dm_arena;
    struct WgOptions options;
    int defer_gem_end;
    struct Spec custom[WgT_COUNT];
    double factor[WoCount];
    uint64_t seed;
    uint64_t s_noise[N_COUNT];
    uint64_t s_gems;
    uint64_t s_seam;
    int version;                     /* the generator version (6, 7 or 8) */
    int rival_min_dist;              /* test hook (wg_world_set_rival_min_dist): rival pairs from this far; 0: the spec's */
    uint64_t s7[V7_COUNT];           /* version 7's noises */
    int dml_start;                   /* version 7: Dead Man's Land round the start (1 seed in 100) */
    double dml_cx, dml_cy, dml_r;
    uint64_t spec_salt[WgT_COUNT];
    struct SeamEntry *seam;
    int seam_count;
    uint32_t seam_epoch;             /* goes up whenever the seam cache is emptied: pointers into it are stale then */
    struct SeamNear {                /* the seams of the squares round one square, found once (seam_gold) */
        int64_t gx, gy;
        uint32_t epoch;
        uint8_t ok, n;
        struct SeamEntry *e[25];
    } seam_near[4];                  /* by the square's parity: a chunk lies in four squares at most */
    struct ReachSet *reach;
    struct GroundMemo *gmemo;        /* version 7: ground7 of slabs asked for lately (the same answers, sooner) */
    struct Cand start;
    struct Layout *start_layout;
    struct CandEntry *cand;
    struct CandidateWrites *pending;
    uint32_t cand_gen;
    int cand_count;
    struct Layout **lay;
    int lay_count;
    size_t lay_bytes;
};

/******************************************************************************/
/* Hashing                                                                    */
/******************************************************************************/

static uint64_t mix64(uint64_t z)
{
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

/** worldgen.hash64: integers hash as their low 64 bits (two's complement). */
static uint64_t hash_vals(const uint64_t *v, int n)
{
    uint64_t h = 0x243F6A8885A308D3ULL;
    int i;
    for (i = 0; i < n; i++)
        h = mix64((h ^ v[i]) + WG_GOLDEN);
    return h;
}

static uint64_t hash2(uint64_t a, uint64_t b)
{
    uint64_t v[2];
    v[0] = a; v[1] = b;
    return hash_vals(v, 2);
}

static uint64_t hash3(uint64_t a, uint64_t b, uint64_t c)
{
    uint64_t v[3];
    v[0] = a; v[1] = b; v[2] = c;
    return hash_vals(v, 3);
}

static uint64_t hash4(uint64_t a, uint64_t b, uint64_t c, uint64_t d)
{
    uint64_t v[4];
    v[0] = a; v[1] = b; v[2] = c; v[3] = d;
    return hash_vals(v, 4);
}

static uint64_t hash5(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e)
{
    uint64_t v[5];
    v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e;
    return hash_vals(v, 5);
}

/******************************************************************************/
/* SHA-256 (for worldgen.salt and text seeds)                                 */
/******************************************************************************/

struct Sha256 {
    uint32_t h[8];
    uint8_t buf[64];
    size_t used;
    uint64_t total;
};

static const uint32_t sha_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define ROR32(v, n) (((v) >> (n)) | ((v) << (32 - (n))))

static void sha256_block(uint32_t *h, const uint8_t *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, k, t1, t2;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) |
               (uint32_t)p[4 * i + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = ROR32(w[i - 15], 7) ^ ROR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR32(w[i - 2], 17) ^ ROR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; k = h[7];
    for (i = 0; i < 64; i++) {
        t1 = k + (ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25)) + ((e & f) ^ (~e & g)) + sha_k[i] + w[i];
        t2 = (ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        k = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += k;
}

static void sha256_init(struct Sha256 *s)
{
    static const uint32_t iv[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, iv, sizeof iv);
    s->used = 0;
    s->total = 0;
}

static void sha256_update(struct Sha256 *s, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    s->total += len;
    while (len > 0) {
        size_t n = 64 - s->used;
        if (n > len)
            n = len;
        memcpy(s->buf + s->used, p, n);
        s->used += n;
        p += n;
        len -= n;
        if (s->used == 64) {
            sha256_block(s->h, s->buf);
            s->used = 0;
        }
    }
}

/** First 8 bytes of the digest, little endian (worldgen.salt). */
static uint64_t sha256_final64(struct Sha256 *s)
{
    uint64_t bits = s->total * 8;
    uint8_t pad = 0x80, zero = 0, len[8];
    uint64_t out = 0;
    int i;
    sha256_update(s, &pad, 1);
    while (s->used != 56)
        sha256_update(s, &zero, 1);
    for (i = 0; i < 8; i++)
        len[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_update(s, len, 8);
    /* digest bytes 0..7 are h[0] and h[1], big endian; read them as a little endian number */
    for (i = 0; i < 4; i++)
        out |= (uint64_t)((s->h[0] >> (24 - 8 * i)) & 0xFF) << (8 * i);
    for (i = 0; i < 4; i++)
        out |= (uint64_t)((s->h[1] >> (24 - 8 * i)) & 0xFF) << (8 * (i + 4));
    return out;
}

static uint64_t salt2(const char *prefix, const char *text, size_t text_len)
{
    struct Sha256 s;
    sha256_init(&s);
    sha256_update(&s, prefix, strlen(prefix));
    sha256_update(&s, text, text_len);
    return sha256_final64(&s);
}

/******************************************************************************/
/* Seeds                                                                      */
/******************************************************************************/

/** Code point of the UTF-8 sequence at p (n bytes), or -1. */
static long utf8_at(const unsigned char *p, size_t n)
{
    if (n == 1 && p[0] < 0x80)
        return p[0];
    if (n == 2 && (p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80)
        return ((long)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
    if (n == 3 && (p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80)
        return ((long)(p[0] & 0x0F) << 12) | ((long)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    return -1;
}

/** Python's str.isspace() (what str.strip() removes). */
static int py_space(long c)
{
    return (c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x20) || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F ||
           c == 0x3000;
}

static size_t utf8_len(unsigned char b)
{
    if (b < 0x80)
        return 1;
    if ((b & 0xE0) == 0xC0)
        return 2;
    if ((b & 0xF0) == 0xE0)
        return 3;
    return 4;
}

int wg_parse_seed(const char *text, uint64_t *seed)
{
    const unsigned char *b, *e, *p;
    uint64_t v = 0;
    int neg = 0, digits = 1;
    if (text == NULL || seed == NULL)
        return -1;
    b = (const unsigned char *)text;
    e = b + strlen(text);
    /* str(seed).strip() */
    while (b < e) {
        size_t n = utf8_len(*b);
        if (n > (size_t)(e - b) || !py_space(utf8_at(b, n)))
            break;
        b += n;
    }
    while (e > b) {
        size_t n = 1;
        while (n < 4 && n < (size_t)(e - b) && (e[-(ptrdiff_t)n] & 0xC0) == 0x80)
            n++;
        if (!py_space(utf8_at(e - n, n)))
            break;
        e -= n;
    }
    if (b == e)
        return -1; /* MapError("seed is empty") */
    /* re.fullmatch(r"-?\d+", s): int(s) & M64 (ASCII digits) */
    p = b;
    if (*p == '-') {
        neg = 1;
        p++;
    }
    if (p == e)
        digits = 0;
    for (; p < e && digits; p++) {
        if (*p < '0' || *p > '9')
            digits = 0;
        else
            v = v * 10 + (uint64_t)(*p - '0');
    }
    if (digits) {
        *seed = neg ? (uint64_t)0 - v : v;
        return 0;
    }
    *seed = salt2("seed:", (const char *)b, (size_t)(e - b));
    return 0;
}

/******************************************************************************/
/* Random numbers, Python arithmetic                                          */
/******************************************************************************/

/** worldgen.Rng (splitmix64). */
struct Rng {
    uint64_t s;
};

static uint64_t rng_next(struct Rng *r)
{
    r->s += WG_GOLDEN;
    return mix64(r->s);
}

static double rng_random(struct Rng *r)
{
    return (double)(int64_t)(rng_next(r) >> 11) / 9007199254740992.0;
}

static int64_t rng_randint(struct Rng *r, int64_t a, int64_t b)
{
    return a + (int64_t)(rng_next(r) % (uint64_t)(b - a + 1));
}

static int rng_chance(struct Rng *r, double p)
{
    return rng_random(r) < p;
}

/** Rng.weighted over integer weights: returns the index. */
static int rng_weighted(struct Rng *r, const int *weights, int n)
{
    int total = 0, i;
    double x;
    for (i = 0; i < n; i++)
        total += weights[i];
    x = rng_random(r) * (double)total;
    for (i = 0; i < n; i++) {
        x -= (double)weights[i];
        if (x < 0)
            return i;
    }
    return n - 1;
}

static void rng_shuffle(struct Rng *r, void *base, int n, size_t size)
{
    unsigned char *p = (unsigned char *)base, tmp[32];
    int i, j;
    for (i = n - 1; i > 0; i--) {
        j = (int)rng_randint(r, 0, i);
        if (j != i) {
            memcpy(tmp, p + (size_t)i * size, size);
            memcpy(p + (size_t)i * size, p + (size_t)j * size, size);
            memcpy(p + (size_t)j * size, tmp, size);
        }
    }
}

/** Python's a // b for b > 0 (also a >> 4 for b = 16). */
static int64_t fdiv(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if (a % b != 0 && a < 0)
        q--;
    return q;
}

/** Python's round(x) for a float: nearest integer, ties to even. */
static int64_t py_round(double v)
{
    double f = floor(v), diff = v - f;
    int64_t i = (int64_t)f;
    if (diff > 0.5 || (diff == 0.5 && (i & 1) != 0))
        i++;
    return i;
}

static int64_t abs64(int64_t v)
{
    return v < 0 ? -v : v;
}

static int64_t max64(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

static int64_t min64(int64_t a, int64_t b)
{
    return a < b ? a : b;
}

/* -- math.hypot of integers: correctly rounded sqrt(a*a + b*b), as CPython's hypot is -- */

struct U128 {
    uint64_t hi, lo;
};

static struct U128 mul_64x64(uint64_t a, uint64_t b)
{
    uint64_t a0 = a & 0xFFFFFFFFu, a1 = a >> 32, b0 = b & 0xFFFFFFFFu, b1 = b >> 32;
    uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    uint64_t mid = (p00 >> 32) + (p01 & 0xFFFFFFFFu) + (p10 & 0xFFFFFFFFu);
    struct U128 r;
    r.lo = (mid << 32) | (p00 & 0xFFFFFFFFu);
    r.hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    return r;
}

static struct U128 add_128(struct U128 a, struct U128 b)
{
    struct U128 r;
    r.lo = a.lo + b.lo;
    r.hi = a.hi + b.hi + (r.lo < a.lo);
    return r;
}

static struct U128 shl_128(struct U128 a, int k)
{
    struct U128 r;
    if (k == 0)
        return a;
    if (k >= 64) {
        r.hi = a.lo << (k - 64);
        r.lo = 0;
    } else {
        r.hi = (a.hi << k) | (a.lo >> (64 - k));
        r.lo = a.lo << k;
    }
    return r;
}

static int cmp_128(struct U128 a, struct U128 b)
{
    if (a.hi != b.hi)
        return a.hi < b.hi ? -1 : 1;
    if (a.lo != b.lo)
        return a.lo < b.lo ? -1 : 1;
    return 0;
}

static uint64_t dbl_bits(double v)
{
    uint64_t u;
    memcpy(&u, &v, sizeof u);
    return u;
}

static double bits_dbl(uint64_t u)
{
    double v;
    memcpy(&v, &u, sizeof v);
    return v;
}

/** Compares n with ((lo + hi) / 2)^2 for neighbouring positive normal doubles lo < hi. */
static int cmp_mid_square(struct U128 n, double lo, double hi)
{
    uint64_t blo = dbl_bits(lo), bhi = dbl_bits(hi);
    int elo = (int)((blo >> 52) & 0x7FF) - 1075, ehi = (int)((bhi >> 52) & 0x7FF) - 1075;
    uint64_t mlo = (blo & 0xFFFFFFFFFFFFFULL) | (1ULL << 52), mhi = (bhi & 0xFFFFFFFFFFFFFULL) | (1ULL << 52);
    int e = elo < ehi ? elo : ehi, k;
    uint64_t m = (mlo << (elo - e)) + (mhi << (ehi - e)); /* lo + hi = m * 2^e, the midpoint m * 2^(e-1) */
    struct U128 msq = mul_64x64(m, m);
    k = 2 - 2 * e; /* compare n * 2^k with m^2 */
    if (k >= 0)
        return k > 126 ? 1 : cmp_128(shl_128(n, k), msq);
    return -k > 126 ? -1 : cmp_128(n, shl_128(msq, -k));
}

static double hypot_int(int64_t a, int64_t b)
{
    uint64_t ua = (uint64_t)abs64(a), ub = (uint64_t)abs64(b), bits;
    struct U128 n = add_128(mul_64x64(ua, ua), mul_64x64(ub, ub));
    double d;
    int i;
    if (n.hi == 0 && n.lo <= (1ULL << 53))
        return sqrt((double)(int64_t)n.lo); /* exact square, correctly rounded root */
    d = sqrt((double)n.hi * 18446744073709551616.0 + (double)(int64_t)(n.lo >> 1) * 2.0);
    for (i = 0; i < 16; i++) {
        bits = dbl_bits(d);
        if (cmp_mid_square(n, d, bits_dbl(bits + 1)) > 0)
            d = bits_dbl(bits + 1);
        else if (cmp_mid_square(n, bits_dbl(bits - 1), d) < 0)
            d = bits_dbl(bits - 1);
        else
            break;
    }
    return d;
}

/** Python's float(n) for an int 0 <= n < 2^128: correctly rounded, ties to even. Below 2^63 it is the
 *  int64 conversion (one rounding, to nearest); above, it rounds in integer arithmetic. */
static double u128_to_double(struct U128 n)
{
    uint64_t top = n.hi, m;
    int bits = 128, shift, c;
    struct U128 rest, half;
    if (n.hi == 0 && (n.lo >> 63) == 0)
        return (double)(int64_t)n.lo;
    if (top == 0) {
        top = n.lo;
        bits = 64;
    }
    while ((top >> 63) == 0) {
        top <<= 1;
        bits--;
    }
    shift = bits - 53; /* >= 11: keep the top 53 bits */
    if (shift >= 64)
        m = n.hi >> (shift - 64);
    else
        m = (n.hi << (64 - shift)) | (n.lo >> shift);
    /* the bits shifted out, against half of the last kept bit */
    if (shift >= 64) {
        rest.hi = n.hi & ((1ULL << (shift - 64)) - 1);
        rest.lo = n.lo;
    } else {
        rest.hi = 0;
        rest.lo = n.lo & ((1ULL << shift) - 1);
    }
    half.hi = 0;
    half.lo = 1;
    half = shl_128(half, shift - 1);
    c = cmp_128(rest, half);
    if (c > 0 || (c == 0 && (m & 1) != 0))
        m++;
    if ((m >> 53) != 0) {
        m >>= 1;
        shift++;
    }
    return bits_dbl(((uint64_t)(shift + 52 + 1023) << 52) | (m & 0xFFFFFFFFFFFFFULL));
}

/******************************************************************************/
/* Noise                                                                      */
/******************************************************************************/

static unsigned lattice(uint64_t h)
{
    return (unsigned)(((h ^ (h >> 32)) * WG_P3) >> 60);
}

/** math.floor(v) as a double and as an integer. Python's floor returns an int, so the double is never -0.0.
 *  For |v| < 2^50 (every noise input) it is done in SSE2 arithmetic, without libm or x87 conversions:
 *  adding 1.5 * 2^52 rounds to an integer (round to nearest, as all of this code needs), whose low
 *  mantissa bits are then that integer + 2^51. */
static double floor_int(double v, int64_t *iv)
{
    const double magic = 6755399441055744.0; /* 0x1.8p52 */
    double t;
#ifndef WG_NO_FAST_FLOOR
    /* RESEARCH #7: |v| < 2^30 (every noise input of a world inside the int32 chunk range): truncate to an int32
     * (cvttsd2si: exact), back to a double (exact), and step down when that is above v. The same t and *iv as the
     * path below for these v: both are the floor, and neither can give -0.0 (an int32 converts to +0.0). No 64-bit
     * integer work, which is what costs on a 32-bit build. */
    if (v > -1073741824.0 && v < 1073741824.0) {
        int32_t i = (int32_t)v;
        t = (double)i;
        if (t > v) {
            t -= 1.0;
            i--;
        }
        *iv = i;
        return t;
    }
#endif
    if (!(fabs(v) < 1125899906842624.0)) { /* 2^50 */
        t = floor(v);
        *iv = (int64_t)t;
        return t + 0.0;
    }
    t = (v + magic) - magic;
    if (t > v)
        t -= 1.0;
    *iv = (int64_t)(dbl_bits(t + magic) & 0xFFFFFFFFFFFFFULL) - (1LL << 51);
    return t;
}

struct LatticeCell {
    double x, y;
    double gx[4], gy[4];
};

static inline void lattice_cell(struct LatticeCell *cell, uint64_t seed, double x, double y)
{
    int64_t xi, yi;
    cell->x = floor_int(x, &xi);
    cell->y = floor_int(y, &yi);
    uint64_t ax = (uint64_t)xi * WG_P1, bx = ax + WG_P1;
    uint64_t ay = (uint64_t)yi * WG_P2, by = ay + WG_P2;
    unsigned h[4] = {lattice(seed ^ ax ^ ay), lattice(seed ^ bx ^ ay),
                     lattice(seed ^ ax ^ by), lattice(seed ^ bx ^ by)};
    for (int i = 0; i < 4; ++i) {
        cell->gx[i] = grad_x[h[i]];
        cell->gy[i] = grad_y[h[i]];
    }
}

static inline double lattice_value(const struct LatticeCell *cell, double x, double y)
{
    double fx = x - cell->x, fy = y - cell->y;
    double u = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0);
    double v = fy * fy * fy * (fy * (fy * 6.0 - 15.0) + 10.0);
    double fx1 = fx - 1.0, fy1 = fy - 1.0;
    double n00 = cell->gx[0] * fx + cell->gy[0] * fy;
    double n10 = cell->gx[1] * fx1 + cell->gy[1] * fy;
    double n01 = cell->gx[2] * fx + cell->gy[2] * fy1;
    double n11 = cell->gx[3] * fx1 + cell->gy[3] * fy1;
    double a = n00 + u * (n10 - n00);
    double b = n01 + u * (n11 - n01);
    return (a + v * (b - a)) * 1.4142;
}

/** worldgen.perlin */
static double perlin(uint64_t seed, double x, double y)
{
    struct LatticeCell cell;
    lattice_cell(&cell, seed, x, y);
    return lattice_value(&cell, x, y);
}

/** worldgen.fbm */
static double fbm(uint64_t seed, double x, double y, int octaves)
{
    double total = 0.0, amp = 1.0, norm = 0.0, f = 1.0;
    int o;
    for (o = 0; o < octaves; o++) {
        total += amp * perlin(seed + (uint64_t)o * WG_OCTAVE, x * f, y * f);
        norm += amp;
        amp *= 0.5;
        f *= 2.0;
    }
    return total / norm;
}

/* A terrain octave doubles both coordinates. Its unit cells nest inside
 * the preceding octave's cells, also west and north of the origin. As long
 * as a sample stays in the finest cell, all four gradients of every octave
 * still apply. Interpolate at the actual sample in the original order. */
struct NoiseLayers {
    uint64_t seed;
    int octaves;
    struct LatticeCell cells[4];
};

// Version 8 uses the same warp seeds at two scales. Keep both cells.
enum { RockWarpX = N_COUNT + V7_COUNT, RockWarpY, NoiseSlots };
static struct NoiseLayers *noise_slot(const struct WgWorld *w, int index);

static void set_layers(struct NoiseLayers *layers, uint64_t seed, double x, double y, int octaves)
{
    layers->seed = seed;
    layers->octaves = octaves;
    for (int o = 0; o < octaves; ++o) {
        lattice_cell(&layers->cells[o], seed + (uint64_t)o * WG_OCTAVE, x, y);
        x *= 2.0;
        y *= 2.0;
    }
}

static inline double terrain_fbm(const struct WgWorld *w, int index, double x, double y, int octaves)
{
    const uint64_t seed = index < N_COUNT ? w->s_noise[index] :
        (index < RockWarpX ? w->s7[index - N_COUNT] : w->s_noise[index == RockWarpX ? N_WX : N_WY]);
    if (!w->gmemo || octaves < 1 || octaves > 4)
        return fbm(seed, x, y, octaves);
    struct NoiseLayers *layers = noise_slot(w, index);
    const struct LatticeCell *last = &layers->cells[octaves - 1];
    const double scale = (double)(1 << (octaves - 1));
    const double px = x * scale, py = y * scale;
    if (layers->seed != seed || layers->octaves != octaves ||
        px < last->x || py < last->y || px >= last->x + 1.0 || py >= last->y + 1.0)
        set_layers(layers, seed, x, y, octaves);

    double total = 0.0, amp = 1.0, norm = 0.0;
    for (int o = 0; o < octaves; ++o) {
        total += amp * lattice_value(&layers->cells[o], x, y);
        norm += amp;
        amp *= 0.5;
        x *= 2.0;
        y *= 2.0;
    }
    return total / norm;
}

static inline double fbm7(const struct WgWorld *w, int field, double x, double y, int octaves)
{
    return terrain_fbm(w, N_COUNT + field, x, y, octaves);
}

/** worldgen.World.climate: (heat, moisture, hardness, weirdness) at world slab (xi, yi). */
static void climate(const struct WgWorld *w, int64_t xi, int64_t yi, double *clim)
{
    const uint64_t *s = w->s_noise;
    double x = (double)xi, y = (double)yi, bx, by, heat, moist, hard, weird, d, f;
    int64_t dx = xi - START_X, dy = yi - START_Y;
    struct U128 dd = add_128(mul_64x64((uint64_t)abs64(dx), (uint64_t)abs64(dx)),
                             mul_64x64((uint64_t)abs64(dy), (uint64_t)abs64(dy)));
    d = sqrt(u128_to_double(dd)); /* math.sqrt(float(dx * dx + dy * dy)) */
    f = (d - 48.0) / 144.0;
    if (f < 0.0)
        f = 0.0;
    if (f > 1.0)
        f = 1.0;
    if (f == 0.0) {
        /* Python gets +-0.0 from noise * 0.0: the same biome and terrain as +0.0 (only compared, squared,
         * or added to non-zero values) */
        clim[0] = clim[1] = clim[2] = clim[3] = 0.0;
        return;
    }
    bx = x + 24.0 * fbm(s[N_BWX], x / 80.0, y / 80.0, 2);
    by = y + 24.0 * fbm(s[N_BWY], x / 80.0, y / 80.0, 2);
    heat = fbm(s[N_HEAT], bx / 420.0, by / 420.0, 2);
    moist = fbm(s[N_MOIST], bx / 380.0, by / 380.0, 2);
    hard = fbm(s[N_HARDC], bx / 340.0, by / 340.0, 2);
    weird = fbm(s[N_WEIRD], bx / 300.0, by / 300.0, 2);
    clim[0] = heat * f;
    clim[1] = moist * f;
    clim[2] = hard * f;
    clim[3] = weird * f;
}

/** worldgen.biome_of: the biome whose climate point is nearest (the first one on a tie). */
static int biome_of(const double *clim)
{
    int best = 0, i;
    double best_d = 0.0;
    for (i = 0; i < WG_V6_BIOMES; i++) {
        const double *p = biome_point[i];
        double t0 = clim[0] - p[0], t1 = clim[1] - p[1], t2 = clim[2] - p[2], t3 = clim[3] - p[3];
        double d = t0 * t0 + t1 * t1 + t2 * t2 + t3 * t3; /* ((a + b) + c) + d, as in Python */
        if (i == 0 || d < best_d) {
            best = i;
            best_d = d;
        }
    }
    return best;
}

static int biome_at(const struct WgWorld *w, int64_t x, int64_t y)
{
    double clim[4];
    climate(w, x, y, clim);
    return biome_of(clim);
}

/** worldgen._climate_part: the positive part of a climate value, at most 0.4. */
static double climate_part(double v)
{
    if (v <= 0.0)
        return 0.0;
    return v < 0.4 ? v : 0.4;
}

/** Python's max(a, b) of floats (b only when it is greater). */
static double py_max(double a, double b)
{
    return b > a ? b : a;
}

static double clamp_hard(double hard)
{
    if (hard > 0.4)
        hard = 0.4;
    if (hard < -0.4)
        hard = -0.4;
    return hard;
}

/** worldgen.World._shape: stage 1, the warped position and whether the slab is impenetrable rock. */
static int shape_rock(const struct WgWorld *w, int64_t xi, int64_t yi, double hard, double *pwx, double *pwy)
{
    const uint64_t *s = w->s_noise;
    double x = (double)xi, y = (double)yi, wx, wy, rock_limit, rock;
    wx = x + 7.0 * fbm(s[N_WX], x / 48.0, y / 48.0, 2);
    wy = y + 7.0 * fbm(s[N_WY], x / 48.0, y / 48.0, 2);
    rock_limit = 0.17 - 0.12 * perlin(s[N_HARD], x / 300.0, y / 300.0) - 0.30 * hard;
    rock = fbm(s[N_ROCK], wx / 34.0, wy / 34.0, 3);
    *pwx = wx;
    *pwy = wy;
    return rock > rock_limit;
}

/** climate(...)[2] alone: the hardness, computed the same way. */
static double climate_hard(const struct WgWorld *w, int64_t xi, int64_t yi)
{
    const uint64_t *s = w->s_noise;
    double x = (double)xi, y = (double)yi, bx, by, d, f;
    int64_t dx = xi - START_X, dy = yi - START_Y;
    struct U128 dd = add_128(mul_64x64((uint64_t)abs64(dx), (uint64_t)abs64(dx)),
                             mul_64x64((uint64_t)abs64(dy), (uint64_t)abs64(dy)));
    d = sqrt(u128_to_double(dd));
    f = (d - 48.0) / 144.0;
    if (f < 0.0)
        f = 0.0;
    if (f > 1.0)
        f = 1.0;
    if (f == 0.0)
        return 0.0;
    bx = x + 24.0 * fbm(s[N_BWX], x / 80.0, y / 80.0, 2);
    by = y + 24.0 * fbm(s[N_BWY], x / 80.0, y / 80.0, 2);
    return fbm(s[N_HARDC], bx / 340.0, by / 340.0, 2) * f;
}

/** worldgen.World.is_rock: impenetrable rock in the terrain (before features and structures)? */
static int is_rock(const struct WgWorld *w, int64_t x, int64_t y)
{
    double wx, wy;
    return shape_rock(w, x, y, clamp_hard(climate_hard(w, x, y)), &wx, &wy);
}

/** worldgen.World.terrain_base(x, y, clim): stages 1 and 2, without gold and structures. */
static uint8_t terrain_base(const struct WgWorld *w, int64_t xi, int64_t yi, const double *clim)
{
    const uint64_t *s = w->s_noise;
    double x = (double)xi, y = (double)yi;
    double heat = clim[0], moist = clim[1], hard = clamp_hard(clim[2]), hot, cold, wet, dry;
    double wx, wy, cave_limit, lava_limit, lava, water_limit, water;
    int cave;
    hot = climate_part(heat);
    cold = climate_part(-heat);
    wet = climate_part(moist);
    dry = climate_part(-moist);
    /* stage 1: terrain shape */
    if (shape_rock(w, xi, yi, hard, &wx, &wy))
        return WgS_Rock;
    /* stage 2: caves and liquids */
    cave_limit = 0.40 - 0.08 * perlin(s[N_CAVEM], x / 200.0, y / 200.0) - 0.25 * wet + 0.20 * cold;
    cave = fbm(s[N_CAVE], wx / 15.0, wy / 15.0, 2) > cave_limit;
    if (!cave && fabs(perlin(s[N_TUN], wx / 38.0, wy / 38.0)) < 0.025 &&
        perlin(s[N_TUNM], x / 110.0, y / 110.0) > 0.4)
        cave = 1;
    lava_limit = 0.40 - 0.35 * hot + 0.80 * cold + 0.50 * wet;
    if (lava_limit < 0.34)
        lava_limit = 0.34;
    lava = fbm(s[N_LAVA], x / 64.0, y / 64.0, 2);
    if (lava > lava_limit || (cave && lava > py_max(lava_limit - 0.2, 0.24)))
        return WgS_Lava;
    if (fabs(perlin(s[N_LRIV], wx / 110.0, wy / 110.0)) < 0.03 + 0.025 * hot &&
        perlin(s[N_LRIVM], x / 220.0, y / 220.0) > 0.3 - 0.6 * hot + 1.0 * cold + 0.8 * wet)
        return WgS_Lava;
    water_limit = 0.38 - 0.30 * wet - 0.12 * cold + 0.80 * hot + 0.40 * dry;
    if (water_limit < 0.31)
        water_limit = 0.31;
    water = fbm(s[N_WATER], x / 72.0, y / 72.0, 2);
    if (water > water_limit || (cave && water > py_max(water_limit - 0.23, 0.2)))
        return WgS_Water;
    if (fabs(perlin(s[N_WRIV], wx / 100.0, wy / 100.0)) < 0.02 + 0.03 * wet &&
        perlin(s[N_WRIVM], x / 200.0, y / 200.0) > 0.55 - 0.9 * wet + 1.0 * hot + 0.6 * dry)
        return WgS_Water;
    if (cave)
        return WgS_Path;
    return WgS_Earth;
}

/******************************************************************************/
/* Generator version 7 (C only while it is tuned; worldgen.py follows)        */
/******************************************************************************/
/* Only +, -, *, /, sqrt and floor on doubles (no libm curves), so a Python port can match it bit for bit. */

static double smooth7(double a, double b, double v)
{
    double t = (v - a) / (b - a);
    if (t < 0.0)
        t = 0.0;
    if (t > 1.0)
        t = 1.0;
    return t * t * (3.0 - 2.0 * t);
}

static double unit7(uint64_t h)
{
    return (double)(h >> 11) * (1.0 / 9007199254740992.0);
}

/** The climate of a slab in version 7: the normal biomes' climate (several sizes, shifted by the distance from the
 *  start), and the province or cell biome it is in, if any. */
struct Clim7 {
    double heat, moist, hard, weird; /* the normal biomes' climate, in version 6's ranges */
    double rheat;                    /* the region's heat: lava or water for the provinces and great rivers */
    double d;                        /* distance from the start */
    double wx, wy;                   /* the biome-warped position */
    int base, second;                /* the nearest normal biome, and the next */
    double margin;                   /* how far inside base: score(second) - score(base) */
    int special;                     /* -1, or WgB_LavaOcean .. WgB_DeadMans */
    double strength;                 /* how deep inside the province: 0 at its edge, 1 well inside */
    double divide;                   /* oceans and rivers: near 0 where lava meets water (a strip of land there) */
};

/* each normal biome's distance band: 0 near the start, 1 in the middle distance, 2 far out (idea 6) */
static const int band7[WgB_COUNT] = {0, 0, 2, 1, 1, 0, 2, 2, [WgB_DarkForest] = 1};
#define V7_BAND_PULL 0.030

/** Dead Man's Land: 2% of the 3,200-slab cells hold one, 1,000-2,500 slabs across; a world whose start is in one
 *  (1 seed in 100) has one round it. */
#define V7_DML_CELL 3200
static int dml_inside7(const struct WgWorld *w, int64_t xi, int64_t yi)
{
    const double x = (double)xi, y = (double)yi;
    const double edge = 1.0 + 0.16 * fbm7(w, V7_DMLW, x / 260.0, y / 260.0, 2);
    int64_t gx = fdiv(xi, V7_DML_CELL), gy = fdiv(yi, V7_DML_CELL), cx, cy;
    if (w->dml_start) {
        const double dx = x - w->dml_cx, dy = y - w->dml_cy;
        if (dx * dx + dy * dy < (w->dml_r * edge) * (w->dml_r * edge))
            return 1;
    }
    for (cy = gy - 1; cy <= gy + 1; cy++)
        for (cx = gx - 1; cx <= gx + 1; cx++) {
            uint64_t h = hash3(w->s7[V7_DMLCELL], (uint64_t)cx, (uint64_t)cy);
            double r, mx, my, dx, dy;
            if (unit7(h) >= 0.02*w->factor[WoBiome+WgB_DeadMans])
                continue;
            h = mix64(h + WG_GOLDEN);
            r = 500.0 + unit7(h) * 750.0;
            h = mix64(h + WG_GOLDEN);
            mx = (double)(cx * V7_DML_CELL) + 800.0 + unit7(h) * 1600.0;
            h = mix64(h + WG_GOLDEN);
            my = (double)(cy * V7_DML_CELL) + 800.0 + unit7(h) * 1600.0;
            dx = x - mx;
            dy = y - my;
            if (dx * dx + dy * dy < (r * edge) * (r * edge))
                return 1;
        }
    return 0;
}

static void climate7_warp(const struct WgWorld *w, int64_t xi, int64_t yi, struct Clim7 *c)
{
    const double x = (double)xi, y = (double)yi;
    const double ddx = (double)(xi - START_X), ddy = (double)(yi - START_Y);
    double bx, by;
    c->d = sqrt(ddx * ddx + ddy * ddy);
    /* a broad warp and version 6's fine one: tongues and bands instead of round blobs (idea 10) */
    bx = x + 110.0 * fbm7(w, V7_BWX, x / 460.0, y / 460.0, 2) + 24.0 * terrain_fbm(w, N_BWX, x / 80.0, y / 80.0, 2);
    by = y + 110.0 * fbm7(w, V7_BWY, x / 460.0, y / 460.0, 2) + 24.0 * terrain_fbm(w, N_BWY, x / 80.0, y / 80.0, 2);
    bx /= w->factor[WoSize];
    by /= w->factor[WoSize];
    c->wx = bx;
    c->wy = by;
    /* several sizes (idea 1): regions of 2,000 slabs, the biomes with more detail, small pockets */
    c->rheat = fbm7(w, V7_RHEAT, bx / 2200.0 + 0.41, by / 2200.0 + 0.73, 2);
}

static void climate7_land(const struct WgWorld *w, struct Clim7 *c)
{
    const double bx = c->wx, by = c->wy, rh = c->rheat;
    double rm, rd, fine, f, near, far, best = 1e30, next = 1e30;
    int i;
    rm = fbm7(w, V7_RMOIST, bx / 2000.0 + 0.67, by / 2000.0 + 0.19, 2);
    rd = fbm7(w, V7_RHARD, bx / 1800.0 + 0.23, by / 1800.0 + 0.47, 2);
    fine = fbm7(w, V7_FINE, bx / 140.0, by / 140.0, 2);
    c->heat = 0.70 * fbm7(w, V7_HEAT, bx / 420.0, by / 420.0, 4) + 0.55 * rh + 0.10 * fine;
    c->moist = 0.70 * fbm7(w, V7_MOIST, bx / 380.0, by / 380.0, 4) + 0.55 * rm - 0.10 * fine;
    c->hard = 0.70 * fbm7(w, V7_HARD, bx / 340.0, by / 340.0, 4) + 0.45 * rd + 0.08 * fine;
    c->weird = fbm7(w, V7_WEIRD, bx / 300.0, by / 300.0, 3) + 0.12 * fine;
    /* the start's home is earthen: the full climate from 160 slabs out */
    f = smooth7(40.0, 160.0, c->d);
    c->heat *= f;
    c->moist *= f;
    c->hard *= f;
    c->weird *= f;
    /* the nearest normal biome, pulled toward the ones of this distance (idea 6) */
    near = 1.0 - smooth7(150.0, 500.0, c->d);
    far = smooth7(650.0, 1100.0, c->d);
    c->base = 0;
    c->second = 1;
    /* Compete in the same warped, multi-scale climate as other land biomes.
     * Skip the province ids between the original land set and the forest. */
    for (i = 0; i < WgB_COUNT; i++) {
        if (i >= WG_V6_BIOMES && (w->version < WG_FOREST_VERSION || i != WgB_DarkForest))
            continue;
        const double *p = biome_point[i];
        double t0 = c->heat - p[0], t1 = c->moist - p[1], t2 = c->hard - p[2], t3 = c->weird - p[3];
        double sc = t0 * t0 + t1 * t1 + t2 * t2 + t3 * t3;
        double pull = band7[i] == 0 ? near : (band7[i] == 2 ? far : 1.0 - near - far);
        sc -= V7_BAND_PULL * pull * f;
        if (w->factor[WoBiome+i] == 0.0) continue;
        sc /= w->factor[WoBiome+i];
        if (sc < best) {
            next = best;
            c->second = c->base;
            best = sc;
            c->base = i;
        } else if (sc < next) {
            next = sc;
            c->second = i;
        }
    }
    c->margin = next - best;
}

/* Oceans, rivers and Dead Man's Land do not depend on which ordinary
   biome wins. Site clearance needs only these provinces. */
static void climate7_provinces(const struct WgWorld *w, int64_t xi, int64_t yi, struct Clim7 *c)
{
    const double bx = c->wx, by = c->wy, rh = c->rheat;
    double ocean, river;
    c->special = -1;
    c->divide = 1.0;
    c->strength = 0.0;
    const int home=wg_value(&w->options,WoHome);
    const int only=(home && c->d<80) ? home : wg_value(&w->options,WoSingle);
    if (only) {
        const int chosen=only-1;
        if (chosen<WG_V6_BIOMES || chosen==WgB_DarkForest) {
            c->base=c->second=chosen;
            c->margin=1;
        } else {
            c->special=chosen;
            c->strength=1;
        }
        return;
    }
    if (dml_inside7(w, xi, yi)) {
        c->special = WgB_DeadMans;
        c->strength = 1.0;
        return;
    }
    /* (off the noise grid: perlin is 0 at whole numbers, which would keep the provinces away from the start) */
    ocean = fbm7(w, V7_OCEAN, bx / 2600.0 + 0.37, by / 2600.0 + 0.61, 2);
    river = fbm7(w, V7_RIVERP, bx / 2300.0 + 0.53, by / 2300.0 + 0.29, 2);
    if (ocean > 0.30 || river > 0.31 || w->factor[WoOcean]!=1 ||
        w->factor[WoBiome+WgB_LavaOcean]!=1 || w->factor[WoBiome+WgB_FloodedOcean]!=1 ||
        w->factor[WoBiome+WgB_LavaRivers]!=1 || w->factor[WoBiome+WgB_FloodedRivers]!=1) {
        /* lava or water: a broad noise of its own, so a province is mostly one or the other; where they meet, a
           strip of land divides them */
        const double lt = fbm7(w, V7_LIQTYPE, bx / 5200.0 + 0.13, by / 5200.0 + 0.91, 2) + 0.4 * rh - 0.05;
        const int lava = lt > 0.0;
        c->divide = lt < 0.0 ? -lt : lt;
        const double of=w->factor[WoOcean]*w->factor[WoBiome+(lava ? WgB_LavaOcean : WgB_FloodedOcean)];
        const double rf=w->factor[WoBiome+(lava ? WgB_LavaRivers : WgB_FloodedRivers)];
        ocean=of>0 ? ocean+0.08*(of-1) : -1;
        river=rf>0 ? river+0.08*(rf-1) : -1;
        if (ocean > 0.30) {
            c->special = lava ? WgB_LavaOcean : WgB_FloodedOcean;
            c->strength = smooth7(0.30, 0.40, ocean);
        } else if (river > 0.31) {
            c->special = lava ? WgB_LavaRivers : WgB_FloodedRivers;
            c->strength = smooth7(0.31, 0.38, river);
        }
    }
}

static void climate7(const struct WgWorld *w, int64_t xi, int64_t yi, struct Clim7 *c)
{
    climate7_warp(w, xi, yi, c);
    climate7_land(w, c);
    climate7_provinces(w, xi, yi, c);
}

/* each normal biome's ground (idea 2) */
struct Profile7 {
    double rock_add;   /* to the rock limit: negative is more rock */
    double cave_add;   /* to the cave limit: negative is more cave */
    double cave_scale; /* the caves' size */
    double tun_thr;    /* tunnels: how wide a band of the tunnel noise */
    double tun_mask;   /* tunnels: how much of the land has them (higher is less) */
    double lava;       /* 1: the biome's own lava lakes and rivers (version 6's) */
    double water;      /* 1: the biome's own lakes and rivers */
    double ribs;       /* 1: thin ribs of rock */
    double grid;       /* 1: straight corridors and square caves */
    double crust;      /* 1: a crust of rock round the lava */
};
static const struct Profile7 profiles7[WgB_COUNT] = {
    /* earthen   */ {0.00, 0.00, 1.0, 0.025, 0.40, 0, 0, 0, 0, 0},
    /* rocky     */ {-0.16, 0.08, 0.8, 0.060, 0.05, 0, 0, 0, 0, 0},
    /* volcanic  */ {-0.03, 0.02, 1.0, 0.025, 0.40, 1, 0, 0, 0, 1},
    /* flooded   */ {0.06, -0.02, 1.2, 0.025, 0.40, 0, 1, 0, 0, 0},
    /* frozen    */ {0.02, 0.10, 2.6, 0.012, 0.60, 0, 1, 0, 0, 0},
    /* sandstone */ {0.20, -0.06, 1.8, 0.040, 0.20, 0, 0, 0, 0, 0},
    /* crystal   */ {0.04, 0.04, 0.7, 0.020, 0.40, 0, 0, 1, 0, 0},
    /* ruins     */ {0.04, 0.10, 1.0, 0.000, 1.00, 0, 0, 0, 1, 0},
    [WgB_DarkForest] = {0.10, -0.52, 1.7, 0.040, 0.15, 0, 1, 0, 0, 0},
};

/** Ruins: corridors along a 13-slab grid (some of each segment) and square caves in some of its cells. */
static int ruins_open7(const struct WgWorld *w, int64_t xi, int64_t yi)
{
    const int64_t g = 13, gx = fdiv(xi, g), gy = fdiv(yi, g), lx = xi - gx * g, ly = yi - gy * g;
    uint64_t h = hash3(w->s7[V7_RUINS], (uint64_t)gx, (uint64_t)gy);
    if (lx <= 1 && unit7(mix64(h ^ 1)) < 0.55)
        return 1; /* a corridor north-south */
    if (ly <= 1 && unit7(mix64(h ^ 2)) < 0.55)
        return 1; /* east-west */
    if (unit7(h) < 0.20) {
        const int64_t x1 = 3 + (int64_t)(unit7(mix64(h ^ 3)) * 3.0), y1 = 3 + (int64_t)(unit7(mix64(h ^ 4)) * 3.0);
        const int64_t x2 = 8 + (int64_t)(unit7(mix64(h ^ 5)) * 3.0), y2 = 8 + (int64_t)(unit7(mix64(h ^ 6)) * 3.0);
        return lx >= x1 && lx <= x2 && ly >= y1 && ly <= y2;
    }
    return 0;
}

/** A giant cavern (idea 7): 12% of the 1,500-slab cells hold an open hall 100-260 slabs across, with pillars. */
static int cavern7(const struct WgWorld *w, int64_t xi, int64_t yi, int *pillar)
{
    const int64_t cell = 1500;
    int64_t gx = fdiv(xi, cell), gy = fdiv(yi, cell), cx, cy;
    for (cy = gy - 1; cy <= gy + 1; cy++)
        for (cx = gx - 1; cx <= gx + 1; cx++) {
            uint64_t h = hash3(w->s7[V7_CAVERN], (uint64_t)cx, (uint64_t)cy);
            double rx, ry, mx, my, dx, dy, e;
            if (unit7(h) >= 0.12)
                continue;
            h = mix64(h + WG_GOLDEN);
            rx = 50.0 + unit7(h) * 80.0;
            h = mix64(h + WG_GOLDEN);
            ry = 40.0 + unit7(h) * 60.0;
            h = mix64(h + WG_GOLDEN);
            mx = (double)(cx * cell) + 200.0 + unit7(h) * 1100.0;
            h = mix64(h + WG_GOLDEN);
            my = (double)(cy * cell) + 200.0 + unit7(h) * 1100.0;
            dx = ((double)xi - mx) / rx;
            dy = ((double)yi - my) / ry;
            e = dx * dx + dy * dy;
            if (e < 1.0 + 0.35 * fbm7(w, V7_CAVERN, (double)xi / 24.0, (double)yi / 24.0, 2)) {
                *pillar = fbm7(w, V7_PILLAR, (double)xi / 5.0, (double)yi / 5.0, 2) > 0.42;
                return 1;
            }
        }
    return 0;
}

#define V8_ROCK_LIMIT 0.30 /* version 8: the rock threshold (version 7: 0.17 on a smaller, rougher noise) */

/** The ground of land (normal biomes, islands, the land between rivers): each biome's shape, blended at borders;
 *  dry: no lakes or rivers of its own. */
static uint8_t land7(const struct WgWorld *w, int64_t xi, int64_t yi, const struct Clim7 *c, int dry)
{
    const uint64_t *s = w->s_noise, *s7 = w->s7;
    const double x = (double)xi, y = (double)yi;
    const struct Profile7 *pa = &profiles7[c->base], *pb = &profiles7[c->second];
    double wt = 0.5 + 0.5 * (c->margin / 0.006 > 1.0 ? 1.0 : c->margin / 0.006);
    const double dither = 0.5 + 0.5 * perlin(s7[V7_DITHER], x / 7.0, y / 7.0);
    struct Profile7 p;
    double hard = clamp_hard(c->hard), hot = climate_part(c->heat), cold = climate_part(-c->heat);
    double wet = climate_part(c->moist), dry_c = climate_part(-c->moist);
    double wx, wy, open, cave_limit, cs, lava_limit, lava, water_limit, water;
    int cave;
    p.rock_add = wt * pa->rock_add + (1.0 - wt) * pb->rock_add + 0.12*(1-w->factor[WoRock]);
    p.cave_add = wt * pa->cave_add + (1.0 - wt) * pb->cave_add;
    p.cave_scale = wt * pa->cave_scale + (1.0 - wt) * pb->cave_scale;
    p.tun_thr = wt * pa->tun_thr + (1.0 - wt) * pb->tun_thr;
    p.tun_mask = wt * pa->tun_mask + (1.0 - wt) * pb->tun_mask;
    p.lava = wt * pa->lava + (1.0 - wt) * pb->lava;
    p.water = wt * pa->water + (1.0 - wt) * pb->water;
    p.ribs = wt * pa->ribs + (1.0 - wt) * pb->ribs;
    p.grid = wt * pa->grid + (1.0 - wt) * pb->grid;
    p.crust = wt * pa->crust + (1.0 - wt) * pb->crust;
    /* rock (version 6's shape, the biome's amount) */
    wx = x + 7.0 * terrain_fbm(w, N_WX, x / 48.0, y / 48.0, 2);
    wy = y + 7.0 * terrain_fbm(w, N_WY, x / 48.0, y / 48.0, 2);
    if (w->version >= 8) {
        /* version 8 (the user, 2026-11-22: rock "so tightly and noisy"): fewer, bigger masses with smooth outlines
           (a noise three times as large, two octaves, a broad bend of its own), and about half as much */
        const double rwx = x + 16.0 * terrain_fbm(w, RockWarpX, x / 150.0 + 0.31, y / 150.0 + 0.73, 2);
        const double rwy = y + 16.0 * terrain_fbm(w, RockWarpY, x / 150.0 + 0.59, y / 150.0 + 0.17, 2);
        if (terrain_fbm(w, N_ROCK, rwx / 100.0 + 0.47, rwy / 100.0 + 0.83, 2) > V8_ROCK_LIMIT - 0.12 * perlin(s[N_HARD], x / 300.0, y / 300.0) - 0.30 * hard + p.rock_add)
            return WgS_Rock;
    } else if (terrain_fbm(w, N_ROCK, wx / 34.0, wy / 34.0, 3) > 0.17 - 0.12 * perlin(s[N_HARD], x / 300.0, y / 300.0) - 0.30 * hard + p.rock_add)
        return WgS_Rock;
    if (p.ribs > dither && fabs(perlin(s7[V7_RIB], wx / 40.0, wy / 40.0)) < 0.022)
        return WgS_Rock;
    /* ridges along the borders between biomes, with passes (idea 3); not in version 8: they follow the border, which
       wiggles at a few slabs, so they broke into specks of rock (most of version 7's small lumps) */
    if (w->version < 8 && c->d > 140.0 && c->margin < 0.0035 * (0.6 + 0.4 * perlin(s7[V7_RIDGE], x / 60.0, y / 60.0)) &&
            perlin(s7[V7_RIDGEON], x / 520.0, y / 520.0) > -0.15 && perlin(s7[V7_RIDGEP], x / 40.0, y / 40.0) < 0.38)
        return WgS_Rock;
    /* caves: the biome's size and amount, and open or solid stretches (idea 9) */
    open = fbm7(w, V7_OPEN, x / 650.0, y / 650.0, 2);
    open = 0.09 * smooth7(0.22, 0.50, open) - 0.07 * smooth7(0.22, 0.50, -open);
    cave_limit = 0.40 - 0.08 * perlin(s[N_CAVEM], x / 200.0, y / 200.0) - 0.25 * wet + 0.20 * cold + p.cave_add - open + 0.09*(1-w->factor[WoCaves]);
    cs = 15.0 * p.cave_scale;
    cave = terrain_fbm(w, N_CAVE, wx / cs, wy / cs, 2) > cave_limit;
    if (!cave && p.tun_thr > 0.0 && fabs(perlin(s[N_TUN], wx / 38.0, wy / 38.0)) < p.tun_thr &&
            perlin(s[N_TUNM], x / 110.0, y / 110.0) > p.tun_mask)
        cave = 1;
    if (!cave && p.grid > dither && ruins_open7(w, xi, yi))
        cave = 1;
    if (!dry) {
        /* lava: the hot biomes' own, elsewhere a rare ragged lake or a thin river (idea 5) */
        if (p.lava > dither) {
            lava_limit = 0.40 - 0.35 * hot + 0.80 * cold + 0.50 * wet;
            if (lava_limit < 0.34)
                lava_limit = 0.34;
            lava = terrain_fbm(w, N_LAVA, x / 64.0, y / 64.0, 2);
            lava_limit+=0.075*(1-w->factor[WoLava]);
            if (w->factor[WoLava] && (lava > lava_limit || (cave && lava > py_max(lava_limit - 0.2, 0.24))))
                return WgS_Lava;
            if (p.crust > dither && lava > lava_limit - 0.045)
                return WgS_Rock;
            if (w->factor[WoLavaRiver] && fabs(perlin(s[N_LRIV], wx / 110.0, wy / 110.0)) < (0.03 + 0.025 * hot)*w->factor[WoRiverWidth] &&
                    0.12*(w->factor[WoLavaRiver]-1)+perlin(s[N_LRIVM], x / 220.0, y / 220.0) > 0.3 - 0.6 * hot + 1.0 * cold + 0.8 * wet)
                return WgS_Lava;
        } else {
            if (w->factor[WoLava] && 0.09*(w->factor[WoLava]-1)+perlin(s7[V7_LLAKEM], x / 520.0, y / 520.0) > 0.50 && fbm7(w, V7_LLAKE, wx / 36.0, wy / 36.0, 4) > 0.20)
                return WgS_Lava;
            if (w->factor[WoLavaRiver] && fabs(perlin(s7[V7_LRIV], wx / 95.0, wy / 95.0)) < 0.010*w->factor[WoRiverWidth] && 0.12*(w->factor[WoLavaRiver]-1)+perlin(s7[V7_LRIVM], x / 420.0, y / 420.0) > 0.52)
                return WgS_Lava;
        }
        /* water: the wet and cold biomes' own, elsewhere ragged lakes and thin rivers */
        if (p.water > dither) {
            water_limit = 0.38 - 0.30 * wet - 0.12 * cold + 0.80 * hot + 0.40 * dry_c;
            if (water_limit < 0.31)
                water_limit = 0.31;
            water = terrain_fbm(w, N_WATER, x / 72.0, y / 72.0, 2);
            water_limit+=0.075*(1-w->factor[WoWater]);
            if (w->factor[WoWater] && (water > water_limit || (cave && water > py_max(water_limit - 0.23, 0.2))))
                return WgS_Water;
            if (w->factor[WoWaterRiver] && fabs(perlin(s[N_WRIV], wx / 100.0, wy / 100.0)) < (0.02 + 0.03 * wet)*w->factor[WoRiverWidth] &&
                    0.12*(w->factor[WoWaterRiver]-1)+perlin(s[N_WRIVM], x / 200.0, y / 200.0) > 0.55 - 0.9 * wet + 1.0 * hot + 0.6 * dry_c)
                return WgS_Water;
        } else {
            if (w->factor[WoWater] && 0.09*(w->factor[WoWater]-1)+perlin(s7[V7_WLAKEM], x / 480.0, y / 480.0) > 0.40 && fbm7(w, V7_WLAKE, wx / 32.0, wy / 32.0, 4) > 0.18)
                return WgS_Water;
            if (w->factor[WoWaterRiver] && fabs(perlin(s7[V7_WRIV], wx / 100.0, wy / 100.0)) < 0.012*w->factor[WoRiverWidth] && 0.12*(w->factor[WoWaterRiver]-1)+perlin(s7[V7_WRIVM], x / 400.0, y / 400.0) > 0.45)
                return WgS_Water;
        }
    }
    return cave ? WgS_Path : WgS_Earth;
}

/** Version 7's ground before the gold seams. */
static uint8_t ground7_raw(const struct WgWorld *w, int64_t xi, int64_t yi, const struct Clim7 *c)
{
    const uint64_t *s7 = w->s7;
    const double x = (double)xi, y = (double)yi;
    int pillar = 0;
    if (c->special == WgB_DeadMans)
        return WgS_Earth; /* nothing: plain diggable earth */
    /* landmarks across the biomes (idea 7): mountain ranges with passes, great rivers with fords, giant caverns */
    if (c->d > 120.0 && c->special != WgB_LavaOcean && c->special != WgB_FloodedOcean &&
            perlin(s7[V7_MOUNTM], x / 3000.0, y / 3000.0) > -0.1 &&
            fabs(perlin(s7[V7_MOUNT], c->wx / 1300.0, c->wy / 1300.0)) < 0.0065 + 0.0035 * perlin(s7[V7_MOUNTW], x / 220.0, y / 220.0) &&
            perlin(s7[V7_PASS], x / 70.0, y / 70.0) < 0.40)
        return WgS_Rock;
    const double rivers = w->factor[c->rheat > 0.12 ? WoLavaRiver : WoWaterRiver];
    if (rivers && c->d > 90.0 && 0.10*(rivers-1)+perlin(s7[V7_GRIVERM], x / 3200.0, y / 3200.0) > -0.25 &&
            fabs(perlin(s7[V7_GRIVER], c->wx / 1700.0, c->wy / 1700.0)) < 0.0042*w->factor[WoRiverWidth] &&
            perlin(s7[V7_GFORD], x / 26.0, y / 26.0) < 0.5)
        return c->rheat > 0.12 ? WgS_Lava : WgS_Water;
    if (c->d > 200.0 && cavern7(w, xi, yi, &pillar))
        return pillar ? WgS_Rock : WgS_Path;
    if (c->special == WgB_LavaOcean || c->special == WgB_FloodedOcean) {
        /* islands of 200-500 slabs and islets; more land near the coast; the start always has its island */
        double isl = fbm7(w, V7_ISLAND, c->wx / 520.0, c->wy / 520.0, 3) + 0.30 * fbm7(w, V7_ISLET, c->wx / 70.0, c->wy / 70.0, 2);
        /* islands everywhere, a little more land along the coast */
        double t = 0.06 - 0.10 * (1.0 - c->strength) + 0.10*(1-w->factor[WoIslands]);
        if (c->d < 95.0)
            t -= (95.0 - c->d) / 95.0 * 0.6;
        if (c->divide < 0.012)
            t -= 1.0; /* the land between lava and water */
        if (isl < t) {
            /* near shores and the border: islands of 15-80 slabs, many where the coast is an archipelago, none
               along some stretches of open water */
            const double edge = 1.0 - smooth7(0.0, 0.65, c->strength); /* the province border */
            const double shore = 1.0 - smooth7(0.0, 0.32, t - isl);       /* close to any island or coast */
            const double coast = edge > shore ? edge : shore;
            const double arch = smooth7(-0.3, 0.1, perlin(s7[V7_ARCH], x / 650.0 + 0.17, y / 650.0 + 0.83));
            if (coast * arch > 0.0 && 0.5 * fbm7(w, V7_ISLET2, c->wx / 60.0, c->wy / 60.0, 3) +
                    0.5 * fbm7(w, V7_ISLET3, c->wx / 180.0, c->wy / 180.0, 2) > 0.26 - 0.32 * coast * arch)
                return land7(w, xi, yi, c, 1);
            return c->special == WgB_LavaOcean ? WgS_Lava : WgS_Water;
        }
        return land7(w, xi, yi, c, 1);
    }
    if (c->special == WgB_LavaRivers || c->special == WgB_FloodedRivers) {
        /* braided rivers 3-8 slabs wide that split, rejoin and turn, with fords; none in the start's home */
        const double k = (0.4 + 0.6 * c->strength)*w->factor[WoRiverWidth]*w->factor[c->special==WgB_LavaRivers ? WoLavaRiver : WoWaterRiver];
        int river = fabs(perlin(s7[V7_RIV1], c->wx / 160.0, c->wy / 160.0)) < 0.026 * k ||
            fabs(perlin(s7[V7_RIV2], c->wx / 115.0, c->wy / 115.0)) < 0.026 * k ||
            (fabs(perlin(s7[V7_RIV3], c->wx / 240.0, c->wy / 240.0)) < 0.018 * k && perlin(s7[V7_RIVM], x / 400.0, y / 400.0) > -0.2);
        if (river && c->d >= 45.0 && c->divide >= 0.012 && perlin(s7[V7_FORD], x / 13.0, y / 13.0) < 0.48)
            return c->special == WgB_LavaRivers ? WgS_Lava : WgS_Water;
        return land7(w, xi, yi, c, 1);
    }
    return land7(w, xi, yi, c, 0);
}

static uint8_t ground7(const struct WgWorld *w, int64_t x, int64_t y, const struct Clim7 *c)
{
    const uint8_t g=ground7_raw(w,x,y,c);
    if ((g==WgS_Rock && !w->factor[WoRock]) || (g==WgS_Path && !w->factor[WoCaves]))
        return WgS_Earth;
    return g;
}

static int biome7_of(const struct Clim7 *c)
{
    return c->special >= 0 ? c->special : c->base;
}

/** RESEARCH #7: a memo of version 7's ground (before the gold seams) per world slab. ground7 is a pure function of
 *  the seed and the slab, and the seams' reachability floods ask for the same slabs again and again (each flood
 *  starts from nothing), as does the chunk's own terrain afterwards. Direct mapped: a newer slab replaces an older
 *  one in its slot, which changes speed only, never an answer. One per WgWorld (not shared between threads). */
#define GMEMO_BITS 16
#define GMEMO_CAP (1 << GMEMO_BITS)
struct GroundMemo {
    struct {
        int64_t x, y;
        uint8_t g; /* 0: empty; else 1 + the WgSlab */
        uint8_t b; /* the slab's biome (biome7_of its climate): a chunk's own slabs need no climate when they are here */
        uint8_t r; /* open ground: 1 when a flood has shown it reachable, 2 not reachable (reachable); 0 not known */
    } e[GMEMO_CAP];
    struct NoiseLayers layers[NoiseSlots];
};

static struct NoiseLayers *noise_slot(const struct WgWorld *w, int index)
{
    return &w->gmemo->layers[index];
}

static uint32_t gmemo_slot(int64_t x, int64_t y)
{
    return (uint32_t)((((uint64_t)x * WG_P1) ^ ((uint64_t)y * WG_P2)) >> (64 - GMEMO_BITS));
}

/** ground7 at a slab, from the memo or worked out (c: the slab's climate if the caller has it, or NULL). */
static uint8_t ground7_memo(const struct WgWorld *w, int64_t x, int64_t y, const struct Clim7 *c)
{
    struct GroundMemo *m = w->gmemo;
    struct Clim7 own;
    uint32_t i;
    uint8_t g;
    if (m == NULL) {
        if (c == NULL) {
            climate7(w, x, y, &own);
            c = &own;
        }
        return ground7(w, x, y, c);
    }
    i = gmemo_slot(x, y);
    if (m->e[i].g != 0 && m->e[i].x == x && m->e[i].y == y)
        return (uint8_t)(m->e[i].g - 1);
    if (c == NULL) {
        climate7(w, x, y, &own);
        c = &own;
    }
    g = ground7(w, x, y, c);
    m->e[i].x = x;
    m->e[i].y = y;
    m->e[i].g = (uint8_t)(g + 1);
    m->e[i].b = (uint8_t)biome7_of(c);
    m->e[i].r = 0;
    return g;
}

/** The memo's ground and biome of a slab, if it has them (1). */
static int ground7_known(const struct WgWorld *w, int64_t x, int64_t y, uint8_t *ground, uint8_t *biome)
{
    const struct GroundMemo *m = w->gmemo;
    uint32_t i;
    if (m == NULL)
        return 0;
    i = gmemo_slot(x, y);
    if (m->e[i].g == 0 || m->e[i].x != x || m->e[i].y != y)
        return 0;
    *ground = (uint8_t)(m->e[i].g - 1);
    *biome = m->e[i].b;
    return 1;
}

static int is_rock7(const struct WgWorld *w, int64_t x, int64_t y)
{
    return ground7_memo(w, x, y, NULL) == WgS_Rock;
}

/** Version 7: does a structure of this type fit here? Never in Dead Man's Land; in an ocean or a river province
 *  only on land, with room round it to build (idea: any structure, as long as it fits on its island). */
static int fits7(const struct WgWorld *w, int type, int64_t ox, int64_t oy)
{
    const int64_t r = specs[type].radius + (type == WgT_Keeper ? 8 : 2);
    int i, j;
    for (j = 0; j <= 6; j++)
        for (i = 0; i <= 6; i++) {
            const int64_t x = ox - r + (2 * r * i) / 6, y = oy - r + (2 * r * j) / 6;
            struct Clim7 c;
            uint8_t g;
            climate7(w, x, y, &c);
            if (c.special == WgB_DeadMans)
                return 0;
            if (c.special < 0)
                continue;
            g = ground7(w, x, y, &c);
            if (g == WgS_Lava || g == WgS_Water)
                return 0;
        }
    return 1;
}

/* the version switches: version 6's own code, unchanged, or version 7's */
static uint8_t ground_base_v(const struct WgWorld *w, int64_t x, int64_t y)
{
    if (w->version >= 7) {
        return ground7_memo(w, x, y, NULL);
    } else {
        double clim[4];
        climate(w, x, y, clim);
        return terrain_base(w, x, y, clim);
    }
}

static int is_rock_v(const struct WgWorld *w, int64_t x, int64_t y)
{
    return w->version >= 7 ? is_rock7(w, x, y) : is_rock(w, x, y);
}

static int biome_at_v(const struct WgWorld *w, int64_t x, int64_t y)
{
    if (w->version >= 7) {
        struct Clim7 c;
        uint8_t g7, b7;
        if (ground7_known(w, x, y, &g7, &b7))
            return b7;
        climate7(w, x, y, &c);
        return biome7_of(&c);
    }
    return biome_at(w, x, y);
}

/** The reachability flood's set: the slot of (x, y), claimed (st 0 -> caller sets it) when it is new. */
static uint8_t *reach_slot(struct ReachSet *r, int64_t x, int64_t y)
{
    uint32_t i = (uint32_t)(mix64(((uint64_t)x * WG_P1) ^ ((uint64_t)y * WG_P2)) >> 40) & (REACH_SET_CAP - 1);
    while (r->st[i] != 0 && (r->x[i] != x || r->y[i] != y))
        i = (i + 1) & (REACH_SET_CAP - 1);
    if (r->st[i] == 0) {
        r->x[i] = x;
        r->y[i] = y;
    }
    return &r->st[i];
}

/** Version 7: what an earlier flood found for an open slab: 1 reachable, 2 not, 0 not known (or forgotten). A slab is
 *  reachable when the open ground it is joined to has REACH_CELLS slabs or more, so every slab a flood went through
 *  shares its answer, and a later flood that comes to one of them has its own. */
static int reach_known7(const struct WgWorld *w, int64_t x, int64_t y)
{
    const struct GroundMemo *m = w->gmemo;
    uint32_t i;
    if (m == NULL)
        return 0;
    i = gmemo_slot(x, y);
    return (m->e[i].g != 0 && m->e[i].x == x && m->e[i].y == y) ? m->e[i].r : 0;
}

/** Version 7: the flood's answer (1 reachable, 2 not) for every slab it went through, into the memo. */
static void reach_note7(const struct WgWorld *w, const struct ReachSet *r, int answer)
{
    struct GroundMemo *m = w->gmemo;
    int k;
    if (m == NULL)
        return;
    for (k = 0; k < REACH_SET_CAP; k++)
        if (r->st[k] == 3) {
            const uint32_t i = gmemo_slot(r->x[k], r->y[k]);
            if (m->e[i].g != 0 && m->e[i].x == r->x[k] && m->e[i].y == r->y[k])
                m->e[i].r = (uint8_t)answer;
        }
}

/** Version 7's flood (the same answer as reachable below gives: a slab is reachable when the open ground it is joined
 *  to has REACH_CELLS slabs or more, whichever way a flood goes through it). It goes through ground the memo already
 *  has first, and works a new slab out only when no such ground is left to go through; and it stops at the first slab
 *  an earlier flood went through, with that flood's answer. */
static int reachable7(const struct WgWorld *w, int64_t x, int64_t y)
{
    static const int nx4[4] = {1, -1, 0, 0}, ny4[4] = {0, 0, 1, -1};
    struct ReachSet *r = w->reach;
    int sp = 0, np = 0, seen = 1, d, known;
    if (is_rock7(w, x, y))
        return 0;
    known = reach_known7(w, x, y);
    if (known != 0)
        return known == 1;
    memset(r->st, 0, sizeof r->st);
    *reach_slot(r, x, y) = 3;
    r->stack[sp][0] = x;
    r->stack[sp][1] = y;
    sp++;
    for (;;) {
        while (sp > 0 && seen < REACH_CELLS) {
            int64_t px, py;
            sp--;
            px = r->stack[sp][0];
            py = r->stack[sp][1];
            for (d = 0; d < 4; d++) {
                const int64_t qx = px + nx4[d], qy = py + ny4[d];
                uint8_t *st = reach_slot(r, qx, qy), g7, b7;
                if (*st != 0)
                    continue; /* gone through, rock, or waiting */
                if (!ground7_known(w, qx, qy, &g7, &b7)) {
                    *st = 4; /* not worked out yet: it waits */
                    r->pend[np++] = (int32_t)(st - r->st);
                    continue;
                }
                if (g7 == WgS_Rock) {
                    *st = 1;
                    continue;
                }
                *st = 3;
                known = reach_known7(w, qx, qy);
                if (known != 0) {
                    reach_note7(w, r, known); /* joined to ground an earlier flood went through */
                    return known == 1;
                }
                seen++;
                r->stack[sp][0] = qx;
                r->stack[sp][1] = qy;
                sp++;
            }
        }
        if (seen >= REACH_CELLS || np == 0)
            break;
        /* no known ground left to go through: one waiting slab is worked out */
        np--;
        {
            const int k = r->pend[np];
            if (is_rock7(w, r->x[k], r->y[k])) {
                r->st[k] = 1;
                continue;
            }
            r->st[k] = 3;
            seen++;
            r->stack[sp][0] = r->x[k];
            r->stack[sp][1] = r->y[k];
            sp++;
        }
    }
    reach_note7(w, r, seen >= REACH_CELLS ? 1 : 2);
    return seen >= REACH_CELLS;
}

/** worldgen.World.reachable: open ground (not rock) that rock doesn't seal off: a flood through open ground from
 *  it reaches REACH_CELLS slabs. */
static int reachable(const struct WgWorld *w, int64_t x, int64_t y)
{
    static const int nx4[4] = {1, -1, 0, 0}, ny4[4] = {0, 0, 1, -1};
    struct ReachSet *r = w->reach;
    int sp = 0, seen = 1, d;
    if (w->version >= 7)
        return reachable7(w, x, y);
    if (is_rock_v(w, x, y))
        return 0;
    memset(r->st, 0, sizeof r->st);
    *reach_slot(r, x, y) = 3;
    r->stack[sp][0] = x;
    r->stack[sp][1] = y;
    sp++;
    while (sp > 0 && seen < REACH_CELLS) {
        int64_t px, py;
        sp--;
        px = r->stack[sp][0];
        py = r->stack[sp][1];
        for (d = 0; d < 4; d++) {
            int64_t qx = px + nx4[d], qy = py + ny4[d];
            uint8_t *st = reach_slot(r, qx, qy);
            if (*st == 3)
                continue;
            if (*st == 0)
                *st = is_rock_v(w, qx, qy) ? 1 : 2;
            if (*st == 1)
                continue;
            *st = 3;
            seen++;
            r->stack[sp][0] = qx;
            r->stack[sp][1] = qy;
            sp++;
        }
    }
    return seen >= REACH_CELLS;
}

/** One lobe of a gold seam: worldgen.World._seam_lobe with its centre. */
struct SeamLobe {
    int64_t sx, sy;
    double a, b, ux, uy, bend;
};

/** worldgen.World._seam_lobe: half width, a direction (a normalised integer vector: no trigonometry) and a bend. */
static void seam_lobe(struct Rng *rng, double a, struct SeamLobe *l)
{
    int64_t dx, dy;
    double n;
    l->a = a;
    l->b = a / (SEAM_ASPECT_MIN + rng_random(rng) * SEAM_ASPECT_EXTRA);
    if (l->b < SEAM_MIN_HALF_WIDTH)
        l->b = SEAM_MIN_HALF_WIDTH;
    for (;;) {
        dx = rng_randint(rng, 0, 16) - 8;
        dy = rng_randint(rng, 0, 16) - 8;
        if (dx * dx + dy * dy >= 16)
            break;
    }
    n = sqrt((double)(dx * dx + dy * dy));
    l->bend = (rng_random(rng) - 0.5) * 1.2;
    l->ux = (double)dx / n;
    l->uy = (double)dy / n;
}

/** worldgen.World._seam_cells: the seam's shape (lumpy bent ellipses) minus caves, the start's gold-free square and
 *  the pieces you can't reach, into e (x0, y0, w, h, cells). */
static void seam_cells(const struct WgWorld *w, const struct SeamLobe *lobes, int nl, double rich, int dense,
                       uint64_t ws, struct SeamEntry *e)
{
    static const int nx4[4] = {1, -1, 0, 0}, ny4[4] = {0, 0, 1, -1};
    int64_t x0 = 0, y0 = 0, x1 = 0, y1 = 0, x, y;
    int k, W, H, i, sp;
    uint8_t *shape, *base;
    int32_t *stack, *piece;
    for (k = 0; k < nl; k++) {
        int64_t r = (int64_t)(lobes[k].a * rich) + 5;
        if (k == 0 || lobes[k].sx - r < x0) x0 = lobes[k].sx - r;
        if (k == 0 || lobes[k].sy - r < y0) y0 = lobes[k].sy - r;
        if (k == 0 || lobes[k].sx + r > x1) x1 = lobes[k].sx + r;
        if (k == 0 || lobes[k].sy + r > y1) y1 = lobes[k].sy + r;
    }
    W = (int)(x1 - x0 + 1);
    H = (int)(y1 - y0 + 1);
    shape = (uint8_t *)calloc((size_t)W * H, 1);
    base = (uint8_t *)calloc((size_t)W * H, 1);
    stack = (int32_t *)malloc(sizeof(int32_t) * (size_t)W * H);
    piece = (int32_t *)malloc(sizeof(int32_t) * (size_t)W * H);
    if (shape == NULL || base == NULL || stack == NULL || piece == NULL) {
        free(shape);
        free(base);
        free(stack);
        free(piece);
        return;
    }
    for (k = 0; k < nl; k++) {
        const struct SeamLobe *l = &lobes[k];
        double a = l->a * rich, b = l->b * rich;
        int64_t r = (int64_t)a + 5;
        for (y = l->sy - r; y <= l->sy + r; y++)
            for (x = l->sx - r; x <= l->sx + r; x++) {
                int64_t rx = x - l->sx, ry = y - l->sy, hdx = x - START_X, hdy = y - START_Y;
                double u, v, f;
                uint8_t *cell;
                if (fabs((double)rx) > a + 4.0 || fabs((double)ry) > a + 4.0)
                    continue;
                if (max64(abs64(hdx), abs64(hdy)) <= START_GOLD_FREE)
                    continue;
                u = ((double)rx * l->ux + (double)ry * l->uy) / a;
                v = ((double)ry * l->ux - (double)rx * l->uy) / b - l->bend * u * u;
                f = u * u + v * v;
                if (f > 1.0 + 2.0 * SEAM_EDGE)
                    continue;
                if (!(f <= 1.0 + SEAM_EDGE * fbm(ws, (double)x / 4.5, (double)y / 4.5, 2)))
                    continue;
                cell = &shape[(y - y0) * W + (x - x0)];
                if (dense && f <= 0.18 + 0.25 * perlin(ws ^ 0x5DEECE66DULL, (double)x / 2.9, (double)y / 2.9))
                    *cell = WgS_DenseGold;
                else if (*cell == 0)
                    *cell = WgS_Gold;
            }
    }
    /* caves cut seams */
    for (i = 0; i < W * H; i++)
        if (shape[i]) {
            base[i] = ground_base_v(w, x0 + i % W, y0 + i / W);
            /* version 7: no gold in lava or water either */
            if (base[i] == WgS_Path || (w->version >= 7 && (base[i] == WgS_Lava || base[i] == WgS_Water)))
                shape[i] = 0;
        }
    /* the pieces (4-connected): kept if one of their slabs, or an open slab next to them, is reachable */
    for (i = 0; i < W * H; i++) {
        int n = 0, ok = 0, j, d;
        if (shape[i] == 0 || (shape[i] & 0x80))
            continue;
        sp = 0;
        stack[sp++] = i;
        shape[i] |= 0x80;
        while (sp > 0) {
            int c = stack[--sp], cx = c % W, cy = c / W;
            piece[n++] = c;
            for (d = 0; d < 4; d++) {
                int qx = cx + nx4[d], qy = cy + ny4[d], q;
                if (qx < 0 || qy < 0 || qx >= W || qy >= H)
                    continue;
                q = qy * W + qx;
                if (shape[q] != 0 && !(shape[q] & 0x80)) {
                    shape[q] |= 0x80;
                    stack[sp++] = q;
                }
            }
        }
        for (j = 0; j < n && !ok; j++)
            if (base[piece[j]] != WgS_Rock && reachable(w, x0 + piece[j] % W, y0 + piece[j] / W))
                ok = 1;
        for (j = 0; j < n && !ok; j++)
            for (d = 0; d < 4 && !ok; d++) {
                int qx = piece[j] % W + nx4[d], qy = piece[j] / W + ny4[d];
                if (qx >= 0 && qy >= 0 && qx < W && qy < H && shape[qy * W + qx] != 0)
                    continue; /* in the seam */
                if (!is_rock_v(w, x0 + qx, y0 + qy) && reachable(w, x0 + qx, y0 + qy))
                    ok = 1;
            }
        for (j = 0; j < n; j++)
            shape[piece[j]] = ok ? (uint8_t)(shape[piece[j]] | 0x40) : (uint8_t)0x80;
    }
    for (i = 0; i < W * H; i++)
        shape[i] = (shape[i] & 0x40) ? (uint8_t)(shape[i] & 0x3F) : (uint8_t)0;
    free(base);
    free(stack);
    free(piece);
    e->x0 = x0;
    e->y0 = y0;
    e->w = W;
    e->h = H;
    e->cells = shape;
}

/* version 7: each biome's seams (idea 4): chance and richness multipliers, the chance of a dense core */
static const double seam7_biome[WgB_COUNT][3] = {
    {1.00, 1.0, 0.35}, /* earthen */
    {1.00, 0.9, 0.60}, /* rocky: dense pockets */
    {1.20, 1.0, 0.40}, /* volcanic */
    {0.60, 0.9, 0.30}, /* flooded: little */
    {0.80, 1.0, 0.30}, /* frozen */
    {1.25, 1.4, 0.35}, /* sandstone: long rich veins */
    {1.60, 1.2, 0.60}, /* crystal: more seams and dense gold */
    {1.00, 1.0, 0.35}, /* ruins */
    {1.10, 1.1, 0.40}, /* lava ocean: on the islands */
    {1.10, 1.1, 0.40}, /* flooded ocean: on the islands */
    {1.00, 1.0, 0.35}, /* lava rivers */
    {1.00, 1.0, 0.35}, /* flooded rivers */
    {0.00, 0.0, 0.00}, /* Dead Man's Land: nothing */
    {1.00, 1.0, 0.35}, /* Dark Forest */
};

/* version 7's gold: deposits drawn from a library of shapes (circles, ovals, polygons of 3 to 10 sides, stars,
 * crosses, arrows, crescents, hearts, rings, ticks, ...), each stretched, turned, skewed, bent and lumpy, now and then
 * with limbs; some are version 6's lenses or clusters of nuggets, a few river-like veins. Dense gold as a core, a rim,
 * patches, or all of a small one. A deposit stays within SEAM7_REACH slabs of its square (seam_gold looks 2 squares
 * out in version 7). */
#define SEAM7_REACH 46

/* regular polygons on the unit circle, the first corner at the top (math.cos/math.sin, bit for bit) */
static const double poly7_3[3][2] = {{0x1.1a62633145c07p-54, -0x1.0000000000000p+0}, {0x1.bb67ae8584cabp-1, 0x1.ffffffffffffdp-2}, {-0x1.bb67ae8584ca9p-1, 0x1.0000000000003p-1}};
static const double poly7_4[4][2] = {{0x1.1a62633145c07p-54, -0x1.0000000000000p+0}, {0x1.0000000000000p+0, 0x0.0p+0}, {0x1.1a62633145c07p-54, 0x1.0000000000000p+0}, {-0x1.0000000000000p+0, 0x1.1a62633145c07p-53}};
static const double poly7_5[5][2] = {{0x1.1a62633145c07p-54, -0x1.0000000000000p+0}, {0x1.e6f0e134454ffp-1, -0x1.3c6ef372fe94fp-2}, {0x1.2cf2304755a5ep-1, 0x1.9e3779b97f4a8p-1}, {-0x1.2cf2304755a5dp-1, 0x1.9e3779b97f4a8p-1}, {-0x1.e6f0e13445500p-1, -0x1.3c6ef372fe94dp-2}};
static const double poly7_6[6][2] = {{0x1.1a62633145c07p-54, -0x1.0000000000000p+0}, {0x1.bb67ae8584caap-1, -0x1.0000000000000p-1}, {0x1.bb67ae8584cabp-1, 0x1.ffffffffffffdp-2}, {0x1.1a62633145c07p-54, 0x1.0000000000000p+0}, {-0x1.bb67ae8584ca9p-1, 0x1.0000000000003p-1}, {-0x1.bb67ae8584caap-1, -0x1.0000000000001p-1}};
static const double poly7_7[7][2] = {{0x1.1a62633145c07p-54, -0x1.0000000000000p+0}, {0x1.904c37505de4bp-1, -0x1.3f3a0e28bedd1p-1}, {0x1.f329c0558e969p-1, 0x1.c7b90e3024582p-3}, {0x1.bc4c04d71abc2p-2, 0x1.cd4bca9cb5c71p-1}, {-0x1.bc4c04d71abc0p-2, 0x1.cd4bca9cb5c71p-1}, {-0x1.f329c0558e969p-1, 0x1.c7b90e3024586p-3}, {-0x1.904c37505de4cp-1, -0x1.3f3a0e28bedd0p-1}};
static const double poly7_8[8][2] = {{0x1.1a62633145c07p-54, -0x1.0000000000000p+0}, {0x1.6a09e667f3bcdp-1, -0x1.6a09e667f3bccp-1}, {0x1.0000000000000p+0, 0x0.0p+0}, {0x1.6a09e667f3bcdp-1, 0x1.6a09e667f3bccp-1}, {0x1.1a62633145c07p-54, 0x1.0000000000000p+0}, {-0x1.6a09e667f3bccp-1, 0x1.6a09e667f3bcdp-1}, {-0x1.0000000000000p+0, 0x1.1a62633145c07p-53}, {-0x1.6a09e667f3bcep-1, -0x1.6a09e667f3bccp-1}};
static const double poly7_9[9][2] = {{0x1.1a62633145c07p-54, -0x1.0000000000000p+0}, {0x1.491b7523c161dp-1, -0x1.8836fa2cf5039p-1}, {0x1.f838b8c811c17p-1, -0x1.63a1a7e0b738ap-3}, {0x1.bb67ae8584cabp-1, 0x1.ffffffffffffdp-2}, {0x1.5e3a8748a0bf7p-2, 0x1.e11f642522d1bp-1}, {-0x1.5e3a8748a0bf5p-2, 0x1.e11f642522d1cp-1}, {-0x1.bb67ae8584ca9p-1, 0x1.0000000000003p-1}, {-0x1.f838b8c811c18p-1, -0x1.63a1a7e0b737ep-3}, {-0x1.491b7523c161ep-1, -0x1.8836fa2cf5038p-1}};
static const double poly7_10[10][2] = {{0x1.1a62633145c07p-54, -0x1.0000000000000p+0}, {0x1.2cf2304755a5ep-1, -0x1.9e3779b97f4a8p-1}, {0x1.e6f0e134454ffp-1, -0x1.3c6ef372fe94fp-2}, {0x1.e6f0e134454ffp-1, 0x1.3c6ef372fe94fp-2}, {0x1.2cf2304755a5ep-1, 0x1.9e3779b97f4a8p-1}, {0x1.1a62633145c07p-54, 0x1.0000000000000p+0}, {-0x1.2cf2304755a5dp-1, 0x1.9e3779b97f4a8p-1}, {-0x1.e6f0e134454ffp-1, 0x1.3c6ef372fe951p-2}, {-0x1.e6f0e13445500p-1, -0x1.3c6ef372fe94dp-2}, {-0x1.2cf2304755a5fp-1, -0x1.9e3779b97f4a7p-1}};
static const double star7[10][2] = {{0x1.1a62633145c07p-54, -0x1.0000000000000p+0}, {0x1.0ed9f840337bbp-2, -0x1.74cb8726f28fep-2}, {0x1.e6f0e134454ffp-1, -0x1.3c6ef372fe94fp-2}, {0x1.b63f31157194cp-2, 0x1.1cca41811852ep-3}, {0x1.2cf2304755a5ep-1, 0x1.9e3779b97f4a8p-1}, {0x1.fc4ab28be3f40p-56, 0x1.ccccccccccccdp-2}, {-0x1.2cf2304755a5dp-1, 0x1.9e3779b97f4a8p-1}, {-0x1.b63f31157194cp-2, 0x1.1cca41811852fp-3}, {-0x1.e6f0e13445500p-1, -0x1.3c6ef372fe94dp-2}, {-0x1.0ed9f840337bcp-2, -0x1.74cb8726f28fdp-2}};

struct Grid7 {
    int64_t x0, y0;
    int W, H;
    uint8_t *c;  /* NULL: measuring (SEAM_BOX): nothing is drawn, the box of the slabs the drawing would visit is kept */
    uint64_t ws; /* the lumps */
    int64_t bx1, by1, bx2, by2; /* measuring: that box, inside the grid (bx2 < bx1: nothing yet) */
};

/** Measuring: the drawing would visit the slabs x1..x2, y1..y2 (those outside the grid are never set). */
static void g7_box(struct Grid7 *g, int64_t x1, int64_t y1, int64_t x2, int64_t y2)
{
    x1 = max64(x1, g->x0);
    y1 = max64(y1, g->y0);
    x2 = min64(x2, g->x0 + g->W - 1);
    y2 = min64(y2, g->y0 + g->H - 1);
    if (x2 < x1 || y2 < y1)
        return;
    if (g->bx2 < g->bx1) {
        g->bx1 = x1; g->by1 = y1; g->bx2 = x2; g->by2 = y2;
        return;
    }
    g->bx1 = min64(g->bx1, x1);
    g->by1 = min64(g->by1, y1);
    g->bx2 = max64(g->bx2, x2);
    g->by2 = max64(g->by2, y2);
}

static void g7_set(struct Grid7 *g, int64_t x, int64_t y, int dense)
{
    uint8_t *cell;
    if (x < g->x0 || y < g->y0 || x >= g->x0 + g->W || y >= g->y0 + g->H)
        return;
    if (max64(abs64(x - START_X), abs64(y - START_Y)) <= START_GOLD_FREE)
        return;
    cell = &g->c[(y - g->y0) * g->W + (x - g->x0)];
    if (dense)
        *cell = WgS_DenseGold;
    else if (*cell == 0)
        *cell = WgS_Gold;
}

static void g7_dir(struct Rng *rng, double *ux, double *uy)
{
    int64_t dx, dy;
    double n;
    for (;;) {
        dx = rng_randint(rng, 0, 16) - 8;
        dy = rng_randint(rng, 0, 16) - 8;
        if (dx * dx + dy * dy >= 16)
            break;
    }
    n = sqrt((double)(dx * dx + dy * dy));
    *ux = (double)dx / n;
    *uy = (double)dy / n;
}

/** A lumpy disc. */
static void g7_disc(struct Grid7 *g, double cx, double cy, double r, int dense)
{
    const int64_t x1 = (int64_t)floor(cx - r - 2.0), x2 = (int64_t)floor(cx + r + 2.0);
    const int64_t y1 = (int64_t)floor(cy - r - 2.0), y2 = (int64_t)floor(cy + r + 2.0);
    int64_t x, y;
    if (g->c == NULL) {
        g7_box(g, x1, y1, x2, y2);
        return;
    }
    for (y = max64(y1, g->y0); y <= min64(y2, g->y0 + g->H - 1); y++)
        for (x = max64(x1, g->x0); x <= min64(x2, g->x0 + g->W - 1); x++) {
            const double dx = (double)x + 0.5 - cx, dy = (double)y + 0.5 - cy;
            const double rr = r + 0.6 * fbm(g->ws, (double)x / 4.5, (double)y / 4.5, 2);
            if (rr > 0.0 && dx * dx + dy * dy <= rr * rr)
                g7_set(g, x, y, dense);
        }
}

/** A stroke from a to b whose radius goes from ra to rb (to a point when it gets small), lumpy. */
static void g7_stroke(struct Grid7 *g, double ax, double ay, double bx, double by, double ra, double rb, int dense)
{
    const double vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
    const double rm = (ra > rb ? ra : rb) + 1.5;
    const double lo_x = ax < bx ? ax : bx, hi_x = ax < bx ? bx : ax, lo_y = ay < by ? ay : by, hi_y = ay < by ? by : ay;
    const int64_t x1 = (int64_t)floor(lo_x - rm), x2 = (int64_t)floor(hi_x + rm);
    const int64_t y1 = (int64_t)floor(lo_y - rm), y2 = (int64_t)floor(hi_y + rm);
    int64_t x, y;
    if (g->c == NULL) {
        g7_box(g, x1, y1, x2, y2);
        return;
    }
    for (y = max64(y1, g->y0); y <= min64(y2, g->y0 + g->H - 1); y++)
        for (x = max64(x1, g->x0); x <= min64(x2, g->x0 + g->W - 1); x++) {
            const double px = (double)x + 0.5 - ax, py = (double)y + 0.5 - ay;
            double t = l2 > 0.0 ? (px * vx + py * vy) / l2 : 0.0, dx, dy, r;
            if (t < 0.0)
                t = 0.0;
            if (t > 1.0)
                t = 1.0;
            dx = px - t * vx;
            dy = py - t * vy;
            r = ra + (rb - ra) * t + 0.45 * fbm(g->ws, (double)x / 4.0, (double)y / 4.0, 2);
            if (r > 0.0 && dx * dx + dy * dy <= r * r)
                g7_set(g, x, y, dense);
        }
}

/** A bent path: steps of `step` slabs from (x, y) along (ux, uy), turning a little at each, the radius going from r0
 *  to r1; with branch > 0, now and then a side branch (that can't branch again). */
static void g7_path(struct Grid7 *g, struct Rng *rng, double x, double y, double ux, double uy, double len, double step,
                    double r0, double r1, double wiggle, int dense, int branch)
{
    const int n = (int)(len / step) + 1;
    int i;
    for (i = 0; i < n; i++) {
        const double t0 = (double)i / (double)n, t1 = (double)(i + 1) / (double)n;
        const double ra = r0 + (r1 - r0) * t0, rb = r0 + (r1 - r0) * t1;
        double k = (rng_random(rng) - 0.5) * wiggle, nx, ny, nn, x2, y2;
        nx = ux - uy * k;
        ny = uy + ux * k;
        nn = sqrt(nx * nx + ny * ny);
        ux = nx / nn;
        uy = ny / nn;
        x2 = x + ux * step;
        y2 = y + uy * step;
        g7_stroke(g, x, y, x2, y2, ra, rb, dense && rng_random(rng) < 0.12);
        if (branch > 0 && i > 0 && i < n - 2 && rng_random(rng) < 0.10) {
            /* a side branch, off to one side and onward */
            const double side = rng_random(rng) < 0.5 ? -1.0 : 1.0;
            double sx = ux * 0.45 - uy * side, sy = uy * 0.45 + ux * side, sn = sqrt(sx * sx + sy * sy);
            g7_path(g, rng, x2, y2, sx / sn, sy / sn, len * (0.25 + 0.35 * rng_random(rng)), step, rb * 0.8, 0.3, wiggle,
                dense, 0);
        }
        x = x2;
        y = y2;
    }
}

/** Version 7's post-processing of a seam's shape (as version 6's seam_cells): caves, lava and water cut it, only the
 *  pieces you can reach stay. e holds the gold as drawn (SEAM_RAW: its cells over the box of what was drawn; the slabs
 *  outside that box are no gold, as they were in the whole grid) and gets the finished seam, cropped to its cells. */
static void seam_finish7(const struct WgWorld *w, struct SeamEntry *e)
{
    static const int nx4[4] = {1, -1, 0, 0}, ny4[4] = {0, 0, 1, -1};
    const int W = e->w, H = e->h;
    const int64_t gx0 = e->x0, gy0 = e->y0;
    uint8_t *shape = e->cells, *base = (uint8_t *)calloc((size_t)W * H, 1);
    int32_t *stack = (int32_t *)malloc(sizeof(int32_t) * (size_t)W * H);
    int32_t *piece = (int32_t *)malloc(sizeof(int32_t) * (size_t)W * H);
    int i, sp, minx = W, miny = H, maxx = -1, maxy = -1, x, y;
    e->cells = NULL; /* (it is finished whatever happens: no gold, until the cells are set below) */
    e->w = e->h = 0;
    e->stage = 0;
    if (base == NULL || stack == NULL || piece == NULL) {
        free(base);
        free(stack);
        free(piece);
        free(shape);
        return;
    }
    for (i = 0; i < W * H; i++)
        if (shape[i]) {
            base[i] = ground_base_v(w, gx0 + i % W, gy0 + i / W);
            if (base[i] == WgS_Path || base[i] == WgS_Lava || base[i] == WgS_Water)
                shape[i] = 0;
        }
    for (i = 0; i < W * H; i++) {
        int n = 0, ok = 0, j, d;
        if (shape[i] == 0 || (shape[i] & 0x80))
            continue;
        sp = 0;
        stack[sp++] = i;
        shape[i] |= 0x80;
        while (sp > 0) {
            int c = stack[--sp], cx = c % W, cy = c / W;
            piece[n++] = c;
            for (d = 0; d < 4; d++) {
                int qx = cx + nx4[d], qy = cy + ny4[d], q;
                if (qx < 0 || qy < 0 || qx >= W || qy >= H)
                    continue;
                q = qy * W + qx;
                if (shape[q] != 0 && !(shape[q] & 0x80)) {
                    shape[q] |= 0x80;
                    stack[sp++] = q;
                }
            }
        }
        for (j = 0; j < n && !ok; j++)
            if (base[piece[j]] != WgS_Rock && reachable(w, gx0 + piece[j] % W, gy0 + piece[j] / W))
                ok = 1;
        for (j = 0; j < n && !ok; j++)
            for (d = 0; d < 4 && !ok; d++) {
                int qx = piece[j] % W + nx4[d], qy = piece[j] / W + ny4[d];
                if (qx >= 0 && qy >= 0 && qx < W && qy < H && shape[qy * W + qx] != 0)
                    continue;
                if (!is_rock_v(w, gx0 + qx, gy0 + qy) && reachable(w, gx0 + qx, gy0 + qy))
                    ok = 1;
            }
        for (j = 0; j < n; j++)
            shape[piece[j]] = ok ? (uint8_t)(shape[piece[j]] | 0x40) : (uint8_t)0x80;
    }
    for (i = 0; i < W * H; i++) {
        shape[i] = (shape[i] & 0x40) ? (uint8_t)(shape[i] & 0x3F) : (uint8_t)0;
        if (shape[i]) {
            x = i % W;
            y = i / W;
            if (x < minx) minx = x;
            if (x > maxx) maxx = x;
            if (y < miny) miny = y;
            if (y > maxy) maxy = y;
        }
    }
    free(base);
    free(stack);
    free(piece);
    if (maxx < 0) {
        free(shape);
        return; /* nothing left */
    }
    e->w = maxx - minx + 1;
    e->h = maxy - miny + 1;
    e->x0 = gx0 + minx;
    e->y0 = gy0 + miny;
    e->cells = (uint8_t *)malloc((size_t)e->w * e->h);
    if (e->cells == NULL) {
        e->w = 0;
        free(shape);
        return;
    }
    for (y = 0; y < e->h; y++)
        memcpy(e->cells + (size_t)y * e->w, shape + (size_t)(miny + y) * W + minx, (size_t)e->w);
    free(shape);
}

/* the other polygons, in unit coordinates (y down) */
static const double arrow7[7][2] = {{-1.0, -0.28}, {0.2, -0.28}, {0.2, -0.7}, {1.0, 0.0}, {0.2, 0.7}, {0.2, 0.28}, {-1.0, 0.28}};
static const double tri_right7[3][2] = {{-0.8, -0.9}, {-0.8, 0.9}, {0.9, 0.9}};
static const double tri_scalene7[3][2] = {{-1.0, 0.7}, {1.0, 0.85}, {-0.35, -0.9}};
static const double tri_iso7[3][2] = {{0.0, -1.0}, {0.55, 1.0}, {-0.55, 1.0}};
static const double para7[4][2] = {{-0.6, -0.6}, {1.0, -0.6}, {0.6, 0.6}, {-1.0, 0.6}};
static const double trap7[4][2] = {{-0.5, -0.6}, {0.5, -0.6}, {1.0, 0.6}, {-1.0, 0.6}};
static const double kite7[4][2] = {{0.0, -1.0}, {0.6, -0.25}, {0.0, 1.0}, {-0.6, -0.25}};
static const double heart_tip7[3][2] = {{-0.98, -0.1}, {0.98, -0.1}, {0.0, 1.0}};

/** Point in polygon (even-odd). */
static int in_poly7(const double (*p)[2], int n, double u, double v)
{
    int i, j, in = 0;
    for (i = 0, j = n - 1; i < n; j = i++) {
        const double xi = p[i][0], yi = p[i][1], xj = p[j][0], yj = p[j][1];
        if (((yi > v) != (yj > v)) && (u < (xj - xi) * (v - yi) / (yj - yi) + xi))
            in = !in;
    }
    return in;
}

static double seg_d2_7(double u, double v, double ax, double ay, double bx, double by)
{
    const double vx = bx - ax, vy = by - ay, px = u - ax, py = v - ay;
    double t = (px * vx + py * vy) / (vx * vx + vy * vy), dx, dy;
    if (t < 0.0)
        t = 0.0;
    if (t > 1.0)
        t = 1.0;
    dx = px - t * vx;
    dy = py - t * vy;
    return dx * dx + dy * dy;
}

/* the shapes (the picture's thirty), and version 6's lens, clusters of nuggets and veins */
enum {
    SK_CIRCLE, SK_OVAL, SK_CRESCENT, SK_RING, SK_SEMI, SK_QUADRANT, SK_PIE, SK_TREFOIL, SK_HEART, SK_CURVI,
    SK_SQUARE, SK_RECT, SK_DIAMOND, SK_PENT, SK_HEX, SK_HEPT, SK_OCT, SK_NON, SK_DEC, SK_ISO, SK_RIGHT, SK_SCALENE,
    SK_EQUI, SK_PARA, SK_TRAP, SK_KITE,
    SK_CROSS, SK_STAR, SK_ARROW, SK_TICK,
    SK_LENS, SK_CLUSTER,
    SK_VEIN,
    SK_COUNT
};
/* their families: round, angular, pointy, organic, vein */
static const int sk7_first[6] = {SK_CIRCLE, SK_SQUARE, SK_CROSS, SK_LENS, SK_VEIN, SK_COUNT};
/* each biome's mix of the families, in percent */
static const int seam7_family[WgB_COUNT][5] = {
    {30, 28, 14, 22, 6},  /* earthen */
    {18, 40, 12, 26, 4},  /* rocky: blocks and pockets */
    {30, 22, 22, 18, 8},  /* volcanic */
    {38, 18, 10, 28, 6},  /* flooded: rounded */
    {16, 34, 34, 12, 4},  /* frozen: shards and points */
    {36, 20, 10, 22, 12}, /* sandstone: rounded, more veins */
    {10, 44, 38, 6, 2},   /* crystal: facets and points */
    {14, 52, 14, 16, 4},  /* ruins: blocks */
    {30, 28, 14, 22, 6},  /* lava ocean */
    {30, 28, 14, 22, 6},  /* flooded ocean */
    {26, 24, 14, 20, 16}, /* lava rivers */
    {26, 24, 14, 20, 16}, /* flooded rivers */
    {30, 28, 14, 22, 6},  /* Dead Man's Land (never has gold) */
    {30, 28, 14, 22, 6},  /* Dark Forest */
};

/** Inside the shape (radius 1, y down)? */
static int shape_in7(int k, double u, double v)
{
    const double r2 = u * u + v * v;
    switch (k) {
    case SK_CIRCLE:
    case SK_OVAL: return r2 <= 1.0;
    case SK_CRESCENT: return r2 <= 1.0 && (u - 0.45) * (u - 0.45) + v * v > 0.62;
    case SK_RING: return r2 <= 1.0 && r2 >= 0.36;
    case SK_SEMI: return r2 <= 1.0 && v <= 0.15;
    case SK_QUADRANT: return (u + 0.5) * (u + 0.5) + (v - 0.5) * (v - 0.5) <= 1.44 && u >= -0.5 && v <= 0.5;
    case SK_PIE: return r2 <= 1.0 && !(u > 0.0 && (v < 0.0 ? -v : v) < u * 0.8);
    case SK_TREFOIL:
        return u * u + (v + 0.48) * (v + 0.48) <= 0.25 || (u - 0.42) * (u - 0.42) + (v - 0.24) * (v - 0.24) <= 0.25 ||
            (u + 0.42) * (u + 0.42) + (v - 0.24) * (v - 0.24) <= 0.25;
    case SK_HEART:
        return (u + 0.45) * (u + 0.45) + (v + 0.25) * (v + 0.25) <= 0.30 || (u - 0.45) * (u - 0.45) + (v + 0.25) * (v + 0.25) <= 0.30 ||
            in_poly7(heart_tip7, 3, u, v);
    case SK_CURVI: {
        /* Reuleaux triangle: within sqrt(3) of each corner of the triangle */
        int i;
        for (i = 0; i < 3; i++) {
            const double dx = u - poly7_3[i][0], dy = v - poly7_3[i][1];
            if (dx * dx + dy * dy > 3.0)
                return 0;
        }
        return 1;
    }
    case SK_SQUARE:
    case SK_RECT: return (u < 0.0 ? -u : u) <= 0.85 && (v < 0.0 ? -v : v) <= 0.85;
    case SK_DIAMOND: return in_poly7(poly7_4, 4, u * 0.9, v * 0.9);
    case SK_PENT: return in_poly7(poly7_5, 5, u, v);
    case SK_HEX: return in_poly7(poly7_6, 6, u, v);
    case SK_HEPT: return in_poly7(poly7_7, 7, u, v);
    case SK_OCT: return in_poly7(poly7_8, 8, u, v);
    case SK_NON: return in_poly7(poly7_9, 9, u, v);
    case SK_DEC: return in_poly7(poly7_10, 10, u, v);
    case SK_ISO: return in_poly7(tri_iso7, 3, u, v);
    case SK_RIGHT: return in_poly7(tri_right7, 3, u, v);
    case SK_SCALENE: return in_poly7(tri_scalene7, 3, u, v);
    case SK_EQUI: return in_poly7(poly7_3, 3, u * 0.9, v * 0.9);
    case SK_PARA: return in_poly7(para7, 4, u, v);
    case SK_TRAP: return in_poly7(trap7, 4, u, v);
    case SK_KITE: return in_poly7(kite7, 4, u, v);
    case SK_CROSS: {
        const double au = u < 0.0 ? -u : u, av = v < 0.0 ? -v : v;
        return (au <= 1.0 && av <= 0.34) || (au <= 0.34 && av <= 1.0);
    }
    case SK_STAR: return in_poly7(star7, 10, u, v);
    case SK_ARROW: return in_poly7(arrow7, 7, u, v);
    case SK_TICK: return seg_d2_7(u, v, -0.8, 0.0, -0.25, 0.55) <= 0.05 || seg_d2_7(u, v, -0.25, 0.55, 0.9, -0.75) <= 0.05;
    default: return r2 <= 1.0;
    }
}

/** A deposit's form: one of the library's shapes, stretched, turned, skewed, curved like a banana, wider at one
 *  end, bent at its own scale, rippled at half of it and lumpy at a few slabs. */
struct Form7 {
    int kind;
    double cx, cy, r, aspect, ux, uy, shear, bend, taper, wbig, wmid, wlb, wlm;
    uint64_t s1, s2, s3, s4;
    double lim; /* a slab whose u or v before the lumps is beyond this can't be in the shape (form7_local) */
};

/* Every shape of the library (shape_in7) lies within |u| <= 1.2 and |v| <= 1.2 (the widest are the tick, 1.124, and
 * the diamond and the equal triangle, 1.112), and a Perlin value is within +-1.01: at most 1.4142 times the weighted
 * mean of the four corners' distances, which peaks at 0.7071 in the middle of a square (unit gradients). */
#define FORM7_SHAPE_MAX 1.2
#define FORM7_NOISE_MAX 1.01

static void form7_make(struct Rng *rng, struct Form7 *f, int kind, double cx, double cy, double r, uint64_t ws)
{
    double t;
    f->kind = kind;
    f->cx = cx;
    f->cy = cy;
    f->r = r;
    g7_dir(rng, &f->ux, &f->uy);
    t = rng_random(rng);
    f->aspect = (kind == SK_OVAL || kind == SK_RECT) ? 1.6 + t * 1.2 : 1.0 + t * t * 1.8;
    t = rng_random(rng);
    f->shear = t < 0.5 ? (rng_random(rng) - 0.5) * 1.4 : 0.0;
    f->bend = (rng_random(rng) - 0.5) * 1.4;
    f->taper = (rng_random(rng) - 0.5) * 1.0;
    f->wbig = 0.25 + rng_random(rng) * 0.40;
    f->wmid = 0.12 + rng_random(rng) * 0.16;
    f->wlb = r * 1.1 + 1.5;
    f->wlm = r * 0.45 + 1.0;
    f->s1 = mix64(ws + 1);
    f->s2 = mix64(ws + 2);
    f->s3 = mix64(ws + 3);
    f->s4 = mix64(ws + 4);
    /* the lumps move u and v by at most wbig + wmid + 0.16 Perlin values each */
    f->lim = FORM7_SHAPE_MAX + (f->wbig + f->wmid + 0.16) * FORM7_NOISE_MAX + 1e-6;
}

/** The slab's place in the form's own coordinates, lumps and all; 0 (and no u, v) when the slab is so far out that no
 *  lumps could bring it into any shape: the six noises are then not worked out (most of a deposit's square is such
 *  slabs). The same u and v as ever for every slab that can be in the shape. */
static int form7_local(const struct Form7 *f, int64_t xi, int64_t yi, double *uo, double *vo)
{
    const double x = (double)xi, y = (double)yi, dx = x + 0.5 - f->cx, dy = y + 0.5 - f->cy;
    double p = dx * f->ux + dy * f->uy, q = dy * f->ux - dx * f->uy, u, v, k;
    p += f->shear * q;
    u = p / (f->r * f->aspect);
    v = q / f->r;
    v -= f->bend * u * u;
    k = 1.0 + f->taper * u;
    if (k < 0.25)
        k = 0.25;
    v /= k;
    if (!(u <= f->lim && u >= -f->lim && v <= f->lim && v >= -f->lim))
        return 0;
    u += f->wbig * fbm(f->s1, x / f->wlb, y / f->wlb, 2) + f->wmid * fbm(f->s3, x / f->wlm, y / f->wlm, 2) +
        0.16 * fbm(f->s2, x / 4.5, y / 4.5, 2);
    v += f->wbig * fbm(f->s2, x / f->wlb, y / f->wlb, 2) + f->wmid * fbm(f->s4, x / f->wlm, y / f->wlm, 2) +
        0.16 * fbm(f->s3, x / 4.5, y / 4.5, 2);
    *uo = u;
    *vo = v;
    return 1;
}

/** Version 7's deposit of square (cx, cy) into e. measure: only the box of the slabs its drawing would visit
 *  (SEAM_BOX; the same random numbers are drawn, nothing is shaped); else drawn, not yet cut (SEAM_RAW: seam_finish7
 *  does that). e stays empty (w 0, finished) when the square has none. */
static void seam_build7(const struct WgWorld *w, int64_t cx, int64_t cy, struct SeamEntry *e, int measure)
{
    struct Rng rng;
    struct Clim7 c;
    struct Grid7 g;
    int64_t sx, sy;
    int b, fam, kind, dense, dstyle, roll, acc, i;
    double chance_roll, rich, ux, uy, size_roll, r;
    rng.s = hash3(w->s7[V7_SEAM], (uint64_t)cx, (uint64_t)cy);
    chance_roll = rng_random(&rng);
    sx = cx * SEAM_CELL + rng_randint(&rng, 0, SEAM_CELL - 1);
    sy = cy * SEAM_CELL + rng_randint(&rng, 0, SEAM_CELL - 1);
    climate7(w, sx, sy, &c);
    b = biome7_of(&c);
    if (!(chance_roll < SEAM_CHANCE * seam7_biome[b][0]*w->factor[WoGold]))
        return;
    rich = seam7_biome[b][1] + 0.4 * climate_part(-c.moist);
    dense = rng_random(&rng) < seam7_biome[b][2]*w->factor[WoDense];
    /* the family by the biome, then one of its shapes */
    roll = (int)rng_randint(&rng, 0, 99);
    for (fam = 0, acc = 0; fam < 4; fam++) {
        acc += seam7_family[b][fam];
        if (roll < acc)
            break;
    }
    kind = sk7_first[fam] + (int)rng_randint(&rng, 0, sk7_first[fam + 1] - sk7_first[fam] - 1);
    /* the size: small, medium or large */
    size_roll = rng_random(&rng);
    r = size_roll < 0.4 ? 2.0 + rng_random(&rng) * 1.5 : (size_roll < 0.8 ? 3.5 + rng_random(&rng) * 3.0 : 6.5 + rng_random(&rng) * 4.5);
    r *= (0.75 + 0.22 * rich)*sqrt(w->factor[WoSeam]);
    /* the dense gold: a core, a rim, patches, or all of a small one */
    dstyle = (int)rng_randint(&rng, 0, 99);
    dstyle = dstyle < 45 ? 0 : (dstyle < 60 ? 1 : (dstyle < 85 ? 2 : 3));
    if (dstyle == 3 && r > 3.5)
        dstyle = 0;
    g.x0 = cx * SEAM_CELL - SEAM7_REACH;
    g.y0 = cy * SEAM_CELL - SEAM7_REACH;
    g.W = g.H = SEAM_CELL + 2 * SEAM7_REACH;
    g.ws = rng_next(&rng);
    g.bx1 = g.by1 = 0;
    g.bx2 = g.by2 = -1;
    g.c = NULL;
    if (!measure) {
        g.c = (uint8_t *)calloc((size_t)g.W * g.H, 1);
        if (g.c == NULL)
            return;
    }
    g7_dir(&rng, &ux, &uy);
    if (kind == SK_VEIN) {
        /* a river-like vein: meanders both ways from its middle, thin, pointy ends, a branch now and then */
        const double len = (18.0 + rng_random(&rng) * 40.0) * rich, wdt = 0.9 + rng_random(&rng) * 0.6;
        const double wig = 0.45 + rng_random(&rng) * 0.5;
        g7_path(&g, &rng, (double)sx + 0.5, (double)sy + 0.5, ux, uy, len * 0.5, 2.0, wdt, 0.3, wig, dense, 1);
        g7_path(&g, &rng, (double)sx + 0.5, (double)sy + 0.5, -ux, -uy, len * 0.5, 2.0, wdt, 0.3, wig, dense, 1);
    } else if (kind == SK_CLUSTER) {
        /* nuggets round a spot */
        const int n = (int)rng_randint(&rng, 3, 7);
        for (i = 0; i < n; i++) {
            double ox, oy, d;
            g7_dir(&rng, &ox, &oy);
            d = (i == 0) ? 0.0 : (2.5 + rng_random(&rng) * 0.9 * r);
            g7_disc(&g, (double)sx + 0.5 + ox * d, (double)sy + 0.5 + oy * d, 0.9 + rng_random(&rng) * 1.1, dense && i == 0);
        }
    } else if (kind == SK_LENS) {
        /* version 6's lens: a bent ellipse with a lumpy edge, perhaps a second lobe */
        struct SeamLobe lobes[2];
        int nl = 1, k;
        lobes[0].sx = sx;
        lobes[0].sy = sy;
        seam_lobe(&rng, SEAM_HALF_LENGTH_MIN + rng_random(&rng) * SEAM_HALF_LENGTH_EXTRA, &lobes[0]);
        if (rng_random(&rng) < SEAM_LOBE_CHANCE) {
            double a2 = lobes[0].a * (0.45 + rng_random(&rng) * 0.35), t = lobes[0].a * (0.5 + rng_random(&rng) * 0.5);
            if (rng_random(&rng) < 0.5)
                t = -t;
            lobes[1].sx = sx + py_round(lobes[0].ux * t);
            lobes[1].sy = sy + py_round(lobes[0].uy * t);
            seam_lobe(&rng, a2, &lobes[1]);
            nl = 2;
        }
        for (k = 0; k < nl; k++) {
            const struct SeamLobe *l = &lobes[k];
            const double a = l->a * rich, bb = l->b * rich;
            const int64_t rr = (int64_t)a + 5;
            int64_t x, y;
            if (measure) {
                g7_box(&g, l->sx - rr, l->sy - rr, l->sx + rr, l->sy + rr);
                continue;
            }
            for (y = max64(l->sy - rr, g.y0); y <= min64(l->sy + rr, g.y0 + g.H - 1); y++)
                for (x = max64(l->sx - rr, g.x0); x <= min64(l->sx + rr, g.x0 + g.W - 1); x++) {
                    const double rx = (double)(x - l->sx), ry = (double)(y - l->sy);
                    const double u = (rx * l->ux + ry * l->uy) / a, v = (ry * l->ux - rx * l->uy) / bb - l->bend * u * u;
                    const double f = u * u + v * v;
                    if (f <= 1.0 + SEAM_EDGE * fbm(g.ws, (double)x / 4.5, (double)y / 4.5, 2))
                        g7_set(&g, x, y, dense && f <= 0.18 + 0.25 * perlin(g.ws ^ 0x5DEECE66DULL, (double)x / 2.9, (double)y / 2.9));
                }
        }
    } else {
        /* a shape of the library, deformed (Form7), sometimes fused with a second smaller one, with bites out of
           its edge */
        struct Form7 fm, f2;
        double bites[3][3];
        int has2 = 0, nbites, bi;
        const uint64_t ws_p = mix64(g.ws + 5);
        int64_t x, y, reach;
        form7_make(&rng, &fm, kind, (double)sx + 0.5, (double)sy + 0.5, r, g.ws);
        reach = (int64_t)(r * fm.aspect * 2.3) + 6;
        if (rng_random(&rng) < 0.25) {
            double ox, oy, d;
            const int k2 = SK_CIRCLE + (int)rng_randint(&rng, 0, SK_LENS - 1 - SK_CIRCLE);
            g7_dir(&rng, &ox, &oy);
            d = r * (0.6 + rng_random(&rng) * 0.6);
            form7_make(&rng, &f2, k2, fm.cx + ox * d, fm.cy + oy * d, r * (0.4 + rng_random(&rng) * 0.4), mix64(g.ws + 9));
            has2 = 1;
            if ((int64_t)(d + f2.r * f2.aspect * 2.3) + 6 > reach)
                reach = (int64_t)(d + f2.r * f2.aspect * 2.3) + 6;
        }
        nbites = (int)rng_randint(&rng, 0, 3);
        for (bi = 0; bi < nbites; bi++) {
            double ox, oy, d;
            g7_dir(&rng, &ox, &oy);
            d = r * (0.7 + rng_random(&rng) * 0.5);
            bites[bi][0] = fm.cx + ox * d;
            bites[bi][1] = fm.cy + oy * d;
            bites[bi][2] = r * (0.25 + rng_random(&rng) * 0.3);
        }
        if (measure)
            g7_box(&g, sx - reach, sy - reach, sx + reach, sy + reach);
        /* (only the slabs of the grid: g7_set takes no others) */
        for (y = max64(sy - reach, g.y0); !measure && y <= min64(sy + reach, g.y0 + g.H - 1); y++)
            for (x = max64(sx - reach, g.x0); x <= min64(sx + reach, g.x0 + g.W - 1); x++) {
                double u, v;
                int in = 0, core = 0, rim = 0;
                if (form7_local(&fm, x, y, &u, &v) && shape_in7(fm.kind, u, v)) {
                    in = 1;
                    core = shape_in7(fm.kind, u * 2.0, v * 2.0);
                    rim = !shape_in7(fm.kind, u * 1.35, v * 1.35);
                } else if (has2) {
                    double u2, v2;
                    if (form7_local(&f2, x, y, &u2, &v2) && shape_in7(f2.kind, u2, v2)) {
                        in = 1;
                        rim = !shape_in7(f2.kind, u2 * 1.35, v2 * 1.35);
                    }
                }
                for (bi = 0; bi < nbites && in; bi++) {
                    const double bx = (double)x + 0.5 - bites[bi][0], by = (double)y + 0.5 - bites[bi][1];
                    if (bx * bx + by * by < bites[bi][2] * bites[bi][2])
                        in = 0;
                }
                if (!in)
                    continue;
                switch (dstyle) {
                case 0: g7_set(&g, x, y, dense && core); break;                                         /* a core */
                case 1: g7_set(&g, x, y, dense && rim); break;                                          /* a rim */
                case 2: g7_set(&g, x, y, dense && perlin(ws_p, (double)x / 2.5, (double)y / 2.5) > 0.3); break; /* patches */
                default: g7_set(&g, x, y, dense); break;                                                /* all of it */
                }
            }
        /* now and then limbs that stretch out and taper */
        if (rng_random(&rng) < (fam == 2 ? 0.12 : (fam == 3 ? 0.15 : 0.28))) {
            const int limbs = (int)rng_randint(&rng, 1, 4);
            for (i = 0; i < limbs; i++) {
                double lx, ly;
                g7_dir(&rng, &lx, &ly);
                g7_path(&g, &rng, (double)sx + 0.5 + lx * r * 0.7, (double)sy + 0.5 + ly * r * 0.7, lx, ly,
                    (3.0 + rng_random(&rng) * 7.0) * rich, 1.5, 0.4 + r * 0.12, 0.3, 0.5, 0, 0);
            }
        }
    }
    if (measure) {
        if (g.bx2 < g.bx1)
            return; /* nothing of it inside its grid */
        e->x0 = g.bx1;
        e->y0 = g.by1;
        e->w = (int)(g.bx2 - g.bx1 + 1);
        e->h = (int)(g.by2 - g.by1 + 1);
        e->stage = SEAM_BOX;
        return;
    }
    /* the box of what was drawn */
    {
        int minx = g.W, miny = g.H, maxx = -1, maxy = -1, gx, gy;
        for (gy = 0; gy < g.H; gy++)
            for (gx = 0; gx < g.W; gx++)
                if (g.c[gy * g.W + gx] != 0) {
                    if (gx < minx) minx = gx;
                    if (gx > maxx) maxx = gx;
                    if (gy < miny) miny = gy;
                    if (gy > maxy) maxy = gy;
                }
        if (maxx >= 0) {
            const int rw = maxx - minx + 1, rh = maxy - miny + 1;
            uint8_t *raw = (uint8_t *)malloc((size_t)rw * rh);
            if (raw != NULL) {
                for (gy = 0; gy < rh; gy++)
                    memcpy(raw + (size_t)gy * rw, g.c + (size_t)(miny + gy) * g.W + minx, (size_t)rw);
                e->x0 = g.x0 + minx;
                e->y0 = g.y0 + miny;
                e->w = rw;
                e->h = rh;
                e->cells = raw;
                e->stage = SEAM_RAW;
            }
        }
        free(g.c);
    }
}

/** Version 7: the next steps of a deposit that is not finished, for a slab inside its box: drawn if it was only
 *  measured, and cut and tested if the slab is inside what was drawn. */
static void seam_settle7(const struct WgWorld *w, struct SeamEntry *e, int64_t x, int64_t y)
{
    if (e->stage == SEAM_BOX) {
        e->w = e->h = 0;
        e->stage = 0;
        seam_build7(w, e->cx, e->cy, e, 0);
    }
    if (e->stage == SEAM_RAW && x >= e->x0 && y >= e->y0 && x < e->x0 + e->w && y < e->y0 + e->h)
        seam_finish7(w, e);
}

/** worldgen.World.seam: builds the seam of square (cx, cy) into e. */
static void seam_build(const struct WgWorld *w, int64_t cx, int64_t cy, struct SeamEntry *e)
{
    struct Rng rng;
    struct SeamLobe lobes[2];
    int64_t sx, sy;
    int nl = 1, dense;
    uint64_t ws;
    double clim[4], crys;
    if (w->version >= 7) {
        seam_build7(w, cx, cy, e, 1);
        return;
    }
    rng.s = hash3(w->s_seam, (uint64_t)cx, (uint64_t)cy);
    if (!(rng_random(&rng) < SEAM_CHANCE))
        return;
    sx = cx * SEAM_CELL + rng_randint(&rng, 0, SEAM_CELL - 1);
    sy = cy * SEAM_CELL + rng_randint(&rng, 0, SEAM_CELL - 1);
    lobes[0].sx = sx;
    lobes[0].sy = sy;
    seam_lobe(&rng, SEAM_HALF_LENGTH_MIN + rng_random(&rng) * SEAM_HALF_LENGTH_EXTRA, &lobes[0]);
    if (rng_random(&rng) < SEAM_LOBE_CHANCE) {
        double a2 = lobes[0].a * (0.45 + rng_random(&rng) * 0.35);
        double t = lobes[0].a * (0.5 + rng_random(&rng) * 0.5);
        if (rng_random(&rng) < 0.5)
            t = -t;
        lobes[1].sx = sx + py_round(lobes[0].ux * t);
        lobes[1].sy = sy + py_round(lobes[0].uy * t);
        seam_lobe(&rng, a2, &lobes[1]);
        nl = 2;
    }
    dense = rng_random(&rng) < SEAM_DENSE_CHANCE;
    ws = rng_next(&rng);
    climate(w, sx, sy, clim);
    crys = (clim[3] - 0.31) / 0.31;
    if (crys < 0.0)
        crys = 0.0;
    if (crys > 1.0)
        crys = 1.0;
    seam_cells(w, lobes, nl, 1.0 + 0.4 * climate_part(-clim[1]) + 0.3 * crys, dense, ws, e);
}

static uint32_t key_hash(int type, int64_t a, int64_t b);

/** The seam of square (cx, cy), from the cache (open addressing, emptied once half full) or built now. */
static struct SeamEntry *seam_get(struct WgWorld *w, int64_t cx, int64_t cy)
{
    uint32_t i = key_hash(WgT_COUNT, cx, cy) & (SEAM_CAP - 1);
    struct SeamEntry *e;
    while (w->seam[i].valid) {
        if (w->seam[i].cx == cx && w->seam[i].cy == cy)
            return &w->seam[i];
        i = (i + 1) & (SEAM_CAP - 1);
    }
    if (w->seam_count >= SEAM_CAP / 2) {
        int k;
        for (k = 0; k < SEAM_CAP; k++)
            free(w->seam[k].cells);
        memset(w->seam, 0, sizeof(struct SeamEntry) * SEAM_CAP);
        w->seam_count = 0;
        w->seam_epoch++; /* (seam_near's pointers are stale now) */
        i = key_hash(WgT_COUNT, cx, cy) & (SEAM_CAP - 1);
    }
    e = &w->seam[i];
    seam_build(w, cx, cy, e);
    e->valid = 1;
    e->cx = cx;
    e->cy = cy;
    w->seam_count++;
    return e;
}

/** worldgen.World.seam_gold: WgS_Gold, WgS_DenseGold or 0 at a world slab, from the seams of the 3x3 squares round
 *  it. */
static int seam_gold(struct WgWorld *w, int64_t x, int64_t y)
{
    int64_t gx = fdiv(x, SEAM_CELL), gy = fdiv(y, SEAM_CELL), cx, cy;
    const int64_t reach = w->version >= 7 ? 2 : 1; /* version 7's seams can be longer (SEAM7_REACH) */
    struct SeamNear *nr = &w->seam_near[(int)(gx & 1) | ((int)(gy & 1) << 1)];
    int found = 0, i;
    /* The squares round a slab are the same for every slab of its square, so their seams are looked up once a square
       and not once a slab (2026-11-13: 25 hash lookups a slab in version 7, 6,400 a chunk). The same seams in the same
       order; a seam is only ever built by seam_get, here or below. When the cache is emptied while they are fetched
       (the test's tiny caches hold fewer than 25) nothing is kept and the slab is done one square at a time. */
    if (!(nr->ok && nr->gx == gx && nr->gy == gy && nr->epoch == w->seam_epoch)) {
        const uint32_t epoch = w->seam_epoch;
        int n = 0;
        nr->ok = 0;
        for (cy = gy - reach; cy <= gy + reach; cy++)
            for (cx = gx - reach; cx <= gx + reach; cx++)
            {
                struct SeamEntry *e = seam_get(w, cx, cy);
                /* Even the initial, conservative box cannot reach this
                   square. Keep lookup order and tiny-cache fallback intact. */
                if (e->w && e->x0 < (gx+1)*SEAM_CELL && e->y0 < (gy+1)*SEAM_CELL &&
                    e->x0 + e->w > gx*SEAM_CELL && e->y0 + e->h > gy*SEAM_CELL)
                    nr->e[n++] = e;
            }
        if (w->seam_epoch == epoch) {
            nr->ok = 1;
            nr->n = (uint8_t)n;
            nr->gx = gx;
            nr->gy = gy;
            nr->epoch = epoch;
        }
    }
    if (nr->ok) {
        for (i = 0; i < nr->n; i++) {
            struct SeamEntry *e = nr->e[i];
            int k;
            if (e->w == 0 || x < e->x0 || y < e->y0 || x >= e->x0 + e->w || y >= e->y0 + e->h)
                continue;
            if (e->stage != 0) {
                seam_settle7(w, e, x, y);
                if (e->stage != 0 || e->w == 0 || x < e->x0 || y < e->y0 || x >= e->x0 + e->w || y >= e->y0 + e->h)
                    continue;
            }
            k = e->cells[(y - e->y0) * e->w + (x - e->x0)];
            if (k == WgS_DenseGold)
                return WgS_DenseGold;
            if (k != 0)
                found = WgS_Gold;
        }
        return found;
    }
    for (cy = gy - reach; cy <= gy + reach; cy++)
        for (cx = gx - reach; cx <= gx + reach; cx++) {
            struct SeamEntry *e = seam_get(w, cx, cy);
            int k;
            if (e->w == 0 || x < e->x0 || y < e->y0 || x >= e->x0 + e->w || y >= e->y0 + e->h)
                continue;
            if (e->stage != 0) {
                /* version 7: the slab is inside what the deposit could cover: now it is worked out as far as needed */
                seam_settle7(w, e, x, y);
                if (e->stage != 0 || e->w == 0 || x < e->x0 || y < e->y0 || x >= e->x0 + e->w || y >= e->y0 + e->h)
                    continue;
            }
            k = e->cells[(y - e->y0) * e->w + (x - e->x0)];
            if (k == WgS_DenseGold)
                return WgS_DenseGold;
            if (k != 0)
                found = WgS_Gold;
        }
    return found;
}

/** worldgen.World.terrain(x, y, clim): the gold seams (stage 3) over the base terrain. */
static uint8_t terrain(struct WgWorld *w, int64_t xi, int64_t yi, const double *clim)
{
    int g = seam_gold(w, xi, yi);
    if (g != 0)
        return (uint8_t)g;
    return terrain_base(w, xi, yi, clim);
}

/** Version 7's slab: the gold seams over the ground; none in Dead Man's Land. */
static uint8_t terrain7(struct WgWorld *w, int64_t xi, int64_t yi, const struct Clim7 *c)
{
    int g;
    if (c->special == WgB_DeadMans)
        return WgS_Earth;
    g = seam_gold(w, xi, yi);
    if (g != 0)
        return (uint8_t)g;
    return ground7_memo(w, xi, yi, c);
}

/** Python's list[i] = v for a list of 256: a negative index counts from the end; past the end Python raises
 *  IndexError (only possible for the gem cells of a Crystal chunk), so it is skipped here. */
/** worldgen.World.place_gems */
static void place_gems(const struct WgWorld *w, struct WgChunk *ch, int64_t cx0, int64_t cy0)
{
    struct Rng rng;
    double roll;
    int64_t lx, ly, extra, i;
    int cells[MAX_GEM_CELLS][2], n = 1, d, k, tries = 1, biome = ch->biomes[8 * WG_CHUNK + 8];
    rng.s = hash3(w->s_gems, (uint64_t)(int64_t)ch->cx, (uint64_t)(int64_t)ch->cy);
    roll = rng_random(&rng);
    lx = rng_randint(&rng, 3, 12);
    ly = rng_randint(&rng, 3, 12);
    if (roll >= biome_gem_chance[biome]*w->factor[WoGems])
        return;
    if (hypot_int(cx0 + 8 - START_X, cy0 + 8 - START_Y) < 48)
        return;
    /* on open earth you can reach only (never inside rock) */
    while (ch->slabs[ly * WG_CHUNK + lx] != WgS_Earth || !reachable(w, cx0 + lx, cy0 + ly)) {
        if (tries >= GEMS_TRIES)
            return;
        lx = rng_randint(&rng, 3, 12);
        ly = rng_randint(&rng, 3, 12);
        tries++;
    }
    cells[0][0] = (int)lx;
    cells[0][1] = (int)ly;
    extra = rng_randint(&rng, 0, biome_gem_extra[biome] ? wg_value(&w->options,WoCluster)-1 : 0);
    for (i = 0; i < extra; i++) {
        int c = (int)rng_randint(&rng, 0, n - 1), nx, ny, found = 0;
        d = (int)rng_randint(&rng, 0, 3);
        nx = cells[c][0] + dir_x[d];
        ny = cells[c][1] + dir_y[d];
        if ((nx < 0) || (nx >= WG_CHUNK) || (ny < 0) || (ny >= WG_CHUNK))
            continue; /* the cluster stays in the chunk */
        for (k = 0; k < n; k++)
            if (cells[k][0] == nx && cells[k][1] == ny)
                found = 1;
        if (!found && ch->slabs[ny * WG_CHUNK + nx] == WgS_Earth) { /* and on earth */
            cells[n][0] = nx;
            cells[n][1] = ny;
            n++;
        }
    }
    /* A cluster may straddle the boundary. Keep the same rolls on the outer side. */
    for (k = 0; k < n; k++) {
        const int x = cells[k][0], y = cells[k][1];
        if (w->version >= WG_GEM_CIRCLES_VERSION && !w->defer_gem_end && !wg_gems_allowed(&w->options,
            wg_circle(&w->options, hypot_int(cx0 + x - START_X, cy0 + y - START_Y))))
            continue;
        ch->slabs[y * WG_CHUNK + x] = WgS_Gems;
    }
}

/******************************************************************************/
/* Structure layouts (worldgen.Builder and the build_* functions)             */
/******************************************************************************/

struct Builder {
    struct Layout *lay;
    int64_t ox, oy;
    int64_t bx1, by1, bx2, by2;
    int side;
    int owner;               /* Structure.owner as a WgOwner */
    struct Rng rng;
    double distance;
    uint64_t seed;
    int biome;               /* Builder.biome */
};

static int is_owned_floor(int slab)
{
    switch (slab) {
    case WgS_Claimed: case WgS_Heart: case WgS_Portal: case WgS_Treasury: case WgS_Lair: case WgS_Hatchery:
    case WgS_Training: case WgS_Library:
        return 1;
    default:
        return 0;
    }
}

static int keeps_owner(int slab)
{
    return is_owned_floor(slab) || slab == WgS_Wall || slab == WgS_DoorWood || slab == WgS_DoorBrace;
}

static int b_inside(const struct Builder *b, int64_t x, int64_t y)
{
    return b->bx1 <= x && x <= b->bx2 && b->by1 <= y && y <= b->by2;
}

static size_t b_index(const struct Builder *b, int64_t x, int64_t y)
{
    return (size_t)((y - b->by1) * b->side + (x - b->bx1));
}

static void b_set(struct Builder *b, int64_t x, int64_t y, int slab, int owner)
{
    size_t i;
    if (!b_inside(b, x, y))
        return; /* Builder.clipped */
    i = b_index(b, x, y);
    b->lay->op[i] = OP_SET;
    b->lay->slab[i] = (uint8_t)slab;
    b->lay->own[i] = (uint8_t)(keeps_owner(slab) ? owner : WgO_Neutral);
}

static int b_is_set(const struct Builder *b, int64_t x, int64_t y)
{
    return b_inside(b, x, y) && b->lay->op[b_index(b, x, y)] == OP_SET;
}

static void b_soft(struct Builder *b, int64_t x, int64_t y)
{
    if (b_inside(b, x, y)) {
        size_t i = b_index(b, x, y);
        if (b->lay->op[i] == OP_NONE)
            b->lay->op[i] = OP_SOFT;
    }
}

static void b_rect(struct Builder *b, int64_t xa, int64_t ya, int64_t xb, int64_t yb, int slab, int owner)
{
    int64_t x, y;
    for (y = min64(ya, yb); y <= max64(ya, yb); y++)
        for (x = min64(xa, xb); x <= max64(xa, xb); x++)
            b_set(b, x, y, slab, owner);
}

enum { BLOB_SOFT, BLOB_SEAM, BLOB_PATH, BLOB_RING };

/** Builder.blob with the callbacks used by worldgen.py: soft, gold_seam's put, set PATH, the hoard ring. */
static void b_blob(struct Builder *b, int64_t cx, int64_t cy, double r, double jitter, int mode, double dense)
{
    uint64_t s = hash4(b->seed, (uint64_t)cx, (uint64_t)cy, (uint64_t)(int64_t)(r * 16.0));
    double reach = r + fabs(jitter);
    int64_t rr = (int64_t)ceil(reach) + 1, x, y;
    for (y = cy - rr; y <= cy + rr; y++)
        for (x = cx - rr; x <= cx + rr; x++) {
            int64_t dx = x - cx, dy = y - cy;
            double d = sqrt((double)(dx * dx + dy * dy)); /* math.hypot, exact for small integers */
            double a, lim;
            int slab;
            if (d > reach)
                continue;
            a = atan2((double)dy, (double)dx);
            lim = r + jitter * perlin(s, cos(a) * 1.3 + 3.1, sin(a) * 1.3 + 7.7);
            if (!(d <= lim))
                continue;
            switch (mode) {
            case BLOB_SOFT:
                b_soft(b, x, y);
                break;
            case BLOB_SEAM:
                if (!b_is_set(b, x, y)) {
                    slab = (d < r * 0.45 && rng_chance(&b->rng, dense)) ? WgS_DenseGold : WgS_Gold;
                    b_set(b, x, y, slab, WgO_Neutral);
                }
                break;
            case BLOB_PATH:
                b_set(b, x, y, WgS_Path, WgO_Neutral);
                break;
            default: /* BLOB_RING */
                if (!b_is_set(b, x, y)) {
                    slab = rng_chance(&b->rng, 0.2) ? WgS_DenseGold : WgS_Gold;
                    b_set(b, x, y, slab, WgO_Neutral);
                }
                break;
            }
        }
}

static void b_soft_line(struct Builder *b, int64_t xa, int64_t ya, int64_t xb, int64_t yb, int hw)
{
    int64_t n = max64(max64(abs64(xb - xa), abs64(yb - ya)), 1), i, x, y, dx, dy;
    for (i = 0; i <= n; i++) {
        x = py_round((double)xa + (double)((xb - xa) * i) / (double)n);
        y = py_round((double)ya + (double)((yb - ya) * i) / (double)n);
        for (dy = -hw; dy <= hw; dy++)
            for (dx = -hw; dx <= hw; dx++)
                b_soft(b, x + dx, y + dy);
    }
}

static int in_keep(int64_t (*keep)[2], int nkeep, int64_t x, int64_t y)
{
    int k;
    for (k = 0; k < nkeep; k++)
        if (keep[k][0] == x && keep[k][1] == y)
            return 1;
    return 0;
}

/** Builder.fortify. The result does not depend on the order the floor cells are visited in:
 *  walls only go on cells that are not set, and walls are not floor. */
static void b_fortify(struct Builder *b, int owner, int64_t (*keep)[2], int nkeep)
{
    struct Layout *L = b->lay;
    int gx, gy, k;
    int64_t dx, dy;
    for (gy = 0; gy < b->side; gy++)
        for (gx = 0; gx < b->side; gx++) {
            size_t i = (size_t)gy * (size_t)b->side + (size_t)gx;
            int64_t x = b->bx1 + gx, y = b->by1 + gy;
            if (L->op[i] != OP_SET || L->own[i] != owner || !is_owned_floor(L->slab[i]))
                continue;
            for (dy = -1; dy <= 1; dy++)
                for (dx = -1; dx <= 1; dx++)
                    if (!in_keep(keep, nkeep, x + dx, y + dy) && !b_is_set(b, x + dx, y + dy))
                        b_set(b, x + dx, y + dy, WgS_Wall, owner);
        }
    for (k = 0; k < nkeep; k++)
        b_soft(b, keep[k][0], keep[k][1]);
}

static void b_thing(struct Builder *b, int is_creature, const char *name, int64_t x, int64_t y, int owner,
                    int64_t level, int has_gate)
{
    struct LThing *t;
    if (!b_inside(b, x, y))
        return; /* Builder.clipped */
    if (b->lay->nthings >= MAX_LTHINGS) {
        b->lay->overflow = 1;
        return;
    }
    t = &b->lay->things[b->lay->nthings++];
    t->is_creature = (uint8_t)is_creature;
    t->name = name;
    t->owner = (uint8_t)owner;
    t->level = (uint8_t)(is_creature ? max64(1, min64(10, level)) : 0);
    t->has_gate = (uint8_t)has_gate;
    t->sx = x;
    t->sy = y;
    t->x = (double)(x * 3) + 1.5;
    t->y = (double)(y * 3) + 1.5;
}

static void b_creature(struct Builder *b, const char *name, int64_t x, int64_t y, int owner, int64_t level)
{
    b_thing(b, 1, name, x, y, owner, level, 0);
}

static void b_obj(struct Builder *b, const char *name, int64_t x, int64_t y, int owner)
{
    b_thing(b, 0, name, x, y, owner, 0, 0);
}

static void b_heart_room(struct Builder *b, int owner)
{
    b_rect(b, b->ox - 2, b->oy - 2, b->ox + 2, b->oy + 2, WgS_Claimed, owner);
    b_rect(b, b->ox - 1, b->oy - 1, b->ox + 1, b->oy + 1, WgS_Heart, owner);
}

static void b_corridor(struct Builder *b, int d, int64_t a1, int64_t a2, int owner)
{
    int64_t a;
    for (a = a1; a <= a2; a++)
        b_set(b, b->ox + dir_x[d] * a, b->oy + dir_y[d] * a, WgS_Claimed, owner);
}

/** Builder.arm_room; the cells go to cells[] when it is not NULL (at most depth * width). */
static int b_arm_room(struct Builder *b, int d, int64_t start, int depth, int width, int slab, int owner,
                      int64_t (*cells)[2])
{
    int64_t px = -dir_y[d], py = dir_x[d], a, p;
    int n = 0;
    for (a = start; a < start + depth; a++)
        for (p = -(width / 2); p < width - width / 2; p++) {
            int64_t x = b->ox + dir_x[d] * a + px * p, y = b->oy + dir_y[d] * a + py * p;
            b_set(b, x, y, slab, owner);
            if (cells != NULL) {
                cells[n][0] = x;
                cells[n][1] = y;
            }
            n++;
        }
    return n;
}

static void b_gold_seam(struct Builder *b, int64_t cx, int64_t cy, double r, double dense)
{
    b_blob(b, cx, cy, r, r * 0.35, BLOB_SEAM, dense);
}

static int64_t level_for(double distance, int per, int cap)
{
    return max64(1, min64(cap, 1 + (int64_t)(distance / (double)per)));
}

static int make_pool(const struct Weighted *src, int n, double distance, const char **names, int *weights)
{
    int i, k = 0;
    for (i = 0; i < n; i++)
        if (distance >= (double)src[i].min_dist) {
            names[k] = src[i].name;
            weights[k] = src[i].weight;
            k++;
        }
    return k;
}

static int biome_mult(int biome, const char *name)
{
    int i;
    for (i = 0; i < COUNT_OF(biome_creatures); i++)
        if (biome_creatures[i].biome == biome && strcmp(biome_creatures[i].name, name) == 0)
            return biome_creatures[i].mult;
    return 1;
}

/** worldgen._biome_pool: weights times the biome's multipliers, then the biome's extra creatures. */
static int make_biome_pool(const struct Weighted *src, int n, double distance, int biome, const char **names,
                           int *weights)
{
    int i, k = make_pool(src, n, distance, names, weights);
    for (i = 0; i < k; i++)
        weights[i] *= biome_mult(biome, names[i]);
    for (i = 0; i < COUNT_OF(biome_extra_creatures); i++) {
        const struct Weighted *e = &biome_extra_creatures[i].w;
        if (biome_extra_creatures[i].biome == biome && distance >= (double)e->min_dist) {
            names[k] = e->name;
            weights[k] = e->weight * biome_mult(biome, e->name);
            k++;
        }
    }
    return k;
}

/** Counter(): one more of name, keeping the order names first came in. */
static void ref_count(struct WgStructRef *ref, const char *name)
{
    int i;
    for (i = 0; i < ref->creature_kinds; i++)
        if (strcmp(ref->creatures[i].name, name) == 0) {
            ref->creatures[i].count++;
            return;
        }
    if (ref->creature_kinds < WG_MAX_REF_CREATURES) {
        strncpy(ref->creatures[i].name, name, WG_NAME_LEN - 1);
        ref->creatures[i].count = 1;
        ref->creature_kinds++;
    }
}

static void build_start(struct Builder *b, const struct WgOptions *o)
{
    static const int64_t imps[13][2] = {{-2, -2}, {2, -2}, {-2, 2}, {2, 2}, {0, -3}, {3, 0}, {0, 3}, {-3, 0},
        {0, -2}, {-2, 0}, {2, 0}, {0, 2}, {1, 2}};
    /* worldgen.build_start: the seams stay in the +x/+y quarter; the one whose sector the portal's arm
     * crosses (east or south) moves to the diagonal */
    int los[2] = {-15, 65}, spans[2] = {40, 40}, pd;
    struct Rng *rng = &b->rng;
    const int64_t ox = b->ox, oy = b->oy;
    const int me = WgO_Player;
    int64_t dist, px, py, gc, gx, gy;
    double ga, gr, ca, sa, gd;
    int i;
    /* a 7x7 square of claimed floor round the 3x3 heart, fully walled in (the keeper digs a way out through their
     * own wall); 8 imps round the heart (2026-11-08) */
    const int radius=wg_value(o,WoDungeon), treasury=wg_value(o,WoTreasury);
    b_rect(b, ox-radius, oy-radius, ox+radius, oy+radius, WgS_Claimed, me);
    if (treasury)
        b_rect(b, ox-radius, oy-radius, ox-radius+treasury-1, oy-radius+treasury-1, WgS_Treasury, me);
    b_rect(b, ox - 1, oy - 1, ox + 1, oy + 1, WgS_Heart, me);
    b_fortify(b, me, NULL, 0);
    for (i = 0; i < wg_value(o,WoImps); i++)
        b_creature(b, "IMP", ox + imps[i][0], oy + imps[i][1], me, 1);
    /* the portal: straight out from the heart in one of the four directions, 8-14 slabs away (3-9 slabs of earth
     * between the dungeon's wall and the portal) */
    pd = (int)rng_randint(rng, 0, 3);
    dist = rng_randint(rng, 8, 14);
    if (wg_value(o,WoPortalDist)) dist=wg_value(o,WoPortalDist);
    if (dist<radius+5) dist=radius+5;
    px = ox + dir_x[pd] * dist;
    py = oy + dir_y[pd] * dist;
    b_rect(b, px - 2, py - 2, px + 2, py + 2, WgS_Path, WgO_Neutral);
    b_rect(b, px - 1, py - 1, px + 1, py + 1, WgS_Portal, WgO_Neutral);
    b_soft_line(b, ox, oy, px, py, 1);
    if (pd == 1) {        /* east */
        los[0] = 30;
        spans[0] = 20;
    } else if (pd == 2) { /* south */
        los[1] = 40;
        spans[1] = 20;
    }
    for (i = 0; i < 2 && b->biome != WgB_DeadMans && wg_value(o,WoStartSeams) && wg_value(o,WoGold); i++) {
        ga = ((double)los[i] + rng_random(rng) * (double)spans[i]) * deg_to_rad;
        gc = rng_randint(rng, START_GOLD_FREE + 5, START_GOLD_FREE + 6);
        ca = cos(ga);
        sa = sin(ga);
        gd = (double)gc / (fabs(ca) > fabs(sa) ? fabs(ca) : fabs(sa));
        gx = ox + py_round(ca * gd);
        gy = oy + py_round(sa * gd);
        gr = (2.8 + rng_random(rng) * 0.6)*sqrt(wg_value(o,WoStartSeams)/100.0);
        b_gold_seam(b, gx, gy, gr, 0.0);
        b_soft_line(b, ox, oy, gx, gy, 1);
    }
    b_blob(b, ox, oy, 14.0, 3.0, BLOB_SOFT, 0.0);
    b->lay->ref.heart_x = ox;
    b->lay->ref.heart_y = oy;
    b->lay->ref.portal_x = px;
    b->lay->ref.portal_y = py;
}

static void room_size(int room, int *depth, int *width)
{
    switch (room) {
    case WgS_Lair: *depth = 4; *width = 5; break;
    case WgS_Library: *depth = 3; *width = 3; break;
    default: *depth = 3; *width = 4; break; /* hatchery, treasury, training */
    }
}

/* A bent approach still lands at the centre of the room. Keeping the
 * outer end on its original axis also keeps the portal and mine reachable. */
static void keeper_approach(struct Builder *b, int d, int length, int bend)
{
    if (!bend) {
        b_corridor(b,d,3,2+length,b->owner);
        return;
    }
    const int dx=dir_x[d], dy=dir_y[d];
    const int64_t x=b->ox+3*dx, y=b->oy+3*dy;
    const int64_t u=x+(length-1)*dx, v=y+(length-1)*dy;
    for (int i=0; i<length; ++i)
        b_set(b,x+i*dx-bend*dy,y+i*dy+bend*dx,WgS_Claimed,b->owner);
    for (int i=0; i!=bend; i+=bend<0 ? -1 : 1) {
        b_set(b,x-i*dy,y+i*dx,WgS_Claimed,b->owner);
        b_set(b,u-i*dy,v+i*dx,WgS_Claimed,b->owner);
    }
}

/* Join adjacent wings outside the Heart chamber. Leave the functional room
 * tiles intact, including the lair cells reserved for the initial residents. */
static void keeper_link(struct Builder *b, int d, const int64_t *far)
{
    const int next=(d+1)%4;
    for (int k=0; k<2; ++k) {
        const int a=k ? next : d, v=k ? d : next;
        const int64_t x=b->ox+dir_x[a]*(far[a]-2), y=b->oy+dir_y[a]*(far[a]-2);
        for (int i=1; i<=far[v]-2; ++i) {
            const int64_t px=x+i*dir_x[v], py=y+i*dir_y[v];
            if (!b_is_set(b,px,py)) b_set(b,px,py,WgS_Claimed,b->owner);
        }
    }
}

/* Four room nodes plus the Heart. Bits 0..3 are radial passages, 4..7
 * link consecutive wings. Pick a spanning tree and optional shortcuts.
 * A far wing can now be entered through its neighbours alone. */
static unsigned keeper_routes(struct Rng *routes)
{
    unsigned reached=0,links=0;
    while (reached!=15)
    {
        int choices[8],count=0;
        for (int i=0;i<4;i++)
        {
            if (!(reached&(1u<<i))) choices[count++]=i;
            if (((reached>>i)^(reached>>((i+1)%4)))&1) choices[count++]=i+4;
        }
        int edge=choices[rng_randint(routes,0,count-1)];
        links|=1u<<edge;
        reached|=1u<<(edge%4);
        if (edge>=4) reached|=1u<<((edge+1)%4);
    }
    for (int i=0;i<8;i++)
        if (rng_randint(routes,0,4)==0) links|=1u<<i;
    return links;
}

static void build_keeper(struct Builder *b, int version)
{
    static const int64_t imp_spots[6][2] = {{-2, -2}, {2, -2}, {-2, 2}, {2, 2}, {0, -2}, {0, 2}};
    struct Rng *rng = &b->rng;
    struct WgStructRef *ref = &b->lay->ref;
    const int64_t ox = b->ox, oy = b->oy;
    const int me = b->owner;
    int rooms[4], dirs[4] = {D_N, D_E, D_S, D_W}, arm_room[4], others[3], nothers = 0;
    int64_t arm_far[4], lair_cells[4 * 5][2], keep[2][2], spots[6][2];
    int64_t far, plen, pcx, pcy, gcx, gcy, count, lvl, nimps;
    const char *pool_names[16];
    int pool_w[16], npool, nlair = 0, k, i;

    /* A separate roll preserves the choice of rooms and the starting army. */
    const int organic=version>=WG_BLEND_VERSION;
    struct Rng routes={hash2(b->seed,0x57415244ULL)};
    const unsigned links=organic ? keeper_routes(&routes) : 15;
    b_heart_room(b, me);
    rooms[0] = WgS_Lair;
    rooms[1] = WgS_Hatchery;
    rooms[2] = WgS_Treasury;
    rooms[3] = rng_randint(rng, 0, 1) == 0 ? WgS_Training : WgS_Library;
    rng_shuffle(rng, dirs, 4, sizeof dirs[0]);
    for (k = 0; k < 4; k++) {
        int d = dirs[k], room = rooms[k], depth, width;
        int64_t length = rng_randint(rng, 3, 4), start;
        if (organic) length+=rng_randint(&routes,0,6);
        if (links&(1u<<d))
        {
            const int turn=organic ? (int)rng_randint(&routes,-2,2) : 0;
            keeper_approach(b,d,(int)length,turn);
        }
        room_size(room, &depth, &width);
        if (room == WgS_Lair && b->distance > 400)
            width = 5;
        start = 3 + length;
        if (room == WgS_Lair) {
            nlair = b_arm_room(b, d, start, depth, width, room, me, lair_cells);
        } else {
            b_arm_room(b, d, start, depth, width, room, me, NULL);
        }
        arm_room[d] = room;
        arm_far[d] = start + depth;
    }
    for (int d=0;d<4;d++)
        if (links&(16u<<d)) keeper_link(b,d,arm_far);
    for (k = 0; k < 4; k++)
        if (arm_room[dirs[k]] != WgS_Lair)
            others[nothers++] = dirs[k];
    /* portal */
    far = arm_far[others[0]];
    plen = rng_randint(rng, 2, 4);
    b_corridor(b, others[0], far, far + plen - 1, me);
    pcx = ox + dir_x[others[0]] * (far + plen + 1);
    pcy = oy + dir_y[others[0]] * (far + plen + 1);
    b_rect(b, pcx - 1, pcy - 1, pcx + 1, pcy + 1, WgS_Portal, me);
    /* gold */
    far = arm_far[others[1]];
    b_corridor(b, others[1], far, far, me);
    keep[0][0] = ox + dir_x[others[1]] * (far + 1);
    keep[0][1] = oy + dir_y[others[1]] * (far + 1);
    gcx = ox + dir_x[others[1]] * (far + 4);
    gcy = oy + dir_y[others[1]] * (far + 4);
    b_gold_seam(b, gcx, gcy, 2.3, 0.3);
    b_soft_line(b, keep[0][0], keep[0][1], gcx, gcy, 1);
    /* second way out */
    far = arm_far[others[2]];
    b_corridor(b, others[2], far, far, me);
    keep[1][0] = ox + dir_x[others[2]] * (far + 1);
    keep[1][1] = oy + dir_y[others[2]] * (far + 1);
    b_fortify(b, me, keep, 2);
    /* imps on the heart ring */
    memcpy(spots, imp_spots, sizeof spots);
    rng_shuffle(rng, spots, 6, sizeof spots[0]);
    nimps = rng_randint(rng, 4, 6);
    for (i = 0; i < nimps; i++)
        b_creature(b, "IMP", ox + spots[i][0], oy + spots[i][1], me, 1);
    /* creatures in the lair */
    rng_shuffle(rng, lair_cells, nlair, sizeof lair_cells[0]);
    count = min64(min64(nlair, 4 + (int64_t)(b->distance / 150.0) + rng_randint(rng, 0, 2)), 12);
    npool = make_biome_pool(keeper_creatures, COUNT_OF(keeper_creatures), b->distance, b->biome, pool_names,
                            pool_w);
    lvl = level_for(b->distance, 200, 6);
    for (i = 0; i < count; i++) {
        const char *name = pool_names[rng_weighted(rng, pool_w, npool)];
        ref_count(ref, name);
        b_creature(b, name, lair_cells[i][0], lair_cells[i][1], me, lvl + rng_randint(rng, 0, 1));
    }
    b_blob(b, ox, oy, 17.0, 3.0, BLOB_SOFT, 0.0);
    ref->heart_x = ox;
    ref->heart_y = oy;
    ref->portal_x = pcx;
    ref->portal_y = pcy;
    ref->gold_x = gcx;
    ref->gold_y = gcy;
    for (k = 0; k < 4; k++)
        ref->rooms[k] = (uint8_t)arm_room[k];
    ref->threat_radius = (int32_t)rng_randint(rng, 36, 56);
    ref->money = (int32_t)(2000 + 500 * min64(6, (int64_t)(b->distance / 150.0)));
}

/******************************************************************************/
/* Rival pairs (generator version 9 on, 2026-11-25). The user: "2 Enemy Keepers are interlocked in a battle of
 * attrition. Their Dungeon are connected through a battlefield [...] of constant battles." Two keeper dungeons face
 * each other along a line through the structure's origin (west-east or north-south), their hearts 68-80 slabs apart.
 * Between them, from 14 slabs in front of each heart, lies the battlefield (nobody's ground), reached from each
 * dungeon's Training Room by a claimed war road 3 slabs wide. The battlefield is point-symmetric about the origin (a
 * slab a along and p across the line has its twin at -a, -p), and the two dungeons are each other's mirror image,
 * with the same creatures (first run, 2026-11-25: kinds rolled for each side alone made one army half again as
 * strong as the other, which then held 459 of the battlefield's 469 slabs): neither side starts ahead. Each
 * dungeon's portal lies behind it and its gold to one side, away from the other. A keeper's slabs and things stay
 * 14+ slabs from the middle, so no chunk ever holds both keepers. */
#define RIVAL_HALF_MIN 34      /* slabs from the middle to each heart */
#define RIVAL_HALF_MAX 40
#define RIVAL_FIELD_GAP 14     /* slabs from a heart to its end of the battlefield */
#define RIVAL_BOX 24           /* each keeper's own box reaches this far round its heart, as a keeper's does */
#define RIVAL_OWNER_B 4        /* layout owner of the second keeper's slabs and things (WgO_Keeper in a chunk) */

static const char *const field_names[WgF_COUNT] = {"the Killing Field", "the Lava Moats", "the Burning Isle",
    "the Drowned Ford", "the Narrows", "the Broken Hall"};

struct RivalFrame {
    int64_t ox, oy;
    int ns;                    /* 1: the hearts lie north and south of the middle; 0: west and east */
    int kind;                  /* WgField */
    int64_t L, W;              /* the field's half length and half width */
    uint64_t s;                /* noise seed of its sides */
    int64_t m, t;              /* moats: from m to m + t - 1 slabs out (each half has one) */
    int64_t cross[2];          /* moats: the crossings' middles across the line (the a > 0 half; twins at -p) */
    int ncross;
    int64_t r1, r2;            /* island: its radius; the lava ring's outer edge along the line */
    int64_t bw, b0[2];         /* island: the bridges' width and first slab across the line (the a > 0 half) */
    int nb;
    int64_t ford_h, ford_p;    /* ford: the water's half width along the line; the fords' middles at +-ford_p */
    int64_t pass;              /* narrows: the pass's half width at the middle (1 or 2: 3 or 5 slabs) */
    int64_t pil[12][3];        /* pillars (rock) or mounds (earth): a, p, size (the a > 0 half; twins at -a, -p) */
    int npil;
};

/** The world slab of (a along the line, p across it). */
static void rv_xy(const struct RivalFrame *f, int64_t a, int64_t p, int64_t *x, int64_t *y)
{
    *x = f->ns ? f->ox + p : f->ox + a;
    *y = f->ns ? f->oy + a : f->oy + p;
}

/** The arena's half length along the line (its half width is f->W): the open middle of the battlefield. */
static int64_t rv_arena(const struct RivalFrame *f)
{
    if (f->kind == WgF_Island)
        return f->r2 + 2;
    return (f->L * 3) / 5;
}

/** Is the folded slab (ua >= 0) in the battlefield's open ground: the arena (an ellipse with a lumpy edge) or a road 3
 *  slabs wide winding from it to the war road (the user, 2026-11-25: the battlefield's big squares "looks unnatural")? */
static int rv_open(const struct RivalFrame *f, int64_t ua, int64_t up)
{
    const int64_t A = rv_arena(f), W = (f->kind == WgF_Island) ? f->r2 + 2 : f->W;
    const double x = (double)ua / (double)A, y = (double)up / (double)W;
    const double th = atan2(y, x), rad = 1.0 + 0.16 * perlin(f->s, cos(th) * 1.5 + 11.0, sin(th) * 1.5 + 5.0);
    int64_t c, hw;
    if (x * x + y * y <= rad * rad)
        return 1;
    if (ua < (A * 3) / 4 || ua > f->L)
        return 0;
    /* the road: its middle winds a little, straight for the last slabs (the war road meets it there); an island\x27s
       bridges go on as its roads, as wide */
    c = (ua >= f->L - 4) ? 0 : py_round(1.5 * perlin(f->s, (double)ua * 0.18, 2.7));
    hw = 1;
    if (f->kind == WgF_Island) {
        c = 0;
        hw = (f->nb == 1) ? f->bw / 2 : 3;
        if (ua > A + 3)
            hw = 1;
    }
    return up >= c - hw && up <= c + hw;
}

/** The battlefield's slab at (a, p), or -1 outside it. */
static int rv_slab(const struct RivalFrame *f, int64_t a, int64_t p)
{
    int64_t ua = a, up = p, wn;
    int k;
    if (a < -f->L || a > f->L)
        return -1;
    if (a < 0 || (a == 0 && p < 0)) {
        ua = -a; /* its twin on the a >= 0 half */
        up = -p;
    }
    if (f->kind == WgF_Narrows) {
        /* dirt that pinches to the pass in the middle and to the roads at the ends, lava pits beside the pass */
        wn = f->pass + py_round((double)(f->W - f->pass) * 0.8 * sin(3.14159265358979 * (double)ua / (double)f->L) +
                                0.8 * perlin(f->s, (double)ua * 0.25, up >= 0 ? 4.4 : 8.8));
        if (wn < f->pass)
            wn = f->pass;
        if (up <= wn && up >= -wn)
            return WgS_Path;
        if (ua < f->L / 3 && up <= wn + 2 && up >= -wn - 2)
            return WgS_Lava;
        return -1;
    }
    if (!rv_open(f, ua, up))
        return -1;
    switch (f->kind) {
    case WgF_Moats:
        if (ua >= f->m && ua < f->m + f->t) {
            for (k = 0; k < f->ncross; k++)
                if (up >= f->cross[k] - 1 && up <= f->cross[k] + 1)
                    return WgS_Path;
            return WgS_Lava;
        }
        return WgS_Path;
    case WgF_Island:
        if (ua > f->r2 || ua * ua + up * up < f->r1 * f->r1)
            return WgS_Path;
        for (k = 0; k < f->nb; k++)
            if (ua >= 1 && up >= f->b0[k] && up < f->b0[k] + f->bw)
                return WgS_Path;
        return WgS_Lava;
    case WgF_Ford:
        if (ua <= f->ford_h && !(up >= f->ford_p - 1 && up <= f->ford_p + 1) && !(up >= -f->ford_p - 1 && up <= -f->ford_p + 1))
            return WgS_Water;
        return WgS_Path;
    default: /* the Killing Field (mounds of earth), the Broken Hall (pillars of rock) */
        for (k = 0; k < f->npil; k++)
            if (ua >= f->pil[k][0] && ua < f->pil[k][0] + f->pil[k][2] && up >= f->pil[k][1] && up < f->pil[k][1] + f->pil[k][2])
                return f->kind == WgF_Pillars ? WgS_Rock : WgS_Earth;
        return WgS_Path;
    }
}

/** One keeper's dungeon of a rival pair, facing the battlefield (front). The layout comes from b->rng (both sides
 *  are given the same state: mirror images); the creatures' kinds from kinds. */
static void rv_side(struct Builder *b, int owner, int64_t hx, int64_t hy, int front, struct Rng *kinds, int64_t count,
                    int64_t lvl, struct WgStructRef *ref)
{
    static const int64_t imp_spots[6][2] = {{-2, -2}, {2, -2}, {-2, 2}, {2, 2}, {0, -2}, {0, 2}};
    struct Rng *rng = &b->rng;
    const int back = (front + 2) % 4;
    int arm_room[4], lair_d, store_d, r_back, k, i, nlair = 0, npool;
    int64_t arm_far[4], lair_cells[4 * 5][2], keep[1][2], spots[6][2];
    int64_t far, plen, pcx, pcy, gcx, gcy, nimps, px, py, a, p;
    const char *pool_names[16];
    int pool_w[16];

    b->ox = hx;
    b->oy = hy;
    b->owner = owner;
    b_heart_room(b, owner);
    r_back = rng_randint(rng, 0, 1) == 0 ? WgS_Hatchery : WgS_Treasury;
    if (rng_randint(rng, 0, 1) == 0) {
        lair_d = (front + 1) % 4;
        store_d = (front + 3) % 4;
    } else {
        lair_d = (front + 3) % 4;
        store_d = (front + 1) % 4;
    }
    arm_room[front] = WgS_Training;
    arm_room[back] = r_back;
    arm_room[lair_d] = WgS_Lair;
    arm_room[store_d] = (r_back == WgS_Hatchery) ? WgS_Treasury : WgS_Hatchery;
    for (k = 0; k < 4; k++) {
        int depth, width;
        int64_t length = (k == front) ? 3 : rng_randint(rng, 3, 4), start = 3 + length;
        b_corridor(b, k, 3, 2 + length, owner);
        room_size(arm_room[k], &depth, &width);
        if (arm_room[k] == WgS_Lair)
            nlair = b_arm_room(b, k, start, depth, width, arm_room[k], owner, lair_cells);
        else
            b_arm_room(b, k, start, depth, width, arm_room[k], owner, NULL);
        arm_far[k] = start + depth;
    }
    /* the war road: 3 slabs wide from the Training Room to the battlefield */
    px = -dir_y[front];
    py = dir_x[front];
    for (a = arm_far[front]; a < RIVAL_FIELD_GAP; a++)
        for (p = -1; p <= 1; p++)
            b_set(b, hx + dir_x[front] * a + px * p, hy + dir_y[front] * a + py * p, WgS_Claimed, owner);
    /* the portal behind the dungeon */
    far = arm_far[back];
    plen = rng_randint(rng, 2, 4);
    b_corridor(b, back, far, far + plen - 1, owner);
    pcx = hx + dir_x[back] * (far + plen + 1);
    pcy = hy + dir_y[back] * (far + plen + 1);
    b_rect(b, pcx - 1, pcy - 1, pcx + 1, pcy + 1, WgS_Portal, owner);
    /* gold on the side away from the Lair: the dungeon's way out */
    far = arm_far[store_d];
    b_corridor(b, store_d, far, far, owner);
    keep[0][0] = hx + dir_x[store_d] * (far + 1);
    keep[0][1] = hy + dir_y[store_d] * (far + 1);
    gcx = hx + dir_x[store_d] * (far + 4);
    gcy = hy + dir_y[store_d] * (far + 4);
    b_gold_seam(b, gcx, gcy, 2.3, 0.3);
    b_soft_line(b, keep[0][0], keep[0][1], gcx, gcy, 1);
    b_fortify(b, owner, keep, 1);
    /* imps on the heart ring */
    memcpy(spots, imp_spots, sizeof spots);
    rng_shuffle(rng, spots, 6, sizeof spots[0]);
    nimps = rng_randint(rng, 4, 6);
    for (i = 0; i < nimps; i++)
        b_creature(b, "IMP", hx + spots[i][0], hy + spots[i][1], owner, 1);
    /* creatures in the lair */
    rng_shuffle(rng, lair_cells, nlair, sizeof lair_cells[0]);
    npool = make_biome_pool(keeper_creatures, COUNT_OF(keeper_creatures), b->distance, b->biome, pool_names, pool_w);
    for (i = 0; i < count && i < nlair; i++) {
        const char *name = pool_names[rng_weighted(kinds, pool_w, npool)];
        ref_count(ref, name);
        b_creature(b, name, lair_cells[i][0], lair_cells[i][1], owner, lvl + rng_randint(kinds, 0, 1));
    }
    b_blob(b, hx, hy, 17.0, 3.0, BLOB_SOFT, 0.0);
    ref->heart_x = hx;
    ref->heart_y = hy;
    ref->portal_x = pcx;
    ref->portal_y = pcy;
    ref->gold_x = gcx;
    ref->gold_y = gcy;
    for (k = 0; k < 4; k++)
        ref->rooms[k] = (uint8_t)arm_room[k];
}

/** A rival keeper's ref: a keeper structure of its own (id from its heart's chunk), its box its own 24 slabs round the
 *  heart and the battlefield up to the middle. */
static void rv_ref(const struct Builder *b, const struct RivalFrame *f, struct WgStructRef *r, int which, int64_t hx,
                   int64_t hy, int64_t ohx, int64_t ohy, int32_t threat, int32_t money)
{
    r->id.type = WgT_Keeper;
    r->id.start_cx = (int32_t)fdiv(hx, WG_CHUNK);
    r->id.start_cy = (int32_t)fdiv(hy, WG_CHUNK);
    r->origin_x = hx;
    r->origin_y = hy;
    r->bbox_x1 = hx - RIVAL_BOX;
    r->bbox_y1 = hy - RIVAL_BOX;
    r->bbox_x2 = hx + RIVAL_BOX;
    r->bbox_y2 = hy + RIVAL_BOX;
    if (f->ns) {
        if (which == 1)
            r->bbox_y2 = f->oy;
        else
            r->bbox_y1 = f->oy + 1;
    } else {
        if (which == 1)
            r->bbox_x2 = f->ox;
        else
            r->bbox_x1 = f->ox + 1;
    }
    r->distance = hypot_int(hx - START_X, hy - START_Y);
    r->threat_radius = threat;
    r->money = money;
    r->biome = (uint8_t)b->biome;
    r->rival = (uint8_t)which;
    r->field_kind = (uint8_t)f->kind;
    r->rival_heart_x = ohx;
    r->rival_heart_y = ohy;
    r->field_x = f->ox;
    r->field_y = f->oy;
    r->field_half = (int32_t)f->L;
    r->field_width = (int32_t)f->W;
}

/* The two heart positions need only the first two draws of this layout. */
static int64_t rival_axis(struct RivalFrame *f, struct Rng *rng)
{
    f->ns = (int)rng_randint(rng, 0, 1);
    return rng_randint(rng, RIVAL_HALF_MIN, RIVAL_HALF_MAX);
}

static void build_rival(struct Builder *b)
{
    static const int field_weights[WgF_COUNT] = {20, 20, 20, 13, 15, 12};
    struct Rng *rng = &b->rng, main_rng, layout, kinds_a, kinds_b;
    struct RivalFrame f;
    struct WgStructRef *ra = &b->lay->ref, *rb = &b->lay->ref2;
    const int64_t ox = b->ox, oy = b->oy;
    int64_t H, a, p, ax, ay, bx, by, count, lvl, x, y;
    int32_t threat, money;
    int k, side;
    memset(&f, 0, sizeof f);
    f.ox = ox;
    f.oy = oy;
    H = rival_axis(&f, rng);
    f.L = H - RIVAL_FIELD_GAP;
    f.W = rng_randint(rng, 7, 10);
    f.kind = rng_weighted(rng, field_weights, WgF_COUNT);
    f.s = hash2(b->seed, 0x6669656C64ULL);
    switch (f.kind) {
    case WgF_Moats:
        f.t = rng_randint(rng, 2, 3);
        f.m = rng_randint(rng, (rv_arena(&f) * 2) / 5, rv_arena(&f) / 2); /* (inside the arena) */
        f.ncross = (int)rng_randint(rng, 1, 2);
        f.cross[0] = rng_randint(rng, 1, (f.W * 3) / 5) * (rng_randint(rng, 0, 1) ? 1 : -1);
        f.cross[1] = -f.cross[0];
        break;
    case WgF_Island:
        f.r1 = rng_randint(rng, 4, 6);
        f.r2 = f.r1 + rng_randint(rng, 3, 4);
        f.nb = (int)rng_randint(rng, 1, 2);
        f.bw = f.nb == 1 ? rng_randint(rng, 3, 5) : 3;
        f.b0[0] = f.nb == 1 ? -(f.bw / 2) : 1;
        f.b0[1] = -f.bw;
        break;
    case WgF_Ford:
        f.ford_h = rng_randint(rng, 2, 3);
        f.ford_p = rng_randint(rng, 0, (f.W * 3) / 5);
        break;
    case WgF_Narrows:
        f.pass = rng_randint(rng, 1, 2);
        break;
    default: /* mounds of earth on the Killing Field, pillars of rock in the Broken Hall; the middle lane stays open */
        f.npil = (int)(f.kind == WgF_Pillars ? rng_randint(rng, 6, 10) : rng_randint(rng, 3, 6));
        for (k = 0; k < f.npil; k++) {
            f.pil[k][2] = f.kind == WgF_Pillars ? rng_randint(rng, 1, 2) : 2;
            f.pil[k][0] = rng_randint(rng, 2, rv_arena(&f) - 2 - f.pil[k][2]);
            f.pil[k][1] = rng_randint(rng, -(f.W - 3), f.W - 2 - f.pil[k][2]);
            if (f.pil[k][1] <= 1 && f.pil[k][1] + f.pil[k][2] - 1 >= -1)
                f.pil[k][2] = 0; /* (it would block the lane: none) */
        }
        break;
    }
    count = min64(12, 5 + (int64_t)(b->distance / 150.0) + rng_randint(rng, 0, 2));
    lvl = level_for(b->distance, 200, 6);
    threat = (int32_t)rng_randint(rng, 36, 56);
    money = (int32_t)(3500 + 500 * min64(6, (int64_t)(b->distance / 150.0)));
    /* the battlefield, the ground right beside it softened (no rock, lava or water seals it in) */
    for (a = -f.L - 2; a <= f.L + 2; a++)
        for (p = -f.W - 5; p <= f.W + 5; p++) {
            const int sl = rv_slab(&f, a, p);
            rv_xy(&f, a, p, &x, &y);
            if (sl >= 0) {
                b_set(b, x, y, sl, WgO_Neutral);
            } else {
                int64_t da, dp;
                int near = 0;
                for (da = -2; da <= 2 && !near; da++)
                    for (dp = -2; dp <= 2 && !near; dp++)
                        near = rv_slab(&f, a + da, p + dp) >= 0;
                if (near)
                    b_soft(b, x, y);
            }
        }
    /* the two dungeons: mirror images */
    main_rng = *rng;
    layout.s = hash2(b->seed, 0x6C61796F7574ULL);
    rv_xy(&f, -H, 0, &ax, &ay);
    rv_xy(&f, H, 0, &bx, &by);
    rv_ref(b, &f, ra, 1, ax, ay, bx, by, threat, money);
    rv_ref(b, &f, rb, 2, bx, by, ax, ay, threat, money);
    ra->rival_id = rb->id;
    rb->rival_id = ra->id;
    kinds_a = kinds_b = main_rng;
    b->rng = layout;
    rv_side(b, WgO_Keeper, ax, ay, f.ns ? D_S : D_E, &kinds_a, count, lvl, ra);
    b->rng = layout;
    rv_side(b, RIVAL_OWNER_B, bx, by, f.ns ? D_N : D_W, &kinds_b, count, lvl, rb);
    main_rng = kinds_a;
    b->rng = main_rng;
    b->ox = ox;
    b->oy = oy;
    b->owner = WgO_Keeper;
    /* skirmishers: two on each side's own road onto the battlefield, the same kinds on both */
    for (k = 2; k <= 3; k++) {
        const char *pool_names[16];
        int pool_w[16], npool;
        const char *name;
        if (rv_slab(&f, -(f.L - k), 0) != WgS_Path)
            continue; /* (its twin is the same slab kind) */
        npool = make_biome_pool(keeper_creatures, COUNT_OF(keeper_creatures), b->distance, b->biome, pool_names, pool_w);
        name = pool_names[rng_weighted(rng, pool_w, npool)];
        for (side = 0; side < 2; side++) {
            const int64_t sa = side == 0 ? -(f.L - k) : f.L - k, sp = 0;
            rv_xy(&f, sa, sp, &x, &y);
            ref_count(side == 0 ? ra : rb, name);
            b_creature(b, name, x, y, side == 0 ? WgO_Keeper : RIVAL_OWNER_B, lvl);
        }
    }
    /* the prize they fight over on the Burning Isle */
    if (f.kind == WgF_Island)
        b_obj(b, "GOLDL", ox, oy, WgO_Neutral);
    b->lay->pair = 1;
}

static void build_fortress(struct Builder *b)
{
    static const char *const loot[3] = {"GOLD_CHEST", "GOLD", "GOLDL"};
    struct Rng *rng = &b->rng;
    struct WgStructRef *ref = &b->lay->ref;
    const int64_t ox = b->ox, oy = b->oy;
    const int me = WgO_Heroes;
    int dirs[4] = {D_N, D_E, D_S, D_W}, door, moat, k, nfloor = 0, npool, pool_w[16];
    int64_t r, p, ndoors, x, y, count, lvl, nloot, i, a;
    int64_t floor_cells[13 * 13][2];
    const char *pool_names[16];

    r = rng_randint(rng, 4, 6);
    b_rect(b, ox - r, oy - r, ox + r, oy + r, WgS_Claimed, me);
    if (r >= 5) {
        p = (r + 1) / 2;
        b_set(b, ox - p, oy - p, WgS_Wall, me);
        b_set(b, ox - p, oy + p, WgS_Wall, me);
        b_set(b, ox + p, oy - p, WgS_Wall, me);
        b_set(b, ox + p, oy + p, WgS_Wall, me);
    }
    rng_shuffle(rng, dirs, 4, sizeof dirs[0]);
    ndoors = rng_randint(rng, 1, 2);
    door = rng_randint(rng, 0, 1) == 0 ? WgS_DoorWood : WgS_DoorBrace;
    moat = rng_chance(rng, 0.4);
    for (k = 0; k < ndoors; k++) {
        int d = dirs[k];
        b_set(b, ox + dir_x[d] * (r + 1), oy + dir_y[d] * (r + 1), door, me);
        for (a = 2; a <= 3; a++)
            b_set(b, ox + dir_x[d] * (r + a), oy + dir_y[d] * (r + a), WgS_Path, WgO_Neutral);
    }
    for (y = oy - r - 1; y <= oy + r + 1; y++)
        for (x = ox - r - 1; x <= ox + r + 1; x++)
            if (max64(abs64(x - ox), abs64(y - oy)) == r + 1 && !b_is_set(b, x, y))
                b_set(b, x, y, WgS_Wall, me);
    if (moat)
        for (y = oy - r - 2; y <= oy + r + 2; y++)
            for (x = ox - r - 2; x <= ox + r + 2; x++)
                if (max64(abs64(x - ox), abs64(y - oy)) == r + 2 && !b_is_set(b, x, y))
                    b_set(b, x, y, WgS_Water, WgO_Neutral);
    b_thing(b, 0, "HERO_GATE", ox, oy, me, 0, 1);
    for (y = oy - r; y <= oy + r; y++)
        for (x = ox - r; x <= ox + r; x++)
            if ((x != ox || y != oy) && b_is_set(b, x, y) && b->lay->slab[b_index(b, x, y)] == WgS_Claimed) {
                floor_cells[nfloor][0] = x;
                floor_cells[nfloor][1] = y;
                nfloor++;
            }
    rng_shuffle(rng, floor_cells, nfloor, sizeof floor_cells[0]);
    count = min64(3 + (int64_t)(b->distance / 100.0) + rng_randint(rng, 0, 1) + (b->biome == WgB_Ruins ? 2 : 0),
                  11);
    npool = make_pool(hero_types, COUNT_OF(hero_types), b->distance, pool_names, pool_w);
    lvl = level_for(b->distance, 120, 8);
    for (i = 0; i < count && i < nfloor; i++) {
        const char *name = pool_names[rng_weighted(rng, pool_w, npool)];
        ref_count(ref, name);
        b_creature(b, name, floor_cells[i][0], floor_cells[i][1], me, lvl + rng_randint(rng, 0, 1));
    }
    nloot = rng_randint(rng, 2, 3);
    for (i = count; i < count + nloot && i < nfloor; i++)
        b_obj(b, loot[rng_randint(rng, 0, 2)], floor_cells[i][0], floor_cells[i][1], WgO_Neutral);
    b_blob(b, ox, oy, (double)r + 3.5, 1.0, BLOB_SOFT, 0.0);
    ref->gate_x = ox;
    ref->gate_y = oy;
    ref->size = (int32_t)(2 * r + 3);
    ref->moat = (uint8_t)moat;
}

static void build_portal(struct Builder *b)
{
    struct Rng *rng = &b->rng;
    const int64_t ox = b->ox, oy = b->oy;
    int64_t n, i, a, len;
    b_rect(b, ox - 2, oy - 2, ox + 2, oy + 2, WgS_Path, WgO_Neutral);
    b_rect(b, ox - 1, oy - 1, ox + 1, oy + 1, WgS_Portal, WgO_Neutral);
    n = rng_randint(rng, 1, 2);
    for (i = 0; i < n; i++) {
        int d = (int)rng_randint(rng, 0, 3);
        len = rng_randint(rng, 1, 3);
        for (a = 3; a < 3 + len; a++)
            b_set(b, ox + dir_x[d] * a, oy + dir_y[d] * a, WgS_Path, WgO_Neutral);
    }
    b_blob(b, ox, oy, 4.5, 1.0, BLOB_SOFT, 0.0);
    b->lay->ref.portal_x = ox;
    b->lay->ref.portal_y = oy;
}

#include "world_vault_gen.inc"

static void build_reward(struct Builder *b)
{
    static const int kind_w[3] = {3, 3, 4};
    static const char *const hoard[4] = {"GOLD_CHEST", "GOLD", "GOLDL", "GOLD_BAG"};
    struct Rng *rng = &b->rng;
    struct WgStructRef *ref = &b->lay->ref;
    const int64_t ox = b->ox, oy = b->oy;
    int64_t cave[64][2], spots[64][2], n, i;
    int ncave = 0, kind, gx, gy, has_origin = 0, npool, pool_w[16], k;
    const char *pool_names[16];
    double r;

    kind = rng_weighted(rng, kind_w, 3);
    r = 1.6 + rng_random(rng) * 0.8;
    b_blob(b, ox, oy, r, 0.5, BLOB_PATH, 0.0);
    /* sorted(p for p, op in cells.items() if op[1] == PATH): x, then y */
    for (gx = 0; gx < b->side; gx++)
        for (gy = 0; gy < b->side; gy++) {
            size_t li = (size_t)gy * (size_t)b->side + (size_t)gx;
            if (b->lay->op[li] == OP_SET && b->lay->slab[li] == WgS_Path && ncave < 63) {
                cave[ncave][0] = b->bx1 + gx;
                cave[ncave][1] = b->by1 + gy;
                if (cave[ncave][0] == ox && cave[ncave][1] == oy)
                    has_origin = 1;
                ncave++;
            }
        }
    b_set(b, ox, oy, WgS_Path, WgO_Neutral);
    if (!has_origin) {
        cave[ncave][0] = ox;
        cave[ncave][1] = oy;
        ncave++;
    }
    if (kind == 0) { /* special_box */
        const char *box;
        npool = make_pool(special_boxes, COUNT_OF(special_boxes), b->distance, pool_names, pool_w);
        box = pool_names[rng_weighted(rng, pool_w, npool)];
        b_obj(b, box, ox, oy, WgO_Neutral);
        strncpy(ref->box, box, WG_NAME_LEN - 1);
    } else if (kind == 1) { /* neutral_creatures */
        npool = make_biome_pool(neutral_creatures, COUNT_OF(neutral_creatures), b->distance, b->biome, pool_names,
                                pool_w);
        memcpy(spots, cave, sizeof cave[0] * (size_t)ncave);
        rng_shuffle(rng, spots, ncave, sizeof spots[0]);
        n = rng_randint(rng, 1, 3);
        for (i = 0; i < n && i < ncave; i++) {
            const char *name = pool_names[rng_weighted(rng, pool_w, npool)];
            ref_count(ref, name);
            /* Keep the original draw for seed compatibility. The server assigns the local army's level
             * range when it materializes this cave (world_generated_thing_level). */
            b_creature(b, name, spots[i][0], spots[i][1], WgO_Neutral,
                       level_for(b->distance, 100, 7) + rng_randint(rng, 0, 1));
        }
    } else { /* gold_hoard */
        b_blob(b, ox, oy, r + 1.3, 0.4, BLOB_RING, 0.0);
        memcpy(spots, cave, sizeof cave[0] * (size_t)ncave);
        rng_shuffle(rng, spots, ncave, sizeof spots[0]);
        n = rng_randint(rng, 2, 4);
        for (i = 0; i < n && i < ncave; i++) {
            k = (int)rng_randint(rng, 0, 3);
            b_obj(b, hoard[k], spots[i][0], spots[i][1], WgO_Neutral);
        }
    }
    if (kind != 1) {
        /* a box lies on neutral claimed ground; a hoard's cave is a neutral treasury (2026-11-08) */
        const int floor_slab = (kind == 0) ? WgS_Claimed : WgS_Treasury;
        for (gy = 0; gy < b->side; gy++)
            for (gx = 0; gx < b->side; gx++) {
                size_t li = (size_t)gy * (size_t)b->side + (size_t)gx;
                if (b->lay->op[li] == OP_SET && b->lay->slab[li] == WgS_Path)
                    b_set(b, b->bx1 + gx, b->by1 + gy, floor_slab, WgO_Neutral);
            }
    }
    b_blob(b, ox, oy, r + 2.6, 0.6, BLOB_SOFT, 0.0);
    ref->reward = (uint8_t)(kind + 1);
}

/******************************************************************************/
/* Structures: placement and caches                                           */
/******************************************************************************/

static int overlap(int64_t ax1, int64_t ay1, int64_t ax2, int64_t ay2, int64_t bx1, int64_t by1, int64_t bx2,
                   int64_t by2)
{
    return ax1 <= bx2 && bx1 <= ax2 && ay1 <= by2 && by1 <= ay2;
}

static void make_cand(const struct WgWorld *w, struct Cand *c, int type, int64_t ccx, int64_t ccy, int64_t ox,
                      int64_t oy, double distance, int biome)
{
    int r = specs[type].radius;
    memset(c, 0, sizeof *c);
    c->type = (uint8_t)type;
    c->biome = (uint8_t)biome;
    c->ccx = (int32_t)ccx;
    c->ccy = (int32_t)ccy;
    c->ox = ox;
    c->oy = oy;
    c->x1 = ox - r;
    c->y1 = oy - r;
    c->x2 = ox + r;
    c->y2 = oy + r;
    c->distance = distance;
    if (type == WgT_Start)
        c->seed = hash2(w->seed, w->spec_salt[type]);
    else
        c->seed = hash5(w->seed, w->spec_salt[type], (uint64_t)ccx, (uint64_t)ccy, 1);
    /* Spacing leaves at least 17 slabs between two reward origins. */
    if (type==WgT_Reward && w->version>=WG_VAULT_VERSION && distance>=80 && c->seed%100<32*w->factor[WoVault]) {
        c->x1=ox-VaultRadius;
        c->x2=ox+VaultRadius;
        c->y1=oy-VaultRadius;
        c->y2=oy+VaultRadius;
    }
}

static struct Layout *build_layout_options(const struct Cand *c, int version, const struct WgOptions *o)
{
    int side = (int)(c->x2-c->x1+1);
    size_t ncells = (size_t)side * (size_t)side;
    size_t bytes = sizeof(struct Layout) + 3 * ncells;
    struct Layout *L = (struct Layout *)malloc(bytes);
    struct Builder b;
    if (L == NULL)
        return NULL;
    memset(L, 0, sizeof *L);
    L->st = *c;
    L->side = side;
    L->bytes = bytes;
    L->op = L->cells;
    L->slab = L->cells + ncells;
    L->own = L->cells + 2 * ncells;
    memset(L->cells, 0, 3 * ncells);
    L->ref.id.type = c->type;
    L->ref.id.start_cx = c->ccx;
    L->ref.id.start_cy = c->ccy;
    L->ref.origin_x = c->ox;
    L->ref.origin_y = c->oy;
    L->ref.bbox_x1 = c->x1;
    L->ref.bbox_y1 = c->y1;
    L->ref.bbox_x2 = c->x2;
    L->ref.bbox_y2 = c->y2;
    L->ref.distance = c->distance;
    L->ref.biome = c->biome;
    memset(&b, 0, sizeof b);
    b.lay = L;
    b.ox = c->ox;
    b.oy = c->oy;
    b.bx1 = c->x1;
    b.by1 = c->y1;
    b.bx2 = c->x2;
    b.by2 = c->y2;
    b.side = side;
    b.rng.s = c->seed;
    b.distance = c->distance;
    b.seed = c->seed;
    b.biome = c->biome;
    switch (c->type) {
    case WgT_Start: b.owner = WgO_Player; build_start(&b,o); break;
    case WgT_Keeper: b.owner = WgO_Keeper; build_keeper(&b,version); break;
    case WgT_Fortress:
        /* Since v11 this is a reservation only. A rejected plan leaves natural
         * ground, with no square base, guards, loot or gate underneath it. */
        if (version >= WG_STRONGHOLDS_VERSION) {
            L->ref.gate_x = b.ox;
            L->ref.gate_y = b.oy;
        } else {
            b.owner = WgO_Heroes;
            build_fortress(&b);
        }
        break;
    case WgT_Portal: b.owner = WgO_Neutral; build_portal(&b); break;
    case WgT_Rival: b.owner = WgO_Keeper; build_rival(&b); break;
    default:
        b.owner = WgO_Neutral;
        if (side==2*VaultRadius+1) build_vault(&b);
        else build_reward(&b);
        break;
    }
    return L;
}

static uint32_t key_hash(int type, int64_t a, int64_t b)
{
    return (uint32_t)(mix64(((uint64_t)type << 58) ^ ((uint64_t)a * WG_P1) ^ ((uint64_t)b * WG_P2)) >> 32);
}

static struct Layout *build_layout(const struct Cand *c, int version)
{
    return build_layout_options(c,version,NULL);
}

static void maintain_caches(struct WgWorld *w)
{
    int i;
    if (w->cand_count > CAND_CLEAR) {
        w->cand_gen++;
        if (w->cand_gen == 0) {
            memset(w->cand, 0, sizeof(struct CandEntry) * CAND_CAP);
            w->cand_gen = 1;
        }
        w->cand_count = 0;
    }
    if (w->lay_count > LAY_CLEAR || w->lay_bytes > LAY_MAX_BYTES) {
        for (i = 0; i < LAY_CAP; i++) {
            free(w->lay[i]);
            w->lay[i] = NULL;
        }
        w->lay_count = 0;
        w->lay_bytes = 0;
    }
}

static int structs_in(struct WgWorld *w, int64_t bx1, int64_t by1, int64_t bx2, int64_t by2, unsigned mask,
                      struct Cand *out, int max, int any_only);

/** World._blocked */
static int blocked(struct WgWorld *w, const struct Cand *c)
{
    int64_t m = specs[c->type].margin;
    const struct Cand *s = &w->start;
    unsigned mask = 0;
    int t;
    if (overlap(c->x1 - m, c->y1 - m, c->x2 + m, c->y2 + m, s->x1, s->y1, s->x2, s->y2) &&
            !((c->type == WgT_Rival) && (w->rival_min_dist > 0)))
        return 1; /* (the test hook wg_world_set_rival_min_dist lets a pair's box reach over the start's: the start is
                     drawn after it, and the test's distance keeps the pair's own slabs off it) */
    for (t = WgT_Keeper; t < WgT_COUNT; t++)
        if (specs[t].priority > specs[c->type].priority)
            mask |= 1u << t;
    /* A v13 fortress is only a proposed location. Portals and caves are
     * placed independently. The actual plan moves for portals and incorporates caves. */
    if (w->version >= WG_BLEND_VERSION && (c->type == WgT_Portal || c->type == WgT_Reward))
        mask &= ~(1u << WgT_Fortress);
    if (mask == 0)
        return 0;
    return structs_in(w, c->x1 - m, c->y1 - m, c->x2 + m, c->y2 + m, mask, NULL, 0, 1) > 0;
}

/** worldgen.BIOME_STRUCTURES: structure chance multiplier in percent */
static int biome_struct_pct(int biome, int type)
{
    if (biome == WgB_Ruins)
        return type == WgT_Fortress ? 200 : type == WgT_Reward ? 160 : 100;
    if (biome == WgB_Crystal)
        return type == WgT_Fortress ? 50 : type == WgT_Reward ? 140 : 100;
    return 100;
}

/** The placement of a structure type in the world's generator version. */
static const struct Spec *spec_of(const struct WgWorld *w, int type)
{
    if (w->version >= WG_CUSTOM_VERSION) return &w->custom[type];
    return (w->version >= 9) ? &specs_v9[type] : (w->version >= 8) ? &specs_v8[type] : &specs[type];
}

/** Spec.chance_bound: the highest chance any biome gives the type (a roll at or above it never places one). */
static double chance_bound(const struct WgWorld *w, int type)
{
    int pct = 100, b;
    double bound;
    for (b = 0; b < WgB_COUNT; b++)
        if (biome_struct_pct(b, type) > pct)
            pct = biome_struct_pct(b, type);
    bound = spec_of(w, type)->chance * (double)pct / 100.0;
    return bound < 1.0 ? bound : 1.0;
}

/* The footprint is a pure terrain check. Reject a bad site before walking
   the connected component of up to REACH_CELLS open slabs. The retries and
   their RNG order are the same. The ground memo normally reuses the centre
   when reachable7 checks it again. */
static int site_blocked(const struct WgWorld *w, int type, int64_t x, int64_t y)
{
    if (w->version >= 7 && (is_rock7(w, x, y) || !fits7(w, type, x, y)))
        return 1;
    return !reachable(w, x, y);
}

// A reward can become a vault. The cold candidate filter and the region
// walk must both include the two outer slabs of those larger footprints.
static int structure_reach(const struct WgWorld *w, int type)
{
    if (type == WgT_Reward && w->version >= WG_VAULT_VERSION)
        return VaultRadius;
    return spec_of(w, type)->radius;
}

/** World.candidate: the structure start of one region, if any. */
static void cache_candidate(struct WgWorld *w, int type, int64_t rx, int64_t ry, int exists, const struct Cand *c)
{
    struct CandEntry *e;
    if (w->pending) {
        if (w->pending->count >= ScanEntries) {
            w->pending->count = ScanEntries + 1;
            return;
        }
        e = &w->pending->entries[w->pending->count++];
    } else {
        if (w->cand_count >= CAND_MAX_FILL)
            return;
        uint32_t i = key_hash(type, rx, ry) & (CAND_CAP - 1);
        while (w->cand[i].gen == w->cand_gen) {
            if (w->cand[i].type == type && w->cand[i].rx == rx && w->cand[i].ry == ry)
                return;
            i = (i + 1) & (CAND_CAP - 1);
        }
        e = &w->cand[i];
        w->cand_count++;
    }
    e->gen = w->cand_gen;
    e->type = (uint8_t)type;
    e->rx = rx;
    e->ry = ry;
    e->exists = (uint8_t)exists;
    e->c = *c;
}

static int candidate(struct WgWorld *w, int type, int64_t rx, int64_t ry, struct Cand *out,
                     int64_t bx1, int64_t by1, int64_t bx2, int64_t by2)
{
    const struct Spec *sp = spec_of(w, type);
    uint32_t i = key_hash(type, rx, ry) & (CAND_CAP - 1);
    struct CandEntry *e;
    struct Rng rng;
    struct Cand c;
    int64_t span, ccx, ccy, ox, oy;
    double roll, dist, chance;
    int exists = 0, in_range, biome = -1, rock = 0;
    for (;;) {
        e = &w->cand[i];
        if (e->gen != w->cand_gen)
            break;
        if (e->type == type && e->rx == rx && e->ry == ry) {
            if (e->exists)
                *out = e->c;
            return e->exists;
        }
        i = (i + 1) & (CAND_CAP - 1);
    }
    rng.s = hash4(w->seed, w->spec_salt[type], (uint64_t)rx, (uint64_t)ry);
    span = sp->spacing - sp->separation;
    ccx = rx * sp->spacing + rng_randint(&rng, 0, span - 1);
    ccy = ry * sp->spacing + rng_randint(&rng, 0, span - 1);
    /* Every retry rolls an origin inside this one chunk. If even the union
       of all possible boxes misses, skip terrain and recursive placement
       checks. Do not cache a miss specific to this query. */
    const int64_t x = ccx * WG_CHUNK, y = ccy * WG_CHUNK;
    const int radius = structure_reach(w, type);
    if (!overlap(x - radius, y - radius, x + WG_CHUNK - 1 + radius, y + WG_CHUNK - 1 + radius,
                 bx1, by1, bx2, by2))
        return 0;
    roll = rng_random(&rng);
    ox = ccx * WG_CHUNK + rng_randint(&rng, 4, 11);
    oy = ccy * WG_CHUNK + rng_randint(&rng, 4, 11);
    memset(&c, 0, sizeof c);
    in_range = ccx >= WG_I32_MIN && ccx <= WG_I32_MAX && ccy >= WG_I32_MIN && ccy <= WG_I32_MAX;
    chance = sp->chance;
    /* A stronghold carves its own approach. Do not reroll its anchor for rock,
     * water, lava or a biome boundary. Other structures retain their terrain rules. */
    if (in_range && roll < chance_bound(w, type) && !(type == WgT_Fortress && w->version >= WG_BLEND_VERSION)) {
        /* never inside impenetrable rock or sealed off by it: other places in the same chunk, else no structure */
        int tries = 1;
        rock = site_blocked(w, type, ox, oy);
        while (rock && tries < STRUCTURE_TRIES) {
            ox = ccx * WG_CHUNK + rng_randint(&rng, 0, WG_CHUNK - 1);
            oy = ccy * WG_CHUNK + rng_randint(&rng, 0, WG_CHUNK - 1);
            rock = site_blocked(w, type, ox, oy);
            tries++;
        }
    }
    if (in_range && roll < chance_bound(w, type)) {
        /* chance = min(1.0, spec.chance * pct / 100.0); the biome is a pure function of the origin, so it is
         * only computed where it can matter (BIOME_STRUCTURES has fortress and reward) or is kept */
        int pct = 100;
        if (type == WgT_Fortress || type == WgT_Reward) {
            biome = biome_at_v(w, ox, oy);
            pct = biome_struct_pct(biome, type);
        }
        chance = sp->chance * (double)pct / 100.0;
        if (!(chance < 1.0))
            chance = 1.0;
    }
    if (roll < chance && in_range && !rock) {
        dist = hypot_int(ox - START_X, oy - START_Y);
        if (dist >= (double)((type == WgT_Rival && w->rival_min_dist > 0) ? w->rival_min_dist : sp->min_dist)) {
            if (biome < 0)
                biome = biome_at_v(w, ox, oy);
            make_cand(w, &c, type, ccx, ccy, ox, oy, dist, biome);
            exists = !blocked(w, &c);
        }
    }
    cache_candidate(w, type, rx, ry, exists, &c);
    if (exists)
        *out = c;
    return exists;
}

/** World.structures_in: in SPECS order, then region x, then region y. Returns the count (all of them);
 *  writes at most max. With any_only, returns 1 at the first one found. */
static int structs_in_slice(struct WgWorld *w, int64_t bx1, int64_t by1, int64_t bx2, int64_t by2,
                            unsigned mask, struct Cand *out, int max, int any_only, int part, int parts)
{
    int n = 0, t;
    for (t = WgT_Keeper; t < WgT_COUNT; t++) {
        const struct Spec *sp = spec_of(w, t);
        int64_t reach = structure_reach(w, t), rx, ry, r1x, r1y, r2x, r2y;
        if (!(mask & (1u << t)))
            continue;
        if (t == WgT_Rival && w->version < WG_RIVALS_FROM_VERSION)
            continue; /* (older worlds have none: never asked, so nothing of theirs changes) */
        r1x = fdiv(fdiv(bx1 - reach, WG_CHUNK), sp->spacing);
        r1y = fdiv(fdiv(by1 - reach, WG_CHUNK), sp->spacing);
        r2x = fdiv(fdiv(bx2 + reach, WG_CHUNK), sp->spacing);
        r2y = fdiv(fdiv(by2 + reach, WG_CHUNK), sp->spacing);
        if (parts > 1) {
            const int64_t columns = r2x - r1x + 1;
            r2x = r1x + columns * (part + 1) / parts - 1;
            r1x += columns * part / parts;
        }
        for (rx = r1x; rx <= r2x; rx++)
            for (ry = r1y; ry <= r2y; ry++) {
                struct Cand c;
                if (candidate(w, t, rx, ry, &c, bx1, by1, bx2, by2) &&
                    overlap(c.x1, c.y1, c.x2, c.y2, bx1, by1, bx2, by2)) {
                    if (any_only)
                        return 1;
                    if (n < max)
                        out[n] = c;
                    n++;
                }
            }
    }
    return n;
}

static int structs_in(struct WgWorld *w, int64_t bx1, int64_t by1, int64_t bx2, int64_t by2, unsigned mask,
                      struct Cand *out, int max, int any_only)
{
    return structs_in_slice(w, bx1, by1, bx2, by2, mask, out, max, any_only, 0, 1);
}

/** The built layout of a structure; *temp is set when the caller has to free it. */
static struct Layout *get_layout(struct WgWorld *w, const struct Cand *c, int *temp)
{
    uint32_t i;
    struct Layout *L;
    *temp = 0;
    if (c->type == WgT_Start)
        return w->start_layout;
    i = key_hash(c->type, c->ccx, c->ccy) & (LAY_CAP - 1);
    while ((L = w->lay[i]) != NULL) {
        if (L->st.type == c->type && L->st.ccx == c->ccx && L->st.ccy == c->ccy)
            return L;
        i = (i + 1) & (LAY_CAP - 1);
    }
    L = build_layout(c, w->version);
    if (L == NULL)
        return NULL;
    if (w->lay_count < LAY_MAX_FILL) {
        w->lay[i] = L;
        w->lay_count++;
        w->lay_bytes += L->bytes;
    } else {
        *temp = 1;
    }
    return L;
}

static int fmt_int(char *p, int64_t v)
{
    char tmp[24];
    int n = 0, k = 0;
    uint64_t u = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
    if (v < 0)
        p[k++] = '-';
    do {
        tmp[n++] = (char)('0' + (int)(u % 10));
        u /= 10;
    } while (u != 0);
    while (n > 0)
        p[k++] = tmp[--n];
    p[k] = '\0';
    return k;
}

/** Structure.id: "<type>@<cx>,<cy>" */
static void make_id(char *buf, const struct Cand *c)
{
    size_t n = strlen(type_names[c->type]);
    memcpy(buf, type_names[c->type], n);
    buf[n++] = '@';
    n += (size_t)fmt_int(buf + n, c->ccx);
    buf[n++] = ',';
    fmt_int(buf + n, c->ccy);
}

static int same_id(const struct WgStructId *a, const struct WgStructId *b)
{
    return a->type == b->type && a->start_cx == b->start_cx && a->start_cy == b->start_cy;
}

/******************************************************************************/
/* API                                                                        */
/******************************************************************************/

struct WgWorld *wg_world_create(uint64_t seed)
{
    return wg_world_create_version(seed, WG_GENERATOR_VERSION);
}

int wg_world_version(const struct WgWorld *w)
{
    return w->version;
}

struct WgWorld *wg_world_create_version(uint64_t seed, int version)
{
    return wg_world_custom(seed,version,NULL);
}

struct WfCache *wg_forest_cache(struct WgWorld *world, size_t bytes)
{
    if (!world)
        return NULL;
    if (!world->forest)
        world->forest = (struct WfCache *)calloc(1, bytes);
    return world->forest;
}

void wg_defer_gem_end(struct WgWorld *world)
{
    if (world && !world->defer_gem_end && wg_value(&world->options,WoGemMode) && wg_value(&world->options,WoLast)<9)
    {
        free(world->forest);
        world->forest = NULL;
        world->defer_gem_end=1;
    }
}

const struct WgOptions *wg_options(const struct WgWorld *world)
{
    static const struct WgOptions defaults = {{0}};
    return world ? &world->options : &defaults;
}

struct WgWorld *wg_world_custom(uint64_t seed, int version, const struct WgOptions *options)
{
    struct WgWorld *w = (struct WgWorld *)calloc(1, sizeof(struct WgWorld));
    int i;
    if (w == NULL)
        return NULL;
    w->cand = (struct CandEntry *)calloc(CAND_CAP, sizeof(struct CandEntry));
    w->lay = (struct Layout **)calloc(LAY_CAP, sizeof(struct Layout *));
    w->seam = (struct SeamEntry *)calloc(SEAM_CAP, sizeof(struct SeamEntry));
    w->reach = (struct ReachSet *)calloc(1, sizeof(struct ReachSet));
    if (w->cand == NULL || w->lay == NULL || w->seam == NULL || w->reach == NULL) {
        wg_world_destroy(w);
        return NULL;
    }
    if (options && version >= WG_CUSTOM_VERSION) w->options = *options;
    for (i=0; i<WoCount; i++)
        w->factor[i]=wg_value(&w->options,i)/100.0;
    memcpy(w->custom,specs_v9,sizeof(w->custom));
    static const int density[WgT_COUNT] = {0, WoKeeper, WoFort, WoPortal, WoReward, WoRival};
    for (i=1; i<WgT_COUNT; i++) {
        struct Spec *sp=&w->custom[i];
        double factor=w->factor[density[i]];
        /* A probability cannot exceed one. Bring sites closer without
         * losing the minimum separation of two neighbouring regions. */
        if (factor>1.0) {
            int spacing=(int)(sp->spacing/sqrt(factor)+0.5);
            if (spacing<=sp->separation) spacing=sp->separation+1;
            factor *= (double)(spacing*spacing)/(sp->spacing*sp->spacing);
            sp->spacing=spacing;
        }
        sp->chance *= factor;
        if (sp->chance>1.0) sp->chance=1.0;
    }
    w->custom[WgT_Keeper].min_dist=wg_value(&w->options,WoEnemyDist);
    w->custom[WgT_Fortress].min_dist=wg_value(&w->options,WoFortDist);
    w->seed = seed;
    w->cand_gen = 1;
    for (i = 0; i < N_COUNT; i++)
        w->s_noise[i] = hash2(seed, salt2("noise:", noise_names[i], strlen(noise_names[i])));
    w->s_gems = hash2(seed, salt2("feature:", "gems", 4));
    w->s_seam = hash2(seed, salt2("feature:", "goldseam", 8));
    for (i = 0; i < WgT_COUNT; i++)
        w->spec_salt[i] = salt2("structure:", type_names[i], strlen(type_names[i]));
    w->version = version < WG_GENERATOR_VERSION ? WG_GENERATOR_VERSION :
        (version > WG_GENERATOR_LATEST ? WG_GENERATOR_LATEST : version);
    if (w->version >= 7)
        w->gmemo = (struct GroundMemo *)calloc(1, sizeof(struct GroundMemo)); /* NULL: it works without */
    if (w->version >= 7) {
        uint64_t h;
        for (i = 0; i < V7_COUNT; i++)
            w->s7[i] = hash2(seed, salt2("v7:", v7_names[i], strlen(v7_names[i])));
        /* Dead Man's Land round the start: 1 seed in 100 */
        h = w->s7[V7_DMLSTART];
        if (unit7(h) < 0.01*w->factor[WoBiome+WgB_DeadMans]) {
            w->dml_start = 1;
            h = mix64(h + WG_GOLDEN);
            w->dml_r = 500.0 + unit7(h) * 750.0;
            h = mix64(h + WG_GOLDEN);
            w->dml_cx = (double)START_X + (unit7(h) - 0.5) * w->dml_r;
            h = mix64(h + WG_GOLDEN);
            w->dml_cy = (double)START_Y + (unit7(h) - 0.5) * w->dml_r;
        }
    }
    make_cand(w, &w->start, WgT_Start, 0, 0, START_X, START_Y, hypot_int(0, 0), biome_at_v(w, START_X, START_Y));
    w->start_layout = build_layout_options(&w->start, w->version, &w->options);
    if (w->start_layout == NULL) {
        wg_world_destroy(w);
        return NULL;
    }
    return w;
}

void wg_world_destroy(struct WgWorld *w)
{
    int i;
    if (w == NULL)
        return;
    if (w->lay != NULL)
        for (i = 0; i < LAY_CAP; i++)
            free(w->lay[i]);
    free(w->lay);
    free(w->cand);
    if (w->seam != NULL)
        for (i = 0; i < SEAM_CAP; i++)
            free(w->seam[i].cells);
    free(w->seam);
    free(w->reach);
    free(w->gmemo);
    free(w->start_layout);
    free(w->forest);
    free(w);
}

uint64_t wg_world_seed(const struct WgWorld *w)
{
    return w->seed;
}

/* Version 10: water in the Frozen biome is ice (WG_ICE_FROM_VERSION); everything else as it is. */
static int frozen_ground(int slab, int biome)
{
    return (slab == WgS_Water && biome == WgB_Frozen) ? WgS_Ice : slab;
}

#include "world_dm_arena.inc"

int wg_generate_chunk(struct WgWorld *w, int32_t cx, int32_t cy, struct WgChunk *out)
{
    if (w->dm_realms) return dm_chunk(w, cx, cy, out);
    struct Cand found[MAX_FOUND];
    char ids[MAX_FOUND][40];
    int order[MAX_FOUND];
    uint8_t kref[WG_CHUNK_CELLS]; /* 1 + index in kid[] of the keeper whose cell it is */
    struct WgStructId kid[2 * MAX_FOUND]; /* structure k's keepers: 2k its first (ref), 2k + 1 a rival pair's second */
    const struct Cand *s = &w->start;
    int64_t cx0 = (int64_t)cx * WG_CHUNK, cy0 = (int64_t)cy * WG_CHUNK, x, y;
    int n, i, j, k, err = 0, have_keeper = 0, nout = 0;
    struct WgStructId keeper;

    maintain_caches(w);
    memset(out, 0, sizeof *out);
    out->seed = w->seed;
    out->cx = cx;
    out->cy = cy;
    /* stages 0-3: climate and biome, terrain */
    for (y = 0; y < WG_CHUNK; y++)
        for (x = 0; x < WG_CHUNK; x++) {
            double clim[4];
            int biome;
            if (w->version >= 7) {
                struct Clim7 c7;
                uint8_t g7, b7;
                if (ground7_known(w, cx0 + x, cy0 + y, &g7, &b7)) {
                    /* a slab the deposits' floods (or an earlier chunk) worked out: its biome and ground as they
                       are, and terrain7 with them (no gold in Dead Man's Land, else the seams over the ground) */
                    int gold = 0;
                    out->biomes[y * WG_CHUNK + x] = b7;
                    if (b7 != WgB_DeadMans)
                        gold = seam_gold(w, cx0 + x, cy0 + y);
                    out->slabs[y * WG_CHUNK + x] = b7 == WgB_DeadMans ? (uint8_t)WgS_Earth : (gold != 0 ? (uint8_t)gold : g7);
                    continue;
                }
                climate7(w, cx0 + x, cy0 + y, &c7);
                out->biomes[y * WG_CHUNK + x] = (uint8_t)biome7_of(&c7);
                out->slabs[y * WG_CHUNK + x] = terrain7(w, cx0 + x, cy0 + y, &c7);
                continue;
            }
            climate(w, cx0 + x, cy0 + y, clim);
            biome = biome_of(clim);
            out->biomes[y * WG_CHUNK + x] = (uint8_t)biome;
            out->slabs[y * WG_CHUNK + x] = terrain(w, cx0 + x, cy0 + y, clim);
        }
    place_gems(w, out, cx0, cy0);
    /* stage 4: World.structures_touching, sorted by (priority, id) */
    n = structs_in(w, cx0, cy0, cx0 + WG_CHUNK - 1, cy0 + WG_CHUNK - 1, PLACED_MASK, found, MAX_FOUND - 1, 0);
    if (n > MAX_FOUND - 1)
        return -1;
    if (overlap(s->x1, s->y1, s->x2, s->y2, cx0, cy0, cx0 + WG_CHUNK - 1, cy0 + WG_CHUNK - 1))
        found[n++] = *s;
    if (n > WG_MAX_CHUNK_STRUCTS)
        return -1;
    for (i = 0; i < n; i++) {
        make_id(ids[i], &found[i]);
        order[i] = i;
    }
    for (i = 1; i < n; i++) {
        int v = order[i];
        for (j = i; j > 0; j--) {
            int u = order[j - 1], pu = specs[found[u].type].priority, pv = specs[found[v].type].priority;
            if (pu < pv || (pu == pv && strcmp(ids[u], ids[v]) <= 0))
                break;
            order[j] = u;
        }
        order[j] = v;
    }
    memset(kref, 0, sizeof kref);
    memset(&keeper, 0, sizeof keeper);
    for (k = 0; k < n; k++) {
        const struct Cand *c = &found[order[k]];
        int temp;
        struct Layout *L = get_layout(w, c, &temp);
        int64_t ix1, iy1, ix2, iy2;
        if (L == NULL)
            return -1;
        if (L->overflow)
            err = 1;
        kid[2 * k] = L->ref.id;
        kid[2 * k + 1] = L->ref2.id;
        ix1 = max64(cx0, c->x1);
        iy1 = max64(cy0, c->y1);
        ix2 = min64(cx0 + WG_CHUNK - 1, c->x2);
        iy2 = min64(cy0 + WG_CHUNK - 1, c->y2);
        for (y = iy1; y <= iy2; y++)
            for (x = ix1; x <= ix2; x++) {
                size_t li = (size_t)((y - c->y1) * L->side + (x - c->x1));
                int ci = (int)((y - cy0) * WG_CHUNK + (x - cx0));
                if (L->op[li] == OP_SET) {
                    if ((L->slab[li] == WgS_Gold || L->slab[li] == WgS_DenseGold) && out->slabs[ci] == WgS_Rock)
                        continue; /* a structure's gold never goes into impenetrable rock */
                    out->slabs[ci] = L->slab[li];
                    out->owners[ci] = L->own[li] == RIVAL_OWNER_B ? (uint8_t)WgO_Keeper : L->own[li];
                    kref[ci] = (uint8_t)(L->own[li] == WgO_Keeper ? 2 * k + 1 : L->own[li] == RIVAL_OWNER_B ? 2 * k + 2 : 0);
                } else if (L->op[li] == OP_SOFT) {
                    uint8_t sl = out->slabs[ci];
                    if (sl == WgS_Rock || sl == WgS_Lava || sl == WgS_Water) {
                        out->slabs[ci] = WgS_Earth;
                        out->owners[ci] = WgO_Neutral;
                        kref[ci] = 0;
                    }
                }
            }
        /* Count before clipping to the chunk. A starting Lair can cross a chunk boundary. */
        uint8_t fighters = 0;
        for (i = 0; i < L->nthings; i++) {
            const struct LThing *t = &L->things[i];
            struct WgThing *o;
            const int fighter = !L->pair && t->owner == WgO_Keeper && t->is_creature && strcmp(t->name, "IMP") != 0;
            if (fighter)
                fighters++;
            if (fdiv(t->sx, WG_CHUNK) != cx || fdiv(t->sy, WG_CHUNK) != cy)
                continue;
            if (out->thing_count >= WG_MAX_CHUNK_THINGS) {
                err = 1;
                break;
            }
            o = &out->things[out->thing_count++];
            o->is_creature = t->is_creature;
            o->starting_fighter = fighter ? fighters : 0;
            strncpy(o->name, t->name, WG_NAME_LEN - 1);
            o->owner = t->owner == RIVAL_OWNER_B ? (uint8_t)WgO_Keeper : t->owner;
            if (t->owner == WgO_Keeper || t->owner == RIVAL_OWNER_B) {
                o->keeper = t->owner == RIVAL_OWNER_B ? L->ref2.id : L->ref.id;
                if (have_keeper && !same_id(&keeper, &o->keeper))
                    err = 1;
                keeper = o->keeper;
                have_keeper = 1;
            }
            o->x = t->x;
            o->y = t->y;
            o->level = t->level;
            o->has_gate = t->has_gate;
            if (t->has_gate)
                o->gate = L->ref.id;
        }
        /* (a rival pair is two keepers: one entry each) */
        if (nout < WG_MAX_CHUNK_STRUCTS)
            out->structs[nout++] = L->ref;
        else
            err = 1;
        if (L->pair) {
            if (nout < WG_MAX_CHUNK_STRUCTS)
                out->structs[nout++] = L->ref2;
            else
                err = 1;
        }
        if (temp)
            free(L);
    }
    out->struct_count = nout;
    /* version 10: the snow's water is ice (the land's and the structures' alike) */
    if (w->version >= WG_ICE_FROM_VERSION) {
        /* Byte masks only. Leave floating-point climate evaluation untouched. */
#if (defined(__SSE2__) || defined(__ARM_NEON)) && defined(__GNUC__) && !defined(WG_SCALAR)
        typedef uint8_t Row __attribute__((vector_size(16)));
        for (i = 0; i < WG_CHUNK_CELLS; i += 16) {
            Row land, biome;
            memcpy(&land, out->slabs+i, sizeof(land));
            memcpy(&biome, out->biomes+i, sizeof(biome));
            Row freeze = (land == WgS_Water) & (biome == WgB_Frozen);
            land ^= freeze & (WgS_Water ^ WgS_Ice);
            memcpy(out->slabs+i, &land, sizeof(land));
        }
#else
        for (i = 0; i < WG_CHUNK_CELLS; i++)
            out->slabs[i] = (uint8_t)frozen_ground(out->slabs[i], out->biomes[i]);
#endif
    }
    /* space round the start dungeon, whatever put it there: no gold or dense gold within START_GOLD_FREE and no
     * dirt path within START_PATH_FREE (both become earth) */
    if (overlap(cx0, cy0, cx0 + WG_CHUNK - 1, cy0 + WG_CHUNK - 1, START_X - START_PATH_FREE, START_Y - START_PATH_FREE,
            START_X + START_PATH_FREE, START_Y + START_PATH_FREE))
        for (i = 0; i < WG_CHUNK_CELLS; i++) {
            int64_t dx = cx0 + i % WG_CHUNK - START_X, dy = cy0 + i / WG_CHUNK - START_Y, d;
            uint8_t slab = out->slabs[i];
            if (dx < 0)
                dx = -dx;
            if (dy < 0)
                dy = -dy;
            d = (dx > dy) ? dx : dy;
            if (((slab == WgS_Gold || slab == WgS_DenseGold) && d <= START_GOLD_FREE) ||
                    (slab == WgS_Path && d <= START_PATH_FREE))
                out->slabs[i] = WgS_Earth;
        }
    for (i = 0; i < WG_CHUNK_CELLS; i++)
        if (out->owners[i] == WgO_Keeper) {
            const struct WgStructId *id = &kid[kref[i] - 1];
            if (have_keeper && !same_id(&keeper, id))
                err = 1;
            keeper = *id;
            have_keeper = 1;
        }
    out->has_keeper = (uint8_t)have_keeper;
    out->keeper = keeper;
    return err ? -1 : 0;
}

/* Split by type, then by region column. Merge the results in the same
 * order as structs_in so the capacity limit and distance ties are stable. */
enum { ScanSlices = 8 };
struct CandidateScan {
    const struct WgWorld *world;
    struct Cand *hits;
    struct CandidateWrites *writes;
    int64_t x1, y1, x2, y2;
    unsigned masks[2];
    int cap, found[ScanSlices * 2];
};

static void candidate_slice(uint32_t first, uint32_t end, uint32_t thread, void *arg)
{
    (void)thread;
    struct CandidateScan *scan = arg;
    struct WgWorld local = *scan->world;
    /* The generator stays idle until dispatch returns. Read its candidate
       cache without inserting, use a private flood and bypass mutable ground
       memoization. This scan never asks for layouts or seams. */
    local.cand_count = CAND_MAX_FILL;
    local.gmemo = NULL;
    local.reach = malloc(sizeof(*local.reach));
    for (uint32_t i = first; i < end; ++i) {
        if (scan->writes) {
            local.pending = &scan->writes[i];
            local.pending->count = 0;
        }
        scan->found[i] = local.reach ? structs_in_slice(&local, scan->x1, scan->y1, scan->x2, scan->y2,
            scan->masks[i / ScanSlices], scan->hits + i * scan->cap, scan->cap, 0, i % ScanSlices, ScanSlices) : -1;
    }
    free(local.reach);
}

static int scan_candidates(struct WgWorld *w, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
    unsigned first, unsigned second, struct Cand *buf, int cap, WgDispatch dispatch)
{
    const int jobs = second ? ScanSlices * 2 : ScanSlices;
    struct CandidateScan scan = { .world = w, .x1 = x1, .y1 = y1, .x2 = x2, .y2 = y2,
        .masks = {first, second}, .cap = cap };
    if (dispatch) {
        /* Only the book scan warms subsequent terrain queries. The large
           keeper profiler deliberately leaves the generator cache alone. */
        if (!second)
            scan.writes = malloc(sizeof(*scan.writes) * jobs);
        if (second || scan.writes)
            scan.hits = malloc(sizeof(*buf) * (size_t)cap * jobs);
    }
    if (scan.hits) {
        dispatch(jobs, 1, candidate_slice, &scan);
        int found = 0;
        for (int i = 0; i < jobs; ++i) {
            int n = scan.found[i];
            if (n < 0 || (scan.writes && scan.writes[i].count > ScanEntries)) {
                found = -1; /* use the serial query with the unmodified cache */
                break;
            }
            if (found < cap) {
                int take = n < cap - found ? n : cap - found;
                memcpy(buf + found, scan.hits + i * cap, sizeof(*buf) * (size_t)take);
            }
            found += n;
        }
        free(scan.hits);
        if (found >= 0) {
            if (scan.writes) {
                for (int i = 0; i < jobs; ++i) {
                    for (int j = 0; j < scan.writes[i].count; ++j) {
                        const struct CandEntry *e = &scan.writes[i].entries[j];
                        cache_candidate(w, e->type, e->rx, e->ry, e->exists, &e->c);
                    }
                }
            }
            free(scan.writes);
            return found;
        }
    }
    free(scan.writes);
    return structs_in(w, x1, y1, x2, y2, first | second, buf, cap, 0);
}

int wg_reward_origins(struct WgWorld *w, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
    int64_t out[][2], WgDispatch dispatch)
{
    if (w->dm_realms)
        return 0;
    maintain_caches(w);
    struct Cand buf[WG_REWARD_ORIGINS];
    const int count = scan_candidates(w, max64(-BOX_LIMIT, min64(BOX_LIMIT, x1)),
        max64(-BOX_LIMIT, min64(BOX_LIMIT, y1)), max64(-BOX_LIMIT, min64(BOX_LIMIT, x2)),
        max64(-BOX_LIMIT, min64(BOX_LIMIT, y2)), 1u << WgT_Reward, 0, buf, WG_REWARD_ORIGINS, dispatch);
    for (int i = 0; i < count && i < WG_REWARD_ORIGINS; ++i) {
        out[i][0] = buf[i].ox;
        out[i][1] = buf[i].oy;
    }
    return count;
}

int wg_rank_keepers(struct WgWorld *w, struct WgStructRef *out, int cap, int want, WgDispatch dispatch)
{
    if (!out || cap <= 0 || cap > 256 || want <= 0) return -1;
    if (w->dm_realms) return -1; /* The arena has its own seat enumeration. */
    maintain_caches(w);
    struct Cand *buf = (struct Cand *)malloc(sizeof(*buf) * (size_t)cap);
    if (!buf) return -1;
    const int found = scan_candidates(w, -3000, -3000, 3000, 3000,
        1u << WgT_Keeper, 1u << WgT_Rival, buf, cap, dispatch);
    const int n = found < cap ? found : cap;
    /* Preserve the original cap on candidates AND on expanded references.
     * Use a private RNG, never the generator or simulation random stream. */
    struct Rank { double distance; int candidate; int second; } order[256];
    int count = 0, pairs = 0;
    for (int i = 0; i < n; ++i)
    {
        if (buf[i].type == WgT_Keeper)
        {
            if (count < cap) order[count++] = (struct Rank){buf[i].distance, i, 0};
            continue;
        }
        if (buf[i].type != WgT_Rival) { free(buf); return -1; }
        ++pairs;
        struct Rng rng = {0};
        rng.s = buf[i].seed;
        struct RivalFrame f = {0};
        f.ox = buf[i].ox;
        f.oy = buf[i].oy;
        const int64_t h = rival_axis(&f, &rng);
        for (int side = 0; side < 2 && count < cap; ++side)
        {
            int64_t x, y;
            rv_xy(&f, side ? h : -h, 0, &x, &y);
            order[count++] = (struct Rank){hypot_int(x - START_X, y - START_Y), i, side};
        }
    }
    for (int i = 0; i < count && i < want; ++i)
    {
        for (int j = i + 1; j < count; ++j)
            if (order[j].distance < order[i].distance)
            {
                struct Rank tmp = order[i];
                order[i] = order[j];
                order[j] = tmp;
            }
        int temp;
        struct Layout *layout = get_layout(w, &buf[order[i].candidate], &temp);
        if (!layout) { free(buf); return -1; }
        out[i] = order[i].second ? layout->ref2 : layout->ref;
        if (temp) free(layout);
        if (out[i].distance != order[i].distance) { free(buf); return -1; }
    }
    free(buf);
    return found + pairs;
}

static int query_structures(struct WgWorld *w, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
                            unsigned type_mask, struct WgStructRef *out, int max, int any_only)
{
    struct Cand *buf = NULL;
    unsigned mask;
    int n, i, o = 0, pairs = 0;
    if (w->dm_realms) {
        if (!(type_mask & (1u << WgT_Keeper)))
            return 0;
        for (int seat = 1; seat < w->dm_realms; ++seat) {
            const struct WgStructRef ref = dm_base_ref(w, seat);
            if (!overlap(x1,y1,x2,y2,ref.bbox_x1,ref.bbox_y1,ref.bbox_x2,ref.bbox_y2))
                continue;
            if (any_only) return 1;
            if (out && o < max) out[o] = ref;
            ++o;
        }
        return o;
    }
    maintain_caches(w);
    x1 = max64(-BOX_LIMIT, min64(BOX_LIMIT, x1));
    y1 = max64(-BOX_LIMIT, min64(BOX_LIMIT, y1));
    x2 = max64(-BOX_LIMIT, min64(BOX_LIMIT, x2));
    y2 = max64(-BOX_LIMIT, min64(BOX_LIMIT, y2));
    if (out == NULL || max < 0)
        max = 0;
    if (max > 0) {
        buf = (struct Cand *)malloc(sizeof(struct Cand) * (size_t)max);
        if (buf == NULL)
            return -1;
    }
    mask = type_mask & PLACED_MASK;
    if (mask & (1u << WgT_Keeper))
        mask |= 1u << WgT_Rival; /* a rival pair is two keepers */
    n = structs_in(w, x1, y1, x2, y2, mask, buf, max, any_only);
    for (i = 0; i < n && i < max; i++) {
        int temp;
        struct Layout *L = get_layout(w, &buf[i], &temp);
        if (L == NULL) {
            free(buf);
            return -1;
        }
        if (o < max)
            out[o] = L->ref;
        o++;
        if (L->pair) {
            pairs++;
            if (o < max)
                out[o] = L->ref2;
            o++;
        }
        if (temp)
            free(L);
    }
    free(buf);
    return n + pairs; /* (pairs past max are counted as one: more than max either way) */
}

int wg_has_structure(struct WgWorld *w, int64_t x1, int64_t y1, int64_t x2, int64_t y2, unsigned type_mask)
{
    return query_structures(w,x1,y1,x2,y2,type_mask,NULL,0,1);
}

int wg_structures_in(struct WgWorld *w, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
                     unsigned type_mask, struct WgStructRef *out, int max)
{
    return query_structures(w,x1,y1,x2,y2,type_mask,out,max,0);
}

static int land_province(const struct WgWorld *w, int64_t x, int64_t y)
{
    if (w->dm_realms || w->version < 7)
        return wg_biome_at(w, x, y);
    uint8_t g, b;
    if (ground7_known(w, x, y, &g, &b))
        return b;
    struct Clim7 c;
    climate7_warp(w, x, y, &c);
    climate7_provinces(w, x, y, &c);
    return c.special;
}

int wg_land_fits(struct WgWorld *w, int64_t x1, int64_t y1, int64_t x2, int64_t y2, int no_provinces)
{
    /* biomes only: reading the ground itself generates its chunks, seconds for a start's choice (2026-11-12) */
    for (int64_t y = y1; y <= y2 + 7; y += 8)
        for (int64_t x = x1; x <= x2 + 7; x += 8)
        {
            const int b = land_province(w, min64(x, x2), min64(y, y2));
            if ((b == WgB_DeadMans) || (b == WgB_LavaOcean) || (b == WgB_FloodedOcean) ||
                (no_provinces && (b >= WG_V6_BIOMES) && b!=WgB_DarkForest))
                return 0;
        }
    return 1;
}

int wg_stronghold_clear(struct WgWorld *w, const struct WgStructRef *fort, int64_t x, int64_t y, int a, int margin)
{
    struct WgStructRef hits[2];
    const int blend = w->version >= WG_BLEND_VERSION;
    const unsigned mask = (1u << WgT_Keeper) | (1u << WgT_Fortress) | (1u << WgT_Portal) |
        (blend ? 0 : (1u << WgT_Reward));
    const int r = a + margin;
    /* wg_structures_in omits the original player start. Protect its portal too. */
    if (blend && overlap(x-r,y-r,x+r,y+r,w->start.x1,w->start.y1,w->start.x2,w->start.y2))
        return 0;
    const int n = fort ? wg_structures_in(w, x-r, y-r, x+r, y+r, mask, hits, 2)
                       : wg_has_structure(w, x-r, y-r, x+r, y+r, mask);
    if (fort == NULL ? n != 0 : (n != 1 || !same_id(&hits[0].id, &fort->id)))
        return 0;
    /* Ordinary caves still blend. A puzzle needs its switch and partition intact. */
    if (blend) {
        if (w->version<WG_VAULT_VERSION) return 1;
        struct WgStructRef caves[16];
        int count=wg_structures_in(w,x-r,y-r,x+r,y+r,1u<<WgT_Reward,caves,16);
        if (count>16) return 0;
        for (int i=0;i<count;i++) if (caves[i].vault) return 0;
        return 1;
    }
    return wg_land_fits(w, x-a, y-a, x+a, y+a, 0);
}

unsigned wg_structure_memory_epoch(const struct WgWorld *w)
{
    return (unsigned)w->cand_gen;
}

int wg_terrain_at(struct WgWorld *w, int64_t x, int64_t y)
{
    if (w->dm_realms) return dm_tile(w, x, y);
    maintain_caches(w);
    if (w->version >= 7) {
        struct Clim7 c7;
        uint8_t g7, b7;
        int g;
        if (ground7_known(w, x, y, &g7, &b7)) {
            int gold;
            if (b7 == WgB_DeadMans)
                return WgS_Earth;
            gold = seam_gold(w, x, y);
            g = gold != 0 ? gold : g7;
            return w->version >= WG_ICE_FROM_VERSION ? frozen_ground(g, b7) : g;
        }
        climate7(w, x, y, &c7);
        g = terrain7(w, x, y, &c7);
        return w->version >= WG_ICE_FROM_VERSION ? frozen_ground(g, biome7_of(&c7)) : g;
    } else {
        double clim[4];
        climate(w, x, y, clim);
        return terrain(w, x, y, clim);
    }
}

void wg_start_ref(struct WgWorld *w, struct WgStructRef *out)
{
    *out = w->dm_realms ? dm_base_ref(w, 0) : w->start_layout->ref;
}

const char *wg_slab_name(int slab)
{
    return (slab >= 0 && slab < WgS_COUNT) ? slab_names[slab] : "?";
}

void wg_world_set_rival_min_dist(struct WgWorld *w, int slabs)
{
    free(w->forest);
    w->forest = NULL;
    w->rival_min_dist = slabs > 0 ? slabs : 0;
    w->cand_gen++; /* (what it remembered of structure places was found with the old distance) */
    if (w->cand_gen == 0) {
        memset(w->cand, 0, sizeof(struct CandEntry) * CAND_CAP);
        w->cand_gen = 1;
    }
    w->cand_count = 0;
}

const char *wg_field_name(int kind)
{
    return (kind >= 0 && kind < WgF_COUNT) ? field_names[kind] : "?";
}

const char *wg_struct_type_name(int type)
{
    return (type >= 0 && type < WgT_COUNT) ? type_names[type] : "?";
}

int wg_biome_at(const struct WgWorld *w, int64_t x, int64_t y)
{
    return w->dm_realms ? dm_biome(w->dm_board, w->seed) : biome_at_v(w, x, y);
}

const char *wg_biome_name(int biome)
{
    return (biome >= 0 && biome < WgB_COUNT) ? biome_names[biome] : "?";
}

int wg_biome_texture(int biome)
{
    return (biome >= 0 && biome < WgB_COUNT) ? biome_texture[biome] : biome_texture[WgB_Earthen];
}
