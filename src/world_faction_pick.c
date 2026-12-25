/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_faction_pick.c
 *     Endless world: faction selection window when joining an Online world without an existing dungeon.
 *     Implements both Molten and Classic UI designs and scales with ui_scale_percent.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_faction_pick.h"
#include "world_text.h"
#include "world_game_rules.h"
#include "world_stream.h"
#include "ui_molten.h"
#include "ui_paint.h"
#include "config_keeperfx.h"
#include "bflib_video.h"
#include "bflib_mouse.h"
#include "bflib_keybrd.h"
#include "bflib_sound.h"
#include "bflib_datetm.h"
#include "front_input.h"
#include "kjm_input.h"
#include "gui_frontbtns.h"
#include "frontend.h"
#include "net_state.h"
#include "net_game.h"
#include "net_main.h"
#include "net_exchange_common.h"
#include "server_admin.h"
#include "bflib_enet.h"
#include "packets.h"
#include "game_legacy.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "post_inc.h"

#define FP_ASK_MARK    "\x01" "FP"
#define FP_CHOOSE_MARK "\x01" "FC"

/******************************************************************************/
/* Server-side pending faction choices per network connection */
static int8_t fp_choice[MAX_NET_CONNECTIONS]; /* 0: none, 1: Keeper, 2: Undead */
static uint8_t fp_asked[MAX_NET_CONNECTIONS];

TbBool world_faction_pick_bypass(void)
{
    return (getenv("KFX_RULETEST") != NULL) || (getenv("KFX_WORLD_RULETEST") != NULL) ||
        (getenv("KFX_PARITY_TEST") != NULL) || (getenv("KFX_NET_TESTJOIN") != NULL) ||
        (getenv("KFX_BUILTIN_TEST") != NULL) || (getenv("KFX_WORLD_SEATSHIGH") != NULL) ||
        (getenv("KFX_NET_TESTSAY") != NULL) || (getenv("KFX_NET_TESTHAND") != NULL) ||
        (getenv("KFX_NET_TESTROOM") != NULL);
}

int world_faction_pick_server_choice(int conn_id)
{
    if ((conn_id < 0) || (conn_id >= MAX_NET_CONNECTIONS))
        return -1;
    if (fp_choice[conn_id] == 1)
        return WgrF_Keeper;
    if (fp_choice[conn_id] == 2)
        return WgrF_Undead;
    return -1;
}

void world_faction_pick_server_ask(int conn_id)
{
    if ((conn_id < 0) || (conn_id >= MAX_NET_CONNECTIONS))
        return;
    if (!fp_asked[conn_id])
    {
        fp_asked[conn_id] = 1;
        server_admin_notice((NetUserId)conn_id, FP_ASK_MARK);
        SYNCLOG("Server: asked connection %d to choose a faction before generating a dungeon", conn_id);
    }
}

void world_faction_pick_server_clear(int conn_id)
{
    if ((conn_id < 0) || (conn_id >= MAX_NET_CONNECTIONS))
        return;
    fp_choice[conn_id] = 0;
    fp_asked[conn_id] = 0;
}

TbBool world_faction_pick_server_request(int conn_id, const char *message)
{
    const size_t mark = sizeof(FP_CHOOSE_MARK) - 1;
    if ((message == NULL) || (strncmp(message, FP_CHOOSE_MARK, mark) != 0))
        return false;
    if ((conn_id < 0) || (conn_id >= MAX_NET_CONNECTIONS))
        return true;
    const char c = message[mark];
    if (c == '0')
        fp_choice[conn_id] = 1;
    else if (c == '1')
        fp_choice[conn_id] = 2;
    else
        return true;
    SYNCLOG("Server: connection %d chose faction %s", conn_id, (c == '1') ? "Undead" : "Keeper");
    return true;
}

/******************************************************************************/
/* Client-side Faction Picker modal window (Classic & Molten, scaled by ui_scale_percent) */

struct FpRect { float x0, y0, x1, y1; };

static struct {
    TbBool open;
    int selected;   /* -1: none, 0: Keeper, 1: Undead */
    TbBool need_pick;
    int hot;        /* -1: none, 0: Keeper, 1: Undead, 2: Ok, 3: Random, 4: Leave */
    int down;
    TbBool was_down;
    float u;
    struct FpRect win;
    struct FpRect opt[2];
    struct FpRect btn[3];
    struct FpRect err;
} fp = { .selected = -1, .hot = -1, .down = -1, .u = 1.0f };

