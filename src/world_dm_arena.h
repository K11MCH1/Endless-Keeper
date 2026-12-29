/** Deathmatch layouts use chunk centres. Seat zero is the original world start. */
#ifndef WORLD_DM_ARENA_H
#define WORLD_DM_ARENA_H

struct WgWorld;
enum { DmArenaSide = 64, DmDuelTag = 0xd1, DmProfiles = 3, DmSeatLimit = 8 };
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
void wg_enable_dm(struct WgWorld *world, int realms);
#endif
