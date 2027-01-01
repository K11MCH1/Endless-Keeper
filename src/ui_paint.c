/******************************************************************************/
// Endless Keeper - true-colour painting for windows
/******************************************************************************/
/** @file ui_paint.c
 *     True-colour painting for windows on the CPU: boxes, shadows, glows, lines, pictures, TrueType text.
 * @par Purpose:
 *     The user, 2026-11-25, of the Keeper panel: "more modern to today's standards", then "Option B and do it in the
 *     style of the new Launcher design" (true colour on OpenGL/Vulkan, a cleaner palette version in software), and
 *     "Please do the same to the Library panel". See ui_paint.h. Shapes are drawn by their distance to each pixel's
 *     middle, so their edges are smooth at any size; text is stb_truetype's, its glyphs kept in a small cache.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "ui_paint.h"
#ifdef KFX_ANDROID
#include <android/font.h>
#include <android/font_matcher.h>
#endif
#include <math.h>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bflib_basics.h"
#include "bflib_sprfnt.h"
#include "bflib_sprite.h"
#include "config.h"
#include "config_keeperfx.h"
#include "frontend.h"
#include "front_simple.h"
#include "globals.h"
#include "../deps/stb_truetype/stb_truetype.h"
#include "post_inc.h"

/******************************************************************************/
/* The canvas */

TbBool ui_canvas_size(struct UiCanvas *c, int w, int h)
{
    if (!ui_canvas_size_raw(c, w, h))
        return false;
    ui_canvas_clear(c);
    return true;
}

TbBool ui_canvas_size_raw(struct UiCanvas *c, int w, int h)
{
    if ((w <= 0) || (h <= 0) || (size_t)w > (size_t)PTRDIFF_MAX / 4 / (size_t)h)
        return false;
    if ((c->px == NULL) || ((size_t)c->w * (size_t)c->h < (size_t)w * (size_t)h))
    {
        unsigned char *px = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
        if (px == NULL)
            return false;
        free(c->px);
        c->px = px;
    }
    c->w = w;
    c->h = h;
    ui_canvas_unclip(c);
    return true;
}

void ui_canvas_free(struct UiCanvas *c)
{
    free(c->px);
    memset(c, 0, sizeof(*c));
}

void ui_canvas_clear(struct UiCanvas *c)
{
    if (c->px != NULL)
        memset(c->px, 0, (size_t)c->w * (size_t)c->h * 4);
}

void ui_canvas_copy(struct UiCanvas *dst, const struct UiCanvas *src)
{
    if ((dst->px == NULL) || (src->px == NULL) || (dst->w != src->w) || (dst->h != src->h))
        return;
    memcpy(dst->px, src->px, (size_t)src->w * (size_t)src->h * 4);
}

void ui_canvas_clip(struct UiCanvas *c, int x0, int y0, int x1, int y1)
{
    c->clip_x0 = max(0, x0);
    c->clip_y0 = max(0, y0);
    c->clip_x1 = min(c->w, x1);
    c->clip_y1 = min(c->h, y1);
}

void ui_canvas_unclip(struct UiCanvas *c)
{
    c->clip_x0 = 0;
    c->clip_y0 = 0;
    c->clip_x1 = c->w;
    c->clip_y1 = c->h;
}

static inline float clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

/** Lays a straight-alpha colour over a pixel at `cov` coverage. */
static inline void blend(unsigned char *p, UiColour col, float cov)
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

/** A pixel covered by a straight-alpha colour at alpha `a` (0-255), integer blending; `light`: added light. */
static inline void blend_a(unsigned char *p, UiColour col, unsigned a, TbBool light)
{
    if (a == 0)
        return;
    const unsigned r = (col >> 16) & 0xFF, g = (col >> 8) & 0xFF, b = col & 0xFF;
    if (light)
    {
        const unsigned nr = p[0] + (r * a + 127) / 255, ng = p[1] + (g * a + 127) / 255, nb = p[2] + (b * a + 127) / 255;
        p[0] = (unsigned char)min(nr, 255u);
        p[1] = (unsigned char)min(ng, 255u);
        p[2] = (unsigned char)min(nb, 255u);
        return;
    }
    const unsigned ia = 255 - a;
    p[0] = (unsigned char)((r * a + p[0] * ia + 127) / 255);
    p[1] = (unsigned char)((g * a + p[1] * ia + 127) / 255);
    p[2] = (unsigned char)((b * a + p[2] * ia + 127) / 255);
    p[3] = (unsigned char)((a * 255 + p[3] * ia + 127) / 255);
}

/** Adds light (straight-alpha colour, `cov`): the colour channels grow, how see-through it is stays. */
static inline void add_light(unsigned char *p, UiColour col, float cov)
{
    const float k = (float)(col >> 24) * cov / 255.0f;
    if (k <= 0.0f)
        return;
    const int r = p[0] + (int)((float)((col >> 16) & 0xFF) * k + 0.5f);
    const int g = p[1] + (int)((float)((col >> 8) & 0xFF) * k + 0.5f);
    const int b = p[2] + (int)((float)(col & 0xFF) * k + 0.5f);
    p[0] = (unsigned char)min(r, 255);
    p[1] = (unsigned char)min(g, 255);
    p[2] = (unsigned char)min(b, 255);
}

static UiColour mix(UiColour a, UiColour b, float t)
{
    UiColour out = 0;
    for (int sh = 0; sh < 32; sh += 8)
    {
        const float va = (float)((a >> sh) & 0xFF), vb = (float)((b >> sh) & 0xFF);
        out |= ((UiColour)(va + (vb - va) * t + 0.5f) & 0xFF) << sh;
    }
    return out;
}

/** A rounded box's distance from a point (negative inside). */
struct RRect {
    float cx, cy, hw, hh, r;
};

static struct RRect rrect(float x0, float y0, float x1, float y1, float radius)
{
    struct RRect b;
    b.cx = (x0 + x1) * 0.5f;
    b.cy = (y0 + y1) * 0.5f;
    b.hw = fabsf(x1 - x0) * 0.5f;
    b.hh = fabsf(y1 - y0) * 0.5f;
    b.r = max(0.0f, min(radius, min(b.hw, b.hh)));
    return b;
}

static inline float rrect_sd(const struct RRect *b, float px, float py)
{
    const float qx = fabsf(px - b->cx) - (b->hw - b->r), qy = fabsf(py - b->cy) - (b->hh - b->r);
    const float mx = (qx > 0.0f) ? qx : 0.0f, my = (qy > 0.0f) ? qy : 0.0f;
    const float in = (qx > qy) ? qx : qy;
    return sqrtf(mx * mx + my * my) + ((in < 0.0f) ? in : 0.0f) - b->r;
}

/** True when the pixel's middle lies at least `inset` inside the box (its corners counted as round). */
static inline TbBool rrect_deep(const struct RRect *b, float px, float py, float inset)
{
    const float dx = fabsf(px - b->cx), dy = fabsf(py - b->cy);
    if ((dx <= b->hw - inset) && (dy <= b->hh - b->r - inset))
        return true;
    if ((dx <= b->hw - b->r - inset) && (dy <= b->hh - inset))
        return true;
    return false;
}

/** The pixels of row `py` lying at least `inset` inside the box (as rrect_deep): [*xa, *xb). False: none. */
static TbBool rrect_deep_span(const struct RRect *b, float py, float inset, int *xa, int *xb)
{
    const float dy = fabsf(py - b->cy);
    float half;
    if (dy <= b->hh - b->r - inset)
        half = b->hw - inset;
    else if (dy <= b->hh - inset)
        half = b->hw - b->r - inset;
    else
        return false;
    if (half <= 0.0f)
        return false;
    /* pixel middles px + 0.5 within [cx - half, cx + half] */
    *xa = (int)ceilf(b->cx - half - 0.5f);
    *xb = (int)floorf(b->cx + half - 0.5f) + 1;
    return (*xb > *xa);
}