static struct UmHost fp_host;

static TbBool fp_hit(const struct FpRect *r, float mx, float my)
{
    return (mx >= r->x0) && (mx <= r->x1) && (my >= r->y0) && (my <= r->y1);
}

static TbBool fp_classic(void)
{
    return (window_style == WinStyle_Classic);
}

static void fp_layout(void)
{
    const float sw = (float)max((long)MyScreenWidth, 320L);
    const float sh = (float)max((long)MyScreenHeight, 240L);
    const float scale = (ui_scale_percent > 0) ? (float)ui_scale_percent / 100.0f : 1.0f;
    const float dw = 540.0f, dh = 410.0f;
    float u = fmaxf(0.55f, fminf(sw / 1920.0f, sh / 1080.0f) * scale);
    if (dw * u > sw - 32.0f)
        u = (sw - 32.0f) / dw;
    if (dh * u > sh - 32.0f)
        u = (sh - 32.0f) / dh;
    u = fmaxf(0.4f, u);
    fp.u = u;
    const float ww = dw * u, wh = dh * u;
    const float x0 = floorf((sw - ww) * 0.5f);
    const float y0 = floorf((sh - wh) * 0.5f);
    fp.win = (struct FpRect){x0, y0, x0 + ww, y0 + wh};

    const float pad = 28.0f * u;
    const float opt_y = y0 + 148.0f * u;
    const float opt_h = 56.0f * u;
    const float opt_gap = 12.0f * u;
    fp.opt[0] = (struct FpRect){x0 + pad, opt_y, x0 + ww - pad, opt_y + opt_h};
    fp.opt[1] = (struct FpRect){x0 + pad, opt_y + opt_h + opt_gap, x0 + ww - pad, opt_y + 2.0f * opt_h + opt_gap};

    fp.err = (struct FpRect){x0 + pad, y0 + 286.0f * u, x0 + ww - pad, y0 + 322.0f * u};

    const float btn_y = y0 + 334.0f * u;
    const float btn_h = 46.0f * u;
    const float btn_gap = 14.0f * u;
    const float btn_w = (ww - 2.0f * pad - 2.0f * btn_gap) / 3.0f;
    for (int i = 0; i < 3; i++)
    {
        const float bx = x0 + pad + (float)i * (btn_w + btn_gap);
        fp.btn[i] = (struct FpRect){bx, btn_y, bx + btn_w, btn_y + btn_h};
    }
}

static void fp_send_choice(int faction)
{
    char buf[8];
    snprintf(buf, sizeof(buf), FP_CHOOSE_MARK "%d", (faction == WgrF_Undead) ? 1 : 0);
    send_network_chat_message_at(get_local_user(), buf, -1, -1);
    fp.open = false;
    fp.need_pick = false;
    fp.selected = -1;
    fp.down = -1;
    um_host_forget(&fp_host);
    SYNCLOG("Client: selected faction %s for new online dungeon", (faction == WgrF_Undead) ? "Undead" : "Keeper");
}

TbBool world_faction_pick_open(void)
{
    return fp.open;
}

TbBool world_faction_pick_net_notice(const char *message)
{
    if ((message == NULL) || (strncmp(message, FP_ASK_MARK, sizeof(FP_ASK_MARK) - 1) != 0))
        return false;
    fp.open = true;
    fp.selected = -1;
    fp.need_pick = false;
    fp.hot = -1;
    fp.down = -1;
    fp.was_down = false;
    SYNCLOG("Client: opened Faction Picker window");
    return true;
}

static void fp_activate(int item)
{
    if ((item == 0) || (item == 1))
    {
        fp.selected = item;
        fp.need_pick = false;
        play_non_3d_sample(160);
    }
    else if (item == 2) /* Ok */
    {
        if (fp.selected < 0)
        {
            fp.need_pick = true;
            play_non_3d_sample(161);
        }
        else
        {
            play_non_3d_sample(160);
            fp_send_choice((fp.selected == 1) ? WgrF_Undead : WgrF_Keeper);
        }
    }
    else if (item == 3) /* Random */
    {
        play_non_3d_sample(160);
        const int pick = (int)((LbTimerClock() ^ (unsigned long)game.play_gameturn) & 1UL);
        fp_send_choice(pick ? WgrF_Undead : WgrF_Keeper);
    }
    else if (item == 4) /* Leave */
    {
        play_non_3d_sample(160);
        fp.open = false;
        fp.selected = -1;
        fp.need_pick = false;
        um_host_forget(&fp_host);
        gui_quit_game(NULL);
    }
}

