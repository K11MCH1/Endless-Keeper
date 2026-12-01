/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_captives.h
 *     Endless worlds: a computer keeper's captives - each one's fate chosen by what it is worth now (world_captives.c).
 */
/******************************************************************************/
#ifndef WORLD_CAPTIVES_H
#define WORLD_CAPTIVES_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Computer2;

/** One thought of the captive ledger for a computer keeper (or a player's assistant): every captive in its Prison or
 *  Torture Chamber valued for each fate, the best one acted on (carried, healed, left). threatened: it is under attack
 *  or defending (quick results count for more); may_heal: it may cast Heal on its torture victims, only from spare_gold
 *  (gold above what it keeps back). */
void world_captives_think(struct Computer2 *comp, PlayerNumber plyr_idx, TbBool threatened, TbBool may_heal, long spare_gold);
/** Does the ledger decide this keeper's captives (KeeperFX's own prisoner events stand aside)? */
TbBool world_captives_owned(PlayerNumber plyr_idx);
void world_captives_reset(void);
/** Test switch KFX_WORLD_CAPTEST (world_captives.c); called every world turn. */
void world_captives_test_turn(void);

#ifdef __cplusplus
}
#endif
#endif
