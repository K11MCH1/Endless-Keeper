/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file front_main.h
 *     Endless Keeper: the main menu and its pages, one page at a time over a live background (2026-12-07).
 * @par Purpose:
 *     The user's main menu (tools\keeperfx-engine-patch\main-menu-2026-12-07\SPEC.md): the Molten look without a
 *     panel, the launcher's title in the top right, Singleplayer, Multiplayer, Options and Quit Game under it, and a
 *     live background (front_scenery.c) that keeps playing while only the menu's content changes. Singleplayer lists
 *     the player's worlds (or opens Create World when there is none); Multiplayer opens the World List (a world goes
 *     online from its pause menu). WINDOW_STYLE=CLASSIC keeps the old menus.
 */
/******************************************************************************/
#ifndef FRONT_MAIN_H
#define FRONT_MAIN_H

#include "bflib_basics.h"
#include "bflib_guibtns.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The new look is on: not WINDOW_STYLE=CLASSIC, not a dedicated server. */
TbBool front_main_modern(void);
struct TbSprite;
TbBool front_dm_touch(int phase, int x, int y);
void front_dm_resume(void);
void front_dm_waiting(void);
void front_dm_join(const char *name, const char *address, int port);
/** The menus' pointer sprite was set (vidmode.c): OpenGL and Vulkan draw the user's high-resolution picture in its
 *  place (not with WINDOW_STYLE=CLASSIC). */
void front_main_pointer_picture(const struct TbSprite *spr);
/** A frontend screen of the main menu's set (drawn over the same background, changed without a fade). */
TbBool front_main_family(int state);
/** The state to go to instead of `nstate` from `from` (the old Endless menus' places in the new set). */
int front_main_redirect(int from, int nstate);
/** Where Escape (or a right click) goes back to from one of the new pages. */
int front_main_back_state(int state);
/** The frontend's draw, the screens of the set: the live background, true when it was drawn (else the frontend's own
 *  picture is wanted). */
TbBool front_main_background(void);
/** After draw_gui: the main menu's title and buttons, or the page, painted. */
void front_main_prepare_title(void);
void front_main_draw(void);
void front_profile_poll(void);
TbBool front_social_lobby(void);
/** Opens Create World from the main menu (test hooks), its draft Game Rules reset. */
void front_main_open_create_world(void);
void front_main_seed_draft(char *saved, TbBool restore);
unsigned long front_main_preview_seed(TbBool reroll);
/** The new pages' frontend states set up and shut down. */
void front_main_setup(int state);
void front_main_shutdown(int state);
/** The modern main menu's buttons (frontend.cpp gives them to frontend_main_menu when the new look is on). */
extern struct GuiButtonInit front_main_buttons[];
/** The menus' loading screen is up (their live background's first scene isn't in yet: front_scenery_holding): the
 *  frontend draws it instead of the menu and takes no clicks (2026-12-08). */
TbBool front_main_holding(void);
/** The menus' music (2026-12-08): one of keeper02/04/05.ogg at random, not the one before, when the menus come up
 *  (the game's start, back from a world); it plays on across their pages, and when it ends another follows. */
void front_main_music_start(void);
/** Each frame of the menus: the next one at random when the one playing has ended. */
void front_main_music_tick(void);
/** The menus are left for a world (or the game ends): their music fades out, the world plays its own. */
void front_main_music_leave(void);
/** The three pages' menus (GMnu_FESP_WORLDS, GMnu_FESP_CREATE, GMnu_FEMP_MENU). */
extern struct GuiMenu front_sp_worlds_menu, front_sp_create_menu, front_mp_menu;
/** Test steps (KFX_WORLD_MENU, world_menu.c): k<n> clicks the n-th button of the page, y<n> fills the Create World
 *  page (name "Test World <n>", seed n; 0: no seed). True when it took the step. */
TbBool front_main_test_step(char cmd, int arg);

#ifdef __cplusplus
}
#endif

#endif