TbBool world_faction_pick_inputs(void)
{
    if (!fp.open)
        return false;
    fp_layout();
    const float mx = (float)GetMouseX();
    const float my = (float)GetMouseY();
    int hit = -1;
    for (int i = 0; i < 2; i++)
        if (fp_hit(&fp.opt[i], mx, my))
            hit = i;
    for (int i = 0; i < 3; i++)
        if (fp_hit(&fp.btn[i], mx, my))
            hit = 2 + i;
    fp.hot = hit;

    const TbBool is_down = (lbDisplay.MLeftButton != 0);
    if (is_down && !fp.was_down)
        fp.down = hit;
    else if (!is_down && fp.was_down)
    {
        if ((fp.down >= 0) && (fp.down == hit))
            fp_activate(fp.down);
        fp.down = -1;
    }
    fp.was_down = is_down;

    if (is_key_pressed(KC_ESCAPE, KMod_DONTCARE))
    {
        clear_key_pressed(KC_ESCAPE);
        fp_activate(4);
    }
    else if (is_key_pressed(KC_RETURN, KMod_DONTCARE) || is_key_pressed(KC_NUMPADENTER, KMod_DONTCARE))
    {
        clear_key_pressed(KC_RETURN);
        clear_key_pressed(KC_NUMPADENTER);
        fp_activate(2);
    }
    return true;
}

static void fp_draw_wrapped(struct UiCanvas *c, int font, float px, float x, float y, float w, float line_h,
    UiColour col, TbBool shadow, const char *text)
{
    char line[256];
    const char *p = text;
    for (int row = 0; (*p != '\0') && (row < 4); row++)
    {
        int n = ui_text_line_bytes(font, px, w, p, line, (int)sizeof(line));
        if (n <= 0)
            break;
        ui_text_box(c, font, px, x, y + (float)row * line_h, w, line_h, 1, col, 0.0f, shadow, line);
        p += n;
        while (*p == ' ')
            p++;
    }
}

