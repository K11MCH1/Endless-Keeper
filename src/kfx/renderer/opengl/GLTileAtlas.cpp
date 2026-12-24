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
#include <atomic>
#include <mutex>
#include <cstdlib>
#include <cstring>
#include "post_inc.h"

/******************************************************************************/

/******************************************************************************/
// Endless Keeper (2026-12-03): which layer each tile set has

static std::atomic<int>      s_set_layer[TEXTURE_VARIATIONS_COUNT]; // layer + 1; 0 = none yet
static std::atomic<int>      s_set_count{0};
static std::atomic<uint32_t> s_set_mask{0};
static std::mutex            s_set_mutex;
static std::atomic<uint32_t> s_set_changed{0};

int TileAtlas_SetLayer(int set)
{
    if ((set < 0) || (set >= TEXTURE_VARIATIONS_COUNT))
        set = 0;
    const int known = s_set_layer[set].load(std::memory_order_acquire);
    if (known > 0)
        return known - 1;
    std::lock_guard<std::mutex> guard(s_set_mutex);
    int l = s_set_layer[set].load();
    if (l > 0)
        return l - 1;
    l = s_set_count.load();
    s_set_mask.fetch_or(1u << set);
    s_set_layer[set].store(l + 1, std::memory_order_release);
    s_set_count.store(l + 1);
    return l;
}

int TileAtlas_SetCount(void) { return s_set_count.load(); }
uint32_t TileAtlas_SetMask(void) { return s_set_mask.load(); }

void TileAtlas_SetChanged(int set)
{
    if ((set >= 0) && (set < TEXTURE_VARIATIONS_COUNT))
        s_set_changed.fetch_or(1u << set);
}

uint32_t TileAtlas_TakeChanged(void) { return s_set_changed.exchange(0); }

/******************************************************************************/

GpuTextureDesc GLTileAtlas::atlas_desc(int layers, const char* name) const
{
    GpuTextureDesc desc;
    desc.width = k_atlas_w;
    desc.height = k_atlas_h;
    desc.array_layers = layers;
    desc.format = GpuTextureFormat::R8;
    desc.min_filter = GpuTextureFilter::Nearest;
    desc.mag_filter = GpuTextureFilter::Nearest;
    desc.wrap = GpuTextureWrap::Clamp;
    desc.debug_name = name;
    return desc;
}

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

    /* the level's own set (0) has a layer from the start; room for a few more before the first growth */
    TileAtlas_SetLayer(0);
    m_capacity = 4;
    while ((m_capacity < TileAtlas_SetCount()) && (m_capacity < TEXTURE_VARIATIONS_COUNT))
        m_capacity *= 2;
    m_texture_handle = m_resource_mapper->RequestCreateTexture(atlas_desc(m_capacity, "tile_atlas_array"));
    if (m_resource_mapper->ResolveTexture(m_texture_handle) == nullptr)
    {
        ERRORLOG("GLTileAtlas::Init — tile atlas array texture realization failed");
        return false;
    }

    InitDepth();
    m_built_mask = 0;
    m_initialized = true;
    Sync();
    SYNCLOG("Tile atlas: %d tile set(s) drawn so far, %d layers made (a layer is added as sets are first drawn; relief %s)",
            TileAtlas_SetCount(), m_capacity, m_depth_on ? "on" : "off");
    return true;
}

void GLTileAtlas::GrowAtFlip()
{
    // (a set is given its layer while the game thread builds a frame; this runs before that frame is drawn, so a
    // new set is in the atlas the first time it is drawn; the old textures are freed once the GPU is past them)
    if (!m_initialized || (m_resource_mapper == nullptr))
        return;
    const int most = (m_most_layers > 0) ? m_most_layers : TEXTURE_VARIATIONS_COUNT;
    int layers = m_capacity;
    if (m_restore_layers > 0)
    {
        layers = m_restore_layers;
        m_restore_layers = 0;
    }
    else
        while ((layers < TileAtlas_SetCount()) && (layers < most))
            layers *= 2;
    layers = std::min(layers, most);
    const bool remake = (layers != m_capacity);
    if (remake)
    {
        SYNCLOG("Tile atlas: %d tile sets drawn, %d -> %d layers (%.0f MiB)", TileAtlas_SetCount(), m_capacity, layers,
                (double)layers * k_atlas_w * k_atlas_h * ((m_depth_handle != kInvalidGpuResource) ? 2 : 1) / (1024.0 * 1024.0));
        m_texture_handle = m_resource_mapper->RequestReloadTexture(m_texture_handle, atlas_desc(layers, "tile_atlas_array"));
        m_previous_capacity = m_capacity;
        m_capacity = layers;
    }
    if ((m_depth_handle != kInvalidGpuResource) && (remake || m_depth_resize))
        m_depth_handle = m_resource_mapper->RequestReloadTexture(m_depth_handle, atlas_desc(m_capacity, "tile_depth_array"));
    if (remake || m_depth_resize)
    {
        m_depth_resize = false;
        m_remade = true;
    }
}

