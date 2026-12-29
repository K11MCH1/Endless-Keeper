/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_keeper_panel.h
 *     Endless worlds: the Keeper panel (Profile, Upgrades, Social), opened by clicking the Soul Container.
 * @par Purpose:
 *     The user's mockup, 2026-11-19: three tabs (Profile, Upgrades, Social). Profile: the keeper's name, a portrait,
 *     its level with the XP bar, its statistics (Time Played, Keepers Defeated, Hearts Lost, Heroes Killed, Creatures
 *     Killed, Longest Distance Dug), Migrate Dungeon and its rank among the keepers of the world (Reset Dungeon was taken
 *     out on 2026-12-09).
 *     Upgrades opens the Pentagram's screen, Social the Social screen (2026-12-01); from the Social screen the panel
 *     shows another player's Profile, with only Exit.
 */
/******************************************************************************/
#ifndef DK_WORLD_KEEPER_PANEL_H
#define DK_WORLD_KEEPER_PANEL_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

enum KpWhat { KpW_Migrate = 1, KpW_Cancel = 2, KpW_OldReset = 3 /* Reset Dungeon, taken out: ignored */, KpW_Portrait = 4 };

struct Thing;
struct UiCanvas;
struct GuiButton;
/** The round help sign and its hover card, shared by Profile and Query. */
enum { WorldHelpLines = 6, WorldHelpLength = 384 };
struct WorldHelpCard {
    const char *title;
    char lines[WorldHelpLines][WorldHelpLength];
};
void world_window_help_tip(const struct WorldHelpCard *card, float u, float cx, float top, float bottom);
void world_window_classic_help(struct GuiButton *gbtn, int upp, TbBool hot, const struct WorldHelpCard *card);
extern struct GuiMenu world_keeper_panel_menu;

/** A gear slot as the Profile's (the Champion's) has it - a diamond: gold rim, dark well - centred on (cx, cy), r its half
 *  width; lit: its rim bright in a soft glow (pointed at); shut: dim (not open yet). The creature window's Attunement
 *  page has its gem slots so (2026-12-15). */
void world_window_gem_diamond(struct UiCanvas *c, float cx, float cy, float r, TbBool flat, TbBool lit, TbBool shut);

/** Is the panel on the screen now? */
TbBool world_keeper_panel_open(void);
void world_keeper_panel_show(void);
void world_keeper_panel_close(void);
/** Another player's Profile over the Social screen (2026-12-01, the user: "the same screen ... but for the Player in
 *  question, but without the tabs and other buttons, besides Exit"). */
void world_keeper_panel_show_player(PlayerNumber plyr_idx);
/** Is the mouse over the panel's window (pixels)? */
TbBool world_keeper_panel_over(int x, int y);
/** Touch (Android): the Champion list's rows at the point (a swipe moves it, as the wheel) / its scroll bar (a finger drags it). */
void world_keeper_panel_wheel(void);
TbBool world_keeper_panel_swipe_at(long x, long y);
TbBool world_keeper_panel_bar_at(long x, long y);
/** A creature kind's portrait as a true-colour picture (made once; NULL: none). */
const unsigned char *world_keeper_panel_face(ThingModel model, int *w, int *h);
/** The panel over everything else on the screen but the Hand (the user, 2026-11-19: "The panel needs to be drawn
 *  above everything"): the menus' own drawing leaves it out, the frame's drawing ends with it. */
void world_keeper_panel_draw_last(void);
/** First among the dungeon view's inputs: placing the Soul Container (world_migrate.c), and a click on this keeper's
 *  own Soul Container (the CLICKABLE object under the Hand) opens the panel. True when it took the click. */
TbBool world_keeper_panel_inputs(void);
/** Game state (the simulating machine): the panel's packet (PckA_WorldKeeperPanel). */
void world_keeper_panel_packet(PlayerNumber plyr_idx, unsigned long par1, unsigned long par2);
/** Every turn, on the machine that shows the game (test hook KFX_WORLD_PANELTEST). */
void world_keeper_panel_turn(void);

/** ESC was pressed: the Keeper panel (its portrait choice first) or the Library's window closes. True: it closed one
 *  (ESC is taken: no pause menu). */
TbBool world_windows_escape(void);
/** The local player's empty Hand is on the Soul Container's picture or the Library's floating book: the Hand opens over
 *  them as over a creature (a local look only: game state does not change). */
TbBool world_hand_hover_local(void);
/** Draws that open Hand (before the game's own Hand, which draws nothing then). */
void world_hand_draw_hover(void);

#ifdef __cplusplus
}
#endif
#endif
