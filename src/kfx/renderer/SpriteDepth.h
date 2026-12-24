/******************************************************************************/
// Endless Keeper - sprite depth maps
/******************************************************************************/
/** @file SpriteDepth.h
 *     AI-made height maps for creature and object frames (keeperfx.cfg SPRITE_RELIEF).
 * @par Purpose:
 *     fxdata/spritedepth.dat holds a height per drawn texel of each frame in creature.jty, found by the frame's own
 *     RLE bytes (FNV-1a 64), so frames swapped by a mod get theirs when they match and stay flat when they don't.
 *     Made once by tools/sprite-depth/make_sprite_depth.py with Depth Anything V2 Small (Apache-2.0). The heights
 *     go into the sprite atlas's coverage byte (G): 0 = clear, 128 + height in half texels when drawn, so every
 *     "g < 0.5" coverage test stays as it was and the atlas needs no more memory.
 */
/******************************************************************************/
#pragma once

#include <stdint.h>

namespace sprite_depth {

// Render thread only. Finish before handing immutable height data to workers.
void StartLoading();
void FinishLoading();
bool ReadyForWorker();

/** After decoding a frame into an RG buffer (rows stride bytes apart, G = 255 where drawn): writes the frame's
 *  heights into G when SPRITE_RELIEF is on and the frame is known. rle = the frame's RLE data. */
void Apply(uint8_t* rg, int stride, const uint8_t* rle, int w, int h);

/** The frame's key: FNV-1a 64 of its RLE bytes (w x h rows); ok = false when the data runs past its bound. */
uint64_t FrameHash(const uint8_t* rle, int w, int h, bool* ok);

/** As Apply for a frame drawn upscaled (SpriteHd.h): the heights of the original frame (key hash, ow x oh), blended
 *  up to scale x its size and multiplied by scale, into an RG buffer of the upscaled frame. */
void ApplyScaled(uint8_t* rg, int stride, uint64_t hash, int ow, int oh, int scale);

} // namespace sprite_depth
