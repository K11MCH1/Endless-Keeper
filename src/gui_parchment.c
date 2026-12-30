/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file gui_parchment.c
 *     The map parchment screen support functions.
 * @par Purpose:
 *     Functions to display and maintain Parchment view (map view) during
 *     the gameplay.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     23 May 2010 - 10 Jun 2010
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include <math.h>
#include "kfx_memory.h"
#include "kfx/renderer/RendererManager.h"
#include "gui_parchment.h"
#include "world_undead.h"

#include "globals.h"
#include "world_boss.h"
#include "bflib_basics.h"
#include "bflib_vidraw.h"
#include "vidmode.h"
#include "bflib_sprite.h"
#include "bflib_sprfnt.h"
#include "bflib_dernc.h"
#include "bflib_planar.h"
#include "bflib_datetm.h"
#include "custom_sprites.h"
#include "frontend.h"
#include "config.h"
#include "gui_boxmenu.h"
#include "gui_tooltips.h"
#include "gui_draw.h"
#include "kjm_input.h"
#include "engine_render.h"
#include "map_data.h"
#include "map_blocks.h"
#include "player_data.h"
#include "config_strings.h"
#include "config_campaigns.h"
#include "config_terrain.h"
#include "config_spritecolors.h"
#include "config_keeperfx.h"
#include "thing_data.h"
#include "thing_objects.h"
#include "creature_graphics.h"
#include "creature_states_hero.h"
#include "power_hand.h"
#include "game_legacy.h"
#include "room_list.h"
#include "frontmenu_ingame_tabs.h"
#include "vidfade.h"
#include "sprites.h"
#include "player_instances.h"
#include "local_camera.h"
#include "observer.h"

#include "keeperfx.hpp"
#include "world_stream.h"
#include "world_daynight.h"
#include "world_siegecamp.h"
#include "frontmenu_ingame_map.h"
#include "world_pages.h"
#include "world_stream.h"
#include "world_colours.h"
#include "roomspace_input.h"
#include "front_input.h"
#include "creature_battle.h"
#include "world_circles.h"
#include "world_migrate.h"
#include "world_dark.h"
#include "world_expedition.h"
#include "world_deathmatch.h"
#include "dm_lobby.h"
#include "world_gen.h"
#include "ui_safe_area.h"
#include "world_progress.h"
#include "world_alarm.h"
#include "front_simple.h"
#include "post_inc.h"

/** The full-screen map's view in slabs: the map, or in paged mode (chunked endless world, no fixed map size) a
 *  window-sized view. */
static MapSlabCoord parchment_tiles_x(void)
{
    return world_paged ? (MapSlabCoord)WORLD_WINDOW_SLABS : game.map_tiles_x;
}

static MapSlabCoord parchment_tiles_y(void)
{
    return world_paged ? (MapSlabCoord)WORLD_WINDOW_SLABS : game.map_tiles_y;
}

/* Endless world: the full-screen map's zoom levels, in pixels per slab on a 1080 pixel high screen (in proportion
 * on others). Local presentation only, kept while the game runs. */
static const unsigned char pmap_zoom_levels[] = {4, 5, 6, 8, 10, 12, 16, 20, 24, 32};
#define PMAP_ZOOM_DEFAULT 2
/* beyond the farthest (FULL_MAP_MAX_ZOOM over 100, 2026-12-11): levels -1, -2, ... in tenths of a pixel a slab */
static const unsigned char pmap_far_tenths[] = {36, 32, 28, 25, 22, 20};
#define PMAP_FAR_LEVELS ((int)(sizeof(pmap_far_tenths) / sizeof(pmap_far_tenths[0])))
static int pmap_zoom = PMAP_ZOOM_DEFAULT;
/* The unexplored world under the full-screen map: the dark brown of the old map's marble (palette index) */
#define PMAP_BACKGROUND 2

static long pmap_block_of(int level)
{
    const long tenths = (level >= 0) ? 10L * pmap_zoom_levels[min(level, (int)(sizeof(pmap_zoom_levels) - 1))]
        : (long)pmap_far_tenths[min(-level, PMAP_FAR_LEVELS) - 1];
    const long block = (tenths * RendererPhysicalHeight() + 5400) / 10800;
    const struct DmArena *a = dm_current_arena();
    if (a && level <= 0)
        return max(1L,min(block,min(RendererPhysicalWidth(),RendererPhysicalHeight()) / a->side));
    return max(block, 1L);
}

/** The farthest level FULL_MAP_MAX_ZOOM allows: 0 at 100, down to -PMAP_FAR_LEVELS (2 pixels a slab) at 200 */
static int pmap_min_level(void)
{
    int lo = 0;
    while ((lo > -PMAP_FAR_LEVELS) && ((long)pmap_far_tenths[-lo] * full_map_max_zoom >= 4000))
        lo--;
    return lo;
}
#define PMAP_LEVELS ((int)(sizeof(pmap_zoom_levels) / sizeof(pmap_zoom_levels[0])))
/* A touch pinch (2026-11-19, the user: the map's pinch zoom jittered, stepping between the levels): any whole number of
   pixels per slab from the smallest level to the largest; 0: the level's own size. The pinch's size between whole
   pixels is kept, so a slow pinch still gets there. */
static long pmap_free_block = 0;
static float pmap_pinch_block = 0.0f;
/* A zoom step glides there (2026-12-11, the user: the full map's zoom should be smooth), through every whole pixel size
   between, the world point under the pointer staying put; most of the way in a sixth of a second */
static float pmap_glide = 0.0f;   /* the pixels a slab shown while gliding; 0: as the level (or the pinch) says */
static long pmap_glide_x, pmap_glide_y;
static int64_t pmap_glide_ns;

static long pmap_target_block(void)
{
    return (pmap_free_block > 0) ? pmap_free_block : pmap_block_of(max(pmap_zoom, pmap_min_level()));
}

static long pmap_block_now(void)
{
    if (pmap_glide > 0.0f)
        return max(1L, (long)lroundf(pmap_glide));
    return pmap_target_block();
}

/******************************************************************************/
unsigned short engine_remap_texture_blocks(long stl_x, long stl_y, unsigned short tex_id);
/******************************************************************************/
int parchment_loaded;
unsigned char *hires_parchment;
static unsigned char *lores_parchment = NULL;
/******************************************************************************/
void load_parchment_file(void)
{
    if ( !parchment_loaded )
    {
      reload_parchment_file(RendererPhysicalWidth() >= 640);
    }
}

void reload_parchment_file(TbBool hires)
{
  char *fname;
  long result;
  if (hires)
  {
#ifdef SPRITE_FORMAT_V2
      fname = prepare_file_fmtpath(FGrp_StdData,"gmap-%d.raw",64);
#else
      fname = prepare_file_path(FGrp_StdData,"gmap64.raw");
#endif
      result = LbFileLoadAt(fname, hires_parchment);
  } else
  {
#ifdef SPRITE_FORMAT_V2
      fname = prepare_file_fmtpath(FGrp_StdData,"gmap-%d.raw",32);
#else
      fname = prepare_file_path(FGrp_StdData,"gmap32.raw");
#endif
      if (lores_parchment == NULL)
          lores_parchment = (unsigned char *)KfxAlloc(320*200);
      result = LbFileLoadAt(fname, lores_parchment);
  }
  // Only latch "loaded" on success -- LbFileLoadAt() already ERRORLOGs the
  // failure with the filename; leaving parchment_loaded at 0 lets the next
  // load_parchment_file() call (re-entering the map screen) retry, instead
  // of permanently serving whatever the buffer held before this call.
  if (result != -1)
      parchment_loaded = 1;
}

long get_parchment_background_area_rect(struct TbRect *bkgnd_area)
{
    int img_width;
    int img_height;
    if (RendererPhysicalWidth() < 640)
    {
        img_width = 320;
        img_height = 200;
    } else
    {
        img_width = 640;
        img_height = 480;
    }
    int rect_w = RendererPhysicalWidth();
    int rect_h = RendererPhysicalHeight();
    // Parchment bitmap scaling
    int units_per_px = max(16 * rect_w / img_width, 16 * rect_h / img_height);
    int units_per_px_max = min(16 * 7 * rect_w / (6 * img_width), 16 * 4 * rect_h / (3 * img_height));
    if (units_per_px > units_per_px_max)
        units_per_px = units_per_px_max;
    // The image width can't be larger than video resolution
    if (units_per_px < 1) {
        units_per_px = 1;
    }
    // Set rectangle coords
    bkgnd_area->left = (rect_w-units_per_px*img_width/16)/2;
    bkgnd_area->top = (rect_h-units_per_px*img_height/16)/2;
    if (bkgnd_area->top < 0) bkgnd_area->top = 0;
    bkgnd_area->right = bkgnd_area->left + units_per_px*img_width/16;
    bkgnd_area->bottom = bkgnd_area->top + units_per_px*img_height/16;
    if (bkgnd_area->bottom > rect_h) bkgnd_area->bottom = rect_h;
    return units_per_px;
}

long get_parchment_map_area_rect(struct TbRect *map_area)
{
    if (world_mode_active())
    {
        /* Endless world: the map fills the screen; the block size is the zoom */
        map_area->left = 0;
        map_area->top = 0;
        map_area->right = RendererPhysicalWidth();
        map_area->bottom = RendererPhysicalHeight();
        const long block = pmap_block_now();
        const struct DmArena *a = dm_current_arena();
        if (a) {
            const long span = a->side * block;
            if (map_area->right > span) {
                map_area->left = (map_area->right-span)/2;
                map_area->right = map_area->left + span;
            }
            if (map_area->bottom > span) {
                map_area->top = (map_area->bottom-span)/2;
                map_area->bottom = map_area->top + span;
            }
        }
        return block;
    }
    struct TbRect bkgnd_area;
    get_parchment_background_area_rect(&bkgnd_area);
    long bkgnd_width = bkgnd_area.right - bkgnd_area.left;
    long bkgnd_height = bkgnd_area.bottom - bkgnd_area.top;
    long block_size = min((bkgnd_width - bkgnd_width / 3) / parchment_tiles_x(), (bkgnd_height - bkgnd_height / 8) / parchment_tiles_y());
    if (block_size < 1) block_size = 1;
    map_area->left = bkgnd_area.left + (bkgnd_width - block_size*parchment_tiles_x()) / 2;
    map_area->top = bkgnd_area.top + 3 * (bkgnd_height - block_size*parchment_tiles_y()) / 4;
    map_area->right = map_area->left + block_size*parchment_tiles_x();
    map_area->bottom = map_area->top + block_size*parchment_tiles_y();
    return block_size;
}

/* Endless world: the engine subtile under a point of the full-screen map */
static void pmap_point_to_subtile(long screen_x, long screen_y, MapSubtlCoord *stl_x, MapSubtlCoord *stl_y)
{
    struct TbRect area;
    const long block = get_parchment_map_area_rect(&area);
    MapSlabCoord view_x, view_y;
    long off_x, off_y;
    world_parchment_view(area.right - area.left, area.bottom - area.top, block, &view_x, &view_y, &off_x, &off_y);
    *stl_x = STL_PER_SLB * view_x + (MapSubtlCoord)((screen_x - area.left + off_x) * STL_PER_SLB / block);
    *stl_y = STL_PER_SLB * view_y + (MapSubtlCoord)((screen_y - area.top + off_y) * STL_PER_SLB / block);
}

TbBool point_to_overhead_map(const struct Camera *camera, const long screen_x, const long screen_y, int32_t *map_x, int32_t *map_y)
{
    // Sizes of the parchment map on which we are
    struct TbRect map_area;
    long block_size = get_parchment_map_area_rect(&map_area);
    // Check if we're within coordinates with the screen position
    *map_x = 0;
    *map_y = 0;
    if ((screen_x >= map_area.left) && (screen_x < map_area.right)
      && (screen_y >= map_area.top) && (screen_y < map_area.bottom))
    {
        *map_x = COORD_PER_STL * STL_PER_SLB * (screen_x-map_area.left) / block_size + COORD_PER_STL/2;
        *map_y = COORD_PER_STL * STL_PER_SLB * (screen_y-map_area.top)  / block_size + COORD_PER_STL/2;
        if (world_mode_active())
        {
            MapSubtlCoord stl_x, stl_y;
            pmap_point_to_subtile(screen_x, screen_y, &stl_x, &stl_y);
            *map_x = COORD_PER_STL * stl_x + COORD_PER_STL/2;
            *map_y = COORD_PER_STL * stl_y + COORD_PER_STL/2;
        }
        return ((*map_x >= 0) && (*map_x < (game.map_subtiles_x+1)<<8) && (*map_y >= 0) && (*map_y < (game.map_subtiles_y+1)<<8));
    }
    return false;
}

/** Endless world: the subtile under a point of the full-screen map, also beyond the loaded window (then
 *  outside 0..map_subtiles). False when the point is not on the map. */
TbBool parchment_point_to_subtile(const long screen_x, const long screen_y, MapSubtlCoord *stl_x, MapSubtlCoord *stl_y)
{
    struct TbRect map_area;
    long block_size = get_parchment_map_area_rect(&map_area);
    if ((screen_x < map_area.left) || (screen_x >= map_area.right) || (screen_y < map_area.top) || (screen_y >= map_area.bottom))
        return false;
    if (world_mode_active())
    {
        pmap_point_to_subtile(screen_x, screen_y, stl_x, stl_y);
        return true;
    }
    *stl_x = STL_PER_SLB * ((screen_x - map_area.left) / block_size) + 1;
    *stl_y = STL_PER_SLB * ((screen_y - map_area.top) / block_size) + 1;
    return true;
}

/* Endless world: the drag of the full-screen map (local presentation only) */
static struct {
    TbBool active;          /* the left button went down on the map */
    TbBool dragging;        /* it has moved further than a click may */
    long start_x, start_y;  /* where it went down (or where it was when the zoom changed) */
    long block;             /* the zoom since then */
    int64_t moved_x, moved_y; /* 1/256 slabs the view has scrolled since then */
} pdrag;

