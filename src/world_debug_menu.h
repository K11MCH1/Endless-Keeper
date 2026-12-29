/******************************************************************************/
// Endless Keeper - the debug menu (with cheats on)
/******************************************************************************/
/** @file world_debug_menu.h
 *     The debug menu: F11 or the DEBUG button at the top of the screen opens it. World Boss now, gold, the fog off, a
 *     creature placer. In every build since 2026-12-17 (before, only in the developer's own build), but only while
 *     cheats are on: without them there is no button, F11 does nothing and the machine that runs the game refuses its
 *     packet.
 */
/******************************************************************************/
#ifndef WORLD_DEBUG_MENU_H
#define WORLD_DEBUG_MENU_H

#include "bflib_basics.h"
#include "globals.h"
#include "net_main.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The fog off for this machine's view (map_data.c: everything counts as revealed to this machine's player). */
extern TbBool world_debug_fog_off;

/** GameUI.cpp: the DEBUG button and the window, over the HUD. */
void world_debug_menu_draw(void);
/** front_input.c, before the view's own inputs: the window's clicks, typing, the placer. True: taken. */
TbBool world_debug_menu_inputs(void);
/** front_input.c: the pointer is over the button or the window (no click goes through them). */
TbBool world_debug_menu_mouse_over(void);
/** power_hand.c: while placing, the creature stands on the pointer instead of the Hand. */
TbBool world_debug_menu_draw_hand(long cursor_x, long cursor_y);
/** engine_render.c: the placer's box on the ground. */
void world_debug_menu_cursor_box(void);
/** net_state.c: this player's machine turned the fog off (a server sends it its area unfiltered). */
TbBool world_debug_player_sees_all(PlayerNumber plyr_idx);
/** packets.c: PckA_WorldDebug on the machine that runs the game (refused when the user may not cheat). */
void world_debug_menu_packet(NetUserId user, PlayerNumber plyr_idx, unsigned long par1, unsigned long par2,
    unsigned short par3, unsigned short par4);
/** net_anticheat.c: only the offline DM owner can also toggle fog without cheats. */
TbBool world_debug_packet_needs_cheats(NetUserId user, unsigned long par1, unsigned long par2);
void dm_debug_fog_reset(void);
/** net_anticheat.c's test hook ("#cheat debug"): the menu's gold sent as a changed game would, past the menu's check. */
void world_debug_menu_test_gold(void);

#ifdef __cplusplus
}
#endif
#endif