/** A run of pixels covered fully by one straight-alpha colour (integer blending). */
static void blend_run(unsigned char *p, int n, UiColour col)
{
    const unsigned a = col >> 24;
    if (a == 0)
        return;
    const unsigned r = ((col >> 16) & 0xFF) * a, g = ((col >> 8) & 0xFF) * a, bl = (col & 0xFF) * a, ia = 255 - a;
    if (a == 255)
    {
#if defined(__SSE2__)
        const __m128i pixel = _mm_set1_epi32((int)(0xff000000u | ((col & 255) << 16) |
            (col & 0xff00) | ((col >> 16) & 255)));
        for (; n >= 4; n -= 4, p += 16)
            _mm_storeu_si128((__m128i *)p, pixel);
#endif
        for (int i = 0; i < n; i++, p += 4)
        {
            p[0] = (unsigned char)((col >> 16) & 0xFF);
            p[1] = (unsigned char)((col >> 8) & 0xFF);
            p[2] = (unsigned char)(col & 0xFF);
            p[3] = 255;
        }
        return;
    }
#if defined(__SSE2__)
    /* Four RGBA pixels per iteration. For 0 <= x <= 255*255,
       ((x + 128) * 257) >> 16 equals the rounded division (x + 127) / 255.
       The largest weighted sum plus the bias still fits an unsigned word. */
    if (n >= 4)
    {
        const __m128i zero = _mm_setzero_si128();
        const __m128i rgba = _mm_setr_epi16((col >> 16) & 255, (col >> 8) & 255, col & 255, 255,
            (col >> 16) & 255, (col >> 8) & 255, col & 255, 255);
        const __m128i src = _mm_add_epi16(_mm_mullo_epi16(rgba, _mm_set1_epi16((short)a)), _mm_set1_epi16(128));
        const __m128i inv = _mm_set1_epi16((short)ia), scale = _mm_set1_epi16(257);
        for (; n >= 4; n -= 4, p += 16)
        {
            const __m128i pixels = _mm_loadu_si128((const __m128i *)p);
            const __m128i lo = _mm_add_epi16(src, _mm_mullo_epi16(_mm_unpacklo_epi8(pixels, zero), inv));
            const __m128i hi = _mm_add_epi16(src, _mm_mullo_epi16(_mm_unpackhi_epi8(pixels, zero), inv));
            _mm_storeu_si128((__m128i *)p, _mm_packus_epi16(_mm_mulhi_epu16(lo, scale), _mm_mulhi_epu16(hi, scale)));
        }
    }
#endif
    for (int i = 0; i < n; i++, p += 4)
    {
        p[0] = (unsigned char)((r + p[0] * ia + 127) / 255);
        p[1] = (unsigned char)((g + p[1] * ia + 127) / 255);
        p[2] = (unsigned char)((bl + p[2] * ia + 127) / 255);
        p[3] = (unsigned char)((a * 255 + p[3] * ia + 127) / 255);
    }
}

static void bounds(const struct UiCanvas *c, float x0, float y0, float x1, float y1, int *ix0, int *iy0, int *ix1, int *iy1)
{
    *ix0 = max(c->clip_x0, (int)floorf(x0));
    *iy0 = max(c->clip_y0, (int)floorf(y0));
    *ix1 = min(c->clip_x1, (int)ceilf(x1));
    *iy1 = min(c->clip_y1, (int)ceilf(y1));
}

struct FillRows {
    const struct UiCanvas *canvas;
    struct RRect box;
    float x0, y0, x1, y1;
    UiColour c0, c1;
    int left, right, top;
    TbBool horizontal, repeat;
};

static void fill_rows(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    (void)thread;
    const struct FillRows *f = args;
    const struct UiCanvas *c = f->canvas;
    const struct RRect b = f->box;
    const int ix0 = f->left, ix1 = f->right, iy0 = f->top + (int)start, iy1 = f->top + (int)end;
    const float x0 = f->x0, y0 = f->y0, x1 = f->x1, y1 = f->y1;
    const UiColour c0 = f->c0, c1 = f->c1;
    const TbBool horizontal = f->horizontal, repeat = f->repeat;
    const TbBool copy_ramp = horizontal && (c0 >> 24) == 255 && (c1 >> 24) == 255;
    int last_left = 0, last_right = 0;
    /* A repeated ramp must start with a fresh row inside each job. */
    for (int y = iy0; y < iy1; y++)
    {
        if (repeat && y > iy0)
        {
            const size_t stride = (size_t)c->w * 4;
            unsigned char *row = c->px + (size_t)y * stride + (size_t)ix0 * 4;
            memcpy(row, row - stride, (size_t)(ix1 - ix0) * 4);
            continue;
        }
        const float py = (float)y + 0.5f;
        const UiColour row = horizontal ? c0 : mix(c0, c1, clamp01((py - y0) / (y1 - y0)));
        unsigned char *p = c->px + ((size_t)y * (size_t)c->w + (size_t)ix0) * 4;
        int xa = 0, xb = 0;
        const TbBool span = (!horizontal || copy_ramp) && rrect_deep_span(&b, py, 1.0f, &xa, &xb);
        if (span)
        {
            xa = max(xa, ix0);
            xb = min(xb, ix1);
        }
        if (copy_ramp)
        {
            // Only the fully covered intersection of consecutive rows is
            // identical. Rounded and fractional edges still blend below.
            const int left = xa, right = xb;
            xa = max(xa, last_left);
            xb = min(xb, last_right);
            last_left = left;
            last_right = right;
        }
        for (int x = ix0; x < ix1; x++, p += 4)
        {
            if (span && (x == xa) && (xb > xa))
            {
                if (copy_ramp)
                    memcpy(p, p - (size_t)c->w * 4, (size_t)(xb - xa) * 4);
                else
                    blend_run(p, xb - xa, row);
                p += (size_t)(xb - xa - 1) * 4;
                x = xb - 1;
                continue;
            }
            const float px = (float)x + 0.5f;
            const UiColour col = horizontal ? mix(c0, c1, clamp01((px - x0) / (x1 - x0))) : row;
            const float cov = rrect_deep(&b, px, py, 1.0f) ? 1.0f : clamp01(0.5f - rrect_sd(&b, px, py));
            if (cov > 0.0f)
                blend(p, col, cov);
        }
    }
}

void ui_fill_rrect(struct UiCanvas *c, float x0, float y0, float x1, float y1, float radius, UiColour c0, UiColour c1,
    TbBool horizontal)
{
    if ((c->px == NULL) || (x1 <= x0) || (y1 <= y0))
        return;
    int ix0, iy0, ix1, iy1;
    bounds(c, x0, y0, x1, y1, &ix0, &iy0, &ix1, &iy1);
    if (ix0 >= ix1 || iy0 >= iy1)
        return;
    /* An opaque horizontal ramp on integer boundaries has identical rows even
       when clipped. Rounded edges and partial coverage still blend normally. */
    const TbBool opaque_box = radius == 0 && (c0 >> 24) == 255 && (c1 >> 24) == 255 &&
        x0 == floorf(x0) && x1 == floorf(x1) && y0 == floorf(y0) && y1 == floorf(y1);
    if (opaque_box && c0 == c1)
    {
        /* The map preview has thousands of small, solid colour runs. */
        for (int y = iy0; y < iy1; ++y)
            blend_run(c->px + ((size_t)y * c->w + ix0) * 4, ix1 - ix0, c0);
        return;
    }
    struct FillRows rows = {c, rrect(x0, y0, x1, y1, radius), x0, y0, x1, y1, c0, c1,
        ix0, ix1, iy0, horizontal, horizontal && opaque_box};
    const int w = ix1 - ix0, h = iy1 - iy0;
    /* Dispatch only large clipped areas. Small panels cost less on the
       caller, as do solid fills and whole-canvas memset. */
    if (c->parallel_for && (size_t)w * h >= 327680 && h >= 8)
        c->parallel_for(h, max(4, 32768 / w), fill_rows, &rows);
    else
        fill_rows(0, h, 0, &rows);
}

