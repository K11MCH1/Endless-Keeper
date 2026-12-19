/******************************************************************************/
// Endless Keeper - the classic side panel's own layout
/******************************************************************************/
/** @file world_classic_panel.h
 *     The game's own side panel (WINDOW_STYLE=CLASSIC) laid out for the screen it is on (the user, 2026-12-16: "The
 *     expansion improvement of the creature list, room, spell, door & trap panels were not done in classic ui mode.
 *     Has to be done here too. Remember, this is influenced by the UI scaling setting." and "The Notifications Icon zone
 *     is placed too high and not at the bottom like it should be."): the panel art already reaches the screen's foot
 *     (draw_panel_art_to_bottom); its buttons now use that room. The event buttons hang from the screen's foot, the
 *     Creatures tab's and the Information tab's rows go on down it (their arrows and buttons under the last row), and
 *     the Rooms, Research and Workshop tabs show their second page's kinds after the first's as a single scrollable grid.
 */
/******************************************************************************/
#ifndef WORLD_CLASSIC_PANEL_H
#define WORLD_CLASSIC_PANEL_H

#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Whether the classic panel is up (the classic style, a game with the side panel's menu). */
TbBool world_classic_panel_on(void);
/** Moves the classic panel's buttons to their places for this screen and UI scale (each input frame, before the GUI's
 *  upkeep and its drawing; world_side_panel_place's classic counterpart). */
void world_classic_panel_place(void);
/** The pointer on the panel art under the panel's menu (the art runs to the screen's foot; the world view goes on under
 *  it): the GUI's, so a click there tags nothing behind it. */
TbBool world_classic_panel_mouse_over(void);
struct GuiButton;
void world_classic_scroll_click(struct GuiButton *gbtn);
void world_classic_scroll_maintain(struct GuiButton *gbtn);
/** Android swipes on the active grid, Keeper list or Creatures list. Positive rows move down the list. */
TbBool world_classic_panel_list_at(long x, long y);
void world_classic_panel_list_scroll(int rows);
/** The panel's units per pixel (x16), as the game made its menu; 16 when it is not up. */
int world_classic_panel_upp(void);

#ifdef __cplusplus
}
#endif
#endif
