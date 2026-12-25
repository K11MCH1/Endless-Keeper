/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_faction_pick.h
 *     Endless world: faction selection window when joining an Online world without an existing dungeon.
 */
/******************************************************************************/
#ifndef DK_WORLD_FACTION_PICK_H
#define DK_WORLD_FACTION_PICK_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

/** True while the Faction Picker modal window is open on this client. */
TbBool world_faction_pick_open(void);
/** Handles mouse/keyboard input while the Faction Picker is open; returns true if consumed. */
TbBool world_faction_pick_inputs(void);
/** Paints and shows the Faction Picker window (both Molten and Classic designs, scaled by UI Scale). */
void world_faction_pick_draw(void);
/** Client: handles the server's "\x01FP" notice asking this player to pick a faction. */
TbBool world_faction_pick_net_notice(const char *message);
/** Server: handles the client's "\x01FC<0|1>" reply choosing Keeper or Undead. */
TbBool world_faction_pick_server_request(int conn_id, const char *message);
/** Server: true when automated tests should bypass the interactive faction picker. */
TbBool world_faction_pick_bypass(void);
/** Server: returns chosen faction (WgrF_Keeper or WgrF_Undead) for conn_id, or -1 if not chosen yet. */
int world_faction_pick_server_choice(int conn_id);
/** Server: sends the "\x01FP" prompt once to conn_id. */
void world_faction_pick_server_ask(int conn_id);
/** Server: clears pending/chosen faction state for conn_id (after seating or disconnect). */
void world_faction_pick_server_clear(int conn_id);
/** Resets all client and server Faction Picker state (on level end/start). */
void world_faction_pick_reset(void);

#ifdef __cplusplus
}
#endif
#endif
