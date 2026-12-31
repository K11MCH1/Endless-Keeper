/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file chat_box.c
 *     Endless Keeper: the chat box of a network endless game (2026-11-10).
 * @par Purpose:
 *     Chat and the server's lines ("Server: ...", "You were muted.", the answers to ! commands) go into a box at the
 *     bottom of the screen in the style of the game's message dialogs, instead of the top of the screen, where the
 *     game's own news stays. The chat icon (the bottom of the event column; the events show one slot up) opens and
 *     closes it; its eye leaves only the lines, which stay a while and fade; its tick closes it. Up and down (and the
 *     mouse wheel over it) go through the last lines. The box stays at the bottom: a message dialog opening closes
 *     it, and the box opening closes the dialog (2026-11-10). The choice is kept in settings.toml. Single player and
 *     other games are as before.
 *     The modern look (2026-12-05, the user: "the chat box is not in the Molten UI and its icon is not Molten"): the
 *     box in glass as the message box, the game's own pictures for its eye and arrows, the lines in the Molten face,
 *     the lines alone (the eye) the same; the icon a round Molten event button with the keeper's head in it, painted
 *     with the event column (world_side_panel.c).
 *     2026-12-06 (the user): no up and down arrows (the mouse wheel goes through the lines); what is typed goes in a
 *     box of its own under the chat box (the chat line), which appears while typing and pushes the box up; on Android
 *     a chat button at the box's bottom left (gui2-64 sprite 924) opens the chat line and the keyboard, and the box and
 *     its line rise above the keyboard (its height from the app: Java_org_keeperrecomped_game_GameActivity_imeInset).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "kfx/renderer/RendererManager.h"
#include "chat_box.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "globals.h"
#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_guibtns.h"
#include "bflib_inputctrl.h"
#include "bflib_keybrd.h"
#include "bflib_sprfnt.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "config_settings.h"
#include "config_spritecolors.h"
#include "config_strings.h"
#include "custom_sprites.h"
#include "front_input.h"
#include "ui_edit.h"
#include "frontend.h"
#include "frontmenu_ingame_evnt.h"
#include "front_simple.h"
#include "game_legacy.h"
#include "gui_draw.h"
#include "gui_frontbtns.h"
#include "gui_frontmenu.h"
#include "gui_msgs.h"
#include "keeperfx.hpp"
#include "kjm_input.h"
#include "local_camera.h"
#include "map_events.h"
#include "net_state.h"
#include "player_data.h"
#include "server_roles.h"
#include "sprites.h"
#include "vidmode.h"
#include "world_stream.h"
#include "ui_safe_area.h"
#include "ui_molten.h"
#include "ui_paint.h"
#include "world_side_panel.h"
#include "world_rules.h"
#include "world_trade.h"
#include "post_inc.h"

/******************************************************************************/
#define CB_LINES       60    /* lines kept */
#define CB_TEXT        640    /* room for translated server notices, including UTF-8 */
#define CB_PLAYER_TEXT 400
#define CB_W           480   /* the box, in menu units (as the message dialogs) */
#define CB_H           112
#define CB_TEXT_X      40
#define CB_TEXT_W      400
#define CB_SHOW_MS     8000  /* a line alone (the eye) stays this long, */
#define CB_FADE_MS     3000  /* then fades (darker and darker, the last steps see-through) */
#define CB_FADE_STEPS  7
#define CB_FADED_ROWS  6
#define CB_MAX_ROWS    24
#define CB_WRAP_ROWS   8
#define CB_IN_H        34    /* the chat line under the box (1 line), in menu units */
#define CB_IN_LINE_H   20    /* extra menu units per wrapped input line */
#define CB_IN_MAX_LINES 3    /* maximum wrapped lines in the multiplayer chat input box */
#define CB_IN_GAP      6
#define CB_TALK_SPRITE 924   /* the touch chat button's picture (a speech bubble, gui2-64) */

struct ChatBoxLine {
    PlayerNumber plyr; /* -1: the server's line */
    TbClockMSec at;
    char text[CB_TEXT];
};

static struct ChatBoxLine cb_lines[CB_LINES];
static int cb_first;  /* the oldest line */
static int cb_count;
static int cb_back;   /* lines scrolled back (0: the newest is at the bottom) */
static int cb_mode = CBM_Open;
static TbBool cb_unread; /* new lines while closed: the icon blinks */

static const char *cb_mode_names[CBM_Count] = {"open", "faded (the eye)", "closed"};

static const struct ChatBoxLine *cb_line(int i)
{
    return &cb_lines[(cb_first + i) % CB_LINES];
}

static TbBool cb_typing(void)
{
    const struct UserState *ustate = get_local_user_state();
    return (ustate != NULL) && ((ustate->init_flags & UsrIF_NewMPMessage) != 0);
}

/** Test switch KFX_CHATBOX_TEST=<turn>: the box in single player too (no network needed), lines added at that turn,
 *  then the box open, +40 the eye (the lines alone), +80 closed with a new line (the icon blinks), +120 open again. */
static GameTurn cb_test_turn(void)
{
    static long t = -1;
    if (t < 0)
    {
        const char *v = getenv("KFX_CHATBOX_TEST");
        t = (v != NULL) ? max(1L, atol(v)) : 0;
    }
    return (GameTurn)t;
}

TbBool chat_box_active(void)
{
    return world_mode_active() && (world_rule_chat_box() || (cb_test_turn() > 0)) && !netstate_dedicated(); /* (D1, a rule) */
}

static void cb_set_mode(int mode);

static void cb_test_step(void)
{
    const GameTurn t0 = cb_test_turn();
    if ((t0 == 0) || !world_mode_active())
        return;
    static GameTurn last = 0;
    const GameTurn t = game.play_gameturn;
    if (t == last)
        return;
    last = t;
    if (t == t0)
    {
        chat_box_add(-1, "Server: Welcome to the test world. Be nice to each other.");
        chat_box_add(my_player_number, "hello everyone");
        chat_box_add(my_player_number, "anyone near the lava lake? my imps keep walking into it and I would like a word "
            "with whoever built the bridge there");
        chat_box_add(-1, "Server: The World Boss opens in 5 minutes.");
        chat_box_add(my_player_number, "ready");
        cb_set_mode(CBM_Open);
    }
    else if (t == t0 + 40)
        cb_set_mode(CBM_Faded);
    else if (t == t0 + 80)
    {
        cb_set_mode(CBM_Closed);
        chat_box_add(my_player_number, "a line while it is closed");
    }
    else if (t == t0 + 120)
        cb_set_mode(CBM_Open);
}

TbBool chat_box_draws_typing(void)
{
    return chat_box_active();
}

int chat_box_mode_setting(void)
{
    return cb_mode;
}

void chat_box_mode_load(int mode)
{
    if ((mode >= 0) && (mode < CBM_Count))
        cb_mode = mode;
}

static void cb_set_mode(int mode)
{
    if (mode == cb_mode)
        return;
    cb_mode = mode;
    if (mode != CBM_Closed)
        cb_unread = false;
    SYNCLOG("Chat box: %s", cb_mode_names[mode]);
    save_settings();
}

void chat_box_reset(void)
{
    cb_first = 0;
    cb_count = 0;
    cb_back = 0;
    cb_unread = false;
}

