/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_particles.h
 *     Particles over the 3D view (keeperfx.cfg PARTICLES): embers rising from lava, dust where Imps dig and where
 *     ground is dug out, sparks where creatures are hurt, glowing motes round Keepsakes diamonds.
 * @par Purpose:
 *     Purely for the eye: watched from what the game already does (a slab's health falling, a creature's health
 *     falling), simulated with their own random numbers on real time, never touching the game's state, so the
 *     game plays the same with them on or off. Drawn by the OpenGL and Vulkan renderers; in any level.
 */
/******************************************************************************/
#ifndef DK_WORLD_PARTICLES_H
#define DK_WORLD_PARTICLES_H

#ifdef __cplusplus
extern "C" {
#endif

struct Camera;

/** Game thread, while the isometric view is drawn (its camera set): moves the particles, makes new ones round
 *  the camera (cells_away: how far the view reaches, in subtiles) and hands them to the renderer. */
void world_particles_iso(const struct Camera *cam, long view_cells);

#ifdef __cplusplus
}
#endif

#endif