TbBool parchment_drag(enum ParchmentDrag what, long screen_x, long screen_y)
{
    struct TbRect map_area;
    const long block_size = get_parchment_map_area_rect(&map_area);
    if (what == PDrag_Press)
    {
        pdrag.active = (screen_x >= map_area.left) && (screen_x < map_area.right) &&
            (screen_y >= map_area.top) && (screen_y < map_area.bottom);
        pdrag.dragging = false;
        pdrag.start_x = screen_x;
        pdrag.start_y = screen_y;
        pdrag.block = block_size;
        pdrag.moved_x = 0;
        pdrag.moved_y = 0;
        return false;
    }
    if (what == PDrag_Release)
    {
        const TbBool was_drag = pdrag.active && pdrag.dragging;
        pdrag.active = false;
        pdrag.dragging = false;
        return was_drag;
    }
    if (!pdrag.active)
        return false;
    if (pdrag.block != block_size)
    {
        /* zoomed while dragging: go on from here */
        pdrag.start_x = screen_x;
        pdrag.start_y = screen_y;
        pdrag.block = block_size;
        pdrag.moved_x = 0;
        pdrag.moved_y = 0;
    }
    /* the content follows the mouse, pixel for pixel: moving it right shows what lies further left */
    const long dx = pdrag.start_x - screen_x;
    const long dy = pdrag.start_y - screen_y;
    const long slack = max(3L, (long)(6 * units_per_pixel / 16)); /* a click may wobble this far */
    if (!pdrag.dragging && ((dx > slack) || (dx < -slack) || (dy > slack) || (dy < -slack)))
        pdrag.dragging = true;
    if (pdrag.dragging)
    {
        const int64_t tx = (int64_t)dx * 256 / block_size;
        const int64_t ty = (int64_t)dy * 256 / block_size;
        if ((tx != pdrag.moved_x) || (ty != pdrag.moved_y))
            world_parchment_scroll_fine(tx - pdrag.moved_x, ty - pdrag.moved_y);
        pdrag.moved_x = tx;
        pdrag.moved_y = ty;
    }
    return pdrag.dragging;
}

void parchment_zoom(int dir, long screen_x, long screen_y)
{
    if (!world_mode_active())
        return;
    const long old_block = pmap_target_block(); /* (where a glide under way is going: quick steps add up) */
    const int lo = pmap_min_level();
    int level = max(pmap_zoom, lo);
    long new_block;
    if (pmap_free_block > 0)
    {
        /* after a pinch: the next level beyond its size */
        level = (dir > 0) ? lo - 1 : PMAP_LEVELS;
        while (true)
        {
            level += (dir > 0) ? 1 : -1;
            if ((level < lo) || (level >= PMAP_LEVELS))
                return;
            new_block = pmap_block_of(level);
            if ((dir > 0) ? (new_block > old_block) : (new_block < old_block))
                break;
        }
    } else
    do
    {
        /* the next level that changes the size (small screens round some of them to the same) */
        level += (dir > 0) ? 1 : -1;
        if ((level < lo) || (level >= PMAP_LEVELS))
            return;
        new_block = pmap_block_of(level);
    } while (new_block == old_block);
    /* the shown size glides there (pmap_glide_tick), the world point under the given screen point staying there */
    if (pmap_glide <= 0.0f)
    {
        pmap_glide = (float)pmap_block_now();
        pmap_glide_ns = get_time_tick_ns();
    }
    pmap_glide_x = screen_x;
    pmap_glide_y = screen_y;
    pmap_zoom = level;
    pmap_free_block = 0;
}

/** The view scrolled so that the world point at a screen point stays there as the pixels a slab change */
static void pmap_keep_point(long screen_x, long screen_y, long old_block, long new_block)
{
    struct TbRect area;
    get_parchment_map_area_rect(&area);
    const int64_t rx = screen_x - (area.left + area.right) / 2;
    const int64_t ry = screen_y - (area.top + area.bottom) / 2;
    const int64_t dx = rx * 256 / old_block - rx * 256 / new_block;
    const int64_t dy = ry * 256 / old_block - ry * 256 / new_block;
    if ((dx != 0) || (dy != 0))
        world_parchment_scroll_fine(dx, dy);
}

/** Each frame of the full map: a glide's next step */
static void pmap_glide_tick(void)
{
    if (pmap_glide <= 0.0f)
        return;
    const int64_t now = get_time_tick_ns();
    const float dt = (float)(now - pmap_glide_ns) / 1e9f;
    pmap_glide_ns = now;
    const long old_shown = pmap_block_now();
    const float target = (float)pmap_target_block();
    if ((dt > 0.5f) || (target <= 0.0f))
    {
        pmap_glide = 0.0f; /* (the map was shut meanwhile) */
        return;
    }
    /* in proportion, as quick at every size: 90 percent of the way in about 0.16 seconds */
    const float k = 1.0f - expf(-max(dt, 0.0f) / 0.07f);
    pmap_glide = expf(logf(pmap_glide) + (logf(target) - logf(pmap_glide)) * k);
    if (fabsf(pmap_glide - target) < 0.3f)
        pmap_glide = 0.0f;
    const long new_shown = pmap_block_now();
    if (new_shown != old_shown)
        pmap_keep_point(pmap_glide_x, pmap_glide_y, old_shown, new_shown);
}

void parchment_pinch(float log_scale, long screen_x, long screen_y)
{
    if (!world_mode_active())
        return;
    if (pmap_glide > 0.0f)
        pmap_glide = 0.0f; /* (a pinch takes over from a glide where it was going) */
    struct TbRect area;
    const long old_block = get_parchment_map_area_rect(&area);
    const float lo = (float)pmap_block_of(pmap_min_level());
    const float hi = (float)pmap_block_of(PMAP_LEVELS - 1);
    if ((pmap_pinch_block <= 0.0f) || (lroundf(pmap_pinch_block) != old_block))
        pmap_pinch_block = (float)old_block; /* something else zoomed meanwhile */
    pmap_pinch_block *= expf(log_scale);
    if (pmap_pinch_block < lo)
        pmap_pinch_block = lo;
    if (pmap_pinch_block > hi)
        pmap_pinch_block = hi;
    const long new_block = max(1L, (long)lroundf(pmap_pinch_block));
    if (new_block == old_block)
        return;
    /* the world point under the fingers stays there */
    const int64_t rx = screen_x - (area.left + area.right) / 2;
    const int64_t ry = screen_y - (area.top + area.bottom) / 2;
    const int64_t dx = rx * 256 / old_block - rx * 256 / new_block;
    const int64_t dy = ry * 256 / old_block - ry * 256 / new_block;
    if ((dx != 0) || (dy != 0))
        world_parchment_scroll_fine(dx, dy);
    pmap_free_block = new_block;
    /* the nearest level: what the keys and the magnifier go by */
    int best = pmap_min_level();
    for (int i = best + 1; i < PMAP_LEVELS; i++)
        if (labs(pmap_block_of(i) - new_block) < labs(pmap_block_of(best) - new_block))
            best = i;
    pmap_zoom = best;
}

long parchment_zoom_block(void)
{
    return pmap_block_now();
}

/* Endless world: a short note over the full-screen map (which battle it shows) */
static char pmap_note[128];
static int64_t pmap_note_until;

static void pmap_set_note(const char *text)
{
    snprintf(pmap_note, sizeof(pmap_note), "%s", text);
    pmap_note_until = get_time_tick_ns() + 2500000000LL;
}

void parchment_cycle_battles(int dir)
{
    static BattleIndex shown = 0;
    if (!world_mode_active())
        return;
    const PlayerNumber plyr_idx = my_player_number;
    const BattleIndex battle_id = (dir < 0) ? find_previous_battle_of_mine(plyr_idx, shown) : find_next_battle_of_mine(plyr_idx, shown);
    if ((battle_id <= 0) || !creature_battle_exists(battle_id))
    {
        shown = 0;
        pmap_set_note(world_text("No battles right now"));
        return;
    }
    shown = battle_id;
    const struct CreatureBattle *battle = creature_battle_get(battle_id);
    const struct Thing *thing = thing_get(battle->first_creatr);
    if (thing_exists(thing))
        world_parchment_glide_to_subtile(thing->mappos.x.stl.num, thing->mappos.y.stl.num);
    /* which one of how many (in the order find_next_battle_of_mine goes: by index) */
    int number = 0;
    int total = 0;
    for (BattleIndex i = 1; i < BATTLES_COUNT; i++)
    {
        if (!creature_battle_exists(i) || (find_next_battle_of_mine(plyr_idx, i - 1) != i))
            continue;
        total++;
        if (i == battle_id)
            number = total;
    }
    char text[128];
    snprintf(text, sizeof(text), world_text("Battle %d of %d"), number, total);
    pmap_set_note(text);
    SYNCLOG("World map: battle %d (%d of %d)", (int)battle_id, number, total);
}

/* Endless world: the full-screen map moves every frame by the time that passed (smoothly, not a step per game
 * turn): the drag, the move keys, the mouse at the screen's edge, and a glide to a battle. */
static void parchment_world_frame(void)
{
    static int64_t last_ns = 0;
    static float carry_x = 0.0f;
    static float carry_y = 0.0f;
    const int64_t now = get_time_tick_ns();
    float seconds = (last_ns != 0) ? (float)(now - last_ns) / 1000000000.0f : 0.0f;
    last_ns = now;
    if ((seconds < 0.0f) || (seconds > 0.25f))
    {
        /* the map was just opened (or the game stalled): nothing carries over */
        seconds = 0.0f;
        pdrag.active = false;
        pdrag.dragging = false;
    }
    else if (seconds > 0.05f)
        seconds = 0.05f;
    struct TbRect area;
    const long block = get_parchment_map_area_rect(&area);
    if (lbDisplay.MLeftButton)
        parchment_drag(PDrag_Move, GetMouseX() / pixel_size, GetMouseY() / pixel_size);
    int dir_x = 0;
    int dir_y = 0;
    TbBool fast = false;
    get_world_map_scroll(&dir_x, &dir_y, &fast);
    if ((dir_x != 0) || (dir_y != 0))
    {
        /* 0.6 screen heights a second, 1.5 with the speed key, whatever the zoom */
        const float pixels = (float)(area.bottom - area.top) * (fast ? 1.5f : 0.6f) * seconds;
        const float fine = pixels * 256.0f / (float)block;
        carry_x += fine * (float)dir_x;
        carry_y += fine * (float)dir_y;
        const int64_t step_x = (int64_t)carry_x;
        const int64_t step_y = (int64_t)carry_y;
        carry_x -= (float)step_x;
        carry_y -= (float)step_y;
        if ((step_x != 0) || (step_y != 0))
            world_parchment_scroll_fine(step_x, step_y);
    }
    else
    {
        carry_x = 0.0f;
        carry_y = 0.0f;
    }
    world_parchment_glide(seconds);
    {
        /* a keeper at a World Boss fight: whatever the drag, the keys or a glide did, the map is back on the arena
           before it is drawn; only the zoom works. (The drag is still followed above, so that letting go of one is
           not taken for a click, which would shut the map and move the camera.) */
        int64_t arena_x, arena_y;
        if (world_boss_map_locked(&arena_x, &arena_y))
            world_parchment_centre_on(arena_x, arena_y);
    }
}

TbBool parchment_copy_background_at(const struct TbRect *bkgnd_area, int units_per_px)
{
    int img_width;
    int img_height;
    unsigned char *srcbuf;
    unsigned char shift;
    if (RendererPhysicalWidth() < 640)
    {
        img_width = 320;
        img_height = 200;
        srcbuf = lores_parchment;
        shift = 5;
    } else
    {
        img_width = 640;
        img_height = 480;
        srcbuf = hires_parchment;
        shift = 4;
    }
    // Only 8bpp supported for now
    if (LbGraphicsScreenBPP() != 8)
    {
        WARNLOG("Parchment background/candles skipped -- screen is %dbpp, not 8", (int)LbGraphicsScreenBPP());
        return false;
    }
    if (srcbuf == NULL)
    {
        WARNLOG("Parchment background skipped -- source buffer not loaded (parchment_loaded=%d)", parchment_loaded);
        return false;
    }
    // Do the drawing
    struct RendererPresentImageDesc d = {0};
    d.format  = PRESENT_FORMAT_INDEXED8;
    d.palette = PRESENT_PALETTE_GAME;
    d.kind    = PRESENT_KIND_OPAQUE;
    d.dst_w = img_width*units_per_px/16; d.dst_h = img_height*units_per_px/16;
    d.dst_x = bkgnd_area->left;          d.dst_y = bkgnd_area->top;
    d.src   = srcbuf; d.src_w = img_width; d.src_h = img_height;
    RendererPresentImage(&d);
    // Burning candle flames
    const struct TbSprite* spr = get_button_sprite(GBS_parchment_map_screen_flame_1 + (get_gameturn() & 3));
    UIRenderer_SubmitScaledSprite(bkgnd_area->left+(36*units_per_px/(pixel_size << shift)),(bkgnd_area->top+0*units_per_px/(16*pixel_size)), spr->SWidth*units_per_px/16, spr->SHeight*units_per_px/16, spr, 0);
    spr = get_button_sprite(GBS_parchment_map_screen_flame_5+(get_gameturn() & 3));
    UIRenderer_SubmitScaledSprite(bkgnd_area->left+(574*units_per_px/(pixel_size << shift)),(bkgnd_area->top+0*units_per_px/(16*pixel_size)), spr->SWidth*units_per_px/16, spr->SHeight*units_per_px/16, spr, 0);
    return true;
}

/**
 * Draws parchment view background, used for in-game level map screen.
 */
void draw_map_parchment(void)
{
    // Get background area rectangle
    struct TbRect bkgnd_area;
    int units_per_px = get_parchment_background_area_rect(&bkgnd_area);
    // Draw it
    parchment_copy_background_at(&bkgnd_area, units_per_px);
    SYNCDBG(9,"Done");
}

