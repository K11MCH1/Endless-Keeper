/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_pentagram_screen.c
 *     Endless worlds: The Pentagram's own screen (the Keeper panel's Upgrades opens it).
 * @par Purpose:
 *     The user's design (2026-11-27, ideas\PENTAGRAM-2026-11-27.md): a full-screen web over a pentagram carved into
 *     the dungeon floor (lava channels, a turning ring of runes, braziers at the star's points, the beating Heart in
 *     the middle), in the Molten look. The game keeps running behind it, its sounds muted. Drag to pan, wheel to zoom;
 *     a click marks a point as pending and Confirm sends them (world_pentagram_send_learn); right-click takes a pending
 *     point back. The top bar: Return, the points, Search, Reset Tree, zoom. The Foci on the left fly to their Focus.
 *     Small screens (or touch): the Foci list folds, and a node's card docks at the foot with a Learn button.
 *     Painted with ui_paint.c on a canvas the size of the screen (true colour on OpenGL/Vulkan, the palette version in
 *     software): the web as a base layer repainted when the view or the web changes, the hover, the card and the
 *     Heart as parts.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include <SDL3/SDL_stdinc.h>
#include "world_pentagram.h"
#include "world_pentagram_data.h"
#include "world_pentagram_screen.h"
#include "ui_edit.h"

#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_mouse.h"
#include "bflib_keybrd.h"
#include "bflib_sndlib.h"
#include "bflib_vidraw.h"
#include "bflib_planar.h"
#include "kjm_input.h"
#include "game_legacy.h"
#include "player_data.h"
#include "dungeon_data.h"
#include "vidmode.h"
#include "net_state.h"
#include "ui_paint.h"
#include "ui_molten.h"
#include "world_stream.h"
#include "world_progress.h"
#include "world_daynight.h"
#include "kfx/renderer/RendererBridge_UI.h"
#include "bflib_video.h"
#include "front_simple.h"
#include "world_keeper_panel.h"
#include "config_keeperfx.h"
#include "kfx/renderer/RendererManager.h"
#include "custom_sprites.h"
#include "gui_draw.h"
#include "sprites.h"
#include "world_creature_window.h"
#include "bflib_guibtns.h"
#include "bflib_sound.h"
#include "config_sounds.h"
#include "world_hellhound.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WPS_HEART_R 78
static const float wps_rad[5] = {78.0f, 14.0f, 31.0f, 40.0f, 45.0f}; /* by WpgKind */

static struct {
    TbBool open;
    float s, ox, oy;                 /* screen = world * s + (ox, oy) */
    TbBool fitted;
    int hover;                       /* the node under the pointer (-1: none) */
    int selected;                    /* the compact layout's chosen node */
    uint8_t pend[WPG_NODES];         /* pending points by node */
    uint8_t order[400];              /* the pending points in the order they were asked for */
    int norder;
    TbBool dragging, dragged;
    int grab_mx, grab_my;
    float grab_ox, grab_oy;
    char search[96];
    TbBool search_on;
    GameTurn reset_armed;
    SoundVolume volume_kept;
    unsigned long crack_started;     /* the Heart's cracking (ms; 0: none) */
    TbBool compact;
    float u;                          /* the chrome's scale */
    int sw, sh;
    float zt, zax, zay;               /* a zoom easing in: the scale it goes to, about the screen point (zt 0: none) */
} wps;

static struct UmHost wps_host;

/******************************************************************************/
/* The web with the pending points on top (the rules as world_pentagram.c has them, on a local copy) */

static int wps_pts(int node)
{
    return world_pentagram_points(my_player_number, node) + wps.pend[node];
}

static TbBool wps_has(int node)
{
    return (node == WPG_HEART_NODE) || (wps_pts(node) > 0);
}

static int wps_spent(void)
{
    int n = 0;
    for (int i = 0; i < WPG_NODES; i++)
        n += wps_pts(i);
    return n;
}

static int wps_pending(void)
{
    return wps.norder;
}

static int wps_free(void)
{
    return world_pentagram_total(my_player_number) - wps_spent();
}

static int wps_focus_pts(int focus)
{
    int n = 0;
    for (int i = 0; i < WPG_NODES; i++)
        if ((wpg_nodes[i].focus == focus) && (wpg_nodes[i].kind != WpgK_Key))
            n += wps_pts(i);
    return n;
}

static int wps_group_pick(int group)
{
    for (int i = 0; i < WPG_NODES; i++)
        if ((wpg_nodes[i].kind == WpgK_Key) && (wpg_nodes[i].group == group) && (wps_pts(i) > 0))
            return i;
    return -1;
}

static TbBool wps_joined(int node)
{
    for (int e = 0; e < WPG_EDGES; e++)
    {
        const int a = wpg_edges[e][0], b = wpg_edges[e][1];
        if (((a == node) && wps_has(b)) || ((b == node) && wps_has(a)))
            return true;
    }
    return false;
}

static TbBool wps_gate_open(const struct WpgNode *n)
{
    if (n->duo[0] != 255)
        return (wps_focus_pts(n->duo[0]) >= WPG_DUO_GATE_POINTS) && (wps_focus_pts(n->duo[1]) >= WPG_DUO_GATE_POINTS);
    return wps_focus_pts(n->group) >= WPG_GATE_POINTS;
}

static TbBool wps_all_learnt(void)
{
    for (int i = 1; i < WPG_NODES; i++)
    {
        const struct WpgNode *n = &wpg_nodes[i];
        if ((n->kind == WpgK_Key) ? (wps_group_pick(n->group) < 0) : (wps_pts(i) < n->max))
            return false;
    }
    return true;
}

static TbBool wps_can_learn(int node)
{
    if (!hh_local_allows(HH_Overseer)) return false;
    if ((node < 0) || (node >= WPG_NODES) || (wps_free() <= 0))
        return false;
    const struct WpgNode *n = &wpg_nodes[node];
    if (node == WPG_HEART_NODE)
        return (wps_pts(node) == 0) && wps_all_learnt();
    if (n->kind == WpgK_Key)
        return (wps_group_pick(n->group) < 0) && wps_gate_open(n) && wps_joined(node);
    const int p = wps_pts(node);
    return (p < n->max) && ((p > 0) || wps_joined(node));
}

static void wps_learn(int node)
{
    if (!wps_can_learn(node) || (wps.norder >= (int)sizeof(wps.order)))
        return;
    wps.pend[node]++;
    wps.order[wps.norder++] = (uint8_t)node;
}

/** Takes the last pending point of a node back, unless something pending hangs on it. */
static void wps_unpend(int node)
{
    if ((node < 0) || (node >= WPG_NODES) || (wps.pend[node] == 0))
        return;
    wps.pend[node]--;
    /* still joined, and every keystone's Focus still has its points? */
    TbBool ok = true;
    for (int i = 1; (i < WPG_NODES) && ok; i++)
    {
        if (wps.pend[i] == 0)
            continue;
        const struct WpgNode *n = &wpg_nodes[i];
        if ((n->kind == WpgK_Key) && !wps_gate_open(n))
            ok = false;
        else if ((world_pentagram_points(my_player_number, i) == 0) && !wps_joined(i))
            ok = false;
    }
    if (wps.pend[WPG_HEART_NODE] && !wps_all_learnt())
        ok = false;
    if (!ok)
    {
        wps.pend[node]++;
        return;
    }
    for (int k = wps.norder - 1; k >= 0; k--)
        if (wps.order[k] == node)
        {
            memmove(wps.order + k, wps.order + k + 1, (size_t)(wps.norder - k - 1));
            wps.norder--;
            break;
        }
}

static void wps_confirm(void)
{
    if (wps.norder <= 0)
        return;
    if (wps.pend[WPG_HEART_NODE])
        wps.crack_started = LbTimerClock(); /* the Heart cracks */
    world_pentagram_send_learn(wps.order, wps.norder);
    memset(wps.pend, 0, sizeof(wps.pend));
    wps.norder = 0;
}

/** Test hook (KFX_WORLD_PENTAGRAMTEST mode "netall"): every point the keeper may spend, chosen on the screen as a
 *  player would (pass after pass over the web, a keystone pair's first or, reverse, its second; the Heart last), then
 *  confirmed: the packets go as from the Confirm button. Returns the points chosen. */
int world_pentagram_screen_test_all(TbBool reverse)
{
    world_pentagram_screen_show();
    for (int pass = 0; pass < 64; pass++)
    {
        const int before = wps.norder;
        for (int k = 1; k < WPG_NODES; k++)
        {
            const int i = reverse ? (WPG_NODES - k) : k;
            while (wps_can_learn(i))
                wps_learn(i);
        }
        if (wps_can_learn(WPG_HEART_NODE))
            wps_learn(WPG_HEART_NODE);
        if (wps.norder == before)
            break;
    }
    const int n = wps.norder;
    wps_confirm();
    return n;
}

static void wps_cancel(void)
{
    memset(wps.pend, 0, sizeof(wps.pend));
    wps.norder = 0;
}

/* The game's own button sounds: the click for a button that acts, the refusal for one that cannot (the user,
   2026-12-16: "make sure every button or click contain their proper sounds") */
static void wps_snd(TbBool ok)
{
    if (ok)
        do_sound_menu_click();
    else
        play_non_3d_sample_no_overlap(snd_refusal);
}

/** A click on a skill: learnt (pending) with the click, or the refusal where it cannot be. */
static void wps_learn_click(int node)
{
    if (!hh_try_local(HH_Overseer)) return;
    if (node < 0)
        return;
    wps_snd(wps_can_learn(node) && (wps.norder < (int)sizeof(wps.order)));
    wps_learn(node);
}

/** A right-click on a skill: its last pending point taken back (the click), the refusal where something hangs on it. */
static void wps_unpend_click(int node)
{
    if ((node < 0) || (node >= WPG_NODES) || (wps.pend[node] == 0))
        return;
    const int before = wps.pend[node];
    wps_unpend(node);
    wps_snd(wps.pend[node] < before);
}

/** Reset Tree: armed, then reset, with the click; the refusal while nothing can be reset. */
static void wps_reset_click(void)
{
    if (!hh_try_local(HH_Overseer)) return;
    if ((wps.reset_armed != 0) && (game.play_gameturn - wps.reset_armed < 100))
    {
        wps_snd(true);
        wps_cancel();
        world_pentagram_send_reset();
        wps.reset_armed = 0;
    } else if (world_pentagram_reset_cost(my_player_number) > 0)
    {
        wps_snd(true);
        wps.reset_armed = game.play_gameturn;
    } else
        wps_snd(false);
}

static void wps_rest_click(void)
{
    if (!hh_try_local(HH_Overseer)) return;
    const TbBool ok = (world_pentagram_rest_wait(my_player_number) == 0);
    wps_snd(ok);
    if (ok)
        world_pentagram_send_rest();
}

static void wps_confirm_click(void)
{
    if (!hh_try_local(HH_Overseer)) return;
    wps_snd(wps.norder > 0);
    wps_confirm();
}

static void wps_cancel_click(void)
{
    wps_snd(wps.norder > 0);
    wps_cancel();
}

/******************************************************************************/
/* Opening and closing */

TbBool world_pentagram_screen_open(void)
{
    return wps.open && world_endless_active() && !netstate_dedicated();
}

void world_pentagram_screen_show(void)
{
    if (!world_endless_active() || netstate_dedicated() || wps.open)
        return;
    memset(&wps.pend, 0, sizeof(wps.pend));
    wps.norder = 0;
    wps.open = true;
    wps.fitted = false;
    wps.hover = wps.selected = -1;
    wps.search[0] = 0;
    wps.search_on = false;
    wps.reset_armed = 0;
    /* the game's sounds go quiet while it is open (notifications still speak) */
    wps.volume_kept = GetCurrentSoundMasterVolume();
    SetSoundMasterVolume(0);
    SYNCLOG("World: the Pentagram opens (%d of %d points spent)", world_pentagram_spent(my_player_number),
        world_pentagram_total(my_player_number));
}

void world_pentagram_screen_close(void)
{
    if (wps.search_on) { LbStopTextInput(); wps.search_on=false; }
    if (!wps.open)
        return;
    wps.open = false;
    SetSoundMasterVolume(wps.volume_kept);
    um_host_forget(&wps_host);
    SYNCLOG("World: the Pentagram closes");
}

/******************************************************************************/
/* The view */

static void wps_layout(void)
{
    wps.sw = (int)MyScreenWidth;
    wps.sh = (int)MyScreenHeight;
    wps.u = max(0.62f, min(1.6f, min((float)wps.sw / 1920.0f, (float)wps.sh / 1080.0f)));
    wps.compact = (wps.sw < 1100) || (wps.sh < 640);
}

static float wps_top(void)
{
    return 84.0f * wps.u;
}

static void wps_fit(void)
{
    const float top = wps_top(), bottom = wps.compact ? 10.0f : 70.0f * wps.u;
    const float w = (float)wps.sw, h = (float)wps.sh - top - bottom;
    wps.s = min(w, h) / 2900.0f;
    wps.ox = w / 2.0f;
    wps.oy = top + h / 2.0f;
    wps.fitted = true;
    wps.zt = 0.0f;
}

static float wps_min_s(void)
{
    const float top = wps_top();
    return min((float)wps.sw, (float)wps.sh - top) / 2900.0f * 0.8f;
}

static unsigned long wps_zoom_ms;
/** A wheel step: the zoom eases to its new scale over about a tenth of a second (wps_animate, each frame). */
static void wps_zoom_at(float f, float mx, float my)
{
    wps_zoom_ms = LbTimerClock();
    const float from = (wps.zt > 0.0f) ? wps.zt : wps.s;
    wps.zt = max(wps_min_s(), min(wps_min_s() * 7.0f, from * f));
    wps.zax = mx;
    wps.zay = my;
}

void world_pentagram_screen_pinch(float log_scale, long screen_x, long screen_y)
{
    if (!world_pentagram_screen_open() || !isfinite(log_scale))
        return;
    /* (straight, no easing: the web follows the fingers; the sharp repaint waits for them to rest, as for the wheel) */
    wps_zoom_ms = LbTimerClock();
    wps.zt = 0.0f;
    const float ns = max(wps_min_s(), min(wps_min_s() * 7.0f, wps.s * expf(log_scale)));
    wps.ox = (float)screen_x - ((float)screen_x - wps.ox) * ns / wps.s;
    wps.oy = (float)screen_y - ((float)screen_y - wps.oy) * ns / wps.s;
    wps.s = ns;
}

static void wps_fly_to(float wx, float wy)
{
    wps.zt = 0.0f;
    wps.s = wps_min_s() * 2.4f;
    wps.ox = (float)wps.sw / 2.0f - wx * wps.s;
    wps.oy = wps_top() + ((float)wps.sh - wps_top()) / 2.0f - wy * wps.s;
}

#define SX(x) ((x) * wps.s + wps.ox)
#define SY(y) ((y) * wps.s + wps.oy)

/** The node under a screen point (-1: none). */
static int wps_node_at(int mx, int my)
{
    if ((float)my < wps_top())
        return -1;
    int best = -1;
    float best_d = 1e30f;
    for (int i = 0; i < WPG_NODES; i++)
    {
        const struct WpgNode *n = &wpg_nodes[i];
        const float dx = (float)mx - SX(n->x), dy = (float)my - SY(n->y);
        const float r = (wps_rad[n->kind] + 6.0f) * wps.s;
        const float d = dx * dx + dy * dy;
        if ((d <= r * r) && (d < best_d))
        {
            best = i;
            best_d = d;
        }
    }
    return best;
}

/******************************************************************************/
/* Painting */

#define C_LAVA     UIC(255, 140, 50, 255)
#define C_LAVA_DIM UIC(226, 64, 26, 255)
#define C_GROOVE   UIC(8, 4, 3, 255)
#define C_LIT      UIC(255, 178, 74, 255)
#define C_CAN      UIC(255, 190, 110, 180)
#define C_LOCKED   UIC(255, 214, 170, 77)
#define C_PEND     UIC(255, 238, 180, 255)

/** A straight band from (x0, y0) to (x1, y1), `w` pixels wide. */
static inline void wps_blend(unsigned char *p, UiColour col, float cov);

/** A straight band (a thick line, square ends), row by row: only the pixels it covers and their edge (the canvas's
 *  path fill went over the band's whole box: the star's long channels cost a pass each). */
static void wps_band(struct UiCanvas *c, float x0, float y0, float x1, float y1, float w, UiColour col)
{
    const float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy);
    if ((l < 0.5f) || (c->px == NULL))
        return;
    const float ux = dx / l, uy = dy / l, hw = w * 0.5f;
    /* the band's corners, and the rows it spans */
    const float nx = -uy * hw, ny = ux * hw;
    const float qx[4] = {x0 + nx, x1 + nx, x1 - nx, x0 - nx}, qy[4] = {y0 + ny, y1 + ny, y1 - ny, y0 - ny};
    float ymin = qy[0], ymax = qy[0];
    for (int k = 1; k < 4; k++) { ymin = min(ymin, qy[k]); ymax = max(ymax, qy[k]); }
    const int ya = max(c->clip_y0, (int)floorf(ymin) - 1), yb = min(c->clip_y1, (int)ceilf(ymax) + 1);
    for (int y = ya; y < yb; y++)
    {
        /* the row's x range: where the quad's edges cross the row's top and bottom, one pixel more each side */
        float xa = 1e30f, xb = -1e30f;
        for (int k = 0; k < 4; k++)
        {
            const int k2 = (k + 1) & 3;
            const float ay = qy[k], by = qy[k2];
            for (int e = 0; e < 2; e++)
            {
                const float yy = (float)y + (float)e;
                if (((ay <= yy) && (by >= yy)) || ((by <= yy) && (ay >= yy)))
                {
                    const float tt = (fabsf(by - ay) < 1e-6f) ? 0.0f : (yy - ay) / (by - ay);
                    const float xx = qx[k] + (qx[k2] - qx[k]) * tt;
                    xa = min(xa, xx); xb = max(xb, xx);
                    if (fabsf(by - ay) < 1e-6f) { xa = min(xa, qx[k2]); xb = max(xb, qx[k2]); }
                }
            }
            if ((ay >= (float)y) && (ay <= (float)y + 1.0f)) { xa = min(xa, qx[k]); xb = max(xb, qx[k]); }
        }
        if (xb < xa)
            continue;
        const int ia = max(c->clip_x0, (int)floorf(xa) - 1), ib = min(c->clip_x1, (int)ceilf(xb) + 1);
        const float py = (float)y + 0.5f - y0;
        unsigned char *p = c->px + ((size_t)y * (size_t)c->w + (size_t)max(ia, 0)) * 4;
        for (int x = ia; x < ib; x++, p += 4)
        {
            const float px = (float)x + 0.5f - x0;
            const float along = px * ux + py * uy, across = fabsf(-px * uy + py * ux);
            const float cov = min(1.0f, max(0.0f, hw + 0.5f - across)) * min(1.0f, max(0.0f, min(along + 0.5f, l - along + 0.5f)));
            if (cov > 0.0f)
                wps_blend(p, col, cov);
        }
    }
}

static inline void wps_blend(unsigned char *p, UiColour col, float cov);

static UiColour wps_mix(UiColour a, UiColour b, float k)
{
    UiColour out = 0;
    for (int sh = 0; sh < 32; sh += 8)
    {
        const float va = (float)((a >> sh) & 0xFF), vb = (float)((b >> sh) & 0xFF);
        out |= (UiColour)((unsigned)(va + (vb - va) * k + 0.5f) & 0xFF) << sh;
    }
    return out;
}

/** A disc, its colour going from c0 at the top to c1 at the bottom, row by row: the inside of an opaque one is written
 *  straight, only its edge blended (the canvas's rounded-box fill blended every pixel: the floor alone cost a pass). */
