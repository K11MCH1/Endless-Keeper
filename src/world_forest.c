/******************************************************************************/
/** @file world_forest.c
 *     Endless world Dark Forest road network, protected slab mask, entrance
 *     access paths, and post-generation accessibility validation.
 * @par Comment:
 *     Zero engine dependencies: compiles cleanly both inside KeeperFX and in
 *     standalone native tests under tests/world_gen/.
 */
/******************************************************************************/
#include "world_forest.h"
#include "world_vault_plan.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/******************************************************************************/
/* Deterministic integer hashing, floor div/mod, and smooth value noise       */
/******************************************************************************/

#define WF_GOLDEN 0x9E3779B97F4A7C15ULL

static inline uint64_t wf_mix(uint64_t z)
{
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static inline uint64_t wf_hash3(uint64_t seed, int64_t a, int64_t b)
{
    uint64_t h = seed ^ ((uint64_t)a * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)b * 0xBF58476D1CE4E5B9ULL);
    return wf_mix(h + WF_GOLDEN);
}

static inline int64_t wf_fdiv(int64_t a, int64_t b)
{
    int64_t q = a / b;
    int64_t r = a % b;
    if (r < 0)
        q--;
    return q;
}

static inline int64_t wf_abs64(int64_t v) { return v < 0 ? -v : v; }
static inline int wf_iabs(int v) { return v < 0 ? -v : v; }
static inline int wf_imin(int a, int b) { return a < b ? a : b; }
static inline int wf_imax(int a, int b) { return a > b ? a : b; }
static inline int64_t wf_min64(int64_t a, int64_t b) { return a < b ? a : b; }
static inline int64_t wf_max64(int64_t a, int64_t b) { return a > b ? a : b; }

static inline int wf_overlap(int64_t ax1, int64_t ay1, int64_t ax2, int64_t ay2,
    int64_t bx1, int64_t by1, int64_t bx2, int64_t by2)
{
    return (ax1 <= bx2) && (bx1 <= ax2) && (ay1 <= by2) && (by1 <= ay2);
}

/** Smooth integer value noise in [0, 255] with period `scale` slabs. */
static int wf_vnoise(uint64_t seed, int64_t x, int64_t y, int scale)
{
    const int64_t gx = wf_fdiv(x, scale);
    const int64_t gy = wf_fdiv(y, scale);
    int fx = (int)(x - gx * scale);
    int fy = (int)(y - gy * scale);
    int tx = (fx * 256) / scale;
    int ty = (fy * 256) / scale;
    tx = (tx * tx * (768 - 2 * tx)) >> 16;
    ty = (ty * ty * (768 - 2 * ty)) >> 16;
    const int v00 = (int)(wf_hash3(seed, gx, gy) & 255u);
    const int v10 = (int)(wf_hash3(seed, gx + 1, gy) & 255u);
    const int v01 = (int)(wf_hash3(seed, gx, gy + 1) & 255u);
    const int v11 = (int)(wf_hash3(seed, gx + 1, gy + 1) & 255u);
    const int a = v00 + (((v10 - v00) * tx) >> 8);
    const int b = v01 + (((v11 - v01) * tx) >> 8);
    return a + (((b - a) * ty) >> 8);
}

int wf_grass_cover_world(uint64_t seed, int64_t wx, int64_t wy)
{
    const uint64_t s = seed ^ 0x4752415353434F56ULL;
    const int n0 = wf_vnoise(s, wx, wy, 10);
    const int n1 = wf_vnoise(s ^ 0x123456789ABCDEF0ULL, wx, wy, 4);
    const int blend = (n0 * 3 + n1) >> 2;
    /* Majority Tall Grass (2) in organic patches, blended with Short Grass (1). */
    return blend >= 96 ? 2 : 1;
}

/******************************************************************************/
/* Fast 4-way set-associative chunk terrain/biome cache (immutable memo)      */
/******************************************************************************/

#define WF_TCACHE_SETS  256
#define WF_TCACHE_WAYS  4
#define WF_TCACHE_MASK  (WF_TCACHE_SETS - 1)

struct WfChunkSlot {
    uint64_t seed;
    int version;
    int32_t cx, cy;
    uint32_t stamp;
    uint8_t used;
    uint8_t slabs[WG_CHUNK_CELLS];
    uint8_t biomes[WG_CHUNK_CELLS];
};

struct WfTerrainCache {
    struct WgWorld *w;
    uint64_t seed;
    int version;
    uint64_t site_tags[WF_MAX_SITES];
    struct WfChunkSlot *slots;
};

static struct WfChunkSlot wf_shared_tcache[WF_TCACHE_SETS * WF_TCACHE_WAYS];
static uint32_t wf_tcache_clock = 1;

static inline const struct WfChunkSlot *wf_tc_chunk(struct WfTerrainCache *tc, int32_t cx, int32_t cy)
{
    const uint32_t set = (((uint32_t)cx * 2654435761u) ^ ((uint32_t)cy * 2246822519u)) & WF_TCACHE_MASK;
    struct WfChunkSlot *base = &tc->slots[set * WF_TCACHE_WAYS];
    struct WfChunkSlot *victim = &base[0];
    for (int i = 0; i < WF_TCACHE_WAYS; i++)
    {
        struct WfChunkSlot *s = &base[i];
        if (s->used && s->cx == cx && s->cy == cy && s->seed == tc->seed && s->version == tc->version)
        {
            s->stamp = ++wf_tcache_clock;
            return s;
        }
        if (!s->used)
        {
            victim = s;
        }
        else if (victim->used && s->stamp < victim->stamp)
        {
            victim = s;
        }
    }
    struct WgChunk ch;
    if (wg_generate_chunk(tc->w, cx, cy, &ch) == 0)
    {
        memcpy(victim->slabs, ch.slabs, WG_CHUNK_CELLS);
        memcpy(victim->biomes, ch.biomes, WG_CHUNK_CELLS);
    }
    else
    {
        memset(victim->slabs, WgS_Rock, WG_CHUNK_CELLS);
        memset(victim->biomes, WgB_Earthen, WG_CHUNK_CELLS);
    }
    victim->seed = tc->seed;
    victim->version = tc->version;
    victim->cx = cx;
    victim->cy = cy;
    victim->stamp = ++wf_tcache_clock;
    victim->used = 1;
    return victim;
}

/******************************************************************************/
/* Deterministic main-road edge route cache (avoids re-running A* per chunk)  */
/******************************************************************************/

#define WF_ECACHE_SLOTS 256
#define WF_ECACHE_MASK  (WF_ECACHE_SLOTS - 1)
#define WF_ECACHE_PTS   256

struct WfEdgeSlot {
    uint64_t seed;
    uint64_t extra_tag;
    int version;
    int64_t ax, ay, bx, by;
    int64_t ex1, ey1;
    int rw;
    int len;
    uint8_t used;
    int16_t pts[WF_ECACHE_PTS];
};

static struct WfEdgeSlot wf_shared_ecache[WF_ECACHE_SLOTS];

static inline void wf_tc_get(struct WfTerrainCache *tc, int64_t wx, int64_t wy, int *out_terr, int *out_biome)
{
    const int32_t cx = (int32_t)wf_fdiv(wx, WG_CHUNK);
    const int32_t cy = (int32_t)wf_fdiv(wy, WG_CHUNK);
    const int lx = (int)(wx - (int64_t)cx * WG_CHUNK);
    const int ly = (int)(wy - (int64_t)cy * WG_CHUNK);
    const struct WfChunkSlot *slot = wf_tc_chunk(tc, cx, cy);
    const int idx = ly * WG_CHUNK + lx;
    if (out_terr) *out_terr = slot->slabs[idx];
    if (out_biome) *out_biome = slot->biomes[idx];
}

static inline int wf_tc_terr(struct WfTerrainCache *tc, int64_t wx, int64_t wy)
{
    int t;
    wf_tc_get(tc, wx, wy, &t, NULL);
    return t;
}

static inline int wf_tc_biome(struct WfTerrainCache *tc, int64_t wx, int64_t wy)
{
    int b;
    wf_tc_get(tc, wx, wy, NULL, &b);
    return b;
}

/******************************************************************************/
/* Site helpers (Stage 2: structures, footprints and entrances)               */
/******************************************************************************/

void wf_free_sites(struct WfSite *sites, int count)
{
    if (!sites)
        return;
    for (int i = 0; i < count; i++)
    {
        free(sites[i].mask);
        sites[i].mask = NULL;
        sites[i].mask_w = 0;
        sites[i].mask_h = 0;
    }
}