void chat_box_add(PlayerNumber plyr_idx, const char *text)
{
    struct ChatBoxLine *ln;
    if (cb_count < CB_LINES) {
        ln = &cb_lines[(cb_first + cb_count) % CB_LINES];
        cb_count++;
    } else {
        ln = &cb_lines[cb_first];
        cb_first = (cb_first + 1) % CB_LINES;
    }
    ln->plyr = plyr_idx;
    ln->at = LbTimerClock();
    snprintf(ln->text, plyr_idx < 0 ? sizeof(ln->text) : CB_PLAYER_TEXT, "%s", text);
    if (cb_back > 0) /* scrolled back: the same lines stay in view */
        cb_back = min(cb_back + 1, cb_count - 1);
    if (cb_mode == CBM_Closed)
        cb_unread = true;
}

/******************************************************************************/
/* Drawing the lines */

/** The text's scale: the message dialogs' own (draw_scrolling_text_at). */
static int cb_text_units(void)
{
    if (dbc_initialized && dbc_enabled)
        return scale_value_by_horizontal_resolution((MyScreenWidth >= 640) ? 16 : 32);
    return scale_ui_value_lofi(16);
}

/** "<name>: " before a line: its role's name (and colour) from the server, else the keeper's name. tint: the role's
 *  colour as a remap of the font (NULL: none). */
static TbBool cb_sender(const struct ChatBoxLine *ln, char *prefix, size_t size, const unsigned char **tint)
{
    const char *name = NULL;
    TbBool coloured = false;
    uint32_t rgb = 0;
    *tint = NULL;
    if (ln->plyr < 0)
        return false;
    if (roles_client_player(ln->plyr, &name, &coloured, &rgb)) {
        if (coloured)
            *tint = message_chat_name_remap(rgb);
    } else {
        const struct PlayerInfo *player = get_player(ln->plyr);
        if (player_invalid(player) || (player->player_name[0] == '\0'))
            return false;
        name = player->player_name;
    }
    snprintf(prefix, size, "%s: ", name);
    return true;
}

/** Splits a line into rows (at spaces; a word wider than a row at a letter): returns the number of rows. */
/** A piece of text's width: the game's font at `units`, or (px > 0) the Molten face at px pixels. */
static float cb_width(const char *s, int units, float px)
{
    return (px > 0.0f) ? ui_text_width(UiF_Body, px, 0.0f, s) : (float)LbTextStringWidthM(s, units);
}

static int cb_wrap(const char *text, int first_w, int rest_w, int units, short starts[], short lens[], int max_rows, float px)
{
    const int len = (int)strlen(text);
    char buf[CB_TEXT + 1];
    int n = 0;
    int pos = 0;
    while ((pos < len) && (n < max_rows))
    {
        const int avail = (n == 0) ? first_w : rest_w;
        int end = pos;
        while (end < len)
        {
            int next = end;
            while ((next < len) && (text[next] == ' '))
                next++;
            while ((next < len) && (text[next] != ' '))
                next++;
            memcpy(buf, text + pos, next - pos);
            buf[next - pos] = '\0';
            if (cb_width(buf, units, px) > (float)avail)
                break;
            end = next;
        }
        if (end == pos)
        {
            /* one word wider than the row: the letters that fit (a UTF-8 letter stays whole) */
            end = pos + 1;
            while ((end < len) && (((unsigned char)text[end] & 0xC0) == 0x80))
                end++;
            while (end < len)
            {
                int next = end + 1;
                while ((next < len) && (((unsigned char)text[next] & 0xC0) == 0x80))
                    next++;
                memcpy(buf, text + pos, next - pos);
                buf[next - pos] = '\0';
                if (cb_width(buf, units, px) > (float)avail)
                    break;
                end = next;
            }
        }
        starts[n] = (short)pos;
        lens[n] = (short)(end - pos);
        n++;
        pos = end;
        while ((pos < len) && (text[pos] == ' '))
            pos++;
    }
    return n;
}

/** The font a fade step darker (step 1..CB_FADE_STEPS-1; the nearest colours the palette has). */
static const unsigned char *cb_dark_remap(int step)
{
    static unsigned char map[CB_FADE_STEPS][256];
    static TbBool made[CB_FADE_STEPS];
    if ((step <= 0) || (step >= CB_FADE_STEPS) || (engine_palette == NULL))
        return NULL;
    if (!made[step])
    {
        const int f = 64 - step * 52 / (CB_FADE_STEPS - 1); /* 64 (as is) down to 12 */
        for (int i = 0; i < 256; i++)
        {
            const unsigned char *c = &engine_palette[3 * i];
            map[step][i] = LbPaletteFindColour(engine_palette, (unsigned char)(c[0] * f / 64), (unsigned char)(c[1] * f / 64),
                (unsigned char)(c[2] * f / 64));
        }
        made[step] = true;
    }
    return map[step];
}

/** A role's colour at a fade step, kept: the renderer keeps the remap's address and reads it when it draws the frame,
 *  later (OpenGL), so it must not be a local array (2026-11-10: a stack array here gave the renderer a different,
 *  garbage remap each frame, which filled its colour table until no role colour showed for that player). */
static const unsigned char *cb_tint_at_step(const unsigned char *tint, const unsigned char *dark)
{
    static struct { TbBool used; unsigned char map[256]; } combos[64];
    static int next;
    unsigned char both[256];
    for (int i = 0; i < 256; i++)
        both[i] = dark[tint[i]];
    for (int k = 0; k < (int)(sizeof(combos) / sizeof(combos[0])); k++)
        if (combos[k].used && (memcmp(combos[k].map, both, sizeof(both)) == 0))
            return combos[k].map;
    const int k = next;
    next = (next + 1) % (int)(sizeof(combos) / sizeof(combos[0]));
    memcpy(combos[k].map, both, sizeof(both));
    combos[k].used = true;
    return combos[k].map;
}

/** Text in the role's colour (tint, or NULL) and the fade's step (0: as is). */
static void cb_draw_text(long x, long y, int units, const char *text, const unsigned char *tint, int step)
{
    const unsigned char *dark = cb_dark_remap(step);
    const unsigned char *map = tint;
    if (dark != NULL)
        map = (tint != NULL) ? cb_tint_at_step(tint, dark) : dark;
    /* the last steps are see-through too */
    RendererSetDrawFlags((step >= CB_FADE_STEPS - 2) ? Lb_SPRITE_TRANSPAR4 : 0);
    if (map == NULL) {
        LbTextDrawResized(x, y, units, text);
        return;
    }
    const unsigned char *old_remap = LbTextGetRemap();
    LbTextSetRemap(map);
    LbTextDrawResized(x, y, units, text);
    LbTextSetRemap(old_remap);
}

struct CbRow {
    short line;
    short start;
    short len;
    TbBool first;
};

/** The lines in a text area (x, y, w, h on the screen), the newest at the bottom (what is typed is in the chat line
 *  under the box). faded: no box behind them; only lines younger than the fade, which fade; closed: none. */
