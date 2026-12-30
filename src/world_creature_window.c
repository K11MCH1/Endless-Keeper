/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_creature_window.c
 *     Endless worlds: the creature window.
 * @par Purpose:
 *     The user, 2026-11-14: "let's move the information seen of the 'Information Panel' elsewhere: Build a new UI
 *     window that contains everything the 'Information Panel' shows when clicking on a creature with the
 *     'Information Panel' tool. Same UI design as the World Boss Event ui. Something similar to the screenshot."
 *     (the screenshot: the portrait and the abilities at the left, the statistics in two columns in the middle,
 *     and at the right an "area for new stats, vices, contracts") "Make sure it is all neatly formatted. Text inside
 *     buttons centered, highlights matching the button, text not overflowing, text not cutting out etc.." And, the
 *     same day: "make sure it works for all aspect ratios and resolutions though. Every new ui we have integrated".
 *
 *     The window is a menu in the middle of the view, in the World Boss window's dress (the game's ornate frame, its
 *     lettering for the headings, its button bar). Its left and middle are the Information Panel's own pieces, drawn
 *     by the panel's own code at seven eighths of their size: the portrait, the mood, the level, the name with the
 *     health behind it, the ten abilities with their clocks (the panel showed six a page) and the twenty statistics
 *     (the panel showed ten a page). Its right is the Rap Sheet, drawn by world_misdeeds.c in the game's plain font;
 *     what a keeper can click there are buttons.
 *
 *     Every screen: the game gives a menu one scale (the side panel's), which made this window as high as a 16:9
 *     screen and wider than the view beside the side panel. So the window sets itself out, every frame: it takes the
 *     menus' scale where the whole of it, ornaments and all, fits the view right of the side panel (a 16:9 screen or
 *     wider), and a smaller one where it does not (4:3, 5:4, 16:10); it stands on the view's middle, and its buttons
 *     are put where its own scale has them.
 *
 *     It is open exactly while this player looks at a creature with the Information tool (the player's own state
 *     says so, so nothing has to open or close it by hand): a click on a creature opens it, a click on another
 *     changes it, a right click, the Close button or another tool closes it. The side panel stays on the
 *     Information tab. A creature the player has taken over keeps the panel's pages, as before.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "kfx/renderer/RendererManager.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_creature_window.h"
#include "world_deathmatch.h"
#include "bflib_basics.h"
#include "bflib_guibtns.h"
#include "bflib_mouse.h"
#include "bflib_planar.h"
#include "bflib_sprite.h"
#include "bflib_sprfnt.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "config_creature.h"
#include "config_players.h"
#include "config_strings.h"
#include "creature_control.h"
#include "creature_graphics.h"
#include "custom_sprites.h"
#include "frontend.h"
#include "frontmenu_ingame_tabs.h"
#include "game_legacy.h"
#include "gui_draw.h"
#include "gui_frontbtns.h"
#include "gui_frontmenu.h"
#include "net_state.h"
#include "packets.h"
#include "player_data.h"
#include "player_instances.h"
#include "sprites.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_stats.h"
#include "vidfade.h"
#include "world_misdeeds.h"
#include "world_stream.h"
#include "world_keepsake.h"
#include "world_inventory.h"
#include "world_keeper_panel.h"
#include "world_side_panel.h"
#include "ui_front.h"
#include "config_keeperfx.h"
#include "ui_paint.h"
#include "ui_molten.h"
#include "ui_safe_area.h"
#include "world_touch.h"
#include "creature_instances.h"
#include "local_possession.h"
#include <math.h>
#include "bflib_datetm.h"
#include "kjm_input.h"
#include "world_hellhound.h"
#include "post_inc.h"

/* the Information Panel's own drawing (frontmenu_ingame_tabs.c), used here at other places */
void gui_area_smiley_anger_button(struct GuiButton *gbtn);
void gui_area_experience_button(struct GuiButton *gbtn);
void gui_area_instance_button(struct GuiButton *gbtn);
void maintain_instance(struct GuiButton *gbtn);
void gui_area_stat_button(struct GuiButton *gbtn);

/* The window in its own units. Where there is room a unit is as large as a unit of the side panel (the menus' scale):
   the window is then about as high as the World Boss window, and the panel's pieces stand in it at seven eighths of
   their size (a statistic's box is 60 x 24 on the panel, 52 x 21 here). */
#define CW_W 510
#define CW_H 354
#define CW_TOP 42                               /* where the three parts begin, under the title */
#define CW_FOOT 44                              /* the Close button's strip */
#define CW_PART_H (CW_H - CW_TOP - CW_FOOT)     /* 268 */
#define CW_EDGE 16                              /* from the window's edge to what is in it */
#define CW_PIECES 112                           /* a part of the panel's pieces: two columns of 52, 8 between */
#define CW_LEFT_X CW_EDGE                       /* the portrait and the abilities */
#define CW_MID_X (CW_LEFT_X + CW_PIECES + 16)   /* the statistics */
#define CW_RIGHT_X (CW_MID_X + CW_PIECES + 14)  /* the Rap Sheet */
#define CW_RIGHT_W (CW_W - CW_EDGE - CW_RIGHT_X)
/* The frame's ornaments reach past the window's edge by this much, in its units (the corner pieces: see cw_frame). */
#define CW_ORN_SIDE 34
#define CW_ORN_TOP 14
#define CW_ORN_BOTTOM 30
#define CW_AIR 2                                /* kept free around them */

/******************************************************************************/
/* The lettering.
 *
 * Two fonts. The game's own lettering (data/font2: orange, ornate) is for headings and button words: it reads well
 * large and badly small. Everything else is the game's plain font (data/font1: thin, upright strokes, one colour), in a
 * light colour over a dark shadow - the user, 2026-11-14: "the font for the RAP SHEET is terrible. Should be swapped
 * with something readable".
 *
 * A font's glyphs sit in cells with empty rows above and below the letters, differently in each font, so text is
 * placed by its capitals: the callers give the top of the capitals and their height, and what a font's cell is like
 * is measured from its 'H'. (Placing by the cell made lines touch the buttons under them on a large screen.)
 *
 * The plain font has strokes one pixel wide. Enlarged by a whole number they stay even; at 2.5 times every other
 * stroke is thicker. So a size within reach of a whole multiple (6% up, 20% down) is drawn at that multiple - on a
 * 2560 x 1440 screen the sheet's letters are exactly three times the font, on 1920 x 1080 twice. Smaller than the
 * font itself it loses rows and columns of its letters: who sets text with it asks for its own size at the least
 * (world_window_plain_cap; the Rap Sheet scrolls rather than go below it). */

struct CwFont { const struct TbSpriteSheet *sheet; const unsigned char *key; int cell, top, cap; };
struct CwText { const struct TbSpriteSheet *font; int units, top, cell, cap; TbBool plain, unicode; };

/** Where a font has its capitals: its cell's height, the first row of 'H' that is not empty, and how many it has. */
static void cw_font_rows(const struct TbSpriteSheet *sheet, struct CwFont *out)
{
    static struct CwFont known[4];
    static int next = 0;
    const struct TbSprite *spr = (sheet != NULL) ? LbFontCharSprite(sheet, 'H') : NULL;
    const unsigned char *key = (spr != NULL) ? spr->Data : NULL;
    for (int i = 0; i < 4; i++)
        if ((sheet != NULL) && (known[i].sheet == sheet) && (known[i].key == key))
        {
            *out = known[i];
            return;
        }
    struct CwFont f = {sheet, key, 1, 0, 1};
    if ((key != NULL) && (spr->SWidth > 0) && (spr->SHeight > 0) && (spr->SWidth <= 64) && (spr->SHeight <= 64))
    {
        static unsigned char px[64 * 64];
        int first = -1, last = -1;
        LbSpriteDecode(px, 64, key, spr->SWidth, spr->SHeight);
        for (int y = 0; y < spr->SHeight; y++)
            for (int x = 0; x < spr->SWidth; x++)
                if (px[y * 64 + x] != 0)
                {
                    if (first < 0)
                        first = y;
                    last = y;
                    break;
                }
        f.cell = spr->SHeight;
        f.top = max(first, 0);
        f.cap = (first >= 0) ? last - first + 1 : f.cell;
    } else if (sheet != NULL)
    {
        f.cell = max(LbSprFontCharHeight(sheet, ' '), 1);
        f.cap = max(f.cell * 3 / 4, 1);
    }
    if (sheet != NULL)
    {
        known[next] = f;
        next = (next + 1) % 4;
    }
    *out = f;
}

/* The plain sprite sheet can be missing letters that the heading font has.
 * Mixing its short capitals with isolated Unifont glyphs puts accents below the
 * line. Use a single baseline for the whole translated line, including numbers.
 * Unifont is loaded for every language, but normally selected only for CJK. */
static TbBool cw_use_dbc(const struct TbSpriteSheet *sheet)
{
    if (is_dbc_language(install_info.lang_id))
        return dbc_initialized;
    return install_info.lang_id != Lang_English && install_info.lang_id != Lang_Unset
        && (sheet == font_sprites || install_info.lang_id == Lang_Czech)
        && LbDbcCharWidthM(active_dbcfont, 'H', 16) > 0;
}

static void cw_text_of(const struct CwFont *f, int units, struct CwText *t)
{
    t->font = f->sheet;
    t->plain = false;
    t->units = units;
    t->top = f->top * units / 16;
    t->cell = (f->cell * units + 15) / 16;
    t->cap = max(f->cap * units / 16, 1);
    t->unicode = cw_use_dbc(f->sheet);
    if (t->unicode)
    {
        /* The DBC renderer scales font16 in steps of eight pixels. Its baseline is
         * four pixels below the cell top. Half-width digits need at least 16 units. */
        t->units = max(16, min(64, (t->cap + 4) / 8 * 8));
        t->top = t->units / 4;
        t->cap = t->units;
        t->cell = t->top + t->cap + 2;
    }
}

/** The plain font and its scale for capitals `cap` pixels high (see the comment above). */
static void cw_plain_setup(int cap, struct CwText *t)
{
    struct CwFont f;
    cw_font_rows(font_sprites, &f);
    cap = max(cap, 2);
    int units = max(16 * cap / f.cap, 2); /* (16: the font as it is) */
    if (units > 16)
    {
        const int down = units / 16 * 16, up = down + 16;
        if (units != down)
        {
            if ((up - units) * 16 <= units)
                units = up;
            else if ((units - down) * 5 <= units)
                units = down;
        }
    } else if ((units < 16) && ((16 - units) * 16 <= units))
        units = 16;
    cw_text_of(&f, units, t);
    t->plain = true;
}

/** DBC uses discrete 16-pixel or larger cells even on a small screen. */
int world_window_plain_line_height(int cap)
{
    struct CwText text;
    cw_plain_setup(cap, &text);
    return text.unicode ? max(cap * 17 / 10, text.cap + 3) : cap * 17 / 10;
}

int world_window_plain_cap(void)
{
    struct CwFont f;
    cw_font_rows(font_sprites, &f);
    return max(f.cap, 1);
}

/** The game's lettering for capitals `cap` pixels high. */
static void cw_display_setup(int cap, struct CwText *t)
{
    struct CwFont f;
    cw_font_rows(winfont, &f);
    cw_text_of(&f, max(16 * max(cap, 2) / f.cap, 3), t);
}

/** The gap between two words. The plain font's own space is as wide as its widest letters, which sets a line's words
 *  too far apart to read as a line: four of its pixels are taken (the small plain font's is three: left as it is). */
static int cw_space(const struct CwText *t)
{
    const int own = LbTextCharWidthM(' ', t->units);
    return t->plain ? max(min(own, 4 * t->units / 16), 1) : own;
}

/** Goes through a line word by word: draws each at (x, y) and on (draw), or only adds up the line's width. */
static int cw_text_words(const struct CwText *t, const char *text, TbBool draw, int x, int y, int win_h)
{
    const int space = cw_space(t);
    int wide = 0;
    for (const char *p = text; *p != 0; )
    {
        if (*p == ' ')
        {
            wide += space;
            p++;
            continue;
        }
        char word[WORLD_WINDOW_LINE];
        size_t n = strcspn(p, " ");
        size_t keep = min(n, sizeof(word) - 1);
        while (keep && ((unsigned char)p[keep] & 0xc0) == 0x80)
            --keep;
        memcpy(word, p, keep);
        word[keep] = 0;
        if (draw)
        {
            /* (the text's window reaches to the screen's edge: a line is never broken by the drawing itself) */
            LbTextSetWindow(x + wide, y, max(MyScreenWidth - (x + wide), 1), win_h);
            LbTextDrawResized(0, 0, t->units, word);
        }
        wide += LbTextStringWidthM(word, t->units);
        p += keep ? keep : n;
    }
    return wide;
}

static int cw_text_width(const struct CwText *t, const char *text)
{
    if ((t->font == NULL) || (text == NULL))
        return 0;
    const struct TbSpriteSheet *font_mem = lbFontPtr;
    const TbBool coding = dbc_enabled;
    const TbBool initialized = dbc_initialized;
    dbc_initialized = t->unicode;
    LbTextUseByteCoding(t->unicode);
    LbTextSetFont(t->font);
    const int wide = cw_text_words(t, text, false, 0, 0, 0);
    dbc_initialized = initialized;
    LbTextUseByteCoding(coding);
    LbTextSetFont(font_mem); /* (the menus' own drawing takes the font as it finds it) */
    return wide;
}

