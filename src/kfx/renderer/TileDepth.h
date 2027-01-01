/******************************************************************************/
// Endless Keeper - tile depth maps
/******************************************************************************/
/** @file TileDepth.h
 *     AI-made depth maps for the 3D view's tile textures (keeperfx.cfg RELIEF).
 * @par Purpose:
 *     fxdata/tiledepth.dat holds a 32x32 height for each tile texture the game ships, found by the tile's own
 *     palette indices (FNV-1a 64 of its 1024 bytes), so textures swapped by a level, campaign or mod get theirs
 *     when they match and stay flat when they don't. Made once by tools/tile-depth/make_tile_depth.py with Depth
 *     Anything V2 Small (Apache-2.0). Loaded on first use.
 */
/******************************************************************************/
#pragma once

#include <stdint.h>

namespace tile_depth {

/** How the tile at src (rows stride bytes apart) catches the light, texel by texel (32x32), or nullptr if none is
 *  known: 128 = unchanged, else the shading's step (code - 128) * kStep before the strength (see Bake in the .cpp;
 *  the 3D view's shader turns it into clamp(1 + strength * step, 0.55, 1.5)). Worked out from the heights once per
 *  texture, so the shader reads one texel instead of nine (2026-12-02, Relief was slow). */
const uint8_t* Find(const uint8_t* src, int stride);

/** A code's step per unit (the shader's RELIEF_STEP must match). */
constexpr float kStep = 0.8f / 127.0f;

/** Colour marks stay flat even when a tile has relief. One bit per texel,
 *  plus empty rows above and below for the one-texel rim. */
class OwnerMarks {
public:
    void Compare(const uint8_t* a, const uint8_t* b, int stride);
    void Flatten(uint8_t* dst, int stride) const;
private:
    uint32_t rows[34] = {};
};

/** Forgets the per-pointer cache (the level's textures were loaded again). */
void ForgetCache();

/** Whether the file was found and read. */
bool Available();

} // namespace tile_depth
