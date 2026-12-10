/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_curtain.h
 *     Endless world: the loading screen as a curtain over a running game (2026-11-14).
 * @par Purpose:
 *     When this machine's keeper is taken to another place of the world (a World Boss's arena in the world apart,
 *     and home again), the game's own loading picture covers the screen for the time the journey takes: nothing of
 *     the world or the panel is drawn under it, and nothing can be clicked. The game itself runs on behind it, on
 *     this machine and on a server alike: it is a picture on one machine's screen, not a state of the game.
 */
/******************************************************************************/
#ifndef DK_WORLD_CURTAIN_H
#define DK_WORLD_CURTAIN_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The curtain goes up now and stays up for at least `min_turns` game turns, and for as long after that as it is
 *  held (world_curtain_hold). Raising one that is up only lengthens it. */
void world_curtain_raise(long min_turns);
/** While this is called with true every turn, the curtain stays up past its least time (what it hides isn't there
 *  yet); with false, or not called, it comes down when that time is over. */
void world_curtain_hold(TbBool hold);
/** Is the curtain drawn this frame? It always comes down by itself after WORLD_CURTAIN_MAX_TURNS, or after
 *  WORLD_CURTAIN_MAX_MS by the clock (a paused game's turns stand still), whatever holds it: nothing may leave a
 *  player behind it. */
TbBool world_curtain_up(void);
/** Draws it: the whole frame (instead of the view and the panel). Inside an open frame. */
void world_curtain_draw(void);
/** The loading picture alone, drawn as the curtain is, without the curtain's state or the pointer: the menus' own
 *  loading screen while their live background comes (front_scenery_holding). Inside an open frame. False when there
 *  is no picture. */
TbBool world_curtain_draw_picture(void);
/** Whether that picture is there to draw (loaded now if it isn't yet). */
TbBool world_curtain_picture_ready(void);
/** Down at once, and forgotten (a world ends, a save is loaded). */
void world_curtain_reset(void);
/** The game's loading screen (display_loading_screen) with the user's upscaled picture (fxdata/loading-hd.png, true
 *  colour) over the game's (`raw`, w x h, its palette `pal`), faded in from black: presents its own frames. False
 *  (nothing drawn): the software renderer, or no such file - the game draws its own. */
TbBool world_loading_screen_hd(const unsigned char *raw, unsigned char *pal, int w, int h);
/** The loading picture at a place of the screen (x, y, dw x dh), black round it: the world's loading screen's disc
 *  (world_loading.c). Inside an open frame. False: no picture. */
TbBool world_curtain_draw_at(int x, int y, int dw, int dh);
/** The picture's size (the upscaled one's where it is drawn): its shape. Unchanged when there is none. */
void world_curtain_picture_size(int *w, int *h);
/** Whether the game's loading screen (world_loading_screen_hd) is what the screen shows now: a screen mode set keeps
 *  it (world_curtain_picture_frame) instead of a black frame (2026-12-09, the user: "the first loading screen after
 *  clicking Play on the Launcher still flickers"). OpenGL and Vulkan. world_curtain_picture_gone: something else is
 *  drawn now (the menu, the game). */
TbBool world_curtain_picture_shown(void);
void world_curtain_picture_gone(void);
/** A frame of its own with the whole loading picture, when world_curtain_picture_shown. */
TbBool world_curtain_picture_frame(void);
/** A world left for the menus (2026-12-10): the loading picture shown now and kept (the screen mode set and the menus'
 *  first frames draw it, not black) until the menus' loading screen takes over. False: not shown (no GPU renderer,
 *  no picture). */
TbBool world_curtain_picture_show(void);

#define WORLD_CURTAIN_MAX_TURNS (20 * 20)
#define WORLD_CURTAIN_MAX_MS 30000

#ifdef __cplusplus
}
#endif
#endif
