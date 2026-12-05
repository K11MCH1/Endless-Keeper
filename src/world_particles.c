/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_particles.c
 *     Particles over the 3D view (see world_particles.h).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_particles.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "bflib_datetm.h"
#include "config_keeperfx.h"
#include "engine_camera.h"
#include "engine_render.h"
#include "game_legacy.h"
#include "game_lghtshdw.h"
#include "globals.h"
#include "map_columns.h"
#include "slab_data.h"
#include "thing_data.h"
#include "thing_list.h"
#include "kfx/renderer/RendererManager.h"
#include "post_inc.h"

enum ParticleKind { PK_Ember = 0, PK_Dust, PK_Spark };

struct Particle {
    double x, y;         /* map coordinates (doubles: endless worlds' coordinates are far too big for floats) */
    float z;             /* height */
    float vx, vy, vz;    /* per second */
    float age, life;     /* seconds */
    float size;          /* map units across */
    float r, g, b;       /* its colour (dust: already lit) */
    float seed;          /* 0..1, for flicker and sway */
    unsigned char kind;
};

#define WP_MAX 2400
static struct Particle wp[WP_MAX];
static int wp_count = 0;

/* own random numbers: the game's synced ones are never touched */
static uint32_t wp_rng = 0x9E3779B9u;
static float frand(void)
{
    wp_rng ^= wp_rng << 13;
    wp_rng ^= wp_rng >> 17;
    wp_rng ^= wp_rng << 5;
    return (float)(wp_rng & 0xFFFFFF) / 16777216.0f;
}
static float frange(float a, float b) { return a + (b - a) * frand(); }
static float wp_smooth(float x)   /* 0..1 eased at both ends (GLSL smoothstep(0, 1, x)) */
{
    x = (x < 0.0f) ? 0.0f : (x > 1.0f) ? 1.0f : x;
    return x * x * (3.0f - 2.0f * x);
}

/* what was seen last frame: each slab's kind and health, each creature's health */
static uint32_t wp_frame = 0;
/* a 256 x 256 ring by slab position (the view reaches at most 97 slabs across, so no two slabs share a cell in a
 * frame; endless worlds' map sizes are virtual and huge, so never one cell per map slab) */
#define WP_RING 256
static uint16_t slab_health[WP_RING * WP_RING];
static unsigned char slab_kind[WP_RING * WP_RING];
static uint32_t slab_seen[WP_RING * WP_RING];
static int32_t slab_at_x[WP_RING * WP_RING];
static int32_t slab_at_y[WP_RING * WP_RING];
static int32_t crtr_health[THINGS_COUNT];
static int32_t crtr_born[THINGS_COUNT];
static uint32_t crtr_seen[THINGS_COUNT];
static TbClockMSec wp_clock = 0;
static long dbg_dust = 0, dbg_cloud = 0, dbg_hits = 0, dbg_crtr = 0, dbg_seen = 0;

static int level_cap(int level)
{
    static const int cap[4] = { 0, 600, 1200, WP_MAX };
    return cap[(level >= 0 && level <= 3) ? level : 0];
}
static float level_rate(int level)
{
    static const float rate[4] = { 0.0f, 0.5f, 1.0f, 1.6f };
    return rate[(level >= 0 && level <= 3) ? level : 0];
}

static struct Particle *wp_new(int cap, unsigned char kind)
{
    if (wp_count >= cap)
        return NULL;
    struct Particle *p = &wp[wp_count++];
    memset(p, 0, sizeof(*p));
    p->kind = kind;
    p->seed = frand();
    return p;
}

static float light_at(double x, double y)
{
    const long stl_x = (long)x / COORD_PER_STL, stl_y = (long)y / COORD_PER_STL;
    if ((stl_x < 0) || (stl_y < 0) || (stl_x >= game.map_subtiles_x) || (stl_y >= game.map_subtiles_y))
        return 0.5f;
    float l = (float)get_subtile_lightness(&game.lish, stl_x, stl_y) / 8192.0f;
    return (l < 0.35f) ? 0.35f : (l > 1.3f) ? 1.3f : l;
}