/** Draws a line: (x, y) the top left of its capitals' room, w that room's width; colour -1: the font's own. */
static void cw_text_draw(const struct CwText *t, int x, int y, int w, int align, int colour, const char *text)
{
    if ((t->font == NULL) || (text == NULL) || (text[0] == 0))
        return;
    const unsigned long flg_mem = RendererGetDrawFlags();
    const unsigned char col_mem = RendererGetDrawColour();
    const struct TbSpriteSheet *font_mem = lbFontPtr;
    const int wide = cw_text_width(t, text);
    const int tx = (align == 1) ? x + (w - wide) / 2 : (align == 2) ? x + w - wide : x;
    const int ty = y - t->top;
    const int win_h = t->cell + 4;
    const TbBool coding = dbc_enabled;
    const TbBool initialized = dbc_initialized;
    dbc_initialized = t->unicode;
    LbTextUseByteCoding(t->unicode);
    LbTextSetFont(t->font);
    RendererClearDrawFlags(Lb_TEXT_ONE_COLOR | Lb_TEXT_HALIGN_CENTER | Lb_TEXT_HALIGN_RIGHT | Lb_TEXT_HALIGN_LEFT |
        Lb_TEXT_HALIGN_JUSTIFY);
    RendererAddDrawFlags(Lb_TEXT_HALIGN_LEFT);
    if (colour >= 0)
    {
        const int shadow = max((t->units + 16) / 32, 1);
        RendererAddDrawFlags(Lb_TEXT_ONE_COLOR);
        RendererSetDrawColour(colours[1][1][0]);
        cw_text_words(t, text, true, tx + shadow, ty + shadow, win_h);
        RendererSetDrawColour((unsigned char)colour);
    }
    cw_text_words(t, text, true, tx, ty, win_h);
    LbTextSetWindow(0, 0, MyScreenWidth, MyScreenHeight);
    dbc_initialized = initialized;
    LbTextUseByteCoding(coding);
    LbTextSetFont(font_mem);
    RendererSetDrawColour(col_mem);
    RendererSetDrawFlags(flg_mem);
}

unsigned char world_window_ink(int ink)
{
    switch (ink)
    {
    case WwI_Dim:
        return colours[12][10][7];
    case WwI_Gold:
        return colours[15][12][3];
    case WwI_Rule:
        return colours[6][5][2];
    case WwI_Green: /* (a vice's rank, 2026-12-12) */
        return colours[4][15][4];
    default:
        return colours[15][14][11];
    }
}

void world_window_plain(int x, int y, int w, int cap, int align, unsigned char colour, const char *text)
{
    if (uf_plain(x, y, w, cap, align, colour, text)) /* (the Molten window records it: ui_front.c) */
        return;
    struct CwText t;
    cw_plain_setup(cap, &t);
    int wide = cw_text_width(&t, text);
    for (int tries = 0; (wide > w) && (w > 4) && (t.cap > 2) && (tries < 8); tries++)
    {
        /* too long for its room: smaller letters, on the same middle line */
        cw_plain_setup(max(min(t.cap * w / wide, t.cap - 1), 2), &t);
        wide = cw_text_width(&t, text);
    }
    cw_text_draw(&t, x, y + (cap - t.cap) / 2, w, align, colour, text);
}

int world_window_plain_width(const char *text, int cap)
{
    struct CwText t;
    cw_plain_setup(cap, &t);
    return cw_text_width(&t, text);
}

int world_window_plain_wrap(const char *text, int cap, int w, char lines[][WORLD_WINDOW_LINE], int max_lines)
{
    struct CwText t;
    cw_plain_setup(cap, &t);
    int n = 0;
    const char *p = text;
    while ((*p != 0) && (n < max_lines))
    {
        while (*p == ' ')
            p++;
        if (*p == 0)
            break;
        size_t take = strlen(p);
        if ((n < max_lines - 1) && (cw_text_width(&t, p) > w))
        {
            /* as many whole words as the room holds (one at the least) */
            char buf[WORLD_WINDOW_LINE];
            size_t best = 0;
            for (size_t i = 1; (i <= strlen(p)) && (i < sizeof(buf)); i++)
            {
                if ((p[i] != ' ') && (p[i] != 0))
                    continue;
                memcpy(buf, p, i);
                buf[i] = 0;
                if ((best > 0) && (cw_text_width(&t, buf) > w))
                    break;
                best = i;
            }
            if (best > 0)
                take = best;
        }
        if (take >= WORLD_WINDOW_LINE || (n < max_lines - 1 && cw_text_width(&t, p) > w && !memchr(p, ' ', take)))
        {
            /* A single CJK word may span several rows. */
            char buf[WORLD_WINDOW_LINE];
            size_t best = 0;
            for (size_t i = 1; i <= take && i < sizeof(buf); ++i)
            {
                if (((unsigned char)p[i] & 0xc0) == 0x80)
                    continue;
                memcpy(buf, p, i);
                buf[i] = 0;
                if (best && cw_text_width(&t, buf) > w)
                    break;
                best = i;
            }
            take = best ? best : 1;
        }
        memcpy(lines[n], p, take);
        lines[n][take] = 0;
        n++;
        p += take;
    }
    return n;
}

/* The translucent message frame alone lets bright icons show through text. */
void world_window_tip_frame(int x, int y, int w, int h, int cap)
{
    const unsigned short flags = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    const int inset = max(1, cap / 2);
    LbDrawBox(x + inset, y, w - 2*inset, h, colours[0][0][0]);
    LbDrawBox(x, y + inset, w, h - 2*inset, colours[0][0][0]);
    draw_round_slab64k(x, y, max(8, cap), w, h, ROUNDSLAB64K_DARKER);
    RendererSetDrawFlags(flags);
}

void world_window_tip(int x, int y, const char *text)
{
    char rows[24][WORLD_WINDOW_LINE];
    const int sw = world_touch_tip_edge() - ui_safe_left, sh = ui_safe_bottom_edge() - ui_safe_top;
    const int cap = max(world_window_plain_cap(), min(sh / 36, scale_ui_value(10)));
    const int pad = max(6, cap), line = cap * 17 / 10;
    int width = min(sw - 12, max(260, 34 * cap));
    const int n = world_window_plain_wrap(text, cap, width - 2 * pad, rows, min(24, (sh - 2*pad - 12) / line));
    if (n <= 0)
        return;
    if (n == 1)
        width = min(width, world_window_plain_width(rows[0], cap) + 2 * pad);
    const int height = n * line + 2 * pad;
    x = max(ui_safe_left + 6, min(x, ui_safe_left + sw - width - 6));
    y = max(ui_safe_top + 6, min(y + pad / 2, ui_safe_top + sh - height - 6));
    const unsigned short flags = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    world_window_tip_frame(x, y, width, height, cap);
    for (int i = 0; i < n; ++i)
        world_window_plain(x + pad, y + pad + i * line, width - 2 * pad, cap, 0, world_window_ink(WwI_Bright), rows[i]);
    RendererSetDrawFlags(flags);
}

void world_window_display(int x, int y, int w, int cap, int align, const char *text)
{
    if (uf_on())
    {
        /* (the Molten window records it, in the room the game's lettering takes: the Rap Sheet's rules stop at its ends) */
        const int wide = min(world_window_display_width(text, cap), w);
        const int at = (align == 1) ? x + (w - wide) / 2 : ((align == 2) ? x + w - wide : x);
        if (uf_heading(at, y, wide, cap, 1, text))
            return;
    }
    struct CwText t;
    cw_display_setup(cap, &t);
    int wide = cw_text_width(&t, text);
    for (int tries = 0; (wide > w) && (w > 4) && (t.cap > 2) && (tries < 8); tries++)
    {
        cw_display_setup(max(min(t.cap * w / wide, t.cap - 1), 2), &t);
        wide = cw_text_width(&t, text);
    }
    cw_text_draw(&t, x, y + (cap - t.cap) / 2, w, align, -1, text);
}

int world_window_display_width(const char *text, int cap)
{
    struct CwText t;
    cw_display_setup(cap, &t);
    return cw_text_width(&t, text);
}

/******************************************************************************/
/* The window */

static int cw_upp = 16; /* the window's scale as set out last: pixels a unit, times 16 */

/** The creature the Information tool shows. */
static struct Thing *cw_thing(void)
{
    struct Thing *thing = thing_get(get_user_state(get_displayed_user())->controlled_thing_idx);
    if (!thing_exists(thing) || (thing->class_id != TCls_Creature))
        return INVALID_THING;
    return thing;
}

TbBool world_creature_window_used(void)
{
    return world_uses_endless_rules() && !netstate_dedicated();
}

TbBool world_creature_window_open(void)
{
    return world_creature_window_used() && menu_is_active(GMnu_CREATURE_WINDOW);
}

int world_creature_window_panel_menu(int menu)
{
    /* (asked where the Information tool shows a creature; a creature the player has taken over is shown elsewhere and
       keeps the panel's pages) */
    return world_creature_window_used() ? GMnu_QUERY : menu;
}

/** Sets the window out on the screen as it is now: its scale, its place, and its buttons' places. */
static void cwc_right(struct GuiMenu *gmnu, struct Thing *thing, TbBool draw);
static void cw_place(struct GuiMenu *gmnu)
{
    int view_x = local_state.engine_window_x, view_y = local_state.engine_window_y;
    int view_w = local_state.engine_window_width, view_h = local_state.engine_window_height;
    if ((view_w <= 0) || (view_h <= 0) || (view_x + view_w > MyScreenWidth) || (view_y + view_h > MyScreenHeight))
    {
        view_x = 0;
        view_y = 0;
        view_w = MyScreenWidth;
        view_h = MyScreenHeight;
    }
    view_w = min(view_x + view_w, ui_safe_right_edge()) - max(view_x, ui_safe_left);
    view_h = min(view_y + view_h, ui_safe_bottom_edge()) - max(view_y, ui_safe_top);
    view_x = max(view_x, ui_safe_left);
    view_y = max(view_y, ui_safe_top);
    /* A narrow playfield may leave too little room beside the HUD for three columns. */
    if (view_w < view_h * 3 / 2)
    {
        view_x = ui_safe_left;
        view_w = ui_safe_right_edge() - view_x;
    }
    /* the menus' own scale (create_menu), or as much of it as lets the window and its ornaments into the view */
    int upp = min((int)units_per_pixel, (int)units_per_pixel_min * 16 / 10);
    upp = max(upp, min(16, view_h * 16 / 402));
    upp = max(upp, view_h * 16 / 520);
    upp = min(upp, view_w * 16 / (CW_W + 2 * (CW_ORN_SIDE + CW_AIR)));
    upp = min(upp, view_h * 16 / (CW_H + CW_ORN_TOP + CW_ORN_BOTTOM + 2 * CW_AIR));
    upp = max(upp, 4);
    cw_upp = upp;
    gmnu->width = CW_W * upp / 16;
    gmnu->height = CW_H * upp / 16;
    gmnu->pos_x = view_x + (view_w - gmnu->width) / 2;
    gmnu->pos_y = view_y + (view_h - gmnu->height - (CW_ORN_TOP + CW_ORN_BOTTOM) * upp / 16) / 2 + CW_ORN_TOP * upp / 16;
    /* its buttons are in the pool in the table's order (each took the first free place when the menu was made) */
    int n = 0;
    for (int i = 0; (i < ACTIVE_BUTTONS_COUNT) && (gmnu->buttons != NULL); i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->gmenu_idx != gmnu->number))
            continue;
        const struct GuiButtonInit *init = &gmnu->buttons[n];
        if (init->gbtype == -1)
            break;
        n++;
        if (init->width == 0)
            continue; /* (a button of the Rap Sheet: the sheet's drawing says where it is) */
        gbtn->scr_pos_x = gmnu->pos_x + init->scr_pos_x * upp / 16;
        gbtn->scr_pos_y = gmnu->pos_y + init->scr_pos_y * upp / 16;
        gbtn->pos_x = gbtn->scr_pos_x;
        gbtn->pos_y = gbtn->scr_pos_y;
        gbtn->width = init->width * upp / 16;
        gbtn->height = init->height * upp / 16;
    }
    struct Thing *thing = cw_thing();
    if (!thing_is_invalid(thing))
        cwc_right(gmnu, thing, false);
}

static void cwm_place(struct GuiMenu *gmnu);
static void cwm_tab_reset(void);
static void cwm_tab_for(const struct Thing *thing);

/* test switch KFX_KEEPSAKE_WEAR=T,n (this machine; screenshots): from turn T, while the window shows one of this keeper's
   creatures, the Inventory's first gem is sent for its first empty open slot every 10 turns, n times, as the
   Attunement page's Slot sends it (world_keepsake_send_slot: one packet a turn) */
static void cwm_wear_test(void)
{
    static int at = -2, n = 0;
    if (at == -2)
    {
        const char *e = getenv("KFX_KEEPSAKE_WEAR");
        at = -1;
        if ((e == NULL) || (sscanf(e, "%d,%d", &at, &n) < 2))
            at = -1;
    }
    if ((at < 0) || (n <= 0) || (game.play_gameturn < (GameTurn)at) || ((int)my_player_number >= PLAYERS_MAX))
        return;
    struct Thing *thing = world_creature_window_thing();
    if (thing_is_invalid(thing) || !is_my_player_number(thing->owner))
        return;
    const struct WorldKeepsakeSet *s = world_keepsake_set_of(thing);
    int k = 0;
    while ((k < world_keepsake_creature_slots(thing)) && (s != NULL) && (s->gem[k].id != 0))
        k++;
    int i = 0;
    while ((i < WKS_SLOTS) && (game.world_keepsakes[my_player_number][i].id == 0))
        i++;
    if ((k >= world_keepsake_creature_slots(thing)) || (i >= WKS_SLOTS))
    {
        at = -1;
        return;
    }
    world_keepsake_send_slot(i, thing, k);
    SYNCLOG("Keepsakes test: gem %u sent for %s index %d's slot %d", (unsigned)game.world_keepsakes[my_player_number][i].id,
        thing_model_name(thing), (int)thing->index, k + 1);
    n--;
    at = (int)game.play_gameturn + 10;
}

