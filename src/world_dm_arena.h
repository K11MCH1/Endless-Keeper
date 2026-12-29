/** The prototype duel uses two of the pages loaded around the initial Heart. */
#ifndef WORLD_DM_ARENA_H
#define WORLD_DM_ARENA_H

struct WgWorld;
enum { DmArenaSide = 64, DmEnemyChunk = -2, DmDuelTag = 0xd1 };

/* WorldGameRules.reserved travels to the built-in host and survives GRL1 saves.
 * Values outside these three duel profiles retain the original world behaviour. */
static inline int dm_is_duel(unsigned tag)
{
    return tag >= DmDuelTag && tag <= DmDuelTag + 2;
}

unsigned dm_live_profile(void);
void wg_enable_duel(struct WgWorld *world);
#endif
