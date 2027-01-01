/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file front_scenery.h
 *     Endless Keeper: the main menu's live background (2026-12-07).
 * @par Purpose:
 *     The user: "The background of the main menu will play various random in-game sceneries (no battles) ... while the
 *     camera moves slowly one direction (no rotating)", and "Just like minecraft's main menu, it keeps the background
 *     playing its scenery and just loads the content of the menus". As the launcher does for its own window
 *     (launcher/engine_view.cpp), the game starts a second copy of itself, hidden, with "-attract <shared memory>" in
 *     scenery mode (world_attract.c, mode 1). That copy plays an endless world with no window, sound or saves and
 *     copies every frame it draws into the shared memory; the frontend lays the newest frame under its menus as a
 *     true-colour picture, the same on every page, so only the menu content changes.
 *     OpenGL and Vulkan only: the software renderer and Android (no second process) keep the frontend's own picture.
 *     The copy runs while the frontend is up, is stopped when a game starts, and leaves by itself if this game goes.
 */
/******************************************************************************/
#ifndef FRONT_SCENERY_H
#define FRONT_SCENERY_H

#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Draws the live background under this frame's menus (true when it did; false: draw the frontend's own picture).
 *  `veil` (0..1) darkens it (the pages behind the main menu: their words stay easy to read). Starts the hidden copy
 *  on the first call. */
TbBool front_scenery_draw(float veil);
/** Only the veil over the frontend's own picture (OpenGL/Vulkan; the pages when there is no live background). */
void front_scenery_veil(float veil);
/** Whether the live background is drawn (or about to be): the frontend's own picture can be left out. */
TbBool front_scenery_on(void);
/** Stops the hidden copy (a game starts, or the game ends). It starts again on the next front_scenery_draw. */
void front_scenery_stop(void);
/** At the game's start, behind its loading screen: the hidden copy starts at once, so it loads while the game does
 *  and the main menu has its background sooner (2026-12-08). */
void front_scenery_prestart(void);
/** The menus just came up (the game's start, or back from a world) and the copy's first scene isn't in view yet:
 *  the game's loading screen stays up instead of a black menu, until it is (FS_HOLD_MS at most). The user,
 *  2026-12-08: "keep the loading screen (the one with the red disc) active until the background game is loaded". */
TbBool front_scenery_holding(void);
/** The live background's work since the last call (the menu lag line, lag_watch.c): pictures taken in, the time that
 *  took (all, most) and front_scenery_draw's whole time. NULL: only starts counting again. */
struct FrontSceneryStats {
    long pictures, repeated, skipped;
    int64_t gap_max;
    int64_t take_ns, take_max, draw_ns;
};
void front_scenery_stats(struct FrontSceneryStats *out);

#ifdef __cplusplus
}
#endif

#endif
