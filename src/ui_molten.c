/******************************************************************************/
// Endless Keeper - the launcher's "Molten" look for in-game windows
/******************************************************************************/
/** @file ui_molten.c
 *     The pieces of a window in the launcher's Molten look, painted in true colour (see ui_molten.h).
 * @par Purpose:
 *     Colours, radii and light are the launcher's (test/launcher-modern e326fb7, launcher/launcher.cpp): the panel's
 *     glass (28,18,14)-(11,8,7) with warm light (255,190,130) along its top and a (255,214,170) edge, the Play button's
 *     molten red (176,34,16)-(84,9,7) with an orange halo, the other buttons' dark glass with gold words, tabs lit
 *     (142,40,18) with a (255,190,104) line. The game shows through the glass (no blur: there is no copy of the frame).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "ui_molten.h"
#include <SDL3/SDL_init.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bflib_datetm.h"
#include "bflib_video.h"
#include "globals.h"
#include "kfx/renderer/RendererManager.h"
#include "bflib_sprite.h"
#include "custom_sprites.h"
#include "front_simple.h"
#include "sprites.h"
#include "world_side_panel.h"
#include "post_inc.h"

#define U(v) ((v) * st->u)

#define UM_ICONS 4096
static unsigned char *um_icon_px[UM_ICONS];
static int um_icon_w[UM_ICONS], um_icon_h[UM_ICONS];
static unsigned char um_icon_tried[UM_ICONS];

/** The message boxes' eye and tick come in the game's gold octagon; the modern look shows the picture alone (the
 *  user, 2026-12-06: "The eye on the Informational, Dialog, Chat boxes should not have the shape around the eye"). */
static TbBool um_icon_frameless(long spr_idx)
{
    return (spr_idx >= GPS_message_message_btn_accept_act) && (spr_idx <= GPS_message_message_btn_show_std);
}

/** Takes off every part of the picture that reaches its edge (the frame: the picture inside stands apart from it). */
static void um_icon_cut_frame(unsigned char *px, int sw, int sh)
{
    const int n = sw * sh;
    int *stack = (int *)malloc(sizeof(int) * (size_t)n);
    unsigned char *seen = (unsigned char *)calloc((size_t)n, 1);
    if ((stack == NULL) || (seen == NULL))
    {
        free(stack);
        free(seen);
        return;
    }
    int top = 0;
    for (int i = 0; i < n; i++)
    {
        const int x = i % sw, y = i / sw;
        if (((x == 0) || (y == 0) || (x == sw - 1) || (y == sh - 1)) && (px[(size_t)i * 4 + 3] != 0))
        {
            seen[i] = 1;
            stack[top++] = i;
        }
    }
    while (top > 0)
    {
        const int i = stack[--top];
        memset(px + (size_t)i * 4, 0, 4);
        const int x = i % sw, y = i / sw;
        const int nb[4] = {(x > 0) ? i - 1 : -1, (x < sw - 1) ? i + 1 : -1, (y > 0) ? i - sw : -1, (y < sh - 1) ? i + sw : -1};
        for (int k = 0; k < 4; k++)
            if ((nb[k] >= 0) && !seen[nb[k]] && (px[(size_t)nb[k] * 4 + 3] != 0))
            {
                seen[nb[k]] = 1;
                stack[top++] = nb[k];
            }
    }
    /* then only the largest piece left stays (the eye): bits of the frame's shadow inside the ring go too */
    int *label = (int *)calloc((size_t)n, sizeof(int));
    if (label != NULL)
    {
        int labels = 0, best = 0, best_size = 0;
        for (int i = 0; i < n; i++)
        {
            if ((px[(size_t)i * 4 + 3] == 0) || (label[i] != 0))
                continue;
            const int id = ++labels;
            int size = 0;
            label[i] = id;
            stack[top++] = i;
            while (top > 0)
            {
                const int j = stack[--top];
                size++;
                const int x = j % sw, y = j / sw;
                const int nb[4] = {(x > 0) ? j - 1 : -1, (x < sw - 1) ? j + 1 : -1, (y > 0) ? j - sw : -1, (y < sh - 1) ? j + sw : -1};
                for (int k = 0; k < 4; k++)
                    if ((nb[k] >= 0) && (label[nb[k]] == 0) && (px[(size_t)nb[k] * 4 + 3] != 0))
                    {
                        label[nb[k]] = id;
                        stack[top++] = nb[k];
                    }
            }
            if (size > best_size)
            {
                best_size = size;
                best = id;
            }
        }
        for (int i = 0; i < n; i++)
            if ((label[i] != 0) && (label[i] != best))
                memset(px + (size_t)i * 4, 0, 4);
        free(label);
    }
    /* and the eye's drop shadow (it fell on the frame): dark pixels reached from outside through dark pixels; the
       pupil, inside the iris, stays */
    memset(seen, 0, (size_t)n);
    #define UM_DARK(i) ((px[(size_t)(i) * 4 + 3] != 0) && \
        ((int)px[(size_t)(i) * 4] + (int)px[(size_t)(i) * 4 + 1] + (int)px[(size_t)(i) * 4 + 2] < 3 * 64))
    for (int i = 0; i < n; i++)
    {
        if (!UM_DARK(i))
            continue;
        const int x = i % sw, y = i / sw;
        const int nb[4] = {(x > 0) ? i - 1 : -1, (x < sw - 1) ? i + 1 : -1, (y > 0) ? i - sw : -1, (y < sh - 1) ? i + sw : -1};
        TbBool outside = (x == 0) || (y == 0) || (x == sw - 1) || (y == sh - 1);
        for (int k = 0; k < 4; k++)
            if ((nb[k] >= 0) && (px[(size_t)nb[k] * 4 + 3] == 0))
                outside = true;
        if (outside)
        {
            seen[i] = 1;
            stack[top++] = i;
        }
    }
    while (top > 0)
    {
        const int i = stack[--top];
        const int x = i % sw, y = i / sw;
        const int nb[4] = {(x > 0) ? i - 1 : -1, (x < sw - 1) ? i + 1 : -1, (y > 0) ? i - sw : -1, (y < sh - 1) ? i + sw : -1};
        for (int k = 0; k < 4; k++)
            if ((nb[k] >= 0) && !seen[nb[k]] && UM_DARK(nb[k]))
            {
                seen[nb[k]] = 1;
                stack[top++] = nb[k];
            }
    }
    #undef UM_DARK
    for (int i = 0; i < n; i++)
        if (seen[i])
            memset(px + (size_t)i * 4, 0, 4);
    free(stack);
    free(seen);
}

