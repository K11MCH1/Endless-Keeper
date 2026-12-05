/******************************************************************************/
/** @file world_splash.c
 *     Endless Keeper: water splashes in the colour of the water they come from (WATER_SHADER).
 * @par Purpose:
 *     A creature walking through water throws up drips and splashes (effect elements DRIP1/2/3, WATERDROP, SPLASH),
 *     drawn from the original pale blue sprites; the water itself takes its colour from the texture set (in many sets
 *     a gold-green or brown) and, with WATER_SHADER, the rippled surface over it. The user (2026-12-05): "any way you
 *     could make the water splashes from creatures running in it, match the water?" With WATER_SHADER on (OpenGL and
 *     Vulkan), these sprites are recoloured to the mean colour of the water texture of the slab they are on, through
 *     sprite_recolour (true colour on the graphics card, the shading and the sprite's light and dark kept).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_splash.h"
#include <string.h>
#include <math.h>
#include "config_keeperfx.h"
#include "engine_textures.h"
#include "front_simple.h"
#include "game_legacy.h"
#include "map_data.h"
#include "slab_data.h"
#include "sprite_recolour.h"
#include "thing_data.h"
#include "thing_list.h"
#include "vidmode.h"
#include "world_grade.h"
#include "kfx/renderer/RendererManager.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

/* the effect elements a creature in water throws up (effects.toml: DRIP1 22, DRIP2 29, WATERDROP 31, SPLASH 38,
 * DRIP3 40) */
static TbBool splash_model(ThingModel model)
{
    return (model == 22) || (model == 29) || (model == 31) || (model == 38) || (model == 40);
}

#define SPL_LIGHTS 5        /* shade to the nearest of 0, 8, 16, 24, 32 (none) */
#define SPL_KINDS 8         /* colours made this game (a texture set's water each); more fall back to the original */

struct SplashKind {
    int variation;          /* the texture set */
    const unsigned char *first_blk; /* its first texture block when made (a set loaded later points elsewhere) */
    float hue, sat, val;    /* its water's mean colour */
    TbBool made[SPL_LIGHTS];
    unsigned char remap[SPL_LIGHTS][256];
    struct SpriteRecolour rc;
};
static struct SplashKind kinds[SPL_KINDS];
static int kinds_count;
static unsigned long kinds_stamp; /* (the texture set of the game they were made in) */
static unsigned char mask[256];
static unsigned char identity[256];

static void rgb_to_hsv(float r, float g, float b, float *h, float *s, float *v)
{
    const float cmax = fmaxf(r, fmaxf(g, b)), cmin = fminf(r, fminf(g, b)), d = cmax - cmin;
    *v = cmax;
    *s = (cmax > 0.0f) ? d / cmax : 0.0f;
    float hh = 0.0f;
    if (d > 1e-6f)
    {
        if (cmax == r)
            hh = fmodf((g - b) / d, 6.0f);
        else if (cmax == g)
            hh = (b - r) / d + 2.0f;
        else
            hh = (r - g) / d + 4.0f;
    }
    hh *= 60.0f;
    *h = (hh < 0.0f) ? hh + 360.0f : hh;
}

/** The water texture's mean colour in texture set `variation` (false when it has none). */
static TbBool water_mean(int variation, float *h, float *s, float *v, const unsigned char **first)
{
    *first = block_ptrs[variation * TEXTURE_BLOCKS_COUNT];
    static unsigned char water_tiles[TEXTURE_BLOCKS_COUNT];
    world_grade_water_tiles(water_tiles, TEXTURE_BLOCKS_COUNT);
    const unsigned char *pal = engine_palette;
    if (pal == NULL)
        return false;
    double r = 0.0, g = 0.0, b = 0.0;
    long n = 0;
    for (int t = 0; t < TEXTURE_BLOCKS_COUNT; t++)
    {
        if (!water_tiles[t])
            continue;
        const unsigned char *blk = block_ptrs[variation * TEXTURE_BLOCKS_COUNT + t];
        if (blk == NULL)
            continue;
        /* a block is 32 x 32 inside the texture page, whose rows are 8 blocks wide (as engine_textures.c lays them) */
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x++)
            {
                const unsigned char c = blk[y * 256 + x];
                r += pal[3 * c];
                g += pal[3 * c + 1];
                b += pal[3 * c + 2];
                n++;
            }
    }
    if (n == 0)
        return false;
    rgb_to_hsv((float)(r / n / 63.0), (float)(g / n / 63.0), (float)(b / n / 63.0), h, s, v);
    return true;
}

