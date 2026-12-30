/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_wild.c
 *     Endless world: wild creatures, spawned and despawned the way Minecraft spawns monsters.
 *
 * Zombies, Skeletons and Beetles appear on unclaimed dirt paths and Flies over water, in packs whose kind and size
 * follow Minecraft's spawn weights and group sizes, with a few biome changes (Minecraft's desert husks become
 * more Beetles, snowy strays more Skeletons, ...).
 * - Every second, WILD_CHUNK_TRIES random loaded chunks (of the window, or of the chunked world) get one pack
 *   try. A pack starts on a random slab; its kind is picked by weight from the biome's list for that ground; each
 *   member gets up to 4 tries, each moved up to 5 slabs (triangular, as Minecraft) from the last.
 * - Not within WILD_MIN_DIST slabs of a player's heart, never on claimed ground. (Until 2026-11-13 not within that
 *   of a player's view either, as Minecraft keeps spawns away from the player: the player asked for the view to be
 *   left out. A god's view is not a place: packs may appear on ground that is being looked at.)
 * - Caps: Minecraft's 70 monsters (and 20 water ambient) for 289 chunks, scaled to the loaded chunks (100 in the
 *   window).
 * - Despawn: when their chunk is frozen (they aren't frozen with it, like Minecraft's 128 blocks); and,
 *   more than WILD_KEEP_DIST slabs from the view and the heart, not fighting and alive for 30 seconds, one in
 *   WILD_DESPAWN_ONE_IN each second (Minecraft's 1 in 800 per tick).
 * They belong to the heroes (hostile to every keeper), patrol where they are and fight what comes near. They are
 * marked by the DEFEND_LOCATION hero objective.
 * Burrows (2026-11-11): see below; packs also break out of the earth round a keeper and dig towards their imps.
 * Night (2026-11-07): they are the night. Each creature's level is H-2..H (at least 1), H (since 2026-11-18) the level of
 * the upper quarter of the nearest human keeper's army (world_threat.c; it was its strongest creature); no pack comes for a
 * keeper while its raiders are there. At dawn the night's ones not fighting fade out over half a minute
 * (Minecraft's monsters burning in daylight).
 * Day (the user, 2026-11-15): roaming and burrowing packs come by day too, fewer: roaming packs a quarter as often
 * as at night, under half the cap, burrows a third as often. They don't fade at the dawn they came after.
 * Room (the user, 2026-11-15): no roaming or burrowing pack comes within WILD_PACK_ROOM slabs of a wild creature that
 * is already there, so that packs don't pile up where one stands.
 * Gap (the user, 2026-11-15: "too spammy"): a keeper gets a roaming pack at most once a WILD_PACK_GAP (a minute), and
 * a burrow at most once a WILD_PACK_GAP, each kind on its own clock (2026-11-19: it was five minutes for both
 * together): a roaming pack counts for the keeper whose heart is nearest, a burrow for the keeper it hunts. After a
 * world's start or load the first of each waits as long.
 * Budget (2026-12-09: "Wild Packs don't respect the power balance: about 5 Zombies spawn at the very start of a run"):
 * a pack is bought from the army of the keeper it counts for, like a raid (wild_budget): none for a keeper with no
 * creatures but Imps, and no more members than its army's power buys on the dungeon's own day.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_wild.h"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "world_gen.h"
#include "forest_elf_trap.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "bflib_basics.h"
#include "config.h"
#include "config_creature.h"
#include "creature_control.h"
#include "creature_states_hero.h"
#include "dungeon_data.h"
#include "game_legacy.h"
#include "globals.h"
#include "map_data.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "slab_data.h"
#include "config_terrain.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_factory.h"
#include "thing_list.h"
#include "world_pages.h"
#include "world_daynight.h"
#include "world_ruletest.h"
#include "world_threat.h"
#include "world_circles.h"
#include "world_keepsake.h"
#include "net_state.h"
#include "world_misdeeds.h"
#include "net_game.h"
#include "creature_states.h"
#include "creature_groups.h"
#include "creature_submerge.h"
#include "creature_fire_troll.h"
#include "thing_navigate.h"
#include "map_blocks.h"
#include "slab_data.h"
#include "thing_stats.h"
#include <limits.h>
#include "world_seasons.h"
#include "world_watchfire.h"
#include "world_wallbreak.h"
#include "world_dark.h"
#include "world_pentagram.h"
#include "world_game_rules.h"
#include "post_inc.h"

#define WILD_CYCLE_TURNS 20     /* one spawn cycle a second */
#define WILD_GOLD_PER_LEVEL 25  /* what a wild creature carries, and drops when it dies (2026-11-11) */
#define WILD_CHUNK_TRIES 2      /* pack tries per cycle */
#define WILD_MEMBER_TRIES 4     /* Minecraft: up to 4 tries per pack member */
#define WILD_JITTER 6           /* moves of rand(6) - rand(6), up to 5 slabs (Minecraft) */
#define WILD_MIN_DIST 24        /* Minecraft: no spawns within 24 blocks of a player */
#define WILD_KEEP_DIST 32       /* Minecraft: no random despawn within 32 blocks */
#define WILD_MIN_AGE (30 * 20)  /* Minecraft: 30 seconds without a player near */
#define WILD_DESPAWN_ONE_IN 40  /* per second: Minecraft's 1 in 800 per tick */
#define WILD_LEVEL_SPREAD 2     /* levels H-2..H, H: the nearest human keeper's army's upper quarter (world_threat.c) */
#define WILD_DAWN_ONE_IN 10     /* per second after dawn: the ones not fighting fade out over about half a minute */
#define WILD_DAY_PACK_ONE_IN 4  /* by day, one roaming pack try a second one time in four (at night: two a second) */
#define WILD_DAY_CAP_PART 2     /* by day, roaming packs fill half the caps */
#define WILD_DAY_BURROW_TIMES 3 /* by day, a burrow a third as often as at night */
#define WILD_PACK_ROOM 15       /* slabs: no new pack within this of a wild creature already there */
#define WILD_RING_PUSH 24           /* slabs a burrow may move out past the rings round a dungeon */
#define WILD_RAID_CLEAR 30       /* no pack for a keeper while a raid's hero is within this many slabs of its heart */
#define WILD_PACK_GAP (60 * 20)     /* turns: one roaming pack a keeper in this time at most, and one burrow, each kind on
                                       its own clock (the user, 2026-11-19: it was five minutes for both together, "too
                                       much"; KFX_WORLD_PACKGAP for tests) */
#define WILD_ROOM_MAX 4096      /* wild creatures remembered for that */
#define WILD_DIG_KEEP 30        /* slabs: by day, a tunnel this near a digging Beetle doesn't fall in (it may be a day
                                   pack's, its pack still on the way along it) */
/* The threat budget of a pack (2026-12-09): the fighting power (world_threat.c) of the army of the keeper it counts
 * for, times the raids' curve of the dungeon's own days (world_daynight.c: half the army on its first day, 5% more each
 * day, at most 1.2 times it). Each member costs its own fighting power at its level, so the levels (the circles) and the
 * size are both measured against the army. Packs had a size of their own (4 to 6 Zombies, and one or two Beetles on top)
 * whatever the army: at a run's start five Zombies came for a keeper with one or two creatures. */
#define WILD_CURVE_DAY1 0.5
#define WILD_CURVE_STEP 0.05
#define WILD_CURVE_TOP 1.2
#define WILD_BUDGET_CIRCLE 5    /* circles from this one out keep their own fixed levels and sizes: no budget there */

enum WildGround {
    WiG_Path = 0, /* unclaimed dirt paths */
    WiG_Water,
    WiG_COUNT
};

/* Minecraft: 70 monsters and 20 water ambient creatures for 289 chunks (scaled to the loaded chunks: the window
 * has 100, the chunked world as many as are loaded) */
static const int wild_caps_289[WiG_COUNT] = {70, 20};
#define WILD_CAP_CHUNKS 289

struct WildSpawn {
    const char *name;
    int weight;
    int min_group, max_group;
};

#define WILD_KINDS 5
struct WildBiome {
    struct WildSpawn on[WiG_COUNT][WILD_KINDS]; /* unused entries have no name */
};

/* Minecraft's monster list (spider 100, skeleton 100, zombie 95 in groups of 4; endermen and witches rare) with
 * Beetles for zombies; water: Flies. In WgBiome order.
 * Zombies in the Spiders' place, at their weight (the user, 2026-11-19: "replace the Spiders from Wild packs with
 * Zombies and give them the same weight"; before, Zombies were an extra entry of 65, 110 in Frozen Hollows and Ancient
 * Ruins). Packs of 4 to 6. Zombies are a mod's creature: without the mod their entry is skipped. */
#define WILD_ZOMBIES {"ZOMBIE", 100, 4, 6}
#define WILD_BASE WILD_ZOMBIES, {"SKELETON", 100, 4, 4}, {"BUG", 95, 4, 4}
#define WILD_FLIES {"FLY", 100, 2, 4}
/* The Sahuagin (the user, 2026-12-15: "a water creature. They will only be found in flooded areas or near water. Some
 * may spawn in water"): packs on water, more of them in the Flooded Grottos; two in three of a pack come already
 * under water (creature_submerge.c). A mod's creature: without the mod the entry is skipped. */
#define WILD_SAHUAGIN {"SAHUAGIN", 60, 2, 4}
#define WILD_SAHUAGIN_SUNK_ONE_IN 3   /* one in three of a pack stands on the water, the others wait under it */
static const struct WildBiome wild_biomes[WG_V6_BIOMES] = { /* version 7's provinces: world_biome_parent */
    {{{WILD_BASE}, {WILD_FLIES, WILD_SAHUAGIN}}},                                                         /* Earthen Caverns */
    {{{WILD_BASE}, {WILD_FLIES, WILD_SAHUAGIN}}},                                                         /* Rocky Depths */
    {{{WILD_BASE, {"HELL_HOUND", 10, 1, 2}}, {WILD_FLIES, WILD_SAHUAGIN}}},                               /* Volcanic Rifts */
    {{{WILD_BASE}, {{"FLY", 150, 2, 4}, {"TENTACLE", 10, 1, 1}, {"SAHUAGIN", 120, 3, 5}}}},                         /* Flooded Grottos */
    {{{{"SKELETON", 180, 4, 4}, WILD_ZOMBIES, {"BUG", 95, 4, 4}, {"GHOST", 10, 1, 1}},
      {WILD_FLIES, WILD_SAHUAGIN}}},                                                                      /* Frozen Hollows */
    {{{{"BUG", 175, 4, 4}, WILD_ZOMBIES, {"SKELETON", 100, 4, 4}},
      {WILD_FLIES, WILD_SAHUAGIN}}},                                                                      /* Sandstone Wastes */
    {{{WILD_BASE}, {WILD_FLIES, WILD_SAHUAGIN}}},                                                         /* Crystal Caverns */
    {{{WILD_BASE, {"GHOST", 10, 1, 1}}, {WILD_FLIES, WILD_SAHUAGIN}}},                                    /* Ancient Ruins */
};

/** The weight of a list entry: none for an empty entry or a creature kind that is not loaded. */
static int wild_weight(const struct WildSpawn *spawn)
{
    if ((spawn->name == NULL) || (get_id(creature_desc, spawn->name) <= 0))
        return 0;
    const char *only = getenv("KFX_WORLD_WILDONLY"); /* test switch: wild packs are of this one kind */
    if ((only != NULL) && (only[0] != 0) && (strcasecmp(spawn->name, only) != 0))
        return 0;
    return spawn->weight;
}

static uint64_t wild_mix(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

struct WildRng {
    uint64_t s;
};

static int wild_rand(struct WildRng *r, int n)
{
    r->s = wild_mix(r->s);
    return (n > 0) ? (int)(r->s % (uint64_t)n) : 0;
}

/* A wild creature of a hunting pack (out of a burrow): its own mark, which the hero AI never writes. (It was "has a
 * human target": the hero AI clears and sets a creature's target as it pleases, so a digging Beetle could stop being
 * a hunter and fade, and an ordinary wild creature could become one; audit 2026-11-11.) */
#define WILD_HUNTER_MARK CHeroTsk_DefendHeart

TbBool world_wild_creature(const struct Thing *thing)
{
    if (!world_endless_active() || (thing->class_id != TCls_Creature) || (thing->owner != PLAYER_GOOD))
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    return !creature_control_invalid(cctrl) && ((cctrl->party.original_objective == CHeroTsk_DefendSpawn) ||
        (cctrl->party.original_objective == WILD_HUNTER_MARK));
}

/** Which ground a wild creature counts against: the water kinds against the water cap. */
static int wild_ground_of(const struct Thing *thing)
{
    const char *name = creature_code_name(thing->model);
    for (int b = 0; b < WG_V6_BIOMES; b++)
        for (int k = 0; k < WILD_KINDS; k++)
            if ((wild_biomes[b].on[WiG_Water][k].name != NULL) && (strcmp(wild_biomes[b].on[WiG_Water][k].name, name) == 0))
                return WiG_Water;
    return WiG_Path;
}

/** The ground a slab offers wild creatures, or -1. */
static int wild_ground_at(MapSlabCoord x, MapSlabCoord y)
{
    if (!world_paged && ((x < 1) || (y < 1) || (x >= game.map_tiles_x - 1) || (y >= game.map_tiles_y - 1)))
        return -1;
    struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb))
        return -1; /* paged mode: a chunk that isn't loaded */
    if ((slb->kind == SlbT_PATH) && (slabmap_owner(slb) == game.neutral_player_num))
        return WiG_Path;
    if (slb->kind == SlbT_WATER)
        return WiG_Water;
    return -1;
}

static long wild_dist2(MapSlabCoord ax, MapSlabCoord ay, MapSlabCoord bx, MapSlabCoord by)
{
    /* (64 bits, at most LONG_MAX: `long` is 32-bit on Windows and the square wrapped from ~46,000 slabs apart, e.g. a view
       in the World Boss arena; audit 2026-11-28) */
    const int64_t d2 = (int64_t)(ax - bx) * (ax - bx) + (int64_t)(ay - by) * (ay - by);
    return (d2 > (int64_t)LONG_MAX) ? LONG_MAX : (long)d2;
}

/** Where the human players are: every human user's view and every human heart (game state, the same on every
 *  machine; a single-player run has its view and its heart). */
#define WILD_MAX_ANCHORS 224 /* every user's view and every human heart (it was 16: on a busy server the views filled
                                it and no heart was left to be an anchor; audit 2026-11-11) */
struct WildPlayer {
    int count;
    MapSlabCoord ax[WILD_MAX_ANCHORS], ay[WILD_MAX_ANCHORS];
    PlayerNumber plyr[WILD_MAX_ANCHORS];  /* whose view or heart */
    uint8_t heart[WILD_MAX_ANCHORS];      /* a heart (not a view) */
};

/** Is a slab within dist of a player: of a human heart, and (unless hearts_only) of a human player's view? */
static TbBool wild_near_player(const struct WildPlayer *pl, MapSlabCoord x, MapSlabCoord y, long dist, TbBool hearts_only)
{
    for (int i = 0; i < pl->count; i++)
        if ((!hearts_only || pl->heart[i]) && (wild_dist2(x, y, pl->ax[i], pl->ay[i]) < dist * dist))
            return true;
    return false;
}

/** The level (1-based) of a keeper's strongest creature; 1 for none. */
int world_keeper_top_level(PlayerNumber plyr_idx)
{
    struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
        return 1;
    int top = 0;
    long guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *thing = thing_get(i);
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (thing_is_invalid(thing) || creature_control_invalid(cctrl))
            break;
        if ((int)cctrl->exp_level + 1 > top)
            top = (int)cctrl->exp_level + 1;
        i = cctrl->players_next_creature_idx;
    }
    return (top > 0) ? top : 1;
}

