/******************************************************************************/
// Dungeon Keeper - Renderer Abstraction Layer
/******************************************************************************/
/** @file GLTileAtlas.h
 *     Desktop OpenGL tile texture atlas (GL_TEXTURE_2D_ARRAY).
 * @par Purpose:
 *     Inherits TileAtlasPacker (shared pixel-decode + UV logic) and
 *     ITileAtlas (platform-neutral interface).  Provides desktop OpenGL 3.3
 *     texture allocation and upload implementations.
 *
 *     All 32 variations are stored as layers of a single GL_TEXTURE_2D_ARRAY
 *     (2048×1024×32, GL_R8).  This allows the world renderer to draw all
 *     tile geometry in one draw call regardless of how many variations are
 *     visible, passing the variation index as a per-vertex attribute.
 *     Called by GLWorldViewRenderer and RendererOpenGL.
 */
/******************************************************************************/
#pragma once

#include "kfx/renderer/opengl/GLFunctions.h"
#include "kfx/renderer/TileAtlasPacker.h"
#include "kfx/renderer/ITileAtlas.h"
#include "kfx/renderer/GpuResourceHandle.h"

#include <vector>

class GLResourceMapper;

class GLTileAtlas : public TileAtlasPacker, public ITileAtlas {
public:
    GLTileAtlas() = default;
    ~GLTileAtlas() override { Free(); }

    GLTileAtlas(const GLTileAtlas&)            = delete;
    GLTileAtlas& operator=(const GLTileAtlas&) = delete;

    /** Must be called before Init(). Not owned; must outlive this. */
    void SetResourceMapper(GLResourceMapper* mapper) { m_resource_mapper = mapper; }

    // ITileAtlas
    bool              Init() override;
    void              Free() override;
    virtual void              Rebuild();
    void              UpdateAnimatedTiles() override;
    GpuResourceHandle GetAtlasTextureArray() const override;
    GpuResourceHandle GetDepthTextureArray() const override;

protected:
    // TileAtlasPacker build overrides — use R8 raw index copy instead of RGBA8 decode
    void BuildVariation(int variation) override;
    void BuildAnimatedStrip(int variation) override;

    // TileAtlasPacker upload hooks
    void UploadFull(int variation) override;
    void UploadAnimatedStrip(int variation, int y_offset, int h_pixels) override;

protected:
    GLResourceMapper* m_resource_mapper = nullptr;
    GpuResourceHandle m_texture_handle = kInvalidGpuResource; // GL_TEXTURE_2D_ARRAY: 2048×1024×32 R8
    uint8_t* m_r8_scratch = nullptr;  // R8 (1 byte/pixel) CPU scratch; replaces m_rgba_scratch
    // Endless Keeper (RELIEF): the tiles' heights, as the atlas
    GpuResourceHandle m_depth_handle = kInvalidGpuResource;
    uint8_t* m_depth_scratch = nullptr;
    bool m_depth_on = false;
    /** After the atlas texture is made (both backends): the depth texture and its scratch, if RELIEF is on. */
    void InitDepth();
    /** One tile's shading into the depth scratch (dst: its top-left there). */
    void fill_depth_tile(uint8_t* dst, const uint8_t* src, int src_stride);
    /** The tile textures that differ only by keeper colour (cubes.cfg ownership groups), set by set. */
    std::vector<std::vector<int>> m_owner_sets;
    void collect_owner_sets();
    /** A keeper's colour mark (wall-top gem, claimed-floor emblem, banner) is never shaded by relief, so it shows
     *  as it always did (user 2026-12-02: the enemy keeper's emblem on fortified walls disappeared). */
    void flatten_owner_marks(int variation);
};