static void wps_circle(struct UiCanvas *c, float cx, float cy, float r, UiColour c0, UiColour c1)
{
    if ((c->px == NULL) || (r <= 0.0f))
        return;
    const float ro = r + 1.0f, ri = max(0.0f, r - 1.0f);
    const int y0 = max(c->clip_y0, (int)floorf(cy - ro)), y1 = min(c->clip_y1, (int)ceilf(cy + ro));
    for (int y = y0; y < y1; y++)
    {
        const float dy = (float)y + 0.5f - cy, ady = fabsf(dy);
        if (ady >= ro)
            continue;
        const UiColour col = wps_mix(c0, c1, min(1.0f, max(0.0f, (dy + r) / (2.0f * r))));
        const TbBool opaque = ((col >> 24) == 0xFF);
        const uint32_t word = (uint32_t)((col >> 16) & 0xFF) | ((uint32_t)((col >> 8) & 0xFF) << 8) |
            ((uint32_t)(col & 0xFF) << 16) | 0xFF000000u;
        const float xo = sqrtf(ro * ro - dy * dy), xi = (ady < ri) ? sqrtf(ri * ri - dy * dy) : 0.0f;
        const int xa = max(c->clip_x0, (int)floorf(cx - xo)), xb = min(c->clip_x1, (int)ceilf(cx + xo));
        const int ia = (xi > 0.0f) ? (int)ceilf(cx - xi) : xb, ib = (xi > 0.0f) ? (int)floorf(cx + xi) : xb;
        unsigned char *row = c->px + (size_t)y * (size_t)c->w * 4;
        for (int x = xa; x < xb; x++)
        {
            unsigned char *p = row + (size_t)x * 4;
            if ((x >= ia) && (x < ib))
            {
                /* the inside */
                if (opaque)
                {
                    const int n = min(ib, xb) - x;
                    uint32_t *q = (uint32_t *)p;
                    for (int k = 0; k < n; k++)
                        q[k] = word;
                    x += n - 1;
                } else
                    wps_blend(p, col, 1.0f);
                continue;
            }
            const float dx = (float)x + 0.5f - cx;
            const float cov = min(1.0f, max(0.0f, r + 0.5f - sqrtf(dx * dx + dy * dy)));
            if (cov > 0.0f)
                wps_blend(p, col, cov);
        }
    }
}

static inline void wps_blend(unsigned char *p, UiColour col, float cov)
{
    const float a = (float)(col >> 24) * cov;
    if (a <= 0.0f)
        return;
    const float k = a / 255.0f, ia = 1.0f - k;
    p[0] = (unsigned char)((float)((col >> 16) & 0xFF) * k + (float)p[0] * ia + 0.5f);
    p[1] = (unsigned char)((float)((col >> 8) & 0xFF) * k + (float)p[1] * ia + 0.5f);
    p[2] = (unsigned char)((float)(col & 0xFF) * k + (float)p[2] * ia + 0.5f);
    p[3] = (unsigned char)(a + (float)p[3] * ia + 0.5f);
}

/** A ring of radius r and half-width hw (soft: a glow fading out from r), touching only the pixels near it, row by row
 *  (the canvas's own stroke goes over every pixel of the ring's square: the screen's big rings cost a whole pass each). */
static void wps_annulus(struct UiCanvas *c, float cx, float cy, float r, float hw, UiColour col, TbBool soft)
{
    if ((c->px == NULL) || (hw <= 0.0f) || (r <= 0.0f))
        return;
    const float ro = r + hw + 1.0f, ri = max(0.0f, r - hw - 1.0f);
    const int y0 = max(c->clip_y0, (int)floorf(cy - ro)), y1 = min(c->clip_y1, (int)ceilf(cy + ro));
    for (int y = y0; y < y1; y++)
    {
        const float dy = (float)y + 0.5f - cy, ady = fabsf(dy);
        if (ady >= ro)
            continue;
        const float xo = sqrtf(ro * ro - dy * dy), xi = (ady < ri) ? sqrtf(ri * ri - dy * dy) : 0.0f;
        for (int side = 0; side < 2; side++)
        {
            int xa, xb;
            if (xi <= 0.0f)
            {
                if (side == 1)
                    break;
                xa = (int)floorf(cx - xo); xb = (int)ceilf(cx + xo);
            } else if (side == 0)
            {
                xa = (int)floorf(cx - xo); xb = (int)ceilf(cx - xi);
            } else
            {
                xa = (int)floorf(cx + xi); xb = (int)ceilf(cx + xo);
            }
            xa = max(xa, c->clip_x0);
            xb = min(xb, c->clip_x1);
            unsigned char *p = c->px + ((size_t)y * (size_t)c->w + (size_t)max(xa, 0)) * 4;
            for (int x = xa; x < xb; x++, p += 4)
            {
                const float dx = (float)x + 0.5f - cx;
                const float e = fabsf(sqrtf(dx * dx + dy * dy) - r);
                float cov;
                if (soft)
                {
                    const float f = max(0.0f, 1.0f - e / hw);
                    cov = f * f;
                } else
                    cov = min(1.0f, max(0.0f, hw + 0.5f - e));
                if (cov > 0.0f)
                    wps_blend(p, col, cov);
            }
        }
    }
}

static void wps_ring(struct UiCanvas *c, float cx, float cy, float r, float w, UiColour col)
{
    wps_annulus(c, cx, cy, r, w * 0.5f, col, false);
}

static void wps_octagon(struct UiCanvas *c, float cx, float cy, float r, UiColour col)
{
    float xy[16];
    for (int k = 0; k < 8; k++)
    {
        const float a = (float)(M_PI / 8.0 + k * M_PI / 4.0);
        xy[2 * k] = cx + r * cosf(a);
        xy[2 * k + 1] = cy + r * sinf(a);
    }
    const int cnt = 8;
    ui_fill_path(c, xy, &cnt, 1, col);
}

/** An icon fitted in a box of `box` pixels round (cx, cy), greyed when `grey`. */
static void wps_icon(struct UiCanvas *c, int icon, float cx, float cy, float box, TbBool grey)
{
    int w = 0, h = 0;
    const unsigned char *px = world_pentagram_icon(icon, &w, &h);
    if ((px == NULL) || (w <= 0) || (h <= 0))
        return;
    const float k = min(box / (float)w, box / (float)h);
    const int dw = max(1, (int)(w * k + 0.5f)), dh = max(1, (int)(h * k + 0.5f));
    if (grey)
        ui_image_gain(c, (int)(cx - dw / 2.0f), (int)(cy - dh / 2.0f), dw, dh, px, w, h, 0.45f);
    else
        ui_image(c, (int)(cx - dw / 2.0f), (int)(cy - dh / 2.0f), dw, dh, px, w, h, 0.0f);
}

/* the runes: little glyphs of straight strokes (unit box, y down), drawn upright to the ring as it turns */
static const float wps_rune_segs[12][8] = {
    {0.5f, 0, 0.5f, 1, 0.5f, 0.2f, 0.9f, 0.45f}, {0.2f, 0, 0.2f, 1, 0.2f, 0, 0.8f, 0.5f},
    {0.5f, 0, 0.5f, 1, 0.1f, 0.3f, 0.9f, 0.3f}, {0.2f, 0, 0.2f, 1, 0.8f, 0, 0.8f, 1},
    {0.5f, 0, 0.5f, 1, 0.5f, 0.5f, 0.9f, 0.1f}, {0.2f, 0, 0.8f, 1, 0.8f, 0, 0.2f, 1},
    {0.5f, 0, 0.5f, 1, 0.2f, 0.6f, 0.8f, 0.6f}, {0.3f, 0, 0.3f, 1, 0.3f, 0.5f, 0.8f, 0.9f},
    {0.5f, 0, 0.5f, 1, 0.1f, 0.1f, 0.5f, 0.5f}, {0.2f, 0.1f, 0.8f, 0.5f, 0.8f, 0.5f, 0.2f, 0.9f},
    {0.5f, 0, 0.5f, 1, 0.5f, 0.0f, 0.9f, 0.3f}, {0.2f, 0, 0.2f, 1, 0.2f, 0.5f, 0.8f, 0.5f},
};

static void wps_runes(struct UiCanvas *c, float cx, float cy, float r, float size, float turn, int count, UiColour col)
{
    for (int k = 0; k < count; k++)
    {
        const float a = turn + (float)(2.0 * M_PI * k / count);
        const float ux = cosf(a), uy = sinf(a);      /* outward */
        const float vx = -uy, vy = ux;              /* along the ring */
        const float bx = cx + ux * r, by = cy + uy * r;
        const float *g = wps_rune_segs[(k * 7 + 3) % 12];
        for (int s = 0; s < 2; s++)
        {
            /* glyph x along the ring, glyph y from outside to inside */
            const float gx0 = (g[4 * s] - 0.5f) * size * 0.6f, gy0 = (0.5f - g[4 * s + 1]) * size;
            const float gx1 = (g[4 * s + 2] - 0.5f) * size * 0.6f, gy1 = (0.5f - g[4 * s + 3]) * size;
            wps_band(c, bx + vx * gx0 + ux * gy0, by + vy * gx0 + uy * gy0, bx + vx * gx1 + ux * gy1, by + vy * gx1 + uy * gy1,
                max(1.2f, size * 0.12f), col);
        }
    }
}

/* the screen's ground (one colour: the cached web is laid on it at any place; the palette's nearest colour, so that the
   game UI's box under the web on OpenGL/Vulkan matches it exactly) */
static UiColour wps_bg_col = UIC(17, 11, 8, 255);
static TbPixel wps_bg_index;
#define WPS_BG wps_bg_col

/** The runes, turning slowly clockwise (one turn in 4 minutes), and the Heart's own ring the other way: drawn over the
 *  cached web on every repaint of the screen (they turn a step every 2 s). */
static void wps_paint_runes(struct UiCanvas *c)
{
    const float s = wps.s, hx = SX(0), hy = SY(0);
    const unsigned long now = (LbTimerClock() / 2000UL) * 2000UL;
    /* each 2 s step well under half the runes' spacing, so that the eye follows them the way they go (2026-11-28: the
       outer ring's 3-degree step against its 3.75-degree spacing read as a turn backwards, the inner ring's way): the
       outer ring 1 degree clockwise a step (96 runes, 3.75 degrees apart), the inner 4 degrees counter-clockwise (28,
       12.9 degrees apart) */
    const float t = (float)(now % 720000UL) / 720000.0f * (float)(2.0 * M_PI);
    const float t2 = (float)(now % 180000UL) / 180000.0f * (float)(2.0 * M_PI);
    wps_runes(c, hx, hy, (WPG_RING + 35) * s, max(6.0f, 30.0f * s), t, 96, UIC(255, 110, 50, 120));
    wps_runes(c, hx, hy, 118.0f * s, max(4.0f, 19.0f * s), -t2, 28, UIC(255, 90, 40, 140));
}

static void wps_fill_bg(struct UiCanvas *c)
{
    if (c->px == NULL)
        return;
    const uint32_t word = (uint32_t)((WPS_BG >> 16) & 0xFF) | ((uint32_t)((WPS_BG >> 8) & 0xFF) << 8) |
        ((uint32_t)(WPS_BG & 0xFF) << 16) | 0xFF000000u;
    uint32_t *q = (uint32_t *)c->px;
    const size_t n = (size_t)c->w * (size_t)c->h;
    for (size_t k = 0; k < n; k++)
        q[k] = word;
}

static void wps_paint_background(struct UiCanvas *c)
{
    const float s = wps.s, hx = SX(0), hy = SY(0);
    wps_fill_bg(c);
    /* the floor inside the ring: a little warmer than round it */
    wps_circle(c, hx, hy, (WPG_RING + 70) * s, UIC(30, 19, 14, 255), UIC(18, 11, 8, 255));
    /* the circles: dark grooves with lava */
    wps_ring(c, hx, hy, WPG_RING * s, max(2.0f, 14.0f * s), C_GROOVE);
    wps_ring(c, hx, hy, (WPG_RING + 70) * s, max(2.0f, 10.0f * s), C_GROOVE);
    wps_ring(c, hx, hy, 152.0f * s, max(2.0f, 10.0f * s), C_GROOVE);
    wps_ring(c, hx, hy, 232.0f * s, max(1.0f, 6.0f * s), C_GROOVE);
    if (!um_host_flat())
        wps_annulus(c, hx, hy, WPG_RING * s, max(3.0f, 10.0f * s), UIC(255, 90, 30, 60), true);
    wps_ring(c, hx, hy, WPG_RING * s, max(1.5f, 3.5f * s), C_LAVA);
    wps_ring(c, hx, hy, 152.0f * s, max(1.2f, 3.0f * s), C_LAVA);
    /* the star: five lava channels in grooves */
    float tx[5], ty[5];
    for (int k = 0; k < 5; k++)
    {
        const double a = (-90.0 + 72.0 * k) * M_PI / 180.0;
        tx[k] = SX((float)(WPG_RING * cos(a)));
        ty[k] = SY((float)(WPG_RING * sin(a)));
    }
    static const int order[6] = {0, 2, 4, 1, 3, 0};
    for (int pass = 0; pass < 3; pass++)
        for (int k = 0; k < 5; k++)
        {
            const int a = order[k], b = order[k + 1];
            const float w = (pass == 0) ? 40.0f : (pass == 1) ? 26.0f : 9.0f;
            const UiColour col = (pass == 0) ? C_GROOVE : (pass == 1) ? UIC(36, 16, 9, 255) : C_LAVA_DIM;
            wps_band(c, tx[a], ty[a], tx[b], ty[b], max(1.5f, w * s), col);
            if (pass == 2)
                wps_band(c, tx[a], ty[a], tx[b], ty[b], max(1.0f, 4.0f * s), C_LAVA);
        }
    /* braziers at the points */
    for (int k = 0; k < 5; k++)
    {
        if (!um_host_flat())
            ui_glow_rrect(c, tx[k] - 30 * s, ty[k] - 30 * s, tx[k] + 30 * s, ty[k] + 30 * s, 30 * s, 90 * s, UIC(255, 140, 50, 70));
        ui_fill_rrect(c, tx[k] - 30 * s, ty[k] + 4 * s, tx[k] + 30 * s, ty[k] + 26 * s, 4 * s, UIC(42, 26, 18, 255), UIC(20, 12, 8, 255), false);
        wps_circle(c, tx[k], ty[k] - 14 * s, 14 * s, UIC(255, 210, 120, 230), UIC(255, 120, 40, 230));
    }
    /* the Foci's names round the ring */
    for (int f = 0; f < WPG_FOCI; f++)
    {
        const int got = wps_focus_pts(f) + ((wps_group_pick(f) >= 0) ? 1 : 0);
        const float px = max(10.0f, 36.0f * s);
        char up[96];
        snprintf(up, sizeof(up), "%s", world_text(wpg_foci_names[f]));
        if (install_info.lang_id == Lang_English)
            for (char *q = up; *q; q++) *q = (char)toupper((unsigned char)*q);
        ui_text_box(c, UiF_Head, px, SX(wpg_labels[f][0]) - 400, SY(wpg_labels[f][1]) - px, 800, px, 1,
            got ? UIC(255, 214, 140, 255) : UIC(222, 178, 88, 140), px * 0.2f, true, up);
        char num[16];
        snprintf(num, sizeof(num), "%d", got);
        ui_text_box(c, UiF_Num, px * 0.85f, SX(wpg_labels[f][0]) - 100, SY(wpg_labels[f][1]) + px * 0.2f, 200, px, 1,
            got ? C_LIT : UIC(222, 178, 88, 110), 0, false, num);
    }
}

/** A link's state: 2 both ends held (molten), 1 one end (a way open), 0 none. */
static void wps_paint_web(struct UiCanvas *c)
{
    const float s = wps.s;
    for (int e = 0; e < WPG_EDGES; e++)
    {
        const struct WpgNode *a = &wpg_nodes[wpg_edges[e][0]], *b = &wpg_nodes[wpg_edges[e][1]];
        const TbBool ha = wps_has(wpg_edges[e][0]), hb = wps_has(wpg_edges[e][1]);
        const float dx = (float)(b->x - a->x), dy = (float)(b->y - a->y), l = sqrtf(dx * dx + dy * dy);
        const float ra = wps_rad[a->kind] + 4.0f, rb = wps_rad[b->kind] + 4.0f;
        if (l <= ra + rb)
            continue;
        const float x0 = SX(a->x + dx / l * ra), y0 = SY(a->y + dy / l * ra), x1 = SX(b->x - dx / l * rb), y1 = SY(b->y - dy / l * rb);
        if (ha && hb)
        {
            if (!um_host_flat())
                wps_band(c, x0, y0, x1, y1, max(3.0f, 14.0f * s), UIC(255, 120, 40, 60));
            wps_band(c, x0, y0, x1, y1, max(2.0f, 6.0f * s), C_LIT);
        }
        else if (ha || hb)
            wps_band(c, x0, y0, x1, y1, max(1.5f, 3.5f * s), UIC(255, 190, 110, 110));
        else
            wps_band(c, x0, y0, x1, y1, max(1.0f, 3.0f * s), UIC(255, 214, 170, 40));
    }
    /* the gates */
    for (int g = 0; g < WPG_GATES; g++)
    {
        const struct WpgGate *gt = &wpg_gates[g];
        char txt[40];
        TbBool ok;
        float w = 84.0f;
        if (gt->duo[0] != 255)
        {
            const int pa = wps_focus_pts(gt->duo[0]), pb = wps_focus_pts(gt->duo[1]);
            ok = (pa >= WPG_DUO_GATE_POINTS) && (pb >= WPG_DUO_GATE_POINTS);
            snprintf(txt, sizeof(txt), ok ? "%d + %d" : "%d+%d / %d+%d", ok ? WPG_DUO_GATE_POINTS : min(pa, WPG_DUO_GATE_POINTS),
                ok ? WPG_DUO_GATE_POINTS : min(pb, WPG_DUO_GATE_POINTS), WPG_DUO_GATE_POINTS, WPG_DUO_GATE_POINTS);
            w = 112.0f;
        } else
        {
            const int fp = wps_focus_pts(gt->group);
            ok = fp >= WPG_GATE_POINTS;
            snprintf(txt, sizeof(txt), ok ? "%d" : "%d / %d", ok ? WPG_GATE_POINTS : fp, WPG_GATE_POINTS);
        }
        const float gx = SX(gt->x), gy = SY(gt->y), hw = w * 0.5f * s, hh = 15.0f * s;
        ui_fill_rrect(c, gx - hw, gy - hh, gx + hw, gy + hh, hh, UIC(18, 11, 8, 255), UIC(18, 11, 8, 255), false);
        ui_stroke_rrect(c, gx - hw, gy - hh, gx + hw, gy + hh, hh, max(1.0f, 2.0f * s), ok ? C_LIT : UIC(255, 214, 170, 70));
        ui_text_box(c, UiF_Num, max(8.0f, 16.0f * s), gx - hw, gy - hh, 2 * hw, 2 * hh, 1, ok ? UIC(255, 208, 138, 255) : UIC(200, 184, 160, 255), 0, false, txt);
    }
    /* the nodes */
    for (int i = 1; i < WPG_NODES; i++)
    {
        const struct WpgNode *n = &wpg_nodes[i];
        const float r = wps_rad[n->kind] * s, cx = SX(n->x), cy = SY(n->y);
        if ((cx < -60) || (cy < -60) || (cx > c->w + 60) || (cy > c->h + 60))
            continue;
        const TbBool has = wps_has(i), can = wps_can_learn(i), pend = (wps.pend[i] > 0) && (world_pentagram_points(my_player_number, i) == 0);
        const TbBool other = (n->kind == WpgK_Key) && (wps_group_pick(n->group) >= 0) && !has;
        const TbBool grey = !has && !can;
        const UiColour ring = pend ? C_PEND : has ? C_LIT : can ? C_CAN : C_LOCKED;
        const float rw = max(1.0f, (has ? 3.5f : can ? 2.5f : 2.0f) * s);
        TbBool found = false;
        if (wps.search[0] != 0)
        {
            found = SDL_strcasestr(world_text(n->name), wps.search) != NULL ||
                SDL_strcasestr(n->name, wps.search) != NULL;
        }
        if (has && !pend && !um_host_flat())
            ui_glow_rrect(c, cx - r, cy - r, cx + r, cy + r, r, max(2.0f, 10.0f * s), UIC(255, 140, 40, 70));
        if (n->kind == WpgK_Key)
        {
            wps_octagon(c, cx, cy, r, other ? UIC(255, 214, 170, 30) : ring);
            wps_octagon(c, cx, cy, r - rw, has ? UIC(184, 54, 26, 255) : UIC(30, 21, 16, 255));
            if (n->icon >= 0)
                wps_icon(c, n->icon, cx, cy, 54.0f * s, grey || other);
        }
        else
        {
            wps_circle(c, cx, cy, r, has ? UIC(122, 52, 20, 255) : UIC(74, 52, 40, 255), has ? UIC(22, 11, 7, 255) : UIC(18, 12, 9, 255));
            wps_ring(c, cx, cy, r, rw, ring);
            if (n->kind == WpgK_Minor)
                wps_circle(c, cx, cy, max(1.5f, 5.0f * s), has ? UIC(255, 210, 122, 255) : can ? UIC(255, 190, 110, 128) : UIC(255, 214, 170, 46),
                    has ? UIC(255, 210, 122, 255) : can ? UIC(255, 190, 110, 128) : UIC(255, 214, 170, 46));
            else if (n->icon >= 0)
                wps_icon(c, n->icon, cx, cy, ((n->kind == WpgK_Core) ? 54.0f : 42.0f) * s, grey);
            if (n->kind == WpgK_Core)
                wps_ring(c, cx, cy, r + 8 * s, max(1.0f, 2.0f * s), has ? UIC(255, 200, 110, 190) : UIC(255, 214, 170, 46));
            if (n->max > 1)
            {
                char b[8];
                snprintf(b, sizeof(b), "%d/%d", wps_pts(i), n->max);
                const float bw = 19.0f * s, bh = 9.5f * s, by = cy + r;
                const TbBool p = wps_pts(i) > 0;
                ui_fill_rrect(c, cx - bw, by - bh, cx + bw, by + bh, bh, p ? UIC(122, 46, 16, 255) : UIC(20, 13, 10, 255), p ? UIC(122, 46, 16, 255) : UIC(20, 13, 10, 255), false);
                ui_stroke_rrect(c, cx - bw, by - bh, cx + bw, by + bh, bh, max(1.0f, 1.5f * s), p ? C_LIT : UIC(255, 214, 170, 64));
                ui_text_box(c, UiF_Num, max(7.0f, 14.0f * s), cx - bw, by - bh, 2 * bw, 2 * bh, 1, p ? UIC(255, 233, 200, 255) : UIC(170, 156, 132, 255), 0, false, b);
            }
        }
        if (found)
            wps_ring(c, cx, cy, r + 10 * s, max(1.5f, 3.0f * s), UIC(120, 220, 255, 230));
    }
}