enum OverheadMapStyle {
    OMapSt_Lava = 146, OMapSt_Water = 85,
    OMapSt_Unchanged = 256,
    OMapSt_Tagged,
    OMapSt_TaggedGems,
    OMapSt_Gold,
    OMapSt_Gems,
    OMapSt_Wall,
    OMapSt_Abyss,
};

static TbPixel get_player_path_colour(unsigned short owner)
{
  return world_display_path_colour(owner % PLAYERS_COUNT);
}

/* Endless world: the overlays (creatures, room icons, traps...) are drawn against a map area moved by the
 * scroll offset; whatever falls outside the visible map area is left out. */
static struct TbRect parchment_clip;
static TbBool parchment_clip_on;

/* A creature's dot: on the zoomed-in full-screen map as big as the subtile it stands on */
static void draw_overhead_creature_dot(long pos_x, long pos_y, long block_size, TbPixel col)
{
    const long sub = block_size / STL_PER_SLB;
    if (parchment_clip_on && (sub > 2))
    {
        UIRenderer_SubmitSolidBox(pos_x, pos_y, sub, sub, col);
        return;
    }
    short pixel_end = get_pixels_scaled_and_zoomed(TWO_PIXELS);
    for (int p = 0; p < pixel_end; p++)
    {
        UIRenderer_SubmitSolidBox(pos_x + draw_square[p].delta_x, pos_y + draw_square[p].delta_y, 1, 1, col);
    }
}

static TbBool parchment_point_hidden(int x, int y)
{
    if (parchment_clip_on && ((x < parchment_clip.left) || (x >= parchment_clip.right)
        || (y < parchment_clip.top) || (y >= parchment_clip.bottom)))
        return true;
    return RendererPointInZoomBoxScreenRect(x, y);
}

/* changes: set when the style can change from turn to turn by itself (a dig mark's blink, a room's or a door's highlight,
   neutral rooms' flashing); may be NULL */
static int get_overhead_mapblock_style(const struct Map* mapblk, const struct SlabMap* slb, MapSlabCoord slb_x, MapSlabCoord slb_y, PlayerNumber plyr_idx, int gui_frame, TbPixel neutral_colour, TbBool *changes)
{
    PlayerNumber owner = slb->owner;
    const unsigned char mark_flags = dig_marks_display_flags(slab_subtile_center(slb_x), slab_subtile_center(slb_y), mapblk->flags); /* a thin client's own dig marks */
    if ((changes != NULL) && (((mark_flags & (SlbAtFlg_Unexplored | SlbAtFlg_TaggedValuable)) != 0) ||
        ((mapblk->flags & (SlbAtFlg_IsRoom | SlbAtFlg_IsDoor)) != 0)))
        *changes = true;
    if ((((mark_flags & SlbAtFlg_Unexplored) != 0) || ((mark_flags & SlbAtFlg_TaggedValuable) != 0)) && (gui_frame >= 4)) {
        if (slb->kind == SlbT_GEMS) {
            return OMapSt_TaggedGems;
        }
        return OMapSt_Tagged;
    }
    if (!map_block_revealed(mapblk, plyr_idx)) {
        return OMapSt_Unchanged;
    }
    if ((slb->kind == SlbT_GOLD) || (slb->kind == SlbT_DENSEGOLD)) {
        return OMapSt_Gold;
    }
    if (slb->kind == SlbT_GEMS) {
        return OMapSt_Gems;
    }
    if ((mapblk->flags & SlbAtFlg_IsRoom) != 0) {
        struct Room* room = room_get(slb->room_index);
        if (((gui_frame & 1) != 0) && (room->kind == gui_room_type_highlighted)) {
            return player_highlight_colours[owner];
        }
        unsigned char color_idx = world_display_colour(owner);
        if (color_idx == PLAYER_NEUTRAL) {
            return neutral_colour;
        }
        return world_display_palette_colour(owner);
    }
    if (slb->kind == SlbT_ROCK) {
        return 0;
    }
    if (slb->kind == SlbT_ROCK_FLOOR) {
        return pixmap.ghost[3];
    }
    if (subtile_has_abyss_on_top(slab_subtile_center(slb_x), slab_subtile_center(slb_y))) {
        return OMapSt_Abyss;
    }
    if ((mapblk->flags & SlbAtFlg_Filled) != 0) {
        return OMapSt_Wall;
    }
    if ((mapblk->flags & SlbAtFlg_IsDoor) != 0) {
        struct Thing* thing = get_door_for_position(slab_subtile_center(slb_x), slab_subtile_center(slb_y));
        if (thing_is_invalid(thing)) {
            return 60;
        }
        if (((gui_frame & 1) != 0) && (thing->model == gui_door_type_highlighted)) {
            return player_highlight_colours[owner];
        }
        if (door_is_hidden_to_player(thing, plyr_idx)) {
            return OMapSt_Wall;
        }
        if (thing->door.is_locked) {
            return 79;
        }
        return 60;
    }
    if ((mapblk->flags & SlbAtFlg_Blocking) != 0) {
        return OMapSt_Unchanged;
    }
    if (slb->kind == SlbT_LAVA) {
        return OMapSt_Lava;
    }
    if (slb->kind == SlbT_WATER) {
        return OMapSt_Water;
    }
    if (slb->kind == SlbT_PURPLE) {
        return 255;
    }
    return get_player_path_colour(owner);
}

/** Seeds an overhead-map scratch buffer with the parchment background it
 *  will be composited over, sampled 1:1 with map_area's screen pixels. Lets
 *  the ghost-remap styles below tint real backing pixels instead of the
 *  live framebuffer (absent under GL), and unrevealed tiles need no special
 *  case -- they're simply never overwritten. */
static void fill_overhead_scratch_with_parchment_background(unsigned char* omap_scratch, int map_w, int map_h,
    const struct TbRect *map_area)
{
    struct TbRect bkgnd_area;
    int bg_units_per_px = get_parchment_background_area_rect(&bkgnd_area);
    int img_width, img_height;
    const unsigned char* srcbuf;
    if (RendererPhysicalWidth() < 640) {
        img_width = 320; img_height = 200; srcbuf = lores_parchment;
    } else {
        img_width = 640; img_height = 480; srcbuf = hires_parchment;
    }
    if (srcbuf == NULL) {
        memset(omap_scratch, 0, (size_t)map_w * (size_t)map_h);
        return;
    }
    long base_rel_x = map_area->left - bkgnd_area.left;
    long base_rel_y = map_area->top - bkgnd_area.top;
    for (int y = 0; y < map_h; y++) {
        long src_y = (base_rel_y + y) * 16 / bg_units_per_px;
        if (src_y < 0) src_y = 0;
        if (src_y >= img_height) src_y = img_height - 1;
        const unsigned char* srcrow = &srcbuf[src_y * img_width];
        unsigned char* dstrow = &omap_scratch[y * map_w];
        for (int x = 0; x < map_w; x++) {
            long src_x = (base_rel_x + x) * 16 / bg_units_per_px;
            if (src_x < 0) src_x = 0;
            if (src_x >= img_width) src_x = img_width - 1;
            dstrow[x] = srcrow[src_x];
        }
    }
}

static int get_overhead_world_style(MapSlabCoord slb_x, MapSlabCoord slb_y, PlayerNumber plyr_idx, int gui_frame, TbPixel neutral_colour, TbBool *changes)
{
    /* the live map where it is loaded (the window inside its rock frame, or any loaded page); memory elsewhere */
    const TbBool live = world_paged ? (wp_page_of_slab(slb_x, slb_y) != NULL)
        : ((slb_x >= 1) && (slb_y >= 1) && (slb_x < game.map_tiles_x - 1) && (slb_y < game.map_tiles_y - 1));
    if (live)
    {
        const struct Map* mapblk = get_map_block_at(slab_subtile_center(slb_x), slab_subtile_center(slb_y));
        const struct SlabMap* slb = get_slabmap_block(slb_x, slb_y);
        return get_overhead_mapblock_style(mapblk, slb, slb_x, slb_y, plyr_idx, gui_frame, neutral_colour, changes);
    }
    PlayerNumber owner;
    unsigned short code = world_minimap_code(slab_subtile_center(slb_x), slab_subtile_center(slb_y));
    const TbPixel remembered = panel_remembered_colour(code);
    if (remembered) return remembered;
    switch (panel_code_class(code, &owner))
    {
    case PCC_Wall: return OMapSt_Wall;
    case PCC_Rock: return 0;
    case PCC_Gold: return OMapSt_Gold;
    case PCC_Gems: return OMapSt_Gems;
    case PCC_Lava: return OMapSt_Lava;
    case PCC_Water: return OMapSt_Water;
    case PCC_Purple: return 255;
    case PCC_RockFloor: return pixmap.ghost[3];
    case PCC_Abyss: return OMapSt_Abyss;
    case PCC_Door: return 60;
    case PCC_DoorLocked: return 79;
    case PCC_Path: return get_player_path_colour(owner);
    case PCC_Room:
    {
        unsigned char color_idx = world_display_colour(owner);
        if (color_idx == PLAYER_NEUTRAL)
        {
            if (changes != NULL)
                *changes = true;
            return neutral_colour;
        }
        return world_display_palette_colour(owner);
    }
    default:
        return OMapSt_Unchanged;
    }
}

/** Draws one row of slabs (their styles) into an overhead-map scratch buffer of the given pitch. */
static void draw_overhead_style_row(unsigned char* dstrow, int map_w, const int* styles, MapSlabCoord count, long block_size)
{
    unsigned char* dstblock = dstrow;
    for (MapSlabCoord slb_x = 0; slb_x < count;) {
        int style = styles[slb_x];
        MapSlabCoord run = 1;
        while ((slb_x + run < count) && (styles[slb_x + run] == style)) {
            run++;
        }
        int32_t run_width = run * block_size;
        if (style == OMapSt_Unchanged) {
            slb_x += run;
            dstblock += run_width;
            continue;
        }
        // ghost_table_blend()'s table_offset for each style, or -1 for a
        // literal colour write -- same table/formula the minimap uses
        // (vidmode.h) for the identical categories. Abyss uses its own
        // direct 256-entry LUT (pixmap.map_abyss) instead, since it isn't
        // an offset into pixmap.ghost.
        int table_offset = -1;
        int shift = 0;
        int add = 0;
        const unsigned char* abyss_remap = NULL;
        if (style == OMapSt_Tagged || style == OMapSt_TaggedGems) {
            table_offset = 0x1A00;
            if (style == OMapSt_TaggedGems) {
                add = 2;
            }
        } else if (style == OMapSt_Gold) {
            table_offset = 0x8C00;
        } else if (style == OMapSt_Gems) {
            table_offset = 0;
            shift = 6;
            add = 102;
        } else if (style == OMapSt_Wall) {
            table_offset = 0x1000;
        } else if (style == OMapSt_Abyss) {
            abyss_remap = pixmap.map_abyss;
        }
        unsigned char* dstline = dstblock;
        for (int32_t y = 0; y < block_size; y++) {
            if (abyss_remap != NULL) {
                for (int32_t x = 0; x < run_width; x++) {
                    dstline[x] = abyss_remap[dstline[x]];
                }
            } else if (table_offset < 0) {
                if (run_width >= 16) {
                    memset(dstline, style, run_width);
                } else {
                    volatile unsigned char* dstpixel = dstline;
                    for (int32_t x = 0; x < run_width; x++) {
                        dstpixel[x] = style;
                    }
                }
            } else {
                for (int32_t x = 0; x < run_width; x++) {
                    dstline[x] = ghost_table_blend(dstline[x], table_offset, shift, add);
                }
            }
            dstline += map_w;
        }
        slb_x += run;
        dstblock += run_width;
    }
}

/* A fully explored opening board, before any units move. Resolve every
 * terrain style against the real Full Map background and blend tables once.
 * Freeze neutral rooms on one frame of their normal four-colour cycle. */
void parchment_dm_preview(const struct DmArena *arena, unsigned char *pixels)
{
    const struct DmBoard *b = &dm_room.board;
    const int count = dm_room.roster.count;
    const TbBool reveal = !(dm_room.map_locks & DmLockReveal) && dm_resources_shown(&dm_room.rules);
    const int styles[WgS_COUNT] = {
        [WgS_Rock] = 0, [WgS_Earth] = OMapSt_Wall, [WgS_Wall] = OMapSt_Wall,
        [WgS_Gold] = reveal ? OMapSt_Gold : OMapSt_Wall,
        [WgS_DenseGold] = reveal ? OMapSt_Gold : OMapSt_Wall,
        [WgS_Gems] = reveal ? OMapSt_Gems : OMapSt_Wall,
        [WgS_Portal] = reveal ? player_room_colours[2] : OMapSt_Wall,
        [WgS_Path] = player_path_colours[PLAYER_NEUTRAL],
        [WgS_DoorWood] = player_path_colours[PLAYER_GOOD],
        [WgS_DoorBrace] = player_path_colours[PLAYER_GOOD],
        [WgS_Library] = player_room_colours[PLAYER_GOOD],
        [WgS_Training] = player_room_colours[PLAYER_GOOD],
        [WgS_Ice] = player_path_colours[PLAYER_NEUTRAL],
        [WgS_LavaBridge] = player_path_colours[PLAYER_NEUTRAL],
        [WgS_Lava] = OMapSt_Lava, [WgS_Water] = OMapSt_Water,
    };
    unsigned char ink[WgS_COUNT];
    memset(ink,PMAP_BACKGROUND,sizeof(ink));
    draw_overhead_style_row(ink,WgS_COUNT,styles,WgS_COUNT,1);
    wg_dm_preview(b,arena,count,pixels);
    /* Only the generator decides which slabs are a Heart or claimed.
     * Index each occupied chunk by its position in the unpadded grid. */
    unsigned char seats[DmMaxSide/WG_CHUNK][DmMaxSide/WG_CHUNK] = {{0}};
    for (int i = 0; i < count; ++i) {
        const int cx = arena->seats[i].cx + (-arena->left-DmHome-b->inset)/WG_CHUNK;
        const int cy = arena->seats[i].cy + (-arena->top-DmHome-b->inset)/WG_CHUNK;
        seats[cy][cx] = i;
    }
    for (int i = 0; i < b->side*b->side; ++i) {
        const int slab = pixels[i];
        if (slab == WgS_Heart || slab == WgS_Claimed) {
            const int cx = (i%b->side-b->inset)/WG_CHUNK, cy = (i/b->side-b->inset)/WG_CHUNK;
            pixels[i] = dm_seat_palette(seats[cy][cx],slab == WgS_Claimed);
        } else pixels[i] = ink[slab];
    }
}