static void cb_draw_lines(long x, long y, long w, long h, TbBool faded, TbBool closed)
{
    LbTextSetFont(winfont);
    const int units = cb_text_units();
    const int row_h = max(1, LbTextLineHeight() * units / 16);
    const int rows = clamp((int)(h / row_h), 1, faded ? CB_FADED_ROWS : CB_MAX_ROWS);
    const TbClockMSec now = LbTimerClock();
    const int indent = LbTextStringWidthM("  ", units);
    struct CbRow row[CB_MAX_ROWS];
    int nrows = 0;
    const int text_rows = rows;
    for (int i = cb_count - 1 - (faded ? 0 : cb_back); (i >= 0) && (nrows < text_rows) && !closed; i--)
    {
        const struct ChatBoxLine *ln = cb_line(i);
        if (faded && (now - ln->at >= CB_SHOW_MS + CB_FADE_MS))
            break;
        char prefix[40];
        const unsigned char *tint;
        const int name_w = cb_sender(ln, prefix, sizeof(prefix), &tint) ? LbTextStringWidthM(prefix, units) : 0;
        short starts[CB_WRAP_ROWS];
        short lens[CB_WRAP_ROWS];
        const int n = cb_wrap(ln->text, (int)w - name_w, (int)w - indent, units, starts, lens, CB_WRAP_ROWS, 0.0f);
        if (n == 0) {
            starts[0] = 0;
            lens[0] = 0;
        }
        for (int k = max(n, 1) - 1; (k >= 0) && (nrows < text_rows); k--)
        {
            row[nrows].line = (short)i;
            row[nrows].start = starts[k];
            row[nrows].len = lens[k];
            row[nrows].first = (k == 0);
            nrows++;
        }
    }
    const unsigned short flags_mem = RendererGetDrawFlags();
    LbTextSetWindow(x, y, w, h);
    /* in the box, the rows are centred as a whole; alone, they sit at the bottom */
    const int top = faded ? (int)h - rows * row_h : ((int)h - rows * row_h) / 2;
    for (int r = 0; r < nrows; r++)
    {
        const struct ChatBoxLine *ln = cb_line(row[r].line);
        int step = 0; /* the fade: darker and darker, the last steps see-through */
        if (faded)
        {
            const TbClockMSec age = now - ln->at;
            if (age >= CB_SHOW_MS)
                step = min(CB_FADE_STEPS - 1, (int)((age - CB_SHOW_MS) * CB_FADE_STEPS / CB_FADE_MS) + 1);
        }
        const int ry = top + (rows - 1 - r) * row_h;
        int rx = 0;
        if (row[r].first)
        {
            char prefix[40];
            const unsigned char *tint;
            if (cb_sender(ln, prefix, sizeof(prefix), &tint))
            {
                cb_draw_text(0, ry, units, prefix, tint, step);
                rx = LbTextStringWidthM(prefix, units);
            }
        } else
            rx = indent;
        char seg[CB_TEXT];
        memcpy(seg, ln->text + row[r].start, row[r].len);
        seg[row[r].len] = '\0';
        cb_draw_text(rx, ry, units, seg, NULL, step);
    }
    RendererSetDrawFlags(flags_mem);
    LbTextSetWindow(0, 0, MyScreenWidth, MyScreenHeight);
}

/******************************************************************************/
/* The modern look */

static struct UmHost cb_host;

static void cb_eye(struct GuiButton *gbtn);
static void cb_talk(struct GuiButton *gbtn);
static void cb_input_rect(long *x, long *y, long *w, long *h);
static TbBool cb_touch_ui(void);

/** The box's button whose click is `fn` (NULL: none on screen). */
static struct GuiButton *cb_button(Gf_Btn_Callback fn)
{
    const MenuNumber mnu = menu_id_to_number(GMnu_CHAT_BOX);
    if (mnu < 0)
        return NULL;
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) != 0) && (gbtn->gmenu_idx == mnu) && (gbtn->click_event == fn))
            return gbtn;
    }
    return NULL;
}

/** A colour a fade step on (0: as it is; the last steps nearly gone). */
static UiColour cb_faded(UiColour col, int step)
{
    if (step <= 0)
        return col;
    const uint32_t a = (col >> 24) & 0xFF;
    const uint32_t na = a * (uint32_t)(CB_FADE_STEPS - step) / (uint32_t)CB_FADE_STEPS;
    return (col & 0x00FFFFFFu) | (na << 24);
}

/** Wrap a typed input string (optionally with trailing caret) into up to max_rows lines.
 *  Returns the number of wrapped lines (may exceed CB_IN_MAX_LINES if max_rows > CB_IN_MAX_LINES). */
static int cb_wrap_typed(const char *src, TbBool caret, char *buf, size_t buf_size,
                         int max_w, int units, float molten_px,
                         short *starts, short *lens, int max_rows)
{
    snprintf(buf, buf_size, "%s%s", (src != NULL) ? src : "", caret ? "_" : "");
    if (buf[0] == '\0')
        return 0;
    const int n = cb_wrap(buf, max(1, max_w), max(1, max_w), units, starts, lens, max_rows, molten_px);
    return max(n, 1);
}

int chat_box_wrap_private(const char *text, char rows[][CHAT_LOBBY_COLS], int cap, int *scroll, float width, float px)
{
    short starts[CB_WRAP_ROWS], lengths[CB_WRAP_ROWS];
    const int n = cb_wrap(text, (int)width, (int)width, 16, starts, lengths, CB_WRAP_ROWS, px);
    int count = 0;
    for (int j = n - 1; j >= 0 && count < cap; --j) {
        if (*scroll > 0) {
            --*scroll;
            continue;
        }
        snprintf(rows[count++], CHAT_LOBBY_COLS, "%.*s", (int)lengths[j], text + starts[j]);
    }
    return count;
}

/** How many lines (1..CB_IN_MAX_LINES) the current typed message occupies for input box width `iw`. */
static int cb_input_line_count(long iw, int units)
{
    if (!cb_typing() || (local_state.mp_message_text[0] == '\0'))
        return 1;
    char buf[PLAYER_MP_MESSAGE_LEN + 4];
    short starts[CB_IN_MAX_LINES + 1];
    short lens[CB_IN_MAX_LINES + 1];
    int n;
    if (world_side_hud_modern())
    {
        const float u = world_side_hud_unit();
        const float px = 15.0f * u;
        const int lw = max(1, (int)((float)iw - 24.0f * u));
        n = cb_wrap_typed(local_state.mp_message_text, true, buf, sizeof(buf), lw, 16, px, starts, lens, CB_IN_MAX_LINES);
    } else
    {
        LbTextSetFont(winfont);
        const long h1 = (CB_IN_H * units + 8) / 16;
        const long pad = max(4L, h1 / 4);
        n = cb_wrap_typed(local_state.mp_message_text, true, buf, sizeof(buf), (int)max(1L, iw - 2 * pad), cb_text_units(), 0.0f, starts, lens, CB_IN_MAX_LINES);
    }
    return clamp(n, 1, CB_IN_MAX_LINES);
}

/** The box (box: x, y, w, h its rectangle, its eye and touch button from its buttons) or the lines alone (x, y, w, h
 *  their area; faded: only the young lines, which fade; closed: none), and the chat line under it while typing, on one
 *  canvas in the Molten look. */
