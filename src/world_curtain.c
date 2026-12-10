/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_curtain.c
 *     Endless world: the loading screen as a curtain over a running game (see world_curtain.h).
 * @par Purpose:
 *     The picture is the one the game shows while a level loads (data/loading64.raw and its palette). A level's
 *     loading screen sets that palette for the whole screen; a running game keeps its own. The OpenGL renderer
 *     draws a picture with a palette of its own beside the game's, so there the picture has its true colours. The
 *     software renderer has one palette for the screen: there each of the picture's colours is matched to the
 *     nearest of the game's palette, once, when the curtain goes up (black and the disc's reds are in it; its pale
 *     highlights come out a little pinker). It is drawn as the frame's one picture, as the full-screen map's
 *     parchment is, at any size: whole, in the middle, black beside it.
 *     The OpenGL and Vulkan renderers draw the user's upscaled copy of it (2026-12-09, fxdata/loading-hd.png, true
 *     colour) over it, at the same place, in a picture slot of its own (UmSl_Loading): the game's loading screens
 *     (display_loading_screen: faded in from black, as the game's), the menus' and the curtain. The software renderer
 *     keeps the game's picture; so does any renderer when the file isn't there.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_curtain.h"

#include <stdlib.h>
#include <string.h>

#include <stdio.h>
#include <spng.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_video.h"
#include "config.h"
#include "front_simple.h"
#include "game_legacy.h"
#include "scrcapt.h"
#include "ui_molten.h"
#include "vidmode.h"
#include "kfx/renderer/RendererManager.h"
#include "post_inc.h"

static TbBool curtain_on;            /* it is up (as far as its turns go) */
static TbBool curtain_held;          /* something asked this turn that it stay up */
static GameTurn curtain_held_turn;   /* the turn that was asked in */
static GameTurn curtain_since;       /* the turn it went up */
static TbClockMSec curtain_since_clock; /* and the clock then */
static GameTurn curtain_min_until;   /* up at least until this turn */
static unsigned char *curtain_img;   /* the loading picture (NULL: not loaded) ... */
static unsigned char *curtain_near;  /* ... the same in the game's palette (the software renderer) ... */
static unsigned char curtain_pal[256 * 4]; /* ... and its own palette, as the renderer takes one: B, G, R, 255 */
static int curtain_w, curtain_h;
static TbBool curtain_failed;        /* the picture could not be loaded: there is no curtain */
static TbBool start_picture_shown;   /* the game's loading screen is what the screen shows (world_curtain_picture_shown) */

/* the upscaled picture (GPU renderers): straight RGBA, opaque; a darker copy while it fades in */
#define LOADING_HD_FILE "loading-hd.png"
static unsigned char *hd_px, *hd_dim;
static int hd_w, hd_h;
static TbBool hd_tried;
static uint32_t hd_gen = 1;
static float hd_gain_sent = -1.0f;

static TbBool hd_load(void)
{
    if (!RendererIsGPUBackend())
        return false;
    if (hd_tried)
        return (hd_px != NULL);
    hd_tried = true;
    const char *path = prepare_file_path(FGrp_FxData, LOADING_HD_FILE);
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return false; /* (none: the game's picture) */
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
        return false;
    spng_ctx *ctx = spng_ctx_new(0);
    struct spng_ihdr ihdr;
    size_t out_size = 0;
    if ((ctx != NULL) && (spng_set_png_buffer(ctx, data, (size_t)size) == 0) && (spng_get_ihdr(ctx, &ihdr) == 0) &&
        (ihdr.width > 0) && (ihdr.height > 0) && (ihdr.width <= 4096) && (ihdr.height <= 4096) &&
        (spng_decoded_image_size(ctx, SPNG_FMT_RGBA8, &out_size) == 0))
    {
        hd_px = (unsigned char *)malloc(out_size);
        if ((hd_px != NULL) && (spng_decode_image(ctx, hd_px, out_size, SPNG_FMT_RGBA8, 0) != 0))
        {
            free(hd_px);
            hd_px = NULL;
        }
        hd_w = (int)ihdr.width;
        hd_h = (int)ihdr.height;
    }
    if (ctx != NULL)
        spng_ctx_free(ctx);
    free(data);
    if (hd_px == NULL)
    {
        WARNLOG("Loading screen: %s could not be read: the game's picture", path);
        return false;
    }
    for (size_t i = 0; i < (size_t)hd_w * hd_h; i++)
        hd_px[i * 4 + 3] = 255; /* (opaque: it covers the game's picture) */
    SYNCLOG("Loading screen: %s, %dx%d, in true colour", LOADING_HD_FILE, hd_w, hd_h);
    return true;
}

/** The upscaled picture at a place, `gain` of its brightness (1: itself). Inside an open frame. */
static void hd_submit(int x, int y, int dw, int dh, float gain)
{
    const unsigned char *px = hd_px;
    if (gain < 0.999f)
    {
        const size_t n = (size_t)hd_w * hd_h * 4;
        if ((hd_dim == NULL) && ((hd_dim = (unsigned char *)malloc(n)) == NULL))
            return;
        if (gain != hd_gain_sent)
        {
            const int g = (int)(gain * 256.0f);
            for (size_t i = 0; i < n; i += 4)
            {
                hd_dim[i] = (unsigned char)((hd_px[i] * g) >> 8);
                hd_dim[i + 1] = (unsigned char)((hd_px[i + 1] * g) >> 8);
                hd_dim[i + 2] = (unsigned char)((hd_px[i + 2] * g) >> 8);
                hd_dim[i + 3] = 255;
            }
        }
        px = hd_dim;
    } else
        gain = 1.0f;
    if (gain != hd_gain_sent)
    {
        hd_gen++; /* (new pixels: copied again) */
        hd_gain_sent = gain;
    }
    RendererSubmitUIImageSized(UmSl_Loading, x, y, hd_w, hd_h, px, hd_gen, dw, dh);
    if ((gain >= 1.0f) && (hd_dim != NULL))
    {
        free(hd_dim); /* (faded in) */
        hd_dim = NULL;
    }
}

/** Where the picture goes: whole, in the middle, as large as the screen takes (the level loading screen's layout). */
static void picture_place(int pw, int ph, int *x, int *y, int *dw, int *dh)
{
    const int sw = MyScreenWidth, sh = MyScreenHeight;
    *dw = sw;
    *dh = (int)((int64_t)sw * ph / pw);
    if (*dh > sh)
    {
        *dh = sh;
        *dw = (int)((int64_t)sh * pw / ph);
    }
    *x = (sw - *dw) / 2;
    *y = (sh - *dh) / 2;
}

TbBool world_loading_screen_hd(const unsigned char *raw, unsigned char *pal, int w, int h)
{
    if ((raw == NULL) || (pal == NULL) || (w <= 0) || (h <= 0) || !hd_load())
        return false;
    /* the game's picture at its own palette under it (what a later frame shows if one comes without the upscaled
       one), the upscaled one over it faded in from black in eight steps, as the game fades its palette */
    RendererPaletteSet(pal);
    int x = 0, y = 0, dw = 0, dh = 0;
    picture_place(w, h, &x, &y, &dw, &dh);
    TbClockMSec t = LbTimerClock();
    for (int s = 1; s <= 8; s++)
    {
        if (!RendererBeginFrame())
            return (s > 1);
        struct RendererPresentImageDesc d = {0};
        d.format = PRESENT_FORMAT_INDEXED8;
        d.kind = PRESENT_KIND_OPAQUE;
        d.palette = PRESENT_PALETTE_GAME;
        d.src = raw;
        d.src_pitch = w;
        d.src_w = w;
        d.src_h = h;
        d.dst_x = x;
        d.dst_y = y;
        d.dst_w = dw;
        d.dst_h = dh;
        RendererPresentImage(&d);
        hd_submit(x, y, dw, dh, (float)s / 8.0f);
        if ((s == 8) && (getenv("KFX_LOADING_SHOT") != NULL))
        {
            static int shots = 0;
            char name[64];
            snprintf(name, sizeof(name), "scrshots/loading_hd_%d.png", shots++);
            take_screenshot(name); /* test switch KFX_LOADING_SHOT: the loading screen, faded in */
        }
        RendererEndFrame();
        RendererPresentFrame();
        if (s < 8)
        {
            t += 25;
            LbSleepUntil(t);
        }
    }
    start_picture_shown = true; /* (a screen mode set next keeps it: world_curtain_picture_frame) */
    return true;
}

TbBool world_curtain_picture_shown(void)
{
    return start_picture_shown && RendererIsGPUBackend();
}

void world_curtain_picture_gone(void)
{
    start_picture_shown = false;
}

static TbBool curtain_load(void);
static void curtain_paint(void);

TbBool world_curtain_picture_frame(void)
{
    if (!world_curtain_picture_shown() || !curtain_load())
        return false;
    if (!RendererBeginFrame())
        return false;
    curtain_paint();
    RendererEndFrame();
    RendererPresentFrame();
    return true;
}

TbBool world_curtain_picture_show(void)
{
    if (!RendererIsGPUBackend() || !curtain_load())
        return false;
    start_picture_shown = true;
    if (!world_curtain_picture_frame())
    {
        start_picture_shown = false;
        return false;
    }
    return true;
}

static void curtain_free(void)
{
    free(curtain_img);
    free(curtain_near);
    curtain_img = NULL;
    curtain_near = NULL;
    curtain_w = curtain_h = 0;
}

static TbBool curtain_load(void)
{
    if (curtain_img != NULL)
        return true;
    if (curtain_failed || (engine_palette == NULL))
        return false;
    unsigned char *raw = NULL, *pal = NULL;
    int w = 0, h = 0;
    if (!load_loading_picture(&raw, &pal, &w, &h) || (w <= 0) || (h <= 0))
    {
        WARNLOG("World curtain: the loading picture could not be loaded: no curtain");
        curtain_failed = true;
        return false;
    }
    for (int i = 0; i < 256; i++)
    {
        curtain_pal[4 * i + 0] = RendererPaletteChannel8(pal[3 * i + 2]);
        curtain_pal[4 * i + 1] = RendererPaletteChannel8(pal[3 * i + 1]);
        curtain_pal[4 * i + 2] = RendererPaletteChannel8(pal[3 * i + 0]);
        curtain_pal[4 * i + 3] = 255;
    }
    const size_t cells = (size_t)w * (size_t)h;
    if (!RendererIsGPUBackend())
    {
        /* one palette for the whole screen: each of the picture's colours becomes the game palette's nearest */
        const unsigned char *game_pal = RendererGetActivePalette();
        if (game_pal == NULL)
            game_pal = engine_palette;
        unsigned char remap[256];
        for (int i = 0; i < 256; i++)
            remap[i] = LbPaletteFindColour(game_pal, pal[3 * i], pal[3 * i + 1], pal[3 * i + 2]);
        curtain_near = (unsigned char *)malloc(cells);
        if (curtain_near == NULL)
        {
            free(raw);
            free(pal);
            curtain_failed = true;
            return false;
        }
        for (size_t i = 0; i < cells; i++)
            curtain_near[i] = remap[raw[i]];
    }
    free(pal);
    curtain_img = raw;
    curtain_w = w;
    curtain_h = h;
    return true;
}

void world_curtain_raise(long min_turns)
{
    const GameTurn now = game.play_gameturn;
    if (!world_curtain_up())
    {
        if (!curtain_load())
            return;
        curtain_on = true;
        curtain_since = now;
        curtain_since_clock = LbTimerClock();
        curtain_min_until = now;
        SYNCLOG("World curtain: the loading screen goes up");
    }
    if ((GameTurnDelta)(now + (GameTurn)max(min_turns, 0L) - curtain_min_until) > 0)
        curtain_min_until = now + (GameTurn)max(min_turns, 0L);
}

void world_curtain_hold(TbBool hold)
{
    curtain_held = hold;
    curtain_held_turn = game.play_gameturn;
}

TbBool world_curtain_up(void)
{
    if (!curtain_on)
        return false;
    const GameTurn now = game.play_gameturn;
    const GameTurnDelta age = (GameTurnDelta)(now - curtain_since);
    /* a hold counts for the turn it was asked in and the next (the asking is done once a turn; frames come oftener) */
    const TbBool held = curtain_held && ((GameTurnDelta)(now - curtain_held_turn) >= 0) &&
        ((GameTurnDelta)(now - curtain_held_turn) <= 1);
    /* its longest, in turns and by the clock: the turns stand still in a paused game (another player's pause, on a
       server), and nothing can be clicked behind the curtain */
    const TbBool too_long = (age < 0) || (age > WORLD_CURTAIN_MAX_TURNS) ||
        (LbTimerClock() - curtain_since_clock > WORLD_CURTAIN_MAX_MS);
    if (!too_long && (held || ((GameTurnDelta)(now - curtain_min_until) < 0)))
        return true;
    SYNCLOG("World curtain: the loading screen comes down after %ld turns%s", (long)age, too_long ? " (its longest)" : "");
    curtain_on = false;
    curtain_held = false;
    curtain_free();
    return false;
}

void world_curtain_draw(void)
{
    if (curtain_img == NULL)
        return;
    set_pointer_graphic_none();
    curtain_paint();
}

TbBool world_curtain_picture_ready(void)
{
    return curtain_load();
}

TbBool world_curtain_draw_picture(void)
{
    if (!curtain_load())
        return false;
    curtain_paint();
    static int held_frames = 0;
    if ((++held_frames == 3) && (getenv("KFX_LOADING_SHOT") != NULL))
        take_screenshot("scrshots/loading_hold.png"); /* test switch KFX_LOADING_SHOT: the menus' loading screen */
    return true;
}

static void curtain_paint_at(int x, int y, int dw, int dh)
{
    struct RendererPresentImageDesc d = {0};
    d.format = PRESENT_FORMAT_INDEXED8;
    d.kind = PRESENT_KIND_OPAQUE; /* fills its place and clears the rest of the screen */
    if (curtain_near != NULL)
    {
        d.palette = PRESENT_PALETTE_GAME;
        d.src = curtain_near;
    } else
    {
        d.palette = PRESENT_PALETTE_EMBEDDED;
        d.embedded_palette = curtain_pal;
        d.src = curtain_img;
    }
    d.dst_x = x;
    d.dst_y = y;
    d.dst_w = dw;
    d.dst_h = dh;
    d.src_pitch = curtain_w;
    d.src_w = curtain_w;
    d.src_h = curtain_h;
    RendererPresentImage(&d);
    if (hd_load())
        hd_submit(x, y, dw, dh, 1.0f); /* (the upscaled one over it: GPU renderers) */
}

static void curtain_paint(void)
{
    /* whole, in the middle, as large as the screen takes (the level loading screen's own layout) */
    int x = 0, y = 0, dw = 0, dh = 0;
    picture_place(curtain_w, curtain_h, &x, &y, &dw, &dh);
    curtain_paint_at(x, y, dw, dh);
}

TbBool world_curtain_draw_at(int x, int y, int dw, int dh)
{
    if (!curtain_load() || (dw <= 0) || (dh <= 0))
        return false;
    curtain_paint_at(x, y, dw, dh); /* (black round it: the picture is drawn opaque and clears the rest) */
    return true;
}

void world_curtain_picture_size(int *w, int *h)
{
    if (hd_load())
    {
        *w = hd_w;
        *h = hd_h;
    } else
    if (curtain_load())
    {
        *w = curtain_w;
        *h = curtain_h;
    }
}

void world_curtain_reset(void)
{
    curtain_on = false;
    curtain_held = false;
    curtain_free();
}