void draw_overhead_map(const struct TbRect *map_area, long block_size, PlayerNumber plyr_idx)
{
    int map_w = (int)(map_area->right - map_area->left);
    int map_h = (int)(map_area->bottom - map_area->top);
    if ((map_w <= 0) || (map_h <= 0))
        return;
    unsigned char* omap_scratch = (unsigned char*)KfxAlloc((size_t)map_w * (size_t)map_h);
    if (omap_scratch == NULL) {
        WARNLOG("Overhead map scratch buffer allocation failed; map not drawn");
        return;
    }
    fill_overhead_scratch_with_parchment_background(omap_scratch, map_w, map_h, map_area);

    GameTurn turn = get_gameturn();
    int gui_frame = (turn / gui_blink_rate) & 7;
    TbPixel neutral_colour = player_room_colours[(turn / neutral_flash_rate) & 3];
    int32_t block_stride = map_w * block_size;
    int styles[MAX_TILES_X];
    const struct SlabMap* slb = get_slabmap_block(0, 0);
    unsigned char* dstrow = omap_scratch;
    for (MapSlabCoord slb_y = 0; slb_y < parchment_tiles_y(); slb_y++, dstrow += block_stride) {
        for (MapSlabCoord slb_x = 0; slb_x < parchment_tiles_x(); slb_x++, slb++) {
            const struct Map* mapblk = get_map_block_at(slab_subtile_center(slb_x), slab_subtile_center(slb_y));
            styles[slb_x] = get_overhead_mapblock_style(mapblk, slb, slb_x, slb_y, plyr_idx, gui_frame, neutral_colour, NULL);
        }
        draw_overhead_style_row(dstrow, map_w, styles, parchment_tiles_x(), block_size);
    }

    // COMPOSITE, not OPAQUE: this rect sits inside the already-drawn parchment
    // background, not the whole screen -- OPAQUE would letterbox (blacken)
    // everything outside it.
    struct RendererPresentImageDesc d = {0};
    d.format = PRESENT_FORMAT_INDEXED8;
    d.palette = PRESENT_PALETTE_GAME;
    d.kind = PRESENT_KIND_COMPOSITE;
    d.dst_x = map_area->left;   d.dst_y = map_area->top;
    d.dst_w = map_w;            d.dst_h = map_h;
    d.src = omap_scratch;            d.src_pitch = map_w;
    d.src_w = map_w;            d.src_h = map_h;
    RendererPresentImage(&d);

    KfxFree(omap_scratch);
    RendererSetDrawFlags(0);
}

/* Endless world: the full-screen map's slab styles kept from frame to frame (2026-12-11: zoomed far out it worked out
 * over a hundred thousand slabs' styles every frame, half a million at FULL_MAP_MAX_ZOOM 200). A kept style is worked
 * out again within PMC_SPREAD ticks of 50 ms (a dithered quarter of them a tick, so nothing sweeps across), at once
 * when its slab comes into view; one that blinks or follows the highlight every frame. Indexed by the world slab
 * (a ring as wide and high as the view needs), each cell tagged with the rest of its slab's place. */
#define PMC_TICK_NS 50000000LL
#define PMC_SPREAD 4
#define PMC_NONE INT16_MIN
struct PmapCacheCell {
    int16_t style;
    uint16_t tick;
    uint16_t tag_x, tag_y;
};
static struct PmapCacheCell *pmc_cells;
static int pmc_wbits, pmc_hbits;
static int64_t pmc_last_ns;
static PlayerNumber pmc_player = -1;

static void pmc_prepare(MapSlabCoord tiles_x, MapSlabCoord tiles_y, PlayerNumber plyr_idx, int64_t now)
{
    int wb = 6, hb = 6;
    while ((1L << wb) < (long)tiles_x + 2)
        wb++;
    while ((1L << hb) < (long)tiles_y + 2)
        hb++;
    /* (shut a while, another player, or the slabs' world places moved: everything again) */
    static int64_t origin_x, origin_y;
    int64_t ox, oy;
    world_slab_to_world(0, 0, &ox, &oy);
    TbBool clear = (now - pmc_last_ns > 500000000LL) || (plyr_idx != pmc_player) || (ox != origin_x) || (oy != origin_y);
    origin_x = ox;
    origin_y = oy;
    pmc_last_ns = now;
    pmc_player = plyr_idx;
    if ((pmc_cells == NULL) || (wb > pmc_wbits) || (hb > pmc_hbits))
    {
        KfxFree(pmc_cells);
        pmc_wbits = max(wb, pmc_wbits);
        pmc_hbits = max(hb, pmc_hbits);
        pmc_cells = (struct PmapCacheCell *)KfxAlloc(sizeof(struct PmapCacheCell) << (pmc_wbits + pmc_hbits));
        clear = true;
    }
    if (clear && (pmc_cells != NULL))
    {
        const size_t n = (size_t)1 << (pmc_wbits + pmc_hbits);
        for (size_t i = 0; i < n; i++)
            pmc_cells[i].style = PMC_NONE;
    }
}

static int pmc_style(MapSlabCoord sx, MapSlabCoord sy, PlayerNumber plyr_idx, int gui_frame, TbPixel neutral_colour,
    uint16_t tick)
{
    if (pmc_cells == NULL)
        return get_overhead_world_style(sx, sy, plyr_idx, gui_frame, neutral_colour, NULL);
    struct PmapCacheCell *c = &pmc_cells[((size_t)((uint32_t)sy & ((1u << pmc_hbits) - 1)) << pmc_wbits)
        | (size_t)((uint32_t)sx & ((1u << pmc_wbits) - 1))];
    const uint16_t tag_x = (uint16_t)((uint32_t)sx >> pmc_wbits), tag_y = (uint16_t)((uint32_t)sy >> pmc_hbits);
    if ((c->style != PMC_NONE) && (c->tag_x == tag_x) && (c->tag_y == tag_y))
    {
        const uint16_t age = (uint16_t)(tick - c->tick);
        const unsigned phase = ((uint32_t)sx * 7u + (uint32_t)sy * 13u) & (PMC_SPREAD - 1);
        if ((age == 0) || ((age < PMC_SPREAD) && (phase != (tick & (PMC_SPREAD - 1)))))
            return c->style;
    }
    TbBool changes = false;
    const int style = get_overhead_world_style(sx, sy, plyr_idx, gui_frame, neutral_colour, &changes);
    c->style = changes ? PMC_NONE : (int16_t)style;
    c->tick = tick;
    c->tag_x = tag_x;
    c->tag_y = tag_y;
    return style;
}

/** Endless world: the full-screen map. The slabs are drawn into a buffer a little larger than the screen (whole
 *  slabs), which is shown moved by the part of the top left slab that is scrolled out of sight. */
static int64_t pmap_draw_ns;
static long pmap_draw_count;

long parchment_draw_micros(void)
{
    const long us = (pmap_draw_count > 0) ? (long)(pmap_draw_ns / pmap_draw_count / 1000) : -1;
    pmap_draw_ns = 0;
    pmap_draw_count = 0;
    return us;
}

static void draw_overhead_world_map(const struct TbRect *map_area, long block_size, PlayerNumber plyr_idx)
{
    const int64_t draw_start = get_time_tick_ns();
    const int map_w = (int)(map_area->right - map_area->left);
    const int map_h = (int)(map_area->bottom - map_area->top);
    if ((map_w <= 0) || (map_h <= 0))
        return;
    MapSlabCoord view_x, view_y;
    long off_x, off_y;
    world_parchment_view(map_w, map_h, block_size, &view_x, &view_y, &off_x, &off_y);
    const MapSlabCoord tiles_x = (MapSlabCoord)((map_w + off_x + block_size - 1) / block_size);
    const MapSlabCoord tiles_y = (MapSlabCoord)((map_h + off_y + block_size - 1) / block_size);
    const int buf_w = (int)(tiles_x * block_size);
    const int buf_h = (int)(tiles_y * block_size);
    unsigned char* omap_scratch = (unsigned char*)KfxAlloc((size_t)buf_w * (size_t)buf_h);
    int* styles = (int*)KfxAlloc(sizeof(int) * (size_t)tiles_x);
    if ((omap_scratch == NULL) || (styles == NULL)) {
        WARNLOG("Overhead map scratch buffer allocation failed; map not drawn");
        KfxFree(omap_scratch);
        KfxFree(styles);
        return;
    }
    memset(omap_scratch, PMAP_BACKGROUND, (size_t)buf_w * (size_t)buf_h);
    GameTurn turn = get_gameturn();
    int gui_frame = (turn / gui_blink_rate) & 7;
    TbPixel neutral_colour = player_room_colours[(turn / neutral_flash_rate) & 3];
    pmc_prepare(tiles_x, tiles_y, plyr_idx, draw_start);
    const uint16_t pmc_tick = (uint16_t)(draw_start / PMC_TICK_NS);
    const struct DmArena *arena = dm_current_arena();
    int64_t local_x = 0, local_y = 0;
    if (arena) {
        world_slab_to_world(view_x,view_y,&local_x,&local_y);
        local_x -= DmHome + arena->left;
        local_y -= DmHome + arena->top;
    }
    for (MapSlabCoord ty = 0; ty < tiles_y; ty++) {
        for (MapSlabCoord tx = 0; tx < tiles_x; tx++) {
            styles[tx] = pmc_style(view_x + tx, view_y + ty, plyr_idx, gui_frame, neutral_colour, pmc_tick);
            /* Read the unoccupied board under the fog so the outline cannot
             * reveal a cutout made by an enemy base or a captured portal. */
            const int64_t x = local_x+tx, y = local_y+ty;
            if (arena && dm_room.active && styles[tx] == OMapSt_Unchanged &&
                x >= 0 && y >= 0 && x < arena->side && y < arena->side &&
                (x < DmRimDepth || x >= arena->side-DmRimDepth || y < DmRimDepth || y >= arena->side-DmRimDepth) &&
                dm_room.board.ground[y*arena->side+x] == WgS_Rock)
                styles[tx] = 0;
        }
        draw_overhead_style_row(omap_scratch + (size_t)ty * block_size * buf_w, buf_w, styles, tiles_x, block_size);
    }
    /* Circles of Hell (2026-11-11): faint dotted lines where one circle ends and the next begins. The distance to
       the nearest start is taken on a coarse grid (every eighth slab) and interpolated: the lines are smooth curves,
       and the map may show a great many slabs. */
    enum { CIRCLE_GRID = 8, CIRCLE_LABELS = 6 };
    int label_x[CIRCLE_LABELS], label_y[CIRCLE_LABELS], label_circle[CIRCLE_LABELS], labels = 0;
    if (world_endless_active())
    {
        const int gx = (int)tiles_x / CIRCLE_GRID + 2, gy = (int)tiles_y / CIRCLE_GRID + 2;
        float *dist = (float *)KfxAlloc(sizeof(float) * (size_t)gx * (size_t)gy);
        int *gcircle = (int *)KfxAlloc(sizeof(int) * (size_t)gx * (size_t)gy);
        signed char *above = (signed char *)KfxAlloc((size_t)tiles_x);
        if ((dist != NULL) && (gcircle != NULL) && (above != NULL))
        {
            for (int j = 0; j < gy; j++)
                for (int i = 0; i < gx; i++)
                {
                    int64_t wx, wy;
                    world_slab_to_world(view_x + i * CIRCLE_GRID, view_y + j * CIRCLE_GRID, &wx, &wy);
                    dist[j * gx + i] = (float)world_circles_distance(wx, wy); /* (with the circles' test hook too) */
                    gcircle[j * gx + i] = world_circle_of_distance(dist[j * gx + i]);
                }
            const TbPixel line_col = colours[9][3][2];
            const MapSlabCoord mid_y = tiles_y / 2;
            memset(above, 0, (size_t)tiles_x);
            for (MapSlabCoord ty = 0; ty < tiles_y; ty++)
            {
                const int j = (int)ty / CIRCLE_GRID;
                const float fy = (float)(ty % CIRCLE_GRID) / CIRCLE_GRID;
                int left = 0;
                for (MapSlabCoord tx = 0; tx < tiles_x; tx++)
                {
                    const int i = (int)tx / CIRCLE_GRID;
                    const int *gc = &gcircle[j * gx + i];
                    int circle = gc[0];
                    if ((gc[1] != circle) || (gc[gx] != circle) || (gc[gx + 1] != circle))
                    {
                        /* (where the corners' circles differ; elsewhere the blend stays between them: their circle) */
                        const float fx = (float)(tx % CIRCLE_GRID) / CIRCLE_GRID;
                        const float *g = &dist[j * gx + i];
                        const float dd = (g[0] * (1 - fx) + g[1] * fx) * (1 - fy) + (g[gx] * (1 - fx) + g[gx + 1] * fx) * fy;
                        circle = world_circle_of_distance(dd);
                    }
                    const TbBool edge = ((tx > 0) && (circle != left)) || ((ty > 0) && (circle != above[tx]));
                    if (edge && ((block_size > 1) || (((tx + ty) & 1) == 0)))
                        omap_scratch[(size_t)ty * block_size * buf_w + (size_t)tx * block_size] = line_col;
                    if (edge && (ty == mid_y) && (tx > 0) && (circle != left) && (labels < CIRCLE_LABELS))
                    {
                        /* where the line crosses the middle of the map: the outer circle's name goes there */
                        label_x[labels] = (int)(tx * block_size - off_x);
                        label_y[labels] = (int)(ty * block_size - off_y);
                        label_circle[labels++] = max(circle, left);
                    }
                    left = circle;
                    above[tx] = (signed char)circle;
                }
            }
        }
        KfxFree(dist);
        KfxFree(gcircle);
        KfxFree(above);
    }
    if (world_dark_on())
    {
        /* The Dark Takes It Back: the reach of each of this keeper's anchors, as a dotted ring (watchfires not drawn) */
        enum { ANCHORS_DRAWN = 64 };
        MapSlabCoord ax[ANCHORS_DRAWN], ay[ANCHORS_DRAWN];
        int ar[ANCHORS_DRAWN];
        const int na = world_dark_anchor_list(plyr_idx, ax, ay, ar, ANCHORS_DRAWN);
        const TbPixel ring_col = LbPaletteFindColour(engine_palette, 44, 36, 20);
        for (int k = 0; k < na; k++)
        {
            const int steps = max(24, ar[k] * 6);
            for (int st = 0; st < steps; st += 2)
            {
                const double ang = 6.283185307 * st / steps;
                const long px = (long)((ax[k] - view_x) * block_size + block_size / 2 + cos(ang) * ar[k] * block_size);
                const long py = (long)((ay[k] - view_y) * block_size + block_size / 2 + sin(ang) * ar[k] * block_size);
                if ((px < 0) || (py < 0) || (px >= buf_w) || (py >= buf_h))
                    continue;
                omap_scratch[(size_t)py * buf_w + (size_t)px] = ring_col;
            }
        }
    }
    struct RendererPresentImageDesc d = {0};
    d.format = PRESENT_FORMAT_INDEXED8;
    d.palette = PRESENT_PALETTE_GAME;
    d.kind = PRESENT_KIND_COMPOSITE;
    if (arena) {
        /* Letterbox only the unused space and frame actual edges, never a cropped edge. */
        const int w = RendererPhysicalWidth(), h = RendererPhysicalHeight();
        const int l = map_area->left, t = map_area->top;
        if (l) UIRenderer_SubmitSolidBox(0,0,l,h,0);
        if (l+map_w < w) UIRenderer_SubmitSolidBox(l+map_w,0,w-l-map_w,h,0);
        if (t) UIRenderer_SubmitSolidBox(l,0,map_w,t,0);
        if (t+map_h < h) UIRenderer_SubmitSolidBox(l,t+map_h,map_w,h-t-map_h,0);
        const TbPixel edge = LbPaletteFindColour(engine_palette, 48, 33, 13);
        unsigned char *base = omap_scratch + (size_t)off_y * buf_w + off_x;
        if (local_y == 0 && !off_y) memset(base,edge,map_w);
        if ((arena->side-local_y)*block_size <= off_y+map_h+1)
            memset(base + (size_t)(map_h-1)*buf_w,edge,map_w);
        for (int y = 0; y < map_h; ++y) {
            if (local_x == 0 && !off_x) base[y*buf_w] = edge;
            if ((arena->side-local_x)*block_size <= off_x+map_w+1) base[y*buf_w+map_w-1] = edge;
        }
    }
    d.dst_x = map_area->left;   d.dst_y = map_area->top;
    d.dst_w = map_w;            d.dst_h = map_h;
    d.src = omap_scratch + (size_t)off_y * buf_w + off_x;
    d.src_pitch = buf_w;
    d.src_w = map_w;            d.src_h = map_h;
    RendererPresentImage(&d);
    KfxFree(styles);
    KfxFree(omap_scratch);
    RendererSetDrawFlags(0);
    /* a circle's name, once this keeper has breached it (never before) */
    if (labels > 0)
    {
        LbTextSetFont(winfont);
        const int name_units_per_px = (11 * units_per_pixel) / max(1, (int)LbTextLineHeight());
        LbTextSetWindow(map_area->left, map_area->top, map_w, map_h);
        for (int l = 0; l < labels; l++)
        {
            const char *name = world_circles_map_name(label_circle[l]);
            if ((name == NULL) || (name[0] == 0))
                continue;
            const int tw = LbTextStringWidth(name) * name_units_per_px / 16;
            const int x = max(0, min(label_x[l] - tw / 2, map_w - tw));
            LbTextDrawResized(x, max(0, label_y[l] + 4 * units_per_pixel / 16), name_units_per_px, name);
        }
    }
    pmap_draw_ns += get_time_tick_ns() - draw_start;
    pmap_draw_count++;
}