/* the Heart's portrait, smoothly enlarged once (the user: the high definition picture, not pixels) */
static unsigned char *wps_reaper_px;
static int wps_reaper_size;

static const unsigned char *wps_reaper_picture(int size)
{
    if ((wps_reaper_px != NULL) && (wps_reaper_size == size))
        return wps_reaper_px;
    int w = 0, h = 0;
    const unsigned char *src = world_pentagram_icon(wpg_nodes[WPG_HEART_NODE].icon, &w, &h);
    if ((src == NULL) || (size <= 0))
        return NULL;
    free(wps_reaper_px);
    wps_reaper_px = (unsigned char *)malloc((size_t)size * size * 4);
    if (wps_reaper_px == NULL)
        return NULL;
    wps_reaper_size = size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            const float fx = ((float)x + 0.5f) * w / size - 0.5f, fy = ((float)y + 0.5f) * h / size - 0.5f;
            const int x0 = max(0, min(w - 1, (int)floorf(fx))), y0 = max(0, min(h - 1, (int)floorf(fy)));
            const int x1 = min(w - 1, x0 + 1), y1 = min(h - 1, y0 + 1);
            const float ax = fx - floorf(fx), ay = fy - floorf(fy);
            for (int ch = 0; ch < 4; ch++)
            {
                const float v = (1 - ay) * ((1 - ax) * src[(y0 * w + x0) * 4 + ch] + ax * src[(y0 * w + x1) * 4 + ch]) +
                    ay * ((1 - ax) * src[(y1 * w + x0) * 4 + ch] + ax * src[(y1 * w + x1) * 4 + ch]);
                wps_reaper_px[((size_t)y * size + x) * 4 + ch] = (unsigned char)max(0.0f, min(255.0f, v + 0.5f));
            }
        }
    return wps_reaper_px;
}

/** The Heart: beating, or once unlocked the Reaper; the crack and the flash between. */
static void wps_paint_heart(struct UiCanvas *c)
{
    const float s = wps.s, hx = SX(0), hy = SY(0), r = WPS_HEART_R * s;
    const TbBool reaper = world_pentagram_points(my_player_number, WPG_HEART_NODE) > 0;
    const unsigned long since = wps.crack_started ? (unsigned long)LbTimerClock() - wps.crack_started : 100000UL;
    if (!um_host_flat())
        ui_glow_rrect(c, hx - r, hy - r, hx + r, hy + r, r, 110 * s, reaper ? UIC(255, 90, 20, 70) : UIC(255, 40, 20, 80));
    if (reaper && (since > 900))
    {
        wps_circle(c, hx, hy, r, UIC(90, 20, 8, 255), UIC(12, 3, 2, 255));
        wps_ring(c, hx, hy, r + 9 * s, max(2.0f, 5.0f * s), C_LAVA);
        const int size = max(8, (int)(2 * (r - 4 * s)));
        const unsigned char *pic = wps_reaper_picture(size);
        if (pic != NULL)
            ui_image(c, (int)(hx - size / 2.0f), (int)(hy - size / 2.0f), size, size, pic, size, size, size / 2.0f);
        wps_ring(c, hx, hy, r - 4 * s, max(1.0f, 2.0f * s), UIC(255, 200, 120, 150));
    } else
    {
        /* the beat (the launcher's heart rhythm) */
        const float ph = (float)(LbTimerClock() % 1100UL) / 1100.0f;
        const float k = (ph < 0.12f) ? 1.0f + 0.07f * ph / 0.12f : (ph < 0.24f) ? 1.07f - 0.08f * (ph - 0.12f) / 0.12f :
            (ph < 0.36f) ? 0.99f + 0.05f * (ph - 0.24f) / 0.12f : 1.04f - 0.04f * min(1.0f, (ph - 0.36f) / 0.3f);
        const float rr = r * k;
        wps_circle(c, hx, hy, rr, UIC(255, 120, 90, 255), UIC(70, 4, 4, 255));
        wps_circle(c, hx - 16 * s, hy - 24 * s, 16 * s, UIC(255, 220, 200, 90), UIC(255, 220, 200, 0));
        wps_ring(c, hx, hy, rr, max(1.0f, 3.0f * s), UIC(255, 200, 150, 140));
        if (wps_can_learn(WPG_HEART_NODE) || wps.pend[WPG_HEART_NODE])
            wps_ring(c, hx, hy, r + 8 * s, max(1.5f, 3.0f * s), wps.pend[WPG_HEART_NODE] ? C_PEND : C_CAN);
        if (since <= 1900)
        {
            /* the crack: bright lines out from the middle, then the flash */
            unsigned int seed = 7;
            const float grow = min(1.0f, since / 700.0f);
            for (int k2 = 0; k2 < 8; k2++)
            {
                float ang = (float)(k2 * 45) * (float)M_PI / 180.0f, rad = 0, px = hx, py = hy;
                while (rad < (WPS_HEART_R + 6) * grow)
                {
                    seed = seed * 1103515245u + 12345u;
                    rad += 12.0f + (float)((seed >> 16) % 10);
                    ang += ((float)((seed >> 8) % 100) / 100.0f - 0.5f) * 0.7f;
                    const float nx = hx + cosf(ang) * min(rad, WPS_HEART_R + 6.0f) * s, ny = hy + sinf(ang) * min(rad, WPS_HEART_R + 6.0f) * s;
                    wps_band(c, px, py, nx, ny, max(1.5f, 3.5f * s), UIC(255, 243, 200, 255));
                    px = nx;
                    py = ny;
                }
            }
            if (since > 600)
            {
                const float f = min(1.0f, (since - 600) / 1200.0f);
                const float fr = r * (1.0f + 3.0f * f);
                wps_circle(c, hx, hy, fr, UIC(255, 255, 240, (int)(230 * (1 - f))), UIC(255, 120, 40, 0));
            }
        }
    }
    if (wps.hover == WPG_HEART_NODE)
        wps_ring(c, hx, hy, r + 15 * s, max(1.5f, 3.0f * s), UM_GOLD_HI);
}

/** Measure and draw with the same UTF-8 line breaks. */
#define WPS_WRAP_ROWS 18
static int wps_wrap(int font, float px, float width, const char *text, char out[][200])
{
    int n = 0;
    while (*text && n < WPS_WRAP_ROWS)
    {
        while (*text == ' ')
            ++text;
        int len = ui_text_line_bytes(font, px, width, text, out[n], 200);
        if (len <= 0)
            break;
        text += len;
        ++n;
    }
    return n;
}

/** Wrapped rows from yy (their tops), drawn unless measuring; returns the height they take. */
static float wps_rows(struct UiCanvas *c, int font, float px, float x, float yy, float width, UiColour col, const char *text,
    TbBool draw)
{
    char rows[WPS_WRAP_ROWS][200];
    const int n = wps_wrap(font, px, width, text, rows);
    const float lh = px * 1.35f;
    for (int k = 0; (k < n) && draw; k++)
        ui_text(c, font, px, x, yy + k * lh + px * 1.02f, col, 0, false, rows[k]);
    return n * lh;
}

/** The card of a node (measure: only its height). Returns its height. Every line wraps inside it (the user,
 *  2026-11-27: the text went past the card). */
static float wps_paint_card(struct UiCanvas *c, int node, float x, float y, float w, TbBool learn_button, TbBool measure)
{
    const float u = wps.u, pad = 16 * u;
    const struct WpgNode *n = &wpg_nodes[node];
    const struct UmStyle st = {u, um_host_flat()};
    const float body = max(12.0f, 16 * u), small = max(11.0f, 13 * u), head = max(14.0f, 25 * u);
    const float inner = w - 2 * pad, text_x = x + pad + 18 * u, text_w = inner - 18 * u;
    const TbBool draw = !measure;
    const TbBool reaper = (node == WPG_HEART_NODE);
    const int p = (n->kind == WpgK_Key || reaper) ? (wps_has(node) && !(reaper && world_pentagram_points(my_player_number, node) == 0) ? 1 : 0) : wps_pts(node);
    char kind[256];
    static const char *const kinds[5] = {"The last point", "Minor skill", "Major skill", "Focus core", "Keystone (choose one of two)"};
    snprintf(kind, sizeof(kind), "%s  -  %s  -  %d/%d", world_text(n->where), world_text(kinds[n->kind]), p, n->max);
    /* (the design notes' "Touches:" line, the game systems a skill works through, is not shown: the user, 2026-11-28) */
    const char *why = wps_can_learn(node) ? (learn_button ? "" : world_text("Click: learn (pending until Confirm). Right-click: take a pending point back"))
        : ((wps.pend[node] > 0) ? world_text("Pending: Confirm to spend it") : world_pentagram_why(my_player_number, node));
    /* the height first (the same rows as drawn), then the card and its rows */
    float h = 0;
    for (int pass = 0; pass < (draw ? 2 : 1); pass++)
    {
        const TbBool paint = (pass == 1); /* (pass 0 measures) */
        if (paint)
        {
            um_card(c, &st, x, y, x + w, y + h);
            if (!st.flat)
                ui_fill_rrect(c, x, y, x + w, y + h, 12 * u, UIC(36, 24, 19, 240), UIC(16, 11, 9, 245), false);
        }
        float yy = y + pad;
        yy += wps_rows(c, UiF_Head, head, x + pad, yy, inner, UM_GOLD_HI, world_text(n->name), paint) + 4 * u;
        yy += wps_rows(c, UiF_Body, small, x + pad, yy, inner, UM_DIM, kind, paint) + 8 * u;
        for (int k = 0; k < 3; k++)
        {
            if (n->lines[k][0] == 0)
                continue;
            const TbBool had = k < p, next = (k == p) && wps_can_learn(node);
            const UiColour col = had ? UM_TEXT : next ? UM_GOLD_HI : UM_DIM;
            if (paint)
            {
                /* the point's dot, level with its first row */
                const float dy = yy + body * 0.66f;
                wps_circle(c, x + pad + 5 * u, dy, 5 * u, had ? C_LIT : UIC(0, 0, 0, 0), had ? C_LIT : UIC(0, 0, 0, 0));
                wps_ring(c, x + pad + 5 * u, dy, 5 * u, max(1.0f, 1.5f * u), col);
            }
            yy += wps_rows(c, UiF_Body, body, text_x, yy, text_w, col, world_text(n->lines[k]), paint) + 4 * u;
        }
        yy += 6 * u;
        if ((why != NULL) && (why[0] != 0))
            yy += wps_rows(c, UiF_Body, small, x + pad, yy, inner, UM_GOLD, why, paint) + 4 * u;
        if (learn_button)
        {
            if (paint)
            {
                const TbBool can = wps_can_learn(node);
                um_button(c, &st, x + pad, yy + 6 * u, x + w - pad, yy + 50 * u, can ? UmB_Primary : UmB_Normal, can ? UmS_Normal : UmS_Off,
                    20 * u, can ? world_text("Learn - 1 point") : world_text("Learn"));
            }
            yy += 54 * u;
        }
        if (!paint)
            h = yy + pad - y;
    }
    return h;
}

/* the chrome's buttons, as last painted (screen pixels) */
enum WpsBtn { WpsB_Back = 0, WpsB_Search, WpsB_Reset, WpsB_ZoomOut, WpsB_ZoomIn, WpsB_Fit, WpsB_Confirm, WpsB_Cancel, WpsB_Learn,
    WpsB_Foci, WpsB_Rest, WpsB_Close, WpsB_Count };
static float wps_btn[WpsB_Count][4];
static float wps_foci_rows[WPG_FOCI][4];
static float wps_foci_r[4];   /* the Foci card, and the node card, as last painted (the Heart's own picture avoids them) */
static float wps_card_r[4];

static TbBool wps_in(const float *r, int mx, int my)
{
    return (mx >= r[0]) && (mx < r[2]) && (my >= r[1]) && (my < r[3]);
}

static void wps_set_btn(int b, float x0, float y0, float x1, float y1)
{
    wps_btn[b][0] = x0; wps_btn[b][1] = y0; wps_btn[b][2] = x1; wps_btn[b][3] = y1;
}