const unsigned char *um_icon(long spr_idx, int *w, int *h)
{
    if ((spr_idx <= 0) || (spr_idx >= UM_ICONS))
        return NULL;
    if ((um_icon_px[spr_idx] == NULL) && !um_icon_tried[spr_idx])
    {
        um_icon_tried[spr_idx] = 1;
        int ow = 0, oh = 0;
        unsigned char *ov = world_ui_icon_override(0, spr_idx, &ow, &oh); /* (an edited picture first) */
        if (ov != NULL)
        {
            um_icon_px[spr_idx] = ov;
            um_icon_w[spr_idx] = ow;
            um_icon_h[spr_idx] = oh;
            *w = ow;
            *h = oh;
            return ov;
        }
        const struct TbSprite *spr = get_panel_sprite((short)spr_idx);
        if ((spr == NULL) || (spr->SWidth == 0) || (spr->SHeight == 0) || (engine_palette == NULL))
            return NULL;
        unsigned char *px = (unsigned char *)calloc((size_t)spr->SWidth * spr->SHeight, 4);
        if (px == NULL)
            return NULL;
        ui_sprite_rgba(spr, engine_palette, px);
        // The palette fallback is lavender. Restore blue on the arrow's light ramp.
        if (is_custom_icon(spr_idx) && spr_idx == get_icon_id("FELF_PIERCE_ICON"))
            for (int i = 0; i < spr->SWidth * spr->SHeight; ++i)
            {
                unsigned char *q = px + i * 4;
                if (q[2] > q[1] && q[2] >= q[0])
                {
                    q[2] = min(255, q[2] * 6 / 5 + 9);
                    q[0] = q[2] / 3;
                    q[1] = q[2] * 7 / 10;
                }
            }
        /* the drop shadow the panel's icons carry down and to their right (their darkest pixels, (20,16,0) in the game's
           palette) is taken off */
        for (int i = 0; i < spr->SWidth * spr->SHeight; i++)
        {
            unsigned char *q = px + (size_t)i * 4;
            if ((q[3] != 0) && (q[0] * 3 + q[1] * 6 + q[2] < 200))
                q[3] = 0;
        }
        if (um_icon_frameless(spr_idx))
            um_icon_cut_frame(px, spr->SWidth, spr->SHeight);
        /* (cropped to the picture: the sprite stands where it goes in the panel's frame, with room round it, and a
           near-black drop shadow down and to the right, which is not counted, so the picture itself is centred) */
        const int sw = spr->SWidth, sh = spr->SHeight;
        int x0 = sw, y0 = sh, x1 = -1, y1 = -1;
        for (int y = 0; y < sh; y++)
            for (int x = 0; x < sw; x++)
            {
                const unsigned char *q = px + ((size_t)y * sw + x) * 4;
                if ((q[3] != 0) && (q[0] * 3 + q[1] * 6 + q[2] > 400))
                {
                    x0 = min(x0, x);
                    y0 = min(y0, y);
                    x1 = max(x1, x);
                    y1 = max(y1, y);
                }
            }
        if (x1 < x0)
            x0 = y0 = 0, x1 = sw - 1, y1 = sh - 1;
        const int cw = x1 - x0 + 1, ch = y1 - y0 + 1;
        for (int y = 0; y < ch; y++)
            memmove(px + (size_t)y * cw * 4, px + ((size_t)(y + y0) * sw + x0) * 4, (size_t)cw * 4);
        um_icon_px[spr_idx] = px;
        um_icon_w[spr_idx] = cw;
        um_icon_h[spr_idx] = ch;
    }
    *w = um_icon_w[spr_idx];
    *h = um_icon_h[spr_idx];
    return um_icon_px[spr_idx];
}

