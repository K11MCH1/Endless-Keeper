/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file ariadne_points.c
 *     ariadne_points support functions.
 * @par Purpose:
 *     Functions to ariadne_points.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     11 Mar 2010 - 22 Jun 2010
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "ariadne_points.h"

#include "globals.h"
#include "bflib_basics.h"
#include "gui_topmsg.h"
#include "kfx/profiling/KfxProfilingC.h"
#include "replay_rewind.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
/******************************************************************************/
kfx_rewindable int32_t count_Points;
kfx_rewindable int32_t ix_Points;
kfx_rewindable int32_t free_Points;

kfx_rewindable struct Point ari_Points[POINTS_COUNT];
/******************************************************************************/

/* Endless Keeper: temporary coordinate index for paged triangulation.
 * Rebuild from the live slots on entry. It never survives a rewind, a state
 * transfer, or a change of level. Chains keep even coincident points. */
#define POINT_BUCKETS 65536u
static AridPointId point_head[POINT_BUCKETS], point_next[POINTS_COUNT];
static TbBool point_index_active, point_index_check;
static unsigned long point_index_lookups, point_index_mismatches;

static uint32_t point_bucket(long x, long y)
{
    return (((uint32_t)x * 73856093u) ^ ((uint32_t)y * 19349663u)) & (POINT_BUCKETS - 1);
}

static void point_link(AridPointId id)
{
    uint32_t h = point_bucket(ari_Points[id].x, ari_Points[id].y);
    point_next[id] = point_head[h];
    point_head[h] = id;
}

static void point_unlink(AridPointId id)
{
    uint32_t h = point_bucket(ari_Points[id].x, ari_Points[id].y);
    for (AridPointId *p = &point_head[h]; *p >= 0; p = &point_next[*p]) {
        if (*p == id) {
            *p = point_next[id];
            return;
        }
    }
}

void nav_point_index_begin(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *v = getenv("KFX_NAV_INDEX");
        enabled = !v || atoi(v) != 0;
        point_index_check = getenv("KFX_PERF_CHECK") != NULL;
    }
    if (!enabled || ix_Points < 4 || ix_Points > POINTS_COUNT) return;
    memset(point_head, 0xff, sizeof(point_head));
    for (AridPointId i = 0; i < ix_Points; i++)
        if (ari_Points[i].y != NAV_POINT_FREE) point_link(i);
    point_index_active = true;
}

void nav_point_index_end(void)
{
    point_index_active = false;
    if (point_index_check && point_index_lookups)
        SYNCLOG("Point index: %lu lookups, %lu differences", point_index_lookups, point_index_mismatches);
}

static AridPointId point_new(void)
{
    AridPointId i;
    if (free_Points == -1)
    {
        i = ix_Points;
        if ((i < 0) || (i >= POINTS_COUNT))
        {
            WARNLOG("ix_Points overflow; %d allocated, id %d outranged",(int)count_Points,(int)ix_Points);
            erstat_inc(ESE_NoFreePathPts);
            return -1;
        }
        ix_Points++;
    } else
    {
        i = free_Points;
        if ((i < 0) || (i >= POINTS_COUNT))
        {
            ERRORDBG(13,"free_Points overflow; %d allocated, id %d outranged",(int)count_Points,(int)free_Points);
            erstat_inc(ESE_NoFreePathPts);
            return -1;
        }
        free_Points = ari_Points[i].x;
    }
    ari_Points[i].y = 0;
    count_Points++;
    KFX_C_ALLOC_NAMED(&ari_Points[i], sizeof(struct Point), "Ariadne-Points");
    KFX_C_PLOT("Ariadne: Points in use", count_Points);
    return i;
}

void point_dispose(AridPointId pt_id)
{
    KFX_C_FREE_NAMED(&ari_Points[pt_id], "Ariadne-Points");
    if (point_index_active) point_unlink(pt_id);
    AridPointId last_pt_id = free_Points;
    ari_Points[pt_id].y = NAV_POINT_FREE;
    free_Points = pt_id;
    ari_Points[pt_id].x = last_pt_id;
    count_Points--;
    KFX_C_PLOT("Ariadne: Points in use", count_Points);
}