static void cb_molten(long x, long y, long w, long h, TbBool box, TbBool faded, TbBool closed)
{
    const float u = world_side_hud_unit();
    const TbBool flat = um_host_flat();
    const struct UmStyle st = {u, flat};
    const int m = (!flat) ? (int)ceilf(um_window_margin(&st) * 0.7f) : (int)ceilf(6.0f * u);
    struct GuiButton *eye = box ? cb_button(cb_eye) : NULL;
    struct GuiButton *talk = box ? cb_button(cb_talk) : NULL;
    if ((talk != NULL) && ((talk->flags & LbBtnF_Visible) == 0))
        talk = NULL;
    const TbBool typing = cb_typing();
    long ix = 0, iy = 0, iw = 0, ih = 0;
    if (typing)
        cb_input_rect(&ix, &iy, &iw, &ih);
    /* the words: right of the eye and the touch button */
    const float pad = 12.0f * u;
    float tx0 = (float)x, tx1 = (float)(x + w), ty0 = (float)y, ty1 = (float)(y + h);
    if (box)
    {
        long left = x;
        if (eye != NULL)
            left = max(left, eye->scr_pos_x + eye->width);
        if (talk != NULL)
            left = max(left, talk->scr_pos_x + talk->width);
        tx0 = (float)left + pad;
        tx1 = (float)(x + w) - pad - 6.0f * u;
        ty0 = (float)y + 8.0f * u;
        ty1 = (float)(y + h) - 8.0f * u;
    }
    const float px = 15.0f * u, row_h = px * 1.32f, tw = max(1.0f, tx1 - tx0);
    const int rows = clamp((int)((ty1 - ty0) / row_h), 1, faded ? CB_FADED_ROWS : CB_MAX_ROWS);
    const TbClockMSec now = LbTimerClock();
    const float indent = ui_text_width(UiF_Body, px, 0.0f, "  ");
    struct CbRow row[CB_MAX_ROWS];
    int step_of[CB_MAX_ROWS];
    int nrows = 0;
    for (int i = cb_count - 1 - (faded ? 0 : cb_back); (i >= 0) && (nrows < rows) && !closed; i--)
    {
        const struct ChatBoxLine *ln = cb_line(i);
        const TbClockMSec age = now - ln->at;
        if (faded && (age >= CB_SHOW_MS + CB_FADE_MS))
            break;
        int step = 0;
        if (faded && (age >= CB_SHOW_MS))
            step = min(CB_FADE_STEPS - 1, (int)((age - CB_SHOW_MS) * CB_FADE_STEPS / CB_FADE_MS) + 1);
        char prefix[40];
        const unsigned char *tint;
        const float name_w = cb_sender(ln, prefix, sizeof(prefix), &tint) ? ui_text_width(UiF_Body, px, 0.0f, prefix) : 0.0f;
        short starts[CB_WRAP_ROWS];
        short lens[CB_WRAP_ROWS];
        const int n = cb_wrap(ln->text, (int)(tw - name_w), (int)(tw - indent), 16, starts, lens, CB_WRAP_ROWS, px);
        if (n == 0) {
            starts[0] = 0;
            lens[0] = 0;
        }
        for (int k = max(n, 1) - 1; (k >= 0) && (nrows < rows); k--)
        {
            row[nrows].line = (short)i;
            row[nrows].start = starts[k];
            row[nrows].len = lens[k];
            row[nrows].first = (k == 0);
            step_of[nrows] = step;
            nrows++;
        }
    }
    if (!box && (nrows == 0) && !typing)
        return;
    /* the canvas: the box (or the lines) and the chat line under it */
    long ux0 = x, uy0 = y, ux1 = x + w, uy1 = y + h;
    if (!box && (nrows == 0))
        ux0 = ix, uy0 = iy, ux1 = ix + iw, uy1 = iy + ih; /* (the chat line alone) */
    if (typing)
    {
        ux0 = min(ux0, ix);
        uy0 = min(uy0, iy);
        ux1 = max(ux1, ix + iw);
        uy1 = max(uy1, iy + ih);
    }
    const TbBool caret = !ui_edit_all_selected() && ((now / 500) % 2 == 0);
    /* all that the canvas shows, for its key */
    uint32_t hsh = um_hash("%d %d %d %d", nrows, (int)typing, cb_back, cb_count);
    for (int r = 0; r < nrows; r++)
        hsh = hsh * 31u + um_hash("%d %d %d %d %d", row[r].line, row[r].start, row[r].len, step_of[r], (int)cb_line(row[r].line)->at);
    if (typing)
        hsh = hsh * 31u + um_hash("%s %d %d %ld %ld %ld %ld", local_state.mp_message_text, (int)caret, (int)ui_edit_all_selected(), ix, iy, iw, ih);
    const struct GuiButton *pics[2] = {eye, talk};
    int pic_state[2] = {0, 0};
    for (int k = 0; k < 2; k++)
    {
        const struct GuiButton *b = pics[k];
        if (b == NULL)
            continue;
        pic_state[k] = 1 + (((b->flags & LbBtnF_Enabled) != 0) ? 2 : 0) + (((b->flags & LbBtnF_MouseOver) != 0) ? 4 : 0) +
            (((b->button_state_left_pressed != 0) || (b->button_state_right_pressed != 0)) ? 8 : 0);
    }
    const int cw = (int)(ux1 - ux0) + 2 * m, ch = (int)(uy1 - uy0) + 2 * m;
    char key[220];
    snprintf(key, sizeof(key), "%ld %ld %ld %ld %d %d %.4f %d %d%d%d %08x %d %d", x, y, ux0, uy0, cw, ch, (double)u, (int)flat,
        (int)box, (int)faded, (int)closed, (unsigned)hsh, pic_state[0], pic_state[1]);
    cb_host.name = "chat";
    cb_host.slot = cb_typing() && world_trade_ui_open() ? UmSl_Edit : UmSl_Front;
    if (cb_host.gen < 0x30000000u)
        cb_host.gen = 0x30000000u; /* (its own numbers in that slot) */
    if (um_host_begin(&cb_host, cw, ch, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &cb_host.canvas;
        ui_canvas_clear(c);
        const float ox = (float)(ux0 - m), oy = (float)(uy0 - m);
        if (box)
        {
            const float x0 = (float)x - ox, y0 = (float)y - oy, x1 = x0 + (float)w, y1 = y0 + (float)h;
            if (flat)
                um_window(c, &st, x0, y0, x1, y1);
            else
            {
                /* see-through glass, as the message box */
                const float r = 14.0f * u;
                ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(24, 16, 12, 120), UIC(10, 7, 5, 150), false);
                ui_fill_rrect(c, x0 + 1.0f, y0 + 1.0f, x1 - 1.0f, y0 + (y1 - y0) * 0.4f, r, UIC(255, 226, 190, 16), UIC(255, 226, 190, 0), false);
                ui_stroke_rrect(c, x0, y0, x1, y1, r, max(1.0f, u), UIC(255, 214, 170, 70));
            }
            /* the eye (the game's picture without its frame) and the touch chat button */
            for (int k = 0; k < 2; k++)
            {
                const struct GuiButton *b = pics[k];
                if (b == NULL)
                    continue;
                const TbBool on = ((b->flags & LbBtnF_Enabled) != 0);
                const TbBool hot = on && ((b->flags & LbBtnF_MouseOver) != 0);
                const TbBool pressed = on && ((b->button_state_left_pressed != 0) || (b->button_state_right_pressed != 0));
                const float r = (float)min(b->width, b->height) * 0.5f;
                const float cx = (float)b->scr_pos_x - ox + (float)b->width * 0.5f, cy = (float)b->scr_pos_y - oy + (float)b->height * 0.5f;
                const long spr = (b == eye) ? b->sprite_idx + (pressed ? 0 : 1) : CB_TALK_SPRITE;
                um_icon_draw(c, spr, cx - r * 1.4f, cy - r * 1.4f, cx + r * 1.4f, cy + r * 1.4f, (b == eye) ? 0.62f : 0.8f,
                    on ? (hot ? 1.15f : (pressed ? 0.8f : 1.0f)) : 0.4f);
            }
        }
        /* the lines: in the box centred as a whole, alone at the bottom */
        if (nrows > 0)
        {
            ui_canvas_clip(c, (int)(tx0 - ox), (int)(ty0 - oy), (int)(tx1 - ox) + 1, (int)(ty1 - oy) + 1);
            const float top = faded ? (ty1 - (float)rows * row_h) : (ty0 + ((ty1 - ty0) - (float)rows * row_h) * 0.5f);
            for (int r = 0; r < nrows; r++)
            {
                const struct ChatBoxLine *ln = cb_line(row[r].line);
                const float ry = top + (float)(rows - 1 - r) * row_h - oy;
                float rx = tx0 - ox;
                if (row[r].first)
                {
                    char prefix[40];
                    const unsigned char *tint;
                    if (cb_sender(ln, prefix, sizeof(prefix), &tint))
                    {
                        /* the name in its role's colour, else gold */
                        const char *nm = NULL;
                        TbBool coloured = false;
                        uint32_t rgb = 0;
                        UiColour ncol = UM_GOLD;
                        if (roles_client_player(ln->plyr, &nm, &coloured, &rgb) && coloured)
                            ncol = UIC((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255);
                        ui_text_box(c, UiF_Body, px, rx, ry, tw, row_h, 0, cb_faded(ncol, step_of[r]), 0.0f, true, prefix);
                        rx += ui_text_width(UiF_Body, px, 0.0f, prefix);
                    }
                } else
                    rx += indent;
                char seg[CB_TEXT];
                memcpy(seg, ln->text + row[r].start, row[r].len);
                seg[row[r].len] = '\0';
                ui_text_box(c, UiF_Body, px, rx, ry, max(1.0f, tx1 - ox - rx), row_h, 0,
                    cb_faded((ln->plyr < 0) ? UM_SOFT : UM_TEXT, step_of[r]), 0.0f, true, seg);
            }
            ui_canvas_unclip(c);
        }
        /* the chat line: its own glass box under the chat box, lit along its edge while it takes the keys */
        if (typing)
        {
            const float x0 = (float)ix - ox, y0 = (float)iy - oy, x1 = x0 + (float)iw, y1 = y0 + (float)ih;
            const float r = flat ? 0.0f : 10.0f * u;
            if (flat)
                um_window(c, &st, x0, y0, x1, y1);
            else
            {
                ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(20, 13, 10, 190), UIC(8, 6, 4, 210), false);
                ui_glow_rrect(c, x0, y0, x1, y1, r, 6.0f * u, UIC(255, 170, 80, 40));
                ui_stroke_rrect(c, x0, y0, x1, y1, r, max(1.0f, u), UIC(255, 200, 120, 150));
            }
            const float lx0 = x0 + 12.0f * u, lx1 = x1 - 12.0f * u;
            const float lw = max(1.0f, lx1 - lx0);
            ui_canvas_clip(c, (int)lx0, (int)y0, (int)lx1 + 1, (int)y1 + 1);
            if (local_state.mp_message_text[0] == '\0')
            {
                ui_text_box(c, UiF_Body, px, lx0, y0, lw, y1 - y0, 0, UM_DIM, 0.0f, true,
                    cb_touch_ui() ? world_text("Type a message") : world_text("Type a message (Enter sends, Esc closes)"));
                if (caret)
                    ui_text_box(c, UiF_Body, px, lx0 - ui_text_width(UiF_Body, px, 0.0f, "_") * 0.5f, y0, lw, y1 - y0, 0, UM_BRIGHT, 0.0f,
                        true, "_");
            } else
            {
                char text[PLAYER_MP_MESSAGE_LEN + 4];
                short starts[CB_IN_MAX_LINES];
                short lens[CB_IN_MAX_LINES];
                const int nlines = cb_wrap_typed(local_state.mp_message_text, caret, text, sizeof(text),
                    (int)lw, 16, px, starts, lens, CB_IN_MAX_LINES);
                const float total_h = (float)nlines * row_h;
                const float ty_start = y0 + max(0.0f, ((y1 - y0) - total_h) * 0.5f);
                for (int lr = 0; lr < nlines; lr++)
                {
                    char seg[PLAYER_MP_MESSAGE_LEN + 4];
                    const int slen = min((int)lens[lr], (int)sizeof(seg) - 1);
                    memcpy(seg, text + starts[lr], slen);
                    seg[slen] = '\0';
                    if (ui_edit_all_selected())
                    {
                        const float top = ty_start + (float)lr * row_h;
                        ui_fill_rrect(c, lx0, top, lx0 + ui_text_width(UiF_Body,px,0,seg), top + row_h,
                            0, UIC(126,66,23,255), UIC(100,47,12,255), false);
                    }
                    ui_text_box(c, UiF_Body, px, lx0, ty_start + (float)lr * row_h, lw, row_h, 0, UM_BRIGHT, 0.0f, true, seg);
                }
            }
            ui_canvas_unclip(c);
        }
        um_host_painted(&cb_host, t0);
    }
    um_host_show(&cb_host, (int)(ux0 - m), (int)(uy0 - m));
}