void um_icon_draw(struct UiCanvas *c, long spr_idx, float x0, float y0, float x1, float y1, float fill, float gain)
{
    um_icon_draw_tinted(c,spr_idx,x0,y0,x1,y1,fill,gain,NULL);
}

/* Recolour the red ramp only. Preserve the source's shading, alpha and
 * highlights without altering the shared icon or another keeper's row. */
void um_icon_draw_tinted(struct UiCanvas *c, long spr_idx, float x0, float y0, float x1, float y1, float fill, float gain,
    const unsigned char *rgb)
{
    int iw = 0, ih = 0;
    const unsigned char *icon = um_icon(spr_idx, &iw, &ih);
    if ((icon == NULL) || (iw <= 0) || (ih <= 0))
        return;
    const float rw = (x1 - x0) * fill, rh = (y1 - y0) * fill;
    const float fit_f = min(rw / (float)iw, rh / (float)ih);
    const int k = (int)floorf(fit_f);
    const float fit = ((k >= 1) && ((float)k >= fit_f * 0.75f)) ? (float)k : fit_f; /* (a whole number of its pixels when near) */
    const int dw = max(1, (int)((float)iw * fit)), dh = max(1, (int)((float)ih * fit));
    const int dx = (int)floorf((x0 + x1 - (float)dw) * 0.5f + 0.5f), dy = (int)floorf((y0 + y1 - (float)dh) * 0.5f + 0.5f);
    static struct UiCanvas tinted;
    if (rgb && ui_canvas_size_raw(&tinted,max(iw,tinted.w),max(ih,tinted.h))) {
        for (int i = 0; i < iw*ih; ++i) {
            const unsigned char *s = icon+4*i;
            unsigned char *d = tinted.px+4*i;
            const int base = min(s[1],s[2]);
            if (s[0] > max(s[1],s[2])) {
                for (int channel = 0; channel < 3; ++channel)
                    d[channel] = base + ((s[0]-base)*rgb[channel]+127)/255;
                d[3] = s[3];
            } else memcpy(d,s,4);
        }
        icon = tinted.px;
    }
    ui_image_gain(c, dx, dy, dw, dh, icon, iw, ih, gain);
}

/** One thick stroke A-B-C (a mitred bend at B) as an outline, and round dots at A and C. */
static void um_tick_shape(struct UiCanvas *c, const float *p, float t, UiColour col)
{
    float n[2][2];
    for (int s = 0; s < 2; s++)
    {
        const float dx = p[2 * s + 2] - p[2 * s], dy = p[2 * s + 3] - p[2 * s + 1];
        const float len = max(0.001f, sqrtf(dx * dx + dy * dy));
        n[s][0] = -dy / len * t * 0.5f;
        n[s][1] = dx / len * t * 0.5f;
    }
    /* the bend's mitre: the two offset lines meet at B + m */
    float mx = n[0][0] + n[1][0], my = n[0][1] + n[1][1];
    const float dot = (mx * n[0][0] + my * n[0][1]);
    const float h2 = n[0][0] * n[0][0] + n[0][1] * n[0][1];
    if (dot > 0.0001f)
    {
        mx *= h2 / dot;
        my *= h2 / dot;
    }
    const float xy[12] = {
        p[0] + n[0][0], p[1] + n[0][1], p[2] + mx, p[3] + my, p[4] + n[1][0], p[5] + n[1][1],
        p[4] - n[1][0], p[5] - n[1][1], p[2] - mx, p[3] - my, p[0] - n[0][0], p[1] - n[0][1]};
    const int counts[1] = {6};
    ui_fill_path(c, xy, counts, 1, col);
    const float r = t * 0.5f;
    ui_fill_rrect(c, p[0] - r, p[1] - r, p[0] + r, p[1] + r, r, col, col, false);
    ui_fill_rrect(c, p[4] - r, p[5] - r, p[4] + r, p[5] + r, r, col, col, false);
}

void um_tick(struct UiCanvas *c, float cx, float cy, float size, TbBool hot, TbBool pressed)
{
    const float s = size, ox = cx - s * 0.5f, oy = cy - s * 0.5f + (pressed ? s * 0.04f : 0.0f);
    const float t = max(2.0f, s * 0.15f);
    const float p[6] = {ox + s * 0.17f, oy + s * 0.54f, ox + s * 0.41f, oy + s * 0.77f, ox + s * 0.85f, oy + s * 0.25f};
    const float sh = max(1.0f, s * 0.045f);
    const float ps[6] = {p[0] + sh, p[1] + sh * 1.4f, p[2] + sh, p[3] + sh * 1.4f, p[4] + sh, p[5] + sh * 1.4f};
    um_tick_shape(c, ps, t * 1.15f, UIC(0, 0, 0, 120));
    const UiColour base = pressed ? UIC(176, 120, 44, 255) : (hot ? UIC(255, 196, 92, 255) : UIC(232, 164, 64, 255));
    um_tick_shape(c, p, t, base);
    /* a lighter core along the stroke: molten metal, lit from above */
    const float lift = t * 0.16f;
    const float pc[6] = {p[0], p[1] - lift, p[2], p[3] - lift, p[4], p[5] - lift};
    um_tick_shape(c, pc, t * 0.42f, pressed ? UIC(222, 168, 92, 200) : (hot ? UIC(255, 238, 186, 235) : UIC(255, 222, 150, 215)));
}