/* A pack can die among trees or in water. Look for the nearest dirt path
 * through that same patch, without throwing the gem over walls or rock. */
static struct Coord3d wild_loot_floor(struct Coord3d pos)
{
    const MapSlabCoord sx=subtile_slab(pos.x.stl.num), sy=subtile_slab(pos.y.stl.num);
    if (!forest_grass_slab(sx,sy) && wild_ground_at(sx,sy)!=WiG_Water)
        return pos;
    enum { R=WG_CHUNK, Side=2*R+1 };
    uint8_t seen[Side*Side]={0};
    int queue[Side*Side], tail=0;
    const int step[]={-1,1,-Side,Side};
    int start=R*Side+R;
    queue[tail++]=start;
    seen[start]=1;
    for (int head=0; head<tail; ++head)
    {
        int i=queue[head];
        for (int d=0; d<4; ++d)
        {
            const int j=i+step[d];
            if (j<0 || j>=Side*Side || abs(i%Side-j%Side)>1 || seen[j]) continue;
            seen[j]=1;
            const MapSlabCoord x=sx+j%Side-R, y=sy+j/Side-R;
            const int ground=wild_ground_at(x,y);
            if (ground==WiG_Path && !forest_grass_slab(x,y))
            {
                pos.x.val=subtile_coord_center(slab_subtile_center(x));
                pos.y.val=subtile_coord_center(slab_subtile_center(y));
                return pos;
            }
            if (ground==WiG_Path || ground==WiG_Water) queue[tail++]=j;
        }
    }
    return pos;
}

/* A pack is born on one turn. Its first member's index distinguishes packs
 * born together even when their hunting groups break up. Keep the spawn
 * circle in the high byte. Between that and the 16-bit index, store the
 * target plus one so older packs still have zero in that byte. */
static uint32_t wild_reward_pack(uint32_t pack, PlayerNumber keeper)
{
    return (pack & 0xff00ffffu) | ((uint32_t)(keeper + 1) << 16);
}

void world_wild_died(const struct Thing *thing)
{
    if (!world_wild_creature(thing) || netstate_is_client()) /* mp: server */
        return;
    const uint32_t pack = creature_control_get_from_thing(thing)->party.wild_pack;
    if (!pack)
        return;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; i && guard++ <= (long)list->count;)
    {
        const struct Thing *other = thing_get(i);
        if (thing_is_invalid(other))
            return;
        if (other != thing && other->creation_turn == thing->creation_turn && world_wild_creature(other) &&
            creature_control_get_from_thing(other)->party.wild_pack == pack)
            return;
        i = other->next_of_class;
    }
    int grades[WKS_DROP_MAX];
    const uint64_t seed = world_seed() ^ ((uint64_t)(pack & 0xff00ffffu) << 32) ^ (uint32_t)thing->creation_turn;
    const int n = world_keepsake_drop_table(WksSrc_Wild, pack >> 24, seed, grades);
    if (n == 0)
        return;
    const struct Coord3d at = wild_loot_floor(thing->mappos);
    const struct CreatureControl *cc = creature_control_get_from_thing(thing);
    PlayerNumber target = (int)((pack >> 16) & 255) - 1;
    if (target < 0 && cc->party.original_objective == WILD_HUNTER_MARK)
        target = cc->party.target_plyr_idx; /* older save */
    for (int k = 0; k < n; ++k)
    {
        struct Thing *gem = world_keepsake_drop(grades[k], &at, "a beaten wild pack");
        world_reward_assign(gem, target);
    }
}

static struct Thing *wild_spawn(struct WildRng *rng, ThingModel model, MapSlabCoord x, MapSlabCoord y, int level,
    uint32_t *pack, PlayerNumber keeper)
{
    if (!creature_count_below_map_limit(0))
        return INVALID_THING;
    if (!world_rules_wild_packs())
        return INVALID_THING; /* (the world's Game Rules: no wild creatures come, 2026-12-10) */
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(x)) + (MapCoord)(wild_rand(rng, 193) - 96);
    pos.y.val = subtile_coord_center(slab_subtile_center(y)) + (MapCoord)(wild_rand(rng, 193) - 96);
    pos.z.val = 0;
    struct Thing *thing = create_thing_at_position_then_move_to_valid_and_add_light(&pos, TCls_Creature, model,
        PLAYER_GOOD);
    if (thing_is_invalid(thing))
        return INVALID_THING;
    level += world_coop_level_bonus_at_slab(x, y); /* co-op: a level higher by a party's start */
    init_creature_level(thing, (CrtrExpLevel)(level - 1));
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    cctrl->party.objective = CHeroTsk_DefendSpawn;
    cctrl->party.original_objective = CHeroTsk_DefendSpawn; /* marks wild creatures */
    /* A lone lava ambusher owns a pack of one. Only groups share the caller's id. */
    uint32_t solo = 0;
    if (!pack) pack = &solo;
    if (!*pack)
        *pack = wild_reward_pack(((uint32_t)world_keepsake_circle_at(&pos) << 24) | thing->index, keeper);
    cctrl->party.wild_pack = *pack;
    cctrl->party.target_plyr_idx = -1;
    thing->creature.gold_carried = WILD_GOLD_PER_LEVEL * level; /* dropped when it dies (2026-11-11) */
    world_ruletest_wild_spawned(thing); /* (test switch KFX_RULETEST: the packs' rules are checked from outside) */
    return thing;
}

/** One pack try in a random loaded chunk (of the window, or a page of the chunked world); returns how many
 *  spawned. */
static TbBool wild_in_rings(MapSlabCoord x, MapSlabCoord y);
static void wild_roaming_beetles(struct WildRng *rng, struct Thing **members, int n, MapSlabCoord x, MapSlabCoord y,
    int ground, int low, int top, int *counts, uint8_t *hunting, double left);

/* where the wild creatures are this second (filled by world_wild_turn's count, and by the packs it makes) */
static MapSlabCoord wild_room_x[WILD_ROOM_MAX], wild_room_y[WILD_ROOM_MAX];
static int wild_room_count = 0;

static void wild_room_add(MapSlabCoord x, MapSlabCoord y)
{
    if (wild_room_count >= WILD_ROOM_MAX)
        return;
    wild_room_x[wild_room_count] = x;
    wild_room_y[wild_room_count] = y;
    wild_room_count++;
}

/** Is a wild creature within WILD_PACK_ROOM slabs of this place? Then no new pack comes there. */
static TbBool wild_pack_crowded(MapSlabCoord x, MapSlabCoord y)
{
    for (int i = 0; i < wild_room_count; i++)
        if (wild_dist2(x, y, wild_room_x[i], wild_room_y[i]) <= (long)WILD_PACK_ROOM * WILD_PACK_ROOM)
            return true;
    return false;
}

/* when each keeper last got a pack (0: not since the world's start or load: the gap counts from then) */
static GameTurn wild_last_pack[PLAYERS_MAX][2]; /* [0] its last roaming pack, [1] its last burrow */

static GameTurnDelta wild_pack_gap(void)
{
    static long gap = -1;
    if (gap < 0)
    {
        const char *v = getenv("KFX_WORLD_PACKGAP");
        gap = ((v != NULL) && (atol(v) >= 0)) ? atol(v) : WILD_PACK_GAP;
        if (v != NULL)
            SYNCLOG("World: test wild pack gap %ld turns", gap);
    }
    return (GameTurnDelta)gap;
}

/** May a keeper get a pack now (a roaming one, or out of a burrow)? (the first time asked after a start or load, the gap
 *  begins) */
static TbBool wild_pack_due(PlayerNumber plyr_idx, TbBool burrow)
{
    if (world_safe_day())
        return false; /* a safe day and its night: no pack of either kind (world_daynight.c) */
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return false; /* no human keeper's heart among the anchors (a frozen chunk, a co-op seat away): no pack. It was
                         true, which skipped the gap, the Day of Rest and the raid pause (audit 2026-12-09) */
    if (world_pentagram_rest_on(plyr_idx, world_day_number()))
        return false; /* endless (2026-11-27): the Pentagram's Day of Rest: none near this keeper today */
    GameTurn *last = &wild_last_pack[plyr_idx][burrow ? 1 : 0];
    if (*last > game.play_gameturn)
        *last = 0; /* another world since (its turns begin again) */
    if (*last == 0)
        *last = (game.play_gameturn > 0) ? game.play_gameturn : 1;
    if (world_raid_at_dungeon(plyr_idx, WILD_RAID_CLEAR))
        return false; /* its raiders are at its dungeon: no pack on top of them (the threat budget, 2026-11-18). Only
                         while they are there: raiders stay till dawn, and a raid nearly every day kept the night's packs
                         and burrows away (the user, 2026-11-19: "Burrowing Wild Packs don't seem to spawn anymore") */
    const GameTurnDelta since = (GameTurnDelta)(game.play_gameturn - *last);
    return (since >= wild_pack_gap());
}

/** The keeper a roaming pack at this place counts for: the nearest heart's; -1 none. */
static PlayerNumber wild_pack_keeper(const struct WildPlayer *pl, MapSlabCoord x, MapSlabCoord y)
{
    PlayerNumber best = -1;
    long best_d = LONG_MAX;
    for (int a = 0; a < pl->count; a++)
    {
        const long d = wild_dist2(x, y, pl->ax[a], pl->ay[a]);
        if (pl->heart[a] && (d < best_d))
        {
            best_d = d;
            best = pl->plyr[a];
        }
    }
    return best;
}

/** The threat budget of a pack at this place counting for this keeper (WILD_CURVE_DAY1): < 0 no limit (no keeper, or
 *  circles WILD_BUDGET_CIRCLE and out); 0 none (the keeper has no creatures but Imps: no pack, as its raids wait). */
static double wild_budget(PlayerNumber plyr_idx, MapSlabCoord x, MapSlabCoord y, struct WorldArmy *army)
{
    memset(army, 0, sizeof(*army));
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_COUNT) || !world_player_is_human(plyr_idx))
        return -1.0;
    if (world_circle_at_engine_slab(x, y) >= WILD_BUDGET_CIRCLE)
        return -1.0;
    world_threat_army(plyr_idx, army);
    if ((army->count <= 0) || (army->power <= 0.0))
        return 0.0;
    double curve = WILD_CURVE_DAY1 + WILD_CURVE_STEP * (double)(world_seat_day(plyr_idx) - 1);
    if (curve > WILD_CURVE_TOP)
        curve = WILD_CURVE_TOP;
    if (curve < WILD_CURVE_DAY1)
        curve = WILD_CURVE_DAY1;
    return army->power * curve;
}

/** Can the budget (< 0: no limit) buy one more of this kind at this level, with so much spent already? */
static TbBool wild_affords(double budget, double spent, ThingModel model, int level)
{
    return (budget < 0.0) || (spent + world_threat_power(model, level) <= budget);
}

/** The log of a pack the budget didn't buy: once a WILD_PACK_GAP a keeper at most (the tries come every second). */
static void wild_budget_note(PlayerNumber plyr_idx, const char *what, const struct WorldArmy *army, double budget)
{
    static GameTurn noted[PLAYERS_MAX];
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return;
    GameTurn *last = &noted[plyr_idx];
    if ((*last != 0) && (*last <= game.play_gameturn) && (game.play_gameturn - *last < (GameTurn)WILD_PACK_GAP))
        return;
    *last = (game.play_gameturn > 0) ? game.play_gameturn : 1;
    if (army->count <= 0)
        SYNCLOG("World: no %s for player %d: no creatures but Imps yet (one comes when a creature is there)", what,
            (int)plyr_idx);
    else
        SYNCLOG("World: no %s for player %d: its army (%d creatures, power %.0f) buys none of it (budget %.0f on the"
            " dungeon's day %ld)", what, (int)plyr_idx, army->count, army->power, budget, world_seat_day(plyr_idx));
}

/** The end of a pack's log line: what it cost of the budget. */
static void wild_budget_text(char *buf, size_t n, PlayerNumber plyr_idx, double budget, double spent,
    const struct WorldArmy *army)
{
    if (budget < 0.0)
        buf[0] = 0;
    else
        snprintf(buf, n, "; power %.0f of a budget of %.0f (player %d's army: %d creatures, power %.0f)", spent, budget,
            (int)plyr_idx, army->count, army->power);
}

TbBool world_wild_from_last_night(const struct Thing *thing)
{
    return world_wild_creature(thing) && ((GameTurn)thing->creation_turn < world_daylight_began());
}

/* A dug tunnel, a bridge and a courtyard are not natural cave floor.
 * Test both the current slab and the underlying generated terrain. */
TbBool world_wild_cave(MapSlabCoord x, MapSlabCoord y)
{
    if (wild_ground_at(x,y)!=WiG_Path || world_circle_at_engine_slab(x,y)<2 ||
        world_biome_at_engine_slab(x,y)>=WG_V6_BIOMES || !world_generator()) return false;
    int64_t wx, wy;
    world_slab_to_world(x,y,&wx,&wy);
    return wg_terrain_at(world_generator(),wx,wy)==WgS_Path;
}

TbBool world_wild_perch(MapSlabCoord x, MapSlabCoord y)
{
    return wild_ground_at(x,y)==WiG_Path && forest_perch(x,y) &&
        world_biome_at_engine_slab(x,y)==WgB_DarkForest &&
        !forest_elf_shadow_strength(slab_subtile(x,0),slab_subtile(y,0));
}

