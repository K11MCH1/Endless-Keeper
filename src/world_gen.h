/******************************************************************************/
/** @file world_gen.h
 *     Endless-world chunk generator.
 * @par Purpose:
 *     C port of the generation part of the Python reference generator (worldgen.py)
 *     (GENERATOR_VERSION 2). A chunk is a pure function of (seed, chunk x, chunk y):
 *     climate and biomes, terrain, caves, liquids, resources, then the structures (player start, enemy
 *     keepers, hero fortresses, neutral portals, rewards) with their things.
 *     The Python generator is the reference; tests/world_gen/ compares the two.
 * @par Comment:
 *     No engine dependencies: this file and world_gen.c also build natively for
 *     the reference test. Doubles must be IEEE (SSE2, no x87, no FMA contraction).
 */
/******************************************************************************/
#ifndef WORLD_GEN_H
#define WORLD_GEN_H

#include <stddef.h>
#include <stdint.h>
#include "world_options.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WG_GENERATOR_VERSION 6 /* worldgen.GENERATOR_VERSION (2: biomes; 3: no gold round the start dungeon;
                                  4: the start portal lines up with the heart, 10-30 slabs out;
                                  5: no dirt path round the start dungeon; gems rare, 1-2 slabs;
                                  6: gold seams of hand-made-level shapes, across liquids and through rock;
                                  only reachable gold, gems and structures; the start portal 8-14 out) */
/* Version 7 (C only while it is tuned; worldgen.py follows when it is settled): biomes at several sizes that
 * shift with the distance from the start, ground shaped by each biome, ridges along borders, liquids that belong
 * to their biomes, landmarks (great rivers, mountain ranges, giant caverns), open and solid stretches, gold by
 * biome, and five new biomes: lava and flooded oceans (islands), lava and flooded rivers (braided, with fords)
 * and Dead Man's Land (plain earth). A world keeps the version it was made with. */
/* Version 8 (2026-11-22, the user: "everything seems too far to reach"): version 7's land, its structures packed
 * tighter (about 2.5 times as many in the same ground: smaller placement grids, the same sizes) and nearer the start
 * (hero fortresses from 40 slabs, computer keepers from 80; portals and caves as before). */
/* Version 9 (2026-11-24, the user): version 8 with portals spread out (about a third as many, ~110 slabs apart),
 * more reward caves to make up for it (about 1.45 times), and computer keepers from 50 slabs; and (2026-11-25) rival
 * pairs: two enemy keepers facing each other across a battlefield, about 2 in 1000 x 1000 slabs, their nearer heart
 * 180+ slabs from the start (WgT_Rival, build_rival). */
/* Version 10 (2026-12-05, the user: "Replace water for Ice in snow biomes"): version 9 with every water slab of the
 * Frozen biome (the snow, texture pack WINTER) made Ice (WgS_Ice, the engine's ICE, slab 62: floor nobody owns that
 * creatures slide on), the land's lakes and rivers and the structures' moats alike; water of other biomes, the flooded
 * provinces too, stays water. The land is version 9's in every other way (the change is the chunk's last step). */
/* Version 11 retains v10 terrain and changes the engine's stronghold overlay. */
/* 13 reserves full-size strongholds on any ground. */
/* 15 redesigns Dark Forest with organic main path networks, structure entrance
 * access paths, a protected slab mask, and post-generation accessibility validation. */
/* 16 limits Gem slabs to Circle 4 and beyond. 17 adds per-world settings. */
#define WG_GENERATOR_LATEST 17
#define WG_CUSTOM_VERSION 17
#define WG_GEM_CIRCLES_VERSION 16

#define WG_FOREST_ROADS_VERSION 15
#define WG_VAULT_VERSION 14
#define WG_BLEND_VERSION 13
#define WG_FOREST_VERSION 12
#define WG_STRONGHOLDS_VERSION 11
#define WG_ICE_FROM_VERSION 10 /* the first generator version with Ice (WgS_Ice) */
#define WG_RIVALS_FROM_VERSION 9 /* the first generator version with rival pairs (WgT_Rival) */
#define WG_V6_BIOMES 8 /* the biomes of versions 2-6: points of the climate */
#define WG_CHUNK 16
#define WG_CHUNK_CELLS (WG_CHUNK * WG_CHUNK)
#define WG_MAX_CHUNK_THINGS 96
#define WG_MAX_CHUNK_STRUCTS 16
#define WG_NAME_LEN 24

