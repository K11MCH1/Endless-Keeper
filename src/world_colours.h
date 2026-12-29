/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_colours.h
 *     Endless world: the colours each machine shows its player.
 * @par Purpose:
 *     Viewer-relative presentation. Self is red, other Keepers use the saved
 *     colour order regardless of alliance. Heroes, neutral and Undead keep
 *     their own colours. Stock levels keep the original dungeon colours.
 */
/******************************************************************************/
#ifndef DK_WORLD_COLOURS_H
#define DK_WORLD_COLOURS_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Refresh the local presentation from Social identities and their saved colour order. */
void world_colours_turn(void);
/** Test hook: logs whether the local player can drop a creature on its ally's floor. */
void world_colours_test_drop(void);
void world_colours_test_grab(void);
/** Test hook (KFX_WORLD_FLOWERCOLS): the local player has met this keeper now (the next colour of the cycle). */
void world_colours_test_meet(PlayerNumber plyr_idx);
/** Clear presentation caches on a new level or load. Social restores the colour order. */
void world_colours_reset(void);
/** The colour index this machine shows for a player (get_player_color_idx outside endless levels). */
unsigned char world_display_colour(PlayerNumber plyr_idx);
/** Lobby colours before player slots exist. Seat zero is local, the others follow the Keeper cycle. */
void world_preview_colour_rgb(unsigned char seat, uint8_t rgb[3]);
/** True-colour surfaces use the same family as indexed artwork. */
TbBool world_display_colour_rgb(PlayerNumber plyr_idx, uint8_t *r, uint8_t *g, uint8_t *b);
unsigned char world_display_palette_colour(PlayerNumber plyr_idx);
unsigned char world_display_path_colour(PlayerNumber plyr_idx);
unsigned char world_display_flash_colour(PlayerNumber plyr_idx);
unsigned char world_display_dot_colour(PlayerNumber p, TbBool bright);
/** Map memory uses the permanent keeper number (one-based), zero for Black Undead. */
unsigned char world_display_remembered_colour(int32_t keeper, TbBool path);
TbBool world_keeper_name_colour(int32_t keeper, uint8_t rgb[3], uint8_t *pixel);
TbBool world_player_listed(PlayerNumber plyr_idx);
/** A cube as this machine shows it: an owned cube (wall drapes, claimed floor marks, the heart's top...) in the
 *  display colour of its owner. Other cubes are unchanged. */
unsigned short world_display_cube(unsigned short cube_id, MapSubtlCoord x, MapSubtlCoord y);
struct Thing;
TbBool world_team_effect(const struct Thing *thing);
/** The sprite this machine draws a thing with: a coloured object (guard flag, heart flame) in its owner's display
 *  colour. Other things keep their sprite. */
unsigned short world_display_thing_sprite(const struct Thing *thing);
/** The cube's look as this machine shows it (draw code only; building columns keeps the true cube). */
#define get_display_cube_stats(cube, x, y) get_cube_model_stats(world_display_cube((cube), (x), (y)))

#ifdef __cplusplus
}
#endif
#endif