static void wps_paint_chrome(struct UiCanvas *c, int mx, int my)
{
    const float u = wps.u, top = wps_top(), pad = 18 * u;
    const struct UmStyle st = {u, um_host_flat()};
    memset(wps_btn, 0, sizeof(wps_btn));
    /* the top strip */
    ui_fill_rrect(c, 0, 0, (float)c->w, top, 0, UIC(30, 18, 14, 235), UIC(10, 7, 6, 245), false);
    ui_fill_rrect(c, 0, top - 1, (float)c->w, top, 0, UIC(255, 214, 170, 40), UIC(255, 214, 170, 40), false);
    const float bh = 52 * u, by = (top - bh) / 2;
    const char *back = wps.compact ? world_text("< Profile") : world_text("< Return to Profile");
    const float bw = ui_text_width(UiF_Head, 21 * u, 0, back) + 40 * u;
    wps_set_btn(WpsB_Back, pad, by, pad + bw, by + bh);
    um_button(c, &st, pad, by, pad + bw, by + bh, UmB_Normal, wps_in(wps_btn[WpsB_Back], mx, my) ? UmS_Hot : UmS_Normal, 21 * u, back);
    /* the right: Close (the user, 2026-12-05), zoom, reset, search */
    float rx = (float)c->w - pad;
    const float rb = 44 * u, ry = (top - rb) / 2;
    {
        const float cw = ui_text_width(UiF_Head, 21 * u, 0, world_text("Close")) + 40 * u;
        wps_set_btn(WpsB_Close, rx - cw, by, rx, by + bh);
        um_button(c, &st, rx - cw, by, rx, by + bh, UmB_Normal, wps_in(wps_btn[WpsB_Close], mx, my) ? UmS_Hot : UmS_Normal, 21 * u, world_text("Close"));
        rx -= cw + 16 * u;
    }
    if (!wps.compact)
    {
        static const char *const zl[3] = {"[ ]", "+", "-"};
        static const int zb[3] = {WpsB_Fit, WpsB_ZoomIn, WpsB_ZoomOut};
        for (int k = 0; k < 3; k++)
        {
            wps_set_btn(zb[k], rx - rb, ry, rx, ry + rb);
            um_button(c, &st, rx - rb, ry, rx, ry + rb, UmB_Normal, wps_in(wps_btn[zb[k]], mx, my) ? UmS_Hot : UmS_Normal, 20 * u, zl[k]);
            rx -= rb + 10 * u;
        }
    }
    char reset[256];
    const long cost = world_pentagram_reset_cost(my_player_number);
    if ((wps.reset_armed != 0) && (game.play_gameturn - wps.reset_armed < 100))
        snprintf(reset, sizeof(reset), world_text("Click again: %ld gold"), cost);
    else
        snprintf(reset, sizeof(reset), wps.compact ? world_text("Reset") : world_text("Reset Tree - %ld gold"), cost);
    const float rw = ui_text_width(UiF_Head, 17 * u, 0, reset) + 32 * u;
    wps_set_btn(WpsB_Reset, rx - rw, ry, rx, ry + rb);
    um_button(c, &st, rx - rw, ry, rx, ry + rb, UmB_Normal, (cost <= 0 || !hh_local_allows(HH_Overseer)) ? UmS_Off : wps_in(wps_btn[WpsB_Reset], mx, my) ? UmS_Hot : UmS_Normal, 17 * u, reset);
    rx -= rw + 10 * u;
    const float sw = wps.compact ? rb : 220 * u;
    wps_set_btn(WpsB_Search, rx - sw, ry, rx, ry + rb);
    ui_fill_rrect(c, rx - sw, ry, rx, ry + rb, rb / 2, UIC(30, 18, 14, 230), UIC(10, 7, 6, 240), false);
    ui_stroke_rrect(c, rx - sw, ry, rx, ry + rb, rb / 2, 1, wps.search_on ? UM_GOLD_HI : UIC(255, 214, 170, 50));
    char stext[128];
    snprintf(stext, sizeof(stext), wps.search_on ? "%s_" : ((wps.search[0] != 0) ? "%s" : (wps.compact ? "?" : world_text("Search skills..."))), wps.search);
    ui_text_box(c, UiF_Body, max(11.0f, 15 * u), rx - sw + 16 * u, ry, sw - 24 * u, rb, wps.compact ? 1 : 0,
        (wps.search[0] || wps.search_on) ? UM_TEXT : UM_DIM, 0, false, stext);
    rx -= sw + 10 * u;
    /* the middle: the points */
    const float mid_l = pad + bw + 16 * u, mid_r = rx - 16 * u;
    char info[256];
    const int total = world_pentagram_total(my_player_number);
    snprintf(info, sizeof(info), wps.compact ? world_text("Points %d of %d - Level %d") : world_text("Ability Points - %d of %d spent - Level %d"),
        wps_spent(), total, world_player_level(my_player_number));
    const float info_size = max(11.0f, 15 * u);
    float title_w = wps.compact ? 0 : ui_text_width(UiF_Head, 15 * u, 4.5f * u, world_text("THE PENTAGRAM")) + 16 * u;
    const float disc = 58 * u;
    if (title_w + disc + 16 * u + ui_text_width(UiF_Body, info_size, 0, info) > mid_r - mid_l)
        title_w = 0;
    const float info_px = ui_text_fit(UiF_Body, info_size, 0, max(1.0f, mid_r - mid_l - title_w - disc - 16 * u), info);
    const float info_w = ui_text_width(UiF_Body, info_px, 0, info);
    float x = (mid_l + mid_r) / 2 - (title_w + disc + 16 * u + info_w) / 2;
    if (title_w > 0)
        ui_text(c, UiF_Head, 15 * u, x, top / 2 + 6 * u, UM_GOLD, 4.5f * u, false, world_text("THE PENTAGRAM"));
    x += title_w;
    if (!st.flat)
        ui_glow_rrect(c, x, top / 2 - disc / 2, x + disc, top / 2 + disc / 2, disc / 2, 14 * u, UIC(255, 90, 24, 110));
    wps_circle(c, x + disc / 2, top / 2, disc / 2, UIC(255, 176, 80, 255), UIC(92, 10, 7, 255));
    char fr[12];
    snprintf(fr, sizeof(fr), "%d", wps_free());
    ui_text_box(c, UiF_Num, 30 * u, x, top / 2 - disc / 2, disc, disc, 1, UIC(255, 244, 222, 255), 0, true, fr);
    x += disc + 16 * u;
    ui_text(c, UiF_Body, info_px, x, top / 2 - 2 * u, UM_TEXT, 0, false, info);
    {
        const int lv = world_player_level(my_player_number);
        const uint32_t xp = world_player_xp(my_player_number);
        const uint32_t a = world_player_level_xp(lv), b = world_player_level_xp(lv + 1);
        const float frac = (b > a) ? (float)(xp - a) / (float)(b - a) : 1.0f;
        um_bar(c, &st, x, top / 2 + 8 * u, x + min(260 * u, info_w), top / 2 + 17 * u, frac);
    }
    /* the Foci */
    memset(wps_foci_rows, 0, sizeof(wps_foci_rows));
    memset(wps_foci_r, 0, sizeof(wps_foci_r));
    if (!wps.compact)
    {
        const float fx = pad, fy = top + pad, fw = 250 * u, row = 34 * u;
        const float fh = 12 * u + 26 * u + WPG_FOCI * row + 12 * u;
        wps_foci_r[0] = fx; wps_foci_r[1] = fy; wps_foci_r[2] = fx + fw; wps_foci_r[3] = fy + fh;
        um_card(c, &st, fx, fy, fx + fw, fy + fh);
        ui_text(c, UiF_Head, 13 * u, fx + 18 * u, fy + 28 * u, UM_GOLD, 3 * u, false, world_text("FOCI"));
        for (int f = 0; f < WPG_FOCI; f++)
        {
            const float ry0 = fy + 38 * u + f * row;
            wps_foci_rows[f][0] = fx + 8 * u; wps_foci_rows[f][1] = ry0; wps_foci_rows[f][2] = fx + fw - 8 * u; wps_foci_rows[f][3] = ry0 + row;
            if (wps_in(wps_foci_rows[f], mx, my))
                ui_fill_rrect(c, wps_foci_rows[f][0], ry0, wps_foci_rows[f][2], ry0 + row, 8 * u, UIC(255, 226, 196, 16), UIC(255, 226, 196, 16), false);
            const int got = wps_focus_pts(f) + ((wps_group_pick(f) >= 0) ? 1 : 0);
            ui_text_box(c, UiF_Head, max(12.0f, 17 * u), fx + 18 * u, ry0, fw - 80 * u, row, 0, got ? UM_TEXT : UM_DIM, 0, false, world_text(wpg_foci_names[f]));
            char v[16];
            snprintf(v, sizeof(v), (wps_group_pick(f) >= 0) ? "%d *" : "%d", got);
            ui_text_box(c, UiF_Num, max(12.0f, 17 * u), fx + fw - 70 * u, ry0, 52 * u, row, 2, got ? UM_GOLD_HI : UM_DIM, 0, false, v);
        }
    }
    /* Day of Rest (learnt): declare tomorrow a safe day; once every 5 world days */
    {
        const int wait = world_pentagram_rest_wait(my_player_number);
        if (wait >= 0)
        {
            char rest[256];
            const struct WorldPentagram *s = world_pentagram_state(my_player_number);
            const long today = world_day_number();
            if ((s != NULL) && (s->rest_day == (uint32_t)(today + 1)))
                snprintf(rest, sizeof(rest), "%s", world_text("Day of Rest: tomorrow"));
            else if ((s != NULL) && (s->rest_day == (uint32_t)today))
                snprintf(rest, sizeof(rest), "%s", world_text("Day of Rest: today"));
            else if (wait > 0)
                snprintf(rest, sizeof(rest), (wait == 1) ? world_text("Day of Rest in %d day") : world_text("Day of Rest in %d days"), wait);
            else
                snprintf(rest, sizeof(rest), "%s", world_text("Declare a Day of Rest"));
            const float fs = max(12.0f, 16 * u), rh = 44 * u;
            const float rsw = ui_text_width(UiF_Head, fs, 0, rest) + 32 * u;
            /* under the Foci (the compact layout: over the bottom left) */
            const float x0 = pad;
            const float y0 = wps.compact ? ((float)c->h - pad - rh) : (top + pad + 12 * u + 26 * u + WPG_FOCI * 34 * u + 12 * u + 14 * u);
            wps_set_btn(WpsB_Rest, x0, y0, x0 + rsw, y0 + rh);
            um_button(c, &st, x0, y0, x0 + rsw, y0 + rh, UmB_Normal, (wait != 0 || !hh_local_allows(HH_Overseer)) ? UmS_Off :
                wps_in(wps_btn[WpsB_Rest], mx, my) ? UmS_Hot : UmS_Normal, fs, rest);
        }
    }
    /* pending points */
    if (wps_pending() > 0)
    {
        char conf[256];
        snprintf(conf, sizeof(conf), (wps_pending() == 1) ? world_text("Confirm %d point") : world_text("Confirm %d points"), wps_pending());
        const float cw = ui_text_width(UiF_Head, 19 * u, 0, conf) + 44 * u, xw = ui_text_width(UiF_Head, 19 * u, 0, world_text("Cancel")) + 36 * u;
        const float y1 = (float)c->h - pad, y0 = y1 - 50 * u, x0 = ((float)c->w - (cw + 12 * u + xw)) / 2;
        if (!(wps.compact && (wps.selected >= 0)))
        {
            wps_set_btn(WpsB_Confirm, x0, y0, x0 + cw, y1);
            um_button(c, &st, x0, y0, x0 + cw, y1, UmB_Primary, !hh_local_allows(HH_Overseer) ? UmS_Off : wps_in(wps_btn[WpsB_Confirm], mx, my) ? UmS_Hot : UmS_Normal, 19 * u, conf);
            wps_set_btn(WpsB_Cancel, x0 + cw + 12 * u, y0, x0 + cw + 12 * u + xw, y1);
            um_button(c, &st, x0 + cw + 12 * u, y0, x0 + cw + 12 * u + xw, y1, UmB_Normal, wps_in(wps_btn[WpsB_Cancel], mx, my) ? UmS_Hot : UmS_Normal, 19 * u, world_text("Cancel"));
        }
    }
}

/** What is drawn over the cached web: the runes, the Heart (when it has no picture of its own), the hovered node's ring,
 *  the chrome and the card. */
static void wps_paint_over(struct UiCanvas *c, TbBool heart, TbBool runes, int mx, int my)
{
    if (runes)
        wps_paint_runes(c);
    if (heart)
        wps_paint_heart(c);
    /* the hovered node's ring */
    if ((wps.hover > 0) && (wps.hover < WPG_NODES))
    {
        const struct WpgNode *n = &wpg_nodes[wps.hover];
        wps_ring(c, SX(n->x), SY(n->y), (wps_rad[n->kind] + 6) * wps.s, max(1.5f, 2.5f * wps.s), UM_GOLD_HI);
    }
    wps_paint_chrome(c, mx, my);
    /* the card: by the hovered node, or docked at the foot (compact); none for the Heart until it is unlocked */
    const int node = wps.compact ? wps.selected : wps.hover;
    memset(wps_btn[WpsB_Learn], 0, sizeof(wps_btn[WpsB_Learn]));
    memset(wps_card_r, 0, sizeof(wps_card_r));
    if ((node >= 0) && !((node == WPG_HEART_NODE) && (world_pentagram_points(my_player_number, WPG_HEART_NODE) == 0)))
    {
        if (wps.compact)
        {
            const float pad = 18 * wps.u, w = (float)c->w - 2 * pad;
            const float h = wps_paint_card(c, node, pad, 0, w, true, true);
            const float y = (float)c->h - pad - h;
            wps_paint_card(c, node, pad, y, w, true, false);
            wps_card_r[0] = pad; wps_card_r[1] = y; wps_card_r[2] = pad + w; wps_card_r[3] = y + h;
            wps_set_btn(WpsB_Learn, pad + 16 * wps.u, y + h - 16 * wps.u - 50 * wps.u, pad + w - 16 * wps.u, y + h - 16 * wps.u);
        } else
        {
            const struct WpgNode *n = &wpg_nodes[node];
            const float w = 400 * wps.u, r = (wps_rad[n->kind] + 14) * wps.s;
            const float h = wps_paint_card(c, node, 0, 0, w, false, true);
            float x = SX(n->x) + r + 12;
            if (x + w > c->w - 10)
                x = SX(n->x) - r - 12 - w;
            float y = SY(n->y) - 60 * wps.u;
            y = max(wps_top() + 6, min(y, (float)c->h - h - 10));
            wps_paint_card(c, node, x, y, w, false, false);
            wps_card_r[0] = x; wps_card_r[1] = y; wps_card_r[2] = x + w; wps_card_r[3] = y + h;
        }
    }
}

/* Speed (the user, 2026-11-27: "zooming in and panning is very slow"): the floor and the web are painted once into a
   cache at a scale (the whole pentagram when it fits WPS_CACHE_MAX_PX, else the view and a quarter more round it);
   panning copies from it, a zoom shows it stretched until the wheel has rested WPS_ZOOM_REST ms, then paints it again
   sharp. The screen's picture is then only the cache, the runes, the chrome and the card, repainted when one of them
   changes; the beating Heart has a small picture of its own over it (the Spare slot: the Reaper's icon is not shown
   while this screen is open) unless the chrome or a card lies over it. */
#define WPS_CACHE_MAX_PX (2900 * 2900)
#define WPS_WORLD_HALF 1500.0f
#define WPS_ZOOM_REST 180UL

static struct UiCanvas wps_cache;
static float wps_cache_s, wps_cache_ox, wps_cache_oy; /* cache pixel = world * s + (ox, oy) */
static float wps_cache_r[4];                           /* the world rectangle it holds */
static char wps_cache_key[200];
static unsigned long wps_cache_gen;
static struct UmHost wps_heart_host;

static uint32_t wps_pend_hash(void)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < WPG_NODES; i++)
        h = (h ^ wps.pend[i]) * 16777619u;
    return h;
}

/** The cache's world rectangle at scale s (false: none fits). */
static void wps_cache_rect_for(float s, float *r)
{
    const float half = WPS_WORLD_HALF;
    if ((2.0f * half * s) * (2.0f * half * s) <= (float)WPS_CACHE_MAX_PX)
    {
        r[0] = -half; r[1] = -half; r[2] = half; r[3] = half;
        return;
    }
    const float vx0 = (0 - wps.ox) / s, vy0 = (0 - wps.oy) / s, vx1 = ((float)wps.sw - wps.ox) / s, vy1 = ((float)wps.sh - wps.oy) / s;
    const float mxw = (vx1 - vx0) * 0.15f, myw = (vy1 - vy0) * 0.15f;
    r[0] = max(-half, vx0 - mxw); r[1] = max(-half, vy0 - myw);
    r[2] = min(half, vx1 + mxw); r[3] = min(half, vy1 + myw);
    if (r[2] <= r[0]) r[2] = r[0] + 1;
    if (r[3] <= r[1]) r[3] = r[1] + 1;
}

/** Does the cache hold what the screen shows now (at its own scale)? */
static TbBool wps_cache_covers(void)
{
    const float half = WPS_WORLD_HALF;
    const float vx0 = max(-half, (0 - wps.ox) / wps.s), vy0 = max(-half, (wps_top() - wps.oy) / wps.s);
    const float vx1 = min(half, ((float)wps.sw - wps.ox) / wps.s), vy1 = min(half, ((float)wps.sh - wps.oy) / wps.s);
    if ((vx1 <= vx0) || (vy1 <= vy0))
        return true; /* (nothing of the pentagram on the screen) */
    return (vx0 >= wps_cache_r[0]) && (vy0 >= wps_cache_r[1]) && (vx1 <= wps_cache_r[2]) && (vy1 <= wps_cache_r[3]);
}

static void wps_cache_paint(void)
{
    float r[4];
    wps_cache_rect_for(wps.s, r);
    const int cw = max(1, (int)ceilf((r[2] - r[0]) * wps.s)), ch = max(1, (int)ceilf((r[3] - r[1]) * wps.s));
    if (!ui_canvas_size_raw(&wps_cache, cw, ch))
        return;
    const float ks = wps.s, kox = wps.ox, koy = wps.oy;
    const int ksw = wps.sw, ksh = wps.sh;
    wps.ox = -r[0] * wps.s;
    wps.oy = -r[1] * wps.s;
    wps_cache_s = wps.s; wps_cache_ox = wps.ox; wps_cache_oy = wps.oy;
    memcpy(wps_cache_r, r, sizeof(wps_cache_r));
    const unsigned long tb = LbTimerClock();
    wps_paint_background(&wps_cache);
    const unsigned long tw = LbTimerClock();
    wps_paint_web(&wps_cache);
    static int logs = 0;
    if (logs < 12)
    {
        logs++;
        SYNCLOG("Pentagram screen: web cached at scale %.3f, %dx%d, %lu ms (floor %lu)", (double)ks, cw, ch,
            (unsigned long)(LbTimerClock() - tb), (unsigned long)(tw - tb));
    }
    wps.s = ks; wps.ox = kox; wps.oy = koy; wps.sw = ksw; wps.sh = ksh;
    wps_cache_gen++;
}

/** The cache onto the screen's canvas (stretched when the zoom is not its own). */
/** A cached picture (pixel = world * s + (ox, oy)) stretched onto the screen's canvas, the nearest pixel. */
static void wps_stretch(struct UiCanvas *c, const struct UiCanvas *from, float fs, float fox, float foy)
{
    if ((from->px == NULL) || (fs <= 0.0f))
        return;
    uint32_t *dst = (uint32_t *)c->px;
    const uint32_t *src = (const uint32_t *)from->px;
    const int cw = from->w, ch = from->h;
    const float k = fs / wps.s;
    const int64_t kfix = (int64_t)(k * 65536.0f);
    for (int y = 0; y < c->h; y++)
    {
        const int sy = (int)floorf(((float)y + 0.5f - wps.oy) * k + foy);
        if ((sy < 0) || (sy >= ch))
            continue;
        const uint32_t *row = src + (size_t)sy * cw;
        /* only the columns that fall inside the picture */
        const float xa = (0.0f - foy * 0.0f - fox) / k + wps.ox, xb = ((float)cw - fox) / k + wps.ox;
        const int x0 = max(0, (int)floorf(xa)), x1 = min(c->w, (int)ceilf(xb));
        int64_t sxf = (int64_t)((((((float)x0 + 0.5f) - wps.ox) * k) + fox) * 65536.0f);
        uint32_t *out = dst + (size_t)y * c->w;
        for (int x = x0; x < x1; x++, sxf += kfix)
        {
            const int sx = (int)(sxf >> 16);
            if ((sx >= 0) && (sx < cw))
                out[x] = row[sx];
        }
    }
}

/* The whole pentagram, smaller (2026-11-27: "it cuts out while zooming out"): while a zoom eases, the sharp cache may
   hold only the view it was painted for; this picture of all of it goes under it, so nothing is cut off. */
#define WPS_OVERVIEW_PX 1600
static struct UiCanvas wps_ov;
static float wps_ov_s, wps_ov_ox, wps_ov_oy;
static char wps_ov_key[200];

static void wps_overview_paint(const char *key)
{
    if ((wps_ov.px != NULL) && (strcmp(key, wps_ov_key) == 0))
        return;
    const float s = (float)WPS_OVERVIEW_PX / (2.0f * WPS_WORLD_HALF);
    if (!ui_canvas_size_raw(&wps_ov, WPS_OVERVIEW_PX, WPS_OVERVIEW_PX))
        return;
    const float ks = wps.s, kox = wps.ox, koy = wps.oy;
    wps.s = s;
    wps.ox = WPS_WORLD_HALF * s;
    wps.oy = WPS_WORLD_HALF * s;
    wps_ov_s = wps.s; wps_ov_ox = wps.ox; wps_ov_oy = wps.oy;
    wps_paint_background(&wps_ov);
    wps_paint_web(&wps_ov);
    wps.s = ks; wps.ox = kox; wps.oy = koy;
    snprintf(wps_ov_key, sizeof(wps_ov_key), "%s", key);
}

/** The cache onto the screen's canvas (stretched, over the whole pentagram's smaller picture, when the zoom is not
 *  its own). */
static void wps_cache_blit(struct UiCanvas *c)
{
    wps_fill_bg(c);
    if (wps_cache.px == NULL)
        return;
    uint32_t *dst = (uint32_t *)c->px;
    const uint32_t *src = (const uint32_t *)wps_cache.px;
    const int cw = wps_cache.w, ch = wps_cache.h;
    if (fabsf(wps.s - wps_cache_s) < 1e-6f * wps.s)
    {
        const int dx = (int)floorf(wps.ox - wps_cache_ox + 0.5f), dy = (int)floorf(wps.oy - wps_cache_oy + 0.5f);
        const int x0 = max(0, dx), x1 = min(c->w, dx + cw);
        if (x1 <= x0)
            return;
        for (int y = max(0, dy); y < min(c->h, dy + ch); y++)
            memcpy(dst + (size_t)y * c->w + x0, src + (size_t)(y - dy) * cw + (x0 - dx), (size_t)(x1 - x0) * 4);
        return;
    }
    wps_stretch(c, &wps_ov, wps_ov_s, wps_ov_ox, wps_ov_oy);
    wps_stretch(c, &wps_cache, wps_cache_s, wps_cache_ox, wps_cache_oy);
}

static TbBool wps_rect_meets(const float *a, const float *b)
{
    return (a[2] > a[0]) && (b[2] > b[0]) && (a[0] < b[2]) && (b[0] < a[2]) && (a[1] < b[3]) && (b[1] < a[3]);
}