void GLTileAtlas::Sync()
{
    if (!m_initialized || (block_ptrs[0] == nullptr) || (m_resource_mapper == nullptr))
        return;
    if (m_remade)
    {
        m_remade = false;
        m_built_mask = 0;   // the new textures are empty: every set is uploaded again
        if (m_resource_mapper->ResolveTexture(m_texture_handle) == nullptr)
        {
            if (m_previous_capacity < m_capacity)   // (a bigger one refused: back to the size that worked)
            {
                WARNLOG("Tile atlas: %d layers refused (out of video memory?); back to %d", m_capacity, m_previous_capacity);
                m_most_layers = m_previous_capacity;
                m_restore_layers = m_previous_capacity;
            }
            else
                ERRORLOG("Tile atlas: even %d layers were refused; the world draws without tiles", m_capacity);
            return;
        }
        InitDepth();   // (relief stays off if its texture was refused)
    }
    const int count = TileAtlas_SetCount();
    if (count > m_capacity)
    {
        static bool warned = false;
        if (!warned && (m_capacity >= ((m_most_layers > 0) ? m_most_layers : TEXTURE_VARIATIONS_COUNT)))
        {
            WARNLOG("Tile atlas: no room for a %dth tile set; sets past layer %d draw blank", count, m_capacity);
            warned = true;
        }
    }
    m_built_mask &= ~TileAtlas_TakeChanged();   // sets loaded since (texture_set_ensure)
    const uint32_t todo = TileAtlas_SetMask() & ~m_built_mask;
    if (todo == 0)
        return;
    for (int v = 0; v < TEXTURE_VARIATIONS_COUNT; v++)
        if ((todo & (1u << v)) && (TileAtlas_SetLayer(v) < m_capacity))
        {
            BuildVariation(v);
            m_built_mask |= (1u << v);
        }
    if (LayersUsed() > m_peak)
        m_peak = LayersUsed();
    FinishUploads();
}

void GLTileAtlas::FinishUploads()
{
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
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
        m_depth_handle = m_resource_mapper->RequestCreateTexture(atlas_desc(m_capacity, "tile_depth_array"));
    const GLTexture* dt = m_resource_mapper->ResolveTexture(m_depth_handle);
    if ((dt != nullptr) && (dt->array_layers != m_capacity))
    {
        /* (relief turned on after the atlas grew: the depth array is remade to match at the next flip; flat until) */
        m_depth_resize = true;
        return;
    }
    m_depth_on = (dt != nullptr);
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
    m_built_mask = 0;
    m_peak = 0;
    m_initialized = false;
    m_remade = false;
    m_depth_resize = false;
    m_restore_layers = 0;
}

void GLTileAtlas::Rebuild()
{
    if (!m_initialized || block_ptrs[0] == nullptr) return;
    InitDepth(); /* (forgets the depth cache; relief may have been turned on since) */
    m_built_mask = 0;
    m_peak = 0;
    Sync();
}

void GLTileAtlas::UpdateAnimatedTiles()
{
    if (!m_initialized) return;
    /* only the sets in the atlas (was all 32: 16 MiB uploaded each animation step, mostly sets nobody drew) */
    for (int v = 0; v < TEXTURE_VARIATIONS_COUNT; v++)
        if (m_built_mask & (1u << v))
            BuildAnimatedStrip(v);
    FinishUploads();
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

    UploadFull(TileAtlas_SetLayer(variation));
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

    UploadAnimatedStrip(TileAtlas_SetLayer(variation), y_offset, h_pixels);
}

/******************************************************************************/
// TileAtlasPacker upload hooks

void GLTileAtlas::UploadFull(int layer)
{
    if (m_resource_mapper == nullptr) return;
    const GLTexture* const tex = m_resource_mapper->ResolveTexture(m_texture_handle);
    if (tex == nullptr) return;

    glBindTexture(GL_TEXTURE_2D_ARRAY, tex->id);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0,
                    0, 0, layer,
                    k_atlas_w, k_atlas_h, 1,
                    GL_RED, GL_UNSIGNED_BYTE,
                    m_r8_scratch);
    const GLTexture* const dtex = m_depth_on ? m_resource_mapper->ResolveTexture(m_depth_handle) : nullptr;
    if (dtex != nullptr)
    {
        glBindTexture(GL_TEXTURE_2D_ARRAY, dtex->id);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, k_atlas_w, k_atlas_h, 1, GL_RED, GL_UNSIGNED_BYTE,
                        m_depth_scratch);
    }
}

void GLTileAtlas::UploadAnimatedStrip(int layer, int y_offset, int h_pixels)
{
    if (m_resource_mapper == nullptr) return;
    const GLTexture* const tex = m_resource_mapper->ResolveTexture(m_texture_handle);
    if (tex == nullptr) return;

    glBindTexture(GL_TEXTURE_2D_ARRAY, tex->id);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0,
                    0, y_offset, layer,
                    k_atlas_w, h_pixels, 1,
                    GL_RED, GL_UNSIGNED_BYTE,
                    m_r8_scratch);
    // (no relief upload here: animated tiles are unshaded, so the depth array never changes with the animation)
}