static TbBool wild_ambush(struct Thing *thing, struct WildRng *rng, TbBool forest, TbBool trap)
{
    if (forest) {
        thing->flags |= TAF_Perched;
    } else if (trap) {
        if (!creature_submerge_begin(thing,true)) return false;
        thing->flags |= TAF_WaterAmbush;
    } else if (creature_submerge_model(thing->model) && wild_rand(rng,WILD_SAHUAGIN_SUNK_ONE_IN)!=0) {
        creature_submerge_begin(thing,true);
    }
    return true;
}

struct Thing *world_wild_test_member(const char *name, MapSlabCoord x, MapSlabCoord y, uint32_t *pack)
{
    struct WildRng rng={7};
    int m=get_id(creature_desc,name);
    if (m<=0 || !world_ruletest_on()) return INVALID_THING;
    struct Thing *t=wild_spawn(&rng,m,x,y,2,pack,PLAYER0);
    if (thing_exists(t) && fire_troll_is_model(m))
        fire_troll_submerge_at_once(t);
    else if (thing_exists(t))
        wild_ambush(t,&rng,!strcmp(name,"FOREST_ELF"),!strcmp(name,"SAHUAGIN"));
    return t;
}

static int wild_pack(struct WildRng *rng, const struct WildPlayer *pl, int *counts, const int *wild_caps, uint8_t *hunting)
{
    MapSlabCoord x, y;
    if (world_is_chunked())
    {
        const int n = wp_count();
        if (n <= 0)
            return 0;
        int k = wild_rand(rng, n);
        struct WorldPage *pg = wp_first();
        while ((k-- > 0) && (pg != NULL))
            pg = pg->next;
        if (pg == NULL)
            return 0;
        x = (MapSlabCoord)pg->cx * WORLD_CHUNK_SLABS + wild_rand(rng, WORLD_CHUNK_SLABS);
        y = (MapSlabCoord)pg->cy * WORLD_CHUNK_SLABS + wild_rand(rng, WORLD_CHUNK_SLABS);
    } else
    {
        const int lcx = wild_rand(rng, WORLD_WINDOW_CHUNKS), lcy = wild_rand(rng, WORLD_WINDOW_CHUNKS);
        x = 1 + lcx * WORLD_CHUNK_SLABS + wild_rand(rng, WORLD_CHUNK_SLABS);
        y = 1 + lcy * WORLD_CHUNK_SLABS + wild_rand(rng, WORLD_CHUNK_SLABS);
    }
    if (world_apart_engine_slab(x, y))
        return 0; /* the world apart (a World Boss's arena): nothing of the wild is there */
    const TbBool fire_pushed = world_watchfire_push(&x, &y); /* a watchfire's light: the pack comes at its edge, bigger */
    const int ground = wild_ground_at(x, y);
    if ((ground < 0) || (counts[ground] >= wild_caps[ground]))
        return 0;
    if (wild_pack_crowded(x, y))
        return 0; /* wild creatures are there already */
    const PlayerNumber keeper = wild_pack_keeper(pl, x, y);
    if (!wild_pack_due(keeper, false))
        return 0; /* that keeper had a pack not long ago */
    struct WorldArmy army;
    const double budget = wild_budget(keeper, x, y, &army); /* the threat budget (2026-12-09) */
    if (budget == 0.0)
    {
        wild_budget_note(keeper, "wild pack", &army, budget);
        return 0;
    }
    int biome = world_biome_at_engine_slab(x, y);
    if (biome == WgB_DeadMans) /* Dead Man's Land: nothing lives there (version 7) */
        return 0;
    const TbBool modern=world_gen_version()>=WG_FOREST_VERSION;
    const TbBool forest=biome==WgB_DarkForest && ground==WiG_Path;
    struct WildSpawn list[WILD_KINDS];
    memcpy(list, wild_biomes[world_biome_parent(biome)].on[ground], sizeof(list));
    if (forest) {
        if (!world_wild_perch(x,y)) return 0;
        memset(list,0,sizeof(list));
        list[0]=(struct WildSpawn){"FOREST_ELF",100,2,4};
    } else if (modern && ground==WiG_Path && world_wild_cave(x,y)) {
        list[WILD_KINDS-1]=(struct WildSpawn){"EARTH_ELEMENTAL",65,1,3};
    }
    /* the levels first: the budget buys a kind only if it buys one of it at the pack's lowest level */
    const int top = world_circles_wild_level_at_slab(x, y, 1, NULL);
    const int low = (top - WILD_LEVEL_SPREAD > 1) ? top - WILD_LEVEL_SPREAD : 1;
    int weight[WILD_KINDS];
    int total = 0;
    TbBool priced_out = false;
    for (int k = 0; k < WILD_KINDS; k++)
    {
        weight[k] = wild_weight(&list[k]);
        if ((weight[k] > 0) && !wild_affords(budget, 0.0, (ThingModel)get_id(creature_desc, list[k].name), low))
        {
            weight[k] = 0;
            priced_out = true;
        }
        total += weight[k];
    }
    if (total <= 0)
    {
        if (priced_out)
            wild_budget_note(keeper, "wild pack", &army, budget);
        return 0;
    }
    int r = wild_rand(rng, total), k = 0;
    while ((k < WILD_KINDS - 1) && (r >= weight[k]))
    {
        r -= weight[k];
        k++;
    }
    if (list[k].name == NULL)
        return 0;
    TbBool season_flies = false;
    const int season_extra = world_season_pack_extra(ground == WiG_Water, &season_flies); /* the seasons */
    const long model = (season_flies && !forest) ? get_id(creature_desc, "FLY") : get_id(creature_desc, list[k].name);
    if (model <= 0)
        return 0;
    int group = list[k].min_group + wild_rand(rng, list[k].max_group - list[k].min_group + 1) + season_extra +
        (fire_pushed ? 1 : 0);
    /* endless (2026-11-27): the Pentagram's Wild Bane: a pack within 30 slabs of such a keeper's Heart is one smaller */
    for (int a = 0; (a < pl->count) && (group > 1); a++)
        if (pl->heart[a] && (wild_dist2(x, y, pl->ax[a], pl->ay[a]) < 30L * 30L) &&
            (world_pentagram_fx(pl->plyr[a], WFX_WILD_BANE) > 0))
        {
            group--;
            break;
        }
    const TbBool stone=!strcmp(creature_code_name(model),"EARTH_ELEMENTAL");
    const TbBool trap=modern && ground==WiG_Water && !strcmp(creature_code_name(model),"SAHUAGIN");
    const MapSlabCoord px = x, py = y;
    /* circles (world_circles.c): a pack is as strong as the circle it appears in (its levels, worked out above, logged) */
    (void)world_circles_wild_level_at_slab(x, y, 1, "a wild pack");
    int made = 0;
    double spent = 0.0;
    TbBool spent_out = false;
    uint32_t loot_pack = 0;
    struct Thing *members[16];
    for (int m = 0; (m < group) && (counts[ground] < wild_caps[ground]) && !spent_out; m++)
    {
        for (int t = 0; t < WILD_MEMBER_TRIES; t++)
        {
            if (forest || trap || stone) {
                x=px;
                y=py;
                if (m || t) {
                    x+=wild_rand(rng,4)-wild_rand(rng,4);
                    y+=wild_rand(rng,4)-wild_rand(rng,4);
                }
                if ((forest && !world_wild_perch(x,y)) || (stone && !world_wild_cave(x,y))) continue;
            } else {
                x += wild_rand(rng, WILD_JITTER) - wild_rand(rng, WILD_JITTER);
                y += wild_rand(rng, WILD_JITTER) - wild_rand(rng, WILD_JITTER);
                if (modern && ground==WiG_Path && world_biome_at_engine_slab(x,y)==WgB_DarkForest) continue;
            }
            if ((wild_ground_at(x, y) != ground) || wild_near_player(pl, x, y, WILD_MIN_DIST, true) || wild_in_rings(x, y))
                continue;
            int lv = low + wild_rand(rng, top - low + 1);
            if (!wild_affords(budget, spent, (ThingModel)model, lv))
                lv = low; /* the budget's last member: the pack's lowest level, if that fits */
            if (!wild_affords(budget, spent, (ThingModel)model, lv))
            {
                spent_out = true; /* the budget is spent: the pack is complete */
                break;
            }
            struct Thing *thing = wild_spawn(rng, (ThingModel)model, x, y, lv, &loot_pack, keeper);
            if (!thing_is_invalid(thing))
            {
                if (!wild_ambush(thing,rng,forest,trap)) {
                    delete_thing_structure(thing,0);
                    continue;
                }
                spent += world_threat_power((ThingModel)model, lv);
                counts[ground]++;
                if (made < 16)
                    members[made] = thing;
                made++;
            }
            break;
        }
    }
    if (made > 0)
    {
        if ((keeper >= 0) && (keeper < PLAYERS_MAX))
        {
            wild_last_pack[keeper][0] = game.play_gameturn;
        }
        for (int m = 0; m < min(made, 16); m++)
            wild_room_add(subtile_slab(members[m]->mappos.x.stl.num), subtile_slab(members[m]->mappos.y.stl.num));
        char btext[160];
        wild_budget_text(btext, sizeof(btext), keeper, budget, spent, &army);
        SYNCLOG("World: %d wild %s (levels %d-%d) round engine slab (%d,%d), %s%s%s", made, list[k].name, low, top,
            (int)px, (int)py, wg_biome_name(biome), world_is_day() ? " (by day)" : "", btext);
        /* A visible escort gives away a trap and orders the hidden
         * creatures to abandon their tree or water to follow a digger. */
        if (!forest && !trap)
            wild_roaming_beetles(rng, members, min(made, 16), px, py, ground, low, top, counts, hunting,
                (budget < 0.0) ? -1.0 : budget - spent);
    }
    return made;
}

/******************************************************************************/
/* Burrows and digging Beetles (2026-11-11). Packs needed open, unclaimed ground to appear on, which a keeper who
 * hasn't dug far doesn't have, and then stood where they appeared. Now, at night, a pack also breaks out of the earth
 * in a band round each keeper's heart: the game opens a small burrow and the pack appears in it, led by a Beetle or
 * two that dig a tunnel towards imps that are digging (else towards any of the keeper's creatures outside their own
 * ground); the rest follow. Beetles dig earth only: not rock, not walls, not claimed ground. At dawn the burrows and
 * tunnels that are still unclaimed and empty fall in again (they are kept in the save: WBT1). */
#define WILD_BURROW_MIN 24           /* slabs from the heart, at least */
#define WILD_BURROW_MAX 60
#define WILD_BURROW_ONE_IN 90        /* per second and keeper */
#define WILD_BURROW_ONE_IN_EARLY 150 /* the first nights */
#define WILD_BURROW_EARLY_NIGHTS 4   /* a dungeon's own nights: packs of two to its 4th, then of four */
#define WILD_IMP_MIN 12              /* the user, 2026-11-15: packs break out 12 to 20 slabs from the keeper's Imps */
#define WILD_IMP_MAX 20
#define WILD_WALL_COST 60            /* a breakable fortified wall on a Beetle's way: a minute's work (earth is 3) */
#define WILD_HUNT_MAX 8              /* wild creatures hunting one keeper at most */
#define WILD_DIG_TURNS 60            /* a Beetle digs a slab of earth in 3 seconds */
#define WILD_WALK_TURNS 30
#define WILD_HUNT_REACH 90           /* slabs: how far a Beetle looks for its keeper's imps and creatures */
#define WILD_SITE_MIN 48             /* slabs from the heart: imps digging or mining further out are a work site, and
                                        burrows open round them (2026-11-13) */
#define WILD_MAX_TUNNEL 4096
#define WILD_RAID_KEEP 8             /* slabs: a raid's tunnel this near a raider stays open (it falls in behind them) */
#define WILD_RAID_KEPT 64            /* raiders looked at for that, at most */
#define WILD_MAX_DIGGERS 48
#define WILD_DIG_PHASES 5            /* a digger gets its turn every fifth pass (a pass every fourth turn: once a second) */
#define WILD_COLLAPSE_A_PASS 5       /* slabs that fall in in one pass (about 25 a second) */

struct WildTunnel {
    int64_t x, y;                    /* world slabs */
};
static struct WildTunnel wild_tunnel[WILD_MAX_TUNNEL];
static int wild_tunnels = 0;

struct WildDigger {
    ThingIndex idx;                  /* 0: free */
    GameTurn made;                   /* the Beetle's creation turn (the index may be used again) */
    PlayerNumber plyr;               /* the keeper it hunts */
    uint32_t pack;
    GameTurn next;                   /* its next step */
    uint8_t blocked;
    uint8_t walking;                 /* it found a way to walk (logged once) */
    uint16_t steps;
    uint8_t has_head;
    uint8_t stall;                   /* steps without getting nearer */
    int32_t best;                    /* the nearest it got to what it hunts (slabs; 0: not yet) */
    int64_t head_x, head_y;          /* the tunnel's head, world slabs: it digs on from there, wherever it wandered */
    int64_t trail_x[8], trail_y[8];  /* the head's last places: not stepped on again (no going round in circles) */
    int8_t last_dx, last_dy;
    int32_t target_x, target_y;      /* the engine slab it went for last (a new target starts the stall count again) */
    uint8_t arrived;                 /* it reached its target (logged once) */
    uint8_t site;                    /* its burrow opened by imps at work far from home (for the log) */
};
static struct WildDigger wild_digger[WILD_MAX_DIGGERS];
static uint32_t wild_pack_serial = 0;

void world_wild_seat_started(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return;
    /* (2026-12-09) a dungeon that starts again (Start again, the Keeper panel's reset, a new seat) waits a whole
       WILD_PACK_GAP for its first roaming pack and its first burrow, as after a world's start. The old dungeon's
       clocks had run out: five Zombies came 37 seconds after a reset (the user's log, turn 43826 to 44563). */
    const GameTurn now = (game.play_gameturn > 0) ? game.play_gameturn : 1;
    wild_last_pack[plyr_idx][0] = now;
    wild_last_pack[plyr_idx][1] = now;
    /* the packs that hunted the old dungeon give up the hunt where they are, and their Beetles stop digging to it */
    int stopped = 0, gave_up = 0;
    for (int j = 0; j < WILD_MAX_DIGGERS; j++)
    {
        if ((wild_digger[j].idx == 0) || (wild_digger[j].plyr != plyr_idx))
            continue;
        memset(&wild_digger[j], 0, sizeof(wild_digger[j]));
        stopped++;
    }
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long i = slist->index;
    long guard = 0;
    while ((i != 0) && (guard++ <= (long)slist->count))
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if (!world_wild_creature(thing))
            continue;
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if ((cctrl->party.original_objective != WILD_HUNTER_MARK) || (cctrl->party.target_plyr_idx != plyr_idx))
            continue;
        cctrl->party.original_objective = CHeroTsk_DefendSpawn;
        cctrl->party.objective = CHeroTsk_DefendSpawn;
        cctrl->party.target_plyr_idx = -1;
        gave_up++;
    }
    SYNCLOG("World: player %d's dungeon starts: its first wild pack and burrow wait %ld turns (%d wild creatures hunting"
        " it give up, %d Beetles stop digging)", (int)plyr_idx, (long)wild_pack_gap(), gave_up, stopped);
}

