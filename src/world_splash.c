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
#include "custom_sprites.h"
#include "thing_data.h"
#include "thing_list.h"
#include "creature_submerge.h"
#include "thing_creature.h"
#include "engine_arrays.h"
#include "creature_graphics.h"
#include "vidmode.h"
#include "world_grade.h"
#include "kfx/renderer/RendererManager.h"
#include "world_undead.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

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
    if (!thing || thing->class_id != TCls_EffectElem || !water_splash_model(thing->model) ||
        !engine_palette || !fade_tables_ready) return NULL;
    const TbBool blood = (thing->flags & TAF_BloodySplash) != 0;
    if (!blood && (!water_shader_level || !RendererIsGPUBackend())) return NULL;
    if (mask[1] == 0)
    {
        for (int i = 0; i < 256; i++)
        {
            mask[i] = (i != 0);
            identity[i] = (unsigned char)i;
        }
    }
    const unsigned char ext = (*slab_ext_ptr(get_slab_number(subtile_slab(thing->mappos.x.stl.num), subtile_slab(thing->mappos.y.stl.num)))) & 0x1F;
    int variation = (ext == 0) ? game.texture_id : (ext - 1);
    if ((variation < 0) || (variation >= TEXTURE_VARIATIONS_COUNT))
        variation = 0;
    /* Reserve a tint so a map with many water colours cannot exhaust the
     * regular splash cache and turn the pool's spray pale blue. */
    static struct SplashKind crimson = { .variation = BLOODY_POOL_SET,
        .rc = { .hue = 356.0f, .sat_mul = 0.10f, .sat_add = 0.85f, .val_mul = 0.92f, .val_add = 0.06f } };
    struct SplashKind *k = blood ? &crimson : kind_for(variation);
    if (k == NULL)
        return NULL;
    const int level = (shade < 0) ? (SPL_LIGHTS - 1) : ((shade + 4) / 8 < SPL_LIGHTS - 1 ? (shade + 4) / 8 : SPL_LIGHTS - 1);
    if (!k->made[level])
        make_remap(k, level);
    return k->remap[level];
}

/* The Sahuagin's skin (2026-12-15, the user: "Replace its bright green colors with Blue-gray"). The game's palette
 * has no blue-grey (its only bluish colours are pale lavenders), so its sprites keep their green pixels and are drawn
 * through these tables: the palette's greens (hues 65-175 degrees, and the olive lights 51-65) become a blue-grey of their own value
 * on the graphics card (sprite_recolour); the software renderer draws the nearest palette colours. One table a shade
 * level (nine, 0 to 32 by 4), made when first wanted. */
#define SKIN_LIGHTS 9
static unsigned char skin_mask[256];
static unsigned char skin_remap[SKIN_LIGHTS][256];
static TbBool skin_made[SKIN_LIGHTS];
static TbBool skin_mask_made;
static const struct SpriteRecolour skin_rc = {212.0f, 0.0f, 0.20f, 0.92f, 0.03f};