/** Returns mask classification of world slab (wx, wy) in `site`:
 *    0 = outside footprint
 *    1 = solid/defended structure interior (never overwritten by roads)
 *    2 = walkable structure approach/courtyard/vestibule/gallery (always protected) */
static int wf_site_cell(const struct WfSite *site, int64_t wx, int64_t wy)
{
    if (wx < site->x1 || wx > site->x2 || wy < site->y1 || wy > site->y2)
        return 0;
    if (site->mask != NULL)
    {
        const int lx = (int)(wx - site->x1);
        const int ly = (int)(wy - site->y1);
        if (lx >= 0 && lx < site->mask_w && ly >= 0 && ly < site->mask_h)
            return site->mask[ly * site->mask_w + lx];
    }
    if (site->kind == WfS_Reward || site->kind == WfS_Portal)
        return 2;
    return 1;
}

void wf_build_vault_site(const struct WgStructRef *ref, struct WfSite *out)
{
    memset(out, 0, sizeof(*out));
    out->kind = WfS_Vault;
    out->x1 = ref->bbox_x1;
    out->y1 = ref->bbox_y1;
    out->x2 = ref->bbox_x2;
    out->y2 = ref->bbox_y2;
    out->cx = ref->origin_x;
    out->cy = ref->origin_y;

    const struct VaultPlan p = vault_plan(ref->vault);
    const int bend = p.side * (1 + (int)((ref->vault >> 28) % 3));
    const int mw = (int)(out->x2 - out->x1 + 1);
    const int mh = (int)(out->y2 - out->y1 + 1);
    if (mw > 0 && mh > 0 && mw <= 64 && mh <= 64)
    {
        out->mask = (uint8_t *)calloc((size_t)(mw * mh), 1);
        if (out->mask)
        {
            out->mask_w = mw;
            out->mask_h = mh;
            for (int u = -10; u <= 8; u++)
            {
                for (int v = -9; v <= 9; v++)
                {
                    const int64_t wx = ref->origin_x + vault_dx(p.turn, u, v);
                    const int64_t wy = ref->origin_y + vault_dy(p.turn, u, v);
                    if (wx < out->x1 || wx > out->x2 || wy < out->y1 || wy > out->y2)
                        continue;
                    const int idx = (int)((wy - out->y1) * mw + (wx - out->x1));
                    if (u >= -1 && u <= 8 && v >= -6 && v <= 6)
                        out->mask[idx] = 1;
                    else if (u >= -9 && u <= -2 && v >= wf_imin(0, bend) - 2 && v <= wf_imax(0, bend) + 2)
                        out->mask[idx] = 2;
                }
            }
            for (int u = -8; u <= -1; u++)
            {
                const int vc = (u <= -4) ? bend : 0;
                for (int dv = -1; dv <= 1; dv++)
                {
                    const int64_t wx = ref->origin_x + vault_dx(p.turn, u, vc + dv);
                    const int64_t wy = ref->origin_y + vault_dy(p.turn, u, vc + dv);
                    if (wx >= out->x1 && wx <= out->x2 && wy >= out->y1 && wy <= out->y2)
                        out->mask[(wy - out->y1) * mw + (wx - out->x1)] = 2;
                }
            }
        }
    }

    /* Exterior entrance mouth at u = -10 (just outside u = -9 entry). */
    const int64_t ex = ref->origin_x + vault_dx(p.turn, -10, bend);
    const int64_t ey = ref->origin_y + vault_dy(p.turn, -10, bend);
    const int8_t edx = (int8_t)vault_dx(p.turn, -1, 0);
    const int8_t edy = (int8_t)vault_dy(p.turn, -1, 0);
    out->nentrances = 1;
    out->ent[0].x = ex;
    out->ent[0].y = ey;
    out->ent[0].dx = edx;
    out->ent[0].dy = edy;
    out->ent[0].width = 3;
    out->ent[0].plaza = 0;
    out->ent[0].bridged = 0;
}

/** Stage 2: Collects all structures intersecting [x1..x2] x [y1..y2] in deterministic
 *  order: engine strongholds/setpieces (via callback) plus generator vaults, reward
 *  caves, portals, keepers, rivals, and the player start. */
static int wf_collect_sites(struct WfTerrainCache *tc, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
    WfSiteQueryFn extra_sites, void *extra_ctx, struct WfSite *sites, int max_sites)
{
    struct WgWorld *w = tc->w;
    int count = 0;

    if (extra_sites != NULL)
    {
        int n = extra_sites(extra_ctx, x1, y1, x2, y2, sites + count, max_sites - count);
        if (n > 0)
            count += n;
    }

    struct WgStructRef refs[WF_MAX_SITES];
    const unsigned mask = (1u << WgT_Keeper) | (1u << WgT_Rival) | (1u << WgT_Reward) | (1u << WgT_Portal);
    const int nrefs = wg_structures_in(w, x1, y1, x2, y2, mask, refs, WF_MAX_SITES);
    for (int i = 0; i < nrefs && count < max_sites; i++)
    {
        const struct WgStructRef *ref = &refs[i];
        if (ref->id.type == WgT_Reward && ref->vault != 0)
        {
            wf_build_vault_site(ref, &sites[count++]);
            continue;
        }
        struct WfSite *s = &sites[count++];
        memset(s, 0, sizeof(*s));
        s->x1 = ref->bbox_x1;
        s->y1 = ref->bbox_y1;
        s->x2 = ref->bbox_x2;
        s->y2 = ref->bbox_y2;
        s->cx = ref->origin_x;
        s->cy = ref->origin_y;
        if (ref->id.type == WgT_Reward)
        {
            s->kind = WfS_Reward;
            static const int8_t dxs[4] = {0, 1, 0, -1}, dys[4] = {-1, 0, 1, 0};
            int best_d = (int)(wf_hash3(wg_world_seed(w) ^ 0x52455744ULL, ref->origin_x, ref->origin_y) & 3u);
            for (int k = 0; k < 4; k++)
            {
                const int d = (best_d + k) & 3;
                const int64_t tx = (d == 1) ? s->x2 + 1 : (d == 3) ? s->x1 - 1 : s->cx;
                const int64_t ty = (d == 2) ? s->y2 + 1 : (d == 0) ? s->y1 - 1 : s->cy;
                if (wf_tc_terr(tc, tx, ty) == WgS_Path)
                {
                    best_d = d;
                    break;
                }
            }
            s->nentrances = 1;
            s->ent[0].x = (best_d == 1) ? s->x2 + 1 : (best_d == 3) ? s->x1 - 1 : s->cx;
            s->ent[0].y = (best_d == 2) ? s->y2 + 1 : (best_d == 0) ? s->y1 - 1 : s->cy;
            s->ent[0].dx = dxs[best_d];
            s->ent[0].dy = dys[best_d];
            s->ent[0].width = 2;
        }
        else if (ref->id.type == WgT_Portal)
        {
            s->kind = WfS_Portal;
            static const int8_t dxs[4] = {0, 1, 0, -1}, dys[4] = {-1, 0, 1, 0};
            const int d = (int)(wf_hash3(wg_world_seed(w) ^ 0x504F5254ULL, ref->origin_x, ref->origin_y) & 3u);
            s->nentrances = 1;
            s->ent[0].x = (d == 1) ? s->x2 + 1 : (d == 3) ? s->x1 - 1 : s->cx;
            s->ent[0].y = (d == 2) ? s->y2 + 1 : (d == 0) ? s->y1 - 1 : s->cy;
            s->ent[0].dx = dxs[d];
            s->ent[0].dy = dys[d];
            s->ent[0].width = 3;
        }
        else
        {
            s->kind = WfS_Keeper;
        }
        /* The seeded side of a reward or portal may face water or rock.
         * Try a walkable perimeter, then diggable forest earth. Never pave water. */
        if (s->nentrances)
        {
            struct WfEntrance *e = &s->ent[0];
            const int original = wf_tc_terr(tc, e->x, e->y);
            if (original == WgS_Path || original == WgS_Earth || original == WgS_Claimed) continue;
            int found = 0;
            for (int pass = 0; pass < 2 && !found; ++pass)
                for (int side = 0; side < 4 && !found; ++side)
                {
                    const int dx = (side == 1) - (side == 3);
                    const int dy = (side == 2) - (side == 0);
                    const int64_t lo = dx ? s->y1 : s->x1, hi = dx ? s->y2 : s->x2;
                    for (int64_t pos = lo; pos <= hi; ++pos)
                    {
                        const int64_t x = dx ? (dx > 0 ? s->x2 + 1 : s->x1 - 1) : pos;
                        const int64_t y = dy ? (dy > 0 ? s->y2 + 1 : s->y1 - 1) : pos;
                        if (wf_tc_biome(tc, x, y) != WgB_DarkForest ||
                            wf_tc_terr(tc, x, y) != (pass ? WgS_Earth : WgS_Path)) continue;
                        e->x = x;
                        e->y = y;
                        e->dx = dx;
                        e->dy = dy;
                        found = 1;
                        break;
                    }
                }
        }
    }

    struct WgStructRef start;
    wg_start_ref(w, &start);
    if (count < max_sites && wf_overlap(start.bbox_x1, start.bbox_y1, start.bbox_x2, start.bbox_y2, x1, y1, x2, y2))
    {
        struct WfSite *s = &sites[count++];
        memset(s, 0, sizeof(*s));
        s->kind = WfS_Keeper;
        s->x1 = start.bbox_x1;
        s->y1 = start.bbox_y1;
        s->x2 = start.bbox_x2;
        s->y2 = start.bbox_y2;
        s->cx = start.origin_x;
        s->cy = start.origin_y;
    }

    return count;
}

