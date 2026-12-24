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

#include "kfx/renderer/GpuResourceDesc.h"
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
    /** The level's textures changed: every set with a layer is built again. */
    void              Rebuild();
    /** Render thread, each frame before drawing: uploads the sets not in the atlas yet. */
    void              Sync();
    int LayersUsed() const { return __builtin_popcount(m_built_mask); }
    int LayerCapacity() const { return m_initialized ? m_capacity : 0; }
    int PeakLayers() const { return m_peak; }
    /** Game thread (FlipBuffers): a texture of more layers when more sets are drawn than it has (doubling, up to
     *  one per set); every set is uploaded into it again. */
    void              GrowAtFlip() override;
    void              UpdateAnimatedTiles() override;
    GpuResourceHandle GetAtlasTextureArray() const override;
    GpuResourceHandle GetDepthTextureArray() const override;

protected:
    // TileAtlasPacker build overrides — use R8 raw index copy instead of RGBA8 decode
    void BuildVariation(int variation) override;
    void BuildAnimatedStrip(int variation) override;

    // TileAtlasPacker upload hooks (the int is the LAYER the set has, not the set)
    void UploadFull(int layer) override;
    void UploadAnimatedStrip(int layer, int y_offset, int h_pixels) override;
    /** After a batch of uploads (OpenGL: unbinds the array). */
    virtual void FinishUploads();

protected:
    GLResourceMapper* m_resource_mapper = nullptr;
    GpuResourceHandle m_texture_handle = kInvalidGpuResource; // GL_TEXTURE_2D_ARRAY: 2048×1024×m_capacity R8
    int      m_peak = 0;
    int      m_capacity   = 0;  // layers the textures have (4, 8, 16, 32: grown as sets are drawn)
    uint32_t m_built_mask = 0;  // sets uploaded into their layer
    GpuTextureDesc atlas_desc(int layers, const char* name) const;
    int      m_most_layers = 0;        // 0: one per set; lower once a bigger texture was refused
    int      m_previous_capacity = 0;  // before the last remake (to go back to if it is refused)
    int      m_restore_layers = 0;     // render thread -> flip: remake at this size (a bigger one was refused)
    bool     m_remade = false;         // flip -> render thread: new textures (check them, upload every set)
    bool     m_depth_resize = false;   // render thread -> flip: the depth texture must follow m_capacity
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