float um_window_margin(const struct UmStyle *st)
{
    return st->flat ? 0.0f : ceilf(U(44.0f));
}

void um_window(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1)
{
    if (st->flat)
    {
        ui_fill_rrect(c, x0, y0, x1, y1, 0.0f, UIC(20, 14, 11, 255), UIC(20, 14, 11, 255), false);
        ui_stroke_rrect(c, x0, y0, x1, y1, 0.0f, max(1.0f, floorf(U(1.0f))), UIC(104, 78, 36, 255));
        return;
    }
    const float r = U(16.0f);
    ui_shadow_rrect(c, x0, y0, x1, y1, r, U(40.0f), U(10.0f), UIC(0, 0, 0, 160));
    ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(30, 18, 14, 220), UIC(10, 7, 6, 236), false);
    ui_fill_rrect(c, x0 + 1, y0 + 1, x1 - 1, y0 + U(72.0f), r, UIC(255, 190, 130, 26), UIC(255, 190, 130, 0), false);
    ui_stroke_rrect(c, x0, y0, x1, y1, r, 1.0f, UIC(255, 214, 170, 44));
}

void um_card(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1)
{
    if (st->flat)
    {
        ui_fill_rrect(c, x0, y0, x1, y1, 0.0f, UIC(30, 22, 17, 255), UIC(30, 22, 17, 255), false);
        ui_stroke_rrect(c, x0, y0, x1, y1, 0.0f, 1.0f, UIC(64, 46, 26, 255));
        return;
    }
    const float r = U(12.0f);
    ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(255, 236, 214, 14), UIC(255, 236, 214, 6), false);
    ui_stroke_rrect(c, x0, y0, x1, y1, r, 1.0f, UIC(255, 214, 170, 28));
}

static void label(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1, float px,
    UiColour col, float spacing, const char *text)
{
    const float room = (x1 - x0) - U(22.0f);
    const float fpx = ui_text_fit(UiF_Head, px, spacing, room, text);
    ui_text_box(c, UiF_Head, fpx, x0, y0, x1 - x0, y1 - y0, 1, col, spacing, !st->flat, text);
}

void um_button(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1, int kind, int state,
    float px, const char *text)
{
    const float radius = st->flat ? 0.0f : min((y1 - y0) * 0.5f, U(kind == UmB_Primary ? 16.0f : 11.0f));
    um_button_radius(c, st, x0, y0, x1, y1, kind, state, px, text, radius);
}

void um_button_radius(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1, int kind,
    int state, float px, const char *text, float r)
{
    const TbBool hot = (state == UmS_Hot) || (state == UmS_Down) || (state == UmS_Armed);
    const TbBool down = (state == UmS_Down);
    if (st->flat)
    {
        UiColour fill = UIC(30, 22, 17, 255), edge = UIC(104, 78, 36, 255), word = UM_GOLD;
        if (kind == UmB_Primary)
        {
            fill = hot ? UIC(176, 40, 16, 255) : UIC(140, 28, 12, 255);
            edge = UIC(222, 140, 80, 255);
            word = UM_LIGHT;
        } else if (hot)
        {
            fill = UIC(120, 30, 14, 255);
            edge = UM_GOLD_HI;
            word = UIC(255, 244, 214, 255);
        }
        if (state == UmS_Off)
        {
            fill = UIC(26, 20, 16, 255);
            edge = UIC(64, 46, 26, 255);
            word = UM_DIM;
        }
        ui_fill_rrect(c, x0, y0, x1, y1, r, fill, fill, false);
        ui_stroke_rrect(c, x0, y0, x1, y1, r, 1.0f, edge);
        label(c, st, x0, y0, x1, y1, px, word, 0.0f, text);
        return;
    }
    const float h = y1 - y0;
    const float dy = down ? U(1.0f) : 0.0f;
    y0 += dy;
    y1 += dy;
    if (kind == UmB_Primary)
    {
        ui_shadow_rrect(c, x0, y0, x1, y1, r, U(16.0f), U(4.0f), UIC(0, 0, 0, 130));
        ui_glow_rrect(c, x0, y0, x1, y1, r, U(hot ? 34.0f : 26.0f), UIC(255, 80, 24, hot ? 120 : 80));
        ui_fill_rrect(c, x0, y0, x1, y1, r, hot ? UIC(228, 66, 26, 255) : UIC(190, 40, 18, 255),
            hot ? UIC(126, 18, 10, 255) : UIC(92, 10, 7, 255), false);
        /* the molten glow along its bottom and the sheen on its top */
        ui_fill_rrect(c, x0 + 1, y0 + h * 0.45f, x1 - 1, y1 - 1, r, UIC(255, 150, 44, 0), UIC(255, 150, 44, hot ? 90 : 60), false);
        ui_fill_rrect(c, x0 + 1, y0 + 1, x1 - 1, y0 + h * 0.42f, r, UIC(255, 226, 190, 30), UIC(255, 226, 190, 0), false);
        ui_stroke_rrect(c, x0, y0, x1, y1, r, max(1.0f, U(1.25f)), hot ? UIC(255, 230, 170, 255) : UIC(255, 168, 96, 140));
        label(c, st, x0, y0, x1, y1, px, hot ? UIC(255, 250, 236, 255) : UIC(255, 236, 200, 255), 0.0f, text);
        return;
    }
    ui_shadow_rrect(c, x0, y0, x1, y1, r, U(14.0f), U(4.0f), UIC(0, 0, 0, 115));
    if (state == UmS_Off)
    {
        ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(34, 30, 28, 170), UIC(14, 12, 11, 200), false);
        ui_stroke_rrect(c, x0, y0, x1, y1, r, 1.0f, UIC(255, 214, 170, 22));
        label(c, st, x0, y0, x1, y1, px, UIC(160, 146, 122, 158), 0.0f, text);
        return;
    }
    if (hot)
        ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(150, 46, 20, 215), UIC(58, 14, 9, 225), false);
    else
        ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(44, 26, 18, 190), UIC(12, 8, 7, 215), false);
    ui_fill_rrect(c, x0 + 1, y0 + 1, x1 - 1, y0 + h * 0.5f, r, UIC(255, 210, 160, 22), UIC(255, 210, 160, 0), false);
    ui_stroke_rrect(c, x0, y0, x1, y1, r, hot ? max(1.0f, U(1.5f)) : 1.0f, hot ? UM_GOLD_HI : UIC(255, 214, 170, 56));
    label(c, st, x0, y0, x1, y1, px, hot ? UIC(255, 244, 214, 255) : UM_GOLD, 0.0f, text);
}