void world_creature_window_turn(void)
{
    if (!world_creature_window_used())
        return;
    cwm_wear_test();
    const struct UserState *ustate = get_local_user_state();
    if (user_state_invalid(ustate))
        return;
    /* looking at a creature (PSt_CreatrInfo), or on the way from one creature to the next (the query's own step) */
    const TbBool looking = (ustate->work_state == PSt_CreatrInfo) || (ustate->work_state == PSt_CreatrInfoAll) ||
        (((ustate->work_state == PSt_CreatrQuery) || (ustate->work_state == PSt_QueryAll)) &&
        (ustate->instance_num == PI_QueryCrtr) && menu_is_active(GMnu_CREATURE_WINDOW));
    const TbBool seen = looking && !thing_is_invalid(cw_thing());
    if (seen && (menu_is_active(GMnu_CREATURE_QUERY1) || menu_is_active(GMnu_CREATURE_QUERY2) || menu_is_active(GMnu_CREATURE_QUERY3) ||
        menu_is_active(GMnu_CREATURE_QUERY4) || menu_is_active(GMnu_CREATURE_QUERY5)))
    {
        /* (a page of the Information Panel came up some other way: the window has what it had) */
        turn_off_menu(GMnu_CREATURE_QUERY1);
        turn_off_menu(GMnu_CREATURE_QUERY2);
        turn_off_menu(GMnu_CREATURE_QUERY3);
        turn_off_menu(GMnu_CREATURE_QUERY4);
        turn_off_menu(GMnu_CREATURE_QUERY5);
        initialise_tab_tags_and_menu(GMnu_QUERY);
        turn_on_menu(GMnu_QUERY);
    }
    /* (not while the World Boss window is up: one window in the middle of the view at a time; it is back when that
       one closes, if the creature is still looked at) */
    const TbBool want = seen && !menu_is_active(GMnu_WORLD_BOSS_PICK);
    if (want)
    {
        if (!menu_is_active(GMnu_CREATURE_WINDOW))
        {
            cwm_tab_reset(); /* (opened anew: its first tab) */
            cwm_tab_for(cw_thing());
            turn_on_menu(GMnu_CREATURE_WINDOW);
            const MenuNumber num = menu_id_to_number(GMnu_CREATURE_WINDOW);
            if (num >= 0) /* (at once: the mouse is tested against the buttons before the first frame) */
            {
                if (window_style != WinStyle_Classic)
                    cwm_place(get_active_menu(num));
                else
                    cw_place(get_active_menu(num));
            }
        }
    } else if (menu_is_active(GMnu_CREATURE_WINDOW))
        turn_off_menu(GMnu_CREATURE_WINDOW);
}

static const char *cw_kind_name(ThingModel model)
{
    const struct CreatureModelConfig *crconf = creature_stats_get(model);
    const char *name = (crconf != NULL) ? get_string(crconf->namestr_idx) : NULL;
    return ((name != NULL) && (name[0] != 0)) ? name : creature_code_name(model);
}

/** The game's ornate frame (draw_ornate_slab64k) at the window's own scale: the game's draws its ornaments at the
 *  screen's scale whatever the window's, so on a narrow view they would stand a size too large around a smaller
 *  window, and over the side panel. */
static void cw_frame(int pos_x, int pos_y, int width, int height, int upp)
{
#define F(v) ((v) * upp / 16)
    draw_slab64k_background(pos_x, pos_y, width, height);
    const struct TbSprite *spr = get_button_sprite(GBS_parchment_map_frame_deco_a_tl);
    if ((spr == NULL) || (spr->SWidth == 0))
        return;
    const int su = max((2048 / spr->SWidth) * upp / 16, 1);
    const int step = max(F(32), 1);
    for (int i = F(10); i < width - F(12); i += step)
    {
        LbSpriteDrawResized(pos_x + i, pos_y - F(4), su, get_button_sprite(GBS_borders_frame_thin_tc));
        LbSpriteDrawResized(pos_x + i, pos_y + height, su, get_button_sprite(GBS_borders_frame_thin_bc));
    }
    for (int i = F(10); i < height - F(16); i += step)
    {
        LbSpriteDrawResized(pos_x - F(4), pos_y + i, su, get_button_sprite(GBS_borders_frame_thin_ml));
        LbSpriteDrawResized(pos_x + width, pos_y + i, su, get_button_sprite(GBS_borders_frame_thin_mr));
    }
    LbSpriteDrawResized(pos_x - F(4), pos_y - F(4), su, get_button_sprite(GBS_borders_frame_thin_tl));
    LbSpriteDrawResized(pos_x + width - F(28), pos_y - F(4), su, get_button_sprite(GBS_borders_frame_thin_tr));
    LbSpriteDrawResized(pos_x - F(4), pos_y + height - F(28), su, get_button_sprite(GBS_borders_frame_thin_bl));
    LbSpriteDrawResized(pos_x + width - F(28), pos_y + height - F(28), su, get_button_sprite(GBS_borders_frame_thin_br));
    LbSpriteDrawResized(pos_x - F(32), pos_y - F(14), su, get_button_sprite(GBS_parchment_map_frame_deco_a_tl));
    LbSpriteDrawResized(pos_x - F(34), pos_y + height - F(78), su, get_button_sprite(GBS_parchment_map_frame_deco_a_bl));
    RendererAddDrawFlags(Lb_SPRITE_FLIP_HORIZ);
    LbSpriteDrawResized(pos_x + width - F(96), pos_y - F(14), su, get_button_sprite(GBS_parchment_map_frame_deco_a_tl));
    LbSpriteDrawResized(pos_x + width - F(92), pos_y + height - F(78), su, get_button_sprite(GBS_parchment_map_frame_deco_a_bl));
    RendererClearDrawFlags(Lb_SPRITE_FLIP_HORIZ);
#undef F
}

void world_window_frame(int pos_x, int pos_y, int width, int height, int upp)
{
    cw_frame(pos_x, pos_y, width, height, upp);
}

/** The window's own drawing, under its buttons: the frame, the title, the portrait, the name with the health behind
 *  it, and the Rap Sheet's text. */
static void cwc_background(struct GuiMenu *gmnu)
{
    cw_place(gmnu);
    const int upp = cw_upp;
#define U(v) ((v) * upp / 16)
    const int gx = gmnu->pos_x, gy = gmnu->pos_y;
    cw_frame(gx, gy, gmnu->width, gmnu->height, upp);
    struct Thing *thing = cw_thing();
    if (thing_is_invalid(thing))
        return;
    /* the title: the creature's kind, its capitals 14 high on the middle of the strip above the parts */
    world_window_display(gx + U(24), gy + U(15), gmnu->width - U(48), U(14), 1, cw_kind_name(thing->model));
    /* thin lines between the three parts */
    const TbPixel line = world_window_ink(WwI_Rule);
    const int lw = max((upp + 8) / 32, 1);
    LbDrawBox(gx + U(CW_MID_X - 9), gy + U(CW_TOP + 2), lw, U(CW_PART_H - 2), line);
    LbDrawBox(gx + U(CW_RIGHT_X - 7), gy + U(CW_TOP + 2), lw, U(CW_PART_H - 2), line);
    /* the portrait in its frame, as the panel's first page has it (their sizes: shares of a panel's width) */
    {
        const int pp = U(115);
        const int px0 = gx + U(CW_LEFT_X), py0 = gy + U(CW_TOP + 10);
        if (thing->ccontrol_idx > 0)
        {
            const long spr_idx = get_creature_model_graphics(thing->model, CGI_QuerySymbol);
            if (spr_idx > 0)
            {
                const struct TbSprite *spr = get_button_sprite_for_player(spr_idx, thing->owner);
                if ((spr != NULL) && (spr->SWidth > 0))
                    LbSpriteDrawResized(px0 + 12 * pp / 140, py0 + 12 * pp / 140, (pp * 35 / 100) * 16 / spr->SWidth, spr);
            }
        }
        const struct TbSprite *spr = get_panel_sprite(GPS_rpanel_frame_double_hex_med);
        if ((spr != NULL) && (spr->SWidth > 0))
            draw_gui_panel_sprite_left(px0, py0, (pp * 52 / 100) * 16 / spr->SWidth, GPS_rpanel_frame_double_hex_med);
    }
    /* the name bar: the health behind the name (what is lost is black, from the right), the name on its middle */
    {
        const int pn = U(118);
        const int nx = gx + U(CW_LEFT_X), ny = gy + U(CW_TOP + 82);
        const struct TbSprite *spr = get_panel_sprite(GPS_rpanel_bar_long_full);
        if ((spr != NULL) && (spr->SWidth > 0))
            draw_gui_panel_sprite_left(nx, ny, (pn * 95 / 100) * 16 / spr->SWidth, GPS_rpanel_bar_long_full);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!creature_control_invalid(cctrl) && (cctrl->max_health > 0))
        {
            const HitPoints now = max((HitPoints)0, min(thing->health, cctrl->max_health));
            long lost = 126 - 2 * (63 * (long)now / cctrl->max_health);
            lost = max(0L, min(lost, 126L));
            LbDrawBox(nx + ((128 - lost) * pn + 70) / 140, ny + (4 * pn + 70) / 140, (lost * pn + 70) / 140, (14 * pn + 70) / 140,
                colours[0][0][0]);
        }
        /* (the bar's inside is 14 of the panel's units high, 4 below its top; the pencil stands at its right end) */
        const int cap = 11 * pn / 140;
        /* (the names rule: the name its keeper gave it, from level 10; else its kind - never a made-up name) */
        const char *given = world_misdeeds_shown_name(thing);
        world_window_display(nx + 6 * pn / 140, ny + 4 * pn / 140 + (14 * pn / 140 - cap) / 2, 104 * pn / 140, cap, 1,
            (given != NULL) ? given : cw_kind_name(thing->model));
    }
    cwc_right(gmnu, thing, true);
#undef U
}

/******************************************************************************/
/* The Molten look (WINDOW_STYLE=MODERN; the user, 2026-11-26: "Also modernize the Creatures query panel"): the window
   in the launcher's design, as the Keeper panel - dark glass, rounded cards, TrueType faces - painted in true colour.
   Its left and middle are painted here from the creature itself (the portrait, the mood, the level and its bar, the
   name over the health, the ten abilities with their clocks, the twenty statistics); its right is the Rap Sheet, drawn
   by world_misdeeds.c as before while ui_front.c records its words, headings and stone buttons for this canvas. The
   game's buttons stay the window's: they are moved where the cards are, so tooltips and clicks work as before. */

long anger_get_creature_highest_anger_type_and_byte_percentage(struct Thing *creatng, int32_t *out_angr_typ, int32_t *out_angr_prct);

#define CWM_HELP_W 68.0f
#define CWM_W (960.0f + CWM_HELP_W)
#define CWM_H 668.0f
#define CWM_E 28.0f                     /* the inner margin */
#define CWM_TOP 70.0f                   /* the rule under the title */
#define CWM_LEFT_X CWM_E                /* the portrait, the name, the abilities */
#define CWM_LEFT_W 268.0f
#define CWM_MID_X (CWM_LEFT_X + CWM_LEFT_W + 28.0f) /* the statistics */
#define CWM_MID_W 244.0f
#define CWM_RIGHT_X (CWM_MID_X + CWM_MID_W + 28.0f) /* the Rap Sheet */
#define CWM_RIGHT_W (CWM_W - CWM_E - CWM_RIGHT_X)
#define CWM_FOOT 76.0f                  /* the Close button's strip */
/* the right part's tabs (2026-12-15): the Rap Sheet and Attunement (the gems it wears) */
#define CWM_TAB_Y (CWM_TOP + 14.0f)
#define CWM_TAB_H 36.0f
#define CWM_PAGE_Y (CWM_TAB_Y + CWM_TAB_H + 10.0f)
#define CWM_PAGE_H (CWM_H - CWM_FOOT - 12.0f - CWM_PAGE_Y)
#define CWM_ATT_ROW_Y (CWM_PAGE_Y + 30.0f) /* Attunement's slots: a column, each its gem's effects beside it */
#define CWM_ATT_ROW_H 86.0f
#define CWM_ATT_ROW_G 6.0f
#define CWM_ATT_WARN_Y (CWM_ATT_ROW_Y + 4.0f * CWM_ATT_ROW_H + 3.0f * CWM_ATT_ROW_G + 8.0f)

struct DmExperience dm_experience(const struct Thing *thing)
{
    struct DmExperience info = {0};
    const struct CreatureControl *ctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(ctrl))
        return info;
    const int current = ctrl->exp_level + 1;
    const int maximum = creature_levels_count(thing);
    const int limit = min(maximum, (int)creature_level_cap(thing));
    const TbBool es = install_info.lang_id == Lang_Spanish;
    snprintf(info.level, sizeof(info.level), "%s %d/%d", es ? "Nv." : "Lv.", current, maximum);
    info.capped = !creature_can_gain_experience(thing);
    if (info.capped)
    {
        if (current >= maximum)
            snprintf(info.detail, sizeof(info.detail), "MAX");
        else
            snprintf(info.detail, sizeof(info.detail), "%s %d", es ? "Tope" : "Cap", limit);
    }
    else
    {
        /* Experience uses eight fractional bits. Round the remaining cost up. */
        const int64_t need = (int64_t)creature_thing_exp_to_next_level(thing) * 256;
        const long left = (long)((max(0LL, need - ctrl->exp_points) + 255) / 256);
        snprintf(info.detail, sizeof(info.detail), es ? "Faltan %ld XP" : "%ld XP left", left);
    }
    return info;
}

/* the buttons of the table, by their place in it */
enum CwmButton { CwmB_Ground = 0, CwmB_Mood, CwmB_Level, CwmB_Name, CwmB_Pencil, CwmB_Ability0, CwmB_Stat0 = CwmB_Ability0 + 10,
    CwmB_Sheet0 = CwmB_Stat0 + 20, CwmB_Close = CwmB_Sheet0 + 11, CwmB_Tab0, CwmB_Tab1, CwmB_Gem0,
    CwmB_Reincarnate = CwmB_Gem0 + WKS_WORN_SLOTS, CwmB_ReincarnateHelp, CwmB_Count };
