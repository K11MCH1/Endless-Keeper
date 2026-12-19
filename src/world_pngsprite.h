/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_pngsprite.h
 *     Endless Keeper: a PNG made one of the game's palette sprites (2026-12-12: Past Lives' petals, the Champion's crown).
 */
/******************************************************************************/
#ifndef WORLD_PNGSPRITE_H
#define WORLD_PNGSPRITE_H

#include "bflib_basics.h"
#include "bflib_sprite.h"

#ifdef __cplusplus
extern "C" {
#endif

/** fxdata/<fxrel> (a PNG) made a palette sprite: each pixel the game's nearest colour (never colour 0, the clear one),
 *  pixels less than half covered left clear; the picture keeps its size (not cropped). False: no such picture. The
 *  sprite's data is kept for the game's run. */
TbBool world_png_sprite(const char *fxrel, struct TbSprite *spr);
/** A decoded RGBA picture converted to the same palette format. */
TbBool world_rgba_sprite(const unsigned char *pixels, int w, int h, struct TbSprite *spr);
/** Row-major animation. Partial coverage goes in a separate translucent sprite for each frame. */
TbBool world_png_animation(const char *fxrel, int cols, int rows, struct TbSprite *solid, struct TbSprite *glow);

#ifdef __cplusplus
}
#endif
#endif
