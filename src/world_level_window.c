/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_level_window.c
 *     Endless worlds: the Library's spellbook and the Library Upgrades window (once Rooms & Spells To Level); the Workshop's trap box and the
 *     Workshop Upgrades window (once Workshop Doors & Traps Leveling); each with an upgrading switch (2026-12-05).
 * @par Purpose:
 *     The user, 2026-11-22: "When hovering over the Library with the hand an animated icon of a spellbook will appear
 *     in the middle of the Library. [...] The spellbook flies up from the ground to above the Library in the middle,
 *     during this upwards move from the ground it does a transition effect from transparent to fully visible. In the
 *     middle it just floats and plays its animation until the hand moves away from the library or clicks on it."
 *     "Clicking on the Spellbook opens up a ui window. On the top middle a title: 'Rooms & Spells To Level'. On the left
 *     side in columns all the available rooms their icons. If rooms are not available, it should show the slot with the
 *     question mark. On the Right side, same layout for the Spells. Clicking on an Icon here distributes all the XP to
 *     the relevant room. The icon will also flash just like it does on the main game panel. The current level should be
 *     stated under the icons. When hovering over an icon, a tooltip window should show up explaining what each level
 *     unlocks."
 *
 *     The book is the game's own spellbook (the keeper sprite of the books in the Library, 16 frames), drawn over the
 *     view on the Hand's layer at the Library's middle, at the view's own size. It shows only with an empty Hand and no
 *     window open. A click on it (its picture, not the room: a click on a researcher still picks it up) opens the
 *     window. What the window shows is game state (world_progress.c: the levels, the bars, the choice): a joined player
 *     sees it as the server has it; the choice goes as a packet (PckA_WorldLevelFocus).
 *
 *     The Workshop (the user, 2026-12-01: "We'll use the 'Trap Box' to do the same floating icon that we did with the
 *     Library, floating above the Workshop room. Clicking on that Icon opens up the 'Workshop Doors & Traps Leveling'
 *     panel. [...] Traps on the Left and Doors on the right. Same layout as the Library one."): the same window in its
 *     second mode (lw_mode), the game's trap crate floating over the Workshop; a click on a trap or door chooses what the
 *     Workshop's work levels (world_workshop_focus), sent as the same packet.
 *
 * Test hook: KFX_WORLD_LEVELTEST=turn: at that turn a 3x3 Library is placed beside the Heart and the book shows over it
 *     (as if hovered) for 60 turns; then the window opens; 40 turns on the Library's tooltip shows, 80 on the Training
 *     Room is chosen, 120 on the window closes: screenshots at those turns. KFX_WORLD_WORKSHOPTEST=turn: the same with a
 *     3x3 Workshop, the trap box over it, the window, the Lightning Trap's tooltip (+100), the Iron Door chosen (+140),
 *     time of the Workshop at 1x to the top (+150), the window closed (+200). KFX_WORLD_ROOMICONS=turn (2026-12-16): a
 *     3x3 Library east of the Heart, a Workshop west, a Treasury south; from that turn each one's floating icon shows
 *     (as if hovered) for 100 turns in turn - the book, the trap box, the Keepsakes gem - then none: screenshots to
 *     compare their sizes and heights.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "kfx/renderer/RendererManager.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_level_window.h"
#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_guibtns.h"
#include "bflib_mouse.h"
#include "bflib_sprite.h"
#include "bflib_sprfnt.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "kjm_input.h"
#include "config_magic.h"
#include "config_strings.h"
#include "config_terrain.h"
#include "custom_sprites.h"
#include "dungeon_data.h"
#include "engine_render.h"
#include "frontend.h"
#include "game_legacy.h"
#include "gui_draw.h"
#include "gui_frontbtns.h"
#include "gui_frontmenu.h"
#include "keeperfx.hpp"
#include "local_camera.h"
#include "map_data.h"
#include "net_state.h"
#include "observer.h"
#include "packets.h"
#include "player_data.h"
#include "power_hand.h"
#include "room_data.h"
#include "sprites.h"
#include "vidfade.h"
#include "ui_molten.h"
#include "ui_safe_area.h"
#include "front_simple.h"
#include "world_creature_window.h"
#include "world_keeper_panel.h"
#include "world_progress.h"
#include "world_deathmatch.h"
#include "room_library.h"
#include "world_side_panel.h"
#include "world_stream.h"
#include "world_attract.h"
#include "thing_creature.h"
#include "thing_list.h"
#include "creature_jobs.h"
#include "thing_navigate.h"
#include "config_creature.h"
#include "config_keeperfx.h"
#include "engine_lenses.h"
#include "config_trapdoor.h"
#include "creature_graphics.h"
#include "thing_traps.h"
#include "player_instances.h"
#include "config_magic.h"
#include "world_keepsake.h"
#include "world_inventory.h"
#include "world_touch.h"
#include "world_game_rules.h"
#include "world_torture.h"
#include "room_entrance.h"
#include "config.h"
#include "ui_front.h"
#include "world_hellhound.h"
#include "post_inc.h"

/* The window in design units (2026-11-25, the user: "Please do the same to the Library panel": the Keeper panel's
   Molten look, ui_molten.c). Rooms on the left, spells on the right, four cells a row: an icon in a well, its level
   and its bar under it; the one the Library levels now is lit and flashes. (The foot that said so in words, with its
   bar, was left out: the user, "this part can be left out. Its redundant".) lw_place sets the scale. */
/* (2026-12-05, the user: the icons "as small as the icons on the left-side main panel": a cell's well is the side
   panel's cell on the screen (lw_geometry), and the window is as large as its cells need; the title is "Library
   Upgrades" / "Workshop Upgrades", with the upgrading switch under it) */
#define LW_E 28.0f
#define LW_W lw_w
#define LW_H lw_h
#define LW_TOP 70.0f                 /* the rule under the title */
#define LW_SWITCH_Y (LW_TOP + 16.0f) /* the upgrading switch's row */
#define LW_SWITCH_H 30.0f
#define LW_HEAD_Y (LW_TOP + 62.0f)   /* the columns' headings */
#define LW_ICON lw_cell              /* a cell's well */
#define LW_GAP_X 18.0f
#define LW_ROW (lw_cell + 52.0f)     /* a cell's height and the room under it */
#define LW_COLS 4
#define LW_COL_W (LW_COLS * LW_ICON + (LW_COLS - 1) * LW_GAP_X)
#define LW_ROOMS_X LW_E
#define LW_SPELLS_X (LW_W - LW_E - LW_COL_W)
#define LW_GRID_Y (LW_HEAD_Y + 34.0f)
#define LW_ROOMS 10
#define LW_SPELLS 7
#define LW_SPELL_BASE 100            /* a cell's lval: rooms 0-9, spells 100-106 */
#define LW_BUTTONS (2 + LW_ROOMS + LW_SPELLS)
#define LW_SWITCH LW_BUTTONS         /* the upgrading switch's button (2026-12-05) */
#define LW_ALL (LW_BUTTONS + 1)

/* the book */
#define LB_ANIM 777                  /* the Library's spellbooks' keeper sprite (objects.cfg SPELLBOOK_*) */
#define LB_FRAMES 16
#define LB_RISE_MS 900                /* the rise from the floor (2026-11-26: 450 was over before it was seen) */
#define LB_START_SIZE 30             /* its size on the floor, in hundredths of its size on top: a book as it lies */
#define LB_LIFT 640                  /* map units over the floor it floats at */
#define LB_BOX_ANIM 114              /* the Workshop's trap box: the game's trap crates (objects.cfg WRKBOX_*) */

#define LB_GRAVE 3 /* Treasury mode 2 has its own Inventory window. */
static int lw_mode = 0;              /* 0 the Library's window, 1 the Workshop's (2026-12-01) */
static int lb_mode = 0;              /* the room the floating icon is over: 0 a Library (the book), 1 a Workshop (the box) */
static float lw_u = 1.0f;            /* pixels per design unit */
static float lw_cell = 76.0f, lw_w = 808.0f, lw_h = 514.0f; /* the cells' wells and the window, in design units */
static int lw_px, lw_py, lw_pw, lw_ph, lw_margin;
static struct UmHost lw_host, lw_tip_host;
static struct GuiButton *lw_btn[LW_ALL];
static int lw_hover = -1;            /* the cell the mouse is on (its lval), -1 none */
static int lw_test_hover = -1;       /* the test hook's */
/* icons as true-colour pictures, made once a sprite */
/* the book: the Library it shows over, since when, and where it was drawn last (for the click) */
static int lb_room = 0;
static TbClockMSec lb_since;
static TbBool lb_shown;
static int lb_x1, lb_y1, lb_x2, lb_y2;
static TbBool lb_pressed;
static long lw_test_at = -2;
static long ww_test_at = -2;
static int lw_test_room = 0;
static int ri_logged = -1;          /* KFX_WORLD_ROOMICONS: -1 off, else which icons' places were logged (bits) */
static int lw_test_room_kept = 0;

/******************************************************************************/
TbBool world_level_window_open(void)
{
    return world_uses_endless_rules() && !netstate_dedicated() && menu_is_active(GMnu_LEVEL_WINDOW);
}

/** A button's lval (the ground and Close: -1). */
static int lw_lval_of(int n)
{
    if ((n >= 2) && (n < 2 + LW_ROOMS))
        return n - 2;
    if ((n >= 2 + LW_ROOMS) && (n < LW_BUTTONS))
        return LW_SPELL_BASE + (n - 2 - LW_ROOMS);
    return -1;
}

/** Where button n is, in design units: x, y, w, h. */
static void lw_rect(int n, float *r)
{
    r[0] = r[1] = r[2] = r[3] = 0.0f;
    if (n == 0)
    {
        r[2] = LW_W;
        r[3] = LW_H;
        return;
    }
    if (n == 1)
    {
        r[0] = LW_W - LW_E - 110.0f;
        r[1] = 18.0f;
        r[2] = 110.0f;
        r[3] = 38.0f;
        return;
    }
    if (lw_mode == LB_GRAVE)
    {
        memset(r,0,sizeof(float)*4); /* read-only, no leveling buttons */
        return;
    }
    if (n == LW_SWITCH)
    {
        r[0] = LW_E;
        r[1] = LW_SWITCH_Y;
        r[2] = 250.0f;
        r[3] = LW_SWITCH_H;
        return;
    }
    const int lval = lw_lval_of(n);
    if (lval < 0)
        return;
    const int k = (lval >= LW_SPELL_BASE) ? lval - LW_SPELL_BASE : lval;
    const float x0 = (lval >= LW_SPELL_BASE) ? LW_SPELLS_X : LW_ROOMS_X;
    r[0] = x0 + (LW_ICON + LW_GAP_X) * (float)(k % LW_COLS);
    r[1] = LW_GRID_Y + LW_ROW * (float)(k / LW_COLS);
    r[2] = LW_ICON;
    r[3] = LW_ICON + 30.0f; /* (the icon and its level) */
}

/** The window's scale and place: in the middle of the safe area, as large as fits, on a computer no larger than the
 *  screen's height / 720 a unit (as the Keeper panel). */
/** The cells and the window in design units at scale u: a well as large on the screen as the side panel's cell
 *  (40 of its units, its icon filling 74% as here), within 34..76 units. */
static void lw_geometry(float u)
{
    if (lw_mode == LB_GRAVE)
    {
        lw_w = 808;
        lw_h = 500;
        return;
    }
    const float cell_px = 40.0f * world_side_hud_unit();
    lw_cell = max(34.0f, min(76.0f, floorf(cell_px / max(u, 0.1f) + 0.5f)));
    const float title = 2.0f * LW_E + 130.0f + 330.0f; /* (the longer title at its size, and Close) */
    lw_w = max(title, max(620.0f, 2.0f * LW_E + 2.0f * LW_COL_W + 56.0f));
    lw_h = LW_GRID_Y + 2.0f * LW_ROW + lw_cell + 36.0f + LW_E;
}

static void lw_place(struct GuiMenu *gmnu)
{
    const int sx0 = ui_safe_left, sy0 = ui_safe_top;
    const int sw = max(64, ui_safe_right_edge() - ui_safe_left), sh = max(64, ui_safe_bottom_edge() - ui_safe_top);
    float u = 1e9f;
#ifndef __ANDROID__
    u = (float)MyScreenHeight / 720.0f * (float)ui_scale_percent / 100.0f; /* (UI_SCALE) */
#endif
    for (int pass = 0; pass < 2; pass++)
    {
        lw_geometry(min(u, 8.0f));
        u = min(u, min((float)sw * 0.92f / LW_W, (float)sh * 0.92f / LW_H));
    }
    lw_u = lw_mode == LB_GRAVE ? min(max(0.72f,u),min(sw/LW_W,sh/LW_H)) : max(0.72f,u);
    lw_geometry(lw_u);
    lw_pw = (int)(LW_W * lw_u + 0.5f);
    lw_ph = (int)(LW_H * lw_u + 0.5f);
    const struct UmStyle st = {lw_u, um_host_flat()};
    lw_margin = (int)um_window_margin(&st);
    lw_px = max(0, sx0 + (sw - lw_pw) / 2);
    lw_py = max(0, sy0 + (sh - lw_ph) / 2);
    gmnu->pos_x = lw_px;
    gmnu->pos_y = lw_py;
    gmnu->width = lw_pw;
    gmnu->height = lw_ph;
    int n = 0;
    memset(lw_btn, 0, sizeof(lw_btn));
    for (int i = 0; (i < ACTIVE_BUTTONS_COUNT) && (gmnu->buttons != NULL) && (n < LW_ALL); i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->gmenu_idx != gmnu->number))
            continue;
        if (gmnu->buttons[n].gbtype == -1)
            break;
        float r[4];
        lw_rect(n, r);
        lw_btn[n] = gbtn;
        n++;
        gbtn->scr_pos_x = lw_px + (int)(r[0] * lw_u + 0.5f);
        gbtn->scr_pos_y = lw_py + (int)(r[1] * lw_u + 0.5f);
        gbtn->pos_x = gbtn->scr_pos_x;
        gbtn->pos_y = gbtn->scr_pos_y;
        gbtn->width = (int)(r[2] * lw_u + 0.5f);
        gbtn->height = (int)(r[3] * lw_u + 0.5f);
    }
}

