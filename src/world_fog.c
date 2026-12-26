/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_fog.c
 *     Volumetric fog over the dungeon view (see world_fog.h).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_fog.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "config_keeperfx.h"
#include "engine_camera.h"
#include "engine_lenses.h"
#include "engine_render.h"
#include "game_legacy.h"
#include "globals.h"
#include "map_columns.h"
#include "map_data.h"
#include "player_data.h"
#include "room_data.h"
#include "slab_data.h"
#include "world_dynlight.h"
#include "kfx/renderer/RendererManager.h"
#include "post_inc.h"

/* the way toward the camera: the one way in the world that does not move on the screen (the dungeon view is drawn
   without perspective), found from where small steps along x, y and up land; up is kept positive */
static TbBool view_way(const struct Camera *cam, float out[3])
{
    const long px = cam->mappos.x.val, py = cam->mappos.y.val, pz = COORD_PER_STL;
    const long d = 2048;
    long s0x, s0y, b0, s1x, s1y, b1, s2x, s2y, b2, s3x, s3y, b3;
    if (!engine_project_point_margin(px, py, pz, 1000000, &s0x, &s0y, &b0) ||
        !engine_project_point_margin(px + d, py, pz, 1000000, &s1x, &s1y, &b1) ||
        !engine_project_point_margin(px, py + d, pz, 1000000, &s2x, &s2y, &b2) ||
        !engine_project_point_margin(px, py, pz + d, 1000000, &s3x, &s3y, &b3))
        return false;
    /* the screen's x and y for a step along each axis */
    const double ax = (double)(s1x - s0x), ay = (double)(s2x - s0x), az = (double)(s3x - s0x);
    const double bx = (double)(s1y - s0y), by = (double)(s2y - s0y), bz = (double)(s3y - s0y);
    double nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
    const double len = sqrt(nx * nx + ny * ny + nz * nz);
    if (len < 1e-6)
        return false;
    if (nz < 0.0)
    {
        nx = -nx;
        ny = -ny;
        nz = -nz;
    }
    out[0] = (float)(nx / len);
    out[1] = (float)(ny / len);
    out[2] = (float)(nz / len);
    return (out[2] > 0.05f);
}

void world_fog_iso(const struct Camera *cam, long view_cells)
{
    if ((volumetric_fog_level <= 0) || (cam == NULL) || (lens_mode != 0))
        return;
    float d[WORLD_FOG_DATA];
    memset(d, 0, sizeof(d));
    d[0] = 1.0f;
    if (!view_way(cam, &d[1]))
    {
        /* (should not happen: the camera looks down from the south) */
        d[1] = 0.0f;
        d[2] = 0.6f;
        d[3] = 0.8f;
    }
    d[4] = (float)(((engine_world_ox % 768) + 768) % 768);
    d[5] = (float)(((engine_world_oy % 768) + 768) % 768);
    d[6] = (float)world_dynlight_fog_pick(cam, view_cells, engine_world_ox, engine_world_oy, &d[8], WORLD_FOG_LIGHTS);
    RendererSetVolumetricFog(d, WORLD_FOG_DATA);
    static int logged = 0;
    if ((getenv("KFX_VFOG_DEBUG") != NULL) && ((logged++ % 240) == 0))
        JUSTMSG("Volumetric fog: toward the camera (%.3f, %.3f, %.3f), %d lights", d[1], d[2], d[3], (int)d[6]);
}

static unsigned char clamp_byte(long v)
{
    return (unsigned char)((v < 0) ? 0 : (v > 255) ? 255 : v);
}

int world_fog_map(unsigned char *l0, unsigned char *l1, int n, long x0, long x1, long y0, long y1)
{
    int changed = 0;
    /* test switch KFX_VFOG_AS=graveyard|lava|water: portal slabs drawn as that in the fog map (the look alone) */
    static int as_read = 0;
    static SlabKind as_kind = SlbT_ENTRANCE;
    if (!as_read)
    {
        as_read = 1;
        const char *as = getenv("KFX_VFOG_AS");
        if (as != NULL)
            as_kind = (strcmp(as, "graveyard") == 0) ? SlbT_GRAVEYARD : (strcmp(as, "lava") == 0) ? SlbT_LAVA :
                      (strcmp(as, "water") == 0) ? SlbT_WATER : SlbT_ENTRANCE;
    }
    for (long y = y0; y < y1; y++)
    {
        const size_t row = (size_t)(((y % n) + n) % n) * (size_t)n;
        for (long x = x0; x < x1; x++)
        {
            unsigned char a[4] = { 0, 0, 0, 0 }, b[4] = { 128, 128, 0, 0 };
            const struct SlabMap *slb = get_slabmap_block(x, y);
            const MapSubtlCoord sx = slab_subtile_center(x), sy = slab_subtile_center(y);
            if (!slabmap_block_invalid(slb) && map_block_revealed(get_map_block_at(sx, sy), my_player_number))
            {
                /* open: no higher than the floor (the floor is one cube; lava and water lie lower) */
                if (get_floor_filled_subtiles_at(sx, sy) <= 1)
                    a[0] = 255;
                switch (((slb->kind == SlbT_ENTRANCE) && (as_kind != SlbT_ENTRANCE)) ? as_kind : slb->kind)
                {
                case SlbT_LAVA:
                    a[3] = 255;
                    break;
                case SlbT_WATER:
                    b[2] = 255;
                    break;
                case SlbT_ICE:
                case SlbT_CRACKED_ICE:
                    b[3] = 255;
                    break;
                case SlbT_PATH:
                {
                    /* snow: the winter texture pack (variation 2), as world_grade_ground_mask */
                    const unsigned char ext = (*slab_ext_ptr(get_slab_number(x, y))) & 0x1F;
                    const int variation = (ext == 0) ? (int)game.texture_id : (ext - 1);
                    if (variation == 2)
                        b[3] = 160;
                    break;
                }
                case SlbT_GRAVEYARD:
                    a[2] = 255;
                    break;
                case SlbT_ENTRANCE:
                {
                    a[1] = 255;
                    const struct Room *room = room_get(slb->room_index);
                    if (!room_is_invalid(room))
                    {
                        /* the way to the room's middle, from the slab's, in quarter subtiles */
                        const long dx = 4 * ((long)room->central_stl_x - (long)sx);
                        const long dy = 4 * ((long)room->central_stl_y - (long)sy);
                        b[0] = clamp_byte(128 + dx);
                        b[1] = clamp_byte(128 + dy);
                    }
                    break;
                }
                default:
                    break;
                }
            }
            unsigned char *p0 = l0 + (row + (size_t)(((x % n) + n) % n)) * 4;
            unsigned char *p1 = l1 + (row + (size_t)(((x % n) + n) % n)) * 4;
            if ((memcmp(p0, a, 4) != 0) || (memcmp(p1, b, 4) != 0))
            {
                memcpy(p0, a, 4);
                memcpy(p1, b, 4);
                changed++;
            }
        }
    }
    return changed;
}