static TbBool slab_is_diggable_kind(int kind)
{
    return (kind == SlbT_EARTH) || (kind == SlbT_TORCHDIRT) || (kind == SlbT_GOLD) || (kind == SlbT_DENSEGOLD);
}

static void spawn_dust(int cap, double x, double y, float z, float spread, float out_x, float out_y, int n)
{
    const float l = light_at(x, y);
    for (int i = 0; i < n; i++)
    {
        struct Particle *p = wp_new(cap, PK_Dust);
        if (p == NULL)
            return;
        p->x = x + frange(-spread, spread);
        p->y = y + frange(-spread, spread);
        p->z = z + frange(-120.0f, 160.0f);
        p->vx = out_x * frange(60.0f, 220.0f) + frange(-60.0f, 60.0f);
        p->vy = out_y * frange(60.0f, 220.0f) + frange(-60.0f, 60.0f);
        p->vz = frange(-30.0f, 120.0f);
        p->life = frange(1.2f, 2.2f);
        p->size = frange(180.0f, 300.0f);
        const float tone = frange(0.85f, 1.1f);
        p->r = 0.78f * tone * l;
        p->g = 0.68f * tone * l;
        p->b = 0.54f * tone * l;
    }
}

static void emit_round(long cx_slb, long cy_slb, long reach, float dt, int cap, float rate, TbBool watch)
{
    const long x0 = cx_slb - reach, x1 = cx_slb + reach, y0 = cy_slb - reach, y1 = cy_slb + reach;
    int dug_events = 0;
    for (long sy = y0; sy <= y1; sy++)
        for (long sx = x0; sx <= x1; sx++)
        {
            if ((sx < 0) || (sy < 0))
                continue;
            const struct SlabMap *slb = get_slabmap_block(sx, sy);
            if (slabmap_block_invalid(slb))
                continue;
            const long i = (sy & (WP_RING - 1)) * WP_RING + (sx & (WP_RING - 1));
            const double bx = (double)((sx * STL_PER_SLB + 1) * COORD_PER_STL) + COORD_PER_STL / 2;
            const double by = (double)((sy * STL_PER_SLB + 1) * COORD_PER_STL) + COORD_PER_STL / 2;
            /* embers off lava */
            if (slb->kind == SlbT_LAVA)
            {
                float want = 1.8f * rate * dt;
                while (want > 0.0f)
                {
                    long qx, qy, qb;
                    if ((frand() < want) && engine_project_point((long)bx, (long)by, 0, &qx, &qy, &qb))
                    {
                        struct Particle *p = wp_new(cap, PK_Ember);
                        if (p == NULL)
                            break;
                        p->x = bx + frange(-384.0f, 384.0f);
                        p->y = by + frange(-384.0f, 384.0f);
                        struct Coord3d pos;
                        pos.x.val = (MapCoord)p->x;
                        pos.y.val = (MapCoord)p->y;
                        pos.z.val = 0;
                        p->z = (float)get_floor_height_at(&pos) + 20.0f;
                        p->vx = frange(-40.0f, 40.0f);
                        p->vy = frange(-40.0f, 40.0f);
                        p->vz = frange(180.0f, 420.0f);
                        p->life = frange(1.0f, 2.2f);
                        p->size = frange(64.0f, 104.0f);
                        p->r = 1.0f;
                        p->g = frange(0.45f, 0.7f);
                        p->b = frange(0.08f, 0.2f);
                    }
                    want -= 1.0f;
                }
            }
            /* dust where Imps dig, and a cloud where ground is dug out */
            const TbBool seen_before = watch && (slab_seen[i] + 1 == wp_frame) && (slab_at_x[i] == sx) &&
                                       (slab_at_y[i] == sy);
            if (seen_before && (dug_events < 8))
            {
                if ((slab_kind[i] == slb->kind) && slab_is_diggable_kind(slb->kind) && (slb->health < slab_health[i]))
                {
                    /* which side: unknown, so a side open to the air */
                    static const int side[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
                    const int first = (int)(frand() * 4.0f) & 3;
                    for (int k = 0; k < 4; k++)
                    {
                        const int s = (first + k) & 3;
                        const struct SlabMap *nb = get_slabmap_block(sx + side[s][0], sy + side[s][1]);
                        if (slabmap_block_invalid(nb) || slab_is_diggable_kind(nb->kind) || (nb->kind == SlbT_ROCK))
                            continue;
                        dbg_dust++;
                        spawn_dust(cap, bx + side[s][0] * 420.0f, by + side[s][1] * 420.0f, 520.0f, 200.0f,
                                   (float)side[s][0], (float)side[s][1], (int)(6.0f * rate + 0.5f));
                        break;
                    }
                    dug_events++;
                }
                else if (slab_is_diggable_kind(slab_kind[i]) && !slab_is_diggable_kind(slb->kind) &&
                         (slb->kind != SlbT_ROCK) && (slb->kind != SlbT_LAVA) && (slb->kind != SlbT_WATER))
                {
                    dbg_cloud++;
                    spawn_dust(cap, bx, by, 380.0f, 330.0f, 0.0f, 0.0f, (int)(22.0f * rate + 0.5f));
                    dug_events++;
                }
            }
            slab_kind[i] = (unsigned char)slb->kind;
            slab_health[i] = (uint16_t)((slb->health < 0) ? 0 : (slb->health > 65535) ? 65535 : slb->health);
            slab_seen[i] = wp_frame;
            slab_at_x[i] = (int32_t)sx;
            slab_at_y[i] = (int32_t)sy;
        }
}

static void emit_sparks(double cx, double cy, double reach, int cap, float rate, TbBool watch)
{
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long i = slist->index;
    long guard = 0;
    while ((i > 0) && (guard++ < THINGS_COUNT))
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        const long idx = i;
        i = thing->next_of_class;
        if ((idx <= 0) || (idx >= THINGS_COUNT))
            continue;
        const double tx = (double)thing->mappos.x.val, ty = (double)thing->mappos.y.val;
        if ((fabs(tx - cx) > reach) || (fabs(ty - cy) > reach))
            continue;
        const int32_t health = (int32_t)thing->health;
        dbg_crtr++;
        if (crtr_seen[idx] + 1 == wp_frame)
            dbg_seen++;
        if (watch && (crtr_seen[idx] + 1 == wp_frame) && (crtr_born[idx] == thing->creation_turn) &&
            (health < crtr_health[idx]) && (health >= 0))
        {
            const struct SlabMap *under = get_slabmap_block(subtile_slab(thing->mappos.x.stl.num),
                                                            subtile_slab(thing->mappos.y.stl.num));
            if (slabmap_block_invalid(under) || (under->kind != SlbT_LAVA)) /* (not the steady burn of lava) */
            {
                dbg_hits++;
                const float h = (float)thing->mappos.z.val + (float)thing->clipbox_size_z * 0.55f;
                const int n = (int)(frange(10.0f, 16.0f) * rate + 0.5f);
                for (int k = 0; k < n; k++)
                {
                    struct Particle *p = wp_new(cap, PK_Spark);
                    if (p == NULL)
                        break;
                    const float a = frange(0.0f, 6.2832f), sp = frange(500.0f, 1300.0f);
                    p->x = tx + frange(-40.0f, 40.0f);
                    p->y = ty + frange(-40.0f, 40.0f);
                    p->z = h + frange(-60.0f, 60.0f);
                    p->vx = cosf(a) * sp;
                    p->vy = sinf(a) * sp;
                    p->vz = frange(200.0f, 900.0f);
                    p->life = frange(0.4f, 0.8f);
                    p->size = frange(56.0f, 84.0f);
                    p->r = 1.0f;
                    p->g = frange(0.8f, 0.95f);
                    p->b = frange(0.45f, 0.65f);
                }
            }
        }
        crtr_health[idx] = health;
        crtr_born[idx] = thing->creation_turn;
        crtr_seen[idx] = wp_frame;
    }
}

