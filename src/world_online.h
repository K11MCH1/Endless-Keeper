/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_online.h
 *     Endless Keeper: the pause menu's Online button (2026-12-07). The player's own world opens to others and closes
 *     again, Minecraft's way: it is listed on the World List and this network's lists by its name.
 */
/******************************************************************************/
#ifndef DK_WORLD_ONLINE_H
#define DK_WORLD_ONLINE_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct GuiButton;
struct GuiMenu;

/** The button's words ("Online: Off", "Online: On", "Online: ..." while the server answers). */
extern char world_online_label[40];

/** The pause menu has the button: the player's own endless world (its built-in server, or this game itself). */
TbBool world_online_shown(void);
/** The Online toggle (the Game Menu's switch): -1 not offered, 0 off, 1 asked (the answer on its way), 2 on. */
int world_online_state(void);
void world_online_click(struct GuiButton *gbtn);
void world_online_maintain(struct GuiButton *gbtn);
/** The pause menu's create callback: one row taller when the button is shown. */
void world_online_options_create(struct GuiMenu *amnu);
/** Test hook KFX_WORLD_ONLINE (world_online.c): each turn of this machine's world. */
void world_online_test_turn(void);

#ifdef __cplusplus
}
#endif

#endif