static void lwc_place(struct GuiMenu *gmnu);

static int lwc_upp = 16;
static void lwc_bar(int x, int y, int w, int h, long have, long need);
static void lwc_box(int x, int y, int w, int h, TbPixel ground, TbPixel rule);
static TbBool lw_hot(int n);
static long lw_icon_sprite(const struct WorldLevelEntry *e);
#include "world_dm_library.inc"

static void lw_open(int mode);

void world_level_window_show(void)
{
    lw_open(0);
}

void world_workshop_window_show(void)
{
    lw_open(1);
}

static void lw_open(int mode)
{
    if (!world_uses_endless_rules() || netstate_dedicated())
        return;
    lw_mode = mode;
    dml_upgrades = mode == 1;
    dml_page = mode == 0 && dml_active() ? dml_current_page(get_my_dungeon()) : 0;
    if (menu_is_active(GMnu_CREATURE_WINDOW))
        turn_off_menu(GMnu_CREATURE_WINDOW); /* one window in the middle of the view at a time */
    if (world_keeper_panel_open())
        world_keeper_panel_close();
    lb_shown = false;
    if (!menu_is_active(GMnu_LEVEL_WINDOW))
    {
        turn_on_menu(GMnu_LEVEL_WINDOW);
        const MenuNumber num = menu_id_to_number(GMnu_LEVEL_WINDOW);
        if (num >= 0)
        {
            if (dml_active() || (window_style == WinStyle_Classic && lw_mode != LB_GRAVE))
                lwc_place(get_active_menu(num));
            else
                lw_place(get_active_menu(num));
        }
    }
    SYNCLOG("World: the %s window opens", lw_mode == LB_GRAVE ? "Graveyard" : lw_mode ? "Workshop Upgrades" : "Library Upgrades");
}

void world_level_window_close(void)
{
    if (menu_is_active(GMnu_LEVEL_WINDOW))
        turn_off_menu(GMnu_LEVEL_WINDOW);
    lw_hover = -1;
}

/******************************************************************************/
/* The window */

/** The cell's entry this frame (false: none there). */
static TbBool lw_entry_of(int lval, struct WorldLevelEntry *out)
{
    static struct WorldLevelEntry rooms[LW_ROOMS], spells[LW_SPELLS];
    /* (no more than the arrays hold: gcc checks a constant lval against them; the Workshop: traps left, doors right) */
    const int nr = min(world_level_entries(my_player_number, lw_mode ? 2 : 0, rooms, LW_ROOMS), LW_ROOMS);
    const int ns = min(world_level_entries(my_player_number, lw_mode ? 3 : 1, spells, LW_SPELLS), LW_SPELLS);
    if ((lval >= 0) && (lval < nr))
    {
        *out = rooms[lval];
        return true;
    }
    if ((lval >= LW_SPELL_BASE) && (lval - LW_SPELL_BASE < ns))
    {
        *out = spells[lval - LW_SPELL_BASE];
        return true;
    }
    return false;
}

/** An entry's icon (the panel's middle-sized one) as a true-colour picture (NULL: none): its shadow off, cropped. */
static long lw_icon_sprite(const struct WorldLevelEntry *e)
{
    switch (e->kind_class)
    {
    case 0: return get_room_kind_stats(e->kind)->medsym_sprite_idx;
    case 1: return get_power_model_stats(e->kind)->medsym_sprite_idx;
    case 2: return get_trap_model_stats(e->kind)->medsym_sprite_idx;
    default: return get_door_model_stats(e->kind)->medsym_sprite_idx;
    }
}

static const unsigned char *lw_icon(const struct WorldLevelEntry *e, int *w, int *h)
{
    return um_icon(lw_icon_sprite(e), w, h);
}

static TbBool lw_hot(int n)
{
    if ((n < 0) || (n >= LW_ALL) || (lw_btn[n] == NULL) || (lw_btn[n]->width <= 0))
        return false;
    const int lval = lw_lval_of(n);
    if ((lw_test_hover >= 0) && (lval == lw_test_hover))
        return true;
    return ((lw_btn[n]->flags & LbBtnF_MouseOver) != 0);
}

/** The flash of the chosen icon: on and off twice a second (the main panel's flashes every gui_blink_rate turns, by
 *  default each turn; the window is painted anew at each change, so it flashes more calmly). */
static TbBool lw_blink(void)
{
    const unsigned long half = (unsigned long)max(turns_per_second / 4, 1);
    return ((get_gameturn() / half) % 2) != 0;
}

/** What the foot says: where the Library's research goes (false: nowhere). */
static TbBool lw_focus_entry(struct WorldLevelEntry *e)
{
    for (int k = 0; k < LW_ROOMS; k++)
        if (lw_entry_of(k, e) && e->focus)
            return true;
    for (int k = 0; k < LW_SPELLS; k++)
        if (lw_entry_of(LW_SPELL_BASE + k, e) && e->focus)
            return true;
    return false;
}

/** The cell under the mouse (its lval), for the tooltip. */
static void lw_update_hover(void)
{
    lw_hover = -1;
    for (int n = 2; n < LW_BUTTONS; n++)
        if ((lw_btn[n] != NULL) && ((lw_btn[n]->flags & LbBtnF_MouseOver) != 0))
            lw_hover = lw_lval_of(n);
}

/** The window's live parts this frame: Close, each cell (its icon, frame, level and bar; the flash only in the chosen
 *  one), the line for a keeper with nothing to level. Only those that changed are painted again. */
static int lw_parts(struct UmPart *pt)
{
    int n = 0;
    const float u = lw_u, m = (float)lw_margin;
    const TbBool blink = lw_blink();
    float r[4];
    lw_rect(1, r);
    um_part(pt, &n, u, m, r[0], r[1], r[2], r[3], 16.0f,
        um_hash("close %d %d", (int)lw_hot(1), (int)(lw_hot(1) && (lbDisplay.MLeftButton != 0))));
    lw_rect(LW_SWITCH, r);
    um_part(pt, &n, u, m, r[0], r[1], LW_W - 2.0f * LW_E, r[3], 8.0f,
        um_hash("switch %d %d", (int)world_leveling_on(my_player_number, lw_mode), (int)lw_hot(LW_SWITCH)));
    TbBool any = false;
    for (int b = 2; b < LW_BUTTONS; b++)
    {
        struct WorldLevelEntry e = {0};
        const TbBool has = lw_entry_of(lw_lval_of(b), &e);
        any = any || has;
        lw_rect(b, r);
        const long q = (e.need > 0) ? (long)((double)max(0L, min(e.bar, e.need)) * 400.0 / (double)e.need) : -1L;
        um_part(pt, &n, u, m, r[0], r[1], LW_ICON, LW_ICON + 36.0f, 20.0f, um_hash("cell %d %d %d %d %d %d %ld %d", b, (int)lw_hot(b),
            (int)has, (int)e.owned, (int)e.focus, e.level, q, (int)(e.focus && blink)));
    }
    um_part(pt, &n, u, m, LW_E, LW_GRID_Y + 120.0f, LW_W - 2 * LW_E, 36.0f, 2.0f, um_hash("none %d", (int)any));
    return n;
}