void draw_overhead_room_icons(const struct TbRect *map_area, long block_size, PlayerNumber plyr_idx)
{
    int ps_units_per_px;
    {
        const struct TbSprite* spr = get_panel_sprite(GPS_room_treasury_std_s);//only for size, room irrelevant
        const long icon_block = world_mode_active() ? min(block_size, pmap_block_of(PMAP_ZOOM_DEFAULT)) : block_size;
        ps_units_per_px = 32 * icon_block * 4 / spr->SHeight;
    }
    long rkind_select = (get_gameturn() >> 1) % game.conf.slab_conf.room_types_count;
    for (struct Room* room = start_rooms; room < end_rooms; room++)
    {
      if (room_exists(room))
      {
          long room_visibility = abs(rkind_select - room->kind);
          TbBool dimmed = (room_visibility >= 2) && (room_visibility < 4);
          if (room_visibility < 4)
          {
            if (subtile_revealed(room->central_stl_x, room->central_stl_y, plyr_idx))
            {
                const struct RoomConfigStats* roomst = get_room_kind_stats(room->kind);
                if (roomst->medsym_sprite_idx > 0)
                {
                    long sprite_idx = get_player_colored_icon_idx(roomst->medsym_sprite_idx,room->owner);
                    const struct TbSprite* spr = get_panel_sprite(sprite_idx);
                    long pos_x = map_area->left + (block_size * room->central_stl_x / STL_PER_SLB) - (spr->SWidth * ps_units_per_px / 16 / 2);
                    long pos_y = map_area->top + (block_size * room->central_stl_y / STL_PER_SLB) - (spr->SHeight * ps_units_per_px / 16 / 2);
                    if (parchment_point_hidden((int)pos_x, (int)pos_y)) continue;
                    UIRenderer_SubmitPanelSpriteRaw(pos_x, pos_y, ps_units_per_px, spr, dimmed ? Lb_SPRITE_TRANSPAR4 : 0);
                }
            }
          }
        }
    }
}

/* Endless worlds: the keeper's expeditions (world_expedition.c), as on the minimap: three red dots each, a red ring
   going out from its place again and again, the query mode's question mark on what they found */
static void draw_overhead_expeditions(const struct TbRect *map_area, long block_size, PlayerNumber plyr_idx)
{
    static struct WorldExpeditionView view;
    world_expedition_view(plyr_idx, &view);
    if (view.dots + view.pings + view.marks + view.rects == 0)
        return;
    const unsigned char red = world_expedition_colour();
    const long slab = COORD_PER_STL * STL_PER_SLB;
    /* the Pentagram's Siege Maps: each stronghold's box in the heroes' colour, two pixels thick */
    {
        const unsigned char hero = world_display_palette_colour(PLAYER_GOOD);
        for (int i = 0; i < view.rects; i++)
        {
            const long x1 = map_area->left + (long)((int64_t)block_size * view.rect_x1[i] / slab);
            const long y1 = map_area->top + (long)((int64_t)block_size * view.rect_y1[i] / slab);
            const long x2 = map_area->left + (long)((int64_t)block_size * view.rect_x2[i] / slab);
            const long y2 = map_area->top + (long)((int64_t)block_size * view.rect_y2[i] / slab);
            if (parchment_point_hidden((int)((x1 + x2) / 2), (int)((y1 + y2) / 2)))
                continue;
            UIRenderer_SubmitOutlineBox(x1, y1, max(2L, x2 - x1), max(2L, y2 - y1), hero);
            UIRenderer_SubmitOutlineBox(x1 + 1, y1 + 1, max(1L, x2 - x1 - 2), max(1L, y2 - y1 - 2), hero);
        }
    }
    for (int i = 0; i < view.pings; i++)
    {
        const long pos_x = map_area->left + (long)((int64_t)block_size * view.ping_x[i] / slab);
        const long pos_y = map_area->top + (long)((int64_t)block_size * view.ping_y[i] / slab);
        if (parchment_point_hidden((int)pos_x, (int)pos_y))
            continue;
        /* the Call to Arms ring's eight steps, out to six slabs */
        const long radius = max(2L, block_size * (1 + (long)(get_gameturn() & 7)) * 3 / 4);
        UIRenderer_SubmitCircleOutline(pos_x, pos_y, radius, red);
        UIRenderer_SubmitCircleOutline(pos_x, pos_y, radius + 1, red);
    }
    for (int i = 0; i < view.dots; i++)
    {
        const long pos_x = map_area->left + (long)((int64_t)block_size * view.dot_x[i] / slab);
        const long pos_y = map_area->top + (long)((int64_t)block_size * view.dot_y[i] / slab);
        if (!parchment_point_hidden((int)pos_x, (int)pos_y))
            draw_overhead_creature_dot(pos_x, pos_y, block_size, red);
    }
    const long icon = world_expedition_qmark_icon();
    const struct TbSprite *spr = (icon > 0) ? get_panel_sprite(icon) : NULL;
    if ((spr == NULL) || (spr->SHeight <= 0))
        return;
    /* the size of the minimap's (14 pixels tall at 640x480, scaled with the interface), whatever the zoom */
    const int ps_units_per_px = max(8, (int)(16 * scale_ui_value(14) / spr->SHeight));
    for (int i = 0; i < view.marks; i++)
    {
        const long pos_x = map_area->left + (long)((int64_t)block_size * view.mark_x[i] / slab);
        const long pos_y = map_area->top + (long)((int64_t)block_size * view.mark_y[i] / slab);
        if (parchment_point_hidden((int)pos_x, (int)pos_y))
            continue;
        UIRenderer_SubmitPanelSpriteRaw(pos_x - spr->SWidth * ps_units_per_px / 16 / 2,
            pos_y - spr->SHeight * ps_units_per_px / 16 / 2, ps_units_per_px, spr, 0);
    }
}

/* Endless worlds: an Alarm Bell's flag (world_alarm.c) rings on the full map too, out to 18 slabs, three pixels thick,
   in the heroes' colour (the user, 2026-11-22) */
static void draw_overhead_alarms(const struct TbRect *map_area, long block_size)
{
    MapCoord fx[8], fy[8];
    const int n = world_alarm_flags(fx, fy, 8);
    const long slab = COORD_PER_STL * STL_PER_SLB;
    const unsigned char col = world_display_palette_colour(PLAYER_GOOD);
    for (int i = 0; i < n; i++)
    {
        const long pos_x = map_area->left + (long)((int64_t)block_size * fx[i] / slab);
        const long pos_y = map_area->top + (long)((int64_t)block_size * fy[i] / slab);
        if (parchment_point_hidden((int)pos_x, (int)pos_y))
            continue;
        const long radius = max(3L, block_size * (1 + (long)(get_gameturn() & 7)) * 9 / 4);
        for (int t = 0; t < 3; t++)
            UIRenderer_SubmitCircleOutline(pos_x, pos_y, radius + t, col);
    }
}

int draw_overhead_call_to_arms(const struct TbRect *map_area, long block_size, PlayerNumber plyr_idx)
{
    int n = 0;
    for (int i = 0; i < DUNGEONS_COUNT; i++)
    {
        if (i != plyr_idx && dm_match_active())
            continue;
        if (player_uses_power_call_to_arms(i))
        {
            struct Dungeon* dungeon = get_dungeon(i);
            const struct PowerConfigStats *powerst = get_power_model_stats(PwrK_CALL2ARMS);
            long m = (4 * ((i + get_gameturn()) & 7) * subtile_slab(powerst->strength[dungeon->cta_power_level]));
            long pos_x = map_area->left + block_size * (int)dungeon->cta_stl_x / STL_PER_SLB;
            long pos_y = map_area->top + block_size * (int)dungeon->cta_stl_y / STL_PER_SLB;
            long radius = (((m & 7) + m) >> 3) / pixel_size;
            unsigned char col = world_display_palette_colour(i);
            if (parchment_point_hidden((int)pos_x, (int)pos_y)) { n++; continue; }
            UIRenderer_SubmitCircleOutline(pos_x, pos_y, radius, col);
            n++;
        }
    }
    return n;
}

/* Measure the non-transparent bounding box extent of an RLE sprite so custom
 * 30x50 icons with standard transparent margins (like Zombie) are not shrunk
 * to match full-frame icons (like Crawling Hand). */
static int map_symbol_visible_extent(const struct TbSprite *spr)
{
    if (!spr || !spr->Data || !spr->SWidth || !spr->SHeight)
        return 0;
    const unsigned char *data = spr->Data;
    int min_x = spr->SWidth, max_x = -1, min_y = spr->SHeight, max_y = -1;
    for (int y = 0; y < spr->SHeight; y++)
    {
        int x = 0;
        for (;;)
        {
            signed char cmd = (signed char)(*data++);
            if (cmd == 0) break;
            if (cmd < 0)
            {
                x += (int)(-cmd);
            } else
            {
                int count = (int)cmd;
                if (x < min_x) min_x = x;
                if (x + count - 1 > max_x) max_x = x + count - 1;
                if (y < min_y) min_y = y;
                if (y > max_y) max_y = y;
                data += count;
                x += count;
            }
        }
    }
    if (max_x < min_x || max_y < min_y)
        return max(spr->SWidth, spr->SHeight);
    return max(max_x - min_x + 1, max_y - min_y + 1);
}

/* The close map and the lens share the creature list's hand symbol.
 * Fit oversize mod frames in the same space as a standard creature. */