void world_wild_reset(void)
{
    memset(wild_last_pack, 0, sizeof(wild_last_pack));
    wild_tunnels = 0;
    memset(wild_digger, 0, sizeof(wild_digger));
}

static int wild_diggers_used(void)
{
    int n = 0;
    for (int k = 0; k < WILD_MAX_DIGGERS; k++)
        if (wild_digger[k].idx != 0)
            n++;
    return n;
}

/* WBT1: the tunnels (count, world slabs); then the Beetles that dig (count, the size of one, the records): a load, a
 * server's restart or a resync left packs hunting with nobody digging (audit 2026-11-11) */
size_t world_wild_save_size(void)
{
    const int diggers = wild_diggers_used();
    if ((wild_tunnels <= 0) && (diggers == 0))
        return 0;
    return 4 + (size_t)wild_tunnels * sizeof(struct WildTunnel) + 8 + (size_t)diggers * sizeof(struct WildDigger);
}

void world_wild_save(uint8_t *buf)
{
    const uint32_t n = (uint32_t)wild_tunnels;
    memcpy(buf, &n, 4);
    memcpy(buf + 4, wild_tunnel, (size_t)n * sizeof(struct WildTunnel));
    buf += 4 + (size_t)n * sizeof(struct WildTunnel);
    const uint32_t head[2] = {(uint32_t)wild_diggers_used(), (uint32_t)sizeof(struct WildDigger)};
    memcpy(buf, head, 8);
    buf += 8;
    for (int k = 0; k < WILD_MAX_DIGGERS; k++)
    {
        if (wild_digger[k].idx == 0)
            continue;
        memcpy(buf, &wild_digger[k], sizeof(struct WildDigger));
        buf += sizeof(struct WildDigger);
    }
}

TbBool world_wild_load(const uint8_t *buf, size_t len)
{
    world_wild_reset();
    uint32_t n = 0;
    if (len < 4)
        return false;
    memcpy(&n, buf, 4);
    if ((n > WILD_MAX_TUNNEL) || (len < 4 + (size_t)n * sizeof(struct WildTunnel)))
        return false;
    memcpy(wild_tunnel, buf + 4, (size_t)n * sizeof(struct WildTunnel));
    wild_tunnels = (int)n;
    /* the diggers, when the save has them and their record is this build's */
    const size_t at = 4 + (size_t)n * sizeof(struct WildTunnel);
    if (len >= at + 8)
    {
        uint32_t head[2];
        memcpy(head, buf + at, 8);
        if ((head[1] == sizeof(struct WildDigger)) && (head[0] <= WILD_MAX_DIGGERS) &&
            (len >= at + 8 + (size_t)head[0] * sizeof(struct WildDigger)))
        {
            memcpy(wild_digger, buf + at + 8, (size_t)head[0] * sizeof(struct WildDigger));
            for (uint32_t k = 0; k < head[0]; k++)
                if (wild_digger[k].pack > wild_pack_serial)
                    wild_pack_serial = wild_digger[k].pack;
        }
    }
    return true;
}

/** Earth a burrow can open in and a Beetle can dig: nobody's, and not rock, gold, a wall or a room. */
static TbBool wild_earth_at(MapSlabCoord x, MapSlabCoord y)
{
    if (!world_paged && ((x < 2) || (y < 2) || (x >= game.map_tiles_x - 2) || (y >= game.map_tiles_y - 2)))
        return false;
    const struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb))
        return false;
    return ((slb->kind == SlbT_EARTH) || (slb->kind == SlbT_TORCHDIRT)) && (slabmap_owner(slb) == game.neutral_player_num);
}

/** Ground a wild creature may walk over on its way: nobody's open path. */
static TbBool wild_open_at(MapSlabCoord x, MapSlabCoord y)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    return !slabmap_block_invalid(slb) && (slb->kind == SlbT_PATH) && (slabmap_owner(slb) == game.neutral_player_num);
}

/** Opens a slab of earth and remembers it, to fall in again at dawn. */
static void wild_open_slab(MapSlabCoord x, MapSlabCoord y)
{
    place_slab_type_on_map(SlbT_PATH, slab_subtile_center(x), slab_subtile_center(y), game.neutral_player_num, 0);
    if (wild_tunnels < WILD_MAX_TUNNEL)
    {
        world_slab_to_world(x, y, &wild_tunnel[wild_tunnels].x, &wild_tunnel[wild_tunnels].y);
        wild_tunnels++;
    }
}

void world_wild_tunnel_slab(MapSlabCoord x, MapSlabCoord y)
{
    wild_open_slab(x, y);
}

void world_wild_raid_dug(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    /* a raid Tunneller dug a slab out (the user, 2026-11-22: "close up their tunnels behind them the way that we close
       the Wild Packs' tunnels"): it falls in like a wild tunnel, by day, once it is nobody's, empty and no raider is
       near (WILD_RAID_KEEP) */
    const MapSlabCoord x = subtile_slab(stl_x), y = subtile_slab(stl_y);
    if (!world_endless_active() || !wild_open_at(x, y) || (wild_tunnels >= WILD_MAX_TUNNEL))
        return;
    world_slab_to_world(x, y, &wild_tunnel[wild_tunnels].x, &wild_tunnel[wild_tunnels].y);
    wild_tunnels++;
}

static TbBool wild_creature_on_slab(MapSlabCoord x, MapSlabCoord y)
{
    for (int dy = 0; dy < STL_PER_SLB; dy++)
    {
        for (int dx = 0; dx < STL_PER_SLB; dx++)
        {
            const struct Map *mapblk = get_map_block_at(slab_subtile(x, dx), slab_subtile(y, dy));
            long guard = 0;
            for (ThingIndex i = get_mapwho_thing_index(mapblk); (i != 0) && (guard++ < THINGS_COUNT);)
            {
                const struct Thing *thing = thing_get(i);
                if (thing_is_invalid(thing))
                    break;
                /* a creature, or what one left there: its gold, a raid's book, a body (audit 2026-11-11) */
                if ((thing->class_id == TCls_Creature) || (thing->class_id == TCls_Object) ||
                    (thing->class_id == TCls_DeadCreature))
                    return true;
                i = thing->next_on_mapblk;
            }
        }
    }
    return false;
}

/* A keeper's creatures out by the tunnels keep their way home open (a player's report, 2026-12-16: creatures that
   fought raiders in their tunnel were shut in when it fell in round them - only the slab each stood on was spared, and
   once the raiders were gone nothing else kept it). Each one off its keeper's ground and near a tunnel is followed
   home over open ground (breadth first, the four sides, in a box of WILD_WAYOUT_BOX slabs round it), and the tunnel
   slabs of that way stay open; with no way home in the box, every tunnel slab it can walk to stays open. So a tunnel
   still falls in behind a creature, never between it and home. */
#define WILD_WAYOUT_BOX 64           /* slabs round a creature its way home is looked for in */
#define WILD_WAYOUT_CELL 16          /* slabs a side of the cells the tunnels are looked up by */
#define WILD_WAYOUT_CELLS 50000      /* slabs looked at in one pass, at most (a full box is 16641) */
#define WILD_SLAB_SET 8192           /* a power of two, twice WILD_MAX_TUNNEL */
#define WILD_BFS_SIDE (2 * WILD_WAYOUT_BOX + 1)

/* engine slabs, looked up by place: the open tunnel slabs (value: the first index in wild_tunnel), the cells they are in */
struct WildSlabSet {
    MapSlabCoord x[WILD_SLAB_SET], y[WILD_SLAB_SET];
    int16_t v[WILD_SLAB_SET];        /* -1: empty */
};
static struct WildSlabSet wild_open_set, wild_cell_set;
static uint8_t wild_needed[WILD_MAX_TUNNEL]; /* by wild_open_set's index: a creature's way home */
static int32_t wild_bfs_from[WILD_BFS_SIDE * WILD_BFS_SIDE];
static int32_t wild_bfs_queue[WILD_BFS_SIDE * WILD_BFS_SIDE];
static uint32_t wild_bfs_seen[WILD_BFS_SIDE * WILD_BFS_SIDE];
static uint32_t wild_bfs_mark = 0;

static uint32_t wild_set_hash(MapSlabCoord x, MapSlabCoord y)
{
    return (((uint32_t)x * 73856093u) ^ ((uint32_t)y * 19349663u)) & (WILD_SLAB_SET - 1);
}

static void wild_set_put(struct WildSlabSet *s, MapSlabCoord x, MapSlabCoord y, int16_t v)
{
    uint32_t h = wild_set_hash(x, y);
    for (int n = 0; n < WILD_SLAB_SET; n++, h = (h + 1) & (WILD_SLAB_SET - 1))
    {
        if (s->v[h] < 0)
        {
            s->x[h] = x;
            s->y[h] = y;
            s->v[h] = v;
            return;
        }
        if ((s->x[h] == x) && (s->y[h] == y))
            return; /* (a slab listed twice: the first stays) */
    }
}

static int wild_set_get(const struct WildSlabSet *s, MapSlabCoord x, MapSlabCoord y)
{
    uint32_t h = wild_set_hash(x, y);
    for (int n = 0; n < WILD_SLAB_SET; n++, h = (h + 1) & (WILD_SLAB_SET - 1))
    {
        if (s->v[h] < 0)
            return -1;
        if ((s->x[h] == x) && (s->y[h] == y))
            return s->v[h];
    }
    return -1;
}

/** Can a keeper's creature walk over this slab (open ground; a door only when it is its own keeper's)? */
static TbBool wild_walkable_for(MapSlabCoord x, MapSlabCoord y, PlayerNumber owner)
{
    if ((x < 0) || (y < 0) || (x >= game.map_tiles_x) || (y >= game.map_tiles_y))
        return false;
    const struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb) || (slb->kind == SlbT_LAVA))
        return false;
    if (slab_kind_is_door(slb->kind))
        return (slabmap_owner(slb) == owner);
    const struct SlabConfigStats *slabst = get_slab_kind_stats(slb->kind);
    return (slabst->block_flags & (SlbAtFlg_Filled | SlbAtFlg_Digable | SlbAtFlg_Valuable)) == 0;
}

/** A keeper's creature out on ground that isn't its keeper's (not a hero, a wild creature, a view's spirit, one held
 *  in the Hand, dying or another keeper's captive)? */
static TbBool wild_keeper_creature_out(const struct Thing *thing)
{
    if ((thing->owner == PLAYER_GOOD) || (thing->owner == game.neutral_player_num) || (thing->owner >= PLAYERS_COUNT) ||
        world_wild_creature(thing) || thing_is_picked_up(thing) || creature_is_dying(thing) || creature_is_kept_in_custody(thing))
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || flag_is_set(cctrl->creature_state_flags, TF2_Spectator))
        return false;
    const struct SlabMap *slb = get_slabmap_for_subtile(thing->mappos.x.stl.num, thing->mappos.y.stl.num);
    return !slabmap_block_invalid(slb) && (slabmap_owner(slb) != thing->owner);
}

/** Is a tunnel slab within about WILD_WAYOUT_BOX slabs (by its cell)? */
static TbBool wild_tunnel_near(MapSlabCoord x, MapSlabCoord y)
{
    const int r = WILD_WAYOUT_BOX / WILD_WAYOUT_CELL;
    const MapSlabCoord cx = x / WILD_WAYOUT_CELL, cy = y / WILD_WAYOUT_CELL;
    for (int j = -r; j <= r; j++)
        for (int i = -r; i <= r; i++)
            if (wild_set_get(&wild_cell_set, cx + i, cy + j) >= 0)
                return true;
    return false;
}

/* the last search this pass (a creature inside it, of the same keeper, shares its way home: a group fighting together
   costs one search) */
static MapSlabCoord wild_tree_x0, wild_tree_y0;
static PlayerNumber wild_tree_owner;
static TbBool wild_tree_valid = false, wild_tree_home = false;

/** Marks the tunnel slabs from cell c back to the search's start (wild_bfs_from); how many were not marked yet. */
static int wild_mark_back(MapSlabCoord x0, MapSlabCoord y0, int32_t c)
{
    const int32_t start = WILD_WAYOUT_BOX * WILD_BFS_SIDE + WILD_WAYOUT_BOX;
    int marked = 0;
    for (long guard = 0; guard < (long)WILD_BFS_SIDE * WILD_BFS_SIDE; guard++, c = wild_bfs_from[c])
    {
        const int k = wild_set_get(&wild_open_set, x0 + c % WILD_BFS_SIDE, y0 + c / WILD_BFS_SIDE);
        if ((k >= 0) && !wild_needed[k])
        {
            wild_needed[k] = 1;
            marked++;
        }
        if (c == start)
            break;
    }
    return marked;
}

/** Marks the tunnel slabs of the way home of a keeper's creature at (sx,sy) as needed (wild_needed); with no way home
 *  in the box, every tunnel slab it can walk to. How many it marked; -1: the pass's budget of slabs looked at ran out. */