TbBool point_set(AridPointId pt_id, long x, long y)
{
    if ((pt_id < 0) || (pt_id >= POINTS_COUNT))
    {
        return false;
    }
    ari_Points[pt_id].x = x;
    ari_Points[pt_id].y = y;
    return true;
}

struct Point *point_get(AridPointId pt_id)
{
    if ((pt_id < 0) || (pt_id >= POINTS_COUNT))
    {
        return INVALID_POINT;
    }
    return &ari_Points[pt_id];
}

TbBool point_is_invalid(const struct Point *pt)
{
    return (pt < &ari_Points[0]) || (pt > &ari_Points[POINTS_COUNT-1]) || (pt == INVALID_POINT) || (pt == NULL);
}

TbBool point_equals(AridPointId pt_idx, long pt_x, long pt_y)
{
    if ((pt_idx < 0) || (pt_idx >= POINTS_COUNT))
        return false;
    long tip_x = ari_Points[pt_idx].x;
    long tip_y = ari_Points[pt_idx].y;
    if ((tip_x != pt_x) || (tip_y != pt_y))
        return false;
    return true;
}

static AridPointId point_scan(long pt_x, long pt_y)
{
    if (pt_y == NAV_POINT_FREE) {
        return -1;
    }
    /* Skip the unused tail, but retain the array bound even if an invalid
     * high-water mark disabled the coordinate index. */
    const AridPointId end = (ix_Points < POINTS_COUNT) ? ix_Points : POINTS_COUNT;
    for (AridPointId pt_idx = 0; pt_idx < end; pt_idx++)
    {
        long tip_x = ari_Points[pt_idx].x;
        long tip_y = ari_Points[pt_idx].y;
        if ((tip_x == pt_x) && (tip_y == pt_y)) {
            return pt_idx;
        }
    }
    return -1;
}

static AridPointId allocated_point_search(long x, long y)
{
    if (!point_index_active) return point_scan(x, y);
    if (y == NAV_POINT_FREE) return -1;
    AridPointId found = -1;
    for (AridPointId i = point_head[point_bucket(x,y)]; i >= 0; i = point_next[i])
        if (ari_Points[i].x == x && ari_Points[i].y == y && (found < 0 || i < found)) found = i;
    if (point_index_check) {
        point_index_lookups++;
        AridPointId expected = point_scan(x,y);
        if (expected != found) {
            point_index_mismatches++;
            ERRORLOG("Point index differs at %ld,%ld", x, y);
            return expected;
        }
    }
    return found;
}

AridPointId point_set_new_or_reuse(long pt_x, long pt_y)
{
    KFX_C_ZONE_BEGIN_COLOR(ctx_search, "allocated_point_search", KFX_COLOR_PATHFINDING);
    AridPointId pt_idx = allocated_point_search(pt_x, pt_y);
    KFX_C_ZONE_END(ctx_search);
    if (pt_idx >= 0) {
        return pt_idx;
    }
    pt_idx = point_new();
    if (pt_idx < 0) {
        return -1;
    }
    point_set(pt_idx, pt_x, pt_y);
    if (point_index_active && pt_y != NAV_POINT_FREE) point_link(pt_idx);
    return pt_idx;
}

void triangulation_initxy_points(long startx, long starty, long endx, long endy)
{
    for (long i = 0; i < POINTS_COUNT; i++)
    {
        struct Point* pt = &ari_Points[i];
        pt->y = NAV_POINT_FREE;
    }
    ari_Points[0].x = startx;
    ari_Points[0].y = starty;
    ari_Points[1].x = endx;
    ari_Points[1].y = starty;
    ari_Points[2].x = endx;
    ari_Points[2].y = endy;
    ari_Points[3].x = startx;
    ari_Points[3].y = endy;
    ix_Points = 4;
    count_Points = 4;
    free_Points = -1;
    if (point_index_active) nav_point_index_begin();
}
/******************************************************************************/
#ifdef __cplusplus
}
#endif