void um_tab(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1, TbBool chosen,
    TbBool hot, float px, const char *text)
{
    const float r = st->flat ? 0.0f : U(8.0f);
    if (chosen)
    {
        if (!st->flat)
            ui_glow_rrect(c, x0, y0, x1, y1, r, U(14.0f), UIC(255, 80, 24, 70));
        ui_fill_rrect(c, x0, y0, x1, y1, r, st->flat ? UIC(126, 30, 14, 255) : UIC(160, 42, 18, 255),
            st->flat ? UIC(126, 30, 14, 255) : UIC(110, 24, 12, 255), false);
        /* the gold line along its top */
        ui_fill_rrect(c, x0 + r * 0.5f, y0, x1 - r * 0.5f, y0 + max(1.0f, U(2.0f)), 0.0f, UIC(255, 190, 104, 255),
            UIC(255, 190, 104, 255), false);
        label(c, st, x0, y0, x1, y1, px, UM_LIGHT, 0.0f, text);
        return;
    }
    if (hot)
        ui_fill_rrect(c, x0, y0, x1, y1, r, st->flat ? UIC(44, 32, 24, 255) : UIC(255, 226, 196, 20),
            st->flat ? UIC(44, 32, 24, 255) : UIC(255, 226, 196, 20), false);
    label(c, st, x0, y0, x1, y1, px, hot ? UM_GOLD_HI : UM_DIM, 0.0f, text);
}

void um_bar(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1, float frac)
{
    frac = (frac < 0.0f) ? 0.0f : ((frac > 1.0f) ? 1.0f : frac);
    const float h = y1 - y0;
    const float r = st->flat ? 0.0f : h * 0.5f;
    ui_fill_rrect(c, x0, y0, x1, y1, r, st->flat ? UIC(36, 26, 20, 255) : UIC(255, 236, 214, 20),
        st->flat ? UIC(36, 26, 20, 255) : UIC(255, 236, 214, 20), false);
    if (frac <= 0.0f)
        return;
    const float fx = x0 + max(h, (x1 - x0) * frac);
    if (st->flat)
    {
        ui_fill_rrect(c, x0, y0, x0 + (x1 - x0) * frac, y1, 0.0f, UIC(214, 70, 24, 255), UIC(214, 70, 24, 255), false);
        return;
    }
    ui_glow_rrect(c, x0, y0, fx, y1, r, U(12.0f), UIC(255, 100, 30, 70));
    ui_fill_rrect(c, x0, y0, fx, y1, r, UIC(176, 34, 16, 255), UIC(255, 176, 80, 255), true);
    ui_fill_rrect(c, x0 + 1, y0, fx - 1, y0 + h * 0.5f, r, UIC(255, 240, 210, 50), UIC(255, 240, 210, 0), false);
}

void um_well(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1, float radius)
{
    if (st->flat)
        ui_fill_rrect(c, x0, y0, x1, y1, 0.0f, UIC(12, 9, 8, 255), UIC(12, 9, 8, 255), false);
    else
        ui_fill_rrect(c, x0, y0, x1, y1, radius, UIC(0, 0, 0, 120), UIC(0, 0, 0, 80), false);
}