/** One layer: base (the glass, the title, headings, rules, the cells' wells) or the live part over it. */
static void lw_paint(TbBool base)
{
    struct UiCanvas *c = base ? &lw_host.base : &lw_host.canvas;
    const struct UmStyle stv = {lw_u, um_host_flat()};
    const struct UmStyle *st = &stv;
    const float u = lw_u, m = (float)lw_margin;
#define X(v) (m + (v) * u)
#define Y(v) (m + (v) * u)
#define S(v) ((v) * u)
    if (base)
    {
        const char *title = lw_mode ? world_text("Workshop Upgrades") : world_text("Library Upgrades");
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, S(26.0f), 0.0f, S(LW_W - 2 * LW_E - 130.0f), title), X(LW_E), Y(18.0f),
            S(LW_W - 2 * LW_E - 130.0f), S(38.0f), 0, UM_BRIGHT, 0.0f, !st->flat, title);
        um_rule(c, st, X(LW_E), Y(LW_TOP), X(LW_W - LW_E));
        um_heading(c, st, X(LW_ROOMS_X), Y(LW_HEAD_Y), S(22.0f), S(16.0f), lw_mode ? world_text("Traps") : world_text("Rooms"));
        um_heading(c, st, X(LW_SPELLS_X), Y(LW_HEAD_Y), S(22.0f), S(16.0f), lw_mode ? world_text("Doors") : world_text("Spells"));
        /* the line between the two sides */
        const float divx = (LW_ROOMS_X + LW_COL_W + LW_SPELLS_X) * 0.5f;
        const float t = max(1.0f, floorf(S(0.75f) + 0.5f));
        ui_fill_rrect(c, X(divx), Y(LW_HEAD_Y + 2.0f), X(divx) + t, Y(LW_H - LW_E), 0.0f,
            st->flat ? UIC(64, 46, 26, 255) : UIC(255, 214, 170, 0), st->flat ? UIC(64, 46, 26, 255) : UIC(255, 214, 170, 50), false);
        for (int n = 2; n < LW_BUTTONS; n++)
        {
            struct WorldLevelEntry e = {0};
            if (!lw_entry_of(lw_lval_of(n), &e))
                continue;
            float r[4];
            lw_rect(n, r);
            um_well(c, st, X(r[0]), Y(r[1]), X(r[0] + LW_ICON), Y(r[1] + LW_ICON), S(12.0f));
        }
        return;
    }
    {
        float r[4];
        lw_rect(1, r);
        um_button(c, st, X(r[0]), Y(r[1]), X(r[0] + r[2]), Y(r[1] + r[3]), UmB_Normal,
            lw_hot(1) ? ((lbDisplay.MLeftButton != 0) ? UmS_Down : UmS_Hot) : UmS_Normal, S(16.0f), world_text("Close"));
    }
    {
        /* the upgrading switch (as the Social screen's): on, the workers level what is chosen for a fee */
        float r[4];
        lw_rect(LW_SWITCH, r);
        const TbBool on = world_leveling_on(my_player_number, lw_mode), hot = lw_hot(LW_SWITCH);
        const float sx0 = X(r[0]), sy0 = Y(r[1]), sx1 = sx0 + S(56.0f), sy1 = Y(r[1] + r[3]), rr = (sy1 - sy0) * 0.5f;
        if (on && hh_local_allows(HH_Overseer))
            ui_fill_rrect(c, sx0, sy0, sx1, sy1, st->flat ? 0.0f : rr, UIC(255, 150, 70, 255), UIC(200, 80, 30, 255), false);
        else
            ui_fill_rrect(c, sx0, sy0, sx1, sy1, st->flat ? 0.0f : rr, UIC(60, 44, 36, 255), UIC(40, 30, 24, 255), false);
        ui_stroke_rrect(c, sx0, sy0, sx1, sy1, st->flat ? 0.0f : rr, 1.0f, hot ? UM_GOLD_HI : UIC(255, 214, 170, 70));
        const float kx = on ? sx1 - rr : sx0 + rr, kr = rr - S(3.0f);
        if (!st->flat)
            ui_shadow_rrect(c, kx - kr, sy0 + rr - kr, kx + kr, sy0 + rr + kr, kr, S(4.0f), S(1.0f), UIC(0, 0, 0, 120));
        ui_fill_rrect(c, kx - kr, sy0 + rr - kr, kx + kr, sy0 + rr + kr, st->flat ? 0.0f : kr, UIC(255, 244, 222, 255),
            UIC(214, 196, 168, 255), false);
        const char *label = on ? world_text("Upgrading: On") : world_text("Upgrading: Off");
        ui_text_box(c, UiF_Body, S(17.0f), sx1 + S(14.0f), sy0, S(r[2] - 70.0f), sy1 - sy0, 0, on && hh_local_allows(HH_Overseer) ? UM_TEXT : UM_DIM, 0.0f, !st->flat, label);
        /* what it costs, at the row's right (the fee, 2026-12-05) */
        const char *note = on ? world_text("Upgrading costs the Training Room's fee") : world_text("Workers only research and manufacture");
        const float nx0 = X(r[0] + r[2] + 10.0f), nx1 = X(LW_W - LW_E);
        if (nx1 - nx0 > S(80.0f))
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, S(14.0f), 0.0f, nx1 - nx0, note), nx0, sy0, nx1 - nx0, sy1 - sy0, 2, UM_DIM,
                0.0f, !st->flat, note);
    }
    const TbBool blink = lw_blink();
    for (int n = 2; n < LW_BUTTONS; n++)
    {
        struct WorldLevelEntry e = {0};
        if (!lw_entry_of(lw_lval_of(n), &e))
            continue;
        float r[4];
        lw_rect(n, r);
        const float rad = S(12.0f);
        const TbBool hot = lw_hot(n);
        const float x0 = X(r[0]), y0 = Y(r[1]), x1 = X(r[0] + LW_ICON), y1 = Y(r[1] + LW_ICON);
        if (e.focus && !st->flat)
            ui_fill_rrect(c, x0, y0, x1, y1, rad, UIC(255, 120, 40, 0), UIC(255, 120, 40, blink ? 70 : 40), false);
        int iw = 0, ih = 0;
        const unsigned char *icon = e.owned ? lw_icon(&e, &iw, &ih) : NULL;
        if (icon != NULL)
        {
            /* the icon as the side panel draws it in its cell (the same size on the screen, 2026-12-05); the chosen one
               flashes as the panel's chosen icon: its own pixels brighter */
            um_icon_draw(c, lw_icon_sprite(&e), x0, y0, x1, y1, 0.74f, !hh_local_allows(HH_Overseer) ? .42f : (e.focus && blink) ? 1.45f : 1.0f);
        } else
            ui_text_box(c, UiF_Head, S(LW_ICON * 0.46f), x0, y0, x1 - x0, y1 - y0, 1, UIC(160, 146, 122, 110), 0.0f, false, "?");
        um_frame(c, st, x0, y0, x1, y1, rad, hot || e.focus);
        /* its level and the bar towards the next */
        char line[32];
        if (!e.owned)
            snprintf(line, sizeof(line), "?");
        else
            snprintf(line, sizeof(line), world_text("Lv %d"), e.level);
        ui_text_box(c, UiF_Head, S(16.0f), x0 - S(8.0f), Y(r[1] + LW_ICON + 6.0f), x1 - x0 + S(16.0f), S(18.0f), 1,
            e.focus ? UM_GOLD_HI : (e.owned ? UM_TEXT : UM_DIM), 0.0f, !st->flat, line);
        if (e.owned && (e.level < e.top) && (e.need > 0))
            um_bar(c, st, x0 + S(6.0f), Y(r[1] + LW_ICON + 30.0f), x1 - S(6.0f), Y(r[1] + LW_ICON + 36.0f),
                (float)max(0L, min(e.bar, e.need)) / (float)e.need);
    }
    struct WorldLevelEntry e = {0};
    if (!lw_focus_entry(&e) && !lw_entry_of(0, &e) && !lw_entry_of(LW_SPELL_BASE, &e))
        ui_text_box(c, UiF_Body, S(16.0f), X(LW_E), Y(LW_GRID_Y + 120.0f), S(LW_W - 2 * LW_E), S(36.0f), 1, UM_DIM, 0.0f, !st->flat,
            lw_mode ? world_text("Nothing to level: build a Workshop and gain traps and doors first.") :
            world_text("Nothing to level: build a Library and gain rooms and spells first."));
#undef X
#undef Y
#undef S
}

static void lwc_background(struct GuiMenu *gmnu);

/* The Graveyard shares the room window's modal frame, Close and right click.
 * It is read-only. Every bar belongs to the keeper across all Graveyards. */
static void grave_panel(struct GuiMenu *gmnu)
{
    static struct UmHost panel = { .name = "graveyard", .slot = UmSl_Library };
    static const int rows[Ur_Count] = {
        Ur_Wisp, Ur_Shadow, Ur_Zombie, Ur_Skeleton, Ur_Wight, Ur_Lich, Ur_Vampire, Ur_Lord
    };
    static const char *const requirements[Ur_Count] = {
        [Ur_Wisp] = "Graveyard", [Ur_Shadow] = "Treasury",
        [Ur_Zombie] = "Treasury + Training Room", [Ur_Skeleton] = "Circle 1",
        [Ur_Wight] = "Workshop", [Ur_Lich] = "9 Library tiles",
        [Ur_Vampire] = "Circle 3", [Ur_Lord] = "Circle 4 + Temple"
    };
    static const char *const locked[] = {
        "", "Disabled in Game Rules", "", "Build a Graveyard", "Build a Treasury",
        "Build a Training Room", "Build 9 Library tiles", "Build a Workshop", "Build a Temple", "Creature limit reached"
    };
    static const char *const affinity[Ur_Count] = {
        [Ur_Zombie] = "Double energy from Orcs, Giants, Barbarians and Bile Demons",
        [Ur_Skeleton] = "Double energy from Archers, Thieves, Tunnellers and Dwarves",
        [Ur_Wight] = "Double energy from Knights, Samurai and Trolls",
        [Ur_Lich] = "Double energy from Wizards, Witches, Warlocks, Time Mages and Druids",
        [Ur_Vampire] = "Double energy from Monks, Fairies and Dark Mistresses",
        [Ur_Lord] = "Double energy from Avatars, Horned Reapers and Dragons"
    };
    lw_place(gmnu);
    const struct Dungeon *d = get_my_dungeon();
    if (dungeon_invalid(d) || !world_undead_player(my_player_number)) return;
    const float u = lw_u, m = (float)lw_margin;
    const struct UmStyle style = {u, um_host_flat()};
    const struct UmStyle *st = &style;
    const int capacity = min(d->max_creatures_attracted, world_rules_creature_cap());
    const TbBool full = !world_can_recruit(my_player_number);
    const int close = lw_hot(1) ? (lbDisplay.MLeftButton ? UmS_Down : UmS_Hot) : UmS_Normal;
    const float mouse_x = (GetMouseX() - lw_px) / u, mouse_y = (GetMouseY() - lw_py) / u;
    struct GraveStatus bars[Ur_Count];
    char info[Ur_Count][160], key[sizeof(panel.key)], army[64];
    int hover = -1;
    snprintf(army,sizeof(army),world_text("Army   %d / %d"),(int)d->num_active_creatrs,capacity);
    int len = snprintf(key,sizeof(key),"%s %d %d",army,close,(int)my_player_number);
    for (int n = 0; n < Ur_Count; ++n)
    {
        const int i = rows[n];
        const float x = LW_E + 384 * (n % 2), y = 112 + 86 * (n / 2);
        if (mouse_x >= x && mouse_x < x + 368 && mouse_y >= y && mouse_y < y + 78) hover = i;
        const struct GraveStatus s = bars[i] = grave_status(d,i);
        char status[128];
        char *line = s.order ? status : info[i];
        const size_t size = sizeof(status);
        if (s.gate == Gr_Circle)
            snprintf(line,size,i == Ur_Lord ? world_text("Reach Circle %d and build a Temple") : world_text("Reach Circle %d"),world_undead_gate(i));
        else if (s.gate != Gr_Open)
            snprintf(line,size,"%s",world_text(locked[s.gate]));
        else if ((!s.cost || s.order) && full)
            snprintf(line,size,"%s",world_text("Army full"));
        else if ((!s.cost || s.order) && d->total_money_owned < s.wage)
            snprintf(line,size,world_text("Needs %d gold"),s.wage);
        else if (s.order)
            snprintf(line,size,"%s",world_text("Ready to rise"));
        else if (world_undead_gate(i) && world_rules_item_how(world_undead_rule(i)) == WgrH_Unlocked)
            snprintf(line,size,"%s",i == Ur_Lord ? world_text("Temple") : world_text("Graveyard"));
        else
            snprintf(line,size,"%s",world_text(requirements[i]));
        if (s.order)
            snprintf(info[i], sizeof(info[i]), world_text("Queue %d   /   %s"), s.order, status);
        if (len >= 0 && len < (int)sizeof(key))
            len += snprintf(key+len,sizeof(key)-len,"|%d %d %d %d %s",s.model,s.energy,s.cost,s.gate,info[i]);
    }
    if (len >= 0 && len < (int)sizeof(key))
        snprintf(key+len,sizeof(key)-len,"|%d",hover);
    const unsigned long start = LbTimerClock();
    if (um_host_begin(&panel,lw_pw+2*lw_margin,lw_ph+2*lw_margin,key))
    {
        struct UiCanvas *c = &panel.canvas;
#define G(v) (m + (v) * u)
#define GW_TEXT(font,sz,x,y,w,h,align,col,str) ui_text_box(c,font,ui_text_fit(font,(sz)*u,0,(w)*u,str),G(x),G(y),(w)*u,(h)*u,align,col,0,!st->flat,str)
        um_window(c,st,m,m,m+lw_pw,m+lw_ph);
        GW_TEXT(UiF_Head,28,LW_E,18,375,38,0,UM_BRIGHT,world_text("Graveyard"));
        GW_TEXT(UiF_Body,17,416,18,226,38,2,full ? UM_EMBER : UM_GOLD,army);
        float r[4];
        lw_rect(1,r);
        um_button(c,st,G(r[0]),G(r[1]),G(r[0]+r[2]),G(r[1]+r[3]),UmB_Normal,close,16*u,world_text("Close"));
        um_rule(c,st,G(LW_E),G(68),G(LW_W-LW_E));
        GW_TEXT(UiF_Head,18,LW_E,73,213,32,0,UM_GOLD_HI,world_text("Necromantic Energy"));
        GW_TEXT(UiF_Body,16,244,73,536,32,2,UM_SOFT,world_text("Burials charge all eligible Undead. Extra energy carries over."));
        for (int n = 0; n < Ur_Count; ++n)
        {
            const int i = rows[n];
            const struct GraveStatus s = bars[i];
            const float x = LW_E + 384 * (n % 2), y = 112 + 86 * (n / 2);
            const TbBool open = s.gate == Gr_Open;
            const TbBool ready = open && s.order;
            const char *name = world_faction_item(true, world_undead_rule(i))->label;
            if (s.model && install_info.lang_id != Lang_English)
            {
                const char *local = get_string(creature_stats_get(s.model)->namestr_idx);
                if (local && *local) name = local;
            }
            um_card(c,st,G(x),G(y),G(x+368),G(y+78));
            um_well(c,st,G(x+10),G(y+11),G(x+66),G(y+67),7*u);
            if (s.model)
            {
                const long sprite = get_creature_model_graphics(s.model,CGI_QuerySymbol);
                const struct TbSprite *pic = sprite > 0 ? get_button_sprite_for_player(sprite,my_player_number) : NULL;
                const unsigned char *px = pic ? uf_sprite_true(pic) : NULL;
                if (px && pic->SWidth && pic->SHeight)
                {
                    const float scale = 48*u/max(pic->SWidth,pic->SHeight);
                    const int w = max(1,(int)(pic->SWidth*scale)), h = max(1,(int)(pic->SHeight*scale));
                    ui_image_gain(c,(int)G(x+38)-w/2,(int)G(y+39)-h/2,w,h,px,pic->SWidth,pic->SHeight,open ? 1.0f : 0.55f);
                }
            }
            um_frame(c,st,G(x+10),G(y+11),G(x+66),G(y+67),7*u,hover==i || ready);
            char amount[64];
            if (s.cost) snprintf(amount,sizeof(amount),"%d / %d",s.energy,s.cost);
            else snprintf(amount,sizeof(amount),"%s",world_text("No corpse"));
            GW_TEXT(UiF_Head,19,x+79,y+6,166,25,0,open ? UM_BRIGHT : UM_SOFT,name);
            GW_TEXT(UiF_Body,16,x+248,y+6,106,25,2,open ? UM_GOLD_HI : UM_DIM,amount);
            if (s.cost)
                um_bar(c,st,G(x+79),G(y+34),G(x+354),G(y+45),min(1.0f,(float)s.energy/s.cost));
            else
                um_rule(c,st,G(x+79),G(y+39),G(x+354));
            GW_TEXT(UiF_Body,16,x+79,y+48,275,23,0,!open ? UM_EMBER : ready ? UM_GOLD_HI : UM_SOFT,info[i]);
        }
        const char *hint = hover >= Ur_Zombie ? world_text(affinity[hover]) :
            world_text("Higher levels grant more energy. Hover over a creature to see which bodies give double.");
        GW_TEXT(UiF_Body,16,LW_E,457,752,30,1,UM_SOFT,hint);
#undef GW_TEXT
#undef G
        um_host_painted(&panel,start);
    }
    um_host_show(&panel,lw_px-lw_margin,lw_py-lw_margin);
}

