/** Deathmatch layouts use chunk centres. Seat zero is the original world start. */
#ifndef WORLD_DM_ARENA_H
#define WORLD_DM_ARENA_H

struct WgWorld;
struct WgOptions;
enum { DmStartChoices = 6 };
int dm_start_choice(int setting, int index);
void dm_set_start_choice(struct WgOptions *options, int setting, int index);
int dm_start_resource(const struct WgOptions *options, int setting, int computer);
enum { DmArenaSide = 64, DmDuelTag = 0xd1, DmProfiles = 3, DmSeatLimit = 16 };
/* Nine full chunks plus room for rock on both sides at the smallest size. */
enum { DmMinSide = 152, DmDefaultSide = 170, DmMaxSide = 208 };
/* World chunk (0,0) contains the host Heart at slab (8,8). */
enum { DmHome = 8, DmRimDepth = 7 };
struct DmSpot { int cx, cy; };
struct DmArena {
    int side, left, top; /* slab coordinates relative to the player's Heart */
    struct DmSpot seats[DmSeatLimit];
};

/* GRL1 retains the original three 1v1 profiles. Each additional AI adds three more. */
static inline int dm_realm_count(unsigned tag)
{
    return tag >= DmDuelTag && tag < DmDuelTag + (DmSeatLimit - 1) * DmProfiles
        ? 2 + (int)(tag - DmDuelTag) / DmProfiles : 0;
}

static inline int dm_is_match(unsigned tag)
{
    return dm_realm_count(tag) != 0;
}

unsigned dm_live_profile(void);
const struct DmArena *dm_arena(int realms);
/* Explicit DM map markers travel in the immutable terrain snapshot.
 * They resolve to path or hero floor before reaching the renderer. */
enum DmMarker {
    DmArcher = 64, DmBarbarian, DmWizard, DmKnight, DmChampion, DmChest,
    DmTorch, DmStatue, DmPillar, DmDwarfRecruit,
    DmBanner, DmLantern, DmFlag, DmBarrel, DmGuardian, DmCandle,
    DmHall, /* Terrain, not a spawned object. */
    DmMarkerLimit = 256, DmChunkMarkerLimit = 48
};
static inline int dm_marker(int tile) { return tile >= DmArcher && tile <= DmCandle; }
struct DmBoard {
    unsigned char side, count, biome, inset; /* first chunk offset inside the arena */
    unsigned char x[DmSeatLimit], y[DmSeatLimit]; /* chunk centres, map relative */
    unsigned char ground[DmMaxSide * DmMaxSide];
};
int wg_dm_guard_post(const struct WgWorld *world, const char *model, int x, int y, int *tx, int *ty);
void wg_dm_preview(const struct DmBoard *board, const struct DmArena *arena, int realms, unsigned char *tiles);
enum DmResources { DmMixed, DmGoldOnly, DmGemsOnly, DmResourcesCount };
enum DmResources dm_resources(const struct WgOptions *options);
void wg_dm_generate(struct DmBoard *board, unsigned seed, enum DmResources resources);
void wg_dm_border(struct DmBoard *board, unsigned seed);
void wg_dm_board(struct WgWorld *world, const struct DmBoard *board, const struct DmArena *arena, unsigned humans);
void wg_enable_dm(struct WgWorld *world, int realms);
#endif