void ui_stroke_rrect(struct UiCanvas *c, float x0, float y0, float x1, float y1, float radius, float width, UiColour col)
{
    if ((c->px == NULL) || (x1 <= x0) || (y1 <= y0) || (width <= 0.0f))
        return;
    const struct RRect b = rrect(x0, y0, x1, y1, radius);
    int ix0, iy0, ix1, iy1;
    bounds(c, x0, y0, x1, y1, &ix0, &iy0, &ix1, &iy1);
    for (int y = iy0; y < iy1; y++)
    {
        const float py = (float)y + 0.5f;
        unsigned char *p = c->px + ((size_t)y * (size_t)c->w + (size_t)ix0) * 4;
        int xa = 0, xb = 0;
        const TbBool span = rrect_deep_span(&b, py, width + 1.5f, &xa, &xb);
        for (int x = ix0; x < ix1; x++, p += 4)
        {
            if (span && (x >= xa) && (x < xb))
            {
                p += (size_t)(xb - 1 - x) * 4;
                x = xb - 1;
                continue;
            }
            const float px = (float)x + 0.5f;
            const float d = rrect_sd(&b, px, py);
            const float cov = clamp01(0.5f - d) - clamp01(0.5f - (d + width));
            if (cov > 0.0f)
                blend(p, col, cov);
        }
    }
}

/* the shadow's and the halo's fall from the box's edge: 1 at it, 0 `spread` away */
static inline float falloff(float d, float spread)
{
    if (d <= 0.0f)
        return 1.0f;
    if (d >= spread)
        return 0.0f;
    const float t = 1.0f - d / spread;
    return t * t * t;
}

/* Above and below the straight edges, alpha is constant across a row.
   A shadow uses source-over. A glow adds colour without changing alpha. */
static void soft_run(unsigned char *p, int n, UiColour col, unsigned a, TbBool light)
{
    if (!a)
        return;
    if (!light)
    {
        blend_run(p, n, (col & 0x00ffffffu) | (a << 24));
        return;
    }
#if defined(__SSE2__)
    const unsigned r = (((col >> 16) & 255) * a + 127) / 255;
    const unsigned g = (((col >> 8) & 255) * a + 127) / 255;
    const unsigned b = ((col & 255) * a + 127) / 255;
    const __m128i rgb = _mm_set1_epi32((int)(r | (g << 8) | (b << 16)));
    for (; n >= 4; n -= 4, p += 16)
    {
        const __m128i old = _mm_loadu_si128((const __m128i *)p);
        _mm_storeu_si128((__m128i *)p, _mm_adds_epu8(old, rgb));
    }
#endif
    for (; n > 0; --n, p += 4)
        blend_a(p, col, a, true);
}

static void soft_rrect(struct UiCanvas *c, float x0, float y0, float x1, float y1, float radius, float spread, float dy,
    UiColour col, TbBool light)
{
    if ((c->px == NULL) || (x1 <= x0) || (y1 <= y0) || (spread <= 0.0f))
        return;
    const struct RRect box = rrect(x0, y0, x1, y1, radius);
    const struct RRect cast = rrect(x0, y0 + dy, x1, y1 + dy, radius);
    int ix0, iy0, ix1, iy1;
    bounds(c, x0 - spread, y0 - spread + min(dy, 0.0f), x1 + spread, y1 + spread + max(dy, 0.0f), &ix0, &iy0, &ix1, &iy1);
    if ((ix1 <= ix0) || (iy1 <= iy0))
        return;
    const float ca = (float)(col >> 24);
    /* the side bands' strength by column: the box and its cast share their x */
    unsigned char local[512];
    const size_t columns = (size_t)(ix1 - ix0);
    unsigned char *colf = columns <= sizeof(local) ? local : malloc(columns);
    if (colf == NULL)
        return;
    for (int x = ix0; x < ix1; x++)
    {
        const float d = fabsf((float)x + 0.5f - box.cx) - box.hw;
        colf[x - ix0] = (unsigned char)(ca * falloff(d, spread) * clamp01(d + 0.5f) + 0.5f);
    }
    /* the straight zone across the top and bottom: columns whose middles lie within hw - r of the middle */
    const float sh = box.hw - box.r;
    const int sx0 = max(ix0, (int)ceilf(box.cx - sh - 0.5f)), sx1 = min(ix1, (int)floorf(box.cx + sh - 0.5f) + 1);
    for (int y = iy0; y < iy1; y++)
    {
        const float py = (float)y + 0.5f;
        const float qyc = fabsf(py - cast.cy) - (cast.hh - cast.r), qyb = fabsf(py - box.cy) - (box.hh - box.r);
        unsigned char *row = c->px + (size_t)y * (size_t)c->w * 4;
        int xa = 0, xb = 0;
        const TbBool deep = rrect_deep_span(&box, py, 1.0f, &xa, &xb);
        int done0 = ix0, done1 = ix0; /* columns handled by a fast way in this row */
        if ((qyc <= 0.0f) && (qyb <= 0.0f))
        {
            /* a side-band row of both: strength by column (inside the box nothing) */
            for (int x = ix0; x < ix1; x++)
            {
                if (deep && (x >= xa) && (x < xb))
                {
                    x = xb - 1;
                    continue;
                }
                blend_a(row + (size_t)x * 4, col, colf[x - ix0], light);
            }
            continue;
        }
        if ((qyc > 0.0f) && (qyb > 0.0f) && (sx1 > sx0))
        {
            /* above or below the box (and its cast): one strength for the straight zone's run */
            const float dc = fabsf(py - cast.cy) - cast.hh, db = fabsf(py - box.cy) - box.hh;
            const unsigned a = (unsigned)(ca * falloff(dc, spread) * clamp01(db + 0.5f) + 0.5f);
            soft_run(row + (size_t)sx0 * 4, sx1 - sx0, col, a, light);
            done0 = sx0;
            done1 = sx1;
        }
        /* the rest of the row: the exact way (corners; rows the box and its cast see differently) */
        for (int x = ix0; x < ix1; x++)
        {
            if ((x >= done0) && (x < done1))
            {
                x = done1 - 1;
                continue;
            }
            if (deep && (x >= xa) && (x < xb))
            {
                x = xb - 1;
                continue;
            }
            const float px = (float)x + 0.5f;
            const float d = rrect_sd(&cast, px, py);
            float outside = 1.0f;
            if ((fabsf(px - box.cx) < box.hw + 1.0f) && (fabsf(py - box.cy) < box.hh + 1.0f))
                outside = clamp01(((dy == 0.0f) ? d : rrect_sd(&box, px, py)) + 0.5f);
            blend_a(row + (size_t)x * 4, col, (unsigned)(ca * falloff(d, spread) * outside + 0.5f), light);
        }
    }
    if (colf != local)
        free(colf);
}

void ui_shadow_rrect(struct UiCanvas *c, float x0, float y0, float x1, float y1, float radius, float spread, float dy,
    UiColour col)
{
    soft_rrect(c, x0, y0, x1, y1, radius, spread, dy, col, false);
}

void ui_glow_rrect(struct UiCanvas *c, float x0, float y0, float x1, float y1, float radius, float spread, UiColour col)
{
    soft_rrect(c, x0, y0, x1, y1, radius, spread, 0.0f, col, true);
}

void ui_line_fade(struct UiCanvas *c, float x0, float y, float x1, float thickness, UiColour col)
{
    if ((c->px == NULL) || (x1 <= x0) || (thickness <= 0.0f))
        return;
    const float fade = (x1 - x0) * 0.12f;
    int ix0, iy0, ix1, iy1;
    bounds(c, x0, y, x1, y + thickness, &ix0, &iy0, &ix1, &iy1);
    for (int py = iy0; py < iy1; py++)
    {
        const float vcov = clamp01(min((float)py + 1.0f, y + thickness) - max((float)py, y));
        unsigned char *p = c->px + ((size_t)py * (size_t)c->w + (size_t)ix0) * 4;
        for (int px = ix0; px < ix1; px++, p += 4)
        {
            const float m = (float)px + 0.5f;
            const float hcov = clamp01(min(m - x0, x1 - m) / max(fade, 1.0f));
            blend(p, col, vcov * hcov);
        }
    }
}