/** The pointer's chrome target (0: none), as the chrome's buttons were last painted. */
static int wps_hot(int mx, int my)
{
    for (int b = 0; b < WpsB_Count; b++)
        if (wps_in(wps_btn[b], mx, my))
            return 1 + b;
    for (int f = 0; f < WPG_FOCI; f++)
        if (wps_in(wps_foci_rows[f], mx, my))
            return 100 + f;
    return 0;
}

/** Test hook (KFX_WORLD_PENTAGRAMTEST mode "motion"): pans the view 9 pixels a turn, and every 10th turn zooms in
 *  (its first 60 turns) or out; the frames' costs are logged. */
static int wps_motion_log;
void world_pentagram_screen_test_motion(long step)
{
    if (!wps.open)
        return;
    if (step == 0)
        wps_motion_log = 160;
    wps.ox -= 9.0f;
    if ((step % 10) == 5)
        wps_zoom_at((step < 60) ? 1.15f : 1.0f / 1.15f, wps.sw / 2.0f, wps.sh / 2.0f);
}

/** Each frame (not each game turn): a drag follows the pointer, a zoom eases on. */
static unsigned long wps_last_ms;
static void wps_animate(int mx, int my, unsigned long now)
{
    if (wps.dragging && wps.dragged && ((float)wps.grab_my > wps_top()))
    {
        wps.ox = wps.grab_ox + (float)(mx - wps.grab_mx);
        wps.oy = wps.grab_oy + (float)(my - wps.grab_my);
    }
    if ((wps.zt > 0.0f) && (fabsf(wps.zt - wps.s) > 1e-6f * wps.zt))
    {
        const float dt = (float)min(100UL, now - wps_last_ms);
        float ns = wps.s + (wps.zt - wps.s) * (1.0f - expf(-dt / 40.0f));
        if (fabsf(ns - wps.zt) < 0.004f * wps.zt)
            ns = wps.zt;
        wps.ox = wps.zax - (wps.zax - wps.ox) * ns / wps.s;
        wps.oy = wps.zay - (wps.zay - wps.oy) * ns / wps.s;
        wps.s = ns;
        wps_zoom_ms = now;
        if (ns == wps.zt)
            wps.zt = 0.0f;
    }
    wps_last_ms = now;
}

/* OpenGL and Vulkan (2026-11-27, "the camera panning is still rough"): the web is a picture of its own that the GPU
   moves (panning changes where it is drawn, not the picture: nothing is painted or uploaded), on the game UI's box of
   the ground's colour, with the chrome a picture of its own over it (repainted only when what it shows changes) and
   the Heart's over that. The software renderer keeps the one picture (wps_host). */
static struct UmHost wps_web_host, wps_ov_host, wps_chrome_host;

/******************************************************************************/
/* The classic look (WINDOW_STYLE=CLASSIC; the user, 2026-12-16: "Redesign the "Upgrades" [...] page to a simpler design
   while retaining the original game's ui design. The "Upgrades" page, instead of a 'Pentagram', just do a simple page
   with the Skills placed in order from top to down with guidelines that indicate the following skill [...] With the
   last Secret Skill placed at the very bottom in the middle. Make sure the highlight of an active skill is the same as
   the original classic hight and the guidelines should also highlight to indicate the path to the next skill is
   open."): the same web, its pending points, Confirm, Cancel, Reset Tree and Day of Rest, drawn into the game's palette
   screen as a tree in the creature window's frame. The ten Foci stand as columns in two bands (Dominion to Conquest,
   then Avarice back to Warband: the ring unrolled, so neighbours stay side by side), each from its spoke at the top
   down to its keystones; the ring's and the bridges' skills stand between the two columns they join, and the links
   from one band to the other run down the sides. Each skill is a cell of the side panel (a room's frame; learnt: the
   frame lit, as a chosen room's; pending: the lit frame blinking; out of reach: its icon darkened); a guideline is lit
   where it joins a learnt skill to a learnt or open one. The Heart's secret skill is last, at the foot in the middle,
   a question mark until every other skill is learnt. The skills' icons are made into the game's palette once, at the
   cells' size. */

#define WPC_ROWS 11
#define WPC_LEFT 2.2f      /* the slots left of the first column (the lanes to the other band) */
#define WPC_SLOTS 29.4f    /* the tree's width in slots */
#define WPC_HEART_X 12.5f  /* the Heart's slot: the middle of the columns */
#define WPC_TIP_MS 250UL

static TbBool wpc_on(void)
{
    return (window_style == WinStyle_Classic);
}

/* where each skill stands: its slot (x), its row in its band, its band (0, 1; -1 the Heart; -2 none), its cell's height
   as a share of a slot */
static struct {
    TbBool built;
    float sx[WPG_NODES], row[WPG_NODES], size[WPG_NODES];
    int8_t band[WPG_NODES];
    char role[WPG_NODES][6];
} wpcl;

enum WpcBtn { WpcB_Profile = 0, WpcB_Reset, WpcB_Rest, WpcB_Confirm, WpcB_Cancel, WpcB_Close, WpcB_Count };

static struct {
    float u;
    int fupp;                          /* the frame's units per pixel */
    int wx, wy, ww, wh;                /* the window */
    int vx0, vy0, vx1, vy1;            /* the tree's view */
    int bar[4];                        /* its scroll bar */
    float p, py, ox, head, band_h, gap, heart_top, content_h;
    float scroll, max_scroll;
    TbBool was_down, bar_drag, view_drag, dragged;
    int press_mx, press_my;
    float press_scroll;
    int hover, tip_key;
    unsigned long tip_since;
    int btn[WpcB_Count][4];
    uint8_t has[WPG_NODES], open[WPG_NODES];
} wpc = {.hover = -1, .tip_key = -1};

static float wpc_slot0(int f)
{
    const int j = (f < 5) ? f : (9 - f);
    return 1.0f + 5.0f * (float)j;
}

/** The slot between Focus g and the next (g 4 and 9: the ends of the bands). */
static float wpc_gutter(int g)
{
    if (g <= 4)
        return 5.0f + 5.0f * (float)g;
    return (g == 9) ? 0.0f : (45.0f - 5.0f * (float)g);
}

static void wpc_build(void)
{
    if (wpcl.built)
        return;
    wpcl.built = true;
    static const struct { const char *role; int k; float row; } parts[] = {
        {"s1", -1, 0}, {"s2", -1, 2}, {"s3", -1, 3}, {"entry", -1, 4}, {"core", -1, 5},
        {"a", 0, 6}, {"c", 1, 6}, {"d", 2, 6}, {"b", 3, 6},
        {"M1", 0, 7}, {"M3", 1, 7}, {"M4", 2, 7}, {"M2", 3, 7},
        {"e", -1, 8}, {"f", 1, 8}, {"g", 2, 8}, {"M5", -1, 9}, {"KA", 1, 9}, {"KB", 2, 9}};
    TbBool five[WPG_FOCI];
    memset(five, 0, sizeof(five));
    for (int i = 0; i < WPG_NODES; i++)
    {
        const char *id = wpg_node_ids[i];
        if (isdigit((unsigned char)id[0]) && (id[1] == '.') && (strcmp(id + 2, "M5") == 0) && (id[0] - '0' < WPG_FOCI))
            five[id[0] - '0'] = true;
    }
    int unplaced = 0;
    for (int i = 0; i < WPG_NODES; i++)
    {
        const char *id = wpg_node_ids[i];
        const struct WpgNode *n = &wpg_nodes[i];
        wpcl.band[i] = -2;
        wpcl.size[i] = (n->kind == WpgK_Minor) ? 0.64f : 0.92f;
        wpcl.role[i][0] = 0;
        if (i == WPG_HEART_NODE)
        {
            wpcl.band[i] = -1;
            wpcl.size[i] = 1.40f;
            wpcl.sx[i] = WPC_HEART_X;
            continue;
        }
        if (isdigit((unsigned char)id[0]) && (id[1] == '.'))
        {
            const int f = id[0] - '0';
            for (size_t k = 0; (k < sizeof(parts) / sizeof(parts[0])) && (f < WPG_FOCI); k++)
                if (strcmp(id + 2, parts[k].role) == 0)
                {
                    const float s0 = wpc_slot0(f);
                    const int kk = (parts[k].k < 0) ? -1 : ((f >= 5) ? 3 - parts[k].k : parts[k].k);
                    wpcl.sx[i] = (kk < 0) ? (s0 + 1.5f) : (s0 + (float)kk);
                    wpcl.row[i] = parts[k].row;
                    if (((strcmp(parts[k].role, "KA") == 0) || (strcmp(parts[k].role, "KB") == 0)) && five[f])
                        wpcl.row[i] = 10.0f;
                    wpcl.band[i] = (f >= 5) ? 1 : 0;
                    snprintf(wpcl.role[i], sizeof(wpcl.role[i]), "%s", parts[k].role);
                }
        } else if (((id[0] == 'h') || (id[0] == 'b') || (id[0] == 'x')) && isdigit((unsigned char)id[1]))
        {
            const int g = id[1] - '0';
            const float gx = wpc_gutter(g);
            wpcl.band[i] = (g <= 4) ? 0 : 1;
            wpcl.sx[i] = gx;
            if (id[0] == 'h')
                wpcl.row[i] = 1.0f;
            else if (id[0] == 'b')
                wpcl.row[i] = 8.0f;
            else if (id[2] == 'A')
            {
                wpcl.sx[i] = gx - 0.6f;
                wpcl.row[i] = 10.0f;
            } else if (id[2] == 'B')
            {
                wpcl.sx[i] = gx + 0.6f;
                wpcl.row[i] = 10.0f;
            } else
                wpcl.row[i] = 9.0f;
            snprintf(wpcl.role[i], sizeof(wpcl.role[i]), "%c%s", id[0], id + 2);
        }
        if (wpcl.band[i] == -2)
            unplaced++;
    }
    if (unplaced > 0)
        SYNCLOG("World: the classic Upgrades page left %d skills out", unplaced);
}

/** The window, the tree's measures and the buttons, for the screen as it is now. */
static void wpc_layout(void)
{
    wpc_build();
    const float SW = (float)MyScreenWidth, SH = (float)MyScreenHeight;
    const float scale = (ui_scale_percent > 0) ? (float)ui_scale_percent / 100.0f : 1.0f;
    float u = fmaxf(0.45f, fminf(SW / 1920.0f, SH / 1080.0f) * scale);
    u = fminf(u, fmaxf(0.45f, SH / 620.0f)); /* (room for the title, a few rows and the buttons) */
    u = fminf(u, fmaxf(0.45f, SW / 640.0f));
    wpc.u = u;
    wpc.fupp = max(8, (int)(u * 22.0f + 0.5f));
    /* (the frame's ornaments stand out of the window: room for them) */
    const int side = (int)(48.0f * u) + 6, top = (int)(20.0f * u) + 6, bottom = (int)(44.0f * u) + 6;
    int ww = (int)SW - 2 * side, wh = (int)SH - top - bottom;
    const float pad = 22.0f * u, title_h = 104.0f * u, foot_h = fmaxf(66.0f * u, (float)max(26, (int)(36.0f * u)) + 18.0f), bar_w = 28.0f * u, bar_gap = 8.0f * u;
    float p = fminf(((float)ww - 2.0f * pad - bar_w - bar_gap) / WPC_SLOTS, 64.0f * u);
    p = fmaxf(p, 10.0f);
    wpc.p = p;
    wpc.py = floorf(p * 1.08f);
    wpc.head = fmaxf(wpc.py * 0.95f, (float)(9 + 3 + world_window_plain_cap() + 6)); /* (room for the Foci's names) */
    if (world_window_plain_line_height(9) > 16)
        wpc.head = fmaxf(wpc.head, 44.0f);
    wpc.gap = wpc.py * 0.45f;
    wpc.band_h = wpc.head + (float)WPC_ROWS * wpc.py;
    wpc.heart_top = wpc.py * 0.25f + 2.0f * wpc.band_h + wpc.gap + wpc.py * 0.6f;
    wpc.content_h = wpc.heart_top + 1.40f * p + wpc.py * 0.5f;
    /* no wider or taller than the tree needs */
    ww = min(ww, (int)(WPC_SLOTS * p + 2.0f * pad + bar_w + bar_gap) + 2);
    wh = min(wh, (int)(title_h + wpc.content_h + foot_h) + 2);
    wpc.ww = ww;
    wpc.wh = wh;
    wpc.wx = ((int)SW - ww) / 2;
    wpc.wy = top + (((int)SH - top - bottom) - wh) / 2;
    wpc.vx0 = wpc.wx + (int)pad;
    wpc.vx1 = wpc.wx + ww - (int)(pad + bar_w + bar_gap);
    wpc.vy0 = wpc.wy + (int)title_h;
    wpc.vy1 = wpc.wy + wh - (int)foot_h;
    wpc.ox = floorf(((float)(wpc.vx1 - wpc.vx0) - WPC_SLOTS * p) * 0.5f);
    wpc.max_scroll = fmaxf(0.0f, wpc.content_h - (float)(wpc.vy1 - wpc.vy0));
    wpc.scroll = fmaxf(0.0f, fminf(wpc.scroll, wpc.max_scroll));
    wpc.bar[0] = wpc.vx1 + (int)bar_gap;
    wpc.bar[1] = wpc.vy0;
    wpc.bar[2] = wpc.bar[0] + (int)bar_w;
    wpc.bar[3] = wpc.vy1;
    /* the buttons: Return to Profile, Reset Tree and Day of Rest on the left; Confirm and Cancel in the middle (while
       points wait); Close on the right */
    memset(wpc.btn, 0, sizeof(wpc.btn));
    const int bh = max(26, (int)(36.0f * u)), by = wpc.wy + wh - (int)(foot_h * 0.5f) - bh / 2 - (int)(4.0f * u);
    const int cap = max(4, (int)(bh * 0.42f));
    const int bgap = (int)(12.0f * u);
    char text[256];
    int x = wpc.vx0 + (int)(10.0f * u);
#define WPC_PLACE(b, t, xx) do { const int w_ = world_window_display_width((t), cap) + (int)(bh * 1.3f); \
        wpc.btn[b][0] = (xx); wpc.btn[b][1] = by; wpc.btn[b][2] = (xx) + w_; wpc.btn[b][3] = by + bh; } while (0)
    WPC_PLACE(WpcB_Profile, world_text("Return to Profile"), x);
    x = wpc.btn[WpcB_Profile][2] + bgap;
    const long cost = world_pentagram_reset_cost(my_player_number);
    if ((wps.reset_armed != 0) && (game.play_gameturn - wps.reset_armed < 100))
        snprintf(text, sizeof(text), world_text("Click again: %ld gold"), cost);
    else
        snprintf(text, sizeof(text), "%s", world_text("Reset Tree"));
    WPC_PLACE(WpcB_Reset, text, x);
    x = wpc.btn[WpcB_Reset][2] + bgap;
    if (world_pentagram_rest_wait(my_player_number) >= 0)
    {
        WPC_PLACE(WpcB_Rest, world_text("Day of Rest"), x);
        x = wpc.btn[WpcB_Rest][2] + bgap;
    }
    {
        const int cw = world_window_display_width(world_text("Close"), cap) + (int)(bh * 1.3f);
        const int cx = wpc.wx + ww - (int)pad - (int)(10.0f * u) - cw;
        WPC_PLACE(WpcB_Close, world_text("Close"), cx);
    }
    if (wps_pending() > 0)
    {
        snprintf(text, sizeof(text), (wps_pending() == 1) ? world_text("Confirm %d Point") : world_text("Confirm %d Points"), wps_pending());
        const int w1 = world_window_display_width(text, cap) + (int)(bh * 1.3f);
        const int w2 = world_window_display_width(world_text("Cancel"), cap) + (int)(bh * 1.3f);
        int mx0 = (wpc.wx + ww / 2) - (w1 + bgap + w2) / 2;
        mx0 = max(mx0, x);
        if (mx0 + w1 + bgap + w2 > wpc.btn[WpcB_Close][0] - bgap)
            mx0 = wpc.btn[WpcB_Close][0] - bgap - (w1 + bgap + w2);
        WPC_PLACE(WpcB_Confirm, text, mx0);
        WPC_PLACE(WpcB_Cancel, world_text("Cancel"), mx0 + w1 + bgap);
    }
#undef WPC_PLACE
}

static TbBool wpc_in(const int *r, int mx, int my)
{
    return (r[2] > r[0]) && (mx >= r[0]) && (mx < r[2]) && (my >= r[1]) && (my < r[3]);
}

static float wpc_band_top(int b)
{
    return wpc.py * 0.25f + (float)b * (wpc.band_h + wpc.gap);
}

/** A skill's middle in the view (pixels from the view's top left, the scroll taken off). */
static void wpc_node_xy(int i, float *x, float *y)
{
    *x = wpc.ox + (wpcl.sx[i] + WPC_LEFT) * wpc.p;
    if (wpcl.band[i] == -1)
        *y = wpc.heart_top + 0.70f * wpc.p - wpc.scroll;
    else
        *y = wpc_band_top(wpcl.band[i]) + wpc.head + (wpcl.row[i] + 0.5f) * wpc.py - wpc.scroll;
}

/** A skill's cell (the room frame's sprite at units per pixel upp), in the view: its top left and size. */
static void wpc_cell(int i, int *x, int *y, int *w, int *h, int *upp)
{
    const struct TbSprite *spr = get_panel_sprite(GPS_rpanel_frame_portrt_empty);
    float cx, cy;
    wpc_node_xy(i, &cx, &cy);
    const float want = wpcl.size[i] * wpc.p;
    if ((spr == NULL) || (spr->SHeight == 0))
    {
        *upp = 16;
        *w = *h = (int)want;
    } else
    {
        *upp = max(1, (int)(want * 16.0f / (float)spr->SHeight + 0.5f));
        *w = spr->SWidth * *upp / 16;
        *h = spr->SHeight * *upp / 16;
    }
    *x = (int)floorf(cx - (float)*w * 0.5f);
    *y = (int)floorf(cy - (float)*h * 0.5f);
}

static int wpc_node_at(int mx, int my)
{
    if ((mx < wpc.vx0) || (mx >= wpc.vx1) || (my < wpc.vy0) || (my >= wpc.vy1))
        return -1;
    const int vx = mx - wpc.vx0, vy = my - wpc.vy0;
    for (int i = 0; i < WPG_NODES; i++)
    {
        if (wpcl.band[i] == -2)
            continue;
        int x, y, w, h, upp;
        wpc_cell(i, &x, &y, &w, &h, &upp);
        if ((vx >= x) && (vx < x + w) && (vy >= y) && (vy < y + h))
            return i;
    }
    return -1;
}

/** Open: the skill could take a point now, Ability Points apart (joined to the web, its gate open, not full). */
static TbBool wpc_open_now(int node)
{
    const struct WpgNode *n = &wpg_nodes[node];
    if (node == WPG_HEART_NODE)
        return (wps_pts(node) == 0) && wps_all_learnt();
    if (n->kind == WpgK_Key)
        return (wps_group_pick(n->group) < 0) && wps_gate_open(n) && wps_joined(node);
    const int p = wps_pts(node);
    return (p < n->max) && ((p > 0) || wps_joined(node));
}

/** The skills' icons in the game's palette, made at one size (made again at another). */
static struct TbSprite wpc_spr[WPG_ICONS];
static unsigned char *wpc_spr_data[WPG_ICONS];
static int wpc_spr_size;

