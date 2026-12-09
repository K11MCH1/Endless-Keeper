/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_loading.h
 *     Endless Keeper (2026-12-09): the world's loading screen with a progress bar.
 * @par Purpose:
 *     From the click on Create World or Play until the world is shown, one screen: the red disc smaller at the top
 *     middle, a progress bar under it and what is being done under that (the user: "After clicking "Create World"
 *     just transition to a loading screen with the red disc right away. Place the red disc smaller in the middle top
 *     screen and render a Progress bar that shows the loading progress, with under that text that says what it is
 *     doing."). The world is made by single player's built-in server (builtin_server.c), a second process, which says
 *     how far it is through a small file; then this game joins it, loads the level itself and waits for the server's
 *     first keyframe. The menus, the leave from them, the screen's mode change, the game's own loading screen and the
 *     first game frames all draw this screen while it is on.
 *     OpenGL and Vulkan draw the bar and the words (true-colour pictures, as the Molten windows); the software
 *     renderer shows the whole loading picture as before.
 */
/******************************************************************************/
#ifndef DK_WORLD_LOADING_H
#define DK_WORLD_LOADING_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

/** What a step does, as its line under the bar says it (the built-in server sends the number). */
enum WorldLoadingWhat {
    WlW_Start = 0,   /* the built-in server's process starting */
    WlW_Game,        /* its engine and data files */
    WlW_Rules,       /* the creatures' and the level's configuration */
    WlW_World,       /* the map: a new world generated, or a save loaded */
    WlW_Open,        /* the server opening the world for its owner */
    WlW_Join,        /* this game joining it */
    WlW_Load,        /* this game loading the level */
    WlW_Receive,     /* the server's first keyframe on its way */
    WlW_Count
};

/** The screen comes up now (the click on Create World, `creating`, or Play): drawn from this frame on. */
void world_loading_start(TbBool creating);
/** It goes (the world didn't start: the menu again, with its error box; `why` for the log). */
void world_loading_stop(const char *why);
/** Whether it is up. */
TbBool world_loading_on(void);
/** A step of the built-in server's (its process): `at` and `next` its own share done (0..1) now and at its next step. */
void world_loading_server_step(float at, float next, int what);
/** A step of this game's (the join, the level's load, the keyframe's wait): the bar's own share (0..1). */
void world_loading_step(float at, float next, int what);
/** level_load_time_phase's hook: in the built-in server, its progress to its game; in a game whose loading screen is
 *  up, the bar's next step and a frame of it (the level loads without frames of its own). */
void world_loading_phase(int kind);
/** The whole screen this frame, inside an open frame (the menus, a game frame before the world is there). False: it
 *  isn't up, or there is no picture (the caller draws its own). */
TbBool world_loading_draw(void);
/** A frame of its own (begun, drawn and presented here), where nothing else draws: the leave from the menus, the
 *  screen's mode change, the game's loading screen, a long step. False: it isn't up. */
TbBool world_loading_frame(void);
/** The world's first frame: the screen goes. */
void world_loading_world_shown(void);
/** The menus' input while it is up: the built-in server's start goes on (its join), nothing can be clicked. */
void world_loading_frontend_tick(void);
/** A screen mode set (setup_screen_mode): true when a loading screen is what the screen shows (this one, or the game's
 *  loading picture at the start), so the mode set draws it again (world_loading_screen_keep) instead of its black
 *  frame. */
TbBool world_loading_screen_kept(void);
void world_loading_screen_keep(void);

#ifdef __cplusplus
}
#endif
#endif