/** The box's background: the Molten look paints all of it (world_ui_menu_paints keeps its buttons from drawing). */
static void cb_menu_draw(struct GuiMenu *gmnu)
{
    if (!world_side_hud_modern())
    {
        gui_round_glass_background(gmnu);
        return;
    }
    if (gmnu->visual_state == 1)
    {
        gmnu->fade_time = 1;
        gmnu->visual_state = 2; /* (there at once, as the modern menus) */
    }
    if (gmnu->visual_state != 2)
        return;
    cb_molten(gmnu->pos_x, gmnu->pos_y, gmnu->width, gmnu->height, true, false, false);
}

/******************************************************************************/
/* The box */

static void cb_area_draw(struct GuiButton *gbtn);
static void cb_area_maintain(struct GuiButton *gbtn);
static void cb_talk_draw(struct GuiButton *gbtn);

static struct GuiButtonInit chat_box_buttons[] = {
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL,    NULL, NULL, 0, CB_TEXT_X, 4, CB_TEXT_X, 4, CB_TEXT_W, CB_H - 8, cb_area_draw, 0, GUIStr_Empty, 0, {0}, 0, cb_area_maintain },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, cb_eye,  NULL, NULL, 0,   4, 4,   4, 4, 30, 24, gui_area_new_normal_button, GPS_message_message_btn_show_act, GUIStr_Empty, 0, {0}, 0, NULL },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, cb_talk, NULL, NULL, 0,   4, CB_H - 28, 4, CB_H - 28, 30, 24, cb_talk_draw, CB_TALK_SPRITE, GUIStr_Empty, 0, {0}, 0, NULL },
  {               -1, BID_DEFAULT, 0, 0, NULL,    NULL, NULL, 0,   0, 0,   0, 0,  0,  0, NULL, 0, 0, 0, {0}, 0, NULL },
};

struct GuiMenu chat_box_menu =
 { GMnu_CHAT_BOX, 0, 4, chat_box_buttons, 160, POS_SCRBTM, CB_W, CB_H, cb_menu_draw, 0, NULL, NULL, 0, 0, 0,};

/** The menus' scale (create_menu's). */
static int cb_menu_units(void)
{
    int units = min((int)units_per_pixel, units_per_pixel_min * 16 / 10);
    if (CB_W * units > RendererPhysicalWidth() * 16)
        units = RendererPhysicalWidth() * 16 / CB_W;
    if (CB_H * units > RendererPhysicalHeight() * 16)
        units = RendererPhysicalHeight() * 16 / CB_H;
    return max(units, 1);
}

/* Android: the keyboard's height over the game's surface, from the app (GameActivity, the IME inset; SDLSurface's
   onApplyWindowInsets): the pixels of the surface it covers and the surface's height then */
static volatile int cb_ime_covered, cb_ime_view_h;