/******************************************************************************/
/* Stage 3: Deterministic organic macro-hub road network                      */
/******************************************************************************/

int wf_query_sites(struct WgWorld *w, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
    WfSiteQueryFn extra_sites, void *extra_ctx, struct WfSite *sites, int max_sites)
{
    struct WfTerrainCache tc = {.w = w, .seed = wg_world_seed(w),
        .version = wg_world_version(w), .slots = wf_shared_tcache};
    return wf_collect_sites(&tc, x1, y1, x2, y2, extra_sites, extra_ctx, sites, max_sites);
}

struct WfHub {
    int64_t x, y;
};

static int wf_point_blocked_by_sites(int64_t wx, int64_t wy, const struct WfSite *sites, int nsites, int margin)
{
    for (int i = 0; i < nsites; i++)
    {
        const struct WfSite *s = &sites[i];
        if (wx < s->x1 - margin || wx > s->x2 + margin || wy < s->y1 - margin || wy > s->y2 + margin)
            continue;
        if (margin == 0)
        {
            if (wf_site_cell(s, wx, wy) == 1)
                return 1;
        }
        else
        {
            for (int dy = -margin; dy <= margin; dy++)
                for (int dx = -margin; dx <= margin; dx++)
                    if (wf_site_cell(s, wx + dx, wy + dy) == 1)
                        return 1;
        }
    }
    return 0;
}

static int wf_point_in_site_walkable(int64_t wx, int64_t wy, const struct WfSite *sites, int nsites)
{
    for (int i = 0; i < nsites; i++)
    {
        if (wf_site_cell(&sites[i], wx, wy) == 2)
            return 1;
    }
    return 0;
}

/** Deterministic jittered hub inside macro-cell (gx, gy). Nudged onto open
 *  Dark Forest floor away from structures, dirt masses, rock, and liquid. */
static struct WfHub wf_hub_pos(struct WfTerrainCache *tc, int64_t gx, int64_t gy,
    const struct WfSite *sites, int nsites)
{
    const uint64_t seed = wg_world_seed(tc->w) ^ 0x444648554253ULL;
    const uint64_t h = wf_hash3(seed, gx, gy);
    const int64_t bx = gx * WF_HUB_CELL + 6 + (int64_t)(h % (WF_HUB_CELL - 12));
    const int64_t by = gy * WF_HUB_CELL + 6 + (int64_t)((h >> 16) % (WF_HUB_CELL - 12));

    int64_t best_x = bx, best_y = by;
    int best_score = INT_MAX;
    for (int r = 0; r <= 12; r += 2)
    {
        for (int dy = -r; dy <= r; dy += (r == 0 ? 1 : 2))
        {
            for (int dx = -r; dx <= r; dx += (r == 0 ? 1 : 2))
            {
                if (r > 0 && wf_iabs(dx) < r && wf_iabs(dy) < r)
                    continue;
                const int64_t tx = bx + dx, ty = by + dy;
                if (wf_point_blocked_by_sites(tx, ty, sites, nsites, 1))
                    continue;
                int terr, biome;
                wf_tc_get(tc, tx, ty, &terr, &biome);
                int score = r * 3;
                if (terr == WgS_Path)
                    score += 0;
                else if (terr == WgS_Earth)
                    score += 24;
                else if (terr == WgS_Gold || terr == WgS_DenseGold || terr == WgS_Gems)
                    score += 60;
                else
                    score += 150;
                if (biome != WgB_DarkForest)
                    score += 30;
                if (score < best_score)
                {
                    best_score = score;
                    best_x = tx;
                    best_y = ty;
                    if (score == 0)
                        return (struct WfHub){best_x, best_y};
                }
            }
        }
    }
    return (struct WfHub){best_x, best_y};
}

/** Organic edge topology on the macro-hub lattice: diagonals break grid symmetry
 *  into irregular loops, Y-forks and intersections while preserving connectivity. */
static int wf_quad_diag(uint64_t seed, int64_t gx, int64_t gy)
{
    const uint64_t h = wf_hash3(seed ^ 0x44494147ULL, gx, gy);
    const unsigned r = (unsigned)(h % 100u);
    if (r < 28u) return 1; /* SE: (gx,gy) -> (gx+1,gy+1) */
    if (r < 56u) return 2; /* SW: (gx+1,gy) -> (gx,gy+1) */
    return 0;
}

static int wf_has_east_edge(uint64_t seed, int64_t gx, int64_t gy)
{
    const uint64_t h = wf_hash3(seed ^ 0x45415354ULL, gx, gy);
    if ((h % 100u) < 72u)
        return 1;
    return (wf_quad_diag(seed, gx, gy) == 0 && wf_quad_diag(seed, gx, gy - 1) == 0) ? 1 : 0;
}

static int wf_has_south_edge(uint64_t seed, int64_t gx, int64_t gy)
{
    const uint64_t h = wf_hash3(seed ^ 0x534F5554ULL, gx, gy);
    if ((h % 100u) < 72u)
        return 1;
    return (wf_quad_diag(seed, gx, gy) == 0 && wf_quad_diag(seed, gx - 1, gy) == 0) ? 1 : 0;
}

/******************************************************************************/
/* Local deterministic weighted 8-connected A* / Dijkstra router              */
/******************************************************************************/

#define WF_MAX_GRID 144
#define WF_MAX_CELLS (WF_MAX_GRID * WF_MAX_GRID)

struct WfHeapNode {
    uint32_t f;
    uint16_t idx;
};

struct WfRouter {
    int w, h;
    int64_t x0, y0;
    uint16_t cost[WF_MAX_CELLS];  /* 0xFFFF = impassable */
    uint32_t dist[WF_MAX_CELLS];
    int16_t prev[WF_MAX_CELLS];
    uint8_t closed[WF_MAX_CELLS];
    struct WfHeapNode heap[WF_MAX_CELLS];
    int heap_n;
};

static void wf_heap_push(struct WfRouter *rt, uint16_t idx, uint32_t f)
{
    int i = rt->heap_n++;
    while (i > 0)
    {
        const int p = (i - 1) >> 1;
        if (rt->heap[p].f < f || (rt->heap[p].f == f && rt->heap[p].idx <= idx))
            break;
        rt->heap[i] = rt->heap[p];
        i = p;
    }
    rt->heap[i].f = f;
    rt->heap[i].idx = idx;
}

static struct WfHeapNode wf_heap_pop(struct WfRouter *rt)
{
    struct WfHeapNode top = rt->heap[0];
    const struct WfHeapNode last = rt->heap[--rt->heap_n];
    int i = 0;
    for (;;)
    {
        int l = (i << 1) + 1;
        int r = l + 1;
        if (l >= rt->heap_n)
            break;
        int best = l;
        if (r < rt->heap_n && (rt->heap[r].f < rt->heap[l].f ||
            (rt->heap[r].f == rt->heap[l].f && rt->heap[r].idx < rt->heap[l].idx)))
            best = r;
        if (last.f < rt->heap[best].f || (last.f == rt->heap[best].f && last.idx <= rt->heap[best].idx))
            break;
        rt->heap[i] = rt->heap[best];
        i = best;
    }
    rt->heap[i] = last;
    return top;
}

static inline uint32_t wf_octile_h(int x0, int y0, int x1, int y1, uint32_t min_cell_cost)
{
    const int dx = wf_iabs(x1 - x0);
    const int dy = wf_iabs(y1 - y0);
    const int hi = dx > dy ? dx : dy;
    const int lo = dx < dy ? dx : dy;
    /* Cardinal step = 10 * cost, diagonal step = 14 * cost. */
    return (uint32_t)(hi * 10 + lo * 4) * min_cell_cost;
}

