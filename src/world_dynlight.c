/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_dynlight.c
 *     Coloured dynamic lighting over the 3D view (see world_dynlight.h).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_dynlight.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "bflib_datetm.h"
#include "config_effects.h"
#include "config_creature.h"
#include "config_keeperfx.h"
#include "config_magic.h"
#include "config_objects.h"
#include "engine_camera.h"
#include "engine_lenses.h"
#include "engine_render.h"
#include "game_legacy.h"
#include "game_lghtshdw.h"
#include "globals.h"
#include "light_data.h"
#include "map_columns.h"
#include "slab_data.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_objects.h"
#include "kfx/renderer/RendererManager.h"
#include "world_keepsake.h"
#include "front_simple.h"
#include "world_colours.h"
#include "world_stream.h"
#include "player_data.h"
#include "post_inc.h"

#define DL_MAX_LIGHTS 400

/* each engine light's colour this frame, found from the thing that carries it */
static float light_colour[LIGHTS_COUNT][3];
static uint32_t light_stamp[LIGHTS_COUNT];
static unsigned char light_flicker[LIGHTS_COUNT];
/* VOLUMETRIC_FOG: the lights picked for the mist last time, and how far each has come in (0..1) */
static uint32_t fog_picked[LIGHTS_COUNT];
static float fog_fade[LIGHTS_COUNT];
static uint32_t fog_pick_frame;
static long fog_pick_clock;
static uint32_t dl_frame = 0;

static float level_strength(int level)
{
    static const float s[4] = { 0.0f, 0.5f, 0.8f, 1.1f };
    return s[(level >= 0 && level <= 3) ? level : 0];
}

static void set3(float c[3], float r, float g, float b)
{
    c[0] = r;
    c[1] = g;
    c[2] = b;
}

static TbBool has(const char *name, const char *part)
{
    return (name != NULL) && (strstr(name, part) != NULL);
}

/* a colour by a config name (shots, effects): cold magic blue, poison green, fire orange; 0 if unknown */
static TbBool colour_by_name(const char *name, float c[3])
{
    if (has(name, "LIGHTNING") || has(name, "FREEZE") || has(name, "FROST") || has(name, "ICE") || has(name, "WIND") ||
        has(name, "TELEPORT") || has(name, "ARMOUR") || has(name, "NAVIGATING"))
        set3(c, 0.55f, 0.72f, 1.0f);
    else if (has(name, "POISON") || has(name, "GAS") || has(name, "HEAL") || has(name, "DISEASE"))
        set3(c, 0.55f, 1.0f, 0.4f);
    else if (has(name, "FIRE") || has(name, "FLAME") || has(name, "METEOR") || has(name, "DRAGON") || has(name, "LAVA") ||
             has(name, "BOMB") || has(name, "EXPLOSION") || has(name, "BURN"))
        set3(c, 1.0f, 0.5f, 0.15f);
    else if (has(name, "DRAIN") || has(name, "CHICKEN") || has(name, "HAILSTORM"))
        set3(c, 0.8f, 0.55f, 1.0f);
    else
        return false;
    return true;
}

