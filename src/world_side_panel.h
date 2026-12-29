/******************************************************************************/
// Endless Keeper - the side panel in the Molten look
/******************************************************************************/
/** @file world_side_panel.h
 *     The game's side panel (the minimap, the gold, the five tabs and their icons) in the launcher's Molten look on
 *     endless worlds with WINDOW_STYLE=MODERN (the user, 2026-11-26: "its time to modernize these. Same Molten
 *     design."). The game's own buttons stay - their clicks, tooltips and upkeep - moved to the new layout; what they
 *     drew is painted in true colour under the game's UI (the minimap, tooltips and the Hand stay over it).
 */
/******************************************************************************/
#ifndef WORLD_SIDE_PANEL_H
#define WORLD_SIDE_PANEL_H

#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

struct GuiButton;

/* Minimum height in menu units. The modern panel needs 507 panel units for its compact Information
   tab and the full event column beside it (13 steps of 36, the 30-unit slide tab and 9 for margins). */
#define WORLD_SIDE_PANEL_MIN_HEIGHT 338

/** Whether the modern side panel is in use (endless world, modern style, the game's panel up). */
TbBool world_side_panel_on(void);
/** Moves the game's panel buttons to the modern layout (before the GUI's input and its drawing, each frame). */
void world_side_panel_place(void);
/** Paints and shows the panel under the game's UI (instead of the panel art and the gold). */
void world_side_panel_draw(void);
/** A round event button with its sign on a Molten canvas, as the notifications are painted (spr: the sign's sprite). */
struct UiCanvas;
void world_side_panel_event_sign(struct UiCanvas *c, float u, TbBool flat, long spr, float cx, float cy, float rad,
    TbBool hot);
/** The compass letters round the minimap, over it (where the game drew its compass). */
void world_side_panel_draw_over(void);
/** True when the modern panel paints this button itself (the game's drawing of it is left out). */
TbBool world_side_panel_paints(const struct GuiButton *gbtn);
/** Whether a creature's page (GMnu_CREATURE_QUERY1-4) is painted by the side panel (its own background left out). */
struct GuiMenu;
TbBool world_side_panel_paints_page(const struct GuiMenu *gmnu);

struct TbSprite;
/** Whether the view's own pieces (the day's dial, the World Boss strip) are in the modern look (endless, modern). */
TbBool world_side_hud_modern(void);
/** The scale of the view's modern pieces (pixels a design unit): the day's dial, the World Boss strip and health bar. */
float world_side_hud_unit(void);
/** The modern side panel slides away (2026-11-26): its tab under the event buttons (the mouse over it; its click), TAB
 *  (true: done, the classic toggle left alone), and the game's minimap left out while the panel is away. */
/** The message box at the foot of the view in the Molten look (2026-11-27): its drawing (true: done) and its words'
 *  button's maintain (the wheel, the scroll bar). */
struct GuiMenu;
TbBool world_ui_textbox_draw(struct GuiMenu *gmnu);
void world_ui_textbox_maintain(struct GuiButton *gbtn);
/** The Rooms, Research or Workshop tab (its first page's menu, GMnu_ROOM...): in the modern look its menu gets the
 *  second page's kinds too, after its own (update_*_tab_to_config, when the kinds are set; 2026-12-08) */
void world_side_tabs_merge(int page1_menu);
/** The modern side panel's lists' foot on the screen (pixels): the mouse wheel scrolls the Creatures tab above it */
int world_side_panel_foot(void);
/** The pointer on the modern panel's glass, shown, in the dungeon's view: the mouse is the panel's there (no click
 *  through it, the wheel doesn't zoom; 2026-12-08). */
TbBool world_side_panel_mouse_over(void);
/** Right edge of the visible glass in dungeon screen pixels, or zero when hidden. */
int world_side_panel_visible_right(void);
/** The same for a point (screen pixels): touch (Android) asks before the pointer is there (2026-12-10, the user: a
 *  finger on the panel panned the camera, dug and picked creatures behind it). */