static void lw_background(struct GuiMenu *gmnu)
{
    if (lw_mode == LB_GRAVE)
    {
        grave_panel(gmnu);
        return;
    }
    if (dml_active())
    {
        dml_draw(gmnu);
        return;
    }
    if (window_style == WinStyle_Classic)
    {
        lwc_background(gmnu);
        return;
    }
    lw_host.name = lw_mode ? "workshop" : "library";
    lw_tip_host.name = lw_mode ? "workshop_tip" : "library_tip";
    lw_host.slot = UmSl_Library;
    lw_tip_host.slot = UmSl_LibraryTip; /* (over the window) */
    lw_place(gmnu);
    lw_update_hover();
    const int cw = lw_pw + 2 * lw_margin, ch = lw_ph + 2 * lw_margin;
    const unsigned long t0 = (unsigned long)LbTimerClock();
    /* (the base's key: the scale, and which cells there are) */
    char bkey[96];
    int cells = 0;
    for (int n = 2; n < LW_BUTTONS; n++)
    {
        struct WorldLevelEntry e = {0};
        cells = cells * 2 + (int)lw_entry_of(lw_lval_of(n), &e);
    }
    snprintf(bkey, sizeof(bkey), "%.4f %d %d %.1f %.1f", (double)lw_u, cells, lw_mode, (double)lw_cell, (double)lw_w);
    TbBool full = um_host_begin(&lw_host, cw, ch, bkey);
    unsigned long base_ms = 0;
    if (um_host_base_begin(&lw_host, bkey))
    {
        char gkey[64];
        snprintf(gkey, sizeof(gkey), "%.4f %d %d", (double)lw_u, lw_pw, lw_ph);
        if (um_host_glass_begin(&lw_host, gkey))
        {
            const struct UmStyle gst = {lw_u, um_host_flat()};
            const float m = (float)lw_margin;
            um_window(&lw_host.glass, &gst, m, m, m + (float)lw_pw, m + (float)lw_ph);
        }
        um_host_glass_down(&lw_host);
        lw_paint(true);
        full = true;
        base_ms = (unsigned long)LbTimerClock() - t0;
    }
    struct UmPart parts[UM_PARTS];
    const int np = lw_parts(parts);
    if (um_host_parts(&lw_host, parts, np, full))
    {
        lw_paint(false);
        um_host_parts_end(&lw_host);
        um_host_painted(&lw_host, t0);
        if ((lw_host.paints <= 3) || (lw_host.paints % 50 == 0))
            SYNCLOG("World: the leveling window painted in %lu ms (base %lu; %dx%d, %s, scale %.2f, %s; %lu paintings)",
                lw_host.paint_ms, base_ms, cw, ch, full ? "all" : "a part", (double)lw_u, um_host_flat() ? "palette" : "true colour", lw_host.paints);
    }
    um_host_show(&lw_host, lw_px - lw_margin, lw_py - lw_margin);
}

static void lw_ground_rclick(struct GuiButton *gbtn)
{
    (void)gbtn;
    world_level_window_close();
}

static void lw_close_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    world_level_window_close();
}

static void lw_switch_click(struct GuiButton *gbtn)
{
    if (lw_mode == LB_GRAVE) return;
    if (!hh_try_local(HH_Overseer)) return;
    (void)gbtn;
    const TbBool on = world_leveling_on(my_player_number, lw_mode);
    set_players_packet_action(get_my_player(), PckA_WorldLevelFocus, (long)(WRL_LEVEL_SWITCH + lw_mode * 2 + (on ? 0 : 1)), 0, 0, 0);
    SYNCLOG("World: the %s's upgrading switched %s (in the window)", lw_mode ? "Workshop" : "Library", on ? "off" : "on");
}

static void lw_cell_click(struct GuiButton *gbtn)
{
    if (dml_active()) { dml_click(gbtn); return; }
    if (lw_mode == LB_GRAVE) return;
    if (!hh_try_local(HH_Overseer)) return;
    struct WorldLevelEntry e = {0};
    if (!lw_entry_of(gbtn->content.lval, &e) || !e.owned)
        return;
    set_players_packet_action(get_my_player(), PckA_WorldLevelFocus, (long)e.entry, 0, 0, 0);
    SYNCLOG("World: the %s goes to the %s (chosen in the window)", lw_mode ? "Workshop's work" : "Library's research", e.label);
}

/** The tooltip of the cell under the mouse, over everything in the window: what each level gives. */
static void lw_tooltip(void)
{
    const int lval = (lw_test_hover >= 0) ? lw_test_hover : lw_hover;
    struct WorldLevelEntry e = {0};
    if ((lval < 0) || !lw_entry_of(lval, &e))
        return;
    if (!e.owned)
        return; /* (an item not learnt yet keeps its secret: no tooltip; the user, 2026-11-26) */
    char lines[24][WORLD_LEVEL_LINE];
    const int n = world_level_entry_lines(my_player_number, e.entry, lines, 22);
    char head[WORLD_LEVEL_LINE], foot[WORLD_LEVEL_LINE];
    snprintf(head, sizeof(head), e.kind_class == 1 ? world_text("%s spell") : "%s", world_level_entry_label(&e));
    if (!e.owned)
        snprintf(foot, sizeof(foot), "%s", world_text("Not yours yet: learn it first (research books)."));
    else if (e.level >= e.top)
        snprintf(foot, sizeof(foot), world_text("Level %d, its top level."), e.level);
    else
        snprintf(foot, sizeof(foot), world_text("Level %d. %s"), e.level, e.focus ? (lw_mode ? world_text("The Workshop levels it now.") : world_text("The Library levels it now.")) :
            world_text("Click to level it."));
    const float u = lw_u;
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {u, flat};
    const float pad = 16.0f * u, hpx = 19.0f * u, bpx = 14.0f * u, row = 21.0f * u;
    float w = ui_text_width(UiF_Head, hpx, 0.0f, head);
    for (int i = 0; i < n; i++)
        w = max(w, ui_text_width(UiF_Body, bpx, 0.0f, lines[i]));
    w = max(w, ui_text_width(UiF_Body, bpx, 0.0f, foot));
    const int tw = min((int)(w + 2.0f * pad + 0.5f), (int)MyScreenWidth - 8);
    const int th = (int)(pad + 26.0f * u + 8.0f * u + (float)n * row + 8.0f * u + row + pad + 0.5f);
    const int m = (int)(um_window_margin(&stv) * 0.5f);
    char key[sizeof(lw_tip_host.key) - 64];
    snprintf(key, sizeof(key), "%d %d %d %d %d %d %.3f", e.entry, e.level, (int)e.owned, (int)e.focus, n, tw, (double)u);
    if (um_host_begin(&lw_tip_host, tw + 2 * m, th + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &lw_tip_host.canvas;
        const float x0 = (float)m, y0 = (float)m, x1 = (float)(m + tw), y1 = (float)(m + th);
        if (flat)
        {
            ui_fill_rrect(c, x0, y0, x1, y1, 0.0f, UIC(16, 11, 9, 255), UIC(16, 11, 9, 255), false);
            ui_stroke_rrect(c, x0, y0, x1, y1, 0.0f, 1.0f, UM_GOLD);
        } else
        {
            const float r = 12.0f * u;
            ui_shadow_rrect(c, x0, y0, x1, y1, r, (float)m, 6.0f * u, UIC(0, 0, 0, 170));
            ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(34, 20, 15, 255), UIC(14, 9, 8, 255), false);
            ui_stroke_rrect(c, x0, y0, x1, y1, r, 1.0f, UIC(222, 178, 88, 110));
        }
        float ty = y0 + pad;
        ui_text_box(c, UiF_Head, hpx, x0 + pad, ty, (float)tw - 2.0f * pad, 26.0f * u, 0, UM_GOLD_HI, 0.0f, !flat, head);
        ty += 26.0f * u + 8.0f * u;
        for (int i = 0; i < n; i++)
        {
            /* reached levels bright, the ones to come dim (the Training Room's two lines are both bright) */
            const TbBool reached = (e.entry == 3) || (e.owned && (i + 2 <= e.level));
            ui_text_box(c, UiF_Body, bpx, x0 + pad, ty, (float)tw - 2.0f * pad, row, 0, reached ? UM_TEXT : UM_DIM, 0.0f, !flat, lines[i]);
            ty += row;
        }
        ty += 8.0f * u;
        ui_text_box(c, UiF_Body, bpx, x0 + pad, ty, (float)tw - 2.0f * pad, row, 0, UM_GOLD, 0.0f, !flat, foot);
        um_host_painted(&lw_tip_host, t0);
    }
    int x = GetMouseX() + (int)(18.0f * u), y = GetMouseY() + (int)(10.0f * u);
    if (x + tw > (int)MyScreenWidth - 4)
        x = max(4, GetMouseX() - tw - (int)(10.0f * u));
    if (y + th > (int)MyScreenHeight - 4)
        y = max(4, (int)MyScreenHeight - 4 - th);
    um_host_show(&lw_tip_host, x - m, y - m);
}

/******************************************************************************/
/* The classic look (WINDOW_STYLE=CLASSIC): the window as it was before 2026-11-25 (the creature window's dress, the
   panel's frames and icons), drawn by its buttons, its foot saying where the research goes. The old code, renamed lwc_. */

/* The window in its own units (as the Keeper panel's: lw_place sets the scale) */
#define LWC_W 520
#define LWC_H 332
#define LWC_EDGE 24
#define LWC_TOP 50                    /* under the title */
#define LWC_CELL_W 58
#define LWC_CELL_H 70
#define LWC_ICON 46
#define LWC_COLS 4
#define LWC_GRID_Y (LWC_TOP + 26)
#define LWC_ROOMS_X LWC_EDGE
#define LWC_SPELLS_X (LWC_W / 2 + 12)
#define LWC_FOOT_Y (LWC_H - 36)
#define LWC_ORN_SIDE 34
#define LWC_ORN_TOP 14
#define LWC_ORN_BOTTOM 30
#define LWC_AIR 2
#define LWC_ROOMS 10
#define LWC_SPELLS 7
#define LWC_SPELL_BASE 100            /* a cell's lval: rooms 0-9, spells 100-106 */



/** Where button n stood in the classic layout, in its units (x, y, w, h). */
static void lwc_rect(int n, int *r)
{
    r[0] = r[1] = r[2] = r[3] = 0;
    if (n == 0)
    {
        r[2] = LWC_W;
        r[3] = LWC_H;
        return;
    }
    if (n == 1)
    {
        r[0] = LWC_W - LWC_EDGE - 96;
        r[1] = 12;
        r[2] = 96;
        r[3] = 24;
        return;
    }
    if (n == LW_SWITCH)
    {
        r[0] = LWC_EDGE;
        r[1] = 12;
        r[2] = 100;
        r[3] = 24;
        return;
    }
    const int lval = lw_lval_of(n);
    if (lval < 0)
        return;
    const int k = (lval >= LW_SPELL_BASE) ? lval - LW_SPELL_BASE : lval;
    const int x0 = (lval >= LW_SPELL_BASE) ? LWC_SPELLS_X : LWC_ROOMS_X;
    r[0] = x0 + LWC_CELL_W * (k % LWC_COLS);
    r[1] = LWC_GRID_Y + LWC_CELL_H * (k / LWC_COLS);
    r[2] = LWC_CELL_W - 6;
    r[3] = LWC_CELL_H - 8;
}