static void colour_of_thing(const struct Thing *thing, float c[3], unsigned char *flicker)
{
    *flicker = 0;
    set3(c, 1.0f, 0.78f, 0.5f);
    if (world_mode_active() && world_team_effect(thing))
    {
        uint8_t r, g, b;
        if (world_display_colour_rgb(thing->owner, &r, &g, &b))
        {
            set3(c, r / 255.0f, g / 255.0f, b / 255.0f);
            return;
        }
    }
    switch (thing->class_id)
    {
    case TCls_Object:
    {
        const char *name = object_code_name(thing->model);
        const int keepsake = world_keepsake_diamond_colour(thing);
        if (keepsake >= 0)
            world_keepsake_glow_rgb(keepsake, c);
        else if (world_mode_active() && thing->owner < PLAYERS_COUNT &&
            (has(name, "HEARTFLAME") || thing_is_dungeon_heart(thing)))
        {
            /* The object's name carries the original dungeon colour. Match
               the light to the flame that this viewer actually sees. */
            uint8_t r, g, b;
            if (world_display_colour_rgb(thing->owner, &r, &g, &b))
                set3(c, r / 255.0f, g / 255.0f, b / 255.0f);
            else
            {
                const int i = world_display_palette_colour(thing->owner) * 3;
                set3(c, engine_palette[i] / 63.0f, engine_palette[i+1] / 63.0f, engine_palette[i+2] / 63.0f);
            }
        }
        else if (has(name, "HEARTFLAME_BLUE"))
            set3(c, 0.35f, 0.5f, 1.0f);
        else if (has(name, "HEARTFLAME_GREEN"))
            set3(c, 0.4f, 1.0f, 0.35f);
        else if (has(name, "HEARTFLAME_YELLOW"))
            set3(c, 1.0f, 0.9f, 0.3f);
        else if (has(name, "HEARTFLAME_WHITE"))
            set3(c, 0.9f, 0.9f, 1.0f);
        else if (has(name, "HEARTFLAME") || thing_is_dungeon_heart(thing))
            set3(c, 1.0f, 0.3f, 0.22f);
        else if (has(name, "TORCH") || has(name, "CANDLE") || has(name, "FIRE") || has(name, "BRAZIER") ||
                 has(name, "LANTERN"))
        {
            set3(c, 1.0f, 0.58f, 0.25f);
            *flicker = 1;
        }
        else if (!colour_by_name(name, c))
            set3(c, 1.0f, 0.75f, 0.45f);
        break;
    }
    case TCls_Shot:
        if (!colour_by_name(shot_code_name(thing->model), c))
            set3(c, 1.0f, 0.85f, 0.6f);
        break;
    case TCls_Effect:
        if (!colour_by_name(effect_code_name(thing->model), c))
            set3(c, 1.0f, 0.6f, 0.25f);
        break;
    case TCls_EffectElem:
        set3(c, 1.0f, 0.6f, 0.25f);
        break;
    case TCls_Creature:
        if (!strcmp(creature_code_name(thing->model), "WILL_O_WISP"))
        {
            set3(c, 0.17f, 0.35f, 1.0f);
            *flicker = 1;
        }
        else
            set3(c, 1.0f, 0.85f, 0.65f);
        break;
    default:
        break;
    }
}

static void colour_class(ThingClass cls, double cx, double cy, double reach)
{
    const struct StructureList *slist = get_list_for_thing_class(cls);
    if (slist == NULL)
        return;
    long i = slist->index;
    long guard = 0;
    while ((i > 0) && (guard++ < THINGS_COUNT))
    {
        const struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        const unsigned lid = thing->light_id;
        if ((lid == 0) || (lid >= LIGHTS_COUNT))
            continue;
        if ((fabs((double)thing->mappos.x.val - cx) > reach) || (fabs((double)thing->mappos.y.val - cy) > reach))
            continue;
        colour_of_thing(thing, light_colour[lid], &light_flicker[lid]);
        light_stamp[lid] = dl_frame;
    }
}