/** Deterministic 8-connected A* from (sx, sy) to (tx, ty) on rt->cost[].
 *  Forbids diagonal corner-cutting across impassable cells so paths stay cleanly
 *  4-connected when stamped. */
static int wf_route_astar(struct WfRouter *rt, int sx, int sy, int tx, int ty,
    int16_t *out_pts, int max_pts)
{
    if (sx < 0 || sy < 0 || sx >= rt->w || sy >= rt->h) return 0;
    if (tx < 0 || ty < 0 || tx >= rt->w || ty >= rt->h) return 0;
    const int n = rt->w * rt->h;
    for (int i = 0; i < n; i++)
    {
        rt->dist[i] = UINT32_MAX;
        rt->prev[i] = -1;
        rt->closed[i] = 0;
    }
    rt->heap_n = 0;
    const int sidx = sy * rt->w + sx;
    const int tidx = ty * rt->w + tx;
    rt->dist[sidx] = 0;
    wf_heap_push(rt, (uint16_t)sidx, wf_octile_h(sx, sy, tx, ty, 16));

    static const int dxs[8] = {0, 1, 0, -1, 1, 1, -1, -1};
    static const int dys[8] = {-1, 0, 1, 0, -1, 1, 1, -1};
    static const uint32_t mult[8] = {10, 10, 10, 10, 14, 14, 14, 14};

    while (rt->heap_n > 0)
    {
        const struct WfHeapNode cur = wf_heap_pop(rt);
        const int u = cur.idx;
        if (rt->closed[u])
            continue;
        rt->closed[u] = 1;
        if (u == tidx)
            break;
        const int ux = u % rt->w;
        const int uy = u / rt->w;
        const uint32_t du = rt->dist[u];
        for (int k = 0; k < 8; k++)
        {
            const int vx = ux + dxs[k];
            const int vy = uy + dys[k];
            if (vx < 0 || vy < 0 || vx >= rt->w || vy >= rt->h)
                continue;
            const int v = vy * rt->w + vx;
            if (rt->closed[v] || rt->cost[v] == 0xFFFFu)
                continue;
            if (k >= 4)
            {
                /* Never squeeze diagonally between two impassable corners. */
                if (rt->cost[uy * rt->w + vx] == 0xFFFFu || rt->cost[vy * rt->w + ux] == 0xFFFFu)
                    continue;
            }
            const uint32_t nd = du + (uint32_t)rt->cost[v] * mult[k];
            if (nd < rt->dist[v])
            {
                rt->dist[v] = nd;
                rt->prev[v] = (int16_t)u;
                const uint32_t h = wf_octile_h(vx, vy, tx, ty, 16);
                wf_heap_push(rt, (uint16_t)v, nd + h);
            }
        }
    }

    if (rt->dist[tidx] == UINT32_MAX)
        return 0;
    int len = 0;
    for (int cur = tidx; cur >= 0 && len < max_pts; cur = rt->prev[cur])
    {
        out_pts[len++] = (int16_t)cur;
        if (cur == sidx)
            break;
    }
    return len;
}

/** Deterministic 8-connected multi-target Dijkstra from (sx, sy) to the nearest
 *  cell with goal_mask[i] != 0. */
static int wf_route_to_mask(struct WfRouter *rt, int sx, int sy, const uint8_t *goal_mask,
    int16_t *out_pts, int max_pts, int *out_goal, int cardinal_only)
{
    if (out_goal) *out_goal = -1;
    if (sx < 0 || sy < 0 || sx >= rt->w || sy >= rt->h) return 0;
    const int n = rt->w * rt->h;
    for (int i = 0; i < n; i++)
    {
        rt->dist[i] = UINT32_MAX;
        rt->prev[i] = -1;
        rt->closed[i] = 0;
    }
    rt->heap_n = 0;
    const int sidx = sy * rt->w + sx;
    rt->dist[sidx] = 0;
    wf_heap_push(rt, (uint16_t)sidx, 0);

    static const int dxs[8] = {0, 1, 0, -1, 1, 1, -1, -1};
    static const int dys[8] = {-1, 0, 1, 0, -1, 1, 1, -1};
    static const uint32_t mult[8] = {10, 10, 10, 10, 14, 14, 14, 14};
    int reached = -1;

    while (rt->heap_n > 0)
    {
        const struct WfHeapNode cur = wf_heap_pop(rt);
        const int u = cur.idx;
        if (rt->closed[u])
            continue;
        rt->closed[u] = 1;
        if (goal_mask[u])
        {
            reached = u;
            break;
        }
        const int ux = u % rt->w;
        const int uy = u / rt->w;
        const uint32_t du = rt->dist[u];
        for (int k = 0; k < (cardinal_only ? 4 : 8); k++)
        {
            const int vx = ux + dxs[k];
            const int vy = uy + dys[k];
            if (vx < 0 || vy < 0 || vx >= rt->w || vy >= rt->h)
                continue;
            const int v = vy * rt->w + vx;
            if (rt->closed[v] || rt->cost[v] == 0xFFFFu)
                continue;
            if (k >= 4)
            {
                if (rt->cost[uy * rt->w + vx] == 0xFFFFu || rt->cost[vy * rt->w + ux] == 0xFFFFu)
                    continue;
            }
            const uint32_t nd = du + (uint32_t)rt->cost[v] * mult[k];
            if (nd < rt->dist[v])
            {
                rt->dist[v] = nd;
                rt->prev[v] = (int16_t)u;
                wf_heap_push(rt, (uint16_t)v, nd);
            }
        }
    }

    if (reached < 0)
        return 0;
    if (out_goal) *out_goal = reached;
    int len = 0;
    for (int cur = reached; cur >= 0 && len < max_pts; cur = rt->prev[cur])
    {
        out_pts[len++] = (int16_t)cur;
        if (cur == sidx)
            break;
    }
    return len;
}

/******************************************************************************/
/* Stage 3-7: Rasterising main roads, entrance paths, and validation          */
/******************************************************************************/

struct WfCanvas {
    int w, h;
    int64_t x0, y0;
    uint8_t flags[WF_MAX_CELLS]; /* WF_CHUNK_* bitmask */
};

static inline int wf_canvas_in(const struct WfCanvas *cv, int64_t wx, int64_t wy)
{
    return wx >= cv->x0 && wy >= cv->y0 && wx < cv->x0 + cv->w && wy < cv->y0 + cv->h;
}

static inline int wf_canvas_idx(const struct WfCanvas *cv, int64_t wx, int64_t wy)
{
    return (int)((wy - cv->y0) * cv->w + (wx - cv->x0));
}

static int wf_can_paint_floor(struct WfTerrainCache *tc, int64_t wx, int64_t wy,
    const struct WfSite *sites, int nsites, int allow_carve_earth, int *out_carved)
{
    if (out_carved) *out_carved = 0;
    if (wf_point_blocked_by_sites(wx, wy, sites, nsites, 0))
        return 0;
    const int terr = wf_tc_terr(tc, wx, wy);
    if (terr == WgS_Path)
        return 1;
    if (allow_carve_earth && terr == WgS_Earth && wf_tc_biome(tc, wx, wy) == WgB_DarkForest)
    {
        if (out_carved) *out_carved = 1;
        return 1;
    }
    return 0;
}

/** Stamps a single brush disk onto `cv` around (wx, wy).
 *  `radius_mode`:
 *    0 = 2-3 slabs wide (secondary access path)
 *    1 = 3 slabs wide (main road narrow stretch)
 *    2 = 3-4 slabs wide (main road medium stretch)
 *    3 = 4-5 slabs wide (main road wide stretch / intersection) */
