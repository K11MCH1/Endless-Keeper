/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_dynlight.h
 *     Coloured dynamic lighting over the 3D view (keeperfx.cfg DYNAMIC_LIGHTING).
 * @par Purpose:
 *     The engine's lights carry no colour: each frame the lights round the camera are given one by what makes
 *     them (torches warm, the heart and heart flames in their colour, spells and shots by their kind), lava adds
 *     its own glow, and each is handed to the renderer as a soft round light at its place and depth. The
 *     renderer adds them up in a light buffer and multiplies the 3D view by it. Visual only; any level.
 */
/******************************************************************************/
#ifndef DK_WORLD_DYNLIGHT_H
#define DK_WORLD_DYNLIGHT_H

#ifdef __cplusplus
extern "C" {
#endif

struct Camera;

/** Game thread, while the isometric view is drawn: hands this frame's coloured lights to the renderer. */
void world_dynlight_iso(const struct Camera *cam, long view_cells);
/** Game thread (VOLUMETRIC_FOG): up to max of the strongest lights near the camera, 8 floats each (x, y in subtiles
 *  from ox, oy; z in cubes; reach in subtiles; r, g, b; strength); returns how many. */
int world_dynlight_fog_pick(const struct Camera *cam, long view_cells, long ox, long oy, float *out, int max);

#ifdef __cplusplus
}
#endif

#endif