enum CwmTab { CwmT_Sheet = 0, CwmT_Attunement };

static struct {
    float u;
    int px, py, pw, ph;                 /* the window on the screen */
    int margin;                         /* room round it on the canvas for its shadow */
} cwm;
static struct GuiButton *cwm_btn[CwmB_Count];
static struct UmHost cwm_host;
static TbBool cwm_recording;
/* where the player dragged it by its title strip, from the safe area's middle (as the Keeper panel: the user,
   2026-11-26, "make every new panel in-game draggable") */
static int cwm_off_x, cwm_off_y;
static int cwm_grab_mx, cwm_grab_my, cwm_grab_x, cwm_grab_y;
static TbBool cwm_dragging, cwm_was_down;
/* the right part's tab: the Rap Sheet each time a creature is looked at (the user: "The "Rap Sheet" tab will be opened by
   default when Player uses the Query tool on a creature") */
static int cwm_tab = CwmT_Sheet;
static ThingIndex cwm_tab_thing;
static GameTurn cwm_tab_born;

/** The tab a creature is first shown on: the Rap Sheet (test switch KFX_CREATURE_TAB=1: Attunement, for screenshots). */
/* test switch KFX_CREATURE_TAB="1[,k]" (this machine; screenshots): the window opens on Attunement; slot k (1-4) is drawn
   as if the mouse were over it */
static int cwm_test_hover = -1;
static int cwm_first_tab(void)
{
    static int first = -1;
    if (first < 0)
    {
        const char *e = getenv("KFX_CREATURE_TAB");
        first = ((e != NULL) && (atoi(e) == 1)) ? CwmT_Attunement : CwmT_Sheet;
        const char *comma = (e != NULL) ? strchr(e, ',') : NULL;
        cwm_test_hover = (comma != NULL) ? atoi(comma + 1) - 1 : -1;
    }
    return first;
}

static void cwm_tab_reset(void)
{
    cwm_tab_thing = 0;
    cwm_tab_born = 0;
}

/** A new creature looked at (or the window opened anew): its first tab. */
static void cwm_tab_for(const struct Thing *thing)
{
    if ((thing->index == cwm_tab_thing) && (thing->creation_turn == cwm_tab_born))
        return;
    cwm_tab_thing = thing->index;
    cwm_tab_born = thing->creation_turn;
    cwm_tab = cwm_first_tab();
}

static TbBool cwm_modern(void)
{
    return (window_style != WinStyle_Classic);
}

struct CwmRect { float x, y, w, h; };

static struct CwmRect cwm_rect(int b)
{
    struct CwmRect r = {0, 0, 0, 0};
    if (b == CwmB_Ground)
        r = (struct CwmRect){0, 0, CWM_W, CWM_H};
    else if (b == CwmB_Mood)
        r = (struct CwmRect){CWM_LEFT_X + 144.0f, CWM_TOP + 18.0f, 124.0f, 54.0f};
    else if (b == CwmB_Level)
        r = (struct CwmRect){CWM_LEFT_X + 144.0f, CWM_TOP + 82.0f, 124.0f, 62.0f};
    else if (b == CwmB_Name)
        r = (struct CwmRect){CWM_LEFT_X, CWM_TOP + 160.0f, CWM_LEFT_W - 44.0f, 40.0f};
    else if (b == CwmB_Pencil)
        r = (struct CwmRect){CWM_LEFT_X + CWM_LEFT_W - 38.0f, CWM_TOP + 162.0f, 36.0f, 36.0f};
    else if ((b >= CwmB_Ability0) && (b < CwmB_Ability0 + 10))
    {
        const int k = b - CwmB_Ability0;
        r = (struct CwmRect){CWM_LEFT_X + (float)(k % 2) * 140.0f, CWM_TOP + 218.0f + (float)(k / 2) * 62.0f, 128.0f, 54.0f};
    }
    else if ((b >= CwmB_Stat0) && (b < CwmB_Stat0 + 20))
    {
        const int k = b - CwmB_Stat0;
        r = (struct CwmRect){CWM_MID_X + (float)(k % 2) * 126.0f, CWM_TOP + 18.0f + (float)(k / 2) * 50.0f, 118.0f, 44.0f};
    }
    else if (b == CwmB_Close)
        r = (struct CwmRect){CWM_W - CWM_E - 200.0f, CWM_H - CWM_FOOT + 16.0f, 200.0f, 46.0f};
    else if (b == CwmB_Reincarnate)
        r = (struct CwmRect){CWM_E, CWM_H - CWM_FOOT + 16.0f, 256.0f, 46.0f};
    else if (b == CwmB_ReincarnateHelp)
        r = (struct CwmRect){CWM_E + 270.0f, CWM_H - CWM_FOOT + 19.0f, 40.0f, 40.0f};
    else if ((b == CwmB_Tab0) || (b == CwmB_Tab1))
    {
        const float tw = (CWM_RIGHT_W - 8.0f) * 0.5f;
        r = (struct CwmRect){CWM_RIGHT_X + (float)(b - CwmB_Tab0) * (tw + 8.0f), CWM_TAB_Y, tw, CWM_TAB_H};
    }
    else if ((b >= CwmB_Gem0) && (b < CwmB_Gem0 + WKS_WORN_SLOTS))
    {
        const int k = b - CwmB_Gem0;
        r = (struct CwmRect){CWM_RIGHT_X, CWM_ATT_ROW_Y + (float)k * (CWM_ATT_ROW_H + CWM_ATT_ROW_G), CWM_RIGHT_W, CWM_ATT_ROW_H};
    }
    return r;
}

/** The window's scale and place (as the Keeper panel: the middle of the safe area; on a computer no larger than the
 *  screen's height / 720 a unit times UI_SCALE, on a phone as large as fits) and its buttons where its cards are. */
static void cwm_place(struct GuiMenu *gmnu)
{
    const int sx0 = ui_safe_left, sy0 = ui_safe_top;
    const int sw = max(64, ui_safe_right_edge() - ui_safe_left), sh = max(64, ui_safe_bottom_edge() - ui_safe_top);
    float u = min((float)sw * 0.94f / CWM_W, (float)sh * 0.94f / CWM_H);
#ifndef __ANDROID__
    u = min(u, (float)MyScreenHeight / 720.0f * (float)ui_scale_percent / 100.0f);
#endif
    cwm.u = max(0.45f, u);
    cwm.pw = (int)(CWM_W * cwm.u + 0.5f);
    cwm.ph = (int)(CWM_H * cwm.u + 0.5f);
    /* (dragged: its body kept on the screen) */
    cwm.px = max(0, min(sx0 + (sw - cwm.pw) / 2 + cwm_off_x, (int)MyScreenWidth - cwm.pw));
    cwm.py = max(0, min(sy0 + (sh - cwm.ph) / 2 + cwm_off_y, (int)MyScreenHeight - cwm.ph));
    cwm_off_x = cwm.px - (sx0 + (sw - cwm.pw) / 2);
    cwm_off_y = cwm.py - (sy0 + (sh - cwm.ph) / 2);
    const struct UmStyle st = {cwm.u, um_host_flat()};
    cwm.margin = st.flat ? 0 : (int)ceilf(um_window_margin(&st));
    cw_upp = max(4, (int)(cwm.u * 24.0f + 0.5f)); /* (the Rap Sheet's units: a panel unit is 2/3 of a menu unit) */
    gmnu->pos_x = cwm.px;
    gmnu->pos_y = cwm.py;
    gmnu->width = cwm.pw;
    gmnu->height = cwm.ph;
    memset(cwm_btn, 0, sizeof(cwm_btn));
    int n = 0;
    for (int i = 0; (i < ACTIVE_BUTTONS_COUNT) && (gmnu->buttons != NULL) && (n < CwmB_Count); i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->gmenu_idx != gmnu->number))
            continue;
        if (gmnu->buttons[n].gbtype == -1)
            break;
        cwm_btn[n] = gbtn;
        const int b = n++;
        if ((b >= CwmB_Sheet0) && (b < CwmB_Close))
            continue; /* (the Rap Sheet's: the sheet places them) */
        struct CwmRect r = cwm_rect(b);
        if ((b >= CwmB_Gem0) && (b < CwmB_Reincarnate) && (cwm_tab != CwmT_Attunement))
            r.w = r.h = 0.0f; /* (Attunement's slots: on its tab only) */
        gbtn->scr_pos_x = cwm.px + (int)(r.x * cwm.u + 0.5f);
        gbtn->scr_pos_y = cwm.py + (int)(r.y * cwm.u + 0.5f);
        gbtn->pos_x = gbtn->scr_pos_x;
        gbtn->pos_y = gbtn->scr_pos_y;
        gbtn->width = (r.w > 0.0f) ? max(1, (int)(r.w * cwm.u + 0.5f)) : 0;
        gbtn->height = (r.h > 0.0f) ? max(1, (int)(r.h * cwm.u + 0.5f)) : 0;
    }
}

static const struct WorldHelpCard cwm_sheet_cards[MdHelp_Count] = {
    [MdHelp_Regimen] = {"Regimen", {
        "Click Regimen to choose a focus for the Training Room.",
        "Brawn builds strength. Guard builds defence.",
        "Aim improves dexterity. Grit improves health.",
        "Choose None to stop specialising and keep past gains.",
        "Each level gained in the Training Room adds 3% to the chosen stat and takes 1% from each of the other three.",
        "Only 15 levels of specialisation count at a time."
    }},
    [MdHelp_Contracts] = {"Contracts", {
        "A contract decides how you pay this creature.",
        "Gold pays its usual wage. Plunder pays per kill.",
        "Bed and Board costs twice the food and extra lair space.",
        "Glory costs no gold, but a day without a kill brings rage.",
        "Rename a creature to negotiate every 10 levels.",
        "While renegotiating, click its contract to cycle through the options before it levels up again."
    }},
    [MdHelp_Vices] = {"Virtues and Vices", {
        "From level 10, fleeing, sleeping through raids or sparing enemies can give a creature a harmful Virtue.",
        "To cure one, put the creature in your Torture Chamber and cast a spell on it while it is on the rack.",
        "Each spell cures one Virtue. Let the creature rest afterwards.",
        "Vices reward misdeeds. Choose a bonus when offered at levels 10, 25, 50, 75 and 100.",
        "Repeat the deed to raise its rank. The bar shows progress.",
        "Mark two Vices and put the creature on the rack to replace both with a Sin. You can do this once."
    }}
};

/* The sheet measures several layouts before drawing. Use only its final visible rows. */
static struct CwmRect cwm_sheet_help(int topic)
{
    if (cwm_tab == CwmT_Sheet)
    {
        const int cy = world_misdeeds_help_y((enum MdHelp)topic);
        if (cy > 0)
        {
            const float y = (cy - cwm.py) / cwm.u - 20.0f;
            return (struct CwmRect){CWM_W - CWM_E - 40.0f, max(CWM_PAGE_Y, min(y, CWM_PAGE_Y + CWM_PAGE_H - 40.0f)), 40.0f, 40.0f};
        }
    }
    return (struct CwmRect){0};
}

static int cwm_sheet_hover(void)
{
    if ((cwm_tab == CwmT_Sheet) && !world_inventory_modal() && !cwm_dragging)
    {
        const float x = (GetMouseX() - cwm.px) / cwm.u, y = (GetMouseY() - cwm.py) / cwm.u;
        for (int i = 0; i < MdHelp_Count; i++)
        {
            const struct CwmRect q = cwm_sheet_help(i);
            if ((x >= q.x) && (x < q.x + q.w) && (y >= q.y) && (y < q.y + q.h))
                return i;
        }
    }
    return -1;
}

void world_creature_help_mouse_test(int topic)
{
    if (!world_creature_window_open() || !cwm_modern() || (topic < 0) || (topic >= MdHelp_Count))
        return;
    const struct CwmRect q = cwm_sheet_help(topic);
    if (q.w > 0)
        LbMouseSetPositionInitial((int)(cwm.px + (q.x + q.w / 2) * cwm.u) / max(1, pixel_size),
            (int)(cwm.py + (q.y + q.h / 2) * cwm.u) / max(1, pixel_size));
}

static const struct WorldHelpCard cw_rebirth_card = {
    "Reincarnation", {
        "Mark one of your level 30 or higher creatures for a new life.",
        "Select Reincarnate. Angel wings appear above its health flower.",
        "Drop the marked creature into the pool in your Temple.",
        "Choose its new form, spell and vice, then confirm Reincarnate.",
        "To remove the mark before the drop, select Cancel Reincarnation.",
        "An unmarked creature is sacrificed without a prompt."
    }
};

static const char *cw_rebirth_label(const struct Thing *thing)
{
    return world_reincarnation_marked(thing) ? world_text("Cancel Reincarnation") : world_text("Reincarnate");
}

static void cw_rebirth_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    const struct Thing *thing = cw_thing();
    if (world_inventory_modal() || !world_reincarnation_enabled(my_player_number, thing))
        return;
    const int pick = world_reincarnation_marked(thing) ? MdPick_CancelReincarnation : MdPick_Reincarnate;
    set_players_packet_action(get_my_player(), PckA_WorldMisdeedPick, thing->index, pick, 0, 0);
}