static void wf_stamp_brush(struct WfTerrainCache *tc, struct WfCanvas *cv, int64_t wx, int64_t wy,
    int radius_mode, uint8_t add_flags, int carve_radius,
    const struct WfSite *sites, int nsites)
{
    const uint64_t h = wf_hash3(wg_world_seed(tc->w) ^ 0x4252555348ULL, wx, wy);
    const int rad = (radius_mode >= 3) ? 2 : 1;
    for (int dy = -rad; dy <= rad; dy++)
    {
        for (int dx = -rad; dx <= rad; dx++)
        {
            const int d2 = dx * dx + dy * dy;
            if (radius_mode == 0)
            {
                if (d2 > 1) continue;
                if (d2 == 1 && (((dx == -1 && (h & 1u)) || (dy == -1 && (h & 2u))) && ((h >> 2) & 3u) == 0))
                    continue;
            }
            else if (radius_mode == 1)
            {
                if (d2 > 2) continue;
                if (d2 == 2 && ((h >> (dx + dy + 4)) & 3u) != 0)
                    continue;
            }
            else if (radius_mode == 2)
            {
                if (d2 > 2) continue;
            }
            else
            {
                if (d2 > 5) continue;
                if (d2 == 5 && (((h >> (dx + 2 + dy + 2)) & 1u) != 0))
                    continue;
            }
            const int64_t px = wx + dx, py = wy + dy;
            if (!wf_canvas_in(cv, px, py))
                continue;
            const int biome = wf_tc_biome(tc, px, py);
            const int in_site_walk = wf_point_in_site_walkable(px, py, sites, nsites);
            if (biome != WgB_DarkForest && !in_site_walk)
                continue;
            const int allow_carve = (d2 <= carve_radius * carve_radius) && (biome == WgB_DarkForest) && !in_site_walk;
            int carved = 0;
            if (!wf_can_paint_floor(tc, px, py, sites, nsites, allow_carve, &carved))
                continue;
            const int ci = wf_canvas_idx(cv, px, py);
            cv->flags[ci] |= (uint8_t)(WF_CHUNK_PROTECTED | add_flags | (carved ? WF_CHUNK_CARVE : 0));
        }
    }
}

/** Stamps a full routed polyline (converting any 8-connected diagonal step into
 *  a guaranteed 4-connected corridor as well). */
static void wf_stamp_path(struct WfTerrainCache *tc, struct WfCanvas *cv,
    int64_t rx0, int64_t ry0, int rw, const int16_t *pts, int len,
    int is_main, uint8_t add_flags, int carve_radius,
    const struct WfSite *sites, int nsites)
{
    const uint64_t wseed = wg_world_seed(tc->w) ^ 0x5749445448ULL;
    for (int k = 0; k < len; k++)
    {
        const int px = pts[k] % rw;
        const int py = pts[k] / rw;
        const int64_t wx = rx0 + px;
        const int64_t wy = ry0 + py;
        int width_mode;
        if (is_main)
        {
            const int near_hub = (k <= 3 || k >= len - 4);
            const int wn = wf_vnoise(wseed, wx, wy, 9);
            width_mode = near_hub ? 3 : (wn < 85 ? 1 : (wn < 175 ? 2 : 3));
        }
        else
        {
            width_mode = (k < 2 || k > len - 3) ? 1 : 0;
        }
        wf_stamp_brush(tc, cv, wx, wy, width_mode, add_flags, carve_radius, sites, nsites);

        /* Ensure 4-connected continuity across diagonal steps even on narrow brushes. */
        if (k + 1 < len)
        {
            const int nx = pts[k + 1] % rw;
            const int ny = pts[k + 1] / rw;
            if (nx != px && ny != py)
            {
                const int64_t ex1 = rx0 + nx, ey1 = ry0 + py;
                const int64_t ex2 = rx0 + px, ey2 = ry0 + ny;
                if (!wf_point_blocked_by_sites(ex1, ey1, sites, nsites, 0) &&
                    (wf_tc_terr(tc, ex1, ey1) == WgS_Path || wf_tc_terr(tc, ex1, ey1) == WgS_Earth))
                    wf_stamp_brush(tc, cv, ex1, ey1, 0, add_flags, carve_radius, sites, nsites);
                else
                    wf_stamp_brush(tc, cv, ex2, ey2, 0, add_flags, carve_radius, sites, nsites);
            }
        }
    }
}

/** Routes ONE deterministic macro-hub edge (A -> B) in its own edge-local bounding
 *  box (independent of whichever chunk is being generated!) and paints any overlap
 *  onto `cv`. */
static void wf_raster_main_edge(struct WfTerrainCache *tc, struct WfRouter *rt, struct WfCanvas *cv,
    struct WfHub a, struct WfHub b, const struct WfSite *sites, int nsites)
{
    const uint64_t seed = wg_world_seed(tc->w);
    const int pad = 16;
    const int64_t ex1 = wf_min64(a.x, b.x) - pad;
    const int64_t ey1 = wf_min64(a.y, b.y) - pad;
    const int64_t ex2 = wf_max64(a.x, b.x) + pad;
    const int64_t ey2 = wf_max64(a.y, b.y) + pad;

    if (!wf_overlap(ex1, ey1, ex2, ey2, cv->x0 - 2, cv->y0 - 2, cv->x0 + cv->w + 1, cv->y0 + cv->h + 1))
        return;

    /* Quick biome check using O(1) noise (zero chunk generation for non-forest edges). */
    int any_forest = 0;
    for (int k = 0; k <= 4; k++)
    {
        const int64_t sx = a.x + ((b.x - a.x) * k) / 4;
        const int64_t sy = a.y + ((b.y - a.y) * k) / 4;
        if (wg_biome_at(tc->w, sx, sy) == WgB_DarkForest)
        {
            any_forest = 1;
            break;
        }
    }
    if (!any_forest)
        return;

    const int rw = (int)(ex2 - ex1 + 1);
    const int rh = (int)(ey2 - ey1 + 1);
    if (rw > WF_MAX_GRID || rh > WF_MAX_GRID)
        return;

    /* Check deterministic edge-route cache first (eliminates redundant A* across
     * neighboring chunks that share the exact same macro-hub edge). */
    uint64_t layout = 0;
    for (int i = 0; i < nsites; ++i)
    {
        const struct WfSite *s = &sites[i];
        if (s->x1 <= ex2 + 1 && s->y1 <= ey2 + 1 && s->x2 >= ex1 - 1 && s->y2 >= ey1 - 1)
            layout = wf_mix(layout ^ tc->site_tags[i]);
    }
    const uint64_t ek = wf_hash3(seed ^ layout, a.x * 73856093LL ^ b.x * 19349663LL,
        a.y * 83492791LL ^ b.y * 2971215073LL);
    struct WfEdgeSlot *es = &wf_shared_ecache[ek & WF_ECACHE_MASK];
    if (es->used && es->seed == seed && es->version == tc->version && es->extra_tag == layout &&
        es->ax == a.x && es->ay == a.y && es->bx == b.x && es->by == b.y)
    {
        if (es->len > 0)
            wf_stamp_path(tc, cv, es->ex1, es->ey1, es->rw, es->pts, es->len, 1, WF_CHUNK_MAIN_ROAD, 1, sites, nsites);
        return;
    }

    rt->w = rw;
    rt->h = rh;
    rt->x0 = ex1;
    rt->y0 = ey1;

    /* Deterministic perpendicular bend waypoint so routes arc organically. */
    const uint64_t eh = wf_hash3(seed ^ 0x45444745ULL, a.x + b.x * 3, a.y * 5 + b.y);
    const int bend = (int)(eh % 25u) - 12; /* [-12 .. +12] slabs */
    const int64_t mx = (a.x + b.x) / 2;
    const int64_t my = (a.y + b.y) / 2;
    const int64_t edx = b.x - a.x;
    const int64_t edy = b.y - a.y;
    const int64_t elen = wf_max64(1, wf_abs64(edx) + wf_abs64(edy));
    const int64_t wx_ctrl = mx + (-edy * bend) / elen;
    const int64_t wy_ctrl = my + (edx * bend) / elen;

    const int ax = (int)(a.x - ex1), ay = (int)(a.y - ey1);
    const int bx = (int)(b.x - ex1), by = (int)(b.y - ey1);

    for (int ly = 0; ly < rh; ly++)
    {
        const int64_t wy = ey1 + ly;
        for (int lx = 0; lx < rw; lx++)
        {
            const int64_t wx = ex1 + lx;
            const int i = ly * rw + lx;
            const int is_end = (lx == ax && ly == ay) || (lx == bx && ly == by);
            if (!is_end && wf_point_blocked_by_sites(wx, wy, sites, nsites, 0))
            {
                rt->cost[i] = 0xFFFFu;
                continue;
            }
            const int terr = wf_tc_terr(tc, wx, wy);
            uint32_t c;
            if (terr == WgS_Path)
                c = 10;
            else if (terr == WgS_Earth)
                c = 85; /* strongly prefer curving around dirt formations, cutting only thin necks */
            else if (terr == WgS_Gold || terr == WgS_DenseGold || terr == WgS_Gems)
                c = 450;
            else
                c = 1400; /* water/lava/rock/ice: avoided, never overwritten */

            /* Gentle 1-slab buffer outside solid structure walls so main roads wrap
             * around structures naturally like Reference Image 3. */
            if (!is_end && c < 200 && wf_point_blocked_by_sites(wx, wy, sites, nsites, 1))
                c += 25;

            /* Smooth organic meander noise + soft pull toward the curved midpoint. */
            c += (uint32_t)(wf_vnoise(seed ^ 0x4D45414EULL, wx, wy, 7) >> 4);
            const int64_t d_ctrl = wf_abs64(wx - wx_ctrl) + wf_abs64(wy - wy_ctrl);
            if (d_ctrl > 5)
                c += (uint32_t)wf_min64(14, (d_ctrl - 5) / 3);

            rt->cost[i] = (uint16_t)c;
        }
    }

