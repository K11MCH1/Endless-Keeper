/******************************************************************************/
// Dungeon Keeper - Renderer Abstraction Layer
/******************************************************************************/
/** @file ITileAtlas.h
 *     Abstract interface for the GPU tile texture atlas.
 * @par Purpose:
 *     Platform-independent contract for initialising, managing, and querying
 *     the dungeon tile texture atlas.  Implementations (GLTileAtlas,
 *     VitaTileAtlas) inherit this alongside TileAtlasPacker, which supplies
 *     the shared pixel-decoding and UV logic.
 *
 *     This header intentionally does NOT include any GL headers so it can be
 *     included in any translation unit regardless of platform.
 */
/******************************************************************************/
#pragma once

// Pure typedef/handle header -- no GL types, so including it here doesn't
// violate this file's own "no GL headers" contract (see file header above).
#include "kfx/renderer/GpuResourceHandle.h"
#include <cstdint>

/** Endless Keeper (2026-12-03): the tile atlas holds only the tile sets that are drawn. A set gets the next layer the
 *  first time anything draws it (any thread: the world's vertices are built on the game thread); the atlas uploads
 *  the sets that have a layer before each frame is drawn. A set keeps its layer for the rest of the run. */
int      TileAtlas_SetLayer(int set);
int      TileAtlas_SetCount(void);
uint32_t TileAtlas_SetMask(void);
/** A set's pixels changed (loaded on first draw): the atlas uploads it again before the next frame. Any thread. */
void     TileAtlas_SetChanged(int set);
/** Sets changed since the last call (and forgets them). Render thread. */
uint32_t TileAtlas_TakeChanged(void);

/******************************************************************************/

class ITileAtlas {
public:
    virtual ~ITileAtlas() = default;

    /** Build all variation atlases from block_ptrs[] and lbPalette.
     *  Must be called after setup_texture_block_mem() and lbPalette is set.
     *  Returns false if texture allocation fails. */
    virtual bool Init() = 0;

    /** Release all GPU resources.  Safe to call before Init(). */
    virtual void Free() = 0;

    /** Re-upload only the animated tile rows for all variations.
     *  Call before drawing, after update_animating_texture_maps() reports changes. */
    virtual void UpdateAnimatedTiles() = 0;

    /** Return a GPU resource handle for a GL_TEXTURE_2D_ARRAY covering all
     *  variations as layers. kInvalidGpuResource when the platform uses
     *  individual textures instead. */
    virtual GpuResourceHandle GetAtlasTextureArray() const { return kInvalidGpuResource; }

    /** Endless Keeper (RELIEF): the tiles' heights, laid out as the atlas (R8, 128 = flat); invalid when off. */
    virtual GpuResourceHandle GetDepthTextureArray() const { return kInvalidGpuResource; }

    /** Endless Keeper (2026-12-03): game thread, at the world renderer's FlipBuffers (the render thread idle):
     *  room for the tile sets given layers while this frame was built, before it is drawn. */
    virtual void GrowAtFlip() {}

    bool IsInitialized() const { return m_initialized; }

protected:
    bool m_initialized = false;
};

/******************************************************************************/