/** The classic window on the screen (the old lw_place). */
static void lwc_place(struct GuiMenu *gmnu)
{
    const int sw = MyScreenWidth, sh = MyScreenHeight;
    const TbBool dm = dml_active();
    const int research_count = dm && !dml_upgrades ? dml_catalog(get_my_dungeon(),dml_page).count : 0;
    const int width = dm ? DmlWidth : LWC_W, height = dm ? DmlHeight : LWC_H;
    int upp = sw * 16 * 88 / 100 / (width + 2 * (LWC_ORN_SIDE + LWC_AIR));
    upp = min(upp, sh * 16 * 86 / 100 / (height + LWC_ORN_TOP + LWC_ORN_BOTTOM + 2 * LWC_AIR));
    upp = max(upp, 4);
    lwc_upp = upp;
    gmnu->width = width * upp / 16;
    gmnu->height = height * upp / 16;
    const int orn_top = LWC_ORN_TOP * upp / 16, orn_bottom = LWC_ORN_BOTTOM * upp / 16;
    gmnu->pos_x = (sw - gmnu->width) / 2;
    gmnu->pos_y = (sh - gmnu->height - orn_top - orn_bottom) / 2 + orn_top;
    int n = 0;
    memset(lw_btn, 0, sizeof(lw_btn));
    for (int i = 0; (i < ACTIVE_BUTTONS_COUNT) && (gmnu->buttons != NULL) && (n < LW_ALL); i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->gmenu_idx != gmnu->number))
            continue;
        if (gmnu->buttons[n].gbtype == -1)
            break;
        int r[4];
        if (dm) dml_rect(n, research_count, r);
        else lwc_rect(n, r);
        lw_btn[n] = gbtn;
        n++;
        gbtn->scr_pos_x = gmnu->pos_x + r[0] * upp / 16;
        gbtn->scr_pos_y = gmnu->pos_y + r[1] * upp / 16;
        gbtn->pos_x = gbtn->scr_pos_x;
        gbtn->pos_y = gbtn->scr_pos_y;
        gbtn->width = r[2] * upp / 16;
        gbtn->height = r[3] * upp / 16;
    }
}

static void lwc_box(int x, int y, int w, int h, TbPixel ground, TbPixel rule)
{
    const int lw = max((lwc_upp + 8) / 32, 1);
    LbDrawBox(x, y, w, h, ground);
    LbDrawBox(x, y, w, lw, rule);
    LbDrawBox(x, y + h - lw, w, lw, rule);
    LbDrawBox(x, y, lw, h, rule);
    LbDrawBox(x + w - lw, y, lw, h, rule);
}

/** A progress bar (the user, 2026-11-22: "just place a bar, dont add a timer or any numbers, besides the current
 *  Level"): a sunken well, its part done in gold. */
static void lwc_bar(int x, int y, int w, int h, long have, long need)
{
    lwc_box(x, y, w, h, colours[0][0][0], world_window_ink(WwI_Rule));
    const int lw = max((lwc_upp + 8) / 32, 1);
    if ((need <= 0) || (w <= 2 * lw) || (h <= 2 * lw))
        return;
    const double part = (double)max(0L, min(have, need)) / (double)need;
    const int fill = (int)((w - 2 * lw) * part);
    if (fill > 0)
        LbDrawBox(x + lw, y + lw, fill, h - 2 * lw, world_window_ink(WwI_Gold));
}

static void lwc_background(struct GuiMenu *gmnu)
{
    lwc_place(gmnu);
    const int upp = lwc_upp;
#define U(v) ((v) * upp / 16)
    const int gx = gmnu->pos_x, gy = gmnu->pos_y;
    world_window_frame(gx, gy, gmnu->width, gmnu->height, upp);
    world_window_display(gx + U(130), gy + U(16), U(LWC_W - 260), U(18), 1, lw_mode ? world_text("Workshop Upgrades") : world_text("Library Upgrades"));
    const TbPixel rule = world_window_ink(WwI_Rule);
    const int lw = max((upp + 8) / 32, 1);
    LbDrawBox(gx + U(LWC_EDGE), gy + U(LWC_TOP - 6), U(LWC_W - 2 * LWC_EDGE), lw, rule);
    LbDrawBox(gx + U(LWC_W / 2), gy + U(LWC_TOP + 2), lw, U(LWC_FOOT_Y - LWC_TOP - 10), rule);
    world_window_display(gx + U(LWC_ROOMS_X), gy + U(LWC_TOP + 4), U(LWC_COLS * LWC_CELL_W), U(12), 1, lw_mode ? world_text("TRAPS") : world_text("ROOMS"));
    world_window_display(gx + U(LWC_SPELLS_X), gy + U(LWC_TOP + 4), U(LWC_COLS * LWC_CELL_W), U(12), 1, lw_mode ? world_text("DOORS") : world_text("SPELLS"));
    LbDrawBox(gx + U(LWC_EDGE), gy + U(LWC_FOOT_Y - 8), U(LWC_W - 2 * LWC_EDGE), lw, rule);
    /* the foot: where the Library's research goes now, and its bar */
    struct WorldLevelEntry e = {0};
    TbBool found = false;
    for (int k = 0; (k < LW_ROOMS) && !found; k++)
        found = lw_entry_of(k, &e) && e.focus;
    for (int k = 0; (k < LW_SPELLS) && !found; k++)
        found = lw_entry_of(LW_SPELL_BASE + k, &e) && e.focus;
    const int cap = max(U(9), world_window_plain_cap());
    const int fy = gy + U(LWC_FOOT_Y);
    if (found)
    {
        char line[WORLD_LEVEL_LINE];
        const TbBool working = (world_level_speed(my_player_number, lw_mode, NULL) > 0);
        snprintf(line, sizeof(line), "%s %s", working ? world_text("Levelling:") : (lw_mode ? world_text("Workshop idle:") : world_text("Library idle:")), world_level_entry_label(&e));
        world_window_plain(gx + U(LWC_EDGE), fy + (U(22) - cap) / 2, U(200), cap, 0,
            world_window_ink(working ? WwI_Bright : WwI_Dim), line);
        lwc_bar(gx + U(LWC_EDGE + 210), fy + U(5), U(LWC_W - 2 * LWC_EDGE - 210), U(12), e.bar, e.need);
    } else
        world_window_plain(gx + U(LWC_EDGE), fy + (U(22) - cap) / 2, U(LWC_W - 2 * LWC_EDGE), cap, 1,
            world_window_ink(WwI_Dim), lw_mode ? world_text("Nothing to level: build a Workshop and gain traps and doors first.") :
            world_text("Nothing to level: build a Library and gain rooms and spells first."));
#undef U
}

static void lwc_close_draw(struct GuiButton *gbtn)
{
    const char *label = gbtn == lw_btn[LW_SWITCH] ?
        (world_leveling_on(my_player_number, lw_mode) ? world_text("Upgrade On") : world_text("Upgrade Off")) : world_text("Close");
    world_window_classic_bar(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, gbtn->height, label,
        (gbtn->flags & LbBtnF_MouseOver) != 0, true);
}

static void lwc_cell_draw(struct GuiButton *gbtn)
{
    const int lval = gbtn->content.lval;
    if ((gbtn->flags & LbBtnF_MouseOver) != 0)
        lw_hover = lval;
    else if (lw_hover == lval)
        lw_hover = -1;
    struct WorldLevelEntry e = {0};
    if (!lw_entry_of(lval, &e))
        return;
    const int upp = lwc_upp;
    const int icon = LWC_ICON * upp / 16;
    const int x = gbtn->scr_pos_x + (gbtn->width - icon) / 2, y = gbtn->scr_pos_y;
    const struct TbSprite *frame = get_panel_sprite(GPS_rpanel_frame_portrt_empty);
    if ((frame == NULL) || (frame->SWidth <= 0))
        return;
    const int ps = max(icon * 16 / frame->SWidth, 1);
    draw_gui_panel_sprite_left(x, y, ps, GPS_rpanel_frame_portrt_empty);
    if (!e.owned)
    {
        draw_gui_panel_sprite_left(x, y, ps, GPS_rpanel_frame_portrt_qmark);
    } else
    {
        const long spr = lw_icon_sprite(&e);
        const TbBool blink = e.focus && ((get_gameturn() % (2 * gui_blink_rate)) >= gui_blink_rate);
        if (e.focus)
            draw_gui_panel_sprite_left(x, y, ps, GPS_rpanel_frame_portrt_light);
        if (!hh_local_allows(HH_Overseer))
            draw_gui_panel_sprite_rmleft(x, y, ps, spr, 12);
        else if (blink)
            draw_gui_panel_sprite_rmleft(x, y, ps, spr, 44); /* (flashing as the panel's chosen icon) */
        else
            draw_gui_panel_sprite_left(x, y, ps, spr);
    }
    if ((gbtn->flags & LbBtnF_MouseOver) != 0)
    {
        const TbPixel lit = world_window_ink(WwI_Gold);
        const int lw = max((upp + 8) / 16, 1);
        const int fh = frame->SHeight * ps / 16;
        LbDrawBox(x, y, icon, lw, lit);
        LbDrawBox(x, y + fh - lw, icon, lw, lit);
        LbDrawBox(x, y, lw, fh, lit);
        LbDrawBox(x + icon - lw, y, lw, fh, lit);
    }
    /* the level under it */
    char line[32];
    if (!e.owned)
        snprintf(line, sizeof(line), "?");
    else
        snprintf(line, sizeof(line), world_text("Lv %d"), e.level);
    const int fh = frame->SHeight * ps / 16;
    const int cap = max(9 * upp / 16, world_window_plain_cap());
    world_window_plain(gbtn->scr_pos_x - 3 * upp / 16, y + fh + 3 * upp / 16, gbtn->width + 6 * upp / 16, cap, 1,
        world_window_ink(e.focus ? WwI_Gold : (e.owned ? WwI_Bright : WwI_Dim)), line);
    /* its bar towards the next level */
    if (e.owned && (e.level < e.top))
        lwc_bar(x, y + fh + 3 * upp / 16 + cap + 3 * upp / 16, icon, max(4 * upp / 16, 3), e.bar, e.need);
}

/** The tooltip of the cell under the mouse, over everything in the window. */
static void lwc_tooltip(void)
{
    const int lval = (lw_test_hover >= 0) ? lw_test_hover : lw_hover;
    struct WorldLevelEntry e = {0};
    if ((lval < 0) || !lw_entry_of(lval, &e))
        return;
    if (!e.owned)
        return; /* (an item not learnt yet keeps its secret: no tooltip; the user, 2026-11-26) */
    const int upp = lwc_upp;
#define U(v) ((v) * upp / 16)
    char lines[24][WORLD_LEVEL_LINE];
    const int n = world_level_entry_lines(my_player_number, e.entry, lines, 22);
    char head[WORLD_LEVEL_LINE], foot[WORLD_LEVEL_LINE];
    snprintf(head, sizeof(head), e.kind_class == 1 ? world_text("%s spell") : "%s", world_level_entry_label(&e));
    if (!e.owned)
        snprintf(foot, sizeof(foot), "%s", world_text("Not yours yet: learn it first (research books)."));
    else if (e.level >= e.top)
        snprintf(foot, sizeof(foot), world_text("Level %d, its top level."), e.level);
    else
        snprintf(foot, sizeof(foot), world_text("Level %d. %s"), e.level, e.focus ? (lw_mode ? world_text("The Workshop levels it now.") : world_text("The Library levels it now.")) :
            world_text("Click to level it."));
    const int cap = max(U(9), world_window_plain_cap());
    const int row = cap + U(5);
    int w = world_window_display_width(head, U(13)) + U(24);
    for (int i = 0; i < n; i++)
        w = max(w, world_window_plain_width(lines[i], cap) + U(24));
    w = max(w, world_window_plain_width(foot, cap) + U(24));
    w = min(w, MyScreenWidth - 8);
    const int h = U(12) + U(13) + U(8) + n * row + U(6) + row + U(8);
    int x = GetMouseX() + U(18), y = GetMouseY() + U(10);
    if (x + w > MyScreenWidth - 4)
        x = max(4, GetMouseX() - w - U(10));
    if (y + h > MyScreenHeight - 4)
        y = max(4, MyScreenHeight - 4 - h);
    lwc_box(x, y, w, h, colours[1][1][1], world_window_ink(WwI_Gold));
    int ty = y + U(10);
    world_window_display(x + U(12), ty, w - U(24), U(13), 0, head);
    ty += U(13) + U(8);
    for (int i = 0; i < n; i++)
    {
        /* reached levels bright, the ones to come dim (the Training Room's two lines are both bright) */
        const TbBool reached = (e.entry == 3) || (e.owned && (i + 2 <= e.level));
        world_window_plain(x + U(12), ty, w - U(24), cap, 0, world_window_ink(reached ? WwI_Bright : WwI_Dim), lines[i]);
        ty += row;
    }
    ty += U(6);
    world_window_plain(x + U(12), ty, w - U(24), cap, 0, world_window_ink(WwI_Gold), foot);
#undef U
}