static TbPixel wpc_rgb(int r, int g, int b)
{
    static unsigned char made[32768 / 8];
    static TbPixel table[32768];
    static const unsigned char *pal_of = NULL;
    if (engine_palette == NULL)
        return 0;
    if (pal_of != engine_palette)
    {
        memset(made, 0, sizeof(made));
        pal_of = engine_palette;
    }
    const int k = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
    if ((made[k >> 3] & (1 << (k & 7))) == 0)
    {
        table[k] = LbPaletteFindColour(engine_palette, (unsigned char)((((r >> 3) << 3) | 4) >> 2),
            (unsigned char)((((g >> 3) << 3) | 4) >> 2), (unsigned char)((((b >> 3) << 3) | 4) >> 2));
        made[k >> 3] |= (unsigned char)(1 << (k & 7));
    }
    return table[k];
}

static const struct TbSprite *wpc_icon(int icon, int size)
{
    if ((icon < 0) || (icon >= WPG_ICONS) || (size < 4) || (size > 255) || (engine_palette == NULL))
        return NULL;
    if (size != wpc_spr_size)
    {
        RendererForgetSprites(wpc_spr, WPG_ICONS);
        for (int k = 0; k < WPG_ICONS; k++)
        {
            free(wpc_spr_data[k]);
            wpc_spr_data[k] = NULL;
        }
        memset(wpc_spr, 0, sizeof(wpc_spr));
        wpc_spr_size = size;
    }
    if (wpc_spr_data[icon] != NULL)
        return &wpc_spr[icon];
    int w = 0, h = 0;
    const unsigned char *src = world_pentagram_icon(icon, &w, &h);
    if ((src == NULL) || (w <= 0) || (h <= 0))
        return NULL;
    unsigned char *buf = (unsigned char *)malloc((size_t)size * (size_t)(2 * size + 2) + 4);
    if (buf == NULL)
        return NULL;
    /* each pixel: the picture's pixels under it, averaged (by their cover), solid where at least half is covered;
       written as the game's sprites are (a row's runs: n solid pixels and their colours, -n clear ones, 0 its end) */
    unsigned char *o = buf;
    unsigned char row_px[256];
    TbBool row_solid[256];
    for (int y = 0; y < size; y++)
    {
        const int y0 = y * h / size, y1 = max(y0 + 1, (y + 1) * h / size);
        for (int x = 0; x < size; x++)
        {
            const int x0 = x * w / size, x1 = max(x0 + 1, (x + 1) * w / size);
            long sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++)
                {
                    const unsigned char *s = src + ((size_t)yy * (size_t)w + (size_t)xx) * 4;
                    sr += (long)s[0] * s[3];
                    sg += (long)s[1] * s[3];
                    sb += (long)s[2] * s[3];
                    sa += s[3];
                    cnt++;
                }
            row_solid[x] = (cnt > 0) && (sa * 2 >= cnt * 255);
            row_px[x] = row_solid[x] ? wpc_rgb((int)(sr / sa), (int)(sg / sa), (int)(sb / sa)) : 0;
        }
        int x = 0;
        while (x < size)
        {
            int run = 0;
            const TbBool solid = row_solid[x];
            while ((x + run < size) && (row_solid[x + run] == solid) && (run < 127))
                run++;
            if (solid)
            {
                *o++ = (unsigned char)run;
                memcpy(o, row_px + x, (size_t)run);
                o += run;
            } else
                *o++ = (unsigned char)(-run);
            x += run;
        }
        *o++ = 0;
    }
    wpc_spr_data[icon] = buf;
    wpc_spr[icon].Data = buf;
    wpc_spr[icon].SWidth = (unsigned char)size;
    wpc_spr[icon].SHeight = (unsigned char)size;
    return &wpc_spr[icon];
}

/** A line of the tree: lw thick, from (xa, ya) to (xb, yb), level or upright. */
static void wpc_seg(float xa, float ya, float xb, float yb, int lw, TbPixel col)
{
    if (fabsf(ya - yb) < 0.5f)
    {
        const float x = fminf(xa, xb), w = fabsf(xb - xa);
        LbDrawBox((int)x - lw / 2, (int)ya - lw / 2, (int)w + lw, lw, col);
    } else
    {
        const float y = fminf(ya, yb), h = fabsf(yb - ya);
        LbDrawBox((int)xa - lw / 2, (int)y - lw / 2, lw, (int)h + lw, col);
    }
}

/** The way a link goes, as a line of points (level and upright pieces); 0 when it is not drawn. */
static int wpc_route(int a, int b, float *px, float *py)
{
    if ((a == WPG_HEART_NODE) || (b == WPG_HEART_NODE) || (wpcl.band[a] < 0) || (wpcl.band[b] < 0))
        return 0;
    float ax, ay, bx, by;
    int x, y, w, h, upp;
    wpc_node_xy(a, &ax, &ay);
    wpc_node_xy(b, &bx, &by);
    wpc_cell(a, &x, &y, &w, &h, &upp);
    const float ahw = (float)w * 0.5f, ahh = (float)h * 0.5f;
    wpc_cell(b, &x, &y, &w, &h, &upp);
    const float bhw = (float)w * 0.5f, bhh = (float)h * 0.5f;
    if (wpcl.band[a] == wpcl.band[b])
    {
        if (fabsf(wpcl.row[a] - wpcl.row[b]) < 0.01f)
        {
            const TbBool ab = (ax < bx);
            px[0] = ab ? ax + ahw : ax - ahw; py[0] = ay;
            px[1] = ab ? bx - bhw : bx + bhw; py[1] = by;
            return 2;
        }
        const TbBool a_up = (wpcl.row[a] < wpcl.row[b]);
        const float ux = a_up ? ax : bx, uy = a_up ? ay : by, uhh = a_up ? ahh : bhh;
        const float lx = a_up ? bx : ax, ly = a_up ? by : ay, lhh = a_up ? bhh : ahh;
        if (fabsf(ux - lx) < 0.5f)
        {
            px[0] = ux; py[0] = uy + uhh;
            px[1] = lx; py[1] = ly - lhh;
            return 2;
        }
        const float ym = uy + wpc.py * 0.5f;
        px[0] = ux; py[0] = uy + uhh;
        px[1] = ux; py[1] = ym;
        px[2] = lx; py[2] = ym;
        px[3] = lx; py[3] = ly - lhh;
        return 4;
    }
    /* from one band to the other: down a side (the ring's links nearest the tree, then the Majors', then the bridges') */
    const int top = (wpcl.band[a] == 0) ? a : b, low = (top == a) ? b : a;
    const TbBool right = (wpcl.sx[a] + wpcl.sx[b] > 2.0f * WPC_HEART_X);
    int lane = 2;
    if ((wpcl.role[a][0] == 'h') || (wpcl.role[b][0] == 'h'))
        lane = 0;
    else if ((wpcl.row[a] == 7.0f) && (wpcl.row[b] == 7.0f))
        lane = 1;
    const float lx = wpc.ox + (WPC_LEFT + (right ? (26.4f + 0.3f * (float)lane) : (-1.4f - 0.3f * (float)lane))) * wpc.p;
    int n = 0;
    for (int end = 0; end < 2; end++)
    {
        const int i = (end == 0) ? top : low;
        float nx, ny;
        wpc_node_xy(i, &nx, &ny);
        wpc_cell(i, &x, &y, &w, &h, &upp);
        const float hw = (float)w * 0.5f, hh = (float)h * 0.5f;
        const float band_y = wpc_band_top(wpcl.band[i]) + wpc.head - wpc.scroll;
        float sx = nx, sy = ny, ex = nx, ey = ny; /* where the line leaves the cell, and where it turns to the side */
        if ((strcmp(wpcl.role[i], "s1") == 0) || (strcmp(wpcl.role[i], "s2") == 0))
        {
            /* on the spoke, as the ring's skills join it (between the spoke's first two) */
            ey = band_y + 1.5f * wpc.py;
            sy = (wpcl.role[i][1] == '1') ? ny + hh : ny - hh;
        } else if ((strcmp(wpcl.role[i], "M3") == 0) || (strcmp(wpcl.role[i], "M4") == 0))
        {
            ey = ny + wpc.py * 0.5f;
            sy = ny + hh;
        } else
        {
            sx = right ? nx + hw : nx - hw;
            ex = sx;
        }
        if (end == 0)
        {
            px[n] = sx; py[n] = sy; n++;
            if ((sx != ex) || (sy != ey))
            {
                px[n] = ex; py[n] = ey; n++;
            }
            px[n] = lx; py[n] = ey; n++;
        } else
        {
            px[n] = lx; py[n] = ey; n++;
            px[n] = ex; py[n] = ey; n++;
            if ((sx != ex) || (sy != ey))
            {
                px[n] = sx; py[n] = sy; n++;
            }
        }
    }
    return n;
}

/** A Minor skill's mark (it has no icon): a diamond, dark inside a gold edge; learnt, bright. */
static void wpc_diamond(int cx, int cy, int r, TbBool lit, TbBool dim)
{
    const TbPixel edge = dim ? world_window_ink(WwI_Rule) : world_window_ink(WwI_Gold);
    const TbPixel inner = lit ? wpc_rgb(255, 214, 110) : wpc_rgb(0, 0, 0);
    const int lw = max(1, r / 4);
    for (int dy = -r; dy <= r; dy++)
    {
        const int half = r - abs(dy);
        LbDrawBox(cx - half, cy + dy, 2 * half + 1, 1, edge);
        if (half > lw)
            LbDrawBox(cx - half + lw, cy + dy, 2 * (half - lw) + 1, 1, inner);
    }
}

static void wpc_draw_tree(int mx, int my)
{
    const unsigned long now = LbTimerClock();
    const TbBool blink = ((now / 400UL) & 1UL) != 0;
    const int lw = max(2, (int)(wpc.p * 0.05f + 0.5f));
    const TbPixel dull = world_window_ink(WwI_Rule), lit = wpc_rgb(244, 192, 76);
    const int vw = wpc.vx1 - wpc.vx0, vh = wpc.vy1 - wpc.vy0;
    /* the side panel's stone inside the cells, as its own cells have it (the sunken frame over it; learnt, the raised
       one); drawn first, on the screen's own measures (the stone does not take the view's clip) */
    for (int i = 0; i < WPG_NODES; i++)
    {
        if (wpcl.band[i] == -2)
            continue;
        int x, y, w, h, upp;
        wpc_cell(i, &x, &y, &w, &h, &upp);
        int x0 = wpc.vx0 + x + w * 3 / 38, y0 = wpc.vy0 + y + h * 3 / 46;
        int x1 = wpc.vx0 + x + w - w * 3 / 38, y1 = wpc.vy0 + y + h - h * 3 / 46;
        x0 = max(x0, wpc.vx0); y0 = max(y0, wpc.vy0);
        x1 = min(x1, wpc.vx1); y1 = min(y1, wpc.vy1);
        if ((x1 > x0) && (y1 > y0))
            draw_slab64k_background(x0, y0, x1 - x0, y1 - y0);
    }
    TbGraphicsWindow grwnd;
    LbScreenStoreGraphicsWindow(&grwnd);
    LbScreenSetGraphicsWindow(wpc.vx0, wpc.vy0, vw, vh);
    /* the bands' rules, and the spokes' first lines (each Focus's own start: open from the first point) */
    for (int b = 0; b < 2; b++)
    {
        const float y = wpc_band_top(b) + wpc.head * 0.86f - wpc.scroll;
        if ((y > -wpc.py) && (y < (float)vh + wpc.py))
            LbDrawBox((int)(wpc.ox + (WPC_LEFT + 0.5f) * wpc.p), (int)y, (int)(24.0f * wpc.p), max(1, lw / 2), dull);
    }
    for (int pass = 0; pass < 2; pass++)
    {
        for (int i = 0; i < WPG_NODES; i++)
        {
            if (strcmp(wpcl.role[i], "s1") != 0)
                continue;
            const TbBool on = wpc.has[i] || wpc.open[i];
            if (on != (pass == 1))
                continue;
            float x, y;
            int cx, cy, w, h, upp;
            wpc_node_xy(i, &x, &y);
            wpc_cell(i, &cx, &cy, &w, &h, &upp);
            const float y0 = wpc_band_top(wpcl.band[i]) + wpc.head * 0.86f - wpc.scroll;
            wpc_seg(x, y0, x, (float)cy, lw, on ? lit : dull);
        }
        /* the links: dark ones first, the lit ones over them */
        for (int e = 0; e < WPG_EDGES; e++)
        {
            const int a = wpg_edges[e][0], b = wpg_edges[e][1];
            const TbBool on = (wpc.has[a] && (wpc.has[b] || wpc.open[b])) || (wpc.has[b] && wpc.open[a]);
            if (on != (pass == 1))
                continue;
            float px[8], py[8];
            const int n = wpc_route(a, b, px, py);
            for (int k = 0; k + 1 < n; k++)
                wpc_seg(px[k], py[k], px[k + 1], py[k + 1], lw, on ? lit : dull);
        }
    }
    /* the line down to the Heart: lit once every other skill is learnt */
    {
        float hx, hy;
        int cx, cy, w, h, upp;
        wpc_node_xy(WPG_HEART_NODE, &hx, &hy);
        wpc_cell(WPG_HEART_NODE, &cx, &cy, &w, &h, &upp);
        const float y0 = wpc_band_top(1) + wpc.band_h + wpc.gap * 0.5f - wpc.scroll;
        const TbBool on = wpc.has[WPG_HEART_NODE] || wpc.open[WPG_HEART_NODE];
        LbDrawBox((int)(wpc.ox + (WPC_LEFT + 0.5f) * wpc.p), (int)y0, (int)(24.0f * wpc.p), max(1, lw / 2), dull);
        wpc_seg(hx, y0, hx, (float)cy, lw, on ? lit : dull);
    }
    /* the cells */
    for (int i = 0; i < WPG_NODES; i++)
    {
        if (wpcl.band[i] == -2)
            continue;
        int x, y, w, h, upp;
        wpc_cell(i, &x, &y, &w, &h, &upp);
        if ((y + h < 0) || (y > vh) || (x + w < 0) || (x > vw))
            continue;
        const struct WpgNode *n = &wpg_nodes[i];
        const TbBool heart = (i == WPG_HEART_NODE);
        const int learnt = world_pentagram_points(my_player_number, i);
        const int pend = wps.pend[i];
        const TbBool full_dark = !wpc.has[i] && !wpc.open[i];
        draw_gui_panel_sprite_left(x, y, upp, GPS_rpanel_frame_portrt_empty);
        if ((learnt > 0) || ((pend > 0) && !blink))
            draw_gui_panel_sprite_left(x, y, upp, GPS_rpanel_frame_portrt_light);
        if (heart && (learnt == 0) && !wpc.open[i])
        {
            /* the secret: the game's own question mark, as a room not yet researched */
            draw_gui_panel_sprite_left(x, y, upp, GPS_rpanel_frame_portrt_qmark);
        } else
        {
            const int icon = heart ? world_pentagram_heart_icon() : n->icon;
            const int side = (int)((float)w * 0.74f);
            const struct TbSprite *spr = (icon >= 0) ? wpc_icon(icon, side) : NULL;
            if (spr != NULL)
            {
                const int ix = x + (w - side) / 2, iy = y + (h - side) / 2;
                if (full_dark)
                    LbSpriteDrawResizedRemap(ix, iy, 16, spr, &pixmap.fade_tables[17 * 256]);
                else
                    LbSpriteDrawResized(ix, iy, 16, spr);
            } else
                wpc_diamond(x + w / 2, y + h / 2, max(3, (int)((float)w * 0.24f)), wpc.has[i], full_dark);
        }
        /* a skill of more than one point: its points as pips over the foot of the cell */
        if ((n->max > 1) && (n->kind != WpgK_Key))
        {
            const int d = max(3, h / 9), gap = max(1, d / 2), total = n->max * d + (n->max - 1) * gap;
            const int px0 = x + (w - total) / 2, py0 = y + h - d - max(2, h / 9);
            const int pts = wps_pts(i);
            for (int k = 0; k < n->max; k++)
            {
                const int xx = px0 + k * (d + gap);
                LbDrawBox(xx - 1, py0 - 1, d + 2, d + 2, wpc_rgb(0, 0, 0));
                const TbBool got = (k < pts), wait = (k >= learnt) && got;
                LbDrawBox(xx, py0, d, d, !got ? world_window_ink(WwI_Rule) : (wait && blink) ? world_window_ink(WwI_Rule) :
                    wait ? wpc_rgb(255, 238, 150) : wpc_rgb(244, 192, 76));
            }
        }
        if (i == wpc.hover)
        {
            const TbPixel hot = wpc_rgb(255, 232, 140);
            const int t = max(1, lw / 2);
            LbDrawBox(x - t, y - t, w + 2 * t, t, hot);
            LbDrawBox(x - t, y + h, w + 2 * t, t, hot);
            LbDrawBox(x - t, y, t, h, hot);
            LbDrawBox(x + w, y, t, h, hot);
        }
    }
    LbScreenLoadGraphicsWindow(&grwnd);
    (void)mx;
    (void)my;
    /* the Foci's names over their columns (where the whole name is in the view) */
    const int cap = max(world_window_plain_line_height(9) > 16 ? 16 : 9, (int)(wpc.py * 0.24f)); /* (readable on a small screen: the head's room grows for it) */
    const int pcap = max(world_window_plain_cap(), (int)(wpc.py * 0.17f));
    for (int f = 0; f < WPG_FOCI; f++)
    {
        const int b = (f < 5) ? 0 : 1;
        const float x0 = wpc.ox + (WPC_LEFT + wpc_slot0(f) - 0.95f) * wpc.p; /* (its four columns and half the gaps beside) */
        const float y0 = (float)wpc.vy0 + wpc_band_top(b) - wpc.scroll + wpc.head * 0.08f;
        const float y1 = y0 + (float)cap + 4.0f + (float)pcap;
        if ((y0 < (float)wpc.vy0) || (y1 > (float)wpc.vy1))
            continue;
        const int got = wps_focus_pts(f) + ((wps_group_pick(f) >= 0) ? 1 : 0);
        world_window_display(wpc.vx0 + (int)x0, (int)y0, (int)(4.9f * wpc.p), cap, 1, world_text(wpg_foci_names[f]));
        char pts[32];
        snprintf(pts, sizeof(pts), (got == 1) ? world_text("%d point") : world_text("%d points"), got);
        world_window_plain(wpc.vx0 + (int)x0, (int)y0 + cap + max(2, cap / 3), (int)(4.9f * wpc.p), pcap, 1,
            world_window_ink(got ? WwI_Bright : WwI_Dim), pts);
    }
}

/** The tree's scroll bar (the Load and Save list's: its capped ends, its track, its thumb). */
static void wpc_thumb(int *t0, int *t1, int *ty, int *len);