void um_frame(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1, float radius,
    TbBool lit)
{
    if (st->flat)
    {
        ui_stroke_rrect(c, x0, y0, x1, y1, 0.0f, lit ? max(1.0f, floorf(U(2.0f))) : 1.0f, lit ? UM_GOLD_HI : UM_GOLD);
        return;
    }
    if (lit)
        ui_glow_rrect(c, x0, y0, x1, y1, radius, U(18.0f), UIC(255, 120, 40, 90));
    ui_stroke_rrect(c, x0, y0, x1, y1, radius, max(1.0f, U(lit ? 2.0f : 1.5f)), lit ? UM_GOLD_HI : UIC(222, 178, 88, 190));
}

void um_rule(struct UiCanvas *c, const struct UmStyle *st, float x0, float y, float x1)
{
    const float t = max(1.0f, floorf(U(0.75f) + 0.5f));
    if (st->flat)
        ui_fill_rrect(c, x0, y, x1, y + t, 0.0f, UIC(64, 46, 26, 255), UIC(64, 46, 26, 255), false);
    else
        ui_line_fade(c, x0, y, x1, t, UIC(255, 214, 170, 80));
}

void um_heading(struct UiCanvas *c, const struct UmStyle *st, float x, float y, float h, float px, const char *text)
{
    ui_text_box(c, UiF_Head, px, x, y, 4096.0f, h, 0, UM_GOLD, U(0.6f), !st->flat, text);
}

/******************************************************************************/
/* The host */

static int um_dump = -1;
static char um_dump_dir[512];

static TbBool um_dumping(void)
{
    if (um_dump < 0)
    {
        const char *v = getenv("KFX_UI_TCDUMP");
        um_dump = ((v != NULL) && (v[0] != '\0')) ? 1 : 0;
        if (um_dump)
        {
            snprintf(um_dump_dir, sizeof(um_dump_dir), "%s", v);
            SYNCLOG("UI paint: test switch KFX_UI_TCDUMP=%s", um_dump_dir);
        }
    }
    return (um_dump > 0);
}

TbBool um_host_flat(void)
{
    if (um_dumping())
        return false;
    return !RendererIsGPUBackend();
}

TbBool um_host_begin(struct UmHost *h, int cw, int ch, const char *key)
{
    h->paint_started_ns = get_time_tick_ns(); /* parts can repaint even on a base hit */
    h->canvas.parallel_for = SDL_IsMainThread() ? kfx_parallel_for : NULL;
    h->base.parallel_for = h->glass.parallel_for = h->canvas.parallel_for;
    char full[sizeof(h->key)];
    snprintf(full, sizeof(full), "%dx%d %d|%s", cw, ch, (int)um_host_flat(), key);
    if ((h->canvas.px != NULL) && (h->canvas.w == cw) && (h->canvas.h == ch) && (strcmp(full, h->key) == 0))
        return false;
    /* (a window with a base has the base copied over all of it: no need to clear it first) */
    if (!((h->base.px != NULL) ? ui_canvas_size_raw(&h->canvas, cw, ch) : ui_canvas_size(&h->canvas, cw, ch)))
        return false;
    memcpy(h->key, full, sizeof(h->key));
    return true;
}

TbBool um_host_base_begin(struct UmHost *h, const char *key)
{
    char full[sizeof(h->base_key)];
    snprintf(full, sizeof(full), "%dx%d %d|%s", h->canvas.w, h->canvas.h, (int)um_host_flat(), key);
    if ((h->base.px != NULL) && (h->base.w == h->canvas.w) && (h->base.h == h->canvas.h) && (strcmp(full, h->base_key) == 0))
        return false;
    if (!ui_canvas_size_raw(&h->base, h->canvas.w, h->canvas.h))
        return false;
    memcpy(h->base_key, full, sizeof(h->base_key));
    return true;
}

void um_host_base_down(struct UmHost *h)
{
    ui_canvas_copy(&h->canvas, &h->base);
}

TbBool um_host_glass_begin(struct UmHost *h, const char *key)
{
    char full[sizeof(h->glass_key)];
    snprintf(full, sizeof(full), "%dx%d %d|%s", h->canvas.w, h->canvas.h, (int)um_host_flat(), key);
    if ((h->glass.px != NULL) && (h->glass.w == h->canvas.w) && (h->glass.h == h->canvas.h) && (strcmp(full, h->glass_key) == 0))
        return false;
    if (!ui_canvas_size(&h->glass, h->canvas.w, h->canvas.h))
        return false;
    memcpy(h->glass_key, full, sizeof(h->glass_key));
    return true;
}

void um_host_glass_down(struct UmHost *h)
{
    ui_canvas_copy(&h->base, &h->glass);
}

uint32_t um_hash(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    uint32_t h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)buf; *p; p++)
        h = (h ^ *p) * 16777619u;
    return h;
}

void um_part(struct UmPart *parts, int *n, float u, float m, float x, float y, float w, float h, float room, uint32_t hash)
{
    if (*n >= UM_PARTS)
        return;
    struct UmPart *p = &parts[(*n)++];
    p->x0 = (int)floorf(m + (x - room) * u) - 2;
    p->y0 = (int)floorf(m + (y - room) * u) - 2;
    p->x1 = (int)ceilf(m + (x + w + room) * u) + 2;
    p->y1 = (int)ceilf(m + (y + h + room) * u) + 2;
    p->hash = hash;
}

