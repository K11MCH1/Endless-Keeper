/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_game_menu.h
 *     Endless Keeper: the Game Menu (the pause menu, 2026-12-08) and the Options pages it shares with the main menu.
 */
/******************************************************************************/
#ifndef WORLD_GAME_MENU_H
#define WORLD_GAME_MENU_H

#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Both looks have the Game Menu and these Options (WINDOW_STYLE=CLASSIC draws them in the game's own look, 2026-12-16). */
TbBool world_game_menu_modern(void);

/* In a game: Escape, the side panel's Options button (anything that turned on the old pause menu, GMnu_OPTIONS) */
/** Display game-generated server notices and private command replies only. */
const char *world_game_menu_notice_text(const char *line, char *out, size_t n);
/** Translate a private Assist suggestion, retaining the exact chat command. */
const char *world_game_menu_assist_suggestion(const char *line, char *out, size_t n);
TbBool world_game_menu_assist_notice(const char *text);
TbBool world_game_menu_open(void);
/** Touch (Android, 2026-12-10): a swipe at the point (screen pixels) scrolls the page's list (not on a slider or the
 *  scroll bar, which the finger drags). */
TbBool world_game_menu_swipe_at(long x, long y);
/** Touch: a slider or the scroll bar at the point: a finger there takes it at once and drags it. */
TbBool world_game_menu_drag_at(long x, long y);
void world_game_menu_show(void);
void world_game_menu_close(void);
/** The screen's modes asked now (behind the start's loading screen): the Options' list without a wait later. */
void world_game_menu_prewarm(void);
/** Drawn over everything but the pointer (GameUI). */
void world_game_menu_draw(void);
/** Its input, first in get_inputs: true while it is open (it takes the mouse and the keys). */
TbBool world_game_menu_inputs(void);
TbBool dm_result_inputs(void);
TbBool dm_result_visible(void);
TbBool dm_report_open(void);
TbBool dm_report_bar_at(long x, long y);
TbBool dm_hold_frame(void);
void dm_result_prepare(void);
void dm_result_draw(void);

/* The main menu's Options (FeSt_FEOPTIONS in the modern look) */
TbBool world_game_menu_front_open(void);
void world_game_menu_front_show(void);
void world_game_menu_front_close(void);
void world_game_menu_front_draw(void);
TbBool world_game_menu_front_input(void);
/** The main menu's scenery is not veiled: a Video page shows what its settings change. */
TbBool world_game_menu_clear_view(void);

/** The main menu's scenery copy (world_attract): the graphics settings the Options changed, re-read from the files. */
void world_game_menu_attract_tick(void);

/** Test hook KFX_GAME_MENU (docs/test-settings.md): one step at a time, in a game and in the main menu. */
void world_game_menu_test_tick(void);
/** Rule tests (world_ruletest.c): why the Computer Assist row is greyed (NULL: it can be clicked), and kind k's
 *  tooltip (0..3) as the row shows it: its name and what it does. */
const char *world_game_menu_assist_off(void);
TbBool world_game_menu_assist_tip(int k, char *head, char *body, size_t n);

#ifdef __cplusplus
}
#endif
#endif