static void wpc_draw_bar(int mx, int my)
{
    if (wpc.max_scroll <= 0.0f)
        return;
    const struct TbSprite *top = get_button_sprite(GBS_vscroll_cap_top_std), *trk = get_button_sprite(GBS_vscroll_track);
    const struct TbSprite *bot = get_button_sprite(GBS_vscroll_cap_bottom_std), *thb = get_button_sprite(GBS_vscroll_thumb);
    if ((top == NULL) || (trk == NULL) || (bot == NULL) || (thb == NULL) || (top->SWidth == 0) || (trk->SHeight == 0))
        return;
    const int bw = wpc.bar[2] - wpc.bar[0];
    const int upp = max(1, bw * 16 / top->SWidth);
    const int x = wpc.bar[0], w = top->SWidth * upp / 16;
    const int y0 = wpc.bar[1], y1 = wpc.bar[3];
    const int th = top->SHeight * upp / 16, bh = bot->SHeight * upp / 16;
    const int t0 = y0 + th, t1 = y1 - bh;
    const int n = max(1, (int)((float)(t1 - t0) / ((float)trk->SHeight * (float)upp / 16.0f) + 0.5f));
    for (int i = 0; i < n; i++)
    {
        const int ya = t0 + (t1 - t0) * i / n, yb = t0 + (t1 - t0) * (i + 1) / n;
        if (yb > ya)
            LbSpriteDrawScaled(x, ya, trk, trk->SWidth * upp / 16, yb - ya);
    }
    LbSpriteDrawResized(x, y0, upp, top);
    LbSpriteDrawResized(x, t1, upp, bot);
    /* the caps lit under the pointer while they can scroll (the Load and Save windows' own) */
    const struct TbSprite *top_lit = get_button_sprite(GBS_vscroll_cap_top_act), *bot_lit = get_button_sprite(GBS_vscroll_cap_bottom_act);
    if ((top_lit != NULL) && (wpc.scroll > 0.0f) && (mx >= x) && (mx < x + w) && (my >= y0) && (my < t0))
        LbSpriteDrawResized(x, y0, upp, top_lit);
    if ((bot_lit != NULL) && (wpc.scroll < wpc.max_scroll) && (mx >= x) && (mx < x + w) && (my >= t1) && (my < y1))
        LbSpriteDrawResized(x, t1, upp, bot_lit);
    /* the thumb at its own size, as the game draws it */
    int a0, a1, ty, len;
    wpc_thumb(&a0, &a1, &ty, &len);
    const int tx = x + (w - thb->SWidth * upp / 16) / 2;
    const TbBool hot = wpc.bar_drag || ((mx >= x) && (mx < x + w) && (my >= ty) && (my < ty + len));
    if (hot)
        LbSpriteDrawResizedRemap(tx, ty, upp, thb, &pixmap.fade_tables[44 * 256]);
    else
        LbSpriteDrawResized(tx, ty, upp, thb);
}

/** The thumb's length and top (pixels) for the scroll as it is. */
static void wpc_thumb(int *t0, int *t1, int *ty, int *len)
{
    const struct TbSprite *top = get_button_sprite(GBS_vscroll_cap_top_std), *bot = get_button_sprite(GBS_vscroll_cap_bottom_std);
    const struct TbSprite *thb = get_button_sprite(GBS_vscroll_thumb);
    const int bw = wpc.bar[2] - wpc.bar[0];
    const int upp = ((top != NULL) && (top->SWidth > 0)) ? max(1, bw * 16 / top->SWidth) : 16;
    *t0 = wpc.bar[1] + ((top != NULL) ? top->SHeight * upp / 16 : 0);
    *t1 = wpc.bar[3] - ((bot != NULL) ? bot->SHeight * upp / 16 : 0);
    const int nat = (thb != NULL) ? thb->SHeight * upp / 16 : 8;
    *len = nat;
    *ty = *t0 + (int)((float)(*t1 - *t0 - *len) * ((wpc.max_scroll > 0.0f) ? wpc.scroll / wpc.max_scroll : 0.0f));
}

/** A button: the side panel's gold bar, lit under the pointer, its word in the game's capitals. */
static void wpc_button(int b, int mx, int my, TbBool off, const char *label)
{
    const int *r = wpc.btn[b];
    world_window_classic_bar(r[0], r[1], r[2]-r[0], r[3]-r[1], label, wpc_in(r, mx, my), !off);
}

/** The level bar: the side panel's long bar, lit to the share of the level done, the words on it. */
static void wpc_level_bar(int bx, int by, int bw, float frac, const char *text)
{
    const int pn = bw * 100 / 95;
    const struct TbSprite *spr = get_panel_sprite(GPS_rpanel_bar_long_full);
    if ((spr != NULL) && (spr->SWidth > 0))
        draw_gui_panel_sprite_left(bx, by, bw * 16 / spr->SWidth, GPS_rpanel_bar_long_full);
    long lost = 126 - (long)(126.0f * fmaxf(0.0f, fminf(frac, 1.0f)));
    lost = max(0L, min(lost, 126L));
    if (lost > 0)
        LbDrawBox(bx + (int)(((128 - lost) * pn + 70) / 140), by + (4 * pn + 70) / 140, (int)((lost * pn + 70) / 140),
            (14 * pn + 70) / 140, wpc_rgb(0, 0, 0));
    const int cap = max(world_window_plain_cap(), 9 * pn / 140);
    world_window_plain(bx, by + (4 * pn + 70) / 140 + ((14 * pn / 140) - cap) / 2, bw * 128 / 133, cap, 1,
        world_window_ink(WwI_Bright), text);
}

/** The tooltip in the game's message box: a skill's card (as the modern one), or a button's. */
static void wpc_tip(void)
{
    const int key = (wpc.hover >= 0) ? wpc.hover : -1;
    int btn = -1;
    const int mx = GetMouseX(), my = GetMouseY();
    if (key < 0)
    {
        if (wpc_in(wpc.btn[WpcB_Reset], mx, my))
            btn = WpcB_Reset;
        else if (wpc_in(wpc.btn[WpcB_Rest], mx, my))
            btn = WpcB_Rest;
        else if (wpc_in(wpc.btn[WpcB_Confirm], mx, my))
            btn = WpcB_Confirm;
    }
    const int tk = (key >= 0) ? key : (btn >= 0) ? 1000 + btn : -1;
    if (tk != wpc.tip_key)
    {
        wpc.tip_key = tk;
        wpc.tip_since = LbTimerClock();
    }
    if ((tk < 0) || wpc.dragged || wpc.bar_drag || ((unsigned long)LbTimerClock() - wpc.tip_since < WPC_TIP_MS))
        return;
    enum { WPC_TIP_ROWS = 24 };
    static char rows[WPC_TIP_ROWS][WORLD_WINDOW_LINE];
    int ink[WPC_TIP_ROWS], dot[WPC_TIP_ROWS], indr[WPC_TIP_ROWS];
    TbBool head[WPC_TIP_ROWS];
    int nr = 0;
    const float u = wpc.u;
    const int tw = (int)fminf(440.0f * u, (float)MyScreenWidth - 24.0f * u), pad = (int)(16.0f * u);
    const int cap = max(world_window_plain_cap(), (int)(10.0f * u)), hcap = max(cap + 4, (int)(14.0f * u));
    const int iw = tw - 2 * pad, ind = (int)(14.0f * u);
#define WPC_ADD(text_, ink_, dot_, indent_) do { const int got_ = world_window_plain_wrap((text_), cap, iw - ((indent_) ? ind : 0), \
        &rows[nr], WPC_TIP_ROWS - nr); for (int q_ = 0; q_ < got_; q_++) { ink[nr + q_] = (ink_); dot[nr + q_] = (q_ == 0) ? (dot_) : 0; \
        indr[nr + q_] = (indent_) ? 1 : 0; head[nr + q_] = false; } nr += got_; } while (0)
    if (key >= 0)
    {
        const struct WpgNode *n = &wpg_nodes[key];
        const TbBool heart = (key == WPG_HEART_NODE);
        const TbBool secret = heart && (world_pentagram_points(my_player_number, key) == 0);
        snprintf(rows[nr], WORLD_WINDOW_LINE, "%s", secret ? world_text("Secret Skill") : world_text(n->name));
        head[nr] = true;
        ink[nr] = WwI_Gold;
        dot[nr] = 0;
        indr[nr] = 0;
        nr++;
        static const char *const kinds[5] = {"The last point", "Minor skill", "Major skill", "Focus core", "Keystone (choose one of two)"};
        const int pts = (n->kind == WpgK_Key || heart) ? ((wpc.has[key] && !secret) ? 1 : 0) : wps_pts(key);
        char line[256];
        if (secret)
        {
            WPC_ADD(world_text("The last point of all."), WwI_Dim, 0, false);
            WPC_ADD(wpc.open[key] ? world_text("Every other skill is learnt: click to learn it.") : world_text("Learn every other skill to reveal it."),
                WwI_Gold, 0, false);
        } else
        {
            snprintf(line, sizeof(line), "%s  -  %s  -  %d/%d", world_text(n->where), world_text(kinds[n->kind]), pts, n->max);
            WPC_ADD(line, WwI_Dim, 0, false);
            for (int k = 0; k < 3; k++)
            {
                if (n->lines[k][0] == 0)
                    continue;
                const TbBool had = (k < pts), next = (k == pts) && wpc.open[key];
                WPC_ADD(world_text(n->lines[k]), had ? WwI_Bright : next ? WwI_Gold : WwI_Dim, had ? 2 : 1, true);
            }
            const char *why = wps_can_learn(key) ? world_text("Click: learn (pending until Confirm). Right-click: take a pending point back") :
                ((wps.pend[key] > 0) ? world_text("Pending: Confirm to spend it") : world_pentagram_why(my_player_number, key));
            if ((why != NULL) && (why[0] != 0))
                WPC_ADD(why, WwI_Gold, 0, false);
        }
    } else
    {
        char line[256];
        if (btn == WpcB_Reset)
        {
            snprintf(rows[nr], WORLD_WINDOW_LINE, "%s", world_text("Reset Tree"));
            head[nr] = true; ink[nr] = WwI_Gold; dot[nr] = 0; indr[nr] = 0; nr++;
            snprintf(line, sizeof(line), world_text("Every point spent comes back, for %ld gold (500 a point). Click twice."),
                world_pentagram_reset_cost(my_player_number));
            WPC_ADD(line, WwI_Bright, 0, false);
        } else if (btn == WpcB_Rest)
        {
            const int wait = world_pentagram_rest_wait(my_player_number);
            snprintf(rows[nr], WORLD_WINDOW_LINE, "%s", world_text("Day of Rest"));
            head[nr] = true; ink[nr] = WwI_Gold; dot[nr] = 0; indr[nr] = 0; nr++;
            WPC_ADD(world_text("Declare tomorrow a safe day for you alone: no raids. Once every 5 world days."), WwI_Bright, 0, false);
            if (wait > 0)
            {
                snprintf(line, sizeof(line), (wait == 1) ? world_text("Ready in %d day.") : world_text("Ready in %d days."), wait);
                WPC_ADD(line, WwI_Gold, 0, false);
            }
        } else
        {
            snprintf(rows[nr], WORLD_WINDOW_LINE, "%s", world_text("Confirm"));
            head[nr] = true; ink[nr] = WwI_Gold; dot[nr] = 0; indr[nr] = 0; nr++;
            WPC_ADD(world_text("Spends the pending points (the blinking ones). Until then Cancel takes them back."), WwI_Bright, 0, false);
        }
    }
#undef WPC_ADD
    if (nr <= 0)
        return;
    const int lh = world_window_plain_line_height(cap), hh = max(lh, hcap * 19 / 10);
    int th = 2 * pad;
    for (int k = 0; k < nr; k++)
        th += head[k] ? hh : lh;
    /* beside the cell (or the button), else above or below it */
    int ax0 = mx, ay0 = my, ax1 = mx, ay1 = my;
    if (key >= 0)
    {
        int x, y, w, h, upp;
        wpc_cell(key, &x, &y, &w, &h, &upp);
        ax0 = wpc.vx0 + x; ay0 = wpc.vy0 + y; ax1 = ax0 + w; ay1 = ay0 + h;
    } else
    {
        ax0 = wpc.btn[btn][0]; ay0 = wpc.btn[btn][1]; ax1 = wpc.btn[btn][2]; ay1 = wpc.btn[btn][3];
    }
    const int gap = (int)(10.0f * u);
    int x, y;
    if (key >= 0)
    {
        x = (ax1 + gap + tw <= (int)MyScreenWidth - 4) ? (ax1 + gap) : (ax0 - gap - tw);
        y = (ay0 + ay1) / 2 - th / 2;
    } else
    {
        x = (ax0 + ax1) / 2 - tw / 2;
        y = ay0 - gap - th;
    }
    x = max(4, min(x, (int)MyScreenWidth - 4 - tw));
    y = max(4, min(y, (int)MyScreenHeight - 4 - th));
    const unsigned short flg = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    draw_round_slab64k(x, y, max(8, (int)(u * 16.0f)), tw, th, ROUNDSLAB64K_DARKER);
    int yy = y + pad;
    for (int k = 0; k < nr; k++)
    {
        if (head[k])
        {
            world_window_display(x + pad, yy + (hh - hcap) / 2, iw, hcap, 0, rows[k]);
            yy += hh;
            continue;
        }
        const int indent = indr[k] ? ind : 0;
        if (dot[k] != 0)
        {
            const int d = max(2, (int)(5.0f * u));
            LbDrawBox(x + pad + (int)(2.0f * u), yy + (lh - d) / 2, d, d, (dot[k] == 2) ? wpc_rgb(255, 214, 110) : world_window_ink(WwI_Rule));
        }
        world_window_plain(x + pad + indent, yy + (lh - cap) / 2, iw - indent, cap, 0, world_window_ink(ink[k]), rows[k]);
        yy += lh;
    }
    RendererSetDrawFlags(flg);
}

static void wpc_draw(void)
{
    wpc_layout();
    const int mx = GetMouseX(), my = GetMouseY();
    for (int i = 0; i < WPG_NODES; i++)
    {
        wpc.has[i] = (uint8_t)wps_has(i);
        wpc.open[i] = (uint8_t)wpc_open_now(i);
    }
    /* (the Heart is the web's start: it counts as had for the links, not as learnt) */
    wpc.has[WPG_HEART_NODE] = (uint8_t)(world_pentagram_points(my_player_number, WPG_HEART_NODE) + wps.pend[WPG_HEART_NODE] > 0);
    const unsigned short flg = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    const float u = wpc.u;
    world_window_frame(wpc.wx, wpc.wy, wpc.ww, wpc.wh, wpc.fupp);
    /* the title, the points and the level */
    world_window_display(wpc.wx + (int)(24.0f * u), wpc.wy + (int)(16.0f * u), wpc.ww - (int)(48.0f * u), max(world_window_plain_cap() + 6, (int)(20.0f * u)), 1,
        world_text("Upgrades"));
    {
        char info[128];
        const int total = world_pentagram_total(my_player_number), free_pts = wps_free();
        snprintf(info, sizeof(info), world_text("Ability Points: %d free  -  %d of %d spent"), free_pts, wps_spent(), total);
        const int cap = max(world_window_plain_cap(), (int)(12.0f * u));
        world_window_plain(wpc.wx + (int)(24.0f * u), wpc.wy + (int)(46.0f * u), wpc.ww - (int)(48.0f * u), cap, 1,
            world_window_ink(free_pts > 0 ? WwI_Gold : WwI_Bright), info);
        const int lv = world_player_level(my_player_number);
        const uint32_t xp = world_player_xp(my_player_number);
        const uint32_t a = world_player_level_xp(lv), b = world_player_level_xp(lv + 1);
        const float frac = (b > a) ? (float)(xp - a) / (float)(b - a) : 1.0f;
        char lvl[32];
        snprintf(lvl, sizeof(lvl), world_text("Level %d"), lv);
        const int bw = (int)(240.0f * u);
        wpc_level_bar(wpc.wx + (wpc.ww - bw) / 2, wpc.wy + (int)(66.0f * u), bw, frac, lvl);
    }
    /* the tree's well */
    {
        const int lw = max(1, (int)(u * 1.2f + 0.5f));
        const int x = wpc.vx0 - lw, y = wpc.vy0 - lw, w = wpc.vx1 - wpc.vx0 + 2 * lw, h = wpc.vy1 - wpc.vy0 + 2 * lw;
        LbDrawBox(x, y, w, h, wpc_rgb(0, 0, 0));
        const TbPixel rule = world_window_ink(WwI_Rule);
        LbDrawBox(x, y, w, lw, rule);
        LbDrawBox(x, y + h - lw, w, lw, rule);
        LbDrawBox(x, y, lw, h, rule);
        LbDrawBox(x + w - lw, y, lw, h, rule);
    }
    wpc_draw_tree(mx, my);
    wpc_draw_bar(mx, my);
    /* the buttons */
    {
        char text[256];
        wpc_button(WpcB_Profile, mx, my, false, world_text("Return to Profile"));
        const long cost = world_pentagram_reset_cost(my_player_number);
        if ((wps.reset_armed != 0) && (game.play_gameturn - wps.reset_armed < 100))
            snprintf(text, sizeof(text), world_text("Click again: %ld gold"), cost);
        else
            snprintf(text, sizeof(text), "%s", world_text("Reset Tree"));
        wpc_button(WpcB_Reset, mx, my, cost <= 0 || !hh_local_allows(HH_Overseer), text);
        const int wait = world_pentagram_rest_wait(my_player_number);
        if (wait >= 0)
            wpc_button(WpcB_Rest, mx, my, wait != 0 || !hh_local_allows(HH_Overseer), world_text("Day of Rest"));
        if (wps_pending() > 0)
        {
            snprintf(text, sizeof(text), (wps_pending() == 1) ? world_text("Confirm %d Point") : world_text("Confirm %d Points"), wps_pending());
            wpc_button(WpcB_Confirm, mx, my, !hh_local_allows(HH_Overseer), text);
            wpc_button(WpcB_Cancel, mx, my, false, world_text("Cancel"));
        }
        wpc_button(WpcB_Close, mx, my, false, world_text("Close"));
    }
    wpc_tip();
    RendererSetDrawFlags(flg);
}

static TbBool wpc_inputs(void)
{
    wpc_layout();
    const int mx = GetMouseX(), my = GetMouseY();
    if (lbKeyOn[KC_ESCAPE])
    {
        clear_key_pressed(KC_ESCAPE);
        world_pentagram_screen_close();
        return true;
    }
    if (wheel_scrolled_up || wheel_scrolled_down)
    {
        wpc.scroll += (wheel_scrolled_down ? 2.0f : -2.0f) * wpc.py;
        wpc.scroll = fmaxf(0.0f, fminf(wpc.scroll, wpc.max_scroll));
        wheel_scrolled_up = wheel_scrolled_down = false;
    }
    const TbBool down = (lbDisplay.MLeftButton != 0);
    int t0, t1, ty, len;
    wpc_thumb(&t0, &t1, &ty, &len);
    if (down && !wpc.was_down)
    {
        wpc.press_mx = mx;
        wpc.press_my = my;
        wpc.press_scroll = wpc.scroll;
        wpc.dragged = false;
        wpc.bar_drag = false;
        wpc.view_drag = false;
        if ((wpc.max_scroll > 0.0f) && wpc_in(wpc.bar, mx, my))
        {
            if ((my < t0) || (my >= t1))
            {
                /* a cap: two rows up or down */
                wpc.scroll = fmaxf(0.0f, fminf(wpc.scroll + ((my < t0) ? -2.0f : 2.0f) * wpc.py, wpc.max_scroll));
                wpc.dragged = true;
                do_sound_menu_click();
            } else if ((my >= ty) && (my < ty + len))
                wpc.bar_drag = true;
            else
            {
                /* a page up or down */
                const float page = (float)(wpc.vy1 - wpc.vy0) * 0.85f;
                wpc.scroll = fmaxf(0.0f, fminf(wpc.scroll + ((my < ty) ? -page : page), wpc.max_scroll));
                wpc.dragged = true;
                do_sound_menu_click();
            }
        } else if ((mx >= wpc.vx0) && (mx < wpc.vx1) && (my >= wpc.vy0) && (my < wpc.vy1))
            wpc.view_drag = true;
    }
    if (down && wpc.bar_drag)
    {
        const int room = max(1, (t1 - t0) - len);
        wpc.scroll = fmaxf(0.0f, fminf(wpc.press_scroll + (float)(my - wpc.press_my) * wpc.max_scroll / (float)room, wpc.max_scroll));
        wpc.dragged = true;
    }
    if (down && wpc.view_drag)
    {
        if (abs(my - wpc.press_my) + abs(mx - wpc.press_mx) > max(6, (int)(8.0f * wpc.u)))
            wpc.dragged = true;
        if (wpc.dragged)
            wpc.scroll = fmaxf(0.0f, fminf(wpc.press_scroll - (float)(my - wpc.press_my), wpc.max_scroll));
    }
    if (!down)
    {
        wpc.bar_drag = false;
        wpc.view_drag = false;
    }
    wpc.was_down = down;
    wpc.hover = (wpc.dragged && down) ? -1 : wpc_node_at(mx, my);
    {
        /* test switch KFX_WORLD_PENTAGRAMHOVER=<skill name>: that skill's tooltip, as under the pointer (scrolled to) */
        static int forced = -2;
        if (forced == -2)
        {
            const char *v = getenv("KFX_WORLD_PENTAGRAMHOVER");
            forced = -1;
            for (int i = 0; (v != NULL) && (i < WPG_NODES) && (forced < 0); i++)
                if (strcmp(wpg_nodes[i].name, v) == 0)
                    forced = i;
            if (forced >= 0)
            {
                float x, y;
                wpc_node_xy(forced, &x, &y);
                wpc.scroll = fmaxf(0.0f, fminf(wpc.scroll + y - (float)(wpc.vy1 - wpc.vy0) * 0.5f, wpc.max_scroll));
            }
        }
        if (forced >= 0)
            wpc.hover = forced;
    }
    if (left_button_released)
    {
        left_button_released = 0;
        left_button_clicked = 0;
        if (!wpc.dragged)
        {
            if (wpc_in(wpc.btn[WpcB_Profile], mx, my))
            {
                do_sound_menu_click();
                world_pentagram_screen_close();
                world_keeper_panel_show();
            } else if (wpc_in(wpc.btn[WpcB_Close], mx, my))
            {
                do_sound_menu_click();
                world_pentagram_screen_close();
            } else if (wpc_in(wpc.btn[WpcB_Reset], mx, my))
                wps_reset_click();
            else if (wpc_in(wpc.btn[WpcB_Rest], mx, my))
                wps_rest_click();
            else if (wpc_in(wpc.btn[WpcB_Confirm], mx, my))
                wps_confirm_click();
            else if (wpc_in(wpc.btn[WpcB_Cancel], mx, my))
                wps_cancel_click();
            else
                wps_learn_click(wpc_node_at(mx, my));
        }
        wpc.dragged = false;
    }
    if (right_button_released)
    {
        right_button_released = 0;
        right_button_clicked = 0;
        wps_unpend_click(wpc_node_at(mx, my));
    }
    return true;
}

