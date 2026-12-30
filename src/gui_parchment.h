/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file gui_parchment.h
 *     Header file for gui_parchment.c.
 * @par Purpose:
 *     The map parchment screen support functions.
 * @par Comment:
 *     Just a header file - #defines, typedefs, function prototypes etc.
 * @author   Tomasz Lis
 * @date     23 May 2010 - 10 Jun 2010
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#ifndef DK_GUI_PARCHMENT_H
#define DK_GUI_PARCHMENT_H

#include "globals.h"
#include "bflib_basics.h"
#include "net_main.h"

#ifdef __cplusplus
extern "C" {
#endif

/******************************************************************************/
#pragma pack(1)

struct TbRect;
struct Camera;

/******************************************************************************/
extern int parchment_loaded;
extern unsigned char *hires_parchment;

#pragma pack()
/******************************************************************************/
struct DmArena;
void parchment_dm_preview(const struct DmArena *arena, unsigned char *pixels);
void draw_map_parchment(void);
TbBool parchment_copy_background_at(const struct TbRect *bkgnd_area, int m);

void load_parchment_file(void);
void reload_parchment_file(TbBool hires);

void redraw_parchment_view(void);
void redraw_minimal_overhead_view(void);

long get_parchment_map_area_rect(struct TbRect *map_area);
TbBool parchment_point_to_subtile(const long screen_x, const long screen_y, MapSubtlCoord *stl_x, MapSubtlCoord *stl_y);
/** Endless world: dragging the full-screen map with the left mouse button. */
enum ParchmentDrag {
    PDrag_Press,   /**< the button went down */
    PDrag_Move,    /**< it is held */
    PDrag_Release, /**< it came up */
};
/** Feeds the drag; coordinates as for parchment_point_to_subtile. The map follows the mouse once it has moved
 *  further than a click may. Returns true for a release that ends a drag (it is no click). */
TbBool parchment_drag(enum ParchmentDrag what, long screen_x, long screen_y);
/** Endless world: zooms the full-screen map a level in (dir > 0) or out, keeping what is under the screen point
 *  where it is. */
void parchment_zoom(int dir, long screen_x, long screen_y);
/** Android pinch on the full-screen map: zoom by e^log_scale round a screen point, in whole pixels per slab. */
void parchment_pinch(float log_scale, long screen_x, long screen_y);
#ifdef KFX_ANDROID
void world_parchment_magnifier(TbBool held);
TbBool world_parchment_magnifier_icon_at(long x, long y);
TbBool world_parchment_expedition_tap(long x, long y);
#endif
/** The full-screen map's pixels per slab at its zoom. */
long parchment_zoom_block(void);
/** Takes the full-screen map to the next (dir > 0) or the previous battle of the player's creatures. */
void parchment_cycle_battles(int dir);
/** Test hooks: the full-screen map's average draw time in microseconds since the last call (-1: not drawn). */
long parchment_draw_micros(void);
TbBool point_to_overhead_map(const struct Camera *camera, const long screen_x, const long screen_y, int32_t *map_x, int32_t *map_y);

void zoom_from_parchment_map(void);
void zoom_to_parchment_map(void);

void start_local_map_fade(unsigned char view_type);
float local_map_fade_progress(void);
unsigned char get_local_map_fade(void);
/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