/* Sample the same nearest pixel as floor((px-x)*sw/w). Keep the quotient
   and the remainder across a row so a clipped image needs one division at
   the left edge instead of one 64-bit division per destination pixel. */
static void image_blit(struct UiCanvas *c, int x, int y, int w, int h, const unsigned char *rgba,
    int sw, int sh, float radius, float gain)
{
    if (!c->px || !rgba || w <= 0 || h <= 0 || sw <= 0 || sh <= 0 ||
        (size_t)sw > (size_t)PTRDIFF_MAX / 4 / (size_t)sh)
        return;
    const int64_t right = (int64_t)x + w, bottom = (int64_t)y + h;
    const int ix0 = max(c->clip_x0, x), iy0 = max(c->clip_y0, y);
    const int ix1 = (int)min(c->clip_x1, right), iy1 = (int)min(c->clip_y1, bottom);
    if (ix0 >= ix1 || iy0 >= iy1)
        return;
    const struct RRect b = rrect((float)x, (float)y, (float)right, (float)bottom, radius);
    const uint64_t first = (uint64_t)(ix0 - x) * sw;
    const unsigned sx0 = (unsigned)(first / (unsigned)w), rem0 = (unsigned)(first % (unsigned)w);
    const unsigned step = sw / w, extra = sw % w;
    unsigned char lit[256];
    if (gain != 1.0f)
    {
        gain = gain > 0.0f ? min(gain, 255.0f) : 0.0f;
        for (int i = 0; i < 256; ++i)
            lit[i] = (unsigned char)min(255, (int)((float)i * gain + 0.5f));
    }
    for (int py = iy0; py < iy1; ++py)
    {
        const size_t sy = (size_t)(((int64_t)(py - y) * sh) / h);
        const unsigned char *row = rgba + sy * sw * 4;
        unsigned char *p = c->px + ((size_t)py * c->w + ix0) * 4;
        unsigned sx = sx0, rem = rem0;
        for (int px = ix0; px < ix1; ++px, p += 4)
        {
            const unsigned char *s = row + (size_t)sx * 4;
            rem += extra;
            sx += step + (rem >= (unsigned)w);
            if (rem >= (unsigned)w)
                rem -= (unsigned)w;
            const unsigned a = s[3];
            if (a == 0)
                continue;
            const float fx = (float)px + 0.5f, fy = (float)py + 0.5f;
            if (radius > 0.0f && !rrect_deep(&b, fx, fy, 1.0f))
            {
                blend(p, UIC(s[0], s[1], s[2], a), clamp01(0.5f - rrect_sd(&b, fx, fy)));
                continue;
            }
            const unsigned r = gain == 1.0f ? s[0] : lit[s[0]];
            const unsigned g = gain == 1.0f ? s[1] : lit[s[1]];
            const unsigned blue = gain == 1.0f ? s[2] : lit[s[2]];
            if (a == 255)
            {
                p[0] = r;
                p[1] = g;
                p[2] = blue;
                p[3] = 255;
            }
            else
                blend_a(p, UIC(r, g, blue, a), a, false);
        }
    }
}

void ui_image(struct UiCanvas *c, int x, int y, int w, int h, const unsigned char *rgba, int sw, int sh, float radius)
{
    image_blit(c, x, y, w, h, rgba, sw, sh, radius, 1.0f);
}

void ui_image_gain(struct UiCanvas *c, int x, int y, int w, int h, const unsigned char *rgba, int sw, int sh, float gain)
{
    image_blit(c, x, y, w, h, rgba, sw, sh, 0.0f, gain);
}

void ui_fill_path(struct UiCanvas *c, const float *xy, const int *counts, int n, UiColour col)
{
    if ((c->px == NULL) || (xy == NULL) || (counts == NULL) || (n <= 0))
        return;
    int total = 0;
    float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
    for (int i = 0; i < n; i++)
        total += counts[i];
    for (int i = 0; i < total; i++)
    {
        bx0 = min(bx0, xy[i * 2]);
        bx1 = max(bx1, xy[i * 2]);
        by0 = min(by0, xy[i * 2 + 1]);
        by1 = max(by1, xy[i * 2 + 1]);
    }
    const int x0 = max(c->clip_x0, (int)floorf(bx0)), x1 = min(c->clip_x1, (int)ceilf(bx1) + 1);
    const int y0 = max(c->clip_y0, (int)floorf(by0)), y1 = min(c->clip_y1, (int)ceilf(by1) + 1);
    if ((x1 <= x0) || (y1 <= y0) || (total > 512))
        return;
    /* four rows of samples a pixel; on each, the spans between crossings (even-odd) add their exact width */
    float *acc = (float *)calloc((size_t)(x1 - x0 + 2), sizeof(float));
    float xs[512];
    if (acc == NULL)
        return;
    const unsigned ca = col >> 24;
    for (int y = y0; y < y1; y++)
    {
        memset(acc, 0, sizeof(float) * (size_t)(x1 - x0 + 2));
        for (int s = 0; s < 4; s++)
        {
            const float sy = (float)y + ((float)s + 0.5f) * 0.25f;
            int nx = 0, first = 0;
            for (int k = 0; k < n; k++)
            {
                for (int i = 0; i < counts[k]; i++)
                {
                    const float *a = xy + (size_t)(first + i) * 2;
                    const float *b = xy + (size_t)(first + (i + 1) % counts[k]) * 2;
                    if (((a[1] <= sy) && (b[1] > sy)) || ((b[1] <= sy) && (a[1] > sy)))
                        if (nx < 512)
                            xs[nx++] = a[0] + (sy - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
                }
                first += counts[k];
            }
            for (int i = 1; i < nx; i++) /* (a few crossings: insertion sort) */
            {
                const float v = xs[i];
                int j = i - 1;
                while ((j >= 0) && (xs[j] > v))
                {
                    xs[j + 1] = xs[j];
                    j--;
                }
                xs[j + 1] = v;
            }
            for (int i = 0; i + 1 < nx; i += 2)
            {
                const float sa = max(xs[i], (float)x0), sb = min(xs[i + 1], (float)x1);
                if (sb <= sa)
                    continue;
                const int ia = (int)floorf(sa), ib = (int)floorf(sb);
                if (ia == ib)
                {
                    acc[ia - x0] += sb - sa;
                    continue;
                }
                acc[ia - x0] += (float)(ia + 1) - sa;
                for (int x = ia + 1; x < ib; x++)
                    acc[x - x0] += 1.0f;
                if (ib < x1)
                    acc[ib - x0] += sb - (float)ib;
            }
        }
        unsigned char *row = c->px + ((size_t)y * (size_t)c->w) * 4;
        for (int x = x0; x < x1; x++)
        {
            const float cov = acc[x - x0] * 0.25f;
            if (cov <= 0.002f)
                continue;
            blend_a(row + (size_t)x * 4, col, (unsigned)(min(cov, 1.0f) * (float)ca + 0.5f), false);
        }
    }
    free(acc);
}

void ui_hollow_circle(struct UiCanvas *c, float cx, float cy, float r, float band)
{
    if ((c->px == NULL) || (r <= 1.0f))
        return;
    band = max(band, 1.0f);
    const int x0 = max(c->clip_x0, (int)floorf(cx - r - 1.0f)), x1 = min(c->clip_x1, (int)ceilf(cx + r + 2.0f));
    const int y0 = max(c->clip_y0, (int)floorf(cy - r - 1.0f)), y1 = min(c->clip_y1, (int)ceilf(cy + r + 2.0f));
    const float lip = max(1.0f, band * 0.18f);
    for (int y = y0; y < y1; y++)
    {
        unsigned char *row = c->px + ((size_t)y * (size_t)c->w) * 4;
        const float dy = (float)y + 0.5f - cy;
        for (int x = x0; x < x1; x++)
        {
            const float dx = (float)x + 0.5f - cx;
            const float d = sqrtf(dx * dx + dy * dy);
            const float in = r - d; /* how far inside the rim */
            if (in <= -1.0f)
                continue;
            const float edge = (in >= 0.0f) ? 1.0f : 1.0f + in; /* (the rim smooth) */
            /* the ground: darker inside; the shade: deepest at the rim's top, fading in `band` and towards its foot */
            const float up = (d > 0.0f) ? -dy / d : 0.0f; /* 1 at the top, -1 at the foot */
            const float depth = max(0.0f, 1.0f - max(in, 0.0f) / band);
            const float shade = depth * depth * (0.55f + 0.45f * up);
            const float a = (0.30f + 0.62f * shade) * edge;
            unsigned char *p = row + (size_t)x * 4;
            blend_a(p, UIC(0, 0, 0, 255), (unsigned)(min(a, 1.0f) * 255.0f + 0.5f), false);
            /* the light lip: the rim's lower half, a thin line just inside it */
            if ((up < -0.15f) && (in > -1.0f) && (in < lip + 1.0f))
            {
                const float l = (in < 0.0f) ? 1.0f + in : ((in > lip) ? 1.0f - (in - lip) : 1.0f);
                const float k = l * min(1.0f, (-up - 0.15f) * 2.0f);
                if (k > 0.0f)
                    blend_a(p, UIC(255, 214, 170, 255), (unsigned)(k * 46.0f + 0.5f), false);
            }
        }
    }
}

void ui_sprite_rgba(const struct TbSprite *spr, const unsigned char *pal6, unsigned char *out)
{
    if ((spr == NULL) || (out == NULL) || (spr->Data == NULL))
        return;
    const int w = spr->SWidth, h = spr->SHeight;
    unsigned char *idx = (unsigned char *)malloc((size_t)w * (size_t)h);
    if (idx == NULL)
        return;
    LbSpriteDecode(idx, w, spr->Data, w, h); /* (0: see-through; a real index 0 comes as 1) */
    for (int i = 0; i < w * h; i++)
    {
        unsigned char *o = out + (size_t)i * 4;
        const unsigned char k = idx[i];
        if ((k == 0) || (pal6 == NULL))
        {
            o[0] = o[1] = o[2] = o[3] = 0;
            continue;
        }
        o[0] = (unsigned char)((pal6[k * 3 + 0] << 2) | (pal6[k * 3 + 0] >> 4));
        o[1] = (unsigned char)((pal6[k * 3 + 1] << 2) | (pal6[k * 3 + 1] >> 4));
        o[2] = (unsigned char)((pal6[k * 3 + 2] << 2) | (pal6[k * 3 + 2] >> 4));
        o[3] = 255;
    }
    free(idx);
}

/******************************************************************************/
/* Fonts */

struct UiAdvance {
    uint32_t cp;
    int glyph, advance;
};

struct UiKern {
    uint32_t left, right;
    int advance;
};

struct UiFace {
    stbtt_fontinfo info;
    unsigned char *data;
    int state;          /* 0: not tried, 1: loaded, -1: none */
    /* Font units only. Size, tracking, bold and rounding still apply per draw. */
    struct UiAdvance advances[256];
    struct UiKern pairs[1024];
    float cap_units;    /* the capitals' height in font units */
    float bold;         /* letters made this much of their size wider (a face with no bold of its own) */
};

static struct UiFace ui_faces[UiF_Count];

static unsigned char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return NULL;
    unsigned char *data = NULL;
    if (fseek(f, 0, SEEK_END) == 0)
    {
        const long len = ftell(f);
        if ((len > 1024) && (len < 64L * 1024 * 1024) && (fseek(f, 0, SEEK_SET) == 0))
        {
            data = (unsigned char *)malloc((size_t)len);
            if ((data != NULL) && (fread(data, 1, (size_t)len, f) != (size_t)len))
            {
                free(data);
                data = NULL;
            }
        }
    }
    fclose(f);
    return data;
}