void world_pentagram_screen_draw(void)
{
    if (!world_pentagram_screen_open())
        return;
    if (wpc_on())
    {
        wpc_draw();
        return;
    }
    wps_layout();
    if (!wps.fitted)
        wps_fit();
    const int mx = GetMouseX(), my = GetMouseY();
    const unsigned long now = LbTimerClock();
    if ((wps_bg_index == 0) && (engine_palette != NULL))
    {
        wps_bg_index = LbPaletteFindColour(engine_palette, 17 >> 2, 11 >> 2, 8 >> 2);
        {
            const unsigned char *e = engine_palette + 3 * wps_bg_index;
            wps_bg_col = UIC((e[0] << 2) | (e[0] >> 4), (e[1] << 2) | (e[1] >> 4), (e[2] << 2) | (e[2] >> 4), 255);
        }
    }
    wps_animate(mx, my, now);
    /* the cache: painted again when the web changes, a zoom has rested, or the view left it */
    char ckey[200];
    snprintf(ckey, sizeof(ckey), "%d %d %d %u %s %d %d", (int)world_pentagram_state(my_player_number)->version, wps.norder,
        world_pentagram_total(my_player_number), (unsigned)wps_pend_hash(), wps.search, (int)um_host_flat(), (int)wps.compact);
    const TbBool same_scale = (wps_cache.px != NULL) && (fabsf(wps.s - wps_cache_s) < 1e-6f * wps.s);
    if ((wps_cache.px == NULL) || (strcmp(ckey, wps_cache_key) != 0) ||
        (!same_scale && ((now - wps_zoom_ms) >= WPS_ZOOM_REST)) || (same_scale && !wps_cache_covers()))
    {
        wps_cache_paint();
        snprintf(wps_cache_key, sizeof(wps_cache_key), "%s", ckey);
    }
    {
        char okey[220];
        snprintf(okey, sizeof(okey), "%s|%dx%d", ckey, wps.sw, wps.sh);
        wps_overview_paint(okey);
    }
    /* the Heart's own picture: when nothing of the chrome or a card lies over it */
    const float hs = wps.s, hr = WPS_HEART_R * hs;
    const unsigned long since = wps.crack_started ? now - wps.crack_started : 100000UL;
    const float hhalf = ceilf(((since <= 1900) ? 4.0f * hr : hr + 110.0f * hs) + 4.0f);
    const float hrect[4] = {SX(0) - hhalf, SY(0) - hhalf, SX(0) + hhalf, SY(0) + hhalf};
    const float strip[4] = {0, 0, (float)wps.sw, wps_top()};
    TbBool apart = !wps_rect_meets(hrect, strip) && !wps_rect_meets(hrect, wps_foci_r) && !wps_rect_meets(hrect, wps_card_r);
    for (int b = 0; (b < WpsB_Count) && apart; b++)
        apart = !wps_rect_meets(hrect, wps_btn[b]);
    apart = apart && (hrect[2] > 0) && (hrect[3] > 0) && (hrect[0] < wps.sw) && (hrect[1] < wps.sh);
    const unsigned long beat = now / 40UL;
    if (!um_host_flat())
    {
        /* the ground: the game UI's box (under every picture) */
        UIRenderer_SubmitSolidBox(0, 0, wps.sw, wps.sh, wps_bg_index);
        /* the whole pentagram's smaller picture under the web (seen only where the sharp one does not reach while a
           zoom eases), and the web with its runes: both moved and scaled by the GPU (nothing is painted or uploaded
           for a pan or a zoom; the sharp web is painted again once a zoom has rested) */
        if (wps_ov.px != NULL)
        {
            wps_ov_host.name = "pentagram_overview";
            wps_ov_host.slot = UmSl_KeeperPanel; /* (the Keeper panel closes as it opens) */
            if (um_host_begin(&wps_ov_host, wps_ov.w, wps_ov.h, wps_ov_key))
            {
                memcpy(wps_ov_host.canvas.px, wps_ov.px, (size_t)wps_ov.w * (size_t)wps_ov.h * 4);
                um_host_painted(&wps_ov_host, now);
            }
            const float k = wps.s / wps_ov_s;
            um_host_show_sized(&wps_ov_host, (int)floorf(wps.ox - wps_ov_ox * k + 0.5f), (int)floorf(wps.oy - wps_ov_oy * k + 0.5f),
                (int)floorf(wps_ov.w * k + 0.5f), (int)floorf(wps_ov.h * k + 0.5f));
        }
        if (wps_cache.px != NULL)
        {
            wps_web_host.name = "pentagram_web";
            wps_web_host.slot = UmSl_Library;
            char wkey[64];
            snprintf(wkey, sizeof(wkey), "%lu %lu", wps_cache_gen, now / 2000UL);
            if (um_host_begin(&wps_web_host, wps_cache.w, wps_cache.h, wkey))
            {
                memcpy(wps_web_host.canvas.px, wps_cache.px, (size_t)wps_cache.w * (size_t)wps_cache.h * 4);
                const float ks = wps.s, kox = wps.ox, koy = wps.oy;
                wps.s = wps_cache_s; wps.ox = wps_cache_ox; wps.oy = wps_cache_oy;
                wps_paint_runes(&wps_web_host.canvas);
                wps.s = ks; wps.ox = kox; wps.oy = koy;
                um_host_painted(&wps_web_host, now);
            }
            const float k = wps.s / wps_cache_s;
            const int wx = (int)floorf(wps.ox - wps_cache_ox * k + 0.5f), wy = (int)floorf(wps.oy - wps_cache_oy * k + 0.5f);
            if (fabsf(k - 1.0f) < 1e-6f)
                um_host_show(&wps_web_host, wx, wy);
            else
                um_host_show_sized(&wps_web_host, wx, wy, (int)floorf(wps_cache.w * k + 0.5f), (int)floorf(wps_cache.h * k + 0.5f));
        }
        /* the chrome, the hovered node's ring and card (and the Heart when something lies over it) */
        const TbBool tied = (wps.hover >= 0) || (wps.compact && (wps.selected >= 0)) || !apart; /* (things on the web) */
        wps_chrome_host.name = "pentagram_chrome";
        wps_chrome_host.slot = UmSl_LibraryTip;
        char ckey2[240];
        snprintf(ckey2, sizeof(ckey2), "%d %d %d %d %d %ld %d %d %d %d %lu %d %lu %d %.5f %.1f %.1f", wps.hover, wps.selected,
            wps_hot(mx, my), wps.norder, (int)wps.search_on, (long)world_pentagram_spent(my_player_number),
            (int)(game.play_gameturn / 20), (int)(wps.reset_armed != 0), world_pentagram_rest_wait(my_player_number), (int)apart,
            apart ? 0UL : beat, (int)strlen(wps.search), apart ? 0UL : wps.crack_started, (int)tied, tied ? (double)wps.s : 0.0,
            tied ? (double)wps.ox : 0.0, tied ? (double)wps.oy : 0.0);
        if (um_host_begin(&wps_chrome_host, wps.sw, wps.sh, ckey2))
        {
            wps_paint_over(&wps_chrome_host.canvas, !apart, false, mx, my);
            um_host_painted(&wps_chrome_host, now);
        }
        um_host_show(&wps_chrome_host, 0, 0);
    } else
    {
    /* the screen's picture */
    wps_host.name = "pentagram";
    wps_host.slot = UmSl_KeeperPanel; /* (the Keeper panel closes as it opens) */
    char key[240];
    snprintf(key, sizeof(key), "%lu %.5f %.1f %.1f %lu %d %d %d %d %d %ld %d %d %d %d %lu %d %lu", wps_cache_gen, (double)wps.s,
        (double)wps.ox, (double)wps.oy, now / 2000UL, wps.hover, wps.selected, wps_hot(mx, my), wps.norder, (int)wps.search_on,
        (long)world_pentagram_spent(my_player_number), (int)(game.play_gameturn / 20), (int)(wps.reset_armed != 0),
        world_pentagram_rest_wait(my_player_number), (int)apart, apart ? 0UL : beat, (int)strlen(wps.search),
        apart ? 0UL : wps.crack_started);
    if (um_host_begin(&wps_host, wps.sw, wps.sh, key))
    {
        const unsigned long t0 = LbTimerClock();
        wps_cache_blit(&wps_host.canvas);
        const unsigned long t1 = LbTimerClock();
        wps_paint_over(&wps_host.canvas, !apart, true, mx, my);
        um_host_painted(&wps_host, now);
        if (wps_motion_log > 0)
        {
            wps_motion_log--;
            SYNCLOG("Pentagram screen: frame: blit %lu ms, over %lu ms (scale %.3f%s)", t1 - t0, (unsigned long)(LbTimerClock() - t1),
                (double)wps.s, (fabsf(wps.s - wps_cache_s) < 1e-6f * wps.s) ? "" : ", stretched");
        }
    }
    um_host_show(&wps_host, 0, 0);
    }
    if (!apart)
        return;
    const int hsz = (int)(2 * hhalf);
    wps_heart_host.name = "pentagram_heart";
    wps_heart_host.slot = UmSl_Spare;
    char hkey[160];
    snprintf(hkey, sizeof(hkey), "%d %.5f %lu %lu %d %d %d %d", hsz, (double)wps.s, beat, wps.crack_started,
        (int)(world_pentagram_points(my_player_number, WPG_HEART_NODE) > 0), (int)(wps.hover == WPG_HEART_NODE),
        (int)wps_can_learn(WPG_HEART_NODE), (int)wps.pend[WPG_HEART_NODE]);
    if (um_host_begin(&wps_heart_host, hsz, hsz, hkey))
    {
        const float kox = wps.ox, koy = wps.oy;
        wps.ox = hhalf;
        wps.oy = hhalf;
        wps_paint_heart(&wps_heart_host.canvas);
        wps.ox = kox;
        wps.oy = koy;
        um_host_painted(&wps_heart_host, now);
    }
    um_host_show(&wps_heart_host, (int)floorf(SX(0) - hhalf), (int)floorf(SY(0) - hhalf));
}

/******************************************************************************/
/* Input: everything goes to the screen while it is open */

/** A typed key as a letter or digit (0: none). */
static char wps_key_char(TbKeyCode k)
{
    static const TbKeyCode keys[] = {KC_A, KC_B, KC_C, KC_D, KC_E, KC_F, KC_G, KC_H, KC_I, KC_J, KC_K, KC_L, KC_M, KC_N, KC_O,
        KC_P, KC_Q, KC_R, KC_S, KC_T, KC_U, KC_V, KC_W, KC_X, KC_Y, KC_Z, KC_SPACE, KC_APOSTROPHE};
    static const char chars[] = "abcdefghijklmnopqrstuvwxyz '";
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (keys[i] == k)
            return chars[i];
    return 0;
}

TbBool world_pentagram_screen_inputs(void)
{
    if (!world_pentagram_screen_open())
        return false;
    if (wpc_on())
        return wpc_inputs();
    wps_layout();
    if (!wps.fitted)
        wps_fit();
    const int mx = GetMouseX(), my = GetMouseY();
    if (lbKeyOn[KC_ESCAPE])
    {
        clear_key_pressed(KC_ESCAPE);
        if (wps.search_on) { wps.search_on = false; LbStopTextInput(); }
        else
            world_pentagram_screen_close();
        return true;
    }
    if (right_button_clicked && !wps.search_on && wps_in(wps_btn[WpsB_Search],mx,my))
    {
        wps.search_on=true;
        LbStartTextInput();
    }
    /* typing into Search */
    if (wps.search_on)
    {
        if (ui_edit_input(wps.search,sizeof(wps.search),EditText)) return true;
        char text[128];
        if (LbGetTextInput(text,sizeof(text))>0)
        {
            const size_t n = strlen(wps.search);
            SDL_utf8strlcpy(wps.search + n, text, sizeof(wps.search) - n);
            lbInkey=0;
        }
        if (lbInkey != 0)
        {
            const char ch = wps_key_char(lbInkey);
            size_t n = strlen(wps.search);
            if ((lbInkey == KC_BACK) && (n > 0))
            {
                const char *end = wps.search + n;
                SDL_StepBackUTF8(wps.search, &end);
                wps.search[end - wps.search] = 0;
            }
            else if ((ch >= 32) && (ch < 127) && (n + 1 < sizeof(wps.search)))
            {
                wps.search[n] = ch;
                wps.search[n + 1] = 0;
            }
            lbInkey = 0;
        }
    }
    if (wheel_scrolled_up || wheel_scrolled_down)
    {
        wps_zoom_at(wheel_scrolled_up ? 1.15f : 1.0f / 1.15f, (float)mx, (float)my);
        wheel_scrolled_up = wheel_scrolled_down = false;
    }
    /* dragging pans */
    if (lbDisplay.MLeftButton && !wps.dragging && left_button_held)
    {
        wps.dragging = true;
        wps.dragged = false;
        wps.grab_mx = mx;
        wps.grab_my = my;
        wps.grab_ox = wps.ox;
        wps.grab_oy = wps.oy;
    }
    if (wps.dragging)
    {
        if ((abs(mx - wps.grab_mx) + abs(my - wps.grab_my)) > 4)
            wps.dragged = true;
        if (wps.dragged && ((float)wps.grab_my > wps_top()))
        {
            wps.ox = wps.grab_ox + (float)(mx - wps.grab_mx);
            wps.oy = wps.grab_oy + (float)(my - wps.grab_my);
        }
        if (!lbDisplay.MLeftButton)
            wps.dragging = false;
    }
    if (!wps.compact)
        wps.hover = wps.dragged ? -1 : wps_node_at(mx, my); /* (none while the web is dragged: the chrome stays still) */
    {
        /* test switch KFX_WORLD_PENTAGRAMHOVER=<node name>: that node's card is shown, as under the pointer */
        static int forced = -2;
        if (forced == -2)
        {
            const char *v = getenv("KFX_WORLD_PENTAGRAMHOVER");
            forced = -1;
            for (int i = 0; (v != NULL) && (i < WPG_NODES) && (forced < 0); i++)
                if (strcmp(wpg_nodes[i].name, v) == 0)
                    forced = i;
        }
        if (forced >= 0)
        {
            wps.hover = forced;
            wps.selected = forced;
        }
    }
    if (left_button_released)
    {
        const TbBool was_drag = wps.dragged;
        left_button_released = 0;
        left_button_clicked = 0;
        wps.dragged = false;
        if (!was_drag)
        {
            if (wps_in(wps_btn[WpsB_Back], mx, my))
            {
                /* back to the Player Profile (the Keeper panel the Upgrades tab opened this from) */
                do_sound_menu_click();
                world_pentagram_screen_close();
                world_keeper_panel_show();
            }
            else if (wps_in(wps_btn[WpsB_Close], mx, my))
            {
                do_sound_menu_click();
                world_pentagram_screen_close();
            }
            else if (wps_in(wps_btn[WpsB_ZoomIn], mx, my))
            {
                do_sound_menu_click();
                wps_zoom_at(1.25f, wps.sw / 2.0f, wps.sh / 2.0f);
            }
            else if (wps_in(wps_btn[WpsB_ZoomOut], mx, my))
            {
                do_sound_menu_click();
                wps_zoom_at(1.0f / 1.25f, wps.sw / 2.0f, wps.sh / 2.0f);
            }
            else if (wps_in(wps_btn[WpsB_Fit], mx, my))
            {
                do_sound_menu_click();
                wps_fit();
            }
            else if (wps_in(wps_btn[WpsB_Search], mx, my))
            {
                do_sound_menu_click();
                wps.search_on = !wps.search_on;
                if (wps.search_on) LbStartTextInput(); else LbStopTextInput();
            }
            else if (wps_in(wps_btn[WpsB_Reset], mx, my))
                wps_reset_click();
            else if (wps_in(wps_btn[WpsB_Rest], mx, my))
                wps_rest_click();
            else if (wps_in(wps_btn[WpsB_Confirm], mx, my))
                wps_confirm_click();
            else if (wps_in(wps_btn[WpsB_Cancel], mx, my))
                wps_cancel_click();
            else if (wps.compact && wps_in(wps_btn[WpsB_Learn], mx, my))
                wps_learn_click(wps.selected);
            else
            {
                TbBool taken = false;
                for (int f = 0; (f < WPG_FOCI) && !taken; f++)
                    if (wps_in(wps_foci_rows[f], mx, my))
                    {
                        do_sound_menu_click();
                        for (int i = 0; i < WPG_NODES; i++)
                            if ((wpg_nodes[i].focus == f) && (wpg_nodes[i].kind == WpgK_Core))
                                wps_fly_to(wpg_nodes[i].x, wpg_nodes[i].y);
                        taken = true;
                    }
                if (!taken)
                {
                    const int node = wps_node_at(mx, my);
                    if (wps.compact)
                    {
                        if ((node >= 0) && (node != WPG_HEART_NODE))
                            do_sound_menu_click();
                        wps.selected = node;
                        if (node == WPG_HEART_NODE)
                            wps_learn_click(node); /* (the Heart has no card before it is unlocked) */
                    } else
                        wps_learn_click(node);
                }
            }
        }
    }
    if (right_button_released)
    {
        right_button_released = 0;
        right_button_clicked = 0;
        wps_unpend_click(wps_node_at(mx, my));
    }
    return true;
}

#ifdef __cplusplus
}
#endif
