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

/* The Online password (the user, 2026-12-12: "A toggle to enable password. An input for the password that is greyed
   out when the toggle is not enabled"): this machine's, for every world it opens (settings.toml [network]). */
#define WORLD_ONLINE_PASSWORD_MAX 31
TbBool world_online_password_on(void);
const char *world_online_password(void);
/** What new players must type: the password while the toggle is on, else "" (none). */
const char *world_online_password_effective(void);
/** The Game Menu changed it: kept, and an open world takes it at once. */
void world_online_password_set(TbBool on, const char *text);
/** settings.toml: read, and whether it changed since it was last read or written. */
void world_online_password_load(TbBool on, const char *text);
TbBool world_online_password_changed(void);
void world_online_password_saved(void);
/** Test hook KFX_WORLD_ONLINE (world_online.c): each turn of this machine's world. */
void world_online_test_turn(void);

#ifdef __cplusplus
}
#endif

#endif