static void union_rect(int *d, const struct UmPart *p)
{
    if (d[2] <= d[0])
    {
        d[0] = p->x0;
        d[1] = p->y0;
        d[2] = p->x1;
        d[3] = p->y1;
        return;
    }
    d[0] = min(d[0], p->x0);
    d[1] = min(d[1], p->y0);
    d[2] = max(d[2], p->x1);
    d[3] = max(d[3], p->y1);
}

static TbBool part_equal(const struct UmPart *o, const struct UmPart *p)
{
    return o->hash == p->hash && o->x0 == p->x0 && o->y0 == p->y0 && o->x1 == p->x1 && o->y1 == p->y1;
}

TbBool um_host_parts(struct UmHost *h, const struct UmPart *parts, int n, TbBool full)
{
    struct UiCanvas *c = &h->canvas;
    if (!c->px || !h->base.px || h->base.w != c->w || h->base.h != c->h)
        return false;
    n = min(n, UM_PARTS);
    int d[4] = {0, 0, 0, 0};
    if (full || (n != h->nparts))
    {
        d[2] = c->w;
        d[3] = c->h;
    } else
    {
        for (int i = 0; i < n; i++)
        {
            const struct UmPart *o = &h->parts[i], *p = &parts[i];
            if (part_equal(o, p))
                continue;
            union_rect(d, o);
            union_rect(d, p);
        }
    }
    memcpy(h->parts, parts, sizeof(struct UmPart) * (size_t)n);
    h->nparts = n;
    d[0] = max(0, d[0]);
    d[1] = max(0, d[1]);
    d[2] = min(c->w, d[2]);
    d[3] = min(c->h, d[3]);
    if ((d[2] <= d[0]) || (d[3] <= d[1]))
        return false;
    /* the base under it, then the live part painted in it only */
    for (int y = d[1]; y < d[3]; y++)
    {
        const size_t pos = ((size_t)y * c->w + d[0]) * 4;
        const size_t size = (size_t)(d[2] - d[0]) * 4;
        memcpy(c->px + pos, h->base.px + pos, size);
    }
    ui_canvas_clip(c, d[0], d[1], d[2], d[3]);
    memcpy(h->dirty, d, sizeof(d));
    return true;
}

/* Merge intersecting boxes before painting. Restart after a merge because
 * its expanded bounds may now intersect a previous region. A pixel covered
 * twice would receive a glow or translucent fill twice. */
static int add_region(struct UmRegions *regions, int count, struct UmPart p)
{
    for (int i = 0; i < count; ) {
        const int *d = regions->box[i];
        if (p.x1 <= d[0] || p.x0 >= d[2] || p.y1 <= d[1] || p.y0 >= d[3]) {
            ++i;
            continue;
        }
        p.x0 = min(p.x0, d[0]);
        p.y0 = min(p.y0, d[1]);
        p.x1 = max(p.x1, d[2]);
        p.y1 = max(p.y1, d[3]);
        if (i != --count)
            memcpy(regions->box[i], regions->box[count], sizeof(regions->box[i]));
        i = 0;
    }
    if (count == UmMaxRegions) return -1;
    int *r = regions->box[count];
    r[0] = p.x0;
    r[1] = p.y0;
    r[2] = p.x1;
    r[3] = p.y1;
    return count + 1;
}

int um_host_overlay_parts(struct UmHost *h, const struct UmPart *parts, int n, TbBool full, struct UmRegions *regions)
{
    struct UiCanvas *c = &h->canvas;
    if (!c->px) return 0;
    n = min(n, UM_PARTS);
    int count = 0;
    int d[4] = {0};
    if (full) {
        d[2] = c->w;
        d[3] = c->h;
        count = -1;
    } else {
        /* A popup can insert or remove controls in the middle. An unchanged
         * suffix keeps its z order and will also be repainted where it overlaps. */
        int old_end = h->nparts, new_end = n;
        if (old_end != new_end) {
            while (old_end && new_end && part_equal(&h->parts[old_end-1], &parts[new_end-1])) {
                --old_end;
                --new_end;
            }
        }
        for (int i = 0; i < max(old_end, new_end); ++i) {
            if (i < old_end && i < new_end && part_equal(&h->parts[i], &parts[i])) continue;
            for (int k = 0; k < 2; ++k) {
                if (i >= (k ? new_end : old_end)) continue;
                struct UmPart b = k ? parts[i] : h->parts[i];
                b.x0 = max(0, b.x0);
                b.y0 = max(0, b.y0);
                b.x1 = min(c->w, b.x1);
                b.y1 = min(c->h, b.y1);
                if (b.x1 <= b.x0 || b.y1 <= b.y0) continue;
                union_rect(d, &b);
                if (count >= 0) count = add_region(regions, count, b);
            }
        }
    }
    memcpy(h->parts, parts, sizeof(*parts) * (size_t)n);
    h->nparts = n;
    if (!count) return 0;
    if (count < 0) {
        memcpy(regions->box[0], d, sizeof(d));
        count = 1;
    }
    memcpy(h->dirty, d, sizeof(d));
    for (int i = 0; !full && i < count; ++i) {
        const int *r = regions->box[i];
        for (int y = r[1]; y < r[3]; ++y)
            memset(c->px + ((size_t)y * c->w + r[0]) * 4, 0, (size_t)(r[2]-r[0]) * 4);
    }
    return count;
}