static void move_particles(float dt)
{
    int out = 0;
    for (int i = 0; i < wp_count; i++)
    {
        struct Particle p = wp[i];
        p.age += dt;
        if (p.age >= p.life)
            continue;
        switch (p.kind)
        {
        case PK_Ember:
            p.vz += 40.0f * dt;
            p.vx += sinf(p.age * 5.0f + p.seed * 20.0f) * 60.0f * dt;
            p.vy += cosf(p.age * 4.3f + p.seed * 13.0f) * 60.0f * dt;
            break;
        case PK_Dust:
            p.vx *= expf(-1.8f * dt);
            p.vy *= expf(-1.8f * dt);
            p.vz = p.vz * expf(-1.8f * dt) - 90.0f * dt;
            break;
        default: /* spark */
            p.vz -= 2600.0f * dt;
            p.vx *= expf(-1.0f * dt);
            p.vy *= expf(-1.0f * dt);
            break;
        }
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.z += p.vz * dt;
        if ((p.kind == PK_Spark) && (p.z < 0.0f))
        {
            p.z = 0.0f;
            p.vz = -p.vz * 0.3f;
            p.vx *= 0.5f;
            p.vy *= 0.5f;
        }
        wp[out++] = p;
    }
    wp_count = out;
}

static void hand_to_renderer(void)
{
    for (int i = 0; i < wp_count; i++)
    {
        const struct Particle *p = &wp[i];
        long sx, sy, bucket, ox, oy, ob;
        if (!engine_project_point((long)p->x, (long)p->y, (long)p->z, &sx, &sy, &bucket))
            continue;
        if (!engine_project_point((long)(p->x + p->size), (long)p->y, (long)p->z, &ox, &oy, &ob))
            continue;
        float px = sqrtf((float)((ox - sx) * (ox - sx) + (oy - sy) * (oy - sy)));
        const float t = p->age / p->life;
        float r = p->r, g = p->g, b = p->b, a;
        int additive = 1;
        switch (p->kind)
        {
        case PK_Ember:
        {
            /* Endless Keeper (2026-12-05, user: lava shapes "popping in and out too instantly. Not transitional like
             * some others"): an ember swells in over its first 0.45 s (it was at full size and brightness in 0.17 s)
             * and eases out at the end; its flicker is slower and shallower (it twinkled 3.7 times a second by 25%) */
            const float grow = wp_smooth(p->age / 0.45f);
            const float flick = 0.9f + 0.1f * sinf(p->age * 7.0f + p->seed * 40.0f);
            const float k = wp_smooth((1.0f - t) * 2.5f) * powf(1.0f - t, 0.8f) * flick * grow;
            g *= (1.0f - 0.6f * t);
            b *= (1.0f - 0.8f * t);
            a = k;
            px *= (0.55f + 0.45f * grow) * (1.0f - 0.4f * t);
            break;
        }
        case PK_Dust:
            /* (2026-12-05: thickens over 0.35 s instead of 0.12 s; dark puffs drifting over lava popped in) */
            a = 0.6f * (1.0f - t) * wp_smooth(p->age / 0.35f);
            px *= 1.0f + 0.8f * t;
            additive = 0;
            break;
        default:
            a = 1.0f - t;
            break;
        }
        if (px < 1.5f)
            px = 1.5f;
        RendererAddWorldParticle((float)sx, (float)sy, px, (int32_t)bucket, r, g, b, a, additive);
    }
}

