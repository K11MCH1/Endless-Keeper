/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_torture.h
 *     Endless worlds: torture converts by the torturer's level (world_torture.c, 2026-12-15).
 */
/******************************************************************************/
#ifndef DK_WORLD_TORTURE_H
#define DK_WORLD_TORTURE_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

/** A success held in a Torture Chamber reserves the next free army place. */
TbBool world_torture_pending(PlayerNumber p);
void world_torture_wait(struct Thing *victim, PlayerNumber p);
TbBool world_army_has_space(PlayerNumber p);
/** Other recruits may use only places left after that reservation. */
TbBool world_can_recruit(PlayerNumber p);

/** The chance (0-100) a broken victim converts to the torturing keeper: 100 at the keeper's level or below, 10 less for
 *  each level the victim has over it. */
int world_torture_convert_chance(const struct Thing *creatng, PlayerNumber torturer);
/** A broken victim that did not convert goes free in the torturer's dungeon: out of the Torture Chamber, wrecking the
 *  rooms it finds (a hero's objective becomes Attack Rooms), fighting what it meets. True when it found a room to
 *  wreck. */
TbBool world_torture_release(struct Thing *creatng, PlayerNumber torturer);
/** A broken victim's roll (its own random series): true when it converts to the torturer. */
TbBool world_torture_converts(struct Thing *creatng, PlayerNumber torturer);

#ifdef __cplusplus
}
#endif
#endif
