/******************************************************************************/
// Dungeon Keeper - Renderer Abstraction Layer
/******************************************************************************/
/** @file GLTileAtlas.cpp
 *     Desktop OpenGL tile texture atlas — GL upload implementation.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/opengl/GLTileAtlas.h"
#include "kfx/renderer/opengl/GLResourceMapper.h"

#include "engine_textures.h"   // TEXTURE_VARIATIONS_COUNT
#include "config_keeperfx.h"   // relief_level
#include "kfx/renderer/TileDepth.h"
#include "bflib_basics.h"      // SYNCLOG / ERRORLOG
#include "config_cubes.h"      // ownership groups (keeper colour marks stay unshaded)
#include "game_legacy.h"
#include "player_data.h"       // COLOURS_COUNT
#include "player_instances.h"  // PLAYER_NEUTRAL

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include "post_inc.h"

/******************************************************************************/

bool GLTileAtlas::Init()
{
    if (m_initialized)
        return true;

    if (block_ptrs[0] == nullptr || !level_textures_ready)
    {
        SYNCDBG(7, "GLTileAtlas::Init — level texture data not ready yet");
        return false;
    }

    if (!m_r8_scratch)
    {
        m_r8_scratch = (uint8_t*)malloc((size_t)k_atlas_w * k_atlas_h);
        if (!m_r8_scratch)
        {
            ERRORLOG("GLTileAtlas::Init — failed to allocate R8 scratch buffer");
            return false;
        }
    }

    if (m_resource_mapper == nullptr)
    {
        ERRORLOG("GLTileAtlas::Init — no resource mapper set");
        return false;
    }

    GpuTextureDesc desc;
    desc.width = k_atlas_w;
    desc.height = k_atlas_h;
    desc.array_layers = TEXTURE_VARIATIONS_COUNT;
    desc.format = GpuTextureFormat::R8;
    desc.min_filter = GpuTextureFilter::Nearest;
    desc.mag_filter = GpuTextureFilter::Nearest;
    desc.wrap = GpuTextureWrap::Clamp;
    desc.debug_name = "tile_atlas_array";
    m_texture_handle = m_resource_mapper->RequestCreateTexture(desc);
    if (m_resource_mapper->ResolveTexture(m_texture_handle) == nullptr)
    {
        ERRORLOG("GLTileAtlas::Init — tile atlas array texture realization failed");
        return false;
    }

    InitDepth();
    for (int v = 0; v < TEXTURE_VARIATIONS_COUNT; v++)
        BuildVariation(v);

    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);

    m_initialized = true;
    SYNCLOG("GLTileAtlas: loaded %d variations (%d×%d×%d R8 texture array)",
            TEXTURE_VARIATIONS_COUNT, k_atlas_w, k_atlas_h, TEXTURE_VARIATIONS_COUNT);
    return true;
}

void GLTileAtlas::InitDepth()
{
    m_depth_on = false;
    if ((relief_level == 0) || !tile_depth::Available() || (m_resource_mapper == nullptr))
        return;
    if (m_depth_scratch == nullptr)
        m_depth_scratch = (uint8_t*)malloc((size_t)k_atlas_w * k_atlas_h);
    if (m_depth_scratch == nullptr)
        return;
    if (m_depth_handle == kInvalidGpuResource)
    {
        GpuTextureDesc desc;
        desc.width = k_atlas_w;
        desc.height = k_atlas_h;
        desc.array_layers = TEXTURE_VARIATIONS_COUNT;
        desc.format = GpuTextureFormat::R8;
        desc.min_filter = GpuTextureFilter::Nearest;
        desc.mag_filter = GpuTextureFilter::Nearest;
        desc.wrap = GpuTextureWrap::Clamp;
        desc.debug_name = "tile_depth_array";
        m_depth_handle = m_resource_mapper->RequestCreateTexture(desc);
    }
    m_depth_on = (m_depth_handle != kInvalidGpuResource);
    tile_depth::ForgetCache();
    if (m_depth_on)
        collect_owner_sets();
}

void GLTileAtlas::collect_owner_sets()
{
    m_owner_sets.clear();
    const struct CubesConfig* const conf = &game.conf.cube_conf;
    for (int g = 1; g < CUBE_OWNERSHIP_GROUPS; g++)
        for (int face = 0; face < CUBE_TEXTURES; face++)
        {
            std::vector<int> set;
            for (int c = 0; c < COLOURS_COUNT; c++)
            {
                const unsigned short cube = conf->cube_bits[g][c];
                if ((cube == 0) || (c == PLAYER_NEUTRAL))
                    continue;   // the neutral look has no mark at all (a different texture), not a colour of one
                const struct CubeConfigStats* const st = get_cube_model_stats(cube);
                const int tex = st->texture_id[face];
                if ((tex > 0) && (tex < TEXTURE_BLOCKS_COUNT) && (std::find(set.begin(), set.end(), tex) == set.end()))
                    set.push_back(tex);
            }
            if (set.size() >= 2)
                m_owner_sets.push_back(set);
        }
}