static void skin_make(int level)
{
    const unsigned char *pal = engine_palette;
    const unsigned char *fade = (level < SKIN_LIGHTS - 1) ? &pixmap.fade_tables[256 * (4 * level)] : identity;
    unsigned char *out = skin_remap[level];
    for (int i = 0; i < 256; i++)
    {
        const int s = fade[i];
        if (!skin_mask[i])
        {
            out[i] = (unsigned char)s;
            continue;
        }
        float h, sat, v;
        rgb_to_hsv(pal[3 * s] / 63.0f, pal[3 * s + 1] / 63.0f, pal[3 * s + 2] / 63.0f, &h, &sat, &v);
        sat = fminf(1.0f, fmaxf(0.0f, sat * skin_rc.sat_mul + skin_rc.sat_add));
        v = fminf(1.0f, fmaxf(0.0f, v * skin_rc.val_mul + skin_rc.val_add));
        const float hp = skin_rc.hue / 60.0f, c = v * sat, x = c * (1.0f - fabsf(fmodf(hp, 2.0f) - 1.0f)), m = v - c;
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
    out[0] = (unsigned char)(0x5A ^ (level * 29)); /* (never drawn: keeps the table apart from a plain fade row) */
    sprite_recolour_register(out, fade, skin_mask, &skin_rc);
    skin_made[level] = true;
}

/* The afterimages Speed and Teleport leave (thing_effects.c: effect elements copying the creature's sprite, 2026-12-15
 * the user: "The afterimage caused by the Speed spell still shows the green sprites"): true for an effect element
 * showing one of a water creature's animations. Their sprites are listed once a game (the kinds' graphics are set when
 * the configs load). */
#define SKIN_SPRITES_MAX 128
static int32_t skin_sprites[SKIN_SPRITES_MAX];
static int skin_sprites_count = -1;
static long skin_sprites_kinds;

static TbBool skin_afterimage(const struct Thing *thing)
{
    if ((skin_sprites_count < 0) || (skin_sprites_kinds != game.conf.crtr_conf.model_count))
    {
        skin_sprites_count = 0;
        skin_sprites_kinds = game.conf.crtr_conf.model_count;
        for (ThingModel k = 1; k < game.conf.crtr_conf.model_count; k++)
        {
            if (!creature_submerge_model(k))
                continue;
            for (int cgi = 0; cgi < CREATURE_GRAPHICS_INSTANCES; cgi++)
            {
                if ((cgi == CGI_QuerySymbol) || (cgi == CGI_HandSymbol))
                    continue;
                const int32_t spr = get_td_animation_sprite(get_creature_model_graphics(k, cgi));
                if ((spr <= 0) || (skin_sprites_count >= SKIN_SPRITES_MAX))
                    continue;
                skin_sprites[skin_sprites_count++] = spr;
            }
        }
    }
    for (int i = 0; i < skin_sprites_count; i++)
        if ((int32_t)thing->anim_sprite == skin_sprites[i])
            return true;
    return false;
}

/* The Hags use sprite-local neutral and night colours. Use the regular fade for
 * the rest of the sprite and pearl shades as the indexed software fallback. */
static const unsigned char *hag_remap(int shade, TbBool night)
{
    static const unsigned char pearl[SILVER_COUNT] = {85,86,87,88,89,90,91,92,92,204,204,205};
    static unsigned char tables[2][33][256];
    static unsigned char colours[2][33][3 * 256];
    static TbBool made[2][33];
    const int light = (shade < 0 || shade > 32) ? 32 : shade;
    const int kind = night ? 1 : 0;
    unsigned char *row = tables[kind][light];
    unsigned char *rgb = colours[kind][light];
    if (!made[kind][light])
    {
        unsigned char levels[256] = {0};
        for (int i = 0; i < 256; i++)
        {
            int base = i;
            if (!night && i >= SILVER_FIRST && i < SILVER_FIRST + SILVER_COUNT)
            {
                const int k = i - SILVER_FIRST;
                base = pearl[k];
                const int value = (sprite_silver_levels[k] * light + 16) / 32;
                levels[i] = 1;
                memset(rgb + 3 * i, value, 3);
            }
            row[i] = light == 32 ? (unsigned char)base : pixmap.fade_tables[256 * light + base];
        }
        /* The transparent entry distinguishes each row from an ordinary fade. */
        if (night)
        {
            for (int i = 0; i < NIGHT_COUNT; i++)
            {
                const struct NightInk *ink = &night_inks[i];
                const int k = ink->index;
                row[k] = light == 32 ? ink->fallback : pixmap.fade_tables[256 * light + ink->fallback];
                levels[k] = 1;
                rgb[3 * k] = (ink->r * light + 16) / 32;
                rgb[3 * k + 1] = (ink->g * light + 16) / 32;
                rgb[3 * k + 2] = (ink->b * light + 16) / 32;
            }
        }
        row[0] = (unsigned char)((night ? 0x70 : 0xB0) + light);
        sprite_recolour_register_rgb(row, levels, rgb);
        made[kind][light] = true;
    }
    return row;
}

/* Keep the rock facets in the dirt ramp under changing dungeon light.
 * Quantize to warm shades in software and preserve RGB on GPU renderers.
 * Legacy stone sprites used lavender indices in place of the soil colours. */
static const unsigned char *earth_remap(int shade)
{
    static const unsigned char soil[] = {2,81,82,83,84,152,155,157,158,159,123,124,125,126,216,217,218,203,28};
    static const unsigned char legacy[] = {86,87,88,89,90,91,92,93,94,95,204,205,206,207,208,209,210,211};
    static unsigned char tables[33][256], colours[33][3*256];
    static TbBool made[33];
    const int light = shade<0 ? 32 : min(shade,32);
    unsigned char *row = tables[light];
    if (!made[light])
    {
        unsigned char levels[256] = {0};
        unsigned char *rgb = colours[light];
        for (int i=0; i<256; i++)
            row[i] = light == 32 ? i : pixmap.fade_tables[256*light+i];
        for (int k=0; k<(int)sizeof(soil); k++)
        {
            const int ix = soil[k];
            const int value = (engine_palette[3*ix] * (light+2) + 17)/34;
            int best = 0;
            for (int j=1; j<(int)sizeof(soil); j++)
                if (abs(engine_palette[3*soil[j]]-value)<abs(engine_palette[3*soil[best]]-value))
                    best = j;
            row[ix] = light == 32 ? ix : soil[best];
            levels[ix] = 1;
            for (int c=0; c<3; c++)
                rgb[3*ix+c] = (engine_palette[3*ix+c]*4*(light+2)+17)/34;
            if (k > 0)
            {
                const int old = legacy[k-1];
                levels[old] = 1;
                row[old] = row[ix];
                memcpy(rgb+3*old,rgb+3*ix,3);
            }
        }
        row[0] = 0x40 + light;
        sprite_recolour_register_rgb(row,levels,rgb);
        made[light] = true;
    }
    return row;
}

const unsigned char *world_creature_skin_remap(const struct Thing *thing, int shade)
{
    if ((thing == NULL) || (engine_palette == NULL) || !fade_tables_ready)
        return NULL;
    if ((thing->class_id == TCls_Creature || thing->class_id == TCls_DeadCreature) &&
        !strcmp(creature_code_name(thing->model),"EARTH_ELEMENTAL"))
        return earth_remap(shade);
    if (custom_sprite_uses_silver(thing->anim_sprite))
        return hag_remap(shade, false);
    if (custom_sprite_uses_night(thing->anim_sprite))
        return hag_remap(shade, true);
    if (thing->class_id == TCls_EffectElem)
    {
        if (!skin_afterimage(thing))
            return NULL;
    } else
    if (((thing->class_id != TCls_Creature) && (thing->class_id != TCls_DeadCreature)) ||
        !creature_submerge_model(thing->model))
        return NULL;
    if (!skin_mask_made)
    {
        for (int i = 0; i < 256; i++)
        {
            identity[i] = (unsigned char)i;
            float h, sat, v;
            rgb_to_hsv(engine_palette[3 * i] / 63.0f, engine_palette[3 * i + 1] / 63.0f, engine_palette[3 * i + 2] / 63.0f,
                &h, &sat, &v);
            /* the greens, and the olive-yellow lights of the scales (not the darker browns of the spear and the cloth) */
            skin_mask[i] = (i != 0) && (h <= 175.0f) && (sat >= 0.15f) &&
                (((h >= 65.0f) && (v >= 0.05f)) || ((h >= 51.0f) && (v >= 0.30f)));
        }
        skin_mask_made = true;
    }
    const int level = (shade < 0) ? (SKIN_LIGHTS - 1) : ((shade + 2) / 4 < SKIN_LIGHTS - 1 ? (shade + 2) / 4 : SKIN_LIGHTS - 1);
    if (!skin_made[level])
        skin_make(level);
    return skin_remap[level];
}

#ifdef __cplusplus
}
#endif