static TbBool draw_map_creature_symbol(const struct Thing *thing, int x, int y, int scale, int limit)
{
    const int icon = get_creature_model_graphics(thing->model, CGI_HandSymbol);
    const struct TbSprite *spr = icon > 0 ? get_panel_sprite(icon) : NULL;
    if (!spr || !spr->SWidth || !spr->SHeight) return false;
    // Original 30x50 panel frames have broad transparent margins.
    // Clamp only by the actual visible artwork extent so normal custom heads
    // (e.g. Zombie) draw at the same size as vanilla creatures while oversized
    // custom frames (e.g. Crawling Hand) still fit inside limit.
    if (world_mode_active() && is_custom_icon(icon))
    {
        const int extent = map_symbol_visible_extent(spr);
        if (extent > 0)
            scale = min(scale, 16*limit/extent);
    }
    if (scale < 1) return false;
    if ((get_gameturn() % (8 * gui_blink_rate)) >= 4 * gui_blink_rate) {
        // Flash the owner colour around the face. A solid silhouette
        // disappears entirely over a keeper's own ground.
        TbPixel colour = world_mode_active() ? world_display_flash_colour(thing->owner) : get_player_path_colour(thing->owner);
        if (!world_mode_active()) {
            draw_gui_panel_sprite_occentered(x,y,scale,icon,colour,0);
            return true;
        }
        const int border = max(1,limit/14);
        draw_gui_panel_sprite_occentered(x-border,y,scale,icon,colour,0);
        draw_gui_panel_sprite_occentered(x+border,y,scale,icon,colour,0);
        draw_gui_panel_sprite_occentered(x,y-border,scale,icon,colour,0);
        draw_gui_panel_sprite_occentered(x,y+border,scale,icon,colour,0);
    }
    draw_gui_panel_sprite_centered(x,y,scale,icon,0);
    return true;
}

int draw_overhead_creatures(const struct TbRect *map_area, long block_size, PlayerNumber plyr_idx)
{
    TbPixel col;
    short pixel_end;
    int p;
    int n = 0;
    int k = 0;
    const struct StructureList* slist = get_list_for_thing_class(TCls_Creature);
    int i = slist->index;
    while (i != 0)
    {
        struct Thing* thing = thing_get(i);
        if (thing_is_invalid(thing))
        {
          ERRORLOG("Jump to invalid thing detected");
          break;
        }
        i = thing->next_of_class;
        // Per-thing code (Endless world: a Siege camp's heroes waiting in their camp show no dot, world_siegecamp.c)
        if (!thing_is_picked_up(thing) && !world_siegecamp_hidden(thing))
        {
            TbPixel col1 = player_highlight_colours[thing->owner];
            TbPixel col2 = 1;
            if (thing_revealed(thing, plyr_idx))
            {
                if (thing->owner == game.neutral_player_num)
                {
                    col1 = player_room_colours[(((get_gameturn() + neutral_flash_rate) % (4 * neutral_flash_rate)) / neutral_flash_rate)];
                } else
                if (world_mode_active() || (get_gameturn() % (8 * gui_blink_rate)) < 4 * gui_blink_rate)
                {
                    col2 = world_display_dot_colour(thing->owner,(get_gameturn() % (8 * gui_blink_rate)) < 4 * gui_blink_rate);
                    col1 = col2;
                }
                long pos_x = map_area->left + block_size * (int)thing->mappos.x.stl.num / STL_PER_SLB;
                long pos_y = map_area->top + block_size * (int)thing->mappos.y.stl.num / STL_PER_SLB;
                if (thing->owner == plyr_idx)
                {
                    col = col2;

                }
                else
                {
                    col = col1;
                }
                if (!parchment_point_hidden((int)pos_x, (int)pos_y))
                {
                    // Keep the owner dots at overview scales where faces cannot be read.
                    if (!world_mode_active() || block_size < max(10L,pmap_block_of(PMAP_ZOOM_DEFAULT+2)) ||
                        !draw_map_creature_symbol(thing,pos_x,pos_y,block_size*3/5,block_size*3/4))
                        draw_overhead_creature_dot(pos_x, pos_y, block_size, col);
                    n++;
                }
            } else
            // Special tunneler code
            if (is_hero_tunnelling_to_attack(thing))
            {
                struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
                if ((get_gameturn() % (8 * gui_blink_rate)) < 4 * gui_blink_rate)
                {
                    col1 = world_display_palette_colour(cctrl->party.target_plyr_idx >= 0 ? cctrl->party.target_plyr_idx : 0);
                    col2 = world_display_palette_colour(thing->owner);
                }
                if (thing->owner == plyr_idx)
                {
                    col = col2;
                }
                else
                {
                    col = col1;
                }
                for (int m = 0; m < 5; m++)
                {
                    SubtlCodedCoords memberpos = cctrl->party.member_pos_stl[m];
                    if (memberpos == 0)
                        break;
                    long pos_x = map_area->left + block_size * stl_num_decode_x(memberpos) / STL_PER_SLB;
                    long pos_y = map_area->top + block_size * stl_num_decode_y(memberpos) / STL_PER_SLB;
                    if (parchment_point_hidden((int)pos_x, (int)pos_y)) { n++; continue; }
                    pixel_end = get_pixels_scaled_and_zoomed(TWO_PIXELS);
                    for (p = 0; p < pixel_end; p++)
                    {
                        UIRenderer_SubmitSolidBox(pos_x + draw_square[p].delta_x, pos_y + draw_square[p].delta_y, 1, 1, col);
                    }
                    n++;
                }
            } else
            // Endless world: heroes of a day raid, like tunnelling parties (blinking white and the target's colour)
            if (world_raid_hero(thing))
            {
                const PlayerNumber target = world_raid_hero_target(thing);
                const TbPixel raid_col = target >= 0 && (get_gameturn() % (8 * gui_blink_rate)) < 4 * gui_blink_rate ?
                    world_display_palette_colour(target) : 31;
                long pos_x = map_area->left + block_size * (int)thing->mappos.x.stl.num / STL_PER_SLB;
                long pos_y = map_area->top + block_size * (int)thing->mappos.y.stl.num / STL_PER_SLB;
                if (!parchment_point_hidden((int)pos_x, (int)pos_y))
                {
                    draw_overhead_creature_dot(pos_x, pos_y, block_size, raid_col);
                    n++;
                }
            }
        }
        // Per-thing code ends
        k++;
        if (k > THINGS_COUNT)
        {
          ERRORLOG("Infinite loop detected when sweeping things list");
          break;
        }
    }
    return n;
}

int draw_overhead_traps(const struct TbRect *map_area, long block_size, PlayerNumber plyr_idx)
{
    int n = 0;
    int k = 0;
    const struct StructureList* slist = get_list_for_thing_class(TCls_Trap);
    int i = slist->index;
    while (i != 0)
    {
        struct Thing* thing = thing_get(i);
        if (thing_is_invalid(thing))
        {
          ERRORLOG("Jump to invalid thing detected");
          break;
        }
        i = thing->next_of_class;
        // Per-thing code
        if (!thing_is_picked_up(thing))
        {
            if (thing->owner == plyr_idx)
            {
                if ( (thing->trap.revealed) || (thing->owner == plyr_idx) )
                {
                    long pos_x = map_area->left + (block_size * (int)thing->mappos.x.stl.num / STL_PER_SLB) + ((block_size + 1)/5);
                    long pos_y = map_area->top + (block_size * (int)thing->mappos.y.stl.num / STL_PER_SLB) + ((block_size + 1)/5);
                    if (!parchment_point_hidden((int)pos_x, (int)pos_y))
                    {
                    short pixels_amount = scale_pixel(ONE_PIXEL);
                    short pixel_end = get_pixels_scaled_and_zoomed(ONE_PIXEL);
                    short colour = 60;
                    for (int p = 0; p < pixel_end; p++)
                    {
                        // Draw a cross
                        UIRenderer_SubmitSolidBox(pos_x + draw_square[p].delta_x, pos_y + draw_square[p].delta_y, 1, 1, colour);
                        UIRenderer_SubmitSolidBox(pos_x + pixels_amount + draw_square[p].delta_x, pos_y + draw_square[p].delta_y, 1, 1, colour);
                        UIRenderer_SubmitSolidBox(pos_x - pixels_amount + draw_square[p].delta_x, pos_y + draw_square[p].delta_y, 1, 1, colour);
                        UIRenderer_SubmitSolidBox(pos_x + draw_square[p].delta_x, pos_y + pixels_amount + draw_square[p].delta_y, 1, 1, colour);
                        UIRenderer_SubmitSolidBox(pos_x + draw_square[p].delta_x, pos_y - pixels_amount + draw_square[p].delta_y, 1, 1, colour);
                    }
                    n++;
                    }
                }
            }
        }
        // Per-thing code ends
        k++;
        if (k > slist->count)
        {
          ERRORLOG("Infinite loop detected when sweeping things list");
          break;
        }
    }
    return n;
}

int draw_overhead_spells(const struct TbRect *map_area, long block_size, PlayerNumber plyr_idx)
{
    int n = 0;
    const struct StructureList* slist = get_list_for_thing_class(TCls_Object);
    int k = 0;
    int i = slist->index;
    while (i != 0)
    {
        struct Thing* thing = thing_get(i);
        if (thing_is_invalid(thing))
        {
          ERRORLOG("Jump to invalid thing detected");
          break;
        }
        i = thing->next_of_class;
        // Per-thing code
        if (!thing_is_picked_up(thing))
        {
            if (thing_revealed(thing, plyr_idx))
            {
              if ( thing_is_special_box(thing) || thing_is_spellbook(thing) )
              {
                  long pos_x = map_area->left + block_size * (int)thing->mappos.x.stl.num / STL_PER_SLB  + ((block_size + 1)/5);
                  long pos_y = map_area->top + block_size * (int)thing->mappos.y.stl.num / STL_PER_SLB + ((block_size + 1)/5);
                  if (!parchment_point_hidden((int)pos_x, (int)pos_y)) {
                  short pixel_end = get_pixels_scaled_and_zoomed(TWO_PIXELS);
                  for (int p = 0; p < pixel_end; p++)
                  {
                      UIRenderer_SubmitSolidBox(pos_x + draw_square[p].delta_x, pos_y + draw_square[p].delta_y, 1, 1, colours[15][0][15]);
                  }
                  }
              }
              else if ( thing_is_workshop_crate(thing) )
              {
                  long pos_x = map_area->left + block_size * (int)thing->mappos.x.stl.num / STL_PER_SLB  + ((block_size + 1)/5);
                  long pos_y = map_area->top + block_size * (int)thing->mappos.y.stl.num / STL_PER_SLB + ((block_size + 1)/5);
                  if (!parchment_point_hidden((int)pos_x, (int)pos_y)) {
                  short pixel_end = get_pixels_scaled_and_zoomed(TWO_PIXELS);
                  for (int p = 0; p < pixel_end; p++)
                  {
                      UIRenderer_SubmitSolidBox(pos_x + draw_square[p].delta_x, pos_y + draw_square[p].delta_y, 1, 1, colours[7][6][7]);
                  }
                  }
              }
            }
        }
        // Per-thing code ends
        k++;
        if (k > slist->count)
        {
          ERRORLOG("Infinite loop detected when sweeping things list");
          break;
        }
    }
    return n;
}

void draw_overhead_things(const struct TbRect *map_area, long block_size, PlayerNumber plyr_idx)
{
    draw_overhead_creatures(map_area, block_size, plyr_idx);
    draw_overhead_call_to_arms(map_area, block_size, plyr_idx);
    if ((((get_gameturn()) % (4 * gui_blink_rate)) / gui_blink_rate) == 1) {
        draw_overhead_spells(map_area, block_size, plyr_idx);
    }
    draw_overhead_traps(map_area, block_size, plyr_idx);
}

void draw_2d_map(void)
{
    SYNCDBG(8, "Starting");
    if (!render_fade_tables)
    {
        render_fade_tables = pixmap.fade_tables;
    }
    struct PlayerInfo* player = get_my_player();
    if (world_mode_active())
        pmap_glide_tick(); /* (a zoom step gliding: this frame's size) */
    // Size of the parchment map on which we're drawing
    struct TbRect map_area;
    long block_size = get_parchment_map_area_rect(&map_area);
    if (world_mode_active())
    {
        // Endless world: the map fills the screen, and scrolls and zooms
        draw_overhead_world_map(&map_area, block_size, player->id_number);
        MapSlabCoord view_x, view_y;
        long off_x, off_y;
        world_parchment_view(map_area.right - map_area.left, map_area.bottom - map_area.top, block_size,
            &view_x, &view_y, &off_x, &off_y);
        const long shift_x = block_size * view_x + off_x;
        const long shift_y = block_size * view_y + off_y;
        struct TbRect view_area = map_area;
        view_area.left -= shift_x;
        view_area.right -= shift_x;
        view_area.top -= shift_y;
        view_area.bottom -= shift_y;
        parchment_clip = map_area;
        parchment_clip_on = true;
        draw_overhead_things(&view_area, block_size, player->id_number);
        draw_overhead_room_icons(&view_area, block_size, player->id_number);
        draw_overhead_expeditions(&view_area, block_size, player->id_number); /* endless worlds: the Expedition spell */
        draw_overhead_alarms(&view_area, block_size); /* endless worlds: the Alarm Bells' flags */
        MapSlabCoord heart_x, heart_y;
        if (world_parchment_heart(&heart_x, &heart_y))
        {
            long pos_x = view_area.left + block_size * heart_x + block_size / 2;
            long pos_y = view_area.top + block_size * heart_y + block_size / 2;
            if (!parchment_point_hidden((int)pos_x, (int)pos_y))
            {
                unsigned char col = world_display_palette_colour(player->id_number);
                long radius = block_size * (3 + ((get_gameturn() / 4) & 1));
                UIRenderer_SubmitCircleOutline(pos_x, pos_y, radius, col);
                UIRenderer_SubmitCircleOutline(pos_x, pos_y, radius + 1, col);
                if (world_migrate_state(player->id_number) != WMig_None)
                {
                    /* Move The Heart: the Soul Container on its way pings wider, a ring going out from it again and
                       again (the user, 2026-11-19) */
                    const long wave = block_size * 4 + block_size * (long)(get_gameturn() % 30) / 3;
                    UIRenderer_SubmitCircleOutline(pos_x, pos_y, wave, col);
                    UIRenderer_SubmitCircleOutline(pos_x, pos_y, wave + 1, col);
                }
            }
        }
        parchment_clip_on = false;
        return;
    }
    // Now draw
    draw_overhead_map(&map_area, block_size, player->id_number);
    draw_overhead_things(&map_area, block_size, player->id_number);
    draw_overhead_room_icons(&map_area, block_size, player->id_number);
}

