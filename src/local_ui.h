/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file local_ui.h
 *     Header file for local_ui.c.
 * @par Purpose:
 *     This machine's menus, panels, palette and mouse for what game logic did (the layer split's stage 4).
 * @par Comment:
 *     Just a header file - #defines, typedefs, function prototypes etc.
 * @date     07 Dec 2026
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#ifndef DK_LOCAL_UI_H
#define DK_LOCAL_UI_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
/* the look at the user shown: its view, its instance, the cues, the event box, the lightning and flash palettes.
   Single player: inside the turn before PaletteFadePlayer (where the instances' and the game's palette work was), or
   after a paused update with 0; a joined client: once for the server's turns it played. `turns`: the game turns
   played since the last look (0 while paused) */
void local_ui_turns(int turns);
/* the cues only (the rings, the pad, the tabs): single player's cues given after its look, before the world's local
   hooks and at the update's end */
void local_ui_cues(void);
void local_ui_world_look(void);
/* the state as it is now is the starting point: nothing seen so far is acted on (a level's start, a loaded game) */
void local_ui_adopt(void);
/* a level's start: this machine's keeper's panel, GUI and palette (init_player's own part until stage 4), then
   local_ui_adopt */
void local_ui_level_start(void);
/* this machine's keeper's start: the panel, the GUI, the room tab, the palette */
void init_local_player_ui(void);
/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