#ifdef KFX_ANDROID
void Java_org_keeperrecomped_game_GameActivity_imeInset(void *env, void *cls, int covered, int view_h);
__attribute__((visibility("default"))) void Java_org_keeperrecomped_game_GameActivity_imeInset(void *env, void *cls, int covered,
    int view_h)
{
    (void)env;
    (void)cls;
    cb_ime_covered = max(0, covered);
    cb_ime_view_h = max(0, view_h);
}
#endif

/** The keyboard's height on the game's screen (0: none; test switch KFX_CHATBOX_IME=<percent of the height>). */
long chat_keyboard_height(TbBool typing)
{
    static int test = -1;
    if (test < 0)
    {
        const char *v = getenv("KFX_CHATBOX_IME");
        test = (v != NULL) ? clamp(atoi(v), 0, 80) : 0;
    }
    if (test > 0)
        return typing ? (long)MyScreenHeight * test / 100 : 0;
    const int covered = cb_ime_covered, view_h = cb_ime_view_h;
    if ((covered <= 0) || (view_h <= 0))
        return 0;
    return (long)covered * (long)MyScreenHeight / view_h;
}

/** The touch chat button: Android (test switch KFX_CHATBOX_TOUCH=1 on a PC). */
static TbBool cb_touch_ui(void)
{
#ifdef KFX_ANDROID
    return true;
#else
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_CHATBOX_TOUCH") != NULL) ? 1 : 0;
    return on != 0;
#endif
}

/** The lowest edge of the box and its chat line: the screen's bottom (the user, 2026-11-10: it no longer moves up
 *  above a message dialog; the two never show together, see chat_box_turn), above the keyboard while one is up. */
static long cb_bottom(void)
{
    const long kb = chat_keyboard_height(cb_typing());
    return max(64L, (long)ui_safe_bottom_edge() - kb);
}

/** A message dialog is up: an event's text, a battle, a dungeon special. */
static TbBool cb_dialog_up(void)
{
    return menu_is_active(GMnu_TEXT_INFO) || menu_is_active(GMnu_BATTLE) || menu_is_active(GMnu_DUNGEON_SPECIAL);
}

/** Where the box is: against the event column, to the screen's right edge, at the bottom. */
struct CbGeom {
    long x;
    long y;
    long w;
    long h;
    int units;
};

static void cb_geometry(struct CbGeom *g)
{
    g->units = cb_menu_units();
    long left = -1;
    for (int i = 0; (i < ACTIVE_BUTTONS_COUNT) && (left < 0); i++)
    {
        const struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) != 0) && (gbtn->id_num == BID_MSG_EV01))
            left = gbtn->pos_x + gbtn->width;
    }
    if (left < 0) /* no side panel: where the message dialogs start */
        left = ((160L * (long)units_per_pixel) >> 4) * (long)pixel_size;
    g->x = max((long)ui_safe_left, min(left, (long)ui_safe_right_edge() - 64));
    g->w = ui_safe_right_edge() - g->x;
    g->h = (CB_H * g->units + 8) / 16;
    /* while typing, the chat line takes the bottom (scaling up to 3 lines) and the box stands on it */
    const int in_lines = cb_typing() ? cb_input_line_count(g->w, g->units) : 0;
    const int in_h_units = (in_lines > 0) ? (CB_IN_H + (in_lines - 1) * CB_IN_LINE_H) : 0;
    const long line = (in_lines > 0) ? ((in_h_units + CB_IN_GAP) * g->units + 8) / 16 : 0;
    g->y = max(0L, cb_bottom() - line - g->h);
}

/** The chat line's rectangle: under the box, as wide as it, scaled to 1..3 wrapped lines. */
static void cb_input_rect(long *x, long *y, long *w, long *h)
{
    struct CbGeom g;
    cb_geometry(&g);
    const int in_lines = cb_input_line_count(g.w, g.units);
    const int in_h_units = CB_IN_H + (in_lines - 1) * CB_IN_LINE_H;
    *x = g.x;
    *w = g.w;
    *h = (in_h_units * g.units + 8) / 16;
    *y = max(0L, cb_bottom() - *h);
}

static long cb_scaled(const struct CbGeom *g, int menu_units)
{
    return (menu_units * g->units + 8) / 16;
}

/** The box and its buttons: the eye at the top left, the touch chat button under it (Android), the lines right of them. */
static void cb_place(void)
{
    const MenuNumber mnu = menu_id_to_number(GMnu_CHAT_BOX);
    if (mnu < 0)
        return;
    struct GuiMenu *amnu = get_active_menu(mnu);
    struct CbGeom g;
    cb_geometry(&g);
    amnu->pos_x = g.x;
    amnu->pos_y = g.y;
    amnu->width = g.w;
    amnu->height = g.h;
    const long edge = cb_scaled(&g, 4);
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->gmenu_idx != mnu))
            continue;
        long bx = g.x + edge;
        long by = g.y + edge;
        if (gbtn->click_event == cb_talk) {
            by = g.y + g.h - edge - gbtn->height;
            if (cb_touch_ui())
                gbtn->flags |= LbBtnF_Visible | LbBtnF_Enabled;
            else {
                gbtn->flags &= ~(LbBtnF_Visible | LbBtnF_Enabled);
                bx = -4000; /* (no touch: not there) */
            }
        } else if (gbtn->click_event != cb_eye) { /* the lines */
            bx = g.x + cb_scaled(&g, CB_TEXT_X);
            gbtn->width = max(1L, g.w - cb_scaled(&g, CB_TEXT_X) - cb_scaled(&g, 8));
        }
        gbtn->pos_x = bx;
        gbtn->scr_pos_x = bx;
        gbtn->pos_y = by;
        gbtn->scr_pos_y = by;
    }
}

/** The box's text area where the box would be (for the lines alone). */
static void cb_text_rect(long *x, long *y, long *w, long *h)
{
    struct CbGeom g;
    cb_geometry(&g);
    *x = g.x + cb_scaled(&g, CB_TEXT_X);
    *y = g.y + cb_scaled(&g, 4);
    *w = max(1L, g.w - cb_scaled(&g, CB_TEXT_X) - cb_scaled(&g, 8));
    *h = cb_scaled(&g, CB_H - 8);
}

static TbBool cb_box_wanted(void)
{
    if (!local_state.show_gui || (get_local_view_type() != PVT_DungeonTop))
        return false;
    return (cb_mode == CBM_Open) || cb_typing(); /* typing opens it for a while */
}

static TbBool cb_box_on_screen(void)
{
    const MenuNumber mnu = menu_id_to_number(GMnu_CHAT_BOX);
    return (mnu >= 0) && get_active_menu(mnu)->is_turned_on;
}

void chat_box_turn(void)
{
    cb_test_step();
    /* the box and a message dialog share the bottom of the screen and never show together (the user, 2026-11-10):
       a dialog opening closes the box (as its icon would), and the box opening (its icon, or typing) closes the
       dialog that is up (as its tick would; its event stays in the column) */
    static TbBool dialog_was_up = false;
    static TbBool box_was_wanted = false;
    const TbBool dialog_up = chat_box_active() && cb_dialog_up();
    if (dialog_up && !dialog_was_up && (cb_mode == CBM_Open))
        cb_set_mode(CBM_Closed);
    /* Keep public lines in their own buffer but don't put that window behind Team chat. */
    const TbBool want = chat_box_active() && !hh_ui_open() && cb_box_wanted();
    if (want && !box_was_wanted && dialog_up && dialog_was_up)
    {
        SYNCLOG("Chat box: opened over a message dialog, which closes");
        turn_off_event_box_if_necessary(my_player_number, my_visible_event_idx);
        turn_off_menu(GMnu_TEXT_INFO);
        turn_off_menu(GMnu_BATTLE);
        turn_off_menu(GMnu_DUNGEON_SPECIAL);
    }
    dialog_was_up = chat_box_active() && cb_dialog_up();
    box_was_wanted = want;
    if (want && !menu_is_active(GMnu_CHAT_BOX))
        turn_on_menu(GMnu_CHAT_BOX);
    else if (!want && menu_is_active(GMnu_CHAT_BOX))
        turn_off_menu(GMnu_CHAT_BOX);
    if (want)
        cb_place();
}