    int16_t pts[512];
    const int len = wf_route_astar(rt, ax, ay, bx, by, pts, 512);
    if (len <= WF_ECACHE_PTS)
    {
        es->seed = seed;
        es->extra_tag = layout;
        es->version = tc->version;
        es->ax = a.x;
        es->ay = a.y;
        es->bx = b.x;
        es->by = b.y;
        es->ex1 = ex1;
        es->ey1 = ey1;
        es->rw = rw;
        es->len = len;
        if (len > 0)
            memcpy(es->pts, pts, (size_t)len * sizeof(int16_t));
        es->used = 1;
    }
    if (len <= 0)
        return;

    wf_stamp_path(tc, cv, ex1, ey1, rw, pts, len, 1, WF_CHUNK_MAIN_ROAD, 1, sites, nsites);
}

/** Rasterises the complete deterministic Stage 3 main path network overlapping `cv`. */
static void wf_raster_main_network(struct WfTerrainCache *tc, struct WfRouter *rt, struct WfCanvas *cv,
    const struct WfSite *sites, int nsites)
{
    const uint64_t seed = wg_world_seed(tc->w);
    const int64_t gx0 = wf_fdiv(cv->x0 - 20, WF_HUB_CELL) - 1;
    const int64_t gy0 = wf_fdiv(cv->y0 - 20, WF_HUB_CELL) - 1;
    const int64_t gx1 = wf_fdiv(cv->x0 + cv->w + 20, WF_HUB_CELL) + 1;
    const int64_t gy1 = wf_fdiv(cv->y0 + cv->h + 20, WF_HUB_CELL) + 1;

    const int gw = (int)(gx1 - gx0 + 1);
    const int gh = (int)(gy1 - gy0 + 1);
    if (gw <= 0 || gh <= 0 || gw > 10 || gh > 10)
        return;
    struct WfHub hubs[100];
    for (int j = 0; j < gh; j++)
        for (int i = 0; i < gw; i++)
            hubs[j * gw + i] = wf_hub_pos(tc, gx0 + i, gy0 + j, sites, nsites);

    for (int j = 0; j < gh; j++)
    {
        for (int i = 0; i < gw; i++)
        {
            const int64_t gx = gx0 + i, gy = gy0 + j;
            const struct WfHub a = hubs[j * gw + i];
            if (i + 1 < gw && wf_has_east_edge(seed, gx, gy))
                wf_raster_main_edge(tc, rt, cv, a, hubs[j * gw + (i + 1)], sites, nsites);
            if (j + 1 < gh && wf_has_south_edge(seed, gx, gy))
                wf_raster_main_edge(tc, rt, cv, a, hubs[(j + 1) * gw + i], sites, nsites);
            if (i + 1 < gw && j + 1 < gh)
            {
                const int diag = wf_quad_diag(seed, gx, gy);
                if (diag == 1)
                    wf_raster_main_edge(tc, rt, cv, a, hubs[(j + 1) * gw + (i + 1)], sites, nsites);
                else if (diag == 2)
                    wf_raster_main_edge(tc, rt, cv, hubs[j * gw + (i + 1)], hubs[(j + 1) * gw + i], sites, nsites);
            }
        }
    }
}

/******************************************************************************/
/* Stage 4 & Stage 7: Structure Entrance Paths & Connectivity Validation      */
/******************************************************************************/

static int wf_is_claimable_walkable(struct WfTerrainCache *tc, const struct WfCanvas *cv,
    int lx, int ly, const struct WfSite *sites, int nsites)
{
    if (lx < 0 || ly < 0 || lx >= cv->w || ly >= cv->h)
        return 0;
    const int64_t wx = cv->x0 + lx;
    const int64_t wy = cv->y0 + ly;
    if (wf_point_blocked_by_sites(wx, wy, sites, nsites, 0))
        return 0;
    const int ci = ly * cv->w + lx;
    if ((cv->flags[ci] & WF_CHUNK_CARVE) != 0)
        return 1;
    int terr, biome;
    wf_tc_get(tc, wx, wy, &terr, &biome);
    if (terr != WgS_Path && terr != WgS_Claimed)
        return 0;
    if (biome == WgB_DarkForest && (cv->flags[ci] & WF_CHUNK_PROTECTED) == 0)
        return 0;
    return 1;
}

/** 4-connected BFS connectivity validation from entrance threshold (sx, sy) through
 *  ONLY claimable, non-Tall-Grass walkable slabs to ANY main road slab in `cv`. */
static int wf_validate_bfs(struct WfTerrainCache *tc, const struct WfCanvas *cv,
    int sx, int sy, const struct WfSite *sites, int nsites, uint8_t *visited, int16_t *queue)
{
    if (sx < 0 || sy < 0 || sx >= cv->w || sy >= cv->h)
        return 0;
    const int n = cv->w * cv->h;
    memset(visited, 0, (size_t)n);
    const int start = sy * cv->w + sx;
    if (!wf_is_claimable_walkable(tc, cv, sx, sy, sites, nsites))
        return 0;
    int head = 0, tail = 0;
    visited[start] = 1;
    queue[tail++] = (int16_t)start;
    static const int dxs[4] = {0, 1, 0, -1};
    static const int dys[4] = {-1, 0, 1, 0};
    while (head < tail)
    {
        const int u = queue[head++];
        if ((cv->flags[u] & WF_CHUNK_MAIN_ROAD) != 0)
            return 1;
        const int ux = u % cv->w;
        const int uy = u / cv->w;
        for (int k = 0; k < 4; k++)
        {
            const int vx = ux + dxs[k];
            const int vy = uy + dys[k];
            if (vx < 0 || vy < 0 || vx >= cv->w || vy >= cv->h)
                continue;
            const int v = vy * cv->w + vx;
            if (visited[v])
                continue;
            if (!wf_is_claimable_walkable(tc, cv, vx, vy, sites, nsites))
                continue;
            visited[v] = 1;
            queue[tail++] = (int16_t)v;
        }
    }
    return 0;
}

/** Connects and validates one structure's entrance(s) inside a deterministic
 *  site-centred window, then copies any overlap into `target_chunk`. */