void GLTileAtlas::flatten_owner_marks(int variation)
{
    const int total_tiles = TEXTURE_BLOCKS_COUNT;
    const int src_stride  = (int)(block_count_per_row * k_tile_dim);
    for (const std::vector<int>& set : m_owner_sets)
        for (const int t : set)
        {
            const uint8_t* a = block_ptrs[variation * total_tiles + t];
            if (a == nullptr)
                continue;
            // the texels where this colour's texture differs from another colour's: the mark. A pair that differs
            // nearly everywhere is two different textures (e.g. purple's earth sides), not a mark: left alone.
            uint8_t mark[32][32] = {};
            for (const int u : set)
            {
                const uint8_t* b = (u != t) ? block_ptrs[variation * total_tiles + u] : nullptr;
                if (b == nullptr)
                    continue;
                int differ = 0;
                for (int y = 0; y < 32; y++)
                    for (int x = 0; x < 32; x++)
                        differ += (a[y * src_stride + x] != b[y * src_stride + x]);
                if (differ > 1024 * 8 / 10)
                    continue;
                for (int y = 0; y < 32; y++)
                    for (int x = 0; x < 32; x++)
                        if (a[y * src_stride + x] != b[y * src_stride + x])
                            mark[y][x] = 1;
            }
            // and one texel round it, so its rim keeps its colour too
            uint8_t* dst = m_depth_scratch + (size_t)((t / k_atlas_cols) * k_tile_dim) * k_atlas_w
                                           + (size_t)((t % k_atlas_cols) * k_tile_dim);
            for (int y = 0; y < 32; y++)
                for (int x = 0; x < 32; x++)
                {
                    bool near = false;
                    for (int dy = -1; (dy <= 1) && !near; dy++)
                        for (int dx = -1; (dx <= 1) && !near; dx++)
                        {
                            const int yy = y + dy, xx = x + dx;
                            near = (yy >= 0) && (yy < 32) && (xx >= 0) && (xx < 32) && mark[yy][xx];
                        }
                    if (near)
                        dst[(size_t)y * k_atlas_w + x] = 128;
                }
        }
}

void GLTileAtlas::fill_depth_tile(uint8_t* dst, const uint8_t* src, int src_stride)
{
    const uint8_t* h = tile_depth::Find(src, src_stride);   // baked shading, 128 = none
    for (int y = 0; y < k_tile_dim; y++)
    {
        if (h != nullptr)
            memcpy(dst + (size_t)y * k_atlas_w, h + y * k_tile_dim, k_tile_dim);
        else
            memset(dst + (size_t)y * k_atlas_w, 128, k_tile_dim);
    }
}

GpuResourceHandle GLTileAtlas::GetDepthTextureArray() const
{
    return (m_initialized && m_depth_on) ? m_depth_handle : kInvalidGpuResource;
}

void GLTileAtlas::Free()
{
    if (m_r8_scratch)
    {
        free(m_r8_scratch);
        m_r8_scratch = nullptr;
    }
    if (m_depth_scratch)
    {
        free(m_depth_scratch);
        m_depth_scratch = nullptr;
    }
    m_depth_on = false;
    
    m_initialized = false;
}

void GLTileAtlas::Rebuild()
{
    if (!m_initialized || block_ptrs[0] == nullptr) return;
    tile_depth::ForgetCache();
    for (int v = 0; v < TEXTURE_VARIATIONS_COUNT; v++)
        BuildVariation(v);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
}

void GLTileAtlas::UpdateAnimatedTiles()
{
    if (!m_initialized) return;
    for (int v = 0; v < TEXTURE_VARIATIONS_COUNT; v++)
        BuildAnimatedStrip(v);
}

GpuResourceHandle GLTileAtlas::GetAtlasTextureArray() const
{
    return m_initialized ? m_texture_handle : kInvalidGpuResource;
}

/******************************************************************************/
// TileAtlasPacker build overrides (R8 raw palette-index copy)

