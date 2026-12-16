/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_caretaker.h
 *     Endless worlds: the caretaker that keeps an offline player's dungeon.
 */
/******************************************************************************/
#ifndef DK_WORLD_CARETAKER_H
#define DK_WORLD_CARETAKER_H

#include "bflib_basics.h"
#include "globals.h"

struct Thing;

#ifdef __cplusplus
extern "C" {
#endif

/** A caretaker keeps the player's dungeon (a player who left: hand_waiting_placeholders_to_ai, for a seat
 *  world_caretaker_due; a reset dungeon whose player is still away). */
TbBool world_caretaker_start(PlayerNumber plyr_idx);
/** The server: a player with a dungeon left the world while it was played (not its built-in server's owner: that
 *  world stops). Its seat gets a caretaker (2026-12-16: only then; never for a loaded world). */
void world_caretaker_player_left(PlayerNumber plyr_idx);
/** Has this seat's player left the world while it was played, and not come back (a caretaker is due)? */
TbBool world_caretaker_due(PlayerNumber plyr_idx);
/** A world was loaded (not a client's resync): a caretaker's computer saved with it is switched off; the seat stays its
 *  away player's. */
void world_caretaker_after_load(void);
/** The player is back: the caretaker goes. */
void world_caretaker_end(PlayerNumber plyr_idx);
/** A dungeon held as an away player's (world_caretaker_active is true) with no computer taking the seat: a keeper at
 *  a World Boss fight (world_boss.c). */
void world_caretaker_hold(PlayerNumber plyr_idx, TbBool on);
/** Is a caretaker keeping this dungeon (its imps dig nothing, its gold is held)? */
TbBool world_caretaker_active(PlayerNumber plyr_idx);
/** Endless worlds (2026-11-13): a creature of a dungeon the caretaker keeps gains no experience and no levels. */
TbBool world_creature_growth_frozen(const struct Thing *thing);
/** Every turn on the server (or the one machine): the gold held. */
void world_caretaker_turn(void);
/** A new world or a load: no caretakers yet. */
void world_caretaker_reset(void);
/** In single player, would this machine's packets be dropped (no player, not allocated, computer-controlled)? */
TbBool world_local_input_lost(void);

#ifdef __cplusplus
}
#endif
#endif