void um_host_parts_end(struct UmHost *h)
{
    ui_canvas_unclip(&h->canvas);
}

void um_host_painted(struct UmHost *h, unsigned long started_ms)
{
    h->gen++;
    if (h->gen == 0)
        h->gen = 1;
    h->idx_stale = true;
    if (h->nparts == 0)
    {
        h->dirty[0] = h->dirty[1] = 0;
        h->dirty[2] = h->canvas.w;
        h->dirty[3] = h->canvas.h;
    }
    h->paints++;
    /* Some older panels pass the completion time. Measure all cache misses from begin. */
    (void)started_ms;
    const int64_t elapsed = get_time_tick_ns() - h->paint_started_ns;
    h->paint_ms = (unsigned long)((elapsed + 500000) / 1000000);
    static int timing = -1;
    if (timing < 0)
        timing = getenv("KFX_UI_PAINT_TIMING") != NULL;
    if (timing)
        SYNCLOG("UI paint: %s %dx%d dirty %dx%d %.3f ms", h->name ? h->name : "window",
            h->canvas.w, h->canvas.h, h->dirty[2]-h->dirty[0], h->dirty[3]-h->dirty[1], (double)elapsed / 1e6);
    if (um_dumping() && (h->canvas.px != NULL))
    {
        char path[640];
        snprintf(path, sizeof(path), "%s/%s_%lu.rgba", um_dump_dir, (h->name != NULL) ? h->name : "window", h->paints);
        FILE *f = fopen(path, "wb");
        if (f != NULL)
        {
            const int32_t wh[2] = {h->canvas.w, h->canvas.h};
            fwrite(wh, sizeof(wh), 1, f);
            fwrite(h->canvas.px, 4, (size_t)h->canvas.w * (size_t)h->canvas.h, f);
            fclose(f);
        }
        h->shown_x = h->shown_y = -99999;
    }
}

void um_host_show(struct UmHost *h, int x, int y)
{
    struct UiCanvas *c = &h->canvas;
    if (c->px == NULL)
        return;
    if (um_dumping())
    {
        /* (logged again each second while it stays shown, with the clock as the menu tests' screenshots name it:
         *  a tool can tell which canvases were on screen at a screenshot) */
        const unsigned long now = (unsigned long)LbTimerClock();
        if ((x != h->shown_x) || (y != h->shown_y) || (now - h->shown_ms >= 1000))
        {
            SYNCLOG("UI paint: %s_%lu shown at %d,%d (%dx%d) on %dx%d, t=%lu", (h->name != NULL) ? h->name : "window", h->paints,
                x, y, c->w, c->h, (int)MyScreenWidth, (int)MyScreenHeight, now % 100000);
            h->shown_ms = now;
        }
        h->shown_x = x;
        h->shown_y = y;
        return;
    }
    if (!um_host_flat())
    {
        RendererSubmitUIImage(h->slot, x, y, c->w, c->h, c->px, h->gen);
        return;
    }
    const size_t need = (size_t)c->w * (size_t)c->h;
    if ((h->idx == NULL) || (h->idx_cap < need))
    {
        unsigned char *idx = (unsigned char *)malloc(need);
        if (idx == NULL)
            return;
        free(h->idx);
        h->idx = idx;
        h->idx_cap = need;
        h->idx_stale = true;
        h->dirty[0] = h->dirty[1] = 0; /* (a new buffer: all of it) */
        h->dirty[2] = c->w;
        h->dirty[3] = c->h;
    }
    if ((lbDisplay.WScreen == NULL) || (lbDisplay.GraphicsScreenWidth <= 0))
        return;
    ui_canvas_blit_8bit(c, h->idx, h->idx_stale ? h->dirty : NULL, lbDisplay.WScreen, (int)lbDisplay.GraphicsScreenWidth,
        (int)min((long)MyScreenWidth, lbDisplay.GraphicsScreenWidth), (int)min((long)MyScreenHeight, lbDisplay.GraphicsScreenHeight), x, y);
    h->idx_stale = false;
}

TbBool um_host_show_sized(struct UmHost *h, int x, int y, int dw, int dh)
{
    struct UiCanvas *c = &h->canvas;
    if ((c->px == NULL) || um_host_flat() || um_dumping())
        return false;
    return RendererSubmitUIImageSized(h->slot, x, y, c->w, c->h, c->px, h->gen, dw, dh);
}

void um_host_forget(struct UmHost *h)
{
    ui_canvas_free(&h->canvas);
    ui_canvas_free(&h->base);
    h->base_key[0] = '\0';
    ui_canvas_free(&h->glass);
    h->glass_key[0] = '\0';
    h->nparts = 0;
    free(h->idx);
    h->idx = NULL;
    h->idx_cap = 0;
    h->key[0] = '\0';
}
