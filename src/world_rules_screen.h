/******************************************************************************/
// Endless Keeper - Create World's Game Rules screen
/******************************************************************************/
/** @file world_rules_screen.h
 *     The Game Rules screen of the main menu's Create World (2026-12-10): tabs General, World, Creatures, and the
 *     Rooms, Spells, Doors & Traps page (tabs Rooms, Spells, Doors, Traps). It edits Create World's draft
 *     (world_game_rules_draft, world_game_rules.c).
 */
/******************************************************************************/
#ifndef WORLD_RULES_SCREEN_H
#define WORLD_RULES_SCREEN_H

#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Opens it over Create World (its page hides meanwhile). */
void world_rules_screen_open(void);
struct UiCanvas;
struct UmStyle;
void world_customize_open(TbBool types);
const char *world_type_label(void);
int world_difficulty_score(void);
void world_difficulty_bar(struct UiCanvas *canvas, const struct UmStyle *style, float x, float y, float w, float h);
void world_difficulty_hover(float x, float y, float w, float h);
void world_rules_screen_close(void);
TbBool world_rules_screen_is_open(void);
/** Touch (Android, 2026-12-10): a swipe at the point (screen pixels) scrolls the list (not on a slider or the bar). */
TbBool world_rules_screen_swipe_at(long x, long y);
/** Touch: a slider or the scroll bar at the point: a finger there takes it at once and drags it. */
TbBool world_rules_screen_drag_at(long x, long y);
/** Each frame in the frontend (after the main menu's pages): drawn while it is open. */
void world_rules_screen_draw(void);
/** The frontend's input while it is open (true: it took it). */
TbBool world_rules_screen_input(void);
/** Test hook KFX_RULES_SCREEN (docs/test-settings.md): its steps, from the main menu's drawing. */
void world_rules_screen_test_tick(void);

#ifdef __cplusplus
}
#endif
#endif
