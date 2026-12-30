/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file engine_render.c
 *     Rendering the 3D view functions.
 * @par Purpose:
 *     Functions for displaying drawlist elements on screen.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     20 Mar 2009 - 20 May 2011
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/RendererManager.h"
#include "kfx/renderer/RendererSettings.h" // g_renderer_settings.creature_outline_class_mask
#include "kfx/renderer/SpriteScale.h"
#include "kfx/renderer/DrawState.h"
#include <stddef.h>

#include "engine_render.h"
#include "engine_buckets.h"
#include "globals.h"
#include "creature_shadow.h"
#include "thing_creature.h"
#include "thing_corpses.h"

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_fileio.h"
#include "bflib_math.h"
#include <math.h>
#include <limits.h>
#include "bflib_planar.h"
#include "bflib_render.h"
#include "bflib_sprite.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "config_creature.h"
#include "config.h"
#include <stdlib.h>
#include "config_players.h"
#include "config_settings.h"
#include "config_spritecolors.h"
#include "config_terrain.h"
#include "config_keeperfx.h"
#include "creature_graphics.h"
#include "creature_batform.h"
#include "creature_fire_troll.h"
#include "creature_submerge.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "creature_states_gardn.h"
#include "creature_states_lair.h"
#include "creature_states_mood.h"
#include "custom_sprites.h"
#include "cursor_tag.h"
#include "engine_arrays.h"
#include "engine_camera.h"
#include "engine_lenses.h"
#include "engine_redraw.h"
#include "engine_textures.h"
#include "local_camera.h"
#include "local_possession.h"
#include "map_utils.h"
#include "front_simple.h"
#include "frontend.h"
#include "game_heap.h"
#include "game_lghtshdw.h"
#include "gui_draw.h"
#include "keeperfx.hpp"
#include "kjm_input.h"
#include "player_instances.h"
#include "roomspace_input.h"
#include "slab_data.h"
#include "sprites.h"
#include "thing_stats.h"
#include "thing_traps.h"
#include "creature_cube.h"
#include "sprite_recolour.h"
#include "room_data.h"
#include "thing_objects.h"
#include "thing_doors.h"
#include "thing_list.h"
#include "vidfade.h"
#include "vidmode.h"
#include "world_pages.h"
#include "observer.h"
#include "map_data.h"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "world_creature_window.h"
#include "creature_states_rsrch.h"
#include "room_workshop.h"
#include "kfx/LocalPerformance.h"
#include "forest_elf_trap.h"
#include "world_grade.h"
#include "net_state.h"
#include "world_gen.h"

#include "world_colours.h"
#include "world_misdeeds.h"
#include "world_particles.h"
#include "world_intimidate.h"
#include "world_consecrate.h"
#include "world_keepsake.h"
#include "world_level_window.h"
#include "world_resurrect.h"
#include "world_champion.h"
#include "world_pastlives.h"
#include "world_dynlight.h"
#include "world_fog.h"
#include "world_boss.h"
#include "world_setpiece.h"
#include "config_effects.h"
#include "world_boss_roles.h"
#include "world_migrate.h"
#include "world_fill.h"
#include "world_splash.h"
#include "config_magic.h"
#include "sprite_recolour.h"
#include "world_progress.h"
#include "world_reaper.h"
#include "world_debug_menu.h"
#include "world_workshop.h"
#include "kfx/renderer/CreatureModel.h"
#include "config_keeperfx.h"
#include "game_legacy.h"
#include "world_hand_predict.h"
#include <math.h>
#include "world_undead.h"
#include "world_info_shade.h"
#include "world_vault.h"
#include "ui_molten.h"
#include "magic_powers.h"
#include "dungeon_data.h"
#include "kfx/platform/SaveTrace.h"
#include "kfx/save/SaveManager.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

static void keepsake_float_gem_draw(void); /* (Endless Keeper: the Treasury's floating gem) */

#define TO_FIXED(x)    ((x) << 16)
#define FROM_FIXED(x)    ((x) >> 16)
#define ABYSS_WALL_RENDER_HEIGHT 6
#define ABYSS_WALL_TOP_BRIGHTNESS 70
#define ABYSS_WALL_BOTTOM_BRIGHTNESS 0
#define ABYSS_LAVA_SCROLL_SPEED 0.75f
#define ABYSS_WATER_SCROLL_SPEED 2.25f
#define ABYSS_LIQUID_SCROLL_CYCLE 128.0f

// QKinds enum, BasicQ, and all BucketKind* item structs moved to
// engine_buckets.h so GLWorldViewRenderer can walk the same
// buckets[] list (included above). buckets[] itself stays defined here
// (below), only extern-declared there.

struct MinMax;
struct Camera;
struct PlayerInfo;

/* Corner slot holding the ceiling vertex. Slots 0..COLUMN_STACK_HEIGHT belong to the
   cubes of a column and the abyss walls own the slots above them, so the ceiling needs
   a slot of its own past both. Sharing slot COLUMN_STACK_HEIGHT with the cubes made a
   column with every cube filled draw its top face and topmost side at ceiling height. */
#define ENGINE_COL_CEILING_CORNER (COLUMN_STACK_HEIGHT + ABYSS_WALL_RENDER_HEIGHT + 3)

struct EngineCol {
    struct EngineCoord cors[ENGINE_COL_CEILING_CORNER + 1];
};

struct SideOri {
    unsigned char back_texture_index;
    unsigned char top_texture_index;
    unsigned char front_texture_index;
    unsigned char bottom_texture_index;
};

/******************************************************************************/
static const struct SideOri sideoris[] = {
    { 0,  1,  2,  3},
    { 0,  0,  3,  2},
    { 1,128,  2,  1},
    { 0,  3,128,  2},
    { 3,  0,  1,  0},
    { 3,  2,  1,  0},
    {128, 3,  0,  1},
    { 2,  0,  1,  2},
    { 3,  0,  0,  1},
    { 0,  3,  2,128},
};

long const x_offs[] =  { 0, 1, 1, 0};
long const y_offs[] =  { 0, 0, 1, 1};
long const x_step1[] = { 0,-1, 0, 1};
long const y_step1[] = { 1, 0,-1, 0};
long const x_step2[] = { 1, 0,-1, 0};
long const y_step2[] = { 0, 1, 0,-1};
long const orient_table_xflip[] =  {0, 0, 1, 1};
long const orient_table_yflip[] =  {0, 1, 1, 0};
long const orient_table_rotate[] = {0, 1, 0, 1};
long const orient_to_mapU1[] = { 0x00, 0x1F0000, 0x1F0000, 0x00 };
long const orient_to_mapU2[] = { 0x1F0000, 0x1F0000, 0x00, 0x00 };
long const orient_to_mapU3[] = { 0x1F0000, 0x00, 0x00, 0x1F0000 };
long const orient_to_mapU4[] = { 0x00, 0x00, 0x1F0000, 0x1F0000 };
long const orient_to_mapV1[] = { 0x00, 0x00, 0x1F0000, 0x1F0000 };
long const orient_to_mapV2[] = { 0x00, 0x1F0000, 0x1F0000, 0x00 };
long const orient_to_mapV3[] = { 0x1F0000, 0x1F0000, 0x00, 0x00 };
long const orient_to_mapV4[] = { 0x1F0000, 0x00, 0x00, 0x1F0000 };

unsigned char const height_masks[] = {
  0, 1, 2, 2, 3, 3, 3, 3,
  4, 4, 4, 4, 4, 4, 4, 4,
  5, 5, 5, 5, 5, 5, 5, 5,
  5, 5, 5, 5, 5, 5, 5, 5,
  6, 6, 6, 6, 6, 6, 6, 6,
  6, 6, 6, 6, 6, 6, 6, 6,
  6, 6, 6, 6, 6, 6, 6, 6,
  6, 6, 6, 6, 6, 6, 6, 6,
  7, 7, 7, 7, 7, 7, 7, 7,
  7, 7, 7, 7, 7, 7, 7, 7,
  7, 7, 7, 7, 7, 7, 7, 7,
  7, 7, 7, 7, 7, 7, 7, 7,
  7, 7, 7, 7, 7, 7, 7, 7,
  7, 7, 7, 7, 7, 7, 7, 7,
  7, 7, 7, 7, 7, 7, 7, 7,
  7, 7, 7, 7, 7, 7, 7, 7,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
  8, 8, 8, 8, 8, 8, 8, 8,
};

// View distance related
struct MinMax minmaxs[MINMAX_LENGTH];
unsigned char *getpoly;
unsigned char poly_pool[POLY_POOL_SIZE];
/* Endless Keeper (depth effects): the subtile the camera is over this frame; the corners' world places are from it */
long engine_world_ox = 0, engine_world_oy = 0;
unsigned char *poly_pool_end;
BucketLink buckets[BUCKETS_COUNT];
long cells_away;
long max_i_can_see;
const int MAX_I_CAN_SEE_OVERHEAD = (MINMAX_LENGTH/2)-2;
struct EngineCol ecs1[MINMAX_LENGTH-1];
struct EngineCol ecs2[MINMAX_LENGTH-1];
struct EngineCol *front_ec;
struct EngineCol *back_ec;
float hud_scale;

int line_box_size = 150; // Default value, overwritten by cfg setting
int creature_status_size = 16; // Default value, overwritten by cfg setting
static int water_wibble_angle = 0;
static float render_water_wibble = 0; // Rendering float
static float render_abyss_lava_scroll;
static float render_abyss_water_scroll;
static struct Coord2d texture_scroll;
static unsigned long render_problems;
static long render_prob_kind;

Offset vert_offset[3];
Offset hori_offset[3];
Offset high_offset[3];
long x_init_off;
long y_init_off;
/** Subtile the screen-to-floor maths is relative to: 0 on normal maps (stock), the camera's subtile in the
 * endless world's paged map, whose absolute coordinates are too large for the projection's precision. */
MapSubtlCoord render_base_stl_x;
MapSubtlCoord render_base_stl_y;
long floor_pointed_at_x;
long floor_pointed_at_y;

static long fade_scaler;
static long fade_way_out;
static long map_roll;
static long map_tilt;
static long view_alt;
static long fade_min;
static long fade_range;
static long depth_init_off;
static int normal_shade_left;
static int normal_shade_right;
static long apos;
static long bpos;
static long split1at;
static long split2at;
static long map_x_pos;
static ThingIndex third_person_shown_thing;
static long third_person_near_depth;
static long map_y_pos;
static long map_z_pos;
static int normal_shade_front;
static int normal_shade_back;
static long me_distance;
static long thelens;
static long fade_mmm;
static long spr_map_angle;
static long lfade_max;
static long lfade_min;
static unsigned char thing_being_displayed_is_creature;
static long global_scaler;
static long water_source_cutoff;
static long water_y_offset;
static long cam_map_angle;

static struct M33 camera_matrix;
struct EngineCoord object_origin;

short mx;
short my;
short mz;
unsigned char temp_cluedo_mode; // This is true(1) if the "short wall" have been enabled in the graphics options
struct Thing *thing_being_displayed;

TbSpriteData *keepsprite[KEEPSPRITE_LENGTH];
TbSpriteData sprite_heap_handle[KEEPSPRITE_LENGTH];
struct HeapMgrHeader *graphics_heap;
TbFileHandle jty_file_handle;

struct MapVolumeBox map_volume_box;
long view_height_over_2;
long view_width_over_2;
long z_threshold_near;
long split_2;
long fade_max;

static const char splittypes[64] = {
    0, 0, 0, 0, 0, 1, 1, 1, 0, 1, 5, 5, 0, 1, 5, 5,
    0, 2, 2, 2, 3, 4, 4, 4, 3, 4, 8, 8, 3, 4, 8, 8,
    0, 2, 6, 6, 3, 4, 9, 9, 7, 10, 11, 11, 7, 10, 11, 11,
    0, 2, 6, 6, 3, 4, 9, 9, 7, 10, 11, 11, 7, 10, 11, 11
};

/******************************************************************************/
#ifdef __cplusplus
}
#endif
/******************************************************************************/
static void do_map_who(short tnglist_idx);
static void forest_at(int x, int y);
static void forest_at_far(long sx, long sy);
static void do_map_who_for_thing(struct Thing *thing);
static void (*render_sprite_debug_fn) (struct Thing*, long scrpos_x, long scrpos_y) = NULL;
static int render_sprite_debug_level = 0;
static void draw_keepsprite_unscaled_in_buffer(unsigned short kspr_n, short angle, unsigned char current_frame, unsigned char *outbuf);
void draw_jonty_mapwho(struct BucketKindJontySprite *jspr);

static TbBool animation_sprite_id_invalid(unsigned short animation_sprite)
{
    return ((animation_sprite >= CREATURE_FRAMELIST_LENGTH) && (animation_sprite < KEEPERSPRITE_ADD_OFFSET))
        || (animation_sprite >= KEEPERSPRITE_ADD_OFFSET + KEEPERSPRITE_ADD_NUM);
}
/******************************************************************************/

static void calculate_hud_scale(struct Camera *cam) {
    // hud_scale is the current camera zoom converted to a percentage that ranges between base level zoom and fully zoomed out.
    // HUD items: creature status flowers, room flags, popup gold numbers. They scale with the zoom.
    float range_input = cam->zoom;
    float range_min;
    float range_max;
    switch (cam->view_mode) {
        case PVM_IsoWibbleView:
        case PVM_IsoStraightView:
            range_min = CAMERA_ZOOM_AT_100; // Fully zoomed out (as far as before 2026-12-11: the same sizes there)
            range_max = 4100; // Base zoom level
            break;
        case PVM_FrontView:
            range_min = FRONTVIEW_CAMERA_ZOOM_AT_100; // Fully zoomed out (as far as before 2026-12-11)
            range_max = 32768; // Base zoom level
            break;
        default:
            hud_scale = 0;
            return;
    }
    if (range_input < range_min) {
        range_input = range_min;
    } else if (range_input > range_max) {
        range_input = range_max;
    }
    hud_scale = ((range_input - range_min)) / (range_max - range_min);
}

extern float interpolate_time;  // main.cpp

float interpolate(float previous, float current)
{
    if (! is_feature_on(Ft_DeltaTime))
        return current;

    return LbLerp(previous, current, interpolate_time);
}

// For things that stop moving when the game is paused.
float interpolate_synced(float previous, float current)
{
    if (flag_is_set(game.operation_flags, GOF_Paused))
        return current;

    return interpolate(previous, current);
}

/** interpolate_synced for an x or y map position. The chunked world's positions (about 4e8) are far past float's
 *  24 bits, where a float steps by 32: there the step is interpolated instead of the position. Normal maps keep
 *  the stock float maths. */
MapCoord interpolate_coord_synced(MapCoord previous, MapCoord current)
{
    if (!world_paged)
        return (MapCoord)interpolate_synced(previous, current);
    if (flag_is_set(game.operation_flags, GOF_Paused) || !is_feature_on(Ft_DeltaTime))
        return current;
    return previous + (MapCoord)((float)(current - previous) * interpolate_time);
}

struct ThingInterpolateResult interpolate_thing(struct Thing *thing)
{
    struct ThingInterpolateResult result;

    const TbBool fresh = get_gameturn() - thing->creation_turn <= 1;
    /* mp: server */
    if (fresh && !netstate_is_client())
    {
        // Set initial interp position when Thing has just been created
        thing->previous_mappos = thing->mappos;
        thing->previous_floor_height = thing->floor_height;
    }

    /* A client receives only the bytes that changed. Initialising a new
     * particle in the replicated slot corrupts the next reuse of that slot
     * across distant chunks. Draw it at its current position locally. */
    const struct Coord3d *prev = fresh ? &thing->mappos : &thing->previous_mappos;
    result.mappos.x.val = interpolate_coord_synced(prev->x.val, thing->mappos.x.val);
    result.mappos.y.val = interpolate_coord_synced(prev->y.val, thing->mappos.y.val);
    result.mappos.z.val = interpolate_synced(prev->z.val, thing->mappos.z.val);
    result.floor_height = fresh ? thing->floor_height : interpolate_synced(thing->previous_floor_height, thing->floor_height);

    // Cancel interpolation if distance to interpolate is too far. This is a
    // catch-all to solve any remaining interpolation bugs.
    if ((abs(prev->x.val - thing->mappos.x.val) >= 10000) ||
        (abs(prev->y.val - thing->mappos.y.val) >= 10000) ||
        (abs(prev->z.val - thing->mappos.z.val) >= 10000))
    {
        ERRORLOG("The %s index %d owned by player %d moved an unrealistic distance((%d,%d,%d) to (%d,%d,%d)), refusing interpolation.",
                 thing_model_name(thing), (int)thing->index, (int)thing->owner,
                 thing->previous_mappos.x.stl.num, thing->previous_mappos.y.stl.num, thing->previous_mappos.z.stl.num,
                 thing->mappos.x.stl.num, thing->mappos.y.stl.num, thing->mappos.z.stl.num);
        result.mappos = thing->mappos;
        result.floor_height = thing->floor_height;
    }
    offset_local_possession_shot(thing, &result.mappos);
    offset_local_possession_view(thing, &result.mappos);

    return result;
}

static void get_floor_pointed_at(long x, long y, int32_t *floor_x, int32_t *floor_y)
{
    long long ofs_x;
    long long ofs_y;
    long long sor_hp;
    long long sor_hn;
    long long sor_vp;
    long long sor_vn;
    long long der_hp;
    long long der_hn;
    long long der_vp;
    long long der_vn;
    long long div_v;
    long long div_h;
    if ( (vert_offset[1] == 0) && (hori_offset[1] == 0) )
    {
        *floor_x = 0;
        *floor_y = 0;
        return;
    }
    ofs_x = (long long)x - (long long)x_init_off;
    ofs_y = (long long)y - (long long)y_init_off;
    sor_vp = (((long long)vert_offset[1] * ofs_x) / 2LL);
    sor_vn = (((long long)vert_offset[0] * ofs_y) / 2LL);
    der_vp = ((long long)hori_offset[0] * (long long)vert_offset[1]) / 8LL;
    der_vn = ((long long)vert_offset[0] * (long long)hori_offset[1]) / 8LL;
    sor_hp = (((long long)hori_offset[1] * ofs_x) / 2LL);
    sor_hn = (((long long)hori_offset[0] * ofs_y) / 2LL);
    der_hp = ((long long)vert_offset[0] * (long long)hori_offset[1]) / 8LL;
    der_hn = ((long long)hori_offset[0] * (long long)vert_offset[1]) / 8LL;
    div_v = (der_vp - der_vn) >> 8;
    div_h = (der_hp - der_hn) >> 8;
    if (div_v == 0 || div_h == 0)
    {
        ERRORLOG("Invalid floor value from %ld,%ld", x, y);
        *floor_x = 0;
        *floor_y = 0;
        return;
    }
    *floor_y = render_base_stl_x + (((sor_vp - sor_vn) / div_v) >> 2);
    *floor_x = render_base_stl_y + (((sor_hp - sor_hn) / div_h) >> 2);
}

static long compute_cells_away(void) // For overhead view, not for 1st person view
{
    long half_width;
    long half_height;
    int32_t xmin;
    int32_t ymin;
    int32_t xmax;
    int32_t ymax;
    int32_t xcell;
    int32_t ycell;
    long ncells_a;
    half_width = (local_state.engine_window_width >> 1);
    half_height = (local_state.engine_window_height >> 1);
    xcell = ((half_width<<1) + (half_width>>4))/pixel_size - local_state.engine_window_x/pixel_size;
    ycell = ((8 * high_offset[1]) >> 8) - (half_width>>4)/pixel_size - local_state.engine_window_y/pixel_size;
    get_floor_pointed_at(xcell, ycell, &xmax, &ymax);
    xcell = (half_width)/pixel_size - local_state.engine_window_x/pixel_size;
    ycell = (half_height)/pixel_size - local_state.engine_window_y/pixel_size;
    get_floor_pointed_at(xcell, ycell, &xmin, &ymin);
    xcell = abs(ymax - ymin);
    ycell = abs(xmax - xmin);
    if (ycell >= xcell) {
        ncells_a = ycell + (xcell >> 1);
    } else {
        ncells_a = xcell + (ycell >> 1);
    }
    ncells_a += 2;
    if (ncells_a > MAX_I_CAN_SEE_OVERHEAD) {
        ncells_a = MAX_I_CAN_SEE_OVERHEAD;
    }
    return ncells_a;
}

static void init_coords_and_rotation(struct EngineCoord *origin,struct M33 *matx)
{
    origin->x = 0;
    origin->y = 0;
    origin->z = 0;
    matx->r[0].v[0] = 0x4000u;
    matx->r[0].v[1] = 0;
    matx->r[0].v[2] = 0;
    matx->r[1].v[0] = 0;
    matx->r[1].v[1] = 0x4000u;
    matx->r[1].v[2] = 0;
    matx->r[2].v[0] = 0;
    matx->r[2].v[1] = 0;
    matx->r[2].v[2] = 0x4000u;
}

static void update_fade_limits(long ncells_a)
{
    fade_max = (ncells_a << 8);
    fade_scaler = (ncells_a << 8);
    fade_way_out = (ncells_a + 1) << 8;
    fade_min = (768 * ncells_a) / 4;
    z_threshold_near = (split1at << 8);
    split_2 = (split2at << 8);
}

static void update_normal_shade(struct M33 *matx)
{
    normal_shade_left = matx->r[2].v[0];
    normal_shade_right = -matx->r[2].v[0];
    normal_shade_back = -matx->r[2].v[2];
    normal_shade_front = matx->r[2].v[2];
    if (normal_shade_front < 0)
      normal_shade_front = 0;
    if (normal_shade_back < 0)
      normal_shade_back = 0;
    if (normal_shade_left < 0)
      normal_shade_left = 0;
    if (normal_shade_right < 0)
      normal_shade_right = 0;
}

void update_engine_settings(void)
{
    switch (settings.video_detail_level)
    {
    case 0:
        split1at = 4;
        split2at = 3;
        break;
    case 1:
        split1at = 3;
        split2at = 2;
        break;
    case 2:
        split1at = 2;
        split2at = 1;
        break;
    case 3:
    default:
        split1at = 0;
        split2at = 0;
        break;
    }
    me_pointed_at = NULL;
    me_distance = 100000000;
    max_i_can_see = get_max_i_can_see_from_settings();
    const struct UserState *ustate = get_local_user_state_prediction();
    if ((lens_mode != 0) || user_state_invalid(ustate))
      temp_cluedo_mode = 0;
    else
      temp_cluedo_mode = (ustate->prefs[UPref_WallHeight] != 0);
    thing_pointed_at = NULL;
}

/**
 * Sets the reserved amount of poly pool entries.
 * Entries which are reserved won't be filled by standard rendering items, even if the queue is full.
 * @param nitems
 */
static void poly_pool_end_reserve(int nitems)
{
    poly_pool_end = &poly_pool[sizeof(poly_pool)-(nitems*sizeof(struct BucketKindSlabSelector))];
}

static TbBool is_free_space_in_poly_pool(int nitems)
{
    return (getpoly+(nitems*sizeof(struct BucketKindSlabSelector)) <= poly_pool_end);
}

static void rotpers_parallel_3(struct EngineCoord *epos, struct M33 *matx, long zoom)
{
    long factor_w;
    long factor_h;
    long inp_x;
    long inp_y;
    long inp_z;
    long long out_x;
    long long out_y;
    inp_x = epos->x;
    inp_y = epos->y;
    inp_z = epos->z;
    /* All products in 64 bits: the camera position comes in as absolute map coordinates, which overflow a 32-bit
     * product past about 512 subtiles (the endless world's virtual map is much larger). Same results otherwise. */
    out_x = ((long long)inp_z * matx->r[0].v[2] + ((long long)inp_y + matx->r[0].v[0]) * ((long long)inp_x + matx->r[0].v[1]) - (long long)matx->r[0].v[3] - (long long)inp_x * inp_y) >> 14;
    epos->x = out_x;
    out_y = ((long long)inp_z * matx->r[1].v[2] + ((long long)inp_y + matx->r[1].v[0]) * ((long long)inp_x + matx->r[1].v[1]) - (long long)matx->r[1].v[3] - (long long)inp_x * inp_y) >> 14;
    epos->y = out_y;
    epos->z = ((long long)inp_z * matx->r[2].v[2] + ((long long)inp_y + matx->r[2].v[0]) * ((long long)inp_x + matx->r[2].v[1]) - (long long)matx->r[2].v[3] - (long long)inp_x * inp_y) >> 14;
    factor_w = (long)view_width_over_2 + (zoom * out_x >> 16);
    epos->view_width = factor_w;
    factor_h = (long)view_height_over_2 - (zoom * out_y >> 16);
    epos->view_height = factor_h;
    if (factor_w < 0)
    {
        epos->clip_flags |= 0x0008;
    } else
    if (vec_window_width <= factor_w)
    {
        epos->clip_flags |= 0x0010;
    }
    if (factor_h < 0)
    {
        epos->clip_flags |= 0x0020;
    } else
    if (factor_h >= vec_window_height)
    {
        epos->clip_flags |= 0x0040;
    }
    epos->clip_flags |= 0x0400;
}

static void base_vec_normalisation(struct M33 *matx, unsigned char a2)
{
    struct M31 *vec;
    vec = &matx->r[a2];
    long rv0;
    long rv1;
    long rv2;
    long rvlen;
    rv0 = vec->v[0];
    rv1 = vec->v[1];
    rv2 = vec->v[2];
    rvlen = LbSqrL(rv0 * rv0 + rv1 * rv1 + rv2 * rv2);
    vec->v[0] = (rv0 << 14) / rvlen;
    vec->v[1] = (rv1 << 14) / rvlen;
    vec->v[2] = (rv2 << 14) / rvlen;
}

static void vec_cross_prod(struct M31 *outvec, const struct M31 *vec2, const struct M31 *vec3)
{
    outvec->v[0] = vec3->v[2] * vec2->v[1] - vec3->v[1] * vec2->v[2];
    outvec->v[1] = vec3->v[0] * vec2->v[2] - vec3->v[2] * vec2->v[0];
    outvec->v[2] = vec3->v[1] * vec2->v[0] - vec3->v[0] * vec2->v[1];
}

static void matrix_transform(struct M31 *outvec, const struct M33 *matx, const struct M31 *vec2)
{
    outvec->v[0] = matx->r[0].v[2] * vec2->v[2] + matx->r[0].v[0] * vec2->v[0] + matx->r[0].v[1] * vec2->v[1];
    outvec->v[1] = matx->r[1].v[2] * vec2->v[2] + matx->r[1].v[0] * vec2->v[0] + matx->r[1].v[1] * vec2->v[1];
    outvec->v[2] = matx->r[2].v[2] * vec2->v[2] + matx->r[2].v[1] * vec2->v[1] + matx->r[2].v[0] * vec2->v[0];
}

static void rotate_base_axis(struct M33 *matx, short angle, unsigned char axis)
{
    unsigned char scor0;
    unsigned char scor1;
    unsigned char scor2;
    switch (axis)
    {
    case 1:
        scor0 = 1;
        scor1 = 2;
        scor2 = 0;
        break;
    case 2:
        scor0 = 0;
        scor1 = 2;
        scor2 = 1;
        break;
    case 3:
        scor0 = 0;
        scor1 = 1;
        scor2 = 2;
        break;
    default:
        ERRORLOG("Bad axis");
        scor0 = 0;
        scor1 = 1;
        scor2 = 2;
        break;
    }

    struct M33 matt;
    {
#define TRIG_LIMIT (1 << (LbFPMath_TrigmBits - 2))
        int angle_sin;
        int angle_cos;
        angle_sin = LbSinL(angle) >> 2;
        angle_cos = LbCosL(angle) >> 2;
        long matrix_x_component;
        long matrix_y_component;
        long matrix_z_component;
        matrix_x_component = matx->r[scor2].v[0];
        matrix_z_component = matx->r[scor2].v[2];
        matrix_y_component = matx->r[scor2].v[1];
        long shf0;
        long shf1;
        long shf2;
        long mag0;
        long mag1;
        long mag2;
        matt.r[0].v[0] = (matrix_x_component * matrix_x_component >> 14) + (angle_cos * (TRIG_LIMIT - (matrix_x_component * matrix_x_component >> 14)) >> 14);
        matt.r[1].v[1] = (matrix_y_component * matrix_y_component >> 14) + (angle_cos * (TRIG_LIMIT - (matrix_y_component * matrix_y_component >> 14)) >> 14);
        matt.r[2].v[2] = (matrix_z_component * matrix_z_component >> 14) + (angle_cos * (TRIG_LIMIT - (matrix_z_component * matrix_z_component >> 14)) >> 14);
        mag2 = (TRIG_LIMIT - angle_cos) * (matrix_y_component * matrix_x_component >> 14) >> 14;
        shf2 = angle_sin * matrix_z_component >> 14;
        mag1 = (TRIG_LIMIT - angle_cos) * (matrix_x_component * matrix_z_component >> 14) >> 14;
        shf1 = angle_sin * matrix_y_component >> 14;
        mag0 = (TRIG_LIMIT - angle_cos) * (matrix_y_component * matrix_z_component >> 14) >> 14;
        shf0 = angle_sin * matrix_x_component >> 14;
        matt.r[0].v[1] = mag2 - shf2;
        matt.r[0].v[2] = mag1 + shf1;
        matt.r[1].v[2] = mag0 - shf0;
        matt.r[1].v[0] = mag2 + shf2;
        matt.r[2].v[0] = mag1 - shf1;
        matt.r[2].v[1] = mag0 + shf0;
#undef TRIG_LIMIT
    }

    struct M31 locvec;
    matrix_transform(&locvec, &matt, &matx->r[scor0]);
    matx->r[scor0].v[0] = locvec.v[0] >> 14;
    matx->r[scor0].v[1] = locvec.v[1] >> 14;
    matx->r[scor0].v[2] = locvec.v[2] >> 14;
    matrix_transform(&locvec, &matt, &matx->r[scor1]);
    matx->r[scor1].v[0] = locvec.v[0] >> 14;
    matx->r[scor1].v[1] = locvec.v[1] >> 14;
    matx->r[scor1].v[2] = locvec.v[2] >> 14;
    base_vec_normalisation(matx, 2);

    vec_cross_prod(&locvec, &matx->r[2], &matx->r[0]);
    matx->r[1].v[0] = locvec.v[0] >> 14;
    matx->r[1].v[1] = locvec.v[1] >> 14;
    matx->r[1].v[2] = locvec.v[2] >> 14;
    base_vec_normalisation(matx, 1);

    vec_cross_prod(&locvec, &matx->r[1], &matx->r[2]);
    matx->r[0].v[0] = locvec.v[0] >> 14;
    matx->r[0].v[1] = locvec.v[1] >> 14;
    matx->r[0].v[2] = locvec.v[2] >> 14;
    base_vec_normalisation(matx, 0);

    matx->r[0].v[3] = matx->r[0].v[0] * matx->r[0].v[1];
    matx->r[1].v[3] = matx->r[1].v[0] * matx->r[1].v[1];
    matx->r[2].v[3] = matx->r[2].v[0] * matx->r[2].v[1];
}

struct WibbleTable *get_wibble_from_table(struct Camera *cam, long table_index, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (table_index < 0 || table_index >= WIBBLE_TABLE_SIZE) {
        ERRORLOG("Invalid wibble table index %ld", table_index);
        return &blank_wibble_table[0];
    }
    if ((cam->view_mode != PVM_IsoStraightView) && (cam->view_mode != PVM_FrontView))
    {
        return &wibble_table[table_index];
    }
    else if (cam->view_mode == PVM_IsoStraightView)
    {
        struct SlabMap *slb = get_slabmap_for_subtile(stl_slab_center_subtile(stl_x), stl_slab_center_subtile(stl_y));
         // additional checks needed to keep straight edges around liquid with liquid wibble mode
        struct SlabMap *slb2 = get_slabmap_for_subtile(stl_slab_center_subtile(stl_x), stl_slab_center_subtile(stl_y+1));
        struct SlabMap *slb3 = get_slabmap_for_subtile(stl_slab_center_subtile(stl_x-1), stl_slab_center_subtile(stl_y));
        if (slab_kind_is_liquid(slb3->kind) && slab_kind_is_liquid(slb2->kind) && slab_kind_is_liquid(slb->kind))
        {
            return &wibble_table[table_index];
        }
    }
    return &blank_wibble_table[table_index];
}

static struct BasicQ *get_bucket_item(int min_cor_z, enum QKinds kind, size_t size, int *out_bckt_idx)
{
    if (getpoly >= poly_pool_end)
    {
        return NULL;
    }

    int bckt_idx = min_cor_z / BUCKETS_STEP;
    if (bckt_idx < 0)
    {
        bckt_idx = 0;
    }
    else if (bckt_idx > BUCKETS_COUNT-2)
    {
        bckt_idx = BUCKETS_COUNT-2;
    }
    if (out_bckt_idx != NULL)
        *out_bckt_idx = bckt_idx;
    struct BasicQ * kspr;
    kspr = (struct BasicQ *)getpoly;
    getpoly += size;
    kspr->next = buckets[bckt_idx];
    kspr->kind = kind;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)kspr);
    return kspr;
}

static int32_t ABYSS_SHADE(int32_t lightness, int32_t depth)
{
    if (depth > ABYSS_WALL_RENDER_HEIGHT) {
        return 0;
    }
    return lightness * (ABYSS_WALL_TOP_BRIGHTNESS + (ABYSS_WALL_BOTTOM_BRIGHTNESS - ABYSS_WALL_TOP_BRIGHTNESS) * depth / ABYSS_WALL_RENDER_HEIGHT) / 100;
}

static const struct Column *get_abyss_wall_column(const struct Column *colmn, const struct Map *mapblk, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if ((mapblk->flags & SlbAtFlg_IsRoom) == 0) {
        return colmn;
    }
    struct SlabMap *slb = get_slabmap_for_subtile(stl_x, stl_y);
    if (get_slab_stats(slb)->wlb_type != WlbT_Bridge) {
        return colmn;
    }
    int32_t slbkind = slab_kind_from_wlb_type(slabmap_wlb(slb));
    if (slbkind < 0) {
        return colmn;
    }
    return get_column(-game.slabset[SLABSETS_PER_SLAB * slbkind].col_idx[(stl_y % STL_PER_SLB) * STL_PER_SLB + stl_x % STL_PER_SLB]);
}

static int32_t get_column_top_cube(const struct Column *colmn)
{
    if (colmn->cubes[0] != 0) {
        return colmn->cubes[0];
    }
    return game.top_cube[colmn->floor_texture];
}

static TbBool map_block_has_rendered_abyss(const struct Map *mapblk, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    return cube_is_abyss(game.top_cube[get_abyss_wall_column(get_map_column(mapblk), mapblk, stl_x, stl_y)->floor_texture]);
}

/* Endless Keeper (2026-12-11, the far zoom's speed): the map's subtiles as one frame of the view reads them. Each
 * subtile's block, whether this machine's keeper sees it, its column and whether it is a rendered abyss are looked up
 * once a frame instead of a dozen times (its corners, its ambient occlusion's 4x4, its neighbours' faces and abyss
 * walls each read it again). Four rows are kept (the rows a row of the view reads: the one before it to two after);
 * a row fills as it is read. Same answers as the lookups it replaces: the map does not change while a frame is drawn. */
struct EngineCell {
    struct Map *blk;            /* (INVALID_MAP_BLOCK where nothing is loaded) */
    const struct Column *col;   /* the block's column; NULL when this keeper does not see it */
    unsigned char revealed;     /* map_block_revealed(blk, my_player_number) */
    unsigned char abyss;        /* revealed and map_block_has_rendered_abyss */
    unsigned char tex_set;      /* its slab's texture set (engine_remap_texture_blocks) */
    unsigned char is_door;      /* its slab is a door (only a door can have a door plan, world_workshop.c) */
    uint32_t ao_bits;           /* its cube levels filled, a nibble a level (unseen: all filled), for ambient occlusion */
};
static uint32_t erc_ao_expand[256]; /* a solid mask's low 8 levels, one bit to a nibble */
static TbBool erc_active;           /* a frame's ground is being built: the cache answers */
/* the frame's ambient occlusion: keeperfx.cfg's AMBIENT_OCCLUSION */
static int engine_ao_level;
static long erc_ao_row = LONG_MIN, erc_ao_col; /* the corner whose columns erc_ao_all/out hold */
static uint32_t erc_ao_all[4], erc_ao_out[4];
#define ERC_ROWS 4
#define ERC_WIDTH (MINMAX_LENGTH + 64)
static struct EngineCell erc_cells[ERC_ROWS][ERC_WIDTH];
static long erc_row_y[ERC_ROWS] = {LONG_MIN, LONG_MIN, LONG_MIN, LONG_MIN};
static long erc_lo[ERC_ROWS], erc_hi[ERC_ROWS];
static long erc_base_x;
static struct EngineCell erc_spare[8]; /* a subtile outside the kept rows' width */
static int erc_spare_next;
static PlayerBitFlags erc_vision;
static TbBool erc_use_vision;
static int erc_check = -1;
static int skip_forest = -1;
static int iso_defaults = -1, tile_mode;
static int iso_rows, iso_models, iso_lights, iso_fog;
static unsigned fog_spans, fog_caps, fog_seen, fog_hits, fog_fills;
static int iso_retain, span_mode, iso_span;
static unsigned span_corners, span_pairs, span_errors;
static int water_shadow, water_bubble;
static unsigned row_cells, water_tests, shot_tests, light_tests, light_builds, light_fallbacks;
struct ShadowRegion {
    int x, y, count;
    unsigned short ids[128];
};
static struct ShadowRegion shadow_regions[64];
static int shot_blast, shot_ray;
static unsigned view_cells, view_skipped, view_lists;
static int64_t view_list_ns;

static inline void erc_block(struct EngineCell *c, MapSubtlCoord stl_x, MapSubtlCoord stl_y, struct Map *blk)
{
    c->blk = blk;
    if ((game.lion_scene && !map_block_invalid(blk) &&
         abs(stl_x-game.lion_x/COORD_PER_STL)<24 && abs(stl_y-game.lion_y/COORD_PER_STL)<24) ||
        (erc_use_vision ? map_block_revealed_to_players(blk, erc_vision) : map_block_revealed(blk, my_player_number)))
    {
        c->revealed = 1;
        c->col = get_map_column(blk);
        c->abyss = map_block_has_rendered_abyss(blk, stl_x, stl_y) ? 1 : 0;
        c->ao_bits = erc_ao_expand[c->col->solidmask & 0xff];
    } else
    {
        c->revealed = 0;
        c->col = NULL;
        c->abyss = 0;
        c->ao_bits = erc_ao_expand[0xff];
    }
}

static void erc_fill(struct EngineCell *c, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    const TbBool paged = world_paged && stl_x >= 0 && stl_y >= 0 &&
        stl_x < WP_PAGED_TILES * STL_PER_SLB && stl_y < WP_PAGED_TILES * STL_PER_SLB;
    struct WorldPage *pg = paged ? wp_page_of_subtile(stl_x, stl_y) : NULL;
    struct Map *blk = paged ? (pg ? &pg->map[wp_stl_index(stl_x, stl_y)] : INVALID_MAP_BLOCK)
                            : get_map_block_at(stl_x, stl_y);
    erc_block(c, stl_x, stl_y, blk);
    const MapSlabCoord sx = subtile_slab(stl_x), sy = subtile_slab(stl_y);
    if (paged)
    {
        const int i = wp_slb_index(sx, sy);
        c->tex_set = pg ? pg->ext[i] & 0x1F : 0;
        c->is_door = pg && slab_kind_is_door(pg->slab[i].kind);
    }
    if (!paged || erc_check)
    {
        const struct SlabMap *slb = get_slabmap_for_subtile(stl_x, stl_y);
        const int tex = *slab_ext_ptr(get_slab_number(sx, sy)) & 0x1F;
        const int door = !slabmap_block_invalid(slb) && slab_kind_is_door(slb->kind);
        if (paged && (c->tex_set != tex || c->is_door != door || blk != get_map_block_at(stl_x, stl_y) ||
                      c->revealed != !!map_block_revealed(blk, my_player_number)))
            ERRORLOG("Render cell mismatch at %ld,%ld", (long)stl_x, (long)stl_y);
        c->tex_set = tex;
        c->is_door = door;
    }
}

/** A new frame: nothing kept (xcell: the view's middle column) */
static void erc_frame_begin(long xcell)
{
    if (erc_ao_expand[1] == 0)
        for (int m = 0; m < 256; m++)
        {
            uint32_t e = 0;
            for (int k = 0; k < 8; k++)
                if (m & (1 << k))
                    e |= 1u << (4 * k);
            erc_ao_expand[m] = e;
        }
    erc_active = true;
    static int enabled = -1;
    if (enabled < 0) enabled = kfx_local_performance();
    const int defaults = enabled && world_mode_active() && !network_is_active();
    if (iso_defaults != defaults)
    {
        iso_defaults = defaults;
        const char *mode = kfx_perf_option("KFX_TILE_TEMPLATE", "1", defaults);
        tile_mode = mode ? atoi(mode) : 0;
        const char *r = kfx_perf_option("KFX_ISO_ROWS", "1", defaults);
        const char *m = kfx_perf_option("KFX_ISO_MODELS", "1", defaults);
        const char *l = kfx_perf_option("KFX_ISO_LIGHTS", "1", defaults);
        const char *f = kfx_perf_option("KFX_ISO_FOG", "1", defaults);
        const char *retain = getenv("KFX_ISO_RETAIN");
        const char *span = defaults ? getenv("KFX_ISO_SPAN") : NULL;
        span_mode = span && !strcmp(span,"1") ? 1 : span && !strcmp(span,"2") ? 2 : 0;
        iso_retain = retain && !strcmp(retain,"1") ? 1 : retain && !strcmp(retain,"2") ? 2 : 0;
        iso_fog = f && !strcmp(f,"1") ? 1 : f && !strcmp(f,"2") ? 2 : 0;
        iso_rows = r ? atoi(r) : 0;
        iso_models = m ? atoi(m) : 0;
        iso_lights = l ? atoi(l) : 0;
    }
    if (iso_lights)
        for (int k = 0; k < 64; ++k) shadow_regions[k].x = -1;
    water_shadow = water_bubble = -1;
    row_cells = water_tests = shot_tests = light_tests = light_builds = light_fallbacks = 0;
    if (skip_forest < 0)
    {
        const char *requested = getenv("KFX_VIEW_FAST");
        skip_forest = requested ? atoi(requested) : 0;
    }
    shot_blast = shot_ray = -1;
    view_cells = view_skipped = view_lists = 0;
    view_list_ns = 0;
    if (erc_check < 0)
        erc_check = getenv("KFX_PERF_CHECK") != NULL;
    erc_use_vision = world_paged && !local_observer_rendering && !world_debug_fog_off &&
        my_player_number < PLAYERS_COUNT;
    if (erc_use_vision)
        erc_vision = get_player_vision_mask(my_player_number);
    erc_base_x = xcell - ERC_WIDTH / 2;
    engine_ao_level = ambient_occlusion_level;
    erc_ao_row = LONG_MIN;
    for (int r = 0; r < ERC_ROWS; r++)
        erc_row_y[r] = LONG_MIN;
}

static const struct EngineCell *erc_get_miss(int r, long i, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if ((i < 0) || (i >= ERC_WIDTH))
    {
        struct EngineCell *c = &erc_spare[erc_spare_next];
        erc_spare_next = (erc_spare_next + 1) & 7;
        erc_fill(c, stl_x, stl_y);
        return c;
    }
    if (erc_row_y[r] != stl_y)
    {
        erc_row_y[r] = stl_y;
        erc_lo[r] = i;
        erc_hi[r] = i - 1;
    }
    /* A forward span has contiguous blocks up to the next page boundary.
     * A slab can supply texture and door state for up to three of them. */
    if (iso_rows && world_paged && i > erc_hi[r] + 1 && erc_base_x + erc_hi[r] + 1 >= 0 &&
        stl_x < WP_PAGED_TILES * STL_PER_SLB && stl_y >= 0 && stl_y < WP_PAGED_TILES * STL_PER_SLB)
    {
        long x = erc_base_x + erc_hi[r] + 1;
        struct EngineCell *dst = &erc_cells[r][erc_hi[r] + 1];
        while (x <= stl_x)
        {
            struct WorldPage *pg = wp_page_of_subtile(x, stl_y);
            int block = wp_stl_index(x, stl_y);
            int slab = wp_slb_index(subtile_slab(x), subtile_slab(stl_y));
            const long end = min(stl_x + 1L, x + WP_CHUNK_STL - x % WP_CHUNK_STL);
            if (iso_fog && erc_use_vision && !pg)
            {
                // All missing cells on this page have the same invalid block.
                const struct EngineCell empty = { .blk = INVALID_MAP_BLOCK, .ao_bits = erc_ao_expand[0xff] };
                for (; x < end; ++x, ++dst)
                {
                    *dst = empty;
                    if (iso_fog == 2 || erc_check || iso_rows == 2)
                    {
                        struct EngineCell ref;
                        erc_fill(&ref, x, stl_y);
                        ++fog_spans;
                        if (ref.blk != dst->blk || ref.col || ref.revealed || ref.abyss ||
                            ref.is_door || ref.tex_set || ref.ao_bits != dst->ao_bits)
                            ERRORLOG("Fog span DIFFERENT");
                    }
                }
                continue;
            }
            while (x < end)
            {
                const int tex = pg ? pg->ext[slab] & 31 : 0;
                const TbBool door = pg && slab_kind_is_door(pg->slab[slab].kind);
                const long stop = min(end, x + STL_PER_SLB - x % STL_PER_SLB);
                for (; x < stop; ++x, ++dst, ++block)
                {
                    erc_block(dst, x, stl_y, pg ? &pg->map[block] : INVALID_MAP_BLOCK);
                    dst->tex_set = tex;
                    dst->is_door = door;
                    if (iso_rows == 2 || erc_check)
                    {
                        struct EngineCell ref;
                        erc_fill(&ref, x, stl_y);
                        ++row_cells;
                        if (dst->blk != ref.blk || dst->col != ref.col || dst->tex_set != ref.tex_set ||
                            dst->ao_bits != ref.ao_bits || dst->revealed != ref.revealed ||
                            dst->is_door != ref.is_door || dst->abyss != ref.abyss)
                            ERRORLOG("Ground span DIFFERENT");
                    }
                }
                ++slab;
            }
        }
        erc_hi[r] = i;
    }
    while (erc_hi[r] < i)
    {
        erc_hi[r]++;
        erc_fill(&erc_cells[r][erc_hi[r]], erc_base_x + erc_hi[r], stl_y);
    }
    while (erc_lo[r] > i)
    {
        erc_lo[r]--;
        erc_fill(&erc_cells[r][erc_lo[r]], erc_base_x + erc_lo[r], stl_y);
    }
    return &erc_cells[r][i];
}

static inline const struct EngineCell *erc_get(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    const int r = (int)(stl_y & (ERC_ROWS - 1));
    const long i = (long)stl_x - erc_base_x;
    if ((erc_row_y[r] == stl_y) && (i >= erc_lo[r]) && (i <= erc_hi[r]))
        return &erc_cells[r][i];
    return erc_get_miss(r, i, stl_x, stl_y);
}

/* Endless Keeper: ambient occlusion (keeperfx.cfg AMBIENT_OCCLUSION, 2026-12-02). A corner of the map's subtile grid at
   cube level lev is surrounded by a 4x4 block of columns (the four touching it count 20, the twelve round them 7); the
   cubes filled at the level below and the level above it are added up. Any flat floor or flat wall fills the same
   amount (a plane halves the block); more than that means a hollow: the corner where a wall meets the floor, a nook, the
   floor a subtile away from a wall. Those corners darken by how much more, and the faces blend it across, so walls sit
   in a soft shadow where they meet the ground. Ground below level 0 and unrevealed columns count as filled.
   m0..m3 are the four touching columns' solid masks as the engine read them; (stl_x, stl_y) is the column right of and
   above the corner, as in the fill_in_points loops. */
/* a column's four rows round a corner (rows y-1..y+2): all four, and the outer two, as nibble counts */
struct CornerRows {
    const struct EngineCell *row[4];
    long first;
};

static void erc_ao_column(long cx, MapSubtlCoord stl_y, const struct CornerRows *span)
{
    if (span)
    {
        const long i = cx - span->first;
        const uint32_t outer = span->row[0][i].ao_bits + span->row[3][i].ao_bits;
        erc_ao_out[cx & 3] = outer;
        erc_ao_all[cx & 3] = outer + span->row[1][i].ao_bits + span->row[2][i].ao_bits;
        return;
    }
    const uint32_t a = erc_get(cx, stl_y - 1)->ao_bits, d = erc_get(cx, stl_y + 2)->ao_bits;
    erc_ao_out[cx & 3] = a + d;
    erc_ao_all[cx & 3] = a + d + erc_get(cx, stl_y)->ao_bits + erc_get(cx, stl_y + 1)->ao_bits;
}

static void engine_ao_corner(MapSubtlCoord stl_x, MapSubtlCoord stl_y, unsigned long m0, unsigned long m1,
    unsigned long m2, unsigned long m3, unsigned short *mul, const struct CornerRows *span)
{
    static const short ao_step[4] = {0, 13, 20, 28}; /* darkening per 1/20 cube of hollow, in 1/(256*20) */
    /* the twelve round the four: each level's count, a nibble a level (at most 12), added in one go */
    if ((stl_y != erc_ao_row) || (stl_x != erc_ao_col + 1))
    {
        for (long cx = stl_x - 2; cx <= stl_x; cx++)
            erc_ao_column(cx, stl_y, span);
    }
    erc_ao_column(stl_x + 1, stl_y, span);
    erc_ao_row = stl_y;
    erc_ao_col = stl_x;
    const uint32_t ring = erc_ao_all[(stl_x - 2) & 3] + erc_ao_all[(stl_x + 1) & 3]
        + erc_ao_out[(stl_x - 1) & 3] + erc_ao_out[stl_x & 3];
    const uint32_t touch = erc_ao_expand[m0 & 0xff] + erc_ao_expand[m1 & 0xff] + erc_ao_expand[m2 & 0xff] + erc_ao_expand[m3 & 0xff];
    /* the counts decide it all: a corner like the one before it (open floor, solid rock: most of a far view) takes its
       multipliers as they are */
    static uint32_t memo_ring = 0xFFFFFFFFu, memo_touch = 0xFFFFFFFFu;
    static int memo_level = -1;
    static unsigned short memo_mul[COLUMN_STACK_HEIGHT + 1];
    if ((ring == memo_ring) && (touch == memo_touch) && (memo_level == engine_ao_level))
    {
        memcpy(mul, memo_mul, sizeof(memo_mul));
        return;
    }
    enum { AO_FLAT = 4 * 20 + 12 * 7, AO_MAX_FILL = 2 * AO_FLAT };
    static unsigned short ao_dark[4][AO_MAX_FILL + 1]; /* the multiplier for a corner's filled count, by AO level */
    static TbBool ao_dark_ready = false;
    if (!ao_dark_ready)
    {
        for (int lv = 0; lv < 4; lv++)
            for (int f = 0; f <= AO_MAX_FILL; f++)
            {
                long m = 256;
                if (f > AO_FLAT)
                    m = 256 - (long)ao_step[lv] * (f - AO_FLAT) / 20;
                ao_dark[lv][f] = (unsigned short)((m < 77) ? 77 : m);
            }
        ao_dark_ready = true;
    }
    int level_fill[COLUMN_STACK_HEIGHT + 1];
    for (int k = 0; k < COLUMN_STACK_HEIGHT; k++)
        level_fill[k] = 20 * (int)((touch >> (4 * k)) & 15) + 7 * (int)((ring >> (4 * k)) & 15);
    level_fill[COLUMN_STACK_HEIGHT] = 0;
    const unsigned short *dark = ao_dark[engine_ao_level & 3];
    mul[0] = dark[AO_FLAT + level_fill[0]];
    for (int lev = 1; lev <= COLUMN_STACK_HEIGHT; lev++)
        mul[lev] = dark[level_fill[lev - 1] + level_fill[lev]];
    memcpy(memo_mul, mul, sizeof(memo_mul));
    memo_ring = ring;
    memo_touch = touch;
    memo_level = engine_ao_level;
}

/* Endless Keeper (2026-12-05): lava lights what is round it. The engine's lights leave lava dark to its walls, and the
 * dynamic lights only tint the picture (a multiply cannot brighten a wall that is already black; user: "Its almost like
 * the lava does not give off light?"). With DYNAMIC_LIGHTING on, every corner near lava is made brighter in the
 * engine's own shading (all views; the dynamic light's orange tint comes on top): each slab's glow sums the lava slabs
 * within 3 slabs (closer counts more), a corner's is the four slab centres' round it blended, and it fades with height
 * (walls' tops and ceilings get less). Cached per slab, worked out again each game turn. */
#define LAVA_GLOW_CACHE 128
static float lava_glow_val[LAVA_GLOW_CACHE][LAVA_GLOW_CACHE];
static long lava_glow_sx[LAVA_GLOW_CACHE][LAVA_GLOW_CACHE], lava_glow_sy[LAVA_GLOW_CACHE][LAVA_GLOW_CACHE];
static unsigned long lava_glow_stamp[LAVA_GLOW_CACHE][LAVA_GLOW_CACHE];

static float lava_glow_slab(long sx, long sy)
{
    if ((sx < 0) || (sy < 0))
        return 0.0f;
    const int ix = (int)(sx & (LAVA_GLOW_CACHE - 1)), iy = (int)(sy & (LAVA_GLOW_CACHE - 1));
    const unsigned long stamp = (unsigned long)game.play_gameturn + 1;
    if ((lava_glow_stamp[iy][ix] == stamp) && (lava_glow_sx[iy][ix] == sx) && (lava_glow_sy[iy][ix] == sy))
        return lava_glow_val[iy][ix];
    float sum = 0.0f;
    for (long dy = -3; dy <= 3; dy++)
        for (long dx = -3; dx <= 3; dx++)
        {
            const long x = sx + dx, y = sy + dy;
            if ((x < 0) || (y < 0))
                continue;
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb) || (slb->kind != SlbT_LAVA))
                continue;
            const float d = sqrtf((float)(dx * dx + dy * dy));
            const float w = 1.0f - d / 3.6f;
            if (w > 0.0f)
                sum += w * w;
        }
    const float g = (sum >= 1.6f) ? 1.0f : sum / 1.6f;
    lava_glow_val[iy][ix] = g;
    lava_glow_sx[iy][ix] = sx;
    lava_glow_sy[iy][ix] = sy;
    lava_glow_stamp[iy][ix] = stamp;
    return g;
}

/* the glow at a corner of subtiles (0 with DYNAMIC_LIGHTING off) */
static float engine_lava_glow_at(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if ((dynamic_light_level <= 0) || (dynamic_light_level > 3))
        return 0.0f;
    const float u = (float)stl_x / (float)STL_PER_SLB - 0.5f, v = (float)stl_y / (float)STL_PER_SLB - 0.5f;
    const long x0 = (long)floorf(u), y0 = (long)floorf(v);
    const float fx = u - (float)x0, fy = v - (float)y0;
    static long last_x0 = LONG_MIN, last_y0 = LONG_MIN;
    static unsigned long last_turn = 0;
    static float a, b, c, d;
    if ((x0 != last_x0) || (y0 != last_y0) || (last_turn != (unsigned long)game.play_gameturn + 1))
    {
        a = lava_glow_slab(x0, y0);
        b = lava_glow_slab(x0 + 1, y0);
        c = lava_glow_slab(x0, y0 + 1);
        d = lava_glow_slab(x0 + 1, y0 + 1);
        last_x0 = x0;
        last_y0 = y0;
        last_turn = (unsigned long)game.play_gameturn + 1;
    }
    if ((a <= 0.0f) && (b <= 0.0f) && (c <= 0.0f) && (d <= 0.0f))
        return 0.0f;
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}

/* a corner's shade with the lava's light added: lev = its height in cubes */
static inline long engine_lava_lit(long shade, float glow, long lev)
{
    if (glow <= 0.0f)
        return shade;
    static const float k[4] = { 0.0f, 3200.0f, 4800.0f, 6400.0f };
    const int lv = (dynamic_light_level <= 3) ? dynamic_light_level : 0;
    shade += (long)(glow * k[lv] * expf(-(float)lev / 4.5f));
    return (shade > 16128) ? 16128 : shade;
}

static inline long engine_ao_shade(long lightness, const unsigned short *mul, long lev)
{
    if ((engine_ao_level <= 0) || (engine_ao_level > 3) || (lev < 0) || (lev > COLUMN_STACK_HEIGHT))
        return lightness;
    return (lightness * mul[lev]) >> 8;
}

static void fill_in_abyss_points_parallel(struct WibbleTable *wibl, struct EngineCol *ecol, int32_t eview_w, int32_t hview_y, int32_t hview_z, int32_t dview_h, int32_t dview_z, int32_t lightness)
{
    ecol->cors[COLUMN_STACK_HEIGHT + 1] = ecol->cors[0];
    ecol->cors[COLUMN_STACK_HEIGHT + 1].shade_intensity = ABYSS_SHADE(ecol->cors[0].shade_intensity, 0);
    int32_t idxh;
    for (idxh = 1; idxh <= ABYSS_WALL_RENDER_HEIGHT + 1; idxh++) {
        int32_t depth = idxh;
        if (depth > ABYSS_WALL_RENDER_HEIGHT) {
            depth = ABYSS_DEPTH;
        }
        struct EngineCoord *ecord = &ecol->cors[COLUMN_STACK_HEIGHT + idxh + 1];
        struct WibbleTable *abyss_wibl = &wibl[2 * ((depth - 1) % COLUMN_STACK_HEIGHT)];
        ecord->view_width = (eview_w + abyss_wibl->view_width_offset) >> 8;
        ecord->view_height = (hview_y - dview_h * depth + abyss_wibl->view_height_offset) >> 8;
        ecord->z = clamp(hview_z - dview_z * depth, 0, Z_DRAW_DISTANCE_MAX);
        ecord->clip_flags = 0;
        ecord->shade_intensity = ABYSS_SHADE(lightness, depth);
        ecord->x = ecol->cors[0].x;   /* (depth effects) */
        ecord->y = ecol->cors[0].y;
        ecord->render_distance = -depth * COORD_PER_STL;
    }
}

static void fill_in_points_perspective(struct Camera *cam, long bstl_x, long bstl_y, struct MinMax *mm)
{
    if ((bstl_y < 0) || (bstl_y > game.map_subtiles_y-1)) {
        return;
    }
    long mmin;
    long mmax;
    mmin = min(mm[0].min,mm[1].min);
    mmax = max(mm[0].max,mm[1].max);
    if (mmin + bstl_x < 1)
      mmin = 1 - bstl_x;
    if (mmax + bstl_x > game.map_subtiles_x)
      mmax = game.map_subtiles_x - bstl_x;
    if (mmin > mmax)
        return;
    MapSubtlCoord stl_x;
    MapSubtlCoord stl_y;
    stl_y = bstl_y;
    stl_x = mmin + bstl_x;
    apos += subtile_coord(mmin,0);
    struct EngineCol *ecol;
    ecol = &front_ec[mmin + MINMAX_ALMOST_HALF];
    unsigned long mask_unrev;
    {
        struct Column *col;
        col = get_column(game.unrevealed_column_idx);
        mask_unrev = col->solidmask + 65536;
    }
    /* The perspective view can span 254 subtiles. Share the frame's
     * visibility mask, columns and abyss bits with the face pass. */
    if (iso_rows && world_paged)
    {
        for (int dy=0; dy<=1; ++dy)
        {
            erc_get(stl_x-1, stl_y+dy);
            erc_get(bstl_x+mmax, stl_y+dy);
        }
    }
    const struct EngineCell *south = erc_get(stl_x-1, stl_y+1);
    const struct EngineCell *north = erc_get(stl_x-1, stl_y);
    unsigned long ao_prev0 = south->revealed ? south->col->solidmask : mask_unrev;
    unsigned long ao_prev1 = north->revealed ? north->col->solidmask : mask_unrev;
    unsigned long pfulmask_or = ao_prev0 | ao_prev1;
    unsigned long pfulmask_and = ao_prev0 & ao_prev1;
    int32_t abyss_mask = (south->abyss << 1) | north->abyss;

    int wib_x;
    int wib_y;
    int wib_v;
    wib_y = (stl_y + 1) & 3;
    int idxx;
    for (idxx=mmax-mmin+1; idxx > 0; idxx--)
    {
        south = erc_get(stl_x, stl_y+1);
        north = erc_get(stl_x, stl_y);
        struct Map *mapblk = south->blk;
        wib_v = get_mapblk_wibble_value(mapblk);
        const unsigned long mask_cur = south->revealed ? south->col->solidmask : mask_unrev;
        const unsigned long mask_yp = north->revealed ? north->col->solidmask : mask_unrev;
        abyss_mask |= (south->abyss << 3) | (north->abyss << 2);
        unsigned long nfulmask_or;
        unsigned long nfulmask_and;
        nfulmask_or = mask_cur | mask_yp;
        nfulmask_and = mask_cur & mask_yp;
        unsigned long fulmask_or;
        unsigned long fulmask_and;
        fulmask_or = nfulmask_or | pfulmask_or;
        fulmask_and = nfulmask_and & pfulmask_and;
        pfulmask_or = nfulmask_or;
        pfulmask_and = nfulmask_and;
        const unsigned long ao_m0 = ao_prev0, ao_m1 = ao_prev1;
        ao_prev0 = mask_cur;
        ao_prev1 = mask_yp;
        unsigned short ao_mul[COLUMN_STACK_HEIGHT + 1];
        if ((engine_ao_level > 0) && (engine_ao_level <= 3))
            engine_ao_corner(stl_x, stl_y, ao_m0, ao_m1, mask_cur, mask_yp, ao_mul, NULL);
        int lightness;
        lightness = 0;
        if ((fulmask_or & 0x10000) == 0)
            lightness = get_subtile_lightness(&game.lish,stl_x,stl_y+1);
        const float lava_g = ((fulmask_or & 0x10000) == 0) ? engine_lava_glow_at(stl_x, stl_y + 1) : 0.0f;
        long hmin;
        long hmax;
        hmax = height_masks[fulmask_or & 0xff];
        hmin = floor_height_table[fulmask_and & 0xff];
        if ((hmin > 0) && (abyss_mask != 0)) {
            hmin = 0;
        }
        struct EngineCoord *ecord;
        ecord = &ecol->cors[hmin];
        long hpos;
        hpos = subtile_coord(hmin,0) - view_alt;
        /* Endless Keeper (2026-12-04): the ceiling's lightness, without the liquid's ripple (wibble 64..79, rewritten
           every frame): over lava and water the ceiling stays lit as round them (user: "the shadow is moving, much
           like the ceiling above Water") */
        int steady_light = lightness;
        wib_x = stl_x & 3;
        struct WibbleTable *wibl;
        wibl = get_wibble_from_table(cam, 32 * wib_v + wib_x + (wib_y << 2), stl_x, stl_y);
        int idxh;
        for (idxh = hmax-hmin+1; idxh > 0; idxh--)
        {
            ecord->x = apos + wibl->offset_x;
            ecord->y = hpos + wibl->offset_y;
            ecord->z = bpos + wibl->offset_z;
            ecord->clip_flags = 0;
            lightness += wibl->lightness_offset;
            if (lightness < 0)
                lightness = 0;
            if (lightness > 16128)
                lightness = 16128;
            if ((wibl < &wibble_table[64]) || (wibl >= &wibble_table[80]))
                steady_light += wibl->lightness_offset;
            if (steady_light < 0)
                steady_light = 0;
            if (steady_light > 16128)
                steady_light = 16128;
            ecord->shade_intensity = engine_lava_lit(engine_ao_shade(lightness, ao_mul, (long)(ecord - ecol->cors)),
                                                     lava_g, (long)(ecord - ecol->cors));
            wibl += 2;
            hpos += COORD_PER_STL;
            rotpers(ecord, &camera_matrix);
            ecord++;
        }
        wibl -= 2;
        // The ceiling reads the same southern block and wibble.
        hpos = subtile_coord(get_mapblk_filled_subtiles(mapblk),0) - view_alt;
        if (wib_v == 2)
        {
            wibl = get_wibble_from_table(cam, wib_x + 2 * (hmax + 2 * wib_y - hmin) + 32, stl_x, stl_y);
        }
        ecord = &ecol->cors[ENGINE_COL_CEILING_CORNER];
        {
            ecord->x = apos + wibl->offset_x;
            ecord->y = hpos + wibl->offset_y;
            ecord->z = bpos + wibl->offset_z;
            ecord->clip_flags = 0;
            // Use lightness from last cube (Endless Keeper: without the liquid's ripple; the lava's light too)
            ecord->shade_intensity = engine_lava_lit(steady_light, lava_g, 3);
            rotpers(ecord, &camera_matrix);
        }
        if (abyss_mask != 0) {
            wibl = get_wibble_from_table(cam, 32 * wib_v + wib_x + (wib_y << 2), stl_x, stl_y);
            ecol->cors[COLUMN_STACK_HEIGHT + 1] = ecol->cors[0];
            ecol->cors[COLUMN_STACK_HEIGHT + 1].shade_intensity = ABYSS_SHADE(ecol->cors[0].shade_intensity, 0);
            for (idxh = 1; idxh <= ABYSS_WALL_RENDER_HEIGHT + 1; idxh++) {
                int32_t depth = idxh;
                if (depth > ABYSS_WALL_RENDER_HEIGHT) {
                    depth = ABYSS_DEPTH;
                }
                ecord = &ecol->cors[COLUMN_STACK_HEIGHT + idxh + 1];
                struct WibbleTable *abyss_wibl = &wibl[2 * ((depth - 1) % COLUMN_STACK_HEIGHT)];
                ecord->x = apos + abyss_wibl->offset_x;
                ecord->y = -depth * COORD_PER_STL - view_alt + abyss_wibl->offset_y;
                ecord->z = bpos + abyss_wibl->offset_z;
                ecord->clip_flags = 0;
                ecord->shade_intensity = ABYSS_SHADE(lightness, depth);
                rotpers(ecord, &camera_matrix);
            }
        }
        abyss_mask >>= 2;
        stl_x++;
        ecol++;
        apos += COORD_PER_STL;
    }
}

static void fill_in_points_cluedo(struct Camera *cam, long bstl_x, long bstl_y, struct MinMax *mm)
{
    const struct EngineCell *ercc; /* (the frame's cache of the map, engine_cell) */
    if ((bstl_y < 0) || (bstl_y > game.map_subtiles_y-1)) {
        return;
    }
    long mmin;
    long mmax;
    mmin = min(mm[0].min,mm[1].min);
    mmax = max(mm[0].max,mm[1].max);
    if (mmin + bstl_x < 1) {
        mmin = 1 - bstl_x;
    }
    if (mmax + bstl_x > game.map_subtiles_x) {
        mmax = game.map_subtiles_x - bstl_x;
    }
    if (mmax < mmin) {
        return;
    }
    MapSubtlCoord stl_x;
    MapSubtlCoord stl_y;
    stl_y = bstl_y;
    stl_x = mmin + bstl_x;
    apos += (mmin << 8);
    struct EngineCol *ecol;
    ecol = &front_ec[mmin + MINMAX_ALMOST_HALF];
    unsigned long mask_unrev;
    {
        struct Column *col;
        col = get_column(game.unrevealed_column_idx);
        mask_unrev = (col->solidmask & 3) + 65536;
    }
    struct Map *mapblk;
    struct Column *col;
    unsigned long pfulmask_or;
    unsigned long ao_prev0 = 0, ao_prev1 = 0; /* the previous corner's two columns, for engine_ao_shade */
    unsigned long pfulmask_and;
    int32_t abyss_mask = 0;
    {
        unsigned long mask_cur;
        unsigned long mask_yp;
        mask_cur = mask_unrev;
        mask_yp = mask_unrev;
        ercc = erc_get(stl_x-1, stl_y+1); mapblk = ercc->blk;
        if (ercc->revealed) {
            col = (struct Column *)ercc->col;
            mask_cur = col->solidmask;
            abyss_mask |= ercc->abyss << 1;
            if ((mask_cur >= 8) && ((mapblk->flags & (SlbAtFlg_IsDoor|SlbAtFlg_IsRoom)) == 0) && ((col->bitfields & 0xE) == 0)) {
                mask_cur &= 3;
            }
        }
        ercc = erc_get(stl_x-1, stl_y); mapblk = ercc->blk;
        if (ercc->revealed) {
            col = (struct Column *)ercc->col;
            mask_yp = col->solidmask;
            abyss_mask |= ercc->abyss;
            if ((mask_yp >= 8) && ((mapblk->flags & (SlbAtFlg_IsDoor|SlbAtFlg_IsRoom)) == 0) && ((col->bitfields & 0xE) == 0)) {
                mask_yp &= 3;
            }
        }
        pfulmask_or = mask_cur | mask_yp;
        ao_prev0 = mask_cur;
        ao_prev1 = mask_yp;
        pfulmask_and = mask_cur & mask_yp;
    }
    long view_z;
    int zoom;
    long eview_w;
    long eview_h;
    long eview_z;
    int hview_y;
    int hview_z;
    zoom = camera_zoom / pixel_size;
    view_z = object_origin.z + (cells_away << 8)
        + ((bpos * camera_matrix.r[2].v[2]
         + (apos + camera_matrix.r[2].v[1]) * (camera_matrix.r[2].v[0] - view_alt)
          - camera_matrix.r[2].v[3]
          - apos * -view_alt) >> 14);
    eview_w = (view_width_over_2 + (zoom
          * (object_origin.x
           + ((bpos * camera_matrix.r[0].v[2]
            + (apos + camera_matrix.r[0].v[1]) * (camera_matrix.r[0].v[0] - view_alt)
             - camera_matrix.r[0].v[3]
             - apos * -view_alt) >> 14)) >> 16)) << 8;
    hview_y = (view_height_over_2 - (zoom
          * (object_origin.y
           + ((bpos * camera_matrix.r[1].v[2]
            + (apos + camera_matrix.r[1].v[1]) * (camera_matrix.r[1].v[0] - view_alt)
             - camera_matrix.r[1].v[3]
             - apos * -view_alt) >> 14)) >> 16)) << 8;
    hview_z = (abs(view_z) >> 1);
    if (hview_z < 32) {
        hview_z = 0;
    } else
    if (hview_z >= Z_DRAW_DISTANCE_MAX) {
        hview_z = Z_DRAW_DISTANCE_MAX;
    }
    int dview_w;
    int dview_h;
    int dview_z;
    int dhview_y;
    int dhview_z;

    dview_w = zoom * camera_matrix.r[0].v[0] >> 14;
    dhview_y = -(zoom * camera_matrix.r[1].v[0]) >> 14;
    dhview_z = camera_matrix.r[2].v[0] >> 7;
    dview_h = -(zoom * camera_matrix.r[1].v[1]) >> 14;
    dview_z = camera_matrix.r[2].v[1] >> 7;
    int wib_x;
    int wib_y;
    int wib_v;
    wib_y = (stl_y + 1) & 3;
    int idxx;
    for (idxx=mmax-mmin+1; idxx > 0; idxx--)
    {
        unsigned long mask_cur;
        unsigned long mask_yp;
        mask_cur = mask_unrev;
        mask_yp = mask_unrev;
        ercc = erc_get(stl_x, stl_y+1); mapblk = ercc->blk;
        wib_v = get_mapblk_wibble_value(mapblk);
        if (ercc->revealed) {
            col = (struct Column *)ercc->col;
            mask_cur = col->solidmask;
            abyss_mask |= ercc->abyss << 3;
            if ((mask_cur >= 8) && ((mapblk->flags & (SlbAtFlg_IsDoor|SlbAtFlg_IsRoom)) == 0) && ((col->bitfields & 0xE) == 0)) {
                mask_cur &= 3;
            }
        }
        ercc = erc_get(stl_x, stl_y); mapblk = ercc->blk;
        if (ercc->revealed) {
            col = (struct Column *)ercc->col;
            mask_yp = col->solidmask;
            abyss_mask |= ercc->abyss << 2;
            if ((mask_yp >= 8) && ((mapblk->flags & (SlbAtFlg_IsDoor|SlbAtFlg_IsRoom)) == 0) && ((col->bitfields & 0xE) == 0)) {
                mask_yp &= 3;
            }
        }
        unsigned long nfulmask_or;
        unsigned long nfulmask_and;
        nfulmask_or = mask_cur | mask_yp;
        nfulmask_and = mask_cur & mask_yp;
        unsigned long fulmask_or;
        unsigned long fulmask_and;
        fulmask_or = nfulmask_or | pfulmask_or;
        fulmask_and = nfulmask_and & pfulmask_and;
        pfulmask_or = nfulmask_or;
        pfulmask_and = nfulmask_and;
        const unsigned long ao_m0 = ao_prev0, ao_m1 = ao_prev1;
        ao_prev0 = mask_cur;
        ao_prev1 = mask_yp;
        unsigned short ao_mul[COLUMN_STACK_HEIGHT + 1];
        if ((engine_ao_level > 0) && (engine_ao_level <= 3))
            engine_ao_corner(stl_x, stl_y, ao_m0, ao_m1, mask_cur, mask_yp, ao_mul, NULL);
        int lightness;
        lightness = 0;
        if ((fulmask_or & 0x10000) == 0)
            lightness = get_subtile_lightness(&game.lish,stl_x,stl_y+1);
        const float lava_g = ((fulmask_or & 0x10000) == 0) ? engine_lava_glow_at(stl_x, stl_y + 1) : 0.0f;

        long hmin;
        long hmax;
        hmax = height_masks[fulmask_or & 0xff];
        hmin = floor_height_table[fulmask_and & 0xff];
        if ((hmin > 0) && (abyss_mask != 0)) {
            hmin = 0;
        }
        struct EngineCoord *ecord;
        ecord = &ecol->cors[hmin];
        wib_x = stl_x & 3;
        struct WibbleTable *wibl;
        wibl = get_wibble_from_table(cam, 32 * wib_v + wib_x + (wib_y << 2), stl_x, stl_y);
        int32_t *randmis;
        randmis = &randomisors[(stl_x + 17 * (stl_y + 1)) & 0xff];
        eview_h = dview_h * hmin + hview_y;
        eview_z = dview_z * hmin + hview_z;
        int idxh;
        for (idxh = hmax-hmin+1; idxh > 0; idxh--)
        {
            ecord->view_width = (eview_w + wibl->view_width_offset) >> 8;
            ecord->view_height = (eview_h + wibl->view_height_offset) >> 8;
            ecord->z = eview_z;
            ecord->x = (stl_x - engine_world_ox) * COORD_PER_STL;   /* (depth effects: the corner's place) */
            ecord->y = (stl_y + 1 - engine_world_oy) * COORD_PER_STL;
            ecord->render_distance = (long)(ecord - ecol->cors) * COORD_PER_STL;
            ecord->clip_flags = 0;
            lightness += *randmis;
            if (lightness < 0)
                lightness = 0;
            if (lightness > 16128)
                lightness = 16128;
            ecord->shade_intensity = engine_lava_lit(engine_ao_shade(lightness, ao_mul, (long)(ecord - ecol->cors)),
                                                     lava_g, (long)(ecord - ecol->cors));
            if (ecord->z < 32) {
                ecord->z = 0;
            } else
            if (ecord->z >= Z_DRAW_DISTANCE_MAX) {
                ecord->z = Z_DRAW_DISTANCE_MAX;
            }
            if (ecord->view_width < 0) {
                ecord->clip_flags |= 0x08;
            } else
            if (ecord->view_width >= vec_window_width) {
                ecord->clip_flags |= 0x10;
            }
            if (ecord->view_height < 0) {
                ecord->clip_flags |= 0x20;
            } else
            if (ecord->view_height >= vec_window_height) {
                ecord->clip_flags |= 0x40;
            }

            wibl += 2;
            ecord++;
            randmis++;
            eview_h += dview_h;
            eview_z += dview_z;
        }
        if (abyss_mask != 0) {
            fill_in_abyss_points_parallel(wibl - 2 * (hmax - hmin + 1), ecol, eview_w, hview_y, hview_z, dview_h, dview_z, lightness);
        }
        abyss_mask >>= 2;
        stl_x++;
        ecol++;
        apos += 256;
        eview_w += dview_w;
        hview_y += dhview_y;
        hview_z += dhview_z;
    }
}

static void fill_in_points_isometric(struct Camera *cam, long bstl_x, long bstl_y, struct MinMax *mm)
{
    const struct EngineCell *ercc; /* (the frame's cache of the map, engine_cell) */
    if ((bstl_y < 0) || (bstl_y > game.map_subtiles_y-1)) {
        return;
    }
    long mmin;
    long mmax;
    TbBool clip_min;
    TbBool clip_max;
    mmin = min(mm[0].min,mm[1].min);
    mmax = max(mm[0].max,mm[1].max);
    clip_min = false;
    clip_max = false;
    if (mmin + bstl_x <= 1) {
        clip_min = true;
        mmin = 1 - bstl_x;
    }
    if (mmax + bstl_x >= game.map_subtiles_x) {
        clip_max = true;
        mmax = game.map_subtiles_x - bstl_x;
    }
    if (mmax < mmin) {
        return;
    }
    MapSubtlCoord stl_x;
    MapSubtlCoord stl_y;
    stl_y = bstl_y;
    stl_x = mmin + bstl_x;
    TbBool lim_min;
    TbBool lim_max;
    lim_min = (stl_y <= 0);
    lim_max = (stl_y >= game.map_subtiles_y-1);
    TbBool clip;
    clip = clip_min | clip_max | lim_max | lim_min;
    apos += (mmin << 8);
    struct EngineCol *ecol;
    ecol = &front_ec[mmin + MINMAX_ALMOST_HALF];
    unsigned long mask_unrev;
    {
        struct Column *col;
        col = get_column(game.unrevealed_column_idx);
        mask_unrev = col->solidmask + 65536;
    }
    struct Map *mapblk;
    struct Column *col;
    unsigned long pfulmask_or;
    unsigned long ao_prev0 = 0, ao_prev1 = 0; /* the previous corner's two columns, for engine_ao_shade */
    unsigned long pfulmask_and;
    int32_t abyss_mask = 0;
    {
        unsigned long mask_cur;
        unsigned long mask_yp;
        mask_cur = mask_unrev;
        mask_yp = mask_unrev;
        ercc = erc_get(stl_x-1, stl_y+1); mapblk = ercc->blk;
        if (ercc->revealed) {
            col = (struct Column *)ercc->col;
            mask_cur = col->solidmask;
            abyss_mask |= ercc->abyss << 1;
        }
        ercc = erc_get(stl_x-1, stl_y); mapblk = ercc->blk;
        if (ercc->revealed) {
            col = (struct Column *)ercc->col;
            mask_yp = col->solidmask;
            abyss_mask |= ercc->abyss;
        }
        if (clip)
        {
            if (clip_min || lim_max)
                mask_cur = 0;
            if (clip_min || lim_min)
                mask_yp = 0;
        }
        pfulmask_or = mask_cur | mask_yp;
        ao_prev0 = mask_cur;
        ao_prev1 = mask_yp;
        pfulmask_and = mask_cur & mask_yp;
    }

    long hpos;
    long view_x;
    long view_y;
    long view_z;
    int zoom;
    int hview_z;

    zoom = camera_zoom / pixel_size;
    hpos = -view_alt * apos;
    view_x = view_width_over_2 + (zoom
         * (object_origin.x
          + ((bpos * camera_matrix.r[0].v[2]
           + (apos + camera_matrix.r[0].v[1]) * (camera_matrix.r[0].v[0] - view_alt)
            - hpos - camera_matrix.r[0].v[3]) >> 14)) >> 16);
    view_y = view_height_over_2 - (zoom
         * (object_origin.y
          + ((bpos * camera_matrix.r[1].v[2]
           + (apos + camera_matrix.r[1].v[1]) * (camera_matrix.r[1].v[0] - view_alt)
            - hpos - camera_matrix.r[1].v[3]) >> 14)) >> 16);
    view_z = object_origin.z + (cells_away << 8)
        + ((bpos * camera_matrix.r[2].v[2]
         + (apos + camera_matrix.r[2].v[1]) * (camera_matrix.r[2].v[0] - view_alt)
          - hpos - camera_matrix.r[2].v[3]) >> 14);
    hview_z = (abs(view_z) >> 1);
    if (hview_z < 32) {
        hview_z = 0;
    } else
    if (hview_z >= Z_DRAW_DISTANCE_MAX) {
        hview_z = Z_DRAW_DISTANCE_MAX;
    }
    long eview_w;
    long eview_h;
    long eview_z;
    long hview_y;
    int32_t *randmis;
    int dview_w;
    int dview_h;
    int dview_z;
    int dhview_y;
    int dhview_z;

    eview_w = view_x << 8;
    hview_y = view_y << 8;
    dview_w = zoom * camera_matrix.r[0].v[0] >> 14;
    dhview_y = -(zoom * camera_matrix.r[1].v[0]) >> 14;
    dhview_z = camera_matrix.r[2].v[0] >> 7;
    dview_h = -(zoom * camera_matrix.r[1].v[1]) >> 14;
    dview_z = camera_matrix.r[2].v[1] >> 7;
    int wib_x;
    int wib_y;
    int wib_v;
    wib_y = (stl_y + 1) & 3;
    /* The four AO rows occupy distinct cache slots. Fill the span once,
     * including the two left neighbours and one right neighbour. */
    struct CornerRows corners;
    const struct CornerRows *span = NULL;
    const long last = bstl_x + mmax + 1;
    if (world_paged && engine_ao_level > 0 && engine_ao_level <= 3 &&
        stl_x - 2 >= erc_base_x && last < erc_base_x + ERC_WIDTH)
    {
        corners.first = stl_x - 2;
        for (int r = 0; r < 4; r++)
        {
            corners.row[r] = erc_get(corners.first, stl_y + r - 1);
            erc_get(last, stl_y + r - 1);
        }
        span = &corners;
    }
    else if (iso_rows && world_paged && engine_ao_level == 0 && stl_x >= erc_base_x &&
        last > stl_x && last < erc_base_x + ERC_WIDTH)
    {
        /* Without AO the corner pass reads two rows, one cell at a time.
         * Populate the exact interval before the first of these reads. */
        corners.first = stl_x;
        for (int r = 1; r <= 2; ++r)
        {
            corners.row[r] = erc_get(stl_x, stl_y + r - 1);
            erc_get(last - 1, stl_y + r - 1);
        }
        span = &corners;
    }
    // Endless Keeper: only a single solid fog cap can use the row constants.
    // Keep AO, liquid-edge camera modes, map limits and multi-level columns on
    // the general path. No visibility or lighting result survives the frame.
    const int cap = floor_height_table[mask_unrev & 0xff];
    const TbBool fast_caps = iso_span && span && !clip && !engine_ao_level &&
        cam->view_mode != PVM_IsoStraightView && cam->view_mode != PVM_FrontView &&
        cap > 1 && cap == height_masks[mask_unrev & 0xff];
    const long cap_y = dview_h * cap, cap_z = dview_z * cap;
    const long world_y = (stl_y + 1 - engine_world_oy) * COORD_PER_STL;
    int idxx;
    for (idxx=mmax-mmin+1; idxx > 0; idxx--)
    {
        unsigned long mask_cur;
        unsigned long mask_yp;
        mask_cur = mask_unrev;
        mask_yp = mask_unrev;
        ercc = span ? span->row[2] + (stl_x - span->first) : erc_get(stl_x, stl_y+1); mapblk = ercc->blk;
        wib_v = get_mapblk_wibble_value(mapblk);
        if (ercc->revealed) {
            col = (struct Column *)ercc->col;
            mask_cur = col->solidmask;
            abyss_mask |= ercc->abyss << 3;
        }
        ercc = span ? span->row[1] + (stl_x - span->first) : erc_get(stl_x, stl_y); mapblk = ercc->blk;
        if (ercc->revealed) {
            col = (struct Column *)ercc->col;
            mask_yp = col->solidmask;
            abyss_mask |= ercc->abyss << 2;
        }
        if (clip)
        {
            if (clip_max && (idxx == 1)) {
                mask_cur = 0;
                mask_yp = 0;
            }
            if (lim_max)
                mask_cur = 0;
            if (lim_min)
                mask_yp = 0;
        }
        unsigned long nfulmask_or;
        unsigned long nfulmask_and;
        nfulmask_or = mask_cur | mask_yp;
        nfulmask_and = mask_cur & mask_yp;
        unsigned long fulmask_or;
        unsigned long fulmask_and;
        fulmask_or = nfulmask_or | pfulmask_or;
        fulmask_and = nfulmask_and & pfulmask_and;
        pfulmask_or = nfulmask_or;
        pfulmask_and = nfulmask_and;
        const unsigned long ao_m0 = ao_prev0, ao_m1 = ao_prev1;
        ao_prev0 = mask_cur;
        ao_prev1 = mask_yp;
        struct EngineCoord projected = {0};
        const TbBool flat = fast_caps && !abyss_mask && fulmask_and == mask_unrev &&
            fulmask_or == mask_unrev && (unsigned)wib_v < WIBBLE_TABLE_SIZE / 32;
        if (flat)
        {
            // All four incident columns still carry the unrevealed bit. The
            // corner starts dark, without lava glow, and receives one noise sample.
            const struct WibbleTable *w = &wibble_table[32 * wib_v + (stl_x & 3) + (wib_y << 2)];
            const long px = (eview_w + w->view_width_offset) >> 8;
            const long py = (hview_y + cap_y + w->view_height_offset) >> 8;
            const long z = hview_z + cap_z;
            const int noise = 4 * (randomisors[((stl_x + 17 * (stl_y + 1)) & 255) + cap] & 255) - 512;
            projected.view_width = px;
            projected.view_height = py;
            projected.z = z < 32 ? 0 : z >= Z_DRAW_DISTANCE_MAX ? Z_DRAW_DISTANCE_MAX : z;
            projected.x = (stl_x - engine_world_ox) * COORD_PER_STL;
            projected.y = world_y;
            projected.render_distance = cap * COORD_PER_STL;
            projected.shade_intensity = noise > 0 ? noise : 0;
            projected.clip_flags = (px < 0 ? 8 : px >= vec_window_width ? 16 : 0) |
                                   (py < 0 ? 32 : py >= vec_window_height ? 64 : 0);
            if (iso_span == 1)
            {
                ecol->cors[cap] = projected;
                goto next_corner;
            }
        }
        unsigned short ao_mul[COLUMN_STACK_HEIGHT + 1];
        if ((engine_ao_level > 0) && (engine_ao_level <= 3))
            engine_ao_corner(stl_x, stl_y, ao_m0, ao_m1, mask_cur, mask_yp, ao_mul, span);
        int lightness;
        lightness = 0;
        if ((fulmask_or & 0x10000) == 0)
            lightness = get_subtile_lightness(&game.lish,stl_x,stl_y+1);
        const float lava_g = ((fulmask_or & 0x10000) == 0) ? engine_lava_glow_at(stl_x, stl_y + 1) : 0.0f;
        long hmin;
        long hmax;
        hmax = height_masks[fulmask_or & 0xff];
        hmin = floor_height_table[fulmask_and & 0xff];
        if ((hmin > 0) && (abyss_mask != 0)) {
            hmin = 0;
        }
        struct EngineCoord *ecord;
        ecord = &ecol->cors[hmin];
        wib_x = stl_x & 3;
        struct WibbleTable *wibl;
        wibl = get_wibble_from_table(cam, 32 * wib_v + wib_x + (wib_y << 2), stl_x, stl_y);
        eview_h = dview_h * hmin + hview_y;
        eview_z = dview_z * hmin + hview_z;
        randmis = &randomisors[(stl_x + 17 * (stl_y+1)) & 0xff] + hmin;
        int idxh;
        for (idxh = hmax-hmin+1; idxh > 0; idxh--)
        {
            ecord->view_width = (eview_w + wibl->view_width_offset) >> 8;
            ecord->view_height = (eview_h + wibl->view_height_offset) >> 8;
            ecord->z = eview_z;
            ecord->x = (stl_x - engine_world_ox) * COORD_PER_STL;   /* (depth effects: the corner's place) */
            ecord->y = (stl_y + 1 - engine_world_oy) * COORD_PER_STL;
            ecord->render_distance = (long)(ecord - ecol->cors) * COORD_PER_STL;
            ecord->clip_flags = 0;
            lightness += 4 * (*randmis & 0xff) - 512;
            if (lightness < 0)
                lightness = 0;
            if (lightness > 15872)
                lightness = 15872;
            ecord->shade_intensity = engine_lava_lit(engine_ao_shade(lightness, ao_mul, (long)(ecord - ecol->cors)),
                                                     lava_g, (long)(ecord - ecol->cors));
            if (ecord->z < 32) {
                ecord->z = 0;
            } else
            if (ecord->z >= Z_DRAW_DISTANCE_MAX) {
                ecord->z = Z_DRAW_DISTANCE_MAX;
            }
            if (ecord->view_width < 0) {
                ecord->clip_flags |= 0x08;
            } else
            if (ecord->view_width >= vec_window_width) {
                ecord->clip_flags |= 0x10;
            }
            if (ecord->view_height < 0) {
                ecord->clip_flags |= 0x20;
            } else
            if (ecord->view_height >= vec_window_height) {
                ecord->clip_flags |= 0x40;
            }
            wibl += 2;
            ecord++;
            randmis++;
            eview_h += dview_h;
            eview_z += dview_z;
        }
        if (abyss_mask != 0) {
            fill_in_abyss_points_parallel(wibl - 2 * (hmax - hmin + 1), ecol, eview_w, hview_y, hview_z, dview_h, dview_z, lightness);
        }
        if (flat)
        {
            const struct EngineCoord *ref = &ecol->cors[cap];
            ++span_corners;
            if (ref->view_width != projected.view_width || ref->view_height != projected.view_height ||
                ref->clip_flags != projected.clip_flags || ref->shade_intensity != projected.shade_intensity ||
                ref->x != projected.x || ref->y != projected.y || ref->z != projected.z ||
                ref->render_distance != projected.render_distance)
                ++span_errors;
        }
next_corner:
        abyss_mask >>= 2;
        stl_x++;
        ecol++;
        apos += 256;
        hview_z += dhview_z;
        eview_w += dview_w;
        hview_y += dhview_y;
    }
}

void frame_wibble_generate(void)
{
    int i;
    struct WibbleTable *wibl;
    wibl = &wibble_table[64];
    for (i = 0; i < 16; i++)
    {
        unsigned short angle;
        int osc;
        angle = water_wibble_angle + ((i & 0xFFFC) * ((i & 3) + 1) << 7);
        osc = LbSinL(angle);
        wibl->offset_y = osc >> 11;
        wibl->lightness_offset = osc >> 6;
        wibl++;
    }
    render_water_wibble += DEGREES_8_18 * local_state.delta_time;
    water_wibble_angle = (int)render_water_wibble & ANGLE_MASK;
    render_abyss_lava_scroll += ABYSS_LAVA_SCROLL_SPEED * local_state.delta_time;
    if (render_abyss_lava_scroll >= ABYSS_LIQUID_SCROLL_CYCLE) {
        render_abyss_lava_scroll -= ABYSS_LIQUID_SCROLL_CYCLE;
    }
    render_abyss_water_scroll += ABYSS_WATER_SCROLL_SPEED * local_state.delta_time;
    if (render_abyss_water_scroll >= ABYSS_LIQUID_SCROLL_CYCLE) {
        render_abyss_water_scroll -= ABYSS_LIQUID_SCROLL_CYCLE;
    }
    int zoom;
    {
        zoom = camera_zoom / pixel_size;
    }

    int zm00;
    int zm02;
    int zm10;
    int zm11;
    int zm12;
    zm00 = zoom * camera_matrix.r[0].v[0] >> 14;
    zm02 = zoom * camera_matrix.r[0].v[2] >> 14;
    zm10 = zoom * camera_matrix.r[1].v[0] >> 14;
    zm12 = zoom * camera_matrix.r[1].v[2] >> 14;
    zm11 = zoom * camera_matrix.r[1].v[1] >> 14;

    wibl = &wibble_table[32];
    for (i=64; i > 0; i--)
    {
        wibl->view_width_offset =   ((zm00 * wibl->offset_x) >> 8)
                         + ((zm02 * wibl->offset_z) >> 8);
        wibl->view_height_offset = -(((zm12 * wibl->offset_z) >> 8)
                         + ((zm10 * wibl->offset_x) >> 8)
                         + ((zm11 * wibl->offset_y) >> 8));
        wibl++;
    }
}

void setup_rotate_stuff(long x, long y, long z, long rotate_fade_max, long rotate_fade_min, long zoom, long map_angle, long rotate_map_roll)
{
    view_width_over_2 = vec_window_width / 2;
    view_height_over_2 = vec_window_height / 2;
    map_x_pos = x;
    map_y_pos = y;
    map_z_pos = z;
    thelens = zoom;
    spr_map_angle = map_angle;
    lfade_min = rotate_fade_min;
    lfade_max = rotate_fade_max;
    fade_mmm = rotate_fade_max - rotate_fade_min;
}

static void create_box_coords(struct EngineCoord *coord, long x, long z, long y)
{
    coord->x = x;
    coord->z = z;
    coord->clip_flags = 0;
    coord->y = y;
    rotpers(coord, &camera_matrix);
}

static void do_perspective_rotation(long x, long y, long z)
{
    struct EngineCoord epos;
    long zoom;
    long engine_w;
    long engine_h;
    zoom = camera_zoom / pixel_size;
    engine_w = local_state.engine_window_width/pixel_size;
    engine_h = local_state.engine_window_height/pixel_size;
    render_base_stl_x = world_paged ? (MapSubtlCoord)(x >> 8) : 0;
    render_base_stl_y = world_paged ? (MapSubtlCoord)(y >> 8) : 0;
    epos.x = -(x - (long)render_base_stl_x * COORD_PER_STL);
    epos.y = 0;
    epos.z = y - (long)render_base_stl_y * COORD_PER_STL;
    rotpers_parallel_3(&epos, &camera_matrix, zoom);
    x_init_off = epos.view_width;
    y_init_off = epos.view_height;
    depth_init_off = epos.z;
    epos.x = 65536;
    epos.y = 0;
    epos.z = 0;
    rotpers_parallel_3(&epos, &camera_matrix, zoom);
    hori_offset[0] = epos.view_width - (engine_w >> 1);
    hori_offset[1] = epos.view_height - (engine_h >> 1);
    hori_offset[2] = epos.z;
    epos.x = 0;
    epos.y = 0;
    epos.z = -65536;
    rotpers_parallel_3(&epos, &camera_matrix, zoom);
    vert_offset[0] = epos.view_width - (engine_w >> 1);
    vert_offset[1] = epos.view_height - (engine_h >> 1);
    vert_offset[2] = epos.z;
    epos.x = 0;
    epos.y = 65536;
    epos.z = 0;
    rotpers_parallel_3(&epos, &camera_matrix, zoom);
    high_offset[0] = epos.view_width - (engine_w >> 1);
    high_offset[1] = epos.view_height - (engine_h >> 1);
    high_offset[2] = epos.z;
}

/* The elevated carried view looks down into corridors. Use the circular
 * terrain bounds instead of clipping the view at the first wall. */
static TbBool hand_overhead;

static void find_gamut(void)
{
    SYNCDBG(19,"Starting");
    {
        long cell_cur;
        long cell_lim;
        struct MinMax *mml;
        struct MinMax *mmr;
        cell_lim = cells_away + 1;
        mml = &minmaxs[MINMAX_ALMOST_HALF];
        mmr = &minmaxs[MINMAX_ALMOST_HALF];
        for (cell_cur = 0; cell_cur < cell_lim; cell_cur++)
        {
            long dist;
            dist = LbSqrL(cell_lim * cell_lim - cell_cur * cell_cur);
            mmr->max = dist;
            mml->max = dist;
            dist = -mmr->max;
            mmr->min = dist;
            mml->min = dist;
            mmr++;
            mml--;
        }
    }
    if (lens_mode == 0 || hand_overhead) {
        return;
    }

    int angle_sin;
    int angle_cos;
    angle_sin = LbSinL(cam_map_angle);
    angle_cos = LbCosL(cam_map_angle);
    int cells_w;
    int cells_h;
    cells_h = 6 * angle_cos >> 16;
    cells_w = -6 * angle_sin >> 16;
    int scr_w1;
    int scr_h1;
    int scr_w2;
    int scr_h2;
    long screen_dist;
    screen_dist = (RendererPhysicalWidth() << 7) / lens;
    scr_w1 = cells_w + ((screen_dist * angle_cos - (angle_sin << 8)) >> 16);
    scr_h1 = cells_h + (((angle_cos << 8) + screen_dist * angle_sin) >> 16);
    scr_w2 = cells_w + ((-screen_dist * angle_cos - (angle_sin << 8)) >> 16);
    scr_h2 = cells_h + (((angle_cos << 8) - screen_dist * angle_sin) >> 16);
    int mbase;
    int delta;
    struct MinMax *mm;
    int cell_curr;
    if (scr_h1 < cells_h)
    {
        delta = ((scr_w1 - cells_w) << 8) / (scr_h1 - cells_h);
        mm = &minmaxs[-cells_away + MINMAX_ALMOST_HALF];
        mbase = delta * (-cells_away - cells_h);
        for (cell_curr = -cells_away; cell_curr <= cells_away; cell_curr++)
        {
            int nlimit;
            nlimit = cells_w + (mbase >> 8);
            if (mm->max > nlimit)
                mm->max = nlimit;
            mm++;
            mbase += delta;
        }
    } else
    if (scr_h1 > cells_h)
    {
        delta = ((scr_w1 - cells_w) << 8) / (scr_h1 - cells_h);
        mm = &minmaxs[-cells_away + MINMAX_ALMOST_HALF];
        mbase = delta * (-cells_away - cells_h);
        for (cell_curr = -cells_away; cell_curr <= cells_away; cell_curr++)
        {
            int nlimit;
            nlimit = cells_w + (mbase >> 8);
            if (mm->min < nlimit)
                mm->min = nlimit;
            mm++;
            mbase += delta;
        }
    } else
    {
        if (scr_w1 <= cells_w)
        {
            mm = &minmaxs[cells_h + MINMAX_ALMOST_HALF];
            for (cell_curr = cells_h; cell_curr >= -cells_away; cell_curr--)
            {
                mm->max = 0;
                mm->min = 0;
                mm--;
            }
        } else
        {
            mm = &minmaxs[cells_h + MINMAX_ALMOST_HALF];
            for (cell_curr = cells_h; cell_curr <= cells_away; cell_curr++)
            {
                mm->max = 0;
                mm->min = 0;
                mm++;
            }
        }
    }

    if (scr_h2 < cells_h)
    {
        delta = ((scr_w2 - cells_w) << 8) / (scr_h2 - cells_h);
        mm = &minmaxs[-cells_away + MINMAX_ALMOST_HALF];
        mbase = delta * (-cells_away - cells_h);
        for (cell_curr = -cells_away; cell_curr <= cells_away; cell_curr++)
        {
            int nlimit;
            nlimit = cells_w + (mbase >> 8);
            if ( mm->min < nlimit )
              mm->min = nlimit;
            mm++;
            mbase += delta;
        }
    } else
    if (scr_h2 > cells_h)
    {
        delta = ((scr_w2 - cells_w) << 8) / (scr_h2 - cells_h);
        mm = &minmaxs[-cells_away + MINMAX_ALMOST_HALF];
        mbase = delta * (-cells_away - cells_h);
        for (cell_curr = -cells_away; cell_curr <= cells_away; cell_curr++)
        {
            int nlimit;
            nlimit = cells_w + (mbase >> 8);
            if (mm->max > nlimit)
              mm->max = nlimit;
            mm++;
            mbase += delta;
        }
    } else
    {
        if (cells_w <= scr_w2)
        {
            mm = &minmaxs[cells_h + MINMAX_ALMOST_HALF];
            for ( ; cells_h >= -cells_away; cells_h--)
            {
                mm->max = 0;
                mm->min = 0;
                mm--;
            }
        } else
        {
            mm = &minmaxs[cells_h + MINMAX_ALMOST_HALF];
            for ( ; cells_away >= cells_h; cells_h++)
            {
                mm->max = 0;
                mm->min = 0;
                mm++;
            }
        }
    }
}

static void fiddle_half_gamut(long start_stl_x, long start_stl_y, long step, long a4)
{
    long end_stl_x;
    long stl_xc;
    long stl_xp;
    long stl_xn;

    end_stl_x = start_stl_x + minmaxs[(MINMAX_LENGTH/2)].min;
    for (stl_xc=start_stl_x; 1; stl_xc--)
    {
        if (stl_xc < end_stl_x) {
            stl_xc = -4000;
            break;
        }
        struct Map *mapblk;
        mapblk = get_map_block_at(stl_xc, start_stl_y);
        if  ((mapblk->flags & SlbAtFlg_Blocking) != 0) {
            break;
        }
    }
    for (stl_xp=start_stl_x; 1; stl_xp--)
    {
        if (stl_xp < end_stl_x) {
            stl_xp = -4000;
            break;
        }
        struct Map *mapblk;
        mapblk = get_map_block_at(stl_xp, start_stl_y-1);
        if  ((mapblk->flags & SlbAtFlg_Blocking) != 0) {
            break;
        }
    }
    for (stl_xn=start_stl_x; 1; stl_xn--)
    {
        if (stl_xn < end_stl_x) {
            stl_xn = -4000;
            break;
        }
        struct Map *mapblk;
        mapblk = get_map_block_at(stl_xn, start_stl_y-1);
        if  ((mapblk->flags & SlbAtFlg_Blocking) != 0) {
            break;
        }
    }
    long stl_x_min;
    stl_x_min = 0;
    TbBool set_x_min;
    set_x_min = false;
    if ((stl_xc != -4000) && (stl_xp != -4000) && (stl_xn != -4000))
    {
        stl_x_min = min(min(stl_xn, stl_xp), stl_xc);
        set_x_min = true;
        minmaxs[(MINMAX_LENGTH/2)].min = stl_x_min - start_stl_x;
    }

    end_stl_x = start_stl_x + minmaxs[(MINMAX_LENGTH/2)].max;
    for (stl_xc=start_stl_x; 1; stl_xc++)
    {
        if (stl_xc > end_stl_x) {
            stl_xc = -4000;
            break;
        }
        struct Map *mapblk;
        mapblk = get_map_block_at(stl_xc, start_stl_y);
        if  ((mapblk->flags & SlbAtFlg_Blocking) != 0) {
            break;
        }
    }
    for (stl_xp=start_stl_x; 1; stl_xp++)
    {
        if (stl_xp > end_stl_x) {
            stl_xp = -4000;
            break;
        }
        struct Map *mapblk;
        mapblk = get_map_block_at(stl_xp, start_stl_y-1);
        if  ((mapblk->flags & SlbAtFlg_Blocking) != 0) {
            break;
        }
    }
    for (stl_xn=start_stl_x; 1; stl_xn++)
    {
        if (stl_xn > end_stl_x) {
            stl_xn = -4000;
            break;
        }
        struct Map *mapblk;
        mapblk = get_map_block_at(stl_xn, start_stl_y-1);
        if  ((mapblk->flags & SlbAtFlg_Blocking) != 0) {
            break;
        }
    }
    long stl_x_max;
    stl_x_max = 0;
    TbBool set_x_max;
    set_x_max = false;
    if ((stl_xc != -4000) && (stl_xp != -4000) && (stl_xn != -4000))
    {
        stl_x_max = max(max(stl_xn, stl_xp), stl_xc);
        set_x_max = true;
        minmaxs[(MINMAX_LENGTH/2)].max = stl_x_max - start_stl_x + 1;
    }

    struct MinMax *mm;
    long stl_y;
    stl_y = start_stl_y + step;
    mm = &minmaxs[step + (MINMAX_LENGTH/2)];
    long n;
    for (n=1; n < a4; n++)
    {
        if (mm->max <= mm->min)
        {
            long i;
            for (i=a4-n; i > 0; i--)
            {
                mm->min = 0;
                mm->max = 0;
                mm += step;
            }
            break;
        }
        long stl_x_min_limit;
        stl_x_min_limit = start_stl_x + mm->min;
        if (!set_x_min || (stl_x_min < stl_x_min_limit)) {
            stl_x_min = stl_x_min_limit;
        }
        long stl_x_max_limit;
        stl_x_max_limit = start_stl_x + mm->max;
        if (!set_x_max || (stl_x_max > stl_x_max_limit)) {
            stl_x_max = stl_x_max_limit;
        }

        /* The variable needs to be volatile to disallow changing it to float during optimisations.
         * Changing it to float would lead to conditions like "if (delta_y != 1)" not working.
         */
        volatile long delta_y;
        delta_y = abs(stl_y - start_stl_y);
        long rect_factor;

        TbBool set_x_min_rect;
        if (delta_y != 1) {
            rect_factor = (stl_x_min - start_stl_x) / (delta_y - 1);
        } else {
            rect_factor = 1;
        }
        if (rect_factor - 1 <= 0) {
            set_x_min_rect = false;
        } else {
            set_x_min_rect = true;
            stl_x_min = rect_factor + stl_x_min - 1;
        }

        long stl_x;
        long stl_x_lc_min;

        for (stl_x=stl_x_min-1; stl_x < stl_x_max_limit; stl_x++)
        {
            struct Map *mapblk;
            mapblk = get_map_block_at(stl_x+1, stl_y);
            if ((mapblk->flags & SlbAtFlg_Blocking) == 0)
              break;
        }
        stl_x_lc_min = stl_x;

        if ( set_x_min_rect
          || stl_x_lc_min > stl_x_min
          || (get_map_block_at(stl_x_lc_min, stl_y)->flags & SlbAtFlg_Blocking) )
        {
            long relative_x_offset;
            relative_x_offset = stl_x_min - start_stl_x;
            stl_x_min = stl_x_lc_min;
            set_x_min = true;
            mm->min = relative_x_offset - 1;
        }
        else
        {
          if (delta_y != 1) {
              rect_factor = (stl_x_lc_min - start_stl_x) / (delta_y - 1);
          } else {
              rect_factor = 1;
          }
          long stl_x_min_sublim;
          if ((delta_y == 1) || (stl_x_min + rect_factor - 1 < stl_x_min_limit))
          {
              set_x_min = false;
              stl_x_min_sublim = stl_x_min_limit;
          } else
          {
              stl_x_min += rect_factor - 1;
              set_x_min = true;
              stl_x_min_sublim = stl_x_min;
              mm->min = stl_x_min - start_stl_x - 1;
          }
          for (stl_x=stl_x_min; stl_x >= stl_x_min_sublim; stl_x--)
          {
              struct Map *mapblk;
              mapblk = get_map_block_at(stl_x, stl_y);
              if ((mapblk->flags & SlbAtFlg_Blocking) != 0) {
                  stl_x_min = stl_x;
                  set_x_min = true;
                  mm->min = stl_x - start_stl_x - 1;
                  break;
              }
          }
        }

        TbBool set_x_max_rect;
        if (delta_y != 1) {
            rect_factor = (stl_x_max - start_stl_x) / (delta_y - 1);
        } else {
            rect_factor = 1;
        }
        if (rect_factor + 1 >= 0) {
            set_x_max_rect = false;
        } else {
            set_x_max_rect = true;
            stl_x_max += rect_factor + 1;
        }

        for (stl_x=stl_x_max+1; stl_x > stl_x_min_limit; stl_x--)
        {
            struct Map *mapblk;
            mapblk = get_map_block_at(stl_x-1, stl_y);
            if ((mapblk->flags & SlbAtFlg_Blocking) == 0)
              break;
        }
        stl_x_lc_min = stl_x;

        if ( set_x_max_rect
          || stl_x_lc_min < stl_x_max
          || (get_map_block_at(stl_x_lc_min, stl_y)->flags & SlbAtFlg_Blocking) )
        {
            long stl_tmp;
            stl_tmp = stl_x_max - start_stl_x;
            stl_x_max = stl_x_lc_min;
            mm->max = stl_tmp + 2;
            set_x_max = true;
        }
        else
        {
          set_x_max = 0;
          if (delta_y != 1) {
              rect_factor = (stl_x_lc_min - start_stl_x) / (delta_y - 1);
          } else {
              rect_factor = 1;
          }

          long stl_x_max_sublim;
          if ((delta_y == 1) || (stl_x_max + rect_factor + 1 > start_stl_x + mm->max))
          {
              stl_x_max_sublim = start_stl_x + mm->max;
          } else
          {
              stl_x_max += rect_factor + 1;
              set_x_max = true;
              stl_x_max_sublim = stl_x_max;
              mm->max = stl_x_max - start_stl_x + 2;
          }
          for (stl_x=stl_x_max; stl_x <= stl_x_max_sublim; stl_x++)
          {
              struct Map *mapblk;
              mapblk = get_map_block_at(stl_x, stl_y);
              if ((mapblk->flags & SlbAtFlg_Blocking) != 0) {
                  set_x_max = true;
                  stl_x_max = stl_x;
                  mm->max = stl_x - start_stl_x + 2;
                  break;
              }
          }
        }

        if (mm->min < -cells_away)
            mm->min = -cells_away;
        if (mm->max > cells_away)
            mm->max = cells_away;
        if (mm->min >= mm->max)
        {
            long i;
            for (i=a4-n; i > 0; i--)
            {
                mm->min = 0;
                mm->max = 0;
                mm += step;
            }
            break;
        }
        mm += step;
        stl_y += step;
    }
}

static void fiddle_gamut_find_limits(int32_t *floor_x, int32_t *floor_y, long ewwidth, long ewheight, long ewzoom)
{
    long edge_length_01;
    long edge_length_02;
    long edge_length_13;
    long edge_length_23;
    long tmp_y;
    long tmp_x;
    long i;
    get_floor_pointed_at(ewwidth + ewzoom, -ewzoom, &floor_y[2], &floor_x[2]);
    get_floor_pointed_at(ewwidth + ewzoom, ewheight + ewzoom, &floor_y[1], &floor_x[1]);
    get_floor_pointed_at(-ewzoom, ewheight + ewzoom, &floor_y[0], &floor_x[0]);
    get_floor_pointed_at(-ewzoom, -ewzoom, &floor_y[3], &floor_x[3]);
    // Get the value with lowest X coord into [0]
    for (i=1; i < 4; i++)
    {
        tmp_y = floor_y[i];
        if (floor_y[0] > tmp_y)
        {
          tmp_x = floor_x[i];
          floor_x[i] = floor_x[0];
          floor_x[0] = tmp_x;
          floor_y[i] = floor_y[0];
          floor_y[0] = tmp_y;
        }
    }
    // Get the value with highest X coord into [3]
    for (i=0; i < 3; i++)
    {
        tmp_y = floor_y[i];
        if (floor_y[3] < tmp_y)
        {
          tmp_x = floor_x[i];
          floor_x[i] = floor_x[3];
          floor_x[3] = tmp_x;
          floor_y[i] = floor_y[3];
          floor_y[3] = tmp_y;
        }
    }
    // Between values with medicore X, place the lowest Y first
    if (floor_x[1] > floor_x[2])
    {
        tmp_x = floor_x[1];
        tmp_y = floor_y[1];
        floor_x[1] = floor_x[2];
        floor_x[2] = tmp_x;
        floor_y[1] = floor_y[2];
        floor_y[2] = tmp_y;
    }

    // Lengths of X vectors
    edge_length_01 = abs(floor_y[1] - floor_y[0]);
    edge_length_13 = abs(floor_y[3] - floor_y[1]);
    edge_length_02 = abs(floor_y[2] - floor_y[0]);
    edge_length_23 = abs(floor_y[3] - floor_y[2]);
    // Update points according to both coordinates
    if ( (floor_x[1] > floor_x[0]) && (edge_length_01 < edge_length_13) )
    {
        tmp_x = floor_x[1];
        floor_y[1] = floor_y[0];
        floor_x[1] = floor_x[0];
        floor_x[0] = tmp_x;
    }
    if ( (floor_x[1] > floor_x[3]) && (edge_length_13 < edge_length_01) )
    {
        tmp_x = floor_x[1];
        floor_y[1] = floor_y[3];
        floor_x[1] = floor_x[3];
        floor_x[3] = tmp_x;
    }
    if ( (floor_x[2] < floor_x[0]) && (edge_length_02 < edge_length_23) )
    {
        tmp_x = floor_x[2];
        floor_y[2] = floor_y[0];
        floor_x[2] = floor_x[0];
        floor_x[0] = tmp_x;
    }
    if ( (floor_x[2] < floor_x[3]) && (edge_length_23 < edge_length_02) )
    {
        tmp_x = floor_x[2];
        floor_x[2] = floor_x[3];
        floor_x[3] = tmp_x;
        floor_y[2] = floor_y[3];
    }
}

static void fiddle_gamut_set_base(int32_t *floor_x, int32_t *floor_y, long pos_x, long pos_y)
{
    floor_x[0] -= pos_x;
    floor_x[1] -= pos_x;
    floor_y[0] += (MINMAX_LENGTH/2) - pos_y;
    floor_x[2] -= pos_x;
    floor_y[1] += (MINMAX_LENGTH/2) - pos_y;
    floor_y[2] += (MINMAX_LENGTH/2) - pos_y;
    floor_x[3] -= pos_x;
    floor_y[3] += (MINMAX_LENGTH/2) - pos_y;
}

static void fiddle_gamut_set_minmaxes(int32_t *floor_x, int32_t *floor_y, long max_tiles)
{
    struct MinMax *mm;
    long mlimit;
    long bormul;
    long bormuh;
    long borinc;
    short bordec;
    long midx;
    midx = 0;
    mlimit = floor_y[0];
    if (mlimit > MINMAX_LENGTH-1)
      mlimit = MINMAX_LENGTH-1;
    for (; midx < mlimit; midx++)
    {
        mm = &minmaxs[midx];
        mm->min = 0;
        mm->max = 0;
    }
    if (floor_y[1] <= floor_y[0])
        borinc = floor_x[0];
    else
        borinc = ((floor_x[1] - floor_x[0]) << 16) / (floor_y[1] - floor_y[0]);

    bormul = (floor_x[0] << 16);
    if (floor_y[0] < 0)
        bormul -= floor_y[0] * borinc;

    mlimit = floor_y[1];
    if (mlimit > MINMAX_LENGTH-1)
      mlimit = MINMAX_LENGTH-1;
    for (; midx < mlimit; midx++)
    {
        mm = &minmaxs[midx];
        bordec = (bormul >> 16);
        if (bordec < -max_tiles)
            mm->min = -max_tiles;
        else
            mm->min = bordec;
        bormul += borinc;
    }

    bormul = floor_x[1] << 16;
    if (floor_y[1] < floor_y[3])
      borinc = ((floor_x[3] - floor_x[1]) << 16) / (floor_y[3] - floor_y[1]);

    mlimit = floor_y[3];
    if (mlimit > MINMAX_LENGTH-1)
      mlimit = MINMAX_LENGTH-1;
    if (midx < 0) {
        bormul -= midx * borinc;
        midx = 0;
    }

    for (; midx < mlimit; midx++)
    {
        mm = &minmaxs[midx];
        bordec = (bormul >> 16);
        if (bordec < -max_tiles)
            mm->min = -max_tiles;
        else
            mm->min = bordec;
        bormul += borinc;
    }
    midx = floor_y[0];
    if (floor_y[2] > floor_y[0])
        borinc = ((floor_x[2] - floor_x[0]) << 16) / (floor_y[2] - floor_y[0]);
    mlimit = floor_y[2];
    if (mlimit > MINMAX_LENGTH-1)
        mlimit = MINMAX_LENGTH-1;
    bormuh = (floor_x[0] << 16);
    if (midx < 0) {
        bormuh -= floor_y[0] * borinc;
        midx = 0;
    }

    for (; midx < mlimit; midx++)
    {
        mm = &minmaxs[midx];
        bordec = (bormuh >> 16) + 1;
        if (bordec > max_tiles)
            mm->max = max_tiles;
        else
            mm->max = bordec;
        bormuh += borinc;
    }

    bormul = floor_x[2] << 16;
    if (floor_y[2] < floor_y[3])
      borinc = ((floor_x[3] - floor_x[2]) << 16) / (floor_y[3] - floor_y[2]);
    mlimit = floor_y[3];
    if (mlimit > MINMAX_LENGTH-1)
      mlimit = MINMAX_LENGTH-1;
    if ( midx < 0 ) {
        bormul -= midx * borinc;
        midx = 0;
    }

    for (; midx < mlimit; midx++)
    {
        mm = &minmaxs[midx];
        bordec = (bormul >> 16) + 1;
        if (bordec > max_tiles)
            mm->max = max_tiles;
        else
            mm->max = bordec;
        bormul += borinc;
    }
    for (; midx <= MINMAX_LENGTH-1; midx++)
    {
        mm = &minmaxs[midx];
        mm->min = 0;
        mm->max = 0;
    }
}

/** Prepares limits for tiles to be rendered.
 *
 * @param pos_x
 * @param pos_y
 */
static void fiddle_gamut(long pos_x, long pos_y)
{
    struct Camera *camera = get_local_active_camera();
    long ewwidth;
    long ewheight;
    long ewzoom;
    int32_t floor_x[4];
    int32_t floor_y[4];
    const unsigned char view_type = get_local_view_type();
    if ((view_type == PVT_CreatureContrl) || (view_type == PVT_CreaturePasngr))
    {
        if (hand_overhead)
            return;
        fiddle_half_gamut(pos_x, pos_y, 1, cells_away);
        fiddle_half_gamut(pos_x, pos_y, -1, cells_away + 2);
        return;
    }
    switch (camera->view_mode)
    {
    case PVM_IsoWibbleView:
    case PVM_IsoStraightView:
        // Retrieve coordinates on limiting map points
        ewwidth = local_state.engine_window_width / pixel_size;
        ewheight = local_state.engine_window_height / pixel_size - ((8 * high_offset[1]) >> 8);
        ewzoom = (768 * (camera_zoom/pixel_size)) >> 17;
        fiddle_gamut_find_limits(floor_x, floor_y, ewwidth, ewheight, ewzoom);
        // Place the area at proper base coords
        fiddle_gamut_set_base(floor_x, floor_y, pos_x, pos_y);
        fiddle_gamut_set_minmaxes(floor_x, floor_y, MAX_I_CAN_SEE_OVERHEAD);
        break;
    }
}

int floor_height_for_volume_box(PlayerNumber plyr_idx, MapSlabCoord slb_x, MapSlabCoord slb_y)
{
    struct SlabMap* slb = get_slabmap_block(slb_x, slb_y);
    struct SlabConfigStats* slabst = get_slab_stats(slb);
    if (!subtile_revealed(slab_subtile_center(slb_x), slab_subtile_center(slb_y), plyr_idx) || ((slabst->block_flags & (SlbAtFlg_Filled|SlbAtFlg_Digable|SlbAtFlg_Valuable)) != 0))
    {
        return (temp_cluedo_mode == 0) ? 5 : 2; // return a height of 5 for a wall, or if cluedo mode (low walls mode) is enabled, return a wall height of 2.
    }
    if (slab_kind_is_liquid(slb->kind))
    {
        return 0; // Water/Lava is at height 0
    }
    return 1; // Floor is at height 1
}

static void create_line_element(long a1, long a2, long a3, long a4, long bckt_idx, TbPixel color)
{
    struct BucketKindSlabSelector *poly;
    if (!is_free_space_in_poly_pool(1))
    {
        return;
    }
    if (bckt_idx >= BUCKETS_COUNT)
        bckt_idx = BUCKETS_COUNT-1;
    else
    if (bckt_idx < 0)
        bckt_idx = 0;
    poly = (struct BucketKindSlabSelector *)getpoly;
    getpoly += sizeof(struct BucketKindSlabSelector);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_SlabSelector;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);
    if (pixel_size > 0)
    {
        poly->p.X = a1 / pixel_size;
        poly->p.Y = a2 / pixel_size;
        poly->p.U = a3 / pixel_size;
        poly->p.V = a4 / pixel_size;
    }
    poly->p.S = color;
}

static void create_line_segment(struct EngineCoord *start, struct EngineCoord *end, TbPixel color)
{
    struct BucketKindSlabSelector *poly;
    long bckt_idx;
    if (!is_free_space_in_poly_pool(1))
        return;

    // Reducing line_z will make the lines look cleaner, but the "fancy_map_volume_box" vertical lines become more visible.
    float line_z = 0.994;
    bckt_idx = (( (start->z*line_z) + (end->z*line_z) ) / 32) - 2;
    // Original calculation:  bckt_idx = (start->z+end->z)/2 / 16 - 2;

    if (bckt_idx >= BUCKETS_COUNT)
        bckt_idx = BUCKETS_COUNT-1;
    else
    if (bckt_idx < 0)
        bckt_idx = 0;
    // Add to bucket
    poly = (struct BucketKindSlabSelector *)getpoly;
    getpoly += sizeof(struct BucketKindSlabSelector);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_SlabSelector;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);
    // Fill parameters
    if (pixel_size > 0)
    {
        poly->p.X = start->view_width;
        poly->p.Y = start->view_height;
        poly->p.U = end->view_width;
        poly->p.V = end->view_height;
    }
    poly->p.S = color;
}

/**
* Adds a line with constant Z coord to the drawlist of perspective view.
* @param color Color index.
* @param pos_z The Z coord, constant for whole line.
* @param beg_x The X coord of start of the line.
* @param end_x The X coord of end of the line.
* @param beg_y The Y coord of start of the line.
* @param end_y The Y coord of end of the line.
*/
static void create_line_const_z(unsigned char color, long pos_z, long beg_x, long end_x, long beg_y, long end_y)
{
    struct EngineCoord end;
    struct EngineCoord start;
    long vec_x;
    long vec_y;
    long pos_x;
    long pos_y;
    vec_x = end_x - beg_x;
    vec_y = end_y - beg_y;
    create_box_coords(&start, beg_x, beg_y, pos_z);

    if (abs(vec_y) > abs(vec_x))
    {
        if (vec_y < 0)
        {
            long vec_tmp;
            vec_tmp = beg_x;
            beg_x = end_x;
            end_x = vec_tmp;
            vec_tmp = beg_y;
            beg_y = end_y;
            end_y = vec_tmp;
            vec_x = -vec_x;
            vec_y = -vec_y;
        }
        for (pos_y = beg_y + COORD_PER_STL; pos_y <= end_y; pos_y += COORD_PER_STL)
        {
            pos_x = beg_x + vec_x * abs(pos_y - beg_y) / abs(vec_y);
            create_box_coords(&end, pos_x, pos_y, pos_z);
            create_line_segment(&start, &end, color);
            memcpy(&start, &end, sizeof(struct EngineCoord));
        }
    }
    else
    {
        if (vec_x < 0)
        {
            long vec_tmp;
            vec_tmp = beg_x;
            beg_x = end_x;
            end_x = vec_tmp;
            vec_tmp = beg_y;
            beg_y = end_y;
            end_y = vec_tmp;
            vec_x = -vec_x;
            vec_y = -vec_y;
        }
        for (pos_x = beg_x + COORD_PER_STL; pos_x <= end_x; pos_x += COORD_PER_STL)
        {
            pos_y = beg_y + vec_y * abs(pos_x - beg_x) / abs(vec_x);
            create_box_coords(&end, pos_x, pos_y, pos_z);
            create_line_segment(&start, &end, color);
            memcpy(&start, &end, sizeof(struct EngineCoord));
        }
    }
}

/**
* Adds a line with constant XZ coords to the drawlist of perspective view.
* @param pos_x The X coord, constant for whole line.
* @param pos_z The Z coord, constant for whole line.
* @param start_y The Y coord of start of the line.
* @param end_y The Y coord of end of the line.
*/
static void create_line_const_xz(long pos_x, long pos_z, long start_y, long end_y)
{
    struct EngineCoord end;
    struct EngineCoord start;
    long pos_y;
    create_box_coords(&start, pos_x, start_y, pos_z);
    for (pos_y = start_y+256; pos_y <= end_y; pos_y+=256)
    {
        create_box_coords(&end, pos_x, pos_y, pos_z);
        create_line_segment(&start, &end, map_volume_box.color);
        memcpy(&start, &end, sizeof(struct EngineCoord));
    }
}

/**
* Adds a line with constant XY coords to the drawlist of perspective view.
* @param pos_x The X coord, constant for whole line.
* @param pos_y The Y coord, constant for whole line.
* @param start_z The Z coord of start of the line.
* @param end_z The Z coord of end of the line.
*/
static void create_line_const_xy(long pos_x, long pos_y, long start_z, long end_z)
{
    struct EngineCoord end;
    struct EngineCoord start;
    long pos_z;
    create_box_coords(&start, pos_x, pos_y, start_z);
    for (pos_z = start_z+256; pos_z <= end_z; pos_z+=256)
    {
        create_box_coords(&end, pos_x, pos_y, pos_z);
        create_line_segment(&start, &end, map_volume_box.color);
        memcpy(&start, &end, sizeof(struct EngineCoord));
    }
}

/**
* Adds a line with constant YZ coords to the drawlist of perspective view.
* @param pos_y The Y coord, constant for whole line.
* @param pos_z The Z coord, constant for whole line.
* @param start_x The X coord of start of the line.
* @param end_x The X coord of end of the line.
*/
static void create_line_const_yz(long pos_y, long pos_z, long start_x, long end_x)
{
    struct EngineCoord end;
    struct EngineCoord start;
    long pos_x;
    create_box_coords(&start, start_x, pos_y, pos_z);
    for (pos_x = start_x+256; pos_x <= end_x; pos_x+=256)
    {
        create_box_coords(&end, pos_x, pos_y, pos_z);
        create_line_segment(&start, &end, map_volume_box.color);
        memcpy(&start, &end, sizeof(struct EngineCoord));
    }
}

void create_map_volume_box(long x, long y, long z, long line_color)
{
    long box_xs;
    long box_xe;
    long box_ys;
    long box_ye;
    long box_zs;
    long box_ze;
    long i;
    long box_color = map_volume_box.color;
    map_volume_box.color = line_color;

    box_xs = map_volume_box.beg_x - x;
    box_ys = y - map_volume_box.beg_y;
    box_ye = y - map_volume_box.end_y;
    box_xe = map_volume_box.end_x - x;

    if ( temp_cluedo_mode )
    {
        box_ze = 2*COORD_PER_STL - z;
    }
    else
    {
        box_ze = 5*COORD_PER_STL - z;
    }

    box_zs = (map_volume_box.floor_height_z << 8) - z;
    if ( box_zs >= box_ze )
    {
      box_zs = box_ze;
    }

    if ( box_xe < box_xs )
    {
        i = map_volume_box.beg_x;
        box_xs = map_volume_box.end_x - x;
        box_xe = map_volume_box.beg_x - x;
        map_volume_box.beg_x = map_volume_box.end_x;
        map_volume_box.end_x = i;
    }

    if ( box_ye < box_ys )
    {
        i = map_volume_box.beg_y;
        box_ys = y - map_volume_box.end_y;
        box_ye = y - map_volume_box.beg_y;
        map_volume_box.beg_y = map_volume_box.end_y;
        map_volume_box.end_y = i;
    }

    // Draw top rectangle
    create_line_const_yz(box_ye, box_zs, box_xs, box_xe);
    create_line_const_yz(box_ys, box_zs, box_xs, box_xe);
    create_line_const_xz(box_xs, box_zs, box_ys, box_ye);
    create_line_const_xz(box_xe, box_zs, box_ys, box_ye);
    // Vertical lines which connect the rectangles
    create_line_const_xy(box_xs, box_ys, box_zs, box_ze);
    create_line_const_xy(box_xe, box_ys, box_zs, box_ze);
    create_line_const_xy(box_xe, box_ye, box_zs, box_ze);
    create_line_const_xy(box_xs, box_ye, box_zs, box_ze);
    // Bottom rectangle
    create_line_const_yz(box_ye, box_ze, box_xs, box_xe);
    create_line_const_yz(box_ys, box_ze, box_xs, box_xe);
    create_line_const_xz(box_xs, box_ze, box_ys, box_ye);
    create_line_const_xz(box_xe, box_ze, box_ys, box_ye);

    map_volume_box.color = box_color;
}

void create_fancy_map_volume_box(struct RoomSpace roomspace, long x, long y, long z, long color, TbBool show_outer_box)
{
    long line_color = color;
    if (show_outer_box)
    {
        line_color = map_volume_box.color; //  set the "inner" box color to the default colour (usually red/green)
    }
    long box_xs;
    long box_xe;
    long box_ys;
    long box_ye;
    long box_zs;
    long box_ze;
    long i;
    long box_color = map_volume_box.color;
    map_volume_box.color = line_color;
    struct MapVolumeBox valid_slabs = map_volume_box;
    // get the 'accurate' roomspace shape instead of the outer box
    valid_slabs.beg_x = subtile_coord((roomspace.left * 3), 0);
    valid_slabs.beg_y = subtile_coord((roomspace.top * 3), 0);
    valid_slabs.end_x = subtile_coord((3*1) + (roomspace.right * 3), 0);
    valid_slabs.end_y = subtile_coord(((3*1) + roomspace.bottom * 3), 0);

    box_xs = valid_slabs.beg_x - x;
    box_ys = y - valid_slabs.beg_y;
    box_ye = y - valid_slabs.end_y;
    box_xe = valid_slabs.end_x - x;

    if ( temp_cluedo_mode )
    {
        box_ze = 2*COORD_PER_STL - z;
    }
    else
    {
        box_ze = 5*COORD_PER_STL - z;
    }

    box_zs = 256 - z;
    if ( box_zs >= box_ze )
    {
      box_zs = box_ze;
    }

    if ( box_xe < box_xs )
    {
        i = valid_slabs.beg_x;
        box_xs = valid_slabs.end_x - x;
        box_xe = valid_slabs.beg_x - x;
        valid_slabs.beg_x = valid_slabs.end_x;
        valid_slabs.end_x = i;
    }

    if ( box_ye > box_ys )
    {
        i = valid_slabs.beg_y;
        box_ys = y - valid_slabs.end_y;
        box_ye = y - valid_slabs.beg_y;
        valid_slabs.beg_y = valid_slabs.end_y;
        valid_slabs.end_y = i;
    }
    for (int roomspace_y = 0; roomspace_y < roomspace.height; roomspace_y++)
    {
        for (int roomspace_x = 0; roomspace_x < roomspace.width; roomspace_x++)
        {
            TbBool is_in_roomspace = roomspace.slab_grid[roomspace_x][roomspace_y];
            int slab_xstart = box_xs + (roomspace_x * 3 * COORD_PER_STL);
            int slab_ystart = box_ys - (roomspace_y * 3 * COORD_PER_STL);
            int slab_xend = box_xs + ((roomspace_x + 1) * 3 * COORD_PER_STL);
            int slab_yend = box_ys - ((roomspace_y + 1) * 3 * COORD_PER_STL);
            if (is_in_roomspace)
            {
                TbBool air_left = (roomspace_x == 0) ? true : (roomspace.slab_grid[roomspace_x-1][roomspace_y] == false);
                TbBool air_right = (roomspace_x == roomspace.width) ? true : (roomspace.slab_grid[roomspace_x+1][roomspace_y] == false);
                TbBool air_above = (roomspace_y == 0) ? true : (roomspace.slab_grid[roomspace_x][roomspace_y-1] == false);
                TbBool air_below = (roomspace_y == roomspace.height) ? true : (roomspace.slab_grid[roomspace_x][roomspace_y+1] == false);
                if (air_left)
                {
                    // Draw top rectangle
                    create_line_const_xz(slab_xstart, box_zs, slab_yend, slab_ystart);
                    // Bottom rectangle
                    create_line_const_xz(slab_xstart, box_ze, slab_yend, slab_ystart);
                    // Vertical lines which connect the rectangles
                    if (air_above)
                    {
                        create_line_const_xy(slab_xstart, slab_ystart, box_zs, box_ze);
                    }
                    if (air_below)
                    {
                        create_line_const_xy(slab_xstart, slab_yend, box_zs, box_ze);
                    }
                }
                if (air_right)
                {
                    // Draw top rectangle
                    create_line_const_xz(slab_xend, box_zs, slab_yend, slab_ystart);
                    // Bottom rectangle
                    create_line_const_xz(slab_xend, box_ze, slab_yend, slab_ystart);
                    // Vertical lines which connect the rectangles
                    if (air_above)
                    {
                        create_line_const_xy(slab_xend, slab_ystart, box_zs, box_ze);
                    }
                    if (air_below)
                    {
                        create_line_const_xy(slab_xend, slab_yend, box_zs, box_ze);
                    }
                }
                if (air_above)
                {
                    // Draw top rectangle
                    create_line_const_yz(slab_ystart, box_zs, slab_xstart, slab_xend);
                    // Bottom rectangle
                    create_line_const_yz(slab_ystart, box_ze, slab_xstart, slab_xend);
                }
                if (air_below)
                {
                    // Draw top rectangle
                    create_line_const_yz(slab_yend, box_zs, slab_xstart, slab_xend);
                    // Bottom rectangle
                    create_line_const_yz(slab_yend, box_ze, slab_xstart, slab_xend);
                }
            }
            else if (!is_in_roomspace) //this handles "inside corners"
            {
                TbBool room_left = (roomspace_x == 0) ? false : roomspace.slab_grid[roomspace_x-1][roomspace_y];
                TbBool room_right = (roomspace_x == roomspace.width) ? false : roomspace.slab_grid[roomspace_x+1][roomspace_y];
                TbBool room_above = (roomspace_y == 0) ? false : roomspace.slab_grid[roomspace_x][roomspace_y-1];
                TbBool room_below = (roomspace_y == roomspace.height) ? false : roomspace.slab_grid[roomspace_x][roomspace_y+1];
                if (room_left)
                {
                    // Vertical lines which connect the rectangles
                    if (room_above)
                    {
                        create_line_const_xy(slab_xstart, slab_ystart, box_zs, box_ze);
                    }
                    if (room_below)
                    {
                        create_line_const_xy(slab_xstart, slab_yend, box_zs, box_ze);
                    }
                }
                if (room_right)
                {
                    // Vertical lines which connect the rectangles
                    if (room_above)
                    {
                        create_line_const_xy(slab_xend, slab_ystart, box_zs, box_ze);
                    }
                    if (room_below)
                    {
                        create_line_const_xy(slab_xend, slab_yend, box_zs, box_ze);
                    }
                }
                if (show_outer_box) // this handles the "outer line" (only when it is not in the roomspace)
                {
                    //draw 2nd line, i.e. the outer line - the one around the edge of the 5x5 cursor, not the valid slabs within the cursor
                    map_volume_box.color = color; // switch to the "secondary colour" (the one passed as a variable if show_outer_box is true)
                    TbBool left_edge   = (roomspace_x == 0)                    ? true : false;
                    TbBool right_edge  = (roomspace_x == roomspace.width - 1)  ? true : false;
                    TbBool top_edge    = (roomspace_y == 0)                    ? true : false;
                    TbBool bottom_edge = (roomspace_y == roomspace.height - 1) ? true : false;
                    if (left_edge)
                    {
                        create_line_const_xz(slab_xstart, box_zs, slab_yend, slab_ystart);
                        create_line_const_xz(slab_xstart, box_ze, slab_yend, slab_ystart);
                        if (top_edge)
                        {
                            create_line_const_xy(slab_xstart, slab_ystart, box_zs, box_ze);
                        }
                        if (bottom_edge)
                        {
                            create_line_const_xy(slab_xstart, slab_yend, box_zs, box_ze);
                        }
                    }
                    if (right_edge)
                    {
                        create_line_const_xz(slab_xend, box_zs, slab_yend, slab_ystart);
                        create_line_const_xz(slab_xend, box_ze, slab_yend, slab_ystart);
                        if (top_edge)
                        {
                            create_line_const_xy(slab_xend, slab_ystart, box_zs, box_ze);
                        }
                        if (bottom_edge)
                        {
                            create_line_const_xy(slab_xend, slab_yend, box_zs, box_ze);
                        }
                    }
                    if (top_edge)
                    {
                        create_line_const_yz(slab_ystart, box_zs, slab_xstart, slab_xend);
                        create_line_const_yz(slab_ystart, box_ze, slab_xstart, slab_xend);
                    }
                    if (bottom_edge)
                    {
                        create_line_const_yz(slab_yend, box_zs, slab_xstart, slab_xend);
                        create_line_const_yz(slab_yend, box_ze, slab_xstart, slab_xend);
                    }
                    map_volume_box.color = line_color; // switch back to default color (red/green) for the inner line
                }
            }
        }
    }

    map_volume_box.color = box_color;
}

static void process_isometric_map_volume_box(long x, long y, long z, PlayerNumber plyr_idx)
{
    unsigned char default_color = map_volume_box.color;
    unsigned char line_color = default_color;
    const struct UserState *ustate = get_user_state_prediction(get_displayed_user());
    const struct RoomSpace *render_roomspace = &ustate->render_roomspace;
    // Check if a roomspace is currently being built
    // and if so feed this back to the user
    if ((user_build_queue(get_displayed_user())->is_active) && ((ustate->work_state == PSt_Sell) || (ustate->work_state == PSt_BuildRoom)))
    {
        line_color = SLC_REDYELLOW; // change the cursor color to indicate to the user that nothing else can be built or sold at the moment
    }
    if (render_roomspace->render_roomspace_as_box)
    {
        if (render_roomspace->is_roomspace_a_box)
        {
            // This is a basic square box
            create_map_volume_box(x, y, z, line_color);
        }
        else
        {
            // This is a "2-line" square box
            // i.e. an "accurate" box with an outer square box
            map_volume_box.color = line_color;
            create_fancy_map_volume_box(*render_roomspace, x, y, z, (render_roomspace->slab_count == 0) ? SLC_RED : SLC_BROWN, true);
        }
    }
    else
    {
        // This is an "accurate"/"automagic" box
        create_fancy_map_volume_box(*render_roomspace, x, y, z, line_color, false);
    }
    map_volume_box.color = default_color;
}

/* Endless Keeper (ICE_SHADER edges, 2026-12-05): the floor-level tile tops being queued (one cube high: paths, claimed
   floors, rooms, ice) carry their subtile, so the renderer knows where on the ground each of their texels lies (a top's
   U runs along x and V along y, 0..32 texels, in every view) and floors beside ice and snow can take them in a ragged
   edge. Set round the tops' calls only; every polygon queued takes these. */
static unsigned char poly_ground;
static int32_t poly_gx, poly_gy;
double engine_ground_base_x, engine_ground_base_y;   /* this frame's ground-map base (texels, water_map_base) */
long engine_ground_cam_slb_x, engine_ground_cam_slb_y; /* and the camera's slab */

/* Shade all nine floor faces of the slab. Their ordinary projection,
 * depth and fog keep the square on the floor when the camera turns. */
static TbBool gel_shadow(MapSubtlCoord x, MapSubtlCoord y)
{
    if (!game.thing_lists[TngList_Traps].count) return false;
    const struct Thing *trap = get_trap_for_position(slab_subtile_center(subtile_slab(x)),
        slab_subtile_center(subtile_slab(y)));
    return is_cube_trap(trap) && trap->trap.num_shots > 0;
}

#include "world_boss_floor.inc"

static void poly_ground_at(MapSubtlCoord stl_x, MapSubtlCoord stl_y, TbBool on)
{
    poly_ground = (on && (ice_shader_level > 0) && (ice_edges_level > 0)) ? 1 : 0;
    poly_gx = stl_x;
    poly_gy = stl_y;
    if (on && wb_ground.radius)
        wb_floor_tile(stl_x,stl_y);
}

/* Both triangle halves clip against the near plane. Store interpolated light
 * directly in PolyPoint.S. The ground fields separate the vertices from XYZ,
 * and indexing backwards from XYZ can overwrite screen coordinates on LP64. */
static void do_a_trig_gourad_tr(struct EngineCoord *engine_coordinate_1, struct EngineCoord *engine_coordinate_2, struct EngineCoord *engine_coordinate_3, short textr_idx, long argument5)
{
    struct BucketKindPolygonNearFP *triangle_bucket_near_1;
    struct BucketKindPolygonNearFP *triangle_bucket_near_2;
    struct BucketKindPolygonNearFP *triangle_bucket_near_3;
    struct BucketKindPolygonNearFP *triangle_bucket_near_4;
    struct BucketKindPolygonStandard *triangle_bucket_far;
    struct PolyPoint *polypoint1;
    struct PolyPoint *polypoint2;
    struct PolyPoint *polypoint3;
    struct XYZ *xyz1;
    struct XYZ *xyz2;
    struct XYZ *xyz3;
    struct XYZ *xyz4;
    struct XYZ *xyz5;
    struct XYZ *xyz6;
    short coordinate_1_frustum = engine_coordinate_1->clip_flags;
    short coordinate_2_frustum = engine_coordinate_2->clip_flags;
    short coordinate_3_frustum = engine_coordinate_3->clip_flags;

    if (((unsigned short)coordinate_1_frustum & (unsigned short)(coordinate_2_frustum & coordinate_3_frustum) & 0x1F8) == 0 && (engine_coordinate_1->view_height - engine_coordinate_2->view_height) * (engine_coordinate_3->view_width - engine_coordinate_2->view_width) + (engine_coordinate_3->view_height - engine_coordinate_2->view_height) * (engine_coordinate_2->view_width - engine_coordinate_1->view_width) > 0)
    {
        int choose_largest_z = engine_coordinate_1->z;
        if (engine_coordinate_2->z > choose_largest_z)
            choose_largest_z = engine_coordinate_2->z;
        if (engine_coordinate_3->z > choose_largest_z)
            choose_largest_z = engine_coordinate_3->z;
        int divided_z = choose_largest_z / 16;
        if (getpoly < poly_pool_end)
        {
            if ((((uint8_t)coordinate_3_frustum | (uint8_t)(coordinate_2_frustum | coordinate_1_frustum)) & 3) != 0)
            {
                triangle_bucket_near_1 = (struct BucketKindPolygonNearFP *)getpoly;
                getpoly += sizeof(struct BucketKindPolygonNearFP);
                triangle_bucket_near_1->subtype = splittypes[16 * (engine_coordinate_3->clip_flags & 3) + 4 * (engine_coordinate_1->clip_flags & 3) + (engine_coordinate_2->clip_flags & 3)];
                triangle_bucket_near_1->b.next = buckets[divided_z];
                triangle_bucket_near_1->b.kind = QK_PolygonNearFP;
                buckets[divided_z] = bucket_link(&triangle_bucket_near_1->b);
                triangle_bucket_near_1->block = textr_idx;
                triangle_bucket_near_1->ground = poly_ground; triangle_bucket_near_1->gx = poly_gx; triangle_bucket_near_1->gy = poly_gy; /* endless: ICE_SHADER edges */
                triangle_bucket_near_1->vertex_first.X = engine_coordinate_1->view_width;
                triangle_bucket_near_1->vertex_first.Y = engine_coordinate_1->view_height;
                triangle_bucket_near_1->vertex_first.U = texture_scroll.x.val;
                triangle_bucket_near_1->vertex_first.V = texture_scroll.y.val;

                int coordinate_1_lightness = engine_coordinate_1->shade_intensity;
                int coordinate_1_distance = engine_coordinate_1->render_distance;

                if (argument5 >= 0)
                    coordinate_1_lightness = (coordinate_1_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_nearby_1;
                if (fade_min >= coordinate_1_distance)
                {
                    apply_lighting_to_triangle_nearby_1 = coordinate_1_lightness << 8;
                }
                else if (fade_max > coordinate_1_distance)
                {
                    apply_lighting_to_triangle_nearby_1 = coordinate_1_lightness * (fade_scaler - coordinate_1_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_nearby_1 = 0x8000;
                }

                triangle_bucket_near_1->vertex_first.S = apply_lighting_to_triangle_nearby_1;
                triangle_bucket_near_1->vertex_second.X = engine_coordinate_2->view_width;
                triangle_bucket_near_1->vertex_second.Y = engine_coordinate_2->view_height;
                triangle_bucket_near_1->vertex_second.U = 0x1FFFFF + texture_scroll.x.val;
                triangle_bucket_near_1->vertex_second.V = texture_scroll.y.val;

                int coordinate_2_lightness = engine_coordinate_2->shade_intensity;
                int coordinate_2_distance = engine_coordinate_2->render_distance;

                if (argument5 >= 0)
                    coordinate_2_lightness = (coordinate_2_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_nearby_2;
                if (coordinate_2_distance <= fade_min)
                {
                    apply_lighting_to_triangle_nearby_2 = coordinate_2_lightness << 8;
                }
                else if (coordinate_2_distance < fade_max)
                {
                    apply_lighting_to_triangle_nearby_2 = coordinate_2_lightness * (fade_scaler - coordinate_2_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_nearby_2 = 0x8000;
                }

                triangle_bucket_near_1->vertex_second.S = apply_lighting_to_triangle_nearby_2;
                triangle_bucket_near_1->vertex_third.X = engine_coordinate_3->view_width;
                triangle_bucket_near_1->vertex_third.Y = engine_coordinate_3->view_height;
                triangle_bucket_near_1->vertex_third.U = 0x1FFFFF + texture_scroll.x.val;
                triangle_bucket_near_1->vertex_third.V = 0x1FFFFF + texture_scroll.y.val;

                int coordinate_3_lightness = engine_coordinate_3->shade_intensity;
                int coordinate_3_distance = engine_coordinate_3->render_distance;

                if (argument5 >= 0)
                    coordinate_3_lightness = (coordinate_3_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_nearby_3;
                if (fade_min >= coordinate_3_distance)
                {
                    apply_lighting_to_triangle_nearby_3 = coordinate_3_lightness << 8;
                }
                else if (fade_max > coordinate_3_distance)
                {
                    apply_lighting_to_triangle_nearby_3 = coordinate_3_lightness * (fade_scaler - coordinate_3_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_nearby_3 = 0x8000;
                }

                triangle_bucket_near_1->vertex_third.S = apply_lighting_to_triangle_nearby_3;

                int coordinate_1_z = engine_coordinate_1->z;
                if (coordinate_1_z >= 32)
                {
                    int coordinate_2_z = engine_coordinate_2->z;
                    int coordinate_3_z = engine_coordinate_3->z;
                    if (coordinate_2_z >= 32)
                    {
                        if (coordinate_3_z >= 32)
                        {
                            triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x;
                            triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y;
                            triangle_bucket_near_1->coordinate_first.z = engine_coordinate_1->z;
                            xyz5 = &triangle_bucket_near_1->coordinate_second;
                            triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x;
                            xyz6 = &triangle_bucket_near_1->coordinate_third;
                            xyz5->y = engine_coordinate_2->y;
                            xyz5->z = engine_coordinate_2->z;
                            xyz6->x = engine_coordinate_3->x;
                            xyz6->y = engine_coordinate_3->y;
                            xyz6->z = engine_coordinate_3->z;
                        }
                        else
                        {
                            triangle_bucket_near_4 = (struct BucketKindPolygonNearFP *)getpoly;
                            getpoly += sizeof(struct BucketKindPolygonNearFP);
                            triangle_bucket_near_4->subtype = splittypes[16 * (engine_coordinate_3->clip_flags & 3) + 4 * (engine_coordinate_1->clip_flags & 3) + (engine_coordinate_2->clip_flags & 3)];
                            triangle_bucket_near_4->b.next = buckets[divided_z];
                            triangle_bucket_near_4->b.kind = QK_PolygonNearFP;
                            buckets[divided_z] = bucket_link(&triangle_bucket_near_4->b);
                            triangle_bucket_near_4->block = textr_idx;
                            triangle_bucket_near_4->ground = poly_ground; triangle_bucket_near_4->gx = poly_gx; triangle_bucket_near_4->gy = poly_gy; /* endless: ICE_SHADER edges */
                            triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x;
                            triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y;
                            triangle_bucket_near_1->coordinate_first.z = engine_coordinate_1->z;
                            triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x;
                            triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y;
                            triangle_bucket_near_1->coordinate_second.z = engine_coordinate_2->z;
                            memcpy(&triangle_bucket_near_4->vertex_third, &triangle_bucket_near_1->vertex_third, sizeof(triangle_bucket_near_4->vertex_third));
                            memcpy(&triangle_bucket_near_4->vertex_second, &triangle_bucket_near_1->vertex_second, sizeof(triangle_bucket_near_4->vertex_second));

                            int z_ratio_1 = ((32 - engine_coordinate_3->z) << 8) / (engine_coordinate_1->z - engine_coordinate_3->z);

                            triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x + ((z_ratio_1 * (engine_coordinate_1->x - engine_coordinate_3->x)) >> 8);
                            triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y + ((z_ratio_1 * (engine_coordinate_1->y - engine_coordinate_3->y)) >> 8);
                            triangle_bucket_near_1->coordinate_third.z = 32;
                            perspective(&triangle_bucket_near_1->coordinate_third, &triangle_bucket_near_1->vertex_third);
                            triangle_bucket_near_1->vertex_third.U += (z_ratio_1 * (triangle_bucket_near_1->vertex_first.U - triangle_bucket_near_1->vertex_third.U)) >> 8;
                            triangle_bucket_near_1->vertex_third.V += (z_ratio_1 * (triangle_bucket_near_1->vertex_first.V - triangle_bucket_near_1->vertex_third.V)) >> 8;

                            int light_factor_1 = triangle_bucket_near_1->vertex_third.S;
                            int light_delta_1 = (z_ratio_1 * (triangle_bucket_near_1->vertex_first.S - light_factor_1)) >> 8;

                            polypoint3 = &triangle_bucket_near_1->vertex_third;
                            xyz4 = &triangle_bucket_near_1->coordinate_third;
                            polypoint3->S = light_factor_1 + light_delta_1;
                            memcpy(&triangle_bucket_near_4->vertex_first, polypoint3, sizeof(triangle_bucket_near_4->vertex_first));
                            triangle_bucket_near_4->coordinate_first.x = xyz4->x;
                            triangle_bucket_near_4->coordinate_first.y = xyz4->y;
                            triangle_bucket_near_4->coordinate_first.z = xyz4->z;
                            triangle_bucket_near_4->coordinate_second.x = engine_coordinate_2->x;
                            triangle_bucket_near_4->coordinate_second.y = engine_coordinate_2->y;
                            triangle_bucket_near_4->coordinate_second.z = engine_coordinate_2->z;

                            int z_ratio_2 = ((32 - engine_coordinate_3->z) << 8) / (engine_coordinate_2->z - engine_coordinate_3->z);

                            triangle_bucket_near_4->coordinate_third.x = engine_coordinate_3->x + ((z_ratio_2 * (engine_coordinate_2->x - engine_coordinate_3->x)) >> 8);
                            triangle_bucket_near_4->coordinate_third.y = engine_coordinate_3->y + ((z_ratio_2 * (engine_coordinate_2->y - engine_coordinate_3->y)) >> 8);
                            triangle_bucket_near_4->coordinate_third.z = 32;
                            perspective(&triangle_bucket_near_4->coordinate_third, &triangle_bucket_near_4->vertex_third);
                            triangle_bucket_near_4->vertex_third.U += (z_ratio_2 * (triangle_bucket_near_4->vertex_second.U - triangle_bucket_near_4->vertex_third.U)) >> 8;
                            triangle_bucket_near_4->vertex_third.V += (z_ratio_2 * (triangle_bucket_near_4->vertex_second.V - triangle_bucket_near_4->vertex_third.V)) >> 8;
                            triangle_bucket_near_4->vertex_third.S += (z_ratio_2 * (triangle_bucket_near_4->vertex_second.S - triangle_bucket_near_4->vertex_third.S)) >> 8;
                        }
                    }
                    else if (coordinate_3_z >= 32)
                    {
                        triangle_bucket_near_3 = (struct BucketKindPolygonNearFP *)getpoly;
                        getpoly += sizeof(struct BucketKindPolygonNearFP);
                        triangle_bucket_near_3->subtype = splittypes[16 * (engine_coordinate_3->clip_flags & 3) + 4 * (engine_coordinate_1->clip_flags & 3) + (engine_coordinate_2->clip_flags & 3)];
                        triangle_bucket_near_3->b.next = buckets[divided_z];
                        triangle_bucket_near_3->b.kind = QK_PolygonNearFP;
                        buckets[divided_z] = bucket_link(&triangle_bucket_near_3->b);
                        triangle_bucket_near_3->block = textr_idx;
                        triangle_bucket_near_3->ground = poly_ground; triangle_bucket_near_3->gx = poly_gx; triangle_bucket_near_3->gy = poly_gy; /* endless: ICE_SHADER edges */
                        triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x;
                        triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y;
                        triangle_bucket_near_1->coordinate_first.z = engine_coordinate_1->z;
                        triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x;
                        triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y;
                        triangle_bucket_near_1->coordinate_third.z = engine_coordinate_3->z;
                        memcpy(&triangle_bucket_near_3->vertex_second, &triangle_bucket_near_1->vertex_second, sizeof(triangle_bucket_near_3->vertex_second));
                        memcpy(&triangle_bucket_near_3->vertex_third, &triangle_bucket_near_1->vertex_third, sizeof(triangle_bucket_near_3->vertex_third));

                        int z_split_1 = ((32 - engine_coordinate_2->z) << 8) / (engine_coordinate_1->z - engine_coordinate_2->z);

                        triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x + ((z_split_1 * (engine_coordinate_1->x - engine_coordinate_2->x)) >> 8);
                        triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y + ((z_split_1 * (engine_coordinate_1->y - engine_coordinate_2->y)) >> 8);
                        triangle_bucket_near_1->coordinate_second.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_second, &triangle_bucket_near_1->vertex_second);
                        triangle_bucket_near_1->vertex_second.U += (z_split_1 * (triangle_bucket_near_1->vertex_first.U - triangle_bucket_near_1->vertex_second.U)) >> 8;
                        triangle_bucket_near_1->vertex_second.V += (z_split_1 * (triangle_bucket_near_1->vertex_first.V - triangle_bucket_near_1->vertex_second.V)) >> 8;

                        int light_base_1 = triangle_bucket_near_1->vertex_second.S;
                        int light_delta_2 = (z_split_1 * (triangle_bucket_near_1->vertex_first.S - light_base_1)) >> 8;

                        polypoint2 = &triangle_bucket_near_1->vertex_second;
                        xyz3 = &triangle_bucket_near_1->coordinate_second;
                        polypoint2->S = light_base_1 + light_delta_2;
                        memcpy(&triangle_bucket_near_3->vertex_first, polypoint2, sizeof(triangle_bucket_near_3->vertex_first));
                        triangle_bucket_near_3->coordinate_first.x = xyz3->x;
                        triangle_bucket_near_3->coordinate_first.y = xyz3->y;
                        triangle_bucket_near_3->coordinate_first.z = xyz3->z;
                        triangle_bucket_near_3->coordinate_third.x = engine_coordinate_3->x;
                        triangle_bucket_near_3->coordinate_third.y = engine_coordinate_3->y;
                        triangle_bucket_near_3->coordinate_third.z = engine_coordinate_3->z;

                        int z_ratio_3 = ((32 - engine_coordinate_2->z) << 8) / (engine_coordinate_3->z - engine_coordinate_2->z);

                        triangle_bucket_near_3->coordinate_second.x = engine_coordinate_2->x + ((z_ratio_3 * (engine_coordinate_3->x - engine_coordinate_2->x)) >> 8);
                        triangle_bucket_near_3->coordinate_second.y = engine_coordinate_2->y + ((z_ratio_3 * (engine_coordinate_3->y - engine_coordinate_2->y)) >> 8);
                        triangle_bucket_near_3->coordinate_second.z = 32;
                        perspective(&triangle_bucket_near_3->coordinate_second, &triangle_bucket_near_3->vertex_second);
                        triangle_bucket_near_3->vertex_second.U += (z_ratio_3 * (triangle_bucket_near_3->vertex_third.U - triangle_bucket_near_3->vertex_second.U)) >> 8;
                        triangle_bucket_near_3->vertex_second.V += (z_ratio_3 * (triangle_bucket_near_3->vertex_third.V - triangle_bucket_near_3->vertex_second.V)) >> 8;
                        triangle_bucket_near_3->vertex_second.S += (z_ratio_3 * (triangle_bucket_near_3->vertex_third.S - triangle_bucket_near_3->vertex_second.S)) >> 8;
                    }
                    else
                    {
                        int z_split_2 = ((32 - coordinate_2_z) << 8) / (coordinate_1_z - coordinate_2_z);

                        triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x + ((z_split_2 * (engine_coordinate_1->x - engine_coordinate_2->x)) >> 8);
                        triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y + ((z_split_2 * (engine_coordinate_1->y - engine_coordinate_2->y)) >> 8);
                        triangle_bucket_near_1->coordinate_second.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_second, &triangle_bucket_near_1->vertex_second);
                        triangle_bucket_near_1->vertex_second.U += (z_split_2 * (triangle_bucket_near_1->vertex_first.U - triangle_bucket_near_1->vertex_second.U)) >> 8;
                        triangle_bucket_near_1->vertex_second.V += (z_split_2 * (triangle_bucket_near_1->vertex_first.V - triangle_bucket_near_1->vertex_second.V)) >> 8;
                        triangle_bucket_near_1->vertex_second.S += (z_split_2 * (triangle_bucket_near_1->vertex_first.S - triangle_bucket_near_1->vertex_second.S)) >> 8;

                        int z_ratio_4 = ((32 - engine_coordinate_3->z) << 8) / (engine_coordinate_1->z - engine_coordinate_3->z);

                        triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x + ((z_ratio_4 * (engine_coordinate_1->x - engine_coordinate_3->x)) >> 8);
                        triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y + ((z_ratio_4 * (engine_coordinate_1->y - engine_coordinate_3->y)) >> 8);
                        triangle_bucket_near_1->coordinate_third.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_third, &triangle_bucket_near_1->vertex_third);
                        triangle_bucket_near_1->vertex_third.U += (z_ratio_4 * (triangle_bucket_near_1->vertex_first.U - triangle_bucket_near_1->vertex_third.U)) >> 8;
                        triangle_bucket_near_1->vertex_third.V += (z_ratio_4 * (triangle_bucket_near_1->vertex_first.V - triangle_bucket_near_1->vertex_third.V)) >> 8;

                        int light_base_2 = triangle_bucket_near_1->vertex_first.S;
                        int light_base_3 = triangle_bucket_near_1->vertex_third.S;

                        xyz2 = &triangle_bucket_near_1->coordinate_first;
                        triangle_bucket_near_1->vertex_third.S = light_base_3 + ((z_ratio_4 * (light_base_2 - light_base_3)) >> 8);
                        xyz2->x = engine_coordinate_1->x;
                        xyz2->y = engine_coordinate_1->y;
                        xyz2->z = engine_coordinate_1->z;
                    }
                }
                else if (engine_coordinate_2->z >= 32)
                {
                    if (engine_coordinate_3->z >= 32)
                    {
                        triangle_bucket_near_2 = (struct BucketKindPolygonNearFP *)getpoly;
                        getpoly += sizeof(struct BucketKindPolygonNearFP);
                        triangle_bucket_near_2->subtype = splittypes[16 * (engine_coordinate_3->clip_flags & 3) + 4 * (engine_coordinate_1->clip_flags & 3) + (engine_coordinate_2->clip_flags & 3)];
                        triangle_bucket_near_2->b.next = buckets[divided_z];
                        triangle_bucket_near_2->b.kind = QK_PolygonNearFP;
                        buckets[divided_z] = bucket_link(&triangle_bucket_near_2->b);
                        triangle_bucket_near_2->block = textr_idx;
                        triangle_bucket_near_2->ground = poly_ground; triangle_bucket_near_2->gx = poly_gx; triangle_bucket_near_2->gy = poly_gy; /* endless: ICE_SHADER edges */
                        triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x;
                        triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y;
                        triangle_bucket_near_1->coordinate_second.z = engine_coordinate_2->z;
                        triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x;
                        triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y;
                        triangle_bucket_near_1->coordinate_third.z = engine_coordinate_3->z;
                        memcpy(&triangle_bucket_near_2->vertex_first, &triangle_bucket_near_1->vertex_first, sizeof(triangle_bucket_near_2->vertex_first));
                        memcpy(&triangle_bucket_near_2->vertex_third, &triangle_bucket_near_1->vertex_third, sizeof(triangle_bucket_near_2->vertex_third));

                        int z_split_3 = ((32 - engine_coordinate_1->z) << 8) / (engine_coordinate_2->z - engine_coordinate_1->z);

                        triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x + ((z_split_3 * (engine_coordinate_2->x - engine_coordinate_1->x)) >> 8);
                        triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y + ((z_split_3 * (engine_coordinate_2->y - engine_coordinate_1->y)) >> 8);
                        triangle_bucket_near_1->coordinate_first.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_first, &triangle_bucket_near_1->vertex_first);
                        triangle_bucket_near_1->vertex_first.U += (z_split_3 * (triangle_bucket_near_1->vertex_second.U - triangle_bucket_near_1->vertex_first.U)) >> 8;
                        triangle_bucket_near_1->vertex_first.V += (z_split_3 * (triangle_bucket_near_1->vertex_second.V - triangle_bucket_near_1->vertex_first.V)) >> 8;

                        int light_base_4 = triangle_bucket_near_1->vertex_first.S;
                        int light_delta_3 = (z_split_3 * (triangle_bucket_near_1->vertex_second.S - light_base_4)) >> 8;

                        polypoint1 = &triangle_bucket_near_1->vertex_first;
                        xyz1 = &triangle_bucket_near_1->coordinate_first;
                        polypoint1->S = light_base_4 + light_delta_3;
                        memcpy(&triangle_bucket_near_2->vertex_second, polypoint1, sizeof(triangle_bucket_near_2->vertex_second));
                        triangle_bucket_near_2->coordinate_second.x = xyz1->x;
                        triangle_bucket_near_2->coordinate_second.y = xyz1->y;
                        triangle_bucket_near_2->coordinate_second.z = xyz1->z;
                        triangle_bucket_near_2->coordinate_third.x = engine_coordinate_3->x;
                        triangle_bucket_near_2->coordinate_third.y = engine_coordinate_3->y;
                        triangle_bucket_near_2->coordinate_third.z = engine_coordinate_3->z;

                        int z_ratio_5 = ((32 - engine_coordinate_1->z) << 8) / (engine_coordinate_3->z - engine_coordinate_1->z);

                        triangle_bucket_near_2->coordinate_first.x = engine_coordinate_1->x + ((z_ratio_5 * (engine_coordinate_3->x - engine_coordinate_1->x)) >> 8);
                        triangle_bucket_near_2->coordinate_first.y = engine_coordinate_1->y + ((z_ratio_5 * (engine_coordinate_3->y - engine_coordinate_1->y)) >> 8);
                        triangle_bucket_near_2->coordinate_first.z = 32;
                        perspective(&triangle_bucket_near_2->coordinate_first, &triangle_bucket_near_2->vertex_first);
                        triangle_bucket_near_2->vertex_first.U += (z_ratio_5 * (triangle_bucket_near_2->vertex_third.U - triangle_bucket_near_2->vertex_first.U)) >> 8;
                        triangle_bucket_near_2->vertex_first.V += (z_ratio_5 * (triangle_bucket_near_2->vertex_third.V - triangle_bucket_near_2->vertex_first.V)) >> 8;
                        triangle_bucket_near_2->vertex_first.S += (z_ratio_5 * (triangle_bucket_near_2->vertex_third.S - triangle_bucket_near_2->vertex_first.S)) >> 8;
                    }
                    else
                    {
                        triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x;
                        triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y;
                        triangle_bucket_near_1->coordinate_second.z = engine_coordinate_2->z;

                        int z_split_4 = ((32 - engine_coordinate_1->z) << 8) / (engine_coordinate_2->z - engine_coordinate_1->z);

                        triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x + ((z_split_4 * (engine_coordinate_2->x - engine_coordinate_1->x)) >> 8);
                        triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y + ((z_split_4 * (engine_coordinate_2->y - engine_coordinate_1->y)) >> 8);
                        triangle_bucket_near_1->coordinate_first.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_first, &triangle_bucket_near_1->vertex_first);
                        triangle_bucket_near_1->vertex_first.U += (z_split_4 * (triangle_bucket_near_1->vertex_second.U - triangle_bucket_near_1->vertex_first.U)) >> 8;
                        triangle_bucket_near_1->vertex_first.V += (z_split_4 * (triangle_bucket_near_1->vertex_second.V - triangle_bucket_near_1->vertex_first.V)) >> 8;
                        triangle_bucket_near_1->vertex_first.S += (z_split_4 * (triangle_bucket_near_1->vertex_second.S - triangle_bucket_near_1->vertex_first.S)) >> 8;

                        int z_ratio_6 = ((32 - engine_coordinate_3->z) << 8) / (engine_coordinate_2->z - engine_coordinate_3->z);

                        triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x + ((z_ratio_6 * (engine_coordinate_2->x - engine_coordinate_3->x)) >> 8);
                        triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y + ((z_ratio_6 * (engine_coordinate_2->y - engine_coordinate_3->y)) >> 8);
                        triangle_bucket_near_1->coordinate_third.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_third, &triangle_bucket_near_1->vertex_third);
                        triangle_bucket_near_1->vertex_third.U += (z_ratio_6 * (triangle_bucket_near_1->vertex_second.U - triangle_bucket_near_1->vertex_third.U)) >> 8;
                        triangle_bucket_near_1->vertex_third.V += (z_ratio_6 * (triangle_bucket_near_1->vertex_second.V - triangle_bucket_near_1->vertex_third.V)) >> 8;
                        triangle_bucket_near_1->vertex_third.S += (z_ratio_6 * (triangle_bucket_near_1->vertex_second.S - triangle_bucket_near_1->vertex_third.S)) >> 8;
                    }
                }
                else
                {
                    triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x;
                    triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y;
                    triangle_bucket_near_1->coordinate_third.z = engine_coordinate_3->z;

                    int z_ratio_7 = ((32 - engine_coordinate_1->z) << 8) / (engine_coordinate_3->z - engine_coordinate_1->z);

                    triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x + ((z_ratio_7 * (engine_coordinate_3->x - engine_coordinate_1->x)) >> 8);
                    triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y + ((z_ratio_7 * (engine_coordinate_3->y - engine_coordinate_1->y)) >> 8);
                    triangle_bucket_near_1->coordinate_first.z = 32;
                    perspective(&triangle_bucket_near_1->coordinate_first, &triangle_bucket_near_1->vertex_first);
                    triangle_bucket_near_1->vertex_first.U += (z_ratio_7 * (triangle_bucket_near_1->vertex_third.U - triangle_bucket_near_1->vertex_first.U)) >> 8;
                    triangle_bucket_near_1->vertex_first.V += (z_ratio_7 * (triangle_bucket_near_1->vertex_third.V - triangle_bucket_near_1->vertex_first.V)) >> 8;
                    triangle_bucket_near_1->vertex_first.S += (z_ratio_7 * (triangle_bucket_near_1->vertex_third.S - triangle_bucket_near_1->vertex_first.S)) >> 8;

                    int z_ratio_8 = ((32 - engine_coordinate_2->z) << 8) / (engine_coordinate_3->z - engine_coordinate_2->z);

                    triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x + ((z_ratio_8 * (engine_coordinate_3->x - engine_coordinate_2->x)) >> 8);
                    triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y + ((z_ratio_8 * (engine_coordinate_3->y - engine_coordinate_2->y)) >> 8);
                    triangle_bucket_near_1->coordinate_second.z = 32;
                    perspective(&triangle_bucket_near_1->coordinate_second, &triangle_bucket_near_1->vertex_second);
                    triangle_bucket_near_1->vertex_second.U += (z_ratio_8 * (triangle_bucket_near_1->vertex_third.U - triangle_bucket_near_1->vertex_second.U)) >> 8;
                    triangle_bucket_near_1->vertex_second.V += (z_ratio_8 * (triangle_bucket_near_1->vertex_third.V - triangle_bucket_near_1->vertex_second.V)) >> 8;
                    triangle_bucket_near_1->vertex_second.S += (z_ratio_8 * (triangle_bucket_near_1->vertex_third.S - triangle_bucket_near_1->vertex_second.S)) >> 8;
                }
            }
            else
            {
                triangle_bucket_far = (struct BucketKindPolygonStandard *)getpoly;
                getpoly += sizeof(struct BucketKindPolygonStandard);
                triangle_bucket_far->b.next = buckets[divided_z];
                triangle_bucket_far->b.kind = QK_PolygonStandard;
                buckets[divided_z] = bucket_link(&triangle_bucket_far->b);

                triangle_bucket_far->block = textr_idx;
                triangle_bucket_far->world_known = 0;

                triangle_bucket_far->ground = poly_ground; triangle_bucket_far->gx = poly_gx; triangle_bucket_far->gy = poly_gy; /* endless: ICE_SHADER edges */
                triangle_bucket_far->vertex_first.X = engine_coordinate_1->view_width;
                triangle_bucket_far->vertex_first.Y = engine_coordinate_1->view_height;
                triangle_bucket_far->vertex_first.U = texture_scroll.x.val;
                triangle_bucket_far->vertex_first.V = texture_scroll.y.val;

                int coordinate_1_lightness = engine_coordinate_1->shade_intensity;
                int coordinate_1_distance = engine_coordinate_1->render_distance;

                if (argument5 >= 0)
                    coordinate_1_lightness = (coordinate_1_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_far_1;
                if (coordinate_1_distance <= fade_min)
                {
                    apply_lighting_to_triangle_far_1 = coordinate_1_lightness << 8;
                }
                else if (coordinate_1_distance < fade_max)
                {
                    apply_lighting_to_triangle_far_1 = coordinate_1_lightness * (fade_scaler - coordinate_1_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_far_1 = 0x8000;
                }

                triangle_bucket_far->vertex_first.S = apply_lighting_to_triangle_far_1;
                triangle_bucket_far->vertex_second.X = engine_coordinate_2->view_width;
                triangle_bucket_far->vertex_second.Y = engine_coordinate_2->view_height;
                triangle_bucket_far->vertex_second.U = 0x1FFFFF + texture_scroll.x.val;
                triangle_bucket_far->vertex_second.V = texture_scroll.y.val;

                int coordinate_2_lightness = engine_coordinate_2->shade_intensity;
                int coordinate_2_distance = engine_coordinate_2->render_distance;

                if (argument5 >= 0)
                    coordinate_2_lightness = (coordinate_2_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_far_2;
                if (coordinate_2_distance <= fade_min)
                {
                    apply_lighting_to_triangle_far_2 = coordinate_2_lightness << 8;
                }
                else if (coordinate_2_distance < fade_max)
                {
                    apply_lighting_to_triangle_far_2 = coordinate_2_lightness * (fade_scaler - coordinate_2_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_far_2 = 0x8000;
                }

                triangle_bucket_far->vertex_second.S = apply_lighting_to_triangle_far_2;
                triangle_bucket_far->vertex_third.X = engine_coordinate_3->view_width;
                triangle_bucket_far->vertex_third.Y = engine_coordinate_3->view_height;
                triangle_bucket_far->vertex_third.U = 0x1FFFFF + texture_scroll.x.val;
                triangle_bucket_far->vertex_third.V = 0x1FFFFF + texture_scroll.y.val;

                int coordinate_3_lightness = engine_coordinate_3->shade_intensity;
                int coordinate_3_distance = engine_coordinate_3->render_distance;

                if (argument5 >= 0)
                    coordinate_3_lightness = (coordinate_3_lightness * (3 * argument5 + 81920)) >> 17;

                if (coordinate_3_distance <= fade_min)
                {
                    triangle_bucket_far->vertex_third.S = coordinate_3_lightness << 8;
                }
                else if (coordinate_3_distance < fade_max)
                {
                    triangle_bucket_far->vertex_third.S = coordinate_3_lightness * (fade_scaler - coordinate_3_distance) / fade_range + 0x8000;
                }
                else
                {
                    triangle_bucket_far->vertex_third.S = 0x8000;
                }
            }
        }
    }
}

static void do_a_trig_gourad_bl(struct EngineCoord *engine_coordinate_1, struct EngineCoord *engine_coordinate_2, struct EngineCoord *engine_coordinate_3, short argument4, long argument5)
{
    struct BucketKindPolygonNearFP *triangle_bucket_near_1;
    struct BucketKindPolygonNearFP *triangle_bucket_near_2;
    struct BucketKindPolygonNearFP *triangle_bucket_near_3;
    struct BucketKindPolygonNearFP *triangle_bucket_near_4;
    struct BucketKindPolygonStandard *triangle_bucket_far;
    struct PolyPoint *polypoint1;
    struct PolyPoint *polypoint2;
    struct PolyPoint *polypoint3;
    struct XYZ *xyz1;
    struct XYZ *xyz2;
    struct XYZ *xyz3;
    struct XYZ *xyz4;
    struct XYZ *xyz5;
    struct XYZ *xyz6;
    short coordinate_1_frustum = engine_coordinate_1->clip_flags;
    short coordinate_2_frustum = engine_coordinate_2->clip_flags;
    short coordinate_3_frustum = engine_coordinate_3->clip_flags;

    if (((unsigned short)coordinate_2_frustum & (unsigned short)(coordinate_3_frustum & coordinate_1_frustum) & 0x1F8) == 0 && (engine_coordinate_2->view_width - engine_coordinate_1->view_width) * (engine_coordinate_3->view_height - engine_coordinate_2->view_height) + (engine_coordinate_3->view_width - engine_coordinate_2->view_width) * (engine_coordinate_1->view_height - engine_coordinate_2->view_height) > 0)
    {
        int choose_smallest_z = engine_coordinate_1->z;
        if (choose_smallest_z < engine_coordinate_2->z)
            choose_smallest_z = engine_coordinate_2->z;
        if (choose_smallest_z < engine_coordinate_3->z)
            choose_smallest_z = engine_coordinate_3->z;
        int divided_z = choose_smallest_z / 16;
        if (getpoly < poly_pool_end)
        {
            if ((((uint8_t)coordinate_1_frustum | (uint8_t)(coordinate_3_frustum | coordinate_2_frustum)) & 3) != 0)
            {
                triangle_bucket_near_1 = (struct BucketKindPolygonNearFP *)getpoly;
                getpoly += sizeof(struct BucketKindPolygonNearFP);
                triangle_bucket_near_1->subtype = splittypes[16 * (engine_coordinate_3->clip_flags & 3) + 4 * (engine_coordinate_1->clip_flags & 3) + (engine_coordinate_2->clip_flags & 3)];
                triangle_bucket_near_1->b.next = buckets[divided_z];
                triangle_bucket_near_1->b.kind = QK_PolygonNearFP;
                buckets[divided_z] = bucket_link(&triangle_bucket_near_1->b);
                triangle_bucket_near_1->block = argument4;
                triangle_bucket_near_1->ground = poly_ground; triangle_bucket_near_1->gx = poly_gx; triangle_bucket_near_1->gy = poly_gy; /* endless: ICE_SHADER edges */

                triangle_bucket_near_1->vertex_first.X = engine_coordinate_1->view_width;
                triangle_bucket_near_1->vertex_first.Y = engine_coordinate_1->view_height;
                triangle_bucket_near_1->vertex_first.U = 0x1FFFFF + texture_scroll.x.val;
                triangle_bucket_near_1->vertex_first.V = 0x1FFFFF + texture_scroll.y.val;

                int coordinate_1_lightness = engine_coordinate_1->shade_intensity;
                int coordinate_1_distance = engine_coordinate_1->render_distance;

                if (argument5 >= 0)
                    coordinate_1_lightness = (coordinate_1_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_nearby_1;
                if (coordinate_1_distance <= fade_min)
                {
                    apply_lighting_to_triangle_nearby_1 = coordinate_1_lightness << 8;
                }
                else if (coordinate_1_distance < fade_max)
                {
                    apply_lighting_to_triangle_nearby_1 = coordinate_1_lightness * (fade_scaler - coordinate_1_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_nearby_1 = 0x8000;
                }

                triangle_bucket_near_1->vertex_first.S = apply_lighting_to_triangle_nearby_1;
                triangle_bucket_near_1->vertex_second.X = engine_coordinate_2->view_width;
                triangle_bucket_near_1->vertex_second.Y = engine_coordinate_2->view_height;
                triangle_bucket_near_1->vertex_second.U = texture_scroll.x.val;
                triangle_bucket_near_1->vertex_second.V = 0x1FFFFF + texture_scroll.y.val;

                int coordinate_2_lightness = engine_coordinate_2->shade_intensity;
                int coordinate_2_distance = engine_coordinate_2->render_distance;

                if (argument5 >= 0)
                    coordinate_2_lightness = (coordinate_2_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_nearby_2;
                if (coordinate_2_distance <= fade_min)
                {
                    apply_lighting_to_triangle_nearby_2 = coordinate_2_lightness << 8;
                }
                else if (coordinate_2_distance < fade_max)
                {
                    apply_lighting_to_triangle_nearby_2 = coordinate_2_lightness * (fade_scaler - coordinate_2_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_nearby_2 = 0x8000;
                }

                triangle_bucket_near_1->vertex_second.S = apply_lighting_to_triangle_nearby_2;
                triangle_bucket_near_1->vertex_third.X = engine_coordinate_3->view_width;
                triangle_bucket_near_1->vertex_third.Y = engine_coordinate_3->view_height;
                triangle_bucket_near_1->vertex_third.U = texture_scroll.x.val;
                triangle_bucket_near_1->vertex_third.V = texture_scroll.y.val;

                int coordinate_3_lightness = engine_coordinate_3->shade_intensity;
                int coordinate_3_distance = engine_coordinate_3->render_distance;

                if (argument5 >= 0)
                    coordinate_3_lightness = (coordinate_3_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_nearby_3;
                if (coordinate_3_distance <= fade_min)
                {
                    apply_lighting_to_triangle_nearby_3 = coordinate_3_lightness << 8;
                }
                else if (coordinate_3_distance < fade_max)
                {
                    apply_lighting_to_triangle_nearby_3 = coordinate_3_lightness * (fade_scaler - coordinate_3_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_nearby_3 = 0x8000;
                }

                triangle_bucket_near_1->vertex_third.S = apply_lighting_to_triangle_nearby_3;

                int coordinate_1_z = engine_coordinate_1->z;
                if (coordinate_1_z >= 32)
                {
                    int coordinate_2_z = engine_coordinate_2->z;
                    int coordinate_3_z = engine_coordinate_3->z;
                    if (coordinate_2_z >= 32)
                    {
                        if (coordinate_3_z >= 32)
                        {
                            triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x;
                            triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y;
                            triangle_bucket_near_1->coordinate_first.z = engine_coordinate_1->z;
                            xyz5 = &triangle_bucket_near_1->coordinate_second;
                            triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x;
                            xyz6 = &triangle_bucket_near_1->coordinate_third;
                            xyz5->y = engine_coordinate_2->y;
                            xyz5->z = engine_coordinate_2->z;
                            xyz6->x = engine_coordinate_3->x;
                            xyz6->y = engine_coordinate_3->y;
                            xyz6->z = engine_coordinate_3->z;
                        }
                        else
                        {
                            triangle_bucket_near_4 = (struct BucketKindPolygonNearFP *)getpoly;
                            getpoly += sizeof(struct BucketKindPolygonNearFP);
                            triangle_bucket_near_4->subtype = splittypes[16 * (engine_coordinate_3->clip_flags & 3) + 4 * (engine_coordinate_1->clip_flags & 3) + (engine_coordinate_2->clip_flags & 3)];
                            triangle_bucket_near_4->b.next = buckets[divided_z];
                            triangle_bucket_near_4->b.kind = QK_PolygonNearFP;
                            buckets[divided_z] = bucket_link(&triangle_bucket_near_4->b);
                            triangle_bucket_near_4->block = argument4;
                            triangle_bucket_near_4->ground = poly_ground; triangle_bucket_near_4->gx = poly_gx; triangle_bucket_near_4->gy = poly_gy; /* endless: ICE_SHADER edges */
                            triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x;
                            triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y;
                            triangle_bucket_near_1->coordinate_first.z = engine_coordinate_1->z;
                            triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x;
                            triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y;
                            triangle_bucket_near_1->coordinate_second.z = engine_coordinate_2->z;
                            memcpy(&triangle_bucket_near_4->vertex_third, &triangle_bucket_near_1->vertex_third, sizeof(triangle_bucket_near_4->vertex_third));
                            memcpy(&triangle_bucket_near_4->vertex_second, &triangle_bucket_near_1->vertex_second, sizeof(triangle_bucket_near_4->vertex_second));

                            int z_ratio_1 = ((32 - engine_coordinate_3->z) << 8) / (engine_coordinate_1->z - engine_coordinate_3->z);

                            triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x + ((z_ratio_1 * (engine_coordinate_1->x - engine_coordinate_3->x)) >> 8);
                            triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y + ((z_ratio_1 * (engine_coordinate_1->y - engine_coordinate_3->y)) >> 8);
                            triangle_bucket_near_1->coordinate_third.z = 32;
                            perspective(&triangle_bucket_near_1->coordinate_third, &triangle_bucket_near_1->vertex_third);
                            triangle_bucket_near_1->vertex_third.U += (z_ratio_1 * (triangle_bucket_near_1->vertex_first.U - triangle_bucket_near_1->vertex_third.U)) >> 8;
                            triangle_bucket_near_1->vertex_third.V += (z_ratio_1 * (triangle_bucket_near_1->vertex_first.V - triangle_bucket_near_1->vertex_third.V)) >> 8;

                            int light_factor_1 = triangle_bucket_near_1->vertex_third.S;
                            int light_delta_1 = (z_ratio_1 * (triangle_bucket_near_1->vertex_first.S - light_factor_1)) >> 8;

                            polypoint3 = &triangle_bucket_near_1->vertex_third;
                            xyz4 = &triangle_bucket_near_1->coordinate_third;
                            polypoint3->S = light_factor_1 + light_delta_1;
                            memcpy(&triangle_bucket_near_4->vertex_first, polypoint3, sizeof(triangle_bucket_near_4->vertex_first));
                            triangle_bucket_near_4->coordinate_first.x = xyz4->x;
                            triangle_bucket_near_4->coordinate_first.y = xyz4->y;
                            triangle_bucket_near_4->coordinate_first.z = xyz4->z;
                            triangle_bucket_near_4->coordinate_second.x = engine_coordinate_2->x;
                            triangle_bucket_near_4->coordinate_second.y = engine_coordinate_2->y;
                            triangle_bucket_near_4->coordinate_second.z = engine_coordinate_2->z;

                            int z_ratio_2 = ((32 - engine_coordinate_3->z) << 8) / (engine_coordinate_2->z - engine_coordinate_3->z);

                            triangle_bucket_near_4->coordinate_third.x = engine_coordinate_3->x + ((z_ratio_2 * (engine_coordinate_2->x - engine_coordinate_3->x)) >> 8);
                            triangle_bucket_near_4->coordinate_third.y = engine_coordinate_3->y + ((z_ratio_2 * (engine_coordinate_2->y - engine_coordinate_3->y)) >> 8);
                            triangle_bucket_near_4->coordinate_third.z = 32;
                            perspective(&triangle_bucket_near_4->coordinate_third, &triangle_bucket_near_4->vertex_third);
                            triangle_bucket_near_4->vertex_third.U += (z_ratio_2 * (triangle_bucket_near_4->vertex_second.U - triangle_bucket_near_4->vertex_third.U)) >> 8;
                            triangle_bucket_near_4->vertex_third.V += (z_ratio_2 * (triangle_bucket_near_4->vertex_second.V - triangle_bucket_near_4->vertex_third.V)) >> 8;
                            triangle_bucket_near_4->vertex_third.S += (z_ratio_2 * (triangle_bucket_near_4->vertex_second.S - triangle_bucket_near_4->vertex_third.S)) >> 8;
                        }
                    }
                    else if (coordinate_3_z >= 32)
                    {
                        triangle_bucket_near_3 = (struct BucketKindPolygonNearFP *)getpoly;
                        getpoly += sizeof(struct BucketKindPolygonNearFP);
                        triangle_bucket_near_3->subtype = splittypes[16 * (engine_coordinate_3->clip_flags & 3) + 4 * (engine_coordinate_1->clip_flags & 3) + (engine_coordinate_2->clip_flags & 3)];
                        triangle_bucket_near_3->b.next = buckets[divided_z];
                        triangle_bucket_near_3->b.kind = QK_PolygonNearFP;
                        buckets[divided_z] = bucket_link(&triangle_bucket_near_3->b);
                        triangle_bucket_near_3->block = argument4;
                        triangle_bucket_near_3->ground = poly_ground; triangle_bucket_near_3->gx = poly_gx; triangle_bucket_near_3->gy = poly_gy; /* endless: ICE_SHADER edges */
                        triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x;
                        triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y;
                        triangle_bucket_near_1->coordinate_first.z = engine_coordinate_1->z;
                        triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x;
                        triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y;
                        triangle_bucket_near_1->coordinate_third.z = engine_coordinate_3->z;
                        memcpy(&triangle_bucket_near_3->vertex_second, &triangle_bucket_near_1->vertex_second, sizeof(triangle_bucket_near_3->vertex_second));
                        memcpy(&triangle_bucket_near_3->vertex_third, &triangle_bucket_near_1->vertex_third, sizeof(triangle_bucket_near_3->vertex_third));

                        int z_split_1 = ((32 - engine_coordinate_2->z) << 8) / (engine_coordinate_1->z - engine_coordinate_2->z);

                        triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x + ((z_split_1 * (engine_coordinate_1->x - engine_coordinate_2->x)) >> 8);
                        triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y + ((z_split_1 * (engine_coordinate_1->y - engine_coordinate_2->y)) >> 8);
                        triangle_bucket_near_1->coordinate_second.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_second, &triangle_bucket_near_1->vertex_second);
                        triangle_bucket_near_1->vertex_second.U += (z_split_1 * (triangle_bucket_near_1->vertex_first.U - triangle_bucket_near_1->vertex_second.U)) >> 8;
                        triangle_bucket_near_1->vertex_second.V += (z_split_1 * (triangle_bucket_near_1->vertex_first.V - triangle_bucket_near_1->vertex_second.V)) >> 8;

                        int light_base_1 = triangle_bucket_near_1->vertex_second.S;
                        int light_delta_2 = (z_split_1 * (triangle_bucket_near_1->vertex_first.S - light_base_1)) >> 8;

                        polypoint2 = &triangle_bucket_near_1->vertex_second;
                        xyz3 = &triangle_bucket_near_1->coordinate_second;
                        polypoint2->S = light_base_1 + light_delta_2;
                        memcpy(&triangle_bucket_near_3->vertex_first, polypoint2, sizeof(triangle_bucket_near_3->vertex_first));
                        triangle_bucket_near_3->coordinate_first.x = xyz3->x;
                        triangle_bucket_near_3->coordinate_first.y = xyz3->y;
                        triangle_bucket_near_3->coordinate_first.z = xyz3->z;
                        triangle_bucket_near_3->coordinate_third.x = engine_coordinate_3->x;
                        triangle_bucket_near_3->coordinate_third.y = engine_coordinate_3->y;
                        triangle_bucket_near_3->coordinate_third.z = engine_coordinate_3->z;

                        int z_ratio_3 = ((32 - engine_coordinate_2->z) << 8) / (engine_coordinate_3->z - engine_coordinate_2->z);

                        triangle_bucket_near_3->coordinate_second.x = engine_coordinate_2->x + ((z_ratio_3 * (engine_coordinate_3->x - engine_coordinate_2->x)) >> 8);
                        triangle_bucket_near_3->coordinate_second.y = engine_coordinate_2->y + ((z_ratio_3 * (engine_coordinate_3->y - engine_coordinate_2->y)) >> 8);
                        triangle_bucket_near_3->coordinate_second.z = 32;
                        perspective(&triangle_bucket_near_3->coordinate_second, &triangle_bucket_near_3->vertex_second);
                        triangle_bucket_near_3->vertex_second.U += (z_ratio_3 * (triangle_bucket_near_3->vertex_third.U - triangle_bucket_near_3->vertex_second.U)) >> 8;
                        triangle_bucket_near_3->vertex_second.V += (z_ratio_3 * (triangle_bucket_near_3->vertex_third.V - triangle_bucket_near_3->vertex_second.V)) >> 8;
                        triangle_bucket_near_3->vertex_second.S += (z_ratio_3 * (triangle_bucket_near_3->vertex_third.S - triangle_bucket_near_3->vertex_second.S)) >> 8;
                    }
                    else
                    {
                        int z_split_2 = ((32 - coordinate_2_z) << 8) / (coordinate_1_z - coordinate_2_z);

                        triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x + ((z_split_2 * (engine_coordinate_1->x - engine_coordinate_2->x)) >> 8);
                        triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y + ((z_split_2 * (engine_coordinate_1->y - engine_coordinate_2->y)) >> 8);
                        triangle_bucket_near_1->coordinate_second.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_second, &triangle_bucket_near_1->vertex_second);
                        triangle_bucket_near_1->vertex_second.U += (z_split_2 * (triangle_bucket_near_1->vertex_first.U - triangle_bucket_near_1->vertex_second.U)) >> 8;
                        triangle_bucket_near_1->vertex_second.V += (z_split_2 * (triangle_bucket_near_1->vertex_first.V - triangle_bucket_near_1->vertex_second.V)) >> 8;
                        triangle_bucket_near_1->vertex_second.S += (z_split_2 * (triangle_bucket_near_1->vertex_first.S - triangle_bucket_near_1->vertex_second.S)) >> 8;

                        int z_ratio_4 = ((32 - engine_coordinate_3->z) << 8) / (engine_coordinate_1->z - engine_coordinate_3->z);

                        triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x + ((z_ratio_4 * (engine_coordinate_1->x - engine_coordinate_3->x)) >> 8);
                        triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y + ((z_ratio_4 * (engine_coordinate_1->y - engine_coordinate_3->y)) >> 8);
                        triangle_bucket_near_1->coordinate_third.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_third, &triangle_bucket_near_1->vertex_third);
                        triangle_bucket_near_1->vertex_third.U += (z_ratio_4 * (triangle_bucket_near_1->vertex_first.U - triangle_bucket_near_1->vertex_third.U)) >> 8;
                        triangle_bucket_near_1->vertex_third.V += (z_ratio_4 * (triangle_bucket_near_1->vertex_first.V - triangle_bucket_near_1->vertex_third.V)) >> 8;

                        int light_base_2 = triangle_bucket_near_1->vertex_first.S;
                        int light_base_3 = triangle_bucket_near_1->vertex_third.S;

                        xyz2 = &triangle_bucket_near_1->coordinate_first;
                        triangle_bucket_near_1->vertex_third.S = light_base_3 + ((z_ratio_4 * (light_base_2 - light_base_3)) >> 8);
                        xyz2->x = engine_coordinate_1->x;
                        xyz2->y = engine_coordinate_1->y;
                        xyz2->z = engine_coordinate_1->z;
                    }
                }
                else if (engine_coordinate_2->z >= 32)
                {
                    if (engine_coordinate_3->z >= 32)
                    {
                        triangle_bucket_near_2 = (struct BucketKindPolygonNearFP *)getpoly;
                        getpoly += sizeof(struct BucketKindPolygonNearFP);
                        triangle_bucket_near_2->subtype = splittypes[16 * (engine_coordinate_3->clip_flags & 3) + 4 * (engine_coordinate_1->clip_flags & 3) + (engine_coordinate_2->clip_flags & 3)];
                        triangle_bucket_near_2->b.next = buckets[divided_z];
                        triangle_bucket_near_2->b.kind = QK_PolygonNearFP;
                        buckets[divided_z] = bucket_link(&triangle_bucket_near_2->b);
                        triangle_bucket_near_2->block = argument4;
                        triangle_bucket_near_2->ground = poly_ground; triangle_bucket_near_2->gx = poly_gx; triangle_bucket_near_2->gy = poly_gy; /* endless: ICE_SHADER edges */
                        triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x;
                        triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y;
                        triangle_bucket_near_1->coordinate_second.z = engine_coordinate_2->z;
                        triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x;
                        triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y;
                        triangle_bucket_near_1->coordinate_third.z = engine_coordinate_3->z;
                        memcpy(&triangle_bucket_near_2->vertex_first, &triangle_bucket_near_1->vertex_first, sizeof(triangle_bucket_near_2->vertex_first));
                        memcpy(&triangle_bucket_near_2->vertex_third, &triangle_bucket_near_1->vertex_third, sizeof(triangle_bucket_near_2->vertex_third));

                        int z_split_3 = ((32 - engine_coordinate_1->z) << 8) / (engine_coordinate_2->z - engine_coordinate_1->z);

                        triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x + ((z_split_3 * (engine_coordinate_2->x - engine_coordinate_1->x)) >> 8);
                        triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y + ((z_split_3 * (engine_coordinate_2->y - engine_coordinate_1->y)) >> 8);
                        triangle_bucket_near_1->coordinate_first.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_first, &triangle_bucket_near_1->vertex_first);
                        triangle_bucket_near_1->vertex_first.U += (z_split_3 * (triangle_bucket_near_1->vertex_second.U - triangle_bucket_near_1->vertex_first.U)) >> 8;
                        triangle_bucket_near_1->vertex_first.V += (z_split_3 * (triangle_bucket_near_1->vertex_second.V - triangle_bucket_near_1->vertex_first.V)) >> 8;

                        int light_base_4 = triangle_bucket_near_1->vertex_first.S;
                        int light_delta_3 = (z_split_3 * (triangle_bucket_near_1->vertex_second.S - light_base_4)) >> 8;

                        polypoint1 = &triangle_bucket_near_1->vertex_first;
                        xyz1 = &triangle_bucket_near_1->coordinate_first;
                        polypoint1->S = light_base_4 + light_delta_3;
                        memcpy(&triangle_bucket_near_2->vertex_second, polypoint1, sizeof(triangle_bucket_near_2->vertex_second));
                        triangle_bucket_near_2->coordinate_second.x = xyz1->x;
                        triangle_bucket_near_2->coordinate_second.y = xyz1->y;
                        triangle_bucket_near_2->coordinate_second.z = xyz1->z;
                        triangle_bucket_near_2->coordinate_third.x = engine_coordinate_3->x;
                        triangle_bucket_near_2->coordinate_third.y = engine_coordinate_3->y;
                        triangle_bucket_near_2->coordinate_third.z = engine_coordinate_3->z;

                        int z_ratio_5 = ((32 - engine_coordinate_1->z) << 8) / (engine_coordinate_3->z - engine_coordinate_1->z);

                        triangle_bucket_near_2->coordinate_first.x = engine_coordinate_1->x + ((z_ratio_5 * (engine_coordinate_3->x - engine_coordinate_1->x)) >> 8);
                        triangle_bucket_near_2->coordinate_first.y = engine_coordinate_1->y + ((z_ratio_5 * (engine_coordinate_3->y - engine_coordinate_1->y)) >> 8);
                        triangle_bucket_near_2->coordinate_first.z = 32;
                        perspective(&triangle_bucket_near_2->coordinate_first, &triangle_bucket_near_2->vertex_first);
                        triangle_bucket_near_2->vertex_first.U += (z_ratio_5 * (triangle_bucket_near_2->vertex_third.U - triangle_bucket_near_2->vertex_first.U)) >> 8;
                        triangle_bucket_near_2->vertex_first.V += (z_ratio_5 * (triangle_bucket_near_2->vertex_third.V - triangle_bucket_near_2->vertex_first.V)) >> 8;
                        triangle_bucket_near_2->vertex_first.S += (z_ratio_5 * (triangle_bucket_near_2->vertex_third.S - triangle_bucket_near_2->vertex_first.S)) >> 8;
                    }
                    else
                    {
                        triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x;
                        triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y;
                        triangle_bucket_near_1->coordinate_second.z = engine_coordinate_2->z;

                        int z_split_4 = ((32 - engine_coordinate_1->z) << 8) / (engine_coordinate_2->z - engine_coordinate_1->z);

                        triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x + ((z_split_4 * (engine_coordinate_2->x - engine_coordinate_1->x)) >> 8);
                        triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y + ((z_split_4 * (engine_coordinate_2->y - engine_coordinate_1->y)) >> 8);
                        triangle_bucket_near_1->coordinate_first.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_first, &triangle_bucket_near_1->vertex_first);
                        triangle_bucket_near_1->vertex_first.U += (z_split_4 * (triangle_bucket_near_1->vertex_second.U - triangle_bucket_near_1->vertex_first.U)) >> 8;
                        triangle_bucket_near_1->vertex_first.V += (z_split_4 * (triangle_bucket_near_1->vertex_second.V - triangle_bucket_near_1->vertex_first.V)) >> 8;
                        triangle_bucket_near_1->vertex_first.S += (z_split_4 * (triangle_bucket_near_1->vertex_second.S - triangle_bucket_near_1->vertex_first.S)) >> 8;

                        int z_ratio_6 = ((32 - engine_coordinate_3->z) << 8) / (engine_coordinate_2->z - engine_coordinate_3->z);

                        triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x + ((z_ratio_6 * (engine_coordinate_2->x - engine_coordinate_3->x)) >> 8);
                        triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y + ((z_ratio_6 * (engine_coordinate_2->y - engine_coordinate_3->y)) >> 8);
                        triangle_bucket_near_1->coordinate_third.z = 32;
                        perspective(&triangle_bucket_near_1->coordinate_third, &triangle_bucket_near_1->vertex_third);
                        triangle_bucket_near_1->vertex_third.U += (z_ratio_6 * (triangle_bucket_near_1->vertex_second.U - triangle_bucket_near_1->vertex_third.U)) >> 8;
                        triangle_bucket_near_1->vertex_third.V += (z_ratio_6 * (triangle_bucket_near_1->vertex_second.V - triangle_bucket_near_1->vertex_third.V)) >> 8;
                        triangle_bucket_near_1->vertex_third.S += (z_ratio_6 * (triangle_bucket_near_1->vertex_second.S - triangle_bucket_near_1->vertex_third.S)) >> 8;
                    }
                }
                else
                {
                    triangle_bucket_near_1->coordinate_third.x = engine_coordinate_3->x;
                    triangle_bucket_near_1->coordinate_third.y = engine_coordinate_3->y;
                    triangle_bucket_near_1->coordinate_third.z = engine_coordinate_3->z;

                    int z_ratio_7 = ((32 - engine_coordinate_1->z) << 8) / (engine_coordinate_3->z - engine_coordinate_1->z);

                    triangle_bucket_near_1->coordinate_first.x = engine_coordinate_1->x + ((z_ratio_7 * (engine_coordinate_3->x - engine_coordinate_1->x)) >> 8);
                    triangle_bucket_near_1->coordinate_first.y = engine_coordinate_1->y + ((z_ratio_7 * (engine_coordinate_3->y - engine_coordinate_1->y)) >> 8);
                    triangle_bucket_near_1->coordinate_first.z = 32;
                    perspective(&triangle_bucket_near_1->coordinate_first, &triangle_bucket_near_1->vertex_first);
                    triangle_bucket_near_1->vertex_first.U += (z_ratio_7 * (triangle_bucket_near_1->vertex_third.U - triangle_bucket_near_1->vertex_first.U)) >> 8;
                    triangle_bucket_near_1->vertex_first.V += (z_ratio_7 * (triangle_bucket_near_1->vertex_third.V - triangle_bucket_near_1->vertex_first.V)) >> 8;
                    triangle_bucket_near_1->vertex_first.S += (z_ratio_7 * (triangle_bucket_near_1->vertex_third.S - triangle_bucket_near_1->vertex_first.S)) >> 8;

                    int z_ratio_8 = ((32 - engine_coordinate_2->z) << 8) / (engine_coordinate_3->z - engine_coordinate_2->z);

                    triangle_bucket_near_1->coordinate_second.x = engine_coordinate_2->x + ((z_ratio_8 * (engine_coordinate_3->x - engine_coordinate_2->x)) >> 8);
                    triangle_bucket_near_1->coordinate_second.y = engine_coordinate_2->y + ((z_ratio_8 * (engine_coordinate_3->y - engine_coordinate_2->y)) >> 8);
                    triangle_bucket_near_1->coordinate_second.z = 32;
                    perspective(&triangle_bucket_near_1->coordinate_second, &triangle_bucket_near_1->vertex_second);
                    triangle_bucket_near_1->vertex_second.U += (z_ratio_8 * (triangle_bucket_near_1->vertex_third.U - triangle_bucket_near_1->vertex_second.U)) >> 8;
                    triangle_bucket_near_1->vertex_second.V += (z_ratio_8 * (triangle_bucket_near_1->vertex_third.V - triangle_bucket_near_1->vertex_second.V)) >> 8;
                    triangle_bucket_near_1->vertex_second.S += (z_ratio_8 * (triangle_bucket_near_1->vertex_third.S - triangle_bucket_near_1->vertex_second.S)) >> 8;
                }
            }
            else
            {
                triangle_bucket_far = (struct BucketKindPolygonStandard *)getpoly;
                getpoly += sizeof(struct BucketKindPolygonStandard);
                triangle_bucket_far->b.next = buckets[divided_z];
                triangle_bucket_far->b.kind = QK_PolygonStandard;
                buckets[divided_z] = bucket_link(&triangle_bucket_far->b);
                triangle_bucket_far->block = argument4;
                triangle_bucket_far->world_known = 0;
                triangle_bucket_far->ground = poly_ground; triangle_bucket_far->gx = poly_gx; triangle_bucket_far->gy = poly_gy; /* endless: ICE_SHADER edges */

                triangle_bucket_far->vertex_first.X = engine_coordinate_1->view_width;
                triangle_bucket_far->vertex_first.Y = engine_coordinate_1->view_height;
                triangle_bucket_far->vertex_first.U = 0x1FFFFF + texture_scroll.x.val;
                triangle_bucket_far->vertex_first.V = 0x1FFFFF + texture_scroll.y.val;

                int coordinate_1_lightness = engine_coordinate_1->shade_intensity;
                int coordinate_1_distance = engine_coordinate_1->render_distance;

                if (argument5 >= 0)
                    coordinate_1_lightness = (coordinate_1_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_far_1;
                if (coordinate_1_distance <= fade_min)
                {
                    apply_lighting_to_triangle_far_1 = coordinate_1_lightness << 8;
                }
                else if (coordinate_1_distance < fade_max)
                {
                    apply_lighting_to_triangle_far_1 = coordinate_1_lightness * (fade_scaler - coordinate_1_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_far_1 = 0x8000;
                }

                triangle_bucket_far->vertex_first.S = apply_lighting_to_triangle_far_1;
                triangle_bucket_far->vertex_second.X = engine_coordinate_2->view_width;
                triangle_bucket_far->vertex_second.Y = engine_coordinate_2->view_height;
                triangle_bucket_far->vertex_second.U = texture_scroll.x.val;
                triangle_bucket_far->vertex_second.V = 0x1FFFFF + texture_scroll.y.val;

                int coordinate_2_lightness = engine_coordinate_2->shade_intensity;
                int coordinate_2_distance = engine_coordinate_2->render_distance;

                if (argument5 >= 0)
                    coordinate_2_lightness = (coordinate_2_lightness * (3 * argument5 + 81920)) >> 17;

                int apply_lighting_to_triangle_far_2;
                if (coordinate_2_distance <= fade_min)
                {
                    apply_lighting_to_triangle_far_2 = coordinate_2_lightness << 8;
                }
                else if (coordinate_2_distance < fade_max)
                {
                    apply_lighting_to_triangle_far_2 = coordinate_2_lightness * (fade_scaler - coordinate_2_distance) / fade_range + 0x8000;
                }
                else
                {
                    apply_lighting_to_triangle_far_2 = 0x8000;
                }

                triangle_bucket_far->vertex_second.S = apply_lighting_to_triangle_far_2;
                triangle_bucket_far->vertex_third.X = engine_coordinate_3->view_width;
                triangle_bucket_far->vertex_third.Y = engine_coordinate_3->view_height;
                triangle_bucket_far->vertex_third.U = texture_scroll.x.val;
                triangle_bucket_far->vertex_third.V = texture_scroll.y.val;

                int coordinate_3_lightness = engine_coordinate_3->shade_intensity;
                int coordinate_3_distance = engine_coordinate_3->render_distance;

                if (argument5 >= 0)
                    coordinate_3_lightness = (coordinate_3_lightness * (3 * argument5 + 81920)) >> 17;

                if (coordinate_3_distance <= fade_min)
                {
                    triangle_bucket_far->vertex_third.S = coordinate_3_lightness << 8;
                }
                else if (coordinate_3_distance < fade_max)
                {
                    triangle_bucket_far->vertex_third.S = coordinate_3_lightness * (fade_scaler - coordinate_3_distance) / fade_range + 0x8000;
                }
                else
                {
                    triangle_bucket_far->vertex_third.S = 0x8000;
                }
            }
        }
    }
}

static TbBool add_light_to_nearest_list(struct NearestLights* nlgt, int32_t * nlgt_dist, const struct Light* lgt, long dist)
{
    int i;
    for (i = settings.video_shadows-1; i > 0; i--)
    {
        nlgt_dist[i] = nlgt_dist[i-1];
        nlgt->coord[i] = nlgt->coord[i-1];
    }
    nlgt_dist[0] = dist;
    nlgt->coord[0] = lgt->mappos;
    return true;
}

static void find_closest_lights_on_list(struct NearestLights *nlgt, int32_t *nlgt_dist, const struct Coord3d *pos, ThingIndex list_start_idx)
{
    long i;
    unsigned long k;
    if (settings.video_shadows < 1)
        return;
    i = list_start_idx;
    k = 0;
    while (i > 0)
    {
        struct Light *lgt;
        lgt = &game.lish.lights[i];
        i = lgt->next_in_list;
        // Per-light code
        if ((lgt->flags & LgtF_Allocated) != 0)
        {
            long dist;
            dist = get_chessboard_distance(pos, &lgt->mappos);
            if ((dist < 2560) && (nlgt_dist[settings.video_shadows-1] > dist)
                && (pos->x.val != lgt->mappos.x.val) && (pos->y.val != lgt->mappos.y.val))
            {
                add_light_to_nearest_list(nlgt, nlgt_dist, lgt, dist);
            }
        }
        // Per-light code ends
        k++;
        if (k > LIGHTS_COUNT)
        {
            ERRORLOG("Infinite loop detected when sweeping lights list");
            break;
        }
    }
}

static long find_closest_lights(const struct Coord3d* pos, struct NearestLights* nlgt)
{
    long count;
    int32_t nlgt_dist[SHADOW_SOURCES_MAX_COUNT];
    long i;
    for (i = 0; i < SHADOW_SOURCES_MAX_COUNT; i++) {
        nlgt_dist[i] = INT32_MAX;
    }
    i = game.thing_lists[TngList_StaticLights].index;
    find_closest_lights_on_list(nlgt, nlgt_dist, pos, i);
    i = game.thing_lists[TngList_DynamLights].index;
    find_closest_lights_on_list(nlgt, nlgt_dist, pos, i);
    count = 0;
    for (i = 0; i < SHADOW_SOURCES_MAX_COUNT; i++) {
        if (nlgt_dist[i] == INT32_MAX)
            break;
        count++;
    }
    return count;
}

/* Keep the original list order, including equal-distance ties. A 16x16
 * subtile region needs only lights within the 2560-unit shadow radius of
 * its bounds. Dense regions fall back to the original traversal. */
static long iso_nearest_lights(const struct Coord3d *pos, struct NearestLights *out)
{
    if (!erc_active || !iso_lights || pos->x.val < 0 || pos->y.val < 0 || settings.video_shadows < 1)
        return find_closest_lights(pos, out);
    const int x = pos->x.val / 4096, y = pos->y.val / 4096;
    struct ShadowRegion *region = &shadow_regions[(x & 7) + ((y & 7) << 3)];
    if (region->x != x || region->y != y)
    {
        region->x = x;
        region->y = y;
        region->count = 0;
        if (iso_lights == 2) ++light_builds;
        const int lists[] = {TngList_StaticLights, TngList_DynamLights};
        for (int li = 0; li < 2 && region->count >= 0; ++li)
        {
            long i = game.thing_lists[lists[li]].index;
            for (unsigned n = 0; i > 0; ++n)
            {
                if (i >= LIGHTS_COUNT || n >= LIGHTS_COUNT) { region->count = -1; break; }
                const struct Light *lgt = &game.lish.lights[i];
                const int64_t dx = (int64_t)lgt->mappos.x.val - x * 4096;
                const int64_t dy = (int64_t)lgt->mappos.y.val - y * 4096;
                if ((lgt->flags & LgtF_Allocated) && dx > -2560 && dx < 4096 + 2560 &&
                    dy > -2560 && dy < 4096 + 2560)
                {
                    if (region->count == 128) { region->count = -1; break; }
                    region->ids[region->count++] = (unsigned short)i;
                }
                i = lgt->next_in_list;
            }
        }
    }
    if (region->count < 0)
    {
        if (iso_lights == 2) ++light_fallbacks;
        return find_closest_lights(pos, out);
    }
    int32_t distances[SHADOW_SOURCES_MAX_COUNT];
    for (int n = 0; n < SHADOW_SOURCES_MAX_COUNT; ++n) distances[n] = INT32_MAX;
    for (int n = 0; n < region->count; ++n)
    {
        const struct Light *lgt = &game.lish.lights[region->ids[n]];
        const long dist = get_chessboard_distance(pos, &lgt->mappos);
        if (dist < 2560 && distances[settings.video_shadows-1] > dist &&
            pos->x.val != lgt->mappos.x.val && pos->y.val != lgt->mappos.y.val)
            add_light_to_nearest_list(out, distances, lgt, dist);
    }
    int count = 0;
    while (count < SHADOW_SOURCES_MAX_COUNT && distances[count] != INT32_MAX) ++count;
    if (iso_lights == 2)
    {
        struct NearestLights reference = {0};
        ++light_tests;
        if (find_closest_lights(pos, &reference) != count ||
            memcmp(out->coord, reference.coord, sizeof(reference.coord[0]) * count) != 0)
            ERRORLOG("Shadow light order DIFFERENT");
    }
    return count;
}

static long find_fade_S(struct EngineCoord *ecor)
{
    if (ecor->render_distance <= fade_min) {
        return ecor->shade_intensity << 8;
    }
    else if (ecor->render_distance >= fade_max) {
        return 32768;
    } else {
        return ecor->shade_intensity * (fade_scaler - ecor->render_distance) / fade_range + 32768;
    }
}

static void create_shadows(struct Thing *thing, struct EngineCoord *ecor, struct Coord3d *pos)
{
    unsigned short animation_sprite;
    unsigned char current_frame;
    short mv_angle;
    short sh_angle;
    short sprite_angle;
    long dist_sq;
    struct EngineCoord ecor1;
    struct EngineCoord ecor2;
    struct EngineCoord ecor3;
    struct EngineCoord ecor4;

    animation_sprite = get_render_animation_sprite(world_display_thing_sprite(thing));
    current_frame = thing->current_frame;
    struct KeeperSprite *spr = keepersprite_array(animation_sprite);
    if (spr == NULL) {
        return;
    }

    mv_angle = thing->move_angle_xy;
    sh_angle = get_angle_xy_to(pos, &thing->mappos);
    sprite_angle = (mv_angle - sh_angle) & ANGLE_MASK;
    dist_sq = (get_2d_distance_squared(&thing->mappos, pos) >> 17) + 16;
    if (dist_sq < 16) {
        dist_sq = 16;
    }
    else if (dist_sq > 31) {
        dist_sq = 31;
    }
    short dim_ow;
    short dim_oh;
    short dim_th;
    short dim_tw;
    get_keepsprite_unscaled_dimensions(animation_sprite, sprite_angle, current_frame, &dim_ow, &dim_oh, &dim_tw, &dim_th);
    if (dim_ow <= 0 || dim_oh <= 0 || dim_ow > 256 || dim_oh > 256)
    {
        WARNLOG("[md10 crash investigation] Invalid shadow dimensions dim_ow=%d dim_oh=%d for thing %d (anim=%d frame=%d)",
                dim_ow, dim_oh, thing->index, animation_sprite, current_frame);
        return;
    }
    {
        int sh_angle_sin = LbSinL(sh_angle);
        int sh_angle_cos = LbCosL(sh_angle);

        int base_y2 = 8 * (6 - dim_oh - dim_th + spr->shadow_offset);
        int base_z2 = 8 * dim_tw;
        int base_th = 8 * (dim_th - 4 * dist_sq) + 560;
        int base_tw = 8 * (dim_tw + dim_ow);

        int base_x = ecor->x;
        int base_y = ecor->y;
        int base_z = ecor->z;

        // near and far are measured from origin of thing
        int near_x = base_y2 * sh_angle_sin;
        int near_y = base_y2 * sh_angle_cos;

        int left_x = base_z2 * sh_angle_cos;
        int left_y = base_z2 * sh_angle_sin;
        int far_x = base_th * sh_angle_sin;
        int far_y = base_th * sh_angle_cos;
        int right_x = base_tw * sh_angle_cos;
        int right_y = base_tw * sh_angle_sin;

        // near/left
        ecor1.x = base_x + FROM_FIXED(left_x - near_x);
        ecor1.y = base_y;
        ecor1.z = base_z - FROM_FIXED(left_y + near_y);

        // far/left
        ecor2.x = base_x + FROM_FIXED(left_x - far_x);
        ecor2.y = base_y;
        ecor2.z = base_z - FROM_FIXED(left_y + far_y);

        // far/right
        ecor3.x = base_x + FROM_FIXED(right_x - far_x);
        ecor3.y = base_y;
        ecor3.z = base_z - FROM_FIXED(right_y + far_y);

        // near/right
        ecor4.x = base_x + FROM_FIXED(right_x - near_x);
        ecor4.y = base_y;
        ecor4.z = base_z - FROM_FIXED(right_y + near_y);
    }

    rotpers(&ecor1, &camera_matrix);
    rotpers(&ecor2, &camera_matrix);
    rotpers(&ecor3, &camera_matrix);
    rotpers(&ecor4, &camera_matrix);

    int min_cor_z = min(min(ecor1.z,ecor2.z),min(ecor3.z,ecor4.z));
    int shadow_bckt_idx;
    struct BucketKindCreatureShadow *kspr = (struct BucketKindCreatureShadow *)get_bucket_item(min_cor_z, QK_CreatureShadow, sizeof(struct BucketKindCreatureShadow), &shadow_bckt_idx);
    if (kspr == NULL)
        return;
    kspr->bucket_idx = shadow_bckt_idx;
    kspr->color_value = 0;

    kspr->vertex_first.X = ecor1.view_width;
    kspr->vertex_first.Y = ecor1.view_height;
    kspr->vertex_first.U = 0;
    kspr->vertex_first.V = TO_FIXED(dim_oh - 1);
    kspr->vertex_first.S = find_fade_S(&ecor1);

    kspr->vertex_second.X = ecor2.view_width;
    kspr->vertex_second.Y = ecor2.view_height;
    kspr->vertex_second.U = 0;
    kspr->vertex_second.V = 0;
    kspr->vertex_second.S = find_fade_S(&ecor2);

    kspr->vertex_third.X = ecor3.view_width;
    kspr->vertex_third.Y = ecor3.view_height;
    kspr->vertex_third.U = TO_FIXED(dim_ow - 1);
    kspr->vertex_third.V = 0;
    kspr->vertex_third.S = find_fade_S(&ecor3);

    kspr->vertex_fourth.X = ecor4.view_width;
    kspr->vertex_fourth.Y = ecor4.view_height;
    kspr->vertex_fourth.U = TO_FIXED(dim_ow - 1);
    kspr->vertex_fourth.V = TO_FIXED(dim_oh - 1);
    kspr->vertex_fourth.S = find_fade_S(&ecor4);

    // overall
    kspr->vertex_first.S = dist_sq;
    kspr->angle = sprite_angle;
    kspr->anim_sprite = animation_sprite;
    kspr->current_frame = current_frame;
}

// Creature status flower above head in isometric view
static TbBool dm_heart_bar(const struct Thing *t)
{
    return t->class_id == TCls_Object && t->health > 0 && thing_is_dungeon_heart(t)
        && t->owner != game.neutral_player_num && dm_match_active();
}

static TbBool objective_flower(const struct Thing *t)
{
    return (t->flags & TAF_ShObjective) && t->class_id == TCls_Object && t->health > 0 &&
           t->valuable.gold_stored > 0 && !(t->flags & TAF_ShSealed);
}

static void add_draw_status_box(struct Thing *thing, struct EngineCoord *ecor)
{
    if (game.lion_scene) return;
    struct EngineCoord coord = *ecor;
    if (thing_is_creature(thing))
    {
        const struct CreatureModelConfig* crconf = creature_stats_get_from_thing(thing);
        struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
        short offset = thing->clipbox_size_z + crconf->status_offset;
        offset += (offset * game.conf.crtr_conf.exp.size_increase_on_exp * creature_size_exp_level(cctrl->exp_level)) / 100;
        coord.y += offset;
    }
    else if (objective_flower(thing) || dm_heart_bar(thing))
        coord.y += thing->clipbox_size_z + 256;
    else if (undead_eye(thing))
        coord.y += 1024; /* the flower clears the crown of the tall eye sprite */
    rotpers(&coord, &camera_matrix);

    int z_val = coord.z;
    if (!lens_mode)
        z_val = BUCKETS_STEP; // should get into bucket 1

    struct BucketKindCreatureStatus* poly = (struct BucketKindCreatureStatus*)get_bucket_item(z_val, QK_CreatureStatus, sizeof(struct BucketKindCreatureStatus), NULL);
    if (poly == NULL)
        return;

    poly->thing = thing;
    poly->x = coord.view_width;
    poly->y = coord.view_height;
    poly->z = coord.z;
}

static TbBool forest_tall_at_feet(const struct Thing *thing)
{
    if (!thing_is_creature(thing) || !RendererCreatureMeshesAvailable() || lens_mode>2 ||
        abs(thing->mappos.z.val-thing->floor_height)>96) return false;
    int sx=coord_slab(thing->mappos.x.val), sy=coord_slab(thing->mappos.y.val);
    if (slab_coords_invalid(sx,sy) || (*slab_ext_ptr(get_slab_number(sx,sy))&31)!=15 ||
        get_slabmap_block(sx,sy)->kind!=SlbT_PATH || forest_cover(sx,sy)!=2) return false;
    return object_model_named("forest_sward_tall")!=NULL;
}

static TbBool forest_under_canopy(const struct Thing *thing)
{
    // Match the Troll's standing box, independent of animation frame.
    static int troll_height=0;
    if (troll_height==0)
        troll_height=creature_stats_get(get_id(creature_desc,"TROLL"))->size_z;
    return thing->clipbox_size_z<=troll_height;
}

static unsigned short remap_slab_face(long stl_x, long stl_y, unsigned short tex_id, TbBool top)
{
    texture_scroll = (struct Coord2d){0};
    int set;
    if (erc_active)
        set = erc_get(stl_x, stl_y)->tex_set;
    else
    {
        long slb_x = subtile_slab(stl_x);
        long slb_y = subtile_slab(stl_y);
        set = (*slab_ext_ptr(get_slab_number(slb_x,slb_y))) & 0x1F;
    }
    /* Replace only the steel leaf. Leave the lintel and team cloth to the
     * standard owner-cube remapper on BOTH faces. Each native lift course
     * has four texture phases, 12 columns by three rows (tmapb015). */
    if (!top && tex_id>=467 && tex_id<=475 && world_mode_active())
    {
        const struct Thing *door = get_door_for_position(stl_x,stl_y);
        const int bay = thing_exists(door) ? eclipse_door_bay(door) : 0;
        if (bay && eclipse_gate_texture_ready())
        {
            const int tile = tex_id-467;
            const int col = tile%3;
            const int phase = (door->door.closing_counter%256)/64;
            return ECLIPSE_GATE_SET*TEXTURE_BLOCKS_COUNT + TEX_B_START_POINT
                + 36*phase + 12*(tile/3) + 3*(bay-1) + col;
        }
    }
    /* The nine Temple water faces retain their sacrifice logic. Draw the
     * animated Blackglass water only on an Undead player's pool. */
    if ((tex_id == 545 || (tex_id >= 569 && tex_id <= 577)) && bloody_pool_at(stl_x, stl_y))
    {
        set = BLOODY_POOL_SET;
        tex_id = 545;
    }
    if (set==15 && world_mode_active() && world_gen_version()>=WG_FOREST_VERSION)
    {
        unsigned idx=forest_noise(stl_x,stl_y)&63;
        if (tex_id>=27 && tex_id<=31)
        {
            tex_id=forest_cover(subtile_slab(stl_x),subtile_slab(stl_y)) ?
                1464+idx : 1100+(stl_x&7)+8*(stl_y&7);
        }
        else if (tex_id>=2 && tex_id<=13)
        {
            // The same dirt indices can occur on the sides and the cap.
            // On top keep the cube's own texture in the slab's original biome pack.
            if (top)
                set=*slab_ext_initial_ptr(get_slab_number(subtile_slab(stl_x),subtile_slab(stl_y))) & 31;
            else
                tex_id=1300+idx;
        }
        else if (tex_id==206 || tex_id==207) tex_id=1400+idx;
    }
    texture_set_ensure(set);   /* Endless Keeper: sets load the first time they are drawn */
    return tex_id + set * TEXTURE_BLOCKS_COUNT;
}

unsigned short engine_remap_texture_blocks(long stl_x, long stl_y, unsigned short tex_id)
{
    return remap_slab_face(stl_x,stl_y,tex_id,false);
}

static int32_t get_abyss_liquid_scroll(const struct CubeConfigStats *texturing)
{
    float scroll = 0;
    if (flag_is_set(texturing->properties_flags, CPF_IsLava)) {
        scroll += render_abyss_lava_scroll;
    }
    if (flag_is_set(texturing->properties_flags, CPF_IsWater)) {
        scroll += render_abyss_water_scroll;
    }
    return TO_FIXED((int32_t)scroll);
}

static unsigned short engine_remap_top_texture_blocks(MapSubtlCoord stl_x, MapSubtlCoord stl_y, unsigned short texture)
{
    const struct CubeConfigStats *texturing = get_display_cube_stats(game.top_cube[texture], stl_x, stl_y);
    texture = remap_slab_face(stl_x, stl_y, texture, true);
    int32_t offset = get_abyss_liquid_scroll(texturing);
    if (offset == 0) {
        return texture;
    }
    // The whole slab scrolls one way, toward the abyss slabs around it, so its
    // subtiles stay joined. Diagonal abyss only counts when no side touches one.
    MapSlabCoord slb_x = subtile_slab(stl_x);
    MapSlabCoord slb_y = subtile_slab(stl_y);
    TbBool touches_abyss = false;
    int32_t flow_x = 0;
    int32_t flow_y = 0;
    for (int32_t side = 0; side < AROUND_EIGHT_LENGTH && (side < 4 || !touches_abyss); side++) {
        const struct Around *direction = &my_around_eight[(2 * side + side / 4) & 7];
        MapSlabCoord adjacent_slb_x = slb_x + direction->delta_x;
        MapSlabCoord adjacent_slb_y = slb_y + direction->delta_y;
        if (side >= 4 && (!slab_is_liquid(adjacent_slb_x, slb_y) || !slab_is_liquid(slb_x, adjacent_slb_y))) {
            continue;
        }
        MapSubtlCoord adjacent_x = slab_subtile_center(adjacent_slb_x);
        MapSubtlCoord adjacent_y = slab_subtile_center(adjacent_slb_y);
        struct Map *adjacent_map = get_map_block_at(adjacent_x, adjacent_y);
        if (!map_block_revealed(adjacent_map, my_player_number) || !map_block_has_rendered_abyss(adjacent_map, adjacent_x, adjacent_y)) {
            continue;
        }
        touches_abyss = true;
        flow_x += direction->delta_x;
        flow_y += direction->delta_y;
    }
    texture_scroll.x.val = -max(-1, min(1, flow_x)) * offset;
    texture_scroll.y.val = -max(-1, min(1, flow_y)) * offset;
    return texture;
}

static unsigned short engine_remap_abyss_wall_texture_blocks(MapSubtlCoord stl_x, MapSubtlCoord stl_y, int32_t cube, int32_t side)
{
    const struct CubeConfigStats *texturing = get_display_cube_stats(cube, stl_x, stl_y);
    unsigned short texture = floor_to_ceiling_map[0];
    if (any_flag_is_set(texturing->properties_flags, CPF_IsLava | CPF_IsWater)) {
        texture = texturing->texture_id[side];
    } else if (strncmp(texturing->code_name, "ICE", 3) == 0) {
        /* Endless Keeper: an Ice slab is ice all the way down, so the pit walls under it are ice too (the user,
           2026-12-05: "The Ice walls show the dirt texture instead of Ice"); ICE_SHADER draws them fixed to the world */
        texture = texturing->texture_id[side];
    }
    texture = engine_remap_texture_blocks(stl_x, stl_y, texture);
    texture_scroll.y.val = -get_abyss_liquid_scroll(texturing);
    return texture;
}

static void draw_abyss(const struct Column *colmn, const struct Map *mapblk, struct EngineCol *bec, struct EngineCol *fec, MapSubtlCoord stl_x, MapSubtlCoord stl_y);
static void draw_plan_door_cubes(MapSubtlCoord stl_x, MapSubtlCoord stl_y, const struct Column *real, struct EngineCol *bec, struct EngineCol *fec, TbBool persp);
/* Endless Keeper (depth effects, 2026-12-04): the dungeon view's corners know where they are in the world (set in
 * fill_in_points_isometric/_cluedo: x/y from the camera's subtile, render_distance = height), and the polygons made from
 * them carry it to the renderer, which draws the walls' true depth for the depth-based effects (DEPTH_SHADOWS).
 * engine_poly_world is 1 while the dungeon view's columns are drawn. */
static unsigned char engine_poly_world = 0;
static void engine_poly_world_set(struct BucketKindPolygonStandard *poly, const struct EngineCoord *ec1,
                                  const struct EngineCoord *ec2, const struct EngineCoord *ec3)
{
    poly->world_known = engine_poly_world;
    if (!engine_poly_world)
        return;
    const struct EngineCoord *ec[3] = { ec1, ec2, ec3 };
    for (int i = 0; i < 3; i++)
    {
        poly->world[i][0] = ec[i]->x;
        poly->world[i][1] = ec[i]->y;
        poly->world[i][2] = ec[i]->render_distance;
    }
}

static TbBool project_unclipped(struct Coord3d *pos, int32_t *x, int32_t *y);
#include "world_vault_render.inc"
static inline unsigned short perspective_mask(MapSubtlCoord x, MapSubtlCoord y, const struct Column *fog)
{
    const struct EngineCell *cell = erc_get(x,y);
    return (cell->revealed ? cell->col : fog)->solidmask;
}

static void do_a_plane_of_engine_columns_perspective(long stl_x, long stl_y, long plane_start, long plane_end)
{
    struct Column *blank_colmn;
    struct Column *colmn;
    struct Map *mapblk;
    unsigned short textr_idx;
    unsigned short height_bit;
    long fepos;
    long bepos;
    long ecpos;
    long clip_start;
    long clip_end;
    struct CubeConfigStats *texturing;
    unsigned short *cubenum_ptr;
    long i;
    long n;
    if ((stl_y <= 0) || (stl_y >= game.map_subtiles_y))
        return;
    clip_start = plane_start;
    if (stl_x + plane_start < 1)
        clip_start = 1 - stl_x;
    clip_end = plane_end;
    if (stl_x + plane_end > game.map_subtiles_x)
        clip_end = game.map_subtiles_x - stl_x;
    struct EngineCol *bec;
    struct EngineCol *fec;
    bec = &back_ec[clip_start + MINMAX_ALMOST_HALF];
    fec = &front_ec[clip_start + MINMAX_ALMOST_HALF];
    blank_colmn = get_column(game.unrevealed_column_idx);
    MapSubtlCoord center_x = clip_start + stl_x;
    for (i = clip_end-clip_start; i > 0; i--)
    {
        const struct EngineCell *cell = erc_get(center_x, stl_y);
        mapblk = cell->blk;
        colmn = blank_colmn;
        if (cell->revealed)
        {
            if (cell->tex_set == 15) forest_at(center_x, stl_y);
            n = get_mapwho_thing_index(mapblk);
            if (n != 0)
                do_map_who(n);
            colmn = get_map_column(mapblk);
            colmn = world_plan_door_shown_column(center_x, stl_y, colmn); /* endless: a door plan's door see-through */
        }
        /* Only the centre can substitute a moving archive or a door
         * plan. Neighbours use their real columns, or fog when unseen. */
        const unsigned short solidmsk_center = colmn->solidmask;
        const unsigned short solidmsk_top = perspective_mask(center_x, stl_y-1, blank_colmn);
        const unsigned short solidmsk_bottom = perspective_mask(center_x, stl_y+1, blank_colmn);
        const unsigned short solidmsk_left = perspective_mask(center_x-1, stl_y, blank_colmn);
        const unsigned short solidmsk_right = perspective_mask(center_x+1, stl_y, blank_colmn);
        struct EngineCol copy[4], *original_b=bec,*original_f=fec;
        if (vv_moving && colmn!=blank_colmn)
        {
            float lift=vault_raise(center_x,stl_y);
            if (lift>0) {
                int top=floor_height_table[solidmsk_center];
                vault_displace(copy,bec,top,lift);
                vault_displace(copy+2,fec,top,lift);
                bec=copy; fec=copy+2;
            }
        }
        bepos = 0;
        fepos = 0;
        cubenum_ptr = &colmn->cubes[0];
        height_bit = 1;
        while (height_bit <= solidmsk_center)
        {
            texturing = get_display_cube_stats(*cubenum_ptr, center_x, stl_y);
            if ((solidmsk_center & height_bit) != 0)
            {
              if ((solidmsk_top & height_bit) == 0)
              {

                  textr_idx = engine_remap_texture_blocks(center_x, stl_y, texturing->texture_id[sideoris[0].back_texture_index]);
                  if (textr_idx>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_idx<15*TEXTURE_BLOCKS_COUNT+1364) textr_idx=15*TEXTURE_BLOCKS_COUNT+1300+((textr_idx-15*TEXTURE_BLOCKS_COUNT-1300+17*bepos)&63);
                  do_a_trig_gourad_tr(&bec[1].cors[bepos+1], &bec[0].cors[bepos+1], &bec[0].cors[bepos],   textr_idx, normal_shade_back);
                  do_a_trig_gourad_bl(&bec[0].cors[bepos],   &bec[1].cors[bepos],   &bec[1].cors[bepos+1], textr_idx, normal_shade_back);
              }
              if ((solidmsk_bottom & height_bit) == 0)
              {
                  textr_idx = engine_remap_texture_blocks(center_x, stl_y, texturing->texture_id[sideoris[0].front_texture_index]);
                  if (textr_idx>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_idx<15*TEXTURE_BLOCKS_COUNT+1364) textr_idx=15*TEXTURE_BLOCKS_COUNT+1300+((textr_idx-15*TEXTURE_BLOCKS_COUNT-1300+17*bepos)&63);
                  do_a_trig_gourad_tr(&fec[0].cors[fepos+1], &fec[1].cors[fepos+1], &fec[1].cors[fepos],   textr_idx, normal_shade_front);
                  do_a_trig_gourad_bl(&fec[1].cors[fepos],   &fec[0].cors[fepos],   &fec[0].cors[fepos+1], textr_idx, normal_shade_front);
              }
              if ((solidmsk_left & height_bit) == 0)
              {
                  textr_idx = engine_remap_texture_blocks(center_x, stl_y, texturing->texture_id[sideoris[0].bottom_texture_index]);
                  if (textr_idx>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_idx<15*TEXTURE_BLOCKS_COUNT+1364) textr_idx=15*TEXTURE_BLOCKS_COUNT+1300+((textr_idx-15*TEXTURE_BLOCKS_COUNT-1300+17*bepos)&63);
                  do_a_trig_gourad_tr(&bec[0].cors[bepos+1], &fec[0].cors[fepos+1], &fec[0].cors[fepos],   textr_idx, normal_shade_left);
                  do_a_trig_gourad_bl(&fec[0].cors[fepos],   &bec[0].cors[bepos],   &bec[0].cors[bepos+1], textr_idx, normal_shade_left);
              }
              if ((solidmsk_right & height_bit) == 0)
              {
                  textr_idx = engine_remap_texture_blocks(center_x, stl_y, texturing->texture_id[sideoris[0].top_texture_index]);
                  if (textr_idx>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_idx<15*TEXTURE_BLOCKS_COUNT+1364) textr_idx=15*TEXTURE_BLOCKS_COUNT+1300+((textr_idx-15*TEXTURE_BLOCKS_COUNT-1300+17*bepos)&63);
                  do_a_trig_gourad_tr(&fec[1].cors[fepos+1], &bec[1].cors[bepos+1], &bec[1].cors[bepos],   textr_idx, normal_shade_right);
                  do_a_trig_gourad_bl(&bec[1].cors[bepos],   &fec[1].cors[fepos],   &fec[1].cors[fepos+1], textr_idx, normal_shade_right);
              }
            }
            bepos++; fepos++;
            cubenum_ptr++;
            height_bit = height_bit << 1;
        }
        TbBool abyss = cube_is_abyss(game.top_cube[colmn->floor_texture]);
        draw_abyss(colmn, mapblk, bec, fec, center_x, stl_y);
        if (colmn != blank_colmn && cell->is_door) /* (an open door's blocks lose the door flag: the slab tells) */
            draw_plan_door_cubes(center_x, stl_y, colmn, bec, fec, true); /* endless: a door plan */

        ecpos = floor_height_table[solidmsk_center];
        if (ecpos > 0)
        {
            cubenum_ptr = &colmn->cubes[ecpos-1];
            texturing = get_display_cube_stats(*cubenum_ptr, center_x, stl_y);
            textr_idx = engine_remap_top_texture_blocks(center_x, stl_y, texturing->texture_id[4]);
            const int shade = ecpos == 1 && gel_shadow(center_x, stl_y) ? 0 : -1;
            poly_ground_at(center_x, stl_y, (ecpos == 1)); /* endless: ICE_SHADER edges */
            do_a_trig_gourad_tr(&bec[0].cors[ecpos], &bec[1].cors[ecpos], &fec[1].cors[ecpos], textr_idx, shade);
            do_a_trig_gourad_bl(&fec[1].cors[ecpos], &fec[0].cors[ecpos], &bec[0].cors[ecpos], textr_idx, shade);
            poly_ground = 0;
        } else if (!abyss) {
            textr_idx = engine_remap_top_texture_blocks(center_x, stl_y, colmn->floor_texture);
            do_a_trig_gourad_tr(&bec[0].cors[ecpos], &bec[1].cors[ecpos], &fec[1].cors[ecpos], textr_idx, -1);
            do_a_trig_gourad_bl(&fec[1].cors[ecpos], &fec[0].cors[ecpos], &bec[0].cors[ecpos], textr_idx, -1);
        }
        // For tiles which have solid columns at top, draw them
        ecpos = lintel_top_height[solidmsk_center];
        if (ecpos > 0)
        {
            cubenum_ptr = &colmn->cubes[ecpos-1];
            texturing = get_display_cube_stats(*cubenum_ptr, center_x, stl_y);
            textr_idx = engine_remap_top_texture_blocks(center_x, stl_y, texturing->texture_id[4]);
            do_a_trig_gourad_tr(&bec[0].cors[ecpos], &bec[1].cors[ecpos], &fec[1].cors[ecpos], textr_idx, -1);
            do_a_trig_gourad_bl(&fec[1].cors[ecpos], &fec[0].cors[ecpos], &bec[0].cors[ecpos], textr_idx, -1);

            ecpos =  lintel_bottom_height[solidmsk_center];
            textr_idx = engine_remap_texture_blocks(center_x, stl_y, texturing->texture_id[5]);
            do_a_trig_gourad_tr(&fec[0].cors[ecpos], &fec[1].cors[ecpos], &bec[1].cors[ecpos], textr_idx, -1);
            do_a_trig_gourad_bl(&bec[1].cors[ecpos], &bec[0].cors[ecpos], &fec[0].cors[ecpos], textr_idx, -1);
        }
        // Draw the universal ceiling on top of the columns
        TbBool edge_abyss = abyss && ((center_x == 1) || (center_x == game.map_subtiles_x - 1) || (stl_y == 1) || (stl_y == game.map_subtiles_y - 1));
        if (!edge_abyss && !hand_overhead) {
            ecpos = ENGINE_COL_CEILING_CORNER;
            textr_idx = floor_to_ceiling_map[colmn->floor_texture * !abyss];
            textr_idx = engine_remap_texture_blocks(center_x, stl_y, textr_idx);
            do_a_trig_gourad_tr(&fec[0].cors[ecpos], &fec[1].cors[ecpos], &bec[1].cors[ecpos], textr_idx, -1);
            do_a_trig_gourad_bl(&bec[1].cors[ecpos], &bec[0].cors[ecpos], &fec[0].cors[ecpos], textr_idx, -1);
        }
        bec=original_b+1;
        fec=original_f+1;
        center_x++;
    }
}

// Only flat isometric tops with canonical UVs can use a tile template.
// All culling and depth decisions remain in the existing emitters.
static TbBool tile_top_active;
static unsigned tile_reused, tile_errors;
static struct TileTop tile_probe;

// Experimental CPU cache of fully projected hidden caps. Visibility and
// material selection still run each frame. Submission order is only a hint:
// compare all inputs to the compact payload before borrowing a pair.
enum { FOG_LIMIT = 65536 };
struct FogPair { struct TileTop tri[2]; };
static struct FogPair *fog_cache;

void engine_drop_fog_cache(void)
{
    free(fog_cache);
    fog_cache = NULL;
}

static inline TbBool fog_corner(const struct TileTop *t, int i, const struct EngineCoord *p)
{
    return t->screen[i][0] == p->view_width && t->screen[i][1] == p->view_height &&
        t->shade[i] == p->shade_intensity;
}

static inline TbBool fog_match(const struct TileTop *t, int texture, const struct EngineCoord *a,
    const struct EngineCoord *b, const struct EngineCoord *c, const struct EngineCoord *d)
{
    return t->b.kind == QK_TileTop && t->block == texture && t->gx == poly_gx && t->gy == poly_gy &&
        t->x == a->x && t->y == a->y && t->height == a->render_distance &&
        fog_corner(t,0,a) && fog_corner(t,1,b) && fog_corner(t,2,c) && fog_corner(t+1,1,d);
}

static inline int fog_depth(int a, int b, int c)
{
    int z = a > b ? a : b;
    return (z > c ? z : c) / 16;
}

static inline void fog_submit(struct TileTop *t, int bucket)
{
    t->b.next = buckets[bucket];
    buckets[bucket] = bucket_link(&t->b);
}

// One pass over the four corners of a fully visible hidden cap. Retain the
// original triangle order, diagonal and depth buckets. No changes to pool
// links are made until both triangles have passed the visibility tests.
static inline TbBool span_cap(struct TileTop *t, unsigned short texture, const struct EngineCoord *a,
    const struct EngineCoord *b, const struct EngineCoord *c, const struct EngineCoord *d)
{
    if ((a->clip_flags | b->clip_flags | c->clip_flags | d->clip_flags) ||
        vec_window_width > 32768 || vec_window_height > 32768 ||
        (b->view_width - a->view_width) * (c->view_height - b->view_height) +
        (a->view_height - b->view_height) * (c->view_width - b->view_width) <= 0 ||
        (a->view_height - d->view_height) * (d->view_width - c->view_width) +
        (c->view_height - d->view_height) * (a->view_width - d->view_width) <= 0)
        return false;
    t[0].b.kind = t[1].b.kind = QK_TileTop;
    t[0].block = t[1].block = texture;
    t[0].ground = t[1].ground = 0;
    t[0].lower = 0;
    t[1].lower = 1;
    t[0].gx = t[1].gx = poly_gx;
    t[0].gy = t[1].gy = poly_gy;
    t[0].x = t[1].x = a->x;
    t[0].y = t[1].y = a->y;
    t[0].height = t[1].height = a->render_distance;
    t[0].screen[0][0] = t[1].screen[2][0] = a->view_width;
    t[0].screen[0][1] = t[1].screen[2][1] = a->view_height;
    t[0].screen[1][0] = b->view_width;
    t[0].screen[1][1] = b->view_height;
    t[0].screen[2][0] = t[1].screen[0][0] = c->view_width;
    t[0].screen[2][1] = t[1].screen[0][1] = c->view_height;
    t[1].screen[1][0] = d->view_width;
    t[1].screen[1][1] = d->view_height;
    t[0].shade[0] = t[1].shade[2] = a->shade_intensity;
    t[0].shade[1] = b->shade_intensity;
    t[0].shade[2] = t[1].shade[0] = c->shade_intensity;
    t[1].shade[1] = d->shade_intensity;
    return true;
}

static inline TbBool tile_top_emit(struct EngineCoord *a, struct EngineCoord *b, struct EngineCoord *c,
    int bucket, unsigned short texture, int lower)
{
    const struct EngineCoord *e[3] = {a,b,c};
    for (int k = 0; k < 3; ++k)
        if ((int16_t)e[k]->view_width != e[k]->view_width || (int16_t)e[k]->view_height != e[k]->view_height)
            return false;
    const struct EngineCoord *origin = lower ? c : a;
    struct TileTop *t = tile_mode == 2 ? &tile_probe : (struct TileTop *)getpoly;
    t->b.next = buckets[bucket];
    t->b.kind = QK_TileTop;
    t->block = texture;
    t->ground = poly_ground;
    t->gx = poly_gx;
    t->gy = poly_gy;
    t->lower = lower;
    t->x = origin->x;
    t->y = origin->y;
    t->height = origin->render_distance;
    for (int k = 0; k < 3; ++k)
    {
        t->screen[k][0] = e[k]->view_width;
        t->screen[k][1] = e[k]->view_height;
        t->shade[k] = e[k]->shade_intensity;
    }
    if (tile_mode == 2)
        return false;
    buckets[bucket] = bucket_link(&t->b);
    getpoly += sizeof(*t);
    return true;
}

static void tile_top_check(const struct BucketKindPolygonStandard *p)
{
    if (tile_probe.b.kind != QK_TileTop)
        return;
    struct BucketKindPolygonStandard x;
    tile_top_expand(&tile_probe,&x);
    tile_probe.b.kind = QK_ListEnd;
    ++tile_reused;
    if (x.gx != p->gx || x.gy != p->gy || x.ground != p->ground || x.block != p->block ||
        x.b.next != p->b.next || x.world_known != p->world_known || memcmp(x.world,p->world,sizeof(x.world)) ||
        memcmp(&x.vertex_first,&p->vertex_first,sizeof(struct PolyPoint)) ||
        memcmp(&x.vertex_second,&p->vertex_second,sizeof(struct PolyPoint)) ||
        memcmp(&x.vertex_third,&p->vertex_third,sizeof(struct PolyPoint)))
        ++tile_errors;
}

static void do_a_gpoly_gourad_tr(struct EngineCoord *ec1, struct EngineCoord *ec2, struct EngineCoord *ec3, short textr_id, int a5)
{
    int z;
    struct BucketKindPolygonStandard *current_polygon_bucket;
    int bucket_index;
    struct BucketKindPolygonStandard *polygon_bucket_ptr;
    BucketLink previous_bucket_item;
    struct PolyPoint *polypoint1;
    struct PolyPoint *polypoint2;
    struct PolyPoint *polypoint3;
    int ec1_fieldA;
    int ec2_fieldA;
    int ec3_fieldA;

    if ( (ec1->clip_flags & (uint16_t)(ec2->clip_flags & ec3->clip_flags) & 0x1F8) == 0
        && (ec2->view_width - ec1->view_width) * (ec3->view_height - ec2->view_height)
        + (ec1->view_height - ec2->view_height) * (ec3->view_width - ec2->view_width) > 0 )
    {
        z = ec1->z;
        if ( z < ec2->z )
        z = ec2->z;
        if ( z < ec3->z )
        z = ec3->z;
        current_polygon_bucket = (struct BucketKindPolygonStandard *)getpoly;
        bucket_index = z / 16;
        if ( getpoly < poly_pool_end )
        {
            if (tile_top_active && tile_top_emit(ec1,ec2,ec3,bucket_index,textr_id,0))
                return;
            polygon_bucket_ptr = (struct BucketKindPolygonStandard *)getpoly;
            previous_bucket_item = buckets[bucket_index];
            getpoly += sizeof(struct BucketKindPolygonStandard);
            current_polygon_bucket->b.next = previous_bucket_item;
            polypoint1 = &current_polygon_bucket->vertex_first;
            current_polygon_bucket->b.kind = 0;
            buckets[bucket_index] = bucket_link(&current_polygon_bucket->b);
            current_polygon_bucket->block = textr_id;
            engine_poly_world_set(current_polygon_bucket, ec1, ec2, ec3);
            current_polygon_bucket->ground = poly_ground; current_polygon_bucket->gx = poly_gx; current_polygon_bucket->gy = poly_gy; /* endless: ICE_SHADER edges */
            ec1_fieldA = ec1->shade_intensity;
            ec2_fieldA = ec2->shade_intensity;
            ec3_fieldA = ec3->shade_intensity;
            if ( a5 >= 0 )
            {
                ec1_fieldA = (4 * ec1_fieldA * (a5 + 0x4000)) >> 17;
                ec2_fieldA = (4 * ec2_fieldA * (a5 + 0x4000)) >> 17;
                ec3_fieldA = (4 * (a5 + 0x4000) * ec3_fieldA) >> 17;
            }
            polypoint1->X = ec1->view_width;
            polypoint1->Y = ec1->view_height;
            polypoint1->U = texture_scroll.x.val;
            polypoint1->V = texture_scroll.y.val;
            polypoint1->S = ec1_fieldA << 8;
            polypoint2 = &polygon_bucket_ptr->vertex_second;
            polygon_bucket_ptr->vertex_second.X = ec2->view_width;
            polypoint3 = &polygon_bucket_ptr->vertex_third;
            polypoint2->Y = ec2->view_height;
            polypoint2->U = 0x1FFFFF + texture_scroll.x.val;
            polypoint2->V = texture_scroll.y.val;
            polypoint2->S = ec2_fieldA << 8;
            polypoint3->X = ec3->view_width;
            polypoint3->Y = ec3->view_height;
            polypoint3->U = 0x1FFFFF + texture_scroll.x.val;
            polypoint3->V = 0x1FFFFF + texture_scroll.y.val;
            polypoint3->S = ec3_fieldA << 8;
            if (tile_top_active && tile_mode == 2)
                tile_top_check(current_polygon_bucket);
        }
    }
}

static void do_a_gpoly_unlit_tr(struct EngineCoord *ec1, struct EngineCoord *ec2, struct EngineCoord *ec3, short textr_id)
{
    int z;
    struct BucketKindPolygonStandard *current_polygon_bucket;
    int bucket_index;
    struct BucketKindPolygonStandard *polygon_bucket;
    BucketLink previous_bucket_item;

    if ( (ec1->clip_flags & (uint16_t)(ec2->clip_flags & ec3->clip_flags) & 0x1F8) == 0
        && (ec3->view_width - ec2->view_width) * (ec1->view_height - ec2->view_height)
        + (ec3->view_height - ec2->view_height) * (ec2->view_width - ec1->view_width) > 0 )
    {
        z = ec1->z;
        if ( z < ec2->z )
        z = ec2->z;
        if ( z < ec3->z )
        z = ec3->z;
        current_polygon_bucket = (struct BucketKindPolygonStandard *)getpoly;
        bucket_index = z / 16;
        if ( getpoly < poly_pool_end )
        {
            polygon_bucket = (struct BucketKindPolygonStandard *)getpoly;
            previous_bucket_item = buckets[bucket_index];
            getpoly += sizeof(struct BucketKindPolygonStandard);
            current_polygon_bucket->b.next = previous_bucket_item;
            current_polygon_bucket->b.kind = 0;
            buckets[bucket_index] = bucket_link(&current_polygon_bucket->b);
            current_polygon_bucket->block = textr_id;
            engine_poly_world_set(current_polygon_bucket, ec1, ec2, ec3);
            current_polygon_bucket->ground = poly_ground; current_polygon_bucket->gx = poly_gx; current_polygon_bucket->gy = poly_gy; /* endless: ICE_SHADER edges */
            current_polygon_bucket->vertex_first.X = ec1->view_width;
            current_polygon_bucket->vertex_first.Y = ec1->view_height;
            current_polygon_bucket->vertex_first.U = 0;
            current_polygon_bucket->vertex_first.V = 0;
            current_polygon_bucket->vertex_first.S = (ec1->shade_intensity + 3072) << 8;
            current_polygon_bucket->vertex_second.X = ec2->view_width;
            current_polygon_bucket->vertex_second.Y = ec2->view_height;
            current_polygon_bucket->vertex_second.U = 0x1FFFFF;
            current_polygon_bucket->vertex_second.V = 0;
            current_polygon_bucket->vertex_second.S = (ec2->shade_intensity + 3072) << 8;
            polygon_bucket->vertex_third.X = ec3->view_width;
            polygon_bucket->vertex_third.Y = ec3->view_height;
            polygon_bucket->vertex_third.U = 0x1FFFFF;
            polygon_bucket->vertex_third.V = 0x1FFFFF;
            polygon_bucket->vertex_third.S = (ec3->shade_intensity + 3072) << 8;
        }
    }
}

static void do_a_gpoly_unlit_bl(struct EngineCoord *ec1, struct EngineCoord *ec2, struct EngineCoord *ec3, short textr_id)
{
    int z;
    struct BucketKindPolygonStandard *current_polygon_bucket;
    int bucket_index;
    BucketLink next_bucket_item;

    if ( (ec1->clip_flags & (uint16_t)(ec2->clip_flags & ec3->clip_flags) & 0x1F8) == 0
        && (ec3->view_width - ec2->view_width) * (ec1->view_height - ec2->view_height)
        + (ec3->view_height - ec2->view_height) * (ec2->view_width - ec1->view_width) > 0 )
    {
        z = ec1->z;
        if ( z < ec2->z )
        z = ec2->z;
        if ( z < ec3->z )
        z = ec3->z;
        current_polygon_bucket = (struct BucketKindPolygonStandard *)getpoly;
        bucket_index = z / 16;
        if ( getpoly < poly_pool_end )
        {
        next_bucket_item = buckets[bucket_index];
        getpoly += sizeof(struct BucketKindPolygonStandard);
        current_polygon_bucket->b.next = next_bucket_item;
        current_polygon_bucket->b.kind = 0;
        buckets[bucket_index] = bucket_link(&current_polygon_bucket->b);
        current_polygon_bucket->block = textr_id;
        engine_poly_world_set(current_polygon_bucket, ec1, ec2, ec3);
        current_polygon_bucket->ground = poly_ground; current_polygon_bucket->gx = poly_gx; current_polygon_bucket->gy = poly_gy; /* endless: ICE_SHADER edges */
        current_polygon_bucket->vertex_first.X = ec1->view_width;
        current_polygon_bucket->vertex_first.Y = ec1->view_height;
        current_polygon_bucket->vertex_first.U = 0x1FFFFF;
        current_polygon_bucket->vertex_first.V = 0x1FFFFF;
        current_polygon_bucket->vertex_first.S = (ec1->shade_intensity + 3072) << 8;
        current_polygon_bucket->vertex_second.X = ec2->view_width;
        current_polygon_bucket->vertex_second.Y = ec2->view_height;
        current_polygon_bucket->vertex_second.U = 0;
        current_polygon_bucket->vertex_second.V = 0x1FFFFF;
        current_polygon_bucket->vertex_second.S = (ec2->shade_intensity + 3072) << 8;
        current_polygon_bucket->vertex_third.X = ec3->view_width;
        current_polygon_bucket->vertex_third.Y = ec3->view_height;
        current_polygon_bucket->vertex_third.U = 0;
        current_polygon_bucket->vertex_third.V = 0;
        current_polygon_bucket->vertex_third.S = (ec3->shade_intensity + 3072) << 8;
        }
    }
}

static void do_a_gpoly_gourad_bl(struct EngineCoord *ec1, struct EngineCoord *ec2, struct EngineCoord *ec3, short textr_id, int a5)
{
    int z;
    struct BucketKindPolygonStandard *current_polygon_bucket;
    int zdiv16;
    struct BucketKindPolygonStandard *poly_ptr;
    BucketLink previous_bucket_item;
    int ec1_fieldA;
    int ec2_fieldA;
    int ec3_fieldA;
    struct PolyPoint *polypoint2;
    struct PolyPoint *polypoint3;
    struct PolyPoint *polypoint1;

    if ( (ec1->clip_flags & (uint16_t)(ec2->clip_flags & ec3->clip_flags) & 0x1F8) == 0
        && (ec3->view_height - ec2->view_height) * (ec2->view_width - ec1->view_width)
        + (ec1->view_height - ec2->view_height) * (ec3->view_width - ec2->view_width) > 0 )
    {
        z = ec1->z;
        if ( z < ec2->z )
        z = ec2->z;
        if ( z < ec3->z )
        z = ec3->z;
        current_polygon_bucket = (struct BucketKindPolygonStandard *)getpoly;
        zdiv16 = z / 16;
        if ( getpoly < poly_pool_end )
        {
            if (tile_top_active && tile_top_emit(ec1,ec2,ec3,zdiv16,textr_id,1))
                return;
            poly_ptr = (struct BucketKindPolygonStandard *)getpoly;
            previous_bucket_item = buckets[zdiv16];
            getpoly += sizeof(struct BucketKindPolygonStandard);
            current_polygon_bucket->b.next = previous_bucket_item;
            polypoint1 = &current_polygon_bucket->vertex_first;
            current_polygon_bucket->b.kind = 0;
            buckets[zdiv16] = bucket_link(&current_polygon_bucket->b);
            current_polygon_bucket->block = textr_id;
            engine_poly_world_set(current_polygon_bucket, ec1, ec2, ec3);
            current_polygon_bucket->ground = poly_ground; current_polygon_bucket->gx = poly_gx; current_polygon_bucket->gy = poly_gy; /* endless: ICE_SHADER edges */
            ec1_fieldA = ec1->shade_intensity;
            ec2_fieldA = ec2->shade_intensity;
            ec3_fieldA = ec3->shade_intensity;
            if ( a5 >= 0 )
            {
                ec1_fieldA = (4 * (a5 + 0x4000) * ec1_fieldA) >> 17;
                ec2_fieldA = (4 * (a5 + 0x4000) * ec2_fieldA) >> 17;
                ec3_fieldA = (4 * (a5 + 0x4000) * ec3_fieldA) >> 17;
            }
            polypoint1->X = ec1->view_width;
            polypoint2 = &poly_ptr->vertex_second;
            polypoint1->Y = ec1->view_height;
            polypoint1->U = 0x1FFFFF + texture_scroll.x.val;
            polypoint1->V = 0x1FFFFF + texture_scroll.y.val;
            polypoint1->S = ec1_fieldA << 8;
            poly_ptr->vertex_second.X = ec2->view_width;
            polypoint3 = &poly_ptr->vertex_third;
            polypoint2->Y = ec2->view_height;
            polypoint2->U = texture_scroll.x.val;
            polypoint2->V = 0x1FFFFF + texture_scroll.y.val;
            polypoint2->S = ec2_fieldA << 8;
            polypoint3->X = ec3->view_width;
            polypoint3->Y = ec3->view_height;
            polypoint3->U = texture_scroll.x.val;
            polypoint3->V = texture_scroll.y.val;
            polypoint3->S = ec3_fieldA << 8;
            if (tile_top_active && tile_mode == 2)
                tile_top_check(current_polygon_bucket);
        }
    }
}

static void draw_abyss(const struct Column *colmn, const struct Map *mapblk, struct EngineCol *bec, struct EngineCol *fec, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (!erc_get(stl_x + 1, stl_y)->abyss && !erc_get(stl_x - 1, stl_y)->abyss
     && !erc_get(stl_x, stl_y + 1)->abyss && !erc_get(stl_x, stl_y - 1)->abyss)
        return; /* (no side touches one: no pit walls) */
    colmn = get_abyss_wall_column(colmn, mapblk, stl_x, stl_y);
    if (cube_is_abyss(game.top_cube[colmn->floor_texture])) {
        return;
    }
    int32_t side;
    int32_t depth;
    int32_t top;
    int32_t cube = get_column_top_cube(colmn);
    struct EngineCol *edges[] = {&fec[1], &fec[0], &bec[0], &bec[1], &fec[1]};
    const int32_t shades[] = {normal_shade_front, normal_shade_left, normal_shade_back, normal_shade_right};
    for (side = 0; side < 4; side++) {
        MapSubtlCoord adjacent_x = stl_x + x_step1[side];
        MapSubtlCoord adjacent_y = stl_y + y_step1[side];
        struct Map *adjacent_map = get_map_block_at(adjacent_x, adjacent_y);
        if (!map_block_revealed(adjacent_map, my_player_number) || !map_block_has_rendered_abyss(adjacent_map, adjacent_x, adjacent_y)) {
            continue;
        }
        unsigned short textr_idx = engine_remap_abyss_wall_texture_blocks(stl_x, stl_y, cube, (side + 2) & 3);
        for (depth = COLUMN_STACK_HEIGHT + 2, top = COLUMN_STACK_HEIGHT + 1; depth <= COLUMN_STACK_HEIGHT + ABYSS_WALL_RENDER_HEIGHT + 2; top = depth++) {
            if (lens_mode != 0) {
                do_a_trig_gourad_tr(&edges[side + 1]->cors[top], &edges[side]->cors[top], &edges[side]->cors[depth], textr_idx, shades[side]);
                do_a_trig_gourad_bl(&edges[side]->cors[depth], &edges[side + 1]->cors[depth], &edges[side + 1]->cors[top], textr_idx, shades[side]);
            } else {
                do_a_gpoly_gourad_tr(&edges[side + 1]->cors[top], &edges[side]->cors[top], &edges[side]->cors[depth], textr_idx, shades[side]);
                do_a_gpoly_gourad_bl(&edges[side]->cors[depth], &edges[side + 1]->cors[depth], &edges[side + 1]->cors[top], textr_idx, shades[side]);
            }
        }
    }
}

/** Endless (2026-12-03): a door plan (world_workshop.c) stands open; the closed door's cubes that the open frame
 *  lacks are drawn over it marked see-through (block bit 0x8000: the OpenGL/Vulkan world shader dithers them away
 *  every other pixel; the software renderer draws them solid). Faces toward the same door's other cubes are left out. */
#define ENGINE_PLAN_BLOCK 0x8000
static unsigned short plan_door_neighbour_mask(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    struct Map *mapblk = get_map_block_at(stl_x, stl_y);
    if (!map_block_revealed(mapblk, my_player_number))
        return 0;
    unsigned short mask = get_map_column(mapblk)->solidmask;
    const struct Column *pc = world_plan_door_column(stl_x, stl_y);
    if (pc != NULL)
        mask |= pc->solidmask;
    return mask;
}

/* the plan's triangles in the view's own kind (the perspective view's near-clipped ones, or the others') */
static void plan_tri_tr(TbBool persp, struct EngineCoord *a, struct EngineCoord *b, struct EngineCoord *c, short t, int shade)
{
    if (persp)
        do_a_trig_gourad_tr(a, b, c, t, shade);
    else
        do_a_gpoly_gourad_tr(a, b, c, t, shade);
}

static void plan_tri_bl(TbBool persp, struct EngineCoord *a, struct EngineCoord *b, struct EngineCoord *c, short t, int shade)
{
    if (persp)
        do_a_trig_gourad_bl(a, b, c, t, shade);
    else
        do_a_gpoly_gourad_bl(a, b, c, t, shade);
}

static void draw_plan_door_cubes(MapSubtlCoord stl_x, MapSubtlCoord stl_y, const struct Column *real, struct EngineCol *bec, struct EngineCol *fec, TbBool persp)
{
    const struct Column *plan = world_plan_door_column(stl_x, stl_y);
    if (plan == NULL)
        return;
    const unsigned short extra = plan->solidmask & ~real->solidmask;
    if (extra == 0)
        return;
    const unsigned short msk_back = plan_door_neighbour_mask(stl_x, stl_y - 1);
    const unsigned short msk_front = plan_door_neighbour_mask(stl_x, stl_y + 1);
    const unsigned short msk_left = plan_door_neighbour_mask(stl_x - 1, stl_y);
    const unsigned short msk_right = plan_door_neighbour_mask(stl_x + 1, stl_y);
    int top = -1;
    unsigned short mask;
    int ncor;
    for (mask = 1, ncor = 0; (ncor < COLUMN_STACK_HEIGHT) && (mask <= extra); mask *= 2, ncor++)
    {
        if ((mask & extra) == 0)
            continue;
        top = ncor;
        struct CubeConfigStats *cubed = get_display_cube_stats(plan->cubes[ncor], stl_x, stl_y);
        short textr_id;
        if ((mask & msk_back) == 0)
        {
            textr_id = (short)(engine_remap_texture_blocks(stl_x, stl_y, cubed->texture_id[sideoris[0].back_texture_index]) | ENGINE_PLAN_BLOCK);
            plan_tri_tr(persp, &bec[1].cors[ncor+1], &bec[0].cors[ncor+1], &bec[0].cors[ncor],   textr_id, normal_shade_back);
            plan_tri_bl(persp, &bec[0].cors[ncor],   &bec[1].cors[ncor],   &bec[1].cors[ncor+1], textr_id, normal_shade_back);
        }
        if ((mask & msk_front) == 0)
        {
            textr_id = (short)(engine_remap_texture_blocks(stl_x, stl_y, cubed->texture_id[sideoris[0].front_texture_index]) | ENGINE_PLAN_BLOCK);
            plan_tri_tr(persp, &fec[0].cors[ncor+1], &fec[1].cors[ncor+1], &fec[1].cors[ncor],   textr_id, normal_shade_front);
            plan_tri_bl(persp, &fec[1].cors[ncor],   &fec[0].cors[ncor],   &fec[0].cors[ncor+1], textr_id, normal_shade_front);
        }
        if ((mask & msk_left) == 0)
        {
            textr_id = (short)(engine_remap_texture_blocks(stl_x, stl_y, cubed->texture_id[sideoris[0].bottom_texture_index]) | ENGINE_PLAN_BLOCK);
            plan_tri_tr(persp, &bec[0].cors[ncor+1], &fec[0].cors[ncor+1], &fec[0].cors[ncor],   textr_id, normal_shade_left);
            plan_tri_bl(persp, &fec[0].cors[ncor],   &bec[0].cors[ncor],   &bec[0].cors[ncor+1], textr_id, normal_shade_left);
        }
        if ((mask & msk_right) == 0)
        {
            textr_id = (short)(engine_remap_texture_blocks(stl_x, stl_y, cubed->texture_id[sideoris[0].top_texture_index]) | ENGINE_PLAN_BLOCK);
            plan_tri_tr(persp, &fec[1].cors[ncor+1], &bec[1].cors[ncor+1], &bec[1].cors[ncor],   textr_id, normal_shade_right);
            plan_tri_bl(persp, &bec[1].cors[ncor],   &fec[1].cors[ncor],   &fec[1].cors[ncor+1], textr_id, normal_shade_right);
        }
    }
    if ((top >= 0) && (top + 1 <= COLUMN_STACK_HEIGHT) && ((plan->solidmask & (1 << (top + 1))) == 0) && ((real->solidmask & (1 << (top + 1))) == 0))
    {
        struct CubeConfigStats *cubed = get_display_cube_stats(plan->cubes[top], stl_x, stl_y);
        const short textr_id = (short)(engine_remap_top_texture_blocks(stl_x, stl_y, cubed->texture_id[4]) | ENGINE_PLAN_BLOCK);
        plan_tri_tr(persp, &bec[0].cors[top+1], &bec[1].cors[top+1], &fec[1].cors[top+1], textr_id, -1);
        plan_tri_bl(persp, &fec[1].cors[top+1], &fec[0].cors[top+1], &bec[0].cors[top+1], textr_id, -1);
    }
}

/* Project the course heights from the cap. The engine skips hidden
 * corners inside a wall, including those of the floor we now expose. */
static void vault_raise_column(struct EngineCol copy[4],const struct EngineCol *back,const struct EngineCol *front,
    int top,float lift,const struct Column *col,int x,int y)
{
    memcpy(copy,back,2*sizeof(*copy));
    memcpy(copy+2,front,2*sizeof(*copy));
    if (top<2 || top>COLUMN_STACK_HEIGHT) return;
    float height=lift*(top-1);
    float dh=(-(camera_zoom/pixel_size*camera_matrix.r[1].v[1])>>14)/256.0f;
    int dz=camera_matrix.r[2].v[1]>>7;
    struct EngineCoord ground[4];
    for (int k=0;k<4;k++)
    {
        struct EngineCoord cap=copy[k].cors[top];
        for (int j=0;j<=top;j++)
        {
            struct EngineCoord e=cap;
            float d=(j==0 ? 1.0f : j+height)-top;
            e.view_height+=(long)(d*dh);
            e.render_distance+=(long)(d*COORD_PER_STL);
            e.z=max(0,min(Z_DRAW_DISTANCE_MAX,e.z+(long)(d*dz)));
            e.clip_flags&=~0x60;
            if (e.view_height<0) e.clip_flags|=0x20;
            if (e.view_height>=vec_window_height) e.clip_flags|=0x40;
            if (j==0) ground[k]=e;
            else copy[k].cors[j]=e;
        }
    }
    const struct CubeConfigStats *base=get_display_cube_stats(col->cubes[0], x, y);
    int texture=engine_remap_top_texture_blocks(x,y,base->texture_id[4]);
    do_a_gpoly_gourad_tr(ground,ground+1,ground+3,texture,0);
    do_a_gpoly_gourad_bl(ground+3,ground+2,ground,texture,0);
}

static void do_a_plane_of_engine_columns_cluedo(long stl_x, long stl_y, long plane_start, long plane_end)
{
    const struct EngineCell *ercc; /* (the frame's cache of the map, engine_cell) */
    if ((stl_y < 1) || (stl_y > (game.map_subtiles_y - 1))) {
        return;
    }
    long xaval;
    long xbval;
    xaval = plane_start;
    if (stl_x + plane_start < 1) {
        xaval = 1 - stl_x;
    }
    xbval = plane_end;
    if (stl_x + plane_end > game.map_subtiles_x) {
        xbval = game.map_subtiles_x - stl_x;
    }
    int xidx;
    int xdelta;
    xdelta = xbval - xaval;
    const struct Column *unrev_colmn;
    unrev_colmn = get_column(game.unrevealed_column_idx);
    engine_poly_world = 1;   /* (depth effects: these polygons carry their corners' places) */
    for (xidx=0; xidx < xdelta; xidx++)
    {
        struct Map *cur_mapblk;
        const struct EngineCell *cur_cell = erc_get(stl_x + xaval + xidx, stl_y); cur_mapblk = cur_cell->blk;
        unsigned char render_map_flags = get_dig_prediction_render_flags(stl_x + xaval + xidx, stl_y, cur_mapblk->flags);
        // Get solidmasks of sibling columns
        unsigned short solidmsk_cur_raw;
        unsigned short solidmsk_cur;
        unsigned short solidmsk_back;
        unsigned short solidmsk_front;
        unsigned short solidmsk_left;
        unsigned short solidmsk_right;
        solidmsk_cur_raw = unrev_colmn->solidmask;
        solidmsk_cur = unrev_colmn->solidmask & 3;
        solidmsk_back = unrev_colmn->solidmask & 3;
        solidmsk_right = unrev_colmn->solidmask & 3;
        solidmsk_front = unrev_colmn->solidmask & 3;
        solidmsk_left = unrev_colmn->solidmask & 3;
        // Get column to be drawn
        const struct Column *cur_colmn;
        cur_colmn = unrev_colmn;
        if (cur_cell->revealed)
        {
            long i;
            forest_at(stl_x + xaval + xidx, stl_y);
            i = get_mapwho_thing_index(cur_mapblk);
            if (i > 0) {
              do_map_who(i);
            }
            cur_colmn = cur_cell->col;
            if (cur_cell->is_door)
                cur_colmn = world_plan_door_shown_column(stl_x + xaval + xidx, stl_y, (struct Column *)cur_colmn); /* endless: a door plan */
            solidmsk_cur_raw = cur_colmn->solidmask;
            solidmsk_cur = solidmsk_cur_raw;
            if (solidmsk_cur >= (1<<3))
            {
                if (((cur_mapblk->flags & (SlbAtFlg_IsDoor|SlbAtFlg_IsRoom)) == 0) && ((cur_colmn->bitfields & 0xE) == 0)) {
                    solidmsk_cur &= 3;
                }
            }
        }
        struct Map *sib_mapblk;
        ercc = erc_get(stl_x + xaval + xidx, stl_y - 1); sib_mapblk = ercc->blk;
        if (ercc->revealed) {
            struct Column *colmn;
            colmn = (struct Column *)ercc->col;
            solidmsk_back = colmn->solidmask;
            if (solidmsk_back >= (1<<3))
            {
                if (((sib_mapblk->flags & (SlbAtFlg_IsDoor|SlbAtFlg_IsRoom)) == 0) && ((colmn->bitfields & 0xE) == 0)) {
                    solidmsk_back &= 3;
                }
            }
        }
        ercc = erc_get(stl_x + xaval + xidx, stl_y + 1); sib_mapblk = ercc->blk;
        if (ercc->revealed) {
            struct Column *colmn;
            colmn = (struct Column *)ercc->col;
            solidmsk_front = colmn->solidmask;
            if (solidmsk_front >= (1<<3))
            {
                if (((sib_mapblk->flags & (SlbAtFlg_IsDoor|SlbAtFlg_IsRoom)) == 0) && ((colmn->bitfields & 0xE) == 0)) {
                    solidmsk_front &= 3;
                }
            }
        }
        ercc = erc_get(stl_x + xaval + xidx - 1, stl_y); sib_mapblk = ercc->blk;
        if (ercc->revealed) {
            struct Column *colmn;
            colmn = (struct Column *)ercc->col;
            solidmsk_left = colmn->solidmask;
            if (solidmsk_left >= (1<<3))
            {
                if (((sib_mapblk->flags & (SlbAtFlg_IsDoor|SlbAtFlg_IsRoom)) == 0) && ((colmn->bitfields & 0xE) == 0)) {
                    solidmsk_left &= 3;
                }
            }
        }
        ercc = erc_get(stl_x + xaval + xidx + 1, stl_y); sib_mapblk = ercc->blk;
        if (ercc->revealed) {
            struct Column *colmn;
            colmn = (struct Column *)ercc->col;
            solidmsk_right = colmn->solidmask;
            if (solidmsk_right >= (1<<3))
            {
                if (((sib_mapblk->flags & (SlbAtFlg_IsDoor|SlbAtFlg_IsRoom)) == 0) && ((colmn->bitfields & 0xE) == 0)) {
                    solidmsk_right &= 3;
                }
            }
        }

        struct EngineCol *bec;
        struct EngineCol *fec;
        bec = &back_ec[xaval + MINMAX_ALMOST_HALF + xidx];
        fec = &front_ec[xaval + MINMAX_ALMOST_HALF + xidx];
        struct EngineCol copy[4];
        if (vv_moving && cur_colmn!=unrev_colmn)
        {
            float lift=vault_raise(stl_x+xaval+xidx,stl_y);
            if (lift>0) {
                int top=floor_height_table[solidmsk_cur];
                vault_raise_column(copy,bec,fec,top,lift,cur_colmn,stl_x+xaval+xidx,stl_y);
                bec=copy; fec=copy+2;
            }
        }
        unsigned short mask;
        int ncor;
        const unsigned short faced = solidmsk_cur & ~(solidmsk_back & solidmsk_front & solidmsk_left & solidmsk_right); /* (the levels with a face) */
        for (mask=1,ncor=0; mask <= faced; mask*=2,ncor++)
        {
            unsigned short textr_id;
            struct CubeConfigStats *cubed;
            if ((mask & faced) == 0)
            {
                continue;
            }
            cubed = get_display_cube_stats(cur_colmn->cubes[ncor], stl_x + xaval + xidx, stl_y);
            if ((mask & solidmsk_back) == 0)
            {
                textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[sideoris[0].back_texture_index]);
                if (textr_id>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_id<15*TEXTURE_BLOCKS_COUNT+1364) textr_id=15*TEXTURE_BLOCKS_COUNT+1300+((textr_id-15*TEXTURE_BLOCKS_COUNT-1300+17*ncor)&63);
                do_a_gpoly_gourad_tr(&bec[1].cors[ncor+1], &bec[0].cors[ncor+1], &bec[0].cors[ncor],   textr_id, normal_shade_back);
                do_a_gpoly_gourad_bl(&bec[0].cors[ncor],   &bec[1].cors[ncor],   &bec[1].cors[ncor+1], textr_id, normal_shade_back);
            }
            if ((solidmsk_front & mask) == 0)
            {
                textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[sideoris[0].front_texture_index]);
                if (textr_id>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_id<15*TEXTURE_BLOCKS_COUNT+1364) textr_id=15*TEXTURE_BLOCKS_COUNT+1300+((textr_id-15*TEXTURE_BLOCKS_COUNT-1300+17*ncor)&63);
                do_a_gpoly_gourad_tr(&fec[0].cors[ncor+1], &fec[1].cors[ncor+1], &fec[1].cors[ncor],   textr_id, normal_shade_front);
                do_a_gpoly_gourad_bl(&fec[1].cors[ncor],   &fec[0].cors[ncor],   &fec[0].cors[ncor+1], textr_id, normal_shade_front);
            }
            if ((solidmsk_left & mask) == 0)
            {
                textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[sideoris[0].bottom_texture_index]);
                if (textr_id>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_id<15*TEXTURE_BLOCKS_COUNT+1364) textr_id=15*TEXTURE_BLOCKS_COUNT+1300+((textr_id-15*TEXTURE_BLOCKS_COUNT-1300+17*ncor)&63);
                do_a_gpoly_gourad_tr(&bec[0].cors[ncor+1], &fec[0].cors[ncor+1], &fec[0].cors[ncor],   textr_id, normal_shade_left);
                do_a_gpoly_gourad_bl(&fec[0].cors[ncor],   &bec[0].cors[ncor],   &bec[0].cors[ncor+1], textr_id, normal_shade_left);
            }
            if ((solidmsk_right & mask) == 0)
            {
                textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[sideoris[0].top_texture_index]);
                if (textr_id>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_id<15*TEXTURE_BLOCKS_COUNT+1364) textr_id=15*TEXTURE_BLOCKS_COUNT+1300+((textr_id-15*TEXTURE_BLOCKS_COUNT-1300+17*ncor)&63);
                do_a_gpoly_gourad_tr(&fec[1].cors[ncor+1], &bec[1].cors[ncor+1], &bec[1].cors[ncor],   textr_id, normal_shade_right);
                do_a_gpoly_gourad_bl(&bec[1].cors[ncor],   &fec[1].cors[ncor],   &fec[1].cors[ncor+1], textr_id, normal_shade_right);
            }
        }
        draw_abyss(cur_colmn, cur_mapblk, bec, fec, stl_x + xaval + xidx, stl_y);
        if ((cur_colmn != unrev_colmn) && cur_cell->is_door) /* (an open door's blocks lose the door flag: the slab tells) */
            draw_plan_door_cubes(stl_x + xaval + xidx, stl_y, cur_colmn, bec, fec, false); /* endless: a door plan */

        ncor = floor_height_table[solidmsk_cur];
        if ((ncor > 0) && (ncor <= COLUMN_STACK_HEIGHT))
        {
            int ncor_raw;
            ncor_raw = floor_height_table[solidmsk_cur_raw];
            if ( (render_map_flags & SlbAtFlg_Unexplored) != 0 )
            {
                unsigned short textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, TEXTURE_LAND_MARKED_LAND);
                do_a_gpoly_unlit_tr(&bec[0].cors[ncor], &bec[1].cors[ncor], &fec[1].cors[ncor], textr_id);
                do_a_gpoly_unlit_bl(&fec[1].cors[ncor], &fec[0].cors[ncor], &bec[0].cors[ncor], textr_id);
            } else
            if ((render_map_flags & SlbAtFlg_TaggedValuable) != 0)
            {
                unsigned short textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, TEXTURE_LAND_MARKED_GOLD);
                do_a_gpoly_unlit_tr(&bec[0].cors[ncor], &bec[1].cors[ncor], &fec[1].cors[ncor], textr_id);
                do_a_gpoly_unlit_bl(&fec[1].cors[ncor], &fec[0].cors[ncor], &bec[0].cors[ncor], textr_id);
            } else
             {
                if ((ncor_raw > 0) && (ncor_raw <= COLUMN_STACK_HEIGHT))
                {
                    struct CubeConfigStats * cubed = get_display_cube_stats(cur_colmn->cubes[ncor_raw-1], stl_x + xaval + xidx, stl_y);
                    unsigned short textr_id = engine_remap_top_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[4]);
                    // Top surface in cluedo mode
                    const int shade = ncor == 1 && gel_shadow(stl_x + xaval + xidx, stl_y) ? 0 : -1;
                    poly_ground_at(stl_x + xaval + xidx, stl_y, (ncor == 1)); /* endless: ICE_SHADER edges */
                    do_a_gpoly_gourad_tr(&bec[0].cors[ncor], &bec[1].cors[ncor], &fec[1].cors[ncor], textr_id, shade);
                    do_a_gpoly_gourad_bl(&fec[1].cors[ncor], &fec[0].cors[ncor], &bec[0].cors[ncor], textr_id, shade);
                    poly_ground = 0;
                }
            }
        } else if (!cube_is_abyss(game.top_cube[cur_colmn->floor_texture])) {
            if ((render_map_flags & SlbAtFlg_Unexplored) == 0) {
                unsigned short textr_id = engine_remap_top_texture_blocks(stl_x + xaval + xidx, stl_y, cur_colmn->floor_texture);
                do_a_gpoly_gourad_tr(&bec[0].cors[0], &bec[1].cors[0], &fec[1].cors[0], textr_id, -1);
                do_a_gpoly_gourad_bl(&fec[1].cors[0], &fec[0].cors[0], &bec[0].cors[0], textr_id, -1);
            } else {
                unsigned short textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, TEXTURE_LAND_MARKED_LAND);
                do_a_gpoly_unlit_tr(&bec[0].cors[0], &bec[1].cors[0], &fec[1].cors[0], textr_id);
                do_a_gpoly_unlit_bl(&fec[1].cors[0], &fec[0].cors[0], &bec[0].cors[0], textr_id);
            }
        }
        ncor = lintel_top_height[solidmsk_cur];
        if ((ncor > 0) && (ncor <= COLUMN_STACK_HEIGHT))
        {
            struct CubeConfigStats * cubed;
            cubed = get_display_cube_stats(cur_colmn->cubes[ncor-1], stl_x + xaval + xidx, stl_y);
            unsigned short textr_id = engine_remap_top_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[4]);
            do_a_gpoly_gourad_tr(&bec[0].cors[ncor], &bec[1].cors[ncor], &fec[1].cors[ncor], textr_id, -1);
            do_a_gpoly_gourad_bl(&fec[1].cors[ncor], &fec[0].cors[ncor], &bec[0].cors[ncor], textr_id, -1);
        }
    }
    engine_poly_world = 0;
}

static void do_a_plane_of_engine_columns_isometric(long stl_x, long stl_y, long plane_start, long plane_end)
{
    if ((stl_y < 1) || (stl_y > game.map_subtiles_y - 1)) {
        return;
    }

    long xaval;
    long xbval;
    TbBool xaclip;
    TbBool xbclip;
    xaval = plane_start;
    xaclip = 0;
    xbclip = 0;
    if (stl_x + plane_start <= 1) {
        xaclip = 1;
        xaval = 1 - stl_x;
    }
    xbval = plane_end;
    if (stl_x + plane_end >= game.map_subtiles_x) {
        xbclip = 1;
        xbval = game.map_subtiles_x - stl_x;
    }
    int xidx;
    int xdelta;
    xdelta = xbval - xaval;
    const struct Column *unrev_colmn;
    unrev_colmn = get_column(game.unrevealed_column_idx);
    engine_poly_world = 1;   /* (depth effects: these polygons carry their corners' places) */
    /* Four cache rows are resident. Fill the ends of each required span
     * once so the inner loop can read its neighbours by offset. */
    const long first = stl_x + xaval;
    const TbBool rows = world_paged && xdelta > 0 && first - 1 >= erc_base_x &&
        first + xdelta < erc_base_x + ERC_WIDTH;
    const struct EngineCell *mid = NULL, *above = NULL, *below = NULL;
    if (rows)
    {
        mid = erc_get(first - 1, stl_y) + 1;
        erc_get(first + xdelta, stl_y);
        above = erc_get(first, stl_y - 1);
        erc_get(first + xdelta - 1, stl_y - 1);
        below = erc_get(first, stl_y + 1);
        erc_get(first + xdelta - 1, stl_y + 1);
    }
    /* A thin client must always substitute its own dig marks. */
    const TbBool plain_flags = rows && !netstate_is_client() && !dig_prediction_count(); /* mp: D30 */
    int fog_top = -1;
    const int cap = floor_height_table[unrev_colmn->solidmask];
    const TbBool uniform = iso_fog && rows && !xaclip && !xbclip && stl_y > 1 &&
        stl_y < game.map_subtiles_y - 1 && cap > 1 && !lintel_top_height[unrev_colmn->solidmask];
    for (xidx=0; xidx < xdelta; xidx++)
    {
        const long x = first + xidx;
        const struct EngineCell *cur_cell = rows ? mid + xidx : erc_get(x, stl_y);
        struct Map *cur_mapblk = cur_cell->blk;
        unsigned char render_map_flags = plain_flags ? cur_mapblk->flags :
            get_dig_prediction_render_flags(x, stl_y, cur_mapblk->flags);
        if (erc_check && plain_flags && render_map_flags != get_dig_prediction_render_flags(x, stl_y, cur_mapblk->flags))
            ERRORLOG("Dig flags DIFFERENT at %ld,%ld", x, stl_y);
        // A fully hidden interior has no side faces, abyss, doors or things.
        // Keep the original two triangles and all per-corner lighting.
        const TbBool hidden = uniform && fog_top >= 0 && !cur_cell->revealed && !cur_cell->tex_set &&
            !(render_map_flags & (SlbAtFlg_TaggedValuable | SlbAtFlg_Unexplored)) &&
            !cur_cell[-1].revealed && !cur_cell[1].revealed &&
            !above[xidx].revealed && !below[xidx].revealed;
        if (hidden && iso_fog == 1 && !erc_check)
        {
            struct EngineCol *back = &back_ec[xaval + MINMAX_ALMOST_HALF + xidx];
            struct EngineCol *front = &front_ec[xaval + MINMAX_ALMOST_HALF + xidx];
            texture_scroll = (struct Coord2d){0};
            poly_ground_at(x, stl_y, false);
            tile_top_active = tile_mode > 0 && !vv_moving;
            struct EngineCoord *a = &back[0].cors[cap], *b = &back[1].cors[cap];
            struct EngineCoord *c = &front[1].cors[cap], *d = &front[0].cors[cap];
            struct TileTop *out = (struct TileTop *)getpoly;
            if (iso_span && tile_top_active &&
                poly_pool_end - getpoly >= (ptrdiff_t)sizeof(struct FogPair))
            {
                struct FogPair probe;
                struct TileTop *target = iso_span == 2 ? probe.tri : out;
                if (span_cap(target, fog_top, a, b, c, d))
                {
                    const int z0 = fog_depth(a->z,b->z,c->z), z1 = fog_depth(c->z,d->z,a->z);
                    if (iso_span == 1)
                    {
                        fog_submit(out, z0);
                        fog_submit(out + 1, z1);
                        getpoly += sizeof(probe);
                    }
                    else
                    {
                        const BucketLink old0 = buckets[z0], old1 = buckets[z1];
                        do_a_gpoly_gourad_tr(a,b,c,fog_top,-1);
                        do_a_gpoly_gourad_bl(c,d,a,fog_top,-1);
                        ++span_pairs;
                        const size_t first_byte = offsetof(struct TileTop, block);
                        const size_t bytes = offsetof(struct TileTop, shade) + sizeof(out->shade) - first_byte;
                        if (getpoly != (unsigned char *)out + sizeof(probe) ||
                            buckets[z1] != bucket_link(&out[1].b) || out[0].b.next != old0 ||
                            (z0 == z1 ? out[1].b.next != bucket_link(&out[0].b) :
                                (out[1].b.next != old1 || buckets[z0] != bucket_link(&out[0].b))))
                            ++span_errors;
                        else for (int k = 0; k < 2; ++k)
                            if (out[k].b.kind != QK_TileTop ||
                                memcmp((const unsigned char *)&out[k] + first_byte,
                                    (const unsigned char *)&probe.tri[k] + first_byte, bytes))
                                ++span_errors;
                    }
                    tile_top_active = false;
                    poly_ground = 0;
                    continue;
                }
            }
            struct FogPair *pair = NULL;
            if (iso_retain && tile_top_active && tile_mode == 1 && fog_seen < FOG_LIMIT &&
                !(a->clip_flags | b->clip_flags | c->clip_flags | d->clip_flags) &&
                poly_pool_end - getpoly >= (ptrdiff_t)sizeof(struct FogPair))
            {
                if (!fog_cache && !fog_seen)
                    fog_cache = calloc(FOG_LIMIT, sizeof(*fog_cache));
                if (fog_cache) pair = &fog_cache[fog_seen];
                ++fog_seen;
            }
            const TbBool hit = pair && fog_match(pair->tri,fog_top,a,b,c,d);
            if (hit) ++fog_hits;
            if (hit && iso_retain == 1)
            {
                memcpy(out, pair->tri, sizeof(pair->tri));
                fog_submit(out, fog_depth(a->z,b->z,c->z));
                fog_submit(out+1, fog_depth(c->z,d->z,a->z));
                getpoly += sizeof(pair->tri);
            }
            else
            {
                do_a_gpoly_gourad_tr(a,b,c,fog_top,-1);
                do_a_gpoly_gourad_bl(c,d,a,fog_top,-1);
                if (pair)
                {
                    const TbBool full = getpoly == (unsigned char *)out + sizeof(pair->tri) &&
                        out[0].b.kind == QK_TileTop && out[1].b.kind == QK_TileTop;
                    if (hit)
                    {
                        const int z0 = fog_depth(a->z,b->z,c->z), z1 = fog_depth(c->z,d->z,a->z);
                        if (!full || buckets[z1] != bucket_link(&out[1].b) ||
                            (z0 == z1 ? out[1].b.next : buckets[z0]) != bucket_link(&out[0].b))
                            ERRORLOG("Fog buckets DIFFERENT");
                        else for (int k = 0; k < 2; ++k)
                        {
                            const struct TileTop *t = &pair->tri[k];
                            if (t->block != out[k].block || t->ground != out[k].ground ||
                                t->gx != out[k].gx || t->gy != out[k].gy || t->lower != out[k].lower ||
                                t->x != out[k].x || t->y != out[k].y || t->height != out[k].height ||
                                memcmp(t->screen,out[k].screen,sizeof(t->screen)) ||
                                memcmp(t->shade,out[k].shade,sizeof(t->shade)))
                                ERRORLOG("Fog geometry DIFFERENT");
                        }
                    }
                    else if (full)
                    {
                        memcpy(pair->tri,out,sizeof(pair->tri));
                        pair->tri[0].b.next = pair->tri[1].b.next = 0;
                        ++fog_fills;
                    }
                }
            }
            tile_top_active = false;
            poly_ground = 0;
            continue;
        }
        // Get column to be drawn
        const struct Column *cur_colmn;
        cur_colmn = unrev_colmn;
        if (cur_cell->revealed)
        {
            long i;
            /* forest_at rejects every texture set except 15. Reuse the exact
             * five-bit value already resolved for this cell, even on a thin client. */
            if (!skip_forest || !rows || cur_cell->tex_set == 15)
                forest_at(x, stl_y);
            else if (skip_forest == 2)
            {
                ++view_skipped;
                if ((*slab_ext_ptr(get_slab_number(subtile_slab(x), subtile_slab(stl_y))) & 31) == 15)
                    ERRORLOG("Forest cell DIFFERENT");
            }
            if (skip_forest == 2) ++view_cells;
            i = get_mapwho_thing_index(cur_mapblk);
            if (i > 0) {
              const int64_t begin_list = skip_forest == 2 ? get_time_tick_ns() : 0;
              do_map_who(i);
              if (skip_forest == 2)
              {
                  ++view_lists;
                  view_list_ns += get_time_tick_ns() - begin_list;
              }
            }
            cur_colmn = cur_cell->col;
            if (cur_cell->is_door)
                cur_colmn = world_plan_door_shown_column(stl_x + xaval + xidx, stl_y, (struct Column *)cur_colmn); /* endless: a door plan */
        }
        const struct EngineCell *up = rows ? above + xidx : erc_get(x, stl_y - 1);
        const struct EngineCell *down = rows ? below + xidx : erc_get(x, stl_y + 1);
        const struct EngineCell *left = rows ? cur_cell - 1 : erc_get(x - 1, stl_y);
        const struct EngineCell *right = rows ? cur_cell + 1 : erc_get(x + 1, stl_y);
        if (erc_check && rows && (cur_cell != erc_get(x, stl_y) || up != erc_get(x, stl_y - 1) ||
            down != erc_get(x, stl_y + 1) || left != erc_get(x - 1, stl_y) || right != erc_get(x + 1, stl_y)))
            ERRORLOG("Terrain row DIFFERENT at %ld,%ld", x, stl_y);
        const unsigned short fog = unrev_colmn->solidmask;
        unsigned short solidmsk_cur = cur_colmn->solidmask;
        unsigned short solidmsk_back = up->revealed ? up->col->solidmask : fog;
        unsigned short solidmsk_front = down->revealed ? down->col->solidmask : fog;
        unsigned short solidmsk_left = left->revealed ? left->col->solidmask : fog;
        unsigned short solidmsk_right = right->revealed ? right->col->solidmask : fog;
        const TbBool pit = !rows || up->abyss || down->abyss || left->abyss || right->abyss;
        if ( xaclip || xbclip || (stl_y <= 1) || (stl_y >= game.map_subtiles_y - 1))
        {
            if (xaclip && (xidx == 0)) {
                solidmsk_left = 0;
            }
            if (xbclip && (xdelta - xidx == 1)) {
                solidmsk_right = 0;
            }
            if (stl_y <= 1) {
                solidmsk_back = 0;
            }
            if (stl_y >= game.map_subtiles_y - 1) {
                solidmsk_front = 0;
            }
        }

        struct EngineCol *bec;
        struct EngineCol *fec;
        bec = &back_ec[xaval + MINMAX_ALMOST_HALF + xidx];
        fec = &front_ec[xaval + MINMAX_ALMOST_HALF + xidx];
        struct EngineCol copy[4];
        if (vv_moving && cur_colmn!=unrev_colmn)
        {
            float lift=vault_raise(stl_x+xaval+xidx,stl_y);
            if (lift>0) {
                int top=floor_height_table[solidmsk_cur];
                vault_raise_column(copy,bec,fec,top,lift,cur_colmn,stl_x+xaval+xidx,stl_y);
                bec=copy; fec=copy+2;
            }
        }
        unsigned short mask;
        int ncor;
        const unsigned short faced = solidmsk_cur & ~(solidmsk_back & solidmsk_front & solidmsk_left & solidmsk_right); /* (the levels with a face) */
        for (mask=1,ncor=0; mask <= faced; mask*=2,ncor++)
        {
            unsigned short textr_id;
            struct CubeConfigStats *cubed;
            if ((mask & faced) == 0)
            {
                continue;
            }
            cubed = get_display_cube_stats(cur_colmn->cubes[ncor], x, stl_y);
            if ((mask & solidmsk_back) == 0)
            {
                textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[sideoris[0].back_texture_index]);
                if (textr_id>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_id<15*TEXTURE_BLOCKS_COUNT+1364) textr_id=15*TEXTURE_BLOCKS_COUNT+1300+((textr_id-15*TEXTURE_BLOCKS_COUNT-1300+17*ncor)&63);
                do_a_gpoly_gourad_tr(&bec[1].cors[ncor+1], &bec[0].cors[ncor+1], &bec[0].cors[ncor],   textr_id, normal_shade_back);
                do_a_gpoly_gourad_bl(&bec[0].cors[ncor],   &bec[1].cors[ncor],   &bec[1].cors[ncor+1], textr_id, normal_shade_back);
            }
            if ((solidmsk_front & mask) == 0)
            {
                textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[sideoris[0].front_texture_index]);
                if (textr_id>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_id<15*TEXTURE_BLOCKS_COUNT+1364) textr_id=15*TEXTURE_BLOCKS_COUNT+1300+((textr_id-15*TEXTURE_BLOCKS_COUNT-1300+17*ncor)&63);
                do_a_gpoly_gourad_tr(&fec[0].cors[ncor+1], &fec[1].cors[ncor+1], &fec[1].cors[ncor],   textr_id, normal_shade_front);
                do_a_gpoly_gourad_bl(&fec[1].cors[ncor],   &fec[0].cors[ncor],   &fec[0].cors[ncor+1], textr_id, normal_shade_front);
            }
            if ((solidmsk_left & mask) == 0)
            {
                textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[sideoris[0].bottom_texture_index]);
                if (textr_id>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_id<15*TEXTURE_BLOCKS_COUNT+1364) textr_id=15*TEXTURE_BLOCKS_COUNT+1300+((textr_id-15*TEXTURE_BLOCKS_COUNT-1300+17*ncor)&63);
                do_a_gpoly_gourad_tr(&bec[0].cors[ncor+1], &fec[0].cors[ncor+1], &fec[0].cors[ncor],   textr_id, normal_shade_left);
                do_a_gpoly_gourad_bl(&fec[0].cors[ncor],   &bec[0].cors[ncor],   &bec[0].cors[ncor+1], textr_id, normal_shade_left);
            }
            if ((solidmsk_right & mask) == 0)
            {
                textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[sideoris[0].top_texture_index]);
                if (textr_id>=15*TEXTURE_BLOCKS_COUNT+1300 && textr_id<15*TEXTURE_BLOCKS_COUNT+1364) textr_id=15*TEXTURE_BLOCKS_COUNT+1300+((textr_id-15*TEXTURE_BLOCKS_COUNT-1300+17*ncor)&63);
                do_a_gpoly_gourad_tr(&fec[1].cors[ncor+1], &bec[1].cors[ncor+1], &bec[1].cors[ncor],   textr_id, normal_shade_right);
                do_a_gpoly_gourad_bl(&bec[1].cors[ncor],   &fec[1].cors[ncor],   &fec[1].cors[ncor+1], textr_id, normal_shade_right);
            }
        }
        if (pit)
            draw_abyss(cur_colmn, cur_mapblk, bec, fec, x, stl_y);
        if ((cur_colmn != unrev_colmn) && cur_cell->is_door) /* (an open door's blocks lose the door flag: the slab tells) */
            draw_plan_door_cubes(stl_x + xaval + xidx, stl_y, cur_colmn, bec, fec, false); /* endless: a door plan */

        ncor = floor_height_table[solidmsk_cur];
        if (ncor > 0)
        {
            if (render_map_flags & SlbAtFlg_Unexplored)
            {
                unsigned short textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, TEXTURE_LAND_MARKED_LAND);
                do_a_gpoly_unlit_tr(&bec[0].cors[ncor], &bec[1].cors[ncor], &fec[1].cors[ncor], textr_id);
                do_a_gpoly_unlit_bl(&fec[1].cors[ncor], &fec[0].cors[ncor], &bec[0].cors[ncor], textr_id);
            }
            else if ((render_map_flags & (SlbAtFlg_TaggedValuable|SlbAtFlg_Unexplored)) == 0)
            {
                /* The default fog cap is constant over this row. A custom
                 * texture pack or scrolling liquid still needs the full lookup. */
                unsigned short textr_id;
                const TbBool plain_fog = rows && !cur_cell->revealed && !cur_cell->tex_set;
                if (plain_fog && fog_top >= 0 && !erc_check && iso_fog != 2)
                {
                    texture_scroll = (struct Coord2d){0};
                    textr_id = fog_top;
                }
                else
                {
                    const struct CubeConfigStats *cubed = get_display_cube_stats(*(short *)((char *)&cur_colmn->floor_texture + 2 * ncor + 1), x, stl_y);
                    textr_id = engine_remap_top_texture_blocks(x, stl_y, cubed->texture_id[4]);
                    if (plain_fog)
                    {
                        if (fog_top >= 0 && (fog_top != textr_id || texture_scroll.x.val || texture_scroll.y.val))
                            ERRORLOG("Fog texture DIFFERENT at %ld,%ld", x, stl_y);
                        if (!get_abyss_liquid_scroll(get_display_cube_stats(game.top_cube[cubed->texture_id[4]], x, stl_y)))
                            fog_top = textr_id;
                    }
                }
                if (hidden)
                {
                    ++fog_caps;
                    if (faced || pit || ncor != cap || cur_colmn != unrev_colmn || textr_id != fog_top ||
                        texture_scroll.x.val || texture_scroll.y.val)
                        ERRORLOG("Fog geometry DIFFERENT");
                }
                // Top surface on full iso mode
                const int shade = ncor == 1 && gel_shadow(stl_x + xaval + xidx, stl_y) ? 0 : -1;
                poly_ground_at(stl_x + xaval + xidx, stl_y, (ncor == 1)); /* endless: ICE_SHADER edges */
                tile_top_active = tile_mode > 0 && rows && !vv_moving && shade < 0 &&
                    texture_scroll.x.val == 0 && texture_scroll.y.val == 0;
                do_a_gpoly_gourad_tr(&bec[0].cors[ncor], &bec[1].cors[ncor], &fec[1].cors[ncor], textr_id, shade);
                do_a_gpoly_gourad_bl(&fec[1].cors[ncor], &fec[0].cors[ncor], &bec[0].cors[ncor], textr_id, shade);
                tile_top_active = false;
                poly_ground = 0;
            } else
            if ((render_map_flags & SlbAtFlg_Valuable) != 0)
            {
                unsigned short textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, TEXTURE_LAND_MARKED_GOLD);
                do_a_gpoly_unlit_tr(&bec[0].cors[ncor], &bec[1].cors[ncor], &fec[1].cors[ncor], textr_id);
                do_a_gpoly_unlit_bl(&fec[1].cors[ncor], &fec[0].cors[ncor], &bec[0].cors[ncor], textr_id);
            }
        } else if (!cube_is_abyss(game.top_cube[cur_colmn->floor_texture])) {
            if ((render_map_flags & SlbAtFlg_Unexplored) == 0) {
                unsigned short textr_id = engine_remap_top_texture_blocks(stl_x + xaval + xidx, stl_y, cur_colmn->floor_texture);
                do_a_gpoly_gourad_tr(&bec[0].cors[0], &bec[1].cors[0], &fec[1].cors[0], textr_id, -1);
                do_a_gpoly_gourad_bl(&fec[1].cors[0], &fec[0].cors[0], &bec[0].cors[0], textr_id, -1);
            } else {
                unsigned short textr_id = engine_remap_texture_blocks(stl_x + xaval + xidx, stl_y, TEXTURE_LAND_MARKED_LAND);
                do_a_gpoly_unlit_tr(&bec[0].cors[0], &bec[1].cors[0], &fec[1].cors[0], textr_id);
                do_a_gpoly_unlit_bl(&fec[1].cors[0], &fec[0].cors[0], &bec[0].cors[0], textr_id);
            }
        }
        ncor = lintel_top_height[solidmsk_cur];
        if (ncor > 0)
        {
            struct CubeConfigStats * cubed;
            cubed = get_display_cube_stats(*(short *)((char *)&cur_colmn->floor_texture + 2 * ncor + 1), x, stl_y);
            unsigned short textr_id = engine_remap_top_texture_blocks(stl_x + xaval + xidx, stl_y, cubed->texture_id[4]);
            do_a_gpoly_gourad_tr(&bec[0].cors[ncor], &bec[1].cors[ncor], &fec[1].cors[ncor], textr_id, -1);
            do_a_gpoly_gourad_bl(&fec[1].cors[ncor], &fec[0].cors[ncor], &bec[0].cors[ncor], textr_id, -1);
        }
    }
    engine_poly_world = 0;
}

void draw_map_volume_box(long cor1_x, long cor1_y, long cor2_x, long cor2_y, long floor_height_z, unsigned char color)
{
    map_volume_box.visible = 1;
    map_volume_box.beg_x = cor1_x & 0xFFFFFF00;
    map_volume_box.beg_y = cor1_y & 0xFFFFFF00; /* (was 0xFFFF00: on an endless map, whose coordinates are far past 24 bits, the
                                                 box reached up from the map's edge - the trap cursor, 2026-11-19) */
    map_volume_box.end_x = cor2_x & 0xFFFFFF00;
    map_volume_box.end_y = cor2_y & 0xFFFFFF00;
    map_volume_box.floor_height_z = floor_height_z;
    map_volume_box.color = color;
}

/**
 * Some objects have a secondary sprite drawn on top, that is positioned relative to the original sprite and scaled differently.
 * @param jspr the base sprite
 * @param angle the camera angle at which sprite is shown
 * @param base_sprite_size the size of the sprite on the screen after camera zoom
 * @note Renders both the primary and secondary sprite. So both the torch and the flame.
  */
static void process_keeper_flame_on_sprite(struct BucketKindJontySprite* jspr, long angle, long base_sprite_size)
{
    struct Thing* thing = jspr->thing;
    struct ObjectConfigStats* objst;
    struct TrapConfigStats* trapst;
    struct FlameProperties flame;
    unsigned short animation_sprite;
    unsigned char current_frame;
    unsigned long nframe;
    long add_x, add_y;
    long scale = 0;
    if (thing_is_object(thing))
    {
        objst = get_object_model_stats(thing->model);
        flame = objst->flame;
    } else
    if (thing_is_deployed_trap(thing))
    {
        trapst = get_trap_model_stats(thing->model);
        flame = trapst->flame;
    }
    else
    {
        ERRORLOG("Thing %s is neither an object nor a flame.", thing_model_name(thing));
        return;
    }
    if (thing->sprite_size != 0)
    {
        scale = (flame.sprite_size * base_sprite_size / thing->sprite_size);
    }

    if (get_local_view_type() == PVT_DungeonTop)
    {
        add_x = (base_sprite_size * flame.td_add_x) >> 5;
        add_y = (base_sprite_size * flame.td_add_y) >> 5;
    }
    else
    {
        add_x = (base_sprite_size * flame.fp_add_x) >> 5;
        add_y = (base_sprite_size * flame.fp_add_y) >> 5;
    }

    //Object/Trap itself
    RendererClearDrawFlags(TRF_Transpar_Flags);
    EngineSpriteDrawUsingAlpha = 0;
    if (flag_is_set(thing->rendering_flags,TRF_Transpar_8))
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR8);
    if (flag_is_set(thing->rendering_flags, TRF_Transpar_4))
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR4);
    if (flag_is_set(thing->rendering_flags, TRF_Transpar_Alpha)) {
        EngineSpriteDrawUsingAlpha = 1;
        RendererAddDrawFlags(Lb_SPRITE_ALPHA_ADDITIVE);
    }
    animation_sprite = get_render_animation_sprite(world_display_thing_sprite(thing));
    current_frame = thing->current_frame;
    process_keeper_sprite(jspr->scr_x, jspr->scr_y, animation_sprite, angle, current_frame, base_sprite_size);

    //Flame
    RendererSetDrawFlags(0);
    EngineSpriteDrawUsingAlpha = 0;
    if (flame.transparency_flags == TRF_Transpar_8)
    {
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR8);
    }
    else if (flame.transparency_flags == TRF_Transpar_4)
    {
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR4);
    }
    else if (flame.transparency_flags == TRF_Transpar_Alpha)
    {
        EngineSpriteDrawUsingAlpha = 1;
        RendererAddDrawFlags(Lb_SPRITE_ALPHA_ADDITIVE);
    }
    unsigned short flame_sprite = get_render_animation_sprite(flame.animation_id);
    unsigned char flame_frames = keepersprite_frames(flame_sprite);
    if (flame_frames > 0) {
        nframe = (thing->index + get_gameturn() * flame.anim_speed / 256) % flame_frames;
        process_keeper_sprite(jspr->scr_x + add_x, jspr->scr_y + add_y, flame_sprite, angle, nframe, scale);
    }
}

/* The two submerged Fire Troll sprites are complete, pre-lit lava
 * surfaces. Match the replicated animation, including on thin clients
 * where the creature's AI phase need not be available. */
static TbBool fire_troll_dome(const struct Thing *thing)
{
    if (!thing_is_creature(thing) || !fire_troll_is_model(thing->model))
        return false;
    return thing->anim_sprite == get_td_animation_sprite(get_anim_id_("FIRE_TROLL_SUBMERGEDSTAND")) ||
           thing->anim_sprite == get_td_animation_sprite(get_anim_id_("FIRE_TROLL_SUBMERGEDAMBULATE"));
}

static unsigned short get_thing_shade(struct Thing* thing);
static void submit_gel_layer(TbBool held, int x, int y, unsigned short sprite, short angle,
    unsigned char frame, long scale)
{
    if (held)
        RendererSubmitKeeperHandSprite(x,y,sprite,angle,frame,scale,RendererGetDrawFlags());
    else
        process_keeper_sprite(x,y,sprite,angle,frame,scale);
}

/* Endless world: the Will-O-Wisp uses luminous masks in the dungeon, the
 * Hand and first person. Phase comes from the same clock across pose changes. */
static void draw_wisp(const struct Thing *t, TbBool held, int x, int y, unsigned short sprite, long scale)
{
    const unsigned short flags = RendererGetDrawFlags();
    const int alpha = EngineSpriteDrawUsingAlpha;
    const int frame = (get_gameturn() + t->index*7) % max(1,keepersprite_frames(sprite));
    EngineSpriteDrawUsingAlpha = 1;
    RendererSetDrawFlags(Lb_SPRITE_ALPHA_ADDITIVE);
    for (int i=0; i<3; ++i)
        submit_gel_layer(held,x,y,sprite,0,frame,max(1L,scale*(88+i*12)/100));
    RendererSetDrawFlags(flags);
    EngineSpriteDrawUsingAlpha = alpha;
}

/* Project a run between its two world points, then displace intermediate
 * knots perpendicular to its screen direction. Joins stay fixed as the arc
 * writhes. The narrow Shock and the travelling bolt share the same brush. */
static void draw_wisp_arc(const struct Thing *t, unsigned short sprite, long scale, TbBool bolt)
{
    const struct Coord3d *a = &t->mappos, *b = &t->shot.originpos;
    long ax,ay,bx,by,bucket;
    if (!engine_project_point_margin(a->x.val,a->y.val,a->z.val,512,&ax,&ay,&bucket) ||
        !engine_project_point_margin(b->x.val,b->y.val,b->z.val,512,&bx,&by,&bucket))
        return;
    static const int fade[] = {2,5,7,6,4,2,1};
    const int age = get_gameturn()-t->creation_turn;
    if (age < 0 || age >= 7 || scale <= 0)
        return;
    const float dx = bx-ax, dy = by-ay;
    const float length = max(1.0f,sqrtf(dx*dx+dy*dy));
    const int knots = bolt ? 6 : 11;
    const float wave = (bolt ? 0.17f : 0.07f)*scale;
    const long width = max(12L,bolt ? scale : scale*3/5);
    const int steps = clamp((int)(length*32/width),knots*2,192);
    float offsets[12] = {0};
    for (int j=1; j<knots; ++j)
    {
        const float ph = j*1.73f + j*j*.38f + t->index%37;
        offsets[j] = wave*(0.63f*sinf(ph+age*0.71f)+0.37f*sinf(ph*2-age*1.2f));
    }
    const int frame = min(fade[age],(int)keepersprite_frames(sprite))-1;
    if (frame < 0)
        return;
    for (int i=0; i<steps; ++i)
    {
        const float f = (float)i/steps;
        const int k = i*knots/steps;
        const float bend = (offsets[k]+(offsets[k+1]-offsets[k])*(f*knots-k))/length;
        const int x = ax + dx*f - dy*bend, y = ay + dy*f + dx*bend;
        process_keeper_sprite(x,y,sprite,0,frame,width);
        if (bolt && age < 5)
            process_keeper_sprite(x,y,sprite,0,frame,width);
    }
}

static TbBool project_unclipped(struct Coord3d *pos, int32_t *x, int32_t *y);
/* Project the bearing with the camera. Draw horizontal strips of one resting
 * frame along the stalk, with its root fixed and the crown bent furthest. */
static TbBool draw_seeking_eye(const struct Thing *t, int x, int y, unsigned short sprite, long scale)
{
    if (!world_mode_active() || undead_eye(t) || scale <= 0) return false;
    const struct Room *r = subtile_room_get(t->mappos.x.stl.num,t->mappos.y.stl.num);
    if (room_is_invalid(r) || r->kind != RoK_SCAVENGER ||
        (!r->bearing.tracking && r->bearing.progress != 10000) || (!r->bearing.dx && !r->bearing.dy)) return false;
    struct Coord3d tip=t->mappos;
    tip.x.val += (int)r->bearing.dx * COORD_PER_STL / 32767;
    tip.y.val += (int)r->bearing.dy * COORD_PER_STL / 32767;
    int32_t ax,ay,bx,by;
    struct Coord3d root=t->mappos;
    if (!project_unclipped(&root,&ax,&ay) || !project_unclipped(&tip,&bx,&by)) return false;
    struct SpriteScale base;
    int32_t idx;
    const unsigned char *data;
    int w,h;
    if (!resolve_keepersprite_cursor_geometry(x,y,sprite,0,0,scale,&base,&idx,&data,&w,&h) ||
        h <= 0 || h > 512 || idx < 0 || idx >= KEEPSPRITE_LENGTH || !base.frame_src_h) return false;
    const int height=max(1,h*base.frame_dst_h/base.frame_src_h);
    const double unit=1.0/max(1,pixel_size);
    const double dx=clamp((bx-ax)*unit,-0.55*height,0.55*height);
    const double dy=clamp((by-ay)*unit,-0.38*height,0.38*height);
    const unsigned flags=(RendererGetDrawFlags() & ~Lb_SPRITE_FLIP_HORIZ) |
        (dx>0 ? Lb_SPRITE_FLIP_HORIZ : 0);
    const unsigned char *remap=(flags & Lb_SPRITE_REMAP) ? lbSpriteReMapPtr : NULL;
    const int first=base.frame_y + base.content_y*base.frame_dst_h/base.frame_src_h;
    int top=first+(int)lround(dy);
    /* The eyeball stays round. Bend the flexible middle and leave the roots planted. */
    const int stride=max(1,h/60);
    for (int row=0; row<h; row+=stride)
    {
        const int lines=min(stride,h-row);
        const double f=clamp((0.90-(double)row/h)/0.62,0.0,1.0);
        const double g=clamp((0.90-(double)(row+lines)/h)/0.62,0.0,1.0);
        const int end=first+(row+lines)*height/h+(int)lround(dy*g*g*(3-2*g));
        if (end>top)
        {
            struct SpriteScale part=base;
            part.frame_x+=(int)lround(dx*f*f*(3-2*f));
            part.frame_src_h=lines;
            part.frame_dst_h=end-top;
            /* sprite_scale_axis starts each strip half a scaled texel down.
             * Cancel the integer part so consecutive strips share a boundary. */
            part.frame_y=top-part.frame_dst_h/(2*lines);
            part.content_y=0;
            RendererSubmitKeeperSprite(&part,data,w,lines,lines,flags,remap,0x10000000+(idx<<9)+row);
        }
        for (int i=0; i<lines; ++i)
        {
            int n;
            while ((n=(int8_t)*data++)!=0)
                if (n>0) data+=n;
        }
        top=end;
    }
    return true;
}

/* A second sprite follows the same deforming surface. Only the wet rim
 * emits light. The face keeps the game's translucent sprite blend. */
static void draw_gel_sprite(const struct Thing *t, TbBool held, int x, int y, unsigned short sprite, short angle,
    unsigned char frame, long scale)
{
    if (!held && t->class_id == TCls_Object && t->model == ObjMdl_ScavangeEye &&
        draw_seeking_eye(t,x,y,sprite,scale)) return;
    if (t->class_id == TCls_Creature && !strcmp(creature_code_name(t->model),"WILL_O_WISP") &&
        sprite == (held ? get_td_animation_sprite(get_anim_id_("WISP_LIGHT")) :
            get_render_animation_sprite(get_td_animation_sprite(get_anim_id_("WISP_LIGHT")))))
    {
        draw_wisp(t,held,x,y,sprite,scale);
        return;
    }
    if (t->class_id == TCls_EffectElem)
    {
        const char *name = effect_element_code_name(t->model);
        const TbBool bolt = !strcmp(name,"EFFECTELEMENT_WISP_BOLT");
        if (bolt || !strcmp(name,"EFFECTELEMENT_WISP_SHOCK"))
        {
            draw_wisp_arc(t,sprite,scale,bolt);
            return;
        }
    }
    const TbBool dead_shadow = t->class_id == TCls_DeadCreature && strcmp(creature_code_name(t->model),"SHADOW") == 0;
    if (dead_shadow || (t->class_id == TCls_Creature && is_shadow(t) && !creature_under_spell_effect(t,CSAfF_Chicken)))
    {
        int mist_frame;
        int fog = get_anim_id_(dead_shadow ? "SHADOW_BURST" : "SHADOW_MIST");
        if (dead_shadow)
        {
            /* Only the picture disappears. No shot, damage, spell cast or change
             * to the body's resurrection window. Never replay on old remains. */
            if (t->active_state != DCrSt_Dying) return;
            mist_frame = (GameTurnDelta)(get_gameturn() - t->creation_turn);
            if (mist_frame < 0) return;
            if (mist_frame < 8)
            {
                const int td = get_td_animation_sprite(get_anim_id_("SHADOW_VANISH"));
                const int pose = held ? td : get_render_animation_sprite(td);
                if (td > 0 && keepersprite_frames(pose) >= 12)
                    submit_gel_layer(held,x,y,pose,angle,mist_frame * 11 / 7,scale);
            }
            if (fog <= 0 || mist_frame >= keepersprite_frames(get_td_animation_sprite(fog))) return;
        }
        else
        {
            /* The smoke has its own clock. Never restart it on a change of pose. */
            mist_frame = shadow_mist_frame(t);
            if (mist_frame < 0 && !held) return;
            submit_gel_layer(held,x,y,sprite,angle,frame,scale);
        }
        if (fog > 0 && mist_frame >= 0)
        {
            const unsigned short saved_flags = RendererGetDrawFlags();
            const int saved_alpha = EngineSpriteDrawUsingAlpha;
            EngineSpriteDrawUsingAlpha = 1;
            RendererSetDrawFlags(Lb_SPRITE_ALPHA_ADDITIVE);
            int td = get_td_animation_sprite(fog);
            submit_gel_layer(held,x,y,held ? td : get_render_animation_sprite(td),0,mist_frame,scale);
            RendererSetDrawFlags(saved_flags);
            EngineSpriteDrawUsingAlpha = saved_alpha;
        }
        return;
    }
    if ((t->class_id != TCls_Creature && t->class_id != TCls_DeadCreature) ||
        strcmp(creature_code_name(t->model), "GELATINOUS_CUBE") != 0)
    {
        submit_gel_layer(held,x,y,sprite,angle,frame,scale);
        return;
    }
    static unsigned char tint[256], identity[256], mask[256];
    static TbBool made = false;
    if (!made)
    {
        static const struct SpriteRecolour jade = {169.0f, 0.64f, 0.04f, 0.96f, 0.04f};
        for (int i = 0; i < 256; ++i)
        {
            tint[i] = identity[i] = i;
            mask[i] = 1;
        }
        tint[0] = 17;
        sprite_recolour_register(tint, identity, mask, &jade);
        made = true;
    }
    const unsigned short flags = RendererGetDrawFlags();
    unsigned char *previous = lbSpriteReMapPtr;
    const int alpha = EngineSpriteDrawUsingAlpha;
    lbSpriteReMapPtr = tint;
    /* Software's remap path is opaque. Its regular blend uses the green source ramp. */
    RendererSetDrawFlags(RendererIsGPUBackend() ? Lb_SPRITE_REMAP | Lb_SPRITE_TRANSPAR4 : Lb_SPRITE_TRANSPAR4);
    submit_gel_layer(held,x,y,sprite,angle,frame,scale);
    const char *const poses[][2] = {{"GEL_STAND","RIM_GEL_STAND"},{"GEL_AMBULATE","RIM_GEL_AMBULATE"},
        {"GEL_HELD","RIM_GEL_HELD"},{"GEL_HIT","RIM_GEL_HIT"},{"GEL_DROPDEAD","RIM_GEL_DROPDEAD"}};
    for (unsigned int i=0; i<sizeof(poses)/sizeof(poses[0]); ++i)
    {
        const int pose = get_td_animation_sprite(get_anim_id_(poses[i][0]));
        if (sprite != (held ? pose : get_render_animation_sprite(pose))) continue;
        const int rim = get_anim_id_(poses[i][1]);
        if (rim <= 0) break;
        EngineSpriteDrawUsingAlpha = 1;
        RendererSetDrawFlags(Lb_SPRITE_ALPHA_ADDITIVE);
        const int edge = get_td_animation_sprite(rim);
        submit_gel_layer(held,x,y,held ? edge : get_render_animation_sprite(edge),angle,frame,scale);
        break;
    }
    RendererSetDrawFlags(flags);
    lbSpriteReMapPtr = previous;
    EngineSpriteDrawUsingAlpha = alpha;
}

void draw_held_creature_sprite(const struct Thing *thing, short x, short y, unsigned short sprite,
    unsigned char frame, long scale)
{
    draw_gel_sprite(thing, true, x, y, sprite, 0, frame, scale);
}

static TbBool drawing_mirror_image = false;

// The mod supplies softened versions of the combat poses with identical timing and pivots.
static unsigned short mirror_image_sprite(unsigned short sprite)
{
    static const char *const poses[][2] = {
        {"FELF_STAND", "FELF_MIST_STAND"}, {"FELF_AMBULATE", "FELF_MIST_AMBULATE"},
        {"FELF_ATTACK", "FELF_MIST_ATTACK"}, {"FELF_CASTSPELL", "FELF_MIST_CASTSPELL"},
        {"FELF_GOTHIT", "FELF_MIST_GOTHIT"}, {"FELF_GOTSLAPPED", "FELF_MIST_GOTSLAPPED"},
    };
    for (unsigned int i = 0; i < sizeof(poses) / sizeof(poses[0]); ++i)
    {
        if (sprite == get_render_animation_sprite(get_anim_id_(poses[i][0])))
        {
            const int mist = get_anim_id_(poses[i][1]);
            if (mist > 0)
                return get_render_animation_sprite(mist);
        }
    }
    return sprite;
}

// Endless Keeper: draw the same pose in screen space, with no extra bodies in the tunnel.
// Alternating left and right leaves the inner pair after the first two hits.
static void draw_mirror_images(const struct Thing *thing, int x, int y, unsigned short sprite, short angle,
    unsigned char frame, long scale)
{
    if (thing->class_id != TCls_Creature)
        return;
    const struct CreatureControl *ctrl = creature_control_get_from_thing(thing);
    const unsigned int images = MIRROR_IMAGE_BITS(ctrl->spell_flags);
    if (!images)
        return;
    static unsigned char tint[256], identity[256], mask[256], mist[256 * 256];
    sprite = mirror_image_sprite(sprite);
    static TbBool made = false;
    if (!made)
    {
        static const struct SpriteRecolour ice = {204.0f, 0.0f, 0.42f, 0.76f, 0.24f};
        for (int i = 0; i < 256; i++)
        {
            identity[i] = i;
            mask[i] = 1;
            const int v = max(engine_palette[i*3], max(engine_palette[i*3+1], engine_palette[i*3+2]));
            tint[i] = 85 + min(10, (v * 11) / 64);
        }
        // The stock ghost table uses thirds. Build just the eleven blend rows used for the images.
        for (int fg = 85; fg <= 95; ++fg)
        {
            const unsigned char *a = &engine_palette[3 * fg];
            for (int bg = 0; bg < 256; ++bg)
            {
                const unsigned char *b = &engine_palette[3 * bg];
                const int opacity = KFX_MIRROR_IMAGE_OPACITY_PERCENT;
                unsigned char rgb[3];
                for (int c = 0; c < 3; c++)
                    rgb[c] = (a[c] * opacity + b[c] * (100 - opacity) + 50) / 100;
                mist[(fg << 8) | bg] = LbPaletteFindColour(engine_palette, rgb[0], rgb[1], rgb[2]);
            }
        }
        sprite_recolour_register(tint, identity, mask, &ice);
        made = true;
    }
    const unsigned short flags = RendererGetDrawFlags();
    unsigned char *remap = lbSpriteReMapPtr;
    // Cap the width so the outstretched bow and the cloak do not move the doubles outwards.
    const struct KeeperSprite *frame_info = keepersprite_array(sprite);
    if (!frame_info)
        return;
    const int width = min(frame_info->FrameWidth, 36);
    const int distance = max(1, (width * scale + 24) / 48);
    unsigned char *previous_ghost = render_ghost;
    render_ghost = mist;
    const unsigned char pickable = thing_being_displayed_is_creature;
    thing_being_displayed_is_creature = 0;
    drawing_mirror_image = true;
    lbSpriteReMapPtr = tint;
    RendererSetDrawFlags(Lb_SPRITE_REMAP | Lb_SPRITE_TRANSPAR4);
    for (int i = 3; i >= 0; --i)
    {
        if (!(images & (1u << i)))
            continue;
        const int at = x + ((i & 1) ? 1 : -1) * (1 + i / 2) * distance;
        process_keeper_sprite(at, y, sprite, angle, frame, scale);
    }
    drawing_mirror_image = false;
    thing_being_displayed_is_creature = pickable;
    render_ghost = previous_ghost;
    RendererSetDrawFlags(flags);
    lbSpriteReMapPtr = remap;
}

/** Endless: the ally a possessed creature aims at in a World Boss fight (its support spells' target, 2026-11-30): a
 *  yellow edge round it - its sprite drawn four times a little off, all in one yellow, just before the sprite itself. */
static void draw_support_outline(const struct Thing *thing, short x, short y, unsigned short kspr_base, short angle,
    unsigned char frame, long scale)
{
    if ((thing->class_id != TCls_Creature) || !world_boss_support_outlined(thing))
        return;
    const unsigned short flg_now = RendererGetDrawFlags();
    unsigned char *remap_now = lbSpriteReMapPtr;
    const int d = max(2, units_per_pixel * 3 / 32); /* (2 pixels at 720p, 4 at 1440p) */
    RendererSetDrawFlags(Lb_SPRITE_REMAP);
    lbSpriteReMapPtr = (unsigned char *)world_boss_support_outline_remap();
    process_keeper_sprite(x - d, y, kspr_base, angle, frame, scale);
    process_keeper_sprite(x + d, y, kspr_base, angle, frame, scale);
    process_keeper_sprite(x, y - d, kspr_base, angle, frame, scale);
    process_keeper_sprite(x, y + d, kspr_base, angle, frame, scale);
    RendererSetDrawFlags(flg_now);
    lbSpriteReMapPtr = remap_now;
}

/** SPRITE_RELIEF (2026-12-02): where the light on this thing's sprite comes from. The lights near it (static and
 *  moving, walked as find_closest_lights() does) are summed as directions, each weighted by its intensity and how far
 *  inside its radius the thing stands, so lights on opposite sides cancel; the camera's rotation (camera_matrix, the
 *  rotation part of rotpers) turns the sum into screen space: x right, y down, z toward the viewer. */
static void sprite_relief_light(const struct Thing *thing)
{
    if (sprite_relief_level == 0 || fire_troll_dome(thing))
        return;
    const double tx = thing->mappos.x.val, ty = thing->mappos.y.val, tz = thing->mappos.z.val + 160.0;
    double sx = 0.0, sy = 0.0, sz = 0.0, total = 0.0;
    const long lists[2] = {game.thing_lists[TngList_StaticLights].index, game.thing_lists[TngList_DynamLights].index};
    for (int li = 0; li < 2; li++)
    {
        long i = lists[li];
        unsigned long k = 0;
        while (i > 0)
        {
            const struct Light *lgt = &game.lish.lights[i];
            i = lgt->next_in_list;
            if (++k > LIGHTS_COUNT)
                break;
            if (((lgt->flags & LgtF_Allocated) == 0) || (lgt->radius == 0) || (lgt->intensity == 0))
                continue;
            const double dx = (double)lgt->mappos.x.val - tx;
            const double dy = (double)lgt->mappos.y.val - ty;
            const double dz = (double)lgt->mappos.z.val - tz;
            const double r = lgt->radius;
            if ((dx >= r) || (dx <= -r) || (dy >= r) || (dy <= -r))
                continue;
            const double dist = sqrt(dx * dx + dy * dy + dz * dz);
            if ((dist < 96.0) || (dist >= r))   // its own light, or out of reach
                continue;
            const double fall = 1.0 - dist / r;
            const double w = (lgt->intensity / 32.0) * fall * fall;
            sx += w * dx / dist;
            sy += w * dy / dist;
            sz += w * dz / dist;
            total += w;
        }
    }
    if (total <= 0.0)
        return;
    // engine coordinates: x = map x, y = height, z = -map y
    const double ex = sx, ey = sz, ez = -sy;
    const double cx = camera_matrix.r[0].v[0] * ex + camera_matrix.r[0].v[1] * ey + camera_matrix.r[0].v[2] * ez;
    const double cy = camera_matrix.r[1].v[0] * ex + camera_matrix.r[1].v[1] * ey + camera_matrix.r[1].v[2] * ez;
    const double cz = camera_matrix.r[2].v[0] * ex + camera_matrix.r[2].v[1] * ey + camera_matrix.r[2].v[2] * ez;
    const double len = sqrt(cx * cx + cy * cy + cz * cz);
    if (len <= 0.0)
        return;
    const double strength = sqrt(sx * sx + sy * sy + sz * sz);
    RendererSetCurrentSpriteLight((float)(cx / len), (float)(-cy / len), (float)(-cz / len),
                                  (float)((strength > 1.0) ? 1.0 : strength));
}

void draw_fastview_mapwho(struct Camera *cam, struct BucketKindJontySprite *jspr)
{
    unsigned short flg_mem;
    unsigned char alpha_mem;
    const struct UserState *ustate = get_user_state(get_displayed_user());
    struct ObjectConfigStats* objst;
    struct Thing *thing = jspr->thing;
    unsigned short animation_sprite;
    unsigned char current_frame;
    short angle;
    RendererBeginWorldSpriteCapture((int32_t)jspr->bucket_idx);
    flg_mem = RendererGetDrawFlags();
    alpha_mem = EngineSpriteDrawUsingAlpha;
    animation_sprite = get_render_animation_sprite(world_display_thing_sprite(thing));
    current_frame = thing->current_frame;
    if (keepersprite_rotable(animation_sprite))
    {
        angle = thing->move_angle_xy - cam->rotation_angle_x; // rotation_angle_x maybe short
    }
    else
    {
        angle = thing->move_angle_xy;
    }

    switch(thing->rendering_flags & TRF_Transpar_Alpha)
    {
        case TRF_Transpar_8:
            RendererAddDrawFlags(Lb_SPRITE_TRANSPAR8);
            break;
        case TRF_Transpar_4:
            RendererAddDrawFlags(Lb_SPRITE_TRANSPAR4);
            break;
        default:
            break;
    }
    unsigned short shade_intensity = 0x2000;
    if ( !(thing->rendering_flags & TRF_Unshaded) )
        shade_intensity = get_thing_shade(thing);
    shade_intensity >>= 8;

    int size_on_screen = thing->sprite_size * (int)((((int64_t)camera_zoom << 13) / 0x10000) / pixel_size) / 0x10000;
    const unsigned char *book_remap = world_book_draw_remap(thing, shade_intensity); /* endless: a book's grade colour */
    const unsigned char *splash_remap = world_water_splash_remap(thing, shade_intensity); /* endless: the water's colour */
    if (splash_remap == NULL)
        splash_remap = world_creature_skin_remap(thing, shade_intensity); /* endless: the Sahuagin's blue-grey skin */
    if ( thing->rendering_flags & TRF_Tint_Flags )
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP);
        lbSpriteReMapPtr = &pixmap.ghost[256 * creature_display_tint(thing)];
    }
    else if (book_remap != NULL)
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP);
        lbSpriteReMapPtr = (unsigned char *)book_remap;
    }
    else if (splash_remap != NULL)
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP);
        lbSpriteReMapPtr = (unsigned char *)splash_remap;
    }
    else if ( shade_intensity == 0x2000 )
    {
        RendererClearDrawFlags(Lb_SPRITE_REMAP);
    }
    else
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP);
        lbSpriteReMapPtr = &pixmap.fade_tables[shade_intensity << 8];
    }

    EngineSpriteDrawUsingAlpha = 0;
    switch (thing->rendering_flags & (TRF_Transpar_Flags))
    {
        case TRF_Transpar_8:
            RendererAddDrawFlags(Lb_SPRITE_TRANSPAR8);
            RendererClearDrawFlags(Lb_SPRITE_REMAP);
            break;
        case TRF_Transpar_4:
            RendererAddDrawFlags(Lb_SPRITE_TRANSPAR4);
            RendererClearDrawFlags(Lb_SPRITE_REMAP);
            break;
        case TRF_Transpar_Alpha:
            EngineSpriteDrawUsingAlpha = 1;
            RendererAddDrawFlags(Lb_SPRITE_ALPHA_ADDITIVE);  // see power_hand.c's identical precedent
            RendererClearDrawFlags(Lb_SPRITE_REMAP);
            break;
    }
    if ((splash_remap != NULL) && ((thing->rendering_flags & TRF_Transpar_Flags) != TRF_Transpar_Alpha))
    {
        /* endless: a splash keeps the water's colour see-through too (OpenGL and Vulkan blend and remap at once) */
        RendererAddDrawFlags(Lb_SPRITE_REMAP);
        lbSpriteReMapPtr = (unsigned char *)splash_remap;
    }

    if ((thing->class_id == TCls_Creature)
        || (thing->class_id == TCls_Object)
        || (thing->class_id == TCls_DeadCreature)
        || (ustate->work_state == PSt_QueryAll))
    {
        if ((local_state.local_thing_under_hand == thing->index) && ((get_gameturn() % (4 * gui_blink_rate)) >= 2 * gui_blink_rate)) {
            RendererAddDrawFlags(Lb_SPRITE_REMAP);
            lbSpriteReMapPtr = white_pal;
        } else {
            if (wb_hit_flash(thing))
            {
                RendererAddDrawFlags(Lb_SPRITE_REMAP);
                lbSpriteReMapPtr = red_pal;
            }
        }
        thing_being_displayed_is_creature = 1;
        thing_being_displayed = thing;
    } else
    {
        thing_being_displayed_is_creature = 0;
        thing_being_displayed = NULL;
    }
    {
        int wants_outline = (g_renderer_settings.creature_outline_class_mask >> thing->class_id) & 1u;
        if ((ustate->view_type == PVT_CreatureContrl) || (ustate->view_type == PVT_CreaturePasngr))
            wants_outline = 0;
        RendererSetCurrentSpriteContext((int)thing->owner, wants_outline);
        sprite_relief_light(thing);
    }

    if (animation_sprite_id_invalid(animation_sprite))
    {
        ERRORLOG("Invalid graphic Id %d from model %d, class %d", (int)animation_sprite, (int)thing->model, (int)thing->class_id);
        RendererSetDrawFlags(flg_mem);
        EngineSpriteDrawUsingAlpha = alpha_mem;
        return;
    }
    TbBool flame_on_sprite = false;
    TbBool is_shown = true;
    if (thing_is_object(thing))
    {
        objst = get_object_model_stats(thing->model);
        if (objst->flame.animation_id != 0)
        {
            flame_on_sprite = true;
            process_keeper_flame_on_sprite(jspr, angle, size_on_screen);
        }
    }
    else
    {
        if (thing->class_id == TCls_Trap)
        {
            is_shown = !game.conf.trapdoor_conf.trap_cfgstats[thing->model].hidden;
            if (is_shown || thing->trap.revealed)
            {
                struct TrapConfigStats* trapst = get_trap_model_stats(thing->model);
                if ((trapst->flame.animation_id != 0) && (thing->trap.num_shots != 0))
                {
                    flame_on_sprite = true;
                    process_keeper_flame_on_sprite(jspr, angle, size_on_screen);
                }
            }
        }
        else
        {
            is_shown = ((thing->rendering_flags & TRF_Invisible) == 0);
        }
    }
    if (!flame_on_sprite)
    {
        if (is_shown || get_my_player()->id_number == thing->owner || thing->trap.revealed)
        {
            draw_mirror_images(thing, jspr->scr_x, jspr->scr_y, animation_sprite, angle, current_frame, size_on_screen);
            draw_support_outline(thing, jspr->scr_x, jspr->scr_y, animation_sprite, angle, current_frame, size_on_screen);
            draw_gel_sprite(thing, false, jspr->scr_x, jspr->scr_y, animation_sprite, angle, current_frame, size_on_screen);
        }
    }
    RendererSetDrawFlags(flg_mem);
    EngineSpriteDrawUsingAlpha = alpha_mem;
    // Reset so next doesn't inhherit the outline setting
    RendererSetCurrentSpriteContext(-1, 0);
}

void draw_engine_number(struct BucketKindFloatingGoldText *num)
{
    unsigned short flg_mem;
    const struct TbSprite *spr;
    long remaining_digits;
    long ndigits;
    long w;
    long h;
    long pos_x;

    // 1st argument: the scale when fully zoomed out. 2nd argument: the scale at base level zoom
    float scale_by_zoom = LbLerp(0.15, 1.00, hud_scale);

    flg_mem = RendererGetDrawFlags();
    RendererClearDrawFlags(Lb_SPRITE_FLIP_HORIZ);
    spr = get_button_sprite(GBS_fontchars_number_dig0);
    w = scale_ui_value(spr->SWidth) * scale_by_zoom;
    h = scale_ui_value(spr->SHeight) * scale_by_zoom;
    struct Camera *active_cam = get_local_active_camera();
    if (active_cam != NULL && (active_cam->view_mode == PVM_IsoWibbleView || active_cam->view_mode == PVM_FrontView || active_cam->view_mode == PVM_IsoStraightView)) {
        // Count digits to be displayed
        ndigits=0;
        for (remaining_digits = num->lvl; remaining_digits > 0; remaining_digits /= 10)
            ndigits++;
        if (ndigits > 0)
        {
            // Show the digits
            pos_x = w*(ndigits-1)/2 + num->x;
            for (remaining_digits = num->lvl; remaining_digits > 0; remaining_digits /= 10)
            {
                spr = get_button_sprite((remaining_digits%10) + GBS_fontchars_number_dig0);
                LbSpriteDrawScaled(pos_x, num->y - h, spr, w, h);

                pos_x -= w;
            }
        }
    }
    RendererSetDrawFlags(flg_mem);
}

void draw_engine_room_flagpole(struct BucketKindRoomFlag *rflg)
{
    RendererClearDrawFlags(Lb_SPRITE_FLIP_HORIZ);

    struct Room *room = room_get(rflg->lvl);
    if (!room_exists(room) || !room_can_have_ensign(room->kind)) {
        return;
    }
    const struct Camera *cam = get_local_active_camera();

    if (
        cam->view_mode == PVM_IsoWibbleView ||
        cam->view_mode == PVM_FrontView ||
        cam->view_mode == PVM_IsoStraightView
    ) {
        if (settings.roomflags_on)
        {
            int deltay, height, zoom_factor;
            // 1st argument: the scale when fully zoomed out. 2nd argument: the scale at base level zoom
            float scale_by_zoom = LbLerp(0.15, 1.00, hud_scale);

            if (cam->view_mode == PVM_FrontView) {
                zoom_factor = 4094*scale_by_zoom;
                deltay = (zoom_factor << 7 >> 13) * units_per_pixel_ui_base / 16;
                height = ((2 * (71 * zoom_factor) >> 13) * units_per_pixel_ui_base + 8) / 16;
            } else {
                zoom_factor = camera_zoom;
                deltay = (zoom_factor << 7 >> 13);
                height = (2 * (71 * zoom_factor) >> 13) + 8;
            }

            LbDrawBox(rflg->x,
                      rflg->y - deltay,
                      ((4*scale_by_zoom) * units_per_pixel_ui_base + 8) / 16,
                      height,
                      colours[3][1][0]);
            LbDrawBox(rflg->x + (2*scale_by_zoom) * (units_per_pixel_ui_base) / 16,
                      rflg->y - deltay,
                      ((2*scale_by_zoom) * units_per_pixel_ui_base + 8) / 16,
                      height,
                      colours[1][0][0]);
        }
    }
}

/**
 * Selects index of a sprite used to show creature health flower.
 * @param thing
 */
static unsigned short choose_health_sprite(struct Thing* thing)
{
    struct CreatureControl *cctrl;
    cctrl = creature_control_get_from_thing(thing);
    HitPoints health;
    HitPoints maxhealth;
    health = thing->health;
    maxhealth = cctrl->max_health;

    if ((maxhealth <= 0) || (health <= 0))
    {
        return get_player_colored_button_sprite_idx(GBS_creature_flower_health_r1,thing->owner);
    } else
    if (health >= maxhealth)
    {
        return get_player_colored_button_sprite_idx(GBS_creature_flower_health_r1,thing->owner) - 7;
    } else
    {
        return get_player_colored_button_sprite_idx(GBS_creature_flower_health_r1,thing->owner) - (8 * health / maxhealth);
    }
}

void fill_status_sprite_indexes(struct Thing *thing, struct CreatureControl *cctrl, short *health_spridx,
                                short *state_spridx, short *anger_spridx)
{
    (*health_spridx) = choose_health_sprite(thing);
    if (is_my_player_number(thing->owner))
    {
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR4);
        if (get_gameturn() - cctrl->thought_bubble_last_turn_drawn == 1)
        {
            if (cctrl->thought_bubble_display_timer < 40) {
                cctrl->thought_bubble_display_timer++;
            }
        } else {
            if (get_gameturn() - cctrl->thought_bubble_last_turn_drawn > 1) {
                cctrl->thought_bubble_display_timer = 0;
            }
        }
        cctrl->thought_bubble_last_turn_drawn = get_gameturn();
        if (cctrl->thought_bubble_display_timer >= 40)
        {
            struct CreatureStateConfig *stati;
            stati = get_creature_state_with_task_completion(thing);
            if (!stati->blocks_all_state_changes)
            {
                if (creature_under_spell_effect(thing, CSAfF_MadKilling))
                {
                    stati = &game.conf.crtr_conf.states[CrSt_MadKillingPsycho];
                }
                else if (anger_is_creature_livid(thing))
                {
                    stati = &game.conf.crtr_conf.states[CrSt_CreatureLeavingDungeon];
                }
                else if (creature_is_called_to_arms(thing))
                {
                    stati = &game.conf.crtr_conf.states[CrSt_ArriveAtCallToArms];
                }
                else if (creature_is_at_alarm(thing))
                {
                    stati = &game.conf.crtr_conf.states[CrSt_ArriveAtAlarm];
                }
                else if (anger_is_creature_angry(thing))
                {
                    stati = &game.conf.crtr_conf.states[CrSt_PersonSulkAtLair];
                }
                else if (hunger_is_creature_hungry(thing))
                {
                    stati = &game.conf.crtr_conf.states[CrSt_CreatureArrivedAtGarden];
                }
                else if ((undead_player_creature(thing) ? creature_needs_blood_healing(thing) : creature_requires_healing(thing)) && !world_boss_holds_needs(thing)) /* endless: no sleep or pay at a World Boss fight */
                {
                    stati = &game.conf.crtr_conf.states[CrSt_CreatureSleep];
                }
                else if (cctrl->paydays_owed && !world_boss_holds_needs(thing))
                {
                    stati = &game.conf.crtr_conf.states[CrSt_CreatureWantsSalary];
                }
                else
                {
                    stati = get_creature_state_with_task_completion(thing);
                }
                if ((*(short *)&stati->display_thought_bubble == 1) || (thing_pointed_at == thing))
                {
                    (*state_spridx) = stati->sprite_idx;
                }
                switch (anger_get_creature_anger_type(thing))
                {
                case AngR_NotPaid:
                    if ((cctrl->paydays_owed <= 0) && (cctrl->paydays_advanced >= 0))
                    {
                        (*anger_spridx) = GBS_creature_states_angry;
                    }
                    else
                    {
                        (*anger_spridx) = GBS_creature_states_getgold;
                    }
                    break;
                case AngR_Hungry:
                    (*anger_spridx) = GBS_creature_states_hungry;
                    break;
                case AngR_NoLair:
                    (*anger_spridx) = undead_player_creature(thing) ? GBS_creature_states_angry : GBS_creature_states_sleep;
                    break;
                case AngR_Other:
                    (*anger_spridx) = GBS_creature_states_angry;
                    break;
                default:
                    break;
                }
            }
        }
    }
}

static void draw_seal(struct Thing *door);
static void heart_shield(const struct Thing *heart,TbBool gpu);

static void blood_heal_streaks(const struct Thing *thing, const struct Coord3d *pos, TbBool gpu);

void draw_status_sprites(long scrpos_x, long scrpos_y, struct Thing *thing)
{
    struct PlayerInfo *player = get_my_player();
    const struct Camera *cam = get_local_active_camera();
    if (cam == NULL)
    {
        return;
    }
    if (thing_is_creature(thing) && !RendererIsGPUBackend() && creature_control_get_from_thing(thing)->death_aura_until)
        heart_shield(thing,false);
    if (undead_heart_guarded(thing))
    {
        heart_shield(thing,false);
        return;
    }
    if (undead_sealed(thing))
    {
        draw_seal(thing);
        return;
    }
    if (dm_heart_bar(thing))
    {
        const HitPoints top = get_thing_max_health(thing);
        if (top <= 0 || !local_state.show_gui)
            return;
        if (cam->view_mode == PVM_FrontView)
            scrpos_y -= (int)(96.0 * camera_zoom / FRONTVIEW_CAMERA_ZOOM_MAX);
        const int width = max(54, (54 * units_per_pixel_ui_base + 8) / 16);
        const int height = max(3, width / 18);
        const int unit = max(1, width / 90);
        const int x = scrpos_x - width / 2, y = scrpos_y - height;
        const int filled = max(1, (int)((int64_t)width * min(thing->health, top) / top));
        const int color = filled <= width / 4 ? colours[15][2][1] :
            filled <= width / 2 ? colours[15][11][1] : colours[3][14][4];
        const unsigned short flags = RendererGetDrawFlags();
        RendererSetDrawFlags(0);
        LbDrawBox(x - unit, y - unit, width + 2 * unit, height + 2 * unit, colours[0][0][0]);
        LbDrawBox(x, y, width, height, colours[3][3][3]);
        LbDrawBox(x, y, filled, height, color);
        for (int i = 1; i < 10; ++i)
            LbDrawBox(x + width * i / 10 - unit, y, unit, height, colours[0][0][0]);
        char label[32];
        snprintf(label, sizeof(label), "%ld/%ld", (long)thing->health, (long)top);
        const int cap = max(8, width / 9);
        const int ty = y - cap - 4 * unit;
        const int tw = min(width, world_window_plain_width(label, cap));
        if (ty >= 0 && x >= 0 && x + width <= MyScreenWidth && y < MyScreenHeight)
        {
            LbDrawBox(scrpos_x - tw / 2 - 2 * unit, ty - unit, tw + 4 * unit, cap + 3 * unit, colours[0][0][0]);
            world_window_plain(x, ty, width, cap, 1, world_window_ink(WwI_Bright), label);
        }
        RendererSetDrawFlags(flags);
        return;
    }
    if (undead_eye(thing) || objective_flower(thing))
    {
        const int full = thing->valuable.gold_stored;
        const int petal = objective_flower(thing) ? min(7,8*thing->health/full) : undead_eye_petals(thing);
        int idx = get_player_colored_button_sprite_idx(GBS_creature_flower_health_r1, thing->owner) - petal;
        const struct TbSprite *spr = get_button_sprite(idx);
        const int scale = max(32, (int)(units_per_pixel_ui_base * 2 * LbLerp(0.15, 1.0, hud_scale)));
        if (cam->view_mode == PVM_FrontView)
            scrpos_y -= (int)(96.0 * camera_zoom / FRONTVIEW_CAMERA_ZOOM_MAX);
        int w = max(22, (creature_status_size * spr->SWidth * scale) / 512);
        int h = max(22, (creature_status_size * spr->SHeight * scale) / 512);
        if (objective_flower(thing) && thing->last_turn_damaged)
        {
            GameTurn age = get_gameturn() - thing->last_turn_damaged;
            if (age < 6) { w += w*(6-age)/30; h += h*(6-age)/30; }
        }
        unsigned short saved = RendererGetDrawFlags();
        RendererSetDrawFlags(0);
        /* Black petals need a light edge on the dark stone floor. No level glyph. */
        int rim = max(1, w/22);
        LbSpriteDrawScaledOneColour(scrpos_x - w/2 - rim, scrpos_y - h - rim, spr,
            w + 2*rim, h + 2*rim, colours[13][12][10]);
        LbSpriteDrawScaled(scrpos_x - w/2, scrpos_y - h, spr, w, h);
        RendererSetDrawFlags(saved);
        return;
    }

    if (forest_tall_at_feet(thing) && players_are_enemies(player->id_number,thing->owner))
    {
        const struct CreatureControl *cc=creature_control_get_from_thing(thing);
        if (!creature_control_invalid(cc))
        {
            if (!cc->combat_flags) return;
        }
    }
    if (world_boss_is_active(thing) || world_lion_stage(thing))
        return; /* endless: a World Boss's health is the bar at the top of the screen */
    if (creature_submerge_look(thing) == SubLook_Hidden)
        return; /* endless: under water nothing shows where it is (creature_submerge.c) */
    if ((thing->flags & TAF_BloodyHeal) && thing_is_creature(thing) &&
        (!RendererIsGPUBackend() || cam->view_mode == PVM_FrontView))
    {
        const struct ThingInterpolateResult interp = interpolate_thing(thing);
        blood_heal_streaks(thing,&interp.mappos,false);
    }
    world_boss_support_status_at(thing, scrpos_x, scrpos_y); /* endless: an aimed ally's bar goes over its head */

    float scale_by_zoom;
    int base_size = creature_status_size * 256;
    const unsigned char view_type = get_local_view_type();
    if (view_type == PVT_MapScreen)
    {
        scale_by_zoom = 1;
    } else
    if ((view_type == PVT_CreatureContrl) || (view_type == PVT_CreaturePasngr))
    {
        return;
    } else
    {
        // 1st argument: the scale when fully zoomed out. 2nd argument: the scale at base level zoom.
        scale_by_zoom = LbLerp(0.15, 1.00, hud_scale);
    }

    unsigned short flg_mem;

    flg_mem = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    if (view_type != PVT_MapScreen) /* endless: the "silenced" mark of Consecrated Ground, shown at all times */
        world_consecrate_status_at(thing, scrpos_x, scrpos_y, (long)(units_per_pixel_ui_base * 2 * scale_by_zoom));
    const TbBool marked = (view_type != PVT_MapScreen) && world_reincarnation_marked(thing);
    if ((view_type != PVT_MapScreen) && !marked) /* the wings take the crown's place */
        world_champion_status_at(thing, scrpos_x, scrpos_y, (long)(units_per_pixel_ui_base * 2 * scale_by_zoom));

    struct CreatureControl *cctrl;
    cctrl = creature_control_get_from_thing(thing);
    if ((cctrl->force_health_flower_hidden == true) || flag_is_set(get_creature_model_flags(thing), CMF_NoHealthFlower)) {
        RendererSetDrawFlags(flg_mem);
        return;
    }
    if (flag_is_set(game.mode_flags,MFlg_NoHeroHealthFlower))
    {
        if (local_state.local_thing_under_hand != thing->index) {
            cctrl->thought_bubble_last_turn_drawn = get_gameturn();
            if (cctrl->force_health_flower_displayed == false)
            {
                return;
            }
        }
        cctrl->thought_bubble_display_timer = 40;
    }

    short health_spridx;
    short state_spridx;
    signed short anger_spridx;

    anger_spridx = 0;
    health_spridx = 0;
    state_spridx = 0;

    CrtrExpLevel exp_level = min(cctrl->exp_level, 9);
    if (view_type != PVT_MapScreen)
    {
        fill_status_sprite_indexes(thing, cctrl, &health_spridx, &state_spridx, &anger_spridx);
    }

    int h_add;
    h_add = 0;
    int w;
    int h = 0;
    const struct TbSprite *spr;
    int bs_units_per_px;
    spr = get_button_sprite(GBS_creature_states_cloud);
    bs_units_per_px = units_per_pixel_ui_base * 2 * scale_by_zoom;

    if (cam->view_mode == PVM_FrontView)
    {
        float flower_distance = 1280; // Higher number means flower is further away from creature.
        scrpos_y -= (int)((flower_distance / spr->SHeight) * ((float)camera_zoom / FRONTVIEW_CAMERA_ZOOM_MAX));
    }

    if (state_spridx || anger_spridx)
    {
        spr = get_button_sprite(GBS_creature_states_cloud);
        w = (base_size * spr->SWidth * bs_units_per_px / 16) >> 13;
        h = (base_size * spr->SHeight * bs_units_per_px / 16) >> 13;
        LbSpriteDrawScaled(scrpos_x - w / 2, scrpos_y - h, spr, w, h);
    }

    RendererClearDrawFlags(Lb_SPRITE_TRANSPAR8);
    RendererClearDrawFlags(Lb_SPRITE_TRANSPAR4);
    if (((get_gameturn() % (8 * gui_blink_rate)) < 4 * gui_blink_rate) && (anger_spridx > 0))
    {
        spr = get_button_sprite(anger_spridx);
        w = (base_size * spr->SWidth * bs_units_per_px / 16) >> 13;
        h = (base_size * spr->SHeight * bs_units_per_px / 16) >> 13;
        LbSpriteDrawScaled(scrpos_x - w / 2, scrpos_y - h, spr, w, h);
    }
    else if (state_spridx)
    {
        spr = get_button_sprite_for_player(state_spridx, thing->owner);
        w = (base_size * spr->SWidth * bs_units_per_px / 16) >> 13;
        h = (base_size * spr->SHeight * bs_units_per_px / 16) >> 13;
        LbSpriteDrawScaled(scrpos_x - w / 2, scrpos_y - h, spr, w, h);
    }
    // The flower goes above the state icon whichever of the state and anger icons blinks in, so it doesn't jump
    if (state_spridx || anger_spridx)
    {
        spr = state_spridx ? get_button_sprite_for_player(state_spridx, thing->owner) : get_button_sprite(anger_spridx);
        h_add += (base_size * spr->SHeight * bs_units_per_px / 16) >> 13;
    }

    // Past level 10 the flower shows the level as a number, and the whole flower grows so the number
    // fits in its middle at a readable size.
    int level_scale = 100;
    int ndigits = 0;
    int dw = 0;
    int dh = 0;
    const struct TbSprite *dspr = get_button_sprite(GBS_fontchars_number_dig0);
    if (cctrl->exp_level >= CREATURE_MAX_LEVEL)
    {
        const struct TbSprite *lspr = get_button_sprite(GBS_creature_flower_level_01 + exp_level);
        int lw = (base_size * lspr->SWidth * bs_units_per_px / 16) >> 13;
        int lh = (base_size * lspr->SHeight * bs_units_per_px / 16) >> 13;
        ndigits = (cctrl->exp_level + 1 >= 100) ? 3 : 2;
        dh = lh * 2 / 5;
        dw = (dspr->SHeight > 0) ? (dh * dspr->SWidth / dspr->SHeight) : dh;
        // the number may take 45% of the flower's width
        int need_w = (dw * ndigits) * 100 / 45;
        if ((lw > 0) && (need_w > lw))
            level_scale = need_w * 100 / lw;
    }
    int wings_h = 0;
    int wings_top = scrpos_y;
    if (marked && !creature_is_being_unconscious(thing) && !creature_is_dying(thing) &&
        !(thing->movement_flags & TMvF_BeingSacrificed))
    {
        const struct TbSprite *flower = get_button_sprite(GBS_creature_flower_level_01);
        wings_h = ((base_size * flower->SHeight * bs_units_per_px / 16) >> 13) * level_scale / 100;
        int top = scrpos_y - h_add - wings_h;
        if (world_misdeeds_petal_lives(thing) > 0)
            top -= wings_h * 3 / 17;
        if (world_consecrate_silenced(thing))
        {
            const struct TbSprite *cloud = get_button_sprite(GBS_creature_states_cloud);
            const struct TbSprite *silence = get_panel_sprite(924);
            if (silence != NULL)
                top = min(top, scrpos_y - wings_h - ((base_size * (cloud->SHeight + silence->SHeight) * bs_units_per_px / 16) >> 13));
        }
        world_pastlives_wings(scrpos_x, top, wings_h);
        wings_top = top - wings_h;
    }
    if ((thing->lair.spr_size > 0) && (health_spridx > 0) && ((get_gameturn() % (2 * gui_blink_rate)) >= gui_blink_rate))
    {
        int flash_color = world_display_colour(thing->owner);
        if (flash_color == PLAYER_NEUTRAL)
        {
            flash_color = (get_gameturn() % (4 * neutral_flash_rate)) / neutral_flash_rate;
        }
        spr = get_button_sprite_for_player(health_spridx, thing->owner);
        w = ((base_size * spr->SWidth * bs_units_per_px / 16) >> 13) * level_scale / 100;
        h = ((base_size * spr->SHeight * bs_units_per_px / 16) >> 13) * level_scale / 100;
        const TbPixel flash_pixel = thing->owner == PLAYER_NEUTRAL
            ? player_flash_colours[flash_color] : world_display_flash_colour(thing->owner);
        const struct TbSprite *petals = world_pastlives_flower(thing, flash_color); /* endless: Past Lives' petals */
        if (petals != NULL)
        {
            const int pw = ((base_size * petals->SWidth * bs_units_per_px / 16) >> 13) * level_scale / 100;
            const int ph = ((base_size * petals->SHeight * bs_units_per_px / 16) >> 13) * level_scale / 100;
            LbSpriteDrawScaledOneColour(scrpos_x - pw / 2, scrpos_y - h_add - h / 2 - ph / 2, petals, pw, ph,
                flash_pixel);
        } else
        LbSpriteDrawScaledOneColour(scrpos_x - w / 2, scrpos_y - h - h_add, spr, w, h, flash_pixel);
        if (ndigits > 0)
        {
            // (the flash was drawn at the plain size, without the number: a flower past level 10 flickered between
            // two sizes while its creature was being hit)
            RendererClearDrawFlags(Lb_SPRITE_FLIP_HORIZ);
            int dx = scrpos_x + (dw * ndigits) / 2 - dw;
            int dy = scrpos_y - h - h_add + (h - dh) / 2;
            for (int rem = cctrl->exp_level + 1; rem > 0; rem /= 10)
            {
                LbSpriteDrawScaled(dx, dy, get_button_sprite(GBS_fontchars_number_dig0 + (rem % 10)), dw, dh);
                dx -= dw;
            }
        }
    }
    else
    {
        // Determine if the creature is under the player's hand (being hovered over).
        TbBool is_thing_under_hand = (local_state.local_thing_under_hand == thing->index);
        // Check if the creature is an enemy and is visible.
        TbBool is_enemy_and_visible = players_are_enemies(player->id_number, thing->owner) && !creature_is_invisible(thing);
        // Check if the creature belongs to the player, is hurt but not unconscious.
        TbBool is_owned_and_hurt = false;
        // Check if the creature belongs to an ally.
        TbBool is_allied = false;
        TbBool should_drag_to_lair = false;
        TbBool is_zombie_player = !flag_is_set(get_player(thing->owner)->allocflags, PlaF_Allocated);
        /* Keep the marked creature's flower beneath its wings even at full health. */
        TbBool forced_visible = cctrl->force_health_flower_displayed || (wings_h > 0);
        if (!is_enemy_and_visible)
        {
            is_owned_and_hurt = creature_would_benefit_from_healing(thing) && !creature_is_being_unconscious(thing) && (player->id_number == thing->owner);
            is_allied = players_are_mutual_allies(player->id_number, thing->owner) && (player->id_number != thing->owner);
            should_drag_to_lair = creature_is_being_unconscious(thing) && (player->id_number == thing->owner)
            // Check if the creature has a lair room or can heal in a lair.
            && ((game.conf.rules[thing->owner].workers.drag_to_lair == 1 && !room_is_invalid(get_creature_lair_room(thing)))
            // Or check if the creature can have lair and heal in it.
            || (game.conf.rules[thing->owner].workers.drag_to_lair == 2 && creature_can_do_healing_sleep(thing)));
        }
        // Check if the creature is in combat.
        TbBool is_in_combat = (cctrl->combat_flags != 0);
        // Check if the creature has a lair.
        TbBool has_lair = (thing->lair.spr_size > 0);
        // Determine if the current view is the schematic top-down map view.
        TbBool is_parchment_map_view = (view_type == PVT_MapScreen);
        if ((forced_visible)
        || (is_thing_under_hand)
        || (is_enemy_and_visible)
        || (is_owned_and_hurt)
        || (is_allied)
        || (is_zombie_player)
        || (thing->owner == PLAYER_NEUTRAL)
        // If drag_to_lair rule is active.
        || (should_drag_to_lair)
        || (is_in_combat)
        || (has_lair)
        || (is_parchment_map_view))
        {
            int flower_h = 0;
            if (health_spridx > 0)
            {
                spr = get_button_sprite_for_player(health_spridx, thing->owner);
                w = ((base_size * spr->SWidth * bs_units_per_px / 16) >> 13) * level_scale / 100;
                h = ((base_size * spr->SHeight * bs_units_per_px / 16) >> 13) * level_scale / 100;
                int pcol = world_display_colour(thing->owner);
                if (pcol == PLAYER_NEUTRAL)
                    pcol = (get_gameturn() % (4 * neutral_flash_rate)) / neutral_flash_rate;
                const struct TbSprite *petals = world_pastlives_flower(thing, pcol); /* endless: Past Lives' petals */
                if (petals != NULL)
                {
                    /* (the user's drawings are larger than the flower: its middle where the plain flower's is) */
                    const int pw = ((base_size * petals->SWidth * bs_units_per_px / 16) >> 13) * level_scale / 100;
                    const int ph = ((base_size * petals->SHeight * bs_units_per_px / 16) >> 13) * level_scale / 100;
                    LbSpriteDrawScaled(scrpos_x - pw / 2, scrpos_y - h_add - h / 2 - ph / 2, petals, pw, ph);
                } else
                LbSpriteDrawScaled(scrpos_x - w / 2, scrpos_y - h - h_add, spr, w, h);
                flower_h = h;
            }
            if (ndigits == 0)
            {
                spr = get_button_sprite(GBS_creature_flower_level_01 + exp_level);
                w = (base_size * spr->SWidth * bs_units_per_px / 16) >> 13;
                h = (base_size * spr->SHeight * bs_units_per_px / 16) >> 13;
                LbSpriteDrawScaled(scrpos_x - w / 2, scrpos_y - h - h_add, spr, w, h);
            } else
            {
                if (flower_h <= 0)
                {
                    spr = get_button_sprite(GBS_creature_flower_level_01 + exp_level);
                    flower_h = (((base_size * spr->SHeight * bs_units_per_px / 16) >> 13) * level_scale / 100);
                }
                // digits must not be mirrored with the creature's sprite
                RendererClearDrawFlags(Lb_SPRITE_FLIP_HORIZ);
                int dx = scrpos_x + (dw * ndigits) / 2 - dw;
                int dy = scrpos_y - flower_h - h_add + (flower_h - dh) / 2;
                for (int rem = cctrl->exp_level + 1; rem > 0; rem /= 10)
                {
                    LbSpriteDrawScaled(dx, dy, get_button_sprite(GBS_fontchars_number_dig0 + (rem % 10)), dw, dh);
                    dx -= dw;
                }
            }
            /* endless worlds: its name above the flower while the hand is over it (Misdeeds) */
            RendererClearDrawFlags(Lb_SPRITE_FLIP_HORIZ);
            world_misdeeds_draw_label(thing, scrpos_x, min(wings_top, scrpos_y - max(flower_h, h) - h_add),
                max(flower_h, h), is_thing_under_hand);
        }
    }
    RendererSetDrawFlags(flg_mem);
}

void draw_iso_only_fastview_mapwho(struct Camera *cam, struct BucketKindJontySprite *spr)
{
    if (cam->view_mode == PVM_FrontView)
      draw_fastview_mapwho(cam, spr);
}

/* Flag bars are health, occupied space and efficiency. A library holds books
 * and a workshop holds crates, so show their workers separately. */
static void dm_room_numbers(int x, int y, int scale, const struct Room *room)
{
    const int cap = max(7, (7 * scale + 8) / 16);
    const int line = cap + max(3, cap / 3);
    const int pad = max(2, cap / 3);
    const TbBool research = room_role_matches(room->kind, RoRoF_Research);
    const TbBool workshop = room_role_matches(room->kind, RoRoF_CratesManufctr);
    const TbBool es = install_info.lang_id == Lang_Spanish;
    char rows[6][64];
    int count = 0;
    const long health = compute_room_max_health(room->slabs_count, room->efficiency);
    if (health > 0)
        snprintf(rows[count++], sizeof(rows[0]), "%ld%%", (long)min(100LL, 100LL * room->health / health));
    if (room->total_capacity > 0)
        snprintf(rows[count++], sizeof(rows[0]), "%d/%d", (int)room->used_capacity, (int)room->total_capacity);
    snprintf(rows[count++], sizeof(rows[0]), "%d%%", (int)(100L * room->efficiency / ROOM_EFFICIENCY_MAX));
    if (research || workshop)
    {
        int workers = 0;
        for (ThingIndex i = room->creatures_list; i && workers < THINGS_COUNT; )
        {
            const struct CreatureControl *ctrl = creature_control_get_from_thing(thing_get(i));
            if (!creature_control_exists(ctrl))
                break;
            ++workers;
            i = ctrl->next_in_room;
        }
        snprintf(rows[count++], sizeof(rows[0]), "%s %d", es ? "Trab." : "Staff", workers);
        const struct Dungeon *d = get_players_num_dungeon(room->owner);
        if (!dungeon_invalid(d))
        {
            long need = 0, done = 0;
            char rname[64] = "";
            if (research)
            {
                const struct ResearchVal *value = get_players_current_research_val(room->owner);
                if (value)
                    need = value->req_amount;
                done = d->research_progress >> 8;
                world_dm_research_name(room->owner, rname, sizeof(rname));
                if (!rname[0]) need = 0;
            }
            else if (d->manufacture_class != TCls_Empty)
            {
                need = manufacture_points_required(d->manufacture_class, d->manufacture_kind);
                done = d->manufacture_progress >> 8;
            }
            if (need > 0)
            {
                if (research && (rname[0] != '\0'))
                    snprintf(rows[count++], sizeof(rows[0]), "%s %s %d%%", es ? "Inv." : "Res.", rname,
                        (int)(100LL * min(done, need) / need));
                else
                    snprintf(rows[count++], sizeof(rows[0]), "%s %d%%", research ? (es ? "Inv." : "Res.") : (es ? "Fab." : "Prod."),
                        (int)(100LL * min(done, need) / need));
            }
            const int progress = dm_upgrade_percent(room->owner, workshop);
            if (progress >= 0)
                snprintf(rows[count++], sizeof(rows[0]), "%s %d%%", es ? "Mej." : "Upg.", progress);
        }
    }
    int width = 0;
    for (int i = 0; i < count; ++i)
        width = max(width, world_window_plain_width(rows[i], cap));
    const int height = count * line + pad;
    if (x + width + pad * 2 > MyScreenWidth || y + height < 0 || y >= MyScreenHeight || x < 0)
        return;
    RendererSetDrawFlags(0);
    LbDrawBox(x, y, width + 2 * pad, height, colours[0][0][0]);
    for (int i = 0; i < count; ++i)
    {
        const int ink = i == 0 ? WwI_Green : i == 1 ? WwI_Gold : WwI_Bright;
        world_window_plain(x + pad, y + pad + i * line, width, cap, 1, world_window_ink(ink), rows[i]);
    }
}

#define ROOM_FLAG_PROGRESS_BAR_WIDTH 10
static void draw_room_flag_top(long x, long y, int units_per_px, const struct Room *room)
{
    unsigned long flg_mem;
    flg_mem = RendererGetDrawFlags();
    int bar_fill;
    int bar_empty;
    const struct TbSprite *spr;
    int ps_units_per_px;
    spr = get_panel_sprite(GPS_rpanel_room_ensign_filled);
    ps_units_per_px = 36*units_per_px/spr->SHeight;
    LbSpriteDrawScaled(x, y, spr, spr->SWidth * ps_units_per_px / 16, spr->SHeight * ps_units_per_px / 16);
    struct RoomConfigStats *roomst;
    roomst = get_room_kind_stats(room->kind);
    int barpos_x;
    barpos_x = x + spr->SWidth * ps_units_per_px / 16 - (8 * units_per_px - 8) / 16;
    spr = get_panel_sprite(roomst->medsym_sprite_idx);
    LbSpriteDrawResized(x - 2*units_per_px/16, y - 4*units_per_px/16, ps_units_per_px, spr);
    bar_fill = ROOM_FLAG_PROGRESS_BAR_WIDTH;
    bar_empty = 0;
    if (room->slabs_count > 0)
    {
        bar_fill = ROOM_FLAG_PROGRESS_BAR_WIDTH * room->health / compute_room_max_health(room->slabs_count, room->efficiency);
        bar_empty = ROOM_FLAG_PROGRESS_BAR_WIDTH - bar_fill;
    }
    int bar_width;
    int bar_height;
    bar_width = (2 * bar_empty * units_per_px + 8) / 16;
    // Compute height in a way which will assure covering whole bar area
    bar_height = (5 * units_per_px - 8) / 16;
    LbDrawBox(barpos_x - bar_width, y +  (8 * units_per_px + 8) / 16, bar_width, bar_height, colours[0][0][0]);
    bar_empty = 0;
    if (room->total_capacity > 0)
    {
        bar_fill = ROOM_FLAG_PROGRESS_BAR_WIDTH * room->used_capacity / room->total_capacity;
        bar_empty = ROOM_FLAG_PROGRESS_BAR_WIDTH - bar_fill;
    }
    bar_width = (2 * bar_empty * units_per_px + 8) / 16;
    LbDrawBox(barpos_x - bar_width, y + (16 * units_per_px + 8) / 16, bar_width, bar_height, colours[0][0][0]);
    bar_empty = 0;
    {
        bar_fill = ROOM_FLAG_PROGRESS_BAR_WIDTH * room->efficiency / ROOM_EFFICIENCY_MAX;
        bar_empty = ROOM_FLAG_PROGRESS_BAR_WIDTH - bar_fill;
    }
    bar_width = (2 * bar_empty * units_per_px + 8) / 16;
    LbDrawBox(barpos_x - bar_width, y + (24 * units_per_px + 8) / 16, bar_width, bar_height, colours[0][0][0]);
    if (room->owner == my_player_number && dm_match_active())
        dm_room_numbers(barpos_x + (8 * units_per_px + 8) / 16, y, units_per_px, room);
    RendererSetDrawFlags(flg_mem);
}
#undef ROOM_FLAG_PROGRESS_BAR_WIDTH

void draw_engine_room_flag_top(struct BucketKindRoomFlag *rflg)
{
    RendererClearDrawFlags(Lb_SPRITE_FLIP_HORIZ);

    struct Room *room = room_get(rflg->lvl);
    if (!room_exists(room) || !room_can_have_ensign(room->kind)) {
        return;
    }
    const struct Camera *cam = get_local_active_camera();

    if (
        cam->view_mode == PVM_IsoWibbleView ||
        cam->view_mode == PVM_FrontView ||
        cam->view_mode == PVM_IsoStraightView
    ) {
        if (settings.roomflags_on)
        {
            int top_of_pole_offset, zoom_factor;
            // 1st argument: the scale when fully zoomed out. 2nd argument: the scale at base level zoom
            float scale_by_zoom = LbLerp(0.15, 1.00, hud_scale);

            if (cam->view_mode == PVM_FrontView) {
                zoom_factor = (4094*scale_by_zoom);
                top_of_pole_offset = (zoom_factor << 7 >> 13) * (units_per_pixel_ui_base)/16;
            } else {
                zoom_factor = camera_zoom;
                top_of_pole_offset = (zoom_factor << 7 >> 13);
            }
            draw_room_flag_top(rflg->x, rflg->y - top_of_pole_offset, (units_per_pixel_ui_base *scale_by_zoom), room);
        }
    }
}

static void draw_stripey_line(long x1,long y1,long x2,long y2,unsigned char line_color)
{
    if ((x1 == x2) && (y1 == y2)) return; // todo if distance is 0, provide a red square

    // get the 4 least significant bits of get_gameturn(), to loop through the starting index of the color array, using numbers 0-15.
    unsigned char color_index = get_gameturn() & 0xf;

    // get engine window width and height
    long relative_window_width = ((local_state.engine_window_width * 256) / (pixel_size * 256)) - 1;
    long relative_window_height = ((local_state.engine_window_height * 256) / (pixel_size * 256)) - 1;

    // Bresenham’s Line Drawing Algorithm - handles all octants
    // A and B are relative, and are set to be either X (shallow curves) or Y (steep curves).
    // A1 and A2, and B1 and B2, are swapped when the line is directed towards -1 X/Y.
    // A and B are incremented, apart from when the slope of the lines goes from 0 to -1 in A, where B will decrement instead
    int32_t distance_a, distance_b, a, b, a1, b1, a2, b2, relative_window_a, relative_window_b, remainder, remainder_limit;
    int32_t *x_coord, *y_coord; // Maintain a reference to the actual X/Y coordinates, even after swapping A and B

    if (abs(y2 - y1) < abs(x2 - x1))
    {
        x_coord = &a;
        y_coord = &b;
        relative_window_a = relative_window_width;
        relative_window_b = relative_window_height;
        if (x1 < x2)
        {
            a1 = x1;
            b1 = y1;
            a2 = x2;
            b2 = y2;
        }
        else // Swap n1 with n2
        {
            a1 = x2;
            b1 = y2;
            a2 = x1;
            b2 = y1;
            color_index = 0xf - color_index; // invert the color index
        }
    }
    else // Reverse X and Y
    {
        x_coord = &b;
        y_coord = &a;
        relative_window_a = relative_window_height;
        relative_window_b = relative_window_width;
        if (y1 < y2)
        {
            a1 = y1;
            b1 = x1;
            a2 = y2;
            b2 = x2;
        }
        else // Swap n1 with n2
        {
            a1 = y2;
            b1 = x2;
            a2 = y1;
            b2 = x1;
            color_index = 0xf - color_index; // invert the color index
        }
    }

    distance_a = a2 - a1;
    distance_b = b2 - b1;

    if (distance_b == 0)
    {
        if ((b1 < 0) || (b1 > relative_window_b))
        {
            return; // line is off the screen
        }
    }
    if (distance_a == 0)
    {
        if ((a1 < 0) || (a1 > relative_window_a))
        {
            return; // line is off the screen
        }
    }

    long start_b_dist_from_window = 0 - b1; // For window clipping
    long end_b_dist_from_window = b2 - relative_window_b; // For window clipping

    // Handle going towards 0 in B (i.e. B counts down, not up)
    long b_increment = 1;
    if (distance_b < 0)
    {
        b_increment = -1;
        distance_b = -distance_b;
        start_b_dist_from_window = b1 - relative_window_b;
        end_b_dist_from_window = 0 - b2;
    }

    // Clip line within engine_window
    remainder_limit = (distance_b+1)/2;
    // Find starting A coord
    if (distance_b == 0)
    {
        remainder = 0;
    }
    else
    {
        remainder = start_b_dist_from_window * distance_a % distance_b;
    }
    long min_a_start = 0;
    if ((b1 < 0 || b1 > relative_window_b))
    {
        min_a_start = a1 + ( (start_b_dist_from_window) * distance_a / distance_b );
        if (remainder >= remainder_limit)
        {
            min_a_start++;
        }
        min_a_start = max(min_a_start, 0);
    }
    long a_start = max(a1, min_a_start);
    // Find ending A coord
    if (distance_b == 0)
    {
        remainder = 0;
    }
    else
    {
        remainder = end_b_dist_from_window * distance_a % distance_b;
    }
    long max_a_end = relative_window_a;
    if (b2 < 0 || b2 > relative_window_b)
    {
        max_a_end = a2 - ( (end_b_dist_from_window) * distance_a / distance_b );
        if (remainder >= remainder_limit)
        {
            max_a_end--;
        }
        max_a_end = min(max_a_end, relative_window_a);

    }
    long a_end = min(a2, max_a_end);
    // Find starting B coord
    remainder_limit = (distance_a+1)/2;
    if (distance_a == 0)
    {
        remainder = 0;
    }
    else
    {
        remainder = (a_start - a1) * distance_b % distance_a; // initialise remainder for loop
    }
    long b_start =  (distance_a == 0) ? b1 : b1 + ( b_increment * (a_start - a1) * distance_b / distance_a );
    if (remainder >= remainder_limit)
    {
        remainder -= distance_a;
        b_start += b_increment;
    }
    b = b_start;

    // A hack-fix to ensure that pixels are always drawn on screen. Otherwise when zoomed in, pixels have trouble being drawn in the bottom right corner
    relative_window_a = RendererScreenWidth();
    relative_window_b = RendererScreenHeight();

    // Set up parameters before starting the drawing loop
    float custom_line_box_size = line_box_size / 100.0;
    int line_thickness = max(1, (custom_line_box_size * units_per_pixel_best / 16.0) );

    // Make the line slightly thinner when zoomed out
    line_thickness = LbLerp(line_thickness, 1, 1.0-hud_scale);

    int put_pixels_left = line_thickness/2; // Allocate half of the thickness to the left

    TbBool isHorizontal = abs(x2 - x1) >= abs(y2 - y1); // Check if line is more horizontal than vertical, helps with the "pixel-art look".
    int temp_x, temp_y;
    float color_animation_position = color_index;
    // Main loop to draw the line
    for (a = a_start; a <= a_end; a++) {

        //if ((a < 0) || (a > relative_window_a) || (b < 0) || (b > relative_window_b))
        //{
        //    Temporary Error message, this should never appear in the log, but if it does, then the line must have been clipped incorrectly
        //    WARNMSG("draw_stripey_line: Pixel rendered outside engine window. X: %d, Y: %d, window_width: %d, window_height %d, A1: %d, A2 %d, B1 %d, B2 %d, a_start: %d, a_end: %d, b_start: %d, rWA: %d", *x_coord, *y_coord, relative_window_width, relative_window_height, a1, a2, b1, b2, a_start, a_end, b_start, relative_window_a);
        //}
        color_animation_position += LbLerp(1.0, 4.0, 1.0-hud_scale) * (16.0/units_per_pixel_best);
        if (color_animation_position >= 16.0) {
            color_animation_position -= 16.0;
        }
        color_index = max(0, (int)color_animation_position);

        if (isHorizontal) {
            temp_x = *x_coord;
            temp_y = *y_coord - put_pixels_left;
            if ((temp_x >= 0) && (temp_x < relative_window_a)) {
                long box_y0 = max(temp_y, 0L);
                long box_y1 = min(temp_y + line_thickness, relative_window_b);
                if (box_y1 > box_y0)
                    LbDrawBox(temp_x, box_y0, 1, box_y1 - box_y0, colored_stripey_lines[line_color].stripey_line_color_array[color_index]);
            }
        } else {
            temp_x = *x_coord - put_pixels_left;
            temp_y = *y_coord;
            if ((temp_y >= 0) && (temp_y < relative_window_b)) {
                long box_x0 = max(temp_x, 0L);
                long box_x1 = min(temp_x + line_thickness, relative_window_a);
                if (box_x1 > box_x0)
                    LbDrawBox(box_x0, temp_y, box_x1 - box_x0, 1, colored_stripey_lines[line_color].stripey_line_color_array[color_index]);
            }
        }

        if (remainder >= remainder_limit) {
            b += b_increment;
            remainder -= distance_a;
        }
        remainder += distance_b;
    }
}

void draw_clipped_line(long x1, long y1, long x2, long y2, TbPixel color)
{
    if ((x1 >= 0) || (x2 >= 0))
    {
      if ((y1 >= 0) || (y2 >= 0))
      {
        if ((x1 < local_state.engine_window_width) || (x2 < local_state.engine_window_width))
        {
          if ((y1 < local_state.engine_window_height) || (y2 < local_state.engine_window_height))
          {
            draw_stripey_line(x1, y1, x2, y2, color);
          }
        }
      }
    }
}

static void draw_subdivided_near_polygon(struct BucketKindPolygonNearFP *polygon_data)
{
    struct XYZ coord_a;
    struct XYZ coord_b;
    struct XYZ coord_c;
    struct XYZ coord_d;
    struct XYZ coord_e;
    struct PolyPoint point_a;
    struct PolyPoint point_b;
    struct PolyPoint point_c;
    struct PolyPoint point_d;
    struct PolyPoint point_e;
    struct PolyPoint point_f;
    struct PolyPoint point_g;
    struct PolyPoint point_h;
    struct PolyPoint point_i;
    struct PolyPoint point_j;
    struct PolyPoint point_k;
    struct PolyPoint point_l;
    vec_map = block_ptrs[polygon_data->block & 0x7FFF]; /* (0x8000: a door plan's see-through cube, endless) */
    if (polygon_data->ground == WB_BROKEN_FLOOR)
        vec_map = wb_floor_texture(vec_map,polygon_data->gx,polygon_data->gy);
    if (polygon_data->ground == FOUNTAIN_FLOW) {
        const int scroll = (get_gameturn() % 16) * 4 * 65536;
        point_a = polygon_data->vertex_first;
        point_b = polygon_data->vertex_second;
        point_c = polygon_data->vertex_third;
        point_a.V -= scroll;
        point_b.V -= scroll;
        point_c.V -= scroll;
        vec_mode = VM_QuadTextured;
        draw_gpoly(&point_a,&point_b,&point_c);
        return;
    }
    switch (polygon_data->subtype)
    {
    case 0:
        vec_mode = VM_QuadTextured;
        draw_gpoly(&polygon_data->vertex_first,&polygon_data->vertex_second,&polygon_data->vertex_third);
        break;
    case 1:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        point_a.S = (polygon_data->vertex_second.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_a, &point_a);
        draw_gpoly(&polygon_data->vertex_first, &point_a, &polygon_data->vertex_third);
        draw_gpoly(&point_a, &polygon_data->vertex_second, &polygon_data->vertex_third);
        break;
    case 2:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_a.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        point_a.S = (polygon_data->vertex_third.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_a, &point_a);
        draw_gpoly(&polygon_data->vertex_first, &polygon_data->vertex_second, &point_a);
        draw_gpoly(&polygon_data->vertex_first, &point_a, &polygon_data->vertex_third);
        break;
    case 3:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_a.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_a.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        point_a.S = (polygon_data->vertex_third.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_a, &point_a);
        draw_gpoly(&polygon_data->vertex_first, &polygon_data->vertex_second, &point_a);
        draw_gpoly(&point_a, &polygon_data->vertex_second, &polygon_data->vertex_third);
        break;
    case 4:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        point_a.S = (polygon_data->vertex_second.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        point_b.S = (polygon_data->vertex_third.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        point_c.S = (polygon_data->vertex_third.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_c, &point_c);
        draw_gpoly(&polygon_data->vertex_first, &point_a, &point_c);
        draw_gpoly(&point_a, &polygon_data->vertex_second, &point_b);
        draw_gpoly(&point_a, &point_b, &point_c);
        draw_gpoly(&point_c, &point_b, &polygon_data->vertex_third);
        break;
    case 5:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        point_a.S = (polygon_data->vertex_second.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (coord_a.x + polygon_data->coordinate_first.x) >> 1;
        coord_b.y = (coord_a.y + polygon_data->coordinate_first.y) >> 1;
        coord_b.z = (coord_a.z + polygon_data->coordinate_first.z) >> 1;
        point_b.U = (point_a.U + polygon_data->vertex_first.U) >> 1;
        point_b.V = (point_a.V + polygon_data->vertex_first.V) >> 1;
        point_b.S = (point_a.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (coord_a.x + polygon_data->coordinate_second.x) >> 1;
        coord_c.y = (coord_a.y + polygon_data->coordinate_second.y) >> 1;
        coord_c.z = (coord_a.z + polygon_data->coordinate_second.z) >> 1;
        point_c.U = (point_a.U + polygon_data->vertex_second.U) >> 1;
        point_c.V = (point_a.V + polygon_data->vertex_second.V) >> 1;
        point_c.S = (point_a.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_c, &point_c);
        draw_gpoly(&polygon_data->vertex_first, &point_b, &polygon_data->vertex_third);
        draw_gpoly(&point_b, &point_a, &polygon_data->vertex_third);
        draw_gpoly(&point_a, &point_c, &polygon_data->vertex_third);
        draw_gpoly(&point_c, &polygon_data->vertex_second, &polygon_data->vertex_third);
        break;
    case 6:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_a.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        point_a.S = (polygon_data->vertex_third.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (coord_a.x + polygon_data->coordinate_second.x) >> 1;
        coord_b.y = (coord_a.y + polygon_data->coordinate_second.y) >> 1;
        coord_b.z = (coord_a.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (point_a.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (point_a.V + polygon_data->vertex_second.V) >> 1;
        point_b.S = (point_a.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (coord_a.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (coord_a.y + polygon_data->coordinate_third.y) >> 1;
        coord_c.z = (coord_a.z + polygon_data->coordinate_third.z) >> 1;
        point_c.U = (point_a.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (point_a.V + polygon_data->vertex_third.V) >> 1;
        point_c.S = (point_a.S + polygon_data->vertex_third.S) >> 1;
        perspective(&coord_c, &point_c);
        draw_gpoly(&polygon_data->vertex_first, &polygon_data->vertex_second, &point_b);
        draw_gpoly(&polygon_data->vertex_first, &point_b, &point_a);
        draw_gpoly(&polygon_data->vertex_first, &point_a, &point_c);
        draw_gpoly(&polygon_data->vertex_first, &point_c, &polygon_data->vertex_third);
        break;
    case 7:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_a.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_a.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        point_a.S = (polygon_data->vertex_third.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (coord_a.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (coord_a.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (coord_a.z + polygon_data->coordinate_third.z) >> 1;
        point_b.U = (point_a.U + polygon_data->vertex_third.U) >> 1;
        point_b.V = (point_a.V + polygon_data->vertex_third.V) >> 1;
        point_b.S = (point_a.S + polygon_data->vertex_third.S) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (coord_a.x + polygon_data->coordinate_first.x) >> 1;
        coord_c.y = (coord_a.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (coord_a.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (point_a.U + polygon_data->vertex_first.U) >> 1;
        point_c.V = (point_a.V + polygon_data->vertex_first.V) >> 1;
        point_c.S = (point_a.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_c, &point_c);
        draw_gpoly(&polygon_data->vertex_second, &polygon_data->vertex_third, &point_b);
        draw_gpoly(&polygon_data->vertex_second, &point_b, &point_a);
        draw_gpoly(&polygon_data->vertex_second, &point_a, &point_c);
        draw_gpoly(&polygon_data->vertex_second, &point_c, &polygon_data->vertex_first);
        break;
    case 8:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        point_a.S = (polygon_data->vertex_second.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        point_b.S = (polygon_data->vertex_third.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        point_c.S = (polygon_data->vertex_third.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_c, &point_c);
        coord_d.x = (coord_a.x + polygon_data->coordinate_first.x) >> 1;
        coord_d.y = (coord_a.y + polygon_data->coordinate_first.y) >> 1;
        coord_d.z = (coord_a.z + polygon_data->coordinate_first.z) >> 1;
        point_d.U = (point_a.U + polygon_data->vertex_first.U) >> 1;
        point_d.V = (point_a.V + polygon_data->vertex_first.V) >> 1;
        point_d.S = (point_a.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_d, &point_d);
        coord_e.x = (coord_a.x + polygon_data->coordinate_second.x) >> 1;
        coord_e.y = (coord_a.y + polygon_data->coordinate_second.y) >> 1;
        coord_e.z = (coord_a.z + polygon_data->coordinate_second.z) >> 1;
        point_e.U = (point_a.U + polygon_data->vertex_second.U) >> 1;
        point_e.V = (point_a.V + polygon_data->vertex_second.V) >> 1;
        point_e.S = (point_a.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_e, &point_e);
        draw_gpoly(&polygon_data->vertex_first, &point_d, &point_c);
        draw_gpoly(&point_d, &point_a, &point_c);
        draw_gpoly(&point_a, &point_e, &point_b);
        draw_gpoly(&point_e, &polygon_data->vertex_second, &point_b);
        draw_gpoly(&point_a, &point_b, &point_c);
        draw_gpoly(&point_c, &point_b, &polygon_data->vertex_third);
        break;
    case 9:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        point_a.S = (polygon_data->vertex_second.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        point_b.S = (polygon_data->vertex_third.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        point_c.S = (polygon_data->vertex_third.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_c, &point_c);
        coord_d.x = (coord_b.x + polygon_data->coordinate_second.x) >> 1;
        coord_d.y = (coord_b.y + polygon_data->coordinate_second.y) >> 1;
        coord_d.z = (coord_b.z + polygon_data->coordinate_second.z) >> 1;
        point_d.U = (point_b.U + polygon_data->vertex_second.U) >> 1;
        point_d.V = (point_b.V + polygon_data->vertex_second.V) >> 1;
        point_d.S = (point_b.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_d, &point_d);
        coord_e.x = (coord_b.x + polygon_data->coordinate_third.x) >> 1;
        coord_e.y = (coord_b.y + polygon_data->coordinate_third.y) >> 1;
        coord_e.z = (coord_b.z + polygon_data->coordinate_third.z) >> 1;
        point_e.U = (point_b.U + polygon_data->vertex_third.U) >> 1;
        point_e.V = (point_b.V + polygon_data->vertex_third.V) >> 1;
        point_e.S = (point_b.S + polygon_data->vertex_third.S) >> 1;
        perspective(&coord_e, &point_e);
        draw_gpoly(&polygon_data->vertex_first, &point_a, &point_c);
        draw_gpoly(&point_a, &point_b, &point_c);
        draw_gpoly(&point_a, &polygon_data->vertex_second, &point_d);
        draw_gpoly(&point_a, &point_d, &point_b);
        draw_gpoly(&point_c, &point_b, &point_e);
        draw_gpoly(&point_c, &point_e, &polygon_data->vertex_third);
        break;
    case 10:
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        point_a.S = (polygon_data->vertex_second.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        point_b.S = (polygon_data->vertex_third.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        point_c.S = (polygon_data->vertex_third.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_c, &point_c);
        coord_d.x = (coord_c.x + polygon_data->coordinate_third.x) >> 1;
        coord_d.y = (coord_c.y + polygon_data->coordinate_third.y) >> 1;
        coord_d.z = (coord_c.z + polygon_data->coordinate_third.z) >> 1;
        point_d.U = (point_c.U + polygon_data->vertex_third.U) >> 1;
        point_d.V = (point_c.V + polygon_data->vertex_third.V) >> 1;
        point_d.S = (point_c.S + polygon_data->vertex_third.S) >> 1;
        perspective(&coord_d, &point_d);
        coord_e.x = (coord_c.x + polygon_data->coordinate_first.x) >> 1;
        coord_e.y = (coord_c.y + polygon_data->coordinate_first.y) >> 1;
        coord_e.z = (coord_c.z + polygon_data->coordinate_first.z) >> 1;
        point_e.U = (point_c.U + polygon_data->vertex_first.U) >> 1;
        point_e.V = (point_c.V + polygon_data->vertex_first.V) >> 1;
        point_e.S = (point_c.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_e, &point_e);
        draw_gpoly(&point_a, &polygon_data->vertex_second, &point_b);
        draw_gpoly(&point_a, &point_b, &point_c);
        draw_gpoly(&polygon_data->vertex_first, &point_a, &point_e);
        draw_gpoly(&point_e, &point_a, &point_c);
        draw_gpoly(&point_c, &point_b, &point_d);
        draw_gpoly(&point_d, &point_b, &polygon_data->vertex_third);
        break;
    case 11: // Flickers in 1st person (before flicker_fix() was applied)
        vec_mode = VM_QuadTextured;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        point_a.S = (polygon_data->vertex_second.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        point_b.S = (polygon_data->vertex_third.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        point_c.S = (polygon_data->vertex_third.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_c, &point_c);
        coord_d.x = (coord_a.x + polygon_data->coordinate_first.x) >> 1;
        coord_d.y = (coord_a.y + polygon_data->coordinate_first.y) >> 1;
        coord_d.z = (coord_a.z + polygon_data->coordinate_first.z) >> 1;
        point_d.U = (point_a.U + polygon_data->vertex_first.U) >> 1;
        point_d.V = (point_a.V + polygon_data->vertex_first.V) >> 1;
        point_d.S = (point_a.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_d, &point_d);
        coord_e.x = (coord_a.x + polygon_data->coordinate_second.x) >> 1;
        coord_e.y = (coord_a.y + polygon_data->coordinate_second.y) >> 1;
        coord_e.z = (coord_a.z + polygon_data->coordinate_second.z) >> 1;
        point_e.U = (point_a.U + polygon_data->vertex_second.U) >> 1;
        point_e.V = (point_a.V + polygon_data->vertex_second.V) >> 1;
        point_e.S = (point_a.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_e, &point_e);
        coord_d.x = (coord_b.x + polygon_data->coordinate_second.x) >> 1;
        coord_d.y = (coord_b.y + polygon_data->coordinate_second.y) >> 1;
        coord_d.z = (coord_b.z + polygon_data->coordinate_second.z) >> 1;
        point_f.U = (point_b.U + polygon_data->vertex_second.U) >> 1;
        point_f.V = (point_b.V + polygon_data->vertex_second.V) >> 1;
        point_f.S = (point_b.S + polygon_data->vertex_second.S) >> 1;
        perspective(&coord_d, &point_f);
        coord_e.x = (coord_b.x + polygon_data->coordinate_third.x) >> 1;
        coord_e.y = (coord_b.y + polygon_data->coordinate_third.y) >> 1;
        coord_e.z = (coord_b.z + polygon_data->coordinate_third.z) >> 1;
        point_g.U = (point_b.U + polygon_data->vertex_third.U) >> 1;
        point_g.V = (point_b.V + polygon_data->vertex_third.V) >> 1;
        point_g.S = (point_b.S + polygon_data->vertex_third.S) >> 1;
        perspective(&coord_e, &point_g);
        coord_d.x = (coord_c.x + polygon_data->coordinate_third.x) >> 1;
        coord_d.y = (coord_c.y + polygon_data->coordinate_third.y) >> 1;
        coord_d.z = (coord_c.z + polygon_data->coordinate_third.z) >> 1;
        point_h.U = (point_c.U + polygon_data->vertex_third.U) >> 1;
        point_h.V = (point_c.V + polygon_data->vertex_third.V) >> 1;
        point_h.S = (point_c.S + polygon_data->vertex_third.S) >> 1;
        perspective(&coord_d, &point_h);
        coord_e.x = (coord_c.x + polygon_data->coordinate_first.x) >> 1;
        coord_e.y = (coord_c.y + polygon_data->coordinate_first.y) >> 1;
        coord_e.z = (coord_c.z + polygon_data->coordinate_first.z) >> 1;
        point_i.U = (point_c.U + polygon_data->vertex_first.U) >> 1;
        point_i.V = (point_c.V + polygon_data->vertex_first.V) >> 1;
        point_i.S = (point_c.S + polygon_data->vertex_first.S) >> 1;
        perspective(&coord_e, &point_i);
        coord_d.x = (coord_a.x + coord_c.x) >> 1;
        coord_d.y = (coord_a.y + coord_c.y) >> 1;
        coord_d.z = (coord_a.z + coord_c.z) >> 1;
        point_j.U = (point_a.U + point_c.U) >> 1;
        point_j.V = (point_a.V + point_c.V) >> 1;
        point_j.S = (point_a.S + point_c.S) >> 1;
        perspective(&coord_d, &point_j);
        coord_e.x = (coord_a.x + coord_b.x) >> 1;
        coord_e.y = (coord_a.y + coord_b.y) >> 1;
        coord_e.z = (coord_a.z + coord_b.z) >> 1;
        point_k.U = (point_a.U + point_b.U) >> 1;
        point_k.V = (point_a.V + point_b.V) >> 1;
        point_k.S = (point_a.S + point_b.S) >> 1;
        perspective(&coord_e, &point_k);
        coord_d.x = (coord_b.x + coord_c.x) >> 1;
        coord_d.y = (coord_b.y + coord_c.y) >> 1;
        coord_d.z = (coord_b.z + coord_c.z) >> 1;
        point_l.U = (point_b.U + point_c.U) >> 1;
        point_l.V = (point_b.V + point_c.V) >> 1;
        point_l.S = (point_b.S + point_c.S) >> 1;
        perspective(&coord_d, &point_l);
        draw_gpoly(&polygon_data->vertex_first, &point_d, &point_i);
        draw_gpoly(&point_d, &point_a, &point_j);
        draw_gpoly(&point_a, &point_e, &point_k);
        draw_gpoly(&point_e, &polygon_data->vertex_second, &point_f);
        draw_gpoly(&point_d, &point_j, &point_i);
        draw_gpoly(&point_a, &point_k, &point_j);
        draw_gpoly(&point_e, &point_f, &point_k);
        draw_gpoly(&point_i, &point_j, &point_c);
        draw_gpoly(&point_j, &point_k, &point_l);
        draw_gpoly(&point_k, &point_f, &point_b);
        draw_gpoly(&point_j, &point_l, &point_c);
        draw_gpoly(&point_k, &point_b, &point_l);
        draw_gpoly(&point_c, &point_l, &point_h);
        draw_gpoly(&point_l, &point_b, &point_g);
        draw_gpoly(&point_l, &point_g, &point_h);
        draw_gpoly(&point_h, &point_g, &polygon_data->vertex_third);
        break;
    case 12:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        trig(&polygon_data->vertex_first, &polygon_data->vertex_second, &polygon_data->vertex_third);
        break;
    case 13:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_a, &point_a);
        trig(&polygon_data->vertex_first, &point_a, &polygon_data->vertex_third);
        trig(&point_a, &polygon_data->vertex_second, &polygon_data->vertex_third);
        break;
    case 14:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_a.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_a, &point_a);
        trig(&polygon_data->vertex_first, &polygon_data->vertex_second, &point_a);
        trig(&polygon_data->vertex_first, &point_a, &polygon_data->vertex_third);
        break;
    case 15:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_a.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_a.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_a, &point_a);
        trig(&polygon_data->vertex_first, &polygon_data->vertex_second, &point_a);
        trig(&point_a, &polygon_data->vertex_second, &polygon_data->vertex_third);
        break;
    case 16:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_c, &point_c);
        trig(&polygon_data->vertex_first, &point_a, &point_c);
        trig(&point_a, &polygon_data->vertex_second, &point_b);
        trig(&point_a, &point_b, &point_c);
        trig(&point_c, &point_b, &polygon_data->vertex_third);
        break;
    case 17:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (coord_a.x + polygon_data->coordinate_first.x) >> 1;
        coord_b.y = (coord_a.y + polygon_data->coordinate_first.y) >> 1;
        coord_b.z = (coord_a.z + polygon_data->coordinate_first.z) >> 1;
        point_b.U = (point_a.U + polygon_data->vertex_first.U) >> 1;
        point_b.V = (point_a.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (coord_a.x + polygon_data->coordinate_second.x) >> 1;
        coord_c.y = (coord_a.y + polygon_data->coordinate_second.y) >> 1;
        coord_c.z = (coord_a.z + polygon_data->coordinate_second.z) >> 1;
        point_c.U = (point_a.U + polygon_data->vertex_second.U) >> 1;
        point_c.V = (point_a.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_c, &point_c);
        trig(&polygon_data->vertex_first, &point_b, &polygon_data->vertex_third);
        trig(&point_b, &point_a, &polygon_data->vertex_third);
        trig(&point_a, &point_c, &polygon_data->vertex_third);
        trig(&point_c, &polygon_data->vertex_second, &polygon_data->vertex_third);
        break;
    case 18:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_a.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (coord_a.x + polygon_data->coordinate_second.x) >> 1;
        coord_b.y = (coord_a.y + polygon_data->coordinate_second.y) >> 1;
        coord_b.z = (coord_a.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (point_a.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (point_a.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (coord_a.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (coord_a.y + polygon_data->coordinate_third.y) >> 1;
        coord_c.z = (coord_a.z + polygon_data->coordinate_third.z) >> 1;
        point_c.U = (point_a.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (point_a.V + polygon_data->vertex_third.V) >> 1;
        perspective(&coord_c, &point_c);
        trig(&polygon_data->vertex_first, &polygon_data->vertex_second, &point_b);
        trig(&polygon_data->vertex_first, &point_b, &point_a);
        trig(&polygon_data->vertex_first, &point_a, &point_c);
        trig(&polygon_data->vertex_first, &point_c, &polygon_data->vertex_third);
        break;
    case 19:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_a.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_a.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (coord_a.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (coord_a.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (coord_a.z + polygon_data->coordinate_third.z) >> 1;
        point_b.U = (point_a.U + polygon_data->vertex_third.U) >> 1;
        point_b.V = (point_a.V + polygon_data->vertex_third.V) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (coord_a.x + polygon_data->coordinate_first.x) >> 1;
        coord_c.y = (coord_a.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (coord_a.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (point_a.U + polygon_data->vertex_first.U) >> 1;
        point_c.V = (point_a.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_c, &point_c);
        trig(&polygon_data->vertex_second, &polygon_data->vertex_third, &point_b);
        trig(&polygon_data->vertex_second, &point_b, &point_a);
        trig(&polygon_data->vertex_second, &point_a, &point_c);
        trig(&polygon_data->vertex_second, &point_c, &polygon_data->vertex_first);
        break;
    case 20:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_c, &point_c);
        coord_d.x = (coord_a.x + polygon_data->coordinate_first.x) >> 1;
        coord_d.y = (coord_a.y + polygon_data->coordinate_first.y) >> 1;
        coord_d.z = (coord_a.z + polygon_data->coordinate_first.z) >> 1;
        point_d.U = (point_a.U + polygon_data->vertex_first.U) >> 1;
        point_d.V = (point_a.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_d, &point_d);
        coord_e.x = (coord_a.x + polygon_data->coordinate_second.x) >> 1;
        coord_e.y = (coord_a.y + polygon_data->coordinate_second.y) >> 1;
        coord_e.z = (coord_a.z + polygon_data->coordinate_second.z) >> 1;
        point_e.U = (point_a.U + polygon_data->vertex_second.U) >> 1;
        point_e.V = (point_a.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_e, &point_e);
        trig(&polygon_data->vertex_first, &point_d, &point_c);
        trig(&point_d, &point_a, &point_c);
        trig(&point_a, &point_e, &point_b);
        trig(&point_e, &polygon_data->vertex_second, &point_b);
        trig(&point_a, &point_b, &point_c);
        trig(&point_c, &point_b, &polygon_data->vertex_third);
        break;
    case 21:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_c, &point_c);
        coord_d.x = (coord_b.x + polygon_data->coordinate_second.x) >> 1;
        coord_d.y = (coord_b.y + polygon_data->coordinate_second.y) >> 1;
        coord_d.z = (coord_b.z + polygon_data->coordinate_second.z) >> 1;
        point_d.U = (point_b.U + polygon_data->vertex_second.U) >> 1;
        point_d.V = (point_b.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_d, &point_d);
        coord_e.x = (coord_b.x + polygon_data->coordinate_third.x) >> 1;
        coord_e.y = (coord_b.y + polygon_data->coordinate_third.y) >> 1;
        coord_e.z = (coord_b.z + polygon_data->coordinate_third.z) >> 1;
        point_e.U = (point_b.U + polygon_data->vertex_third.U) >> 1;
        point_e.V = (point_b.V + polygon_data->vertex_third.V) >> 1;
        perspective(&coord_e, &point_e);
        trig(&polygon_data->vertex_first, &point_a, &point_c);
        trig(&point_a, &point_b, &point_c);
        trig(&point_a, &polygon_data->vertex_second, &point_d);
        trig(&point_a, &point_d, &point_b);
        trig(&point_c, &point_b, &point_e);
        trig(&point_c, &point_e, &polygon_data->vertex_third);
        break;
    case 22:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_c, &point_c);
        coord_d.x = (coord_c.x + polygon_data->coordinate_third.x) >> 1;
        coord_d.y = (coord_c.y + polygon_data->coordinate_third.y) >> 1;
        coord_d.z = (coord_c.z + polygon_data->coordinate_third.z) >> 1;
        point_d.U = (point_c.U + polygon_data->vertex_third.U) >> 1;
        point_d.V = (point_c.V + polygon_data->vertex_third.V) >> 1;
        perspective(&coord_d, &point_d);
        coord_e.x = (coord_c.x + polygon_data->coordinate_first.x) >> 1;
        coord_e.y = (coord_c.y + polygon_data->coordinate_first.y) >> 1;
        coord_e.z = (coord_c.z + polygon_data->coordinate_first.z) >> 1;
        point_e.U = (point_c.U + polygon_data->vertex_first.U) >> 1;
        point_e.V = (point_c.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_e, &point_e);
        trig(&point_a, &polygon_data->vertex_second, &point_b);
        trig(&point_a, &point_b, &point_c);
        trig(&polygon_data->vertex_first, &point_a, &point_e);
        trig(&point_e, &point_a, &point_c);
        trig(&point_c, &point_b, &point_d);
        trig(&point_d, &point_b, &polygon_data->vertex_third);
        break;
    case 23:
        vec_mode = VM_SolidColor;
        vec_colour = (polygon_data->vertex_third.S + polygon_data->vertex_second.S + polygon_data->vertex_first.S) / 3 >> 16;
        coord_a.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_first.x) >> 1;
        coord_a.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_first.y) >> 1;
        coord_a.z = (polygon_data->coordinate_first.z + polygon_data->coordinate_second.z) >> 1;
        point_a.U = (polygon_data->vertex_first.U + polygon_data->vertex_second.U) >> 1;
        point_a.V = (polygon_data->vertex_second.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_a, &point_a);
        coord_b.x = (polygon_data->coordinate_second.x + polygon_data->coordinate_third.x) >> 1;
        coord_b.y = (polygon_data->coordinate_second.y + polygon_data->coordinate_third.y) >> 1;
        coord_b.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_second.z) >> 1;
        point_b.U = (polygon_data->vertex_third.U + polygon_data->vertex_second.U) >> 1;
        point_b.V = (polygon_data->vertex_third.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_b, &point_b);
        coord_c.x = (polygon_data->coordinate_first.x + polygon_data->coordinate_third.x) >> 1;
        coord_c.y = (polygon_data->coordinate_third.y + polygon_data->coordinate_first.y) >> 1;
        coord_c.z = (polygon_data->coordinate_third.z + polygon_data->coordinate_first.z) >> 1;
        point_c.U = (polygon_data->vertex_first.U + polygon_data->vertex_third.U) >> 1;
        point_c.V = (polygon_data->vertex_third.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_c, &point_c);
        coord_d.x = (coord_a.x + polygon_data->coordinate_first.x) >> 1;
        coord_d.y = (coord_a.y + polygon_data->coordinate_first.y) >> 1;
        coord_d.z = (coord_a.z + polygon_data->coordinate_first.z) >> 1;
        point_d.U = (point_a.U + polygon_data->vertex_first.U) >> 1;
        point_d.V = (point_a.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_d, &point_d);
        coord_e.x = (coord_a.x + polygon_data->coordinate_second.x) >> 1;
        coord_e.y = (coord_a.y + polygon_data->coordinate_second.y) >> 1;
        coord_e.z = (coord_a.z + polygon_data->coordinate_second.z) >> 1;
        point_e.U = (point_a.U + polygon_data->vertex_second.U) >> 1;
        point_e.V = (point_a.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_e, &point_e);
        coord_d.x = (coord_b.x + polygon_data->coordinate_second.x) >> 1;
        coord_d.y = (coord_b.y + polygon_data->coordinate_second.y) >> 1;
        coord_d.z = (coord_b.z + polygon_data->coordinate_second.z) >> 1;
        point_f.U = (point_b.U + polygon_data->vertex_second.U) >> 1;
        point_f.V = (point_b.V + polygon_data->vertex_second.V) >> 1;
        perspective(&coord_d, &point_f);
        coord_e.x = (coord_b.x + polygon_data->coordinate_third.x) >> 1;
        coord_e.y = (coord_b.y + polygon_data->coordinate_third.y) >> 1;
        coord_e.z = (coord_b.z + polygon_data->coordinate_third.z) >> 1;
        point_g.U = (point_b.U + polygon_data->vertex_third.U) >> 1;
        point_g.V = (point_b.V + polygon_data->vertex_third.V) >> 1;
        perspective(&coord_e, &point_g);
        coord_d.x = (coord_c.x + polygon_data->coordinate_third.x) >> 1;
        coord_d.y = (coord_c.y + polygon_data->coordinate_third.y) >> 1;
        coord_d.z = (coord_c.z + polygon_data->coordinate_third.z) >> 1;
        point_h.U = (point_c.U + polygon_data->vertex_third.U) >> 1;
        point_h.V = (point_c.V + polygon_data->vertex_third.V) >> 1;
        perspective(&coord_d, &point_h);
        coord_e.x = (coord_c.x + polygon_data->coordinate_first.x) >> 1;
        coord_e.y = (coord_c.y + polygon_data->coordinate_first.y) >> 1;
        coord_e.z = (coord_c.z + polygon_data->coordinate_first.z) >> 1;
        point_i.U = (point_c.U + polygon_data->vertex_first.U) >> 1;
        point_i.V = (point_c.V + polygon_data->vertex_first.V) >> 1;
        perspective(&coord_e, &point_i);
        coord_d.x = (coord_a.x + coord_c.x) >> 1;
        coord_d.y = (coord_a.y + coord_c.y) >> 1;
        coord_d.z = (coord_a.z + coord_c.z) >> 1;
        point_j.U = (point_a.U + point_c.U) >> 1;
        point_j.V = (point_a.V + point_c.V) >> 1;
        perspective(&coord_d, &point_j);
        coord_e.x = (coord_a.x + coord_b.x) >> 1;
        coord_e.y = (coord_a.y + coord_b.y) >> 1;
        coord_e.z = (coord_a.z + coord_b.z) >> 1;
        point_k.U = (point_a.U + point_b.U) >> 1;
        point_k.V = (point_a.V + point_b.V) >> 1;
        perspective(&coord_e, &point_k);
        coord_d.x = (coord_b.x + coord_c.x) >> 1;
        coord_d.y = (coord_b.y + coord_c.y) >> 1;
        coord_d.z = (coord_b.z + coord_c.z) >> 1;
        point_l.U = (point_b.U + point_c.U) >> 1;
        point_l.V = (point_b.V + point_c.V) >> 1;
        perspective(&coord_d, &point_l);
        trig(&polygon_data->vertex_first, &point_d, &point_i);
        trig(&point_d, &point_a, &point_j);
        trig(&point_a, &point_e, &point_k);
        trig(&point_e, &polygon_data->vertex_second, &point_f);
        trig(&point_d, &point_j, &point_i);
        trig(&point_a, &point_k, &point_j);
        trig(&point_e, &point_f, &point_k);
        trig(&point_i, &point_j, &point_c);
        trig(&point_j, &point_k, &point_l);
        trig(&point_k, &point_f, &point_b);
        trig(&point_j, &point_l, &point_c);
        trig(&point_k, &point_b, &point_l);
        trig(&point_c, &point_l, &point_h);
        trig(&point_l, &point_b, &point_g);
        trig(&point_l, &point_g, &point_h);
        trig(&point_h, &point_g, &polygon_data->vertex_third);
        break;
    default:
        render_problems++;
        render_prob_kind = polygon_data->b.kind;
        break;
    }

}

static void queue_blood_fountains(void);

void display_drawlist(void) // Draws isometric and 1st person view. Not frontview.
{
    const struct Camera *cam;
    union {
        struct BasicQ *b;
        struct BucketKindPolygonStandard *polygonStandard;
        struct BucketKindPolygonNearFP *polygonNearFP;
        struct BucketKindJontySprite *jontySprite;
        struct BucketKindCreatureShadow *creatureShadow;
        struct BucketKindSlabSelector *slabSelector;
        struct BucketKindCreatureStatus *creatureStatus;
        struct BucketKindTexturedQuad *texturedQuad;
        struct BucketKindFloatingGoldText *floatingGoldText;
        struct BucketKindRoomFlag *roomFlag;
    } item;
    long bucket_num;
    SYNCDBG(9,"Starting");
    // Color rendering array pointers used by draw_keepersprite()
    render_fade_tables = pixmap.fade_tables;
    render_ghost = pixmap.ghost;
    render_alpha = (unsigned char *)&alpha_sprite_table;
    render_problems = 0;
    thing_pointed_at = 0;

    // The bucket list is the final step in drawing something to the screen. Visuals are added to the bucket list in previous functions.
    for (bucket_num = BUCKETS_COUNT-1; bucket_num > 0; bucket_num--)
    {
        for (item.b = bucket_item(buckets[bucket_num]); item.b != NULL; item.b = bucket_item(item.b->next))
        {
            //JUSTLOG("%d",(int)item.b->kind);
            switch ( item.b->kind )
            {
            case QK_TileTop:
            {
                struct BucketKindPolygonStandard p;
                tile_top_expand((const struct TileTop *)item.b,&p);
                vec_mode = VM_QuadTextured;
                vec_map = block_ptrs[p.block & 0x7FFF];
                if (p.ground == WB_BROKEN_FLOOR)
                    vec_map = wb_floor_texture(vec_map,p.gx,p.gy);
                draw_gpoly(&p.vertex_first,&p.vertex_second,&p.vertex_third);
                break;
            }
            case QK_PolygonStandard: // All textured polygons for isometric and 'far' textures in 1st person view
                vec_mode = VM_QuadTextured;
                vec_map = block_ptrs[item.polygonStandard->block & 0x7FFF]; /* (0x8000: a door plan's see-through cube) */
                if (item.polygonStandard->ground == WB_BROKEN_FLOOR)
                    vec_map = wb_floor_texture(vec_map,item.polygonStandard->gx,item.polygonStandard->gy);
                draw_gpoly(&item.polygonStandard->vertex_first, &item.polygonStandard->vertex_second, &item.polygonStandard->vertex_third);
                break;
            case QK_PolygonNearFP: // 'Near' textured polygons (closer to camera) in 1st person view
                draw_subdivided_near_polygon(item.polygonNearFP);
                break;
            case QK_JontySprite: // All creatures and things in isometric and 1st person view
                draw_jonty_mapwho(item.jontySprite);
                break;
            case QK_CreatureShadow: // Shadows of creatures in isometric and 1st person view
                // TODO: this could be cached
                draw_keepsprite_unscaled_in_buffer(item.creatureShadow->anim_sprite, item.creatureShadow->angle, item.creatureShadow->current_frame, big_scratch);
                vec_map = big_scratch;
                vec_mode = VM_SpriteTranslucent;
                vec_colour = item.creatureShadow->vertex_first.S;
                trig(&item.creatureShadow->vertex_first, &item.creatureShadow->vertex_second, &item.creatureShadow->vertex_third);
                trig(&item.creatureShadow->vertex_first, &item.creatureShadow->vertex_third, &item.creatureShadow->vertex_fourth);
                break;
            case QK_SlabSelector: // Selection outline box for placing/digging slabs
                draw_clipped_line(
                    item.slabSelector->p.X,
                    item.slabSelector->p.Y,
                    item.slabSelector->p.U,
                    item.slabSelector->p.V,
                    item.slabSelector->p.S);
                break;
            case QK_CreatureStatus: // Status flower above creature heads
                draw_status_sprites(item.creatureStatus->x, item.creatureStatus->y, item.creatureStatus->thing);
                break;
            case QK_FloatingGoldText: // Floating gold text when placing or selling a slab
                draw_engine_number(item.floatingGoldText);
                break;
            case QK_RoomFlagBottomPole: // The bottom pole part, doesn't affect the status sitting on top of the pole
                draw_engine_room_flagpole(item.roomFlag);
                break;
            case QK_JontyISOSprite: // Spinning key
                cam = get_local_active_camera();
                if (cam != NULL)
                {
                    if (cam->view_mode == PVM_IsoWibbleView || cam->view_mode == PVM_IsoStraightView) {
                        draw_jonty_mapwho(item.jontySprite);
                    }
                }
                break;
            case QK_RoomFlagStatusBox: // The status sitting on top of the pole
                draw_engine_room_flag_top(item.roomFlag);
                break;
            default:
                render_problems++;
                render_prob_kind = item.b->kind;
                break;
            }
        }
    }
    if (render_problems > 0)
      WARNLOG("Incurred %lu rendering problems; last was with poly kind %ld",render_problems,render_prob_kind);
}

/** Rasterize the world pass recorded by WorldViewRenderer_BeginWorldPass().
 *  Called synchronously by SoftwareWorldViewRenderer from inside
 *  DrawIsometricView()/DrawFrontView() -- both draw_view()'s and
 *  draw_frontview_engine()'s callers restore the wide GraphicsWindow
 *  immediately after those calls return, so the narrow viewport must be
 *  re-established here, right before the actual rasterize. */
void software_execute_world_from_ir(int win_x, int win_y, int win_w, int win_h,
                                    int is_frontview, struct Camera *cam)
{
    LbScreenSetGraphicsWindow(win_x, win_y, win_w, win_h);
    setup_vecs(lbDisplay.GraphicsWindowPtr, NULL, RendererScreenWidth(),
               (unsigned int)win_w, (unsigned int)win_h);
    render_fade_tables = pixmap.fade_tables;
    if (is_frontview)
        display_fast_drawlist(cam);
    else
        display_drawlist();
}

static void prepare_draw_plane_of_engine_columns(struct Camera *cam, long aposc, long bposc, long xcell, long ycell, struct MinMax *mm)
{
    apos = aposc;
    bpos = bposc;
    back_ec = &ecs1[0];
    front_ec = &ecs2[0];
    if (lens_mode != 0)
    {
        fill_in_points_perspective(cam, xcell, ycell, mm);
    } else
    if (settings.video_cluedo_mode)
    {
        fill_in_points_cluedo(cam, xcell, ycell, mm);
    } else
    {
        fill_in_points_isometric(cam, xcell, ycell, mm);
    }
}

/**
 * Draws single plane of engine columns.
 *
 * @param aposc
 * @param bposc
 * @param xcell
 * @param ycell
 */
static void draw_plane_of_engine_columns(struct Camera *cam, long aposc, long bposc, long xcell, long ycell, struct MinMax *mm)
{
    struct EngineCol *ec;
    ec = front_ec;
    front_ec = back_ec;
    back_ec = ec;
    apos = aposc;
    bpos = bposc;
    if (lens_mode != 0)
    {
        fill_in_points_perspective(cam, xcell, ycell, mm);
        if (mm->min < mm->max)
        {
          apos = aposc;
          bpos = bposc;
          do_a_plane_of_engine_columns_perspective(xcell, ycell, mm->min, mm->max);
        }
    } else
    if ( settings.video_cluedo_mode )
    {
        fill_in_points_cluedo(cam, xcell, ycell, mm);
        if (mm->min < mm->max)
        {
          apos = aposc;
          bpos = bposc;
          do_a_plane_of_engine_columns_cluedo(xcell, ycell, mm->min, mm->max);
        }
    } else
    {
        fill_in_points_isometric(cam, xcell, ycell, mm);
        if (mm->min < mm->max)
        {
          apos = aposc;
          bpos = bposc;
          do_a_plane_of_engine_columns_isometric(xcell, ycell, mm->min, mm->max);
        }
    }
}

/******************************************************************************/
/* SIMPLE_FAR_VIEW (Endless Keeper, 2026-12-11; the user: more speed at zoom 200 "from a simpler far view"): zoomed out
 * past MAX_ZOOM_DISTANCE 100, the ground the old farthest view showed round the camera (slab-aligned) is drawn as
 * always, and what lies beyond it a slab to a cell: each slab as its middle subtile's column, its faces one quad a
 * cube level (textures repeated across the slab, as they would be over its three subtiles), no ambient occlusion,
 * water wibble or corner jitter. Things on it are drawn as on any other ground. */
#define LOD_STEP 3
#define LOD_POINTS (MINMAX_LENGTH / LOD_STEP + 8)
static long lod_floor_div(long a, long b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }
struct LodPoint {
    long vw;        /* the screen x (no height changes it) */
    long hy;        /* the screen y at the floor's foot, 8 bits of fraction */
    long hz;        /* the depth at the foot */
    long light;     /* the corner's lightness */
};
static struct LodPoint lod_lines[2][LOD_POINTS];
static const struct Column *lod_cols[3][LOD_POINTS]; /* the slab rows sy-1, sy, sy+1: each cell's column */
static unsigned char lod_seen[3][LOD_POINTS];
static long lod_dview_h, lod_dview_z;

static void lod_point(struct LodPoint *lp, long aposc, long bposc0, long xcell, long ycell0, long gx, long gy)
{
    const int64_t apos_l = aposc + (int64_t)(gx - xcell) * 256;
    const int64_t bpos_l = bposc0 - (int64_t)(gy - 1 - ycell0) * 256; /* (a corner line gy is filled with row gy-1's bpos) */
    const int64_t zoom = camera_zoom / pixel_size;
    const int64_t hpos = -(int64_t)view_alt * apos_l;
    const int64_t vx = view_width_over_2 + ((zoom * (object_origin.x + ((bpos_l * camera_matrix.r[0].v[2]
        + (apos_l + camera_matrix.r[0].v[1]) * (camera_matrix.r[0].v[0] - view_alt) - hpos - camera_matrix.r[0].v[3]) >> 14))) >> 16);
    const int64_t vy = view_height_over_2 - ((zoom * (object_origin.y + ((bpos_l * camera_matrix.r[1].v[2]
        + (apos_l + camera_matrix.r[1].v[1]) * (camera_matrix.r[1].v[0] - view_alt) - hpos - camera_matrix.r[1].v[3]) >> 14))) >> 16);
    const int64_t vz = object_origin.z + ((int64_t)cells_away << 8) + ((bpos_l * camera_matrix.r[2].v[2]
        + (apos_l + camera_matrix.r[2].v[1]) * (camera_matrix.r[2].v[0] - view_alt) - hpos - camera_matrix.r[2].v[3]) >> 14);
    long hz = (long)(llabs(vz) >> 1);
    if (hz < 32)
        hz = 0;
    else if (hz >= Z_DRAW_DISTANCE_MAX)
        hz = Z_DRAW_DISTANCE_MAX;
    lp->vw = (long)vx;
    lp->hy = (long)(vy << 8);
    lp->hz = hz;
    long light = get_subtile_lightness(&game.lish, (MapSubtlCoord)gx, (MapSubtlCoord)gy);
    lp->light = max(0L, min(light, 15872L));
}

static void lod_corner(struct EngineCoord *ec, const struct LodPoint *lp, long gx, long gy, int h, TbBool lit)
{
    ec->view_width = lp->vw;
    ec->view_height = (lod_dview_h * h + lp->hy) >> 8;
    long z = lod_dview_z * h + lp->hz;
    if (z < 32)
        z = 0;
    else if (z >= Z_DRAW_DISTANCE_MAX)
        z = Z_DRAW_DISTANCE_MAX;
    ec->z = z;
    ec->x = (gx - engine_world_ox) * COORD_PER_STL;
    ec->y = (gy - engine_world_oy) * COORD_PER_STL;
    ec->render_distance = h * COORD_PER_STL;
    ec->shade_intensity = lit ? (unsigned short)lp->light : 0;
    ec->clip_flags = 0;
    if (ec->view_width < 0)
        ec->clip_flags |= 0x08;
    else if (ec->view_width >= vec_window_width)
        ec->clip_flags |= 0x10;
    if (ec->view_height < 0)
        ec->clip_flags |= 0x20;
    else if (ec->view_height >= vec_window_height)
        ec->clip_flags |= 0x40;
}

/** One triangle of a far quad: as do_a_gpoly_gourad_tr, with the texture spread given (us, vs in tiles) */
static void lod_tri(const struct EngineCoord *e1, const struct EngineCoord *e2, const struct EngineCoord *e3,
    long u1, long v1, long u2, long v2, long u3, long v3, unsigned short textr_id, int a5)
{
    if ((e1->clip_flags & e2->clip_flags & e3->clip_flags & 0x1F8) != 0)
        return;
    if ((e2->view_width - e1->view_width) * (e3->view_height - e2->view_height)
        + (e1->view_height - e2->view_height) * (e3->view_width - e2->view_width) <= 0)
        return;
    if (getpoly >= poly_pool_end)
        return;
    long z = max(e1->z, max(e2->z, e3->z));
    struct BucketKindPolygonStandard *poly = (struct BucketKindPolygonStandard *)getpoly;
    getpoly += sizeof(struct BucketKindPolygonStandard);
    const long bucket_index = z / 16;
    poly->b.next = buckets[bucket_index];
    poly->b.kind = QK_PolygonStandard;
    buckets[bucket_index] = bucket_link(&poly->b);
    poly->block = textr_id;
    engine_poly_world_set(poly, (struct EngineCoord *)e1, (struct EngineCoord *)e2, (struct EngineCoord *)e3);
    poly->ground = 0;
    poly->gx = 0;
    poly->gy = 0;
    const struct EngineCoord *ec[3] = {e1, e2, e3};
    const long uu[3] = {u1, u2, u3}, vv[3] = {v1, v2, v3};
    struct PolyPoint *pp[3] = {&poly->vertex_first, &poly->vertex_second, &poly->vertex_third};
    for (int i = 0; i < 3; i++)
    {
        long sh = ec[i]->shade_intensity;
        if (a5 >= 0)
            sh = (4 * sh * (a5 + 0x4000)) >> 17;
        pp[i]->X = ec[i]->view_width;
        pp[i]->Y = ec[i]->view_height;
        pp[i]->U = uu[i] + texture_scroll.x.val;
        pp[i]->V = vv[i] + texture_scroll.y.val;
        pp[i]->S = sh << 8;
    }
}

/** A far quad A B C D (as the columns' faces: A-B-C top right, C-D-A bottom left), us x vs tiles of texture */
static void lod_quad(const struct EngineCoord *a, const struct EngineCoord *b, const struct EngineCoord *c,
    const struct EngineCoord *d, int us, int vs, unsigned short textr_id, int a5)
{
    const long U = 0x200000L * us - 1, V = 0x200000L * vs - 1;
    lod_tri(a, b, c, 0, 0, U, 0, U, V, textr_id, a5);
    lod_tri(c, d, a, U, V, 0, V, 0, 0, textr_id, a5);
}

static const struct Column *lod_cell_column(long sx, long sy, unsigned char *seen)
{
    const MapSubtlCoord stl_x = (MapSubtlCoord)(sx * LOD_STEP + 1), stl_y = (MapSubtlCoord)(sy * LOD_STEP + 1);
    struct Map *blk = get_map_block_at(stl_x, stl_y);
    if (!map_block_invalid(blk) && map_block_revealed(blk, my_player_number))
    {
        *seen = 1;
        return get_map_column(blk);
    }
    *seen = 0;
    return get_column(game.unrevealed_column_idx);
}

/** The far ring: every slab cell of the view outside [ix0,ix1) x [iy0,iy1) (subtiles, slab-aligned) */
static void draw_view_far_ring(long aposc, long bposc0, long xcell, long ycell0, long ix0, long ix1, long iy0, long iy1)
{
    const long zoom = camera_zoom / pixel_size;
    lod_dview_h = -(zoom * camera_matrix.r[1].v[1]) >> 14;
    lod_dview_z = camera_matrix.r[2].v[1] >> 7;
    const long mm0 = MINMAX_ALMOST_HALF - cells_away;
    const long row_first = ycell0 + 1, row_last = ycell0 + 2 * cells_away - 1; /* the rows the view draws */
    const long sy0 = lod_floor_div(row_first, LOD_STEP), sy1 = lod_floor_div(row_last, LOD_STEP);
    /* the x range: every row's, as slabs */
    long xmin = LONG_MAX, xmax = LONG_MIN;
    for (long r = row_first; r <= row_last; r++)
    {
        const long k = mm0 + (r - ycell0);
        if ((k < 0) || (k >= MINMAX_LENGTH) || (minmaxs[k].min >= minmaxs[k].max))
            continue;
        xmin = min(xmin, xcell + minmaxs[k].min);
        xmax = max(xmax, xcell + minmaxs[k].max);
    }
    if (xmin > xmax)
        return;
    const long sx0 = lod_floor_div(xmin, LOD_STEP) - 1;
    long sx1 = lod_floor_div(xmax, LOD_STEP) + 1;
    if (sx1 - sx0 + 2 >= LOD_POINTS)
        sx1 = sx0 + LOD_POINTS - 3;
    const long ncells = sx1 - sx0 + 1;
    const struct Column *unrev = get_column(game.unrevealed_column_idx);
    engine_poly_world = 1;
    /* the first corner line and the rows above and at the first */
    for (long i = 0; i <= ncells; i++)
        lod_point(&lod_lines[0][i], aposc, bposc0, xcell, ycell0, (sx0 + i) * LOD_STEP, sy0 * LOD_STEP);
    for (long i = 0; i < ncells; i++)
    {
        lod_cols[0][i] = lod_cell_column(sx0 + i, sy0 - 1, &lod_seen[0][i]);
        lod_cols[1][i] = lod_cell_column(sx0 + i, sy0, &lod_seen[1][i]);
    }
    int back = 0;
    for (long sy = sy0; sy <= sy1; sy++)
    {
        const int front = back ^ 1;
        const int rprev = (int)((sy - sy0) % 3), rcur = (int)((sy - sy0 + 1) % 3), rnext = (int)((sy - sy0 + 2) % 3);
        for (long i = 0; i <= ncells; i++)
            lod_point(&lod_lines[front][i], aposc, bposc0, xcell, ycell0, (sx0 + i) * LOD_STEP, (sy + 1) * LOD_STEP);
        for (long i = 0; i < ncells; i++)
            lod_cols[rnext][i] = lod_cell_column(sx0 + i, sy + 1, &lod_seen[rnext][i]);
        /* this slab row's x range: its three subtile rows' */
        long rx0 = LONG_MAX, rx1 = LONG_MIN;
        for (long r = sy * LOD_STEP; r < sy * LOD_STEP + LOD_STEP; r++)
        {
            const long k = mm0 + (r - ycell0);
            if ((r < row_first) || (r > row_last) || (k < 0) || (k >= MINMAX_LENGTH) || (minmaxs[k].min >= minmaxs[k].max))
                continue;
            rx0 = min(rx0, xcell + minmaxs[k].min);
            rx1 = max(rx1, xcell + minmaxs[k].max);
        }
        const TbBool inner_row = (sy * LOD_STEP >= iy0) && (sy * LOD_STEP < iy1);
        for (long i = 1; (rx0 <= rx1) && (i < ncells - 1); i++)
        {
            const long sx = sx0 + i;
            if ((sx * LOD_STEP + LOD_STEP <= rx0) || (sx * LOD_STEP > rx1))
                continue;
            if (inner_row && (sx * LOD_STEP >= ix0) && (sx * LOD_STEP < ix1))
                continue; /* (drawn in full) */
            const struct Column *col = lod_cols[rcur][i];
            const TbBool seen = lod_seen[rcur][i];
            const long gx0 = sx * LOD_STEP, gx1 = gx0 + LOD_STEP, gy0 = sy * LOD_STEP, gy1 = gy0 + LOD_STEP;
            const MapSubtlCoord mid_x = (MapSubtlCoord)(gx0 + 1), mid_y = (MapSubtlCoord)(gy0 + 1);
            /* the things on its nine subtiles */
            if (seen)
            {
                forest_at_far(sx, sy);
                for (long ty = gy0; ty < gy1; ty++)
                    for (long tx = gx0; tx < gx1; tx++)
                    {
                        struct Map *blk = get_map_block_at((MapSubtlCoord)tx, (MapSubtlCoord)ty);
                        if (map_block_invalid(blk) || !map_block_revealed(blk, my_player_number))
                            continue;
                        const long ti = get_mapwho_thing_index(blk);
                        if (ti > 0)
                            do_map_who((short)ti);
                    }
            }
            const struct LodPoint *b0 = &lod_lines[back][i], *b1 = &lod_lines[back][i + 1];
            const struct LodPoint *f0 = &lod_lines[front][i], *f1 = &lod_lines[front][i + 1];
            const unsigned short m_cur = col->solidmask;
            const unsigned short m_back = lod_cols[rprev][i]->solidmask, m_front = lod_cols[rnext][i]->solidmask;
            const unsigned short m_left = lod_cols[rcur][i - 1]->solidmask, m_right = lod_cols[rcur][i + 1]->solidmask;
            const unsigned short faced = m_cur & ~(m_back & m_front & m_left & m_right);
            struct EngineCoord eb0[2], eb1[2], ef0[2], ef1[2];
            int ncor = 0;
            for (unsigned short mask = 1; (mask <= faced) && (ncor < COLUMN_STACK_HEIGHT); mask <<= 1, ncor++)
            {
                if ((mask & faced) == 0)
                    continue;
                lod_corner(&eb0[0], b0, gx0, gy0, ncor, seen); lod_corner(&eb0[1], b0, gx0, gy0, ncor + 1, seen);
                lod_corner(&eb1[0], b1, gx1, gy0, ncor, seen); lod_corner(&eb1[1], b1, gx1, gy0, ncor + 1, seen);
                lod_corner(&ef0[0], f0, gx0, gy1, ncor, seen); lod_corner(&ef0[1], f0, gx0, gy1, ncor + 1, seen);
                lod_corner(&ef1[0], f1, gx1, gy1, ncor, seen); lod_corner(&ef1[1], f1, gx1, gy1, ncor + 1, seen);
                struct CubeConfigStats *cubed = get_display_cube_stats(col->cubes[ncor], mid_x, mid_y);
                if ((mask & m_back) == 0)
                    lod_quad(&eb1[1], &eb0[1], &eb0[0], &eb1[0], LOD_STEP, 1,
                        engine_remap_texture_blocks(mid_x, mid_y, cubed->texture_id[sideoris[0].back_texture_index]), normal_shade_back);
                if ((mask & m_front) == 0)
                    lod_quad(&ef0[1], &ef1[1], &ef1[0], &ef0[0], LOD_STEP, 1,
                        engine_remap_texture_blocks(mid_x, mid_y, cubed->texture_id[sideoris[0].front_texture_index]), normal_shade_front);
                if ((mask & m_left) == 0)
                    lod_quad(&eb0[1], &ef0[1], &ef0[0], &eb0[0], LOD_STEP, 1,
                        engine_remap_texture_blocks(mid_x, mid_y, cubed->texture_id[sideoris[0].bottom_texture_index]), normal_shade_left);
                if ((mask & m_right) == 0)
                    lod_quad(&ef1[1], &eb1[1], &eb1[0], &ef1[0], LOD_STEP, 1,
                        engine_remap_texture_blocks(mid_x, mid_y, cubed->texture_id[sideoris[0].top_texture_index]), normal_shade_right);
            }
            /* the top */
            ncor = floor_height_table[m_cur];
            unsigned short top_tex = 0;
            TbBool top = false;
            if (ncor > 0)
            {
                struct CubeConfigStats *cubed = get_display_cube_stats(*(short *)((char *)&col->floor_texture + 2 * ncor + 1), mid_x, mid_y);
                top_tex = engine_remap_top_texture_blocks(mid_x, mid_y, cubed->texture_id[4]);
                top = true;
            } else if (!cube_is_abyss(game.top_cube[col->floor_texture]))
            {
                top_tex = engine_remap_top_texture_blocks(mid_x, mid_y, col->floor_texture);
                top = true;
            }
            if (top)
            {
                lod_corner(&eb0[0], b0, gx0, gy0, ncor, seen);
                lod_corner(&eb1[0], b1, gx1, gy0, ncor, seen);
                lod_corner(&ef1[0], f1, gx1, gy1, ncor, seen);
                lod_corner(&ef0[0], f0, gx0, gy1, ncor, seen);
                lod_quad(&eb0[0], &eb1[0], &ef1[0], &ef0[0], LOD_STEP, LOD_STEP, top_tex, -1);
            }
            (void)unrev;
        }
        back = front;
    }
    engine_poly_world = 0;
}

/**
 * Draws rectangular area of engine columns.
 * @param aposc
 * @param bposc
 * @param xcell
 * @param ycell
 */
static void draw_view_map_plane(struct Camera *cam, long aposc, long bposc, long xcell, long ycell, long source_zoom)
{
    struct MinMax *mm;
    long i;
    i = MINMAX_ALMOST_HALF-cells_away;
    if (i < 0)
        i = 0;
    mm = &minmaxs[i];
    /* SIMPLE_FAR_VIEW: past zoom 100 only the old farthest view's square round the camera is drawn in full */
    long far_r = (simple_far_view && (lens_mode == 0) && !settings.video_cluedo_mode && (source_zoom > 0))
        ? (long)((int64_t)cells_away * source_zoom / CAMERA_ZOOM_AT_100) : LONG_MAX;
    if (far_r < cells_away - LOD_STEP)
    {
        const long cx = xcell, cy = ycell + cells_away + 1;
        far_r = max(far_r, 24L);
        const long ix0 = lod_floor_div(cx - far_r, LOD_STEP) * LOD_STEP, ix1 = (lod_floor_div(cx + far_r, LOD_STEP) + 1) * LOD_STEP;
        const long iy0 = lod_floor_div(cy - far_r, LOD_STEP) * LOD_STEP, iy1 = (lod_floor_div(cy + far_r, LOD_STEP) + 1) * LOD_STEP;
        const long ycell0 = ycell, bposc0 = bposc;
        TbBool started = false;
        for (long r = ycell + 1; r <= ycell0 + 2 * cells_away - 1; r++)
        {
            bposc -= 256;
            mm++;
            if ((r < iy0 - 1) || (r >= iy1))
                continue;
            struct MinMax pair[2];
            for (int k = 0; k < 2; k++)
            {
                pair[k].min = max(mm[k].min, ix0 - xcell);
                pair[k].max = min(mm[k].max, ix1 - xcell);
                if (pair[k].min > pair[k].max)
                {
                    pair[k].min = 100000;
                    pair[k].max = -100000;
                }
            }
            if (!started)
            {
                prepare_draw_plane_of_engine_columns(cam, aposc, bposc, xcell, r, pair);
                started = true;
                continue;
            }
            draw_plane_of_engine_columns(cam, aposc, bposc, xcell, r, pair);
        }
        draw_view_far_ring(aposc, bposc0, xcell, ycell0, ix0, ix1, iy0, iy1);
        return;
    }
    prepare_draw_plane_of_engine_columns(cam, aposc, bposc, xcell, ycell, mm);

    for (i = 2*cells_away-1; i > 0; i--)
    {
        ycell++;
        bposc -= 256;
        mm++;
        draw_plane_of_engine_columns(cam, aposc, bposc, xcell, ycell, mm);
    }
}

static void water_map_frame(struct Camera *cam);

void draw_view(struct Camera *cam, unsigned char a2)
{
    long zoom_mem;
    long xcell;
    long ycell;
    long i;
    long aposc;
    long bposc;
    SYNCDBG(9,"Starting");
    calculate_hud_scale(cam);
    camera_zoom = scale_camera_zoom_to_screen(cam->zoom);
    zoom_mem = cam->zoom;//TODO [zoom] remove when all cam->zoom will be changed to camera_zoom
    cam->zoom = camera_zoom;//TODO [zoom] remove when all cam->zoom will be changed to camera_zoom
    long x = cam->mappos.x.val;
    long y = cam->mappos.y.val;
    engine_world_ox = x / COORD_PER_STL;   /* (depth effects) */
    engine_world_oy = y / COORD_PER_STL;
    long z = cam->mappos.z.val;

    getpoly = poly_pool;
    memset(buckets, 0, sizeof(buckets));
    /* third-person Possession: the possessed creature (hidden in first person) is drawn, without its flower */
    third_person_shown_thing = ((lens_mode != 0) && local_possession_third_person()) ? get_local_user_state()->controlled_thing_idx : 0;
    third_person_near_depth = 0;
    if (third_person_shown_thing != 0)
    {
        /* things much nearer the camera than the creature (a Heart it walks past, a creature close behind it) would
           cover the screen: they are left out, as the camera's view goes past them */
        const struct ThingInterpolateResult tp = interpolate_thing(thing_get(third_person_shown_thing));
        third_person_near_depth = get_2d_distance(&tp.mappos, &cam->mappos) / 2;
    }
    if (!game.lion_scene) world_migrate_cursor_box(); /* endless worlds: the 5x5 highlight of Move The Heart's placing */
    if (!game.lion_scene) world_reaper_cursor_box(); /* endless worlds: the Reaper's placing (green: he can be summoned there) */
    if (!game.lion_scene) world_debug_menu_cursor_box(); /* the debug menu's creature placer (cheats on) */
    if (map_volume_box.visible)
    {
        poly_pool_end_reserve(14);
    }
    else
    {
        poly_pool_end_reserve(4);
    }
    i = lens_mode;
    if ((i < 0) || (i >= PERS_ROUTINES_COUNT))
    {
        i = 0;
    }

    perspective = perspective_routines[i];
    rotpers = rotpers_routines[i];
    update_fade_limits(cells_away);
    init_coords_and_rotation(&object_origin,&camera_matrix);
    rotate_base_axis(&camera_matrix, cam->rotation_angle_x, 2);
    update_normal_shade(&camera_matrix);
    rotate_base_axis(&camera_matrix, -cam->rotation_angle_y, 1);
    rotate_base_axis(&camera_matrix, -cam->rotation_angle_z, 3);
    cam_map_angle = cam->rotation_angle_x;
    map_roll = cam->rotation_angle_z;
    map_tilt = -cam->rotation_angle_y;

    frame_wibble_generate();
    view_alt = z;
    hand_overhead = lens_mode != 0 && local_carried_view();
    if (lens_mode != 0)
    { // 1st person
        cells_away = hand_overhead ? min(max_i_can_see, 48) : max_i_can_see;
        update_fade_limits(cells_away);
        fade_range = (fade_max - fade_min) >> 8;
        setup_rotate_stuff(x, y, z, fade_max, fade_min, lens, cam_map_angle, map_roll);
    }
    else
    { // isometric and straight view
        fade_min = 1000000;
        setup_rotate_stuff(x, y, z, fade_max, fade_min, camera_zoom/pixel_size, cam_map_angle, map_roll);
        do_perspective_rotation(x, y, z);
        cells_away = compute_cells_away();
    }

    xcell = (x >> 8);
    tile_reused = tile_errors = 0;
    fog_spans = fog_caps = fog_seen = fog_hits = fog_fills = 0;
    span_corners = span_pairs = span_errors = 0;
    erc_frame_begin(xcell);
    // Only the full isometric distance path amortises the extra tests.
    iso_span = world_paged && cells_away >= 128 && !lens_mode && !settings.video_cluedo_mode &&
        iso_fog == 1 && iso_rows && tile_mode == 1 && !iso_retain ? span_mode : 0;
    vault_frame();
    aposc = -(x & 0xFF);
    bposc = (cells_away << 8) + (y & 0xFF);
    ycell = (y >> 8) - (cells_away+1);
    find_gamut();
    fiddle_gamut(xcell, ycell + (cells_away+1));

    static int trace_save = -1;
    if (trace_save < 0) trace_save = getenv("KFX_SAVE_TRACE") != NULL;
    const uint64_t plane_cycles = trace_save ? kfx_thread_cycles() : 0;
    const int64_t plane_start_ns = get_time_tick_ns();
    wb_floor_begin();
    draw_view_map_plane(cam, aposc, bposc, xcell, ycell, zoom_mem);
    if (skip_forest == 2)
        SYNCLOG("ViewCost %u %u %u %lld", view_cells, view_skipped, view_lists, (long long)view_list_ns);
    if (tile_mode == 2 && tile_reused)
    {
        SYNCLOG("Tile template compared %u mismatches %u", tile_reused, tile_errors);
        if (tile_errors)
            ERRORLOG("Tile template expansion differs from original");
    }
    if (span_mode == 2)
    {
        SYNCLOG("SpanCheck %u %u %u", span_corners, span_pairs, span_errors);
        if (span_errors) ERRORLOG("Hidden terrain DIFFERENT on %u samples", span_errors);
    }
    if (iso_retain)
        SYNCLOG("FogReuse %u %u %u", fog_seen, fog_hits, fog_fills);
    if (iso_fog == 2)
        SYNCLOG("FogCheck %u %u", fog_spans, fog_caps);
    if (iso_rows == 2 || iso_models == 2 || iso_lights == 2)
        SYNCLOG("IsoCheck %u %u %u %u %u %u", row_cells, water_tests, shot_tests,
            light_tests, light_builds, light_fallbacks);
    erc_active = false;
    const int64_t plane_ns = get_time_tick_ns() - plane_start_ns;
    const uint64_t plane_used = trace_save ? kfx_thread_cycles() - plane_cycles : 0;
    {
        /* test switch KFX_RENDER_POOLLOG=1 (2026-12-11, Max Zoom Distance 200): the most of the pool the ground took,
           logged when it grows by a tenth */
        static int pool_log = -1;
        static long pool_peak = 0;
        if (pool_log < 0)
            pool_log = (getenv("KFX_RENDER_POOLLOG") != NULL) ? 1 : 0;
        const long used = (long)(getpoly - poly_pool);
        if (pool_log && (used > pool_peak + pool_peak / 10))
        {
            pool_peak = used;
            JUSTLOG("Render pool: the ground took %ld of %ld bytes at zoom %ld, %d cells away", used, (long)sizeof(poly_pool),
                (long)camera_zoom, (int)cells_away);
        }
    }
    if (getpoly >= poly_pool_end)
    {
        /* the ground left over was not drawn: the screen's background (dark green) showed there (2026-12-06, the
           user: the farthest zoom-out had a green shape at the foot of the view, the 16 MiB pool full) */
        static TbBool pool_full_logged = false;
        if (!pool_full_logged)
            WARNLOG("Render pool full (%ld bytes) at zoom %ld: the ground past it was not drawn", (long)sizeof(poly_pool), (long)camera_zoom);
        pool_full_logged = true;
    }
    {
        /* a joined game: creatures this player just dropped stand where they were dropped until the server has them
           there (world_hand_predict.c) */
        struct Thing *ghosts[WORLD_HAND_PREDICT_MAX];
        const int nghosts = world_hand_predict_ghosts_begin(ghosts, WORLD_HAND_PREDICT_MAX);
        for (int gi = 0; gi < nghosts; gi++)
            do_map_who_for_thing(ghosts[gi]);
    }

    if (!game.lion_scene && map_volume_box.visible && should_draw_cursor_box(get_displayed_user())) {
        poly_pool_end_reserve(0);
        if (world_migrate_armed()) {
            /* The isometric renderer reverses the box's Y endpoints. */
            const struct MapVolumeBox heart = map_volume_box;
            struct MapVolumeBox portal;
            const TbBool show_portal = world_migrate_portal_box(&portal);
            create_map_volume_box(x, y, z, map_volume_box.color);
            if (show_portal) {
                map_volume_box = portal;
                create_map_volume_box(x, y, z, map_volume_box.color);
                map_volume_box = heart;
            }
        }
        else
            process_isometric_map_volume_box(x, y, z, my_player_number);
    }
    queue_blood_fountains();
    if (!game.lion_scene) world_fill_draw_marks(x, y, z, 0, NULL, 0); /* endless worlds: the Fill room's marks */
    keepsake_float_gem_draw();            /* Endless Keeper: the Treasury's floating gem (the Keepsakes Inventory) */
    const int64_t effects_start_ns=get_time_tick_ns();
    if (!game.lion_scene) world_particles_iso(cam, cells_away); /* Endless Keeper: embers, dust, sparks (keeperfx.cfg PARTICLES) */
    if (!game.lion_scene) world_resurrect_iso(cam);             /* Endless Keeper: the Monks' Resurrection orbs and sparkles (2026-12-15) */
    if (!game.lion_scene) world_intimidate_iso(cam);            /* Endless Keeper: Intimidation's red rings (2026-12-11) */
    world_dynlight_iso(cam, cells_away);  /* Endless Keeper: coloured lights (keeperfx.cfg DYNAMIC_LIGHTING) */
    world_fog_iso(cam, cells_away);       /* Endless Keeper: volumetric fog (keeperfx.cfg VOLUMETRIC_FOG) */
    water_map_frame(cam);                 /* Endless Keeper: the water's glints stay on the water (WATER_EFFECTS) */

    const uint64_t submit_cycles = trace_save ? kfx_thread_cycles() : 0;
    const int64_t submit_start_ns = get_time_tick_ns();
    WorldViewRenderer_DrawIsometricView();
    const int64_t submit_end_ns = get_time_tick_ns();
    SaveManager_TerrainSubmitted(plane_ns + submit_end_ns - submit_start_ns);
    if (world_mode_active()) world_info_scene(plane_ns,submit_end_ns-submit_start_ns,submit_start_ns-effects_start_ns);
    if (trace_save)
        SYNCLOG("BenchDraw %lld %lld %llu %lld %lld %llu", (long long)plane_start_ns, (long long)plane_ns,
            (unsigned long long)plane_used, (long long)submit_start_ns, (long long)submit_end_ns,
            (unsigned long long)(kfx_thread_cycles() - submit_cycles));
    if (!game.lion_scene) vault_wires();
    {
        /* test switch KFX_RENDER_POOLLOG: the view's cost, averaged over 60 frames: the ground's cells built
           (draw_view_map_plane) and the draw list handed to the renderer */
        static int64_t sum_plane = 0, sum_submit = 0;
        static int frames = 0;
        static int timing_log = -1;
        if (timing_log < 0)
            timing_log = (getenv("KFX_RENDER_POOLLOG") != NULL) ? 1 : 0;
        if (timing_log)
        {
            sum_plane += plane_ns;
            sum_submit += get_time_tick_ns() - submit_start_ns;
            if (++frames >= 60)
            {
                JUSTLOG("View timing: cells %.2f ms, renderer %.2f ms a frame, zoom %ld, %d cells away, pool %ld KiB",
                    (double)sum_plane / frames / 1e6, (double)sum_submit / frames / 1e6, (long)camera_zoom, (int)cells_away,
                    (long)((getpoly - poly_pool) / 1024));
                sum_plane = sum_submit = 0;
                frames = 0;
            }
        }
    }
    world_hand_predict_ghosts_end(); /* the dropped creatures drawn: back as the server's state has them */
    cam->zoom = zoom_mem;//TODO [zoom] remove when all cam->zoom will be changed to camera_zoom
    SYNCDBG(9,"Finished");
}

static void clear_fast_bucket_list(void)
{
    getpoly = poly_pool;
    memset(buckets, 0, sizeof(buckets));
}

static void draw_texturedquad_block(struct BucketKindTexturedQuad *txquad)
{
    struct PolyPoint point_a;
    struct PolyPoint point_b;
    struct PolyPoint point_c;
    struct PolyPoint point_d;
    vec_mode = VM_QuadTextured;
    switch (txquad->marked_mode) // Is visible/selected
    {
    case 0:
        vec_map = block_ptrs[TEXTURE_LAND_MARKED_LAND];
        break;
    case 1:
        vec_map = block_ptrs[TEXTURE_LAND_MARKED_GOLD];
        break;
    case 3:
    default:
        vec_map = block_ptrs[txquad->texture_idx];
        break;
    }
    point_a.X = (txquad->texture_x >> 8) / pixel_size;
    point_a.Y = (txquad->texture_y >> 8) / pixel_size;
    point_a.U = orient_to_mapU1[txquad->orient] + txquad->texture_scroll.x.val;
    point_a.V = orient_to_mapV1[txquad->orient] + txquad->texture_scroll.y.val;
    point_a.S = txquad->shade_intensity0;
    point_d.X = ((txquad->zoom_x + txquad->texture_x) >> 8) / pixel_size;
    point_d.Y = (txquad->texture_y >> 8) / pixel_size;
    point_d.U = orient_to_mapU2[txquad->orient] + txquad->texture_scroll.x.val;
    point_d.V = orient_to_mapV2[txquad->orient] + txquad->texture_scroll.y.val;
    point_d.S = txquad->shade_intensity1;
    point_b.X = ((txquad->zoom_x + txquad->texture_x) >> 8) / pixel_size;
    point_b.Y = ((txquad->zoom_y + txquad->texture_y) >> 8) / pixel_size;
    point_b.U = orient_to_mapU3[txquad->orient] + txquad->texture_scroll.x.val;
    point_b.V = orient_to_mapV3[txquad->orient] + txquad->texture_scroll.y.val;
    point_b.S = txquad->shade_intensity2;
    point_c.X = (txquad->texture_x >> 8) / pixel_size;
    point_c.Y = ((txquad->zoom_y + txquad->texture_y) >> 8) / pixel_size;
    point_c.U = orient_to_mapU4[txquad->orient] + txquad->texture_scroll.x.val;
    point_c.V = orient_to_mapV4[txquad->orient] + txquad->texture_scroll.y.val;
    point_c.S = txquad->shade_intensity3;
    draw_gpoly(&point_a, &point_d, &point_b);
    draw_gpoly(&point_a, &point_b, &point_c);
}

void display_fast_drawlist(struct Camera *cam) // Draws frontview only. Not isometric or 1st person view.
{
    int bucket_num;
    union {
        struct BasicQ *b;
        // Unused in display_fast_drawlist()
        struct BucketKindPolygonStandard *polygonStandard;
        struct BucketKindPolygonNearFP *polygonNearFP;
        struct BucketKindCreatureShadow *creatureShadow;
        // Used
        struct BucketKindJontySprite *jontySprite;
        struct BucketKindSlabSelector *slabSelector;
        struct BucketKindCreatureStatus *creatureStatus;
        struct BucketKindTexturedQuad *texturedQuad;
        struct BucketKindFloatingGoldText *floatingGoldText;
        struct BucketKindRoomFlag *roomFlag;
    } item;
    // Color rendering array pointers used by draw_keepersprite()
    render_fade_tables = pixmap.fade_tables;
    render_ghost = pixmap.ghost;
    render_alpha = (unsigned char *)&alpha_sprite_table;
    render_problems = 0;
    thing_pointed_at = 0;

    for (bucket_num = BUCKETS_COUNT-1; bucket_num >= 0; bucket_num--)
    {
        for (item.b = bucket_item(buckets[bucket_num]); item.b != NULL; item.b = bucket_item(item.b->next))
        {
            switch (item.b->kind)
            {
            case QK_JontySprite: // Creatures and things
                draw_fastview_mapwho(cam, item.jontySprite);
                break;
            case QK_SlabSelector: // Selection outline box for placing/digging slabs
                draw_clipped_line(
                    item.slabSelector->p.X,
                    item.slabSelector->p.Y,
                    item.slabSelector->p.U,
                    item.slabSelector->p.V,
                    item.slabSelector->p.S);
                break;
            case QK_CreatureStatus: // Status flower above creature heads
                draw_status_sprites(item.creatureStatus->x, item.creatureStatus->y, item.creatureStatus->thing);
                break;
            case QK_TextureQuad: // Textured polygons
                draw_texturedquad_block(item.texturedQuad);
                break;
            case QK_FloatingGoldText: // Floating gold text when placing or selling a slab
                draw_engine_number(item.floatingGoldText);
                break;
            case QK_PolygonNearFP:
                draw_subdivided_near_polygon((struct BucketKindPolygonNearFP *)item.b);
                break;
            case QK_RoomFlagBottomPole: // The bottom pole part, doesn't affect the status sitting on top of the pole
                draw_engine_room_flagpole(item.roomFlag);
                break;
            case QK_JontyISOSprite: // Spinning Key
                draw_iso_only_fastview_mapwho(cam, item.jontySprite);
                break;
            case QK_RoomFlagStatusBox: // The status sitting on top of the pole
                draw_engine_room_flag_top(item.roomFlag);
                break;
            default:
                render_problems++;
                render_prob_kind = item.b->kind;
                break;
            }
        }
    } // end for(bucket_num...
    if (render_problems > 0) {
        WARNLOG("Incurred %lu rendering problems; last was with poly kind %ld",render_problems,render_prob_kind);
    }
}

/**
 * sub of convert_world_coord_to_front_view_screen_coord for a single point
 *
 * @param player The player determine the point for
 * @param zoom The zoom level of the camera
 * @param vertical_delta The vertical difference between the camera and the pos
 * @param horizontal_delta The horizontal difference between the camera and the pos
 * @return true if projected point is withing player's window, false otherwise
 */

#define PPH_EVEN_ALIGN_MASK 0xFFFE
#define FRONTVIEW_BUCKET_MARGIN 1024
static TbBool project_point_helper(struct PlayerInfo *player, int zoom, MapCoordDelta vertical_delta, MapCoordDelta horizontal_delta, MapCoord pos_z, int32_t *x_out, int32_t *y_out, int32_t *z_out)
{
    int vertical_shift;
    int64_t new_zoom;
    short window_width = local_state.engine_window_width;
    short window_height = local_state.engine_window_height;

    *x_out = (zoom * horizontal_delta >> 16) + (*(uint16_t *)&window_width / 2);
    vertical_shift = zoom * vertical_delta >> 8;
    *z_out = window_height - ((vertical_shift + ((uint16_t)(window_height & PPH_EVEN_ALIGN_MASK) << 7)) >> 8) + FRONTVIEW_BUCKET_MARGIN;
    // prevent 32bit int overflow for the big sprites.
    new_zoom = ((int64_t)zoom * (int16_t)pos_z) << 7;
    *y_out = (int32_t)((vertical_shift + ((uint16_t)(window_height & PPH_EVEN_ALIGN_MASK) << 7)
                        - (int32_t)(new_zoom >> 16)) >> 8);

    return (*x_out >= 0 && *x_out < window_width && *y_out >= 0 && *y_out < window_height);
}

/**
 * determines where on the screen an object should be drawn
 *
 * @param player The player determine the point for
 * @param cam The camera to use for the point
 * @param x_out The x position of the object relative to the camera
 * @param y_out The y position of the object relative to the camera
 * @param z_out The z position of the object relative to the camera
 * @return true if projected point is withing player's window, false otherwise
 */
static TbBool convert_world_coord_to_front_view_screen_coord(struct Coord3d* pos, struct Camera* cam, int32_t * x_out, int32_t * y_out, int32_t * z_out)
{
    int zoom;
    unsigned int orientation;
    int vertical_delta, horizontal_delta;
    long result = 0;
    struct PlayerInfo* player = get_my_player();

    zoom = 32 * camera_zoom / 256;
    orientation = ((unsigned int)(cam->rotation_angle_x + DEGREES_45) / DEGREES_90) & 3;

    switch ( orientation )
    {
        case 0:
            vertical_delta = pos->y.val - cam->mappos.y.val;
            horizontal_delta = pos->x.val - cam->mappos.x.val;
            result = project_point_helper(player, zoom, vertical_delta, horizontal_delta, pos->z.val, x_out, y_out, z_out);
            break;

        case 1:
            vertical_delta = cam->mappos.x.val - pos->x.val;
            horizontal_delta = pos->y.val - cam->mappos.y.val;
            result = project_point_helper(player, zoom, vertical_delta, horizontal_delta, pos->z.val, x_out, y_out, z_out);
            break;

        case 2:
            vertical_delta = cam->mappos.y.val - pos->y.val;
            horizontal_delta = cam->mappos.x.val - pos->x.val;
            result = project_point_helper(player, zoom, vertical_delta, horizontal_delta, pos->z.val, x_out, y_out, z_out);
            break;

        case 3:
            vertical_delta = pos->x.val - cam->mappos.x.val;
            horizontal_delta = cam->mappos.y.val - pos->y.val;
            result = project_point_helper(player, zoom, vertical_delta, horizontal_delta, pos->z.val, x_out, y_out, z_out);
            break;
    }

    return result;
}

/** Endless Keeper (third-person Possession, 2026-11-28): like map_to_screen for the 3D view just drawn, but false for a
 *  point behind the camera (the perspective view's divide makes those land anywhere). Screen pixels, window included. */
/** Endless Keeper (WATER_EFFECTS): a ground point in view pixels (the tiles' own units), either camera. */
static TbBool water_view_point(struct Camera *cam, long x, long y, float *vx, float *vy)
{
    int32_t sx, sy;
    if (cam->view_mode == PVM_FrontView)
    {
        struct Coord3d pos;
        memset(&pos, 0, sizeof(pos));
        pos.x.val = x;
        pos.y.val = y;
        int32_t sz;
        if (!convert_world_coord_to_front_view_screen_coord(&pos, cam, &sx, &sy, &sz))
            return false;
    }
    else
    {
        struct EngineCoord coord = {0};
        coord.x = x - map_x_pos;
        coord.y = 0 - map_z_pos;
        coord.z = map_y_pos - y;
        rotpers(&coord, &camera_matrix);
        if (coord.z < 32)
            return false;
        sx = coord.view_width;
        sy = coord.view_height;
    }
    *vx = (float)sx;
    *vy = (float)sy;
    return true;
}

/** Endless Keeper (WATER_EFFECTS, 2026-12-02): tells the renderer where the ground under the view lies (three points
 *  round the camera, a slab apart, projected as the tiles are), so the water's sheen and glints are laid on the water
 *  and not on the screen; user 2026-12-02: "white shapes that move with the camera" over water. HEAT_SHIMMER uses it
 *  too, so the waves over lava move with the lava ("lava warps while the camera pans"). */
/* the ground map's texels are measured from this (texels, world-fixed: a multiple of 102400 = 3200 subtiles, which the
   heat's waves (period 800 texels) and the water's sheen tile without a seam; endless worlds' places are ~4e8) */
static double water_map_base(long map_coord)
{
    const double t = (double)map_coord / 8.0;
    return floor(t / 102400.0) * 102400.0;
}

static void water_map_frame(struct Camera *cam)
{
    if (((water_effects_level == 0) && (heat_shimmer_level == 0) && (lava_shader_level == 0) && (water_shader_level == 0) && (ice_shader_level == 0)) ||
        (cam == NULL))
        return;
    /* (ICE_SHADER edges: the floor tops' ground is measured from the same base) */
    engine_ground_base_x = water_map_base(cam->mappos.x.val);
    engine_ground_base_y = water_map_base(cam->mappos.y.val);
    creature_submerge_water_marks(cam, engine_ground_base_x, engine_ground_base_y); /* (WATER_SHADER: the Sahuagin's) */
    engine_ground_cam_slb_x = cam->mappos.x.val / (COORD_PER_STL * STL_PER_SLB);
    engine_ground_cam_slb_y = cam->mappos.y.val / (COORD_PER_STL * STL_PER_SLB);
    if ((lens_mode != 0) && (cam->view_mode != PVM_FrontView))
    {
        /* Possession (2026-12-04): a perspective view, which no flat map fits (three points under the camera gave
           none, and the heat's waves stayed on the screen while the lava slid under them; user: "Lava has a Jittery
           movement while the camera moves in Possession mode"). The liquids' plane (height 0) seen through
           rotpers_standard is t = R p / 16384 + o, view = (w/2 + lens tx/tz, h/2 - lens ty/tz), so a ground point
           (X, Y, 1) goes to the view by a 3x3 matrix F; its inverse is the map (texels: X/8, Y/8). */
        double T[3][3];
        const struct M33 *cmx = &camera_matrix;
        const double oo[3] = { (double)object_origin.x, (double)object_origin.y, (double)object_origin.z };
        for (int i = 0; i < 3; i++)
        {
            const double r0 = cmx->r[i].v[0] / 16384.0, r1 = cmx->r[i].v[1] / 16384.0, r2 = cmx->r[i].v[2] / 16384.0;
            T[i][0] = r0;
            T[i][1] = -r2;
            T[i][2] = -r0 * (double)map_x_pos - r1 * (double)map_z_pos + r2 * (double)map_y_pos + oo[i];
        }
        const double w2 = (double)view_width_over_2, h2 = (double)view_height_over_2, ln = (double)lens;
        double F[3][3];
        for (int j = 0; j < 3; j++)
        {
            F[0][j] = w2 * T[2][j] + ln * T[0][j];
            F[1][j] = h2 * T[2][j] - ln * T[1][j];
            F[2][j] = T[2][j];
        }
        const double det = F[0][0] * (F[1][1] * F[2][2] - F[1][2] * F[2][1])
                         - F[0][1] * (F[1][0] * F[2][2] - F[1][2] * F[2][0])
                         + F[0][2] * (F[1][0] * F[2][1] - F[1][1] * F[2][0]);
        if ((fabs(det) < 1e-12) || (lens <= 0))
        {
        RendererSetWaterMap(NULL);
            return;
        }
        double H[3][3];
        H[0][0] = (F[1][1] * F[2][2] - F[1][2] * F[2][1]) / det;
        H[0][1] = (F[0][2] * F[2][1] - F[0][1] * F[2][2]) / det;
        H[0][2] = (F[0][1] * F[1][2] - F[0][2] * F[1][1]) / det;
        H[1][0] = (F[1][2] * F[2][0] - F[1][0] * F[2][2]) / det;
        H[1][1] = (F[0][0] * F[2][2] - F[0][2] * F[2][0]) / det;
        H[1][2] = (F[0][2] * F[1][0] - F[0][0] * F[1][2]) / det;
        H[2][0] = (F[1][0] * F[2][1] - F[1][1] * F[2][0]) / det;
        H[2][1] = (F[0][1] * F[2][0] - F[0][0] * F[2][1]) / det;
        H[2][2] = (F[0][0] * F[1][1] - F[0][1] * F[1][0]) / det;
        /* (X, Y, 1/tz): the last row is positive for the ground in front of the camera; scaled so it is near 1. The
           texels are measured from water_map_base (endless worlds' places are ~4e8: a float keeps 4-texel steps) */
        const double k = 1.0 / (fabs(H[2][0]) * w2 + fabs(H[2][1]) * h2 + fabs(H[2][2]) + 1e-30);
        const double bx = water_map_base(cam->mappos.x.val), by = water_map_base(cam->mappos.y.val);
        float m[9];
        for (int j = 0; j < 3; j++)
        {
            m[j] = (float)((H[0][j] / 8.0 - bx * H[2][j]) * k);
            m[3 + j] = (float)((H[1][j] / 8.0 - by * H[2][j]) * k);
            m[6 + j] = (float)(H[2][j] * k);
        }
        RendererSetWaterMap(m);
        return;
    }
    const long cx = cam->mappos.x.val, cy = cam->mappos.y.val, d = COORD_PER_STL * STL_PER_SLB;
    float x0, y0, x1, y1, x2, y2;
    if (!water_view_point(cam, cx, cy, &x0, &y0) || !water_view_point(cam, cx + d, cy, &x1, &y1) ||
        !water_view_point(cam, cx, cy + d, &x2, &y2))
    {
        RendererSetWaterMap(NULL);
        return;
    }
    /* view pixels -> map: invert the 2x2 the two slab steps make on the screen */
    const float a = x1 - x0, b = x2 - x0, c = y1 - y0, e = y2 - y0;
    const float det = a * e - b * c;
    if (fabsf(det) < 1.0f)
    {
        RendererSetWaterMap(NULL);
        return;
    }
    const float k = (float)d / 8.0f;   /* a slab step in texels (32 a subtile, 256 map units) */
    float m[9];
    m[6] = 0.0f;   /* (a flat map: the third row is (0, 0, 1)) */
    m[7] = 0.0f;
    m[8] = 1.0f;
    m[0] = k * e / det;
    m[1] = -k * b / det;
    m[3] = -k * c / det;
    m[4] = k * a / det;
    m[2] = (float)((double)cx / 8.0 - water_map_base(cx) - ((double)m[0] * x0 + (double)m[1] * y0));
    m[5] = (float)((double)cy / 8.0 - water_map_base(cy) - ((double)m[3] * x0 + (double)m[4] * y0));
    RendererSetWaterMap(m);
}

TbBool map_to_screen_in_front(const struct Coord3d *pos, int32_t *screen_x, int32_t *screen_y)
{
    struct EngineCoord coord = {0};
    coord.x = pos->x.val - map_x_pos;
    coord.y = pos->z.val - map_z_pos;
    coord.z = map_y_pos - pos->y.val;
    rotpers(&coord, &camera_matrix);
    if (coord.z < 32) {
        return false;
    }
    *screen_x = local_state.engine_window_x + coord.view_width * pixel_size;
    *screen_y = local_state.engine_window_y + coord.view_height * pixel_size;
    return true;
}

/* The Sight ellipse can extend off screen even when the doorway is visible. */
static TbBool project_unclipped(struct Coord3d *pos, int32_t *x, int32_t *y)
{
    struct Camera *cam = get_local_active_camera();
    if (cam->view_mode == PVM_FrontView) {
        int32_t z;
        return convert_world_coord_to_front_view_screen_coord(pos, cam, x, y, &z);
    } else {
        struct EngineCoord coord = {0};
        coord.x = pos->x.val - map_x_pos;
        coord.y = pos->z.val - map_z_pos;
        coord.z = map_y_pos - pos->y.val;
        rotpers(&coord, &camera_matrix);
        *x = coord.view_width * pixel_size;
        *y = coord.view_height * pixel_size;
        return true;
    }
}

#include "blood_fountain.inc"

static void queue_blood_fountains(void)
{
    if (!world_mode_active()) return;
    struct Camera *cam=get_local_active_camera();
    for (PlayerNumber p=0; p<PLAYERS_COUNT; p++)
    {
        const struct Dungeon *d=get_players_num_dungeon(p);
        if (dungeon_invalid(d)) continue;
        int guard=0;
        for (RoomIndex id=d->room_list_start[RoK_BLOODY_POOL]; id && guard++<ROOMS_COUNT;)
        {
            const struct Room *r=room_get(id);
            if (!room_exists(r)) break;
            id=r->next_of_owner;
            const int cx=r->central_stl_x, cy=r->central_stl_y;
            if (r->slabs_count<25 || !map_block_revealed(get_map_block_at(cx,cy),my_player_number) ||
                !bloody_fountain_fits(r,subtile_slab(cx),subtile_slab(cy))) continue;
            struct Coord3d pt;
            pt.x.val=subtile_coord_center(cx);
            pt.y.val=subtile_coord_center(cy);
            pt.z.val=0;
            if (abs(pt.x.val-cam->mappos.x.val)>32768 || abs(pt.y.val-cam->mappos.y.val)>32768) continue;
            queue_pool_model(&pt,cam);
        }
    }
}

TbBool map_to_screen(struct Coord3d *pos, int32_t *screen_x, int32_t *screen_y)
{
    int32_t x, y;
    if (!project_unclipped(pos, &x, &y)) return false;
    *screen_x = local_state.engine_window_x + x;
    *screen_y = local_state.engine_window_y + y;
    return x >= 0 && y >= 0 && x < local_state.engine_window_width && y < local_state.engine_window_height;
}

TbBool engine_project_point(long wx, long wy, long wz, long *scr_x, long *scr_y, long *bucket)
{
    return engine_project_point_margin(wx, wy, wz, 48, scr_x, scr_y, bucket);
}

void engine_view_size(long *w, long *h)
{
    const long ps = (pixel_size > 0) ? pixel_size : 1;
    *w = local_state.engine_window_width / ps;
    *h = local_state.engine_window_height / ps;
}

/** Endless Keeper (2026-12-04): how far in front of the camera a world point is (the projection's depth; Possession's
 *  dynamic lights are sized by it). */
long engine_view_depth(long wx, long wy, long wz)
{
    struct EngineCoord ecor;
    memset(&ecor, 0, sizeof(ecor));
    ecor.x = wx - map_x_pos;
    ecor.z = map_y_pos - wy;
    ecor.y = wz - map_z_pos;
    rotpers(&ecor, &camera_matrix);
    return ecor.z;
}

TbBool engine_project_point_margin(long wx, long wy, long wz, long margin, long *scr_x, long *scr_y, long *bucket)
{
    struct EngineCoord ecor;
    memset(&ecor, 0, sizeof(ecor));
    ecor.x = wx - map_x_pos;
    ecor.z = map_y_pos - wy;
    ecor.y = wz - map_z_pos;
    rotpers(&ecor, &camera_matrix);
    if (ecor.z <= 64)
        return false;
    *bucket = lens_mode ? (ecor.z - 64) / 16 : (ecor.z - 64) / 16 - 6;
    if (*bucket < 0) *bucket = 0;
    if (*bucket > BUCKETS_COUNT - 1) *bucket = BUCKETS_COUNT - 1;
    const long ps = (pixel_size > 0) ? pixel_size : 1;
    *scr_x = ecor.view_width / ps;
    *scr_y = ecor.view_height / ps;
    /* off the view (with a margin): not wanted */
    const long w = local_state.engine_window_width / ps, h = local_state.engine_window_height / ps;
    if ((*scr_x < -margin) || (*scr_y < -margin) || (*scr_x > w + margin) || (*scr_y > h + margin))
        return false;
    return true;
}

static void add_thing_sprite_to_polypool(struct Thing *thing, long scr_x, long scr_y, long a4, long bckt_idx)
{
    struct BucketKindJontySprite *poly;
    if (bckt_idx >= BUCKETS_COUNT)
        bckt_idx = BUCKETS_COUNT-1;
    else
    if (bckt_idx < 0)
        bckt_idx = 0;
    poly = (struct BucketKindJontySprite *)getpoly;
    getpoly += sizeof(struct BucketKindJontySprite);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_JontySprite;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);
    poly->thing = thing;
    if (pixel_size > 0)
    {
        poly->scr_x = scr_x / pixel_size;
        poly->scr_y = scr_y / pixel_size;
    }
    poly->depth_fade = a4;
    poly->bucket_idx = bckt_idx;
}

static void add_spinning_key_to_polypool(struct Thing *thing, long scr_x, long scr_y, long a4, long bckt_idx)
{
    struct BucketKindJontySprite *poly;
    if (bckt_idx >= BUCKETS_COUNT)
      bckt_idx = BUCKETS_COUNT-1;
    else
    if (bckt_idx < 0)
      bckt_idx = 0;
    poly = (struct BucketKindJontySprite *)getpoly;
    getpoly += sizeof(struct BucketKindJontySprite);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_JontyISOSprite;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);
    poly->thing = thing;
    if (pixel_size > 0)
    {
      poly->scr_x = scr_x / pixel_size;
      poly->scr_y = scr_y / pixel_size;
    }
    poly->depth_fade = a4;
    poly->bucket_idx = bckt_idx;
}

// Creature status flower above head in FrontView
static void create_status_box_element(struct Thing *thing, long a2, long a3, long a4, long bckt_idx) //
{
    struct BucketKindCreatureStatus *poly;
    if (bckt_idx >= BUCKETS_COUNT) {
      bckt_idx = BUCKETS_COUNT-1;
    } else
    if (bckt_idx < 0) {
      bckt_idx = 0;
    }
    poly = (struct BucketKindCreatureStatus *)getpoly;
    getpoly += sizeof(struct BucketKindCreatureStatus);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_CreatureStatus;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);
    poly->thing = thing;
    if (pixel_size > 0)
    {
        poly->x = a2 / pixel_size;
        poly->y = a3 / pixel_size;
    }
    poly->z = a4;
}

static void add_textruredquad_to_polypool(long x, long y, long texture_idx, long zoom, long orient, long lightness, long marked_mode, long bckt_idx)
{
    struct BucketKindTexturedQuad *poly;
    if (bckt_idx >= BUCKETS_COUNT) {
      bckt_idx = BUCKETS_COUNT-1;
    } else if (bckt_idx < 0) {
      bckt_idx = 0;
    }
    poly = (struct BucketKindTexturedQuad *)getpoly;
    getpoly += sizeof(struct BucketKindTexturedQuad);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_TextureQuad;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);

    poly->texture_idx = texture_idx;
    poly->texture_x = x;
    poly->texture_y = y;
    poly->texture_scroll = texture_scroll;
    poly->zoom_x = zoom;
    poly->zoom_y = zoom;
    poly->orient = orient;
    poly->shade_intensity0 = lightness;
    poly->shade_intensity1 = lightness;
    poly->shade_intensity2 = lightness;
    poly->shade_intensity3 = lightness;
    poly->marked_mode = marked_mode;
}

static void add_lgttextrdquad_to_polypool(long x, long y, long texture_idx, long zoom_x, long zoom_y, long orient, long lg0, long lg1, long lg2, long lg3, long bckt_idx)
{
    struct BucketKindTexturedQuad *poly;
    if (bckt_idx >= BUCKETS_COUNT) {
      bckt_idx = BUCKETS_COUNT-1;
    } else if (bckt_idx < 0) {
      bckt_idx = 0;
    }
    poly = (struct BucketKindTexturedQuad *)getpoly;
    getpoly += sizeof(struct BucketKindTexturedQuad);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_TextureQuad;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);

    poly->texture_idx = texture_idx;
    poly->texture_x = x;
    poly->texture_y = y;
    poly->texture_scroll = texture_scroll;
    poly->zoom_x = zoom_x;
    poly->zoom_y = zoom_y;
    poly->orient = orient;
    poly->shade_intensity0 = lg0;
    poly->shade_intensity1 = lg1;
    poly->shade_intensity2 = lg2;
    poly->shade_intensity3 = lg3;
    poly->marked_mode = 3;
}

static void add_number_to_polypool(long x, long y, long number, long bckt_idx)
{
    struct BucketKindFloatingGoldText *poly;
    if (bckt_idx >= BUCKETS_COUNT) {
      bckt_idx = BUCKETS_COUNT-1;
    } else if (bckt_idx < 0) {
      bckt_idx = 0;
    }
    poly = (struct BucketKindFloatingGoldText *)getpoly;
    getpoly += sizeof(struct BucketKindFloatingGoldText);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_FloatingGoldText;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);
    if (pixel_size > 0)
    {
      poly->x = x / pixel_size;
      poly->y = y / pixel_size;
    }
    poly->lvl = number;
}

static void add_room_flag_pole_to_polypool(long x, long y, long room_idx, long bckt_idx)
{
    struct BucketKindRoomFlag *poly;
    if (bckt_idx >= BUCKETS_COUNT) {
      bckt_idx = BUCKETS_COUNT-1;
    } else if (bckt_idx < 0) {
      bckt_idx = 0;
    }
    poly = (struct BucketKindRoomFlag *)getpoly;
    getpoly += sizeof(struct BucketKindRoomFlag);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_RoomFlagBottomPole;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);
    if (pixel_size > 0)
    {
      poly->x = x / pixel_size;
      poly->y = y / pixel_size;
    }
    poly->lvl = room_idx;
}

static void add_room_flag_top_to_polypool(long x, long y, long room_idx, long bckt_idx)
{
    struct BucketKindRoomFlag *poly;
    if (bckt_idx >= BUCKETS_COUNT) {
      bckt_idx = BUCKETS_COUNT-1;
    } else if (bckt_idx < 0) {
      bckt_idx = 0;
    }
    poly = (struct BucketKindRoomFlag *)getpoly;
    getpoly += sizeof(struct BucketKindRoomFlag);
    poly->b.next = buckets[bckt_idx];
    poly->b.kind = QK_RoomFlagStatusBox;
    buckets[bckt_idx] = bucket_link((struct BasicQ *)poly);
    if (pixel_size > 0)
    {
      poly->x = x / pixel_size;
      poly->y = y / pixel_size;
    }
    poly->lvl = room_idx;
}

static void prepare_lightness_intensity_array(long stl_x, long stl_y, int32_t *arrp, long base_lightness)
{
    long i;
    long n;
    n = 4 * stl_x + 17 * stl_y;
    for (i=0; i < 9; i++)
    {
        long rndi;
        long nval;
        if ((base_lightness <= 256) || (base_lightness > 15872))
        {
            nval = base_lightness;
        } else
        {
            rndi = randomisors[n&RANDOMISORS_MASK];
            n++;
            nval = 32 * (rndi & 0x3F) + base_lightness - 256;
        }
        *arrp = nval << 8;
        arrp++;
    }
}

static void draw_element(struct Map *map, long lightness, long stl_x, long stl_y, long pos_x, long pos_y, long zoom, unsigned char qdrant, int32_t *ymax)
{
    const unsigned char mark_flags = dig_marks_display_flags(stl_x, stl_y, map->flags); /* a thin client's own dig marks */
    struct PlayerInfo *myplyr;
    TbBool sibrevealed[3][3];
    struct CubeConfigStats *cube_config_stats;
    int32_t lightness_arr[4][9];
    long bckt_idx;
    long cube_itm;
    long delta_y;
    long tc; // top cube index
    long x;
    long y;
    long i;
    myplyr = get_my_player();
    cube_itm = (qdrant + 2) & 3;
    delta_y = (zoom << 7) / 256;
    bckt_idx = local_state.engine_window_height - (pos_y >> 8) + FRONTVIEW_BUCKET_MARGIN;
    // Check if there's enough place to draw
    if (!is_free_space_in_poly_pool(8))
      return;

    // Prepare light intensity array

    for (y=0; y < 3; y++)
        for (x=0; x < 3; x++)
        {
            sibrevealed[y][x] = subtile_revealed(stl_x+x-1, stl_y+y-1, myplyr->id_number);
        }

    for (y = 0; y < 2; y++)
        for (x = 0; x < 2; x++) {
            i = 0;
            if (sibrevealed[y][x + 1] && sibrevealed[y + 1][x] && sibrevealed[y + 1][x + 1] && sibrevealed[y][x]) {
                if ((x == 0) && (y == 0)) {
                    i = lightness;
                } else {
                    i = get_subtile_lightness(&game.lish, stl_x + x, stl_y + y);
                }
            }
            prepare_lightness_intensity_array(stl_x + x, stl_y + y, lightness_arr[(-qdrant + x - y - 2 * x * y) & 3], i);
        }

    // Get column to be drawn on the current subtile

    struct Column *col;
    if (map_block_revealed(map, my_player_number))
      i = get_mapblk_column_index(map);
    else
      i = game.unrevealed_column_idx;
    col = get_column(i);
    const struct Column *wall_col = get_abyss_wall_column(col, map, stl_x, stl_y);
    const TbBool abyss = cube_is_abyss(game.top_cube[wall_col->floor_texture]);
    if (abyss)
        lightness_arr[0][0] = lightness_arr[1][0] = lightness_arr[2][0] = lightness_arr[3][0] = TO_FIXED(game.lish.global_ambient_light);
    unsigned short textr_idx;
    // Draw the columns base block

    if (!abyss && (*ymax > pos_y) && (col->floor_texture != 0) && (col->cubes[0] == 0)) {
        *ymax = pos_y;
        if ((mark_flags & SlbAtFlg_Unexplored) != 0) {
            add_textruredquad_to_polypool(pos_x, pos_y, engine_remap_texture_blocks(stl_x, stl_y, col->floor_texture), zoom, 0,
                TO_FIXED(32), 0, bckt_idx);
        } else {
            textr_idx = engine_remap_top_texture_blocks(stl_x, stl_y, col->floor_texture);
            add_lgttextrdquad_to_polypool(pos_x, pos_y, textr_idx, zoom, zoom, 0,
                lightness_arr[0][0], lightness_arr[1][0], lightness_arr[2][0], lightness_arr[3][0], bckt_idx);
        }
    }

    // Draw the columns cubes

    long bckt_face = bckt_idx;
    long bckt_top = bckt_idx;
    MapSubtlCoord sstl_x = stl_x + x_step1[qdrant];
    MapSubtlCoord sstl_y = stl_y + y_step1[qdrant];
    struct Map *smapblk = get_map_block_at(sstl_x, sstl_y);
    int32_t cube_id = get_column_top_cube(wall_col);
    TbBool smap_revealed = map_block_revealed(smapblk, my_player_number);
    if (((map->flags & SlbAtFlg_Blocking) != 0)
     && (get_column_floor_filled_subtiles(col) >= 3))
    {
        bckt_face = bckt_idx - (zoom >> 8);
        bckt_top = bckt_face;
        if (((smapblk->flags & SlbAtFlg_Blocking) != 0)
         && (!smap_revealed
          || (get_floor_filled_subtiles_at(sstl_x, sstl_y) >= 3))) {
            bckt_top = bckt_face - 2 * (zoom >> 8);
        }
    }
    const size_t abyss_pool_size = (ABYSS_WALL_RENDER_HEIGHT + 1) * sizeof(struct BucketKindTexturedQuad) + 8 * sizeof(struct BucketKindSlabSelector);
    if (!abyss && smap_revealed && map_block_has_rendered_abyss(smapblk, sstl_x, sstl_y) && !cube_is_abyss(cube_id) && (getpoly + abyss_pool_size <= poly_pool_end)) {
        textr_idx = engine_remap_abyss_wall_texture_blocks(stl_x, stl_y, cube_id, cube_itm);
        for (i = 0; i < ABYSS_WALL_RENDER_HEIGHT; i++) {
            add_lgttextrdquad_to_polypool(pos_x, pos_y + zoom + i * delta_y, textr_idx, zoom, delta_y, 0,
                ABYSS_SHADE(lightness_arr[3][0], i), ABYSS_SHADE(lightness_arr[2][0], i),
                ABYSS_SHADE(lightness_arr[2][0], i + 1), ABYSS_SHADE(lightness_arr[3][0], i + 1), bckt_face);
        }
        add_lgttextrdquad_to_polypool(pos_x, pos_y + zoom + i * delta_y, textr_idx, zoom, (ABYSS_DEPTH - i) * delta_y, 0, 0, 0, 0, 0, bckt_face);
    }

    y = zoom + pos_y;
    cube_config_stats = NULL;
    for (tc=0; tc < COLUMN_STACK_HEIGHT; tc++)
    {
      if (col->cubes[tc] == 0)
        break;
      y -= delta_y;
      cube_config_stats = get_display_cube_stats(col->cubes[tc], stl_x, stl_y);
      if (*ymax > y)
      {
        *ymax = y;
        textr_idx = engine_remap_texture_blocks(stl_x, stl_y, cube_config_stats->texture_id[cube_itm]);
        add_lgttextrdquad_to_polypool(pos_x, y, textr_idx, zoom, delta_y, 0,
            lightness_arr[3][tc+1], lightness_arr[2][tc+1], lightness_arr[2][tc], lightness_arr[3][tc], bckt_face);
      }
    }

    if (cube_config_stats != NULL)
    {
      i = y - zoom;
      if (*ymax > i)
      {
        *ymax = i;
        if ((mark_flags & SlbAtFlg_TaggedValuable) != 0)
        {
          add_textruredquad_to_polypool(pos_x, i, remap_slab_face(stl_x, stl_y, cube_config_stats->texture_id[4], true), zoom, qdrant, TO_FIXED(32), 1, bckt_top);
        } else
        if ((mark_flags & SlbAtFlg_Unexplored) != 0)
        {
          add_textruredquad_to_polypool(pos_x, i, remap_slab_face(stl_x, stl_y, cube_config_stats->texture_id[4], true), zoom, qdrant, TO_FIXED(32), 0, bckt_top);
        } else
        {
          textr_idx = engine_remap_top_texture_blocks(stl_x, stl_y, cube_config_stats->texture_id[4]);
          const int divisor = tc == 1 && gel_shadow(stl_x, stl_y) ? 2 : 1;
          add_lgttextrdquad_to_polypool(pos_x, i, textr_idx, zoom, zoom, qdrant,
              lightness_arr[0][tc]/divisor, lightness_arr[1][tc]/divisor,
              lightness_arr[2][tc]/divisor, lightness_arr[3][tc]/divisor, bckt_top);
        }
      }
    }

    // If there are still some solid cubes higher than tc
    if ((get_column_ceiling_filled_subtiles(col) != 0) && (col->solidmask > (1 << tc)))
    {
        // Find any top cube separated by empty space
        for (;tc < COLUMN_STACK_HEIGHT; tc++)
        {
            if (col->cubes[tc] != 0)
              break;
            y -= delta_y;
        }

        for (;tc < COLUMN_STACK_HEIGHT; tc++)
        {
            if (col->cubes[tc] == 0)
              break;
            y -= delta_y;
            cube_config_stats = get_display_cube_stats(col->cubes[tc], stl_x, stl_y);
            if (*ymax > y)
            {
              textr_idx = engine_remap_texture_blocks(stl_x, stl_y, cube_config_stats->texture_id[cube_itm]);
              add_lgttextrdquad_to_polypool(pos_x, y, textr_idx, zoom, delta_y, 0,
                  lightness_arr[3][tc+1], lightness_arr[2][tc+1], lightness_arr[2][tc], lightness_arr[3][tc], bckt_face);
            }
        }
        if (cube_config_stats != NULL)
        {
          i = y - zoom;
          if (*ymax > i)
          {
              textr_idx = engine_remap_top_texture_blocks(stl_x, stl_y, cube_config_stats->texture_id[4]);
            add_lgttextrdquad_to_polypool(pos_x, i, textr_idx, zoom, zoom, qdrant,
                lightness_arr[0][tc], lightness_arr[1][tc], lightness_arr[2][tc], lightness_arr[3][tc], bckt_top);
          }
        }
    }

}

static unsigned short get_thing_shade(struct Thing* thing)
{
    if (fire_troll_dome(thing))
        return 32 << 8; /* neutral sprite palette, before distance fade */
    MapSubtlCoord stl_x;
    MapSubtlCoord stl_y;
    long minimum_lightness = game.conf.rules[thing->owner].gameplay.thing_minimum_illumination << 8;
    long lgh[2][2]; // the dimensions are lgh[y][x]
    long shval;
    long fract_x;
    long fract_y;
    stl_x = thing->mappos.x.stl.num;
    stl_y = thing->mappos.y.stl.num;
    fract_x = thing->mappos.x.stl.pos;
    fract_y = thing->mappos.y.stl.pos;
    lgh[0][0] = get_subtile_lightness(&game.lish,stl_x,  stl_y);
    lgh[0][1] = get_subtile_lightness(&game.lish,stl_x+1,stl_y);
    lgh[1][0] = get_subtile_lightness(&game.lish,stl_x,  stl_y+1);
    lgh[1][1] = get_subtile_lightness(&game.lish,stl_x+1,stl_y+1);
    shval = (fract_x
        * (lgh[0][1] + (fract_y * (lgh[1][1] - lgh[0][1]) >> 8)
        - (lgh[0][0] + (fract_y * (lgh[1][0] - lgh[0][0]) >> 8))) >> 8)
        + (lgh[0][0] + (fract_y * (lgh[1][0] - lgh[0][0]) >> 8));
    if (shval < minimum_lightness)
    {
        shval += (minimum_lightness >>2);
        if (shval > minimum_lightness)
            shval = minimum_lightness;
    } else
    {
        // Max lightness value - make sure it won't exceed our limits
        if (shval > 64*256+255)
            shval = 64*256+255;
    }
    if (thing_is_creature(thing) && flag_is_set(thing->state_flags, TF1_FallingIntoAbyss)) {
        shval = shval * max(subtile_coord(ABYSS_DEPTH, 0) + thing->mappos.z.val, 0) / subtile_coord(ABYSS_DEPTH, 0);
    }
    return shval;
}

static long load_single_frame(TbSpriteData *data_ptr, unsigned short kspr_idx)
{
    long nlength;
    nlength = creature_table[kspr_idx+1].DataOffset - creature_table[kspr_idx].DataOffset;
    *data_ptr = he_alloc(nlength);

    LbFileSeek(jty_file_handle, creature_table[kspr_idx].DataOffset, 0);
    LbFileRead(jty_file_handle, *data_ptr, nlength);

    keepsprite[kspr_idx] = data_ptr;
    return 1;
}

static long load_keepersprite_if_needed(unsigned short kspr_idx)
{
    int frame_num;
    int frame_count;
    struct KeeperSprite *kspr_arr;
    kspr_arr = &creature_table[kspr_idx];
    if (kspr_arr->Rotable) {
        frame_count = 5 * kspr_arr->FramesCount;
    } else {
        frame_count = kspr_arr->FramesCount;
    }
    for (frame_num=0; frame_num < frame_count; frame_num++)
    {
        TbSpriteData *sprite_data_ptr = &sprite_heap_handle[kspr_idx+frame_num];
        if ((*sprite_data_ptr) == NULL)
        {
            if (!load_single_frame(sprite_data_ptr, kspr_idx+frame_num))
            {
                return 0;
            }
        }
    }
    return 1;
}

static long heap_manage_keepersprite(unsigned short kspr_idx)
{
    long result;
    if (kspr_idx >= KEEPERSPRITE_ADD_OFFSET)
        return 1;
    result = load_keepersprite_if_needed(kspr_idx);
    return result;
}

static void set_sprite_scale(struct SpriteScale *out, long frame_x, long frame_y,
    long frame_src_w, long frame_src_h, long frame_dst_w, long frame_dst_h, long content_x, long content_y)
{
    out->frame_x = (int32_t)frame_x;
    out->frame_y = (int32_t)frame_y;
    out->frame_src_w = (int32_t)frame_src_w;
    out->frame_src_h = (int32_t)frame_src_h;
    out->frame_dst_w = (int32_t)frame_dst_w;
    out->frame_dst_h = (int32_t)frame_dst_h;
    out->content_x = (int32_t)content_x;
    out->content_y = (int32_t)content_y;
    out->window_w = (int32_t)lbDisplay.GraphicsWindowWidth;
    out->window_h = (int32_t)lbDisplay.GraphicsWindowHeight;
}

TbBool resolve_keepersprite_draw_data(unsigned short anim_sprite, short angle,
    unsigned char current_frame, int32_t *out_draw_idx,
    const unsigned char **out_data, int *out_src_w, int *out_src_h,
    const struct KeeperSprite **out_kspr)
{
    struct KeeperSprite *creature_sprites = keepersprite_array(anim_sprite);
    if (creature_sprites == NULL || creature_sprites->FramesCount == 0) {
        return false;
    }
    if (current_frame >= creature_sprites->FramesCount) {
        current_frame = creature_sprites->FramesCount - 1;
    }
    long kspr_idx = keepersprite_index(anim_sprite);
    if (!heap_manage_keepersprite(kspr_idx)) {
        return false;
    }

    struct KeeperSprite *kspr;
    long draw_idx;
    if (creature_sprites->Rotable == 0)
    {
        kspr = &creature_sprites[current_frame];
        draw_idx = current_frame + kspr_idx;
    }
    else if (creature_sprites->Rotable == 2)
    {
        int i = ((angle + DEGREES_22_5) & ANGLE_MASK);
        long quarter = llabs(4 - (i >> 8));
        kspr = &creature_sprites[current_frame + quarter * creature_sprites->FramesCount];
        draw_idx = current_frame + quarter * (long)kspr->FramesCount + kspr_idx;
    }
    else
    {
        return false;
    }

    const TbSpriteData *sprite_data_ptr = NULL;
    if (draw_idx >= 0) {
        if (draw_idx >= KEEPERSPRITE_ADD_OFFSET) {
            if (draw_idx - KEEPERSPRITE_ADD_OFFSET < KEEPERSPRITE_ADD_NUM) {
                sprite_data_ptr = &keepersprite_add[draw_idx - KEEPERSPRITE_ADD_OFFSET];
            }
        } else if (draw_idx < KEEPSPRITE_LENGTH) {
            sprite_data_ptr = keepsprite[draw_idx];
        }
    }
    if (sprite_data_ptr == NULL || *sprite_data_ptr == NULL) {
        return false;
    }

    *out_draw_idx = (int32_t)draw_idx;
    *out_data = *sprite_data_ptr;
    *out_src_w = kspr->SWidth;
    *out_src_h = kspr->SHeight;
    if (out_kspr != NULL)
        *out_kspr = kspr;
    return true;
}

TbBool resolve_keepersprite_cursor_geometry(short x, short y, unsigned short kspr_base,
    short kspr_angle, unsigned char sprgroup, long scale,
    struct SpriteScale *out_scale,
    int32_t *out_draw_idx, const unsigned char **out_data, int *out_src_w, int *out_src_h)
{
    struct KeeperSprite *creature_sprites = keepersprite_array(kspr_base);
    if (creature_sprites == NULL || creature_sprites->FramesCount == 0) {
        return false;
    }

    const struct KeeperSprite *kspr = NULL;
    if (!resolve_keepersprite_draw_data(kspr_base, kspr_angle, sprgroup,
            out_draw_idx, out_data, out_src_w, out_src_h, &kspr))
    {
        return false;
    }

    const TbBool needs_xflip = (((kspr_angle & ANGLE_MASK) <= 1151)
        || ((kspr_angle & ANGLE_MASK) >= 1919)
        || (creature_sprites->Rotable != 2)) ? 0 : 1;

    long scaled_x, scaled_y;
    if (needs_xflip)
    {
        scaled_x = (long)x - ((scale * (long)(creature_sprites->FrameWidth + creature_sprites->offset_x)) >> 5);
    }
    else
    {
        scaled_x = ((scale * (long)creature_sprites->offset_x) >> 5) + (long)x;
    }
    scaled_y = ((scale * (long)creature_sprites->offset_y) >> 5) + (long)y;

    long x_off, y_off;
    if (needs_xflip)
        x_off = (long)creature_sprites->FrameWidth - (long)kspr->FrameOffsW - (long)kspr->SWidth;
    else
        x_off = kspr->FrameOffsW;
    y_off = kspr->FrameOffsH;

    if (creature_sprites->Rotable == 0)
    {
        set_sprite_scale(out_scale, scaled_x, scaled_y, kspr->FrameWidth, kspr->FrameHeight,
            ((long)kspr->FrameWidth * scale) >> 5, ((long)kspr->FrameHeight * scale) >> 5, x_off, y_off);
    }
    else
    {
        set_sprite_scale(out_scale, scaled_x + ((x_off * scale) >> 5), scaled_y + ((y_off * scale) >> 5),
            kspr->SWidth, kspr->SHeight, ((long)kspr->SWidth * scale) >> 5, ((long)kspr->SHeight * scale) >> 5, 0, 0);
    }
    return true;
}

/* Endless Keeper (CREATURE_MODELS): the creature being drawn is drawn as its model; its sprite is still walked (the
   pointer's pick) but not drawn */
static TbBool keepersprite_drawn_as_model = false;

static void draw_keepersprite(const struct SpriteScale *sprite_scale, const struct KeeperSprite * kspr, long kspr_idx)
{
    if (keepersprite_drawn_as_model)
        return;
    if ((kspr_idx < 0)
        || ((kspr_idx >= KEEPSPRITE_LENGTH) && (kspr_idx < KEEPERSPRITE_ADD_OFFSET))
        || (kspr_idx > (KEEPERSPRITE_ADD_NUM + KEEPERSPRITE_ADD_OFFSET))) {
        WARNDBG(9,"Invalid KeeperSprite %ld at (%ld,%ld) size (%u,%u) alpha %d",
            kspr_idx, (long)sprite_scale->content_x, (long)sprite_scale->content_y, kspr->SWidth, kspr->SHeight, (int)EngineSpriteDrawUsingAlpha);
        return;
    }
    SYNCDBG(17,"Drawing %ld at (%ld,%ld) size (%u,%u) alpha %d",
        kspr_idx, (long)sprite_scale->content_x, (long)sprite_scale->content_y, kspr->SWidth, kspr->SHeight, (int)EngineSpriteDrawUsingAlpha);
    const long clipped_height = kspr->SHeight - water_source_cutoff;
    if (clipped_height <= 0) {
        return;
    }
    const TbSpriteData * sprite_data_ptr = NULL;
    if (kspr_idx >= 0) {
        if (kspr_idx >= KEEPERSPRITE_ADD_OFFSET) {
            if (kspr_idx - KEEPERSPRITE_ADD_OFFSET < KEEPERSPRITE_ADD_NUM) {
                sprite_data_ptr = &keepersprite_add[kspr_idx - KEEPERSPRITE_ADD_OFFSET];
            }
        } else if (kspr_idx < KEEPSPRITE_LENGTH) {
            sprite_data_ptr = keepsprite[kspr_idx];
        }
    }
    if (sprite_data_ptr == NULL || *sprite_data_ptr == NULL) {
        WARNDBG(9,"Unallocated KeeperSprite %ld can't be drawn at (%ld,%ld)",kspr_idx,(long)sprite_scale->content_x,(long)sprite_scale->content_y);
        return;
    }

    RendererSubmitKeeperSprite(sprite_scale,
            *sprite_data_ptr, kspr->SWidth, kspr->SHeight, (int32_t)clipped_height,
            (unsigned int)RendererGetDrawFlags() | (drawing_mirror_image ? KFX_SPRITE_MIRROR_IMAGE : 0),
            (RendererGetDrawFlags() & Lb_SPRITE_REMAP) ? lbSpriteReMapPtr : NULL,
            (int32_t)kspr_idx);
    SYNCDBG(18,"Finished");
}

static void set_thing_pointed_at(struct Thing *thing)
{
    if (thing_pointed_at == NULL) {
        thing_pointed_at = thing;
    }
}

static void draw_single_keepersprite_omni_xflip(long kspos_x, long kspos_y, struct KeeperSprite *kspr, long kspr_idx, long scale)
{
    long src_dy = (long)kspr->FrameHeight;
    long src_dx = (long)kspr->FrameWidth;
    long x = src_dx - (long)kspr->FrameOffsW - (long)kspr->SWidth;
    long y = kspr->FrameOffsH;
    long sp_dy = (src_dy * scale) >> 5;
    long sp_dx = (src_dx * scale) >> 5;
    if ( thing_being_displayed_is_creature )
    {
      if ( (pointer_x >= kspos_x) && (pointer_x <= sp_dx + kspos_x) )
      {
          if ( (pointer_y >= kspos_y) && (pointer_y <= sp_dy + kspos_y) )
          {
              set_thing_pointed_at(thing_being_displayed);
          }
      }
    }
    struct SpriteScale sprite_scale;
    set_sprite_scale(&sprite_scale, kspos_x, kspos_y, src_dx, src_dy, sp_dx, sp_dy, x, y);
    draw_keepersprite(&sprite_scale, kspr, kspr_idx);
}

static void draw_single_keepersprite_omni(long kspos_x, long kspos_y, struct KeeperSprite *kspr, long kspr_idx, long scale)
{
    long src_dy = (long)kspr->FrameHeight;
    long src_dx = (long)kspr->FrameWidth;
    long x = kspr->FrameOffsW;
    long y = kspr->FrameOffsH;
    long sp_dy = (src_dy * scale) >> 5;
    long sp_dx = (src_dx * scale) >> 5;
    if ( thing_being_displayed_is_creature )
    {
      if ( (pointer_x >= kspos_x) && (pointer_x <= sp_dx + kspos_x) )
      {
          if ( (pointer_y >= kspos_y) && (pointer_y <= sp_dy + kspos_y) )
          {
              set_thing_pointed_at(thing_being_displayed);
          }
      }
    }
    struct SpriteScale sprite_scale;
    set_sprite_scale(&sprite_scale, kspos_x, kspos_y, src_dx, src_dy, sp_dx, sp_dy, x, y);
    draw_keepersprite(&sprite_scale, kspr, kspr_idx);
}

static void draw_single_keepersprite_xflip(long kspos_x, long kspos_y, struct KeeperSprite *kspr, long kspr_idx, long scale)
{
    SYNCDBG(18,"Starting");
    long src_dy = (long)kspr->SHeight;
    long src_dx = (long)kspr->SWidth;
    long x = (long)kspr->FrameWidth - (long)kspr->FrameOffsW - src_dx;
    long y = kspr->FrameOffsH;
    long sp_x = kspos_x + ((scale * x) >> 5);
    long sp_y = kspos_y + ((scale * y) >> 5);
    long sp_dy = (src_dy * scale) >> 5;
    long sp_dx = (src_dx * scale) >> 5;
    if ( thing_being_displayed_is_creature )
    {
      if ( (pointer_x >= sp_x) && (pointer_x <= sp_dx + sp_x) )
      {
          if ( (pointer_y >= sp_y) && (pointer_y <= sp_dy + sp_y) )
          {
              set_thing_pointed_at(thing_being_displayed);
          }
      }
    }
    struct SpriteScale sprite_scale;
    set_sprite_scale(&sprite_scale, sp_x, sp_y, src_dx, src_dy, sp_dx, sp_dy, 0, 0);
    draw_keepersprite(&sprite_scale, kspr, kspr_idx);
    SYNCDBG(18,"Finished");
}

static void draw_single_keepersprite(long kspos_x, long kspos_y, struct KeeperSprite *kspr, long kspr_idx, long scale)
{
    SYNCDBG(18,"Starting");
    long src_dy = (long)kspr->SHeight;
    long src_dx = (long)kspr->SWidth;
    long x = kspr->FrameOffsW;
    long y = kspr->FrameOffsH;
    long sp_x = kspos_x + ((scale * x) >> 5);
    long sp_y = kspos_y + ((scale * y) >> 5);
    long sp_dy = (src_dy * scale) >> 5;
    long sp_dx = (src_dx * scale) >> 5;
    if ( thing_being_displayed_is_creature )
    {
        if ( (pointer_x >= x) && (pointer_x <= sp_dx + x) )
        {
            if ( (pointer_y >= y) && (pointer_y <= sp_dy + y) )
            {
                set_thing_pointed_at(thing_being_displayed);
            }
        }
    }
    struct SpriteScale sprite_scale;
    set_sprite_scale(&sprite_scale, sp_x, sp_y, src_dx, src_dy, sp_dx, sp_dy, 0, 0);
    draw_keepersprite(&sprite_scale, kspr, kspr_idx);
    SYNCDBG(18,"Finished");
}

void process_keeper_sprite(short x, short y, unsigned short kspr_base, short kspr_angle, unsigned char sprgroup, long scale)
{
    struct KeeperSprite *creature_sprites;
    struct CreatureControl *cctrl;
    struct KeeperSprite *kspr;
    long kspr_idx;
    long draw_idx;
    short dim_ow;
    short dim_oh;
    short dim_th;
    short dim_tw;
    long scaled_x;
    long scaled_y;
    TbBool needs_xflip;
    long long lltemp;
    long sprite_group;
    long sprite_rot;
    long cutoff;
    SYNCDBG(17, "At (%d,%d) opts %d %d %d %d", (int)x, (int)y, (int)kspr_base, (int)kspr_angle, (int)sprgroup, (int)scale);
    creature_sprites = keepersprite_array(kspr_base);
    if (creature_sprites == NULL) {
        return;
    }
    if (creature_sprites->FramesCount == 0) {
        return;
    }
    if (sprgroup >= creature_sprites->FramesCount) {
        sprgroup = creature_sprites->FramesCount - 1;
    }

    if (((kspr_angle & ANGLE_MASK) <= 1151) || ((kspr_angle & ANGLE_MASK) >= 1919) || (creature_sprites->Rotable != 2) )
        needs_xflip = 0;
    else
        needs_xflip = 1;

    if ( needs_xflip )
      RendererAddDrawFlags(Lb_SPRITE_FLIP_HORIZ);
    else
      RendererClearDrawFlags(Lb_SPRITE_FLIP_HORIZ);
    sprite_group = sprgroup;
    lltemp = 4 - ((((long)kspr_angle + DEGREES_22_5) & ANGLE_MASK) >> 8);
    sprite_rot = llabs(lltemp);
    kspr_idx = keepersprite_index(kspr_base);
    global_scaler = scale;
    if (needs_xflip)
    {
        scaled_x = ((long)x - ((scale * (long)(creature_sprites->FrameWidth + creature_sprites->offset_x)) >> 5));
    }
    else
    {
        scaled_x = ((scale * (long)creature_sprites->offset_x) >> 5) + (long)x;
    }
    scaled_y = ((scale * (long)creature_sprites->offset_y) >> 5) + (long)y;
    SYNCDBG(17,"Scaled (%d,%d)",(int)scaled_x,(int)scaled_y);
    /* The lava surface is already at the sprite's anchor. The usual
     * wading cut would remove the lower half of this low dome. */
    if (thing_is_invalid(thing_being_displayed) ||
        (!(thing_being_displayed->movement_flags & TMvF_BeingSacrificed) && fire_troll_dome(thing_being_displayed)))
    {
        water_y_offset = 0;
        water_source_cutoff = 0;
    } else
    if ( ((thing_being_displayed->movement_flags & (TMvF_IsOnWater|TMvF_IsOnLava|TMvF_BeingSacrificed)) == 0) || (object_is_buoyant(thing_being_displayed)))
    {
        water_y_offset = 0;
        water_source_cutoff = 0;
    } else
    {
        cutoff = 6;
        if (creature_sprites->shadow_offset > (2 * cutoff))
        {
            cutoff = creature_sprites->shadow_offset / 2;
        }
        if ( (thing_being_displayed->movement_flags & TMvF_BeingSacrificed) != 0 )
        {
            get_keepsprite_unscaled_dimensions(kspr_base, thing_being_displayed->move_angle_xy, sprgroup, &dim_ow, &dim_oh, &dim_tw, &dim_th);
            cctrl = creature_control_get_from_thing(thing_being_displayed);
            /* endless: by the state's own length (the Temple's is 48 turns, as before; the Pentagram's Reaper rises in 4 s) */
            const long sdur = (cctrl->sacrifice.animation_duration > 0) ? (long)cctrl->sacrifice.animation_duration : 48;
            lltemp = dim_oh * max(0L, sdur - (long)cctrl->sacrifice.animation_counter) * 48 / sdur;
            cutoff = ((((lltemp >> 24) & 0x1F) + (long)lltemp) >> 5) / 2;
        }
        if ((get_local_view_type() == PVT_CreatureContrl) || (get_local_view_type() == PVT_CreaturePasngr))
        {
            water_source_cutoff = cutoff;
            water_y_offset = (2 * scale * cutoff) >> 5;
        } else
        {
            water_source_cutoff = 2 * cutoff;
            water_y_offset = (scale * cutoff) >> 5;
        }
        if (((thing_being_displayed->movement_flags & TMvF_BeingSacrificed) == 0) && thing_is_creature(thing_being_displayed)
         && creature_submerge_model(thing_being_displayed->model))
        {
            /* endless (2026-12-15, the user: "The walk and attack animations are still not partly underwater"): the
               cut above went by the frame's foot of empty rows, so it hid what lay below the feet and each animation
               waded differently. The Sahuagin (creature_submerge.c) wades knee-deep in every animation: its frame's
               rows below the foot point, then a fixed height of body above it, and a fixed sink ("They are now too
               deep. It should just be knees deep": 14/16 rows were to the hips, now about half). */
            const long below = max(0L, (long)creature_sprites->FrameHeight + (long)creature_sprites->offset_y);
            if ((get_local_view_type() == PVT_CreatureContrl) || (get_local_view_type() == PVT_CreaturePasngr))
            {
                water_source_cutoff = below + 8;
                water_y_offset = (2 * scale * 5) >> 5;
            } else
            {
                water_source_cutoff = below + 7;
                water_y_offset = (scale * 5) >> 5;
            }
        }
    }
    scaled_y += water_y_offset;
    if (creature_sprites->Rotable == 0)
    {
        if (!heap_manage_keepersprite(kspr_idx))
        {
            return;
        }
        kspr = &creature_sprites[sprite_group];
        draw_idx = sprite_group + kspr_idx;
        if ( needs_xflip )
        {
            draw_single_keepersprite_omni_xflip(scaled_x, scaled_y, kspr, draw_idx, scale);
        } else
        {
            draw_single_keepersprite_omni(scaled_x, scaled_y, kspr, draw_idx, scale);
        }
    } else
    if (creature_sprites->Rotable == 2)
    {
        if (!heap_manage_keepersprite(kspr_idx))
        {
            return;
        }
        kspr = &creature_sprites[sprite_group + sprite_rot * (long)creature_sprites->FramesCount];
        draw_idx = sprite_group + sprite_rot * (long)kspr->FramesCount + kspr_idx;
        if ( needs_xflip )
        {
            draw_single_keepersprite_xflip(scaled_x, scaled_y, kspr, draw_idx, scale);
        } else
        {
            draw_single_keepersprite(scaled_x, scaled_y, kspr, draw_idx, scale);
        }
    }
}

static const unsigned char *jonty_splash_remap; /* endless: the water's colour for a splash (world_splash.c) */
static void prepare_jonty_remap_and_scale(int32_t *scale, const struct BucketKindJontySprite *jspr)
{
    long i;
    struct Thing *thing;
    long shade;
    long shade_factor;
    long fade;
    const unsigned char *book_remap; /* endless: a book's grade colour */
    thing = jspr->thing;
    long minimum_lightness = game.conf.rules[thing->owner].gameplay.thing_minimum_illumination << 8;
    if (lens_mode == 0)
    {
        fade = 65536;
        if ((thing->rendering_flags & TRF_Unshaded) == 0)
            i = get_thing_shade(thing);
        else
            i = minimum_lightness;
        shade = i;
    } else
    if (jspr->depth_fade <= lfade_min)
    {
        fade = jspr->depth_fade;
        if ((thing->rendering_flags & TRF_Unshaded) == 0)
            i = get_thing_shade(thing);
        else
            i = minimum_lightness;
        shade = i;
    } else
    if (jspr->depth_fade < lfade_max)
    {
        fade = jspr->depth_fade;
        if ((thing->rendering_flags & TRF_Unshaded) == 0)
            i = get_thing_shade(thing);
        else
            i = minimum_lightness;
        shade = i * (long long)(lfade_max - fade) / fade_mmm;
    } else
    {
        fade = jspr->depth_fade;
        shade = 0;
    }
    shade_factor = shade >> 8;
    *scale = (thelens * (long)thing->sprite_size) / fade;
    if ((thing->rendering_flags & (TRF_Tint_1|TRF_Tint_2)) != 0)
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP);
        shade_factor = creature_display_tint(thing);
        lbSpriteReMapPtr = &pixmap.ghost[256 * shade_factor];
    } else
    if ((book_remap = world_book_draw_remap(thing, shade_factor)) != NULL)
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP); /* endless: a book's grade colour */
        lbSpriteReMapPtr = (unsigned char *)book_remap;
    } else
    if ((jonty_splash_remap = world_water_splash_remap(thing, (int)shade_factor)) != NULL)
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP); /* endless: a splash in the water's colour */
        lbSpriteReMapPtr = (unsigned char *)jonty_splash_remap;
    } else
    if ((jonty_splash_remap = world_creature_skin_remap(thing, (int)shade_factor)) != NULL)
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP); /* endless: the Sahuagin's blue-grey skin */
        lbSpriteReMapPtr = (unsigned char *)jonty_splash_remap;
    } else
    if (shade_factor == 32)
    {
        RendererClearDrawFlags(Lb_SPRITE_REMAP);
    } else
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP);
        lbSpriteReMapPtr = &pixmap.fade_tables[256 * shade_factor];
    }
}

static void draw_mapwho_ariadne_path(struct Thing *thing)
{
    // Don't draw debug pathfinding lines in Possession to avoid crash
    if ((get_local_view_type() == PVT_CreatureContrl) || (get_local_view_type() == PVT_CreaturePasngr))
        return;

    struct Ariadne *arid;
    {
        struct CreatureControl *cctrl;
        cctrl = creature_control_get_from_thing(thing);
        arid = &cctrl->arid;
    }
    SYNCDBG(16, "Starting for (%d,%d) to (%d,%d)", (int)arid->startpos.x.val, (int)arid->startpos.y.val, (int)arid->endpos.x.val, (int)arid->endpos.y.val);
    int i;
    struct Coord2d *wp_next;
    struct Coord2d *wp_prev;
    wp_prev = (struct Coord2d *)&arid->startpos;
    for (i = 0; i < arid->stored_waypoints; i++)
    {
        wp_next = &arid->waypoints[i];

        long beg_x;
        long end_x;
        long beg_y;
        long end_y;
        beg_x = (long)wp_prev->x.val - map_x_pos;
        end_x = (long)wp_next->x.val - map_x_pos;
        beg_y = map_y_pos - (long)wp_prev->y.val;
        end_y = map_y_pos - (long)wp_next->y.val;
        create_line_const_z(1, (long)arid->startpos.z.val + COORD_PER_STL / 16 - map_z_pos, beg_x, end_x, beg_y, end_y);
        wp_prev = wp_next;
    }
}

/** Endless Keeper (CREATURE_MODELS, 2026-12-04): a creature with a 3D model (CreatureModel.h) is drawn as it in the
 *  dungeon view and in Possession; anything else (water, transparency, tints, the front view, the fisheye lens, the
 *  software renderer, an animation its model has no clip for) keeps the sprite. Its sprite animation picks the clip
 *  (creature_model_pick_clip). The dungeon view's projection (rotpers_parallel: camera_matrix, then a zoom) is affine,
 *  Possession's (rotpers_standard / rotpers_circular: x lens / z) is a perspective: either way model space -> view
 *  pixels is one 3x4 map over a divisor (1, or the view depth), worked out here in doubles (endless positions are too
 *  big for floats) from the creature's interpolated place, facing and size. The mesh keeps the sprite's bucket: its
 *  own depth is squeezed into the half bucket in front of it, so it is hidden by and hides the same tiles as the
 *  sprite would, and still hides itself right.
 *  KFX_MODEL_SCALE=<percent> scales the models, KFX_MODEL_DEBUG logs them (test hooks). Returns true when it was
 *  handed to the renderer. */

/* how a clip's place is found: SYNC follows the sprite's own animation (steps, swings, one-shots finish with it), TIME
   runs at the clip's own speed (idle loops), FIT follows the sprite only while the clip's length is near the sprite
   animation's, else runs on time */
enum ModelClipPace { MCP_Sync, MCP_Time, MCP_Fit };

struct ModelClipPick {
    const char *clip;
    unsigned char pace;
    TbBool once;   /* plays once and holds its last frame (no wrap to the first) */
};

static TbBool creature_model_pick_clip(struct Thing *thing, const struct CreatureModel *mdl, struct ModelClipPick *pick)
{
    const unsigned short spr = thing->anim_sprite;
    int first_row, frames;
    float fps;
#define MODEL_HAS(name) creature_model_clip(mdl, (name), &first_row, &frames, &fps)
#define MODEL_PICK(cgi, name, pc, on) \
    if ((spr == get_creature_anim(thing, (cgi))) && MODEL_HAS(name)) { pick->clip = (name); pick->pace = (pc); pick->once = (on); return true; }
    MODEL_PICK(CGI_Ambulate, "walk", MCP_Sync, false);
    MODEL_PICK(CGI_Drag, "drag", MCP_Fit, false);
    MODEL_PICK(CGI_Drag, "walk", MCP_Sync, false);
    MODEL_PICK(CGI_Stand, "stand", MCP_Time, false);
    if ((spr == get_creature_anim(thing, CGI_Attack)) || (spr == get_creature_anim(thing, CGI_Dig)))
    {
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        const TbBool fighting = (spr != get_creature_anim(thing, CGI_Dig)) ||
                                (!creature_control_invalid(cctrl) && (cctrl->combat_flags != 0));
        if (fighting && MODEL_HAS("attack")) { pick->clip = "attack"; pick->pace = MCP_Fit; pick->once = false; return true; }
        if (MODEL_HAS("dig")) { pick->clip = "dig"; pick->pace = MCP_Sync; pick->once = false; return true; }
    }
    if ((spr == get_creature_anim(thing, CGI_Celebrate)) && creature_is_celebrating(thing))
        MODEL_PICK(CGI_Celebrate, "celebrate", MCP_Time, false);
    MODEL_PICK(CGI_PrettyDance, "claim", MCP_Time, false);
    MODEL_PICK(CGI_Celebrate, "celebrate", MCP_Time, false);
    MODEL_PICK(CGI_GotHit, "hit", MCP_Sync, true);
    MODEL_PICK(CGI_GotSlapped, "slapped", MCP_Sync, true);
    MODEL_PICK(CGI_DropDead, "die", MCP_Sync, true);
    MODEL_PICK(CGI_Scream, "scream", MCP_Time, false);
    MODEL_PICK(CGI_Relax, "relax", MCP_Time, false);
    MODEL_PICK(CGI_Smoke, "relax", MCP_Time, false);
    MODEL_PICK(CGI_PowerGrab, "held", MCP_Time, false);
    MODEL_PICK(CGI_Sleep, "stand", MCP_Time, false);
    MODEL_PICK(CGI_EatChicken, "stand", MCP_Time, false);
#undef MODEL_PICK
#undef MODEL_HAS
    return false;
}

/* the clip's two frames and their mix in d->frames; false when the model has no such clip */
static TbBool creature_model_set_frames(struct Thing *thing, const struct CreatureModel *mdl,
                                        const struct ModelClipPick *pick, struct CreatureMeshDraw *d)
{
    int first_row = 0, frames = 0;
    float fps = 24.0f;
    if (!creature_model_clip(mdl, pick->clip, &first_row, &frames, &fps) || (frames <= 0))
        return false;
    const double tps = (turns_per_second > 0) ? (double)turns_per_second : 20.0;
    const double len = (double)thing->max_frames * 256.0;
    TbBool sync = (pick->pace != MCP_Time) && (len > 0.0) && (thing->anim_speed > 0);
    if (sync && (pick->pace == MCP_Fit))
    {
        /* seconds of the sprite's animation against the clip's */
        const double spr_s = len / (double)thing->anim_speed / tps;
        const double clip_s = (double)frames / (double)fps;
        sync = (clip_s > spr_s * 0.4) && (clip_s < spr_s * 2.5);
    }
    double phase;
    if (sync)
        phase = ((double)thing->anim_time + (double)interpolate_time * thing->anim_speed) / len;
    else
        phase = ((double)get_gameturn() + interpolate_time) / tps * fps / frames + (thing->index % 97) * 0.173;
    if (pick->once && sync)
        phase = fmin(fmax(phase, 0.0), 0.9999);
    else
        phase -= floor(phase);
    const double fpos = phase * frames;
    int fa = (int)fpos;
    if (fa >= frames)
        fa = frames - 1;
    int fb = fa + 1;
    if (fb >= frames)
        fb = pick->once ? frames - 1 : 0;
    d->frames[0] = (float)(first_row + fa);
    d->frames[1] = (float)(first_row + fb);
    d->frames[2] = (float)(fpos - fa);
    if (creature_model_row_jumps(mdl, first_row + fa))
        d->frames[2] = (d->frames[2] < 0.5f) ? 0.0f : 1.0f;   /* too far apart to mix: frame by frame */
    return true;
}


static double forest_touch(int x, int y, const struct Coord3d *at, double now)
{
    /* Renderer-local memory of the last footfall. Never write to the creature. */
    struct Touch { int x, y; double start; };
    static struct Touch touched[4096];
    struct Touch *t = &touched[(x&63)+64*(y&63)];
    if (t->x == x && t->y == y && now >= t->start && now - t->start < 23.0 / 24.0)
        return now - t->start;
    for (int j=y-1; j<=y+1; ++j)
        for (int i=x-1; i<=x+1; ++i)
        {
            if (i<0 || j<0 || i>=game.map_subtiles_x || j>=game.map_subtiles_y)
                continue;
            struct Map *blk = get_map_block_at(i,j);
            if (!map_block_revealed(blk, my_player_number)) continue;
            int id=get_mapwho_thing_index(blk);
            for (int n=0; id && n<THINGS_COUNT; ++n)
            {
                const struct Thing *th=thing_get(id);
                if (thing_is_invalid(th)) break;
                id=th->next_on_mapblk;
                if (th->class_id!=TCls_Creature || abs(th->mappos.z.val-at->z.val)>105 ||
                    (th->mappos.x.val==th->previous_mappos.x.val && th->mappos.y.val==th->previous_mappos.y.val))
                    continue;
                const int dx=th->mappos.x.val-at->x.val, dy=th->mappos.y.val-at->y.val;
                if (abs(dx)<190 && abs(dy)<190 && dx*dx+dy*dy<190*190)
                {
                    *t=(struct Touch){x,y,now};
                    return 0;
                }
            }
        }
    return -1;
}

/* Capture the same camera used to build these buckets. All coordinates are
 * in subtiles from the clearing centre, so panning never scrolls the mist. */
int world_forest_center(long *x, long *y)
{
    if (!world_mode_active()) return 0;
    const struct Camera *cam = get_local_active_camera();
    if (!cam) return 0;
    *x=cam->mappos.x.stl.num;
    *y=cam->mappos.y.stl.num;
    if (netstate_is_client()) /* mp: server */
        return world_grade_biome_used()==WgB_DarkForest;
    return world_biome_at_subtile(*x,*y)==WgB_DarkForest;
}

float world_forest_shade(void)
{
    long x, y;
    static float shade;
    static TbClockMSec last;
    TbClockMSec now=LbTimerClock();
    float target=world_forest_center(&x,&y) ? 1.f : 0.f;
    if (!last || !world_mode_active()) shade=target;
    else shade+=(target-shade)*(1.f-expf(-fminf(100.f,(float)(now-last))/450.f));
    last=now;
    return shade;
}

void forest_mist_view(float view[20])
{
    long cx,cy;
    view[2]=0.f;
    if (!world_forest_center(&cx,&cy) || lens_mode>2) return;
    view[0]=(float)(engine_world_ox-cx)-.5f;
    view[1]=(float)(engine_world_oy-cy)-.5f;
    view[2]=lens_mode ? 2.f : 1.f;
    view[4]=(map_x_pos-subtile_coord_center(cx))/256.f;
    view[5]=(map_y_pos-subtile_coord_center(cy))/256.f;
    view[6]=map_z_pos/256.f;
    view[7]=(BUCKETS_COUNT-1)/16.f;
    /* Inverse camera rotation. The engine stores east, up, north. */
    for (int i=0;i<3;i++)
    {
        float k=1.f/16384.f;
        if (i<2 && lens_mode && lens>0) k*=(float)(i ? view_height_over_2 : view_width_over_2)/lens;
        view[8+i*4]=camera_matrix.r[i].v[0]*k;
        view[9+i*4]=-camera_matrix.r[i].v[2]*k;
        view[10+i*4]=camera_matrix.r[i].v[1]*k;
    }
}

static void forest_mist_pose(struct CreatureMeshDraw *d,const struct Coord3d *at,double s,double c,double sn)
{
    d->mist_pose[0]=(at->x.val-engine_world_ox*256)/256.f;
    d->mist_pose[1]=(at->y.val-engine_world_oy*256)/256.f;
    d->mist_pose[2]=at->z.val/256.f;
    d->mist_pose[3]=(float)(s*c/256.);
    d->mist_pose[4]=(float)(s*sn/256.);
    d->mist_pose[5]=(float)(s/256.);
}

static TbBool forest_mesh(const struct CreatureModel *mdl, struct Coord3d at, double s, double ang,
    float shade, const char *clip, double time, TbBool once)
{
    const TbBool persp = lens_mode != 0;
    struct CreatureMeshDraw d = {0};
    d.model=mdl;
    int row=0, count=0;
    float fps=0;
    if (!creature_model_clip(mdl,clip,&row,&count,&fps) || count<=0) return false;
    double f=once? fmin(time*fps,count-1) : fmod(time*fps,count);
    int frame=(int)f;
    d.frames[0]=row+frame;
    d.frames[1]=row+(frame+1)%count;
    d.frames[2]=f-frame;
    const double c = cos(ang), sn = sin(ang);
    const double E[3][4] = {
        { s * c,  s * sn, 0.0, (double)at.x.val - (double)map_x_pos },
        { 0.0,    0.0,    s,   (double)at.z.val - (double)map_z_pos },
        { -s * sn, s * c, 0.0, (double)map_y_pos - (double)at.y.val },
    };
    double R[3][4];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            R[i][j] = ((double)camera_matrix.r[i].v[0] * E[0][j] + (double)camera_matrix.r[i].v[1] * E[1][j] +
                       (double)camera_matrix.r[i].v[2] * E[2][j]) / 16384.0;
    /* the sprite's bucket, worked out as do_map_who_for_thing does */
    struct EngineCoord ecor;
    memset(&ecor, 0, sizeof(ecor));
    ecor.x = at.x.val - map_x_pos;
    ecor.y = at.z.val - map_z_pos;
    ecor.z = map_y_pos - at.y.val;
    rotpers(&ecor, &camera_matrix);
    long bckt = persp ? (ecor.z - 64) / 16 : (ecor.z - 64) / 16 - 6;
    if (bckt < 0)
        bckt = 0;
    if (bckt > BUCKETS_COUNT - 1)
        bckt = BUCKETS_COUNT - 1;
    const double ps = (pixel_size > 0) ? (double)pixel_size : 1.0;
    if (!persp)
    {
        /* rotpers_parallel: x = w/2 + (x zoom >> 16), y = h/2 - (y zoom >> 16), depth = (z + cells_away << 8) / 2;
           engine_project_point's view pixels divide by pixel_size */
        const double zoom = (double)(camera_zoom / ((pixel_size > 0) ? pixel_size : 1));
        for (int j = 0; j < 4; j++)
        {
            d.xf[j] = (float)(R[0][j] * zoom / 65536.0 / ps);
            d.xf[4 + j] = (float)(-R[1][j] * zoom / 65536.0 / ps);
        }
        d.xf[3] += (float)(view_width_over_2 / ps);
        d.xf[7] += (float)(view_height_over_2 / ps);
        const float sw = (float)(view_width_over_2 * 2 / ps);
        const float sh = (float)(view_height_over_2 * 2 / ps);
        if ((d.xf[3] < -160.0f) || (d.xf[3] > sw + 160.0f) || (d.xf[7] < -240.0f) || (d.xf[7] > sh + 240.0f))
            return false;
        d.w[3] = 1.0f;
        /* depth in buckets is z / 32 + const; the mesh's own spread is squeezed (x 1/20) round 0.3 in front of it */
        for (int j = 0; j < 3; j++)
            d.xf[8 + j] = (float)(R[2][j] / 32.0 * 0.05);
    } else
    {
        /* rotpers_circular: x = w/2 + x lens / z, y = h/2 - y lens / z (z the view depth, R row 2 with object_origin
           0 for things); the GPU clips what reaches behind the eye; a creature whose middle is that near keeps its
           sprite */
        if (R[2][3] < 64.0)
            return false;
        for (int j = 0; j < 4; j++)
        {
            d.xf[j] = (float)((view_width_over_2 * R[2][j] + (double)lens * R[0][j]) / ps);
            d.xf[4 + j] = (float)((view_height_over_2 * R[2][j] - (double)lens * R[1][j]) / ps);
            d.w[j] = (float)R[2][j];
        }
        /* buckets are z / 16 here; the mesh's spread squeezed as above */
        for (int j = 0; j < 3; j++)
            d.xf[8 + j] = (float)(R[2][j] / 16.0 * 0.05);
    }
    d.xf[11] = (float)bckt - 0.3f;
    /* normals: to the camera's axes (x right, y up, z away), then screen space (y down, z toward the viewer) */
    for (int i = 0; i < 3; i++)
    {
        const double sg = (i == 0) ? 1.0 : -1.0;
        for (int j = 0; j < 3; j++)
            d.nrm[i * 3 + j] = (float)(sg * R[i][j] / s);
    }

    forest_mist_pose(&d,&at,s,c,sn);
    d.light[0]=-.42f; d.light[1]=-.63f; d.light[2]=.65f; d.light[3]=2;
    d.shade=shade;
    RendererSubmitCreatureMesh(&d);
    return true;
}

/* Project a round patch of shade onto the ground under the overhanging
 * branch. Keep it clear of the trunk, regardless of the pine's subtile. */
static void forest_perch_shadow(int x, int y, int strength)
{
    struct Coord3d center = {0};
    center.x.val = subtile_coord_center(slab_subtile_center(subtile_slab(x)));
    center.y.val = subtile_coord_center(slab_subtile_center(subtile_slab(y)));
    if (center.x.val == subtile_coord_center(x) && center.y.val == subtile_coord_center(y))
        center.y.val += COORD_PER_STL;
    const int z = get_floor_height_at(&center);
    const int radius = 172;
    int depth = INT_MAX;
    struct EngineCoord corners[4] = {0};
    for (int i=0; i<4; ++i) {
        corners[i].x = center.x.val-map_x_pos+(i<2 ? -radius : radius);
        corners[i].z = map_y_pos-center.y.val+((i==1 || i==2) ? radius : -radius);
        corners[i].y = z-map_z_pos+4;
        rotpers(&corners[i],&camera_matrix);
        if (lens_mode && corners[i].z < 64) return;
        depth = min(depth,corners[i].z);
    }
    int bucket;
    struct BucketKindCreatureShadow *sh = (struct BucketKindCreatureShadow *)
        get_bucket_item(depth,QK_CreatureShadow,sizeof(*sh),&bucket);
    if (!sh) return;
    sh->bucket_idx = max(0,bucket-14);
    sh->color_value = strength; /* cast over the grass blades */
    sh->anim_sprite = 0;
    sh->angle = 0;
    sh->current_frame = 0;
    struct PolyPoint *points[] = {&sh->vertex_first,&sh->vertex_second,&sh->vertex_third,&sh->vertex_fourth};
    for (int i=0; i<4; ++i) {
        points[i]->X = corners[i].view_width;
        points[i]->Y = corners[i].view_height;
        points[i]->U = i<2 ? 0 : TO_FIXED(1);
        points[i]->V = (i==1 || i==2) ? 0 : TO_FIXED(1);
        points[i]->S = 16;
    }
}

static void forest_at(int x, int y)
{
    if (!world_mode_active() || world_gen_version()<WG_FOREST_VERSION || slab_coords_invalid(subtile_slab(x),subtile_slab(y))) return;
    const int sx=subtile_slab(x), sy=subtile_slab(y);
    if ((*slab_ext_ptr(get_slab_number(sx,sy)) & 31)!=15 || get_slabmap_block(sx,sy)->kind!=SlbT_PATH ||
        !RendererCreatureMeshesAvailable() || lens_mode>2) return;
    static const char *const forms[][4]={
        {"forest_short"}, {"forest_tall"},
        {"forest_pine_high","forest_pine_bent","forest_pine","forest_pine_open"},
        {"forest_dead","forest_dead_snag","forest_dead_lean","forest_dead_fork"},
        {"forest_stump","forest_stump_split","forest_stump_twin","forest_stump_low"},
        {"forest_rock","forest_rock_shale","forest_rock_scatter","forest_rock_spire"},
        {"forest_boulder","forest_boulder_plate","forest_boulder_blade","forest_boulder_pair"}
    };
    static const unsigned shifts[]={0,0,16,6,5,6,4};
    unsigned h=forest_noise(x,y);
    int cover=forest_cover(sx,sy);
    if (!cover) return;
    int kind=forest_kind(x,y);
    if (kind==2) {
        int strength=forest_elf_shadow_strength(x,y);
        if (strength>0 && map_block_revealed(get_map_block_at(x,y),my_player_number))
            forest_perch_shadow(x,y,strength);
    }
    if (cover==1 && kind==1) kind=0;
    // Scatter extra tufts only within grass fields.
    if (kind>=0 && kind<2 && h%4!=0) kind=-1;
    double now=((double)get_gameturn()+interpolate_time)/(turns_per_second>0?turns_per_second:20);
    float light=get_subtile_lightness(&game.lish,x,y)/8192.f;
    double brush=-1;
    {
        struct Coord3d root={0};
        root.x.val=x*256+128;
        root.y.val=y*256+128;
        root.z.val=250;
        if (cover==2) brush=forest_touch(x,y,&root,now);
        const struct CreatureModel *grass=object_model_named(cover==1?"forest_sward_short":"forest_sward_tall");
        const char *motion=brush>=0?"brush":cover==2?"wind":"stand";
        // Bent stems part to expose their darker lower blades. The depression travels with the step.
        float bent=brush<0 ? 1.f : (float)(1.0-0.43*pow(sin(brush*3.14159265),2)*(1.-brush)*1.62);
        if (grass) forest_mesh(grass,root,256,(h&3)*1.570796327,
            bent*fmin(.96,.32+.52*light)*(kind>=2?.76:1.),motion,brush>=0?brush:now+((h>>15)%100)*.04,brush>=0);
    }
    if (kind<0) return;
    unsigned variation=kind<2?0:((h>>shifts[kind])&3);
    const char *stem=forms[kind][variation];
    const struct CreatureModel *mdl=object_model_named(stem);
    if (!mdl) return;
    struct Coord3d at={0};
    at.x.val=x*256+78+((h>>8)%101);
    at.y.val=y*256+78+((h>>16)%101);
    at.z.val=250;
    if (kind>=2)
    {
        at.x.val=kind==5 ? x*256+105+((h>>8)%46) : subtile_coord_center(x);
        at.y.val=kind==5 ? y*256+105+((h>>16)%46) : subtile_coord_center(y);
    }
    if (kind!=1) brush=-1;
    const char *clip=brush>=0?"brush":(kind==1 || (kind==2 && (h&0x30000000)))?"wind":"stand";
    double t=brush>=0?brush:now+((h>>17)%100)*.04;
    double angle=(h>>12)*0.00000599211245;
    double scale=(.82+((h>>23)%40)*.01)*256;
    forest_mesh(mdl,at,scale,angle,fmin(.95,.28+.49*light)*(kind==2?.80:1.),clip,t,brush>=0);
}

/* Lightweight far-ring forest slab render (SIMPLE_FAR_VIEW): draw one slab-scale
 * sward and the slab's pine/deadwood obstacle instead of 9 per-subtile meshes. */
static void forest_at_far(long sx, long sy)
{
    if (!world_mode_active() || world_gen_version()<WG_FOREST_VERSION || slab_coords_invalid(sx,sy))
        return;
    if ((*slab_ext_ptr(get_slab_number(sx,sy)) & 31)!=15 || get_slabmap_block(sx,sy)->kind!=SlbT_PATH ||
        !RendererCreatureMeshesAvailable() || lens_mode>2)
        return;
    const int cover=forest_cover((int)sx,(int)sy);
    if (!cover)
        return;
    const int x=(int)(sx*STL_PER_SLB), y=(int)(sy*STL_PER_SLB);
    const int mid_x=x+1, mid_y=y+1;
    const unsigned h=forest_noise(mid_x,mid_y);
    const float light=get_subtile_lightness(&game.lish,mid_x,mid_y)/8192.f;
    const struct CreatureModel *grass=object_model_named(cover==1?"forest_sward_short":"forest_sward_tall");
    if (grass)
    {
        struct Coord3d root={0};
        root.x.val=mid_x*256+128;
        root.y.val=mid_y*256+128;
        root.z.val=250;
        forest_mesh(grass,root,256*3,(h&3)*1.570796327,(float)fmin(.96,.32+.52*light),"stand",0.0,false);
    }
    const int kind=forest_kind(x,y);
    if (kind>=2 && kind!=5)
    {
        static const char *const forms[][4]={
            {"forest_short"}, {"forest_tall"},
            {"forest_pine_high","forest_pine_bent","forest_pine","forest_pine_open"},
            {"forest_dead","forest_dead_snag","forest_dead_lean","forest_dead_fork"},
            {"forest_stump","forest_stump_split","forest_stump_twin","forest_stump_low"},
            {"forest_rock","forest_rock_shale","forest_rock_scatter","forest_rock_spire"},
            {"forest_boulder","forest_boulder_plate","forest_boulder_blade","forest_boulder_pair"}
        };
        static const unsigned shifts[]={0,0,16,6,5,6,4};
        const unsigned th=forest_noise(x,y);
        const struct CreatureModel *mdl=object_model_named(forms[kind][(th>>shifts[kind])&3]);
        if (mdl)
        {
            struct Coord3d at={0};
            at.x.val=subtile_coord_center(x);
            at.y.val=subtile_coord_center(y);
            at.z.val=250;
            const double angle=(th>>12)*0.00000599211245;
            const double scale=(.82+((th>>23)%40)*.01)*256;
            forest_mesh(mdl,at,scale,angle,(float)fmin(.95,.28+.49*light)*(kind==2?.80f:1.f),"stand",0.0,false);
        }
    }
}

static TbBool creature_model_draw(struct Thing *thing)
{
    if ((creature_models_on == 0) || !thing_is_creature(thing))
        return false;
    if ((thing->rendering_flags & (TRF_Transpar_Flags|TRF_Tint_1|TRF_Tint_2)) != 0)
        return false;
    if ((thing->movement_flags & (TMvF_IsOnWater|TMvF_IsOnLava|TMvF_BeingSacrificed)) != 0)
        return false;
    TbBool persp;
    if (lens_mode == 0)
    {
        struct Camera *cam = get_local_active_camera();
        if ((cam == NULL) || ((cam->view_mode != PVM_IsoWibbleView) && (cam->view_mode != PVM_IsoStraightView)))
            return false;
        persp = false;
    } else
    if ((lens_mode == 1) || (lens_mode == 2))
    {
        /* Possession (rotpers_standard, rotpers_circular); the fisheye lens bends lines and keeps the sprites */
        if ((get_displayed_view_type() != PVT_CreatureContrl) && (get_displayed_view_type() != PVT_CreaturePasngr))
            return false;
        persp = true;
    } else
        return false;
    if (!RendererCreatureMeshesAvailable())
        return false;
    const struct CreatureModel *mdl = creature_model_for(thing->model);
    if (mdl == NULL)
        return false;
    struct ModelClipPick pick;
    if (!creature_model_pick_clip(thing, mdl, &pick))
        return false;
    {
        /* KFX_MODEL_CLIP=<clip>: every model shows that clip on time (test hook: each clip seen in the game) */
        static const char *force = (const char *)-1;
        if (force == (const char *)-1)
            force = getenv("KFX_MODEL_CLIP");
        int fr, fn;
        float ff;
        if ((force != NULL) && creature_model_clip(mdl, force, &fr, &fn, &ff))
        {
            pick.clip = force;
            pick.pace = MCP_Time;
            pick.once = false;
        }
    }

    struct CreatureMeshDraw d;
    memset(&d, 0, sizeof(d));
    d.model = mdl;
    if (!creature_model_set_frames(thing, mdl, &pick, &d))
        return false;

    /* model (metres; x right, y forward, z up, feet at 0) -> the engine's coordinates relative to the camera
       (x east, y up, z north); facing 0 is north, 512 east */
    static int scale_pct = -1;
    if (scale_pct < 0)
    {
        const char *e = getenv("KFX_MODEL_SCALE");
        scale_pct = (e != NULL) ? atoi(e) : 100;
        if ((scale_pct < 10) || (scale_pct > 1000))
            scale_pct = 100;
    }
    const struct ThingInterpolateResult tp = interpolate_thing(thing);
    const double base_size = (game.conf.crtr_conf.sprite_size > 0) ? (double)game.conf.crtr_conf.sprite_size : 300.0;
    /* 300 map units tall at the base sprite size: the Imp's model then stands as tall as its sprite in the dungeon
       view (2026-12-04; Possession draws sprites a little larger) */
    const double s = 300.0 * scale_pct / 100.0 * ((double)thing->sprite_size / base_size) / creature_model_height(mdl);
    const double ang = (double)(thing->move_angle_xy & ANGLE_MASK) * (2.0 * 3.14159265358979 / 2048.0);
    const double c = cos(ang), sn = sin(ang);
    forest_mist_pose(&d,&tp.mappos,s,c,sn);
    const double E[3][4] = {
        { s * c,  s * sn, 0.0, (double)tp.mappos.x.val - (double)map_x_pos },
        { 0.0,    0.0,    s,   (double)tp.mappos.z.val - (double)map_z_pos },
        { -s * sn, s * c, 0.0, (double)map_y_pos - (double)tp.mappos.y.val },
    };
    double R[3][4];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            R[i][j] = ((double)camera_matrix.r[i].v[0] * E[0][j] + (double)camera_matrix.r[i].v[1] * E[1][j] +
                       (double)camera_matrix.r[i].v[2] * E[2][j]) / 16384.0;
    /* the sprite's bucket, worked out as do_map_who_for_thing does */
    struct EngineCoord ecor;
    memset(&ecor, 0, sizeof(ecor));
    ecor.x = tp.mappos.x.val - map_x_pos;
    ecor.y = tp.mappos.z.val - map_z_pos;
    ecor.z = map_y_pos - tp.mappos.y.val;
    rotpers(&ecor, &camera_matrix);
    long bckt = persp ? (ecor.z - 64) / 16 : (ecor.z - 64) / 16 - 6;
    if (bckt < 0)
        bckt = 0;
    if (bckt > BUCKETS_COUNT - 1)
        bckt = BUCKETS_COUNT - 1;
    const double ps = (pixel_size > 0) ? (double)pixel_size : 1.0;
    if (!persp)
    {
        /* rotpers_parallel: x = w/2 + (x zoom >> 16), y = h/2 - (y zoom >> 16), depth = (z + cells_away << 8) / 2;
           engine_project_point's view pixels divide by pixel_size */
        const double zoom = (double)(camera_zoom / ((pixel_size > 0) ? pixel_size : 1));
        for (int j = 0; j < 4; j++)
        {
            d.xf[j] = (float)(R[0][j] * zoom / 65536.0 / ps);
            d.xf[4 + j] = (float)(-R[1][j] * zoom / 65536.0 / ps);
        }
        d.xf[3] += (float)(view_width_over_2 / ps);
        d.xf[7] += (float)(view_height_over_2 / ps);
        const float sw = (float)(view_width_over_2 * 2 / ps);
        const float sh = (float)(view_height_over_2 * 2 / ps);
        if ((d.xf[3] < -160.0f) || (d.xf[3] > sw + 160.0f) || (d.xf[7] < -240.0f) || (d.xf[7] > sh + 240.0f))
            return false;
        d.w[3] = 1.0f;
        /* depth in buckets is z / 32 + const; the mesh's own spread is squeezed (x 1/20) round 0.3 in front of it */
        for (int j = 0; j < 3; j++)
            d.xf[8 + j] = (float)(R[2][j] / 32.0 * 0.05);
    } else
    {
        /* rotpers_circular: x = w/2 + x lens / z, y = h/2 - y lens / z (z the view depth, R row 2 with object_origin
           0 for things); the GPU clips what reaches behind the eye; a creature whose middle is that near keeps its
           sprite */
        if (R[2][3] < 64.0)
            return false;
        for (int j = 0; j < 4; j++)
        {
            d.xf[j] = (float)((view_width_over_2 * R[2][j] + (double)lens * R[0][j]) / ps);
            d.xf[4 + j] = (float)((view_height_over_2 * R[2][j] - (double)lens * R[1][j]) / ps);
            d.w[j] = (float)R[2][j];
        }
        /* buckets are z / 16 here; the mesh's spread squeezed as above */
        for (int j = 0; j < 3; j++)
            d.xf[8 + j] = (float)(R[2][j] / 16.0 * 0.05);
    }
    d.xf[11] = (float)bckt - 0.3f;
    /* normals: to the camera's axes (x right, y up, z away), then screen space (y down, z toward the viewer) */
    for (int i = 0; i < 3; i++)
    {
        const double sg = (i == 0) ? 1.0 : -1.0;
        for (int j = 0; j < 3; j++)
            d.nrm[i * 3 + j] = (float)(sg * R[i][j] / s);
    }
    /* light: SPRITE_RELIEF's direction of the nearby lights when it is on, else from above left */
    float rl[4];
    RendererGetCurrentSpriteLight(rl);
    double lx = -0.45, ly = -0.55, lz = 0.70;
    const double st = (rl[3] > 0.0f) ? fmin(1.0, (double)rl[3]) : 0.0;
    lx = lx * (1.0 - st) + rl[0] * st;
    ly = ly * (1.0 - st) + rl[1] * st;
    lz = lz * (1.0 - st) + rl[2] * st;
    const double ln = sqrt(lx * lx + ly * ly + lz * lz);
    if (ln > 1e-6)
    {
        d.light[0] = (float)(lx / ln);
        d.light[1] = (float)(ly / ln);
        d.light[2] = (float)(lz / ln);
    }
    d.light[3] = 1.0f;
    /* shade as prepare_jonty_remap_and_scale's (row 32 of the fade tables = as drawn) */
    long shade;
    if ((thing->rendering_flags & TRF_Unshaded) == 0)
        shade = get_thing_shade(thing);
    else
        shade = (long)game.conf.rules[thing->owner].gameplay.thing_minimum_illumination << 8;
    d.shade = (float)fmin(1.6, fmax(0.0, shade / 8192.0));
    if ((local_state.local_thing_under_hand == thing->index) && ((get_gameturn() % (4 * gui_blink_rate)) >= 2 * gui_blink_rate))
    {
        d.flash[0] = d.flash[1] = d.flash[2] = 1.0f;
        d.flash[3] = 0.5f;
    } else
    if (wb_hit_flash(thing))
    {
        d.flash[0] = 1.0f;
        d.flash[1] = d.flash[2] = 0.1f;
        d.flash[3] = 0.55f;
    }
    static int model_debug = -1;
    if (model_debug < 0)
        model_debug = (getenv("KFX_MODEL_DEBUG") != NULL) ? 1 : 0;
    if (model_debug && ((get_gameturn() % 10) == 0))
        SYNCLOG("Model: %s %d turn %lu at (%ld,%ld) facing %d %s clip %s rows %.0f-%.0f mix %.2f sprite %d frames %d speed %d shade %.2f",
                creature_code_name(thing->model), (int)thing->index, (unsigned long)get_gameturn(),
                (long)thing->mappos.x.val, (long)thing->mappos.y.val, (int)thing->move_angle_xy,
                persp ? "possession" : "dungeon", pick.clip, d.frames[0], d.frames[1], d.frames[2],
                (int)thing->anim_sprite, (int)thing->max_frames, (int)thing->anim_speed, d.shade);
    RendererSubmitCreatureMesh(&d);
    return true;
}

/** Endless Keeper (2026-12-14): a Keepsakes diamond (world_keepsake.c) drawn as its 3D model with the gem shine, in
 *  OpenGL and Vulkan, in the dungeon view and in Possession (else its sprite). It hovers (its middle HOVER map units
 *  over the floor, bobbing), turns on its own axis (one turn in SPIN_MS, each diamond at its own phase), and in the
 *  dungeon view leans with its point towards the camera so that it is seen from LEAN (18) degrees above its side
 *  whatever the camera's pitch (about 60 degrees down): the pointed bottom shows under the crown (the user,
 *  2026-12-14). Size: WIDTH map units across (the spellbook's sprite is about as wide).
 *  Test hooks: KFX_KEEPSAKE_SIZE (width), KFX_KEEPSAKE_HOVER, KFX_KEEPSAKE_LEAN (seen from, degrees), KFX_KEEPSAKE_SHINE
 *  ("sparkle,fire,rim"). Returns true when it was handed to the renderer. */
static TbBool keepsake_mesh_draw(int colour, const struct Coord3d *at, double phase_ms, double width_mul, double hover_set,
    float shade, TbBool blink, int debug_idx)
{
    TbBool persp;
    if (lens_mode == 0)
    {
        struct Camera *cam = get_local_active_camera();
        if ((cam == NULL) || ((cam->view_mode != PVM_IsoWibbleView) && (cam->view_mode != PVM_IsoStraightView)))
            return false;
        persp = false;
    } else
    if ((lens_mode == 1) || (lens_mode == 2))
    {
        if ((get_displayed_view_type() != PVT_CreatureContrl) && (get_displayed_view_type() != PVT_CreaturePasngr))
            return false;
        persp = true;
    } else
        return false;
    if (!RendererCreatureMeshesAvailable())
        return false;
    const struct CreatureModel *mdl = object_model_named(world_keepsake_model_stem(colour));
    if (mdl == NULL)
        return false;
    static double width = -1.0, hover = 0.0, lean = 0.0, shine[3];
    if (width < 0.0)
    {
        const char *e;
        width = ((e = getenv("KFX_KEEPSAKE_SIZE")) != NULL) ? atof(e) : 230.0;
        if ((width < 20.0) || (width > 2000.0))
            width = 230.0;
        hover = world_keepsake_hover();
        lean = ((e = getenv("KFX_KEEPSAKE_LEAN")) != NULL) ? atof(e) : 18.0;
        shine[0] = 0.75; shine[1] = 0.42; shine[2] = 0.22;
        if ((e = getenv("KFX_KEEPSAKE_SHINE")) != NULL)
            sscanf(e, "%lf,%lf,%lf", &shine[0], &shine[1], &shine[2]);
    }
    struct CreatureMeshDraw d;
    memset(&d, 0, sizeof(d));
    d.model = mdl;
    int first_row = 0, frames = 0;
    float fps = 0.0f;
    if (creature_model_clip(mdl, "stand", &first_row, &frames, &fps))
        d.frames[0] = d.frames[1] = (float)first_row;
    /* time on the clock (smooth at any frame rate; the look only), each diamond at its own phase */
    const double ms = (double)LbTimerClock() + phase_ms;
    const double SPIN_MS = 8000.0, BOB_MS = 2600.0;
    const double spin = fmod(ms, SPIN_MS) / SPIN_MS * 2.0 * 3.14159265358979;
    const double bob = 14.0 * sin(fmod(ms, BOB_MS) / BOB_MS * 2.0 * 3.14159265358979);
    const double h = (double)creature_model_height(mdl);
    const double s = width * width_mul / (2.0 * (double)creature_model_radius(mdl));
    const double hov = (hover_set >= 0.0) ? hover_set : hover;
    const double c = cos(spin), sn = sin(spin);
    /* model (x right, y forward, z up, point at z 0) -> engine axes relative to the camera (x east, y up, z north);
       the model's middle (z = h/2) at hover + bob over the thing's place */
    const double E[3][4] = {
        { s * c,  s * sn, 0.0, (double)at->x.val - (double)map_x_pos },
        { 0.0,    0.0,    s,   (double)at->z.val - (double)map_z_pos + hov + bob - s * h / 2.0 },
        { -s * sn, s * c, 0.0, (double)map_y_pos - (double)at->y.val },
    };
    double R[3][4];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            R[i][j] = ((double)camera_matrix.r[i].v[0] * E[0][j] + (double)camera_matrix.r[i].v[1] * E[1][j] +
                       (double)camera_matrix.r[i].v[2] * E[2][j]) / 16384.0;
    /* the camera's pitch: how far its depth axis points down (camera_matrix rows are unit vectors x 16384) */
    const double pitch = asin(fmin(1.0, fabs((double)camera_matrix.r[2].v[1]) / 16384.0)) * 180.0 / 3.14159265358979;
    const double lean_deg = persp ? 0.0 : fmax(0.0, pitch - lean);
    if (lean_deg > 0.0)
    {
        /* lean about the camera's horizontal axis (x) through the model's middle, the top away from the camera, so
           the gem is seen from `lean` degrees above its side whatever the camera's pitch */
        const double t = lean_deg * 3.14159265358979 / 180.0, ct = cos(t), st = sin(t);
        double mid[3];
        for (int i = 0; i < 3; i++)
            mid[i] = R[i][2] * h / 2.0 + R[i][3];
        for (int j = 0; j < 3; j++)
        {
            const double y = R[1][j], z = R[2][j];
            R[1][j] = y * ct - z * st;
            R[2][j] = y * st + z * ct;
        }
        for (int i = 0; i < 3; i++)
            R[i][3] = mid[i] - R[i][2] * h / 2.0;
    }
    struct EngineCoord ecor;
    memset(&ecor, 0, sizeof(ecor));
    ecor.x = at->x.val - map_x_pos;
    ecor.y = at->z.val - map_z_pos;
    ecor.z = map_y_pos - at->y.val;
    rotpers(&ecor, &camera_matrix);
    long bckt = persp ? (ecor.z - 64) / 16 : (ecor.z - 64) / 16 - 6;
    if (bckt < 0)
        bckt = 0;
    if (bckt > BUCKETS_COUNT - 1)
        bckt = BUCKETS_COUNT - 1;
    const double ps = (pixel_size > 0) ? (double)pixel_size : 1.0;
    if (!persp)
    {
        const double zoom = (double)(camera_zoom / ((pixel_size > 0) ? pixel_size : 1));
        for (int j = 0; j < 4; j++)
        {
            d.xf[j] = (float)(R[0][j] * zoom / 65536.0 / ps);
            d.xf[4 + j] = (float)(-R[1][j] * zoom / 65536.0 / ps);
        }
        d.xf[3] += (float)(view_width_over_2 / ps);
        d.xf[7] += (float)(view_height_over_2 / ps);
        const float sw = (float)(view_width_over_2 * 2 / ps);
        const float sh = (float)(view_height_over_2 * 2 / ps);
        if ((d.xf[3] < -160.0f) || (d.xf[3] > sw + 160.0f) || (d.xf[7] < -240.0f) || (d.xf[7] > sh + 240.0f))
            return false;
        d.w[3] = 1.0f;
        for (int j = 0; j < 3; j++)
            d.xf[8 + j] = (float)(R[2][j] / 32.0 * 0.05);
    } else
    {
        if (R[2][3] < 64.0)
            return false;
        for (int j = 0; j < 4; j++)
        {
            d.xf[j] = (float)((view_width_over_2 * R[2][j] + (double)lens * R[0][j]) / ps);
            d.xf[4 + j] = (float)((view_height_over_2 * R[2][j] - (double)lens * R[1][j]) / ps);
            d.w[j] = (float)R[2][j];
        }
        for (int j = 0; j < 3; j++)
            d.xf[8 + j] = (float)(R[2][j] / 16.0 * 0.05);
    }
    d.xf[11] = (float)bckt - 0.3f;
    for (int i = 0; i < 3; i++)
    {
        const double sg = (i == 0) ? 1.0 : -1.0;
        for (int j = 0; j < 3; j++)
            d.nrm[i * 3 + j] = (float)(sg * R[i][j] / s);
    }
    float rl[4];
    RendererGetCurrentSpriteLight(rl);
    double lx = -0.45, ly = -0.55, lz = 0.70;
    const double stl = (rl[3] > 0.0f) ? fmin(1.0, (double)rl[3]) : 0.0;
    lx = lx * (1.0 - stl) + rl[0] * stl;
    ly = ly * (1.0 - stl) + rl[1] * stl;
    lz = lz * (1.0 - stl) + rl[2] * stl;
    const double ln = sqrt(lx * lx + ly * ly + lz * lz);
    if (ln > 1e-6)
    {
        d.light[0] = (float)(lx / ln);
        d.light[1] = (float)(ly / ln);
        d.light[2] = (float)(lz / ln);
    }
    d.light[3] = 1.0f;
    d.shade = shade;
    if (blink)
    {
        d.flash[0] = d.flash[1] = d.flash[2] = 1.0f;
        d.flash[3] = 0.35f;
    } else if (colour>=8) {
        world_keepsake_glow_rgb(colour,d.flash);
        if (colour==9) for (int i=0;i<3;i++)
            d.flash[i]=0.53f+0.47f*sinf(0.09f*get_gameturn()+2.0944f*i);
        d.flash[3]=0.62f;
    }
    d.shine[0] = (float)shine[0];
    d.shine[1] = (float)shine[1];
    d.shine[2] = (float)shine[2];
    d.shine[3] = 1.0f;
    static int ks_debug = -1;
    if (ks_debug < 0)
        ks_debug = (getenv("KFX_KEEPSAKE_DEBUG") != NULL) ? 1 : 0;
    if (ks_debug && ((get_gameturn() % 50) == 0))
        SYNCLOG("Keepsakes: diamond %d colour %d camera pitch %.1f lean %.1f shade %.2f", debug_idx, colour, pitch,
                lean_deg, d.shade);
    RendererSubmitCreatureMesh(&d);
    return true;
}

static TbBool keepsake_diamond_draw(struct Thing *thing)
{
    const int colour = world_keepsake_diamond_colour(thing);
    if (colour < 0)
        return false;
    const struct ThingInterpolateResult tp = interpolate_thing(thing);
    const long shade = get_thing_shade(thing);
    const TbBool blink = (local_state.local_thing_under_hand == thing->index) &&
        ((get_gameturn() % (4 * gui_blink_rate)) >= 2 * gui_blink_rate);
    /* (its own light lifts the spot: never past normal, the colour stays deep) */
    return keepsake_mesh_draw(colour, &tp.mappos, 997.0 * (double)thing->index, 1.0, -1.0,
        (float)fmin(1.0, fmax(0.0, shade / 8192.0)), blink, (int)thing->index);
}

/** Endless Keeper (2026-12-15): the Treasury's floating gem (world_level_window.c: the Library's book's place over a
 *  Treasury opens the Keepsakes Inventory), drawn in the view's own pass as the diamonds are. */
static void keepsake_float_gem_draw(void)
{
    struct Coord3d pos;
    int colour = 0;
    double size = 1.0, light = 1.0;
    if (!world_level_float_gem(&pos, &colour, &size, &light))
        return;
    keepsake_mesh_draw(colour, &pos, 0.0, size, 0.0, (float)light, false, -1);
}

/** Endless Keeper (2026-12-12): in first-person Possession, the afterimages Speed (and Teleport) leave of the creature
 *  itself - effect elements copying its sprite where it stands - are not drawn: looking down, they showed its body from
 *  inside ("the Speed spell is causing the creature body to show up as if its in 3rd person view"). */
static TbBool possession_own_afterimage(const struct Thing *thing)
{
    if ((lens_mode == 0) || (third_person_shown_thing != 0) || (thing->class_id != TCls_EffectElem))
        return false;
    if (get_local_view_type() != PVT_CreatureContrl)
        return false;
    const struct Thing *me = thing_get(get_local_user_state()->controlled_thing_idx);
    if (!thing_exists(me) || (me->class_id != TCls_Creature))
        return false;
    if (thing->anim_sprite == me->anim_sprite)
        return true;
    for (unsigned short cgi = CGI_Stand; cgi <= CGI_DropDead; cgi++)
        if ((int32_t)thing->anim_sprite == get_td_animation_sprite(get_creature_model_graphics(me->model, cgi)))
            return true;
    return false;
}

/** Endless Keeper (CREATURE_MODELS): Speed and Teleport leave afterimages, effect elements that copy the creature's
 *  sprite; a creature drawn as its model leaves none (they would show the old sprite next to the model). True for
 *  such an afterimage: an effect element showing an animation of a creature kind that has a model. */
static TbBool creature_model_afterimage(const struct Thing *thing)
{
    if ((creature_models_on == 0) || (thing->class_id != TCls_EffectElem) || !RendererCreatureMeshesAvailable())
        return false;
    if ((lens_mode != 0) && (lens_mode != 1) && (lens_mode != 2))
        return false;
    for (ThingModel k = 1; k < game.conf.crtr_conf.model_count; k++)
    {
        if (creature_model_for(k) == NULL)
            continue;
        for (unsigned short cgi = CGI_Stand; cgi <= CGI_DropDead; cgi++)
            if ((int32_t)thing->anim_sprite == get_td_animation_sprite(get_creature_model_graphics(k, cgi)))
                return true;
    }
    return false;
}

/* KFX_MODEL_BOTH (test hook): the sprite is drawn too, over the model (to compare where each stands) */
static TbBool creature_model_keep_sprite_too(void)
{
    static int both = -1;
    if (both < 0)
        both = (getenv("KFX_MODEL_BOTH") != NULL) ? 1 : 0;
    return (both != 0);
}

/** Endless Keeper (CREATURE_MODELS): the creature the Hand holds, as its model in its "held" clip, fitted into the box
 *  its sprite would fill (resolve_keepersprite_cursor_geometry: same place, same size), seen from the front a little
 *  from below and turned a little. Drawn with the cursor, over everything. False (the sprite is drawn instead) when it
 *  has no model or no such clip, or models are off. */
TbBool creature_model_draw_held(struct Thing *thing, short x, short y, long scale)
{
    if ((creature_models_on == 0) || !thing_is_creature(thing) || !RendererCreatureMeshesAvailable())
        return false;
    if ((thing->rendering_flags & (TRF_Transpar_Flags|TRF_Tint_1|TRF_Tint_2)) != 0)
        return false;
    const struct CreatureModel *mdl = creature_model_for(thing->model);
    if (mdl == NULL)
        return false;
    struct SpriteScale box;
    int32_t draw_idx;
    const unsigned char *data;
    int src_w, src_h;
    if (!resolve_keepersprite_cursor_geometry(x, y, thing->anim_sprite, 0, thing->current_frame, scale, &box, &draw_idx,
                                              &data, &src_w, &src_h) || (box.frame_dst_h <= 0))
        return false;
    struct ModelClipPick pick = { "held", MCP_Time, false };
    struct CreatureMeshDraw d;
    memset(&d, 0, sizeof(d));
    d.model = mdl;
    if (!creature_model_set_frames(thing, mdl, &pick, &d))
        return false;
    const double h = (double)creature_model_height(mdl);
    /* the "held" pose spans from its lowest point (its dangling feet) to the rest height; that span is fitted into
       the sprite's box */
    const double span = fmax(0.25 * h, h - (double)creature_model_clip_low(mdl, "held"));
    const double S = (double)box.frame_dst_h * 1.05 / span;          /* pixels a model unit */
    const double th = -25.0 * 3.14159265358979 / 180.0;              /* turned a little to the left */
    const double ph = -12.0 * 3.14159265358979 / 180.0;              /* a little from below: it dangles leaning forward */
    const double ct = cos(th), stt = sin(th), cp = cos(ph), sp = sin(ph);
    const double cx = (double)box.frame_x + (double)box.frame_dst_w * 0.5;
    const double top = (double)box.frame_y - (double)box.frame_dst_h * 0.03;
    /* facing the viewer: screen right = -x, toward the viewer = y, up = z; turned by th about z, tipped by ph */
    d.xf[0] = (float)(-S * ct);           d.xf[1] = (float)(S * stt);           d.xf[2] = 0.0f;
    d.xf[3] = (float)cx;
    d.xf[4] = (float)(S * stt * sp);      d.xf[5] = (float)(S * ct * sp);       d.xf[6] = (float)(-S * cp);
    d.xf[7] = (float)(top + S * h * cp);
    /* depth (buckets, then the renderer's z): nearer the viewer is smaller, round the middle of the range */
    const double K = 400.0;
    d.xf[8] = (float)(-K * stt * cp);     d.xf[9] = (float)(-K * ct * cp);      d.xf[10] = (float)(-K * sp);
    d.xf[11] = (float)((BUCKETS_COUNT - 1) / 2);
    d.w[3] = 1.0f;
    d.nrm[0] = (float)(-ct);              d.nrm[1] = (float)stt;                d.nrm[2] = 0.0f;
    d.nrm[3] = (float)(stt * sp);         d.nrm[4] = (float)(ct * sp);          d.nrm[5] = (float)(-cp);
    d.nrm[6] = (float)(stt * cp);         d.nrm[7] = (float)(ct * cp);          d.nrm[8] = (float)sp;
    const double lx = -0.45, ly = -0.55, lz = 0.70, ln = sqrt(lx * lx + ly * ly + lz * lz);
    d.light[0] = (float)(lx / ln);
    d.light[1] = (float)(ly / ln);
    d.light[2] = (float)(lz / ln);
    d.light[3] = 1.0f;
    d.shade = 1.0f;
    if ((getenv("KFX_MODEL_DEBUG") != NULL) && ((get_gameturn() % 10) == 0))
        SYNCLOG("Model held: %s %d box (%d,%d) %dx%d at (%d,%d) scale %ld rows %.0f-%.0f",
                creature_code_name(thing->model), (int)thing->index, (int)box.frame_x, (int)box.frame_y,
                (int)box.frame_dst_w, (int)box.frame_dst_h, (int)x, (int)y, scale, d.frames[0], d.frames[1]);
    RendererSubmitCursorCreatureMesh(&d);
    return true;
}

void draw_jonty_mapwho(struct BucketKindJontySprite *jspr)
{
    unsigned short flg_mem;
    unsigned char alpha_mem;
    const struct PlayerInfo *player = get_displayed_player();
    const struct UserState *ustate = get_user_state(get_displayed_user());
    struct Thing *thing = jspr->thing;
    unsigned short animation_sprite;
    unsigned char current_frame;
    long angle;
    int32_t scaled_size;
    struct ObjectConfigStats* objst;
    RendererBeginWorldSpriteCapture((int32_t)jspr->bucket_idx);
    flg_mem = RendererGetDrawFlags();
    alpha_mem = EngineSpriteDrawUsingAlpha;
    animation_sprite = get_render_animation_sprite(world_display_thing_sprite(thing));
    current_frame = thing->current_frame;
    if (keepersprite_rotable(animation_sprite))
    {
      angle = thing->move_angle_xy - spr_map_angle;
      angle += DEGREES_45 * (long)((thing->flags & TAF_ROTATED_MASK) >> TAF_ROTATED_SHIFT);
    }
    else
      angle = thing->move_angle_xy;
    jonty_splash_remap = NULL;
    prepare_jonty_remap_and_scale(&scaled_size, jspr);
    EngineSpriteDrawUsingAlpha = 0;
    switch (thing->rendering_flags & (TRF_Transpar_Flags))
    {
    case TRF_Transpar_8:
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR8);
        RendererClearDrawFlags(Lb_SPRITE_REMAP);
        break;
    case TRF_Transpar_4:
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR4);
        RendererClearDrawFlags(Lb_SPRITE_REMAP);
        break;
    case TRF_Transpar_Alpha:
        EngineSpriteDrawUsingAlpha = 1;
        RendererAddDrawFlags(Lb_SPRITE_ALPHA_ADDITIVE);
        RendererClearDrawFlags(Lb_SPRITE_REMAP);
        break;
    }
    if ((jonty_splash_remap != NULL) && ((thing->rendering_flags & TRF_Transpar_Flags) != TRF_Transpar_Alpha))
    {
        RendererAddDrawFlags(Lb_SPRITE_REMAP); /* endless: a splash keeps the water's colour see-through too */
        lbSpriteReMapPtr = (unsigned char *)jonty_splash_remap;
    }

    if (!thing_is_invalid(thing))
    {
        if ((local_state.local_thing_under_hand == thing->index) && ((get_gameturn() % (4 * gui_blink_rate)) >= 2 * gui_blink_rate)) {
          struct Camera *active_cam = get_local_active_camera();
          if ((active_cam != NULL) && (active_cam->view_mode == PVM_IsoWibbleView || active_cam->view_mode == PVM_IsoStraightView))
          {
              RendererAddDrawFlags(Lb_SPRITE_REMAP);
              lbSpriteReMapPtr = white_pal;
          }
          else if (get_displayed_view_type() == PVT_CreatureContrl || get_displayed_view_type() == PVT_CreaturePasngr)
          {
              struct Thing *creatng = thing_get(ustate->influenced_thing_idx);
              if (thing_is_creature(creatng))
              {
                  struct CreatureControl* cctrl = creature_control_get_from_thing(creatng);
                  struct Thing *dragtng = thing_get(cctrl->dragtng_idx);
                  if (!thing_exists(dragtng))
                  {
                    RendererAddDrawFlags(Lb_SPRITE_REMAP);
                    lbSpriteReMapPtr = white_pal;
                  }
                  else if (thing_is_trap_crate(dragtng))
                  {
                      struct Thing *handthing = thing_get(local_state.local_thing_under_hand);
                      if (thing_exists(handthing))
                      {
                          if (handthing->class_id == TCls_Trap)
                          {
                              RendererAddDrawFlags(Lb_SPRITE_REMAP);
                              lbSpriteReMapPtr = white_pal;
                          }
                      }
                  }
              }
          }
        } else {
            if (wb_hit_flash(thing))
            {
                RendererAddDrawFlags(Lb_SPRITE_REMAP);
                lbSpriteReMapPtr = red_pal;
            }
        }
        thing_being_displayed_is_creature = 1;
        thing_being_displayed = thing;
    } else
    {
        thing_being_displayed_is_creature = 0;
        thing_being_displayed = NULL;
    }
    {
        int wants_outline = (g_renderer_settings.creature_outline_class_mask >> thing->class_id) & 1u;
        if ((ustate->view_type == PVT_CreatureContrl) || (ustate->view_type == PVT_CreaturePasngr))
            wants_outline = 0;
        RendererSetCurrentSpriteContext((int)thing->owner, wants_outline);
        sprite_relief_light(thing);
        if (thing->class_id == TCls_Shot && flag_is_set(get_shot_model_stats(thing->model)->model_flags, ShMF_PiercingArrow))
            RendererSetCurrentSpriteGlow(0.09f, 0.48f, 1.0f, 1.0f);
        world_intimidate_sprite_glow(thing); /* endless: Intimidation's red edge (2026-12-11) */
        world_resurrect_sprite_glow(thing);  /* endless: a raised creature's white (2026-12-15) */
    }
    if (render_sprite_debug_fn)
    {
        render_sprite_debug_fn(thing, jspr->scr_x, jspr->scr_y);
    }

    if (animation_sprite_id_invalid(animation_sprite))
    {
        ERRORLOG("Invalid graphic Id %d from model %d, class %d", (int)animation_sprite, (int)thing->model, (int)thing->class_id);
    } else
    {
        struct TrapConfigStats *trapst;
        switch (thing->class_id)
        {
        case TCls_Object:
            objst = get_object_model_stats(thing->model);
            if (objst->flame.animation_id > 0)
            {
                process_keeper_flame_on_sprite(jspr, angle, scaled_size);
                break;
            }
            if (thing->model == ObjMdl_ScavangeEye &&
                draw_seeking_eye(thing,jspr->scr_x,jspr->scr_y,animation_sprite,scaled_size)) break;
            keepersprite_drawn_as_model = keepsake_diamond_draw(thing); /* (Endless Keeper: Keepsakes diamonds) */
            process_keeper_sprite(jspr->scr_x, jspr->scr_y, animation_sprite, angle, current_frame, scaled_size);
            keepersprite_drawn_as_model = false;
            break;
        case TCls_Trap:
            trapst = get_trap_model_stats(thing->model);
            if ((trapst->hidden == 1) && (player->id_number != thing->owner) && (thing->trap.revealed == 0))
            {
                break;
            }
            if ((trapst->flame.animation_id > 0) && (thing->trap.num_shots != 0))
            {
                process_keeper_flame_on_sprite(jspr, angle, scaled_size);
                break;
            }
            process_keeper_sprite(jspr->scr_x, jspr->scr_y, animation_sprite, angle, current_frame, scaled_size);
            break;
        default:
            if (creature_model_afterimage(thing))
                break;
            draw_mirror_images(thing, jspr->scr_x, jspr->scr_y, animation_sprite, angle, current_frame, scaled_size);
            draw_support_outline(thing, jspr->scr_x, jspr->scr_y, animation_sprite, angle, current_frame, scaled_size);
            keepersprite_drawn_as_model = creature_model_draw(thing) && !creature_model_keep_sprite_too();
            draw_gel_sprite(thing, false, jspr->scr_x, jspr->scr_y, animation_sprite, angle, current_frame, scaled_size);
            keepersprite_drawn_as_model = false;
            break;
        }
    }
    RendererSetDrawFlags(flg_mem);
    EngineSpriteDrawUsingAlpha = alpha_mem;
    RendererSetCurrentSpriteContext(-1, 0);
}

/** Fills solid area of the sprite in target buffer with color 255.
 *
 * @param sprdata Sprite data.
 * @param outbuf Output buffer to be filled.
 * @param lines_max Max lines to be written into output buffer.
 * @param scanln Length of scanline (length of line in output buffer).
 */
static void sprite_to_sbuff(const TbSpriteData sprdata, unsigned char *outbuf, int lines_max, int scanln)
{
    unsigned char *out_lnstart;
    unsigned char *out;
    int cval;
    const unsigned char *sprd;
    int i;
    sprd = sprdata;
    out = outbuf;
    out_lnstart = outbuf;
    cval = 0;
    while (lines_max > 0)
    {
      while ( 1 )
      {
          // Skip transparent area
          while ( 1 )
          {
              cval = *(char *)sprd;
              sprd++;
              if (cval >= 0)
                break;
              cval = -cval;
              out += cval;
          }
          if (cval == 0)
            break;
          sprd += cval;
          // Fill area per-byte until we get 32bit-aligned position
          while ((ptrdiff_t)out & 3)
          {
              *out = 0xFF;
              out++;
              cval--;
              if (cval <= 0)
                  break;
          }
          // Now fill the area faster - by writing 32-bit values
          for (i = (cval >> 2); i > 0; i--)
          {
              *(uint32_t *)out = 0xFFFFFFFF;
              out += 4;
          }
          // Fill the last unaligned bytes
          cval &= 3;
          while (cval > 0)
          {
            *out = 0xFF;
            out++;
            cval--;
          }
      }
      out_lnstart += scanln;
      out = out_lnstart;
      lines_max--;
    }
}

/** Fills solid area of the sprite in target buffer with color 255, x-flipping the sprite.
 *
 * @param sprdata Sprite data.
 * @param outbuf Output buffer to be filled.
 * @param lines_max Max lines to be written into output buffer.
 * @param scanln Length of scanline (length of line in output buffer).
 */
static void sprite_to_sbuff_xflip(const TbSpriteData sprdata, unsigned char *outbuf, int lines_max, int scanln)
{
    unsigned char *out_lnstart;
    unsigned char *out;
    int cval;
    const unsigned char *sprd;
    int i;
    sprd = sprdata;
    out = outbuf;
    out_lnstart = outbuf;
    cval = 0;
    while (lines_max > 0)
    {
      while ( 1 )
      {
          // Skip transparent area
          while ( 1 )
          {
              cval = *(char *)sprd;
              sprd++;
              if (cval >= 0)
                  break;
              cval = -cval;
              out -= cval;
          }
          if (cval == 0)
            break;
          sprd += cval;
          out++;
          // Fill area per-byte until we get 32bit-aligned position
          while ((uintptr_t)out & 3)
          {
              out--;
              *out = 0xFF;
              cval--;
              if (cval <= 0)
                  break;
          }
          // Now fill the area faster - by writing 32-bit values
          for (i = (cval >> 2); i > 0; i--)
          {
              out -= 4;
              *(uint32_t *)out = 0xFFFFFFFF;
          }
          out--;
          // Fill the last unaligned bytes
          cval &= 3;
          while (cval > 0)
          {
              *out = 0xFF;
              out--;
              cval--;
          }
      }
      out_lnstart += scanln;
      out = out_lnstart;
      lines_max--;
    }
}

static void draw_keepsprite_unscaled_in_buffer(unsigned short kspr_n, short angle, unsigned char current_frame, unsigned char *outbuf)
{
    struct KeeperSprite *kspr_arr;
    unsigned long kspr_idx;
    struct KeeperSprite *kspr;
    TbSpriteData sprite_data;
    unsigned int keepsprite_id;
    unsigned char *tmpbuf;
    int skip_w;
    int skip_h;
    int fill_w;
    int fill_h;
    TbBool flip_range;
    short quarter;
    int i;
    if ( ((angle & ANGLE_MASK) <= 1151) || ((angle & ANGLE_MASK) >= 1919) )
        flip_range = false;
    else
        flip_range = true;
    i = ((angle + DEGREES_22_5) & ANGLE_MASK);
    quarter = abs(4 - (i >> 8)); // i is restricted by "&" so (i>>8) is 0..7
    kspr_arr = keepersprite_array(kspr_n);
    if (kspr_arr == NULL) {
        return;
    }
    if (kspr_arr->FramesCount == 0) {
        return;
    }
    if (current_frame >= kspr_arr->FramesCount) {
        current_frame = kspr_arr->FramesCount - 1;
    }
    kspr_idx = keepersprite_index(kspr_n);

    if (kspr_arr->Rotable == 0)
    {
        if (!heap_manage_keepersprite(kspr_idx))
        {
            return;
        }
        keepsprite_id = current_frame + kspr_idx;
        if (keepsprite_id >= KEEPERSPRITE_ADD_OFFSET)
        {
            sprite_data = keepersprite_add[keepsprite_id - KEEPERSPRITE_ADD_OFFSET];
        }
        else if (keepsprite_id >= KEEPSPRITE_LENGTH)
        {
            ERRORLOG("Sprite %d outside of valid range.", keepsprite_id);
            return;
        }
        else
        {
            sprite_data = *keepsprite[keepsprite_id];
        }
        kspr = &kspr_arr[current_frame];
        fill_w = kspr->FrameWidth;
        fill_h = kspr->FrameHeight;
        if ( flip_range )
        {
            tmpbuf = outbuf;
            skip_w = kspr->FrameWidth - kspr->FrameOffsW;
            skip_h = kspr->FrameOffsH;
            for (i = fill_h; i > 0; i--)
            {
                memset(tmpbuf, 0, fill_w);
                tmpbuf += 256;
            }
            sprite_to_sbuff_xflip(sprite_data, &outbuf[256 * skip_h + skip_w], kspr->SHeight, 256);
        }
        else
        {

            tmpbuf = outbuf;
            skip_w = kspr->FrameOffsW;
            skip_h = kspr->FrameOffsH;
            for (i = fill_h; i > 0; i--)
            {
                memset(tmpbuf, 0, fill_w);
                tmpbuf += 256;
            }
            sprite_to_sbuff(sprite_data, &outbuf[256 * skip_h + skip_w], kspr->SHeight, 256);
        }
    }
    else if (kspr_arr->Rotable == 2)
    {
        if (!heap_manage_keepersprite(kspr_idx))
        {
            return;
        }
        kspr = &kspr_arr[current_frame + quarter * kspr_arr->FramesCount];
        fill_w = kspr->SWidth;
        fill_h = kspr->SHeight;
        keepsprite_id = current_frame + quarter * kspr->FramesCount + kspr_idx;
        if (keepsprite_id >= KEEPERSPRITE_ADD_OFFSET)
        {
            sprite_data = keepersprite_add[keepsprite_id - KEEPERSPRITE_ADD_OFFSET];
        }
        else if (keepsprite_id >= KEEPSPRITE_LENGTH)
        {
            return; // WTF?!!
        }
        else
        {
            sprite_data = *keepsprite[keepsprite_id];
        }
        if ( flip_range )
        {
            tmpbuf = outbuf;
            for (i = fill_h; i > 0; i--)
            {
                memset(tmpbuf, 0, fill_w);
                tmpbuf += 256;
            }
            sprite_to_sbuff_xflip(sprite_data, &outbuf[kspr->SWidth], kspr->SHeight, 256);
        }
        else
        {
            tmpbuf = outbuf;
            for (i = fill_h; i > 0; i--)
            {
                memset(tmpbuf, 0, fill_w);
                tmpbuf += 256;
            }
            sprite_to_sbuff(sprite_data, &outbuf[0], kspr->SHeight, 256);
        }
    }
}

static void update_frontview_pointed_block(unsigned long laaa, unsigned char qdrant, long w, long h, long qx, long qy)
{
    TbGraphicsWindow ewnd;
    struct Column *colmn;
    unsigned long mask;
    struct Map *mapblk;
    long pos_x;
    long pos_y;
    long stl_x;
    long stl_y;
    long point_a;
    long point_b;
    long delta;
    long i;
    SYNCDBG(16,"Starting");
    store_engine_window(&ewnd,1);
    point_a = (((GetMouseX() - ewnd.x) << 8) - qx) << 8;
    point_b = (((GetMouseY() - ewnd.y) << 8) - qy) << 8;
    delta = (laaa << 7) / 256 << 8;
    for (i=0; i < 8; i++)
    {
        pos_x = (point_a / laaa) * x_step2[qdrant] + (point_b / laaa) * x_step1[qdrant] + (w << 8);
        pos_y = (point_a / laaa) * y_step2[qdrant] + (point_b / laaa) * y_step1[qdrant] + (h << 8);
        stl_x = (pos_x >> 8) + x_offs[qdrant];
        stl_y = (pos_y >> 8) + y_offs[qdrant];

        mapblk = get_map_block_at(stl_x, stl_y);
        if (!map_block_invalid(mapblk))
        {
          if (i == 0)
          {
            floor_pointed_at_x = stl_x;
            floor_pointed_at_y = stl_y;
            block_pointed_at_x = stl_x;
            block_pointed_at_y = stl_y;
            pointed_at_frac_x = pos_x & 0xFF;
            pointed_at_frac_y = pos_y & 0xFF;
            me_pointed_at = mapblk;
          } else
          {
            colmn = get_map_column(mapblk);
            mask = colmn->solidmask;
            if ( (1 << (i-1)) & mask )
            {
              pointed_at_frac_x = pos_x & 0xFF;
              pointed_at_frac_y = pos_y & 0xFF;
              block_pointed_at_x = stl_x;
              block_pointed_at_y = stl_y;
              me_pointed_at = mapblk;
            }
            if (((temp_cluedo_mode)  && (i == 2))
             || ((!temp_cluedo_mode) && (i == 5)))
            {
              top_pointed_at_frac_x = pos_x & 0xFF;
              top_pointed_at_frac_y = pos_y & 0xFF;
              top_pointed_at_x = stl_x;
              top_pointed_at_y = stl_y;
            }
          }
        }
        point_b += delta;
    }
}

static long frontview_floor_line_bucket(long floor_z, long row_px, unsigned char stl_width)
{
    return floor_z - row_px - stl_width / 2;
}

void create_frontview_map_volume_box(struct Camera *cam, unsigned char stl_width, long line_color)
{
    unsigned char orient = ((unsigned int)(cam->rotation_angle_x + DEGREES_45) / DEGREES_90) & 0x03;
    long depth = ((5 - map_volume_box.floor_height_z) * ((long)stl_width << 7) / 256);
    struct Coord3d pos;
    int32_t coord_x;
    int32_t coord_y;
    int32_t coord_z;
    long box_width, box_height;
    pos.y.val = map_volume_box.end_y;
    pos.x.val = map_volume_box.end_x;
    pos.z.val = subtile_coord(5,0);
    convert_world_coord_to_front_view_screen_coord(&pos, cam, &coord_x, &coord_y, &coord_z);
    box_width = coord_x;
    box_height = coord_y;
    pos.y.val = map_volume_box.beg_y;
    pos.x.val = map_volume_box.beg_x;
    convert_world_coord_to_front_view_screen_coord(&pos, cam, &coord_x, &coord_y, &coord_z);
    box_width -= coord_x;
    box_height -= coord_y;
    box_width = abs(box_width);
    box_height = abs(box_height);
    switch ( orient )
    {
    //case 0: // North
    case 1: // East
        coord_y -= box_height;
        coord_z += box_height;
        break;
    case 2: // South
        coord_x -= box_width;
        coord_y -= box_height;
        coord_z += box_height;
        break;
    case 3: // West
        coord_x -= box_width;
        break;
    }
    long floor_z = coord_z;
    coord_z -= 7 * stl_width / 2;

    create_line_element(coord_x,             coord_y,                      coord_x + box_width, coord_y,                      coord_z,                          line_color);
    create_line_element(coord_x,             coord_y + box_height,         coord_x + box_width, coord_y + box_height,         coord_z - box_height,             line_color);
    create_line_element(coord_x,             coord_y,                      coord_x,             coord_y + box_height,         coord_z - box_height,             line_color);
    create_line_element(coord_x + box_width, coord_y,                      coord_x + box_width, coord_y + box_height,         coord_z - box_height,             line_color);
    long near_bckt = frontview_floor_line_bucket(floor_z, box_height - stl_width, stl_width);
    create_line_element(coord_x,             coord_y + depth,              coord_x + box_width, coord_y + depth,              frontview_floor_line_bucket(floor_z, 0, stl_width), line_color);
    create_line_element(coord_x,             coord_y + box_height + depth - pixel_size, coord_x + box_width, coord_y + box_height + depth - pixel_size, near_bckt, line_color);
    create_line_element(coord_x,             coord_y + box_height,         coord_x,             coord_y + box_height + depth, near_bckt,                        line_color);
    create_line_element(coord_x + box_width, coord_y + box_height,         coord_x + box_width, coord_y + box_height + depth, near_bckt,                        line_color);
}

void create_fancy_frontview_map_volume_box(struct RoomSpace roomspace, struct Camera *cam, unsigned char stl_width, long color, TbBool show_outer_box)
{
    long line_color = color;
    if (show_outer_box)
    {
        line_color = map_volume_box.color; //  set the "inner" box color to the default colour (usually red/green)
    }
    unsigned char orient = ((unsigned int)(cam->rotation_angle_x + DEGREES_45) / DEGREES_90) & 0x03;
    int floor_height_z = (map_volume_box.floor_height_z == 0) ? 1 : map_volume_box.floor_height_z; // ignore "liquid height", and force it to "floor height". All fancy rooms are on the ground, and this ensures the boundboxes are drawn correctly. A different solution will be required if this function is used to draw fancy rooms over "liquid".
    long depth = ((5 - floor_height_z) * ((long)stl_width << 7) / 256);
    struct Coord3d pos;
    int32_t coord_x;
    int32_t coord_y;
    int32_t coord_z;
    long box_width, box_height;
    struct MapVolumeBox valid_slabs = map_volume_box;
    // get the 'accurate' roomspace shape instead of the outer box
    valid_slabs.beg_x = subtile_coord((roomspace.left * 3), 0);
    valid_slabs.beg_y = subtile_coord((roomspace.top * 3), 0);
    valid_slabs.end_x = subtile_coord((3*1) + (roomspace.right * 3), 0);
    valid_slabs.end_y = subtile_coord(((3*1) + roomspace.bottom * 3), 0);
    pos.y.val = valid_slabs.end_y;
    pos.x.val = valid_slabs.end_x;
    pos.z.val = subtile_coord(5,0);
    convert_world_coord_to_front_view_screen_coord(&pos, cam, &coord_x, &coord_y, &coord_z);
    box_width = coord_x;
    box_height = coord_y;
    pos.y.val = valid_slabs.beg_y;
    pos.x.val = valid_slabs.beg_x;
    convert_world_coord_to_front_view_screen_coord(&pos, cam, &coord_x, &coord_y, &coord_z);
    box_width -= coord_x;
    box_height -= coord_y;
    box_width = abs(box_width);
    box_height = abs(box_height);
    int room_slab_width = roomspace.width;
    int room_slab_height = roomspace.height;
    if (orient % 2 == 1)
    {
        room_slab_width = roomspace.height;
        room_slab_height = roomspace.width;
    }
    TbBool rotated_roomspace[MAX_ROOMSPACE_WIDTH][MAX_ROOMSPACE_WIDTH];
    memcpy(rotated_roomspace,roomspace.slab_grid, sizeof(rotated_roomspace));
    int i, j;
    switch ( orient )
    {
    //case 0: // North
    case 1: // East
        coord_y -= box_height;
        coord_z += box_height;
        for (i = 0; i < roomspace.width; i++)
        {
            for (j = 0; j < roomspace.height; j++)
            {
                rotated_roomspace[j][i] = roomspace.slab_grid[roomspace.width - 1 - i][j];
            }
        }
        break;
    case 2: // South
        coord_x -= box_width;
        coord_y -= box_height;
        coord_z += box_height;
        for (i = 0; i < roomspace.width; i++)
        {
            for (j = 0; j < roomspace.height; j++)
            {
                rotated_roomspace[i][j]  = roomspace.slab_grid[roomspace.width - 1 - i][roomspace.height - 1 - j];
            }
        }
        break;
    case 3: // West
        coord_x -= box_width;
        for (i = 0; i < roomspace.width; i++)
        {
            for (j = 0; j < roomspace.height; j++)
            {
                rotated_roomspace[j][i] = roomspace.slab_grid[i][roomspace.height - 1 - j];
            }
        }
        break;
    }
    long floor_z = coord_z;
    coord_z -= 7 * stl_width / 2;
    for (int roomspace_y = 0; roomspace_y < room_slab_height; roomspace_y += 1)
    {
        int y_start = (box_height * roomspace_y       / room_slab_height) + ((((box_height * roomspace_y)       % room_slab_height) >= room_slab_height) ? 1 : 0);
        int y_end =   (box_height * (roomspace_y + 1) / room_slab_height) + ((((box_height * (roomspace_y + 1)) % room_slab_height) >= room_slab_height) ? 1 : 0);
        int bckt_idx = coord_z - y_end;
        int floor_far_bckt = frontview_floor_line_bucket(floor_z, y_start, stl_width);
        int floor_near_bckt = frontview_floor_line_bucket(floor_z, y_end - stl_width, stl_width);
        for (int roomspace_x = 0; roomspace_x < room_slab_width; roomspace_x += 1)
        {
            int x_start = (box_width * roomspace_x       / room_slab_width) + ((((box_width * roomspace_x)       % room_slab_width) >= room_slab_width) ? 1 : 0);
            int x_end =   (box_width * (roomspace_x + 1) / room_slab_width) + ((((box_width * (roomspace_x + 1)) % room_slab_width) >= room_slab_width) ? 1 : 0);
            TbBool is_in_roomspace = rotated_roomspace[roomspace_x][roomspace_y];
            if (is_in_roomspace)
            {
                TbBool air_left =  (roomspace_x == 0)                    ? true : (rotated_roomspace[roomspace_x-1][roomspace_y] == false);
                TbBool air_right = (roomspace_x == room_slab_width - 1)  ? true : (rotated_roomspace[roomspace_x+1][roomspace_y] == false);
                TbBool air_above = (roomspace_y == 0)                    ? true : (rotated_roomspace[roomspace_x][roomspace_y-1] == false);
                TbBool air_below = (roomspace_y == room_slab_height - 1) ? true : (rotated_roomspace[roomspace_x][roomspace_y+1] == false);
                if (air_left)
                {
                    create_line_element(    coord_x + x_start, coord_y + y_start,         coord_x + x_start, coord_y + y_end,           bckt_idx,             line_color);
                    if (air_below)
                    {
                        create_line_element(coord_x + x_start, coord_y + y_end,           coord_x + x_start, coord_y + y_end + depth,   floor_near_bckt,      line_color);
                    }
                }
                if (air_right)
                {
                    create_line_element(    coord_x + x_end,   coord_y + y_start,         coord_x + x_end,   coord_y + y_end,           bckt_idx,             line_color);
                    if (air_below)
                    {
                        create_line_element(coord_x + x_end,   coord_y + y_end,           coord_x + x_end,   coord_y + y_end + depth,   floor_near_bckt,      line_color);
                    }
                }
                if (air_above)
                {
                    create_line_element(    coord_x + x_start, coord_y + y_start,         coord_x + x_end,   coord_y + y_start,         bckt_idx,             line_color);
                    create_line_element(    coord_x + x_start, coord_y + y_start + depth, coord_x + x_end,   coord_y + y_start + depth, floor_far_bckt,       line_color);
                }
                if (air_below)
                {
                    create_line_element(    coord_x + x_start, coord_y + y_end,           coord_x + x_end,   coord_y + y_end,           bckt_idx,             line_color);
                    create_line_element(    coord_x + x_start, coord_y + y_end + depth - pixel_size, coord_x + x_end, coord_y + y_end + depth - pixel_size, floor_near_bckt, line_color);
                }
            }
            else if (!is_in_roomspace) //this handles "inside corners"
            {
                TbBool room_left =  (roomspace_x == 0)                    ? false : rotated_roomspace[roomspace_x-1][roomspace_y];
                TbBool room_right = (roomspace_x == room_slab_width - 1)  ? false : rotated_roomspace[roomspace_x+1][roomspace_y];
                TbBool room_below = (roomspace_y == room_slab_height - 1) ? false : rotated_roomspace[roomspace_x][roomspace_y+1];
                if (room_left)
                {
                    if (room_below)
                    {
                        create_line_element(coord_x + x_start,  coord_y + y_end,          coord_x + x_start, coord_y + y_end + depth,   floor_near_bckt,      line_color);
                    }
                }
                if (room_right)
                {
                    if (room_below)
                    {
                        create_line_element(coord_x + x_end,   coord_y + y_end,           coord_x + x_end,   coord_y + y_end + depth,   floor_near_bckt,      line_color);
                    }
                }
                if (show_outer_box) // this handles the "outer line" (only when it is not in the roomspace)
                {
                    //draw 2nd line, i.e. the outer line - the one around the edge of the 5x5 cursor, not the valid slabs within the cursor
                    line_color = color; // switch to the "secondary colour" (the one passed as a variable if show_outer_box is true)
                    TbBool left_edge   = (roomspace_x == 0)                    ? true : false;
                    TbBool right_edge  = (roomspace_x == room_slab_width - 1)  ? true : false;
                    TbBool top_edge    = (roomspace_y == 0)                    ? true : false;
                    TbBool bottom_edge = (roomspace_y == room_slab_height - 1) ? true : false;
                    if (left_edge)
                    {
                        create_line_element(    coord_x + x_start, coord_y + y_start,         coord_x + x_start, coord_y + y_end,           bckt_idx,             line_color);
                        if (bottom_edge)
                        {
                            create_line_element(coord_x + x_start, coord_y + y_end,           coord_x + x_start, coord_y + y_end + depth,   floor_near_bckt,      line_color);
                        }
                    }
                    if (right_edge)
                    {
                        create_line_element(    coord_x + x_end,   coord_y + y_start,         coord_x + x_end,   coord_y + y_end,           bckt_idx,             line_color);
                        if (bottom_edge)
                        {
                            create_line_element(coord_x + x_end,   coord_y + y_end,           coord_x + x_end,   coord_y + y_end + depth,   floor_near_bckt,      line_color);
                        }
                    }
                    if (top_edge)
                    {
                        create_line_element(    coord_x + x_start, coord_y + y_start,         coord_x + x_end,   coord_y + y_start,         bckt_idx,             line_color);
                        create_line_element(    coord_x + x_start, coord_y + y_start + depth, coord_x + x_end,   coord_y + y_start + depth, floor_far_bckt,       line_color);
                    }
                    if (bottom_edge)
                    {
                        create_line_element(    coord_x + x_start, coord_y + y_end,           coord_x + x_end,   coord_y + y_end,           bckt_idx,             line_color);
                        create_line_element(    coord_x + x_start, coord_y + y_end + depth - pixel_size, coord_x + x_end, coord_y + y_end + depth - pixel_size, floor_near_bckt, line_color);
                    }
                    line_color = map_volume_box.color; // switch back to default color (red/green) for the inner line
                }
            }
        }
    }
}

static void process_frontview_map_volume_box(struct Camera *cam, unsigned char stl_width, PlayerNumber plyr_idx)
{
    unsigned char default_color = map_volume_box.color;
    unsigned char line_color = default_color;
    const struct UserState *ustate = get_user_state_prediction(get_displayed_user());
    const struct RoomSpace *render_roomspace = &ustate->render_roomspace;
    // Check if a roomspace is currently being built
    // and if so feed this back to the user
    if ((user_build_queue(get_displayed_user())->is_active) && ((ustate->work_state == PSt_Sell) || (ustate->work_state == PSt_BuildRoom)))
    {
        line_color = SLC_REDYELLOW; // change the cursor color to indicate to the user that nothing else can be built or sold at the moment
    }
    if (render_roomspace->render_roomspace_as_box)
    {
        if (render_roomspace->is_roomspace_a_box)
        {
            // This is a basic square box
             create_frontview_map_volume_box(cam, stl_width, line_color);
        }
        else
        {
            // This is a "2-line" square box
            // i.e. an "accurate" box with an outer square box
            map_volume_box.color = line_color;
            create_fancy_frontview_map_volume_box(*render_roomspace, cam, stl_width, (render_roomspace->slab_count == 0) ? SLC_RED : SLC_BROWN, true);
        }
    }
    else
    {
        // This is an "accurate"/"automagic" box
        create_fancy_frontview_map_volume_box(*render_roomspace, cam, stl_width, line_color, false);
    }
    map_volume_box.color = default_color;
}

TbBool cursor_on_room(RoomIndex room_index)
{
    const struct UserState *ustate = get_user_state(get_displayed_user());
    MapSubtlCoord stl_x = ustate->cursor_subtile_x;
    MapSubtlCoord stl_y = ustate->cursor_subtile_y;
    const struct Packet *pckt = get_local_packet();
    if (is_my_player(get_displayed_player()) && ((pckt->control_flags & PCtr_MapCoordsValid) != 0)) {
        stl_x = coord_subtile(pckt->pos_x);
        stl_y = coord_subtile(pckt->pos_y);
    }
    struct SlabMap* slb = get_slabmap_for_subtile(stl_x, stl_y);
    if (slabmap_block_invalid(slb)) {
        return false;
    }
    if (slb->room_index != room_index) {
        return false;
    }
    return true;
}
TbBool room_is_damaged(RoomIndex room_index)
{
    struct Room* room = room_get(room_index);
    if (room->health == compute_room_max_health(room->slabs_count, room->efficiency)) {
        return false;
    }
    return true;
}
TbBool placing_same_room_type(RoomIndex room_index)
{
    const struct UserState *ustate = get_user_state_prediction(get_displayed_user());
    if (map_volume_box.visible == 0) {
        return false;
    }
    struct Room* room = room_get(room_index);
    if (ustate->chosen_room_kind != room->kind) {
        return false;
    }
    return true;
}

/* Use the Heart's own beat for the container, or the Wight's cast timer for mist. */
static void heart_shield(const struct Thing *heart,TbBool gpu)
{
    const TbBool green = thing_is_creature(heart);
    float beat = min(1.0f, heart->anim_time / 2303.0f);
    if (green)
    {
        const struct CreatureControl *cc = creature_control_get_from_thing(heart);
        const float age = (GameTurnDelta)(get_gameturn()-cc->death_aura_cast) + interpolate_time;
        const float left = (GameTurnDelta)(cc->death_aura_until-get_gameturn()) - interpolate_time;
        if (!cc->death_aura_until || left <= 0 || age <= 0) return;
        const float u = min(1.0f,min(age,left)/10.0f);
        beat = u*u*(3.0f-2.0f*u);
    }
    enum { slices = 32, stacks = 20 };
    struct ShieldVertex sphere[stacks+1][slices];
    const float radius = green ? 4.5f*COORD_PER_STL : 534 + 26*beat;
    const struct Camera *cam = get_local_active_camera();
    struct Coord3d mid = heart->mappos;
    /* The Container sprite is anchored at its foot. Compensate for the
     * foreshortening of a vertical span in the overhead view. */
    float up = fabsf(camera_matrix.r[1].v[1]/16384.0f);
    mid.z.val += green ? heart->clipbox_size_z/2 : (int)(440 / max(0.50f,up));
    /* Start the Wight's mesh at the floor, before projection. The base
     * stays open, including when pitching the camera down from above. */
    const float base = green ? asinf(max(-1.0f,min(1.0f,(heart->floor_height-mid.z.val)/radius))) : 0.0f;
    int period = 7 * max(1,turns_per_second);
    float phase = ((get_gameturn()%period) + interpolate_time) * (6.2831853f/period);
    const int saved = RendererGetDrawFlags();
    if (!gpu) RendererSetDrawFlags(Lb_SPRITE_TRANSPAR4);
    for (int i=0; i<=stacks; i++)
    {
        const float angle = green ? base + (1.57079633f-base)*i/stacks
                                  : (i-stacks/2)*3.14159265f/stacks;
        const float ring = cosf(angle), nz = sinf(angle);
        for (int j=0; j<slices; j++)
        {
            struct ShieldVertex *v = &sphere[i][j];
            const float az = j*6.2831853f/slices;
            v->nx = ring*cosf(az);
            v->ny = ring*sinf(az);
            v->nz = nz;
            struct Coord3d pt = mid;
            pt.x.val += (long)(v->nx*radius);
            pt.y.val += (long)(v->ny*radius);
            pt.z.val += (long)(nz*radius);
            if (green && i == 0) pt.z.val = max(heart->floor_height,pt.z.val);
            v->facing = -(camera_matrix.r[2].v[0]*v->nx + camera_matrix.r[2].v[1]*nz
                         - camera_matrix.r[2].v[2]*v->ny)/16384.0f;
            v->bucket = -1;
            if (cam && cam->view_mode == PVM_FrontView)
            {
                int32_t x,y,z;
                if (!convert_world_coord_to_front_view_screen_coord(&pt,get_local_active_camera(),&x,&y,&z)) continue;
                v->x=x/pixel_size; v->y=y/pixel_size; v->bucket=z;
            }
            else
            {
                long x,y,z;
                if (!engine_project_point_margin(pt.x.val,pt.y.val,pt.z.val,1024,&x,&y,&z)) continue;
                v->x=x; v->y=y; v->bucket=z;
            }
        }
        if (!gpu)
        {
            /* The palette renderer traces the same projected parallels. */
            const int size = max(1,units_per_pixel_ui_base/10);
            for (int j=0;j<slices;j++)
            {
                const struct ShieldVertex *a=&sphere[i][j], *b=&sphere[i][(j+1)%slices];
                if (a->bucket<0 || b->bucket<0 || a->facing < 0.0f) continue;
                const int steps=min(512,1+(int)max(fabsf(b->x-a->x),fabsf(b->y-a->y)));
                TbPixel c = a->facing<0.20f ?
                    colours[4][9+(int)(beat*3)][15] : colours[1][3][10+(int)(beat*3)];
                if (green)
                {
                    /* Broken, drifting flecks on the palette backend. */
                    float wisp = sinf(2.1f*i + 4*a->nx + phase + 2*sinf(5*a->ny-phase));
                    if (!i || a->facing < 0.15f || wisp < 0.05f || beat < 0.1f) continue;
                    c = colours[0][3+(int)(beat*5*wisp)][1];
                }
                for (int u=0; u<steps; u+=size)
                {
                    int dy = 0;
                    if (green)
                    {
                        const int seed = (i*79+j*17+u*31)%43;
                        if (seed > 20) continue;
                        dy = (seed%5-2)*size;
                    }
                    LbDrawBox(a->x+(b->x-a->x)*u/steps,a->y+(b->y-a->y)*u/steps+dy,size,size,c);
                }
            }
        }
    }
    if (gpu) RendererAddShield(&sphere[0][0],slices,stacks,green ? -beat : beat,phase);
    else RendererSetDrawFlags(saved);
}

/* Stagger the strands around the creature, with a tapered tail below each
 * bright tip. The replicated heal flag and turn give all views the same age. */
static void blood_heal_streaks(const struct Thing *thing, const struct Coord3d *pos, TbBool gpu)
{
    const int rate = max(1, turns_per_second);
    const float age = ((get_gameturn() % (rate * 2)) + interpolate_time) / rate;
    if (age >= 1.65f) return;
    const float height = max(515, thing->clipbox_size_z) * 1.55f;
    const int saved = RendererGetDrawFlags();
    struct Camera *cam = get_local_active_camera();
    if (!gpu) RendererSetDrawFlags(Lb_SPRITE_TRANSPAR4);
    for (int i = 0; i < 13; i++)
    {
        float t = (age - (i*7%13)*0.038f) / (0.88f + (i%4)*0.10f);
        if (t <= 0 || t >= 1) continue;
        float fade = min(1.0f, t*6) * min(1.0f, (1-t)*3);
        float angle = 2.4f*i + thing->index + t*0.24f;
        float radius = 181.0f + (i%3)*41 + t*28;
        struct Coord3d tip = *pos;
        tip.x.val += (long)(cosf(angle)*radius);
        tip.y.val += (long)(sinf(angle)*radius);
        tip.z.val += (long)(38 + t*(height + (i%3)*52));
        struct Coord3d tail = tip;
        tail.z.val -= (long)((86 + (i%4)*14)*fade);
        long x, y, z, tx, ty, tz;
        if (cam && cam->view_mode == PVM_FrontView)
        {
            int32_t a,b,c,d,e,f;
            if (!convert_world_coord_to_front_view_screen_coord(&tip,cam,&a,&b,&c) ||
                !convert_world_coord_to_front_view_screen_coord(&tail,cam,&d,&e,&f)) continue;
            x=a/pixel_size; y=b/pixel_size; z=c; tx=d/pixel_size; ty=e/pixel_size;
        }
        else if (!engine_project_point_margin(tip.x.val,tip.y.val,tip.z.val,48,&x,&y,&z) ||
                 !engine_project_point_margin(tail.x.val,tail.y.val,tail.z.val,48,&tx,&ty,&tz)) continue;
        float width = max(2.25f, (float)labs(ty-y)*0.43f);
        if (gpu)
        {
            for (int j = 0; j < 6; j++)
            {
                const float u = j*0.2f;
                RendererAddWorldParticle(x+u*(tx-x),y+u*(ty-y),width*(1.6f-u*0.62f),max(0,z-3),
                    1.0f,0.105f*(1-u),0.036f,fade*(1.0f-0.62f*u),j<2);
            }
        }
        else if (fade > 0.13f)
        {
            int size = max(1,(int)(width*0.58f));
            int steps = max(1,labs(ty-y));
            for (int j = 0; j <= steps; j++)
                LbDrawBox(x+(tx-x)*j/steps,y+(ty-y)*j/steps,size,1,colours[6+(int)(9*fade)-4*j/steps][1][1]);
        }
    }
    if (!gpu) RendererSetDrawFlags(saved);
}

/* Closed door columns occupy five cubes including the floor. Join the two
 * curtains just above the lintel. Face zero spans the depth of the door. */
enum { SEAL_FLOOR = COORD_PER_STL, SEAL_TOP = 5*COORD_PER_STL + 16, SEAL_DEPTH = 158 };

/* A gentle three-second pulse under the faster travelling band. */
static float seal_pulse(void)
{
    const int period = 3 * max(1,turns_per_second);
    return sinf((get_gameturn() % period + interpolate_time) * (6.2831853f / period));
}

/* Project the span of the actual door, including its depth. The luminous rim,
 * translucent blue bands and travelling glints stay aligned as the camera turns.
 * Each bay covers the full height and top, even if its neighbours are offscreen.
 * Only the outer edges of a multi-bay gate get a vertical rim. */
static void draw_seal(struct Thing *door)
{
    struct Camera *cam = get_local_active_camera();
    const int phase = get_gameturn() % 40;
    const int saved = RendererGetDrawFlags();
    const int thick = max(1, units_per_pixel_ui_base/12);
    const int bay = eclipse_door_bay(door);
    const int pulse = (int)roundf(seal_pulse());
    for (int face = -1; face <= 1; face++)
    {
        const TbBool top = face == 0;
        const int rows = top ? 16 : 48;
        struct EngineCoord corners[4] = {{0}};
        for (int i = 0; i < 4; i++)
        {
            struct Coord3d pt = door->mappos;
            int u = (i & 1) ? 385 : -385;
            int v = (top ? ((i & 2) ? 1 : -1) : face) * SEAL_DEPTH;
            pt.x.val += door->door.orientation ? v : u;
            pt.y.val += door->door.orientation ? u : v;
            pt.z.val = (top || (i & 2)) ? SEAL_TOP : SEAL_FLOOR;
            struct EngineCoord *e = &corners[i];
            if (cam->view_mode == PVM_FrontView)
            {
                int32_t x, y, z;
                if (!convert_world_coord_to_front_view_screen_coord(&pt, cam, &x, &y, &z)) goto done;
                e->view_width = x / pixel_size;
                e->view_height = y / pixel_size;
            }
            else
            {
                e->x = pt.x.val - map_x_pos;
                e->z = map_y_pos - pt.y.val;
                e->y = pt.z.val - map_z_pos;
                rotpers(e, &camera_matrix);
                if (lens_mode && e->z < 32) goto done;
            }
        }
        for (int row = top ? 1 : 0; row <= rows - top; row++)
        {
            int x[2], y[2];
            for (int i = 0; i < 2; i++)
            {
                x[i] = (corners[i].view_width*(rows-row) + corners[i+2].view_width*row)/rows;
                y[i] = (corners[i].view_height*(rows-row) + corners[i+2].view_height*row)/rows;
            }
            int steps = min(1024, max(1, max(abs(x[1]-x[0]), abs(y[1]-y[0]))));
            int wave = (row*40/rows + 40 - phase) % 40;
            TbBool edge = row == 0 || row == rows;
            RendererSetDrawFlags(Lb_SPRITE_TRANSPAR4);
            for (int j = 0; j <= steps; j += thick)
            {
                int px = x[0] + j*(x[1]-x[0])/steps, py = y[0] + j*(y[1]-y[0])/steps;
                int rim = edge || (bay<=1 && j<2*thick) || ((!bay || bay==4) && j>steps-2*thick);
                TbPixel color = rim ? colours[4][10+pulse][14+pulse] : (wave < 3 ? colours[2][7][14] : colours[1][3][11+pulse]);
                LbDrawBox(px, py, thick, (rim || wave < 3) ? thick*2 : thick, color);
            }
        }
    }
done:
    RendererSetDrawFlags(saved);
}

static void do_map_who_for_thing(struct Thing *thing)
{
    if (thing->flags & TAF_Perched) return;
    if (game.lion_scene && (thing->class_id==TCls_EffectElem || thing->class_id==TCls_Effect ||
        thing->draw_class==ODC_RoomPrice || thing->draw_class==ODC_RoomStatusFlag)) return;
    int bckt_idx;
    struct EngineCoord ecor;
    struct NearestLights nearlgt;

    struct ThingInterpolateResult interp = interpolate_thing(thing);
    if (thing_is_creature(thing) && creature_is_being_dropped(thing))
        forest_elf_drop_pose(thing, &interp.mappos);
    /* Corpses are placed at floor height. Let the last plume hang where the Shadow hovered. */
    if (thing->class_id == TCls_DeadCreature && thing->active_state == DCrSt_Dying &&
        strcmp(creature_code_name(thing->model),"SHADOW") == 0)
        interp.mappos.z.val += NORMAL_FLYING_ALTITUDE;
    const int render_pos_x = interp.mappos.x.val;
    const int render_pos_y = interp.mappos.z.val;
    const int render_pos_z = interp.mappos.y.val;
    const int render_floorpos = interp.floor_height;

    // Sprite sorting normally puts the whole creature in front of its own grass.
    // Leave the field and its independent footfall animation visible over the body.
    if (thing->draw_class==ODC_Default && forest_tall_at_feet(thing) && forest_under_canopy(thing))
    {
        ecor=(struct EngineCoord){0};
        ecor.x=render_pos_x-map_x_pos;
        ecor.z=map_y_pos-render_pos_z;
        ecor.y=render_pos_y-map_z_pos;
        if (thing->index!=third_person_shown_thing) add_draw_status_box(thing,&ecor);
        return;
    }
    switch (thing->draw_class)
    {
    case ODC_Default:
        ecor.clip_flags = 0;
        ecor.x = (render_pos_x - map_x_pos);
        ecor.z = (map_y_pos - render_pos_z);
        ecor.y = (render_floorpos - map_z_pos); // For shadows

        // Shadows
        if (thing_is_creature(thing) && ((thing->movement_flags & TMvF_BeingSacrificed) == 0))
        {
            int count;
            int i;

            unsigned short animation_sprite = get_render_animation_sprite(world_display_thing_sprite(thing));
            struct KeeperSprite *spr = keepersprite_array(animation_sprite);
            if ((spr != NULL) && ((spr->frame_flags & FFL_NoShadows) == 0))
            {
                count = iso_nearest_lights(&thing->mappos, &nearlgt);
                for (i = 0; i < count; i++)
                {
                    create_shadows(thing, &ecor, &nearlgt.coord[i]);
                }
            }
        }
        // Height movement, falling or going up steps. This is applied after shadows, because shadows are always drawn at the floor height.
        ecor.y = (render_pos_y - map_z_pos);

        if ((thing->flags & TAF_BloodyHeal) && thing_is_creature(thing) && RendererIsGPUBackend())
            blood_heal_streaks(thing,&interp.mappos,true);
        if (dm_heart_bar(thing) || objective_flower(thing) || (undead_eye(thing) && thing->health > 0))
            add_draw_status_box(thing, &ecor);
        if ((thing->class_id == TCls_Creature) && (thing->index != third_person_shown_thing))
        {
            add_draw_status_box(thing, &ecor);
            // Draw path the creature is following
            if ((start_params.debug_flags & DFlg_CreatrPaths) != 0) {
                draw_mapwho_ariadne_path(thing);
            }
        }
        rotpers(&ecor, &camera_matrix);
        if ((third_person_near_depth > 0) && (thing->index != third_person_shown_thing) && (ecor.z < third_person_near_depth))
            break;
        if (getpoly < poly_pool_end)
        {
            if ( lens_mode )
              bckt_idx = (ecor.z - 64) / 16;
            else
              bckt_idx = (ecor.z - 64) / 16 - 6;
            /* Sort the front membrane ahead of a creature suspended above the floor. */
            if (thing->class_id == TCls_Creature && strcmp(creature_code_name(thing->model), "GELATINOUS_CUBE") == 0)
                bckt_idx = max(1, bckt_idx - 10);
            add_thing_sprite_to_polypool(thing, ecor.view_width, ecor.view_height, ecor.z, bckt_idx);
        }
        break;
    case ODC_DrawAtOrigin:
        ecor.clip_flags = 0;
        ecor.x = (render_pos_x - map_x_pos);
        ecor.z = (map_y_pos - render_pos_z);
        ecor.y = (render_pos_y - map_z_pos);
        memcpy(&object_origin, &ecor, sizeof(struct EngineCoord));
        object_origin.x = 0;
        object_origin.y = 0;
        object_origin.z = 0;
        break;
    case ODC_RoomPrice:
        ecor.x = (render_pos_x - map_x_pos);
        ecor.z = (map_y_pos - render_pos_z);
        ecor.y = (render_pos_y - map_z_pos);
        rotpers(&ecor, &camera_matrix);
        if (getpoly < poly_pool_end)
        {
            add_number_to_polypool(ecor.view_width, ecor.view_height, thing->price_effect.number, 1);
        }
        break;
    case ODC_RoomStatusFlag:
        // Hide status flags when full zoomed out, for atmospheric overview
        if (hud_scale == 0) {
            break;
        }

        RoomIndex flag_room_index = thing->lair.belongs_to;
        if (cursor_on_room(flag_room_index) == false && room_is_damaged(flag_room_index) == false && placing_same_room_type(flag_room_index) == false) {
            break;
        }

        ecor.x = (render_pos_x - map_x_pos);
        ecor.z = (map_y_pos - render_pos_z);
        ecor.y = (render_pos_y - map_z_pos);
        rotpers(&ecor, &camera_matrix);
        if (getpoly < poly_pool_end)
        {
            if (get_gameturn() - thing->roomflag.last_turn_drawn == 1)
            {
                if (thing->roomflag.display_timer < 10) {
                    thing->roomflag.display_timer++;
                }
            } else {
                if (get_gameturn() - thing->roomflag.last_turn_drawn > 1) {
                    thing->roomflag.display_timer = 0;
                }
            }
            thing->roomflag.last_turn_drawn = get_gameturn();
            if (thing->roomflag.display_timer == 10)
            {
                bckt_idx = (ecor.z - 64) / 16 - 6;
                add_room_flag_pole_to_polypool(ecor.view_width, ecor.view_height, thing->roomflag.room_idx, bckt_idx);
                if (getpoly < poly_pool_end)
                {
                    add_room_flag_top_to_polypool(ecor.view_width, ecor.view_height, thing->roomflag.room_idx, 1);
                }
            }
        }
        break;
    case ODC_SpinningKey:
        ecor.x = (render_pos_x - map_x_pos);
        ecor.z = (map_y_pos - render_pos_z);
        ecor.y = (render_pos_y - map_z_pos);
        rotpers(&ecor, &camera_matrix);
        if (getpoly < poly_pool_end) {
            add_spinning_key_to_polypool(thing, ecor.view_width, ecor.view_height, ecor.z, 1);
        }
        break;
    default:
        break;
    }
    thing->last_turn_drawn = get_gameturn();
}

/* Depth-tested blue veil. Share the two top edges with the curtains so
 * additive blending does not make a double-bright seam. */
static void seal_glow(const struct Thing *door)
{
    const int phase = get_gameturn() % 40;
    const int bay = eclipse_door_bay(door);
    const float pulse = 0.97f + 0.075f * seal_pulse();
    for (int side = -1; side <= 1; side++)
    {
        const TbBool top = side == 0;
        const int rows = top ? 4 : 13;
        for (int row = top ? 1 : 0; row <= rows - top; row++)
        {
            for (int col = bay>1 ? 1 : 0; col <= 10; col++)
            {
                long px, py, bucket, ax, ay, bx, by, b;
                int u = (col-5)*77;
                int v = top ? (2*row-rows)*SEAL_DEPTH/rows : side*SEAL_DEPTH;
                long x = door->mappos.x.val + (door->door.orientation ? v : u);
                long y = door->mappos.y.val + (door->door.orientation ? u : v);
                long z = top ? SEAL_TOP : SEAL_FLOOR + row*(SEAL_TOP-SEAL_FLOOR)/rows;
                if (!engine_project_point_margin(x, y, z, 96, &px, &py, &bucket) ||
                    !engine_project_point_margin(x+77, y, z, 512, &ax, &ay, &b) ||
                    !engine_project_point_margin(x, y+77, z, 512, &bx, &by, &b)) continue;
                float span = max(2, max(labs(px-ax), labs(px-bx)));
                TbBool rim = row == 0 || row == rows || col == 0 || (col == 10 && (!bay || bay==4));
                TbBool wave = row == phase*rows/40;
                float alpha = rim ? 0.54f : (wave ? 0.30f : 0.16f);
                /* The cloth sits just below the cap. Let its owner colour
                 * show through the field without cutting a hole in it. */
                if (bay)
                {
                    alpha *= rim ? 0.76f : 0.62f;
                    if (!top && !rim && z >= 4*COORD_PER_STL) alpha *= 0.5f;
                }
                RendererAddWorldParticle(px, py, span * (rim ? 2.2f : 3.1f), bucket,
                    0.035f, rim ? 0.42f : 0.23f, 1.0f, alpha * pulse, 1);
            }
        }
    }
}

/* Trace a short section of the actual helical flight behind the dark core. */
static void necrotic_trail(const struct Thing *t)
{
    const float age = get_shot_model_stats(t->model)->health - t->health;
    const float theta = t->move_angle_xy * (6.2831853f/2048);
    const float vx = cosf(theta), vy = sinf(theta);
    const float phase = age * 0.78539816f;
    for (int j=15; j>=0; --j)
    {
        float dt = j*0.18f;
        if (dt > age) continue;
        float past = phase - dt*0.78539816f;
        float drift = 72*(sinf(past)-sinf(phase));
        long x=t->mappos.x.val-t->veloc_base.x.val*dt+vx*drift;
        long y=t->mappos.y.val-t->veloc_base.y.val*dt+vy*drift;
        long z=t->mappos.z.val-t->veloc_base.z.val*dt+72*(cosf(phase)-cosf(past));
        long sx,sy,bucket,ax,ay,b,bx,by;
        if (!engine_project_point_margin(x,y,z,128,&sx,&sy,&bucket) ||
            !engine_project_point_margin(x+96,y,z,512,&ax,&ay,&b) ||
            !engine_project_point_margin(x,y+96,z,512,&bx,&by,&b)) continue;
        const float scale = max(2,max(labs(sx-ax),labs(sx-bx)));
        const float q = 1-j/16.0f;
        const float w = q*q*(3-2*q)*min(1.0f,0.22f+age*0.22f);
        RendererAddWorldParticle(sx,sy,scale*(1.3f+2.5f*q),bucket,0.38f,0.028f,0.78f,w*0.145f,true);
        if (!j)
        {
            RendererAddWorldParticle(sx,sy,scale*3.25f,bucket,0.52f,0.06f,0.98f,w*0.61f,true);
            RendererAddWorldParticle(sx,sy,scale*2.6f,bucket,0.009f,0.002f,0.018f,w,false);
            RendererAddWorldParticle(sx,sy,scale*1.85f,bucket,0.002f,0.0f,0.005f,w,false);
        }
    }
}

/* Same visibility test as creature_submerge_sign_in_water. Resolve both
 * model names lazily, once per isometric frame, never across config loads. */
static inline TbBool iso_water_sign(const struct Thing *thing)
{
    if (!erc_active || !iso_models) return creature_submerge_sign_in_water(thing);
    if (thing->class_id != TCls_EffectElem || !water_shader_level || !RendererIsGPUBackend() || thing->model <= 0)
        return false;
    if (water_shadow < 0)
    {
        const long shadow = get_id(effectelem_desc, "EFFECTELEMENT_SAHUAGIN_SHADOW");
        const long bubble = get_id(effectelem_desc, "EFFECTELEMENT_SAHUAGIN_BUBBLE");
        water_shadow = shadow > 0 ? (ThingModel)shadow : 0;
        water_bubble = bubble > 0 ? (ThingModel)bubble : 0;
    }
    const TbBool hidden = thing->model == water_shadow || thing->model == water_bubble;
    if (iso_models == 2)
    {
        ++water_tests;
        if (hidden != creature_submerge_sign_in_water(thing)) ERRORLOG("Water sign DIFFERENT");
    }
    return hidden;
}

static inline TbBool dm_hidden_banner(const struct Thing *thing)
{
    return thing->class_id == TCls_Object && thing->model == ObjMdl_CTAEnsign &&
        thing->owner != my_player_number && dm_match_active();
}

static void do_map_who(short tnglist_idx)
{
    long i;
    unsigned long k;
    k = 0;
    i = tnglist_idx;
    while (i != 0)
    {
        struct Thing *thing;
        thing = thing_get(i);
        TRACE_THING(thing);
        if (thing_is_invalid(thing))
        {
            ERRORLOG("Jump to invalid thing detected");
            break;
        }
        i = thing->next_on_mapblk;
        // A door's slab draws its body. Only its field needs a separate bucket.
        if (undead_sealed(thing) || undead_heart_guarded(thing))
        {
            struct EngineCoord e = {0};
            e.x = thing->mappos.x.val - map_x_pos;
            e.z = map_y_pos - thing->mappos.y.val;
            e.y = 512 - map_z_pos;
            if (RendererIsGPUBackend())
            {
                if (undead_heart_guarded(thing)) heart_shield(thing,true);
                else seal_glow(thing);
            }
            else
                add_draw_status_box(thing, &e);
        }
        // Per thing code start
        /* endless: World Boss loot; the possessed creature itself in third-person Possession - but not while it is a
           swarm of bats: then there is no body to see, only the bats (creature_batform.c) */
        if ((((thing->rendering_flags & TRF_Invisible) == 0) || ((third_person_shown_thing != 0) && (thing->index == third_person_shown_thing)
              && (creature_batform_look(thing) != BatLook_Hidden)))
         && ((erc_active && iso_models && thing->class_id != TCls_Object) || !world_boss_loot_hidden(thing))
         && !dm_hidden_banner(thing) && !world_hand_predict_hidden(thing) && !possession_own_afterimage(thing)
         && !iso_water_sign(thing))
        {
            if (RendererIsGPUBackend())
            {
                if (thing_is_creature(thing) && creature_control_get_from_thing(thing)->death_aura_until)
                    heart_shield(thing,true);
                if (thing->class_id == TCls_Shot)
                {
                    /* Configuration can change between frames. Look up both IDs
                     * on the first visible shot of this frame only. */
                    if (!erc_active || (!iso_models && skip_forest <= 0) || shot_blast < 0)
                    {
                        shot_blast = get_id(shot_desc,"SHOT_NECROTIC_BLAST");
                        shot_ray = get_id(shot_desc,"SHOT_NECROTIC_RAY");
                    }
                    if (iso_models == 2) ++shot_tests;
                    if ((skip_forest == 2 || iso_models == 2) && (shot_blast != get_id(shot_desc,"SHOT_NECROTIC_BLAST") ||
                        shot_ray != get_id(shot_desc,"SHOT_NECROTIC_RAY")))
                        ERRORLOG("Shot lookup DIFFERENT");
                    if (thing->model == shot_blast || thing->model == shot_ray)
                    {
                        necrotic_trail(thing);
                        continue;
                    }
                }
            }
            do_map_who_for_thing(thing);
        }
        // Per thing code end
        k++;
        if (k > THINGS_COUNT)
        {
            ERRORLOG("Infinite loop detected when sweeping things list");
            struct Map* mapblk = get_map_block_at(thing->mappos.x.stl.num, thing->mappos.y.stl.num);
            break_mapwho_infinite_chain(mapblk);
            break;
        }
    }
}

static void draw_frontview_thing_on_element(struct Thing *thing, struct Map *map, struct Camera *cam)
{
    // The draw_frontview_thing_on_element() function is the FrontView equivalent of do_map_who_for_thing()
    struct ThingInterpolateResult interp = interpolate_thing(thing);

    int32_t cx;
    int32_t cy;
    int32_t cz;
    if ((undead_sealed(thing) || undead_heart_guarded(thing)) && is_free_space_in_poly_pool(1))
        create_status_box_element(thing, 0, 0, 0, 1);
    if (((thing->rendering_flags & TRF_Invisible) != 0) || world_boss_loot_hidden(thing) || dm_hidden_banner(thing) || world_hand_predict_hidden(thing)
        || creature_submerge_sign_in_water(thing))
        return;
    switch (thing->draw_class)
    {
    case ODC_Default: // Things
        convert_world_coord_to_front_view_screen_coord(&interp.mappos, cam, &cx, &cy, &cz);
        if (is_free_space_in_poly_pool(1))
        {
            int size_on_screen = thing->sprite_size * (int)((((int64_t)camera_zoom << 13) / 0x10000) / pixel_size) / 0x10000;
            add_thing_sprite_to_polypool(thing, cx, cy, cy, cz - 3 - (size_on_screen >> 1));
            if ((thing_is_creature(thing) || dm_heart_bar(thing) || objective_flower(thing) || (undead_eye(thing) && thing->health > 0)) && is_free_space_in_poly_pool(1))
            {
                create_status_box_element(thing, cx, cy, cy, 1);
            }
        }
        break;
    case ODC_RoomPrice: // Floating gold text when buying and selling
        convert_world_coord_to_front_view_screen_coord(&interp.mappos, cam, &cx, &cy, &cz);
        if (is_free_space_in_poly_pool(1))
        {
            add_number_to_polypool(cx, cy, thing->creature.gold_carried, 1);
        }
        break;
    case ODC_RoomStatusFlag: // Room Status flags
        // Hide status flags when full zoomed out, for atmospheric overview
        if (hud_scale == 0) {
            break;
        }

        RoomIndex flag_room_index = thing->lair.belongs_to;
        if (cursor_on_room(flag_room_index) == false && room_is_damaged(flag_room_index) == false && placing_same_room_type(flag_room_index) == false) {
            break;
        }

        convert_world_coord_to_front_view_screen_coord(&interp.mappos, cam, &cx, &cy, &cz);
        if (is_free_space_in_poly_pool(1))
        {
            if (get_gameturn() - thing->roomflag.last_turn_drawn == 1)
            {
                if (thing->roomflag.display_timer < 10) {
                    thing->roomflag.display_timer++;
                }
            } else {
                if (get_gameturn() - thing->roomflag.last_turn_drawn > 1) {
                    thing->roomflag.display_timer = 0;
                }
            }
            thing->roomflag.last_turn_drawn = get_gameturn();
            if (thing->roomflag.display_timer == 10)
            {
                add_room_flag_pole_to_polypool(cx, cy, thing->roomflag.room_idx, cz-3);
                if (is_free_space_in_poly_pool(1))
                {
                    add_room_flag_top_to_polypool(cx, cy, thing->roomflag.room_idx, 1);
                }
            }
        }
        break;
    case ODC_SpinningKey:
        convert_world_coord_to_front_view_screen_coord(&interp.mappos, cam, &cx, &cy, &cz);
        if (is_free_space_in_poly_pool(1))
        {
            add_spinning_key_to_polypool(thing, cx, cy, cy, cz - 3 - 4 * (camera_zoom >> 11));
        }
        break;
    default:
        break;
    }
    thing->last_turn_drawn = get_gameturn();
}

static void draw_frontview_things_on_element(struct Map *mapblk, struct Camera *cam)
{
    struct Thing *thing;
    long i;
    unsigned long k;
    k = 0;
    i = get_mapwho_thing_index(mapblk);
    while (i != 0)
    {
        thing = thing_get(i);
        TRACE_THING(thing);
        if (thing_is_invalid(thing))
        {
            ERRORLOG("Jump to invalid thing detected");
            break;
        }
        i = thing->next_on_mapblk;
        draw_frontview_thing_on_element(thing, mapblk, cam);
        k++;
        if (k > THINGS_COUNT)
        {
            ERRORLOG("Infinite loop detected when sweeping things list");
            break_mapwho_infinite_chain(mapblk);
            break;
        }
    }
}

void draw_frontview_engine(struct Camera *cam)
{
    long zoom_mem;
    struct PlayerInfo *player;
    TbGraphicsWindow grwnd;
    TbGraphicsWindow ewnd;
    unsigned char qdrant;
    long px;
    long py;
    long qx;
    long qy;
    long w;
    long h;
    long pos_x;
    long pos_y;
    MapSubtlCoord stl_x;
    MapSubtlCoord stl_y;
    long lim_x;
    long lim_y;
    long cam_x;
    long cam_y;
    long long zoom;
    long long lbbb;
    int32_t i;
    SYNCDBG(9,"Starting");
    player = get_my_player();
    if (cam->zoom > FRONTVIEW_CAMERA_ZOOM_MAX)
        cam->zoom = FRONTVIEW_CAMERA_ZOOM_MAX;
    calculate_hud_scale(cam);
    camera_zoom = scale_camera_zoom_to_screen(cam->zoom);
    frame_wibble_generate();
    zoom_mem = cam->zoom;//TODO [zoom] remove when all cam->zoom will be changed to camera_zoom
    cam->zoom = camera_zoom;//TODO [zoom] remove when all cam->zoom will be changed to camera_zoom
    cam_x = cam->mappos.x.val;
    cam_y = cam->mappos.y.val;
    pointer_x = (GetMouseX() - local_state.engine_window_x) / pixel_size;
    pointer_y = (GetMouseY() - local_state.engine_window_y) / pixel_size;
    LbScreenStoreGraphicsWindow(&grwnd);
    vault_frame();
    store_engine_window(&ewnd,pixel_size);
    LbScreenSetGraphicsWindow(ewnd.x, ewnd.y, ewnd.width, ewnd.height);
    WorldViewRenderer_BeginWorldPass(ewnd.width, ewnd.height, ewnd.x, ewnd.y);
    RendererSetGameViewport(ewnd.x, ewnd.y, ewnd.width, ewnd.height);
    clear_fast_bucket_list();
    store_engine_window(&ewnd,1);
    setup_engine_window(ewnd.x, ewnd.y, ewnd.width, ewnd.height);
    qdrant = ((unsigned int)(cam->rotation_angle_x + DEGREES_45) / DEGREES_90) & 0x03;
    zoom = camera_zoom >> 3;
    w = (ewnd.width << 16) / zoom >> 1;
    h = (ewnd.height << 16) / zoom >> 1;
    switch (qdrant)
    {
    case 0:
        px = ((cam_x - w) >> 8);
        py = ((cam_y - h) >> 8);
        lbbb = cam_x - (px << 8);
        qx = (ewnd.width << 7)  - ((zoom * lbbb) >> 8);
        lbbb = cam_y - (py << 8);
        qy = (ewnd.height << 7) - ((zoom * lbbb) >> 8);
        break;
    case 1:
        px = ((cam_x + h) >> 8);
        py = ((cam_y - w) >> 8);
        lbbb = cam_y - (py << 8);
        qx = (ewnd.width << 7)  - ((zoom * lbbb) >> 8);
        lbbb = (px << 8) - cam_x;
        qy = (ewnd.height << 7) - ((zoom * lbbb) >> 8);
        px--;
        break;
    case 2:
        px = ((cam_x + w) >> 8) + 1;
        py = ((cam_y + h) >> 8);
        lbbb = (px << 8) - cam_x;
        qx = (ewnd.width << 7)  - ((zoom * lbbb) >> 8);
        lbbb = (py << 8) - cam_y;
        qy = (ewnd.height << 7) - ((zoom * lbbb) >> 8);
        px--;
        py--;
        break;
    case 3:
        px = ((cam_x - h) >> 8);
        py = ((cam_y + w) >> 8) + 1;
        lbbb = (py << 8) - cam_y;
        qx = (ewnd.width << 7)  - ((zoom * lbbb) >> 8);
        lbbb = cam_x - (px << 8);
        qy = (ewnd.height << 7) - ((zoom * lbbb) >> 8);
        py--;
        break;
    default:
        ERRORLOG("Illegal quadrant, %d.",qdrant);
        LbScreenLoadGraphicsWindow(&grwnd);
        return;
    }

    update_frontview_pointed_block(zoom, qdrant, px, py, qx, qy);
    update_local_mouse_light();
    if (!game.lion_scene) world_migrate_cursor_box(); /* endless worlds: the 5x5 highlight of Move The Heart's placing */
    if (!game.lion_scene) world_reaper_cursor_box(); /* endless worlds: the Reaper's placing (green: he can be summoned there) */
    if (!game.lion_scene) world_debug_menu_cursor_box(); /* the debug menu's creature placer (cheats on) */
    if (!game.lion_scene && map_volume_box.visible && should_draw_cursor_box(get_displayed_user())) {
        if (world_migrate_armed()) {
            const struct MapVolumeBox heart = map_volume_box;
            struct MapVolumeBox portal;
            const TbBool show_portal = world_migrate_portal_box(&portal);
            create_frontview_map_volume_box(cam, ((zoom >> 8) & 0xFF), map_volume_box.color);
            if (show_portal) {
                map_volume_box = portal;
                create_frontview_map_volume_box(cam, ((zoom >> 8) & 0xFF), map_volume_box.color);
                map_volume_box = heart;
            }
        }
        else
            process_frontview_map_volume_box(cam, ((zoom >> 8) & 0xFF), player->id_number);
    }
    world_fill_draw_marks(0, 0, 0, 1, cam, ((zoom >> 8) & 0xFF)); /* endless worlds: the Fill room's marks */


    h = (8 * (zoom + 32 * ewnd.height) - qy) / zoom;
    w = (8 * (zoom + 32 * ewnd.height) - qy) / zoom;
    qy += zoom * h;
    px += x_step1[qdrant] * w;
    stl_x = x_step1[qdrant] * w + px;
    stl_y = y_step1[qdrant] * h + py;
    py += y_step1[qdrant] * h;
    lim_x = ewnd.width << 8;
    lim_y = -zoom - ABYSS_WALL_RENDER_HEIGHT * (zoom >> 1);
    SYNCDBG(19,"Range (%ld,%ld) to (%ld,%ld), quadrant %d",px,py,qx,qy,(int)qdrant);
    for (pos_x=qx; pos_x < lim_x; pos_x += zoom)
    {
        i = (ewnd.height << 8);
        // Initialize the stl_? which will be swept by second loop
        if (x_step1[qdrant] != 0)
          stl_x = px;
        else
          stl_y = py;
        for (pos_y=qy; pos_y > lim_y; pos_y -= zoom)
        {
            struct Map *mapblk;
            mapblk = get_map_block_at(stl_x, stl_y);
            if (!map_block_invalid(mapblk))
            {
                if (get_mapblk_column_index(mapblk) > 0)
                {
                    long rise=vv_moving && map_block_revealed(mapblk,my_player_number) ?
                        (long)(vault_raise(stl_x,stl_y)*zoom*2) : 0;
                    draw_element(mapblk, get_subtile_lightness(&game.lish,stl_x,stl_y), stl_x, stl_y, pos_x, pos_y-rise, zoom, qdrant, &i);
                }
                if ( subtile_revealed(stl_x, stl_y, player->id_number) )
                {
                    draw_frontview_things_on_element(mapblk, cam);
                }
            }
            stl_x -= x_step1[qdrant];
            stl_y -= y_step1[qdrant];
        }
        stl_x += x_step2[qdrant];
        stl_y += y_step2[qdrant];
    }

    water_map_frame(cam);   /* Endless Keeper: the water's glints stay on the water (WATER_EFFECTS) */
    queue_blood_fountains();
    WorldViewRenderer_DrawFrontView(cam);
    if (!game.lion_scene) vault_wires();
    LbScreenLoadGraphicsWindow(&grwnd);
    cam->zoom = zoom_mem;//TODO [zoom] remove when all cam->zoom will be changed to camera_zoom
    SYNCDBG(9,"Finished");
}

static void render_sprite_debug_id(struct Thing* thing, long scr_x, long scr_y)
{
    if (render_sprite_debug_level < 2)
    {
        if (thing->class_id != TCls_Creature)
            return;
    }
    ushort flg_mem = RendererGetDrawFlags();
    RendererSetDrawFlags(Lb_TEXT_ONE_COLOR);
    const struct TbSprite *spr = get_button_sprite(GBS_fontchars_number_dig0);
    long w = scale_ui_value(spr->SWidth);
    long h = scale_ui_value(spr->SHeight);

    long digit_counter, value = thing->index;

    // Count digits to be displayed
    int ndigits=0;
    for (digit_counter = value; digit_counter > 0; digit_counter /= 10)
        ndigits++;
    // Show the digits
    scr_y -= h;
    long pos_x = w * (ndigits - 1) / 2 + scr_x;
    for (digit_counter = value; digit_counter > 0; digit_counter /= 10)
    {
        spr = get_button_sprite((digit_counter%10) + GBS_fontchars_number_dig0);
        LbSpriteDrawScaled(pos_x, scr_y - h, spr, w, h);

        pos_x -= w;
    }
    RendererSetDrawFlags(flg_mem);
}

void render_set_sprite_debug(int level)
{
    render_sprite_debug_level = level;
    switch (level)
    {
        case 0:
            render_sprite_debug_fn = NULL;
            break;
        default:
            render_sprite_debug_fn = &render_sprite_debug_id;
    }
}
/******************************************************************************/