/** A button's drawing: the classic look draws each; the modern one paints them all with the window. */
static void lw_button_draw(struct GuiButton *gbtn)
{
    if (lw_mode == LB_GRAVE || dml_active()) return;
    if (window_style != WinStyle_Classic)
        return;
    if (((lw_btn[1] == gbtn) || (lw_btn[LW_SWITCH] == gbtn)) && (gbtn->content.lval == 0))
        lwc_close_draw(gbtn);
    else if (lw_btn[0] != gbtn)
        lwc_cell_draw(gbtn);
}

#define LW_BTN(click, rclick, v) {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, click, rclick, NULL, 0, 0, 0, 0, 0, 1, 1, lw_button_draw, 0, \
    GUIStr_Empty, 0, {.lval = (v)}, 0, NULL }
#define LW_ROOM(k) LW_BTN(lw_cell_click, NULL, (k))
#define LW_SPELL(k) LW_BTN(lw_cell_click, NULL, LW_SPELL_BASE + (k))

/* (places and sizes are set every frame by lw_place; painted with the window, the buttons only take the mouse) */
static struct GuiButtonInit world_level_window_buttons[] = {
  LW_BTN(NULL, lw_ground_rclick, 0),
  LW_BTN(lw_close_click, NULL, 0),
  LW_ROOM(0), LW_ROOM(1), LW_ROOM(2), LW_ROOM(3), LW_ROOM(4), LW_ROOM(5), LW_ROOM(6), LW_ROOM(7), LW_ROOM(8), LW_ROOM(9),
  LW_SPELL(0), LW_SPELL(1), LW_SPELL(2), LW_SPELL(3), LW_SPELL(4), LW_SPELL(5), LW_SPELL(6),
  LW_BTN(lw_switch_click, NULL, 0),
  {              -1, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, NULL, 0, 0, 0, {.lval = 0}, 0, NULL },
};

struct GuiMenu world_level_window_menu =
 { GMnu_LEVEL_WINDOW, 0, 1, world_level_window_buttons, POS_GAMECTR, POS_GAMECTR, 808, 514, lw_background, 0, NULL, NULL, 0, 0, 0,};

void world_level_window_draw_last(void)
{
    if (!world_level_window_open())
        return;
    if ((get_local_view_type() != PVT_DungeonTop) || world_keeper_panel_open() || menu_is_active(GMnu_CREATURE_WINDOW) ||
        (lw_mode == LB_GRAVE && (!world_undead_player(my_player_number) || !get_room_slabs_count(my_player_number,RoK_GRAVEYARD))))
    {
        world_level_window_close();
        return;
    }
    const MenuNumber num = menu_id_to_number(GMnu_LEVEL_WINDOW);
    if (num < 0)
        return;
    struct GuiMenu *gmnu = get_active_menu(num);
    if ((gmnu == NULL) || (gmnu->visual_state == 0) || !gmnu->is_turned_on)
        return;
    const TbDrawFlagsMask flg_mem = RendererGetDrawFlags();
    const struct TbSpriteSheet *font_mem = lbFontPtr;
    LbTextSetFont(winfont);
    LbTextSetWindow(0, 0, MyScreenWidth / pixel_size, MyScreenHeight / pixel_size);
    if (gmnu->draw_cb != NULL)
        gmnu->draw_cb(gmnu);
    if (gmnu->visual_state == 2)
        draw_menu_buttons(gmnu);
    if (lw_mode != LB_GRAVE && !dml_active())
    {
        if (window_style == WinStyle_Classic)
            lwc_tooltip();
        else
            lw_tooltip();
    }
    RendererSetDrawFlags(flg_mem);
    LbTextSetFont(font_mem);
}

/******************************************************************************/
/* The book over the Library */

/** Which floating icon a room has: 0 a Library's book, 1 a Workshop's box, -1 none. */
static int lb_mode_of(const struct Room *room)
{
    if (room_is_invalid(room))
        return -1;
    if (room->kind == RoK_GRAVEYARD && world_undead_player(room->owner))
        return LB_GRAVE;
    if (room_role_matches(room->kind, RoRoF_Research))
        return 0;
    if (room_role_matches(room->kind, RoRoF_CratesManufctr))
        return 1;
    if (room_role_matches(room->kind, RoRoF_GoldStorage))
        return 2; /* (2026-12-15: a Treasury: the Keepsakes gem, the Inventory) */
    return -1;
}

/** The keeper's own Library or Workshop under the pointer, or the one the icon is over while the pointer is on it. */
static struct Room *lb_hovered_library(void)
{
    if (lw_test_room > 0)
    {
        struct Room *room = room_get(lw_test_room);
        if (!room_is_invalid(room))
            return room;
    }
    const int pmx = GetMouseX(), pmy = GetMouseY();
    if (lb_shown && (lb_room > 0) && (pmx >= lb_x1) && (pmx < lb_x2) && (pmy >= lb_y1) && (pmy < lb_y2))
    {
        struct Room *room = room_get(lb_room);
        if (!room_is_invalid(room) && (room->owner == my_player_number))
            return room;
    }
    if ((block_pointed_at_x < 0) || (block_pointed_at_y < 0) || (block_pointed_at_x >= game.map_subtiles_x) ||
        (block_pointed_at_y >= game.map_subtiles_y))
        return INVALID_ROOM;
    struct Room *room = subtile_room_get(block_pointed_at_x, block_pointed_at_y);
    if (room_is_invalid(room) || (room->owner != my_player_number) || (lb_mode_of(room) < 0))
        return INVALID_ROOM;
    return room;
}

static TbBool lb_may_show(void)
{
    if (!world_uses_endless_rules() || netstate_dedicated() || (get_local_view_type() != PVT_DungeonTop))
        return false;
    if (world_attract_active())
        return false; /* the main menu's scenery: its unseen pointer brings up no book (2026-12-07, the user:
                         "Remove the hand in the in-game background in the main menu. It's interacting with
                         things as the camera moves.") */
    if ((lw_test_room > 0))
        return true;
    const struct UserState *ustate = get_local_user_state();
    if (user_state_invalid(ustate) || (ustate->work_state != PSt_CtrlDungeon) || !power_hand_is_empty(get_my_player()))
        return false;
    if (world_level_window_open() || world_keeper_panel_open() || menu_is_active(GMnu_CREATURE_WINDOW) ||
        world_inventory_open() || gameplay_cursor_is_over_gui())
        return false;
    return true;
}

/* the Treasury's gem (lb_mode 2): drawn by the view's pass (engine_render.c), from what the last frame worked out */
/* As big and as high as the Library's book and the Workshop's box (the user, 2026-12-16: "the Treasury's inventory
   floating icon is too small. It should be as big and floating as high as the icons from Workshop and Library"; it was
   a third of their width, its middle a quarter of their height over the floor - its size was counted in diamonds'
   widths, 230 map units, not in slabs). Measured at the same view (KFX_WORLD_ROOMICONS): the book about 1.4 slabs
   wide, its middle 1.75 slabs' screen widths over its room's floor middle; the box 1.4 (1.8 with its corners), 1.4. */
#define LG_LIFT 2400                 /* map units over the floor its middle floats at (seen from above, about 1.55 slabs' widths up) */
#define LG_TOP_SLABS 1.65            /* its width on top, in slabs (as wide as the book and the box with its corners; two thirds as tall) */
#define LG_DIAMOND_WIDTH 230.0       /* map units: a diamond's own width (engine_render.c keepsake_mesh_draw) */
#define LG_TOP_SIZE (LG_TOP_SLABS * (double)(COORD_PER_STL * STL_PER_SLB) / LG_DIAMOND_WIDTH) /* in diamonds' widths */
static struct Coord3d lg_pos;
static double lg_size, lg_light;
static int lg_colour;
static TbBool lg_on;

TbBool world_level_float_gem(struct Coord3d *pos, int *colour, double *size, double *light)
{
    if (dm_classic_active() || !lg_on || !lb_shown || (lb_mode != 2))
        return false;
    *pos = lg_pos;
    *colour = lg_colour;
    *size = lg_size;
    *light = lg_light;
    return true;
}

/* Same lift and bob as the book. Scale the user's transparent cross to
 * the projected slab, and use the painted bounds for its hit target. */
static void grave_cross(int sx, int sy, long scale, double ease)
{
    static struct UmHost icon = { .name = "graveyard_cross", .slot = UmSl_LibraryTip };
    static unsigned char *pixels;
    static int w, h;
    static TbBool tried;
    if (!tried)
    {
        tried = true;
        pixels = world_png_rgba_read(prepare_file_path(FGrp_FxData,"ui_icons/HUD/graveyard_cross.png"),&w,&h);
    }
    const unsigned char *px = pixels;
    if (!px) px = um_icon(get_room_kind_stats(RoK_GRAVEYARD)->medsym_sprite_idx,&w,&h);
    if (!px || !h || !w) return;
    /* The initial Heart zoom can put a whole slab across a quarter of the view. */
    const int limit = max(32, MyScreenHeight / 8);
    const int ph = max(14,min((int)(scale * 40 / 32),(int)(limit*(0.3+0.7*ease))));
    const int pw = max(8,ph*w/h);
    const int left = sx-pw/2, top = sy-ph;
    const int pad = max(world_touch_enabled() ? 12 : 5,ph/10);
    lb_x1 = left-pad; lb_x2 = left+pw+pad;
    lb_y1 = top-pad; lb_y2 = sy+pad;
    const int alpha = (int)(255*ease);
    char key[24];
    snprintf(key,sizeof(key),"cross %d",alpha);
    if (um_host_begin(&icon,pw,ph,key))
    {
        const unsigned long start = LbTimerClock();
        ui_image(&icon.canvas,0,0,pw,ph,px,w,h,0);
        if (alpha < 255)
            for (int k = 0; k < pw*ph*4; ++k)
                icon.canvas.px[k] = (unsigned char)(icon.canvas.px[k]*alpha/255);
        um_host_painted(&icon,start);
    }
    um_host_show(&icon,left,top);
}

/* Screen-space light, never a shot or a map reveal. The projected heading
 * follows the keeper's camera and stops at the edge of the world view. */
static void seek_hover(const struct Room *r)
{
    if (!rotpers || room_is_invalid(r) || r->owner != my_player_number || r->kind != RoK_SCAVENGER) return;
    struct Coord3d origin={0};
    origin.x.val=subtile_coord_center(r->central_stl_x);
    origin.y.val=subtile_coord_center(r->central_stl_y);
    origin.z.val=get_floor_height_at(&origin)+COORD_PER_STL*2;
    int32_t x,y;
    if (!map_to_screen(&origin,&x,&y)) return;
    const int left=local_state.engine_window_x, top=local_state.engine_window_y;
    const int right=left+local_state.engine_window_width, bottom=top+local_state.engine_window_height;
    if (!r->bearing.tracking && r->bearing.progress<10000)
    {
        const int width=min(right-left-4,clamp(MyScreenHeight/8,72,240));
        const int height=clamp(MyScreenHeight/90,6,24);
        if (width>8 && bottom-top>height+4)
            lwc_bar(clamp(x-width/2,left+2,right-width-2),clamp(y-height*3,top+2,bottom-height-2),
                width,height,r->bearing.progress,10000);
        return;
    }
    if (!r->bearing.dx && !r->bearing.dy) return;
    struct Coord3d endpoint=origin;
    endpoint.x.val+=(int)r->bearing.dx*STL_PER_SLB*COORD_PER_STL/32767;
    endpoint.y.val+=(int)r->bearing.dy*STL_PER_SLB*COORD_PER_STL/32767;
    int32_t bx,by;
    /* map_to_screen still projects a point just outside the viewport. */
    bx=x;
    by=y;
    map_to_screen(&endpoint,&bx,&by);
    const double len=hypot((double)bx-x,(double)by-y);
    if (len<1) return;
    const double dx=(bx-x)/len,dy=(by-y)/len;
    const double phase=(LbTimerClock()%1450)/1450.0;
    /* Launch just ahead of the bent crown. */
    x+=(int)lround((bx-x)/(double)STL_PER_SLB);
    y+=(int)lround((by-y)/(double)STL_PER_SLB);
    const int reach=min((int)(len*7),MyScreenHeight*2/3);
    const int tail=max(12,reach*2/5);
    const int head=(int)((reach+tail)*phase);
    const double radius=clamp(MyScreenHeight/800.0,0.65,2.75);
    for (int band=3;band>=0;--band)
        for (int i=max(0,head-tail);i<min(reach,head);++i)
        {
            const double f=(double)(head-i)/tail;
            const double ease=4*f*(1-f)*min(1.0, (double)(reach-i)/tail);
            const int lum=(int)((15-4*band)*ease);
            if (lum<=1) continue;
            const int px=x+(int)lround(i*dx), py=y+(int)lround(i*dy);
            const int rad=(int)((band+0.5)*radius*ease);
            if (px-rad>=left && px+rad<right && py-rad>=top && py+rad<bottom)
                LbDrawBox(px-rad,py-rad,2*rad+1,2*rad+1,colours[lum][lum][lum]);
        }
}