static int wild_keep_way_home(PlayerNumber owner, MapSlabCoord sx, MapSlabCoord sy, long *budget)
{
    if (wild_tree_valid && (owner == wild_tree_owner))
    {
        const MapSlabCoord bx = sx - wild_tree_x0, by = sy - wild_tree_y0;
        if ((bx >= 0) && (by >= 0) && (bx < WILD_BFS_SIDE) && (by < WILD_BFS_SIDE) &&
            (wild_bfs_seen[by * WILD_BFS_SIDE + bx] == wild_bfs_mark))
            /* inside the last search: to its start, whose way home is marked (or with none, all it reached is) */
            return wild_tree_home ? wild_mark_back(wild_tree_x0, wild_tree_y0, by * WILD_BFS_SIDE + bx) : 0;
    }
    const MapSlabCoord x0 = sx - WILD_WAYOUT_BOX, y0 = sy - WILD_WAYOUT_BOX;
    if (++wild_bfs_mark == 0)
    {
        memset(wild_bfs_seen, 0, sizeof(wild_bfs_seen));
        wild_bfs_mark = 1;
    }
    wild_tree_valid = false;
    const int32_t start = WILD_WAYOUT_BOX * WILD_BFS_SIDE + WILD_WAYOUT_BOX;
    long head = 0, tail = 0;
    wild_bfs_seen[start] = wild_bfs_mark;
    wild_bfs_from[start] = start;
    wild_bfs_queue[tail++] = start;
    int32_t home = -1;
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    while ((head < tail) && (home < 0))
    {
        if (--(*budget) < 0)
            return -1;
        const int32_t c = wild_bfs_queue[head++];
        const int cx = c % WILD_BFS_SIDE, cy = c / WILD_BFS_SIDE;
        for (int d = 0; d < 4; d++)
        {
            const int nx = cx + dx[d], ny = cy + dy[d];
            if ((nx < 0) || (ny < 0) || (nx >= WILD_BFS_SIDE) || (ny >= WILD_BFS_SIDE))
                continue;
            const int32_t n = ny * WILD_BFS_SIDE + nx;
            if ((wild_bfs_seen[n] == wild_bfs_mark) || !wild_walkable_for(x0 + nx, y0 + ny, owner))
                continue;
            wild_bfs_seen[n] = wild_bfs_mark;
            wild_bfs_from[n] = c;
            wild_bfs_queue[tail++] = n;
            if (slabmap_owner(get_slabmap_block(x0 + nx, y0 + ny)) == owner)
            {
                home = n;
                break;
            }
        }
    }
    wild_tree_valid = true;
    wild_tree_owner = owner;
    wild_tree_x0 = x0;
    wild_tree_y0 = y0;
    wild_tree_home = (home >= 0);
    if (home >= 0)
        return wild_mark_back(x0, y0, home);
    int marked = 0;
    for (long q = 0; q < tail; q++)
    {
        const int32_t c = wild_bfs_queue[q];
        const int k = wild_set_get(&wild_open_set, x0 + c % WILD_BFS_SIDE, y0 + c / WILD_BFS_SIDE);
        if ((k >= 0) && !wild_needed[k])
        {
            wild_needed[k] = 1;
            marked++;
        }
    }
    return marked;
}

/** This pass's open tunnel slabs, and the ways home of the keepers' creatures out by them (wild_needed). How many
 *  tunnel slabs those ways keep open; -1: too many creatures out to follow them all home this pass (nothing may fall). */
static int wild_ways_home(void)
{
    memset(wild_open_set.v, 0xFF, sizeof(wild_open_set.v));
    memset(wild_cell_set.v, 0xFF, sizeof(wild_cell_set.v));
    memset(wild_needed, 0, sizeof(wild_needed));
    wild_tree_valid = false;
    int open = 0;
    for (int i = 0; i < wild_tunnels; i++)
    {
        MapSlabCoord x, y;
        if (!world_engine_slab(wild_tunnel[i].x, wild_tunnel[i].y, &x, &y) || !wild_open_at(x, y))
            continue;
        wild_set_put(&wild_open_set, x, y, (int16_t)i);
        wild_set_put(&wild_cell_set, x / WILD_WAYOUT_CELL, y / WILD_WAYOUT_CELL, 0);
        open++;
    }
    if (open == 0)
        return 0;
    int marked = 0;
    long budget = WILD_WAYOUT_CELLS;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = slist->index; (i != 0) && (guard++ <= (long)slist->count);)
    {
        const struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if (!wild_keeper_creature_out(thing))
            continue;
        const MapSlabCoord x = subtile_slab(thing->mappos.x.stl.num), y = subtile_slab(thing->mappos.y.stl.num);
        if (!wild_tunnel_near(x, y))
            continue;
        const int m = wild_keep_way_home(thing->owner, x, y, &budget);
        if (m < 0)
            return -1;
        marked += m;
    }
    return marked;
}

/** By day, once a second: the burrows and tunnels that are still nobody's, open and empty fall in again; the ones
 *  somebody claimed or built on are theirs and are forgotten; the ones in ground that isn't loaded wait. */
static struct Thing *wild_digger_thing(const struct WildDigger *dg);
static void wild_collapse_turn(void)
{
    if (wild_tunnels <= 0)
        return;
    int fell = 0, kept = 0;
    /* the keepers' creatures out by the tunnels: their ways home stay open; too many to follow home this second,
       nothing falls in (the tunnels wait - better than shutting one in) */
    static TbBool waited = false;
    const int ways = wild_ways_home();
    if (ways < 0)
    {
        if (!waited)
            SYNCLOG("World: wild tunnels wait: too many keepers' creatures out by them to follow home this second");
        waited = true;
        return;
    }
    waited = false;
    /* the Beetles digging now (a day pack's tunnel is still in use behind them) */
    MapSlabCoord dig_x[WILD_MAX_DIGGERS], dig_y[WILD_MAX_DIGGERS];
    int digs = 0;
    for (int j = 0; j < WILD_MAX_DIGGERS; j++)
    {
        const struct Thing *bt = wild_digger_thing(&wild_digger[j]);
        if (thing_is_invalid(bt))
            continue;
        dig_x[digs] = subtile_slab(bt->mappos.x.stl.num);
        dig_y[digs] = subtile_slab(bt->mappos.y.stl.num);
        digs++;
    }
    /* the raiders on the map (their tunnel stays open round them, and falls in behind) */
    MapSlabCoord raid_x[WILD_RAID_KEPT], raid_y[WILD_RAID_KEPT];
    int raiders = 0;
    {
        const struct Dungeon *heroes = get_players_num_dungeon(PLAYER_GOOD);
        long guard = 0;
        for (ThingIndex ri = dungeon_invalid(heroes) ? 0 : heroes->creatr_list_start; (ri > 0) && (guard++ < CREATURES_COUNT) &&
            (raiders < WILD_RAID_KEPT);)
        {
            const struct Thing *rt = thing_get(ri);
            const struct CreatureControl *rc = creature_control_get_from_thing(rt);
            if (thing_is_invalid(rt) || creature_control_invalid(rc))
                break;
            ri = rc->players_next_creature_idx;
            if (!world_raid_hero(rt))
                continue;
            raid_x[raiders] = subtile_slab(rt->mappos.x.stl.num);
            raid_y[raiders] = subtile_slab(rt->mappos.y.stl.num);
            raiders++;
        }
    }
    for (int i = 0; i < wild_tunnels; i++)
    {
        MapSlabCoord x, y;
        TbBool keep = true;
        if (world_engine_slab(wild_tunnel[i].x, wild_tunnel[i].y, &x, &y))
        {
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (!slabmap_block_invalid(slb))
            {
                if (!wild_open_at(x, y))
                    keep = false; /* claimed, built on or dug into something else: no longer a wild tunnel */
                else if ((fell < WILD_COLLAPSE_A_PASS) && !wild_creature_on_slab(x, y))
                {
                    const int k = wild_set_get(&wild_open_set, x, y);
                    TbBool in_use = (k >= 0) && wild_needed[k];
                    for (int d = 0; (d < digs) && !in_use; d++)
                        in_use = (wild_dist2(x, y, dig_x[d], dig_y[d]) <= (long)WILD_DIG_KEEP * WILD_DIG_KEEP);
                    for (int d = 0; (d < raiders) && !in_use; d++)
                        in_use = (wild_dist2(x, y, raid_x[d], raid_y[d]) <= (long)WILD_RAID_KEEP * WILD_RAID_KEEP);
                    if (in_use)
                    {
                        wild_tunnel[kept++] = wild_tunnel[i];
                        continue;
                    }
                    place_slab_type_on_map(SlbT_EARTH, slab_subtile_center(x), slab_subtile_center(y),
                        game.neutral_player_num, 0);
                    fell++;
                    keep = false;
                }
            }
        }
        if (keep)
            wild_tunnel[kept++] = wild_tunnel[i];
    }
    wild_tunnels = kept;
    if (fell > 0)
        SYNCLOG("World: %d slabs of wild burrows and tunnels fell in (%d left; %d kept open as keepers' creatures' way home)",
            fell, wild_tunnels, ways);
}

/** What a hunting Beetle digs towards: the nearest of the keeper's imps that is digging; else the nearest of the
 *  keeper's creatures or imps that stands outside the keeper's own ground; else the keeper's heart. */
static TbBool wild_hunt_target(PlayerNumber plyr_idx, MapSlabCoord bx, MapSlabCoord by, MapSlabCoord *tx, MapSlabCoord *ty)
{
    struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
        return false;
    long best_dig = LONG_MAX, best_imp = LONG_MAX, best_out = LONG_MAX;
    MapSlabCoord dig_x = 0, dig_y = 0, imp_x = 0, imp_y = 0, out_x = 0, out_y = 0;
    const ThingIndex lists[2] = {dungeon->digger_list_start, dungeon->creatr_list_start};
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
            if (thing_is_picked_up(thing) || creature_is_dying(thing) || creature_is_kept_in_custody(thing))
                continue;
            const MapSlabCoord x = subtile_slab(thing->mappos.x.stl.num), y = subtile_slab(thing->mappos.y.stl.num);
            const long d = wild_dist2(x, y, bx, by);
            if (d > (long)WILD_HUNT_REACH * WILD_HUNT_REACH)
                continue;
            const CrtrStateId st = get_creature_state_besides_interruptions(thing);
            if ((l == 0) && ((st == CrSt_ImpDigsDirt) || (st == CrSt_ImpMinesGold) || (st == CrSt_ImpArrivesAtDigDirt) ||
                (st == CrSt_ImpArrivesAtMineGold)))
            {
                if (d < best_dig)
                {
                    best_dig = d;
                    dig_x = x;
                    dig_y = y;
                }
                continue;
            }
            if ((l == 0) && (d < best_imp))
            {
                /* an imp walking its tunnel to or from the face: a target too (2026-11-13: before, only an imp caught
                   digging was, so the target jumped between the face and the heart) */
                best_imp = d;
                imp_x = x;
                imp_y = y;
                continue;
            }
            if (d < best_out)
            {
                best_out = d;
                out_x = x;
                out_y = y;
            }
        }
    }
    if (best_dig != LONG_MAX)
    {
        *tx = dig_x;
        *ty = dig_y;
        return true;
    }
    if (best_imp != LONG_MAX)
    {
        *tx = imp_x;
        *ty = imp_y;
        return true;
    }
    if (best_out != LONG_MAX)
    {
        *tx = out_x;
        *ty = out_y;
        return true;
    }
    /* nobody out: towards the dungeon itself, as far as its walls and claimed ground let it (the pack then prowls
       outside, and walks in where the keeper left a way open) */
    struct Thing *heartng = find_players_dungeon_heart(plyr_idx);
    if (thing_exists(heartng) && world_human_heart_loaded(plyr_idx))
    {
        *tx = subtile_slab(heartng->mappos.x.stl.num);
        *ty = subtile_slab(heartng->mappos.y.stl.num);
        return true;
    }
    return false;
}

static struct Thing *wild_digger_thing(const struct WildDigger *dg)
{
    if (dg->idx == 0)
        return INVALID_THING;
    struct Thing *thing = thing_get(dg->idx);
    if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || (thing->creation_turn != dg->made) ||
        !world_wild_creature(thing) || creature_is_dying(thing) || creature_is_being_unconscious(thing) ||
        creature_is_kept_in_custody(thing) || thing_is_picked_up(thing) || thing_is_dragged_or_pulled(thing))
        return INVALID_THING;
    return thing;
}

static void wild_send(struct Thing *thing, MapSlabCoord x, MapSlabCoord y)
{
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(x));
    pos.y.val = subtile_coord_center(slab_subtile_center(y));
    pos.z.val = 0;
    cleanup_current_thing_state(thing);
    if (setup_person_move_to_coord(thing, &pos, NavRtF_Default))
        thing->continue_state = CrSt_GoodDoingNothing;
}

/** Floor any creature can walk: a path or claimed floor or a room of anyone (the keeper's own tunnel too: the way in
 *  to the imps is its open end at the face), not a door, not water or lava. */
static TbBool wild_floor_at(MapSlabCoord x, MapSlabCoord y)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb))
        return false;
    return is_slab_type_walkable(slb->kind) && !slab_kind_is_door(slb->kind) && !slab_kind_is_liquid(slb->kind);
}

/* The Beetle's way: Dijkstra over a box round it and its target, open ground costing 1 and diggable earth 3; the
 * target's own slab may be anything (an imp on claimed ground). A target further than WILD_PLAN_REACH is aimed at
 * through a point that far along the line. When there is no way, the step goes towards the reached slab nearest the
 * target. */