static void fp_paint_classic(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy)
{
    const float u = st->u;
    const float x0 = fp.win.x0 - ox, y0 = fp.win.y0 - oy;
    const float x1 = fp.win.x1 - ox, y1 = fp.win.y1 - oy;
    const float w = x1 - x0;
    const float bw_edge = fmaxf(1.0f, 2.5f * u);

    /* Classic stone & hammered-gold bevel frame */
    ui_fill_rrect(c, x0, y0, x1, y1, 0.0f, UIC(42, 33, 25, 250), UIC(26, 20, 16, 250), false);
    ui_stroke_rrect(c, x0, y0, x1, y1, 0.0f, bw_edge, UIC(186, 146, 74, 255));
    ui_stroke_rrect(c, x0 + bw_edge, y0 + bw_edge, x1 - bw_edge, y1 - bw_edge, 0.0f, fmaxf(1.0f, 1.5f * u),
        UIC(88, 66, 36, 255));

    const char *title = world_text("Choose Faction");
    ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 26.0f * u, 0.8f * u, w - 48.0f * u, title),
        x0 + 24.0f * u, y0 + 18.0f * u, w - 48.0f * u, 36.0f * u, 1, UIC(235, 198, 108, 255), 0.8f * u, !st->flat, title);
    ui_fill_rrect(c, x0 + 24.0f * u, y0 + 60.0f * u, x1 - 24.0f * u, y0 + 60.0f * u + fmaxf(1.0f, 2.0f * u),
        0.0f, UIC(132, 98, 48, 255), UIC(132, 98, 48, 255), false);

    const char *prompt = world_text("You do not own a dungeon in this world. Which faction do you want to play?");
    fp_draw_wrapped(c, UiF_Body, 17.0f * u, x0 + 28.0f * u, y0 + 74.0f * u, w - 56.0f * u, 24.0f * u,
        UIC(222, 206, 178, 255), !st->flat, prompt);

    const char *factions[2] = {world_text("Keeper"), world_text("Undead")};
    for (int i = 0; i < 2; i++)
    {
        const float rx0 = fp.opt[i].x0 - ox, ry0 = fp.opt[i].y0 - oy;
        const float rx1 = fp.opt[i].x1 - ox, ry1 = fp.opt[i].y1 - oy;
        const TbBool sel = (fp.selected == i);
        const TbBool hot = (fp.hot == i);
        const UiColour bg0 = sel ? UIC(96, 62, 28, 255) : (hot ? UIC(62, 46, 32, 255) : UIC(38, 30, 23, 255));
        const UiColour bg1 = sel ? UIC(72, 44, 20, 255) : (hot ? UIC(46, 34, 24, 255) : UIC(28, 22, 17, 255));
        const UiColour bd = sel ? UIC(244, 204, 102, 255) : (hot ? UIC(176, 138, 72, 255) : UIC(102, 78, 44, 255));
        ui_fill_rrect(c, rx0, ry0, rx1, ry1, 0.0f, bg0, bg1, false);
        ui_stroke_rrect(c, rx0, ry0, rx1, ry1, 0.0f, fmaxf(1.0f, 2.0f * u), bd);
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 22.0f * u, 0.5f * u, (rx1 - rx0) - 24.0f * u, factions[i]),
            rx0 + 12.0f * u, ry0, (rx1 - rx0) - 24.0f * u, ry1 - ry0, 1,
            sel ? UIC(255, 232, 160, 255) : UIC(224, 210, 184, 255), 0.5f * u, !st->flat, factions[i]);
    }

    if (fp.need_pick)
    {
        const char *msg = world_text("Select a faction to continue, or click on Random");
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 16.0f * u, 0.0f, fp.err.x1 - fp.err.x0, msg),
            fp.err.x0 - ox, fp.err.y0 - oy, fp.err.x1 - fp.err.x0, fp.err.y1 - fp.err.y0, 1,
            UIC(238, 68, 60, 255), 0.0f, !st->flat, msg);
    }

    const char *labels[3] = {world_text("Ok"), world_text("Random"), world_text("Leave")};
    for (int i = 0; i < 3; i++)
    {
        const float bx0 = fp.btn[i].x0 - ox, by0 = fp.btn[i].y0 - oy;
        const float bx1 = fp.btn[i].x1 - ox, by1 = fp.btn[i].y1 - oy;
        const TbBool hot = (fp.hot == 2 + i);
        const TbBool dn = (fp.down == 2 + i) && hot;
        const UiColour bg0 = (i == 2)
            ? (dn ? UIC(76, 22, 20, 255) : (hot ? UIC(122, 38, 32, 255) : UIC(94, 28, 26, 255)))
            : (dn ? UIC(48, 36, 24, 255) : (hot ? UIC(96, 72, 42, 255) : UIC(68, 50, 32, 255)));
        const UiColour bg1 = (i == 2)
            ? (dn ? UIC(58, 16, 15, 255) : (hot ? UIC(92, 28, 24, 255) : UIC(68, 20, 18, 255)))
            : (dn ? UIC(36, 26, 18, 255) : (hot ? UIC(70, 52, 30, 255) : UIC(48, 36, 22, 255)));
        const UiColour bd = dn ? UIC(112, 86, 48, 255) : UIC(196, 158, 86, 255);
        ui_fill_rrect(c, bx0, by0, bx1, by1, 0.0f, bg0, bg1, false);
        ui_stroke_rrect(c, bx0, by0, bx1, by1, 0.0f, fmaxf(1.0f, 2.0f * u), bd);
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 19.0f * u, 0.4f * u, (bx1 - bx0) - 14.0f * u, labels[i]),
            bx0 + 7.0f * u, by0 + (dn ? 1.5f * u : 0.0f), (bx1 - bx0) - 14.0f * u, by1 - by0, 1,
            hot ? UIC(255, 236, 176, 255) : UIC(230, 214, 186, 255), 0.4f * u, !st->flat, labels[i]);
    }
}