static void cw_rebirth_maintain(struct GuiButton *gbtn)
{
    if (world_reincarnation_enabled(my_player_number, cw_thing()) && !world_inventory_modal())
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

static TbBool cwm_hot(int b)
{
    return (b >= 0) && (b < CwmB_Count) && (cwm_btn[b] != NULL) && ((cwm_btn[b]->flags & LbBtnF_MouseOver) != 0);
}

/* the statistics, in the table's order (CW_STAT's last value) */
static const int cwm_stats[20] = {CrLStat_Health, CrLStat_Strength, CrLStat_Armour, CrLStat_Defence, CrLStat_Luck,
    CrLStat_Dexterity, CrLStat_GoldWage, CrLStat_GoldHeld, CrLStat_AgeTime, CrLStat_Kills, CrLStat_Speed, CrLStat_Loyalty,
    CrLStat_ResearchSkill, CrLStat_ManufactureSkill, CrLStat_TrainingSkill, CrLStat_ScavengeSkill, CrLStat_TrainingCost,
    CrLStat_ScavengeCost, CrLStat_Weight, CrLStat_BloodType};
static const long cwm_stat_icons[20] = {GPS_crspell_heal_std_s, GPS_symbols_creatr_stat_strength_std, GPS_symbols_creatr_stat_armor_std,
    GPS_symbols_creatr_stat_defense_std, GPS_symbols_creatr_stat_luck_std, GPS_symbols_creatr_stat_dexterity_std,
    GPS_symbols_creatr_stat_wage_std, GPS_symbols_creatr_stat_gold_std, GPS_symbols_creatr_stat_age_std,
    GPS_symbols_creatr_stat_kills_std, GPS_crspell_speedup_dis_s, GPS_crspell_whip_std_s, GPS_room_research_std_s,
    GPS_room_workshop_std_s, GPS_room_training_std_s, GPS_room_scavenge_std_s, GPS_symbols_creatr_stat_traingcst_std,
    GPS_symbols_creatr_stat_scavngcst_std, GPS_trapdoor_trap_boulder_std_s, GPS_symbols_creatr_stat_blood_std};

static int cwm_btn_stat(int k)
{
    return cwm_stats[(k >= 0) && (k < 20) ? k : 0];
}

/** What the window shows now, as a key: painted again only when it changes. */
static uint32_t cwm_state_hash(struct Thing *thing)
{
    char key[2048];
    int kn = 0;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    int32_t angr_typ = 0, angr_prct = 0;
    anger_get_creature_highest_anger_type_and_byte_percentage(thing, &angr_typ, &angr_prct);
    const char *given = world_misdeeds_shown_name(thing);
    kn += snprintf(key + kn, sizeof(key) - kn, "%d %d %ld %ld %d %ld %ld %d|%s|%s|%d|", (int)thing->index, (int)thing->owner,
        (long)thing->health, creature_control_invalid(cctrl) ? 0L : (long)cctrl->max_health, creature_control_invalid(cctrl) ? 0 : (int)cctrl->exp_level,
        creature_control_invalid(cctrl) ? 0L : (long)cctrl->exp_points, (long)creature_thing_exp_to_next_level(thing), (int)(5 * angr_prct / 256),
        (given != NULL) ? given : "", (cwm_btn[CwmB_Pencil] == input_button) ? world_misdeeds_name_typed() : "",
        ((LbTimerClock() / 250) & 1) && (cwm_btn[CwmB_Pencil] == input_button));
    if (dm_match_active() && !creature_control_invalid(cctrl))
    {
        const struct DmExperience xp = dm_experience(thing);
        kn += snprintf(key + kn, sizeof(key) - kn, "|%s|%s|", xp.level, xp.detail);
    }
    kn += snprintf(key + kn, sizeof(key) - kn, "%d%d", (int)world_reincarnation_marked(thing),
        (int)world_reincarnation_enabled(my_player_number, thing));
    for (int b = 0; (b < CwmB_Count) && (kn < (int)sizeof(key) - 8); b++)
        kn += snprintf(key + kn, sizeof(key) - kn, "%d", (int)cwm_hot(b));
    for (int k = 0; (k < 20) && (kn < (int)sizeof(key) - 40); k++)
        kn += snprintf(key + kn, sizeof(key) - kn, "|%s", creature_statistic_text(thing, (CreatureLiveStatId)cwm_btn_stat(k)));
    if (!creature_control_invalid(cctrl))
    {
        const struct CreatureControl *lcc = get_local_creature_control(thing);
        const GameTurn turn = get_local_creature_turn(thing);
        for (int k = 0; (k < 10) && (kn < (int)sizeof(key) - 16); k++)
        {
            const CrInstance inst = creature_instance_get_available_id_for_pos(thing, k);
            const TbBool avail = creature_instance_is_available(thing, inst);
            int clock = 32;
            if (avail && !creature_instance_has_reset_at(thing, lcc, inst, turn))
            {
                const struct InstanceInfo *inf = creature_instance_info_get(inst);
                const int32_t need = ((thing->alloc_flags & TAlF_IsControlled) != 0) ? inf->fp_reset_time : inf->reset_time;
                const int32_t done = (GameTurnDelta)(turn - lcc->instance_use_turn[inst]) + lcc->inst_action_turns - lcc->inst_total_turns;
                clock = (need > 0) ? max(0, min(32, (int)(32 * (long)done / need))) : 32;
            }
            kn += snprintf(key + kn, sizeof(key) - kn, ";%d,%d,%d", (int)inst, (int)avail, clock);
        }
    }
    kn += snprintf(key + kn, sizeof(key) - kn, "|tab %d", cwm_tab);
    if ((cwm_tab == CwmT_Attunement) && (kn < (int)sizeof(key) - 64))
    {
        const struct WorldKeepsakeSet *s = world_keepsake_set_of(thing);
        kn += snprintf(key + kn, sizeof(key) - kn, "|%d %d %d %d", world_keepsake_creature_slots(thing), world_inventory_pick_slot(thing),
            (int)world_inventory_modal(), (int)is_my_player_number(thing->owner));
        for (int k = 0; (k < WKS_WORN_SLOTS) && (kn < (int)sizeof(key) - 120); k++)
        {
            char sp[96] = "";
            world_keepsake_worn_spell_text(thing, k, sp, sizeof(sp));
            kn += snprintf(key + kn, sizeof(key) - kn, ";%u %s", (s != NULL) ? (unsigned)s->gem[k].id : 0u, sp);
        }
    }
    return um_hash("%s", key);
}

/** A pencil: its body slanting from the bottom left to the top right, the tip dark, the rubber red. */
static void cwm_pencil(struct UiCanvas *c, float x0, float y0, float x1, float y1, TbBool hot)
{
    const float w = x1 - x0, h = y1 - y0;
    const float ax = x0 + w * 0.22f, ay = y1 - h * 0.22f, bx = x1 - w * 0.22f, by = y0 + h * 0.22f;
    const float t = min(w, h) * 0.11f;   /* half the body's thickness */
    const float dx = (bx - ax), dy = (by - ay), len = sqrtf(dx * dx + dy * dy);
    const float nx = -dy / len * t, ny = dx / len * t, ux = dx / len, uy = dy / len;
    const float tip = len * 0.22f, rub = len * 0.16f;
    const float body[8] = {ax + ux * tip + nx, ay + uy * tip + ny, bx - ux * rub + nx, by - uy * rub + ny, bx - ux * rub - nx,
        by - uy * rub - ny, ax + ux * tip - nx, ay + uy * tip - ny};
    const float point[6] = {ax, ay, ax + ux * tip + nx, ay + uy * tip + ny, ax + ux * tip - nx, ay + uy * tip - ny};
    const float rubber[8] = {bx - ux * rub + nx, by - uy * rub + ny, bx + nx, by + ny, bx - nx, by - ny, bx - ux * rub - nx, by - uy * rub - ny};
    const int c4[1] = {4}, c3[1] = {3};
    ui_fill_path(c, body, c4, 1, hot ? UM_GOLD_HI : UM_GOLD);
    ui_fill_path(c, point, c3, 1, UIC(236, 214, 176, 255));
    ui_fill_path(c, rubber, c4, 1, UIC(206, 82, 64, 255));
}

/** The pencil the creature window paints by the name: also the side panel's creature pages. */
void world_window_pencil(struct UiCanvas *c, float x0, float y0, float x1, float y1, TbBool hot)
{
    cwm_pencil(c, x0, y0, x1, y1, hot);
}

/** A gem's colour for its name (its grade's glow, a little lighter). */
static UiColour cwm_gem_colour(int grade)
{
    float rgb[3];
    world_keepsake_glow_rgb(world_keepsake_grade_colour(grade), rgb);
    int v[3];
    for (int i = 0; i < 3; i++)
        v[i] = (int)(max(0.0f, min(1.0f, rgb[i] + (1.0f - rgb[i]) * 0.2f)) * 255.0f + 0.5f);
    return UIC(v[0], v[1], v[2], 255);
}

/** The Attunement tab (2026-12-15): the creature's gem slots in a column, each slotted gem's name and effects beside
 *  it; an empty open slot pointed at lights and says "Click to slot a Gem" (its keeper's own creatures); the slots not
 *  open yet say at which level they open; under them the warning that a slotted gem stays. */
static void cwm_attunement(struct UiCanvas *c, const struct UmStyle *st, struct Thing *thing, float m)
{
    const float u = cwm.u;
#define X(v) (m + (v) * u)
#define Y(v) (m + (v) * u)
#define S(v) ((v) * u)
#define RX(r) X((r).x), Y((r).y), X((r).x + (r).w), Y((r).y + (r).h)
    const int slots = world_keepsake_creature_slots(thing);
    const struct WorldKeepsakeSet *s = world_keepsake_set_of(thing);
    const TbBool mine = is_my_player_number(thing->owner);
    const int picking = world_inventory_pick_slot(thing);
    const TbBool modal = world_inventory_modal();
    char line[160];
    if (slots >= WKS_WORN_SLOTS)
        snprintf(line, sizeof(line), world_text("All %d gem slots are open."), WKS_WORN_SLOTS);
    else
        snprintf(line, sizeof(line), world_text("%d of %d gem slots open. The next opens at level %d."), slots, WKS_WORN_SLOTS, 5 * slots);
    ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, S(14.0f), 0.0f, S(CWM_RIGHT_W), line), X(CWM_RIGHT_X), Y(CWM_PAGE_Y), S(CWM_RIGHT_W),
        S(22.0f), 0, UM_SOFT, 0.0f, !st->flat, line);
    for (int k = 0; k < WKS_WORN_SLOTS; k++)
    {
        const struct CwmRect r = cwm_rect(CwmB_Gem0 + k);
        const TbBool open = (k < slots);
        const struct WorldKeepsakeGem *g = ((s != NULL) && (s->gem[k].id != 0)) ? &s->gem[k] : NULL;
        const TbBool can = mine && open && (g == NULL) && hh_local_allows(HH_Overseer);
        const TbBool lit = (can && !modal && (cwm_hot(CwmB_Gem0 + k) || (cwm_test_hover == k))) || (picking == k);
        um_card(c, st, RX(r));
        if (lit && !st->flat)
            ui_stroke_rrect(c, RX(r), S(10.0f), max(1.0f, S(1.0f)), UIC(255, 214, 150, 170));
        const float cx = X(r.x + 46.0f), cy = Y(r.y + r.h * 0.5f), rad = S(35.0f);
        world_window_gem_diamond(c, cx, cy, rad, st->flat, lit, !open || (!g && !hh_local_allows(HH_Overseer)));
        if (g != NULL)
            world_inventory_gem_picture(c, cx, cy, rad * 1.3f, g->grade);
        const float tx = r.x + 94.0f, tw = r.w - 94.0f - 10.0f;
        if (g != NULL)
        {
            char name[192], lines[8][WKS_LINE_BYTES];
            world_keepsake_display_name(g, name, sizeof(name));
            const int n = world_keepsake_lines(g, lines, 8);
            if ((g->spell != 0) && (n > 0))
                world_keepsake_worn_spell_text(thing, k, lines[n - 1], sizeof(lines[0])); /* (its casts left today) */
            /* Put three stats side by side for richly rolled gems. Leave
             * full rows for longer passive descriptions and remaining casts. */
            int rows=n;
            if (rows>4 && g->stat[1]) {
                int first=g->boss ? 1 : 0, count=g->stat[2] ? 3 : 2;
                char stats[WKS_LINE_BYTES];
                snprintf(stats,sizeof(stats),"%.60s   %.60s   %.60s",lines[first],lines[first+1],count==3 ? lines[first+2] : "");
                strcpy(lines[first],stats);
                memmove(lines+first+1,lines+first+count,(n-first-count)*sizeof(lines[0]));
                rows-=count-1;
            }
            const float row = min(15.0f,(r.h-21.0f)/max(rows,1)), top = r.y + (r.h - (21.0f + row * (float)rows)) * 0.5f;
            ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, S(15.0f), 0.0f, S(tw), name), X(tx), Y(top), S(tw), S(20.0f), 0,
                cwm_gem_colour(g->grade), 0.0f, !st->flat, name);
            for (int i = 0; i < rows; i++)
                ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, S(12.5f), 0.0f, S(tw), lines[i]), X(tx), Y(top + 21.0f + row * (float)i),
                    S(tw), S(row), 0, UM_TEXT, 0.0f, !st->flat, lines[i]);
            continue;
        }
        if (!open)
            snprintf(line, sizeof(line), world_text("Opens at level %d"), 5 * k);
        else if (picking == k)
            snprintf(line, sizeof(line), "%s", world_text("Choosing a Gem..."));
        else if (lit)
            snprintf(line, sizeof(line), "%s", world_text("Click to slot a Gem"));
        else
            snprintf(line, sizeof(line), "%s", world_text("Empty slot"));
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, S(15.0f), 0.0f, S(tw), line), X(tx), Y(r.y), S(tw), S(r.h), 0,
            lit ? UM_GOLD_HI : UM_DIM, 0.0f, !st->flat, line);
    }
    /* the warning (the user: "Add a warning saying that Gems cannot removed after slotting. It would require a magical
       item that has not been implemented yet.") */
    const char *w1 = world_text("Warning: Gems cannot be removed after slotting.");
    const char *w2 = world_text("Removing one needs a magical item not yet in the game.");
    ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, S(13.5f), 0.0f, S(CWM_RIGHT_W), w1), X(CWM_RIGHT_X), Y(CWM_ATT_WARN_Y), S(CWM_RIGHT_W),
        S(19.0f), 1, UM_EMBER, 0.0f, !st->flat, w1);
    ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, S(12.5f), 0.0f, S(CWM_RIGHT_W), w2), X(CWM_RIGHT_X), Y(CWM_ATT_WARN_Y + 19.0f),
        S(CWM_RIGHT_W), S(18.0f), 1, UM_DIM, 0.0f, !st->flat, w2);