void world_particles_iso(const struct Camera *cam, long view_cells)
{
    const int level = particles_level;
    const TbClockMSec now = LbTimerClock();
    float dt = (wp_clock == 0) ? 0.0f : (float)(now - wp_clock) / 1000.0f;
    wp_clock = now;
    if ((dt < 0.0f) || (dt > 0.1f))
        dt = (dt > 0.1f) ? 0.1f : 0.0f;
    if ((level <= 0) || (cam == NULL))
    {
        wp_count = 0;
        return;
    }
    if ((game.operation_flags & GOF_Paused) != 0)
        dt = 0.0f;
    wp_frame++;
    const TbBool watch = true;
    const int cap = level_cap(level);
    const float rate = level_rate(level);
    if (wp_count > cap)
        wp_count = cap;
    move_particles(dt);
    const double cx = (double)cam->mappos.x.val, cy = (double)cam->mappos.y.val;
    /* a square round the camera, wide enough for every turn of it; what is off the view makes no embers */
    long reach = view_cells / STL_PER_SLB + 6;
    if (reach < 10) reach = 10;
    if (reach > 48) reach = 48;
    emit_round((long)cx / (STL_PER_SLB * COORD_PER_STL), (long)cy / (STL_PER_SLB * COORD_PER_STL), reach, dt, cap,
               rate, watch && (dt > 0.0f));
    emit_sparks(cx, cy, (double)(reach * STL_PER_SLB * COORD_PER_STL), cap, rate, watch && (dt > 0.0f));
    {
        /* KFX_PARTICLES_DEBUG=2: a dust puff and a burst of sparks at the view's middle every second */
        static TbClockMSec next_demo = 0;
        const char *dbg = getenv("KFX_PARTICLES_DEBUG");
        if ((dbg != NULL) && (dbg[0] == '2') && (dt > 0.0f) && (now >= next_demo))
        {
            next_demo = now + 1000;
            spawn_dust(cap, cx - 300.0, cy, 300.0f, 200.0f, -1.0f, 0.0f, (int)(10.0f * rate + 0.5f));
            for (int k = 0; k < (int)(13.0f * rate + 0.5f); k++)
            {
                struct Particle *p = wp_new(cap, PK_Spark);
                if (p == NULL)
                    break;
                const float ang = frange(0.0f, 6.2832f), sp = frange(500.0f, 1300.0f);
                p->x = cx + 400.0;
                p->y = cy;
                p->z = 260.0f;
                p->vx = cosf(ang) * sp;
                p->vy = sinf(ang) * sp;
                p->vz = frange(200.0f, 900.0f);
                p->life = frange(0.4f, 0.8f);
                p->size = frange(56.0f, 84.0f);
                p->r = 1.0f;
                p->g = frange(0.8f, 0.95f);
                p->b = frange(0.45f, 0.65f);
            }
        }
    }
    hand_to_renderer();
    if ((getenv("KFX_PARTICLES_DEBUG") != NULL) && ((wp_frame % 120) == 0))
    {
        int lava = 0;
        for (long sy = (long)cy / 768 - reach; sy <= (long)cy / 768 + reach; sy++)
            for (long sx = (long)cx / 768 - reach; sx <= (long)cx / 768 + reach; sx++)
            {
                const struct SlabMap *slb = get_slabmap_block(sx, sy);
                lava += (!slabmap_block_invalid(slb) && (slb->kind == SlbT_LAVA));
            }
        JUSTMSG("Particles: %d alive, cam %d,%d (slab %d,%d), reach %ld, lava slabs %d, dt %.3f; dust %ld, clouds %ld, hits %ld, creatures %ld seen %ld", wp_count, (int)cx, (int)cy,
                (int)cx / 768, (int)cy / 768, reach, lava, dt, dbg_dust, dbg_cloud, dbg_hits, dbg_crtr, dbg_seen);
    }
}
