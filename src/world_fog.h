/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_fog.h
 *     Volumetric fog over the dungeon view (keeperfx.cfg VOLUMETRIC_FOG).
 * @par Purpose:
 *     A mist that hangs low over the floors, lit by the light of the ground round it and by the strongest coloured
 *     lights near the camera (walls cast shadows through it), thicker and creeping in graveyards, swirling up round
 *     portals in a pale glowing column, an orange haze over lava and a white one over water. The game thread hands
 *     over the way toward the camera, the lights and a map of the slabs round the camera (what is open floor, where
 *     the sources are); the renderer marches through the mist from each point of the ground to the camera.
 *     Visual only, the dungeon view only; nothing of the game is read in a way that changes it.
 */
/******************************************************************************/
#ifndef DK_WORLD_FOG_H
#define DK_WORLD_FOG_H

#ifdef __cplusplus
extern "C" {
#endif

struct Camera;

/** The floats handed to the renderer each frame (RendererSetVolumetricFog):
 *  [0] 1 when set; [1..3] the way toward the camera (unit; subtiles east, subtiles south, cubes up);
 *  [4..5] the camera's subtile (engine_world_ox, _oy) modulo 768 (the fog map's 256 slabs);
 *  [6] how many lights; [7] unused;
 *  then WORLD_FOG_LIGHTS lights of 8: x, y (subtiles from engine_world_ox, _oy), z (cubes), reach (subtiles),
 *  r, g, b, strength. */
#define WORLD_FOG_LIGHTS 8
#define WORLD_FOG_DATA (8 + 8 * WORLD_FOG_LIGHTS)

/** Game thread, while the isometric view is drawn (after engine_world_ox/_oy are set): this frame's fog data. */
void world_fog_iso(const struct Camera *cam, long view_cells);

/** The fog map's slabs x0..x1-1 of rows y0..y1-1 (each wrapping n x n), into two RGBA layers:
 *  l0: R open floor (255) or not (0: rock, walls, unrevealed), G portal, B graveyard, A lava;
 *  l1: R, G the way to the slab's room's middle (portals; 128 + 4 per subtile), B water, A ice and snow.
 *  Returns how many slabs changed. */
int world_fog_map(unsigned char *l0, unsigned char *l1, int n, long x0, long x1, long y0, long y1);

#ifdef __cplusplus
}
#endif

#endif