/** Slabs the generator makes. Names (wg_slab_name) are fxdata/terrain.cfg names, as in worldgen.py. */
enum WgSlab {
    WgS_Rock = 0,   /* HARD */
    WgS_Gold,       /* GOLD */
    WgS_DenseGold,  /* DENSE_GOLD */
    WgS_Gems,       /* GEMS */
    WgS_Earth,      /* DIRT */
    WgS_Path,       /* PATH */
    WgS_Claimed,    /* PRETTY_PATH */
    WgS_Lava,       /* LAVA */
    WgS_Water,      /* WATER */
    WgS_Wall,       /* WALL: automatic reinforced wall */
    WgS_Portal,     /* ENTRANCE_ZONE */
    WgS_Heart,      /* HEART_PEDESTAL */
    WgS_Treasury,   /* TREASURY_AREA */
    WgS_Lair,       /* LAIR_AREA */
    WgS_Hatchery,   /* HATCHERY */
    WgS_Training,   /* TRAINING_AREA */
    WgS_Library,    /* BOOK_SHELVES */
    WgS_DoorWood,   /* DOOR_WOODEN */
    WgS_DoorBrace,  /* DOOR_BRACE */
    WgS_Ice,        /* ICE: generator version 10 on, the Frozen biome's water (WG_ICE_FROM_VERSION) */
    WgS_COUNT
};

/** Biomes (worldgen.py BIOMES, in that order). wg_biome_name gives worldgen.py's names. */
enum WgBiome {
    WgB_Earthen = 0,
    WgB_Rocky,
    WgB_Volcanic,
    WgB_Flooded,
    WgB_Frozen,
    WgB_Sandstone,
    WgB_Crystal,
    WgB_Ruins,
    /* generator version 7 (provinces and cells of their own, not points of the climate) */
    WgB_LavaOcean,
    WgB_FloodedOcean,
    WgB_LavaRivers,
    WgB_FloodedRivers,
    WgB_DeadMans,
    WgB_DarkForest,
    WgB_COUNT
};

/** Owner of a slab or thing. worldgen.py uses tokens: None, "player", "heroes", "keeper:keeper@cx,cy". */
enum WgOwner {
    WgO_Neutral = 0,
    WgO_Player  = 1,
    WgO_Heroes  = 2,
    WgO_Keeper  = 3, /* the keeper named by WgChunk.keeper (cells) or WgThing.keeper (things) */
};

/** Structure types, in worldgen.py's names: "start", "keeper", "fortress", "portal", "reward". */
enum WgStructType {
    WgT_Start = 0,
    WgT_Keeper,
    WgT_Fortress,
    WgT_Portal,
    WgT_Reward,
    /* Rival pair (generator version 9 on; not in worldgen.py): two enemy keepers at war across a battlefield. Only
     * the generator's own type: wg_structures_in and the chunks report a pair as two keeper structures (WgT_Keeper
     * refs with WgStructRef.rival set), each with the other's id. A mask with WgT_Keeper finds them. */
    WgT_Rival,
    WgT_COUNT
};

/** The battlefield between a rival pair's keepers (WgStructRef.field_kind); wg_field_name gives its name. */
enum WgField {
    WgF_Field = 0,   /* the Killing Field: open dirt with a few mounds of earth */
    WgF_Moats,       /* the Lava Moats: two lava moats across the field, crossed by dirt crossings 3+ slabs wide */
    WgF_Island,      /* the Burning Isle: a dirt island in a lava ring, dirt bridges 3-5 slabs wide to each side */
    WgF_Ford,        /* the Drowned Ford: a band of water across the middle, with dirt fords */
    WgF_Narrows,     /* the Narrows: the field pinches to a pass 3 or 5 slabs wide between lava pits */
    WgF_Pillars,     /* the Broken Hall: dirt among pillars of impenetrable rock */
    WgF_COUNT
};

/** Identifies a structure, like worldgen.py's Structure.id "<type>@<start_cx>,<start_cy>". */
struct WgStructId {
    uint8_t type;      /* WgStructType */
    int32_t start_cx;
    int32_t start_cy;
};

/** Reward kinds (WgStructRef.reward), worldgen.py: "special_box", "neutral_creatures", "gold_hoard". */
enum WgRewardKind { WgR_None = 0, WgR_SpecialBox, WgR_NeutralCreatures, WgR_GoldHoard };

#define WG_MAX_REF_CREATURES 12

/** A name and how many of it, for WgStructRef.creatures. */
struct WgNameCount {
    char name[WG_NAME_LEN];
    uint8_t count;
};

