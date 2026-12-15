/******************************************************************************/
/** @file world_splash.h
 *     Endless Keeper: water splashes in the colour of the water they come from (see world_splash.c).
 */
/******************************************************************************/
#ifndef WORLD_SPLASH_H
#define WORLD_SPLASH_H
#include "bflib_basics.h"
#ifdef __cplusplus
extern "C" {
#endif
struct Thing;
/** The remap to draw `thing` with when it is a water splash or drip and WATER_SHADER is on (OpenGL or Vulkan): the
 *  water's colour, shaded to `shade` (0-32, 32 or less than 0: none); NULL otherwise. Game thread. */
const unsigned char *world_water_splash_remap(const struct Thing *thing, int shade);
/* The Sahuagin's skin in blue-grey (2026-12-15): its sprite's greens recoloured, the shading kept; NULL for any other
 * thing. shade: 0-32 (32 unshaded). */
const unsigned char *world_creature_skin_remap(const struct Thing *thing, int shade);
#ifdef __cplusplus
}
#endif
#endif
