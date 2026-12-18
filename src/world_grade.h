/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_grade.h
 *     Endless worlds: the colour grade of each biome (keeperfx.cfg COLOUR_GRADING).
 * @par Purpose:
 *     The user, 2026-12-02: "Colour grading per biome: a slightly different mood for each biome". The renderer asks
 *     once a frame on the game thread for the grade of the ground the camera looks at; a change of biome is eased in
 *     over about a second. Outside endless worlds the grade is a mild, neutral one. The same lookup gives the depth fog's
 *     colour (keeperfx.cfg DEPTH_FOG): each biome's own dark haze.
 */
/******************************************************************************/
#ifndef DK_WORLD_GRADE_H
#define DK_WORLD_GRADE_H

#ifdef __cplusplus
extern "C" {
#endif

/** A grade: lift (added in the shadows), gain (multiplied in the highlights), saturation and contrast (1 = as is). */
struct WorldGrade {
    float lift[3];
    float gain[3];
    float saturation;
    float contrast;
    float fog[3];   /* the depth fog's colour */
};

/** Game thread, once a frame: the grade for the camera's ground now. */
void world_grade_current(struct WorldGrade *out);
/** Local camera's Dark Forest shade and mist. */
float world_forest_shade(void);
int world_forest_center(long *x, long *y);
void forest_mist_view(float view[20]);
/** Server, each turn: the biome under each keeper's view, for joined games (whose own generator isn't the world's). */
void world_grade_server_turn(void);
/** The biome the grade was last set by on a joined game (its server's biome under the view): -2 none yet, -1 none
 *  there. For the rule tests (world_ruletest.c). */
int world_grade_biome_used(void);
/** The heat shimmer (keeperfx.cfg HEAT_SHIMMER): out[block] = 1 for each texture block a lava cube uses (cubes.cfg
 *  Properties = LAVA; lava floors use the same blocks), for the first count blocks. Works in any level. */
void world_grade_heat_tiles(unsigned char *out, int count);
/** out[t] = 1 for each texture block an ice cube shows (cubes.cfg names ICE_...: the Ice slab, ICE_SHADER). */
void world_grade_ice_tiles(unsigned char *out, int count);
/** ICE_SHADER edges: slabs x0..x1-1 of rows y0..y1-1 into a wrapping n x n map, a byte a slab (at (x mod n, y mod n)):
 *  1 an Ice slab, 2 snow (a path in the WINTER texture pack), as this player has seen them (unrevealed: neither).
 *  Returns how many changed. */
int world_grade_ground_mask(unsigned char *bin, int n, long x0, long x1, long y0, long y1);
void world_grade_water_tiles(unsigned char *out, int count);
/** Repairs stock tile textures that don't read in the game (see world_grade.c), on the loaded block memory:
 *  `variations` sets of `variation_bytes` each, every set as its file (tiles 8 to a 256-pixel row). */
void world_texture_fixups(unsigned char *mem, int variations, long variation_bytes);

#ifdef __cplusplus
}
#endif

#endif
