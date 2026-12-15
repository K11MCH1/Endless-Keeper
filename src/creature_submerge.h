/******************************************************************************/
// Endless Keeper (private): moving underwater.
/******************************************************************************/
/** @file creature_submerge.h
 *     Creature property SUBMERGE (the Sahuagin): waits under water, drags down what walks over it.
 */
/******************************************************************************/
#ifndef DK_CREATURE_SUBMERGE_H
#define DK_CREATURE_SUBMERGE_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

enum SubmergeLooks {
    SubLook_Solid = 0,
    SubLook_Faded,       /* deep in the water: drawn see-through */
    SubLook_Hidden,      /* under water: not drawn */
};

/* The creature property SUBMERGE (kept beside the model flags, which are full). */
void creature_submerge_set_model(long model, TbBool on);
TbBool creature_submerge_model(long model);
/* Under water or dragging (CCSpl_Submerged). */
TbBool creature_is_submerged(const struct Thing *thing);
/* Under water, dragging or dragged: not hit, not fought. */
TbBool creature_submerge_untouchable(const struct Thing *thing);
/* 0 none, else the phase (creature_submerge.c). */
int creature_submerge_phase(const struct Thing *thing);
/* How the creature is drawn (every machine: read from the save's state). */
int creature_submerge_look(const struct Thing *thing);
/* The sprite to show while under water, dragging or dragged; false: the usual pick. */
TbBool creature_submerge_anim(const struct Thing *thing, unsigned short *gfx, long *speed);
/* The frame (of max_frames) its submerge animation shows this turn, or -1 to let the animation run by itself: the
 * dive is timed to the leap, not to an animation speed. */
int creature_submerge_anim_frame(const struct Thing *thing, int max_frames);
/* Sends a wild one under at its place (at_once: already under, no dive; a pack bringing it). */
TbBool creature_submerge_begin(struct Thing *thing, TbBool at_once);
/* Each game turn per creature, after its move (the server; nothing on a thin client). */
void creature_submerge_after_move(struct Thing *thing);
struct Camera;
/** WATER_SHADER on a graphics card: the shadows and bubbles are drawn in the water by the shader, so their sprites
 *  are not (true for those). */
TbBool creature_submerge_sign_in_water(const struct Thing *thing);
/** Each frame (the drawing): the shadows and bubbles near the camera to the water shader (RendererSetWaterMarks);
 *  base: the ground map's texels are measured from it (engine_render.c water_map_base). */
void creature_submerge_water_marks(const struct Camera *cam, double base_x, double base_y);
/* The user's chance of a grab, in percent: 100 at the prey's level or lower, 10 less a level above. */
int creature_submerge_grab_chance(int own_level, int prey_level);

#ifdef __cplusplus
}
#endif
#endif
