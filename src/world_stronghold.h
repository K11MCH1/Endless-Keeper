/** @file world_stronghold.h
 * Endless world generator 11. Pure slab plans, also used by the native layout sweep.
 */
#ifndef WORLD_STRONGHOLD_H
#define WORLD_STRONGHOLD_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define SH_SIDE 71
#define SH_ROOMS 16
#define SH_MAX_GATES 12
#define SH_OLD_MAX 47
#define OP_REGION 96            /* one outpost at most per 96x96 slabs (6x6 chunks) */
#define OP_CHANCE 55            /* percent of regions with one */
#define OP_START_DIST 70        /* slabs from the world's start at least */
#define OP_PATH 6               /* earth dug out from an outpost's entrance */
#define OP_MARGIN 4             /* slabs kept clear of the generator's structures */
#define SH_SHIFT 10 /* the generator's fortress radius */
enum ShFamily { ShF_Outpost = 0, ShF_Fortress = 1 };
enum ShTier { ShT_Small = 0, ShT_Moderate, ShT_Medium, ShT_Large, ShT_Massive, ShT_COUNT, ShT_Legacy = 6, ShT_None = 7 };
struct OpRng {
    uint64_t s;
};

static inline uint64_t op_mix(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

static inline int op_rand(struct OpRng *r, int n)
{
    r->s = op_mix(r->s);
    return (n > 0) ? (int)(r->s % (uint64_t)n) : 0;
}


#define SH_REACH (SH_SIDE / 2 + 2 + SH_SHIFT)
enum ShSpace { ShSpace_Blocked, ShSpace_Floor, ShSpace_Soil, ShSpace_Gallery };
int sh_relocate(uint8_t *space, int from, int mineral);
struct WgStructRef;
struct WgWorld;
/* Offsets from the site centre on the two slabs outside the entrance.
 * These stay inside the site's protected reach even when the route bends. */
struct ShApproach {
    int count, liquid;
    int8_t x[SH_SIDE+4], y[SH_SIDE+4];
};
void sh_approach(struct ShApproach *edge, struct WgWorld *w,
    int (*ground)(struct WgWorld *,int64_t,int64_t), int64_t cx, int64_t cy, int n, int dir, int biome);

struct ShSite {
    int64_t cx, cy;
    int tier;
};
/* The caller checks terrain, player starts and other sites at each trial. */
typedef int (*ShClear)(void *ctx, const struct WgStructRef *fort, int64_t x, int64_t y, int radius);
uint64_t sh_site_seed(uint64_t seed, int family, int64_t rx, int64_t ry);
int sh_region_rate(uint64_t seed, int64_t rx, int64_t ry, struct OpRng *rng, int pct);
int sh_region_rng(uint64_t seed, int64_t rx, int64_t ry, struct OpRng *rng);
int sh_outpost_origin(struct OpRng *rng, int64_t rx, int64_t ry, int64_t *mx, int64_t *my, uint64_t *seed);
int sh_select_outpost(struct ShSite *site, int64_t rx, int64_t ry, int64_t mx, int64_t my, uint64_t seed,
    int preferred, int version, ShClear clear, void *ctx);
int sh_select_fortress(struct ShSite *site, const struct WgStructRef *ref, int preferred, int version, ShClear clear, void *ctx);
struct ShChamber {
    int x, y, w, h, role;
};
enum ShCharacter { ShMilitary, ShWealthy, ShDevout, ShParanoid, ShExpedition, ShAncient, ShCharacters };
enum ShFeature {
    ShF_Sunken=1, ShF_Twins=2, ShF_Ruins=4, ShF_Pool=8, ShF_Prison=16, ShF_Avenue=32,
    ShF_Secret=64, ShF_Peninsula=128, ShF_Ambush=256, ShF_Tower=512, ShF_Mine=1024, ShF_Sanctuary=2048
};
/* Canonical coordinates, after undoing the site's rotation and reflection. */
struct ShLand {
    uint64_t world;
    int64_t cx, cy;
    int biome;
    const uint8_t *ground;
};
struct ShLayout {
    int n, fortress, tier, theme, rooms, procedural;
    int door, yard, half, walled, moat, bridge, islands, inner;
    int hx, hy;
    int character, influence, features, branches, loops, sword[2], prison;
    uint64_t design;
    struct ShChamber room[SH_ROOMS];
    char cell[SH_SIDE][SH_SIDE];
};
#define SH_GOALS 12
enum ShLeader { ShL_Priest=1, ShL_Knight, ShL_Mage, ShL_Archer, ShL_Champion };
struct ShGoal { uint8_t kind,x,y; };
enum ShKind { ShO_Sword, ShO_Standard, ShO_Bell, ShO_Fountain, ShO_Rack, ShO_Cage, ShO_Altar, ShO_COUNT };
struct ShObjectives {
    struct ShGoal goal[SH_GOALS];
    int goals, ritual, commander, bell;
    int cube, first_room;
};
/* Reserved cells contain portals or chests. The game also uses the last roll
 * to place a Cube when both the trap and its creature are available. */
void sh_plan_objectives(struct ShObjectives *p, const struct ShLayout *l, uint64_t seed,
    int fixture, const uint8_t reserved[SH_SIDE][SH_SIDE]);
int sh_layout_size(int fortress, int tier);
int sh_layout_make(struct ShLayout *l, int fortress, int tier, uint64_t seed, int bridges);
int sh_layout_valid(const struct ShLayout *l);
int sh_site_layout(struct ShLayout *layout, int fort, int tier, uint64_t seed, int bridges, int version,
    int *dir, int *mirror, struct OpRng *rng);
void sh_orientation(int tier, uint64_t seed, int *dir, int *mirror, struct OpRng *rng);
int sh_land_layout(struct ShLayout *layout, int fort, int tier, uint64_t seed, int bridges, int version,
    const struct ShLand *land);
const char *sh_yard_prop(const struct ShLayout *layout, int x, int y);
int sh_room_role(const struct ShLayout *layout, int index);
void sh_rotate(int n, int dir, int x, int y, int *rx, int *ry);
#ifdef __cplusplus
}
#endif
#endif