#undef RX
#undef S
#undef Y
#undef X
}

static void cwm_paint(struct Thing *thing, int hover)
{
    struct UiCanvas *c = &cwm_host.canvas;
    const struct UmStyle stv = {cwm.u, um_host_flat()};
    const struct UmStyle *st = &stv;
    const float u = cwm.u, m = (float)cwm.margin;
#define X(v) (m + (v) * u)
#define Y(v) (m + (v) * u)
#define S(v) ((v) * u)
#define RX(r) X((r).x), Y((r).y), X((r).x + (r).w), Y((r).y + (r).h)
    um_window(c, st, m, m, m + (float)cwm.pw, m + (float)cwm.ph);
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    /* the title: the creature's kind, a rule under it, and the parts apart */
    ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, S(32.0f), S(0.6f), S(CWM_W - 2 * CWM_E), cw_kind_name(thing->model)), X(CWM_E), Y(16.0f),
        S(CWM_W - 2 * CWM_E), S(40.0f), 1, UM_BRIGHT, S(0.6f), !st->flat, cw_kind_name(thing->model));
    um_rule(c, st, X(CWM_E), Y(CWM_TOP), X(CWM_W - CWM_E));
    um_rule(c, st, X(CWM_E), Y(CWM_H - CWM_FOOT), X(CWM_W - CWM_E));
    /* the portrait */
    {
        const struct CwmRect pr = {CWM_LEFT_X, CWM_TOP + 18.0f, 126.0f, 126.0f};
        const float r = S(16.0f);
        um_well(c, st, RX(pr), r);
        const long spr_idx = (thing->ccontrol_idx > 0) ? get_creature_model_graphics(thing->model, CGI_QuerySymbol) : 0;
        const struct TbSprite *spr = (spr_idx > 0) ? get_button_sprite_for_player(spr_idx, thing->owner) : NULL;
        const unsigned char *px = (spr != NULL) ? uf_sprite_true(spr) : NULL;
        if (px != NULL)
        {
            const float k = min(S(pr.w - 18.0f) / (float)spr->SWidth, S(pr.h - 18.0f) / (float)spr->SHeight);
            const int dw = max(1, (int)((float)spr->SWidth * k)), dh = max(1, (int)((float)spr->SHeight * k));
            ui_image_gain(c, (int)(X(pr.x + pr.w * 0.5f) - (float)dw * 0.5f), (int)(Y(pr.y + pr.h * 0.5f) - (float)dh * 0.5f), dw, dh, px,
                spr->SWidth, spr->SHeight, 1.0f);
        }
        um_frame(c, st, RX(pr), r, false);
    }
    /* the mood: its face, and how it feels in words */
    {
        const struct CwmRect r = cwm_rect(CwmB_Mood);
        um_card(c, st, RX(r));
        int32_t angr_typ = 0, angr_prct = 0;
        anger_get_creature_highest_anger_type_and_byte_percentage(thing, &angr_typ, &angr_prct);
        const int pos = max(0, min(4, 5 * (int)angr_prct / 256));
        static const char *const moods[5] = {"Very happy", "Happy", "Content", "Unhappy", "Angry"};
        um_icon_draw(c, GPS_symbols_creatr_mood_vhappy_std + pos, X(r.x + 4.0f), Y(r.y + 4.0f), X(r.x + 50.0f), Y(r.y + r.h - 4.0f), 0.9f,
            cwm_hot(CwmB_Mood) ? 1.15f : 1.0f);
        ui_text_box(c, UiF_Body, S(13.0f), X(r.x + 52.0f), Y(r.y + 6.0f), S(r.w - 58.0f), S(18.0f), 0, UM_DIM, 0.0f, !st->flat, world_text("Mood"));
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, S(15.0f), 0.0f, S(r.w - 58.0f), world_text(moods[pos])), X(r.x + 52.0f), Y(r.y + 26.0f), S(r.w - 58.0f),
            S(20.0f), 0, (pos >= 3) ? UM_EMBER : UM_TEXT, 0.0f, !st->flat, world_text(moods[pos]));
    }
    /* the level and the way to the next */
    if (!creature_control_invalid(cctrl))
    {
        const struct CwmRect r = cwm_rect(CwmB_Level);
        um_card(c, st, RX(r));
        const TbBool dm = dm_match_active();
        const struct DmExperience xp = dm ? dm_experience(thing) : (struct DmExperience){0};
        char lv[48];
        if (dm)
            snprintf(lv, sizeof(lv), "%s", xp.level);
        else
            snprintf(lv, sizeof(lv), world_text("Level %d"), (int)cctrl->exp_level + 1);
        const float title_px = dm ? ui_text_fit(UiF_Head, S(17.0f), 0, S(r.w - 24.0f), lv) : S(19.0f);
        ui_text_box(c, UiF_Head, title_px, X(r.x + 12.0f), Y(r.y + (dm ? 1.0f : 6.0f)), S(r.w - 24.0f), S(26.0f), 0,
            cwm_hot(CwmB_Level) ? UM_GOLD_HI : UM_GOLD, 0.0f, !st->flat, lv);
        if (dm)
            ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, S(13.0f), 0, S(r.w - 24.0f), xp.detail),
                X(r.x + 12.0f), Y(r.y + 23.0f), S(r.w - 24.0f), S(18.0f), 0, UM_BRIGHT, 0, !st->flat, xp.detail);
        const long need = creature_thing_exp_to_next_level(thing) << 8;
        const float frac = (need > 0 && !xp.capped) ? (float)min((long)cctrl->exp_points, need) / (float)need : 1.0f;
        const float bar = dm ? 44.0f : 40.0f;
        um_bar(c, st, X(r.x + 12.0f), Y(r.y + bar), X(r.x + r.w - 12.0f), Y(r.y + bar + 10.0f), frac);
    }
    /* the name, over its health */
    {
        const struct CwmRect r = cwm_rect(CwmB_Name);
        const float rad = S(10.0f);
        um_well(c, st, RX(r), rad);
        float frac = 0.0f;
        if (!creature_control_invalid(cctrl) && (cctrl->max_health > 0))
            frac = (float)max((HitPoints)0, min(thing->health, cctrl->max_health)) / (float)cctrl->max_health;
        if (frac > 0.0f)
        {
            const float x1 = X(r.x + 3.0f) + (S(r.w - 6.0f)) * frac;
            const UiColour top = (frac > 0.5f) ? UIC(150, 30, 20, 255) : UIC(190, 40, 20, 255);
            ui_fill_rrect(c, X(r.x + 3.0f), Y(r.y + 3.0f), x1, Y(r.y + r.h - 3.0f), rad - S(3.0f), top, UIC(90, 14, 10, 255), false);
        }
        const char *given = world_misdeeds_shown_name(thing);
        const char *name = (given != NULL) ? given : cw_kind_name(thing->model);
        if (cwm_btn[CwmB_Pencil] == input_button)
        {
            char line[WORLD_MISDEED_NAME_MAX + 8];
            snprintf(line, sizeof(line), "%s%s", world_misdeeds_name_typed(), ((LbTimerClock() / 250) & 1) ? "_" : "");
            ui_stroke_rrect(c, RX(r), rad, max(1.0f, S(1.0f)), UIC(255, 200, 120, 220));
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, S(17.0f), 0.0f, S(r.w - 20.0f), line), X(r.x + 10.0f), Y(r.y), S(r.w - 20.0f), S(r.h), 1,
                UM_BRIGHT, 0.0f, !st->flat, line);
        } else
            ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, S(18.0f), 0.0f, S(r.w - 20.0f), name), X(r.x + 10.0f), Y(r.y), S(r.w - 20.0f), S(r.h), 1,
                cwm_hot(CwmB_Name) ? UM_GOLD_HI : UM_BRIGHT, 0.0f, !st->flat, name);
        if ((cwm_btn[CwmB_Pencil] != NULL) && ((cwm_btn[CwmB_Pencil]->flags & LbBtnF_Visible) != 0))
        {
            const struct CwmRect p = cwm_rect(CwmB_Pencil);
            um_button(c, st, RX(p), UmB_Normal, cwm_hot(CwmB_Pencil) ? UmS_Hot : UmS_Normal, 1.0f, "");
            cwm_pencil(c, RX(p), cwm_hot(CwmB_Pencil));
        }
    }
    /* the abilities: each its picture, its clock and its key */
    if (!creature_control_invalid(cctrl))
    {
        ui_text_box(c, UiF_Body, S(13.0f), X(CWM_LEFT_X), Y(CWM_TOP + 202.0f), S(CWM_LEFT_W), S(14.0f), 0, UM_DIM, 0.0f, !st->flat, world_text("Abilities"));
        const struct CreatureControl *lcc = get_local_creature_control(thing);
        const GameTurn turn = get_local_creature_turn(thing);
        for (int k = 0; k < 10; k++)
        {
            const struct CwmRect r = cwm_rect(CwmB_Ability0 + k);
            const CrInstance inst = creature_instance_get_available_id_for_pos(thing, k);
            if (!creature_instance_is_available(thing, inst))
            {
                um_well(c, st, RX(r), S(10.0f));
                continue;
            }
            const struct InstanceInfo *inf = creature_instance_info_get(inst);
            const TbBool reset = creature_instance_has_reset_at(thing, lcc, inst, turn);
            float clock = 1.0f;
            if (lcc->instance_id == inst)
                clock = 0.0f;
            else if (!reset)
            {
                const int32_t need = ((thing->alloc_flags & TAlF_IsControlled) != 0) ? inf->fp_reset_time : inf->reset_time;
                const int32_t done = (GameTurnDelta)(turn - lcc->instance_use_turn[inst]) + lcc->inst_action_turns - lcc->inst_total_turns;
                clock = (need > 0) ? (float)max(0, min(need, done)) / (float)need : 1.0f;
            }
            const TbBool active = (lcc->active_instance_id == inst);
            const TbBool hot = cwm_hot(CwmB_Ability0 + k);
            um_button(c, st, RX(r), UmB_Normal, hot ? UmS_Hot : (active ? UmS_Armed : UmS_Normal), 1.0f, "");
            um_icon_draw(c, inf->symbol_spridx, X(r.x + 4.0f), Y(r.y + 4.0f), X(r.x + 50.0f), Y(r.y + r.h - 4.0f), 0.86f, reset ? 1.0f : 0.5f);
            char key[4];
            snprintf(key, sizeof(key), "%d", (k + 1) % 10);
            ui_text_box(c, UiF_Num, S(15.0f), X(r.x + 54.0f), Y(r.y + 6.0f), S(r.w - 64.0f), S(18.0f), 2, UM_DIM, 0.0f, !st->flat, key);
            um_bar(c, st, X(r.x + 56.0f), Y(r.y + r.h - 18.0f), X(r.x + r.w - 10.0f), Y(r.y + r.h - 10.0f), clock);
        }
    }
    /* the statistics: each its picture and its value */
    for (int k = 0; k < 20; k++)
    {
        const struct CwmRect r = cwm_rect(CwmB_Stat0 + k);
        const TbBool hot = cwm_hot(CwmB_Stat0 + k);
        um_card(c, st, RX(r));
        if (hot && !st->flat)
            ui_stroke_rrect(c, RX(r), S(10.0f), max(1.0f, S(1.0f)), UIC(255, 214, 150, 170));
        um_icon_draw(c, cwm_stat_icons[k], X(r.x + 4.0f), Y(r.y + 3.0f), X(r.x + 42.0f), Y(r.y + r.h - 3.0f), 0.86f, hot ? 1.15f : 1.0f);
        const char *v = creature_statistic_text(thing, (CreatureLiveStatId)cwm_stats[k]);
        ui_text_box(c, UiF_Num, ui_text_fit(UiF_Num, S(18.0f), 0.0f, S(r.w - 52.0f), v), X(r.x + 44.0f), Y(r.y), S(r.w - 54.0f), S(r.h), 2,
            hot ? UM_GOLD_HI : UM_TEXT, 0.0f, !st->flat, v);
    }
    /* the right part's tabs: the Rap Sheet, as world_misdeeds.c drew it (recorded), or Attunement */
    for (int t = 0; t < 2; t++)
    {
        const struct CwmRect r = cwm_rect(CwmB_Tab0 + t);
        um_tab(c, st, RX(r), (cwm_tab == t), cwm_hot(CwmB_Tab0 + t) && !world_inventory_modal(), S(16.0f), t ? world_text("Attunement") : world_text("Rap Sheet"));
    }
    if (cwm_tab == CwmT_Sheet)
        uf_window_paint(c, st, cwm.px - cwm.margin, cwm.py - cwm.margin);
    else
        cwm_attunement(c, st, thing, m);
    {
        const struct CwmRect r = cwm_rect(CwmB_Reincarnate);
        const struct CwmRect q = cwm_rect(CwmB_ReincarnateHelp);
        const TbBool hot = cwm_hot(CwmB_ReincarnateHelp);
        const TbBool enabled = world_reincarnation_enabled(my_player_number, thing);
        um_button(c, st, RX(r), enabled ? UmB_Primary : UmB_Normal,
            !enabled ? UmS_Off : cwm_hot(CwmB_Reincarnate) ? UmS_Hot : UmS_Normal, S(18.0f), cw_rebirth_label(thing));
        world_side_panel_event_sign(c, u, st->flat, hot ? GPS_message_rpanel_msg_questn_act : GPS_message_rpanel_msg_questn_std,
            X(q.x + q.w * 0.5f), Y(q.y + q.h * 0.5f), S(q.w * 0.5f), hot);
    }
    for (int i = 0; i < MdHelp_Count; i++)
    {
        const struct CwmRect q = cwm_sheet_help(i);
        if (q.w > 0)
            world_side_panel_event_sign(c, u, st->flat, hover == i ? GPS_message_rpanel_msg_questn_act : GPS_message_rpanel_msg_questn_std,
                X(q.x + q.w * 0.5f), Y(q.y + q.h * 0.5f), S(17.0f), hover == i);
    }
    /* Close */
    {
        const struct CwmRect r = cwm_rect(CwmB_Close);
        um_button(c, st, RX(r), UmB_Normal, cwm_hot(CwmB_Close) ? UmS_Hot : UmS_Normal, S(18.0f), world_text("Close"));
    }