/** A structure reference, like worldgen.py's Structure.ref(). Coordinates are world slabs. */
struct WgStructRef {
    struct WgStructId id;
    int64_t origin_x, origin_y;
    int64_t bbox_x1, bbox_y1, bbox_x2, bbox_y2;
    double distance;                 /* from the player start, unrounded */
    /* per type (zero when the type has no such field) */
    int64_t heart_x, heart_y;        /* start, keeper */
    int64_t portal_x, portal_y;      /* start, keeper, portal */
    int64_t gold_x, gold_y;          /* keeper */
    int64_t gate_x, gate_y;          /* fortress */
    int32_t threat_radius;           /* keeper: slabs */
    int32_t money;                   /* keeper: starting gold */
    int32_t size;                    /* fortress */
    uint8_t moat;                    /* fortress */
    uint32_t vault;                  /* nonzero for a regional puzzle dungeon */
    uint8_t reward;                  /* reward: WgRewardKind */
    char box[WG_NAME_LEN];           /* reward special_box: object name */
    uint8_t rooms[4];                /* keeper: WgSlab of the room to the north, east, south, west */
    int32_t creature_kinds;          /* entries used in creatures[] */
    struct WgNameCount creatures[WG_MAX_REF_CREATURES]; /* keeper "creatures", fortress "heroes", reward
                                                           "creatures": count per name, in worldgen.py's order */
    uint8_t biome;                   /* WgBiome at the origin (ref()["biome"]) */
    /* keeper of a rival pair (zero for every other structure): the pair, its rival and their battlefield */
    uint8_t rival;                   /* 0: none; 1: the pair's first keeper (west or north), 2: the second */
    uint8_t field_kind;              /* WgField */
    struct WgStructId rival_id;      /* the other keeper of the pair */
    int64_t rival_heart_x, rival_heart_y;
    int64_t field_x, field_y;        /* the battlefield's middle */
    int32_t field_half;              /* slabs from the middle to either end of the battlefield (along the hearts' line) */
    int32_t field_width;             /* slabs from the battlefield's middle line to its sides, about */
};

/** A thing placed by a structure (worldgen.py's thing dicts). */
struct WgThing {
    uint8_t is_creature;             /* 1: kind "creature", 0: kind "object" */
    char name[WG_NAME_LEN];          /* creature.cfg / objects.cfg name */
    uint8_t owner;                   /* WgOwner */
    struct WgStructId keeper;        /* when owner == WgO_Keeper */
    double x, y;                     /* world subtiles (slab = floor(x / 3)) */
    uint8_t level;                   /* creatures: 1..10; objects: 0 */
    uint8_t starting_fighter;        /* 1-based in an ordinary keeper's whole layout, 0 for all other things */
    uint8_t has_gate;                /* HERO_GATE: gate = its fortress */
    struct WgStructId gate;
};

/** One chunk: world slabs 16*cx .. 16*cx+15 (same for y). */
struct WgChunk {
    uint64_t seed;
    int32_t cx, cy;
    uint8_t slabs[WG_CHUNK_CELLS];   /* WgSlab, index ly*16+lx */
    uint8_t owners[WG_CHUNK_CELLS];  /* WgOwner */
    uint8_t biomes[WG_CHUNK_CELLS];  /* WgBiome, index ly*16+lx */
    uint8_t has_keeper;              /* 1 when any cell or thing is owned by a keeper */
    struct WgStructId keeper;        /* that keeper (at most one keeper can touch a chunk) */
    int thing_count;
    struct WgThing things[WG_MAX_CHUNK_THINGS];        /* in worldgen.py's order */
    int struct_count;
    struct WgStructRef structs[WG_MAX_CHUNK_STRUCTS];  /* structures touching the chunk, worldgen.py's order */
};

struct WgWorld;
struct WfCache;
/** Lazy road cache owned by the generator. The planner supplies the size,
 * so stand-alone users of world_gen.c need no forest implementation. */
struct WfCache *wg_forest_cache(struct WgWorld *world, size_t bytes);

/** worldgen.parse_seed for text: digit strings ("-12", "105") are integers masked to 64 bits; any other
 *  text is hashed (sha256 of "seed:" + text, first 8 bytes little endian). Returns 0 and sets *seed. */
int wg_parse_seed(const char *text, uint64_t *seed);