/* one light: its centre and how far it reaches on screen; false when no part of it is on the view */
static TbBool add_light(double x, double y, double z, double radius, float r, float g, float b, float strength,
                        long view_w, long view_h)
{
    long sx, sy, bk, ax, ay, ab, bx2, by2, bb;
    if (!engine_project_point_margin((long)x, (long)y, (long)z, 100000, &sx, &sy, &bk))
        return false;
    if (lens_mode != 0)
    {
        /* Possession (2026-12-04): a perspective view. The level side points below would land anywhere (one toward
           the camera came out 4-5 times the light's size, and it swung as the camera turned: "spaces light up while
           moving the camera"); a sphere of this radius at this depth is lens * radius / depth across. A light near the
           camera fades out before it passes behind it, rather than going out at once. */
        const double dz = (double)engine_view_depth((long)x, (long)y, (long)z);
        if (dz <= 64.0)
            return false;
        const long ps = (pixel_size > 0) ? pixel_size : 1;
        float rpx = (float)((double)lens * radius / dz / (double)ps);
        const float maxr = 2.0f * (float)(view_w + view_h);
        if (rpx > maxr)
            rpx = maxr;
        if (rpx < 2.0f)
            return false;
        if ((sx + rpx < 0) || (sy + rpx < 0) || (sx - rpx > view_w) || (sy - rpx > view_h))
            return false;
        float near = (float)((dz - 64.0) / (0.5 * radius));
        near = (near < 0.0f) ? 0.0f : (near > 1.0f) ? 1.0f : near;
        near = near * near * (3.0f - 2.0f * near);
        if (strength * near <= 0.003f)
            return false;
        RendererAddWorldLight((float)sx, (float)sy, rpx, (int32_t)bk, (float)radius, r, g, b, strength * near);
        return true;
    }
    if (!engine_project_point_margin((long)(x + radius), (long)y, (long)z, 100000, &ax, &ay, &ab) ||
        !engine_project_point_margin((long)x, (long)(y + radius), (long)z, 100000, &bx2, &by2, &bb))
        return false;
    /* a level vector's sideways part on the screen is the camera's turn alone: the two axes' add up to the radius */
    const float rx = (float)(ax - sx), ry = (float)(bx2 - sx);
    const float rpx = sqrtf(rx * rx + ry * ry);
    if (rpx < 2.0f)
        return false;
    if ((sx + rpx < 0) || (sy + rpx < 0) || (sx - rpx > view_w) || (sy - rpx > view_h))
        return false;
    RendererAddWorldLight((float)sx, (float)sy, rpx, (int32_t)bk, (float)radius, r, g, b, strength);
    return true;
}

