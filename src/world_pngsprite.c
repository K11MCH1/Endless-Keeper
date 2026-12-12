/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_pngsprite.c
 *     Endless Keeper: a PNG made one of the game's palette sprites (2026-12-12).
 * @par Comment:
 *     The palette sprites are drawn by every renderer (software, OpenGL, Vulkan) with the game's own sprite calls, so a
 *     picture drawn this way scales, flips and flashes as the game's own do (Past Lives' petals stand in for the health
 *     flower, the Champion's crown floats over its creature). Run-length coded as the game's sprites: per row, n > 0
 *     then n pixels, -n to skip n, 0 ends the row.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_pngsprite.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <spng.h>

#include "bflib_basics.h"
#include "bflib_video.h"
#include "bflib_fileio.h"
#include "config.h"
#include "front_simple.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

static unsigned char *wps_read(const char *path, int *w, int *h)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return NULL;
    unsigned char *data = NULL;
    long size = 0;
    if ((fseek(f, 0, SEEK_END) == 0) && ((size = ftell(f)) > 0) && (fseek(f, 0, SEEK_SET) == 0))
    {
        data = (unsigned char *)malloc((size_t)size);
        if ((data != NULL) && (fread(data, 1, (size_t)size, f) != (size_t)size))
        {
            free(data);
            data = NULL;
        }
    }
    fclose(f);
    if (data == NULL)
        return NULL;
    unsigned char *out = NULL;
    spng_ctx *ctx = spng_ctx_new(0);
    struct spng_ihdr ihdr;
    size_t out_size = 0;
    if ((ctx != NULL) && (spng_set_png_buffer(ctx, data, (size_t)size) == 0) && (spng_get_ihdr(ctx, &ihdr) == 0) &&
        (ihdr.width > 0) && (ihdr.height > 0) && (ihdr.width <= 255) && (ihdr.height <= 255) &&
        (spng_decoded_image_size(ctx, SPNG_FMT_RGBA8, &out_size) == 0))
    {
        out = (unsigned char *)malloc(out_size);
        if ((out != NULL) && (spng_decode_image(ctx, out, out_size, SPNG_FMT_RGBA8, 0) != 0))
        {
            free(out);
            out = NULL;
        }
        *w = (int)ihdr.width;
        *h = (int)ihdr.height;
    }
    if (ctx != NULL)
        spng_ctx_free(ctx);
    free(data);
    return out;
}

/** The game's nearest colour to r, g, b (0-255), never 0. */
static unsigned char wps_nearest(int r, int g, int b)
{
    const unsigned char *pal = engine_palette;
    r >>= 2;
    g >>= 2;
    b >>= 2;
    int best = 1, best_d = 1 << 30;
    for (int i = 1; i < 256; i++)
    {
        const int dr = r - pal[3 * i], dg = g - pal[3 * i + 1], db = b - pal[3 * i + 2];
        const int d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < best_d)
        {
            best_d = d;
            best = i;
            if (d == 0)
                break;
        }
    }
    return (unsigned char)best;
}

TbBool world_png_sprite(const char *fxrel, struct TbSprite *spr)
{
    memset(spr, 0, sizeof(*spr));
    if (engine_palette == NULL)
        return false;
    int w = 0, h = 0;
    unsigned char *px = wps_read(prepare_file_path(FGrp_FxData, fxrel), &w, &h);
    if (px == NULL)
        return false;
    unsigned char *idx = (unsigned char *)calloc((size_t)w * h, 1);
    unsigned char *buf = (unsigned char *)malloc((size_t)w * h * 2 + (size_t)h + 16);
    if ((idx == NULL) || (buf == NULL))
    {
        free(px);
        free(idx);
        free(buf);
        return false;
    }
    for (int i = 0; i < w * h; i++)
        if (px[4 * i + 3] >= 128)
            idx[i] = wps_nearest(px[4 * i], px[4 * i + 1], px[4 * i + 2]);
    free(px);
    size_t o = 0;
    for (int y = 0; y < h; y++)
    {
        const unsigned char *row = idx + (size_t)y * w;
        int x = 0;
        while (x < w)
        {
            int n = 0;
            if (row[x] == 0)
            {
                while ((x + n < w) && (row[x + n] == 0) && (n < 127))
                    n++;
                if (x + n < w)
                    buf[o++] = (unsigned char)(-n);
            } else
            {
                while ((x + n < w) && (row[x + n] != 0) && (n < 127))
                    n++;
                buf[o++] = (unsigned char)n;
                memcpy(buf + o, row + x, (size_t)n);
                o += (size_t)n;
            }
            x += n;
        }
        buf[o++] = 0;
    }
    free(idx);
    spr->Data = (TbSpriteData)buf;
    spr->SWidth = w;
    spr->SHeight = h;
    return true;
}

#ifdef __cplusplus
}
#endif