static TbBool face_try_index(struct UiFace *face, const char *path, int index, uint32_t required)
{
    unsigned char *data = read_file(path);
    if (data == NULL)
        return false;
    const int offset = stbtt_GetFontOffsetForIndex(data, index);
    if ((offset < 0) || !stbtt_InitFont(&face->info, data, offset) ||
        (required && !stbtt_FindGlyphIndex(&face->info, (int)required)))
    {
        free(data);
        return false;
    }
    face->data = data;
    face->bold = 0.0f;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (stbtt_GetCodepointBox(&face->info, 'H', &x0, &y0, &x1, &y1) && (y1 > 0))
        face->cap_units = (float)y1;
    else
    {
        int asc = 0, desc = 0, gap = 0;
        stbtt_GetFontVMetrics(&face->info, &asc, &desc, &gap);
        face->cap_units = (float)asc * 0.7f;
    }
    SYNCLOG("UI paint: font %s (face %d)", path, index);
    return true;
}

static TbBool face_try(struct UiFace *face, const char *path)
{
    return face_try_index(face, path, 0, 0);
}

#ifdef KFX_ANDROID
/* Android can update or replace the system fonts. Ask for the actual file and
   face, and verify the glyph: a match can still be a last-resort font. */
static TbBool face_try_korean(struct UiFace *face)
{
    const uint16_t hangul = 0xD55C; /* 한 */
    AFontMatcher *matcher = AFontMatcher_create();
    AFontMatcher_setLocales(matcher, "ko-KR");
    AFont *font = AFontMatcher_match(matcher, "sans-serif", &hangul, 1, NULL);
    const TbBool loaded = face_try_index(face, AFont_getFontFilePath(font),
        (int)AFont_getCollectionIndex(font), hangul);
    AFont_close(font);
    AFontMatcher_destroy(matcher);
    return loaded;
}
#endif

static struct UiFace *face_get(int font)
{
    if ((font < 0) || (font >= UiF_Count))
        font = UiF_Body;
    struct UiFace *face = &ui_faces[font];
    if (face->state != 0)
        return (face->state > 0) ? face : NULL;
    face->state = -1;
    static const char *const own[UiF_Count] = {"ui_head.ttf", "ui_body.ttf", "ui_num.ttf", "ui_impact.ttf", "ui_dialogue.ttf"};
    if (face_try(face, prepare_file_path(FGrp_FxData, own[font])))
    {
        face->state = 1;
        return face;
    }
    if (font == UiF_Dialogue)
    {
        /* Dialogue can use its own face without changing menus and chat. */
        struct UiFace *body = face_get(UiF_Body);
        if (body != NULL)
            *face = *body;
        return (body == NULL) ? NULL : face;
    }
    if (font == UiF_Impact)
    {
#ifdef _WIN32
        /* (every Windows has Impact) */
        const char *iwindir = getenv("WINDIR");
        char ipath[512];
        snprintf(ipath, sizeof(ipath), "%s\\Fonts\\impact.ttf", ((iwindir != NULL) && (iwindir[0] != '\0')) ? iwindir : "C:\\Windows");
        if (face_try(face, ipath))
        {
            face->state = 1;
            return face;
        }
#endif
        /* no Impact: the heading face stands in */
        struct UiFace *o = face_get(UiF_Head);
        if (o != NULL)
        {
            *face = *o;
            face->state = 1;
            return face;
        }
        return NULL;
    }
#ifdef _WIN32
    static const char *const head[] = {"palab.ttf", "georgiab.ttf", "segoeuib.ttf", "arialbd.ttf"};
    static const char *const body[] = {"segoeui.ttf", "arial.ttf", "tahoma.ttf"};
    /* (Bahnschrift from Windows 10 on: its regular weight, made bolder here; Windows 7 has Franklin Gothic) */
    static const char *const num[] = {"bahnschrift.ttf", "framd.ttf", "segoeuib.ttf", "arialbd.ttf"};
    const char *windir = getenv("WINDIR");
    if ((windir == NULL) || (windir[0] == '\0'))
        windir = "C:\\Windows";
    const char *const *names = (font == UiF_Head) ? head : ((font == UiF_Num) ? num : body);
    const size_t n = (font == UiF_Head) ? sizeof(head) / sizeof(head[0]) :
        ((font == UiF_Num) ? sizeof(num) / sizeof(num[0]) : sizeof(body) / sizeof(body[0]));
    for (size_t i = 0; i < n; i++)
    {
        char path[512];
        snprintf(path, sizeof(path), "%s\\Fonts\\%s", windir, names[i]);
        if (face_try(face, path))
        {
            if ((font == UiF_Num) && (i == 0))
                face->bold = 0.03f;
            face->state = 1;
            return face;
        }
    }
#else
    static const char *const head[] = {"/system/fonts/NotoSerif-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSerif-Bold.ttf",
        "/usr/share/fonts/dejavu/DejaVuSerif-Bold.ttf", "/usr/share/fonts/truetype/noto/NotoSerif-Bold.ttf",
        "/usr/share/fonts/noto/NotoSerif-Bold.ttf", "/usr/share/fonts/truetype/liberation/LiberationSerif-Bold.ttf"};
    static const char *const body[] = {"/system/fonts/Roboto-Regular.ttf", "/system/fonts/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"};
    static const char *const num[] = {"/system/fonts/RobotoCondensed-Bold.ttf", "/system/fonts/Roboto-Bold.ttf",
        "/system/fonts/NotoSans-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSansCondensed-Bold.ttf", "/usr/share/fonts/dejavu/DejaVuSansCondensed-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf", "/system/fonts/Roboto-Regular.ttf"};
    const char *const *names = (font == UiF_Head) ? head : ((font == UiF_Num) ? num : body);
    const size_t n = (font == UiF_Head) ? sizeof(head) / sizeof(head[0]) :
        ((font == UiF_Num) ? sizeof(num) / sizeof(num[0]) : sizeof(body) / sizeof(body[0]));
    for (size_t i = 0; i < n; i++)
    {
        if (face_try(face, names[i]))
        {
            face->state = 1;
            return face;
        }
    }
#endif
    /* one face stands in for the other (numbers: the plain face) */
    const int other = (font == UiF_Head) ? UiF_Body : UiF_Head;
    if (font == UiF_Num)
    {
        struct UiFace *o = face_get(UiF_Body);
        if (o != NULL)
        {
            *face = *o;
            face->state = 1;
            return face;
        }
        return NULL;
    }
    if ((ui_faces[other].state == 0) || (ui_faces[other].state > 0))
    {
        struct UiFace *o = face_get(other);
        if (o != NULL)
        {
            WARNLOG("UI paint: no font for %s: the %s face stands in", (font == UiF_Head) ? "headings" : "text",
                (font == UiF_Head) ? "plain" : "book");
            *face = *o;
            face->state = 1;
            return face;
        }
    }
    WARNLOG("UI paint: no TrueType font found: the game's small font is used");
    return NULL;
}