TbBool world_side_panel_over(long x, long y);
/** Touch: the Creatures tab's rows (not its bar) under the point while the list scrolls: a swipe there scrolls it. */
TbBool world_side_panel_list_at(long x, long y);
/** The buffs row beside the minimap (the season, the Champion's half damage) has the mouse: the world's tooltip waits. */
TbBool world_side_buffs_mouse_over(void);
/** The buffs row's right edge on the screen (pixels), 0 while it isn't shown: the top messages start past it. */
long world_side_buffs_right(void);
/** Top edge of the buff icons in screen pixels, or the minimap's top when the row is empty. */
int world_side_buffs_top(void);
void world_side_buffs_draw(void);
/** Moves the Creatures list by rows (more: further down the list). */
void world_side_panel_list_scroll(int rows);
/** Touch: the text box (its words longer than its room) under the point: a swipe there sends it the wheel. */
TbBool world_side_panel_textbox_at(long x, long y);
/** Touch: the Creatures list's or the text box's scroll bar under the point: a finger there drags it. */
TbBool world_side_panel_bar_at(long x, long y);
/** The Creatures tab's scroll bar's mouse (each input turn): true while the mouse is the bar's. */
TbBool world_side_panel_bar_inputs(void);
/** Where the message, combat and special boxes start (pixels): beside the event buttons, at every UI scale and screen
 *  shape; -1: no modern side panel. */
int world_side_panel_box_x(void);
/** The modern look's combat box (GMnu_BATTLE): painted whole, its buttons kept (2026-12-08). False: not this. */
TbBool world_ui_battlebox_draw(struct GuiMenu *gmnu);
TbBool world_side_tab_over(void);
void world_side_tab_click(void);
TbBool world_side_hud_toggle(void);
TbBool world_side_minimap_away(void);
/** The minimap and its controls share a compact scale during possession. */
int world_side_minimap_scale(int menu_scale);
/** The day's dial at the top right in a gold ring, the year's days round it, "Day N" (or "Night N") under it: `disc`
 *  is the dial's picture as the game turns it. Gives the y under it (for the World Boss strip). */
int world_side_dial_draw(const struct TbSprite *disc, int frame);
struct GuiMenu;
/** A menu with the game's ornate frame (Options, Quit, Graphics, Sound, the assistant, Load, Save) in the modern look:
 *  true when drawn here (gui_pretty_background draws nothing more). */
TbBool world_ui_menu_draw(struct GuiMenu *gmnu);
/** True when such a menu's button is painted with it (the game's drawing of it is left out). */
TbBool world_ui_menu_paints(const struct GuiButton *gbtn);
/** The main menu in the modern look: a button (frontend_draw_button) gathered to be painted with the others (true:
 *  the game draws nothing more), the version lines the same, and all of them painted after the menu's drawing. */
TbBool world_ui_front_button(const struct GuiButton *gbtn, const char *text);
TbBool world_ui_front_version(int x, int y, int h, const char *line);
void world_ui_front_flush(void);
/** An edited icon (a PNG at its place in fxdata/ui_icons/ or new ui/Modern UI icons/) for an icon the modern look draws:
 *  `kind` 0 a panel icon, 1 a framed button's, 2 an activity's, 3 an event sign, 4/5 a menu icon, 10 a tab (spr its
 *  number). NULL: none (the caller cuts the game's sprite); else malloc'd straight RGBA, the caller keeps it. */
unsigned char *world_ui_icon_override(int kind, long spr, int *w, int *h);
/** A game menu button's icon (its panel sprite `spr`) as the modern menus draw it: the edited picture (Menus <menu>/ in
 *  new ui/Modern UI icons/, else in fxdata/ui_icons/), else the sprite without its pedestal; cropped straight RGBA, kept
 *  (not freed by the caller). NULL: none. */
const unsigned char *world_ui_menu_icon(long spr, int *w, int *h);
/** The "Paused" box in the modern look (frontmenu_ingame_evnt.c): a button at the game's place for it. True: drawn. */
TbBool world_ui_paused(const char *text, int x, int y, int w, int h, TbBool hot);
/** The pointer's tooltip in the modern look (gui_tooltips.c): true when shown here (the game draws nothing more). */
TbBool world_ui_tooltip(const char *text, long pos_x, long pos_y);
/** The sliding World Boss panel. box[4] is the width of the crowned handle. */
void world_side_boss_strip(int y, const char *const *names, const char status[][32], int rows, int enabled, float open, int *box);
void world_side_friend_hearts_strip(const char *const *labels, int rows, const TbBool *enabled, float open, int *box);
/** Full PNG, including transparent margins for aligned layers. Caller frees the pixels. */
unsigned char *world_png_canvas_read(const char *path, int *w, int *h);
/** A PNG file as straight RGBA, cropped to what is drawn (malloc'd: the caller frees it). NULL: none. */
unsigned char *world_png_rgba_read(const char *path, int *w, int *h);

#ifdef __cplusplus
}
#endif
#endif