#define WILD_PLAN_REACH 70
#define WILD_PLAN_MARGIN 14
#define WILD_PLAN_MAX (2 * (WILD_PLAN_REACH + WILD_PLAN_MARGIN) + 1)
static TbBool wild_plan_step(MapSlabCoord bx, MapSlabCoord by, MapSlabCoord tx, MapSlabCoord ty, MapSlabCoord *nx,
    MapSlabCoord *ny, long *togo)
{
    static uint16_t cost[WILD_PLAN_MAX * WILD_PLAN_MAX];
    static uint8_t from[WILD_PLAN_MAX * WILD_PLAN_MAX];  /* 1 + the direction it was entered by; 0 unreached */
    static int32_t bucket_next[WILD_PLAN_MAX * WILD_PLAN_MAX];
    int32_t bucket_head[64]; /* (more buckets than the dearest step: WILD_WALL_COST) */
    const long ddx0 = (long)tx - bx, ddy0 = (long)ty - by;
    const long far = max(labs(ddx0), labs(ddy0));
    if (far > WILD_PLAN_REACH)
    {
        tx = bx + (MapSlabCoord)(ddx0 * WILD_PLAN_REACH / far);
        ty = by + (MapSlabCoord)(ddy0 * WILD_PLAN_REACH / far);
    }
    const MapSlabCoord x0 = min(bx, tx) - WILD_PLAN_MARGIN, y0 = min(by, ty) - WILD_PLAN_MARGIN;
    const int w = abs(tx - bx) + 2 * WILD_PLAN_MARGIN + 1, h = abs(ty - by) + 2 * WILD_PLAN_MARGIN + 1;
    if ((w > WILD_PLAN_MAX) || (h > WILD_PLAN_MAX))
        return false;
    memset(cost, 0xFF, sizeof(uint16_t) * (size_t)w * h);
    memset(from, 0, (size_t)w * h);
    for (int b = 0; b < 64; b++)
        bucket_head[b] = -1;
    static const int8_t ddx[4] = {1, -1, 0, 0}, ddy[4] = {0, 0, 1, -1};
    const int start = (by - y0) * w + (bx - x0), goal = (ty - y0) * w + (tx - x0);
    cost[start] = 0;
    from[start] = 5;
    bucket_next[start] = -1;
    bucket_head[0] = start;
    int best = start;
    long best_d = wild_dist2(bx, by, tx, ty);
    int pending = 1;
    for (unsigned c = 0; pending > 0; c++)
    {
        const int b = (int)(c % 64);
        while (bucket_head[b] >= 0)
        {
            const int cell = bucket_head[b];
            bucket_head[b] = bucket_next[cell];
            pending--;
            if (cost[cell] != c)
                continue; /* a stale entry: reached cheaper since */
            if (cell == goal)
            {
                pending = 0;
                best = goal;
                break;
            }
            const MapSlabCoord cx = x0 + cell % w, cy = y0 + cell / w;
            const long d = wild_dist2(cx, cy, tx, ty);
            if (d < best_d)
            {
                best_d = d;
                best = cell;
            }
            for (int k = 0; k < 4; k++)
            {
                const MapSlabCoord ex = cx + ddx[k], ey = cy + ddy[k];
                if ((ex < x0) || (ey < y0) || (ex >= x0 + w) || (ey >= y0 + h))
                    continue;
                const int e = (ey - y0) * w + (ex - x0);
                int step;
                if (e == goal)
                    step = 1;
                else if (wild_floor_at(ex, ey))
                    step = 1;
                else if (wild_earth_at(ex, ey))
                    step = 3;
                else if (world_wallbreak_beetles() && world_wallbreak_can(ex, ey))
                    step = WILD_WALL_COST; /* a keeper's fortified wall outside its rings (world_wallbreak.c) */
                else
                    continue;
                const unsigned nc = c + (unsigned)step;
                if ((nc >= 0xFFFF) || (nc >= cost[e]))
                    continue;
                cost[e] = (uint16_t)nc;
                from[e] = (uint8_t)(k + 1);
                const int nb = (int)(nc % 64);
                bucket_next[e] = bucket_head[nb];
                bucket_head[nb] = e;
                pending++;
            }
        }
    }
    if (best == start)
        return false;
    /* back from the best cell to the first step */
    int cell = best, guard = 0;
    *togo = (long)cost[best];
    while (guard++ < WILD_PLAN_MAX * WILD_PLAN_MAX)
    {
        const int k = from[cell] - 1;
        const MapSlabCoord cx = x0 + cell % w, cy = y0 + cell / w;
        const int prev = (cy - ddy[k] - y0) * w + (cx - ddx[k] - x0);
        if (prev == start)
        {
            if (cell == goal)
                return false; /* it stands next to its target already */
            *nx = cx;
            *ny = cy;
            return true;
        }
        cell = prev;
    }
    return false;
}

/** A hunting pack that can get no further gives up the hunt: it becomes an ordinary wild pack where it stands (it
 *  still fights what comes near and fades at dawn), so it no longer counts against its keeper's WILD_HUNT_MAX and the
 *  next burrow can open by the imps (2026-11-13: packs stuck at walls filled the eight places for the whole night). */
static void wild_pack_gives_up(struct Thing *beetle)
{
    long guard = 0;
    struct Thing *leader = creature_is_group_member(beetle) ? get_group_leader(beetle) : beetle;
    struct Thing *memb = thing_exists(leader) ? leader : beetle;
    while (thing_exists(memb) && (guard++ < 32))
    {
        struct CreatureControl *mctrl = creature_control_get_from_thing(memb);
        if (creature_control_invalid(mctrl))
            break;
        if (world_wild_creature(memb) && (mctrl->party.original_objective == WILD_HUNTER_MARK))
        {
            mctrl->party.original_objective = CHeroTsk_DefendSpawn;
            mctrl->party.objective = CHeroTsk_DefendSpawn;
            mctrl->party.target_plyr_idx = -1;
        }
        if (memb == beetle && !creature_is_group_member(beetle))
            break;
        memb = (mctrl->next_in_group > 0) ? thing_get(mctrl->next_in_group) : INVALID_THING;
    }
}

/** Once a second: each pack's first living Beetle takes a step of its tunnel. */
static void wild_diggers_turn(int phase)
{
    for (int k = 0; k < WILD_MAX_DIGGERS; k++)
    {
        struct WildDigger *dg = &wild_digger[k];
        if ((dg->idx == 0) || ((k % WILD_DIG_PHASES) != phase))
            continue;
        struct Thing *thing = wild_digger_thing(dg);
        if (thing_is_invalid(thing))
        {
            dg->idx = 0;
            continue;
        }
        /* an earlier Beetle of the same pack that is still alive does the digging */
        TbBool second = false;
        for (int j = 0; j < k; j++)
            if ((wild_digger[j].idx != 0) && (wild_digger[j].pack == dg->pack))
                second = true;
        if (second || (game.play_gameturn < dg->next))
            continue;
        if ((dg->plyr < 0) || (dg->plyr >= PLAYERS_COUNT) || (get_player(dg->plyr)->victory_state == VicS_LostLevel))
        {
            wild_pack_gives_up(thing); /* its keeper lost: the pack roams where it is */
            dg->idx = 0;
            continue;
        }
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (cctrl->combat_flags != 0)
            continue; /* a fight first */
        /* the pack follows the Beetle that digs */
        if (creature_is_group_member(thing) && !creature_is_group_leader(thing))
            make_group_member_leader(thing);
        /* and stays a hunting pack (the hero AI looks for a dungeon of its own choice now and then) */
        cctrl->party.target_plyr_idx = dg->plyr;
        {
            long guard = 0;
            for (struct Thing *memb = get_first_follower_creature_in_group(thing); thing_exists(memb) && (guard++ < 32);)
            {
                struct CreatureControl *mctrl = creature_control_get_from_thing(memb);
                if (creature_control_invalid(mctrl))
                    break;
                if (world_wild_creature(memb))
                    mctrl->party.target_plyr_idx = dg->plyr;
                memb = (mctrl->next_in_group > 0) ? thing_get(mctrl->next_in_group) : INVALID_THING;
            }
        }
        MapSlabCoord bx = subtile_slab(thing->mappos.x.stl.num), by = subtile_slab(thing->mappos.y.stl.num);
        {
            /* the tunnel goes on from its head; a Beetle that strayed from it walks back there first */
            MapSlabCoord hx, hy;
            if (dg->has_head && world_engine_slab(dg->head_x, dg->head_y, &hx, &hy) &&
                (wild_open_at(hx, hy) || wild_earth_at(hx, hy)))
            {
                if ((labs((long)hx - bx) > 2) || (labs((long)hy - by) > 2))
                {
                    if (get_creature_state_besides_interruptions(thing) != CrSt_MoveToPosition)
                        wild_send(thing, hx, hy);
                    dg->next = game.play_gameturn + WILD_WALK_TURNS;
                    continue;
                }
                bx = hx;
                by = hy;
            } else
            {
                dg->has_head = 1;
                world_slab_to_world(bx, by, &dg->head_x, &dg->head_y);
                for (int t = 0; t < 8; t++)
                {
                    dg->trail_x[t] = dg->head_x;
                    dg->trail_y[t] = dg->head_y;
                }
            }
        }
        MapSlabCoord tx, ty;
        if (!wild_hunt_target(dg->plyr, bx, by, &tx, &ty))
        {
            dg->next = game.play_gameturn + 100; /* nobody to dig towards: the pack prowls, and looks again */
            continue;
        }
        if ((dg->target_x != tx) || (dg->target_y != ty))
        {
            if (max(labs((long)dg->target_x - tx), labs((long)dg->target_y - ty)) > 6)
            {
                dg->best = 0; /* another target: how near it gets is counted afresh */
                dg->stall = 0;
            }
            dg->target_x = tx;
            dg->target_y = ty;
        }
        const long adx = labs((long)tx - bx), ady = labs((long)ty - by);
        if ((adx <= 2) && (ady <= 2) && !dg->arrived)
        {
            struct Thing *heart = find_players_dungeon_heart(dg->plyr);
            const long from_heart = thing_exists(heart) ? (long)floor(sqrt((double)wild_dist2(tx, ty,
                subtile_slab(heart->mappos.x.stl.num), subtile_slab(heart->mappos.y.stl.num)))) : -1;
            SYNCLOG("World: a wild pack hunting player %d (out of a burrow by its %s) arrives at its target, %ld slabs from"
                " the keeper's heart", (int)dg->plyr, dg->site ? "imps at work" : "heart", from_heart);
            dg->arrived = 1;
        }
        if ((adx <= 1) && (ady <= 1))
        {
            dg->next = game.play_gameturn + WILD_WALK_TURNS;
            continue; /* there: the fight is the pack's own business */
        }
        struct Coord3d tpos;
        tpos.x.val = subtile_coord_center(slab_subtile_center(tx));
        tpos.y.val = subtile_coord_center(slab_subtile_center(ty));
        tpos.z.val = 0;
        if (creature_can_navigate_to(thing, &tpos, NavRtF_Default))
        {
            /* a way there already: no digging; it walks, the pack with it */
            if (!dg->walking)
            {
                struct Thing *heart = find_players_dungeon_heart(dg->plyr);
                const long from_heart = thing_exists(heart) ? (long)floor(sqrt((double)wild_dist2(tx, ty,
                    subtile_slab(heart->mappos.x.stl.num), subtile_slab(heart->mappos.y.stl.num)))) : -1;
                SYNCLOG("World: a wild Beetle at engine slab (%d,%d) has a way to (%d,%d): its pack walks in on player %d,"
                    " %ld slabs from the keeper's heart (a burrow by its %s)", (int)bx, (int)by, (int)tx, (int)ty, (int)dg->plyr,
                    from_heart, dg->site ? "imps at work" : "heart");
            }
            dg->walking = 1;
            if (get_creature_state_besides_interruptions(thing) != CrSt_MoveToPosition)
                wild_send(thing, tx, ty);
            dg->next = game.play_gameturn + 100;
            continue;
        }
        /* the next step of the cheapest way there through open ground (1) and earth it can dig (3): it goes round rock,
           gold and walls instead of stopping at the first one (2026-11-13: greedy steps gave up 14 to 23 slabs out) */
        MapSlabCoord nx, ny;
        long togo_after = 0;
        if (!wild_plan_step(bx, by, tx, ty, &nx, &ny, &togo_after))
        {
            dg->next = game.play_gameturn + WILD_DIG_TURNS;
            if (++dg->blocked > 6)
            {
                SYNCLOG("World: a wild Beetle hunting player %d finds no way to dig (rock, walls or claimed ground all"
                    " round): its pack prowls", (int)dg->plyr);
                wild_pack_gives_up(thing);
                dg->idx = 0;
            }
            continue;
        }
        if (world_wallbreak_beetles() && world_wallbreak_can(nx, ny))
        {
            /* a fortified wall outside the keeper's rings: the Beetle breaks it where it stands (world_wallbreak.c
               holds it there); the wall is dug out, and it walks on through */
            const int r = world_wallbreak_work(thing, nx, ny);
            dg->next = game.play_gameturn + ((r == 1) ? 20 : WILD_WALK_TURNS);
            dg->blocked = 0;
            continue;
        }
        int64_t nwx, nwy;
        world_slab_to_world(nx, ny, &nwx, &nwy);
        if (wild_earth_at(nx, ny))
        {
            if (dg->steps == 0)
                SYNCLOG("World: a wild Beetle at engine slab (%d,%d) digs towards (%d,%d), hunting player %d", (int)bx,
                    (int)by, (int)tx, (int)ty, (int)dg->plyr);
            wild_open_slab(nx, ny);
            dg->next = game.play_gameturn + WILD_DIG_TURNS;
        } else
            dg->next = game.play_gameturn + WILD_WALK_TURNS;
        wild_send(thing, nx, ny);
        dg->steps++;
        dg->head_x = nwx;
        dg->head_y = nwy;
        dg->blocked = 0;
        {
            /* when it goes on for a long while without getting nearer (the way round is very long, or the target moves
               away as fast as it digs), it stops, and its pack prowls there */
            const long togo = max(labs((long)tx - nx), labs((long)ty - ny));
            if ((dg->best == 0) || (togo < dg->best))
            {
                dg->best = (int32_t)togo;
                dg->stall = 0;
            } else if (++dg->stall > 40)
            {
                SYNCLOG("World: a wild Beetle hunting player %d gets no nearer than %d slabs: its pack prowls there",
                    (int)dg->plyr, (int)dg->best);
                wild_pack_gives_up(thing);
                dg->idx = 0;
            }
        }
        if (((dg->steps % 10) == 0) && (getenv("KFX_WORLD_BURROWS") != NULL))
            SYNCLOG("World test: a wild Beetle hunting player %d: %d steps, at (%d,%d), %ld slabs to go (%ld by its way),"
                " state %d", (int)dg->plyr, (int)dg->steps, (int)nx, (int)ny, max(adx, ady), togo_after,
                (int)get_creature_state_besides_interruptions(thing));
    }
}

/** Where a keeper's imps are at work far from home: one of its imps that digs or mines WILD_SITE_MIN slabs or more
 *  from the heart (hx, hy), each such imp as likely as the next. False when all of them work near home. */