static void wf_process_site(struct WfTerrainCache *tc, struct WfRouter *rt,
    const struct WfCanvas *main_cv, struct WfCanvas *scv,
    const struct WfSite *site, const struct WfSite *all_sites, int nsites,
    int32_t target_cx, int32_t target_cy, struct WfChunkPlan *out)
{
    if (site->nentrances <= 0)
        return;

    int relevant = 0;
    for (int e = 0; e < site->nentrances && !relevant; e++)
    {
        const int64_t ex = site->ent[e].x, ey = site->ent[e].y;
        for (int dy = -6; dy <= 6 && !relevant; dy += 3)
            for (int dx = -6; dx <= 6 && !relevant; dx += 3)
                if (wg_biome_at(tc->w, ex + dx, ey + dy) == WgB_DarkForest)
                    relevant = 1;
    }
    if (!relevant)
        return;

    const int64_t pad = 38;
    int64_t wx1 = site->x1 - pad, wy1 = site->y1 - pad;
    int64_t wx2 = site->x2 + pad, wy2 = site->y2 + pad;
    if (wx2 - wx1 + 1 > WF_MAX_GRID)
    {
        const int64_t mid = (wx1 + wx2) / 2;
        wx1 = mid - WF_MAX_GRID / 2;
        wx2 = wx1 + WF_MAX_GRID - 1;
    }
    if (wy2 - wy1 + 1 > WF_MAX_GRID)
    {
        const int64_t mid = (wy1 + wy2) / 2;
        wy1 = mid - WF_MAX_GRID / 2;
        wy2 = wy1 + WF_MAX_GRID - 1;
    }

    const int64_t chx1 = (int64_t)target_cx * WG_CHUNK, chy1 = (int64_t)target_cy * WG_CHUNK;
    const int64_t chx2 = chx1 + WG_CHUNK - 1, chy2 = chy1 + WG_CHUNK - 1;
    if (!wf_overlap(wx1, wy1, wx2, wy2, chx1, chy1, chx2, chy2))
        return;

    scv->w = (int)(wx2 - wx1 + 1);
    scv->h = (int)(wy2 - wy1 + 1);
    scv->x0 = wx1;
    scv->y0 = wy1;

    /* Copy Stage 3 main road network from precomputed `main_cv` if completely inside it
     * (guaranteed bit-identical because every edge is routed in its own edge-local box);
     * otherwise rasterize directly into `scv`. */
    if (main_cv != NULL && wx1 >= main_cv->x0 && wy1 >= main_cv->y0 &&
        wx2 < main_cv->x0 + main_cv->w && wy2 < main_cv->y0 + main_cv->h)
    {
        for (int ly = 0; ly < scv->h; ly++)
        {
            const int src_off = (int)((wy1 + ly - main_cv->y0) * main_cv->w + (wx1 - main_cv->x0));
            memcpy(&scv->flags[ly * scv->w], &main_cv->flags[src_off], (size_t)scv->w);
        }
    }
    else
    {
        memset(scv->flags, 0, (size_t)(scv->w * scv->h));
        wf_raster_main_network(tc, rt, scv, all_sites, nsites);
    }

    /* Protect all structure walkable cells (mask == 2). */
    for (int i = 0; i < nsites; i++)
    {
        const struct WfSite *s = &all_sites[i];
        const int64_t ox1 = wf_max64(s->x1, wx1), oy1 = wf_max64(s->y1, wy1);
        const int64_t ox2 = wf_min64(s->x2, wx2), oy2 = wf_min64(s->y2, wy2);
        for (int64_t wy = oy1; wy <= oy2; wy++)
            for (int64_t wx = ox1; wx <= ox2; wx++)
                if (wf_site_cell(s, wx, wy) == 2)
                    scv->flags[wf_canvas_idx(scv, wx, wy)] |= (WF_CHUNK_PROTECTED | WF_CHUNK_ACCESS);
    }

    const uint64_t seed = wg_world_seed(tc->w);
    uint8_t goal_mask[WF_MAX_CELLS];
    uint8_t visited[WF_MAX_CELLS];
    int16_t queue[WF_MAX_CELLS];
    int16_t pts[512];

    /* Build router costs strictly matching cells that can actually become walkable:
     * NEVER route across gold, gems, rock, water, lava, moats, solid structures, or
     * non-Dark-Forest earth (so every routed path is 100% physically passable). */
    rt->w = scv->w;
    rt->h = scv->h;
    rt->x0 = scv->x0;
    rt->y0 = scv->y0;
    for (int ly = 0; ly < scv->h; ly++)
    {
        const int64_t wy = scv->y0 + ly;
        for (int lx = 0; lx < scv->w; lx++)
        {
            const int64_t wx = scv->x0 + lx;
            const int i = ly * scv->w + lx;
            if (wf_point_blocked_by_sites(wx, wy, all_sites, nsites, 0))
            {
                rt->cost[i] = 0xFFFFu;
                continue;
            }
            int terr, biome;
            wf_tc_get(tc, wx, wy, &terr, &biome);
            uint32_t c;
            if ((scv->flags[i] & WF_CHUNK_MAIN_ROAD) != 0)
                c = 5;
            else if (terr == WgS_Path || terr == WgS_Claimed)
                c = 10 + (uint32_t)(wf_vnoise(seed ^ 0x41434345ULL, wx, wy, 5) >> 4);
            else if (terr == WgS_Earth && biome == WgB_DarkForest &&
                !wf_point_in_site_walkable(wx, wy, all_sites, nsites))
                c = 70; /* curve around dirt pockets when open forest floor exists */
            else
                c = 0xFFFFu;
            rt->cost[i] = (uint16_t)c;
        }
    }

    /* Stage 4: Connect each entrance to the main path network. */
    for (int e = 0; e < site->nentrances; e++)
    {
        const struct WfEntrance *ent = &site->ent[e];
        if (!wf_canvas_in(scv, ent->x, ent->y))
            continue;
        if (wf_tc_biome(tc, ent->x, ent->y) != WgB_DarkForest)
            continue;

        const int px = -ent->dy;
        const int py = ent->dx;
        const int half_w = (int)(ent->width / 2);

        /* 4a. Unobstructed full entrance threshold + immediate exterior staging plaza. */
        const int depth = ent->plaza ? 3 : 1;
        for (int step = 0; step <= depth; step++)
        {
            const int span = half_w + ((ent->plaza && step >= 1 && step <= 2) ? 1 : 0);
            for (int s = -span; s <= span; s++)
            {
                const int64_t tx = ent->x + (int64_t)ent->dx * step + (int64_t)px * s;
                const int64_t ty = ent->y + (int64_t)ent->dy * step + (int64_t)py * s;
                if (!wf_canvas_in(scv, tx, ty))
                    continue;
                int carved = 0;
                if (!wf_can_paint_floor(tc, tx, ty, all_sites, nsites, step <= 1 && wf_iabs(s) <= half_w, &carved))
                    continue;
                const int ci = wf_canvas_idx(scv, tx, ty);
                scv->flags[ci] |= (uint8_t)(WF_CHUNK_PROTECTED | WF_CHUNK_ACCESS | (carved ? WF_CHUNK_CARVE : 0));
                if (rt->cost[ci] == 0xFFFFu)
                    rt->cost[ci] = 10;
            }
        }

        const int sx = (int)(ent->x - scv->x0);
        const int sy = (int)(ent->y - scv->y0);
        if (rt->cost[sy * scv->w + sx] == 0xFFFFu)
            continue; /* threshold sits on rock/water/lava/gold — preserve natural obstacle */

        int has_goal = 0;
        const int ncells = scv->w * scv->h;
        for (int i = 0; i < ncells; i++)
        {
            goal_mask[i] = (scv->flags[i] & WF_CHUNK_MAIN_ROAD) != 0 ? 1 : 0;
            has_goal |= goal_mask[i];
        }
        int first_goal = -1;
        if (has_goal)
        {
            const int len = wf_route_to_mask(rt, sx, sy, goal_mask, pts, 512, &first_goal, 0);
            if (len > 0)
            {
                wf_stamp_path(tc, scv, scv->x0, scv->y0, scv->w, pts, len, 0,
                    WF_CHUNK_ACCESS, 1, all_sites, nsites);
            }

            /* 4c. Larger Fortresses: add a second distinct access route where appropriate. */
            if (e == 0 && site->multi_route && first_goal >= 0)
            {
                const int fgx = first_goal % scv->w;
                const int fgy = first_goal / scv->w;
                int has_alt = 0;
                for (int i = 0; i < ncells; i++)
                {
                    if ((scv->flags[i] & WF_CHUNK_MAIN_ROAD) == 0)
                    {
                        goal_mask[i] = 0;
                        continue;
                    }
                    const int gx = i % scv->w;
                    const int gy = i / scv->w;
                    const int sep = wf_iabs(gx - fgx) + wf_iabs(gy - fgy);
                    goal_mask[i] = (sep >= 16) ? 1 : 0;
                    has_alt |= goal_mask[i];
                }
                if (has_alt)
                {
                    int alt_goal = -1;
                    const int alen = wf_route_to_mask(rt, sx, sy, goal_mask, pts, 512, &alt_goal, 0);
                    if (alen > 0)
                    {
                        wf_stamp_path(tc, scv, scv->x0, scv->y0, scv->w, pts, alen, 0,
                            WF_CHUNK_ACCESS, 1, all_sites, nsites);
                    }
                }
            }
        }

        /* Stage 7: Post-generation accessibility validation & automatic repair. */
        out->entrances_checked++;
        int ok = wf_validate_bfs(tc, scv, sx, sy, all_sites, nsites, visited, queue);
        if (!ok && has_goal)
        {
            for (int i = 0; i < ncells; i++)
                goal_mask[i] = (scv->flags[i] & WF_CHUNK_MAIN_ROAD) != 0 ? 1 : 0;
            int rgoal = -1;
            const int rlen = wf_route_to_mask(rt, sx, sy, goal_mask, pts, 512, &rgoal, 1);
            if (rlen > 0)
            {
                wf_stamp_path(tc, scv, scv->x0, scv->y0, scv->w, pts, rlen, 0,
                    (uint8_t)(WF_CHUNK_ACCESS | WF_CHUNK_REPAIRED), 1, all_sites, nsites);
            }
            ok = wf_validate_bfs(tc, scv, sx, sy, all_sites, nsites, visited, queue);
            if (ok) out->repairs_made++;
        }
        if (ok)
            out->entrances_connected++;
    }

    /* Copy site window's access/protected/repair flags overlapping the target chunk. */
    const int64_t ox1 = wf_max64(scv->x0, chx1), oy1 = wf_max64(scv->y0, chy1);
    const int64_t ox2 = wf_min64(scv->x0 + scv->w - 1, chx2), oy2 = wf_min64(scv->y0 + scv->h - 1, chy2);
    for (int64_t wy = oy1; wy <= oy2; wy++)
    {
        for (int64_t wx = ox1; wx <= ox2; wx++)
        {
            const uint8_t f = scv->flags[wf_canvas_idx(scv, wx, wy)];
            if (f != 0)
            {
                const int ci = (int)((wy - chy1) * WG_CHUNK + (wx - chx1));
                out->flags[ci] |= f;
            }
        }
    }
}