#undef RX
#undef S
#undef Y
#undef X
}

/** The window's drawing under its buttons (its menu's callback): its place and buttons, then the Rap Sheet, recorded
 *  while it and the sheet's buttons draw. */
static void cwm_drag(void)
{
    const TbBool down = (lbDisplay.MLeftButton != 0);
    const int mx = GetMouseX(), my = GetMouseY();
    if (down && !cwm_was_down)
    {
        cwm_dragging = (mx >= cwm.px) && (mx < cwm.px + cwm.pw) && (my >= cwm.py) && (my < cwm.py + (int)(CWM_TOP * cwm.u));
        cwm_grab_mx = mx;
        cwm_grab_my = my;
        cwm_grab_x = cwm_off_x;
        cwm_grab_y = cwm_off_y;
    }
    if (down && cwm_dragging)
    {
        cwm_off_x = cwm_grab_x + (mx - cwm_grab_mx);
        cwm_off_y = cwm_grab_y + (my - cwm_grab_my);
    }
    if (!down)
        cwm_dragging = false;
    cwm_was_down = down;
}

static void cwm_background(struct GuiMenu *gmnu)
{
    if (!world_inventory_modal())
        cwm_drag(); /* (not while the Inventory over it chooses a gem) */
    struct Thing *thing = cw_thing();
    if (!thing_is_invalid(thing))
        cwm_tab_for(thing);
    cwm_place(gmnu);
    if (thing_is_invalid(thing))
        return;
    uf_window_begin();
    cwm_recording = true;
    if (cwm_tab == CwmT_Sheet)
    {
        /* (under its tab, which is its heading) */
        world_misdeeds_window_tabbed(true);
        world_misdeeds_window_draw(cwm.px + (int)(CWM_RIGHT_X * cwm.u), cwm.py + (int)(CWM_PAGE_Y * cwm.u), (int)((CWM_RIGHT_W - CWM_HELP_W) * cwm.u),
            (int)(CWM_PAGE_H * cwm.u), cw_upp);
        world_misdeeds_window_tabbed(false);
    } else
        world_misdeeds_window_hide(cw_upp);
}

struct Thing *world_creature_window_thing(void)
{
    if (!world_creature_window_open())
        return INVALID_THING;
    return cw_thing();
}

/** A tab: the Rap Sheet or Attunement. */
void world_window_classic_bar(int x, int y, int w, int h, const char *label, TbBool lit, TbBool enabled)
{
    const struct TbSprite *spr = get_button_sprite(GBS_frontend_button_std_c);
    if (!spr || !spr->SHeight || w < 8 || h < 4)
        return;
    const int bu = max(1, min(h * 16 / spr->SHeight, w * 16 / 76));
    const int by = y + (h - spr->SHeight * bu / 16) / 2;
    draw_bar64k(x, by, bu, w);
    if (lit && enabled)
    {
        const int rim = 6 * bu / 16;
        draw_lit_bar64k(x - rim, by - rim, bu, w + rim);
    }
    const int pad = min(w / 6, h / 2), cap = max(8, h * 14 / 25);
    if (enabled)
        world_window_display(x + pad, y + (h-cap)/2, w - 2*pad, cap, 1, label);
    else
        world_window_plain(x + pad, y + (h-cap)/2, w - 2*pad, cap, 1, world_window_ink(WwI_Dim), label);
}

/* The classic and modern layouts share the same six buttons and their actions. */
static void cwc_right(struct GuiMenu *menu, struct Thing *thing, TbBool draw)
{
    cwm_tab_for(thing);
    const int upp = cw_upp;
#define U(v) ((v) * upp / 16)
    const int x = menu->pos_x + U(CW_RIGHT_X), y = menu->pos_y + U(CW_TOP);
    const int w = U(CW_RIGHT_W), h = U(CW_PART_H);
    const int tab_h = U(24), gap = max(2, U(4));
    const int row = U(50), first = y + U(44);
    const int slots = world_keepsake_creature_slots(thing);
    const struct WorldKeepsakeSet *set = world_keepsake_set_of(thing);
    const TbBool mine = is_my_player_number(thing->owner);
    const int picking = world_inventory_pick_slot(thing);
    int b = -1;
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; ++i)
    {
        struct GuiButton *btn = &active_buttons[i];
        if (!(btn->flags & LbBtnF_Active) || btn->gmenu_idx != menu->number)
            continue;
        ++b;
        if (b < CwmB_Tab0 || b >= CwmB_Reincarnate)
            continue;
        const TbBool tab = b < CwmB_Gem0;
        const int k = b - (tab ? CwmB_Tab0 : CwmB_Gem0);
        const int bx = x + (tab && k ? (w + gap)/2 : 0);
        const int by = tab ? y : first + k * row;
        const int bw = tab ? (w - gap)/2 : w;
        const int bh = tab ? tab_h : row - gap;
        const TbBool shown = tab || cwm_tab == CwmT_Attunement;
        btn->pos_x = btn->scr_pos_x = shown ? bx : -4000;
        btn->pos_y = btn->scr_pos_y = shown ? by : -4000;
        btn->width = shown ? bw : 0;
        btn->height = shown ? bh : 0;
        if (!draw || !shown)
            continue;
        const TbBool hot = (btn->flags & LbBtnF_MouseOver) && !world_inventory_modal();
        if (tab)
        {
            world_window_classic_bar(bx, by, bw, bh, k ? world_text("Attunement") : world_text("Rap Sheet"), k == cwm_tab || hot, true);
            continue;
        }
        const struct WorldKeepsakeGem *gem = set && set->gem[k].id ? &set->gem[k] : NULL;
        const TbBool lit = picking == k || (!gem && mine && k < slots && (hot || cwm_test_hover == k));
        draw_round_slab64k(bx, by, upp, bw, bh, lit ? 0 : ROUNDSLAB64K_DARKER);
        const int pad = U(6);
        if (!gem)
        {
            char label[64];
            if (k >= slots)
                snprintf(label, sizeof(label), world_text("Opens at level %d"), 5 * k);
            else
                snprintf(label, sizeof(label), "%s", picking == k ? world_text("Choosing a Gem...") :
                    mine ? world_text("Choose a Gem") : world_text("Empty slot"));
            const int cap = U(12);
            world_window_plain(bx + pad, by + (bh-cap)/2, bw - 2*pad, cap, 1,
                world_window_ink(k >= slots || !hh_local_allows(HH_Overseer) ? WwI_Dim : lit ? WwI_Gold : WwI_Bright), label);
            continue;
        }
        world_inventory_classic_gem(bx + pad, by + pad, bh - 2*pad, gem->grade);
        char name[192], lines[8][WKS_LINE_BYTES];
        world_keepsake_display_name(gem, name, sizeof(name));
        const int n = world_keepsake_lines(gem, lines, 8);
        if (gem->spell && n)
            world_keepsake_worn_spell_text(thing, k, lines[n-1], sizeof(lines[0]));
        const int step = (bh - gap) / (n + 1);
        const int cap = min(max(1, step - 1), max(world_window_plain_cap(), min(U(9), step * 3 / 4)));
        for (int j = 0; j <= n; ++j)
            world_window_plain(bx + bh, by + gap/2 + j*step + (step-cap)/2, bw-bh-pad, cap, 0,
                world_window_ink(j ? WwI_Bright : WwI_Gold), j ? lines[j-1] : name);
    }
    if (!draw)
        return;
    if (cwm_tab == CwmT_Sheet)
    {
        world_misdeeds_window_tabbed(true);
        world_misdeeds_window_draw(x, y + tab_h + gap, w - U(18), h - tab_h - gap, upp);
        world_misdeeds_window_tabbed(false);
    }
    else
    {
        world_misdeeds_window_hide(upp);
        char heading[96];
        snprintf(heading, sizeof(heading), world_text("%d of %d gem slots open"), slots, WKS_WORN_SLOTS);
        world_window_plain(x, y + U(29), w, U(10), 1, world_window_ink(WwI_Bright), heading);
        world_window_plain(x, y + U(245), w, max(7, U(9)), 1, world_window_ink(WwI_Gold), world_text("Slotted gems cannot be removed."));
        world_window_plain(x, y + U(257), w, max(7, U(8)), 1, world_window_ink(WwI_Bright), world_text("Removal item unavailable."));
    }
#undef U
}

static void cwm_tab_click(struct GuiButton *gbtn)
{
    const int t = (int)gbtn->content.lval;
    if ((t == cwm_tab) || world_inventory_modal())
        return;
    cwm_tab = t;
    SYNCLOG("World: the creature window shows its %s", (t == CwmT_Attunement) ? "Attunement" : "Rap Sheet");
}

/** An Attunement slot: an empty open one of this keeper's creature opens the Inventory over the window to choose its
 *  gem. */
static void cwm_gem_click(struct GuiButton *gbtn)
{
    struct Thing *thing = cw_thing();
    const int k = (int)gbtn->content.lval;
    if (thing_is_invalid(thing) || (cwm_tab != CwmT_Attunement) || world_inventory_modal() || !is_my_player_number(thing->owner) ||
        (k < 0) || (k >= world_keepsake_creature_slots(thing)))
        return;
    const struct WorldKeepsakeSet *s = world_keepsake_set_of(thing);
    if ((s != NULL) && (s->gem[k].id != 0))
        return; /* (a slotted gem stays) */
    if (hh_try_local(HH_Overseer)) world_inventory_pick(thing, k);
}

void world_creature_window_drawn(struct GuiMenu *gmnu)
{
    if (!cwm_recording)
    {
        if (!gmnu || world_side_hud_modern() || cwm_tab != CwmT_Sheet || world_inventory_modal())
            return;
        /* Draw the help cards after the sheet's buttons, at the headings still in view. */
        const int side = cw_upp;
        const int x = gmnu->pos_x + (CW_RIGHT_X + CW_RIGHT_W - 16) * cw_upp / 16;
        const int bottom = gmnu->pos_y + (CW_TOP + CW_PART_H) * cw_upp / 16;
        int next = gmnu->pos_y + (CW_TOP + 28) * cw_upp / 16;
        for (int i = 0; i < MdHelp_Count; ++i)
        {
            const int cy = world_misdeeds_help_y((enum MdHelp)i);
            if (cy <= 0 || next + side > bottom)
                continue;
            const int y = max(next, min(cy - side / 2, bottom - side));
            struct GuiButton help = {.scr_pos_x = x, .scr_pos_y = y, .width = side, .height = side};
            const TbBool hot = GetMouseX() >= x && GetMouseX() < x+side && GetMouseY() >= y && GetMouseY() < y+side;
            world_window_classic_help(&help, cw_upp, hot, &cwm_sheet_cards[i]);
            next = y + side;
        }
        return;
    }
    cwm_recording = false;
    uf_window_stop();
    struct Thing *thing = cw_thing();
    if (thing_is_invalid(thing) || (gmnu == NULL))
        return;
    const int cw = cwm.pw + 2 * cwm.margin, ch = cwm.ph + 2 * cwm.margin;
    const int hover = cwm_sheet_hover();
    char key[96];
    snprintf(key, sizeof(key), "%d %d %d %.4f %d %08x %08x", hover, cw, ch, (double)cwm.u, (int)um_host_flat(), (unsigned)cwm_state_hash(thing),
        (unsigned)uf_window_hash());
    cwm_host.name = "creature";
    cwm_host.slot = UmSl_Front2; /* (the frontend's slot: free in a game) */
    if (cwm_host.gen < 0x60000000u)
        cwm_host.gen = 0x60000000u; /* (its own numbers: the main menu's version line uses the slot in the frontend) */
    if (um_host_begin(&cwm_host, cw, ch, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        cwm_paint(thing, hover);
        um_host_painted(&cwm_host, t0);
        if ((cwm_host.paints <= 3) || (cwm_host.paints % 100 == 0))
            SYNCLOG("World: the creature window painted in %lu ms (%dx%d, scale %.2f, %s; %lu paintings)", cwm_host.paint_ms, cw, ch,
                (double)cwm.u, um_host_flat() ? "palette" : "true colour", cwm_host.paints);
    }
    um_host_show(&cwm_host, cwm.px - cwm.margin, cwm.py - cwm.margin);
    if (hover >= 0)
    {
        const struct CwmRect q = cwm_sheet_help(hover);
        world_window_help_tip(&cwm_sheet_cards[hover], cwm.u, cwm.px + (q.x + q.w * 0.5f) * cwm.u,
            cwm.py + q.y * cwm.u, cwm.py + (q.y + q.h) * cwm.u);
    }
    else if (!world_inventory_modal() && cwm_hot(CwmB_ReincarnateHelp))
    {
        const struct CwmRect q = cwm_rect(CwmB_ReincarnateHelp);
        world_window_help_tip(&cw_rebirth_card, cwm.u, cwm.px + (q.x + q.w * 0.5f) * cwm.u,
            cwm.py + q.y * cwm.u, cwm.py + (q.y + q.h) * cwm.u);
    }
}

/* the buttons' own drawing: the classic look only (the Molten one paints them on its canvas) */
static void cwm_mood_draw(struct GuiButton *gbtn)
{
    if (!cwm_modern())
        gui_area_smiley_anger_button(gbtn);
}

static void cwm_level_draw(struct GuiButton *gbtn)
{
    if (!cwm_modern())
        gui_area_experience_button(gbtn);
}

static void cwm_ability_draw(struct GuiButton *gbtn)
{
    if (!cwm_modern())
        gui_area_instance_button(gbtn);
}

static void cwm_stat_draw(struct GuiButton *gbtn)
{
    if (!cwm_modern())
        gui_area_stat_button(gbtn);
}

static void cw_background(struct GuiMenu *gmnu)
{
    if (cwm_modern())
        cwm_background(gmnu);
    else
        cwc_background(gmnu);
}

/** Close: the Information tool lets go of the creature, as a right click does. */
static void cw_close_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    turn_off_query_menus();
    turn_on_main_panel_menu();
    set_players_packet_action(get_my_player(), PckA_SetPlyrState, PSt_CtrlDungeon, 0, 0, 0);
}