void world_seek_test_view(int room)
{
    lw_test_room=room;
    const struct Room *r=room_get(room);
    if (!room_is_invalid(r))
        world_local_camera_to(subtile_coord_center(r->central_stl_x),subtile_coord_center(r->central_stl_y));
}

void world_level_book_draw(void)
{
    if (lw_test_room>0 && room_get(lw_test_room)->kind==RoK_SCAVENGER)
    {
        seek_hover(room_get(lw_test_room));
        return;
    }
    const TbBool hover=lb_may_show();
    if (hover && block_pointed_at_x>=0 && block_pointed_at_y>=0 &&
        block_pointed_at_x<game.map_subtiles_x && block_pointed_at_y<game.map_subtiles_y)
        seek_hover(subtile_room_get(block_pointed_at_x,block_pointed_at_y));
    struct Room *room = hover ? lb_hovered_library() : INVALID_ROOM;
    lg_on = false;
    if (room_is_invalid(room))
    {
        lb_shown = false;
        lb_room = 0;
        return;
    }
    const TbClockMSec now = LbTimerClock();
    if (!lb_shown || (lb_room != room->index))
    {
        lb_since = now;
        lb_room = room->index;
    }
    lb_shown = true;
    lb_mode = max(0, lb_mode_of(room));
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(room->central_stl_x);
    pos.y.val = subtile_coord_center(room->central_stl_y);
    pos.z.val = 0;
    pos.z.val = get_floor_height_at(&pos);
    /* the view's own size: a slab's width on the screen */
    struct Coord3d a = pos, b = pos;
    a.x.val -= COORD_PER_STL * STL_PER_SLB / 2;
    b.x.val += COORD_PER_STL * STL_PER_SLB / 2;
    if (rotpers == NULL) /* (the view not drawn yet: no projection; the first frame after a load) */
    {
        lb_x1 = lb_y1 = lb_x2 = lb_y2 = 0;
        return;
    }
    int32_t ax, ay, bx, by;
    map_to_screen(&a, &ax, &ay);
    map_to_screen(&b, &bx, &by);
    const double slab_px = sqrt((double)(bx - ax) * (bx - ax) + (double)(by - ay) * (by - ay));
    const long top_scale = max(24L, min((long)(slab_px * 1.6), 800L)); /* (32 = the sprite's own pixels: about a slab tall) */
    int32_t fx = 0, fy = 0;
    const TbBool floor_seen = (ri_logged >= 0) && map_to_screen(&pos, &fx, &fy);
    /* the rise: from the floor up, slowing as it arrives, growing from a book's size to its size on top, out of nothing to
       fully seen on arrival; then it floats */
    const long age = (long)(now - lb_since);
    double t = (double)age / LB_RISE_MS;
    if (t > 1.0)
        t = 1.0;
    const double ease = 1.0 - (1.0 - t) * (1.0 - t);
    if (lb_mode == 2)
    {
        /* the Treasury's Keepsakes gem (2026-12-15): the 3D diamond in the keeper's colour, drawn by the view's pass;
           it rises from the floor growing from a third of its size and comes up out of the dark (the models have no
           see-through: it never pops in) */
        lg_pos = pos;
        lg_pos.z.val += (MapCoordDelta)(LG_LIFT * ease);
        lg_size = LG_TOP_SIZE * (0.3 + 0.7 * ease);
        lg_light = 0.12 + 0.88 * ease;
        lg_colour = world_keepsake_player_colour(my_player_number);
        lg_on = true;
        int32_t gx, gy;
        if (!map_to_screen(&lg_pos, &gx, &gy))
        {
            lb_x1 = lb_y1 = lb_x2 = lb_y2 = 0;
            return;
        }
        /* where a click finds it: about the gem's width (it bobs and turns: a little more) */
        const int min_half = world_touch_enabled() ? max(20, MyScreenHeight / 22) : 10;
        const int half = max(min_half, (int)(slab_px * LG_TOP_SLABS * 0.5 * (0.3 + 0.7 * ease)));
        lb_x1 = gx - half;
        lb_x2 = gx + half;
        lb_y1 = gy - half;
        lb_y2 = gy + half;
        if (floor_seen && (t >= 1.0) && !(ri_logged & 4))
        {
            ri_logged |= 4;
            SYNCLOG("World: room icons test: the gem's middle at screen (%d,%d), the room's floor middle (%d,%d), a slab %.1f px",
                (int)gx, (int)gy, (int)fx, (int)fy, slab_px);
        }
        return;
    }
    pos.z.val += (MapCoordDelta)(LB_LIFT * ease);
    long scale = max(8L, (long)((double)top_scale * (LB_START_SIZE + (100 - LB_START_SIZE) * ease) / 100.0));
    if (t >= 1.0)
        pos.z.val += (MapCoordDelta)(28.0 * sin((double)(age - LB_RISE_MS) / 420.0));
    int32_t sx, sy;
    if (!map_to_screen(&pos, &sx, &sy))
    {
        lb_x1 = lb_y1 = lb_x2 = lb_y2 = 0;
        return;
    }
    if (lb_mode == LB_GRAVE)
    {
        grave_cross(sx,sy,scale,ease);
        return;
    }
    /* how much of it is seen, in the steps the renderers have (TRANSPAR4 a third, TRANSPAR8 two thirds, ALPHA_75 three
       quarters: kfx/renderer/DrawState.h; they went 2/3, 1/3, 3/4 before 2026-11-26) */
    TbDrawFlagsMask fade = 0;
    if (t < 0.10)
        fade = (TbDrawFlagsMask)-1; /* not yet */
    else if (t < 0.35)
        fade = Lb_SPRITE_TRANSPAR4;
    else if (t < 0.60)
        fade = Lb_SPRITE_TRANSPAR8;
    else if (t < 0.85)
        fade = Lb_SPRITE_ALPHA_75;
    /* where a click finds it (a little more than the book itself) */
    lb_x1 = sx - (int)(30 * scale / 32);
    lb_x2 = sx + (int)(30 * scale / 32);
    lb_y1 = sy - (int)(60 * scale / 32);
    lb_y2 = sy + (int)(4 * scale / 32);
    if (fade == (TbDrawFlagsMask)-1)
        return;
    /* the Library's book, or the Workshop's trap box (2026-12-01), each with its own frames */
    const unsigned short anim = lb_mode ? LB_BOX_ANIM : LB_ANIM;
    if (lb_mode)
        scale = max(8L, scale * 3 / 5); /* (the crate's picture is larger than the book's) */
    if (floor_seen && (t >= 1.0) && !(ri_logged & (1 << lb_mode)))
    {
        ri_logged |= (1 << lb_mode);
        SYNCLOG("World: room icons test: the %s drawn at screen (%d,%d) scale %ld, the room's floor middle (%d,%d), a slab %.1f px",
            lb_mode ? "trap box" : "book", (int)sx, (int)sy, scale, (int)fx, (int)fy, slab_px);
    }
    const int frames = lb_mode ? max(1, (int)keepersprite_frames(anim)) : LB_FRAMES;
    const int frame = (int)((now / 50) % (unsigned long)frames);
    const TbDrawFlagsMask flg_mem = RendererGetDrawFlags();
    RendererSetDrawFlags(fade);
    RendererSubmitKeeperHandSprite((short)sx, (short)sy, anim, 0, (unsigned char)frame, scale, fade);
    RendererSetDrawFlags(flg_mem);
}

TbBool world_level_book_hovered(void)
{
    if (!world_uses_endless_rules() || !lb_shown || (lb_room <= 0))
        return false;
    const int pmx = GetMouseX(), pmy = GetMouseY();
    return (pmx >= lb_x1) && (pmx < lb_x2) && (pmy >= lb_y1) && (pmy < lb_y2);
}

TbBool world_level_window_inputs(void)
{
    if (!world_uses_endless_rules() || !lb_shown || (lb_room <= 0))
    {
        lb_pressed = false;
        return false;
    }
    const int pmx = GetMouseX(), pmy = GetMouseY();
    const TbBool on_book = (pmx >= lb_x1) && (pmx < lb_x2) && (pmy >= lb_y1) && (pmy < lb_y2);
    if (!on_book)
    {
        lb_pressed = false;
        return false;
    }
    /* Android emits the click on finger-up. Take it while the moving gem is
       still under the tap, including when both edges arrive in one frame. */
    if ((lb_mode == 2 || lb_mode == LB_GRAVE) && left_button_clicked && world_touch_enabled())
    {
        left_button_clicked = left_button_held = left_button_released = 0;
        lb_pressed = false;
        if (lb_mode == LB_GRAVE) lw_open(LB_GRAVE);
        else world_inventory_show();
        return true;
    }
    if (left_button_clicked)
    {
        /* (the press is the book's: the Hand doesn't pick up a researcher behind it) */
        left_button_clicked = 0;
        lb_pressed = true;
        return true;
    }
    if (left_button_released)
    {
        left_button_released = 0;
        left_button_clicked = 0;
        lb_pressed = false;
        if (lb_mode == 2)
            world_inventory_show(); /* (a Treasury's gem: the Keepsakes Inventory, 2026-12-15) */
        else
            lw_open(lb_mode);
        return true;
    }
    return lb_pressed;
}

/******************************************************************************/
/** KFX_WORLD_WORKSHOPTEST=turn (see the file's head). */
static void ww_test_turn(void)
{
    if (ww_test_at == -2)
    {
        const char *v = getenv("KFX_WORLD_WORKSHOPTEST");
        ww_test_at = (v != NULL) ? atol(v) : -1;
        if (ww_test_at >= 0)
            SYNCLOG("World: test switch KFX_WORLD_WORKSHOPTEST=%ld", ww_test_at);
    }
    if ((ww_test_at < 0) || netstate_dedicated())
        return;
    const long t = (long)game.play_gameturn;
    if (t == ww_test_at)
    {
        const struct Thing *heart = get_player_soul_container(my_player_number);
        if (thing_exists(heart))
        {
            const MapSubtlCoord hx = heart->mappos.x.stl.num, hy = heart->mappos.y.stl.num;
            struct Room *room = INVALID_ROOM;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    struct Room *r = place_room(my_player_number, (RoomKind)get_id(room_desc, "WORKSHOP"),
                        hx + (3 + dx) * STL_PER_SLB, hy + dy * STL_PER_SLB);
                    if (!room_is_invalid(r))
                        room = r;
                }
            lw_test_room = room_is_invalid(room) ? 0 : room->index;
            lw_test_room_kept = lw_test_room;
            SYNCLOG("World: workshop window test: a Workshop %s (room %d)", room_is_invalid(room) ? "could not be placed" : "placed",
                lw_test_room);
        }
        /* the traps and doors the keeper's, as the Workshop's research gives them */
        static const char *const traps[4] = {"POISON_GAS", "LIGHTNING", "ALARM", "WORD_OF_POWER"};
        static const char *const doors[5] = {"WOOD", "BRACED", "STEEL", "MAGIC", "SECRET"};
        for (int k = 0; k < 4; k++)
            set_trap_buildable_and_add_to_amount(my_player_number, (ThingModel)get_id(trap_desc, traps[k]), 1, 1);
        for (int k = 0; k < 4; k++) /* (the Secret Door left out: its cell shows the question mark) */
            set_door_buildable_and_add_to_amount(my_player_number, (ThingModel)get_id(door_desc, doors[k]), 1, 1);
    } else if (t == ww_test_at + 60)
    {
        lw_test_room = 0;
        world_workshop_window_show();
    } else if (t == ww_test_at + 100)
        lw_test_hover = 1; /* the Lightning Trap's cell */
    else if (t == ww_test_at + 140)
    {
        lw_test_hover = -1;
        struct GuiButton fake;
        memset(&fake, 0, sizeof(fake));
        fake.content.lval = LW_SPELL_BASE + 2; /* the Iron Door */
        lw_cell_click(&fake);
        SYNCLOG("World: workshop window test: the Workshop levels entry %d", world_workshop_focus(my_player_number));
    } else if (t == ww_test_at + 150)
    {
        struct WorldLevelEntry before = {0}, after = {0};
        lw_entry_of(LW_SPELL_BASE + 2, &before);
        const struct DoorConfigStats *doorst = get_door_model_stats((ThingModel)get_id(door_desc, "STEEL"));
        const long hp0 = (long)world_door_level_health(my_player_number, (int)get_id(door_desc, "STEEL"), doorst->health);
        world_workshop_test_time(my_player_number, 24L * 3600L); /* (more than the top takes) */
        lw_entry_of(LW_SPELL_BASE + 2, &after);
        const long hp1 = (long)world_door_level_health(my_player_number, (int)get_id(door_desc, "STEEL"), doorst->health);
        SYNCLOG("World: workshop window test: after a day at 1x the Iron Door went from level %d to %d (top %d), its health %ld -> %ld; "
            "Lightning Trap damage +%d%%", before.level, after.level, after.top, hp0, hp1,
            world_trap_bonus(my_player_number, (int)get_id(trap_desc, "LIGHTNING"), WTB_DamagePercent));
    } else if (t == ww_test_at + 160)
    {
        lw_test_hover = LW_SPELL_BASE + 2;
        /* the Alarm Trap at its top, set off by a Knight beside the Heart: shown on the map and slowed */
        const int alarm = (int)get_id(trap_desc, "ALARM");
        world_level_focus_packet(my_player_number, 21);
        world_workshop_test_time(my_player_number, 24L * 3600L);
        const struct Thing *heart = get_player_soul_container(my_player_number);
        if (thing_exists(heart) && (alarm > 0))
        {
            struct Coord3d pos = heart->mappos;
            pos.x.val += 6 * COORD_PER_STL * STL_PER_SLB;
            struct Thing *knight = create_creature(&pos, (ThingModel)get_id(creature_desc, "KNIGHT"), PLAYER_GOOD);
            struct Thing *trap = create_trap(&pos, (ThingModel)alarm, my_player_number);
            if (thing_exists(knight) && thing_exists(trap))
            {
                activate_trap(trap, knight);
                const SpellKind spk = (SpellKind)get_id(spell_desc, "SPELL_SLOW");
                SYNCLOG("World: workshop window test: Alarm Trap level %d set off by a Knight: slowed %ld turns, the call reaches %d%% farther",
                    world_trap_level(my_player_number, alarm), (long)get_spell_duration_left_on_thing(knight, spk),
                    world_alarm_reach_percent(my_player_number));
            } else
                SYNCLOG("World: workshop window test: no Knight or Alarm Trap made");
        }
    }
    else if (t == ww_test_at + 200)
    {
        lw_test_hover = -1;
        world_level_window_close();
    }
    else if ((t == ww_test_at + 210) || (t == ww_test_at + 380))
    {
        /* (with a save and a load between them in the test's run: what the save kept) */
        struct WorldLevelEntry iron = {0}, alarm = {0};
        lw_mode = 1;
        lw_entry_of(LW_SPELL_BASE + 2, &iron);
        lw_entry_of(2, &alarm);
        SYNCLOG("World: workshop window test: kept: Iron Door level %d, Alarm Trap level %d, the Workshop's choice %d",
            iron.level, alarm.level, (int)game.world_workshop_researching[my_player_number] - 1);
    }
}

