/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_pastlives.h
 *     Endless Keeper: Past Lives' panel and petals (2026-12-12), the keeper's machine.
 */
/******************************************************************************/
#ifndef WORLD_PASTLIVES_H
#define WORLD_PASTLIVES_H

#include "bflib_basics.h"
#include "bflib_sprite.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

void world_pastlives_wings(int x, int bottom, int height);

/** "Reincarnate or Sacrifice": drawn while this keeper's creature waits on its Temple's pool (each frame). */
void world_pastlives_draw(void);
/** Not drawn this frame (another window in its place): its buttons go too. */
void world_pastlives_hide(void);
/** Its clicks (true: taken). */
TbBool world_pastlives_inputs(void);
/** The pointer on the panel (or its open list): the game's view under it takes no pointer (no Hand, no tooltip). */
TbBool world_pastlives_mouse_over(void);
/** The health flower with the creature's past lives' petals in place of its plain one, in the colour shown (0-7);
 *  NULL: it has none (the plain flower). */
const struct TbSprite *world_pastlives_flower(const struct Thing *thing, int colour);

#ifdef __cplusplus
}
#endif
#endif