static void cb_area_draw(struct GuiButton *gbtn)
{
    cb_draw_lines(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, gbtn->height, false, false);
}

static void cb_scroll(int lines)
{
    cb_back = clamp(cb_back + lines, 0, max(0, cb_count - 1));
}

static void cb_area_maintain(struct GuiButton *gbtn)
{
    cb_place();
    if (!wheel_scrolled_up && !wheel_scrolled_down)
        return;
    const MenuNumber mnu = menu_id_to_number(GMnu_CHAT_BOX);
    if ((mnu < 0) || (first_monopoly_menu() >= 0))
        return;
    const struct GuiMenu *amnu = get_active_menu(mnu);
    const long mouse_x = GetMouseX();
    const long mouse_y = GetMouseY();
    if ((mouse_x < amnu->pos_x) || (mouse_x >= amnu->pos_x + amnu->width) || (mouse_y < amnu->pos_y)
     || (mouse_y >= amnu->pos_y + amnu->height))
        return;
    /* the wheel over the box goes through its lines (not the camera's zoom) */
    cb_scroll(wheel_scrolled_up ? 1 : -1);
    wheel_scrolled_up = false;
    wheel_scrolled_down = false;
    clear_key_pressed(KC_MOUSEWHEEL_UP);
    clear_key_pressed(KC_MOUSEWHEEL_DOWN);
}

static void cb_eye(struct GuiButton *gbtn)
{
    cb_set_mode(CBM_Faded);
}

/** The touch chat button: the chat line opens and takes the keys, and the phone's keyboard comes up (again, when it was
 *  put away while typing). */
static void cb_talk(struct GuiButton *gbtn)
{
    struct UserState *ustate = get_local_user_state();
    if (user_state_invalid(ustate))
        return;
    ustate->init_flags |= UsrIF_NewMPMessage;
    LbStartTextInput();
    SYNCLOG("Chat box: the chat line opened");
}

TbBool chat_box_trade_inputs(void)
{
    if (get_local_view_type() != PVT_DungeonTop)
        return false;
    const struct GuiButton *talk = cb_touch_ui() && cb_box_on_screen() ? cb_button(cb_talk) : NULL;
    const TbBool tap = talk && (talk->flags & LbBtnF_Visible) && left_button_clicked &&
        GetMouseX() >= talk->scr_pos_x && GetMouseX() < talk->scr_pos_x + talk->width &&
        GetMouseY() >= talk->scr_pos_y && GetMouseY() < talk->scr_pos_y + talk->height;
    if (!tap && !is_key_pressed(KC_RETURN,KMod_NONE) && !is_key_pressed(KC_NUMPADENTER,KMod_NONE))
        return false;
    clear_key_pressed(KC_RETURN);
    clear_key_pressed(KC_NUMPADENTER);
    left_button_clicked = left_button_released = 0;
    cb_talk(NULL);
    return true;
}

/** The classic look's touch button: the speech bubble (the modern look paints it in cb_molten). */
static void cb_talk_draw(struct GuiButton *gbtn)
{
    if ((gbtn->flags & LbBtnF_Visible) == 0)
        return;
    const struct TbSprite *spr = get_panel_sprite(CB_TALK_SPRITE);
    if ((spr == NULL) || (spr->SHeight < 1) || (spr->SWidth < 1))
        return;
    const long sh = max(1, gbtn->height * 8 / 10);
    const long sw = max(1L, spr->SWidth * sh / spr->SHeight);
    LbSpriteDrawScaled(gbtn->scr_pos_x + (gbtn->width - sw) / 2, gbtn->scr_pos_y + (gbtn->height - sh) / 2, spr, sw, sh);
}

/* (2026-12-12, "The Player Chat allows for very few characters. Allow to write all the way to the far right end of
   the box": typing stopped at 450 of the game font's pixels, a third of the line on a large screen) */
TbBool chat_box_typed_fits(const char *text)
{
    long x, y, w, h;
    cb_input_rect(&x, &y, &w, &h);
    char buf[PLAYER_MP_MESSAGE_LEN + 4];
    short starts[CB_IN_MAX_LINES + 2];
    short lens[CB_IN_MAX_LINES + 2];
    int n;
    if (world_side_hud_modern())
    {
        /* cb_molten's chat line: 12 units in from each end, the body font at 15 units, up to CB_IN_MAX_LINES lines */
        const float u = world_side_hud_unit();
        const float lw = max(1.0f, (float)w - 24.0f * u);
        n = cb_wrap_typed(text, true, buf, sizeof(buf), (int)lw, 16, 15.0f * u, starts, lens, CB_IN_MAX_LINES + 1);
    } else
    {
        LbTextSetFont(winfont);
        const long h1 = (CB_IN_H * cb_menu_units() + 8) / 16;
        const long pad = max(4L, h1 / 4);
        n = cb_wrap_typed(text, true, buf, sizeof(buf), (int)max(1L, w - 2 * pad), cb_text_units(), 0.0f, starts, lens, CB_IN_MAX_LINES + 1);
    }
    return n <= CB_IN_MAX_LINES;
}

/** The classic look's chat line: a dark see-through box and the game's font, up to 3 wrapped lines. */
static void cb_draw_input_classic(void)
{
    long x, y, w, h;
    cb_input_rect(&x, &y, &w, &h);
    const unsigned short flags_mem = RendererGetDrawFlags();
    RendererSetDrawFlags(Lb_SPRITE_TRANSPAR4);
    LbDrawBox(x, y, w, h, 0);
    RendererSetDrawFlags(flags_mem);
    LbTextSetFont(winfont);
    const int units = cb_text_units();
    const long h1 = (CB_IN_H * cb_menu_units() + 8) / 16;
    const long pad = max(4L, h1 / 4);
    char text[PLAYER_MP_MESSAGE_LEN + 4];
    short starts[CB_IN_MAX_LINES];
    short lens[CB_IN_MAX_LINES];
    const TbBool caret = !ui_edit_all_selected() && ((LbTimerClock() / 500) % 2 == 0);
    const int nlines = cb_wrap_typed(local_state.mp_message_text, caret, text, sizeof(text),
        (int)max(1L, w - 2 * pad), units, 0.0f, starts, lens, CB_IN_MAX_LINES);
    LbTextSetWindow(x + pad, y, max(1L, w - 2 * pad), h);
    const int row_h = max(1, LbTextLineHeight() * units / 16);
    const int y0 = max(0, (int)(h - nlines * row_h) / 2);
    for (int r = 0; r < nlines; r++)
    {
        char seg[PLAYER_MP_MESSAGE_LEN + 4];
        const int slen = min((int)lens[r], (int)sizeof(seg) - 1);
        memcpy(seg, text + starts[r], slen);
        seg[slen] = '\0';
        if (ui_edit_all_selected())
            LbDrawBox(x + pad, y + y0 + r * row_h, (long)cb_width(seg, units, 0), row_h, 148);
        LbTextDrawResized(0, y0 + r * row_h, units, seg);
    }
    LbTextSetWindow(0, 0, MyScreenWidth, MyScreenHeight);
}