TbBool ui_font_ready(int font)
{
    return (face_get(font) != NULL);
}

/** The next character of UTF-8 text (bytes that are not UTF-8 are taken as Latin-1). */
static uint32_t next_cp(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t cp = p[0];
    int n = 0;
    if ((cp & 0xE0) == 0xC0) { cp &= 0x1F; n = 1; }
    else if ((cp & 0xF0) == 0xE0) { cp &= 0x0F; n = 2; }
    else if ((cp & 0xF8) == 0xF0) { cp &= 0x07; n = 3; }
    for (int i = 1; i <= n; i++)
    {
        if ((p[i] & 0xC0) != 0x80)
        {
            *s += 1;
            return p[0]; /* not UTF-8 */
        }
        cp = (cp << 6) | (p[i] & 0x3F);
    }
    *s += 1 + n;
    return cp;
}

/* the glyph cache: a glyph at a size (quarter pixels) and a quarter-pixel shift */
#define UI_GLYPHS 2048
struct UiGlyph {
    uint32_t cp;
    uint16_t px_q;
    uint8_t font, shift, used;
    short w, h, xoff, yoff;
    unsigned char *bmp;
};
static struct UiGlyph ui_glyphs[UI_GLYPHS];
static int ui_glyphs_used;

static void glyphs_clear(void)
{
    for (int i = 0; i < UI_GLYPHS; i++)
        free(ui_glyphs[i].bmp);
    memset(ui_glyphs, 0, sizeof(ui_glyphs));
    ui_glyphs_used = 0;
}

static const struct UiGlyph *glyph_get(struct UiFace *face, int font, uint32_t cp, int px_q, int shift)
{
    uint32_t hsh = cp * 2654435761u ^ (uint32_t)px_q * 40503u ^ (uint32_t)font * 977u ^ (uint32_t)shift * 131u;
    for (int probe = 0; probe < 16; probe++)
    {
        struct UiGlyph *g = &ui_glyphs[(hsh + (uint32_t)probe) & (UI_GLYPHS - 1)];
        if (g->used && (g->cp == cp) && (g->px_q == px_q) && (g->font == font) && (g->shift == shift))
            return g;
        if (!g->used)
        {
            if (ui_glyphs_used > UI_GLYPHS * 3 / 4)
            {
                glyphs_clear();
                return glyph_get(face, font, cp, px_q, shift);
            }
            const float scale = stbtt_ScaleForMappingEmToPixels(&face->info, (float)px_q / 4.0f);
            const float sx = (float)shift / 4.0f;
            int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            stbtt_GetCodepointBitmapBoxSubpixel(&face->info, (int)cp, scale, scale, sx, 0.0f, &x0, &y0, &x1, &y1);
            g->used = 1;
            g->cp = cp;
            g->px_q = (uint16_t)px_q;
            g->font = (uint8_t)font;
            g->shift = (uint8_t)shift;
            const float boldpx = face->bold * (float)px_q / 4.0f;
            const int extra = (boldpx > 0.0f) ? (int)ceilf(boldpx) : 0;
            g->w = (short)max(0, x1 - x0 + ((x1 > x0) ? extra : 0));
            g->h = (short)max(0, y1 - y0);
            g->xoff = (short)x0;
            g->yoff = (short)y0;
            g->bmp = NULL;
            ui_glyphs_used++;
            if ((g->w > 0) && (g->h > 0))
            {
                g->bmp = (unsigned char *)calloc((size_t)g->w * (size_t)g->h, 1);
                if (g->bmp != NULL)
                {
                    stbtt_MakeCodepointBitmapSubpixel(&face->info, g->bmp, g->w - extra, g->h, g->w, scale, scale, sx, 0.0f, (int)cp);
                    if (extra > 0)
                    {
                        /* each pixel the most of those up to boldpx to its left (the last one in part) */
                        const float part = boldpx - (float)(extra - 1);
                        for (int gy = 0; gy < g->h; gy++)
                        {
                            unsigned char *row = g->bmp + (size_t)gy * (size_t)g->w;
                            for (int gx = g->w - 1; gx >= 0; gx--)
                            {
                                int v = row[gx];
                                for (int k = 1; k < extra; k++)
                                    if (gx - k >= 0)
                                        v = max(v, (int)row[gx - k]);
                                if (gx - extra >= 0)
                                    v = max(v, (int)((float)row[gx - extra] * part));
                                row[gx] = (unsigned char)v;
                            }
                        }
                    }
                }
            }
            return g;
        }
    }
    glyphs_clear();
    return NULL;
}

/* letters a little fuller than the plain coverage: light text on dark glass looks thin without it */
static unsigned char ui_cov_lut[256];

static void cov_lut_make(void)
{
    if (ui_cov_lut[255] != 0)
        return;
    for (int i = 0; i < 256; i++)
        ui_cov_lut[i] = (unsigned char)(powf((float)i / 255.0f, 0.8f) * 255.0f + 0.5f);
}

/* the game's small font, scaled, when no TrueType face is there */
static int bitmap_scale(float px)
{
    return max(1, (int)(px / 9.0f + 0.5f));
}

/* The game's Unifont covers Hangul even when the device has no usable Korean
   face. A NULL canvas measures the same glyph, including in bitmap-only mode. */