/******************************************************************************/
/* Public entry point                                                         */
/******************************************************************************/

/* Unexplored map previews have generator sites but no live room/door overlays.
 * Leave saved chunks untouched and only carve neutral forest earth. */
void wf_preview_roads(struct WgWorld *w, struct WgChunk *ch)
{
    if (wg_world_version(w) < WG_FOREST_ROADS_VERSION) return;
    struct WfChunkPlan plan;
    if (wf_plan_chunk(w, ch->cx, ch->cy, NULL, NULL, &plan)) return;
    for (int i = 0; i < WG_CHUNK_CELLS; ++i)
        if ((plan.flags[i] & WF_CHUNK_CARVE) && ch->biomes[i] == WgB_DarkForest &&
            ch->owners[i] == WgO_Neutral && ch->slabs[i] == WgS_Earth)
            ch->slabs[i] = WgS_Path;
}

int wf_plan_chunk(struct WgWorld *w, int32_t cx, int32_t cy,
    WfSiteQueryFn extra_sites, void *extra_ctx, struct WfChunkPlan *out)
{
    memset(out, 0, sizeof(*out));
    if (w == NULL)
        return -1;

    const int64_t chx0 = (int64_t)cx * WG_CHUNK;
    const int64_t chy0 = (int64_t)cy * WG_CHUNK;

    /* Fast path: check if this chunk contains any Dark Forest slabs at all. */
    int has_forest = 0;
    for (int y = 0; y < WG_CHUNK && !has_forest; y++)
        for (int x = 0; x < WG_CHUNK && !has_forest; x++)
            if (wg_biome_at(w, chx0 + x, chy0 + y) == WgB_DarkForest)
                has_forest = 1;
    if (!has_forest)
        return 0;

    struct WfTerrainCache tc_val;
    tc_val.w = w;
    tc_val.seed = wg_world_seed(w);
    tc_val.version = wg_world_version(w);
    tc_val.slots = wf_shared_tcache;
    struct WfTerrainCache *tc = &tc_val;

    struct WfRouter *rt = (struct WfRouter *)malloc(sizeof(*rt));
    struct WfCanvas *main_cv = (struct WfCanvas *)malloc(sizeof(*main_cv));
    struct WfCanvas *scv = (struct WfCanvas *)malloc(sizeof(*scv));
    if (!rt || !main_cv || !scv)
    {
        free(rt);
        free(main_cv);
        free(scv);
        return -1;
    }

    /* Stage 2: Collect all structures whose footprint or access corridor may affect
     * either the main path network or this chunk. */
    struct WfSite sites[WF_MAX_SITES];
    const int64_t qpad = 128;
    const int nsites = wf_collect_sites(tc, chx0 - qpad, chy0 - qpad,
        chx0 + WG_CHUNK - 1 + qpad, chy0 + WG_CHUNK - 1 + qpad,
        extra_sites, extra_ctx, sites, WF_MAX_SITES);

    /* Cache the actual obstacles, never the address of a callback whose
     * world, outpost decisions or context may have changed since the last run. */
    for (int i = 0; i < nsites; ++i)
    {
        const struct WfSite *s = &sites[i];
        uint64_t tag = wf_hash3((uint64_t)s->kind, s->x1, s->y1);
        tag = wf_hash3(tag, s->x2, s->y2);
        if (s->mask)
        {
            tag = wf_hash3(tag, s->mask_w, s->mask_h);
            for (int j = 0; j < s->mask_w * s->mask_h; ++j)
                tag = (tag ^ s->mask[j]) * 1099511628211ULL;
        }
        tc->site_tags[i] = tag;
    }

    /* Compute tight union box of this chunk + any relevant overlapping site windows. */
    int has_nearby_site = 0;
    int64_t ux1 = chx0, uy1 = chy0;
    int64_t ux2 = chx0 + WG_CHUNK - 1, uy2 = chy0 + WG_CHUNK - 1;
    for (int i = 0; i < nsites; i++)
    {
        if (sites[i].nentrances <= 0)
            continue;
        int rel = 0;
        for (int e = 0; e < sites[i].nentrances && !rel; e++)
        {
            const int64_t ex = sites[i].ent[e].x, ey = sites[i].ent[e].y;
            for (int dy = -6; dy <= 6 && !rel; dy += 3)
                for (int dx = -6; dx <= 6 && !rel; dx += 3)
                    if (wg_biome_at(w, ex + dx, ey + dy) == WgB_DarkForest)
                        rel = 1;
        }
        if (!rel)
            continue;
        const int64_t sx1 = sites[i].x1 - 38, sy1 = sites[i].y1 - 38;
        const int64_t sx2 = sites[i].x2 + 38, sy2 = sites[i].y2 + 38;
        if (!wf_overlap(sx1, sy1, sx2, sy2, chx0, chy0, chx0 + WG_CHUNK - 1, chy0 + WG_CHUNK - 1))
            continue;
        has_nearby_site = 1;
        if (sx1 < ux1) ux1 = sx1;
        if (sy1 < uy1) uy1 = sy1;
        if (sx2 > ux2) ux2 = sx2;
        if (sy2 > uy2) uy2 = sy2;
    }

    /* Stage 3: Rasterize the main path network ONCE onto the tight shared `main_cv`
     * (clamped to WF_MAX_GRID around the chunk; any site overflowing falls back). */
    if (ux2 - ux1 + 1 > WF_MAX_GRID)
    {
        ux1 = chx0 - (WF_MAX_GRID - WG_CHUNK) / 2;
        ux2 = ux1 + WF_MAX_GRID - 1;
    }
    if (uy2 - uy1 + 1 > WF_MAX_GRID)
    {
        uy1 = chy0 - (WF_MAX_GRID - WG_CHUNK) / 2;
        uy2 = uy1 + WF_MAX_GRID - 1;
    }
    main_cv->w = (int)(ux2 - ux1 + 1);
    main_cv->h = (int)(uy2 - uy1 + 1);
    main_cv->x0 = ux1;
    main_cv->y0 = uy1;
    memset(main_cv->flags, 0, (size_t)(main_cv->w * main_cv->h));
    wf_raster_main_network(tc, rt, main_cv, sites, nsites);

    /* Extract this chunk's Stage 3 flags from `main_cv`. */
    for (int ly = 0; ly < WG_CHUNK; ly++)
    {
        const int src_off = (int)((chy0 + ly - main_cv->y0) * main_cv->w + (chx0 - main_cv->x0));
        memcpy(&out->flags[ly * WG_CHUNK], &main_cv->flags[src_off], WG_CHUNK);
    }

    /* Protect any structure walkable cells (mask == 2) overlapping this chunk. */
    for (int i = 0; i < nsites; i++)
    {
        const struct WfSite *s = &sites[i];
        const int64_t ox1 = wf_max64(s->x1, chx0), oy1 = wf_max64(s->y1, chy0);
        const int64_t ox2 = wf_min64(s->x2, chx0 + WG_CHUNK - 1), oy2 = wf_min64(s->y2, chy0 + WG_CHUNK - 1);
        for (int64_t wy = oy1; wy <= oy2; wy++)
            for (int64_t wx = ox1; wx <= ox2; wx++)
                if (wf_site_cell(s, wx, wy) == 2)
                    out->flags[(wy - chy0) * WG_CHUNK + (wx - chx0)] |= (WF_CHUNK_PROTECTED | WF_CHUNK_ACCESS);
    }

    /* Stage 4 & Stage 7: Structure entrance access paths, plazas, multi-routes,
     * and full end-to-end connectivity validation & auto-repair. */
    if (has_nearby_site)
    {
        for (int i = 0; i < nsites; i++)
        {
            if (sites[i].nentrances <= 0)
                continue;
            wf_process_site(tc, rt, main_cv, scv, &sites[i], sites, nsites, cx, cy, out);
        }
    }

    wf_free_sites(sites, nsites);
    free(rt);
    free(main_cv);
    free(scv);
    return 0;
}