/** KFX_WORLD_LEVELTEST=turn (see the file's head). */
/** KFX_WORLD_ROOMICONS=turn (see the file's head). */
static void ri_test_turn(void)
{
    static long at = -2;
    static int rooms[3];
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_ROOMICONS");
        at = (v != NULL) ? atol(v) : -1;
        if (at >= 0)
        {
            SYNCLOG("World: test switch KFX_WORLD_ROOMICONS=%ld", at);
            ri_logged = 0;
        }
    }
    if ((at < 0) || netstate_dedicated())
        return;
    const long t = (long)game.play_gameturn - at;
    if (t == 0)
    {
        const struct Thing *heart = get_player_soul_container(my_player_number);
        if (!thing_exists(heart))
            return;
        static const char *const kinds[3] = {"RESEARCH", "WORKSHOP", "TREASURE"};
        static const int ox[3] = {4, -4, 0}, oy[3] = {0, 0, 4};
        const MapSubtlCoord hx = heart->mappos.x.stl.num, hy = heart->mappos.y.stl.num;
        for (int k = 0; k < 3; k++)
        {
            rooms[k] = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    struct Room *r = place_room(my_player_number, (RoomKind)get_id(room_desc, kinds[k]),
                        hx + (ox[k] + dx) * STL_PER_SLB, hy + (oy[k] + dy) * STL_PER_SLB);
                    if (!room_is_invalid(r))
                        rooms[k] = r->index;
                }
            SYNCLOG("World: room icons test: a %s %s (room %d)", kinds[k], (rooms[k] > 0) ? "placed" : "could not be placed",
                rooms[k]);
        }
    }
    if ((t >= 0) && (t <= 300) && ((t % 100) == 0))
    {
        lw_test_room = (t < 300) ? rooms[t / 100] : 0;
        SYNCLOG("World: room icons test: the icon of room %d shown", lw_test_room);
    }
}

/* KFX_WORLD_GRAVETEST=T: hover an existing Graveyard, click the actual
 * floating icon and close the panel, without changing the simulation. */
static void grave_test_turn(void)
{
    static long start = -2;
    if (start == -2)
    {
        const char *v = getenv("KFX_WORLD_GRAVETEST");
        start = v ? atol(v) : -1;
    }
    if (start < 0 || netstate_dedicated() || !world_undead_player(my_player_number)) return;
    const long t = (long)game.play_gameturn - start;
    if (t == 0)
    {
        const struct Dungeon *d = get_my_dungeon();
        if (!dungeon_invalid(d)) lw_test_room = d->room_list_start[RoK_GRAVEYARD];
    }
    if (t == 35)
    {
        lw_test_room = 0;
        if (lb_mode != LB_GRAVE || !lb_shown) return;
        const int mouse_x = (lb_x1+lb_x2)/2, mouse_y = (lb_y1+lb_y2)/2;
        LbMouseSetPosition(mouse_x,mouse_y);
        left_button_clicked = 1;
        world_level_window_inputs();
        left_button_released = 1;
        world_level_window_inputs();
        SYNCLOG("Graveyard test: click %d,%d opened %d",mouse_x,mouse_y,(int)world_level_window_open());
    }
    if (t == 50 && world_level_window_open() && lw_mode == LB_GRAVE)
        LbMouseSetPosition(lw_px+(int)(590*lw_u),lw_py+(int)(315*lw_u));
    if (t == 70 && world_level_window_open() && lw_mode == LB_GRAVE)
    {
        lw_close_click(lw_btn[1]);
        SYNCLOG("Graveyard test: closed %d",(int)!world_level_window_open());
    }
}

/* Exercise the same actions as a click on a room, on the local screen.
 * Keep window commands out of the server rule assertions. */
TbBool world_test_classic_windows_closed(void)
{
    world_level_window_show();
    world_workshop_window_show();
    world_keeper_panel_show();
    world_inventory_show();
    return !menu_is_active(GMnu_LEVEL_WINDOW) && !menu_is_active(GMnu_KEEPER_PANEL) &&
        !world_inventory_open() && !world_level_book_hovered();
}

void world_level_window_turn(void)
{
    grave_test_turn();
    ww_test_turn();
    ri_test_turn();
    if (lw_test_at == -2)
    {
        const char *v = getenv("KFX_WORLD_LEVELTEST");
        lw_test_at = (v != NULL) ? atol(v) : -1;
        if (lw_test_at >= 0)
            SYNCLOG("World: test switch KFX_WORLD_LEVELTEST=%ld", lw_test_at);
    }
    if ((lw_test_at < 0) || netstate_dedicated())
        return;
    const long t = (long)game.play_gameturn;
    if (dm_match_active())
    {
        /* Exercise the live client UI without spawning rooms or workers in a streamed match. */
        const long elapsed = t - lw_test_at;
        if (elapsed == 0) world_level_window_show();
        if (elapsed == 30) lw_test_hover = 1;
        if (elapsed == 55) { lw_test_hover = -1; dml_click(lw_btn[3]); }
        if (elapsed == 80) dml_click(lw_btn[DmlNext]);
        if (elapsed == 105) dml_click(lw_btn[DmlTab]);
        if (elapsed == 130) world_workshop_window_show();
        if (elapsed == 155) world_level_window_close();
        return;
    }
    if (t == lw_test_at)
    {
        const struct Thing *heart = get_player_soul_container(my_player_number);
        if (thing_exists(heart))
        {
            const MapSubtlCoord hx = heart->mappos.x.stl.num, hy = heart->mappos.y.stl.num;
            struct Room *room = INVALID_ROOM;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    struct Room *r = place_room(my_player_number, (RoomKind)get_id(room_desc, "RESEARCH"),
                        hx + (3 + dx) * STL_PER_SLB, hy + dy * STL_PER_SLB);
                    if (!room_is_invalid(r))
                        room = r;
                }
            lw_test_room = room_is_invalid(room) ? 0 : room->index;
            lw_test_room_kept = lw_test_room;
            SYNCLOG("World: level window test: a Library %s (room %d)", room_is_invalid(room) ? "could not be placed" : "placed",
                lw_test_room);
        }
    } else if (t == lw_test_at + 60)
    {
        lw_test_room = 0;
        world_level_window_show();
    } else if (t == lw_test_at + 100)
    {
        lw_test_hover = 2; /* the Library's cell */
        /* the Library and the Training Room the keeper's (as books give them), for the choice and the levels */
        set_room_available(my_player_number, (RoomKind)get_id(room_desc, "RESEARCH"), 1, 1);
        set_room_available(my_player_number, (RoomKind)get_id(room_desc, "TRAINING"), 1, 1);
        /* two Warlocks and a Dragon to research in the test Library (1x + 0.2 + 0.2 + 0.5 = 1.9x) */
        static const char *const kinds[3] = {"SORCEROR", "SORCEROR", "DRAGON"};
        const struct Room *lib = room_get(lw_test_room_kept);
        int sent = 0;
        for (int k = 0; (k < 3) && !room_is_invalid(lib); k++)
        {
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(lib->central_stl_x);
            pos.y.val = subtile_coord_center(lib->central_stl_y);
            pos.z.val = 0;
            struct Thing *c = create_creature(&pos, (ThingModel)get_id(creature_desc, kinds[k]), my_player_number);
            if (!thing_exists(c))
                continue;
            move_thing_in_map(c, &pos);
            if (send_creature_to_job_for_player(c, my_player_number, Job_RESEARCH))
                sent++;
        }
        SYNCLOG("World: level window test: %d of 3 researchers sent to the Library", sent);
    } else if (t == lw_test_at + 130)
    {
        int workers = 0;
        const int sp = world_level_speed(my_player_number, 0, &workers);
        SYNCLOG("World: level window test: the Library works at x%d.%02d with %d researching", sp / 100, sp % 100, workers);
    }
    else if (t == lw_test_at + 140)
    {
        lw_test_hover = -1;
        struct WorldLevelEntry e = {0};
        if (lw_entry_of(3, &e))
        {
            struct GuiButton fake;
            memset(&fake, 0, sizeof(fake));
            fake.content.lval = 3;
            lw_cell_click(&fake);
        }
        SYNCLOG("World: level window test: focus %d, creature level cap %d", world_level_focus(my_player_number),
            world_creature_level_cap(my_player_number));
    } else if (t == lw_test_at + 150)
    {
        /* 203 minutes of the Library at 1x: the Training Room levels 2 (58 minutes) and 3 (87), and half of level 4 (116) */
        world_level_test_time(my_player_number, 203 * 60);
        SYNCLOG("World: level window test: after 203 minutes at 1x: focus %d, creature level cap %d",
            world_level_focus(my_player_number), world_creature_level_cap(my_player_number));
    } else if (t == lw_test_at + 160)
        lw_test_hover = 3;
    else if (t == lw_test_at + 200)
    {
        lw_test_hover = -1;
        world_level_window_close();
    }
    /* KFX_WORLD_LEVELOFF (any value): the window's switch clicked off at +180 and on again at +300; every 40 turns from
       +170 to +420 the log says whether the Library levels anything, its research and the treasury (off: research goes
       on, no level work and no fee) */
    if (getenv("KFX_WORLD_LEVELOFF") != NULL)
    {
        const long dt = t - lw_test_at;
        if ((dt == 180) || (dt == 300))
            lw_switch_click(NULL);
        if ((dt >= 170) && (dt <= 420) && (((dt - 170) % 40) == 0))
        {
            const struct Dungeon *dungeon = get_my_dungeon();
            SYNCLOG("World: level window test: +%ld: upgrading %s, leveling job %d, research %ld, treasury %ld", dt,
                world_leveling_on(my_player_number, 0) ? "on" : "off", world_level_focus(my_player_number),
                (long)dungeon->research_progress, (long)dungeon->total_money_owned);
        }
    }
}