static int hangul_bitmap(struct UiCanvas *c, uint32_t cp, float px, float x, float baseline, UiColour col)
{
    if (!((cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0x1100 && cp <= 0x11FF) || (cp >= 0x3130 && cp <= 0x318F)))
        return 0;
    const unsigned char *bits = NULL;
    int stride = 0, sw = 0, sh = 0;
    if (LbDbcGetGlyphBits(LbUnifont16(), cp, &bits, &stride, &sw, &sh, NULL, NULL) != 0)
        return 0;
    const int h = max(1, (int)floorf(px + 0.5f));
    const int w = max(1, (sw * h + sh / 2) / sh);
    if (!c)
        return w;
    static TbBool logged = false;
    if (!logged)
    {
        SYNCLOG("UI paint: using bundled Unifont for missing Hangul");
        logged = true;
    }
    const int left = (int)floorf(x + 0.5f);
    const int top = (int)floorf(baseline - 0.85f * h + 0.5f);
    /* Average the source pixels under each output pixel. Nearest-neighbour
       shrinking loses entire strokes on the small Options labels. */
    for (int dy = max(0, c->clip_y0 - top); dy < min(h, c->clip_y1 - top); ++dy)
    {
        const int y0 = dy * sh, y1 = y0 + sh;
        for (int dx = max(0, c->clip_x0 - left); dx < min(w, c->clip_x1 - left); ++dx)
        {
            const int x0 = dx * sw, x1 = x0 + sw;
            int ink = 0;
            for (int sy = y0 / h; sy * h < y1; ++sy)
            {
                const int rows = min(y1, (sy + 1) * h) - max(y0, sy * h);
                for (int sx = x0 / w; sx * w < x1; ++sx)
                    if (bits[sy * stride + sx / 8] & (0x80 >> (sx & 7)))
                        ink += rows * (min(x1, (sx + 1) * w) - max(x0, sx * w));
            }
            if (ink)
                blend_a(c->px + ((size_t)(top + dy) * c->w + (size_t)(left + dx)) * 4, col,
                    (ui_cov_lut[ink * 255 / (sw * sh)] * (col >> 24) + 127) / 255, false);
        }
    }
    return w;
}

/* With no TrueType face, use the same advances for measurement and drawing. */
static float bitmap_text(struct UiCanvas *c, float px, float x, float baseline, UiColour col, float spacing, const char *text)
{
    const int s = bitmap_scale(px);
    unsigned char buf[64 * 64];
    float pen = x;
    while (*text)
    {
        const uint32_t cp = next_cp(&text);
        const int advance = hangul_bitmap(c, cp, px, pen, baseline, col);
        if (advance)
        {
            pen += advance + spacing;
            continue;
        }
        const struct TbSprite *spr = (font_sprites != NULL) ? LbFontCharSprite(font_sprites, cp) : NULL;
        if ((spr == NULL) || (spr->SWidth > 64) || (spr->SHeight > 64) || (spr->Data == NULL))
        {
            pen += (float)(4 * s) + spacing;
            continue;
        }
        if (!c)
        {
            pen += (float)(spr->SWidth * s) + spacing;
            continue;
        }
        LbSpriteDecode(buf, 64, spr->Data, spr->SWidth, spr->SHeight);
        const int top = (int)(baseline - (float)(spr->SHeight * s * 8 / 11));
        for (int gy = 0; gy < spr->SHeight * s; gy++)
        {
            const int y = top + gy;
            if ((y < c->clip_y0) || (y >= c->clip_y1))
                continue;
            for (int gx = 0; gx < spr->SWidth * s; gx++)
            {
                const int xx = (int)pen + gx;
                if ((xx < c->clip_x0) || (xx >= c->clip_x1) || (buf[(gy / s) * 64 + gx / s] == 0))
                    continue;
                blend(c->px + ((size_t)y * (size_t)c->w + (size_t)xx) * 4, col, 1.0f);
            }
        }
        pen += (float)(spr->SWidth * s) + spacing;
    }
    return pen - x;
}

/* Like the bitmap cache, these entries belong to the drawing thread. A collision
   replaces one entry. Codepoint zero terminates the input and never needs a slot. */
static struct UiAdvance face_advance(struct UiFace *face, uint32_t cp)
{
    struct UiAdvance *a = &face->advances[cp & 255];
    if (a->cp != cp || cp == 0)
    {
        int lsb;
        a->cp = cp;
        a->glyph = stbtt_FindGlyphIndex(&face->info, (int)cp);
        stbtt_GetGlyphHMetrics(&face->info, a->glyph, &a->advance, &lsb);
    }
    return *a;
}

static int face_kern(struct UiFace *face, uint32_t left, uint32_t right)
{
    struct UiKern *k = &face->pairs[(left * 131u + right) & 1023];
    if (k->left != left || k->right != right)
    {
        k->left = left;
        k->right = right;
        k->advance = stbtt_GetCodepointKernAdvance(&face->info, (int)left, (int)right);
    }
    return k->advance;
}

/* Keep the normal face for text it covers. Measure and paint missing characters
   with the same local fallback. The game language changes only on restart. */