/** A world for a seed. Caches structure starts and layouts; free it with wg_world_destroy. */
struct WgWorld *wg_world_create(uint64_t seed);
/** A world of a given generator version (6 or 7; wg_world_create is version WG_GENERATOR_VERSION). */
struct WgWorld *wg_world_create_version(uint64_t seed, int version);
int wg_world_version(const struct WgWorld *world);
struct WgWorld *wg_dm_world(uint64_t seed, int version, const struct WgOptions *options, int realms, int classic);
struct WgWorld *wg_world_custom(uint64_t seed, int version, const struct WgOptions *options);
/* Streamed worlds apply the upper bound once all player starts are known. */
void wg_defer_gem_end(struct WgWorld *world);
const struct WgOptions *wg_options(const struct WgWorld *world);
void wg_world_destroy(struct WgWorld *world);
uint64_t wg_world_seed(const struct WgWorld *world);

/** worldgen.World.generate_chunk. Returns 0, or -1 if a limit (things, structs) was exceeded. */
int wg_generate_chunk(struct WgWorld *world, int32_t cx, int32_t cy, struct WgChunk *out);

int wg_land_fits(struct WgWorld *w, int64_t x1, int64_t y1, int64_t x2, int64_t y2, int no_provinces);
/** The reserved fortress itself may intersect its new footprint. Outposts pass NULL. */
int wg_stronghold_clear(struct WgWorld *w, const struct WgStructRef *fort, int64_t x, int64_t y, int a, int margin);

/* Optional synchronous dispatch. Complete every range before returning. */
typedef void (*WgDispatch)(uint32_t count, uint32_t grain,
    void (*job)(uint32_t, uint32_t, uint32_t, void *), void *args);
/* Reward positions in wg_structures_in order without constructing the layouts.
 * Return the total count and store at most the first WG_REWARD_ORIGINS. */
#define WG_REWARD_ORIGINS 32
int wg_reward_origins(struct WgWorld *world, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
    int64_t out[][2], WgDispatch dispatch);
/* Nearest keeper layouts in the same bounded source order as the profiler.
 * Returns -1 if the caller must use general enumeration. NULL runs serially. */
int wg_rank_keepers(struct WgWorld *world, struct WgStructRef *out, int cap, int want, WgDispatch dispatch);

/** A placement check. Stops on the first overlap and does not construct any layouts. */
int wg_has_structure(struct WgWorld *world, int64_t x1, int64_t y1, int64_t x2, int64_t y2, unsigned type_mask);

/** worldgen.World.structures_in(box, specs): structures of the types in type_mask (bit 1<<WgStructType;
 *  WgT_Start is never returned, as in Python) whose bbox overlaps the box, in Python's order. Returns how
 *  many were found (may exceed max; only max are written). A mask of 0 finds nothing (Python's specs=None
 *  is all four types: 0x1E). */
int wg_structures_in(struct WgWorld *world, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
                     unsigned type_mask, struct WgStructRef *out, int max);

/** A number that changes when the generator empties what it remembers of structure places. Results never depend
 *  on that memory; a caller that fills it ahead of a large wg_structures_in, a small box at a time, can tell from
 *  this that it has to begin again. */
unsigned wg_structure_memory_epoch(const struct WgWorld *world);

/** The ground at a world slab as the terrain stage makes it, before gems and structures (a WgSlab): for the engine's
 *  own structures to fit into the land. Not part of worldgen.py: it changes no chunk. */
int wg_terrain_at(struct WgWorld *world, int64_t x, int64_t y);

/** The player's start structure (heart at world slab 8,8). */
void wg_start_ref(struct WgWorld *world, struct WgStructRef *out);

const char *wg_slab_name(int slab);
const char *wg_struct_type_name(int type);
const char *wg_biome_name(int biome);
/** Test hook (a played session): rival pairs may stand from this many slabs from the start (their middle; 0: the
 *  rule's 220). Never in a real world: it changes where the pairs and what yields to them stand. Call it right after
 *  creating the world. */
void wg_world_set_rival_min_dist(struct WgWorld *world, int slabs);
/** The name of a rival pair's battlefield (WgField), e.g. "the Burning Isle". */
const char *wg_field_name(int kind);
/** The KeeperFX texture pack of a biome (texture_pack_desc id: STANDARD 1, ANCIENT 2, WINTER 3, ...). */
int wg_biome_texture(int biome);
/** Biome at world slab (x, y): worldgen.World.biome_at. */
int wg_biome_at(const struct WgWorld *w, int64_t x, int64_t y);

#ifdef __cplusplus
}
#endif
#endif