static void cw_rebirth_help_draw(struct GuiButton *gbtn)
{
    if (!cwm_modern())
        world_window_classic_help(gbtn, cw_upp, (gbtn->flags & LbBtnF_MouseOver) != 0, &cw_rebirth_card);
}

static void cw_footer_draw(struct GuiButton *gbtn);

/* KFX_WORLD_RAPMOUSE=T,attune: click both tabs and an open socket via the mouse feed. */
void world_creature_attune_mouse_test(long t)
{
    if (!world_creature_window_open() || netstate_dedicated())
        return;
    struct TbPoint none = {0, 0};
    if (t % 20 == 3 && t < 80)
        mouseControl(MActn_LBUTTONUP, &none);
    if (t == 75)
        SYNCLOG("Attunement test: Inventory opened %d", world_inventory_modal());
    if (t >= 80)
        world_inventory_attune_mouse_test(t);
    if (t % 20 || t > 60)
        return;
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; ++i)
    {
        const struct GuiButton *b = &active_buttons[i];
        if (!(b->flags & LbBtnF_Active) || b->click_event != (t == 60 ? cwm_gem_click : cwm_tab_click) ||
            b->content.lval != (t == 0 || t == 40) || !b->width)
            continue;
        LbMouseSetPositionInitial((b->pos_x + b->width/2) / max(1, pixel_size), (b->pos_y + b->height/2) / max(1, pixel_size));
        mouseControl(MActn_LBUTTONDOWN, &none);
        break;
    }
}

/* KFX_WORLD_RAPMOUSE=T,rebirth. Exercise the actual button positions and input path in both looks. */
void world_creature_rebirth_mouse_test(long t)
{
    struct Thing *thing = world_creature_window_thing();
    if (thing_is_invalid(thing) || netstate_is_client() || netstate_dedicated()) /* mp: test */
        return;
    if (t == 0)
        init_creature_level(thing, 29);
    struct TbPoint none = {0, 0};
    if ((t == 13) || (t == 43) || (t == 63))
        mouseControl(MActn_LBUTTONUP, &none);
    if ((t == 18) || (t == 48) || (t == 68))
        SYNCLOG("Wings: turn +%ld, index %d marked %d", t, (int)thing->index, (int)world_reincarnation_marked(thing));
    if (t == 75)
        cw_close_click(NULL);
    if ((t != 10) && (t != 25) && (t != 40) && (t != 60))
        return;
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
    {
        const struct GuiButton *b = &active_buttons[i];
        if (!(b->flags & LbBtnF_Active) || (b->draw_call != ((t == 25) ? cw_rebirth_help_draw : cw_footer_draw)) ||
            ((t != 25) && (b->click_event != cw_rebirth_click)))
            continue;
        LbMouseSetPositionInitial((b->scr_pos_x + b->width / 2) / max(1, pixel_size),
            (b->scr_pos_y + b->height / 2) / max(1, pixel_size));
        if (t != 25)
            mouseControl(MActn_LBUTTONDOWN, &none);
        break;
    }
}

static void cw_footer_draw(struct GuiButton *gbtn)
{
    if (cwm_modern())
        return; /* (painted on the Molten canvas) */
    const TbBool rebirth = (gbtn->click_event == cw_rebirth_click);
    const char *label = rebirth ? cw_rebirth_label(cw_thing()) : world_text("Close");
    world_window_classic_bar(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, gbtn->height, label,
        (gbtn->flags & LbBtnF_MouseOver) != 0, !rebirth || world_reincarnation_enabled(my_player_number, cw_thing()));
}

/* a button's place in the window's units (cw_place puts it there at the window's scale) */
#define CW_AT(x, y, w, h) (x), (y), (x), (y), (w), (h)
/* an ability's slot: a column (0, 1) and a row (0 to 4) of the left part, under the portrait and the name */
#define CW_ABILITY(slot) {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, \
    CW_AT(CW_LEFT_X + 60 * ((slot) % 2), CW_TOP + 123 + 30 * ((slot) / 2), 52, 21), \
    cwm_ability_draw, 0, GUIStr_Empty, 0, {.lval = (slot)}, 0, maintain_instance }
/* a statistic: its place (0 to 19: two columns, ten rows), its picture, its tooltip and which one it is */
#define CW_STAT(at, sprite, tip, stat) {LbBtnT_NormalBtn, BID_QUERY_INFO, 0, 0, NULL, NULL, NULL, 0, \
    CW_AT(CW_MID_X + 60 * ((at) % 2), CW_TOP + 9 + 26 * ((at) / 2), 52, 21), \
    cwm_stat_draw, (sprite), (tip), 0, {.lval = (stat)}, 0, NULL }
/* a button of the Rap Sheet: the sheet's drawing puts it where its row is (no size here: cw_place leaves it alone) */
#define CW_SHEET(click, draw, maintain, value) {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, (click), NULL, NULL, 0, \
    CW_AT(CW_RIGHT_X, CW_TOP, 0, 0), (draw), 0, GUIStr_Empty, 0, {.lval = (value)}, 0, (maintain) }

static struct GuiButtonInit world_creature_window_buttons[] = {
  /* the window's own ground, under every other button: a right click on it lets go of the creature, as one outside
     the window does (the buttons made after it are looked at first) */
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL, cw_close_click, NULL, 0, CW_AT(0, 0, CW_W, CW_H), NULL, 0, GUIStr_Empty, 0, {.lval = 0}, 0, NULL },
  /* the mood and the level, right of the portrait */
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, CW_AT(CW_LEFT_X + 63, CW_TOP + 25, 49, 21), cwm_mood_draw, GPS_rpanel_bar_rounded_empty, GUIStr_CreatureAngerDesc, 0, {.lval = 0}, 0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, CW_AT(CW_LEFT_X + 63, CW_TOP + 51, 49, 21), cwm_level_draw, GPS_rpanel_bar_rounded_full, GUIStr_ExperienceDesc, 0, {.lval = 0}, 0, NULL },
  /* the name: a click goes to the keeper's next creature, a right click to its next of the same kind; the pencil renames */
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, gui_query_next_creature_of_owner, gui_query_next_creature_of_owner_and_model, NULL, 0, CW_AT(CW_LEFT_X + 3, CW_TOP + 85, 94, 12), NULL, 0, GUIStr_NameAndHealthDesc, 0, {.lval = 0}, 0, NULL },
  {LbBtnT_EditBox, BID_DEFAULT, 0, 0, world_misdeeds_rename_done, NULL, NULL, 0, CW_AT(CW_LEFT_X + 98, CW_TOP + 86, 10, 10), world_misdeeds_pencil_draw, 0, GUIStr_Empty, 0, {.lval = 0}, WORLD_MISDEED_NAME_MAX, world_misdeeds_pencil_maintain },
  CW_ABILITY(0), CW_ABILITY(1), CW_ABILITY(2), CW_ABILITY(3), CW_ABILITY(4),
  CW_ABILITY(5), CW_ABILITY(6), CW_ABILITY(7), CW_ABILITY(8), CW_ABILITY(9),
  CW_STAT(0, GPS_crspell_heal_std_s, GUIStr_CreatureHealthDesc, CrLStat_Health),
  CW_STAT(1, GPS_symbols_creatr_stat_strength_std, GUIStr_CreatureStrengthDesc, CrLStat_Strength),
  CW_STAT(2, GPS_symbols_creatr_stat_armor_std, GUIStr_CreatureArmourDesc, CrLStat_Armour),
  CW_STAT(3, GPS_symbols_creatr_stat_defense_std, GUIStr_CreatureDefenceDesc, CrLStat_Defence),
  CW_STAT(4, GPS_symbols_creatr_stat_luck_std, GUIStr_CreatureLuckDesc, CrLStat_Luck),
  CW_STAT(5, GPS_symbols_creatr_stat_dexterity_std, GUIStr_CreatureDexterityDesc, CrLStat_Dexterity),
  CW_STAT(6, GPS_symbols_creatr_stat_wage_std, GUIStr_CreatureWageDesc, CrLStat_GoldWage),
  CW_STAT(7, GPS_symbols_creatr_stat_gold_std, GUIStr_CreatureGoldHeldDesc, CrLStat_GoldHeld),
  CW_STAT(8, GPS_symbols_creatr_stat_age_std, GUIStr_CreatureTimeInDungeonDesc, CrLStat_AgeTime),
  CW_STAT(9, GPS_symbols_creatr_stat_kills_std, GUIStr_CreatureKillsDesc, CrLStat_Kills),
  CW_STAT(10, GPS_crspell_speedup_dis_s, GUIStr_CreatureSpeedDesc, CrLStat_Speed),
  CW_STAT(11, GPS_crspell_whip_std_s, GUIStr_CreatureLoyaltyDesc, CrLStat_Loyalty),
  CW_STAT(12, GPS_room_research_std_s, GUIStr_CreatureResrchSkillDesc, CrLStat_ResearchSkill),
  CW_STAT(13, GPS_room_workshop_std_s, GUIStr_CreatureManfctrSkillDesc, CrLStat_ManufactureSkill),
  CW_STAT(14, GPS_room_training_std_s, GUIStr_CreatureTraingSkillDesc, CrLStat_TrainingSkill),
  CW_STAT(15, GPS_room_scavenge_std_s, GUIStr_CreatureScavngSkillDesc, CrLStat_ScavengeSkill),
  CW_STAT(16, GPS_symbols_creatr_stat_traingcst_std, GUIStr_CreatureTraingCostDesc, CrLStat_TrainingCost),
  CW_STAT(17, GPS_symbols_creatr_stat_scavngcst_std, GUIStr_CreatureScavngCostDesc, CrLStat_ScavengeCost),
  CW_STAT(18, GPS_trapdoor_trap_boulder_std_s, GUIStr_CreatureWeightDesc, CrLStat_Weight),
  CW_STAT(19, GPS_symbols_creatr_stat_blood_std, GUIStr_CreatureBloodTypeDesc, CrLStat_BloodType),
  /* the Rap Sheet's buttons: two picks (a vice or a lesson), five vices to mark, and the rows of training, pay and post */
  CW_SHEET(world_misdeeds_pick_click, world_misdeeds_pick_draw, world_misdeeds_pick_maintain, 0),
  CW_SHEET(world_misdeeds_pick_click, world_misdeeds_pick_draw, world_misdeeds_pick_maintain, 1),
  CW_SHEET(world_misdeeds_mark_click, world_misdeeds_mark_draw, world_misdeeds_mark_maintain, 0),
  CW_SHEET(world_misdeeds_mark_click, world_misdeeds_mark_draw, world_misdeeds_mark_maintain, 1),
  CW_SHEET(world_misdeeds_mark_click, world_misdeeds_mark_draw, world_misdeeds_mark_maintain, 2),
  CW_SHEET(world_misdeeds_mark_click, world_misdeeds_mark_draw, world_misdeeds_mark_maintain, 3),
  CW_SHEET(world_misdeeds_mark_click, world_misdeeds_mark_draw, world_misdeeds_mark_maintain, 4),
  CW_SHEET(world_misdeeds_regimen_click, world_misdeeds_regimen_draw, world_misdeeds_regimen_maintain, 0),
  CW_SHEET(world_misdeeds_regimen_click, world_misdeeds_regimen_draw, world_misdeeds_regimen_maintain, 1),
  CW_SHEET(world_misdeeds_regimen_click, world_misdeeds_regimen_draw, world_misdeeds_regimen_maintain, 2),
  /* ... and the bar the sheet scrolls with where it is higher than its room */
  CW_SHEET(world_misdeeds_scroll_click, world_misdeeds_scroll_draw, world_misdeeds_scroll_maintain, 0),
  /* Close, on the right of the window's foot */
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, cw_close_click, NULL, NULL, 0, CW_AT(CW_W - CW_EDGE - 124, CW_H - 35, 124, 26), cw_footer_draw, 0, GUIStr_Empty, 0, {.lval = 0}, 0, NULL },
  /* the right part's tabs, Rap Sheet and Attunement, and Attunement's four gem slots (2026-12-15; the Molten look
     places them in Modern, cwc_right in Classic) */
  CW_SHEET(cwm_tab_click, NULL, NULL, 0),
  CW_SHEET(cwm_tab_click, NULL, NULL, 1),
  CW_SHEET(cwm_gem_click, NULL, NULL, 0),
  CW_SHEET(cwm_gem_click, NULL, NULL, 1),
  CW_SHEET(cwm_gem_click, NULL, NULL, 2),
  CW_SHEET(cwm_gem_click, NULL, NULL, 3),
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, cw_rebirth_click, NULL, NULL, 0, CW_AT(CW_EDGE, CW_H - 35, 188, 26),
    cw_footer_draw, 0, GUIStr_Empty, 0, {.lval = 0}, 0, cw_rebirth_maintain },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, CW_AT(CW_EDGE + 196, CW_H - 34, 24, 24),
    cw_rebirth_help_draw, 0, GUIStr_Empty, 0, {.lval = 0}, 0, NULL },
  {              -1, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, NULL, 0, 0, 0, {.lval = 0}, 0, NULL },
};

struct GuiMenu world_creature_window_menu =
 { GMnu_CREATURE_WINDOW, 0, 1, world_creature_window_buttons, POS_GAMECTR, POS_GAMECTR, CW_W, CW_H, cw_background, 0, NULL, NULL, 0, 0, 0,};
