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

#ifdef __cplusplus
}
#endif

#endif