void world_dynlight_iso(const struct Camera *cam, long view_cells)
{
    const int level = dynamic_light_level;
    if ((level <= 0) || (cam == NULL))
        return;
    dl_frame++;
    if (dl_frame == 0)
    {
        memset(light_stamp, 0, sizeof(light_stamp));
        dl_frame = 1;
    }
    const float ls = level_strength(level);
    const double cx = (double)cam->mappos.x.val, cy = (double)cam->mappos.y.val;
    long reach_slb = view_cells / STL_PER_SLB + 6;
    if (reach_slb < 10) reach_slb = 10;
    if (reach_slb > 48) reach_slb = 48;
    const double reach = (double)(reach_slb * STL_PER_SLB * COORD_PER_STL);
    long view_w = 0, view_h = 0;
    engine_view_size(&view_w, &view_h);
    colour_class(TCls_Object, cx, cy, reach + 3000.0);
    colour_class(TCls_Shot, cx, cy, reach + 3000.0);
    colour_class(TCls_Effect, cx, cy, reach + 3000.0);
    colour_class(TCls_EffectElem, cx, cy, reach + 3000.0);
    colour_class(TCls_Creature, cx, cy, reach + 3000.0);
    /* the flicker's and the lava glows' angles, wrapped in doubles (2026-12-05: the seconds restarted every 1000 s,
     * and every torch and lava glow jumped then) */
    const double secs = (double)LbTimerClock() / 1000.0;
    const float a11 = (float)fmod(secs * 11.0, 2.0 * M_PI), a23 = (float)fmod(secs * 23.0, 2.0 * M_PI);
    const float a17 = (float)fmod(secs * 1.7, 2.0 * M_PI);
    int added = 0;
    /* the engine's lights */
    for (int i = 1; (i < LIGHTS_COUNT) && (added < DL_MAX_LIGHTS); i++)
    {
        const struct Light *lgt = &game.lish.lights[i];
        if (((lgt->flags & LgtF_Allocated) == 0) || (lgt->radius == 0) || (lgt->intensity == 0))
            continue;
        const double lx = (double)lgt->mappos.x.val, ly = (double)lgt->mappos.y.val;
        if ((fabs(lx - cx) > reach + lgt->radius) || (fabs(ly - cy) > reach + lgt->radius))
            continue;
        float c[3] = { 1.0f, 0.78f, 0.5f };
        float k = (float)lgt->intensity / 40.0f;
        k = (k < 0.3f) ? 0.3f : (k > 1.3f) ? 1.3f : k;
        if (light_stamp[i] == dl_frame)
        {
            memcpy(c, light_colour[i], sizeof(c));
            if (light_flicker[i])
                k *= 0.9f + 0.06f * sinf(a11 + (float)i * 1.7f) + 0.04f * sinf(a23 + (float)i * 0.9f);
        }
        if (add_light(lx, ly, (double)lgt->mappos.z.val, (double)lgt->radius * 1.15, c[0], c[1], c[2],
                      0.75f * k * ls, view_w, view_h))
            added++;
    }
    /* lava glows: a light for each 2x2 slabs with lava */
    const long csx = (long)cx / (STL_PER_SLB * COORD_PER_STL), csy = (long)cy / (STL_PER_SLB * COORD_PER_STL);
    for (long gy = (csy - reach_slb) & ~1L; (gy <= csy + reach_slb) && (added < DL_MAX_LIGHTS); gy += 2)
        for (long gx = (csx - reach_slb) & ~1L; (gx <= csx + reach_slb) && (added < DL_MAX_LIGHTS); gx += 2)
        {
            int lava = 0;
            for (int k = 0; k < 4; k++)
            {
                const long sx = gx + (k & 1), sy = gy + (k >> 1);
                if ((sx < 0) || (sy < 0))
                    continue;
                const struct SlabMap *slb = get_slabmap_block(sx, sy);
                lava += (!slabmap_block_invalid(slb) && (slb->kind == SlbT_LAVA));
            }
            if (lava == 0)
                continue;
            const double x = (double)((gx + 1) * STL_PER_SLB * COORD_PER_STL);
            const double y = (double)((gy + 1) * STL_PER_SLB * COORD_PER_STL);
            /* (each glow's own angle kept small: endless slab numbers are ~5e5, so gx * 7 + gy * 13 was ~1e7, where a
             * float has 1-radian steps, and the glows' pulse jumped instead of easing) */
            const float pulse = 0.92f + 0.08f * sinf(a17 + (float)((gx * 7 + gy * 13) % 4096));
            if (add_light(x, y, 160.0, 1700.0, 1.0f, 0.36f, 0.08f, (0.18f + 0.08f * (float)lava) * ls * pulse,
                          view_w, view_h))
                added++;
        }
    if ((getenv("KFX_DYNLIGHT_DEBUG") != NULL) && ((dl_frame % 120) == 0))
        JUSTMSG("Dynamic light: %d lights handed over", added);
}

/* VOLUMETRIC_FOG (2026-12-06): the strongest engine lights near the camera, for the fog to be lit by, 8 floats each:
   x, y (subtiles from ox, oy), z (cubes), reach (subtiles), colour, strength. Their colours as the dynamic lighting's,
   looked up here as well (it may be off). The lava glows are left out: the fog map's lava glows by itself. */