void GLTileAtlas::BuildVariation(int variation)
{
    memset(m_r8_scratch, 0, (size_t)k_atlas_w * k_atlas_h);
    if (m_depth_on)
        memset(m_depth_scratch, 128, (size_t)k_atlas_w * k_atlas_h);

    const int total_tiles = TEXTURE_BLOCKS_COUNT;
    const int src_stride  = (int)(block_count_per_row * k_tile_dim);

    for (int tile_id = 0; tile_id < total_tiles; tile_id++)
    {
        const uint8_t* src = block_ptrs[variation * total_tiles + tile_id];
        if (!src) continue;

        const int col      = tile_id % k_atlas_cols;
        const int row      = tile_id / k_atlas_cols;
        uint8_t* dst_row0  = m_r8_scratch + (size_t)(row * k_tile_dim) * k_atlas_w
                                          + (size_t)(col * k_tile_dim);

        for (int y = 0; y < k_tile_dim; y++)
            memcpy(dst_row0 + (size_t)y * k_atlas_w, src + (size_t)y * src_stride, k_tile_dim);
        // animated tiles stay unshaded (left at 128): their frames change every animation tick, and redoing the
        // shading then (all 32 variations, a second upload as big as the tiles') made Relief lag (2026-12-02)
        if (m_depth_on && ((tile_id < TEXTURE_BLOCKS_STAT_COUNT_A) || (tile_id >= TEX_B_START_POINT)))
            fill_depth_tile(m_depth_scratch + (dst_row0 - m_r8_scratch), src, src_stride);
    }
    if (m_depth_on)
        flatten_owner_marks(variation);

    UploadFull(variation);
}

void GLTileAtlas::BuildAnimatedStrip(int variation)
{
    const int first_tile  = TEXTURE_BLOCKS_STAT_COUNT_A;  // 544
    const int last_tile   = TEX_B_START_POINT;             // 999 (exclusive end)
    const int total_tiles = TEXTURE_BLOCKS_COUNT;

    const int first_row = first_tile / k_atlas_cols;
    const int last_row  = (last_tile - 1) / k_atlas_cols;
    const int y_offset  = first_row * k_tile_dim;
    const int h_pixels  = (last_row - first_row + 1) * k_tile_dim;

    memset(m_r8_scratch, 0, (size_t)k_atlas_w * h_pixels);
    // (the relief shading of these rows is left as BuildVariation made it: static tiles shaded, animated ones flat)

    const int src_stride = (int)(block_count_per_row * k_tile_dim);

    // The animated tile range (first_tile..last_tile-1) shares atlas rows with
    // static tiles at both edges: static-A tiles first_row*k_atlas_cols..(first_tile-1)
    // occupy the beginning of first_row, and static-B tiles last_tile..(last_row+1)*k_atlas_cols-1
    // occupy the tail of last_row.  The memset above zeroed those positions, so we
    // must re-fill them here alongside the animated tiles to avoid overwriting them
    // with zeros on every animation tick.
    const int strip_start = first_row * k_atlas_cols;
    const int strip_end   = (last_row + 1) * k_atlas_cols;

    for (int tile_id = strip_start; tile_id < strip_end && tile_id < total_tiles; tile_id++)
    {
        const uint8_t* src = block_ptrs[variation * total_tiles + tile_id];
        if (!src) continue;

        const int col       = tile_id % k_atlas_cols;
        const int strip_row = tile_id / k_atlas_cols - first_row;
        uint8_t* dst_row0   = m_r8_scratch + (size_t)(strip_row * k_tile_dim) * k_atlas_w
                                           + (size_t)(col * k_tile_dim);

        for (int y = 0; y < k_tile_dim; y++)
            memcpy(dst_row0 + (size_t)y * k_atlas_w, src + (size_t)y * src_stride, k_tile_dim);
    }

    UploadAnimatedStrip(variation, y_offset, h_pixels);
}

/******************************************************************************/
// TileAtlasPacker upload hooks

void GLTileAtlas::UploadFull(int variation)
{
    if (m_resource_mapper == nullptr) return;
    const GLTexture* const tex = m_resource_mapper->ResolveTexture(m_texture_handle);
    if (tex == nullptr) return;

    glBindTexture(GL_TEXTURE_2D_ARRAY, tex->id);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0,
                    0, 0, variation,
                    k_atlas_w, k_atlas_h, 1,
                    GL_RED, GL_UNSIGNED_BYTE,
                    m_r8_scratch);
    const GLTexture* const dtex = m_depth_on ? m_resource_mapper->ResolveTexture(m_depth_handle) : nullptr;
    if (dtex != nullptr)
    {
        glBindTexture(GL_TEXTURE_2D_ARRAY, dtex->id);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, variation, k_atlas_w, k_atlas_h, 1, GL_RED, GL_UNSIGNED_BYTE,
                        m_depth_scratch);
    }
}

void GLTileAtlas::UploadAnimatedStrip(int variation, int y_offset, int h_pixels)
{
    if (m_resource_mapper == nullptr) return;
    const GLTexture* const tex = m_resource_mapper->ResolveTexture(m_texture_handle);
    if (tex == nullptr) return;

    glBindTexture(GL_TEXTURE_2D_ARRAY, tex->id);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0,
                    0, y_offset, variation,
                    k_atlas_w, h_pixels, 1,
                    GL_RED, GL_UNSIGNED_BYTE,
                    m_r8_scratch);
    // (no relief upload here: animated tiles are unshaded, so the depth array never changes with the animation)
}