static void fp_paint_molten(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy)
{
    const float u = st->u;
    const float x0 = fp.win.x0 - ox, y0 = fp.win.y0 - oy;
    const float x1 = fp.win.x1 - ox, y1 = fp.win.y1 - oy;
    const float w = x1 - x0;

    um_window(c, st, x0, y0, x1, y1);
    const char *title = world_text("Choose Faction");
    ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 28.0f * u, 0.8f * u, w - 48.0f * u, title),
        x0 + 24.0f * u, y0 + 16.0f * u, w - 48.0f * u, 40.0f * u, 1, UM_BRIGHT, 0.8f * u, !st->flat, title);
    um_rule(c, st, x0 + 26.0f * u, y0 + 62.0f * u, x1 - 26.0f * u);

    const char *prompt = world_text("You do not own a dungeon in this world. Which faction do you want to play?");
    fp_draw_wrapped(c, UiF_Body, 17.0f * u, x0 + 28.0f * u, y0 + 76.0f * u, w - 56.0f * u, 24.0f * u,
        UM_TEXT, !st->flat, prompt);

    const char *factions[2] = {world_text("Keeper"), world_text("Undead")};
    for (int i = 0; i < 2; i++)
    {
        const float rx0 = fp.opt[i].x0 - ox, ry0 = fp.opt[i].y0 - oy;
        const float rx1 = fp.opt[i].x1 - ox, ry1 = fp.opt[i].y1 - oy;
        const TbBool sel = (fp.selected == i);
        const TbBool hot = (fp.hot == i);
        um_card(c, st, rx0, ry0, rx1, ry1);
        if (sel || hot)
        {
            const UiColour glow = sel ? UIC(230, 152, 54, 52) : UIC(255, 220, 150, 24);
            ui_fill_rrect(c, rx0 + 1.0f, ry0 + 1.0f, rx1 - 1.0f, ry1 - 1.0f, 6.0f * u, glow, glow, false);
            um_frame(c, st, rx0, ry0, rx1, ry1, 6.0f * u, sel);
        }
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 22.0f * u, 0.5f * u, (rx1 - rx0) - 24.0f * u, factions[i]),
            rx0 + 12.0f * u, ry0, (rx1 - rx0) - 24.0f * u, ry1 - ry0, 1,
            sel ? UM_GOLD_HI : (hot ? UM_LIGHT : UM_TEXT), 0.5f * u, !st->flat, factions[i]);
    }

    if (fp.need_pick)
    {
        const char *msg = world_text("Select a faction to continue, or click on Random");
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 16.0f * u, 0.0f, fp.err.x1 - fp.err.x0, msg),
            fp.err.x0 - ox, fp.err.y0 - oy, fp.err.x1 - fp.err.x0, fp.err.y1 - fp.err.y0, 1,
            UIC(240, 74, 66, 255), 0.0f, !st->flat, msg);
    }

    const char *labels[3] = {world_text("Ok"), world_text("Random"), world_text("Leave")};
    const int kinds[3] = {UmB_Primary, UmB_Normal, UmB_Danger};
    for (int i = 0; i < 3; i++)
    {
        const TbBool hot = (fp.hot == 2 + i);
        const TbBool dn = (fp.down == 2 + i) && hot;
        const int state = dn ? UmS_Down : (hot ? UmS_Hot : UmS_Normal);
        um_button(c, st, fp.btn[i].x0 - ox, fp.btn[i].y0 - oy, fp.btn[i].x1 - ox, fp.btn[i].y1 - oy,
            kinds[i], state, 19.0f * u, labels[i]);
    }
}

void world_faction_pick_draw(void)
{
    if (!fp.open)
        return;
    fp_layout();
    const unsigned long t0 = (unsigned long)LbTimerClock();
    const struct UmStyle st = {fp.u, um_host_flat()};
    const int m = (int)um_window_margin(&st);
    const float ox = fp.win.x0 - (float)m, oy = fp.win.y0 - (float)m;
    const int cw = (int)ceilf(fp.win.x1 - fp.win.x0) + 2 * m;
    const int ch = (int)ceilf(fp.win.y1 - fp.win.y0) + 2 * m;
    char key[160];
    snprintf(key, sizeof(key), "fp %d %d %d %d %d %d %.3f %d", (int)fp_classic(), fp.selected, (int)fp.need_pick,
        fp.hot, fp.down, (int)st.flat, (double)fp.u, cw * 4096 + ch);
    fp_host.name = "faction_pick";
    fp_host.slot = UmSl_GameMenu;
    if (um_host_begin(&fp_host, cw, ch, key))
    {
        if (fp_classic())
            fp_paint_classic(&fp_host.canvas, &st, ox, oy);
        else
            fp_paint_molten(&fp_host.canvas, &st, ox, oy);
        um_host_painted(&fp_host, t0);
    }
    um_host_show(&fp_host, (int)floorf(ox), (int)floorf(oy));
}

void world_faction_pick_reset(void)
{
    memset(fp_choice, 0, sizeof(fp_choice));
    memset(fp_asked, 0, sizeof(fp_asked));
    fp.open = false;
    fp.selected = -1;
    fp.need_pick = false;
    fp.hot = -1;
    fp.down = -1;
    fp.was_down = false;
    um_host_forget(&fp_host);
}