static struct UiFace *glyph_face(struct UiFace *base, uint32_t cp)
{
    if (cp < 128 || face_advance(base, cp).glyph)
        return base;
    static struct UiFace fallback;
    if (fallback.state == 0)
    {
        fallback.state = -1;
#ifdef _WIN32
        const char *file = "segoeui.ttf";
        switch (install_info.lang_id)
        {
        case Lang_ChineseInt: file = "msyh.ttc"; break;
        case Lang_ChineseTra: file = "msjh.ttc"; break;
        case Lang_Japanese: file = "msgothic.ttc"; break;
        case Lang_Korean: file = "malgun.ttf"; break;
        }
        const char *root = getenv("WINDIR");
        char path[512];
        snprintf(path, sizeof(path), "%s\\Fonts\\%s", root && *root ? root : "C:\\Windows", file);
        if (face_try(&fallback, path))
            fallback.state = 1;
#else
#ifdef KFX_ANDROID
        if (install_info.lang_id == Lang_Korean && face_try_korean(&fallback))
            fallback.state = 1;
#endif
        static const char *const paths[] = {
            "/system/fonts/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        };
        for (size_t i = 0; fallback.state < 0 && i < sizeof(paths) / sizeof(paths[0]); ++i)
            if (face_try(&fallback, paths[i]))
            {
                fallback.state = 1;
                break;
            }
#endif
    }
    return fallback.state > 0 && face_advance(&fallback, cp).glyph ? &fallback : base;
}

float ui_text_width(int font, float px, float spacing, const char *text)
{
    struct UiFace *face = face_get(font);
    if (text == NULL)
        return 0.0f;
    if (face == NULL)
        return bitmap_text(NULL, px, 0, 0, 0, spacing, text);
    const float rounded = floorf(px * 4.0f) / 4.0f;
    float scale = 0.0f;
    float w = 0.0f;
    uint32_t prev = 0;
    struct UiFace *last = NULL;
    int n = 0;
    while (*text)
    {
        uint32_t cp = next_cp(&text);
        struct UiFace *current = glyph_face(face, cp);
        struct UiAdvance metric = face_advance(current, cp);
        if (!metric.glyph)
        {
            const int advance = hangul_bitmap(NULL, cp, px, 0, 0, 0);
            if (advance)
            {
                w += advance + spacing;
                last = NULL;
                prev = 0;
                n++;
                continue;
            }
            cp = '?';
            metric = face_advance(current, cp);
        }
        if (current != last)
            scale = stbtt_ScaleForMappingEmToPixels(&current->info, rounded);
        if (prev != 0 && current == last)
            w += (float)face_kern(current, prev, cp) * scale;
        w += (float)metric.advance * scale + spacing + current->bold * px;
        prev = cp;
        last = current;
        n++;
    }
    return (n > 0) ? w - spacing : 0.0f;
}

int ui_text_line_bytes(int font, float px, float width, const char *text, char *buf, int capacity)
{
    if (!buf || capacity <= 0)
        return 0;
    int best = 0;
    int end = 0;
    while (text[end] && text[end] != '\n')
    {
        while (text[end] && text[end] != ' ' && text[end] != '\n')
            ++end;
        if (end >= capacity)
            break;
        memcpy(buf, text, end);
        buf[end] = '\0';
        if (ui_text_width(font, px, 0, buf) > width)
            break;
        best = end;
        if (text[end] != ' ')
            break;
        ++end;
    }
    if (best == 0 && *text && *text != '\n')
    {
        const char *p = text;
        while (*p && *p != '\n')
        {
            next_cp(&p);
            end = (int)(p - text);
            if (end >= capacity)
                break;
            memcpy(buf, text, end);
            buf[end] = '\0';
            if (best && ui_text_width(font, px, 0, buf) > width)
                break;
            best = end;
        }
    }
    buf[best] = '\0';
    return best;
}

float ui_text_cap(int font, float px)
{
    struct UiFace *face = face_get(font);
    if (face == NULL)
        return (float)(bitmap_scale(px) * 8);
    return face->cap_units * stbtt_ScaleForMappingEmToPixels(&face->info, px);
}

float ui_text_fit(int font, float px, float spacing, float max_w, const char *text)
{
    const float w = ui_text_width(font, px, spacing, text);
    if ((w <= max_w) || (w <= 0.0f))
        return px;
    return max(1.0f, px * max_w / w);
}

static void text_pass(struct UiCanvas *c, struct UiFace *base, int font, float px, float x, float baseline, UiColour col,
    float spacing, const char *text)
{
    const int px_q = max(4, (int)floorf(px * 4.0f));
    struct UiFace *last = NULL;
    float scale = 0.0f;
    const unsigned ca8 = col >> 24;
    const int by = (int)floorf(baseline + 0.5f);
    float pen = x;
    uint32_t prev = 0;
    while (*text)
    {
        uint32_t cp = next_cp(&text);
        struct UiFace *face = glyph_face(base, cp);
        struct UiAdvance metric = face_advance(face, cp);
        if (metric.glyph == 0)
        {
            const int advance = hangul_bitmap(c, cp, px, pen, baseline, col);
            if (advance)
            {
                pen += advance + spacing;
                last = NULL;
                prev = 0;
                continue;
            }
            cp = '?';
            metric = face_advance(face, cp);
        }
        if (face != last)
            scale = stbtt_ScaleForMappingEmToPixels(&face->info, (float)px_q / 4.0f);
        if (prev != 0 && last == face)
            pen += (float)face_kern(face, prev, cp) * scale;
        const int ix = (int)floorf(pen);
        const int shift = (int)((pen - (float)ix) * 4.0f) & 3;
        const struct UiGlyph *g = glyph_get(face, font, cp, px_q, shift);
        if ((g != NULL) && (g->bmp != NULL))
        {
            for (int gy = 0; gy < g->h; gy++)
            {
                const int y = by + g->yoff + gy;
                if ((y < c->clip_y0) || (y >= c->clip_y1))
                    continue;
                const unsigned char *src = g->bmp + (size_t)gy * (size_t)g->w;
                for (int gx = 0; gx < g->w; gx++)
                {
                    const int xx = ix + g->xoff + gx;
                    if ((src[gx] == 0) || (xx < c->clip_x0) || (xx >= c->clip_x1))
                        continue;
                    blend_a(c->px + ((size_t)y * (size_t)c->w + (size_t)xx) * 4, col, (ui_cov_lut[src[gx]] * ca8 + 127) / 255, false);
                }
            }
        }
        pen += (float)metric.advance * scale + spacing + face->bold * px;
        last = face;
        prev = cp;
    }
}

void ui_text(struct UiCanvas *c, int font, float px, float x, float baseline, UiColour col, float spacing, TbBool shadow,
    const char *text)
{
    if ((c->px == NULL) || (text == NULL) || (text[0] == '\0') || (px < 1.0f))
        return;
    cov_lut_make();
    struct UiFace *face = face_get(font);
    const float dy = max(1.0f, px * 0.07f);
    const UiColour shade = UIC(0, 0, 0, (unsigned)(170.0f * (float)(col >> 24) / 255.0f));
    if (face == NULL)
    {
        if (shadow)
            bitmap_text(c, px, x, baseline + dy, shade, spacing, text);
        bitmap_text(c, px, x, baseline, col, spacing, text);
        return;
    }
    if (shadow)
        text_pass(c, face, font, px, x, baseline + dy, shade, spacing, text);
    text_pass(c, face, font, px, x, baseline, col, spacing, text);
}

void ui_text_box(struct UiCanvas *c, int font, float px, float x, float y, float w, float h, int align, UiColour col,
    float spacing, TbBool shadow, const char *text)
{
    if (text == NULL)
        return;
    const float tw = ui_text_width(font, px, spacing, text);
    const float cap = ui_text_cap(font, px);
    float tx = x;
    if (align == 1)
        tx = x + (w - tw) * 0.5f;
    else if (align == 2)
        tx = x + w - tw;
    ui_text(c, font, px, floorf(tx + 0.5f), floorf(y + (h + cap) * 0.5f + 0.5f), col, spacing, shadow, text);
}

/******************************************************************************/
/* The software renderer's version */

/* the nearest palette colour (never index 0: 0 is the see-through of `idx`), found once per 15-bit colour */
static unsigned char ui_nearest[32768];
static unsigned char ui_nearest_known[32768 / 8];
static const unsigned char *ui_nearest_pal;

static unsigned char nearest_index(const unsigned char *pal6, int r, int g, int b)
{
    if (pal6 != ui_nearest_pal)
    {
        memset(ui_nearest_known, 0, sizeof(ui_nearest_known));
        ui_nearest_pal = pal6;
    }
    const int key = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
    if (ui_nearest_known[key >> 3] & (1 << (key & 7)))
        return ui_nearest[key];
    const int r6 = ((r >> 3) << 3 | 4) >> 2, g6 = ((g >> 3) << 3 | 4) >> 2, b6 = ((b >> 3) << 3 | 4) >> 2;
    int best = 1, best_d = 1 << 30;
    for (int i = 1; i < 256; i++)
    {
        const int dr = r6 - pal6[i * 3], dg = g6 - pal6[i * 3 + 1], db = b6 - pal6[i * 3 + 2];
        const int d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < best_d)
        {
            best_d = d;
            best = i;
        }
    }
    ui_nearest[key] = (unsigned char)best;
    ui_nearest_known[key >> 3] |= (unsigned char)(1 << (key & 7));
    return (unsigned char)best;
}

const unsigned char *ui_blit_palette = NULL;

void ui_canvas_blit_8bit(const struct UiCanvas *c, unsigned char *idx, const int *remake, unsigned char *screen, int pitch,
    int scr_w, int scr_h, int x, int y)
{
    if ((c->px == NULL) || (idx == NULL) || (screen == NULL))
        return;
    const int rx0 = (remake != NULL) ? max(0, remake[0]) : 0, ry0 = (remake != NULL) ? max(0, remake[1]) : 0;
    const int rx1 = (remake != NULL) ? min(c->w, remake[2]) : 0, ry1 = (remake != NULL) ? min(c->h, remake[3]) : 0;
    const unsigned char *pal6 = (ui_blit_palette != NULL) ? ui_blit_palette : engine_palette;
    for (int ry = ry0; ry < ry1; ry++)
    {
        for (int rx = rx0; rx < rx1; rx++)
        {
            const int i = ry * c->w + rx;
            const unsigned char *p = c->px + (size_t)i * 4;
            if ((p[3] < 128) || (pal6 == NULL))
            {
                idx[i] = 0;
                continue;
            }
            /* (premultiplied: back to the colour itself) */
            const int r = min(255, p[0] * 255 / p[3]), g = min(255, p[1] * 255 / p[3]), b = min(255, p[2] * 255 / p[3]);
            idx[i] = nearest_index(pal6, r, g, b);
        }
    }
    const int x0 = max(0, x), y0 = max(0, y), x1 = min(scr_w, x + c->w), y1 = min(scr_h, y + c->h);
    for (int py = y0; py < y1; py++)
    {
        const unsigned char *src = idx + (size_t)(py - y) * (size_t)c->w + (size_t)(x0 - x);
        unsigned char *dst = screen + (size_t)py * (size_t)pitch + (size_t)x0;
        for (int px = x0; px < x1; px++, src++, dst++)
            if (*src != 0)
                *dst = *src;
    }
}