void chat_box_draw_faded(void)
{
    if (!chat_box_active() || hh_ui_open() || cb_box_on_screen())
        return;
    if (cb_dialog_up() && !cb_typing()) /* the lines alone would lie over the dialog at the bottom */
        return;
    const TbBool closed = (cb_mode == CBM_Closed);
    if (closed && !cb_typing())
        return;
    long x;
    long y;
    long w;
    long h;
    cb_text_rect(&x, &y, &w, &h);
    if (world_side_hud_modern())
        cb_molten(x, y, w, h, false, true, closed);
    else
    {
        cb_draw_lines(x, y, w, h, true, closed);
        if (cb_typing())
            cb_draw_input_classic();
    }
}

/* The trade window is submitted after the HUD. Keep an active conversation
 * readable over the offers, including when the chat was previously faded. */
void chat_box_trade_draw(void)
{
    if (!cb_typing() || !chat_box_active() || !cb_box_on_screen())
        return;
    struct GuiMenu *menu = get_active_menu(menu_id_to_number(GMnu_CHAT_BOX));
    cb_menu_draw(menu);
    if (!world_side_hud_modern())
    {
        long x,y,w,h;
        cb_text_rect(&x,&y,&w,&h);
        cb_draw_lines(x,y,w,h,false,false);
        cb_draw_input_classic();
    }
}

/** The classic look draws the chat line under an open box here (the modern one paints it with the box). */
void chat_box_draw_input(void)
{
    if (!chat_box_active() || !cb_box_on_screen() || !cb_typing() || world_side_hud_modern())
        return;
    cb_draw_input_classic();
}

/******************************************************************************/
/* The chat icon */

TbBool chat_box_icon_button(const struct GuiButton *gbtn)
{
    return (gbtn->content.lval == 0) && chat_box_active();
}

long event_button_slot(const struct GuiButton *gbtn)
{
    return gbtn->content.lval - (chat_box_active() ? 1 : 0);
}

void chat_box_icon_draw(struct GuiButton *gbtn)
{
    const int units = simple_gui_panel_sprite_height_units_per_px(gbtn, GPS_message_rpanel_msg_questn_act, 100);
    draw_gui_panel_sprite_left(gbtn->scr_pos_x, gbtn->scr_pos_y, units, GPS_message_rpanel_msg_blank_std);
    /* the keeper's face in it (as chat lines had it), which blinks for new lines while the box is closed */
    if (cb_unread && ((LbTimerClock() / 400) % 2 != 0))
        return;
    const struct TbSprite *face = get_panel_sprite(get_player_colored_icon_idx(GPS_plyrsym_symbol_player_red_std_b,
        my_player_number));
    if ((face == NULL) || (face->SHeight < 1) || (face->SWidth < 1))
        return;
    const long face_h = max(1, gbtn->height * 7 / 10);
    const long face_w = max(1L, face->SWidth * face_h / face->SHeight);
    const long fx = gbtn->scr_pos_x + (gbtn->width - face_w) / 2;
    const long fy = gbtn->scr_pos_y + (gbtn->height - face_h) / 2;
    if (!cb_box_on_screen() || (engine_palette == NULL))
    {
        LbSpriteDrawScaled(fx, fy, face, face_w, face_h);
        return;
    }
    /* the box is open: the face lit, as an event's icon is while its message shows (an orange and a yellow glow,
       the face brighter) */
    static unsigned char bright[256];
    static TbBool bright_made = false;
    if (!bright_made)
    {
        for (int i = 0; i < 256; i++)
        {
            const unsigned char *c = &engine_palette[3 * i];
            bright[i] = LbPaletteFindColour(engine_palette, (unsigned char)min(63, c[0] * 4 / 3 + 6),
                (unsigned char)min(63, c[1] * 4 / 3 + 6), (unsigned char)min(63, c[2] * 4 / 3 + 4));
        }
        bright_made = true;
    }
    const TbPixel orange = LbPaletteFindColour(engine_palette, 62, 30, 0);
    const TbPixel yellow = LbPaletteFindColour(engine_palette, 63, 56, 12);
    const long outer = max(2L, face_h / 10);
    const long inner = max(1L, outer / 2);
    static const int dirs[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}};
    for (int d = 0; d < 8; d++)
        LbSpriteDrawScaledOneColour(fx + dirs[d][0] * outer, fy + dirs[d][1] * outer, face, face_w, face_h, orange);
    for (int d = 0; d < 8; d++)
        LbSpriteDrawScaledOneColour(fx + dirs[d][0] * inner, fy + dirs[d][1] * inner, face, face_w, face_h, yellow);
    LbSpriteDrawScaledRemap(fx, fy, face, face_w, face_h, bright);
}

long chat_box_icon_sprite(void)
{
    return get_player_colored_icon_idx(GPS_plyrsym_symbol_player_red_std_b, my_player_number);
}

TbBool chat_box_icon_lit(void)
{
    return cb_box_on_screen();
}

TbBool chat_box_icon_face_hidden(void)
{
    return cb_unread && ((LbTimerClock() / 400) % 2 != 0);
}

void chat_box_icon_click(struct GuiButton *gbtn)
{
    cb_set_mode((cb_mode == CBM_Open) ? CBM_Closed : CBM_Open);
}

void chat_box_icon_maintain(struct GuiButton *gbtn)
{
    gbtn->btype_value &= ~LbBFeF_NoMouseOver;
    gbtn->flags |= LbBtnF_Enabled;
    gbtn->tooltip_stridx = GUIStr_Empty;
}
/******************************************************************************/
/* Test hook (KFX_NET_TESTSAY "#cb <what>", net_state.c): open, eye, close, icon (the icon's click), talk (the touch chat
   button), add <text> (a line), type <text>
   (the typing line), send (typing ends), up, down, event (the first event's dialog opens). */
void chat_box_test(const char *what)
{
    SYNCLOG("Chat box test: %s", what);
    if (strcmp(what, "open") == 0)
        cb_set_mode(CBM_Open);
    else if (strcmp(what, "eye") == 0)
        cb_set_mode(CBM_Faded);
    else if (strcmp(what, "close") == 0)
        cb_set_mode(CBM_Closed);
    else if (strcmp(what, "icon") == 0)
        chat_box_icon_click(NULL);
    else if (strcmp(what, "talk") == 0)
        cb_talk(NULL);
    else if (strcmp(what, "up") == 0)
        cb_scroll(1);
    else if (strcmp(what, "down") == 0)
        cb_scroll(-1);
    else if (strncmp(what, "add ", 4) == 0)
        chat_box_add(-1, what + 4);
    else if (strncmp(what, "type ", 5) == 0) {
        get_local_user_state()->init_flags |= UsrIF_NewMPMessage;
        snprintf(local_state.mp_message_text, sizeof(local_state.mp_message_text), "%s", what + 5);
    } else if (strcmp(what, "enter") == 0) {
        lbKeyOn[KC_RETURN] = 1; /* the typed line goes as with the Enter key */
    } else if (strcmp(what, "send") == 0) {
        get_local_user_state()->init_flags &= ~UsrIF_NewMPMessage;
        memset(local_state.mp_message_text, 0, sizeof(local_state.mp_message_text));
    } else if (strcmp(what, "event") == 0) {
        for (int i = 0; i <= EVENT_BUTTONS_COUNT; i++) {
            const EventIndex evidx = get_my_event_button_index(i);
            if (evidx != 0) {
                activate_event_box(evidx);
                break;
            }
        }
    }
}