static TbBool wild_work_site(struct WildRng *rng, PlayerNumber plyr_idx, MapSlabCoord hx, MapSlabCoord hy,
    MapSlabCoord *sx, MapSlabCoord *sy)
{
    struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
        return false;
    int found = 0;
    long guard = 0;
    for (ThingIndex i = dungeon->digger_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *thing = thing_get(i);
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (thing_is_invalid(thing) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (thing_is_picked_up(thing) || creature_is_dying(thing) || creature_is_kept_in_custody(thing))
            continue;
        /* (any imp out there: one far out spends most of its time walking to and from the face, not in a digging
           state; an imp that has nothing to do walks home) */
        const MapSlabCoord x = subtile_slab(thing->mappos.x.stl.num), y = subtile_slab(thing->mappos.y.stl.num);
        if (wild_dist2(x, y, hx, hy) < (long)WILD_SITE_MIN * WILD_SITE_MIN)
            continue;
        found++;
        if (wild_rand(rng, found) == 0)
        {
            *sx = x;
            *sy = y;
        }
    }
    return (found > 0);
}

/** A burrow try for one keeper: a pack breaks out of the earth WILD_BURROW_MIN..reach slabs from (cx, cy): the
 *  keeper's heart, or (site) one of its imps at work far from home. */
/** Inside the reach of an anchor against the dark of any human keeper (its Heart, portals, Treasuries, Guard Posts, lit
 *  watchfires): no pack breaks out there (the user, 2026-11-15). */
static TbBool wild_in_rings(MapSlabCoord x, MapSlabCoord y)
{
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
        if (world_player_is_human(p) && world_dark_anchored(p, x, y))
            return true;
    return false;
}

/** One of the keeper's Imps, each as likely as the next (out of its hand and not held): false when it has none. */
static TbBool wild_any_imp(struct WildRng *rng, PlayerNumber plyr_idx, MapSlabCoord *sx, MapSlabCoord *sy)
{
    struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
        return false;
    int found = 0;
    long guard = 0;
    for (ThingIndex i = dungeon->digger_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *thing = thing_get(i);
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (thing_is_invalid(thing) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (thing_is_picked_up(thing) || creature_is_dying(thing) || creature_is_kept_in_custody(thing))
            continue;
        found++;
        if (wild_rand(rng, found) == 0)
        {
            *sx = subtile_slab(thing->mappos.x.stl.num);
            *sy = subtile_slab(thing->mappos.y.stl.num);
        }
    }
    return (found > 0);
}

/** The keeper a pack at (x, y) hunts: the human keeper with an Imp nearest the pack, within WILD_HUNT_REACH, that
 *  fewer than WILD_HUNT_MAX wild creatures hunt already; -1: none. */
static PlayerNumber wild_pack_prey(MapSlabCoord x, MapSlabCoord y, const uint8_t *hunting)
{
    PlayerNumber best = -1;
    long best_d = (long)WILD_HUNT_REACH * WILD_HUNT_REACH + 1;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!world_player_is_human(p) || (hunting[p] >= WILD_HUNT_MAX))
            continue;
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        long guard = 0;
        for (ThingIndex i = dungeon->digger_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
        {
            struct Thing *thing = thing_get(i);
            struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            if (thing_is_invalid(thing) || creature_control_invalid(cctrl))
                break;
            i = cctrl->players_next_creature_idx;
            if (thing_is_picked_up(thing) || creature_is_dying(thing))
                continue;
            const long d = wild_dist2(subtile_slab(thing->mappos.x.stl.num), subtile_slab(thing->mappos.y.stl.num), x, y);
            if (d < best_d)
            {
                best_d = d;
                best = p;
            }
        }
    }
    return best;
}

/** A roaming pack's Beetles (the user, 2026-11-15: roaming packs get the burrow packs' mechanic too): 1, or 2 with a
 *  pack of four or more, at the pack's place. When a keeper's Imps are within reach (wild_pack_prey), the pack hunts
 *  them: the Beetles dig towards the Imps' mining (wild_diggers_turn), breaking the fortified walls they may on the
 *  way, and the pack follows; else it roams where it came, Beetles and all. */
static void wild_roaming_beetles(struct WildRng *rng, struct Thing **members, int n, MapSlabCoord x, MapSlabCoord y,
    int ground, int low, int top, int *counts, uint8_t *hunting, double left)
{
    /* (left: what is left of the pack's threat budget, < 0 no limit; the Beetles are part of the pack, 2026-12-09) */
    const long beetle = get_id(creature_desc, "BUG");
    if (beetle <= 0)
        return;
    const int beetles = (n >= 4) ? 2 : 1;
    uint32_t loot_pack = creature_control_get_from_thing(members[0])->party.wild_pack;
    struct Thing *bt[2] = {INVALID_THING, INVALID_THING};
    int made = 0;
    double spent = 0.0;
    for (int b = 0; b < beetles; b++)
    {
        int lv = low + wild_rand(rng, top - low + 1);
        if (!wild_affords(left, spent, (ThingModel)beetle, lv))
            lv = low;
        if (!wild_affords(left, spent, (ThingModel)beetle, lv))
            break; /* the threat budget is spent */
        struct Thing *thing = wild_spawn(rng, (ThingModel)beetle, x, y, lv, &loot_pack, PLAYER_NONE);
        if (thing_is_invalid(thing))
            continue;
        spent += world_threat_power((ThingModel)beetle, lv);
        counts[ground]++;
        bt[made++] = thing;
    }
    if (made == 0)
        return;
    const PlayerNumber prey = wild_pack_prey(x, y, hunting);
    if (prey < 0)
        return; /* nobody's Imps near: it roams */
    const uint32_t pack = ++wild_pack_serial;
    struct Thing *leader = bt[0];
    struct Thing *all[18];
    int na = 0;
    for (int b = 0; b < made; b++)
        all[na++] = bt[b];
    for (int m = 0; m < n; m++)
        all[na++] = members[m];
    for (int m = 0; m < na; m++)
    {
        struct Thing *thing = all[m];
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        cctrl->party.wild_pack = wild_reward_pack(loot_pack, prey);
        cctrl->party.target_plyr_idx = prey;
        cctrl->party.original_objective = WILD_HUNTER_MARK;
        cctrl->party.objective = CHeroTsk_AttackEnemies;
        if (thing != leader)
            add_creature_to_group(thing, leader);
    }
    for (int b = 0; b < made; b++)
    {
        for (int j = 0; j < WILD_MAX_DIGGERS; j++)
        {
            if (wild_digger[j].idx != 0)
                continue;
            memset(&wild_digger[j], 0, sizeof(wild_digger[j]));
            wild_digger[j].idx = bt[b]->index;
            wild_digger[j].made = bt[b]->creation_turn;
            wild_digger[j].plyr = prey;
            wild_digger[j].pack = pack;
            wild_digger[j].next = game.play_gameturn + WILD_DIG_TURNS;
            wild_digger[j].site = 1;
            break;
        }
    }
    hunting[prey] = (uint8_t)min(255, hunting[prey] + na);
    SYNCLOG("World: the roaming pack at engine slab (%d,%d) has %d Beetles and hunts player %d's Imps", (int)x, (int)y,
        made, (int)prey);
}

static int wild_burrow(struct WildRng *rng, const struct WildPlayer *pl, int a, MapSlabCoord cx, MapSlabCoord cy,
    TbBool site, int *counts, const int *wild_caps, int reach)
{
    /* every night from the first (the user, 2026-11-15: "Spawn from the first night, every night"); the dungeon's own
       nights (world_seat_day) still set the packs' size */
    const long night = world_seat_day(pl->plyr[a]);
    const int size = (night <= WILD_BURROW_EARLY_NIGHTS) ? 2 : 4;
    /* (burrow packs don't wait for room under the cap of the ordinary packs: they have a limit of their own,
       WILD_HUNT_MAX a keeper. Once raiders had left open tunnels, ordinary packs filled the cap there and no burrow
       opened any more; seen 2026-11-11) */
    (void)wild_caps;
    (void)reach;
    const int r = WILD_IMP_MIN + wild_rand(rng, WILD_IMP_MAX - WILD_IMP_MIN + 1); /* from the Imp (cx, cy) */
    const int dx = wild_rand(rng, 2 * r + 1) - r;
    int dy = (int)floor(sqrt((double)(r * r - dx * dx)) + 0.5);
    if (wild_rand(rng, 2) == 0)
        dy = -dy;
    MapSlabCoord x = cx + dx, y = cy + dy;
    if (wild_in_rings(x, y))
    {
        /* the rings round a dungeon (20 slabs from its Heart, and its portals', Treasuries' and Guard Posts') cover most
           of the band round an imp working at home: no burrow could open, and they stopped (the user, 2026-11-19:
           "Burrowing Wild Packs don't seem to spawn anymore"). Out along the same line, just past the rings */
        const double len = sqrt((double)(dx * dx + dy * dy));
        TbBool out = false;
        for (int k = 1; (k <= WILD_RING_PUSH) && !out && (len > 0.0); k++)
        {
            x = cx + (MapSlabCoord)floor(dx * (r + k) / len + 0.5);
            y = cy + (MapSlabCoord)floor(dy * (r + k) / len + 0.5);
            out = !wild_in_rings(x, y);
        }
        if (!out)
            return 0;
    }
    const TbBool fire_pushed = world_watchfire_push(&x, &y); /* a watchfire's light: the burrow opens at its edge, bigger */
    if (!wild_earth_at(x, y) || wild_in_rings(x, y) || wild_pack_crowded(x, y))
        return 0;
    /* the burrow: this slab and the earth beside it, three to five slabs */
    static const int8_t ndx[4] = {1, -1, 0, 0}, ndy[4] = {0, 0, 1, -1};
    MapSlabCoord sx[5], sy[5];
    int ns = 0;
    sx[ns] = x;
    sy[ns++] = y;
    const int first = wild_rand(rng, 4);
    for (int d = 0; d < 4; d++)
    {
        const int e = (first + d) % 4;
        if (wild_earth_at(x + ndx[e], y + ndy[e]))
        {
            sx[ns] = x + ndx[e];
            sy[ns++] = y + ndy[e];
        }
    }
    if (ns < 3)
        return 0;
    int biome = world_biome_at_engine_slab(x, y);
    if (biome == WgB_DeadMans || biome == WgB_DarkForest) /* archers wait in trees */
        return 0;
    biome = world_biome_parent(biome);
    const struct WildSpawn *list = wild_biomes[biome].on[WiG_Path];
    int total = 0;
    for (int k = 0; k < WILD_KINDS; k++)
        total += wild_weight(&list[k]);
    if (total <= 0)
        return 0;
    int pick = wild_rand(rng, total), k = 0;
    while ((k < WILD_KINDS - 1) && (pick >= wild_weight(&list[k])))
    {
        pick -= wild_weight(&list[k]);
        k++;
    }
    const long model = (list[k].name != NULL) ? get_id(creature_desc, list[k].name) : 0;
    const long beetle = get_id(creature_desc, "BUG");
    if ((model <= 0) || (beetle <= 0))
        return 0;
    /* circles (world_circles.c): a pack is as strong as the circle it appears in */
    const int top = world_circles_wild_level_at_slab(sx[0], sy[0], 1, NULL);
    const int low = (top - WILD_LEVEL_SPREAD > 1) ? top - WILD_LEVEL_SPREAD : 1;
    /* the threat budget (2026-12-09): the keeper it hunts has creatures, and its army buys the Beetle that leads */
    struct WorldArmy army;
    const double budget = wild_budget(pl->plyr[a], x, y, &army);
    if ((budget == 0.0) || !wild_affords(budget, 0.0, (ThingModel)beetle, low))
    {
        wild_budget_note(pl->plyr[a], "burrowing wild pack", &army, budget);
        return 0;
    }
    for (int s = 0; s < ns; s++)
        wild_open_slab(sx[s], sy[s]);
    (void)world_circles_wild_level_at_slab(sx[0], sy[0], 1, "a burrowing wild pack"); /* (the log) */
    const int beetles = (size >= 4) ? 2 : 1; /* the Beetles are part of the pack, not on top of it */
    const uint32_t pack = ++wild_pack_serial;
    struct Thing *leader = INVALID_THING;
    uint32_t loot_pack = 0;
    int made = 0;
    double spent = 0.0;
    for (int m = 0; m < size + (fire_pushed ? 1 : 0); m++)
    {
        const ThingModel mmodel = (ThingModel)((m < beetles) ? beetle : model);
        int lv = low + wild_rand(rng, top - low + 1);
        if (!wild_affords(budget, spent, mmodel, lv))
            lv = low;
        if (!wild_affords(budget, spent, mmodel, lv))
            break; /* the budget is spent: the pack is complete */
        struct Thing *thing = wild_spawn(rng, mmodel, sx[m % ns], sy[m % ns], lv, &loot_pack, pl->plyr[a]);
        if (thing_is_invalid(thing))
            continue;
        spent += world_threat_power(mmodel, lv);
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        cctrl->party.target_plyr_idx = pl->plyr[a]; /* a hunting pack (world_wild_turn keeps it attacking) */
        cctrl->party.original_objective = WILD_HUNTER_MARK;
        cctrl->party.objective = CHeroTsk_AttackEnemies;
        if (thing_is_invalid(leader))
            leader = thing;
        else
            add_creature_to_group(thing, leader);
        if (m < beetles)
        {
            for (int j = 0; j < WILD_MAX_DIGGERS; j++)
            {
                if (wild_digger[j].idx != 0)
                    continue;
                memset(&wild_digger[j], 0, sizeof(wild_digger[j]));
                wild_digger[j].idx = thing->index;
                wild_digger[j].made = thing->creation_turn;
                wild_digger[j].plyr = pl->plyr[a];
                wild_digger[j].pack = pack;
                wild_digger[j].next = game.play_gameturn + WILD_DIG_TURNS;
                wild_digger[j].site = site ? 1 : 0;
                break;
            }
        }
        counts[WiG_Path]++;
        made++;
    }
    if (made > 0)
    {
        if ((pl->plyr[a] >= 0) && (pl->plyr[a] < PLAYERS_MAX))
        {
            wild_last_pack[pl->plyr[a]][1] = game.play_gameturn;
        }
        wild_room_add(x, y);
        char btext[160];
        wild_budget_text(btext, sizeof(btext), pl->plyr[a], budget, spent, &army);
        SYNCLOG("World: a pack of %d (%d Beetles, %s; levels %d-%d) breaks out of the earth at engine slab (%d,%d), %d slabs"
            " from player %d's %s, %s (%s %ld, a burrow of %d slabs)%s", made, min(beetles, made), list[k].name, low, top,
            (int)x, (int)y, r, (int)pl->plyr[a], site ? "imps at work" : "heart", wg_biome_name(biome),
            world_is_day() ? "day" : "night", night, ns, btext);
    }
    return made;
}

/* Endless: spawn wild Fire Trolls submerged in lava pools from Circle 2 and up. */
static void wild_spawn_fire_troll_in_lava(struct WildRng *rng, const struct WildPlayer *pl)
{
    const ThingModel ft_model = get_id(creature_desc, "FIRE_TROLL");
    if ((ft_model <= 0) || (pl->count <= 0))
        return;
    int ft_count = 0;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    unsigned long k = 0;
    long idx = slist->index;
    while (idx != 0)
    {
        const struct Thing *t = thing_get(idx);
        if (thing_is_invalid(t))
            break;
        idx = t->next_of_class;
        if ((t->model == ft_model) && world_wild_creature(t))
            ft_count++;
        if (++k > THINGS_COUNT)
            break;
    }
    if (ft_count >= 6)
        return;
    for (int attempt = 0; attempt < 18; attempt++)
    {
        const int a = (int)wild_rand(rng, (uint32_t)pl->count);
        const MapSlabCoord sx = pl->ax[a] + (MapSlabCoord)((int)wild_rand(rng, 49) - 24);
        const MapSlabCoord sy = pl->ay[a] + (MapSlabCoord)((int)wild_rand(rng, 49) - 24);
        if (world_circle_at_engine_slab(sx, sy) < 2)
            continue;
        const struct SlabMap *slb = get_slabmap_block(sx, sy);
        if (slabmap_block_invalid(slb) || (slb->kind != SlbT_LAVA))
            continue;
        if (wild_near_player(pl, sx, sy, WILD_MIN_DIST, true))
            continue;
        const int lv = world_circles_wild_level_at_slab(sx, sy, 1, NULL);
        struct Thing *ft = wild_spawn(rng, ft_model, sx, sy, lv > 0 ? lv : 1, NULL, pl->plyr[a]);
        if (thing_exists(ft))
        {
            fire_troll_submerge_at_once(ft);
            return;
        }
    }
}

void world_wild_turn(void)
{
    if (!world_endless_active() || dm_event_disabled(DmE_Wild))
        return;
    fire_troll_test_turn();
    /* the Beetles' steps and the falling-in of tunnels are spread over the second, a few each fourth turn, so that
       they are no spike on one turn (route searches, slab changes; audit 2026-11-11) */
    if ((game.play_gameturn % 4) == 1)
    {
        wild_diggers_turn((int)((game.play_gameturn / 4) % WILD_DIG_PHASES));
        if (world_is_day())
            wild_collapse_turn();
    }
    if ((game.play_gameturn % WILD_CYCLE_TURNS) != 3)
        return;
    struct WildRng rng = {wild_mix(world_seed() ^ ((uint64_t)game.play_gameturn * 0xD1B54A32D192ED03ULL))};
    struct WildPlayer pl;
    memset(&pl, 0, sizeof(pl));
    for (int user = 0; (user < MAX_NET_USERS) && (pl.count < WILD_MAX_ANCHORS); user++)
    {
        MapSlabCoord vx, vy;
        const PlayerNumber vp = get_net_user_player_number((NetUserId)user);
        if (world_player_is_human(vp) && world_user_view_slab(user, &vx, &vy))
        {
            pl.ax[pl.count] = vx;
            pl.ay[pl.count] = vy;
            pl.plyr[pl.count] = vp;
            pl.count++;
        }
    }
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (pl.count < WILD_MAX_ANCHORS); p++)
    {
        struct Thing *heartng = (world_player_is_human(p) && !world_coop_seat_away(p)) ? find_players_dungeon_heart(p) : INVALID_THING;
        if (thing_exists(heartng) && world_human_heart_loaded(p))
        {
            pl.ax[pl.count] = subtile_slab(heartng->mappos.x.stl.num);
            pl.ay[pl.count] = subtile_slab(heartng->mappos.y.stl.num);
            pl.plyr[pl.count] = p;
            pl.heart[pl.count] = 1;
            pl.count++;
        }
    }
    const TbBool day = world_is_day();
    const GameTurn dawn = world_daylight_began();
    /* despawning, and counting against the caps */
    int counts[WiG_COUNT] = {0, 0};
    int despawned = 0;
    wild_room_count = 0;
    static uint8_t hunting[PLAYERS_MAX]; /* wild creatures hunting each keeper */
    memset(hunting, 0, sizeof(hunting));
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long i = slist->index;
    long guard = 0;
    while ((i != 0) && (guard++ <= (long)slist->count))
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if (!world_wild_creature(thing) || thing_is_picked_up(thing))
            continue;
        /* a captive (in a prison or a torture room, unconscious, carried off) is its captor's: it stays */
        if (creature_is_kept_in_prison(thing) || creature_is_being_tortured(thing) || creature_is_being_unconscious(thing) ||
            thing_is_dragged_or_pulled(thing))
            continue;
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        const MapSlabCoord x = subtile_slab(thing->mappos.x.stl.num), y = subtile_slab(thing->mappos.y.stl.num);
        const TbBool fighting = (cctrl->combat_flags != 0);
        /* Strays: a wild creature that ate a keeper's chicken tonight is as wild as before until dawn; then it stays
           where it is, as a neutral creature. It does not fade meanwhile (it would not be there at dawn). */
        if (!fighting && world_misdeeds_stray_fed(thing))
        {
            if (day)
            {
                world_misdeeds_stray_dawn(thing);
                continue;
            }
            if (cctrl->party.original_objective != WILD_HUNTER_MARK)
            {
                /* (an ordinary wild creature by night: what the rest of this loop does for one that does not fade) */
                if (cctrl->party.objective != CHeroTsk_DefendSpawn)
                    cctrl->party.objective = CHeroTsk_DefendSpawn;
                counts[wild_ground_of(thing)]++;
                wild_room_add(x, y);
                continue;
            }
        }
        if (day && !fighting && ((GameTurn)thing->creation_turn < dawn) && (wild_rand(&rng, WILD_DAWN_ONE_IN) == 0))
        {
            /* the night is over: its ones fade out (the ones in a fight stay until it's done; the day's own stay) */
            world_remove_thing_quietly(thing);
            despawned++;
            continue;
        }
        const TbBool hunter = (cctrl->party.original_objective == WILD_HUNTER_MARK);
        PlayerNumber hunted = -1;
        if (hunter)
        {
            /* whom: the keeper it was sent for while the hero AI leaves that be, else the nearest heart's */
            hunted = cctrl->party.target_plyr_idx;
            /* (a keeper whose heart is gone is hunted no more: the hero AI turned to the dungeon of player -1, seen
               2026-11-15 after a keeper lost) */
            if ((hunted >= 0) && (hunted < PLAYERS_COUNT) && (get_player(hunted)->victory_state == VicS_LostLevel))
                hunted = -1;
            if ((hunted < 0) || (hunted >= PLAYERS_COUNT) || !world_player_is_human(hunted))
            {
                long best_d = LONG_MAX;
                hunted = -1;
                for (int a = 0; a < pl.count; a++)
                {
                    const long d = wild_dist2(x, y, pl.ax[a], pl.ay[a]);
                    if (pl.heart[a] && (d < best_d))
                    {
                        best_d = d;
                        hunted = pl.plyr[a];
                    }
                }
            }
        }
        /* (a hunting pack doesn't fade by night: it is on its way) */
        if (!fighting && !hunter && !wild_near_player(&pl, x, y, WILD_KEEP_DIST, false) && /* (not while it is looked at) */
            ((long)(game.play_gameturn - thing->creation_turn) > WILD_MIN_AGE) && (wild_rand(&rng, WILD_DESPAWN_ONE_IN) == 0))
        {
            world_remove_thing_quietly(thing);
            despawned++;
            continue;
        }
        if (hunter)
        {
            /* a hunting pack (out of a burrow): it goes for its keeper's creatures */
            if ((hunted >= 0) && (hunted < PLAYERS_MAX))
            {
                if (hunting[hunted] < 255)
                    hunting[hunted]++;
                cctrl->party.target_plyr_idx = hunted;
                if (!fighting && (cctrl->party.objective != CHeroTsk_AttackEnemies))
                    cctrl->party.objective = CHeroTsk_AttackEnemies;
            } else
            {
                /* nobody left to hunt (no keeper's heart near): an ordinary wild creature where it stands. With no
                   target the hero AI looked for the dungeon of player -1 (seen 2026-11-15 at dawn) */
                cctrl->party.original_objective = CHeroTsk_DefendSpawn;
                cctrl->party.objective = CHeroTsk_DefendSpawn;
                cctrl->party.target_plyr_idx = -1;
            }
        } else if (!fighting && (cctrl->party.objective != CHeroTsk_DefendSpawn))
            cctrl->party.objective = CHeroTsk_DefendSpawn; /* they stay where they are: the hero AI drifts a creature
                                                              that can't patrol over to attacking */
        counts[wild_ground_of(thing)]++;
        wild_room_add(x, y);
    }
    if (despawned > 0)
        SYNCLOG("World: %d wild creatures despawned", despawned);
    const int chunks = world_is_chunked() ? wp_count() : WORLD_WINDOW_CHUNKS * WORLD_WINDOW_CHUNKS;
    int wild_caps[WiG_COUNT];
    for (int g = 0; g < WiG_COUNT; g++)
        wild_caps[g] = wild_caps_289[g] * chunks / WILD_CAP_CHUNKS;
    if (day)
    {
        /* by day fewer: a try one second in four, under half the caps */
        int day_caps[WiG_COUNT];
        for (int g = 0; g < WiG_COUNT; g++)
            day_caps[g] = wild_caps[g] / WILD_DAY_CAP_PART;
        if (wild_rand(&rng, WILD_DAY_PACK_ONE_IN) == 0)
            wild_pack(&rng, &pl, counts, day_caps, hunting);
    } else
    {
        for (int t = 0; t < WILD_CHUNK_TRIES; t++)
            wild_pack(&rng, &pl, counts, wild_caps, hunting);
    }
    wild_spawn_fire_troll_in_lava(&rng, &pl);
    /* burrows: a pack out of the earth round each keeper's heart */
    {
        static int one_in_test = -1;
        if (one_in_test < 0)
        {
            const char *v = getenv("KFX_WORLD_BURROWS"); /* test hook: one burrow try in <n> a second and keeper */
            one_in_test = (v != NULL) ? max(1, atoi(v)) : 0;
            /* test hook: KFX_WORLD_BURROWODDS=<n> sets the same odds and leaves a dungeon's first night quiet
               (KFX_WORLD_BURROWS opens that night as well) */
            const char *o = getenv("KFX_WORLD_BURROWODDS");
            if ((v == NULL) && (o != NULL))
                one_in_test = max(1, atoi(o));
        }
        const long night = world_day_number();
        const int one_in = (one_in_test > 0) ? one_in_test : (night <= WILD_BURROW_EARLY_NIGHTS) ? WILD_BURROW_ONE_IN_EARLY :
            WILD_BURROW_ONE_IN;
        if ((one_in_test > 0) && ((game.play_gameturn % 400) == 3))
        {
            int hearts = 0;
            for (int a = 0; a < pl.count; a++)
                hearts += pl.heart[a];
            struct WildRng trng = rng; /* (a copy: the test line must not move the real draws) */
            MapSlabCoord wx = 0, wy = 0;
            long work = -1;
            for (int a = 0; (a < pl.count) && (work < 0); a++)
                if (pl.heart[a] && wild_work_site(&trng, pl.plyr[a], pl.ax[a], pl.ay[a], &wx, &wy))
                    work = (long)sqrt((double)wild_dist2(wx, wy, pl.ax[a], pl.ay[a]));
            /* and where the first keeper's imps are, and what they do */
            int imps = 0, digging = 0;
            long farthest = 0;
            for (int a = 0; a < pl.count; a++)
            {
                struct Dungeon *dungeon = pl.heart[a] ? get_players_num_dungeon(pl.plyr[a]) : INVALID_DUNGEON;
                if (dungeon_invalid(dungeon))
                    continue;
                long guard2 = 0;
                for (ThingIndex di = dungeon->digger_list_start; (di > 0) && (guard2++ < CREATURES_COUNT);)
                {
                    struct Thing *imp = thing_get(di);
                    struct CreatureControl *ictrl = creature_control_get_from_thing(imp);
                    if (thing_is_invalid(imp) || creature_control_invalid(ictrl))
                        break;
                    di = ictrl->players_next_creature_idx;
                    const CrtrStateId st = get_creature_state_besides_interruptions(imp);
                    imps++;
                    if ((st == CrSt_ImpDigsDirt) || (st == CrSt_ImpMinesGold) || (st == CrSt_ImpArrivesAtDigDirt) ||
                        (st == CrSt_ImpArrivesAtMineGold))
                        digging++;
                    const long d = (long)sqrt((double)wild_dist2(subtile_slab(imp->mappos.x.stl.num),
                        subtile_slab(imp->mappos.y.stl.num), pl.ax[a], pl.ay[a]));
                    if (d > farthest)
                        farthest = d;
                }
                break;
            }
            SYNCLOG("World test: burrows: %d anchors, %d hearts, hunting player 0: %d, night %ld, one in %d, imps at work far"
                " from home: %ld slabs out (-1: none); %d imps, %d digging or mining, the farthest %ld slabs from the heart",
                pl.count, hearts, (int)hunting[0], night, one_in, work, imps, digging, farthest);
        }
        for (int a = 0; a < pl.count; a++)
        {
            /* (the odds by the keeper's own nights too) */
            const int one_in_own = (one_in_test > 0) ? one_in_test :
                ((world_seat_day(pl.plyr[a]) <= WILD_BURROW_EARLY_NIGHTS) ? WILD_BURROW_ONE_IN_EARLY : WILD_BURROW_ONE_IN) *
                (day ? WILD_DAY_BURROW_TIMES : 1); /* by day a third as often */
            if (!pl.heart[a] || (hunting[pl.plyr[a]] >= WILD_HUNT_MAX) || (wild_rand(&rng, one_in_own) != 0))
                continue;
            if (!wild_pack_due(pl.plyr[a], true))
                continue; /* this keeper had a pack not long ago */
            /* a few tries for a spot of earth in the band: anywhere in it first, then nearer in, since the far part
               of the band is often ground that isn't loaded (round a small dungeon, or just after a load), where no
               burrow can open (seen 2026-11-11: whole nights without a pack) */
            /* where: round the keeper's imps where they dig or mine far from home, else round the heart. The threat is
               meant to land on work sites; a burrow by a walled dungeon only leaves its pack prowling at the walls.
               One time in four the heart still gets it, so a dungeon left open is found as well. (Seen 2026-11-13: with
               imps digging a tunnel 250 slabs out, every pack of five nights broke out by the heart, dug to its walls
               and stood there: thirteen packs, none reached anything.) */
            /* where (the user, 2026-11-15): 12 to 20 slabs from one of the keeper's Imps, any of them; a keeper with
               no Imps gets no pack. (The ring rule in wild_burrow keeps them out of the anchors' reach.) */
            MapSlabCoord cx = pl.ax[a], cy = pl.ay[a];
            if (!wild_any_imp(&rng, pl.plyr[a], &cx, &cy))
                continue;
            const TbBool site = true;
            for (int t = 0; t < 12; t++)
            {
                const int made = wild_burrow(&rng, &pl, a, cx, cy, site, counts, wild_caps, WILD_IMP_MAX);
                if (made > 0)
                {
                    hunting[pl.plyr[a]] = (uint8_t)min(255, hunting[pl.plyr[a]] + made);
                    break;
                }
            }
        }
    }
}