/* The game's font has no square brackets (it draws them round): they are drawn as the font would, from the top
 * to the bottom of its capitals, in its face colour over its shadow colour */
static void draw_map_bracket(int x, int top, int height, TbBool opening)
{
    const int stroke = max(1, height / 8);
    const int serif = max(2, height / 3);
    const int shade_off = max(1, stroke / 2);
    for (int pass = 0; pass < 2; pass++)
    {
        const int o = (pass == 0) ? shade_off : 0; /* the shadow first, a little right and down */
        const unsigned char col = (pass == 0) ? LbTextGetFontBackColor() : LbTextGetFontFaceColor();
        const int bar_x = opening ? x : x + serif - stroke;
        UIRenderer_SubmitSolidBox(bar_x + o, top + o, stroke, height, col);
        UIRenderer_SubmitSolidBox(x + o, top + o, serif, stroke, col);
        UIRenderer_SubmitSolidBox(x + o, top + height - stroke + o, serif, stroke, col);
    }
}


#ifdef KFX_ANDROID
/* Touch (2026-11-19, the user): the full-screen map's magnifier shows from the moment its icon is touched until that
   finger lifts, and the finger moves it; the box shows up and left of the finger, where the hand does not cover it.
   The icon is the panel's eye (the message window's Show button: lit while held), just under the hint line, about
   twice the hint's height (the user's layout). */
static TbBool pmap_magnifier_held = false;

void world_parchment_magnifier(TbBool held)
{
    pmap_magnifier_held = held;
}

/* The two tools share a row below the hint. Include the finger padding when
   centring them, so even the enlarged targets cannot overlap. */
struct PmapTool {
    long x, y, w, h, pad;
    int units, sprite;
};

static int pmap_tool_scale(void)
{
    return max(1, min(units_per_pixel, (ui_safe_bottom_edge() - ui_safe_top) * 16 / (4 * 68)));
}

static struct PmapTool pmap_tool(int sprite, int scale)
{
    const struct TbSprite *spr = get_panel_sprite(sprite);
    const long height = max(8, 20 * scale / 16);
    const int units = max(1, height * 16 / max(1, spr->SHeight));
    const long w = spr->SWidth * units / 16, h = spr->SHeight * units / 16;
    const long y = ui_safe_top + 27 * scale / 16 + (height - h) / 2;
    return (struct PmapTool){0, y, w, h, max(w, h) / 3, units, sprite};
}

static PowerKind pmap_tools(struct PmapTool *eye, struct PmapTool *expedition)
{
    const int scale = pmap_tool_scale();
    const long mid = (ui_safe_left + ui_safe_right_edge()) / 2;
    *eye = pmap_tool(GPS_message_message_btn_show_std, scale);
    eye->x = mid - eye->w / 2;
    const PowerKind kind = world_expedition_power_kind();
    if (!kind || observer_is_active() || !is_power_available(my_player_number, kind))
        return 0;
    const int icon = get_power_model_stats(kind)->medsym_sprite_idx;
    if (icon <= 0)
        return 0;
    *expedition = pmap_tool(icon, scale);
    const long gap = eye->pad + expedition->pad + max(2, scale / 4);
    eye->x = mid - (eye->w + gap + expedition->w) / 2;
    expedition->x = eye->x + eye->w + gap;
    return kind;
}

static TbBool pmap_tool_at(const struct PmapTool *t, long x, long y)
{
    return x >= t->x - t->pad && x < t->x + t->w + t->pad &&
           y >= t->y - t->pad && y < t->y + t->h + t->pad;
}

TbBool world_parchment_magnifier_icon_at(long x, long y)
{
    if (!world_mode_active())
        return false;
    struct PmapTool eye, expedition;
    pmap_tools(&eye, &expedition);
    return pmap_tool_at(&eye, x, y);
}

TbBool world_parchment_expedition_tap(long x, long y)
{
    struct PmapTool eye, expedition;
    const PowerKind kind = pmap_tools(&eye, &expedition);
    if (!kind || !pmap_tool_at(&expedition, x, y))
        return false;
    if (world_expedition_map_selected())
        set_players_packet_action(get_my_player(), PckA_SetPlyrState, PSt_CtrlDungeon, 0, 0, 0);
    else
        choose_spell(kind, get_power_model_stats(kind)->tooltip_stridx);
    return true;
}

static void draw_pmap_tools(void)
{
    struct PmapTool eye, expedition;
    const PowerKind kind = pmap_tools(&eye, &expedition);
    draw_gui_panel_sprite_left(eye.x, eye.y, eye.units, pmap_magnifier_held ? GPS_message_message_btn_show_act : eye.sprite);
    if (kind)
    {
        draw_gui_panel_sprite_left(expedition.x, expedition.y, expedition.units, expedition.sprite);
        if (world_expedition_map_selected())
        {
            const int line = max(1L, expedition.h / 12);
            UIRenderer_SubmitSolidBox(expedition.x, expedition.y + expedition.h + line, expedition.w, line, colours[15][11][3]);
        }
    }
}
#endif

void draw_map_level_name(void)
{
    if (world_mode_active())
    {
#ifdef KFX_ANDROID
        {
            /* touch: no keys to name, the two-finger tap takes the map home */
            const char *hint = world_text("Two finger tap: Dungeon Heart");
            LbTextSetFont(winfont);
            RendererSetDrawFlags(0);
            const int w = ui_safe_right_edge() - ui_safe_left;
            const int scale = pmap_tool_scale();
            const int hint_units_per_px = (14 * scale) / LbTextLineHeight();
            LbTextSetWindow(ui_safe_left, ui_safe_top, w, (ui_safe_bottom_edge() - ui_safe_top) / 4);
            LbTextDrawResized((w - LbTextStringWidth(hint) * hint_units_per_px / 16) / 2, 8 * scale / 16, hint_units_per_px, hint);
            if ((pmap_note[0] != '\0') && (get_time_tick_ns() < pmap_note_until))
            {
                LbTextDrawResized((w - LbTextStringWidth(pmap_note) * hint_units_per_px / 16) / 2, 52 * scale / 16,
                    hint_units_per_px, pmap_note); /* under the map tools */
            }
            draw_pmap_tools();
            return;
        }
#endif
        // Endless world: no title over the full-screen map, only its shortcuts (and for a moment which battle it
        // shows): "H = Dungeon Heart   [ = Previous battle   ] = Next battle"
        const struct { char key; const char *text; } shortcuts[] = {
            {'H', world_text(" = Dungeon Heart")}, {'[', world_text(" = Previous battle")}, {']', world_text(" = Next battle")},
        };
        LbTextSetFont(winfont);
        RendererSetDrawFlags(0);
        const int w = RendererPhysicalWidth();
        const int hint_units_per_px = (14 * units_per_pixel) / LbTextLineHeight();
        LbTextSetWindow(0, 0, w, RendererPhysicalHeight() / 4);
        const int line_h = LbTextLineHeight() * hint_units_per_px / 16;
        const int caps_top = 8 * units_per_pixel / 16 + line_h / 4; /* the capitals: a quarter down, 16/28 high */
        const int caps_h = line_h * 16 / 28;
        const int bracket_w = max(2, caps_h / 3);
        const int gap = LbTextStringWidth("      ") * hint_units_per_px / 16;
        int total = 0;
        for (int i = 0; i < (int)(sizeof(shortcuts) / sizeof(shortcuts[0])); i++)
        {
            const char key[2] = {shortcuts[i].key, '\0'};
            total += (shortcuts[i].key == 'H') ? LbTextStringWidth(key) * hint_units_per_px / 16 : bracket_w;
            total += LbTextStringWidth(shortcuts[i].text) * hint_units_per_px / 16 + ((i > 0) ? gap : 0);
        }
        int x = (w - total) / 2;
        for (int i = 0; i < (int)(sizeof(shortcuts) / sizeof(shortcuts[0])); i++)
        {
            if (i > 0)
                x += gap;
            if (shortcuts[i].key == 'H')
            {
                LbTextDrawResized(x, 8 * units_per_pixel / 16, hint_units_per_px, "H");
                x += LbTextStringWidth("H") * hint_units_per_px / 16;
            } else
            {
                draw_map_bracket(x, caps_top, caps_h, shortcuts[i].key == '[');
                x += bracket_w;
            }
            LbTextDrawResized(x, 8 * units_per_pixel / 16, hint_units_per_px, shortcuts[i].text);
            x += LbTextStringWidth(shortcuts[i].text) * hint_units_per_px / 16;
        }
        if ((pmap_note[0] != '\0') && (get_time_tick_ns() < pmap_note_until))
        {
            LbTextDrawResized((w - LbTextStringWidth(pmap_note) * hint_units_per_px / 16) / 2, 30 * units_per_pixel / 16,
                hint_units_per_px, pmap_note);
        }
        return;
    }
    // Retrieving name
    const char* lv_name = NULL;
    LevelNumber lvnum = get_loaded_level_number();
    struct LevelInformation* lvinfo = get_level_info(lvnum);
    if (lvinfo != NULL)
    {
      if (lvinfo->name_stridx > 0)
        lv_name = get_string(lvinfo->name_stridx);
      else
        lv_name = lvinfo->name;
    } else
    if (is_multiplayer_level(lvnum))
    {
      lv_name = level_name;
    }
    // Retrieving position
    struct TbRect bkgnd_area;
    get_parchment_background_area_rect(&bkgnd_area);
    // Set position
    LbTextSetFont(winfont);
    RendererSetDrawFlags(0);
    int x = bkgnd_area.left;
    int y = bkgnd_area.top;
    int w = bkgnd_area.right - bkgnd_area.left;
    int h = (bkgnd_area.bottom - bkgnd_area.top) / 4;
    // Drawing
    if (lv_name != NULL)
    {
        LbTextSetWindow(x, y, w, h);
        int tx_units_per_px = ( (MyScreenHeight < 400) && (dbc_initialized && dbc_enabled) ) ? scale_ui_value(32) : (22 * units_per_pixel) / LbTextLineHeight();
        LbTextDrawResized((w-LbTextStringWidth(lv_name)*units_per_pixel/16)/2, h/10 - 8*units_per_pixel/16, tx_units_per_px, lv_name);
    }
}

void draw_zoom_box_things_on_mapblk(struct Map *mapblk,unsigned short subtile_size,int scr_x,int scr_y)
{
    int ps_units_per_px;
    {
        const struct TbSprite* spr = get_panel_sprite(GPS_trapdoor_bonus_box_std_s); // Use dungeon special box as reference
        ps_units_per_px = (46 * units_per_pixel) / spr->SHeight;
    }
    struct PlayerInfo* player = get_my_player();
    unsigned long k = 0;
    struct ObjectConfigStats* objst;
    long i = get_mapwho_thing_index(mapblk);
    while (i != 0)
    {
        struct Thing* thing = thing_get(i);
        if (thing_is_invalid(thing))
        {
            WARNLOG("Jump out of things array");
            break;
        }
        i = thing->next_on_mapblk;
        if (!thing_is_picked_up(thing))
        {
            int spos_x = ((subtile_size * ((long)thing->mappos.x.stl.pos)) >> 8);
            int spos_y = ((subtile_size * ((long)thing->mappos.y.stl.pos)) >> 8);
            long spridx;
            switch (thing->class_id)
            {
            case TCls_Creature:
            {
                draw_map_creature_symbol(thing,scr_x+spos_x,scr_y+spos_y-13*units_per_pixel/16,
                    ps_units_per_px, max(1,20*ps_units_per_px/16));
                draw_status_sprites(spos_x + scr_x, scr_y + spos_y - 12*units_per_pixel/16, thing);
                break;
            }
            case TCls_Trap:
            {
                struct TrapConfigStats* trapst = get_trap_model_stats(thing->model);
                if ((!thing->trap.revealed) && (player->id_number != thing->owner) && (trapst->hidden != 0))
                    break;
                struct ManufactureData* manufctr = get_manufacture_data(get_manufacture_data_index_for_thing(thing->class_id, thing->model));
                spridx = manufctr->medsym_sprite_idx;
                //This line and all cases below used to be: draw_gui_panel_sprite_centered(scr_x + spos_x, scr_y + spos_y - 13*units_per_pixel/16, ps_units_per_px, spridx);
                draw_gui_panel_sprite_centered(scr_x + (spos_x * 3 / 2), scr_y - (spos_y /2), ps_units_per_px, spridx, 0);
                break;
            }
            case TCls_Object:
                //get spridx from config
                objst = get_object_model_stats(thing->model);
                spridx = world_progress_map_icon(thing); /* Endless: a level-up lore book's own icon */
                if (spridx <= 0)
                    spridx = objst->map_icon;
                if (spridx < 0)
                {
                    if (thing_is_spellbook(thing))
                    {
                        struct PowerConfigStats* powerst;
                        powerst = get_power_model_stats(book_thing_to_power_kind(thing));
                        spridx = powerst->medsym_sprite_idx;
                    }
                }
                if (spridx > 0)
                {
                    draw_gui_panel_sprite_centered(spos_x + scr_x, scr_y + spos_y - 6 * units_per_pixel / 16, ps_units_per_px, spridx, 0);
                }
                break;
            default:
                break;
            }
        }
        k++;
        if (k > THINGS_COUNT)
        {
            ERRORLOG("Infinite loop detected when sweeping things list");
            break_mapwho_infinite_chain(mapblk);
            break;
        }
    }
}