static struct SplashKind *kind_for(int variation)
{
    /* (not the palette: it flashes, and the colours are worked out once from the game's own) */
    const unsigned long stamp = (unsigned long)game.texture_id + 1ul;
    if (stamp != kinds_stamp)
    {
        kinds_count = 0;
        kinds_stamp = stamp;
    }
    struct SplashKind *k = NULL;
    for (int i = 0; i < kinds_count; i++)
        if (kinds[i].variation == variation)
        {
            k = &kinds[i];
            break;
        }
    float h, s, v;
    const unsigned char *first;
    if (k != NULL)
    {
        /* the set's own textures may have come in since (texture_set_ensure): then its colour again. Its first block
         * tells (a still one: the water blocks are animated and point elsewhere every few turns) */
        if (block_ptrs[variation * TEXTURE_BLOCKS_COUNT] == k->first_blk)
            return k;
        if (!water_mean(variation, &h, &s, &v, &first))
            return NULL;
    } else
    {
        if (kinds_count >= SPL_KINDS)
            return NULL;
        if (!water_mean(variation, &h, &s, &v, &first))
            return NULL;
        k = &kinds[kinds_count++];
    }
    memset(k, 0, sizeof(*k));
    k->variation = variation;
    k->first_blk = first;
    k->hue = h;
    k->sat = s;
    k->val = v;
    /* the splash's own light and dark kept (its whites stay the brightest), in the water's hue, much paler than
     * the water as foam is, and dimmer where the water is dark */
    k->rc.hue = k->hue;
    k->rc.sat_mul = 0.2f;
    k->rc.sat_add = k->sat * 0.3f;
    k->rc.val_mul = 0.75f + 0.35f * k->val;
    k->rc.val_add = 0.05f;
    return k;
}

/** The nearest palette colour to the recoloured colour (what the software renderer would draw; also keeps the table
 *  apart from every other: it is registered by its contents). */
static void make_remap(struct SplashKind *k, int level)
{
    const unsigned char *pal = engine_palette;
    const unsigned char *fade = (level < SPL_LIGHTS - 1) ? &pixmap.fade_tables[256 * (8 * level)] : identity;
    unsigned char *out = k->remap[level];
    for (int i = 0; i < 256; i++)
    {
        const int s = fade[i];
        float h, sat, v;
        rgb_to_hsv(pal[3 * s] / 63.0f, pal[3 * s + 1] / 63.0f, pal[3 * s + 2] / 63.0f, &h, &sat, &v);
        sat = fminf(1.0f, fmaxf(0.0f, sat * k->rc.sat_mul + k->rc.sat_add));
        v = fminf(1.0f, fmaxf(0.0f, v * k->rc.val_mul + k->rc.val_add));
        /* hsv to rgb */
        const float hp = k->rc.hue / 60.0f, c = v * sat, x = c * (1.0f - fabsf(fmodf(hp, 2.0f) - 1.0f)), m = v - c;
        float r1 = 0.0f, g1 = 0.0f, b1 = 0.0f;
        if (hp < 1.0f) { r1 = c; g1 = x; }
        else if (hp < 2.0f) { r1 = x; g1 = c; }
        else if (hp < 3.0f) { g1 = c; b1 = x; }
        else if (hp < 4.0f) { g1 = x; b1 = c; }
        else if (hp < 5.0f) { r1 = x; b1 = c; }
        else { r1 = c; b1 = x; }
        const float tr = (r1 + m) * 63.0f, tg = (g1 + m) * 63.0f, tb = (b1 + m) * 63.0f;
        int best = s;
        float bestd = 1e9f;
        for (int j = 1; j < 256; j++)
        {
            const float dr = pal[3 * j] - tr, dg = pal[3 * j + 1] - tg, db = pal[3 * j + 2] - tb;
            const float d = 3.0f * dr * dr + 4.0f * dg * dg + 2.0f * db * db;
            if (d < bestd)
            {
                bestd = d;
                best = j;
            }
        }
        out[i] = (unsigned char)best;
    }
    /* index 0 is never drawn (clear): a mark of this table's own, so it never equals a plain fade row */
    out[0] = (unsigned char)(0xA5 ^ (level * 17) ^ (k->variation * 5));
    sprite_recolour_register(out, fade, mask, &k->rc);
    k->made[level] = true;
}

const unsigned char *world_water_splash_remap(const struct Thing *thing, int shade)
{
    if ((water_shader_level == 0) || !RendererIsGPUBackend() || (thing == NULL) ||
        (thing->class_id != TCls_EffectElem) || !splash_model(thing->model) || (engine_palette == NULL) || !fade_tables_ready)
        return NULL;
    if (mask[1] == 0)
    {
        for (int i = 0; i < 256; i++)
        {
            mask[i] = (i != 0);
            identity[i] = (unsigned char)i;
        }
    }
    const unsigned char ext = *slab_ext_ptr(get_slab_number(subtile_slab(thing->mappos.x.stl.num), subtile_slab(thing->mappos.y.stl.num)));
    int variation = (ext == 0) ? game.texture_id : (ext - 1);
    if ((variation < 0) || (variation >= TEXTURE_VARIATIONS_COUNT))
        variation = 0;
    struct SplashKind *k = kind_for(variation);
    if (k == NULL)
        return NULL;
    const int level = (shade < 0) ? (SPL_LIGHTS - 1) : ((shade + 4) / 8 < SPL_LIGHTS - 1 ? (shade + 4) / 8 : SPL_LIGHTS - 1);
    if (!k->made[level])
        make_remap(k, level);
    return k->remap[level];
}

#ifdef __cplusplus
}
#endif