int world_dynlight_fog_pick(const struct Camera *cam, long view_cells, long ox, long oy, float *out, int max)
{
    if ((cam == NULL) || (out == NULL) || (max <= 0))
        return 0;
    if (max > 16)
        max = 16;
    dl_frame++;
    if (dl_frame == 0)
    {
        memset(light_stamp, 0, sizeof(light_stamp));
        dl_frame = 1;
    }
    const double cx = (double)cam->mappos.x.val, cy = (double)cam->mappos.y.val;
    long reach_slb = view_cells / STL_PER_SLB + 4;
    if (reach_slb < 8) reach_slb = 8;
    if (reach_slb > 40) reach_slb = 40;
    const double reach = (double)(reach_slb * STL_PER_SLB * COORD_PER_STL);
    colour_class(TCls_Object, cx, cy, reach + 3000.0);
    colour_class(TCls_Shot, cx, cy, reach + 3000.0);
    colour_class(TCls_Effect, cx, cy, reach + 3000.0);
    colour_class(TCls_Creature, cx, cy, reach + 3000.0);
    const double secs = (double)LbTimerClock() / 1000.0;
    const float a11 = (float)fmod(secs * 11.0, 2.0 * M_PI), a23 = (float)fmod(secs * 23.0, 2.0 * M_PI);
    /* (2026-12-12, the user: "Volumetric Fog causes torch light to flicker on and off constantly". With more lights in
       view than the mist takes, a torch's own flicker moved it in and out of the picked ones every frame. Now they are
       ranked by their steady strength, the ones picked last time keep their place unless another is a third stronger,
       and a newly picked one comes in over a third of a second.) */
    const long clock_now = LbTimerClock();
    float fade_step = (fog_pick_clock == 0) ? 1.0f : (float)(clock_now - fog_pick_clock) / 330.0f;
    fade_step = (fade_step < 0.0f) ? 0.0f : (fade_step > 1.0f) ? 1.0f : fade_step;
    fog_pick_clock = clock_now;
    const uint32_t last_pick = fog_pick_frame;
    fog_pick_frame = dl_frame;
    float score[16];
    int picked[16];
    float shine[16];
    int count = 0;
    for (int i = 1; i < LIGHTS_COUNT; i++)
    {
        const struct Light *lgt = &game.lish.lights[i];
        if (((lgt->flags & LgtF_Allocated) == 0) || (lgt->radius == 0) || (lgt->intensity == 0))
            continue;
        const double lx = (double)lgt->mappos.x.val, ly = (double)lgt->mappos.y.val;
        const double dx = lx - cx, dy = ly - cy;
        if ((fabs(dx) > reach + lgt->radius) || (fabs(dy) > reach + lgt->radius))
            continue;
        float c[3] = { 1.0f, 0.78f, 0.5f };
        float k = (float)lgt->intensity / 40.0f;
        k = (k < 0.3f) ? 0.3f : (k > 1.3f) ? 1.3f : k;
        float lit = k; /* (its strength this frame; k stays steady for the ranking) */
        if (light_stamp[i] == dl_frame)
        {
            memcpy(c, light_colour[i], sizeof(c));
            if (light_flicker[i])
                lit *= 0.9f + 0.06f * sinf(a11 + (float)i * 1.7f) + 0.04f * sinf(a23 + (float)i * 0.9f);
        }
        /* the most light near the middle of the view */
        const double rad = (double)lgt->radius * 1.15;
        float s = (float)((double)k * rad / (rad + sqrt(dx * dx + dy * dy)));
        if ((last_pick != 0) && (fog_picked[i] == last_pick))
            s *= 1.35f;
        int at = count;
        while ((at > 0) && (score[at - 1] < s))
            at--;
        if (at >= max)
            continue;
        const int last = (count < max) ? count : max - 1;
        for (int j = last; j > at; j--)
        {
            score[j] = score[j - 1];
            picked[j] = picked[j - 1];
            shine[j] = shine[j - 1];
            memcpy(&out[8 * j], &out[8 * (j - 1)], 8 * sizeof(float));
        }
        score[at] = s;
        picked[at] = i;
        shine[at] = lit;
        float *o = &out[8 * at];
        o[0] = (float)(lx / COORD_PER_STL - (double)ox);
        o[1] = (float)(ly / COORD_PER_STL - (double)oy);
        o[2] = (float)lgt->mappos.z.val / (float)COORD_PER_STL;
        o[3] = (float)(rad / COORD_PER_STL);
        o[4] = c[0];
        o[5] = c[1];
        o[6] = c[2];
        o[7] = lit;
        if (count < max)
            count++;
    }
    for (int j = 0; j < count; j++)
    {
        const int i = picked[j];
        if (fog_picked[i] != last_pick)
            fog_fade[i] = 0.0f; /* (newly picked) */
        fog_fade[i] = (fog_fade[i] + fade_step > 1.0f) ? 1.0f : fog_fade[i] + fade_step;
        fog_picked[i] = dl_frame;
        out[8 * j + 7] = shine[j] * fog_fade[i];
    }
    return count;
}