void draw_zoom_box_terrain(long scrtop_x, long scrtop_y, int stl_x, int stl_y, PlayerNumber plyr_idx, long draw_tiles_x, long draw_tiles_y, int subtile_size)
{
    RendererSetDrawFlags(0);
    scrtop_x += 4*units_per_pixel/16;
    scrtop_y -= 4*units_per_pixel/16;

    unsigned short* tile_buf = (unsigned short*)KfxAlloc((size_t)draw_tiles_x * (size_t)draw_tiles_y * sizeof(unsigned short));
    if (tile_buf)
    {
        for (int dy = 0; dy < draw_tiles_y; dy++)
        {
            for (int dx = 0; dx < draw_tiles_x; dx++)
            {
                struct Map* mapblk = get_map_block_at(stl_x + dx, stl_y + dy);
                if (map_block_revealed(mapblk, plyr_idx))
                {
                    int k = element_top_face_texture(mapblk, stl_x + dx, stl_y + dy);
                    k = engine_remap_texture_blocks(stl_x + dx, stl_y + dy, k);
                    tile_buf[dy * draw_tiles_x + dx] = (unsigned short)k;
                } else
                {
                    tile_buf[dy * draw_tiles_x + dx] = 0xFFFF;
                }
            }
        }
        RendererSubmitZoomBoxTiles(tile_buf, draw_tiles_x, draw_tiles_y,
            scrtop_x, scrtop_y, subtile_size, subtile_size);
        int scr_y = scrtop_y;
        for (int dy = 0; dy < draw_tiles_y; dy++, scr_y += subtile_size)
        {
            int scr_x = scrtop_x;
            for (int dx = 0; dx < draw_tiles_x; dx++, scr_x += subtile_size)
            {
                if (tile_buf[dy * draw_tiles_x + dx] == 0xFFFF)
                    UIRenderer_SubmitSolidBox(scr_x, scr_y, subtile_size, subtile_size, 1);
                else if (bloody_pool_at(stl_x+dx,stl_y+dy))
                {
                    // The magnifier samples unlit tops. Use the deep red of the lit pool here.
                    UIRenderer_SubmitSolidBox(scr_x,scr_y,subtile_size,subtile_size,colours[9][0][1]);
                    if (subtile_size >= 5)
                    {
                        int k = (dx*13+dy*7+(get_gameturn()/5))%5;
                        UIRenderer_SubmitSolidBox(scr_x+subtile_size*k/7,scr_y+subtile_size*(5-k)/7,
                            max(1,subtile_size/4),max(1,subtile_size/10),colours[12][1][1]);
                    }
                }
            }
        }
        KfxFree(tile_buf);
    }
    else
    {
        WARNLOG("Zoom box tile buffer allocation failed; terrain not drawn");
    }

    RendererAddDrawFlags(Lb_SPRITE_OUTLINE);
    LbDrawBox(scrtop_x, scrtop_y, draw_tiles_x*subtile_size, draw_tiles_y*subtile_size, 0);
    RendererClearDrawFlags(Lb_SPRITE_OUTLINE);
}

void draw_zoom_box_things(long scrtop_x, long scrtop_y, int stl_x, int stl_y, PlayerNumber plyr_idx, long draw_tiles_x, long draw_tiles_y, int subtile_size)
{
    scrtop_x += 4 * units_per_pixel / 16;
    scrtop_y -= 4 * units_per_pixel / 16;
    UIRenderer_BeginZoomBoxOverlay(scrtop_x, scrtop_y,
        draw_tiles_x*subtile_size, draw_tiles_y*subtile_size);
    // Coordinates below are relative to the zoom box overlay's origin.
    int scr_y = 0;
    for (int map_dy = 0; map_dy < draw_tiles_y; map_dy++)
    {
        int scr_x = 0;
        for (int map_dx = 0; map_dx < draw_tiles_x; map_dx++)
        {
            struct Map* mapblk = get_map_block_at(stl_x + map_dx, stl_y + map_dy);
            if (map_block_revealed(mapblk, plyr_idx))
            {
                draw_zoom_box_things_on_mapblk(mapblk, subtile_size, scr_x, scr_y);
            }
            scr_x += subtile_size;
      }
      scr_y += subtile_size;
    }
    UIRenderer_EndZoomBoxOverlay(scrtop_x, scrtop_y,
        draw_tiles_x*subtile_size, draw_tiles_y*subtile_size);
}

/**
 * Draws a box near mouse with more detailed top view of map.
 * Requires screen to be locked before.
 */
void draw_zoom_box(void)
{
    struct PlayerInfo* player = get_my_player();
#ifdef KFX_ANDROID
    if (world_mode_active() && !pmap_magnifier_held)
        return; /* only while its icon is held */
#endif

    long draw_tiles = 13;
    long subtile_unscaled = 8;
    const uint32_t minimap_zoom = get_local_minimap_zoom();
    if (minimap_zoom == 128)
    {
        draw_tiles = 6;
        subtile_unscaled = 18;
    } else
    if (minimap_zoom == 256)
    {
        draw_tiles = 9;
        subtile_unscaled = 12;
    } else
    if (minimap_zoom == 512)
    {
        draw_tiles = 12;
        subtile_unscaled = 9;
    } else
    if (minimap_zoom == 1024)
    {
        draw_tiles = 18;
        subtile_unscaled = 6;
    } else
    if (minimap_zoom == 2048)
    {
        draw_tiles = 36;
        subtile_unscaled = 3;
    }
    long draw_tiles_x = draw_tiles;
    long draw_tiles_y = draw_tiles;

    // Sizes of the parchment map on which we're drawing
    // Needed only to figure out map position pointed by cursor
    struct TbRect map_area;
    long block_size = get_parchment_map_area_rect(&map_area);
    // Mouse coordinates
    long mouse_x = GetMouseX();
    long mouse_y = GetMouseY();

    // zoom box block size
    const int subtile_size = scale_value_for_resolution(subtile_unscaled);

    // Drawing coordinates
    long scrtop_x = mouse_x + scale_value_for_resolution(24);
    long scrtop_y = mouse_y + scale_value_for_resolution(24);
#ifdef KFX_ANDROID
    if (world_mode_active())
    {
        /* up and left of the finger */
        scrtop_x = mouse_x - scale_value_for_resolution(24) - draw_tiles_x * subtile_size;
        scrtop_y = mouse_y - scale_value_for_resolution(24) - draw_tiles_y * subtile_size;
    }
#endif
    if (scrtop_x > MyScreenWidth-draw_tiles_x*subtile_size)
      scrtop_x = MyScreenWidth-draw_tiles_x*subtile_size;
    if (scrtop_x < 0)
        scrtop_x = 0;
    if (scrtop_y > MyScreenHeight-draw_tiles_y*subtile_size)
      scrtop_y = MyScreenHeight-draw_tiles_y*subtile_size;
    if (scrtop_y < 0)
        scrtop_y = 0;
    // Source map coordinates
    int stl_x = STL_PER_SLB * (mouse_x / pixel_size - map_area.left) / block_size - draw_tiles_x / 2;
    int stl_y = STL_PER_SLB * (mouse_y / pixel_size - map_area.top) / block_size - draw_tiles_y / 2;
    /* Endless worlds (the user, 2026-11-19, on PC and Android): over a part of the world that is not loaded the
       magnifier shows that part as the map does, unexplored, rather than vanishing (which looked like a bug) */
    TbBool blank = false;
    const TbBool show_anyway = world_mode_active();
    if (world_mode_active())
    {
        /* the full-screen map zoomed in past its default: the map shows enough, the box would only cover it */
#ifndef KFX_ANDROID
        if (pmap_zoom > PMAP_ZOOM_DEFAULT + 1)
            return;
#endif
        if ((mouse_x / pixel_size < map_area.left) || (mouse_x / pixel_size >= map_area.right)
         || (mouse_y / pixel_size < map_area.top) || (mouse_y / pixel_size >= map_area.bottom))
            return;
        MapSubtlCoord cx, cy;
        pmap_point_to_subtile(mouse_x / pixel_size, mouse_y / pixel_size, &cx, &cy);
        stl_x = cx - draw_tiles_x / 2;
        stl_y = cy - draw_tiles_y / 2;
        if ((cx < STL_PER_SLB) || (cy < STL_PER_SLB) || (cx >= game.map_subtiles_x - STL_PER_SLB) || (cy >= game.map_subtiles_y - STL_PER_SLB))
        {
            if (!show_anyway)
                return;
            blank = true;
        }
        /* paged: only where the world is loaded */
        if (!blank && world_paged && (wp_page_of_subtile(cx, cy) == NULL))
        {
            if (!show_anyway)
                return;
            blank = true;
        }
    }
    // Draw only on map area (do not allow zoom box to be empty)
    if ((stl_x < -draw_tiles_x/2) || (stl_x >= game.map_subtiles_x+1-draw_tiles_x/2)
     || (stl_y < -draw_tiles_y/2) || (stl_y >= game.map_subtiles_y+1-draw_tiles_y/2))
    {
        if (!show_anyway)
            return;
        blank = true;
    }

    RendererSetZoomBoxScreenRect(scrtop_x, scrtop_y, scrtop_x + draw_tiles_x*subtile_size, scrtop_y + draw_tiles_y*subtile_size);
    if (blank)
    {
        UIRenderer_SubmitSolidBox(scrtop_x, scrtop_y, draw_tiles_x * subtile_size, draw_tiles_y * subtile_size, PMAP_BACKGROUND);
    } else
    {
        draw_zoom_box_terrain(scrtop_x, scrtop_y, stl_x, stl_y, player->id_number, draw_tiles_x, draw_tiles_y, subtile_size);
        // Draw thing sprites on the map
        draw_zoom_box_things(scrtop_x, scrtop_y, stl_x, stl_y, player->id_number, draw_tiles_x, draw_tiles_y, subtile_size);
    }
    RendererClearZoomBoxScreenRect();
    // Draw sprites surrounding the box, dead-last so they're never covered
    // by the terrain/things content above.
    int bs_units_per_px;
    {
        const struct TbSprite* spr = get_button_sprite(GBS_parchment_map_frame_deco_b_tl);
        bs_units_per_px = (74 * units_per_pixel) / spr->SWidth;
    }
    int beg_x = scrtop_x - scale_value_for_resolution(20);
    int beg_y = scrtop_y - scale_value_for_resolution(24);
    int end_x = scrtop_x - scale_value_for_resolution(46) + draw_tiles_x * subtile_size;
    int end_y = scrtop_y - scale_value_for_resolution(58) + draw_tiles_y * subtile_size;
    UIRenderer_BeginTopOverlay();
    UIRenderer_SubmitButtonSprite(beg_x, beg_y, bs_units_per_px, get_button_sprite(GBS_parchment_map_frame_deco_b_tl));
    UIRenderer_SubmitButtonSprite(end_x, beg_y, bs_units_per_px, get_button_sprite(GBS_parchment_map_frame_deco_b_tr));
    UIRenderer_SubmitButtonSprite(beg_x, end_y, bs_units_per_px, get_button_sprite(GBS_parchment_map_frame_deco_b_bl));
    UIRenderer_SubmitButtonSprite(end_x, end_y, bs_units_per_px, get_button_sprite(GBS_parchment_map_frame_deco_b_br));
    UIRenderer_EndTopOverlay();
}

void redraw_parchment_view(void)
{
  SYNCDBG(5,"Starting");
  if (world_mode_active())
  {
      // Endless world: the map fills the screen (no background), and moves smoothly
      parchment_world_frame();
  } else
  {
      // Load and draw background
      load_parchment_file();
      draw_map_parchment();
  }
  // Draw top view of the map
  draw_2d_map();
  // Draw on-screen GUIs and boxes
  draw_gui();
  gui_draw_all_boxes();
  // Put zoom box and map name
  if (world_mode_active())
  {
      /* Endless (the user, 2026-11-19): the magnifier goes over the hint line and its icon, not under them */
      draw_map_level_name();
      if (!a_menu_window_is_active())
          draw_zoom_box();
      return;
  }
  if (!a_menu_window_is_active())
      draw_zoom_box();
  draw_map_level_name();
}

void redraw_minimal_overhead_view(void)
{
    if (!world_mode_active())
        draw_map_parchment();
    draw_2d_map();
}

void start_local_map_fade(unsigned char view_type)
{
    local_state.map_fade_view_type = PVT_MapFadeOut;
    if (view_type == PVT_MapScreen) {
        local_state.map_fade_view_type = PVT_MapFadeIn;
    }
    local_state.map_fade_turns = min(get_parchment_map_fade_turns(), PARCHMENT_MAP_FADE_MAX_TURNS);
    local_state.map_fade_start_time = get_time_tick_ns();
    local_state.map_fade_prepared = false;
}

float local_map_fade_progress(void)
{
    const int64_t duration = (int64_t)local_state.map_fade_turns * 1000000000 / turns_per_second;
    if (duration <= 0) {
        return 1.0f;
    }
    const float progress = (float)(get_time_tick_ns() - local_state.map_fade_start_time) / duration;
    return min(progress, 1.0f);
}

unsigned char get_local_map_fade(void)
{
    if ((local_state.map_fade_view_type != PVT_None) && (local_map_fade_progress() >= 1.0f)) {
        local_state.map_fade_view_type = PVT_None;
    }
    return local_state.map_fade_view_type;
}

void zoom_to_parchment_map(void)
{
    turn_off_all_window_menus();
    local_state.show_panel = local_state.show_gui;
    if (observer_is_active()) {
        enter_observer_camera();
    }
    turn_off_roaming_menus();
    if (is_observer_camera_active()) {
        fade_observer_camera_view(PVT_MapScreen);
        return;
    }
    set_players_packet_action(get_my_player(), PckA_SaveViewType, PVT_MapScreen, 0, 0, 0);
}

void zoom_from_parchment_map(void)
{
    if (is_observer_camera_active()) {
        fade_observer_camera_view(PVT_DungeonTop);
        return;
    }
    set_players_packet_action(get_my_player(), PckA_LoadViewType, PVT_DungeonTop, 0, 0, 0);
}
/******************************************************************************/
