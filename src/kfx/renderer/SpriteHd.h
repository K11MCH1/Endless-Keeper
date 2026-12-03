/******************************************************************************/
// Endless Keeper - upscaled sprite frames
/******************************************************************************/
/** @file SpriteHd.h
 *     Creature and object frames upscaled 2x (keeperfx.cfg SPRITE_UPSCALING=UPSCALED; OpenGL and Vulkan).
 * @par Purpose:
 *     fxdata/spritehd.dat holds frames of creature.jty upscaled with waifu2x and put back on the game's palette
 *     (tools/sprite-hd/make_sprite_hd.py), as keeper RLE at twice the size, found by the original frame's RLE bytes
 *     (FNV-1a 64, as spritedepth.dat). Where a frame is drawn enlarged, SubmitKeeperSprite hands the renderer the
 *     upscaled frame instead (twice the texels, half the step), so every sprite path draws it unchanged; palette
 *     indices stay, so keeper colours, remaps and darkness work as on the original. Frames not in the file, or
 *     drawn at their size or smaller, stay original.
 */
/******************************************************************************/
#pragma once

#include <stdint.h>

namespace sprite_hd {

struct Frame {
    const uint8_t* rle;   ///< keeper RLE of the upscaled frame
    int scale;            ///< 2: w x scale by h x scale texels
};

/** Game thread: the upscaled version of a frame (rle = its original RLE, w x h) when SPRITE_UPSCALING is on and one
 *  is known. Loads the file on first use. */
bool Find(const uint8_t* rle, int w, int h, Frame& out);

/** Any thread, from the frame decoders: when rle is an upscaled frame (w x h its upscaled size), writes the relief
 *  heights of its original (SPRITE_RELIEF), scaled up, into the decoded RG buffer and returns true; false for any
 *  other frame (then sprite_depth::Apply is used as before). */
bool ApplyDepth(uint8_t* rg, int stride, const uint8_t* rle, int w, int h);

} // namespace sprite_hd
