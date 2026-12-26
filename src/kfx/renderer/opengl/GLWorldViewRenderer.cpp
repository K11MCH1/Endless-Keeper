/******************************************************************************/
// Dungeon Keeper - Renderer Abstraction Layer
/******************************************************************************/
/** @file GLWorldViewRenderer.cpp
 *     OpenGL world-geometry renderer.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/opengl/GLWorldViewRenderer.h"
#include "kfx/renderer/SpriteScale.h"

#include "kfx/renderer/ITileAtlas.h"
#include "kfx/renderer/opengl/GLTileAtlas.h"
#include "kfx/renderer/opengl/GLShaders.h"
#include "kfx/renderer/opengl/GLResourceMapper.h"
#include "kfx/renderer/RenderScale.h"
#include "config_keeperfx.h"   // supersampling_percent, anti_aliasing_on
#include "world_undead.h"
#include "world_stream.h"
#include "world_grade.h"       // world_grade_current, world_grade_heat_tiles
#include "world_fog.h"         // world_fog_map (VOLUMETRIC_FOG)
#include <chrono>
#include <SDL3/SDL.h>                          // SDL_GetTicks (the sprite pages)
#include "kfx/renderer/RendererThread.h"   // ASSERT_GAME_THREAD/ASSERT_RENDER_THREAD
#include "kfx/renderer/RenderThreads.h"    // render_threads_parts/run (the drawing cores)
#include "kfx/renderer/RendererSettings.h" // g_renderer_settings
#include "kfx/renderer/RendererManager.h"  // RendererGetCurrentSpriteOwner/WantsOutline
#include "kfx/renderer/SpriteDepth.h"
#include <atomic>
#include <new>
#include "kfx/renderer/SpriteHd.h"
#include "kfx/profiling/KfxProfiling.h"
// TODO : I really don't like this touching the engine, should really be cleaning this up.
#include "front_simple.h"                   // engine_palette
#include "player_data.h"                    // get_player_color_idx/player_room_colours (outline colour)

#include "engine_buckets.h"   // QKinds enum, BasicQ, BucketKind* structs, buckets[]
#include "engine_render.h"    // BUCKETS_COUNT, orient_to_mapU/V tables
#include "engine_textures.h"  // TEXTURE_BLOCKS_COUNT, TEXTURE_LAND_MARKED_*, block_ptrs[]
#include "creature_graphics.h" // struct KeeperSprite, creature_table[], creature_table_add[]
#include "bflib_render.h"     // struct PolyPoint, render_fade_tables/render_ghost/render_alpha
#include "bflib_vidraw.h"     // vec_window_width/height
#include "bflib_video.h"      // LbPaletteGetReadonly(), pixel_size, Lb_SPRITE_* flags
#include "bflib_basics.h"     // ERRORLOG / SYNCLOG / WARNLOG
#include "vidmode.h"          // pixmap, alpha_sprite_table
#include "player_data.h"      // get_my_player(), PVM_*
#include "local_camera.h"     // get_local_active_camera() (spinning-key gate)
#include "game_legacy.h"      // game.lish.subtile_lightness (lightmap snapshot in FlipBuffers)

#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <vector>
#include <zlib.h>
#include "config.h"            // prepare_file_path (WATER_SHADER)
static bool load_water_tex_file(std::vector<uint8_t>& px, int& size, int& layers);
#include <algorithm>
#include "world_colours.h"
#include "sprite_recolour.h"
#include <cstdio>
#include <vector>
#include <zlib.h>
#include "config.h"   // prepare_file_path (ICE_SHADER's textures)
#include "kfx/renderer/RendererCosts.h"
#include "post_inc.h"

static bool load_ice_tex_file(std::vector<uint8_t>& px, int& size, int& layers);

/******************************************************************************/

GLuint GLWorldViewRenderer::ResolvePaletteTexId() const
{
    const GLTexture* tex = m_resource_mapper ? m_resource_mapper->ResolveTexture(m_palette_tex_handle) : nullptr;
    return tex ? tex->id : 0;
}

GLuint GLWorldViewRenderer::ResolveFadeTexId() const
{
    const GLTexture* tex = m_resource_mapper ? m_resource_mapper->ResolveTexture(m_fade_tex_handle) : nullptr;
    return tex ? tex->id : 0;
}

GLuint GLWorldViewRenderer::ResolveShaderId(GpuResourceHandle handle) const
{
    const GLProgram* prog = m_resource_mapper ? m_resource_mapper->ResolveProgram(handle) : nullptr;
    return prog ? prog->id : 0;
}


/** Max dimension of a keeper-sprite decode buffer (stride for GL_UNPACK_ROW_LENGTH). */
static constexpr int k_kspr_decode_dim = 512;   // (upscaled frames are twice the 255 a frame can be)

/** Scratch buffer used to hold decoded RG pixels (palette index, coverage)
 *  before upload. Stride is always k_kspr_decode_dim pixels so glTexSubImage*()
 *  can use GL_UNPACK_ROW_LENGTH regardless of the sprite's actual width. */
static uint8_t s_kspr_decode_buf[k_kspr_decode_dim * k_kspr_decode_dim * 2];

/** True when the sprite just decoded into s_kspr_decode_buf has black glow
 *  pixels (codes 50-56), which a glow draw subtracts in a second pass. */
static bool decoded_sprite_darkens(const uint8_t* pixels, int w, int h)
{
    for (int y = 0; y < h; ++y)
    {
        const uint8_t* row = pixels + y * k_kspr_decode_dim * 2;
        for (int x = 0; x < w; ++x)
            if (row[x * 2 + 1] != 0 && row[x * 2] >= 50 && row[x * 2] <= 56)
                return true;
    }
    return false;
}

/** Decode keeper-sprite RLE into a stride-k_kspr_decode_dim RG buffer.
 *  Format matches TbSprite.Data: negative cmd = transparent skip, positive
 *  cmd = run of palette-index bytes, 0 = end of row. Every pixel in a run is
 *  opaque, index 0 included, so coverage is stored separately from the index. */
static void decode_keeper_rle(uint8_t* dst, const uint8_t* data, int w, int h)
{
    if (!data || w <= 0 || h <= 0) return;

    for (int y = 0; y < h; ++y)
        memset(dst + y * k_kspr_decode_dim * 2, 0, k_kspr_decode_dim * 2);

    const signed char* sp     = reinterpret_cast<const signed char*>(data);
    const signed char* sp_end = sp + (ptrdiff_t)w * h * 3 + h;  // generous worst-case bound
    for (int y = 0; y < h; ++y) {
        uint8_t* row = dst + y * k_kspr_decode_dim * 2;
        int x = 0;
        while (true) {
            if (sp >= sp_end) {
                WARNLOG("decode_keeper_rle: ran past expected data end at row %d", y);
                return;
            }
            signed char cmd = *sp++;
            if (cmd == 0) break;
            if (cmd < 0) {
                x += (int)(-cmd);
            } else {
                int count = (int)cmd;
                for (int i = 0; i < count; ++i) {
                    if (sp >= sp_end) {
                        WARNLOG("decode_keeper_rle: pixel data past expected end");
                        return;
                    }
                    if (x < w) {
                        row[x * 2]     = (uint8_t)(*sp);
                        row[x * 2 + 1] = 255;
                    }
                    ++sp;
                    ++x;
                }
            }
        }
    }
    if (!sprite_hd::ApplyDepth(dst, k_kspr_decode_dim * 2, data, w, h))
        sprite_depth::Apply(dst, k_kspr_decode_dim * 2, data, w, h);
}

/******************************************************************************/

// One bounded job batch per world pass. The worker never touches the GL/Vk
// context, the atlas allocator, the command vectors or the shared decode
// buffers. The RLE pointers belong to the level and are borrowed only until
// Finish. Draws never wait for a particular sprite: a late one decodes locally.
class SpriteDecodeWorker {
    static constexpr unsigned k_max = 32;
    static constexpr unsigned k_rows = 2048; // 2 MiB at the existing 512-wide stride
    struct Job {
        int32_t id, width, height;
        const uint8_t* data;
        uint8_t* result;
    };
    Job jobs[k_max] = {};
    std::unique_ptr<uint8_t[]> pixels;
    SDL_Semaphore* go = nullptr;
    SDL_Semaphore* done = nullptr;
    SDL_Thread* thread = nullptr;
    std::atomic<unsigned> ready{0};
    std::atomic<bool> cancel{false};
    unsigned count = 0;
    bool stopping = false;
    bool verify = false;
    uint64_t last_misses = ~0ull;
    uint64_t submitted = 0, used = 0, late = 0, compared = 0, errors = 0;
    uint64_t finished = 0, waited = 0, peak = 0;

    static int SDLCALL Run(void* arg)
    {
        auto& self = *static_cast<SpriteDecodeWorker*>(arg);
        for (;;)
        {
            SDL_WaitSemaphore(self.go);
            if (self.stopping) return 0;
            for (unsigned i = 0; i < self.count && !self.cancel.load(std::memory_order_relaxed); ++i)
            {
                const Job& job = self.jobs[i];
                decode_keeper_rle(job.result, job.data, job.width, job.height);
                self.ready.store(i + 1, std::memory_order_release);
            }
            SDL_SignalSemaphore(self.done);
        }
    }
public:
    explicit SpriteDecodeWorker(bool check) : verify(check)
    {
        pixels.reset(new (std::nothrow) uint8_t[k_rows * k_kspr_decode_dim * 2]);
        if (!pixels) return;
        go = SDL_CreateSemaphore(0);
        done = SDL_CreateSemaphore(0);
        if (go && done) thread = SDL_CreateThread(Run, "sprite-decode", this);
    }

    ~SpriteDecodeWorker()
    {
        Finish();
        if (thread)
        {
            stopping = true;
            SDL_SignalSemaphore(go);
            SDL_WaitThread(thread, nullptr);
        }
        if (done) SDL_DestroySemaphore(done);
        if (go) SDL_DestroySemaphore(go);
    }

    bool Available() const { return thread != nullptr; }

    void Begin(const std::vector<IRWorldKeeperSpriteCmd>& cmds, const SpriteCells& cells)
    {
        if (cmds.empty() || !sprite_depth::ReadyForWorker()) return;
        // Do not walk all the commands in a steady scene with no misses.
        const uint64_t misses = cells.Tally().stored + cells.Tally().refused;
        if (misses == last_misses && cells.Frames()) return;
        last_misses = misses;
        unsigned rows = 0;
        for (const auto& cmd : cmds)
        {
            if (count == k_max) break;
            if (cmd.sprite_id < 0 || !cmd.data || cmd.src_w <= 0 || cmd.src_w > k_kspr_decode_dim ||
                cmd.src_h <= 0 || cmd.src_h > k_kspr_decode_dim || rows + cmd.src_h > k_rows ||
                cells.Contains(cmd.sprite_id)) continue;
            unsigned i = 0;
            while (i < count && jobs[i].id != cmd.sprite_id) ++i;
            if (i != count) continue;
            jobs[count++] = {cmd.sprite_id, cmd.src_w, cmd.src_h, cmd.data,
                             pixels.get() + rows * k_kspr_decode_dim * 2};
            rows += cmd.src_h;
        }
        if (!count) return;
        submitted += count;
        ready.store(0, std::memory_order_relaxed);
        cancel.store(false, std::memory_order_relaxed);
        SDL_SignalSemaphore(go);
    }

    const uint8_t* Find(int32_t id, const uint8_t* data, int w, int h, uint8_t* local_pixels,
                        void (*decode)(uint8_t*, const uint8_t*, int, int))
    {
        for (unsigned i = 0; i < count; ++i)
        {
            const Job& job = jobs[i];
            if (id != job.id || data != job.data || w != job.width || h != job.height) continue;
            if (i >= ready.load(std::memory_order_acquire)) { ++late; return nullptr; }
            if (verify)
            {
                decode(local_pixels, data, w, h);
                ++compared;
                if (memcmp(local_pixels, job.result, (size_t)h * k_kspr_decode_dim * 2))
                {
                    ++errors;
                    ERRORLOG("Sprite worker DIFFERENT on frame %d", id);
                    return local_pixels;
                }
            }
            ++used;
            return job.result;
        }
        return nullptr;
    }

    void Finish()
    {
        if (!count) return;
        cancel.store(true, std::memory_order_relaxed);
        const uint64_t start = SDL_GetTicksNS();
        SDL_WaitSemaphore(done);
        const uint64_t elapsed = SDL_GetTicksNS() - start;
        waited += elapsed;
        peak = std::max(peak, elapsed);
        finished += ready.load(std::memory_order_acquire);
        count = 0;
    }

    void Report() const
    {
        SYNCLOG("SpriteAsync %llu %llu %llu %llu %llu %llu %llu %llu",
            (unsigned long long)submitted, (unsigned long long)finished, (unsigned long long)used,
            (unsigned long long)late, (unsigned long long)compared, (unsigned long long)errors,
            (unsigned long long)waited, (unsigned long long)peak);
    }
};

GLWorldViewRenderer::GLWorldViewRenderer() = default;

const uint8_t* GLWorldViewRenderer::decode_sprite_frame(int32_t id, const uint8_t* data, int w, int h,
    uint8_t* local_pixels, void (*decode)(uint8_t*, const uint8_t*, int, int))
{
    if (m_sprite_worker)
    {
        const auto* result = m_sprite_worker->Find(id, data, w, h, local_pixels, decode);
        if (result) return result;
    }
    decode(local_pixels, data, w, h);
    return local_pixels;
}

GLWorldViewRenderer::~GLWorldViewRenderer()
{
    free_gl_resources();
}

/******************************************************************************/

bool GLWorldViewRenderer::init_gl_resources()
{
    if (m_initialized)
        return true;

    if (!compile_world_shaders())
    {
        ERRORLOG("GLWorldViewRenderer: compile_world_shaders failed");
        return false;
    }

    // VAO + dynamic VBO for world geometry
    {
        GpuGeometryBufferDesc geom_desc;
        geom_desc.vertex_stride = (uint32_t)sizeof(WorldVertex);
        geom_desc.attribs = {
            // layout(location=0) vec3 a_pos  — x,y,z at byte offset 0
            { 0, 3, GpuVertexAttribType::Float, 0 },
            // layout(location=1) vec2 a_uv   — u,v at byte offset 12 (after x,y,z)
            { 1, 2, GpuVertexAttribType::Float, 3 * (uint32_t)sizeof(float) },
            // layout(location=2) float a_shade — shade at byte offset 20 (after x,y,z,u,v)
            { 2, 1, GpuVertexAttribType::Float, 5 * (uint32_t)sizeof(float) },
            // layout(location=3) vec2 a_stl — subtile coords at byte offset 24 (after x,y,z,u,v,shade)
            { 3, 2, GpuVertexAttribType::Float, 6 * (uint32_t)sizeof(float) },
            // layout(location=4) float a_camera_z — camera-space depth for perspective correction, byte offset 32
            { 4, 1, GpuVertexAttribType::Float, 8 * (uint32_t)sizeof(float) },
            // layout(location=5) float a_layer — texture array layer (atlas variation), byte offset 36
            { 5, 1, GpuVertexAttribType::Float, 9 * (uint32_t)sizeof(float) },
            // layout(location=6) vec3 aWorldPos — pre-projection world-space position
            { 6, 3, GpuVertexAttribType::Float, 10 * (uint32_t)sizeof(float) },
            // layout(location=7) float a_tile — tile index within the atlas layer
            { 7, 1, GpuVertexAttribType::Float, 13 * (uint32_t)sizeof(float) },
        };
        geom_desc.dynamic = true;
        geom_desc.initial_vertex_capacity = k_initial_verts * sizeof(WorldVertex);
        geom_desc.debug_name = "world_geom";
        m_geom_handle = m_resource_mapper->RequestCreateGeometryBuffer(geom_desc);
        if (m_resource_mapper->ResolveGeometryBuffer(m_geom_handle) == nullptr)
        {
            ERRORLOG("GLWorldViewRenderer: world geometry buffer realization failed");
            return false;
        }
    }

    // Cache uniform locations and bind samplers to fixed texture units
    const GLuint world_shader_id = ResolveShaderId(m_shader_handle);
    glUseProgram(world_shader_id);
    m_loc_tile_atlas = glGetUniformLocation(world_shader_id, "u_tile_atlas");
    glUniform1i(m_loc_tile_atlas, 0);   // GL_TEXTURE0 — R8 palette-index atlas array
    m_loc_palette = glGetUniformLocation(world_shader_id, "u_palette");
    glUniform1i(m_loc_palette, 1);      // GL_TEXTURE1 — 1D RGBA8 palette
   
    m_loc_fullbright    = glGetUniformLocation(world_shader_id, "u_fullbright");
    m_loc_ambient       = glGetUniformLocation(world_shader_id, "u_ambient");
    m_loc_shade_scale   = glGetUniformLocation(world_shader_id, "u_shade_scale");
    m_loc_shade_gamma   = glGetUniformLocation(world_shader_id, "u_shade_gamma");
    m_loc_lighting_mode = glGetUniformLocation(world_shader_id, "u_lighting_mode");
    m_loc_darkness_mode = glGetUniformLocation(world_shader_id, "u_darkness_mode");
    m_loc_fade_table    = glGetUniformLocation(world_shader_id, "u_fade_table");
    m_loc_time          = glGetUniformLocation(world_shader_id, "u_time");
    m_loc_fog_speed     = glGetUniformLocation(world_shader_id, "u_fog_speed");
    m_loc_fog_density   = glGetUniformLocation(world_shader_id, "u_fog_density");
    m_loc_lightmap      = glGetUniformLocation(world_shader_id, "u_lightmap");
    m_loc_missing_tile  = glGetUniformLocation(world_shader_id, "u_missing_tile");
    m_loc_heat_mask     = glGetUniformLocation(world_shader_id, "u_heat_mask");
    m_loc_tile_filter   = glGetUniformLocation(world_shader_id, "u_tile_filter");
    
    glUniform1i(m_loc_fade_table,    3);  // GL_TEXTURE3
    glUniform1f(m_loc_time,          0.0f);
    glUniform1i(m_loc_lightmap,      2);  // GL_TEXTURE2
    glUniform1f(m_loc_missing_tile,  0.0f);
    glUniform1f(m_loc_heat_mask,     0.0f);
    glUniform1i(glGetUniformLocation(world_shader_id, "u_tile_depth"), 4); // GL_TEXTURE4 (RELIEF)
    glUniform1i(glGetUniformLocation(world_shader_id, "u_water_tex"), 7);  // GL_TEXTURE7 (WATER_SHADER)
    glUniform1i(glGetUniformLocation(world_shader_id, "u_ice_tex"), 8);    // GL_TEXTURE8 (ICE_SHADER)
    glUniform1i(glGetUniformLocation(world_shader_id, "u_crust"), 10);
    glUniform1i(glGetUniformLocation(world_shader_id, "u_ground_mask"), 9); // GL_TEXTURE9 (ICE_SHADER edges)
    glUniform1f(glGetUniformLocation(world_shader_id, "u_relief"), 0.0f);
    glUseProgram(0);
    push_shade_uniforms();

    // Lightmap texture — mirrors game.lish.subtile_lightness[] each frame.
    // GL_R16UI stores the raw 0..16128 lightness values; the shader normalises them.
    {
        GpuTextureDesc desc;
        desc.width = MAX_SUBTILES_X;
        desc.height = MAX_SUBTILES_Y;
        desc.format = GpuTextureFormat::R16UI;
        desc.min_filter = GpuTextureFilter::Nearest;
        desc.mag_filter = GpuTextureFilter::Nearest;
        desc.wrap = GpuTextureWrap::Clamp;
        desc.debug_name = "world_lightmap";
        m_lightmap_tex_handle = m_resource_mapper->RequestCreateTexture(desc);
        if (m_resource_mapper->ResolveTexture(m_lightmap_tex_handle) == nullptr)
        {
            ERRORLOG("GLWorldViewRenderer: lightmap texture realization failed");
            return false;
        }
    }

    if (!init_keeper_sprite_shader())
    {
        ERRORLOG("GLWorldViewRenderer: failed to initialise keeper-sprite shader");
        free_gl_resources();
        return false;
    }

    if (!init_shadow_shader())
    {
        WARNLOG("GLWorldViewRenderer: shadow shader unavailable -- creature shadows disabled");
    }

    if (!init_lens_shaders())
    {
        WARNLOG("GLWorldViewRenderer: lens shaders unavailable -- possession lens distortion disabled");
    }
    if (!init_post_shaders())
        WARNLOG("GLWorldViewRenderer: supersampling/anti-aliasing shaders unavailable");

    m_initialized = true;
    SYNCLOG("GLWorldViewRenderer: initialised (VBO %d verts x %u bytes)",
            k_initial_verts, (unsigned)sizeof(WorldVertex));
    return true;
}

/** Pushes the settings-derived subset of the world shader's uniforms from
 *  the current g_renderer_settings. No-op if the world shader hasn't
 *  compiled yet (uniform locations still -1, harmless glUniform on an
 *  unbound program otherwise). */
void GLWorldViewRenderer::push_shade_uniforms()
{
    const GLuint world_shader_id = ResolveShaderId(m_shader_handle);
    if (world_shader_id == 0)
        return;
    glUseProgram(world_shader_id);
    glUniform1f(m_loc_fullbright,    g_renderer_settings.shade_fullbright);
    glUniform1f(m_loc_ambient,       g_renderer_settings.shade_ambient);
    glUniform1f(m_loc_shade_scale,   g_renderer_settings.shade_scale);
    glUniform1f(m_loc_shade_gamma,   g_renderer_settings.shade_gamma);
    glUniform1i(m_loc_lighting_mode, g_renderer_settings.lighting_mode);
    glUniform1i(m_loc_darkness_mode, (dynamic_light_level > 0) ? 0 : g_renderer_settings.darkness_mode);
    glUniform1f(glGetUniformLocation(world_shader_id, "u_shade_max"), (dynamic_light_level > 0) ? 1.6f : 1.0f);
    glUniform1f(m_loc_fog_speed,     g_renderer_settings.fog_speed);
    glUniform1f(m_loc_fog_density,   g_renderer_settings.fog_density);
    glUniform1i(m_loc_tile_filter,   g_renderer_settings.tile_filter);
    m_tile_filter_applied = -1;  // force reapply on next flush
    glUseProgram(0);
}

void GLWorldViewRenderer::RefreshFadeTableAndSettings()
{
    if (m_resource_mapper != nullptr)
    {
        const GLTexture* tex = m_resource_mapper->ResolveTexture(m_fade_tex_handle);
        if (tex != nullptr)
        {
            glBindTexture(GL_TEXTURE_2D, tex->id);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 64, GL_RED, GL_UNSIGNED_BYTE, pixmap.fade_tables);
            glBindTexture(GL_TEXTURE_2D, 0);
        }
    }
    push_shade_uniforms();
}

void GLWorldViewRenderer::free_gl_resources()
{
    free_mesh_resources();
    free_keeper_sprite_resources();
    free_shadow_resources();
    free_lens_resources();

    m_initialized = false;
}

void GLWorldViewRenderer::free_keeper_sprite_resources()
{
    sprite_depth::FinishLoading();
    if (m_sprite_worker) m_sprite_worker->Report();
    m_sprite_worker.reset();
    log_kspr_pages("game close");
    m_kspr_cells.Reset(0);
    m_kspr_clut_remaps.clear();
    m_kspr_clut_used = 1;
    memset(m_kspr_clut_palette_snap, 0, sizeof(m_kspr_clut_palette_snap));
    m_kspr_instances.clear();
    m_kspr_instance_runs.clear();
    m_kspr_outline_instances.clear();
    m_kspr_glow_instances.clear();
}

bool GLWorldViewRenderer::compile_world_shaders()
{
    if (!m_resource_mapper) return false;
    GpuProgramDesc desc;
    desc.vertex_src = WORLD_VERTEX_SHADER;
    desc.fragment_src = WORLD_FRAGMENT_SHADER;
    desc.debug_name = "world";
    m_shader_handle = m_resource_mapper->RequestCreateProgram(desc);
    return m_resource_mapper->ResolveProgram(m_shader_handle) != nullptr;
}

/* LAVA_SHADER's clock (2026-12-05): each moving term of lava_look (GLShaders.h) wrapped at the length after which
 * its noise lattice repeats, worked out in doubles from the seconds, so the lava never jumps; u_time restarts every
 * hour, and once an hour the whole lava jumped. ph[0], ph[1]: the current's flow (lattice of 400 cells); ph[2], ph[3]:
 * its drift (1600, the length every layer carried by it repeats after); ph[4], ph[5]: the swirl (3200); ph[6]: the
 * pulse's angle. The speeds are lava_look's own. */
static void lava_clock(double secs, float ph[8])
{
    ph[0] = (float)std::fmod(secs * 0.010, 400.0);
    ph[1] = (float)std::fmod(secs * 0.008, 400.0);
    ph[2] = (float)std::fmod(secs * 0.018, 1600.0);
    ph[3] = (float)std::fmod(secs * 0.011, 1600.0);
    ph[4] = (float)std::fmod(secs * 0.030, 3200.0);
    ph[5] = (float)std::fmod(secs * 0.026, 3200.0);
    ph[6] = (float)std::fmod(secs * 1.3, 2.0 * 3.14159265358979);
    ph[7] = 0.0f;
}

/******************************************************************************/
// Creature shadows 

namespace {
// GL-side vertex layout for the shadow pass: 7 floats/vertex
// (x, y, u, v, layer, z_ndc, darken). Only used within this section.
struct ShadowGLVertex { float x, y, u, v, layer, z_ndc, darken, umax, vmax, soft; };

std::vector<ShadowGLVertex> s_shadow_verts;
} // namespace

bool GLWorldViewRenderer::init_shadow_shader()
{
    if (!m_resource_mapper) return false;

    GpuProgramDesc prog_desc;
    prog_desc.vertex_src = SHADOW_VERTEX_SHADER;
    prog_desc.fragment_src = SHADOW_FRAGMENT_SHADER;
    prog_desc.debug_name = "shadow";
    m_shadow_shader_handle = m_resource_mapper->RequestCreateProgram(prog_desc);

    const GLProgram* prog = m_resource_mapper->ResolveProgram(m_shadow_shader_handle);
    if (!prog) return false;

    glUseProgram(prog->id);
    m_shadow_loc_viewport = glGetUniformLocation(prog->id, "u_viewport");
    m_shadow_loc_sprite   = glGetUniformLocation(prog->id, "u_sprite");
    glUniform1i(m_shadow_loc_sprite, 0);  // GL_TEXTURE0
    glUseProgram(0);

    // VAO + dynamic VBO: 7 floats/vertex (x, y, u, v, layer, z_ndc, darken)
    GpuGeometryBufferDesc geom_desc;
    geom_desc.vertex_stride = (uint32_t)sizeof(ShadowGLVertex);
    geom_desc.attribs = {
        { 0, 2, GpuVertexAttribType::Float, 0 },
        { 1, 2, GpuVertexAttribType::Float, 2 * (uint32_t)sizeof(float) },
        { 2, 1, GpuVertexAttribType::Float, 4 * (uint32_t)sizeof(float) },
        { 3, 1, GpuVertexAttribType::Float, 5 * (uint32_t)sizeof(float) },
        { 4, 1, GpuVertexAttribType::Float, 6 * (uint32_t)sizeof(float) },
        { 5, 3, GpuVertexAttribType::Float, 7 * (uint32_t)sizeof(float) },
    };
    geom_desc.dynamic = true;
    geom_desc.debug_name = "shadow_geom";
    m_shadow_geom_handle = m_resource_mapper->RequestCreateGeometryBuffer(geom_desc);

    return m_resource_mapper->ResolveGeometryBuffer(m_shadow_geom_handle) != nullptr;
}

void GLWorldViewRenderer::free_shadow_resources()
{
    m_shadow_cmds.clear();
    m_rt_shadow_cmds.clear();
}

/******************************************************************************/
// Possession lens
/******************************************************************************/

bool GLWorldViewRenderer::init_lens_shaders()
{
    if (!m_resource_mapper) return false;

    // Shared unit quad: two triangles covering NDC [-1,1], UV [0,1]. Drawn
    // with glViewport already set to the destination sub-rect (see
    // ResolveLensComposite()), so this one static buffer serves all three
    // passes regardless of where on screen the viewport actually sits.
    static const float k_quad[] = {
        //  x,     y,    u,    v
        -1.0f, -1.0f,  0.0f, 0.0f,
         1.0f, -1.0f,  1.0f, 0.0f,
         1.0f,  1.0f,  1.0f, 1.0f,
        -1.0f, -1.0f,  0.0f, 0.0f,
         1.0f,  1.0f,  1.0f, 1.0f,
        -1.0f,  1.0f,  0.0f, 1.0f,
    };
    {
        GpuGeometryBufferDesc geom_desc;
        geom_desc.vertex_stride = 4 * (uint32_t)sizeof(float);
        geom_desc.attribs = {
            { 0, 2, GpuVertexAttribType::Float, 0 },
            { 1, 2, GpuVertexAttribType::Float, 2 * (uint32_t)sizeof(float) },
        };
        geom_desc.dynamic = false; // static unit quad, content never changes
        geom_desc.initial_vertex_capacity = sizeof(k_quad);
        geom_desc.debug_name = "lens_quad";
        m_lens_quad_geom_handle = m_resource_mapper->RequestCreateGeometryBuffer(geom_desc);
        const GLGeometryBuffer* geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
        if (!geom) return false;
        glBindBuffer(GL_ARRAY_BUFFER, geom->vbo);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(k_quad), k_quad);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }

    bool any_ok = false;

    // Mist
    {
        GpuProgramDesc desc;
        desc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        desc.fragment_src = LENS_MIST_FRAGMENT_SHADER;
        desc.debug_name = "lens_mist";
        m_lens_shader_mist_handle = m_resource_mapper->RequestCreateProgram(desc);
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_lens_shader_mist_handle);
        if (prog)
        {
            glUseProgram(prog->id);
            glUniform1i(glGetUniformLocation(prog->id, "u_scene"), 0);
            glUniform1i(glGetUniformLocation(prog->id, "u_mist"), 1);
            glUniform1i(glGetUniformLocation(prog->id, "u_palette"), 2);
            glUniform1i(glGetUniformLocation(prog->id, "u_index_lookup"), 3);
            glUniform1i(glGetUniformLocation(prog->id, "u_fade_table"), 4);
            m_lens_mist_loc_src_x     = glGetUniformLocation(prog->id, "u_src_x");
            m_lens_mist_loc_view_size = glGetUniformLocation(prog->id, "u_view_size");
            m_lens_mist_loc_pos       = glGetUniformLocation(prog->id, "u_pos");
            m_lens_mist_loc_sec       = glGetUniformLocation(prog->id, "u_sec");
            m_lens_mist_loc_lightness = glGetUniformLocation(prog->id, "u_lightness");
            glUseProgram(0);
            any_ok = true;
        }
        else
        {
            WARNLOG("GLWorldViewRenderer: lens mist shader unavailable");
        }
    }

    // Remap (displacement/flyeye -- same table layout, same shader)
    {
        GpuProgramDesc desc;
        desc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        desc.fragment_src = LENS_REMAP_FRAGMENT_SHADER;
        desc.debug_name = "lens_remap";
        m_lens_shader_remap_handle = m_resource_mapper->RequestCreateProgram(desc);
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_lens_shader_remap_handle);
        if (prog)
        {
            glUseProgram(prog->id);
            glUniform1i(glGetUniformLocation(prog->id, "u_scene"), 0);
            glUniform1i(glGetUniformLocation(prog->id, "u_remap"), 1);
            m_lens_remap_loc_src_x     = glGetUniformLocation(prog->id, "u_src_x");
            m_lens_remap_loc_view_size = glGetUniformLocation(prog->id, "u_view_size");
            glUseProgram(0);
            any_ok = true;
        }
        else
        {
            WARNLOG("GLWorldViewRenderer: lens remap shader unavailable");
        }
    }

    // Overlay
    {
        GpuProgramDesc desc;
        desc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        desc.fragment_src = LENS_OVERLAY_FRAGMENT_SHADER;
        desc.debug_name = "lens_overlay";
        m_lens_shader_overlay_handle = m_resource_mapper->RequestCreateProgram(desc);
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_lens_shader_overlay_handle);
        if (prog)
        {
            glUseProgram(prog->id);
            glUniform1i(glGetUniformLocation(prog->id, "u_scene"), 0);
            glUniform1i(glGetUniformLocation(prog->id, "u_overlay"), 1);
            glUniform1i(glGetUniformLocation(prog->id, "u_palette"), 2);
            glUniform1i(glGetUniformLocation(prog->id, "u_index_lookup"), 3);
            m_lens_overlay_loc_src_x     = glGetUniformLocation(prog->id, "u_src_x");
            m_lens_overlay_loc_view_size = glGetUniformLocation(prog->id, "u_view_size");
            m_lens_overlay_loc_alpha     = glGetUniformLocation(prog->id, "u_alpha");
            glUseProgram(0);
            any_ok = true;
        }
        else
        {
            WARNLOG("GLWorldViewRenderer: lens overlay shader unavailable");
        }
    }

    // Copy (no pixel effect, or the effect's resources are unavailable)
    {
        GpuProgramDesc desc;
        desc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        desc.fragment_src = LENS_COPY_FRAGMENT_SHADER;
        desc.debug_name = "lens_copy";
        m_lens_shader_copy_handle = m_resource_mapper->RequestCreateProgram(desc);
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_lens_shader_copy_handle);
        if (prog)
        {
            glUseProgram(prog->id);
            glUniform1i(glGetUniformLocation(prog->id, "u_scene"), 0);
            m_lens_copy_loc_src_x     = glGetUniformLocation(prog->id, "u_src_x");
            m_lens_copy_loc_view_size = glGetUniformLocation(prog->id, "u_view_size");
            m_lens_copy_loc_blur      = glGetUniformLocation(prog->id, "u_blur");
            glUseProgram(0);
            any_ok = true;
        }
        else
        {
            WARNLOG("GLWorldViewRenderer: lens copy shader unavailable");
        }
    }

    return any_ok;
}

void GLWorldViewRenderer::free_lens_resources()
{
    m_lens_mist_uploaded_version = m_lens_remap_uploaded_version = m_lens_overlay_uploaded_version = 0xFFFFFFFFu;
    m_lens_scene_gt_w = m_lens_scene_gt_h = 0;
    m_lens_remap_gt_w = m_lens_remap_gt_h = 0;
    m_lens_overlay_gt_w = m_lens_overlay_gt_h = 0;

    m_lens_cmd    = IRWorldLensCmd{};
    m_rt_lens_cmd = IRWorldLensCmd{};
    m_ss_gt_w = m_ss_gt_h = m_fxaa_gt_w = m_fxaa_gt_h = 0;
    m_rt_ss_w = m_rt_ss_h = 0;
    m_rt_fxaa = false;
    m_rt_bloom = 0;
    m_bloom_gt_w = m_bloom_gt_h = 0;
    m_fog_gt_w = m_fog_gt_h = 0;
    m_rt_fog = 0;
    m_rt_heat = 0;
    m_rt_heat_mask = false;
    m_rt_dfx = false;
    m_gbuf_gt_w = m_gbuf_gt_h = 0;
    m_rs_x = m_rs_y = 1.0f;
}

/******************************************************************************/
// Endless Keeper: supersampling and anti-aliasing of the 3D view (2026-12-02)
/******************************************************************************/

bool GLWorldViewRenderer::init_post_shaders()
{
    if (!m_resource_mapper) return false;
    bool ok = true;
    {
        GpuProgramDesc desc;
        desc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        desc.fragment_src = POST_DOWNSAMPLE_FRAGMENT_SHADER;
        desc.debug_name = "post_downsample";
        m_post_down_handle = m_resource_mapper->RequestCreateProgram(desc);
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_post_down_handle);
        if (prog)
        {
            glUseProgram(prog->id);
            glUniform1i(glGetUniformLocation(prog->id, "u_scene"), 0);
            m_post_down_loc_dst = glGetUniformLocation(prog->id, "u_dst_size");
            m_post_down_loc_scale = glGetUniformLocation(prog->id, "u_scale");
            glUseProgram(0);
        }
        else
            ok = false;
    }
    {
        GpuProgramDesc desc;
        desc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        desc.fragment_src = POST_FXAA_FRAGMENT_SHADER;
        desc.debug_name = "post_fxaa";
        m_post_fxaa_handle = m_resource_mapper->RequestCreateProgram(desc);
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_post_fxaa_handle);
        if (prog)
        {
            glUseProgram(prog->id);
            glUniform1i(glGetUniformLocation(prog->id, "u_scene"), 0);
            m_post_fxaa_loc_size = glGetUniformLocation(prog->id, "u_size");
            glUseProgram(0);
        }
        else
            ok = false;
    }
    /* bloom: its samplers are set when drawn (units 0 and 1) */
    const char* const bloom_src[7] = { POST_BLOOM_DOWN_FRAGMENT_SHADER, POST_BLOOM_UP_FRAGMENT_SHADER,
                                       POST_BLOOM_COMPOSITE_FRAGMENT_SHADER, POST_GRADE_FRAGMENT_SHADER,
                                       POST_FOG_FRAGMENT_SHADER, POST_HEAT_FRAGMENT_SHADER, POST_DFX_FRAGMENT_SHADER };
    const char* const bloom_name[7] = { "post_bloom_down", "post_bloom_up", "post_bloom_comp", "post_grade", "post_fog",
                                        "post_heat", "post_dfx" };
    GpuResourceHandle* const bloom_handle[7] = { &m_post_bloom_down_handle, &m_post_bloom_up_handle,
                                                 &m_post_bloom_comp_handle, &m_post_grade_handle, &m_post_fog_handle,
                                                 &m_post_heat_handle, &m_post_dfx_handle };
    {
        GpuProgramDesc gdesc;
        gdesc.vertex_src = WORLD_VERTEX_SHADER;
        gdesc.fragment_src = WORLD_GBUF_FRAGMENT_SHADER;
        gdesc.debug_name = "world_gbuf";
        m_gbuf_prog_handle = m_resource_mapper->RequestCreateProgram(gdesc);
        if (m_resource_mapper->ResolveProgram(m_gbuf_prog_handle) == nullptr)
            ok = false;
    }
    {
        GpuProgramDesc desc;
        desc.vertex_src = PARTICLE_VERTEX_SHADER;
        desc.fragment_src = PARTICLE_FRAGMENT_SHADER;
        desc.debug_name = "particle";
        m_particle_handle = m_resource_mapper->RequestCreateProgram(desc);
        if (m_resource_mapper->ResolveProgram(m_particle_handle) == nullptr)
            ok = false;
        GpuProgramDesc ldesc;
        ldesc.vertex_src = PARTICLE_VERTEX_SHADER;
        ldesc.fragment_src = DYN_LIGHT_FRAGMENT_SHADER;
        ldesc.debug_name = "dyn_light";
        m_dyn_light_handle = m_resource_mapper->RequestCreateProgram(ldesc);
        if (m_resource_mapper->ResolveProgram(m_dyn_light_handle) == nullptr)
            ok = false;
        GpuProgramDesc cdesc;
        cdesc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        cdesc.fragment_src = POST_LIGHT_FRAGMENT_SHADER;
        cdesc.debug_name = "post_light";
        m_post_light_handle = m_resource_mapper->RequestCreateProgram(cdesc);
        if (m_resource_mapper->ResolveProgram(m_post_light_handle) == nullptr)
            ok = false;
        GpuGeometryBufferDesc geom_desc;
        geom_desc.vertex_stride = 10 * (uint32_t)sizeof(float);
        geom_desc.attribs = {
            { 0, 3, GpuVertexAttribType::Float, 0 },
            { 1, 2, GpuVertexAttribType::Float, 3 * (uint32_t)sizeof(float) },
            { 2, 4, GpuVertexAttribType::Float, 5 * (uint32_t)sizeof(float) },
            { 3, 1, GpuVertexAttribType::Float, 9 * (uint32_t)sizeof(float) },
        };
        geom_desc.dynamic = true;
        geom_desc.initial_vertex_capacity = 6 * 10 * 1024 * sizeof(float);
        geom_desc.debug_name = "particles";
        m_particle_geom_handle = m_resource_mapper->RequestCreateGeometryBuffer(geom_desc);
    }
    {
        /* creature models: optional, creatures stay sprites without it */
        GpuProgramDesc desc;
        desc.vertex_src = CREATURE_MESH_VERTEX_SHADER;
        desc.fragment_src = CREATURE_MESH_FRAGMENT_SHADER;
        desc.debug_name = "creature_mesh";
        m_mesh_handle = m_resource_mapper->RequestCreateProgram(desc);
        m_mesh_ok = (m_resource_mapper->ResolveProgram(m_mesh_handle) != nullptr);
        if (!m_mesh_ok)
            WARNLOG("GLWorldViewRenderer: creature model program unavailable -- creatures stay sprites");
    }
    {
        /* VOLUMETRIC_FOG: optional, the fog stays off without them */
        GpuProgramDesc desc;
        desc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        desc.fragment_src = POST_VFOG_FRAGMENT_SHADER;
        desc.debug_name = "post_vfog";
        m_post_vfog_handle = m_resource_mapper->RequestCreateProgram(desc);
        GpuProgramDesc cdesc;
        cdesc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        cdesc.fragment_src = POST_VFOG_COMPOSITE_FRAGMENT_SHADER;
        cdesc.debug_name = "post_vfog_comp";
        m_post_vfog_comp_handle = m_resource_mapper->RequestCreateProgram(cdesc);
        if ((m_resource_mapper->ResolveProgram(m_post_vfog_handle) == nullptr) ||
            (m_resource_mapper->ResolveProgram(m_post_vfog_comp_handle) == nullptr))
            WARNLOG("GLWorldViewRenderer: volumetric fog programs unavailable -- VOLUMETRIC_FOG stays off");
    }
    for (int i = 0; i < 7; i++)
    {
        GpuProgramDesc desc;
        desc.vertex_src = LENS_COMPOSITE_VERTEX_SHADER;
        desc.fragment_src = bloom_src[i];
        desc.debug_name = bloom_name[i];
        *bloom_handle[i] = m_resource_mapper->RequestCreateProgram(desc);
        if (m_resource_mapper->ResolveProgram(*bloom_handle[i]) == nullptr)
            ok = false;
    }
    return ok;
}

void GLWorldViewRenderer::EnsurePostTargets()
{
    ASSERT_GAME_THREAD();
    m_rt_ss_w = m_rt_ss_h = 0;
    m_rt_fxaa = false;
    /* the screen's real size, as the screen target and m_full_screen_w: RendererScreenWidth() is the 8-bit surface's
       pitch, which SDL rounds up to 4 bytes, so at 1366x768 every target was 1368 wide and every pass refused it
       (audit 2026-12-16 GFX-2) */
    const int sw = RendererPhysicalWidth(), sh = RendererPhysicalHeight();
    if (!m_resource_mapper || (sw <= 0) || (sh <= 0))
        return;
    const int pct = supersampling_percent;
    if (pct > 100)
    {
        const int w = (sw * pct + 50) / 100, h = (sh * pct + 50) / 100;
        if ((m_ss_rt_handle == kInvalidGpuResource) || (m_ss_gt_w != w) || (m_ss_gt_h != h))
        {
            GpuRenderTargetDesc desc;
            desc.width = w;
            desc.height = h;
            desc.attachments = {
                { GpuTextureFormat::RGBA8, false },
                { GpuTextureFormat::Depth24Stencil8, true },
            };
            desc.debug_name = "supersample";
            if (m_ss_rt_handle == kInvalidGpuResource)
                m_ss_rt_handle = m_resource_mapper->RequestCreateRenderTarget(desc);
            else
                m_ss_rt_handle = m_resource_mapper->RequestReloadRenderTarget(m_ss_rt_handle, desc);
            m_ss_gt_w = w;
            m_ss_gt_h = h;
            SYNCLOG("Supersampling: the 3D view drawn at %d%% (%dx%d for %dx%d)", pct, w, h, sw, sh);
        }
        m_rt_ss_w = w;
        m_rt_ss_h = h;
    }
    m_rt_forest_shade = world_forest_shade();
    const bool grade_any = (m_rt_forest_shade > 0.f) || (colour_grading_on != 0) || (vignette_level > 0) || (film_grain_level > 0) || (sharpen_level > 0);
    if (anti_aliasing_on || (bloom_level > 0) || grade_any)
    {
        if ((m_fxaa_rt_handle == kInvalidGpuResource) || (m_fxaa_gt_w != sw) || (m_fxaa_gt_h != sh))
        {
            GpuRenderTargetDesc desc;
            desc.width = sw;
            desc.height = sh;
            desc.attachments = { { GpuTextureFormat::RGBA8, false } };
            desc.debug_name = "screen_copy";
            if (m_fxaa_rt_handle == kInvalidGpuResource)
                m_fxaa_rt_handle = m_resource_mapper->RequestCreateRenderTarget(desc);
            else
                m_fxaa_rt_handle = m_resource_mapper->RequestReloadRenderTarget(m_fxaa_rt_handle, desc);
            m_fxaa_gt_w = sw;
            m_fxaa_gt_h = sh;
            if (anti_aliasing_on)
                SYNCLOG("Anti-aliasing: FXAA over the 3D view (%dx%d)", sw, sh);
        }
        m_rt_fxaa = (anti_aliasing_on != 0);
    }
    m_rt_bloom = 0;
    if (bloom_level > 0)
    {
        if ((m_bloom_gt_w != sw) || (m_bloom_gt_h != sh) || (m_bloom_down[0] == kInvalidGpuResource))
        {
            for (int k = 0; k < k_bloom_levels; k++)
            {
                GpuRenderTargetDesc desc;
                bloom_size(sw, k, desc.width);
                bloom_size(sh, k, desc.height);
                desc.attachments = { { GpuTextureFormat::RGBA16F, false } };
                desc.debug_name = "bloom";
                m_bloom_down[k] = (m_bloom_down[k] == kInvalidGpuResource)
                    ? m_resource_mapper->RequestCreateRenderTarget(desc)
                    : m_resource_mapper->RequestReloadRenderTarget(m_bloom_down[k], desc);
                if (k < k_bloom_levels - 1)
                    m_bloom_up[k] = (m_bloom_up[k] == kInvalidGpuResource)
                        ? m_resource_mapper->RequestCreateRenderTarget(desc)
                        : m_resource_mapper->RequestReloadRenderTarget(m_bloom_up[k], desc);
            }
            m_bloom_gt_w = sw;
            m_bloom_gt_h = sh;
            SYNCLOG("Bloom: level %d over the 3D view (%dx%d)", (int)bloom_level, sw, sh);
        }
        m_rt_bloom = bloom_level;
    }
    /* depth fog, heat shimmer, dynamic lighting: a copy of the world's target (colour and depth), at the size the
       world is drawn; the lighting's own buffer the same size */
    m_rt_fog = 0;
    m_rt_heat = 0;
    m_rt_light = 0;
    if (dynamic_light_level > 0)
    {
        const int fw = (m_rt_ss_w > 0) ? m_rt_ss_w : sw, fh = (m_rt_ss_h > 0) ? m_rt_ss_h : sh;
        if ((m_light_rt_handle == kInvalidGpuResource) || (m_light_gt_w != fw) || (m_light_gt_h != fh))
        {
            GpuRenderTargetDesc desc;
            desc.width = fw;
            desc.height = fh;
            desc.attachments = { { GpuTextureFormat::RGBA16F, false } };
            desc.debug_name = "light_buffer";
            if (m_light_rt_handle == kInvalidGpuResource)
                m_light_rt_handle = m_resource_mapper->RequestCreateRenderTarget(desc);
            else
                m_light_rt_handle = m_resource_mapper->RequestReloadRenderTarget(m_light_rt_handle, desc);
            m_light_gt_w = fw;
            m_light_gt_h = fh;
            SYNCLOG("Dynamic lighting: level %d over the 3D view (%dx%d)", (int)dynamic_light_level, fw, fh);
        }
    }
    if ((depth_shadows_level > 0) || (wall_rims_level > 0) || (rough_edges_level > 0) || (hide_tile_grid_level > 0) ||
        (dark_wall_sides_level > 0) || (volumetric_fog_level > 0))
    {
        /* depth effects, volumetric fog: the tiles' world places, at the world target's size */
        const int fw = (m_rt_ss_w > 0) ? m_rt_ss_w : sw, fh = (m_rt_ss_h > 0) ? m_rt_ss_h : sh;
        if ((m_gbuf_rt_handle == kInvalidGpuResource) || (m_gbuf_gt_w != fw) || (m_gbuf_gt_h != fh))
        {
            GpuRenderTargetDesc desc;
            desc.width = fw;
            desc.height = fh;
            desc.attachments = { { GpuTextureFormat::RGBA16F, false } };
            desc.debug_name = "world_places";
            if (m_gbuf_rt_handle == kInvalidGpuResource)
                m_gbuf_rt_handle = m_resource_mapper->RequestCreateRenderTarget(desc);
            else
                m_gbuf_rt_handle = m_resource_mapper->RequestReloadRenderTarget(m_gbuf_rt_handle, desc);
            m_gbuf_gt_w = fw;
            m_gbuf_gt_h = fh;
            SYNCLOG("Depth effects: shadows %d, rims %d, rough edges %d, tile grid %d, dark sides %d over the 3D view "
                    "(%dx%d)", (int)depth_shadows_level, (int)wall_rims_level, (int)rough_edges_level,
                    (int)hide_tile_grid_level, (int)dark_wall_sides_level, fw, fh);
        }
    }
    m_rt_dfx_shadows = depth_shadows_level;
    m_rt_dfx_rims = wall_rims_level;
    m_rt_dfx_waves = rough_edges_level;
    m_rt_dfx_grid = hide_tile_grid_level;
    m_rt_dfx_gaps = dark_wall_sides_level;
    m_rt_vfog = 0;
    if (volumetric_fog_level > 0)
    {
        /* the march's own target, half the world target's size */
        const int fw = (m_rt_ss_w > 0) ? m_rt_ss_w : sw, fh = (m_rt_ss_h > 0) ? m_rt_ss_h : sh;
        const int hw = (fw + 1) / 2, hh = (fh + 1) / 2;
        if ((m_vfog_rt_handle == kInvalidGpuResource) || (m_vfog_gt_w != hw) || (m_vfog_gt_h != hh))
        {
            GpuRenderTargetDesc desc;
            desc.width = hw;
            desc.height = hh;
            desc.attachments = { { GpuTextureFormat::RGBA16F, false } };
            desc.debug_name = "volumetric_fog";
            if (m_vfog_rt_handle == kInvalidGpuResource)
                m_vfog_rt_handle = m_resource_mapper->RequestCreateRenderTarget(desc);
            else
                m_vfog_rt_handle = m_resource_mapper->RequestReloadRenderTarget(m_vfog_rt_handle, desc);
            m_vfog_gt_w = hw;
            m_vfog_gt_h = hh;
            SYNCLOG("Volumetric fog: level %d over the 3D view (marched at %dx%d)", (int)volumetric_fog_level, hw, hh);
        }
        m_rt_vfog = volumetric_fog_level;
        update_fog_map();
    }
    if ((depth_fog_level > 0) || (heat_shimmer_level > 0) || (dynamic_light_level > 0) || (depth_shadows_level > 0) ||
        (wall_rims_level > 0) || (rough_edges_level > 0) || (hide_tile_grid_level > 0) || (dark_wall_sides_level > 0) ||
        (volumetric_fog_level > 0))
    {
        const int fw = (m_rt_ss_w > 0) ? m_rt_ss_w : sw, fh = (m_rt_ss_h > 0) ? m_rt_ss_h : sh;
        if ((m_fog_rt_handle == kInvalidGpuResource) || (m_fog_gt_w != fw) || (m_fog_gt_h != fh))
        {
            GpuRenderTargetDesc desc;
            desc.width = fw;
            desc.height = fh;
            desc.attachments = {
                { GpuTextureFormat::RGBA8, false },
                { GpuTextureFormat::Depth24Stencil8, true },
            };
            desc.debug_name = "world_copy";
            if (m_fog_rt_handle == kInvalidGpuResource)
                m_fog_rt_handle = m_resource_mapper->RequestCreateRenderTarget(desc);
            else
                m_fog_rt_handle = m_resource_mapper->RequestReloadRenderTarget(m_fog_rt_handle, desc);
            m_fog_gt_w = fw;
            m_fog_gt_h = fh;
            SYNCLOG("Depth fog: level %d, heat shimmer: level %d over the 3D view (%dx%d)", (int)depth_fog_level,
                    (int)heat_shimmer_level, fw, fh);
        }
        m_rt_fog = depth_fog_level;
        m_rt_heat = heat_shimmer_level;
        m_rt_light = dynamic_light_level;
    }
    /* the heat shimmer: which texture blocks are lava (cubes.cfg), for the tiles drawn from the next frame */
    m_heat_tiles_on = (heat_shimmer_level > 0) || (lava_shader_level > 0) || (depth_shadows_level > 0) ||
                      (dark_wall_sides_level > 0);   /* (LAVA_SHADER and the depth effects need lava marked too) */
    if (m_heat_tiles_on)
        world_grade_heat_tiles(m_heat_tiles, (int)sizeof(m_heat_tiles));
    m_water_tiles_on = world_mode_active() || (water_effects_level > 0) || (water_shader_level > 0);   /* (WATER_SHADER needs water marked too) */
    if ((water_shader_level > 0) && !m_water_tex_tried && (m_resource_mapper != nullptr))
    {
        m_water_tex_tried = true;
        GpuTextureDesc desc;
        int size = 0, layers = 0;
        if (load_water_tex_file(desc.initial_pixels, size, layers))
        {
            desc.width = size;
            desc.height = size;
            desc.array_layers = layers;
            desc.format = GpuTextureFormat::RGBA8;
            desc.min_filter = GpuTextureFilter::Linear;
            desc.mag_filter = GpuTextureFilter::Linear;
            desc.wrap = GpuTextureWrap::Repeat;
            desc.debug_name = "water_tex";
            m_water_tex_handle = m_resource_mapper->RequestCreateTexture(desc);
        }
    }
    if (m_water_tiles_on)
        world_grade_water_tiles(m_water_tiles, (int)sizeof(m_water_tiles));
    /* ICE_SHADER: its textures once, and which texture blocks are ice (the tiles drawn from the next frame) */
    if ((ice_shader_level > 0) && !m_ice_tex_tried && (m_resource_mapper != nullptr))
    {
        m_ice_tex_tried = true;
        GpuTextureDesc desc;
        int size = 0, layers = 0;
        if (load_ice_tex_file(desc.initial_pixels, size, layers))
        {
            desc.width = size;
            desc.height = size;
            desc.array_layers = layers;
            desc.format = GpuTextureFormat::RGBA8;
            desc.min_filter = GpuTextureFilter::Linear;
            desc.mag_filter = GpuTextureFilter::Linear;
            desc.wrap = GpuTextureWrap::Repeat;
            desc.debug_name = "ice_tex";
            m_ice_tex_handle = m_resource_mapper->RequestCreateTexture(desc);
        }
    }
    m_ice_tiles_on = (ice_shader_level > 0) && (m_ice_tex_handle != kInvalidGpuResource);
    if (m_ice_tiles_on)
        world_grade_ice_tiles(m_ice_tiles, (int)sizeof(m_ice_tiles));
    /* ICE_SHADER edges: the snow top seen last frame, and the ice and snow slabs round the camera */
    m_snow_layer = m_snow_cap_layer;
    m_snow_tile = m_snow_cap_tile;
    m_snow_cap_layer = -1;
    m_snow_cap_tile = -1;
    if (m_ice_tiles_on && (ice_edges_level > 0))
        update_ground_mask();
    {
        using namespace std::chrono;
        static const steady_clock::time_point t0 = steady_clock::now();
        const double secs = duration<double>(steady_clock::now() - t0).count();
        /* (2026-12-05) wrapped at 57 x 20 pi s (~59.7 min): every wave of the heat shimmer and the water's ripples runs
         * at a whole multiple of 0.1 per second, so they repeat every 20 pi s and the wrap no longer makes them jump
         * (it was 3600 s) */
        m_rt_time = (float)fmod(secs, 57.0 * 20.0 * 3.14159265358979);
        lava_clock(secs, m_rt_lava_ph);
    }
    /* colour grading (the biome under the camera, eased), vignette, grain; the fog's colour */
    m_rt_grade_on = (colour_grading_on != 0);
    if (m_rt_grade_on || (m_rt_fog > 0) || (m_rt_vfog > 0))
    {
        struct WorldGrade g;
        world_grade_current(&g);
        for (int i = 0; i < 3; i++)
            m_rt_fog_colour[i] = g.fog[i];
        for (int i = 0; i < 3; i++)
        {
            m_rt_grade[i] = g.lift[i];
            m_rt_grade[3 + i] = g.gain[i];
        }
        m_rt_grade[6] = g.saturation;
        m_rt_grade[7] = g.contrast;
    }
    m_rt_vignette = vignette_level;
    m_rt_grain = film_grain_level;
    m_rt_sharpen = sharpen_level;
}

/* SHARPEN's strength (1 low, 2 medium, 3 high): the neighbours' weight at full headroom (0.2 is the most that stays stable) */
float GLWorldViewRenderer::sharpen_uniform() const
{
    static const float s[4] = { 0.0f, 0.08f, 0.13f, 0.19f };
    return s[(m_rt_sharpen >= 0 && m_rt_sharpen <= 3) ? m_rt_sharpen : 0];
}

float GLWorldViewRenderer::fog_strength(int level)
{
    static const float s[4] = { 0.0f, 0.35f, 0.55f, 0.75f };
    return s[(level >= 0 && level <= 3) ? level : 0];
}

void GLWorldViewRenderer::heat_uniform_values(int target_w, int target_h, float& amp, float& scale, float& debug,
                                              float origin[2]) const
{
    static const float a[4] = { 0.0f, 1.0f, 1.6f, 2.4f };
    amp = a[(m_rt_heat >= 0 && m_rt_heat <= 3) ? m_rt_heat : 0];
    scale = (float)target_h / 480.0f;
    static const bool dbg = (getenv("KFX_HEAT_DEBUG") != nullptr);
    debug = dbg ? 1.0f : 0.0f;
    // where the ground's corner (texel 0,0) lies in this target, from this frame's ground map (NDC of the 3D view to
    // ground texels), in 480-line pixels modulo the waves' 560-pixel period: the shimmer moves with the lava
    origin[0] = origin[1] = 0.0f;
    const float* m = m_rt_water_map;
    if ((m[0] < 0.5f) || (m[7] != 0.0f) || (m[8] != 0.0f) || (m[9] != 1.0f))
        return;   // (none, or Possession's perspective map: heat_ground_values)
    const double det = (double)m[1] * m[5] - (double)m[2] * m[4];
    if (std::fabs(det) < 1e-12)
        return;
    const double nx = (-(double)m[3] * m[5] + (double)m[6] * m[2]) / det;
    const double ny = (-(double)m[1] * m[6] + (double)m[4] * m[3]) / det;
    float vp[4], dbg_fog;
    fog_uniform_values(target_w, target_h, vp, dbg_fog);
    const double px = vp[0] + (nx * 0.5 + 0.5) * vp[2], py = vp[1] + (ny * 0.5 + 0.5) * vp[3];
    double ox = std::fmod(px / scale, 560.0), oy = std::fmod(py / scale, 560.0);
    origin[0] = (float)(ox < 0.0 ? ox + 560.0 : ox);
    origin[1] = (float)(oy < 0.0 ? oy + 560.0 : oy);
}

/* HEAT_SHIMMER (Possession 2026-12-04, the dungeon view too since 2026-12-05): the ground map (NDC -> texels, three
   rows; the dungeon view's third row is (0, 0, 1)) and the 3D view's rectangle in this target, so the waves are laid on
   the lava itself. With only u_origin (a pan offset) the dungeon view's waves kept their size and speed on the screen:
   zoomed out they ran faster over the lava, and zooming or turning slid them over it (user 2026-12-05: "the lava
   animation's speed seems to be tied to how far the camera distance is ... There is also jitter when zooming in/out
   and rotating the camera"). False only with no map this frame (u_origin 0 then). */
bool GLWorldViewRenderer::heat_ground_values(int target_w, int target_h, float g[9], float vp[4]) const
{
    const float* m = m_rt_water_map;
    for (int i = 0; i < 9; i++)
        g[i] = (i == 8) ? 1.0f : 0.0f;
    float dbg_fog;
    fog_uniform_values(target_w, target_h, vp, dbg_fog);
    if (m[0] < 0.5f)
        return false;
    for (int i = 0; i < 9; i++)
        g[i] = m[1 + i];
    return true;
}

/* DEPTH_SHADOWS: how dark and how wide; KFX_DEPTHFX_DEBUG=1 shows the faces' directions and the subtile grid (they
   must sit on the tiles), =2 the shadows alone */
void GLWorldViewRenderer::dfx_uniform_values(float& shadows, float& radius, float& debug) const
{
    static const float k[4] = { 0.0f, 0.6f, 0.8f, 0.95f };
    static const float r[4] = { 0.0f, 1.5f, 2.1f, 2.8f };
    const int lv = (m_rt_dfx_shadows >= 0 && m_rt_dfx_shadows <= 3) ? m_rt_dfx_shadows : 0;
    shadows = k[lv];
    radius = (lv > 0) ? r[lv] : 1.0f;
    static const char* const dbg = getenv("KFX_DEPTHFX_DEBUG");
    debug = (dbg == nullptr) ? 0.0f : (float)std::max(1, atoi(dbg));
}

/* WALL_RIMS: how strongly the rounded edges are lit and how far the rounding reaches (subtiles); KFX_DEPTHFX_DEBUG=3
   shows them alone */
void GLWorldViewRenderer::dfx_rim_values(float& rims, float& rim_w) const
{
    static const float k[4] = { 0.0f, 0.55f, 0.8f, 1.0f };
    static const float w[4] = { 0.3f, 0.3f, 0.42f, 0.55f };
    const int lv = (m_rt_dfx_rims >= 0 && m_rt_dfx_rims <= 3) ? m_rt_dfx_rims : 0;
    rims = k[lv];
    rim_w = w[lv];
}

/* ROUGH_EDGES: how far an edge wanders either way, in subtiles; KFX_DEPTHFX_DEBUG=4 marks the pixels it moved */
float GLWorldViewRenderer::dfx_wave_value() const
{
    static const float a[4] = { 0.0f, 0.09f, 0.14f, 0.2f };
    return a[(m_rt_dfx_waves >= 0 && m_rt_dfx_waves <= 3) ? m_rt_dfx_waves : 0];
}

/* HIDE_TILE_GRID: how wide the band either side of a seam is (subtiles) and how much the slow tint varies */
void GLWorldViewRenderer::dfx_grid_values(float& band, float& tint) const
{
    static const float b[4] = { 0.0f, 0.1f, 0.14f, 0.18f };
    static const float t[4] = { 0.0f, 0.08f, 0.12f, 0.16f };
    const int lv = (m_rt_dfx_grid >= 0 && m_rt_dfx_grid <= 3) ? m_rt_dfx_grid : 0;
    band = b[lv];
    tint = t[lv];
}

/* DARK_WALL_SIDES: how dark the walls' sides get at their foot and how much of their texture's contrast goes */
void GLWorldViewRenderer::dfx_gap_values(float& dark, float& soft) const
{
    static const float d[4] = { 0.0f, 0.35f, 0.5f, 0.65f };
    static const float s[4] = { 0.0f, 0.3f, 0.45f, 0.6f };
    const int lv = (m_rt_dfx_gaps >= 0 && m_rt_dfx_gaps <= 3) ? m_rt_dfx_gaps : 0;
    dark = d[lv];
    soft = s[lv];
}

/* the 3D view's rectangle in a target of this size (GL: from the bottom); KFX_FOG_DEBUG shows the distances */
void GLWorldViewRenderer::fog_uniform_values(int target_w, int target_h, float vp[4], float& debug) const
{
    float vig, grn;
    grade_uniform_values(vp, vig, grn);
    const float sx = (float)target_w / (float)std::max(m_full_screen_w, 1), sy = (float)target_h / (float)std::max(m_full_screen_h, 1);
    vp[0] *= sx;
    vp[2] *= sx;
    vp[1] *= sy;
    vp[3] *= sy;
    static const bool dbg = (getenv("KFX_FOG_DEBUG") != nullptr);
    debug = dbg ? 1.0f : 0.0f;
}

/* the 3D view's rectangle (GL: from the bottom) and the vignette's and grain's strengths */
void GLWorldViewRenderer::grade_uniform_values(float vp[4], float& vignette, float& grain) const
{
    vp[0] = (float)m_rt_vp_x;
    vp[1] = (float)(m_full_screen_h - m_rt_vp_y - m_rt_screen_h);
    vp[2] = (float)m_rt_screen_w;
    vp[3] = (float)m_rt_screen_h;
    if ((vp[2] <= 0.0f) || (vp[3] <= 0.0f))
    {
        vp[0] = vp[1] = 0.0f;
        vp[2] = (float)m_full_screen_w;
        vp[3] = (float)m_full_screen_h;
    }
    static const float vig[4] = { 0.0f, 0.25f, 0.40f, 0.55f }, grn[4] = { 0.0f, 0.03f, 0.05f, 0.08f };
    vignette = vig[(m_rt_vignette >= 0 && m_rt_vignette <= 3) ? m_rt_vignette : 0];
    grain = grn[(m_rt_grain >= 0 && m_rt_grain <= 3) ? m_rt_grain : 0];
}

/* the glow's strength by BLOOM's level (1 low, 2 medium, 3 high): the five spread levels add up */
float GLWorldViewRenderer::bloom_strength(int level)
{
    return (level <= 1) ? 0.10f : ((level == 2) ? 0.18f : 0.30f);
}

/* the size of bloom step k (0 = half the screen) */
void GLWorldViewRenderer::bloom_size(int screen, int k, int& out)
{
    out = screen;
    for (int i = 0; i <= k; i++)
        out = (out + 1) / 2;
    if (out < 1)
        out = 1;
}

void GLWorldViewRenderer::world_viewport(int x, int y_gl, int w, int h)
{
    ek_scale_rect(m_rs_x, m_rs_y, x, y_gl, w, h);
    glViewport(x, y_gl, w, h);
}

bool GLWorldViewRenderer::BeginSupersample(const float* clear_rgba)
{
    ASSERT_RENDER_THREAD();
    m_rs_x = m_rs_y = 1.0f;
    if ((m_rt_ss_w <= 0) || (m_rt_ss_h <= 0) || !HasWorldThisFrameRT() || !m_resource_mapper ||
        (m_full_screen_w <= 0) || (m_full_screen_h <= 0) || (ResolveShaderId(m_post_down_handle) == 0))
        return false;
    const GLRenderTarget* rt = m_resource_mapper->ResolveRenderTarget(m_ss_rt_handle);
    if ((rt == nullptr) || rt->color_attachments.empty() || (rt->width != m_rt_ss_w) || (rt->height != m_rt_ss_h))
        return false;
    glBindFramebuffer(GL_FRAMEBUFFER, rt->fbo);
    glViewport(0, 0, m_rt_ss_w, m_rt_ss_h);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glClearColor(clear_rgba[0], clear_rgba[1], clear_rgba[2], clear_rgba[3]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    m_rs_x = (float)m_rt_ss_w / (float)m_full_screen_w;
    m_rs_y = (float)m_rt_ss_h / (float)m_full_screen_h;
    return true;
}

void GLWorldViewRenderer::ResolveSupersample()
{
    ASSERT_RENDER_THREAD();
    m_rs_x = m_rs_y = 1.0f;
    if (!m_resource_mapper) return;
    RenderCostScope measure(RcScale);
    glBindFramebuffer(GL_FRAMEBUFFER, m_resource_mapper->GetScreenFramebuffer());
    glViewport(0, 0, m_full_screen_w, m_full_screen_h);
    const GLRenderTarget* rt = m_resource_mapper->ResolveRenderTarget(m_ss_rt_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    const GLuint prog = ResolveShaderId(m_post_down_handle);
    if ((rt == nullptr) || rt->color_attachments.empty() || (quad_geom == nullptr) || (prog == 0))
        return;
    const GLboolean blend = glIsEnabled(GL_BLEND);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_FALSE);
    glUseProgram(prog);
    glBindVertexArray(quad_geom->vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, rt->color_attachments[0]);
    glUniform2f(m_post_down_loc_dst, (float)m_full_screen_w, (float)m_full_screen_h);
    glUniform2f(m_post_down_loc_scale, (float)rt->width / (float)m_full_screen_w, (float)rt->height / (float)m_full_screen_h);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUseProgram(0);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDepthMask(GL_TRUE);
    if (blend) glEnable(GL_BLEND);
}

void GLWorldViewRenderer::ApplyBloom()
{
    ASSERT_RENDER_THREAD();
    if ((m_rt_bloom <= 0) || !m_resource_mapper || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcBloom);
    const GLuint pd = ResolveShaderId(m_post_bloom_down_handle), pu = ResolveShaderId(m_post_bloom_up_handle),
                 pc = ResolveShaderId(m_post_bloom_comp_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    const GLRenderTarget* copy = m_resource_mapper->ResolveRenderTarget(m_fxaa_rt_handle);
    if ((pd == 0) || (pu == 0) || (pc == 0) || (quad_geom == nullptr) || (copy == nullptr) ||
        copy->color_attachments.empty() || (copy->width != m_full_screen_w) || (copy->height != m_full_screen_h))
        return;
    const GLRenderTarget* dn[k_bloom_levels];
    const GLRenderTarget* up[k_bloom_levels - 1];
    for (int k = 0; k < k_bloom_levels; k++)
    {
        dn[k] = m_resource_mapper->ResolveRenderTarget(m_bloom_down[k]);
        if ((dn[k] == nullptr) || dn[k]->color_attachments.empty())
            return;
        if (k < k_bloom_levels - 1)
        {
            up[k] = m_resource_mapper->ResolveRenderTarget(m_bloom_up[k]);
            if ((up[k] == nullptr) || up[k]->color_attachments.empty())
                return;
        }
    }
    const GLuint screen = m_resource_mapper->GetScreenFramebuffer();
    const GLboolean blend = glIsEnabled(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    /* the picture so far copied out */
    glBindFramebuffer(GL_READ_FRAMEBUFFER, screen);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy->fbo);
    glBlitFramebuffer(0, 0, m_full_screen_w, m_full_screen_h, 0, 0, m_full_screen_w, m_full_screen_h,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindVertexArray(quad_geom->vao);
    auto pass = [&](GLuint prog, const GLRenderTarget* dst, GLuint tex0, GLuint tex1) {
        glBindFramebuffer(GL_FRAMEBUFFER, (dst != nullptr) ? dst->fbo : screen);
        const int w = (dst != nullptr) ? dst->width : m_full_screen_w, h = (dst != nullptr) ? dst->height : m_full_screen_h;
        glViewport(0, 0, w, h);
        glUseProgram(prog);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, tex1);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex0);
        glUniform2f(glGetUniformLocation(prog, "u_dst_size"), (float)w, (float)h);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    };
    /* down: the bright parts, then smaller and smaller */
    glUseProgram(pd);
    glUniform1i(glGetUniformLocation(pd, "u_src"), 0);
    const GLint loc_thr = glGetUniformLocation(pd, "u_threshold");
    for (int k = 0; k < k_bloom_levels; k++)
    {
        glUseProgram(pd);
        glUniform1f(loc_thr, (k == 0) ? 0.62f : -1.0f);
        pass(pd, dn[k], (k == 0) ? copy->color_attachments[0] : dn[k - 1]->color_attachments[0], 0);
    }
    /* up: each level gets the smaller ones spread over it */
    glUseProgram(pu);
    glUniform1i(glGetUniformLocation(pu, "u_low"), 0);
    glUniform1i(glGetUniformLocation(pu, "u_cur"), 1);
    for (int k = k_bloom_levels - 2; k >= 0; k--)
    {
        const GLuint low = (k == k_bloom_levels - 2) ? dn[k + 1]->color_attachments[0] : up[k + 1]->color_attachments[0];
        pass(pu, up[k], low, dn[k]->color_attachments[0]);
    }
    /* the glow over the screen */
    glUseProgram(pc);
    glUniform1i(glGetUniformLocation(pc, "u_scene"), 0);
    glUniform1i(glGetUniformLocation(pc, "u_bloom"), 1);
    glUniform1f(glGetUniformLocation(pc, "u_strength"), bloom_strength(m_rt_bloom));
    glUniform1f(glGetUniformLocation(pc, "u_dynamic_lighting"), (m_rt_light > 0) ? 1.0f : 0.0f);
    pass(pc, nullptr, copy->color_attachments[0], up[0]->color_attachments[0]);
    glUseProgram(0);
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, screen);
    glViewport(0, 0, m_full_screen_w, m_full_screen_h);
    glDepthMask(GL_TRUE);
    if (blend) glEnable(GL_BLEND);
}

bool GLWorldViewRenderer::BeginHeatMask(bool wanted, bool supersampled)
{
    ASSERT_RENDER_THREAD();
    m_rt_heat_mask = false;
    if (!wanted || (m_rt_heat <= 0) || !m_resource_mapper || (m_full_screen_w <= 0) || (m_full_screen_h <= 0) ||
        (ResolveShaderId(m_post_heat_handle) == 0) || (m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle) == nullptr))
        return false;
    const GLRenderTarget* copy = m_resource_mapper->ResolveRenderTarget(m_fog_rt_handle);
    int tw = m_full_screen_w, th = m_full_screen_h;
    if (supersampled)
    {
        const GLRenderTarget* ss = m_resource_mapper->ResolveRenderTarget(m_ss_rt_handle);
        if (ss == nullptr)
            return false;
        tw = ss->width;
        th = ss->height;
    }
    if ((copy == nullptr) || copy->color_attachments.empty() || (copy->width != tw) || (copy->height != th))
        return false;
    m_rt_heat_mask = true;
    return true;
}

void GLWorldViewRenderer::ApplyHeatShimmer(bool supersampled)
{
    ASSERT_RENDER_THREAD();
    if (!m_rt_heat_mask)
        return;
    RenderCostScope measure(RcHeat);
    m_rt_heat_mask = false;
    const GLuint prog = ResolveShaderId(m_post_heat_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    const GLRenderTarget* copy = m_resource_mapper->ResolveRenderTarget(m_fog_rt_handle);
    GLuint target = m_resource_mapper->GetScreenFramebuffer();
    int tw = m_full_screen_w, th = m_full_screen_h;
    if (supersampled)
    {
        const GLRenderTarget* ss = m_resource_mapper->ResolveRenderTarget(m_ss_rt_handle);
        target = ss->fbo;
        tw = ss->width;
        th = ss->height;
    }
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean depth_test = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy->fbo);
    glBlitFramebuffer(0, 0, tw, th, 0, 0, tw, th, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, tw, th);
    glUseProgram(prog);
    glBindVertexArray(quad_geom->vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, copy->color_attachments[0]);
    float amp = 0.0f, scale = 1.0f, debug = 0.0f, origin[2];
    heat_uniform_values(tw, th, amp, scale, debug, origin);
    glUniform1i(glGetUniformLocation(prog, "u_scene"), 0);
    glUniform2f(glGetUniformLocation(prog, "u_origin"), origin[0], origin[1]);
    {
        float hg[9], hvp[4];
        const bool on = heat_ground_values(tw, th, hg, hvp);
        glUniform1f(glGetUniformLocation(prog, "u_ground"), on ? 1.0f : 0.0f);
        glUniform3f(glGetUniformLocation(prog, "u_gx"), hg[0], hg[1], hg[2]);
        glUniform3f(glGetUniformLocation(prog, "u_gy"), hg[3], hg[4], hg[5]);
        glUniform3f(glGetUniformLocation(prog, "u_gz"), hg[6], hg[7], hg[8]);
        glUniform4f(glGetUniformLocation(prog, "u_vp"), hvp[0], hvp[1], hvp[2], hvp[3]);
    }
    glUniform2f(glGetUniformLocation(prog, "u_dst_size"), (float)tw, (float)th);
    glUniform1f(glGetUniformLocation(prog, "u_time"), m_rt_time);
    glUniform1f(glGetUniformLocation(prog, "u_amp"), amp);
    glUniform1f(glGetUniformLocation(prog, "u_scale"), scale);
    glUniform1f(glGetUniformLocation(prog, "u_debug"), debug);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUseProgram(0);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDepthMask(GL_TRUE);
    if (blend) glEnable(GL_BLEND);
    if (depth_test) glEnable(GL_DEPTH_TEST);
}

bool GLWorldViewRenderer::BeginDepthFx(bool wanted, bool supersampled)
{
    ASSERT_RENDER_THREAD();
    m_rt_dfx = false;
    m_rt_vfog_ready = false;
    m_rt_dfx_any = (m_rt_dfx_shadows > 0) || (m_rt_dfx_rims > 0) || (m_rt_dfx_waves > 0) || (m_rt_dfx_grid > 0) ||
                   (m_rt_dfx_gaps > 0);
    const bool vfog = (m_rt_vfog > 0) && (m_rt_vfog_data[0] > 0.5f) && m_resource_mapper &&
                      (ResolveShaderId(m_post_vfog_handle) != 0) && (ResolveShaderId(m_post_vfog_comp_handle) != 0);
    if (!wanted ||
        (!m_rt_dfx_any && !vfog) ||
        !m_resource_mapper ||
        (m_full_screen_w <= 0) ||
        (m_full_screen_h <= 0) ||
        (ResolveShaderId(m_gbuf_prog_handle) == 0) || (m_rt_dfx_any && (ResolveShaderId(m_post_dfx_handle) == 0)) ||
        (m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle) == nullptr))
        return false;
    int tw = m_full_screen_w, th = m_full_screen_h;
    if (supersampled)
    {
        const GLRenderTarget* ss = m_resource_mapper->ResolveRenderTarget(m_ss_rt_handle);
        if (ss == nullptr)
            return false;
        tw = ss->width;
        th = ss->height;
    }
    const GLRenderTarget* copy = m_resource_mapper->ResolveRenderTarget(m_fog_rt_handle);
    const GLRenderTarget* gbuf = m_resource_mapper->ResolveRenderTarget(m_gbuf_rt_handle);
    if ((copy == nullptr) || copy->color_attachments.empty() || (copy->width != tw) || (copy->height != th) ||
        (gbuf == nullptr) || gbuf->color_attachments.empty() || (gbuf->width != tw) || (gbuf->height != th))
        return false;
    m_rt_dfx = true;
    m_rt_dfx_ss = supersampled;
    return true;
}

void GLWorldViewRenderer::ApplyDepthFx(int, int, int, int, const std::vector<WorldVertex>&)
{
    ASSERT_RENDER_THREAD();
    if (!m_rt_dfx)
        return;
    m_rt_dfx = false;
    if (!m_rt_depth_world)
        return;
    const GLuint gprog = ResolveShaderId(m_gbuf_prog_handle);
    const GLuint pprog = ResolveShaderId(m_post_dfx_handle);
    const GLGeometryBuffer* world_geom = m_resource_mapper->ResolveGeometryBuffer(m_geom_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    const GLRenderTarget* copy = m_resource_mapper->ResolveRenderTarget(m_fog_rt_handle);
    const GLRenderTarget* gbuf = m_resource_mapper->ResolveRenderTarget(m_gbuf_rt_handle);
    GLuint target = m_resource_mapper->GetScreenFramebuffer();
    int tw = m_full_screen_w, th = m_full_screen_h;
    if (m_rt_dfx_ss)
    {
        const GLRenderTarget* ss = m_resource_mapper->ResolveRenderTarget(m_ss_rt_handle);
        if (ss == nullptr)
            return;
        target = ss->fbo;
        tw = ss->width;
        th = ss->height;
    }
    if ((gprog == 0) || (m_rt_dfx_any && (pprog == 0)) || (world_geom == nullptr) || (quad_geom == nullptr) ||
        (copy == nullptr) || (gbuf == nullptr) || (copy->width != tw) || (gbuf->width != tw) || (copy->height != th) ||
        (gbuf->height != th))
        return;
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean depth_test = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    GLfloat clear[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    /* 1: the tiles again, in the same order and viewport, into the world-position target */
    glBindFramebuffer(GL_FRAMEBUFFER, gbuf->fbo);
    glViewport(0, 0, tw, th);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glUseProgram(gprog);
    glUniform1f(glGetUniformLocation(gprog, "u_flip"), -1.0f);   /* (the map's y runs south: a left-handed world) */
    glBindVertexArray(world_geom->vao);
    for (const auto& cmd : m_rt_draw_cmds)
        if ((cmd.type == DrawCmd::CMD_TILES) && (cmd.vert_count > 0))
            glDrawArrays(GL_TRIANGLES, cmd.vert_start, cmd.vert_count);
    m_rt_vfog_ready = (m_rt_vfog > 0);   /* (the volumetric fog marches from them after the world pass) */
    if (!m_rt_dfx_any)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glUseProgram(ResolveShaderId(m_shader_handle));
        glBindVertexArray(world_geom->vao);
        glClearColor(clear[0], clear[1], clear[2], clear[3]);
        glDepthMask(GL_TRUE);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        if (scissor) glEnable(GL_SCISSOR_TEST);
        if (blend) glEnable(GL_BLEND);
        if (depth_test) glEnable(GL_DEPTH_TEST);
        return;
    }
    /* 2: the view so far, copied; the effects drawn over it from both */
    glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy->fbo);
    glBlitFramebuffer(0, 0, tw, th, 0, 0, tw, th, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, tw, th);
    glUseProgram(pprog);
    glBindVertexArray(quad_geom->vao);
    glActiveTexture(GL_TEXTURE5);   /* (units 5 and 6: the tile pass's own units keep their textures) */
    glBindTexture(GL_TEXTURE_2D, copy->color_attachments[0]);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, gbuf->color_attachments[0]);
    float shadows = 0.0f, radius = 1.0f, debug = 0.0f;
    dfx_uniform_values(shadows, radius, debug);
    glUniform1i(glGetUniformLocation(pprog, "u_scene"), 5);
    glUniform1i(glGetUniformLocation(pprog, "u_gbuf"), 6);
    glUniform2f(glGetUniformLocation(pprog, "u_dst_size"), (float)tw, (float)th);
    glUniform1f(glGetUniformLocation(pprog, "u_shadows"), shadows);
    glUniform1f(glGetUniformLocation(pprog, "u_radius"), radius);
    glUniform1f(glGetUniformLocation(pprog, "u_debug"), debug);
    float rims = 0.0f, rim_w = 0.3f;
    dfx_rim_values(rims, rim_w);
    glUniform1f(glGetUniformLocation(pprog, "u_rims"), rims);
    glUniform1f(glGetUniformLocation(pprog, "u_rim_w"), rim_w);
    glUniform1f(glGetUniformLocation(pprog, "u_wave"), dfx_wave_value());
    glUniform2f(glGetUniformLocation(pprog, "u_origin"), m_rt_depth_origin[0], m_rt_depth_origin[1]);
    float grid = 0.0f, grid_tint = 0.0f;
    dfx_grid_values(grid, grid_tint);
    glUniform1f(glGetUniformLocation(pprog, "u_grid"), grid);
    glUniform1f(glGetUniformLocation(pprog, "u_grid_tint"), grid_tint);
    float gaps = 0.0f, gap_soft = 0.0f;
    dfx_gap_values(gaps, gap_soft);
    glUniform1f(glGetUniformLocation(pprog, "u_gaps"), gaps);
    glUniform1f(glGetUniformLocation(pprog, "u_gap_soft"), gap_soft);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(ResolveShaderId(m_shader_handle));
    glBindVertexArray(world_geom->vao);
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
    glDepthMask(GL_TRUE);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    if (blend) glEnable(GL_BLEND);
    if (depth_test) glEnable(GL_DEPTH_TEST);
}

void GLWorldViewRenderer::vfog_values(float& steps, float& shadow, float& density, float& debug) const
{
    static const float s[4] = { 0.0f, 10.0f, 16.0f, 24.0f };
    static const float sh[4] = { 0.0f, 0.0f, 2.0f, 3.0f };
    static const float d[4] = { 0.0f, 0.5f, 0.6f, 0.7f };
    const int lv = (m_rt_vfog >= 0 && m_rt_vfog <= 3) ? m_rt_vfog : 0;
    steps = s[lv];
    shadow = sh[lv];
    density = d[lv];
    static const float dbg = (getenv("KFX_VFOG_DEBUG") != nullptr) ? (float)atoi(getenv("KFX_VFOG_DEBUG")) : 0.0f;
    debug = dbg;
}

void GLWorldViewRenderer::SetVolumetricFog(const float* d, int n)
{
    if ((m_world_write_cmds == nullptr) || (d == nullptr))
        return;
    const int k = (n < 72) ? n : 72;
    memcpy(m_world_write_cmds->vfog, d, (size_t)k * sizeof(float));
}

void GLWorldViewRenderer::ApplyVolumetricFog(bool supersampled)
{
    ASSERT_RENDER_THREAD();
    const bool ready = m_rt_vfog_ready;
    m_rt_vfog_ready = false;
    if (!ready || (m_rt_vfog <= 0) || (m_rt_vfog_data[0] < 0.5f) || !m_resource_mapper || (m_full_screen_w <= 0) ||
        (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcVolume);
    const GLuint mprog = ResolveShaderId(m_post_vfog_handle);
    const GLuint cprog = ResolveShaderId(m_post_vfog_comp_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    const GLRenderTarget* copy = m_resource_mapper->ResolveRenderTarget(m_fog_rt_handle);
    const GLRenderTarget* gbuf = m_resource_mapper->ResolveRenderTarget(m_gbuf_rt_handle);
    const GLRenderTarget* half = m_resource_mapper->ResolveRenderTarget(m_vfog_rt_handle);
    const GLTexture* fmap = (m_fogmap_handle != kInvalidGpuResource) ? m_resource_mapper->ResolveTexture(m_fogmap_handle)
                                                                     : nullptr;
    GLuint target = m_resource_mapper->GetScreenFramebuffer();
    int tw = m_full_screen_w, th = m_full_screen_h;
    if (supersampled)
    {
        const GLRenderTarget* ss = m_resource_mapper->ResolveRenderTarget(m_ss_rt_handle);
        if (ss == nullptr)
            return;
        target = ss->fbo;
        tw = ss->width;
        th = ss->height;
    }
    if ((mprog == 0) || (cprog == 0) || (quad_geom == nullptr) || (copy == nullptr) || copy->color_attachments.empty() ||
        (gbuf == nullptr) || gbuf->color_attachments.empty() || (half == nullptr) || half->color_attachments.empty() ||
        (fmap == nullptr) || (copy->width != tw) || (copy->height != th) || (gbuf->width != tw) || (gbuf->height != th))
        return;
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean depth_test = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    /* 1: the view so far, copied (the mist takes its light from it, then is laid over it) */
    glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy->fbo);
    glBlitFramebuffer(0, 0, tw, th, 0, 0, tw, th, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    /* 2: the march, at half size */
    glBindFramebuffer(GL_FRAMEBUFFER, half->fbo);
    glViewport(0, 0, half->width, half->height);
    glUseProgram(mprog);
    glBindVertexArray(quad_geom->vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, gbuf->color_attachments[0]);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D_ARRAY, fmap->id);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, copy->color_attachments[0]);
    float steps = 0.0f, shadow = 0.0f, density = 0.0f, debug = 0.0f;
    vfog_values(steps, shadow, density, debug);
    const float* d = m_rt_vfog_data;
    glUniform1i(glGetUniformLocation(mprog, "u_gbuf"), 0);
    glUniform1i(glGetUniformLocation(mprog, "u_fogmap"), 1);
    glUniform1i(glGetUniformLocation(mprog, "u_scene"), 2);
    glUniform2f(glGetUniformLocation(mprog, "u_dst_size"), (float)half->width, (float)half->height);
    glUniform2f(glGetUniformLocation(mprog, "u_src_size"), (float)tw, (float)th);
    glUniform3f(glGetUniformLocation(mprog, "u_eye"), d[1], d[2], d[3]);
    glUniform2f(glGetUniformLocation(mprog, "u_map_origin"), d[4], d[5]);
    glUniform2f(glGetUniformLocation(mprog, "u_origin"), m_rt_depth_origin[0], m_rt_depth_origin[1]);
    glUniform1f(glGetUniformLocation(mprog, "u_time"), m_rt_time);
    glUniform1f(glGetUniformLocation(mprog, "u_density"), density);
    glUniform1f(glGetUniformLocation(mprog, "u_steps"), steps);
    glUniform1f(glGetUniformLocation(mprog, "u_shadow"), shadow);
    glUniform3f(glGetUniformLocation(mprog, "u_ambient"), m_rt_fog_colour[0], m_rt_fog_colour[1], m_rt_fog_colour[2]);
    glUniform1f(glGetUniformLocation(mprog, "u_nlights"), d[6]);
    for (int i = 0; i < 8; i++)
    {
        char name[8];
        snprintf(name, sizeof(name), "u_lp%d", i);
        glUniform4f(glGetUniformLocation(mprog, name), d[8 + 8 * i], d[9 + 8 * i], d[10 + 8 * i], d[11 + 8 * i]);
        snprintf(name, sizeof(name), "u_lc%d", i);
        glUniform4f(glGetUniformLocation(mprog, name), d[12 + 8 * i], d[13 + 8 * i], d[14 + 8 * i], d[15 + 8 * i]);
    }
    glUniform1f(glGetUniformLocation(mprog, "u_debug"), debug);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    /* 3: laid over the view */
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, tw, th);
    glUseProgram(cprog);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    glBindTexture(GL_TEXTURE_2D, half->color_attachments[0]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, copy->color_attachments[0]);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, gbuf->color_attachments[0]);
    glUniform1i(glGetUniformLocation(cprog, "u_scene"), 0);
    glUniform1i(glGetUniformLocation(cprog, "u_vfog"), 1);
    glUniform1i(glGetUniformLocation(cprog, "u_gbuf"), 2);
    glUniform2f(glGetUniformLocation(cprog, "u_dst_size"), (float)tw, (float)th);
    glUniform2f(glGetUniformLocation(cprog, "u_half_size"), (float)half->width, (float)half->height);
    glUniform1f(glGetUniformLocation(cprog, "u_debug"), debug);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUseProgram(0);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDepthMask(GL_TRUE);
    if (blend) glEnable(GL_BLEND);
    if (depth_test) glEnable(GL_DEPTH_TEST);
}

void GLWorldViewRenderer::ApplyDepthFog(bool supersampled)
{
    ASSERT_RENDER_THREAD();
    if ((m_rt_fog <= 0) || !m_resource_mapper || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcFog);
    const GLuint prog = ResolveShaderId(m_post_fog_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    const GLRenderTarget* copy = m_resource_mapper->ResolveRenderTarget(m_fog_rt_handle);
    GLuint target = m_resource_mapper->GetScreenFramebuffer();
    int tw = m_full_screen_w, th = m_full_screen_h;
    if (supersampled)
    {
        const GLRenderTarget* ss = m_resource_mapper->ResolveRenderTarget(m_ss_rt_handle);
        if (ss == nullptr)
            return;
        target = ss->fbo;
        tw = ss->width;
        th = ss->height;
    }
    if ((prog == 0) || (quad_geom == nullptr) || (copy == nullptr) || copy->color_attachments.empty() ||
        (copy->depth_stencil_attachment == 0) || (copy->width != tw) || (copy->height != th))
        return;
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean depth_test = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy->fbo);
    glBlitFramebuffer(0, 0, tw, th, 0, 0, tw, th, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, tw, th);
    glUseProgram(prog);
    glBindVertexArray(quad_geom->vao);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, copy->depth_stencil_attachment);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, copy->color_attachments[0]);
    float vp[4], debug = 0.0f;
    fog_uniform_values(tw, th, vp, debug);
    glUniform1i(glGetUniformLocation(prog, "u_scene"), 0);
    glUniform1i(glGetUniformLocation(prog, "u_depth"), 1);
    glUniform2f(glGetUniformLocation(prog, "u_dst_size"), (float)tw, (float)th);
    glUniform4f(glGetUniformLocation(prog, "u_view"), vp[0], vp[1], vp[2], vp[3]);
    glUniform3f(glGetUniformLocation(prog, "u_fog_colour"), m_rt_fog_colour[0], m_rt_fog_colour[1], m_rt_fog_colour[2]);
    glUniform1f(glGetUniformLocation(prog, "u_fog"), fog_strength(m_rt_fog));
    glUniform1f(glGetUniformLocation(prog, "u_debug"), debug);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUseProgram(0);
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDepthMask(GL_TRUE);
    if (blend) glEnable(GL_BLEND);
    if (depth_test) glEnable(GL_DEPTH_TEST);
    if (supersampled)
        glViewport(0, 0, tw, th);
}

void GLWorldViewRenderer::ApplyGrade()
{
    ASSERT_RENDER_THREAD();
    if (!grade_wanted() || !m_resource_mapper || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcGrade);
    const GLuint prog = ResolveShaderId(m_post_grade_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    const GLRenderTarget* copy = m_resource_mapper->ResolveRenderTarget(m_fxaa_rt_handle);
    if ((prog == 0) || (quad_geom == nullptr) || (copy == nullptr) || copy->color_attachments.empty() ||
        (copy->width != m_full_screen_w) || (copy->height != m_full_screen_h))
        return;
    const GLuint screen = m_resource_mapper->GetScreenFramebuffer();
    const GLboolean blend = glIsEnabled(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, screen);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy->fbo);
    glBlitFramebuffer(0, 0, m_full_screen_w, m_full_screen_h, 0, 0, m_full_screen_w, m_full_screen_h,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, screen);
    glViewport(0, 0, m_full_screen_w, m_full_screen_h);
    glUseProgram(prog);
    glBindVertexArray(quad_geom->vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, copy->color_attachments[0]);
    float vp[4], vignette = 0.0f, grain = 0.0f;
    grade_uniform_values(vp, vignette, grain);
    static const float flat[8] = { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    const float* g = m_rt_grade_on ? m_rt_grade : flat;
    glUniform1i(glGetUniformLocation(prog, "u_scene"), 0);
    glUniform2f(glGetUniformLocation(prog, "u_dst_size"), (float)m_full_screen_w, (float)m_full_screen_h);
    glUniform3f(glGetUniformLocation(prog, "u_lift"), g[0], g[1], g[2]);
    glUniform3f(glGetUniformLocation(prog, "u_gain"), g[3], g[4], g[5]);
    glUniform1f(glGetUniformLocation(prog, "u_saturation"), g[6]);
    glUniform1f(glGetUniformLocation(prog, "u_contrast"), g[7]);
    glUniform1f(glGetUniformLocation(prog, "u_forest_shade"), m_rt_forest_shade);
    glUniform4f(glGetUniformLocation(prog, "u_view"), vp[0], vp[1], vp[2], vp[3]);
    glUniform1f(glGetUniformLocation(prog, "u_vignette"), vignette);
    glUniform1f(glGetUniformLocation(prog, "u_grain"), grain);
    glUniform1f(glGetUniformLocation(prog, "u_sharpen"), sharpen_uniform());
    glUniform1f(glGetUniformLocation(prog, "u_frame"), (float)(m_rt_grain_frame++ & 1023u));
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUseProgram(0);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDepthMask(GL_TRUE);
    if (blend) glEnable(GL_BLEND);
}

void GLWorldViewRenderer::ApplyAntiAliasing()
{
    ASSERT_RENDER_THREAD();
    if (!m_rt_fxaa || !m_resource_mapper || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcAA);
    const GLRenderTarget* rt = m_resource_mapper->ResolveRenderTarget(m_fxaa_rt_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    const GLuint prog = ResolveShaderId(m_post_fxaa_handle);
    if ((rt == nullptr) || rt->color_attachments.empty() || (quad_geom == nullptr) || (prog == 0) ||
        (rt->width != m_full_screen_w) || (rt->height != m_full_screen_h))
        return;
    const GLuint screen = m_resource_mapper->GetScreenFramebuffer();
    const GLboolean blend = glIsEnabled(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    /* the picture so far copied out, then drawn back smoothed */
    glBindFramebuffer(GL_READ_FRAMEBUFFER, screen);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rt->fbo);
    glBlitFramebuffer(0, 0, m_full_screen_w, m_full_screen_h, 0, 0, m_full_screen_w, m_full_screen_h,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, screen);
    glViewport(0, 0, m_full_screen_w, m_full_screen_h);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glUseProgram(prog);
    glBindVertexArray(quad_geom->vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, rt->color_attachments[0]);
    glUniform2f(m_post_fxaa_loc_size, (float)m_full_screen_w, (float)m_full_screen_h);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUseProgram(0);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDepthMask(GL_TRUE);
    if (blend) glEnable(GL_BLEND);
}

void GLWorldViewRenderer::SubmitPossessionLens(const IRWorldLensCmd& cmd)
{
    ASSERT_GAME_THREAD();
    m_lens_cmd = cmd;

    EnsureLensSceneRT(RendererScreenWidth(), RendererScreenHeight());

    if (cmd.type == LensPixelEffectType::Displacement || cmd.type == LensPixelEffectType::Flyeye)
        EnsureLensRemapTexture(cmd.remap_w, cmd.remap_h);
    else if (cmd.type == LensPixelEffectType::Overlay)
        EnsureLensOverlayTexture(cmd.overlay_w, cmd.overlay_h);
}

void GLWorldViewRenderer::EnsureLensSceneRT(int w, int h)
{
    if (!m_resource_mapper || w <= 0 || h <= 0)
        return;
    if (m_lens_scene_rt_handle != kInvalidGpuResource && m_lens_scene_gt_w == w && m_lens_scene_gt_h == h)
        return;

    GpuRenderTargetDesc desc;
    desc.width = w;
    desc.height = h;
    // Depth24Stencil8, not the original's depth-only GL_DEPTH_COMPONENT24
    // renderbuffer -- GpuTextureFormat has no depth-only option and
    // RealizeRenderTarget only supports texture attachments (not
    // renderbuffers). Functionally equivalent for this use (nothing reads
    // the depth buffer as a texture; GL_DEPTH_TEST is all that's needed),
    // just an unused stencil channel.
    desc.attachments = {
        { GpuTextureFormat::RGBA8, false },
        { GpuTextureFormat::Depth24Stencil8, true },
    };
    desc.debug_name = "lens_scene";

    if (m_lens_scene_rt_handle == kInvalidGpuResource)
        m_lens_scene_rt_handle = m_resource_mapper->RequestCreateRenderTarget(desc);
    else
        m_lens_scene_rt_handle = m_resource_mapper->RequestReloadRenderTarget(m_lens_scene_rt_handle, desc);

    m_lens_scene_gt_w = w;
    m_lens_scene_gt_h = h;
}

void GLWorldViewRenderer::EnsureLensRemapTexture(int w, int h)
{
    if (!m_resource_mapper || w <= 0 || h <= 0)
        return;
    if (m_lens_remap_tex_handle != kInvalidGpuResource && m_lens_remap_gt_w == w && m_lens_remap_gt_h == h)
        return;

    GpuTextureDesc desc;
    desc.width = w;
    desc.height = h;
    desc.format = GpuTextureFormat::RG16UI;
    desc.min_filter = GpuTextureFilter::Nearest;
    desc.mag_filter = GpuTextureFilter::Nearest;
    desc.wrap = GpuTextureWrap::Clamp;
    desc.debug_name = "lens_remap";

    if (m_lens_remap_tex_handle == kInvalidGpuResource)
        m_lens_remap_tex_handle = m_resource_mapper->RequestCreateTexture(desc);
    else
        m_lens_remap_tex_handle = m_resource_mapper->RequestReloadTexture(m_lens_remap_tex_handle, desc);

    m_lens_remap_gt_w = w;
    m_lens_remap_gt_h = h;
}

void GLWorldViewRenderer::EnsureLensOverlayTexture(int w, int h)
{
    if (!m_resource_mapper || w <= 0 || h <= 0)
        return;
    if (m_lens_overlay_tex_handle != kInvalidGpuResource && m_lens_overlay_gt_w == w && m_lens_overlay_gt_h == h)
        return;

    GpuTextureDesc desc;
    desc.width = w;
    desc.height = h;
    desc.format = GpuTextureFormat::R8;
    // GL_NEAREST matches COverlayRenderer::Render()'s own "nearest-neighbor
    // sampling" comment.
    desc.min_filter = GpuTextureFilter::Nearest;
    desc.mag_filter = GpuTextureFilter::Nearest;
    desc.wrap = GpuTextureWrap::Clamp;
    desc.debug_name = "lens_overlay";

    if (m_lens_overlay_tex_handle == kInvalidGpuResource)
        m_lens_overlay_tex_handle = m_resource_mapper->RequestCreateTexture(desc);
    else
        m_lens_overlay_tex_handle = m_resource_mapper->RequestReloadTexture(m_lens_overlay_tex_handle, desc);

    m_lens_overlay_gt_w = w;
    m_lens_overlay_gt_h = h;
}

void GLWorldViewRenderer::upload_lens_textures_if_dirty()
{
    if (!m_resource_mapper) return;

    switch (m_rt_lens_cmd.type)
    {
    case LensPixelEffectType::Mist:
        if (m_rt_lens_cmd.mist_pixels.size() != 256 * 256)
            break;
        if (m_lens_mist_tex_handle == kInvalidGpuResource)
        {
            GpuTextureDesc desc;
            desc.width = 256;
            desc.height = 256;
            desc.format = GpuTextureFormat::R8;
            desc.min_filter = GpuTextureFilter::Nearest;
            desc.mag_filter = GpuTextureFilter::Nearest;
            desc.wrap = GpuTextureWrap::Clamp;
            desc.debug_name = "lens_mist";
            m_lens_mist_tex_handle = m_resource_mapper->RequestCreateTexture(desc);
            m_lens_mist_uploaded_version = 0xFFFFFFFFu;
        }
        if (m_rt_lens_cmd.mist_version != m_lens_mist_uploaded_version)
        {
            const GLTexture* tex = m_resource_mapper->ResolveTexture(m_lens_mist_tex_handle);
            if (tex)
            {
                glBindTexture(GL_TEXTURE_2D, tex->id);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 256, GL_RED, GL_UNSIGNED_BYTE, m_rt_lens_cmd.mist_pixels.data());
                glBindTexture(GL_TEXTURE_2D, 0);
                m_lens_mist_uploaded_version = m_rt_lens_cmd.mist_version;
            }
        }
        break;

    case LensPixelEffectType::Displacement:
    case LensPixelEffectType::Flyeye:
        if (m_rt_lens_cmd.remap_w <= 0 || m_rt_lens_cmd.remap_h <= 0 ||
            (size_t)(m_rt_lens_cmd.remap_w * m_rt_lens_cmd.remap_h * 2) != m_rt_lens_cmd.remap_pixels.size())
            break;
        if (m_rt_lens_cmd.remap_version != m_lens_remap_uploaded_version)
        {
            const GLTexture* tex = m_resource_mapper->ResolveTexture(m_lens_remap_tex_handle);
            if (tex)
            {
                glBindTexture(GL_TEXTURE_2D, tex->id);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m_rt_lens_cmd.remap_w, m_rt_lens_cmd.remap_h,
                                GL_RG_INTEGER, GL_UNSIGNED_SHORT, m_rt_lens_cmd.remap_pixels.data());
                glBindTexture(GL_TEXTURE_2D, 0);
                m_lens_remap_uploaded_version = m_rt_lens_cmd.remap_version;
            }
        }
        break;

    case LensPixelEffectType::Overlay:
        // Sizing already settled on the game thread (EnsureLensOverlayTexture(),
        // called from SubmitPossessionLens()) -- this only uploads content.
        if (m_rt_lens_cmd.overlay_w <= 0 || m_rt_lens_cmd.overlay_h <= 0 ||
            (size_t)(m_rt_lens_cmd.overlay_w * m_rt_lens_cmd.overlay_h) != m_rt_lens_cmd.overlay_pixels.size())
            break;
        if (m_rt_lens_cmd.overlay_version != m_lens_overlay_uploaded_version)
        {
            const GLTexture* tex = m_resource_mapper->ResolveTexture(m_lens_overlay_tex_handle);
            if (tex)
            {
                glBindTexture(GL_TEXTURE_2D, tex->id);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m_rt_lens_cmd.overlay_w, m_rt_lens_cmd.overlay_h,
                                GL_RED, GL_UNSIGNED_BYTE, m_rt_lens_cmd.overlay_pixels.data());
                glBindTexture(GL_TEXTURE_2D, 0);
                m_lens_overlay_uploaded_version = m_rt_lens_cmd.overlay_version;
            }
        }
        break;

    default:
        break;
    }
}

bool GLWorldViewRenderer::BeginLensCapture(const float* clear_rgba)
{
    ASSERT_RENDER_THREAD();

    if (!m_rt_lens_cmd.active)
        return false;
    if (!m_resource_mapper)
        return false;

    GpuResourceHandle shader_handle = kInvalidGpuResource;
    switch (m_rt_lens_cmd.type)
    {
    case LensPixelEffectType::Mist:         shader_handle = m_lens_shader_mist_handle;    break;
    case LensPixelEffectType::Displacement:
    case LensPixelEffectType::Flyeye:       shader_handle = m_lens_shader_remap_handle;   break;
    case LensPixelEffectType::Overlay:      shader_handle = m_lens_shader_overlay_handle; break;
    default: break;
    }
    if (ResolveShaderId(shader_handle) == 0 && ResolveShaderId(m_lens_shader_copy_handle) == 0)
        return false;

    const GLRenderTarget* rt = m_resource_mapper->ResolveRenderTarget(m_lens_scene_rt_handle);
    if (!rt)
        return false;

    glBindFramebuffer(GL_FRAMEBUFFER, rt->fbo);
    glClearColor(clear_rgba[0], clear_rgba[1], clear_rgba[2], clear_rgba[3]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return true;
}

void GLWorldViewRenderer::ResolveLensComposite()
{
    ASSERT_RENDER_THREAD();
    if (!m_resource_mapper) return;

    glBindFramebuffer(GL_FRAMEBUFFER, m_resource_mapper->GetScreenFramebuffer());

    upload_lens_textures_if_dirty();

    const GLRenderTarget* scene_rt = m_resource_mapper->ResolveRenderTarget(m_lens_scene_rt_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    if (!scene_rt || scene_rt->color_attachments.empty() || !quad_geom)
        return;

    if (m_rt_lens_cmd.viewport_w <= 0 || m_rt_lens_cmd.viewport_h <= 0)
        return;
    const float vp_x = (float)m_rt_lens_cmd.viewport_x;
    const float vp_w = (float)m_rt_lens_cmd.viewport_w;
    const float vp_h = (float)m_rt_lens_cmd.viewport_h;

    const int dest_vp_y_gl = m_full_screen_h - m_rt_lens_cmd.viewport_y - m_rt_lens_cmd.viewport_h;
    glViewport(m_rt_lens_cmd.viewport_x, dest_vp_y_gl, m_rt_lens_cmd.viewport_w, m_rt_lens_cmd.viewport_h);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    const GLTexture* index_tex = m_resource_mapper->ResolveTexture(m_palette_index_tex_handle);
    const GLuint palette_tex_id = ResolvePaletteTexId();
    const GLuint fade_tex_id = ResolveFadeTexId();
    const bool have_index_tables = (index_tex != nullptr) && (palette_tex_id != 0) && (fade_tex_id != 0);

    glBindVertexArray(quad_geom->vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene_rt->color_attachments[0]);

    bool drawn = false;
    switch (m_rt_lens_cmd.type)
    {
    case LensPixelEffectType::Mist:
    {
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_lens_shader_mist_handle);
        const GLTexture* mist_tex = m_resource_mapper->ResolveTexture(m_lens_mist_tex_handle);
        if (prog && mist_tex && have_index_tables)
        {
            drawn = true;
            glUseProgram(prog->id);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, mist_tex->id);
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, palette_tex_id);
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_2D, index_tex->id);
            glActiveTexture(GL_TEXTURE4);
            glBindTexture(GL_TEXTURE_2D, fade_tex_id);
            glUniform1f(m_lens_mist_loc_src_x, vp_x);
            glUniform2f(m_lens_mist_loc_view_size, vp_w, vp_h);
            glUniform2f(m_lens_mist_loc_pos, m_rt_lens_cmd.mist_pos_x, m_rt_lens_cmd.mist_pos_y);
            glUniform2f(m_lens_mist_loc_sec, m_rt_lens_cmd.mist_sec_x, m_rt_lens_cmd.mist_sec_y);
            glUniform1f(m_lens_mist_loc_lightness, (float)m_rt_lens_cmd.mist_lightness);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
        break;
    }

    case LensPixelEffectType::Displacement:
    case LensPixelEffectType::Flyeye:
    {
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_lens_shader_remap_handle);
        const GLTexture* remap_tex = m_resource_mapper->ResolveTexture(m_lens_remap_tex_handle);
        if (prog && remap_tex)
        {
            drawn = true;
            glUseProgram(prog->id);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, remap_tex->id);
            glUniform1f(m_lens_remap_loc_src_x, vp_x);
            glUniform2f(m_lens_remap_loc_view_size, vp_w, vp_h);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
        break;
    }

    case LensPixelEffectType::Overlay:
    {
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_lens_shader_overlay_handle);
        const GLTexture* overlay_tex = m_resource_mapper->ResolveTexture(m_lens_overlay_tex_handle);
        if (prog && overlay_tex && have_index_tables)
        {
            drawn = true;
            glUseProgram(prog->id);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, overlay_tex->id);
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, palette_tex_id);
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_2D, index_tex->id);
            glUniform1f(m_lens_overlay_loc_src_x, vp_x);
            glUniform2f(m_lens_overlay_loc_view_size, vp_w, vp_h);
            glUniform1i(m_lens_overlay_loc_alpha, (GLint)(m_rt_lens_cmd.overlay_alpha * 256.0f + 0.5f));
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
        break;
    }

    default:
        break;
    }

    if (!drawn)
    {
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_lens_shader_copy_handle);
        if (prog)
        {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, scene_rt->color_attachments[0]);
            glUseProgram(prog->id);
            glUniform1f(m_lens_copy_loc_src_x, vp_x);
            glUniform2f(m_lens_copy_loc_view_size, vp_w, vp_h);
            glUniform1f(m_lens_copy_loc_blur, m_rt_lens_cmd.blur_radius);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
    }

    glUseProgram(0);
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glDepthMask(GL_TRUE);
    // Everything drawn after the lens (UI, overlays) expects the full screen.
    glViewport(0, 0, m_full_screen_w, m_full_screen_h);
}

void GLWorldViewRenderer::append_shadow_quad(const struct BucketKindCreatureShadow* sh,
                                             int32_t draw_idx, const unsigned char* data,
                                             int src_w, int src_h)
{
    if (m_shadow_shader_handle == kInvalidGpuResource)
        return;  // shadow GL resources unavailable this run -- no fallback needed, just skip

    ShadowSubmission cmd;
    cmd.canopy = sh->color_value > 0;
    const float uv_extent = cmd.canopy ? 1.0f : (float)SpriteCells::k_page_texels;
    const struct PolyPoint* pts[4] = { &sh->vertex_first, &sh->vertex_second, &sh->vertex_third, &sh->vertex_fourth };
    for (int i = 0; i < 4; i++)
    {
        cmd.x[i] = (float)pts[i]->X;
        cmd.y[i] = (float)pts[i]->Y;
        // Canopy shadows use the unit square. Other U/V are TO_FIXED() content-pixel offsets (0..src_w-1 / 0..src_h-1): within the frame, in page units
        // (Endless Keeper: the shader adds where the frame sits in its sprite page)
        cmd.u[i] = (float)pts[i]->U / 65536.0f / uv_extent;
        cmd.v[i] = (float)pts[i]->V / 65536.0f / uv_extent;
    }
    cmd.z_ndc   = 2.0f * (float)sh->bucket_idx / (float)(BUCKETS_COUNT - 1) - 1.0f;
    // dist_sq is clamped to [16,31] by create_shadows() -- approximate linear falloff (closer = darker). 
    // Todo make configurable?
    const float dist_sq = (float)sh->vertex_first.S;
    const float t = std::min(std::max((dist_sq - 16.0f) / 15.0f, 0.0f), 1.0f);
    cmd.darken = cmd.canopy ? 0.0072f * sh->color_value : 0.55f - 0.35f * t;
    cmd.draw_idx = draw_idx;
    cmd.data     = data;
    cmd.src_w    = src_w;
    cmd.src_h    = src_h;
    m_shadow_cmds.push_back(cmd);
}

/* Endless Keeper (WATER_SHADER, 2026-12-05): fxdata/watertex.dat, the textures of #NVJOB Simple Water Shaders (MIT,
 * Copyright (c) 2016 #NVJOB Nicholas Veselov), halved to 512 and packed as two RGBA8 layers: (normal map 0 xy, normal
 * map 1 xy) and (albedo 0, albedo 1, height). "EKWT", u32 version 1, size, layers, zsize, then zlib. */
static bool load_water_tex_file(std::vector<uint8_t>& px, int& size, int& layers)
{
    const char* fname = prepare_file_path(FGrp_FxData, "watertex.dat");
    FILE* f = (fname != nullptr) ? fopen(fname, "rb") : nullptr;
    if (f == nullptr)
    {
        SYNCLOG("Water shader: no %s, water stays as it is", (fname != nullptr) ? fname : "watertex.dat");
        return false;
    }
    std::vector<unsigned char> file;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        file.insert(file.end(), buf, buf + n);
    fclose(f);
    auto rd32 = [&](size_t o) { return (uint32_t)file[o] | ((uint32_t)file[o + 1] << 8) | ((uint32_t)file[o + 2] << 16) | ((uint32_t)file[o + 3] << 24); };
    if ((file.size() < 20) || (memcmp(file.data(), "EKWT", 4) != 0) || (rd32(4) != 1))
    {
        ERRORLOG("Water shader: %s is not a water texture file", fname);
        return false;
    }
    size = (int)rd32(8);
    layers = (int)rd32(12);
    const uint32_t zsize = rd32(16);
    if ((size < 16) || (size > 2048) || (layers != 2) || (20 + (size_t)zsize > file.size()))
    {
        ERRORLOG("Water shader: %s is damaged", fname);
        return false;
    }
    px.resize((size_t)size * size * 4 * layers);
    uLongf out_len = (uLongf)px.size();
    if ((uncompress(px.data(), &out_len, &file[20], zsize) != Z_OK) || (out_len != px.size()))
    {
        ERRORLOG("Water shader: %s does not unpack", fname);
        return false;
    }
    SYNCLOG("Water shader: textures %dx%d, %d layers", size, size, layers);
    return true;
}

float GLWorldViewRenderer::water_strength()
{
    static const float k_water[4] = { 0.0f, 0.6f, 1.0f, 1.4f };
    if (water_shader_level > 0)
        return 0.0f;   /* (WATER_SHADER draws the water itself) */
    return ((water_effects_level > 0) && (water_effects_level <= 3)) ? k_water[water_effects_level] : 0.0f;
}

float GLWorldViewRenderer::shadow_softness()
{
    static const float k_soft[4] = { 0.0f, 0.6f, 1.0f, 1.5f };
    return ((soft_shadows_level > 0) && (soft_shadows_level <= 3)) ? k_soft[soft_shadows_level] : 0.0f;
}

void GLWorldViewRenderer::soften_shadow_quad(const ShadowSubmission& in, float soft, float x[4], float y[4], float u[4], float v[4])
{
    // corners: 0 near/left (u 0, v last), 1 far/left (0, 0), 2 far/right (u last, 0), 3 near/right (u last, v last)
    const float umax = in.u[2], vmax = in.v[0];
    const float r = soft * 0.14f * std::max(umax, vmax);     // the blur's widest reach, as in SHADOW_FRAGMENT_SHADER
    const float a = (umax > 1e-5f) ? r / umax : 0.0f;
    const float b = (vmax > 1e-5f) ? r / vmax : 0.0f;
    const float ss[4] = { -a, -a, 1.0f + a, 1.0f + a };
    const float tt[4] = { 1.0f + b, -b, -b, 1.0f + b };
    for (int i = 0; i < 4; i++)
    {
        const float s = ss[i], t = tt[i];
        x[i] = (1.0f - t) * ((1.0f - s) * in.x[1] + s * in.x[2]) + t * ((1.0f - s) * in.x[0] + s * in.x[3]);
        y[i] = (1.0f - t) * ((1.0f - s) * in.y[1] + s * in.y[2]) + t * ((1.0f - s) * in.y[0] + s * in.y[3]);
        u[i] = s * umax;
        v[i] = t * vmax;
    }
}

void GLWorldViewRenderer::draw_shadows_gpu()
{
    draw_shadow_pass(false);
}

void GLWorldViewRenderer::draw_shadow_pass(bool canopy)
{
    if (m_rt_shadow_cmds.empty() || !m_resource_mapper)
        return;
    const GLProgram* const shadow_prog = m_resource_mapper->ResolveProgram(m_shadow_shader_handle);
    const GLGeometryBuffer* const shadow_geom = m_resource_mapper->ResolveGeometryBuffer(m_shadow_geom_handle);
    if (!shadow_prog || !shadow_geom)
        return;

    std::vector<ShadowGLVertex>& s_verts = s_shadow_verts;
    s_verts.clear();
    s_verts.reserve(m_rt_shadow_cmds.size() * 6);
    const float soft = canopy ? 0.0f : shadow_softness();

    for (const auto& cmd : m_rt_shadow_cmds)
    {
        if (cmd.canopy != canopy) continue;
        // A negative layer selects the analytic shadow, independent of the sprite atlas.
        const int layer = canopy ? -1 : resolve_atlas_layer(cmd.draw_idx, cmd.data, cmd.src_w, cmd.src_h);
        if (!canopy && layer < 0)
            continue;  // atlas full/unsupported -- shadow silently dropped, matches
                       // the sprite pass's own "no CPU fallback for this beat" scope

        float qx[4], qy[4], qu[4], qv[4];
        if (soft > 0.0f)
            soften_shadow_quad(cmd, soft, qx, qy, qu, qv);
        else
            for (int i = 0; i < 4; i++) { qx[i] = cmd.x[i]; qy[i] = cmd.y[i]; qu[i] = cmd.u[i]; qv[i] = cmd.v[i]; }
        const int tri[6] = { 0, 1, 2, 0, 2, 3 };
        for (int t : tri)
        {
            ShadowGLVertex gv;
            gv.x = qx[t];
            gv.y = qy[t];
            gv.u = qu[t];
            gv.v = qv[t];
            gv.layer  = (float)layer;
            gv.z_ndc  = cmd.z_ndc;
            gv.darken = cmd.darken;
            gv.umax = cmd.u[2];
            gv.vmax = cmd.v[0];
            gv.soft = soft;
            s_verts.push_back(gv);
        }
    }
    if (s_verts.empty())
        return;

    glBindBuffer(GL_ARRAY_BUFFER, shadow_geom->vbo);
    m_resource_mapper->BufferData(shadow_geom->vbo, GL_ARRAY_BUFFER, (GLsizeiptr)(s_verts.size() * sizeof(ShadowGLVertex)),
                 s_verts.data(), GL_STREAM_DRAW);

    glUseProgram(shadow_prog->id);
    glBindVertexArray(shadow_geom->vao);
    glUniform2f(m_shadow_loc_viewport, (float)m_draw_screen_w, (float)m_draw_screen_h);

    const GLTexture* sprite_array_tex = m_resource_mapper->ResolveTexture(m_kspr_sprite_array_handle);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, sprite_array_tex ? sprite_array_tex->id : 0);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_SRC_COLOR);
    glDepthMask(GL_FALSE);  // shadows test against tile depth but don't occlude each other

    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)s_verts.size());

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

/******************************************************************************/
// Keeper sprites
namespace {
/** Mechanical helper for init_keeper_sprite_shader()'s many "create program,
 *  resolve, cache uniform locations if it linked" blocks -- returns the
 *  resolved GLProgram* (nullptr on failure), so the caller's own
 *  uniform-caching code (which differs per shader) stays inline. */
const GLProgram* CreateKsprProgram(GLResourceMapper* mapper, GpuResourceHandle& handle,
                                   const char* vs_src, const char* fs_src, const char* debug_name)
{
    GpuProgramDesc desc;
    desc.vertex_src = vs_src;
    desc.fragment_src = fs_src;
    desc.debug_name = debug_name;
    handle = mapper->RequestCreateProgram(desc);
    return mapper->ResolveProgram(handle);
}
} // namespace

bool GLWorldViewRenderer::init_keeper_sprite_shader()
{
    if (!m_resource_mapper) return false;

    // Non-instanced fallback: single-texture, palette+CLUT shader.
    const GLProgram* kspr_prog = CreateKsprProgram(m_resource_mapper, m_kspr_shader_handle,
        KSPR_VERTEX_SHADER, KSPR_FRAGMENT_SHADER, "kspr");
    if (!kspr_prog)
    {
        ERRORLOG("GLWorldViewRenderer: keeper-sprite shader link error");
        return false;
    }
    glUseProgram(kspr_prog->id);
    m_kspr_loc_viewport = glGetUniformLocation(kspr_prog->id, "u_viewport");
    m_kspr_loc_sprite   = glGetUniformLocation(kspr_prog->id, "u_sprite");
    m_kspr_loc_palette  = glGetUniformLocation(kspr_prog->id, "u_palette");
    m_kspr_loc_alpha    = glGetUniformLocation(kspr_prog->id, "u_alpha");
    m_kspr_loc_smooth   = glGetUniformLocation(kspr_prog->id, "u_smooth");
    m_kspr_loc_srelief  = glGetUniformLocation(kspr_prog->id, "u_srelief");
    m_kspr_loc_slight   = glGetUniformLocation(kspr_prog->id, "u_slight");
    m_kspr_loc_z_ndc    = glGetUniformLocation(kspr_prog->id, "u_z_ndc");
    glUniform1i(m_kspr_loc_sprite,  0);  // GL_TEXTURE0
    glUniform1i(m_kspr_loc_palette, 1);  // GL_TEXTURE1
    glUseProgram(0);

    // Additive-glow variant
    {
        const GLProgram* glow_prog = CreateKsprProgram(m_resource_mapper, m_kspr_glow_shader_handle,
            KSPR_VERTEX_SHADER, KSPR_GLOW_FRAGMENT_SHADER, "kspr_glow");
        if (glow_prog)
        {
            glUseProgram(glow_prog->id);
            m_kspr_glow_loc_viewport = glGetUniformLocation(glow_prog->id, "u_viewport");
            m_kspr_glow_loc_sprite   = glGetUniformLocation(glow_prog->id, "u_sprite");
            m_kspr_glow_loc_z_ndc    = glGetUniformLocation(glow_prog->id, "u_z_ndc");
            m_kspr_glow_loc_palette_xform = glGetUniformLocation(glow_prog->id, "u_palette_xform");
            m_kspr_glow_loc_darken   = glGetUniformLocation(glow_prog->id, "u_darken");
            glUniform1i(m_kspr_glow_loc_sprite, 0);  // GL_TEXTURE0
            glUseProgram(0);
        }
        else
        {
            WARNLOG("GLWorldViewRenderer: keeper-sprite glow shader unavailable");
        }
    }

    // Reusable 256x256 RG8 texture -- overwritten per sprite. Zero-initialised
    // so unwritten regions sample as zero coverage (transparent) rather than
    // undefined garbage.
    {
        static const uint8_t s_zero_256x256[k_kspr_decode_dim * k_kspr_decode_dim * 2] = {};   // (as big as a frame can be)
        GpuTextureDesc desc;
        desc.width = k_kspr_decode_dim;
        desc.height = k_kspr_decode_dim;
        desc.format = GpuTextureFormat::RG8;
        desc.min_filter = GpuTextureFilter::Nearest;
        desc.mag_filter = GpuTextureFilter::Nearest;
        desc.wrap = GpuTextureWrap::Clamp;
        desc.initial_pixels.assign(s_zero_256x256, s_zero_256x256 + sizeof(s_zero_256x256));
        desc.debug_name = "kspr_sprite";
        m_kspr_sprite_tex_handle = m_resource_mapper->RequestCreateTexture(desc);
        if (m_resource_mapper->ResolveTexture(m_kspr_sprite_tex_handle) == nullptr)
        {
            ERRORLOG("GLWorldViewRenderer: keeper-sprite texture realization failed");
            return false;
        }
    }

    // VAO + VBO: 6 vertices x (pos, local px, map, src, flip) = 11 floats each
    {
        GpuGeometryBufferDesc desc;
        desc.vertex_stride = 11 * (uint32_t)sizeof(float);
        desc.attribs = {
            { 0, 2, GpuVertexAttribType::Float, 0 },
            { 1, 2, GpuVertexAttribType::Float, 2 * (uint32_t)sizeof(float) },
            { 2, 4, GpuVertexAttribType::Float, 4 * (uint32_t)sizeof(float) },
            { 3, 2, GpuVertexAttribType::Float, 8 * (uint32_t)sizeof(float) },
            { 4, 1, GpuVertexAttribType::Float, 10 * (uint32_t)sizeof(float) },
        };
        desc.dynamic = true;
        desc.initial_vertex_capacity = 6 * 11 * sizeof(float);
        desc.debug_name = "kspr_geom";
        m_kspr_geom_handle = m_resource_mapper->RequestCreateGeometryBuffer(desc);
        if (m_resource_mapper->ResolveGeometryBuffer(m_kspr_geom_handle) == nullptr)
        {
            ERRORLOG("GLWorldViewRenderer: keeper-sprite geometry buffer realization failed");
            return false;
        }
    }

    // Attempt to build the sprite decode atlas (GL_TEXTURE_2D_ARRAY).
    do {
        const GLProgram* atlas_prog = CreateKsprProgram(m_resource_mapper, m_kspr_atlas_shader_handle,
            KSPR_VERTEX_SHADER, KSPR_ARRAY_FRAGMENT_SHADER, "kspr_array");
        if (!atlas_prog)
        {
            WARNLOG("kspr_array shader link failed");
            break;
        }
        glUseProgram(atlas_prog->id);
        m_kspr_atlas_loc_viewport = glGetUniformLocation(atlas_prog->id, "u_viewport");
        m_kspr_atlas_loc_sprite   = glGetUniformLocation(atlas_prog->id, "u_sprite");
        m_kspr_atlas_loc_clut     = glGetUniformLocation(atlas_prog->id, "u_clut");
        m_kspr_atlas_loc_alpha    = glGetUniformLocation(atlas_prog->id, "u_alpha");
        m_kspr_atlas_loc_z_ndc    = glGetUniformLocation(atlas_prog->id, "u_z_ndc");
        m_kspr_atlas_loc_layer    = glGetUniformLocation(atlas_prog->id, "u_layer");
        m_kspr_atlas_loc_clut_v   = glGetUniformLocation(atlas_prog->id, "u_clut_v");
        m_kspr_atlas_loc_smooth   = glGetUniformLocation(atlas_prog->id, "u_smooth");
        m_kspr_atlas_loc_srelief  = glGetUniformLocation(atlas_prog->id, "u_srelief");
        m_kspr_atlas_loc_slight   = glGetUniformLocation(atlas_prog->id, "u_slight");
        glUniform1i(m_kspr_atlas_loc_sprite, 0);  // GL_TEXTURE0
        glUniform1i(m_kspr_atlas_loc_clut,   1);  // GL_TEXTURE1
        glUseProgram(0);

        // Additive-glow variant of the atlas shader
        {
            const GLProgram* atlas_glow_prog = CreateKsprProgram(m_resource_mapper, m_kspr_atlas_glow_shader_handle,
                KSPR_VERTEX_SHADER, KSPR_ARRAY_GLOW_FRAGMENT_SHADER, "kspr_array_glow");
            if (atlas_glow_prog)
            {
                glUseProgram(atlas_glow_prog->id);
                m_kspr_atlas_glow_loc_viewport = glGetUniformLocation(atlas_glow_prog->id, "u_viewport");
                m_kspr_atlas_glow_loc_sprite   = glGetUniformLocation(atlas_glow_prog->id, "u_sprite");
                m_kspr_atlas_glow_loc_z_ndc    = glGetUniformLocation(atlas_glow_prog->id, "u_z_ndc");
                m_kspr_atlas_glow_loc_layer    = glGetUniformLocation(atlas_glow_prog->id, "u_layer");
                m_kspr_atlas_glow_loc_palette_xform = glGetUniformLocation(atlas_glow_prog->id, "u_palette_xform");
                m_kspr_atlas_glow_loc_darken   = glGetUniformLocation(atlas_glow_prog->id, "u_darken");
                glUniform1i(m_kspr_atlas_glow_loc_sprite, 0);  // GL_TEXTURE0
                glUseProgram(0);
            }
            else
            {
                WARNLOG("GLWorldViewRenderer: failed to compile keeper-sprite array glow shader");
            }
        }

        // The sprite pages (Endless Keeper, 2026-12-03): a few at first, more as frames come in. Endless Keeper
        // (2026-11-10): an AMD integrated GPU (Ryzen 9 5900HS) refused a 2048-layer array and creatures and the heart
        // went invisible; the driver's limit is respected and a refusal is met by asking for fewer.
        {
            const char *gl_vendor = (const char *)glGetString(GL_VENDOR);
            const char *gl_renderer = (const char *)glGetString(GL_RENDERER);
            const char *gl_version = (const char *)glGetString(GL_VERSION);
            GLint max_layers = 0;
            glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &max_layers);
            SYNCLOG("GLWorldViewRenderer: %s / %s / OpenGL %s, max array layers %d", gl_vendor ? gl_vendor : "?",
                gl_renderer ? gl_renderer : "?", gl_version ? gl_version : "?", (int)max_layers);
            if (!make_first_kspr_pages((int32_t)max_layers, "GLWorldViewRenderer"))
            {
                m_kspr_atlas_shader_handle = kInvalidGpuResource;
                m_kspr_atlas_glow_shader_handle = kInvalidGpuResource;
                break;
            }
        }
    } while (false);

    // CLUT texture -- only useful (and only allocated) when the atlas shader
    // compiled successfully.
    if (m_kspr_atlas_shader_handle != kInvalidGpuResource && m_kspr_clut_tex_handle == kInvalidGpuResource)
    {
        // Clear the entire CLUT to zero (transparent black) so unwritten
        // rows never produce garbage. Only 256*k_clut_rows*4 = 128 KB.
        std::vector<uint8_t> zero_clut((size_t)256 * k_clut_rows * 4, 0);
        GpuTextureDesc desc;
        desc.width = 256;
        desc.height = k_clut_rows;
        desc.format = GpuTextureFormat::RGBA8;
        desc.min_filter = GpuTextureFilter::Nearest;
        desc.mag_filter = GpuTextureFilter::Nearest;
        desc.wrap = GpuTextureWrap::Clamp;
        desc.initial_pixels = std::move(zero_clut);
        desc.debug_name = "kspr_clut";
        m_kspr_clut_tex_handle = m_resource_mapper->RequestCreateTexture(desc);
        m_resource_mapper->ResolveTexture(m_kspr_clut_tex_handle); // force realization now
        m_kspr_clut_used = 1;
    }

    // ── Depth-fail outline shaders ───────────────────────────────────
    // Todo : fix and customise,the colour should be the owner's colour of the creature, same rules as unclaimed rooms
    {
        const GLProgram* outline_prog = CreateKsprProgram(m_resource_mapper, m_kspr_outline_shader_handle,
            KSPR_VERTEX_SHADER, KSPR_OUTLINE_FRAGMENT_SHADER, "kspr_outline");
        if (outline_prog)
        {
            glUseProgram(outline_prog->id);
            m_kspr_outline_loc_viewport = glGetUniformLocation(outline_prog->id, "u_viewport");
            m_kspr_outline_loc_sprite   = glGetUniformLocation(outline_prog->id, "u_sprite");
            m_kspr_outline_loc_z_ndc    = glGetUniformLocation(outline_prog->id, "u_z_ndc");
            m_kspr_outline_loc_color    = glGetUniformLocation(outline_prog->id, "u_outline_color");
            glUniform1i(m_kspr_outline_loc_sprite, 0); // GL_TEXTURE0
            glUseProgram(0);
        }
        else
        {
            WARNLOG("GLWorldViewRenderer: kspr_outline shader link failed");
        }

        if (m_kspr_atlas_shader_handle != kInvalidGpuResource)
        {
            const GLProgram* atlas_outline_prog = CreateKsprProgram(m_resource_mapper, m_kspr_atlas_outline_shader_handle,
                KSPR_VERTEX_SHADER, KSPR_ARRAY_OUTLINE_FRAGMENT_SHADER, "kspr_array_outline");
            if (atlas_outline_prog)
            {
                glUseProgram(atlas_outline_prog->id);
                m_kspr_atlas_outline_loc_viewport = glGetUniformLocation(atlas_outline_prog->id, "u_viewport");
                m_kspr_atlas_outline_loc_sprite   = glGetUniformLocation(atlas_outline_prog->id, "u_sprite");
                m_kspr_atlas_outline_loc_z_ndc    = glGetUniformLocation(atlas_outline_prog->id, "u_z_ndc");
                m_kspr_atlas_outline_loc_color    = glGetUniformLocation(atlas_outline_prog->id, "u_outline_color");
                m_kspr_atlas_outline_loc_layer    = glGetUniformLocation(atlas_outline_prog->id, "u_layer");
                glUniform1i(m_kspr_atlas_outline_loc_sprite, 0); // GL_TEXTURE0
                glUseProgram(0);
            }
            else
            {
                WARNLOG("GLWorldViewRenderer: kspr_array_outline shader link failed");
            }
        }
    }

    // ── Edge-detect outline shaders ──────────────────────────────────
    // Todo : fix and customise,the colour should be the owner's colour of the creature, same rules as unclaimed rooms
    {
        const GLProgram* edge_prog = CreateKsprProgram(m_resource_mapper, m_kspr_edge_shader_handle,
            KSPR_VERTEX_SHADER, KSPR_EDGE_FRAGMENT_SHADER, "kspr_edge");
        if (edge_prog)
        {
            glUseProgram(edge_prog->id);
            m_kspr_edge_loc_viewport = glGetUniformLocation(edge_prog->id, "u_viewport");
            m_kspr_edge_loc_sprite   = glGetUniformLocation(edge_prog->id, "u_sprite");
            m_kspr_edge_loc_z_ndc    = glGetUniformLocation(edge_prog->id, "u_z_ndc");
            m_kspr_edge_loc_color    = glGetUniformLocation(edge_prog->id, "u_outline_color");
            glUniform1i(m_kspr_edge_loc_sprite, 0);
            glUseProgram(0);
        }
        else
        {
            WARNLOG("GLWorldViewRenderer: kspr_edge shader link failed");
        }

        if (m_kspr_atlas_shader_handle != kInvalidGpuResource)
        {
            const GLProgram* atlas_edge_prog = CreateKsprProgram(m_resource_mapper, m_kspr_atlas_edge_shader_handle,
                KSPR_VERTEX_SHADER, KSPR_ARRAY_EDGE_FRAGMENT_SHADER, "kspr_array_edge");
            if (atlas_edge_prog)
            {
                glUseProgram(atlas_edge_prog->id);
                m_kspr_atlas_edge_loc_viewport = glGetUniformLocation(atlas_edge_prog->id, "u_viewport");
                m_kspr_atlas_edge_loc_sprite   = glGetUniformLocation(atlas_edge_prog->id, "u_sprite");
                m_kspr_atlas_edge_loc_z_ndc    = glGetUniformLocation(atlas_edge_prog->id, "u_z_ndc");
                m_kspr_atlas_edge_loc_color    = glGetUniformLocation(atlas_edge_prog->id, "u_outline_color");
                m_kspr_atlas_edge_loc_layer    = glGetUniformLocation(atlas_edge_prog->id, "u_layer");
                glUniform1i(m_kspr_atlas_edge_loc_sprite, 0);
                glUseProgram(0);
            }
            else
            {
                WARNLOG("GLWorldViewRenderer: kspr_array_edge shader link failed");
            }
        }
    }

    SYNCLOG("GLWorldViewRenderer: keeper-sprite shader initialised");

    // Instanced fast path: optional, requires the decode atlas. Failure just
    // leaves the per-sprite path active (handle invalid gates usage in
    // gpu_execute_passes()).
    if (m_kspr_sprite_array_handle != kInvalidGpuResource && !init_keeper_sprite_instancing())
        WARNLOG("GLWorldViewRenderer: sprite instancing unavailable, using per-sprite path");

    return true;
}

bool GLWorldViewRenderer::init_keeper_sprite_instancing()
{
    if (!m_resource_mapper) return false;

    const GLProgram* inst_prog = CreateKsprProgram(m_resource_mapper, m_kspr_inst_shader_handle,
        KSPR_INST_VERTEX_SHADER, KSPR_INST_FRAGMENT_SHADER, "kspr_inst");
    if (!inst_prog)
        return false;

    glUseProgram(inst_prog->id);
    m_kspr_inst_loc_viewport = glGetUniformLocation(inst_prog->id, "u_viewport");
    m_kspr_inst_loc_palette_xform = glGetUniformLocation(inst_prog->id, "u_palette_xform");
    m_kspr_inst_loc_smooth = glGetUniformLocation(inst_prog->id, "u_smooth");
    m_kspr_inst_loc_srelief = glGetUniformLocation(inst_prog->id, "u_srelief");
    glUniform1i(glGetUniformLocation(inst_prog->id, "u_sprite"), 0);  // GL_TEXTURE0
    glUniform1i(glGetUniformLocation(inst_prog->id, "u_clut"),   1);  // GL_TEXTURE1
    glUseProgram(0);

    static const float k_unit_quad[8] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.0f, 1.0f,
        1.0f, 1.0f,
    };
    {
        GpuGeometryBufferDesc desc;
        desc.vertex_stride = 2 * (uint32_t)sizeof(float);
        desc.attribs = { { 0, 2, GpuVertexAttribType::Float, 0 } };
        desc.dynamic = false; // static unit quad, content never changes
        desc.initial_vertex_capacity = sizeof(k_unit_quad);
        desc.debug_name = "kspr_inst_quad";
        m_kspr_inst_quad_geom_handle = m_resource_mapper->RequestCreateGeometryBuffer(desc);
        const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_kspr_inst_quad_geom_handle);
        if (!quad_geom) return false;
        glBindBuffer(GL_ARRAY_BUFFER, quad_geom->vbo);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(k_unit_quad), k_unit_quad);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }

    // Attribute byte offsets, locked to KsprInstance's layout.
    static_assert(sizeof(KsprInstance) == 76, "KsprInstance layout changed -- update attrib offsets");
    constexpr uintptr_t k_inst_off_rect  = 0;   // float[4]
    constexpr uintptr_t k_inst_off_src   = 16;  // float[2]
    constexpr uintptr_t k_inst_off_map   = 24;  // float[4]
    constexpr uintptr_t k_inst_off_misc  = 40;  // layer, clut_v, alpha, z_ndc
    constexpr uintptr_t k_inst_off_flags = 56;  // uint32_t
    constexpr uintptr_t k_inst_off_light = 60;  // float[4]

    {
        GpuGeometryBufferDesc desc;
        desc.vertex_stride = (uint32_t)sizeof(KsprInstance);
        desc.dynamic = true;
        desc.debug_name = "kspr_inst_geom";
        m_kspr_inst_geom_handle = m_resource_mapper->RequestCreateGeometryBuffer(desc);
    }
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_kspr_inst_quad_geom_handle);
    const GLGeometryBuffer* inst_geom = m_resource_mapper->ResolveGeometryBuffer(m_kspr_inst_geom_handle);
    if (!quad_geom || !inst_geom) return false;

    glBindVertexArray(inst_geom->vao);
    glBindBuffer(GL_ARRAY_BUFFER, quad_geom->vbo);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, inst_geom->vbo);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(KsprInstance),
                          (void*)k_inst_off_rect);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(KsprInstance),
                          (void*)k_inst_off_src);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(KsprInstance),
                          (void*)k_inst_off_misc);
    glVertexAttribIPointer(4, 1, GL_UNSIGNED_INT, sizeof(KsprInstance),
                           (void*)k_inst_off_flags);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(KsprInstance),
                          (void*)k_inst_off_map);
    glVertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, sizeof(KsprInstance),
                          (void*)k_inst_off_light);
    for (GLuint loc = 1; loc <= 6; ++loc)
    {
        glEnableVertexAttribArray(loc);
        glVertexAttribDivisor(loc, 1);
    }
    glBindVertexArray(0);

    // Instanced depth-fail outline shader
    {
        const GLProgram* inst_outline_prog = CreateKsprProgram(m_resource_mapper, m_kspr_inst_outline_shader_handle,
            KSPR_INST_OUTLINE_VERTEX_SHADER, KSPR_INST_OUTLINE_FRAGMENT_SHADER, "kspr_inst_outline");
        if (inst_outline_prog)
        {
            glUseProgram(inst_outline_prog->id);
            m_kspr_inst_outline_loc_viewport = glGetUniformLocation(inst_outline_prog->id, "u_viewport");
            glUniform1i(glGetUniformLocation(inst_outline_prog->id, "u_sprite"), 0);
            glUseProgram(0);
        }
    }

    // Instanced edge-detect shader -- shares the same vertex shader and VAO
    // as the instanced outline, but uses edge-detection in the fragment shader.
    {
        const GLProgram* inst_edge_prog = CreateKsprProgram(m_resource_mapper, m_kspr_inst_edge_shader_handle,
            KSPR_INST_OUTLINE_VERTEX_SHADER, KSPR_INST_EDGE_FRAGMENT_SHADER, "kspr_inst_edge");
        if (inst_edge_prog)
        {
            glUseProgram(inst_edge_prog->id);
            m_kspr_inst_edge_loc_viewport = glGetUniformLocation(inst_edge_prog->id, "u_viewport");
            glUniform1i(glGetUniformLocation(inst_edge_prog->id, "u_sprite"), 0);
            glUseProgram(0);
        }
    }

    // Outline VAO: same shared unit quad, KsprOutlineInstance layout.
    static_assert(sizeof(KsprOutlineInstance) == 68, "KsprOutlineInstance layout changed -- update attrib offsets");
    constexpr uintptr_t k_outl_off_rect  = 0;   // float[4]
    constexpr uintptr_t k_outl_off_src   = 16;  // float[2]
    constexpr uintptr_t k_outl_off_map   = 24;  // float[4]
    constexpr uintptr_t k_outl_off_lzf   = 40;  // layer, z_ndc, flip
    constexpr uintptr_t k_outl_off_color = 52;  // float[4]

    {
        GpuGeometryBufferDesc desc;
        desc.vertex_stride = (uint32_t)sizeof(KsprOutlineInstance);
        desc.dynamic = true;
        desc.debug_name = "kspr_inst_outline_geom";
        m_kspr_inst_outline_geom_handle = m_resource_mapper->RequestCreateGeometryBuffer(desc);
    }
    const GLGeometryBuffer* outline_geom = m_resource_mapper->ResolveGeometryBuffer(m_kspr_inst_outline_geom_handle);
    if (!outline_geom) return false;

    glBindVertexArray(outline_geom->vao);
    glBindBuffer(GL_ARRAY_BUFFER, quad_geom->vbo);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, outline_geom->vbo);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(KsprOutlineInstance),
                          (void*)k_outl_off_rect);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(KsprOutlineInstance),
                          (void*)k_outl_off_src);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(KsprOutlineInstance),
                          (void*)k_outl_off_lzf);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(KsprOutlineInstance),
                          (void*)k_outl_off_color);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(KsprOutlineInstance),
                          (void*)k_outl_off_map);
    for (GLuint loc = 1; loc <= 5; ++loc)
    {
        glEnableVertexAttribArray(loc);
        glVertexAttribDivisor(loc, 1);
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    SYNCLOG("GLWorldViewRenderer: instanced keeper-sprite path ready");
    return true;
}

/******************************************************************************/

void GLWorldViewRenderer::BeginWorldPass(int w, int h, int vp_x, int vp_y)
{
    ASSERT_GAME_THREAD();

    m_screen_w         = w;
    m_screen_h         = h;
    m_vp_x             = vp_x;
    m_vp_y             = vp_y;
    m_current_bucket   = 0;
    m_world_pass_active = true;
    m_sprite_entry_seq  = 0;
    m_kspr_pass_start   = m_kspr_ir.size();

    gpu_flush();
    m_cmd_vert_start = m_vert_count;

    // Set the vec globals that bucket-list filling code reads
    // (setup_rotate_stuff, fill_in_points_*, etc.) without the software
    // world pass's setup_vecs(), which also points vec_screen/poly_screen
    // at the CPU raster's target -- unnecessary for the GPU path.
    if (w > 0) vec_window_width  = (long)w;
    if (h > 0) vec_window_height = (long)h;
}

/******************************************************************************/

bool GLWorldViewRenderer::append_triangle(int tile_id,
                                           const struct PolyPoint* p0,
                                           const struct PolyPoint* p1,
                                           const struct PolyPoint* p2,
                                           int32_t cam_z0, int32_t cam_z1, int32_t cam_z2,
                                           int32_t wx0, int32_t wy0, int32_t wz0,
                                           int32_t wx1, int32_t wy1, int32_t wz1,
                                           int32_t wx2, int32_t wy2, int32_t wz2,
                                           int ground, int32_t gx, int32_t gy)
{
    if (!m_world_write_cmds)
        return false;
    std::vector<WorldVertex>& verts_vec = m_world_write_cmds->tile_verts;
    if (m_vert_count == 0 && !m_world_write_cmds->tops.previous.empty())
    {
        // Leaving the gathered path. Reuse storage without retaining obsolete keys.
        verts_vec.swap(m_world_write_cmds->tops.previous);
        verts_vec.clear();
        m_world_write_cmds->tops.keys.clear();
    }
    verts_vec.resize((size_t)(m_vert_count + 3));
    int snow_layer = m_snow_cap_layer, snow_tile = m_snow_cap_tile;
    fill_triangle(verts_vec.data() + m_vert_count, m_current_bucket, m_tri_world, tile_id, p0, p1, p2,
        cam_z0, cam_z1, cam_z2, wx0, wy0, wz0, wx1, wy1, wz1, wx2, wy2, wz2, ground, gx, gy, &snow_layer, &snow_tile);
    m_snow_cap_layer = snow_layer;
    m_snow_cap_tile = snow_tile;
    m_vert_count += 3;
    if (m_tri_world)
    {
        m_world_write_cmds->depth_world = true;
        m_world_write_cmds->depth_origin[0] = (float)(((engine_world_ox % 4096) + 4096) % 4096);
        m_world_write_cmds->depth_origin[1] = (float)(((engine_world_oy % 4096) + 4096) % 4096);
    }
    return true;
}

void GLWorldViewRenderer::fill_triangle(struct WorldVertex* out, int bucket, bool tri_world, int tile_id,
                                        const struct PolyPoint* p0, const struct PolyPoint* p1, const struct PolyPoint* p2,
                                        int32_t cam_z0, int32_t cam_z1, int32_t cam_z2,
                                        int32_t wx0, int32_t wy0, int32_t wz0, int32_t wx1, int32_t wy1, int32_t wz1,
                                        int32_t wx2, int32_t wy2, int32_t wz2,
                                        int ground, int32_t gx, int32_t gy, int* snow_layer, int* snow_tile) const
{
    /* Endless: a door plan's see-through cube (engine_render.c sets 0x8000 on the block; the shader dithers it) */
    const bool plan_cube = (tile_id & 0x8000) != 0;
    tile_id &= 0x7FFF;
    const int variation  = tile_id / TEXTURE_BLOCKS_COUNT;
    const int tile_local = tile_id % TEXTURE_BLOCKS_COUNT;

    // Derive NDC depth from the painter's-algorithm bucket index:
    //   high bi (far away) -> z near +1.0; low bi (close) -> z near -1.0.
    const float z_ndc = 2.0f * (float)bucket / (float)(BUCKETS_COUNT - 1) - 1.0f;
    const float layer = (float)TileAtlas_SetLayer(variation); // (Endless Keeper: the set's layer in the atlas; only sets drawn have one)

    /* ICE_SHADER edges: a floor-level top's ground (its subtile's texels from this frame's base) and whether its own
       slab is ice (2) or snow (4): the ground on a_stl (the lightmap's, unused in the software-accurate lighting), the
       flags on the tile's bits 131072 (a ground top), 262144 (ice), 524288 (snow); aWorldPos is the depth effects' */
    float g_x = 0.0f, g_y = 0.0f, g_flags = 0.0f;
    // Floor material only. Use local coordinates to keep the fractional
    // texels at the distant arena. Six is unused by ice (1, 3 or 5).
    // Bits 21-22 carry the sculpture material independently of ice and snow.
    const int fountain = (ground >= FOUNTAIN_STONE && ground <= FOUNTAIN_FLOW) ? ground-FOUNTAIN_STONE+1 : 0;
    if (ground == WB_BROKEN_FLOOR)
    {
        g_x = (float)gx;
        g_y = (float)gy;
        g_flags = 6.f;
    }
    else if (ground && !fountain && (tile_local >= 0) && (g_renderer_settings.lighting_mode == RENDERER_LIGHTING_SOFTWARE))
    {
        g_x = (float)((double)gx * 32.0 - engine_ground_base_x);
        g_y = (float)((double)gy * 32.0 - engine_ground_base_y);
        g_flags = 1.0f;
        if (!m_gbin.empty())
        {
            const long sx = (long)gx / STL_PER_SLB, sy = (long)gy / STL_PER_SLB;
            const unsigned char t = m_gbin[(size_t)(((sy % 256) + 256) % 256) * 256 + (size_t)(((sx % 256) + 256) % 256)];
            if (t == 1)
                g_flags += 2.0f;
            else if (t == 3)
                g_flags += 6.0f;
            else if (t == 2)
            {
                g_flags += 4.0f;
                *snow_layer = (int)layer;
                *snow_tile = tile_local;
            }
        }
    }

    WorldVertex* const verts = out;
    const struct PolyPoint* pts[3] = { p0, p1, p2 };
    const int32_t cam_z[3]   = { cam_z0, cam_z1, cam_z2 };
    const int32_t world_x[3] = { wx0, wx1, wx2 };
    const int32_t world_y[3] = { wy0, wy1, wy2 };
    const int32_t world_z[3] = { wz0, wz1, wz2 };
    /* (worked out once a triangle, not for each corner: the far zoom sends over a million triangles a frame) */
    const bool known_tile = (tile_local >= 0) && (tile_local < 4096);
    const bool water = m_water_tiles_on && known_tile && m_water_tiles[tile_local];
    const bool blood = water && variation == BLOODY_POOL_SET && world_mode_active();
    const float tile_f = (float)(tile_local + ((m_heat_tiles_on && known_tile && m_heat_tiles[tile_local]) ? 4096 : 0)
                                            + (water ? 8192 : 0) + (blood ? 1048576 : 0)
                                            + ((m_ice_tiles_on && known_tile && m_ice_tiles[tile_local]) ? 65536 : 0)
                                            + (plan_cube ? 16384 : 0) + (tri_world ? 32768 : 0)
                                            + (int)g_flags * 131072 + (fountain << 21));
    const float ndc_sx = 2.0f / (float)m_screen_w, ndc_sy = 2.0f / (float)m_screen_h;
    for (int i = 0; i < 3; i++)
    {
        WorldVertex* wv = &verts[i];
        // X/Y are integer screen pixels (not 16:16 fixed-point).
        wv->x = (float)(pts[i]->X) * ndc_sx - 1.0f;
        wv->y = 1.0f - (float)(pts[i]->Y) * ndc_sy;
        // Thin folds, armour and bones overlap within one 16-unit painter
        // bucket. Keep their corner depths in the same scale as terrain.
        wv->z = (fountain && cam_z[i] >= 32)
            ? ((float)cam_z[i] / 8.0f - 1.0f) / (float)(BUCKETS_COUNT - 1) - 1.0f
            : z_ndc;
        // U/V are 16:16 texel coordinates. They can run past the tile (scrolled
        // liquid); the shader wraps them within the tile like the software rasteriser.
        wv->u = (float)pts[i]->U * (1.0f / 65536.0f);
        wv->v = (float)pts[i]->V * (1.0f / 65536.0f);
        // S = shade_intensity<<8; (S>>16) gives shade level 0..62.
        wv->shade = (float)(pts[i]->S >> 16) * (1.0f / 32.0f);
        wv->stl_x = g_x;
        wv->stl_y = g_y;
        wv->camera_z = (cam_z[i] > 0) ? (float)cam_z[i] : 1.0f;
        wv->atlas_layer = layer;
        wv->wx = (float)world_x[i];
        wv->wy = (float)world_y[i];
        wv->wz = (float)world_z[i];
        wv->tile = tile_f;
    }
}

/* Endless Keeper (2026-12-16): a near triangle's corner's depth from the eye, for the GPU's perspective. The first-person
   view's triangles near the eye (QK_PolygonNearFP, closer than about 4 subtiles) were drawn with no depth, so the GPU
   spread their texture evenly over the screen: a wall the eye stood against turned into stretched flat bands (the
   user's videos, 2026-12-16: "the walls glitching out in possession mode whenever the Player touches the walls"). The
   software renderer hides the same error by cutting such triangles into up to 16 pieces (draw_subdivided_near_polygon).
   engine_render.c gives every near triangle its corners in the eye's space, cut off at depth 32 (in front of the eye),
   and placed on the screen from them (perspective_standard), so the GPU's divide by the depth puts the texture where
   the eye sees it. (0: unknown, drawn flat as before) */
static inline int32_t near_tri_depth(const struct XYZ *c)
{
    return (c->z >= 32) ? (int32_t)c->z : 0;
}

/* The drawing cores (RENDER_THREADS): one part of the frame's gathered ground triangles turned into vertices */
struct MtConvertJob {
    const GLWorldViewRenderer* self;
    WorldVertex* base;
    const void* tris;       /* (GLWorldViewRenderer::MtTri, protected) */
    size_t count;
    int snow_layer[16], snow_tile[16];
    WorldCommandBuffers::TopHistory::Key* keys = nullptr;
    size_t limit = 0;
    bool check = false;
    struct Stats { unsigned eligible, hits, errors; } stats[16] = {};
};

void GLWorldViewRenderer::mt_convert_part(int part, int parts, void* ctx)
{
    MtConvertJob* job = (MtConvertJob*)ctx;
    const size_t from = job->count * (size_t)part / (size_t)parts, to = job->count * (size_t)(part + 1) / (size_t)parts;
    int snow_layer = -1, snow_tile = -1;
    MtConvertJob::Stats stats = {};
    for (size_t i = from; i < to; i++)
    {
        const MtTri& t = ((const MtTri*)job->tris)[i];
        WorldVertex* out = job->base + 3 * i;
        bool compare = false;
        WorldVertex reference[3];
        if (i < job->limit)
        {
            // Test after visibility, digging, animation, projection and lighting,
            // before expanding the compact top. A different page/subtile, triangle
            // order, projection, shade or depth cannot reuse the old output.
            auto& key = job->keys[i];
            const TileTop* cap = t.standard == 2 ? static_cast<const TileTop*>(t.item) : nullptr;
            if (cap && !cap->ground) // ice, snow and fractured ground use per-frame material data
            {
                ++stats.eligible;
                const int block = cap->block & 0x7fff;
                const int tile = block % TEXTURE_BLOCKS_COUNT;
                const int layer = TileAtlas_SetLayer(block / TEXTURE_BLOCKS_COUNT);
                const auto* r = job->self;
                const unsigned effects = tile < 4096 ?
                    ((r->m_heat_tiles_on && r->m_heat_tiles[tile]) |
                    ((r->m_water_tiles_on && r->m_water_tiles[tile]) << 1) |
                    ((r->m_ice_tiles_on && r->m_ice_tiles[tile]) << 2)) : 0;
                constexpr size_t first = offsetof(TileTop, block);
                constexpr size_t bytes = offsetof(TileTop, shade) + sizeof(cap->shade) - first;
                static_assert(bytes == sizeof(key.input), "update retained top key");
                static_assert(BUCKETS_COUNT <= 65536, "bucket must fit the key");
                const auto* input = reinterpret_cast<const unsigned char*>(cap) + first;
                if (key.bucket == t.bucket && key.layer == layer && key.effects == effects &&
                    !std::memcmp(key.input, input, bytes))
                {
                    ++stats.hits;
                    if (!job->check) continue;
                    compare = true;
                    std::memcpy(reference, out, sizeof(reference));
                }
                else
                {
                    key.bucket = (uint16_t)t.bucket;
                    key.layer = layer;
                    key.effects = (uint16_t)effects;
                    std::memcpy(key.input, input, bytes);
                }
            }
            else key.bucket = 0; // bucket zero is never submitted
        }
        if (t.standard)
        {
            const struct BucketKindPolygonStandard* p = (const struct BucketKindPolygonStandard*)t.item;
            struct BucketKindPolygonStandard top;
            if (t.standard == 2)
            {
                tile_top_expand((const TileTop *)t.item, &top);
                p = &top;
            }
            if (p->world_known)
            {
                const int32_t (*wp)[3] = p->world;
                job->self->fill_triangle(out, t.bucket, true, p->block, &p->vertex_first, &p->vertex_second,
                    &p->vertex_third, 0, 0, 0, wp[0][0], wp[0][1], wp[0][2], wp[1][0], wp[1][1], wp[1][2],
                    wp[2][0], wp[2][1], wp[2][2], p->ground, p->gx, p->gy, &snow_layer, &snow_tile);
            } else
                job->self->fill_triangle(out, t.bucket, false, p->block, &p->vertex_first, &p->vertex_second,
                    &p->vertex_third, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, p->ground, p->gx, p->gy, &snow_layer, &snow_tile);
        } else
        {
            const struct BucketKindPolygonNearFP* p = (const struct BucketKindPolygonNearFP*)t.item;
            job->self->fill_triangle(out, t.bucket, false, p->block, &p->vertex_first, &p->vertex_second,
                &p->vertex_third, near_tri_depth(&p->coordinate_first), near_tri_depth(&p->coordinate_second),
                near_tri_depth(&p->coordinate_third), 0, 0, 0, 0, 0, 0, 0, 0, 0, p->ground, p->gx, p->gy,
                &snow_layer, &snow_tile);
        }
        if (compare && std::memcmp(reference, out, sizeof(reference))) ++stats.errors;
    }
    job->stats[part] = stats;
    job->snow_layer[part] = snow_layer;
    job->snow_tile[part] = snow_tile;
}

bool GLWorldViewRenderer::append_frontview_quad(const struct BucketKindTexturedQuad* txquad)
{
    // Mirror draw_texturedquad_block() (engine_render.c) exactly, including
    // its /pixel_size scaling (the reference this was ported from has no
    // such division -- this branch's own draw_texturedquad_block() does,
    // so match it, not the reference).
    struct PolyPoint a, d, b, c;
    a.X = (txquad->texture_x >> 8) / pixel_size;
    a.Y = (txquad->texture_y >> 8) / pixel_size;
    a.U = orient_to_mapU1[txquad->orient] + txquad->texture_scroll.x.val;
    a.V = orient_to_mapV1[txquad->orient] + txquad->texture_scroll.y.val;
    a.S = txquad->shade_intensity0;

    d.X = ((txquad->zoom_x + txquad->texture_x) >> 8) / pixel_size;
    d.Y = (txquad->texture_y >> 8) / pixel_size;
    d.U = orient_to_mapU2[txquad->orient] + txquad->texture_scroll.x.val;
    d.V = orient_to_mapV2[txquad->orient] + txquad->texture_scroll.y.val;
    d.S = txquad->shade_intensity1;

    b.X = ((txquad->zoom_x + txquad->texture_x) >> 8) / pixel_size;
    b.Y = ((txquad->zoom_y + txquad->texture_y) >> 8) / pixel_size;
    b.U = orient_to_mapU3[txquad->orient] + txquad->texture_scroll.x.val;
    b.V = orient_to_mapV3[txquad->orient] + txquad->texture_scroll.y.val;
    b.S = txquad->shade_intensity2;

    c.X = (txquad->texture_x >> 8) / pixel_size;
    c.Y = ((txquad->zoom_y + txquad->texture_y) >> 8) / pixel_size;
    c.U = orient_to_mapU4[txquad->orient] + txquad->texture_scroll.x.val;
    c.V = orient_to_mapV4[txquad->orient] + txquad->texture_scroll.y.val;
    c.S = txquad->shade_intensity3;

    int tile_id;
    switch (txquad->marked_mode)
    {
        case 0:  tile_id = TEXTURE_LAND_MARKED_LAND; break;
        case 1:  tile_id = TEXTURE_LAND_MARKED_GOLD; break;
        default: tile_id = (int)txquad->texture_idx; break;
    }

    bool ok = append_triangle(tile_id, &a, &d, &b);
    ok     &= append_triangle(tile_id, &a, &b, &c);
    return ok;
}

/******************************************************************************/
// Keeper sprites

void GLWorldViewRenderer::ClearKeeperSpriteAtlas()
{
    DrawCmd cmd;
    cmd.type = DrawCmd::CMD_CLEAR_KSPR_ATLAS;
    m_draw_cmds.push_back(cmd);
    SYNCLOG("GLWorldViewRenderer: CMD_CLEAR_KSPR_ATLAS queued");
}

void GLWorldViewRenderer::UpdateAnimatedTiles()
{
    DrawCmd cmd;
    cmd.type = DrawCmd::CMD_UPDATE_ANIMATED_TILES;
    m_draw_cmds.push_back(cmd);
}

void GLWorldViewRenderer::execute_clear_atlas()
{
    log_kspr_pages("cleared");
    m_kspr_cells.Reset(m_kspr_cells.Pages());   // (the texture keeps its pixels; nothing has a place in it now)
    m_kspr_cells.ClearTally();
    m_kspr_grew = m_kspr_shrank = 0;
    m_kspr_full_warned = false;
    if (m_kspr_cells.Pages() > k_kspr_first_pages)
        m_kspr_pages_wanted = k_kspr_first_pages;   // a level that needed many gives them back (at the next flip)
    m_kspr_clut_remaps.clear();
    m_kspr_clut_used = 1;
    memset(m_kspr_clut_palette_snap, 0, sizeof(m_kspr_clut_palette_snap));
    SYNCDBG(6, "GLWorldViewRenderer: keeper-sprite atlas cleared");
}

void GLWorldViewRenderer::PreloadKeeperSpriteAtlas()
{
    DrawCmd cmd;
    cmd.type = DrawCmd::CMD_PRELOAD_KSPR_ATLAS;
    m_draw_cmds.push_back(cmd);
    SYNCLOG("GLWorldViewRenderer: CMD_PRELOAD_KSPR_ATLAS queued");
}

void GLWorldViewRenderer::execute_preload_atlas()
{
    // Endless Keeper (2026-12-03): frames are decoded into the sprite pages when first drawn (this used to fill half
    // of a 256 MB array with every frame in memory, most never drawn in the level)
    ensure_clut_valid();  // identity row 0 must exist before any atlas draws
}

/******************************************************************************/
// Endless Keeper (2026-12-03): the sprite pages (see SpriteCells.h and the header)

GpuTextureDesc GLWorldViewRenderer::kspr_pages_desc(int32_t pages) const
{
    GpuTextureDesc d;
    d.width = SpriteCells::k_page_texels;
    d.height = SpriteCells::k_page_texels;
    d.array_layers = pages;
    d.format = GpuTextureFormat::RG8;
    d.min_filter = GpuTextureFilter::Nearest;
    d.mag_filter = GpuTextureFilter::Nearest;
    d.wrap = GpuTextureWrap::Clamp;
    d.debug_name = "kspr_sprite_pages";
    return d;
}

bool GLWorldViewRenderer::make_first_kspr_pages(int32_t driver_most, const char* who)
{
    const char* fast = getenv("KFX_SPRITE_FAST");
    const char* profile = getenv("KFX_SPRITE_PROFILE");
    const unsigned flags = fast && fast[0] >= '0' && fast[0] <= '7' && !fast[1] ? fast[0] - '0' : 0;
    const char* grow = getenv("KFX_SPRITE_GROW");
    m_copy_pages = grow && !strcmp(grow, "1");
    m_kspr_cells.Configure(flags, profile && !strcmp(profile, "1"));
    int32_t most = SpriteCells::k_most_pages;
    if ((driver_most > 0) && (driver_most < most))
        most = driver_most;
    const char* cap = getenv("KFX_GL_KSPR_LAYERS");   /* test hook: the most pages */
    if ((cap != NULL) && (atoi(cap) > 0))
        most = std::min<int32_t>(most, atoi(cap));
    m_kspr_cells.SetMostPages(most);
    m_kspr_sprite_array_handle = kInvalidGpuResource;
    for (int32_t pages = std::min(k_kspr_first_pages, m_kspr_cells.MostPages()); pages >= 1; pages /= 2)
    {
        const GpuResourceHandle handle = m_resource_mapper->RequestCreateTexture(kspr_pages_desc(pages));
        if (m_resource_mapper->ResolveTexture(handle) != nullptr)
        {
            m_kspr_sprite_array_handle = handle;
            m_kspr_pages_asked = pages;
            m_kspr_cells.Reset(pages);
            break;
        }
        WARNLOG("%s: %d creature sprite pages refused, trying %d", who, (int)pages, (int)(pages / 2));
    }
    if (m_kspr_sprite_array_handle == kInvalidGpuResource)
    {
        WARNLOG("%s: no creature sprite pages; creatures are drawn the slow way", who);
        return false;
    }
    const char* warm = getenv("KFX_SPRITE_WARM");
    if (render_threads_mode && warm && !strcmp(warm, "1")) sprite_depth::StartLoading();
    const char* async_mode = getenv("KFX_SPRITE_ASYNC");
    if (render_threads_mode && async_mode && (!strcmp(async_mode, "1") || !strcmp(async_mode, "2")))
    {
        m_sprite_worker.reset(new (std::nothrow) SpriteDecodeWorker(async_mode[0] == '2'));
        if (m_sprite_worker && !m_sprite_worker->Available()) m_sprite_worker.reset();
    }
    const char* corner = getenv("KFX_GL_KSPR_PACK");   /* test hook: only a corner of each page is used */
    if ((corner != NULL) && (atoi(corner) > 0))
        m_kspr_cells.SetUsableTexels(atoi(corner));
    m_kspr_window_ms = SDL_GetTicks();
    m_kspr_window_pass = m_kspr_pass;
    SYNCLOG("%s: creature sprite pages ready: %d of %dx%d RG8 (%.0f MiB), up to %d as frames come in", who,
            (int)m_kspr_cells.Pages(), (int)SpriteCells::k_page_texels, (int)SpriteCells::k_page_texels,
            m_kspr_cells.Pages() * 2.0, (int)m_kspr_cells.MostPages());
    return true;
}

// GL 3.3: read one array layer at a time. Never leave a different
// framebuffer or array bound when returning to the world pass.
bool GLWorldViewRenderer::copy_sprite_pages(GpuResourceHandle from, GpuResourceHandle to, int side, int pages)
{
    const GLTexture* src = m_resource_mapper->ResolveTexture(from);
    const GLTexture* dst = m_resource_mapper->ResolveTexture(to);
    if (!src || !dst || !src->id || !dst->id || src->id == dst->id ||
        src->target != GL_TEXTURE_2D_ARRAY || dst->target != GL_TEXTURE_2D_ARRAY ||
        src->array_layers != pages || dst->array_layers <= pages || side <= 0 ||
        side > src->width || side > src->height || side > dst->width || side > dst->height)
        return false;
    GLint read = 0, array = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &array);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    if (!fbo) return false;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glBindTexture(GL_TEXTURE_2D_ARRAY, dst->id);
    bool ok = true;
    for (int layer = 0; layer < pages; ++layer)
    {
        glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, src->id, 0, layer);
        if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            ok = false;
            break;
        }
        glCopyTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, 0, 0, side, side);
        if (glGetError() != GL_NO_ERROR) { ok = false; break; }
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY, (GLuint)array);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    glDeleteFramebuffers(1, &fbo);
    return ok;
}

void GLWorldViewRenderer::kspr_pages_at_flip()
{
    // Only the game thread requests release. Defer until after the render
    // pass that copied from the old image, then use normal GPU retirement.
    if (m_retire_pages != kInvalidGpuResource && m_resource_mapper)
    {
        m_resource_mapper->RequestRelease(m_retire_pages);
        m_retire_pages = kInvalidGpuResource;
    }
    if ((m_kspr_pages_wanted <= 0) || (m_resource_mapper == nullptr) ||
        (m_kspr_sprite_array_handle == kInvalidGpuResource))
        return;
    const bool preserve = m_copy_pages && m_kspr_pages_wanted > m_kspr_cells.Pages() && m_kspr_cells.Frames();
    const auto desc = kspr_pages_desc(m_kspr_pages_wanted);
    const GpuResourceHandle h = preserve ? m_resource_mapper->RequestCreateTexture(desc) :
        m_resource_mapper->RequestReloadTexture(m_kspr_sprite_array_handle, desc);
    if (h != kInvalidGpuResource)
    {
        if (preserve) m_growth_source = m_kspr_sprite_array_handle;
        m_kspr_sprite_array_handle = h;
        m_kspr_pages_asked = m_kspr_pages_wanted;
        m_kspr_pages_remade = true;
    }
    m_kspr_pages_wanted = 0;
}

void GLWorldViewRenderer::kspr_pages_before_pass()
{
    m_kspr_pass++;
    if ((m_resource_mapper == nullptr) || (m_kspr_sprite_array_handle == kInvalidGpuResource))
        return;
    const uint64_t now = SDL_GetTicks();
    if (now - m_kspr_mark_ms >= 3000)
    {
        m_kspr_late_pass = m_kspr_mark_pass;
        m_kspr_mark_pass = m_kspr_pass;
        m_kspr_mark_ms = now;
    }
    SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Occupancy);
    const bool refused = m_kspr_cells.Tally().refused > m_kspr_refused_seen;
    m_kspr_refused_seen = m_kspr_cells.Tally().refused;
    const int32_t had = m_kspr_cells.Pages();
    if (m_kspr_pages_remade)
    {
        m_kspr_pages_remade = false;
        const bool ready = m_resource_mapper->ResolveTexture(m_kspr_sprite_array_handle) != nullptr;
        if (m_growth_source != kInvalidGpuResource)
        {
            const int side = m_kspr_cells.UsableTexels();
            const bool copied = ready && copy_sprite_pages(m_growth_source, m_kspr_sprite_array_handle, side, had);
            if (!ready)
            {
                // The old allocation and its metadata remain valid.
                m_retire_pages = m_kspr_sprite_array_handle;
                m_kspr_sprite_array_handle = m_growth_source;
                m_kspr_cells.SetMostPages(had);
                m_kspr_pages_asked = had;
            }
            else
            {
                m_retire_pages = m_growth_source;
                ++m_kspr_grew;
                if (copied) m_kspr_cells.Grow(m_kspr_pages_asked);
                else m_kspr_cells.Reset(m_kspr_pages_asked);
            }
            m_growth_source = kInvalidGpuResource;
            SYNCLOG("SpriteGrowth %d %d %d %u %llu", had, m_kspr_pages_asked, (int)copied,
                (unsigned)m_kspr_cells.Frames(), copied ? 2ull * side * side * had : 0ull);
            if (!copied) m_kspr_late_pass = m_kspr_mark_pass = m_kspr_pass;
        }
        else if (ready)
        {
            const bool grew = m_kspr_pages_asked > had, shrank = m_kspr_pages_asked < had;
            m_kspr_grew += grew ? 1u : 0u;
            m_kspr_shrank += shrank ? 1u : 0u;
            SYNCLOG("Creature sprite pages: %d -> %d (%.0f MiB), %s; the %u frames in use are decoded into them again",
                    (int)had, (int)m_kspr_pages_asked, m_kspr_pages_asked * 2.0,
                    grew ? "the frames drawn of late fill them" : (shrank ? "few frames drawn of late" : "remade after a refusal"),
                    (unsigned)m_kspr_cells.Frames());
            m_kspr_cells.Reset(m_kspr_pages_asked);   // the new texture is empty
            m_kspr_late_pass = m_kspr_mark_pass = m_kspr_pass;   // (nothing was drawn into it yet)
        }
        else
        {
            // refused (out of video memory, over a driver limit): the old size again, and never above it
            WARNLOG("Creature sprite pages: %d pages refused; staying at %d", (int)m_kspr_pages_asked, (int)had);
            m_kspr_cells.SetMostPages(had);
            m_kspr_cells.Reset(had);
            m_kspr_pages_wanted = had;
        }
        m_kspr_window_ms = SDL_GetTicks();
        m_kspr_window_pass = m_kspr_pass;
        return;
    }
    if (m_kspr_pages_wanted > 0)
        return;   // (already asked for)
    // more pages only for frames that are drawn: when those of late fill three quarters of the pages, or a frame
    // found no room even after every frame not drawn in its pass was dropped (pages full of frames nobody draws
    // any more are cheaper to drop from than to make again bigger, which decodes every frame afresh)
    const bool crowded = refused || ((m_kspr_cells.UsedShare() > 0.75) && (m_kspr_cells.ShareDrawnSince(m_kspr_late_pass) > 0.75));
    if (crowded && (had < m_kspr_cells.MostPages()))
    {
        m_kspr_pages_wanted = std::min<int32_t>(had * 2, m_kspr_cells.MostPages());
        return;
    }
    // every 30 s: when the frames drawn in that time took under a quarter of the pages, half of them are given back
    if (now - m_kspr_window_ms < 30000)
        return;
    if ((had > k_kspr_first_pages) && (m_kspr_cells.ShareDrawnSince(m_kspr_window_pass) < 0.25))
        m_kspr_pages_wanted = std::max<int32_t>(had / 2, k_kspr_first_pages);
    m_kspr_window_ms = now;
    m_kspr_window_pass = m_kspr_pass;
}

int32_t GLWorldViewRenderer::kspr_place_new(int32_t sprite_id, int src_w, int src_h, bool darkens)
{
    int32_t place = -1;
    switch (m_kspr_cells.Store(sprite_id, src_w, src_h, m_kspr_pass, darkens, place))
    {
    case SpriteCells::Outcome::Stored:
        return place;
    case SpriteCells::Outcome::Full:
        if (!m_kspr_full_warned && (m_kspr_cells.Pages() >= m_kspr_cells.MostPages()))
            WARNLOG("Creature sprite pages: all %d full of frames drawn in this pass; some creatures are drawn the slow way",
                    (int)m_kspr_cells.Pages());
        m_kspr_full_warned = m_kspr_full_warned || (m_kspr_cells.Pages() >= m_kspr_cells.MostPages());
        return -1;
    default:
        return -1;   // (bigger than a page: drawn the slow way)
    }
}

// Both GPU backends use these pages and the same resource accounting. Only
// sample on request, here on the worker that owns the live atlas and counters.
void GLWorldViewRenderer::PublishMemory(const GLTileAtlas& atlas, int width, int height, uint64_t buffers)
{
    GLResourceMapper::MemoryReport report;
    m_resource_mapper->Report(report);
    const auto& tally = m_kspr_cells.Tally();
    RenderMemory s{};
    s.assets = report.texture_bytes;
    s.targets = report.target_bytes;
    s.buffers = buffers;
    s.width = width;
    s.height = height;
    s.pages = m_kspr_cells.OccupiedPages();
    s.capacity = m_kspr_cells.Pages();
    s.peak = m_kspr_cells.PeakPages();
    s.grows = m_kspr_grew;
    s.evictions = tally.dropped;
    s.hits = tally.found;
    s.lookups = tally.found + tally.stored + tally.refused;
    s.tiles = atlas.LayersUsed();
    s.tile_capacity = atlas.LayerCapacity();
    s.tile_peak = atlas.PeakLayers();
    render_memory_publish(s);
}

void GLWorldViewRenderer::log_kspr_pages(const char* when)
{
    const SpriteCells::Counts& c = m_kspr_cells.Tally();
    const uint64_t draws = c.found + c.stored;
    if ((draws == 0) || (m_kspr_cells.Pages() == 0) || (m_kspr_sprite_array_handle == kInvalidGpuResource))
        return;
    if (m_kspr_cells.Profiling())
    {
        const SpriteCells::Stats& s = m_kspr_cells.Metrics();
        static const char* const stage[] = { "lookup64", "occupancy", "place", "decode", "upload", "batch", "fallback" };
        static_assert(sizeof(stage) / sizeof(stage[0]) == SpriteCells::StageCount);
        for (int i = 0; i < SpriteCells::StageCount; ++i)
            SYNCLOG("SpriteTime %s %llu %llu %llu", stage[i], (unsigned long long)s.stage[i].calls,
                (unsigned long long)s.stage[i].ns, (unsigned long long)s.stage[i].peak);
        SYNCLOG("SpriteWork %llu %llu %llu %llu %llu %llu %llu %llu %llu %d",
            (unsigned long long)s.lookups, (unsigned long long)s.direct, (unsigned long long)s.scans,
            (unsigned long long)s.visited, (unsigned long long)s.searched, (unsigned long long)s.skipped,
            (unsigned long long)s.uploaded, (unsigned long long)s.instances, (unsigned long long)s.inline_uploads,
            (int)s.peak_pages);
    }
    SYNCLOG("Creature sprite pages (%s): %d (%.0f MiB, %.0f%% taken) holding %u frames; %llu decoded, %.1f%% of draws "
            "already there; grown %u, shrunk %u; %llu dropped for room, %llu drawn the slow way",
            when, (int)m_kspr_cells.Pages(), m_kspr_cells.Pages() * 2.0, 100.0 * m_kspr_cells.UsedShare(),
            (unsigned)m_kspr_cells.Frames(), (unsigned long long)c.stored, 100.0 * (double)c.found / (double)draws,
            (unsigned)m_kspr_grew, (unsigned)m_kspr_shrank, (unsigned long long)c.dropped, (unsigned long long)c.refused);
}

void GLWorldViewRenderer::ensure_clut_valid()
{
    if (!m_resource_mapper) return;
    const GLTexture* clut_tex = m_resource_mapper->ResolveTexture(m_kspr_clut_tex_handle);
    if (!clut_tex) return;
    if (memcmp(m_rt_palette, m_kspr_clut_palette_snap, sizeof(m_rt_palette)) == 0) return;

    memcpy(m_kspr_clut_palette_snap, m_rt_palette, sizeof(m_rt_palette));

    // Rebuild identity CLUT row 0: palette[i] for all i.
    uint8_t row[256 * 4];
    for (int i = 0; i < 256; i++) {
        row[i*4+0] = RendererPaletteChannel8(m_rt_palette[i*3+0]);
        row[i*4+1] = RendererPaletteChannel8(m_rt_palette[i*3+1]);
        row[i*4+2] = RendererPaletteChannel8(m_rt_palette[i*3+2]);
        row[i*4+3] = 255;
    }
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, clut_tex->id);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);  // restore active unit

    // Invalidate all cached remap CLUTs -- they depend on the old palette values.
    m_kspr_clut_remaps.clear();
    m_kspr_clut_used = 1;

    SYNCDBG(6, "GLWorldViewRenderer: CLUT rebuilt (palette changed)");
}

void GLWorldViewRenderer::SubmitKeeperSprite(
    const struct SpriteScale* scale,
    const unsigned char* data, int src_w, int src_h, int32_t content_h,
    unsigned int draw_flags, const unsigned char* remap,
    int32_t sprite_id)
{
    if (src_w <= 0 || src_h <= 0 || src_w > k_kspr_decode_dim || src_h > k_kspr_decode_dim) {
        static int s_dim = 0;
        if (s_dim++ < 20)
            WARNLOG("SubmitKeeperSprite: invalid sprite dimensions %dx%d (max %d) -- dropped",
                    src_w, src_h, k_kspr_decode_dim);
        return;
    }
    // Clamp rather than trust the caller: a bad content_h must not produce
    // rows past the decoded sprite.
    if (content_h <= 0 || content_h > src_h) content_h = src_h;

    struct SpriteScaleAxis ax, ay;
    sprite_scale_axis(scale->frame_x, scale->frame_src_w, scale->frame_dst_w, scale->window_w,
                      scale->content_x, src_w, &ax);
    sprite_scale_axis(scale->frame_y, scale->frame_src_h, scale->frame_dst_h, scale->window_h,
                      scale->content_y, content_h, &ay);
    if (ax.dst_len <= 0 || ay.dst_len <= 0) return;
    // Endless (SPRITE_UPSCALING): a frame drawn at 1.5 drawn pixels a texel or more (screen pixels times SUPERSAMPLING)
    // takes its upscaled version, the same frame in source units times its scale, so the mapping lands on the same
    // pixels with finer texels
    sprite_hd::Frame hd;
    if (((int64_t)std::min(ax.step, ay.step) * std::max(100, (int)supersampling_percent) >= (int64_t)98304 * 100) &&
        sprite_hd::Find(data, src_w, src_h, hd))
    {
        const int k = hd.scale;
        struct SpriteScaleAxis hx, hy;
        sprite_scale_axis(scale->frame_x, scale->frame_src_w * k, scale->frame_dst_w, scale->window_w,
                          scale->content_x * k, src_w * k, &hx);
        sprite_scale_axis(scale->frame_y, scale->frame_src_h * k, scale->frame_dst_h, scale->window_h,
                          scale->content_y * k, content_h * k, &hy);
        if ((hx.dst_len > 0) && (hy.dst_len > 0) && (src_w * k <= k_kspr_decode_dim) && (src_h * k <= k_kspr_decode_dim))
        {
            ax = hx;
            ay = hy;
            data = hd.rle;
            src_w *= k;
            src_h *= k;
            content_h *= k;
            if (sprite_id >= 0)
                sprite_id |= 0x20000000;   // (its own place in the sprite pages)
        }
    }

    IRWorldKeeperSpriteCmd cmd;
    cmd.dst_x         = ax.dst_start;
    cmd.dst_y         = ay.dst_start;
    cmd.dst_w         = ax.dst_len;
    cmd.dst_h         = ay.dst_len;
    cmd.phase_x       = ax.phase;
    cmd.phase_y       = ay.phase;
    cmd.step_x        = ax.step;
    cmd.step_y        = ay.step;
    cmd.src_w         = src_w;
    cmd.src_h         = src_h;
    cmd.content_h     = content_h;
    cmd.draw_flags    = draw_flags;
    cmd.data          = data;
    cmd.remap_enabled = (remap != nullptr) ? 1 : 0;
    if (cmd.remap_enabled)
        memcpy(cmd.remap_table, remap, sizeof(cmd.remap_table));
    cmd.z_ndc         = m_current_sprite_z;
    cmd.owner         = (int8_t)RendererGetCurrentSpriteOwner();
    cmd.wants_outline = (int8_t)RendererGetCurrentSpriteWantsOutline();
    cmd.sprite_id     = sprite_id;
    cmd.sort_key      = m_current_sprite_sort_key;
    RendererGetCurrentSpriteLight(cmd.light);
    RendererGetCurrentSpriteGlow(cmd.glow);
    if (m_capturing_cursor)
        m_cursor_kspr_ir.push_back(cmd);
    else
        m_kspr_ir.push_back(cmd);
}

int GLWorldViewRenderer::resolve_atlas_layer(int32_t sprite_id, const unsigned char* data, int src_w, int src_h,
                                             bool* darkens)
{
    if (darkens) *darkens = false;
    if (!m_resource_mapper) return -1;
    const GLTexture* sprite_array = m_resource_mapper->ResolveTexture(m_kspr_sprite_array_handle);
    const GLTexture* clut_tex = m_resource_mapper->ResolveTexture(m_kspr_clut_tex_handle);
    if (!sprite_array || m_kspr_atlas_shader_handle == kInvalidGpuResource || !clut_tex)
        return -1;
    if (sprite_id < 0)
        return -1;  // no stable identity -- cannot cache safely
    int32_t place = -1;
    bool sprite_darkens = false;
    if (!m_kspr_cells.Lookup(sprite_id, m_kspr_pass, place, sprite_darkens))
    {
        const uint8_t* pixels;
        {
            SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Decode);
            pixels = decode_sprite_frame(sprite_id, data, src_w, src_h, s_kspr_decode_buf, decode_keeper_rle);
            sprite_darkens = decoded_sprite_darkens(pixels, src_w, src_h);
        }
        place = kspr_place_new(sprite_id, src_w, src_h, sprite_darkens);
        if (place < 0)
            return -1;
        SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Upload);
        if (m_kspr_cells.Profiling())
        {
            m_kspr_cells.Metrics().uploaded += (uint64_t)src_w * src_h * 2;
        }
        // only the frame's own texels: every read is kept inside the frame (around it lie other frames)
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D_ARRAY, sprite_array->id);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, k_kspr_decode_dim);
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, SpriteCells::PlaceX(place), SpriteCells::PlaceY(place),
                        SpriteCells::PlacePage(place), src_w, src_h, 1, GL_RG, GL_UNSIGNED_BYTE, pixels);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    }
    if (darkens) *darkens = sprite_darkens;
    return place;
}

float GLWorldViewRenderer::resolve_clut_v(const unsigned char* remap)
{
    // Row 0 = identity (non-remapped sprites).
    float clut_v = 0.5f / (float)k_clut_rows;
    if (!m_resource_mapper) return clut_v;
    const GLTexture* clut_tex = m_resource_mapper->ResolveTexture(m_kspr_clut_tex_handle);
    if (!remap || !clut_tex)
        return clut_v;
    for (size_t i = 0; i < m_kspr_clut_remaps.size(); ++i)
    {
        if (memcmp(m_kspr_clut_remaps[i].data(), remap, 256) == 0)
            return (float(i + 1) + 0.5f) / (float)k_clut_rows;
    }
    if (m_kspr_clut_used >= k_clut_rows)
        return clut_v;  // CLUT full: identity fallback (wrong colour, no crash)

    const int row_idx = m_kspr_clut_used++;
    uint8_t row_data[256 * 4];
    for (int ci = 0; ci < 256; ci++) {
        int ri = remap[ci];
        row_data[ci*4+0] = RendererPaletteChannel8(m_rt_palette[ri*3+0]);
        row_data[ci*4+1] = RendererPaletteChannel8(m_rt_palette[ri*3+1]);
        row_data[ci*4+2] = RendererPaletteChannel8(m_rt_palette[ri*3+2]);
        row_data[ci*4+3] = 255;
    }
    sprite_recolour_row_pal6(remap, m_rt_palette, row_data); /* Endless: a registered recolour in true colour */
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, clut_tex->id);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, row_idx, 256, 1,
                    GL_RGBA, GL_UNSIGNED_BYTE, row_data);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    std::array<uint8_t, 256> remap_copy;
    memcpy(remap_copy.data(), remap, remap_copy.size());
    m_kspr_clut_remaps.push_back(remap_copy);
    return (float(row_idx) + 0.5f) / (float)k_clut_rows;
}

void GLWorldViewRenderer::BeginWorldSpriteCapture(int32_t bucket_idx)
{
    if (!m_initialized || m_world_write_cmds == nullptr)
        return;
    if (bucket_idx >= BUCKETS_COUNT)
        bucket_idx = BUCKETS_COUNT - 1;
    else if (bucket_idx < 0)
        bucket_idx = 0;
    // Biased half a bucket closer to the camera so sprites always pass the
    // depth test against same-bucket ground polygons.
    m_current_sprite_z = 2.0f * ((float)bucket_idx - 0.5f) / (float)(BUCKETS_COUNT - 1) - 1.0f;
    m_current_sprite_sort_key = ((uint64_t)bucket_idx << 32) | m_sprite_entry_seq++;
}

void GLWorldViewRenderer::BeginCursorCapture()
{
    ASSERT_GAME_THREAD();
    m_capturing_cursor = true;
    m_current_sprite_z = -1.0f;
    m_current_sprite_sort_key = 0;
}

void GLWorldViewRenderer::EndCursorCapture()
{
    ASSERT_GAME_THREAD();
    m_capturing_cursor = false;
}

void GLWorldViewRenderer::append_keeper_sprite_instance(const IRWorldKeeperSpriteCmd& cmd)
{
    if (cmd.src_w <= 0 || cmd.src_h <= 0 ||
        cmd.src_w > k_kspr_decode_dim || cmd.src_h > k_kspr_decode_dim)
        return;
    if (cmd.dst_w <= 0 || cmd.dst_h <= 0)
        return;

    const bool additive = (cmd.draw_flags & Lb_SPRITE_ALPHA_ADDITIVE) != 0;
    const unsigned char* remap = cmd.remap_enabled ? cmd.remap_table : nullptr;
    const bool use_remap = remap && (cmd.draw_flags & Lb_SPRITE_REMAP) && !additive;

    bool darkens = false;
    const int layer = resolve_atlas_layer(cmd.sprite_id, cmd.data, cmd.src_w, cmd.src_h, &darkens);
    if (layer < 0)
    {
        // Atlas full: flush what we have so painter's order holds, then draw
        // this one sprite through the legacy per-sprite path.
        flush_keeper_sprite_instances();
        DrawKeeperSpriteGL(cmd);
        return;
    }

    float clut_v = 0.5f / (float)k_clut_rows;
    if (use_remap)
        clut_v = resolve_clut_v(remap);

    const float alpha = draw_flags_source_weight(cmd.draw_flags);

    KsprInstance inst;
    inst.rect[0]  = (float)cmd.dst_x;
    inst.rect[1]  = (float)cmd.dst_y;
    inst.rect[2]  = (float)cmd.dst_w;
    inst.rect[3]  = (float)cmd.dst_h;
    inst.src[0]   = (float)cmd.src_w;
    inst.src[1]   = (float)cmd.content_h;
    inst.map[0]   = (float)cmd.phase_x;
    inst.map[1]   = (float)cmd.phase_y;
    inst.map[2]   = (float)cmd.step_x;
    inst.map[3]   = (float)cmd.step_y;
    inst.layer    = (float)layer;
    inst.clut_v   = clut_v;
    inst.alpha    = alpha;
    inst.z_ndc    = cmd.z_ndc;
    inst.flags    = ((cmd.draw_flags & Lb_SPRITE_FLIP_HORIZ) ? 1u : 0u)
                  | (additive ? 2u : 0u);
    memcpy(inst.light, cmd.light, sizeof(inst.light));
    push_keeper_sprite_instance(inst, false);
    if (additive && darkens)
    {
        inst.flags |= 4u;
        push_keeper_sprite_instance(inst, true);
    }

    // Depth-fail outline pass
    if (g_renderer_settings.creature_outline_mode != RENDERER_OUTLINE_NONE && !additive && cmd.wants_outline
        && (m_kspr_inst_outline_shader_handle != kInvalidGpuResource || m_kspr_inst_edge_shader_handle != kInvalidGpuResource))
    {
        // Resolve owner -> player colour index -> linear RGB from the palette.
        float oc_r = 0.9f, oc_g = 0.9f, oc_b = 0.9f;
        if (cmd.owner >= 0)
        {
            uint8_t rr, rg, rb;
            if (world_display_colour_rgb((PlayerNumber)cmd.owner, &rr, &rg, &rb))
            {
                oc_r = (float)rr / 255.0f;
                oc_g = (float)rg / 255.0f;
                oc_b = (float)rb / 255.0f;
            }
            else
            {
                unsigned char color_idx = world_display_colour((PlayerNumber)cmd.owner);
                if (color_idx < 9)
                {
                    uint8_t pal_idx = player_room_colours[color_idx];
                    oc_r = (float)RendererPaletteChannel8(m_rt_palette[pal_idx * 3 + 0]) / 255.0f;
                    oc_g = (float)RendererPaletteChannel8(m_rt_palette[pal_idx * 3 + 1]) / 255.0f;
                    oc_b = (float)RendererPaletteChannel8(m_rt_palette[pal_idx * 3 + 2]) / 255.0f;
                }
            }
        }
        KsprOutlineInstance o;
        memcpy(o.rect, inst.rect, sizeof(o.rect));
        memcpy(o.src,  inst.src,  sizeof(o.src));
        memcpy(o.map,  inst.map,  sizeof(o.map));
        o.layer    = (float)layer;
        // Push the outline slightly farther from the camera so it only appears
        // when the sprite is meaningfully behind geometry, not at tile edges
        // where depth values are nearly equal (avoids stray corner pixels).
        o.z_ndc    = cmd.z_ndc + 0.002f;
        o.flip     = (cmd.draw_flags & Lb_SPRITE_FLIP_HORIZ) ? 1.0f : 0.0f;
        o.color[0] = oc_r;
        o.color[1] = oc_g;
        o.color[2] = oc_b;
        o.color[3] = g_renderer_settings.creature_outline_alpha;
        m_kspr_outline_instances.push_back(o);
    }
    // Endless Keeper (Intimidation, 2026-12-11): a coloured edge along the sprite's outline, over the sprite
    if ((cmd.glow[3] > 0.01f) && !additive && (m_kspr_inst_edge_shader_handle != kInvalidGpuResource))
    {
        KsprOutlineInstance o;
        memcpy(o.rect, inst.rect, sizeof(o.rect));
        memcpy(o.src,  inst.src,  sizeof(o.src));
        memcpy(o.map,  inst.map,  sizeof(o.map));
        o.layer    = (float)layer;
        o.z_ndc    = cmd.z_ndc;
        o.flip     = (cmd.draw_flags & Lb_SPRITE_FLIP_HORIZ) ? 1.0f : 0.0f;
        o.color[0] = cmd.glow[0];
        o.color[1] = cmd.glow[1];
        o.color[2] = cmd.glow[2];
        o.color[3] = cmd.glow[3];
        m_kspr_glow_instances.push_back(o);
    }
}

void GLWorldViewRenderer::push_keeper_sprite_instance(const KsprInstance& inst, bool darken)
{
    m_kspr_instances.push_back(inst);
    if (m_kspr_instance_runs.empty() || m_kspr_instance_runs.back().darken != darken)
        m_kspr_instance_runs.push_back({0, darken});
    m_kspr_instance_runs.back().count++;
}

void GLWorldViewRenderer::flush_keeper_sprite_instances()
{
    if (m_kspr_instances.empty() && m_kspr_outline_instances.empty() && m_kspr_glow_instances.empty())
        return;
    SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Batch);
    if (m_kspr_cells.Profiling())
        m_kspr_cells.Metrics().instances += m_kspr_instances.size() + m_kspr_outline_instances.size() + m_kspr_glow_instances.size();
    if (!m_resource_mapper) return;

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    // Premultiplied alpha: the shader outputs (rgb*a, a) for normal sprites
    // and (rgb, 0) for additive glow, so one blend mode covers both.
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    {
        const GLTexture* clut_tex = m_resource_mapper->ResolveTexture(m_kspr_clut_tex_handle);
        const GLTexture* sprite_array = m_resource_mapper->ResolveTexture(m_kspr_sprite_array_handle);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, clut_tex ? clut_tex->id : 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D_ARRAY, sprite_array ? sprite_array->id : 0);
    }

    // Depth-fail outline pass first
    if (!m_kspr_outline_instances.empty())
    {
        const bool use_edge = (g_renderer_settings.creature_outline_mode == RENDERER_OUTLINE_EDGE);
        GpuResourceHandle prog_handle = use_edge ? m_kspr_inst_edge_shader_handle : m_kspr_inst_outline_shader_handle;
        GLint  vloc = use_edge ? m_kspr_inst_edge_loc_viewport : m_kspr_inst_outline_loc_viewport;
        const GLProgram* prog = m_resource_mapper->ResolveProgram(prog_handle);
        const GLGeometryBuffer* outline_geom = m_resource_mapper->ResolveGeometryBuffer(m_kspr_inst_outline_geom_handle);
        if (prog && outline_geom)
        {
            glDepthFunc(GL_GREATER);
            glUseProgram(prog->id);
            glUniform2f(vloc, (float)m_draw_screen_w, (float)m_draw_screen_h);
            glBindVertexArray(outline_geom->vao);
            glBindBuffer(GL_ARRAY_BUFFER, outline_geom->vbo);
            m_resource_mapper->BufferData(outline_geom->vbo, GL_ARRAY_BUFFER,
                         (GLsizeiptr)(m_kspr_outline_instances.size() * sizeof(KsprOutlineInstance)),
                         m_kspr_outline_instances.data(), GL_STREAM_DRAW);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4,
                                  (GLsizei)m_kspr_outline_instances.size());
        }
    }

    if (!m_kspr_instances.empty())
    {
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_kspr_inst_shader_handle);
        const GLGeometryBuffer* inst_geom = m_resource_mapper->ResolveGeometryBuffer(m_kspr_inst_geom_handle);
        if (prog && inst_geom)
        {
            glDepthFunc(GL_LEQUAL);
            glUseProgram(prog->id);
            glUniform2f(m_kspr_inst_loc_viewport,
                        (float)m_draw_screen_w, (float)m_draw_screen_h);
            glUniformMatrix3fv(m_kspr_inst_loc_palette_xform, 1, GL_TRUE, &m_rt_palette_xform.m[0][0]);
            glUniform1f(m_kspr_inst_loc_smooth, edge_smoothing_uniform());
            glUniform1f(m_kspr_inst_loc_srelief, sprite_relief_uniform());
            glBindVertexArray(inst_geom->vao);
            glBindBuffer(GL_ARRAY_BUFFER, inst_geom->vbo);
            // Runs keep submission order; a darken run subtracts from what is already drawn.
            size_t first = 0;
            for (const KsprInstanceRun& run : m_kspr_instance_runs)
            {
                glBlendEquation(run.darken ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD);
                m_resource_mapper->BufferData(inst_geom->vbo, GL_ARRAY_BUFFER, (GLsizeiptr)(run.count * sizeof(KsprInstance)),
                             m_kspr_instances.data() + first, GL_STREAM_DRAW);
                glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)run.count);
                first += run.count;
            }
            glBlendEquation(GL_FUNC_ADD);
        }
    }

    // Endless Keeper (Intimidation): the edges over the sprites, where the sprites show
    if (!m_kspr_glow_instances.empty())
    {
        const GLProgram* prog = m_resource_mapper->ResolveProgram(m_kspr_inst_edge_shader_handle);
        const GLGeometryBuffer* outline_geom = m_resource_mapper->ResolveGeometryBuffer(m_kspr_inst_outline_geom_handle);
        if (prog && outline_geom)
        {
            glDepthFunc(GL_LEQUAL);
            glUseProgram(prog->id);
            glUniform2f(m_kspr_inst_edge_loc_viewport, (float)m_draw_screen_w, (float)m_draw_screen_h);
            glBindVertexArray(outline_geom->vao);
            glBindBuffer(GL_ARRAY_BUFFER, outline_geom->vbo);
            m_resource_mapper->BufferData(outline_geom->vbo, GL_ARRAY_BUFFER,
                         (GLsizeiptr)(m_kspr_glow_instances.size() * sizeof(KsprOutlineInstance)),
                         m_kspr_glow_instances.data(), GL_STREAM_DRAW);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)m_kspr_glow_instances.size());
        }
    }

    glDepthFunc(GL_LEQUAL);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
    glUseProgram(0);

    m_kspr_instances.clear();
    m_kspr_instance_runs.clear();
    m_kspr_outline_instances.clear();
    m_kspr_glow_instances.clear();
}

int GLWorldViewRenderer::render_keepersprite_gpu(const IRWorldKeeperSpriteCmd& cmd)
{
    const unsigned char* data = cmd.data;
    const int src_w = cmd.src_w;
    const int src_h = cmd.src_h;
    int32_t content_h = cmd.content_h;
    const unsigned int draw_flags = cmd.draw_flags;
    const unsigned char* remap = cmd.remap_enabled ? cmd.remap_table : nullptr;
    const float z_ndc = cmd.z_ndc;
    const int sprite_owner = (int)cmd.owner;
    const int sprite_wants_outline = (int)cmd.wants_outline;
    const int32_t sprite_id = cmd.sprite_id;
    // No mapper, no run.
    if (!m_resource_mapper) return 1;
    const GLProgram* kspr_prog = m_resource_mapper->ResolveProgram(m_kspr_shader_handle);
    const GLTexture* kspr_sprite_tex = m_resource_mapper->ResolveTexture(m_kspr_sprite_tex_handle);
    const GLGeometryBuffer* kspr_geom = m_resource_mapper->ResolveGeometryBuffer(m_kspr_geom_handle);
    if (!kspr_prog || !kspr_sprite_tex || !kspr_geom || m_palette_tex_handle == kInvalidGpuResource) {
        static int s_miss = 0;
        if (s_miss++ < 5)
            ERRORLOG("render_keepersprite_gpu: GL resources not ready -- sprite dropped");
        return 1;
    }
    const GLProgram* kspr_glow_prog = m_resource_mapper->ResolveProgram(m_kspr_glow_shader_handle);
    const GLProgram* kspr_atlas_glow_prog = m_resource_mapper->ResolveProgram(m_kspr_atlas_glow_shader_handle);
    const GLProgram* kspr_atlas_prog = m_resource_mapper->ResolveProgram(m_kspr_atlas_shader_handle);
    const GLTexture* kspr_sprite_array = m_resource_mapper->ResolveTexture(m_kspr_sprite_array_handle);
    const GLTexture* kspr_clut_tex = m_resource_mapper->ResolveTexture(m_kspr_clut_tex_handle);
    const GLProgram* kspr_outline_prog = m_resource_mapper->ResolveProgram(m_kspr_outline_shader_handle);
    const GLProgram* kspr_atlas_outline_prog = m_resource_mapper->ResolveProgram(m_kspr_atlas_outline_shader_handle);
    const GLProgram* kspr_edge_prog = m_resource_mapper->ResolveProgram(m_kspr_edge_shader_handle);
    const GLProgram* kspr_atlas_edge_prog = m_resource_mapper->ResolveProgram(m_kspr_atlas_edge_shader_handle);
    if (src_w <= 0 || src_h <= 0 || src_w > k_kspr_decode_dim || src_h > k_kspr_decode_dim) {
        static int s_dim = 0;
        if (s_dim++ < 20)
            WARNLOG("render_keepersprite_gpu: invalid sprite dimensions %dx%d (max %d) -- dropped",
                    src_w, src_h, k_kspr_decode_dim);
        return 1;
    }
    if (cmd.dst_w <= 0 || cmd.dst_h <= 0) return 1;
    if (content_h <= 0 || content_h > src_h) content_h = src_h;

    const bool additive = (draw_flags & Lb_SPRITE_ALPHA_ADDITIVE) != 0;
    const bool use_remap = remap && (draw_flags & Lb_SPRITE_REMAP) && !additive;
    int atlas_layer = resolve_atlas_layer(sprite_id, data, src_w, src_h);

    float clut_v = 0.5f / (float)k_clut_rows;
    if (atlas_layer >= 0 && use_remap && kspr_clut_tex)
        clut_v = resolve_clut_v(remap);

    const float vx0 = (float)cmd.dst_x, vy0 = (float)cmd.dst_y;
    const float vw  = (float)cmd.dst_w, vh  = (float)cmd.dst_h;
    const float mpx = (float)cmd.phase_x, mpy = (float)cmd.phase_y;
    const float msx = (float)cmd.step_x,  msy = (float)cmd.step_y;
    const float sw  = (float)src_w, sh = (float)content_h;
    const float flip = (draw_flags & Lb_SPRITE_FLIP_HORIZ) ? 1.0f : 0.0f;

    float sv[6][11] = {
        { vx0,      vy0,      0.0f, 0.0f, mpx, mpy, msx, msy, sw, sh, flip },
        { vx0 + vw, vy0,      vw,   0.0f, mpx, mpy, msx, msy, sw, sh, flip },
        { vx0 + vw, vy0 + vh, vw,   vh,   mpx, mpy, msx, msy, sw, sh, flip },
        { vx0,      vy0,      0.0f, 0.0f, mpx, mpy, msx, msy, sw, sh, flip },
        { vx0 + vw, vy0 + vh, vw,   vh,   mpx, mpy, msx, msy, sw, sh, flip },
        { vx0,      vy0 + vh, 0.0f, vh,   mpx, mpy, msx, msy, sw, sh, flip },
    };
    glBindBuffer(GL_ARRAY_BUFFER, kspr_geom->vbo);
    m_resource_mapper->BufferData(kspr_geom->vbo, GL_ARRAY_BUFFER, sizeof(sv), nullptr, GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(sv), sv);

    const float alpha = draw_flags_source_weight(draw_flags);

    // Draws the black pixels of the glow quad just drawn, subtracted.
    auto draw_glow_darken_pass = [](GLint loc_darken) {
        glUniform1i(loc_darken, 1);
        glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBlendEquation(GL_FUNC_ADD);
    };

    // Additive glow
    const bool use_glow_atlas    = additive && atlas_layer >= 0 && kspr_atlas_glow_prog;
    const bool use_glow_fallback = additive && atlas_layer <  0 && kspr_glow_prog;
    const GLenum blend_dfactor = additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA;

    glBindVertexArray(kspr_geom->vao);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);

    // ── Depth-fail outline pass ──────────────────────────────────────
    // Draws a flat owner-colour silhouette only where the sprite is BEHIND
    // geometry (GL_GREATER depth test). The normal draw below then paints
    // over the visible portion with GL_LEQUAL, leaving the outline only
    // peeking out from behind walls/columns.
    const bool wants_outline = sprite_wants_outline != 0;
    if (g_renderer_settings.creature_outline_mode != RENDERER_OUTLINE_NONE && !additive && wants_outline)
    {
        // Resolve owner -> player colour index -> linear RGB from the palette.
        float oc_r = 0.9f, oc_g = 0.9f, oc_b = 0.9f;
        if (sprite_owner >= 0)
        {
            uint8_t rr, rg, rb;
            if (world_display_colour_rgb((PlayerNumber)sprite_owner, &rr, &rg, &rb))
            {
                oc_r = (float)rr / 255.0f;
                oc_g = (float)rg / 255.0f;
                oc_b = (float)rb / 255.0f;
            }
            else
            {
                unsigned char color_idx = world_display_colour((PlayerNumber)sprite_owner);
                if (color_idx < 9)
                {
                    uint8_t pal_idx = player_room_colours[color_idx];
                    oc_r = (float)RendererPaletteChannel8(m_rt_palette[pal_idx * 3 + 0]) / 255.0f;
                    oc_g = (float)RendererPaletteChannel8(m_rt_palette[pal_idx * 3 + 1]) / 255.0f;
                    oc_b = (float)RendererPaletteChannel8(m_rt_palette[pal_idx * 3 + 2]) / 255.0f;
                }
            }
        }
        const float oc_a = g_renderer_settings.creature_outline_alpha;

        glDepthFunc(GL_GREATER);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        // Push the outline slightly farther from the camera so it only appears
        // when the sprite is meaningfully behind geometry, not at tile edges
        // where depth values are nearly equal (avoids stray corner pixels).
        const float outline_z = z_ndc + 0.002f;

        const bool use_edge = (g_renderer_settings.creature_outline_mode == RENDERER_OUTLINE_EDGE);

        if (atlas_layer >= 0)
        {
            // Select edge vs silhouette shader for the atlas path.
            const GLProgram* prog = use_edge ? kspr_atlas_edge_prog : kspr_atlas_outline_prog;
            GLint  loc_vp  = use_edge ? m_kspr_atlas_edge_loc_viewport   : m_kspr_atlas_outline_loc_viewport;
            GLint  loc_z   = use_edge ? m_kspr_atlas_edge_loc_z_ndc      : m_kspr_atlas_outline_loc_z_ndc;
            GLint  loc_lay = use_edge ? m_kspr_atlas_edge_loc_layer      : m_kspr_atlas_outline_loc_layer;
            GLint  loc_col = use_edge ? m_kspr_atlas_edge_loc_color      : m_kspr_atlas_outline_loc_color;
            if (prog && kspr_sprite_array)
            {
                // Atlas path: texture already cached in kspr_sprite_array.
                glUseProgram(prog->id);
                glUniform2f(loc_vp, (float)m_draw_screen_w, (float)m_draw_screen_h);
                glUniform1f(loc_z,    outline_z);
                glUniform1f(loc_lay,  (float)atlas_layer);
                glUniform4f(loc_col,  oc_r, oc_g, oc_b, oc_a);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D_ARRAY, kspr_sprite_array->id);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
        }
        else
        {
            // Fallback path: decode + upload now so the outline has pixel data.
            // The normal draw below will re-use the already-uploaded texture.
            const GLProgram* prog = use_edge ? kspr_edge_prog : kspr_outline_prog;
            GLint  loc_vp  = use_edge ? m_kspr_edge_loc_viewport   : m_kspr_outline_loc_viewport;
            GLint  loc_z   = use_edge ? m_kspr_edge_loc_z_ndc      : m_kspr_outline_loc_z_ndc;
            GLint  loc_col = use_edge ? m_kspr_edge_loc_color      : m_kspr_outline_loc_color;
            if (prog)
            {
                SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Fallback);
                decode_keeper_rle(s_kspr_decode_buf, data, src_w, src_h);
                if (use_remap)
                {
                    for (int oy = 0; oy < src_h; ++oy) {
                        uint8_t* orow = s_kspr_decode_buf + oy * k_kspr_decode_dim * 2;
                        for (int ox = 0; ox < src_w; ++ox)
                            if (orow[ox * 2 + 1] != 0) orow[ox * 2] = remap[orow[ox * 2]];
                    }
                }
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, kspr_sprite_tex->id);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, k_kspr_decode_dim);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, src_w, src_h,
                                GL_RG, GL_UNSIGNED_BYTE, s_kspr_decode_buf);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

                glUseProgram(prog->id);
                glUniform2f(loc_vp, (float)m_draw_screen_w, (float)m_draw_screen_h);
                glUniform1f(loc_z,    outline_z);
                glUniform4f(loc_col,  oc_r, oc_g, oc_b, oc_a);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
        }

        glDepthFunc(GL_LEQUAL); // restore for normal draw below
    }

    if (atlas_layer >= 0) {
        if (use_glow_atlas) {
            // Additive glow via atlas: no CLUT/palette needed, glow math in shader.
            glUseProgram(kspr_atlas_glow_prog->id);
            glUniform2f(m_kspr_atlas_glow_loc_viewport, (float)m_draw_screen_w, (float)m_draw_screen_h);
            glUniform1f(m_kspr_atlas_glow_loc_z_ndc, z_ndc);
            glUniform1f(m_kspr_atlas_glow_loc_layer, (float)atlas_layer);
            glUniformMatrix3fv(m_kspr_atlas_glow_loc_palette_xform, 1, GL_TRUE, &m_rt_palette_xform.m[0][0]);
            glUniform1i(m_kspr_atlas_glow_loc_darken, 0);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D_ARRAY, kspr_sprite_array ? kspr_sprite_array->id : 0);
            glBlendFunc(GL_ONE, GL_ONE);
        } else {
            // Normal or remapped sprite via atlas + CLUT.
            glUseProgram(kspr_atlas_prog->id);
            glUniform2f(m_kspr_atlas_loc_viewport, (float)m_draw_screen_w, (float)m_draw_screen_h);
            glUniform1f(m_kspr_atlas_loc_alpha, alpha);
            glUniform1f(m_kspr_atlas_loc_z_ndc, z_ndc);
            glUniform1f(m_kspr_atlas_loc_layer, (float)atlas_layer);
            glUniform1f(m_kspr_atlas_loc_clut_v, clut_v);
            glUniform1f(m_kspr_atlas_loc_smooth, edge_smoothing_uniform());
            glUniform1f(m_kspr_atlas_loc_srelief, sprite_relief_uniform());
            glUniform4f(m_kspr_atlas_loc_slight, cmd.light[0], cmd.light[1], cmd.light[2], cmd.light[3]);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, kspr_clut_tex ? kspr_clut_tex->id : 0);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D_ARRAY, kspr_sprite_array ? kspr_sprite_array->id : 0);
            glBlendFunc(GL_SRC_ALPHA, blend_dfactor);
        }
        glDrawArrays(GL_TRIANGLES, 0, 6);
        if (use_glow_atlas)
            draw_glow_darken_pass(m_kspr_atlas_glow_loc_darken);
        glDisable(GL_BLEND);
        glBindVertexArray(0);
        glUseProgram(0);
        return 1;
    }

    // Atlas miss/full/unknown-id: decode into the reusable single texture.
    // If the outline block above already decoded + uploaded the sprite
    // (fallback-path outline), skip the redundant decode/upload here.
    const bool outline_uploaded = g_renderer_settings.creature_outline_mode != RENDERER_OUTLINE_NONE
                                   && !additive
                                   && wants_outline
                                   && atlas_layer < 0
                                   && (kspr_outline_prog || kspr_edge_prog);
    if (!outline_uploaded)
    {
        SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Fallback);
        decode_keeper_rle(s_kspr_decode_buf, data, src_w, src_h);
        if (use_remap)
        {
            for (int y = 0; y < src_h; ++y) {
                uint8_t* row = s_kspr_decode_buf + y * k_kspr_decode_dim * 2;
                for (int x = 0; x < src_w; ++x)
                    if (row[x * 2 + 1] != 0) row[x * 2] = remap[row[x * 2]];
            }
        }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, kspr_sprite_tex->id);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, k_kspr_decode_dim);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, src_w, src_h,
                        GL_RG, GL_UNSIGNED_BYTE, s_kspr_decode_buf);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    }

    if (use_glow_fallback)
    {
        // Pure additive blend: adds the glow RGB delta to the framebuffer.
        glUseProgram(kspr_glow_prog->id);
        glUniform2f(m_kspr_glow_loc_viewport, (float)m_draw_screen_w, (float)m_draw_screen_h);
        glUniform1f(m_kspr_glow_loc_z_ndc,    z_ndc);
        glUniformMatrix3fv(m_kspr_glow_loc_palette_xform, 1, GL_TRUE, &m_rt_palette_xform.m[0][0]);
        glUniform1i(m_kspr_glow_loc_darken, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, kspr_sprite_tex->id);
        glBlendFunc(GL_ONE, GL_ONE);
    }
    else
    {
        glUseProgram(kspr_prog->id);
        glUniform2f(m_kspr_loc_viewport, (float)m_draw_screen_w, (float)m_draw_screen_h);
        glUniform1f(m_kspr_loc_alpha,    alpha);
        glUniform1f(m_kspr_loc_smooth,   edge_smoothing_uniform());
        glUniform1f(m_kspr_loc_srelief,  sprite_relief_uniform());
        glUniform4f(m_kspr_loc_slight,   cmd.light[0], cmd.light[1], cmd.light[2], cmd.light[3]);
        glUniform1f(m_kspr_loc_z_ndc,    z_ndc);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, ResolvePaletteTexId());
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, kspr_sprite_tex->id);
        glBlendFunc(GL_SRC_ALPHA, blend_dfactor);
    }

    glDrawArrays(GL_TRIANGLES, 0, 6);
    if (use_glow_fallback)
        draw_glow_darken_pass(m_kspr_glow_loc_darken);

    glDisable(GL_BLEND);
    glBindVertexArray(0);
    glUseProgram(0);
    return 1;
}

void GLWorldViewRenderer::DrawKeeperSpriteGL(const IRWorldKeeperSpriteCmd& cmd)
{
    ASSERT_RENDER_THREAD();
    render_keepersprite_gpu(cmd);
}

void GLWorldViewRenderer::DrawCursorKeeperSprites()
{
    ASSERT_RENDER_THREAD();
    if (!m_rt_cursor_meshes.empty())
    {
        glViewport(0, 0, m_full_screen_w, m_full_screen_h);
        draw_cursor_meshes();
    }
    if (m_rt_cursor_kspr_ir.empty())
        return;
    ensure_clut_valid();

    const int saved_draw_w = m_draw_screen_w;
    const int saved_draw_h = m_draw_screen_h;
    const float saved_z    = m_current_sprite_z;

    // Cursor sprites are full-screen (mouse coords, not 3D-viewport-relative)
    // and must always render on top -- force full-window size/near-z before
    // drawing, same as develop's DrawCursorKeeperSprites().
    m_draw_screen_w    = m_full_screen_w;
    m_draw_screen_h    = m_full_screen_h;
    m_current_sprite_z = -1.0f;

    glViewport(0, 0, m_full_screen_w, m_full_screen_h);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    for (const IRWorldKeeperSpriteCmd& cmd : m_rt_cursor_kspr_ir)
        append_keeper_sprite_instance(cmd);
    flush_keeper_sprite_instances();

    glDepthMask(GL_TRUE);

    m_draw_screen_w    = saved_draw_w;
    m_draw_screen_h    = saved_draw_h;
    m_current_sprite_z = saved_z;
}

void GLWorldViewRenderer::gpu_flush(bool depth_test)
{
    if (!m_initialized || m_vert_count <= m_cmd_vert_start)
        return;

    // Record the current tile batch as a deferred draw command. No GL calls
    // are issued here — everything is replayed in GPURenderNow().
    DrawCmd cmd;
    cmd.type       = DrawCmd::CMD_TILES;
    cmd.depth_test = depth_test;
    cmd.vert_start = m_cmd_vert_start;
    cmd.vert_count = m_vert_count - m_cmd_vert_start;
    m_draw_cmds.push_back(cmd);
    m_cmd_vert_start = m_vert_count;
}

void GLWorldViewRenderer::FlipBuffers()
{
    ASSERT_GAME_THREAD();
    m_rt_draw_cmds      = std::move(m_draw_cmds);
    m_rt_kspr_ir        = std::move(m_kspr_ir);
    m_rt_cursor_kspr_ir = std::move(m_cursor_kspr_ir);
    m_rt_cursor_meshes  = std::move(m_cursor_meshes);
    m_cursor_meshes.clear();
    m_rt_shadow_cmds    = std::move(m_shadow_cmds);
    m_rt_lens_cmd    = std::move(m_lens_cmd);
    m_lens_cmd = IRWorldLensCmd{};
    m_rt_screen_w  = m_screen_w;
    m_rt_screen_h  = m_screen_h;
    m_rt_vp_x      = m_vp_x;
    m_rt_vp_y      = m_vp_y;
    EnsurePostTargets(); // (Endless Keeper: supersampling, anti-aliasing)

    uint8_t palette[768] = {};
    if (m_palette_data)
        memcpy(palette, m_palette_data, sizeof(palette));
    if (memcmp(palette, m_rt_palette, sizeof(palette)) != 0)
    {
        memcpy(m_rt_palette, palette, sizeof(m_rt_palette));
        m_rt_palette_xform = PaletteTransformFit(engine_palette, m_rt_palette);
    }

    // Snapshot the lightmap so the render thread never reads the live game array.
    memcpy(m_rt_lightmap, game.lish.subtile_lightness, sizeof(m_rt_lightmap));

    m_vert_count     = 0;
    m_cmd_vert_start = 0;
    // m_kspr_ir is already empty after std::move above.
    kspr_pages_at_flip();   // (Endless Keeper: the sprite pages remade at the size the render thread wants)
    if (m_atlas != nullptr)
        m_atlas->GrowAtFlip();   // (Endless Keeper: room for tile sets first drawn in this frame)
}

/******************************************************************************/

void GLWorldViewRenderer::GPURenderNow(const WorldCommandBuffers& cmds)
{
    RenderCostScope measure(RcWorld);
    ASSERT_RENDER_THREAD();

    m_world_pass_active = false;

    if (!m_initialized)
    {
        m_rt_draw_cmds.clear();
        m_cmd_vert_start = 0;
        return;
    }

    m_rt_light_verts.clear();
    if (m_rt_draw_cmds.empty())
        return;

    const int vp_y_gl = m_full_screen_h - m_rt_vp_y - m_rt_screen_h;
    m_rt_light_verts = cmds.light_verts;
    memcpy(m_rt_water_map, cmds.water_map, sizeof(m_rt_water_map));
    memcpy(m_rt_water_marks, cmds.water_marks, sizeof(m_rt_water_marks));
    m_rt_depth_world = cmds.depth_world;
    memcpy(m_rt_forest_mist, cmds.forest_mist, sizeof(m_rt_forest_mist));
    memcpy(m_rt_fracture, cmds.fracture, sizeof(m_rt_fracture));
    m_rt_forest_mist[3] = m_rt_time;
    m_rt_depth_origin[0] = cmds.depth_origin[0];
    m_rt_depth_origin[1] = cmds.depth_origin[1];
    memcpy(m_rt_vfog_data, cmds.vfog, sizeof(m_rt_vfog_data));
    m_rt_particles = &cmds.particle_verts;
    m_rt_meshes = &cmds.mesh_cmds;
    if (m_sprite_worker) m_sprite_worker->Begin(m_rt_kspr_ir, m_kspr_cells);
    gpu_execute_passes(m_rt_vp_x, vp_y_gl, m_rt_screen_w, m_rt_screen_h, cmds.tile_verts);
    if (m_sprite_worker) m_sprite_worker->Finish();
    m_rt_particles = nullptr;
    m_rt_meshes = nullptr;
}

/* Particles (game thread): six vertices, in the same NDC as the tiles, at a sprite's depth for the bucket */
/* The translucent world pass already depth-tests against the dungeon.
 * Submit a sphere mesh to the same pass in both GL and Vulkan. Mode 2
 * carries the world normal, facing, heartbeat and wave phase. */
void GLWorldViewRenderer::AddShield(const ShieldVertex *grid, int slices, int stacks, float beat, float phase)
{
    if (!m_world_write_cmds || m_screen_w <= 0 || m_screen_h <= 0) return;
    auto& out = m_world_write_cmds->particle_verts;
    const size_t needed = (size_t)slices * stacks * 60;
    if (out.size() + needed > 4096 * 60) return;
    out.reserve(out.size()+needed);
    auto vertex = [&](const ShieldVertex& v) {
        float row[10] = {2*v.x/m_screen_w-1, 1-2*v.y/m_screen_h,
            2*(v.bucket-0.5f)/(BUCKETS_COUNT-1)-1, v.facing,phase,v.nx,v.ny,v.nz,beat,2.0f};
        out.insert(out.end(),row,row+10);
    };
    for (int y=0;y<stacks;y++)
        for (int x=0;x<slices;x++)
        {
            const int next=(x+1)%slices;
            const ShieldVertex *lo=grid+y*slices, *hi=lo+slices;
            if (lo[x].bucket<0 || hi[x].bucket<0 || lo[next].bucket<0 || hi[next].bucket<0) continue;
            vertex(lo[x]); vertex(lo[next]); vertex(hi[x]);
            vertex(hi[x]); vertex(lo[next]); vertex(hi[next]);
        }
}

void GLWorldViewRenderer::AddParticle(float sx, float sy, float size_px, int32_t bucket, float r, float g, float b,
                                      float a, bool additive)
{
    if ((m_world_write_cmds == nullptr) || (m_screen_w <= 0) || (m_screen_h <= 0) || (a <= 0.003f))
        return;
    std::vector<float>& v = m_world_write_cmds->particle_verts;
    if (v.size() >= (size_t)(6 * 10 * 4096))
        return;
    const float x = sx / (float)m_screen_w * 2.0f - 1.0f;
    const float y = 1.0f - sy / (float)m_screen_h * 2.0f;
    const float hx = size_px / (float)m_screen_w, hy = size_px / (float)m_screen_h;
    if ((x + hx < -1.0f) || (x - hx > 1.0f) || (y + hy < -1.0f) || (y - hy > 1.0f))
        return;
    const float z = 2.0f * ((float)bucket - 0.5f) / (float)(BUCKETS_COUNT - 1) - 1.0f;
    const float add = additive ? 1.0f : 0.0f;
    static const float corner[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };
    for (int i = 0; i < 6; i++)
    {
        const float vert[10] = { x + corner[i][0] * hx, y + corner[i][1] * hy, z, corner[i][0], corner[i][1],
                                 r, g, b, a, add };
        v.insert(v.end(), vert, vert + 10);
    }
}

/* Creature models (game thread): the engine's map to view pixels and buckets turned into the tiles' NDC */
void GLWorldViewRenderer::AddCreatureMesh(const CreatureMeshDraw& d)
{
    if ((m_world_write_cmds == nullptr) || (m_screen_w <= 0) || (m_screen_h <= 0) || (d.model == nullptr))
        return;
    std::vector<CreatureMeshDraw>& v = m_world_write_cmds->mesh_cmds;
    if (v.size() >= 65536)
        return;
    v.push_back(creature_mesh_to_clip(d, (float)m_screen_w, (float)m_screen_h));
}

/* Creature models (game thread): the Hand's, kept in screen pixels until the render thread knows the window's size */
void GLWorldViewRenderer::AddCursorCreatureMesh(const CreatureMeshDraw& d)
{
    if ((d.model == nullptr) || (m_cursor_meshes.size() >= 8))
        return;
    m_cursor_meshes.push_back(d);
}

/* pixel x, pixel y and depth bucket over the divisor (CreatureModel.h) -> clip space: x' = x 2/sw - w,
   y' = w - y 2/sh, z' = bucket 2/(buckets - 1) - 1 (the shader multiplies z' by w) */
CreatureMeshDraw creature_mesh_to_clip(const CreatureMeshDraw& d, float sw, float sh)
{
    CreatureMeshDraw c = d;
    float w[4] = { d.w[0], d.w[1], d.w[2], d.w[3] };
    if ((w[0] == 0.0f) && (w[1] == 0.0f) && (w[2] == 0.0f) && (w[3] == 0.0f))
        w[3] = 1.0f;
    const float kx = 2.0f / sw, ky = 2.0f / sh, kz = 2.0f / (float)(BUCKETS_COUNT - 1);
    for (int i = 0; i < 4; i++)
    {
        c.xf[i] = d.xf[i] * kx - w[i];
        c.xf[4 + i] = w[i] - d.xf[4 + i] * ky;
        c.xf[8 + i] = d.xf[8 + i] * kz;
        c.w[i] = w[i];
    }
    c.xf[11] -= 1.0f;
    return c;
}

/* Creature models (RT): a model's buffers and textures, made the first time it is drawn */
const GLWorldViewRenderer::GLMeshRes* GLWorldViewRenderer::gl_mesh_res(const CreatureModel* m)
{
    GLMeshRes& r = m_mesh_res[m];
    if (r.failed)
        return nullptr;
    if (r.vao != 0)
        return &r;
    glGenVertexArrays(1, &r.vao);
    glGenBuffers(1, &r.vbo);
    glGenBuffers(1, &r.ibo);
    glGenTextures(1, &r.tex);
    glGenTextures(1, &r.bones);
    if ((r.vao == 0) || (r.vbo == 0) || (r.ibo == 0) || (r.tex == 0) || (r.bones == 0))
    {
        r.failed = true;
        return nullptr;
    }
    glBindVertexArray(r.vao);
    glBindBuffer(GL_ARRAY_BUFFER, r.vbo);
    m_resource_mapper->BufferData(r.vbo, GL_ARRAY_BUFFER, (GLsizeiptr)m->vertices.size(), m->vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r.ibo);
    m_resource_mapper->BufferData(r.ibo, GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(m->indices.size() * sizeof(uint16_t)), m->indices.data(),
                 GL_STATIC_DRAW);
    const GLsizei stride = 40;
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (const void*)12);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, (const void*)24);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, (const void*)32);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, (const void*)36);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glBindTexture(GL_TEXTURE_2D, r.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)m->tex_w, (GLsizei)m->tex_h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 m->texture.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, r.bones);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, (GLsizei)(m->bone_count * 3), (GLsizei)m->row_count, 0, GL_RGBA,
                 GL_FLOAT, m->bones.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    return &r;
}

void GLWorldViewRenderer::free_mesh_resources()
{
    for (auto& it : m_mesh_res)
    {
        GLMeshRes& r = it.second;
        if (r.vao != 0) glDeleteVertexArrays(1, &r.vao);
        if (r.vbo != 0) m_resource_mapper->DeleteBuffer(r.vbo);
        if (r.ibo != 0) m_resource_mapper->DeleteBuffer(r.ibo);
        if (r.tex != 0) glDeleteTextures(1, &r.tex);
        if (r.bones != 0) glDeleteTextures(1, &r.bones);
    }
    m_mesh_res.clear();
}

void GLWorldViewRenderer::draw_meshes()
{
    if ((m_rt_meshes != nullptr) && !m_rt_meshes->empty())
        draw_mesh_list(*m_rt_meshes, false);
}

void GLWorldViewRenderer::draw_cursor_meshes()
{
    if (m_rt_cursor_meshes.empty() || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    std::vector<CreatureMeshDraw> list;
    for (const CreatureMeshDraw& d : m_rt_cursor_meshes)
        list.push_back(creature_mesh_to_clip(d, (float)m_full_screen_w, (float)m_full_screen_h));
    draw_mesh_list(list, true);
}

void GLWorldViewRenderer::draw_mesh_list(const std::vector<CreatureMeshDraw>& list, bool cursor)
{
    if (list.empty() || !m_resource_mapper)
        return;
    const GLuint prog = ResolveShaderId(m_mesh_handle);
    if (prog == 0)
        return;
    glUseProgram(prog);
    const GLint l_xf0 = glGetUniformLocation(prog, "u_xf0"), l_xf1 = glGetUniformLocation(prog, "u_xf1"),
                l_xf2 = glGetUniformLocation(prog, "u_xf2"), l_nm0 = glGetUniformLocation(prog, "u_nm0"),
                l_nm1 = glGetUniformLocation(prog, "u_nm1"), l_nm2 = glGetUniformLocation(prog, "u_nm2"),
                l_frames = glGetUniformLocation(prog, "u_frames"), l_light = glGetUniformLocation(prog, "u_light"),
                l_shade = glGetUniformLocation(prog, "u_shade"), l_flash = glGetUniformLocation(prog, "u_flash"),
                l_xfw = glGetUniformLocation(prog, "u_xfw"), l_shine = glGetUniformLocation(prog, "u_shine");
    glUniform4fv(glGetUniformLocation(prog, "u_mist[0]"), 5, m_rt_forest_mist);
    const GLint mist_pose = glGetUniformLocation(prog, "u_mist_pose[0]");
    glUniform1i(glGetUniformLocation(prog, "u_bones"), 5);
    glUniform1i(glGetUniformLocation(prog, "u_tex"), 6);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    for (const CreatureMeshDraw& d : list)
    {
        const GLMeshRes* r = gl_mesh_res(d.model);
        if (r == nullptr)
            continue;
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, r->bones);
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D, r->tex);
        if (m_rt_forest_mist[2] > 0.f)
        {
            static const float empty[6] = {};
            glUniform3fv(mist_pose, 2, cursor ? empty : d.mist_pose);
        }
        glUniform4fv(l_xf0, 1, d.xf);
        glUniform4fv(l_xf1, 1, d.xf + 4);
        glUniform4fv(l_xf2, 1, d.xf + 8);
        glUniform4fv(l_xfw, 1, d.w);
        glUniform4f(l_nm0, d.nrm[0], d.nrm[1], d.nrm[2], 0.0f);
        glUniform4f(l_nm1, d.nrm[3], d.nrm[4], d.nrm[5], 0.0f);
        glUniform4f(l_nm2, d.nrm[6], d.nrm[7], d.nrm[8], 0.0f);
        glUniform4f(l_frames, d.frames[0], d.frames[1], d.frames[2], 0.0f);
        glUniform4fv(l_light, 1, d.light);
        glUniform4f(l_shade, d.shade, 0.0f, 0.0f, 0.0f);
        glUniform4fv(l_flash, 1, d.flash);
        glUniform4fv(l_shine, 1, d.shine);
        glBindVertexArray(r->vao);
        if (cursor)
        {
            /* the Hand's model hides only itself: first its own shape pushes the depth to the far end (no colour),
               then it is drawn as usual */
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            glDepthFunc(GL_ALWAYS);
            glUniform4f(l_xf2, 0.0f, 0.0f, 0.0f, 0.99999f);
            glDrawElements(GL_TRIANGLES, (GLsizei)d.model->index_count, GL_UNSIGNED_SHORT, nullptr);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glDepthFunc(GL_LEQUAL);
            glUniform4fv(l_xf2, 1, d.xf + 8);
        }
        glDrawElements(GL_TRIANGLES, (GLsizei)d.model->index_count, GL_UNSIGNED_SHORT, nullptr);
    }
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
}

/* WATER_SHADER (game thread): the marks in the water below (creature_submerge.c) */
void GLWorldViewRenderer::SetWaterMarks(const float* v, int n)
{
    if (m_world_write_cmds == nullptr)
        return;
    float* const d = m_world_write_cmds->water_marks;
    if ((v == nullptr) || (n < 0))
        n = 0;
    if (n > 8)
        n = 8;
    d[0] = (float)n;
    if (n > 0)
        memcpy(d + 1, v, sizeof(float) * 4 * (size_t)n);
}

/* Dynamic lighting (game thread): a light's quad, reaching radius_px each way, at the light's depth */
void GLWorldViewRenderer::SetWaterMap(const float* m)
{
    if (m_world_write_cmds == nullptr)
        return;
    float* const d = m_world_write_cmds->water_map;
    /* ICE_SHADER edges: the mask (a slab a texel, 256 x 256, wrapping; the base's place in it), the snow's tile */
    static const float gdebug = (getenv("KFX_GROUND_DEBUG") != nullptr) ? (float)atoi(getenv("KFX_GROUND_DEBUG")) : 0.0f;
    d[10] = ((ice_shader_level > 0) && (ice_edges_level > 0) && (m_gmask_handle != kInvalidGpuResource)) ? 1.0f : 0.0f;
    d[11] = (float)fmod(engine_ground_base_x, 96.0 * 256.0);
    d[12] = (float)fmod(engine_ground_base_y, 96.0 * 256.0);
    d[13] = (float)m_snow_layer;
    d[14] = (float)m_snow_tile;
    d[15] = gdebug;
    if ((m == nullptr) || (m_screen_w <= 0) || (m_screen_h <= 0))
    {
        d[0] = 0.0f;
        return;
    }
    // the tiles' NDC from view pixels: vx = (nx + 1) w/2, vy = (1 - ny) h/2
    const float hw = 0.5f * (float)m_screen_w, hh = 0.5f * (float)m_screen_h;
    for (int r = 0; r < 3; r++)
    {
        const float a = m[r * 3 + 0], b = m[r * 3 + 1], c = m[r * 3 + 2];
        d[1 + r * 3 + 0] = a * hw;
        d[1 + r * 3 + 1] = -b * hh;
        d[1 + r * 3 + 2] = a * hw + b * hh + c;
    }
    // test switch KFX_WATER_DEBUG: the map's subtile grid in magenta on the water (it must sit on the tiles' edges)
    static const bool grid = (getenv("KFX_WATER_DEBUG") != nullptr);
    d[0] = grid ? 2.0f : 1.0f;
}

void GLWorldViewRenderer::AddLight(float sx, float sy, float radius_px, int32_t bucket, float radius_world, float r,
                                   float g, float b, float strength)
{
    if ((m_world_write_cmds == nullptr) || (m_screen_w <= 0) || (m_screen_h <= 0) || (strength <= 0.003f))
        return;
    std::vector<float>& v = m_world_write_cmds->light_verts;
    if (v.size() >= (size_t)(6 * 10 * 1024))
        return;
    const float x = sx / (float)m_screen_w * 2.0f - 1.0f;
    const float y = 1.0f - sy / (float)m_screen_h * 2.0f;
    const float hx = 2.0f * radius_px / (float)m_screen_w, hy = 2.0f * radius_px / (float)m_screen_h;
    const float z = 2.0f * (float)bucket / (float)(BUCKETS_COUNT - 1) - 1.0f;
    const float reach = radius_world / 16.0f; /* buckets are 16 map units of the camera's depth */
    static const float corner[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };
    for (int i = 0; i < 6; i++)
    {
        const float vert[10] = { x + corner[i][0] * hx, y + corner[i][1] * hy, z, corner[i][0], corner[i][1],
                                 r, g, b, strength, reach };
        v.insert(v.end(), vert, vert + 10);
    }
}

float GLWorldViewRenderer::relief_strength()
{
    static const float s[4] = { 0.0f, 0.6f, 1.0f, 1.4f };
    return s[(relief_level <= 3) ? relief_level : 0];
}

float GLWorldViewRenderer::light_keep(int level)
{
    static const float k[4] = { 0.0f, 0.75f, 0.65f, 0.55f };
    return k[(level >= 0 && level <= 3) ? level : 0];
}

void GLWorldViewRenderer::ApplyDynamicLight(bool supersampled)
{
    ASSERT_RENDER_THREAD();
    if ((m_rt_light <= 0) || !m_resource_mapper || (m_full_screen_w <= 0) || (m_full_screen_h <= 0) ||
        m_rt_light_verts.empty())
        return;
    RenderCostScope measure(RcLights);
    const GLuint prog_l = ResolveShaderId(m_dyn_light_handle);
    const GLuint prog_c = ResolveShaderId(m_post_light_handle);
    const GLGeometryBuffer* quad_geom = m_resource_mapper->ResolveGeometryBuffer(m_lens_quad_geom_handle);
    const GLGeometryBuffer* geom = m_resource_mapper->ResolveGeometryBuffer(m_particle_geom_handle);
    const GLRenderTarget* copy = m_resource_mapper->ResolveRenderTarget(m_fog_rt_handle);
    const GLRenderTarget* acc = m_resource_mapper->ResolveRenderTarget(m_light_rt_handle);
    GLuint target = m_resource_mapper->GetScreenFramebuffer();
    int tw = m_full_screen_w, th = m_full_screen_h;
    if (supersampled)
    {
        const GLRenderTarget* ss = m_resource_mapper->ResolveRenderTarget(m_ss_rt_handle);
        if (ss == nullptr)
            return;
        target = ss->fbo;
        tw = ss->width;
        th = ss->height;
    }
    if ((prog_l == 0) || (prog_c == 0) || (quad_geom == nullptr) || (geom == nullptr) || (copy == nullptr) ||
        copy->color_attachments.empty() || (copy->depth_stencil_attachment == 0) || (copy->width != tw) ||
        (copy->height != th) || (acc == nullptr) || acc->color_attachments.empty() || (acc->width != tw) ||
        (acc->height != th))
        return;
    const GLboolean blend = glIsEnabled(GL_BLEND);
    const GLboolean depth_test = glIsEnabled(GL_DEPTH_TEST);
    GLfloat clear_was[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear_was);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    /* the world as drawn: colour and depth */
    glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, copy->fbo);
    glBlitFramebuffer(0, 0, tw, th, 0, 0, tw, th, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    /* the lights, added up */
    glBindFramebuffer(GL_FRAMEBUFFER, acc->fbo);
    glViewport(0, 0, tw, th);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    float vp[4], debug = 0.0f;
    fog_uniform_values(tw, th, vp, debug);
    glViewport((GLint)vp[0], (GLint)vp[1], (GLsizei)vp[2], (GLsizei)vp[3]);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glBindBuffer(GL_ARRAY_BUFFER, geom->vbo);
    m_resource_mapper->BufferData(geom->vbo, GL_ARRAY_BUFFER, (GLsizeiptr)(m_rt_light_verts.size() * sizeof(float)), m_rt_light_verts.data(),
                 GL_STREAM_DRAW);
    glUseProgram(prog_l);
    glBindVertexArray(geom->vao);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, copy->depth_stencil_attachment);
    glUniform1i(glGetUniformLocation(prog_l, "u_depth"), 0);
    glUniform2f(glGetUniformLocation(prog_l, "u_dst_size"), (float)tw, (float)th);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(m_rt_light_verts.size() / 10));
    glDisable(GL_BLEND);
    /* the world times its light */
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, tw, th);
    glUseProgram(prog_c);
    glBindVertexArray(quad_geom->vao);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, acc->color_attachments[0]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, copy->color_attachments[0]);
    glUniform1i(glGetUniformLocation(prog_c, "u_scene"), 0);
    glUniform1i(glGetUniformLocation(prog_c, "u_light"), 1);
    glUniform2f(glGetUniformLocation(prog_c, "u_dst_size"), (float)tw, (float)th);
    glUniform1f(glGetUniformLocation(prog_c, "u_keep"), light_keep(m_rt_light));
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glUseProgram(0);
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glClearColor(clear_was[0], clear_was[1], clear_was[2], clear_was[3]);
    glDepthMask(GL_TRUE);
    if (blend) glEnable(GL_BLEND);
    if (depth_test) glEnable(GL_DEPTH_TEST);
}

void GLWorldViewRenderer::draw_particles()
{
    if ((m_rt_particles == nullptr) || m_rt_particles->empty() || !m_resource_mapper)
        return;
    const GLuint prog = ResolveShaderId(m_particle_handle);
    const GLGeometryBuffer* geom = m_resource_mapper->ResolveGeometryBuffer(m_particle_geom_handle);
    if ((prog == 0) || (geom == nullptr))
        return;
    glBindBuffer(GL_ARRAY_BUFFER, geom->vbo);
    m_resource_mapper->BufferData(geom->vbo, GL_ARRAY_BUFFER, (GLsizeiptr)(m_rt_particles->size() * sizeof(float)), m_rt_particles->data(),
                 GL_STREAM_DRAW);
    glUseProgram(prog);
    glBindVertexArray(geom->vao);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(m_rt_particles->size() / 10));
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glBindVertexArray(0);
    glUseProgram(0);
}

void GLWorldViewRenderer::gpu_execute_passes(int vp_x, int vp_y_gl, int screen_w, int screen_h,
                                             const std::vector<WorldVertex>& tile_verts)
{
    KFX_ZONE_COLOR("GLWorldViewRenderer::gpu_execute_passes", KFX_COLOR_RENDER_GPU);
    KFX_GPU_ZONE("World Draw");

    m_draw_screen_w = screen_w;
    m_draw_screen_h = screen_h;

    kspr_pages_before_pass();   // (Endless Keeper: the sprite pages)

    ensure_clut_valid();  // identity row 0 must exist before any sprite draws

    if (!m_resource_mapper) return;
    const GLGeometryBuffer* const world_geom = m_resource_mapper->ResolveGeometryBuffer(m_geom_handle);
    const GLuint world_shader_id = ResolveShaderId(m_shader_handle);
    const GLTexture* const lightmap_tex = m_resource_mapper->ResolveTexture(m_lightmap_tex_handle);
    if (!world_geom || !world_shader_id || !lightmap_tex) return;

    glBindBuffer(GL_ARRAY_BUFFER, world_geom->vbo);
    // Re-specify the storage each frame so it always fits the frame's vertices.
    m_resource_mapper->BufferData(world_geom->vbo, GL_ARRAY_BUFFER,
                 (GLsizeiptr)(tile_verts.size() * sizeof(WorldVertex)),
                 tile_verts.data(), GL_STREAM_DRAW);

    world_viewport(vp_x, vp_y_gl, screen_w, screen_h);
    glUseProgram(world_shader_id);
    glBindVertexArray(world_geom->vao);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);

    bool atlas_bound       = false;  // tile atlas array bound to GL_TEXTURE0

    // Upload lightmap shadow copy (snapshotted from game.lish.subtile_lightness[]
    // during FlipBuffers() on the game thread — no live game struct access here).
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, lightmap_tex->id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, k_lightmap_w, k_lightmap_h,
                    GL_RED_INTEGER, GL_UNSIGNED_SHORT,
                    m_rt_lightmap);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);  // restore default

    // Bind fade table to unit 3 unconditionally — the sampler must always
    // reference a valid texture even when darkness_mode != PALETTE.
    if (m_fade_tex_handle != kInvalidGpuResource)
    {
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D, ResolveFadeTexId());
    }

    glActiveTexture(GL_TEXTURE0);  // restore default active texture unit

    // Bind palette once for the entire pass — it never changes mid-frame.
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, ResolvePaletteTexId());

    // Opaque geometry only (tiles, flat-colour polys) -- no shadow/sprite
    // passes in this slice.
    for (const auto& cmd : m_rt_draw_cmds)
    {
        if (cmd.type == DrawCmd::CMD_TILES)
        {
            if (!atlas_bound)
            {
                GLuint atlas_tex = 0;
                if (m_atlas && m_atlas->IsInitialized() && m_resource_mapper)
                {
                    const GLTexture* const tex = m_resource_mapper->ResolveTexture(m_atlas->GetAtlasTextureArray());
                    atlas_tex = tex ? tex->id : 0;
                }
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, 0);
                glBindTexture(GL_TEXTURE_2D_ARRAY, atlas_tex);
                glUniform1f(m_loc_missing_tile, (atlas_tex == 0) ? 1.0f : 0.0f);
                glUniform1f(m_loc_heat_mask, m_rt_heat_mask ? 1.0f : 0.0f);
                {
                    /* Endless Keeper (RELIEF): the heights on unit 4 */
                    GLuint depth_tex = 0;
                    if (m_atlas && m_atlas->IsInitialized() && m_resource_mapper &&
                        (m_atlas->GetDepthTextureArray() != kInvalidGpuResource))
                    {
                        const GLTexture* const dt = m_resource_mapper->ResolveTexture(m_atlas->GetDepthTextureArray());
                        depth_tex = dt ? dt->id : 0;
                    }
                    glActiveTexture(GL_TEXTURE4);
                    glBindTexture(GL_TEXTURE_2D_ARRAY, depth_tex);
                    glActiveTexture(GL_TEXTURE0);
                    const GLuint wprog = ResolveShaderId(m_shader_handle);
                    glUniform1f(glGetUniformLocation(wprog, "u_relief"), (depth_tex != 0) ? relief_strength() : 0.0f);
                    glUniform1f(glGetUniformLocation(wprog, "u_water"), water_strength());
                    glUniform3f(glGetUniformLocation(wprog, "u_water_mx"), m_rt_water_map[1], m_rt_water_map[2], m_rt_water_map[3]);
                    glUniform3f(glGetUniformLocation(wprog, "u_water_my"), m_rt_water_map[4], m_rt_water_map[5], m_rt_water_map[6]);
                    glUniform3f(glGetUniformLocation(wprog, "u_water_mz"), m_rt_water_map[7], m_rt_water_map[8], m_rt_water_map[9]);
                    glUniform1f(glGetUniformLocation(wprog, "u_water_mapped"), m_rt_water_map[0]);
                    glUniform1f(glGetUniformLocation(wprog, "u_lava"), (float)lava_shader_level);
                    {
                        /* WATER_SHADER: the water's textures on unit 7 */
                        GLuint water_tex = 0;
                        if (m_water_tex_handle != kInvalidGpuResource)
                        {
                            const GLTexture* const wt = m_resource_mapper->ResolveTexture(m_water_tex_handle);
                            water_tex = wt ? wt->id : 0;
                        }
                        glActiveTexture(GL_TEXTURE7);
                        glBindTexture(GL_TEXTURE_2D_ARRAY, water_tex);
                        glActiveTexture(GL_TEXTURE0);
                        glUniform1f(glGetUniformLocation(wprog, "u_water_shader"),
                                    ((water_shader_level > 0) && (water_tex != 0)) ? (float)water_shader_level : 0.0f);
                        {
                            /* WATER_SHADER: the marks in the water below */
                            static const char* const wm_names[8] = {"u_wm0", "u_wm1", "u_wm2", "u_wm3", "u_wm4", "u_wm5", "u_wm6", "u_wm7"};
                            glUniform1f(glGetUniformLocation(wprog, "u_wm_n"), m_rt_water_marks[0]);
                            for (int i = 0; i < 8; i++)
                                glUniform4f(glGetUniformLocation(wprog, wm_names[i]), m_rt_water_marks[1 + 4 * i],
                                            m_rt_water_marks[2 + 4 * i], m_rt_water_marks[3 + 4 * i], m_rt_water_marks[4 + 4 * i]);
                        }
                        /* ICE_SHADER: the ice's textures on unit 8 */
                        GLuint ice_tex = 0;
                        if (m_ice_tex_handle != kInvalidGpuResource)
                        {
                            const GLTexture* const it = m_resource_mapper->ResolveTexture(m_ice_tex_handle);
                            ice_tex = it ? it->id : 0;
                        }
                        glActiveTexture(GL_TEXTURE8);
                        glBindTexture(GL_TEXTURE_2D_ARRAY, ice_tex);
                        glActiveTexture(GL_TEXTURE0);
                        glUniform1f(glGetUniformLocation(wprog, "u_ice"), ((ice_shader_level > 0) && (ice_tex != 0)) ? 1.0f : 0.0f);
                        /* ICE_SHADER edges: the ice and snow slabs round the camera on unit 9 */
                        GLuint gm_tex = 0;
                        if (m_gmask_handle != kInvalidGpuResource)
                        {
                            const GLTexture* const gt = m_resource_mapper->ResolveTexture(m_gmask_handle);
                            gm_tex = gt ? gt->id : 0;
                        }
                        glActiveTexture(GL_TEXTURE9);
                        glBindTexture(GL_TEXTURE_2D_ARRAY, gm_tex);
                        glActiveTexture(GL_TEXTURE0);
                        glUniform4f(glGetUniformLocation(wprog, "u_ground"), ((gm_tex != 0) && (m_rt_water_map[10] > 0.5f)) ? 1.0f : 0.0f,
                                    m_rt_water_map[11], m_rt_water_map[12], m_rt_water_map[15]);
                        glUniform2f(glGetUniformLocation(wprog, "u_snow_src"), m_rt_water_map[13], m_rt_water_map[14]);
                        glUniform2f(glGetUniformLocation(wprog, "u_world_origin"), m_rt_depth_origin[0], m_rt_depth_origin[1]);
                    }
                    glUniform4f(glGetUniformLocation(wprog, "u_lava_ph0"), m_rt_lava_ph[0], m_rt_lava_ph[1], m_rt_lava_ph[2], m_rt_lava_ph[3]);
                    glUniform4f(glGetUniformLocation(wprog, "u_lava_ph1"), m_rt_lava_ph[4], m_rt_lava_ph[5], m_rt_lava_ph[6], m_rt_lava_ph[7]);
                    if (m_rt_fracture[0] > 0.f)
                    {
                        const GLTexture* crust = m_resource_mapper && m_fracture_handle != kInvalidGpuResource ?
                            m_resource_mapper->ResolveTexture(m_fracture_handle) : nullptr;
                        glActiveTexture(GL_TEXTURE10);
                        glBindTexture(GL_TEXTURE_2D,crust ? crust->id : 0);
                        glActiveTexture(GL_TEXTURE0);
                        glUniform4fv(glGetUniformLocation(wprog,"u_break"),1,m_rt_fracture);
                    }
                    glUniform4fv(glGetUniformLocation(wprog, "u_mist[0]"), 5, m_rt_forest_mist);
                    glUniform1f(m_loc_time, m_rt_time);
                }
                atlas_bound = true;
                if (m_tile_filter_applied != g_renderer_settings.tile_filter)
                {
                    const GLint filter = (g_renderer_settings.tile_filter == RENDERER_FILTER_LINEAR)
                                        ? GL_LINEAR : GL_NEAREST;
                    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, filter);
                    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, filter);
                    m_tile_filter_applied = g_renderer_settings.tile_filter;
                }
            }
            glDepthFunc(cmd.depth_test ? GL_LEQUAL : GL_ALWAYS);
            glDrawArrays(GL_TRIANGLES, cmd.vert_start, cmd.vert_count);
        }
        else if (cmd.type == DrawCmd::CMD_PRELOAD_KSPR_ATLAS)
        {
            execute_preload_atlas();
            // Restore tile shader and VAO that were active before the preload.
            glUseProgram(world_shader_id);
            glBindVertexArray(world_geom->vao);
            atlas_bound = false;
        }
        else if (cmd.type == DrawCmd::CMD_CLEAR_KSPR_ATLAS)
        {
            // Pure CPU-side cache reset, no GL calls -- unlike preload, no
            // shader/VAO state to restore afterward.
            execute_clear_atlas();
        }
        else if (cmd.type == DrawCmd::CMD_UPDATE_ANIMATED_TILES)
        {
            if (m_atlas)
                m_atlas->UpdateAnimatedTiles();
        }
    }

    glDepthFunc(GL_LEQUAL);

    // ── Creature shadows  ───────────────────────────────────────────────
    ApplyDepthFx(vp_x, vp_y_gl, screen_w, screen_h, tile_verts);   /* (depth effects: after the tiles, before shadows and sprites) */
    draw_shadows_gpu();
    draw_meshes(); /* (Endless Keeper: creature models, before the sprites, which don't write depth) */
    if (std::any_of(m_rt_shadow_cmds.begin(), m_rt_shadow_cmds.end(),
                    [](const ShadowSubmission& s){ return s.canopy; }))
        draw_shadow_pass(true);
    glUseProgram(world_shader_id);
    glBindVertexArray(world_geom->vao);

    // ── Keeper sprites ────────────────────────────────────────────────────────
    // Scissor-clip to the world viewport so sprites can't bleed into the
    // sidebar region -- without it the GPU still rasterises (and
    // alpha-blends) sprites behind the sidebar UI.
    {
        bool any_sprites = false;
        for (const auto& cmd : m_rt_draw_cmds)
            if (cmd.type == DrawCmd::CMD_IR_KEEPER_SPRITES) { any_sprites = true; break; }

        if (any_sprites)
        {
            glEnable(GL_SCISSOR_TEST);
            {
                int cx = vp_x, cy = vp_y_gl, cw = screen_w, ch = screen_h;
                ek_scale_rect(m_rs_x, m_rs_y, cx, cy, cw, ch); // (supersampling)
                glScissor(cx, cy, cw, ch);
            }
            glBindVertexArray(0);
            glUseProgram(0);

            auto sort_range = [&](const DrawCmd& cmd) -> const std::vector<int>& {
                m_kspr_sorted_idx.clear();
                const int end = cmd.sprite_ir_start + cmd.sprite_ir_count;
                for (int i = cmd.sprite_ir_start; i < end; ++i)
                    m_kspr_sorted_idx.push_back(i);
                std::stable_sort(m_kspr_sorted_idx.begin(), m_kspr_sorted_idx.end(),
                                 [this](int a, int b) {
                                     // Far buckets first; within a bucket, keep submission
                                     // order to match the software bucket walk.
                                     const uint64_t ka = m_rt_kspr_ir[a].sort_key;
                                     const uint64_t kb = m_rt_kspr_ir[b].sort_key;
                                     if ((ka >> 32) != (kb >> 32))
                                         return (ka >> 32) > (kb >> 32);
                                     return (uint32_t)ka < (uint32_t)kb;
                                 });
                return m_kspr_sorted_idx;
            };

            const bool use_instancing = (m_kspr_inst_shader_handle != kInvalidGpuResource)
                                      && (m_kspr_sprite_array_handle != kInvalidGpuResource);
            if (use_instancing)
            {
                m_kspr_instances.clear();
                for (const auto& cmd : m_rt_draw_cmds)
                {
                    if (cmd.type != DrawCmd::CMD_IR_KEEPER_SPRITES) continue;
                    for (int i : sort_range(cmd))
                        append_keeper_sprite_instance(m_rt_kspr_ir[i]);
                }
                flush_keeper_sprite_instances();
            }
            else
            {
                for (const auto& cmd : m_rt_draw_cmds)
                {
                    if (cmd.type != DrawCmd::CMD_IR_KEEPER_SPRITES) continue;
                    for (int i : sort_range(cmd))
                        DrawKeeperSpriteGL(m_rt_kspr_ir[i]);
                }
            }

            glDisable(GL_SCISSOR_TEST);
            glUseProgram(world_shader_id);
            glBindVertexArray(world_geom->vao);
            // Sprite pass leaves unit 1 bound to m_kspr_clut_tex. The tile
            // shader samples unit 1 as the 256x1 palette -- restore it so a
            // subsequent CMD_TILES batch (front view after iso, etc.)
            // doesn't sample the wrong row of the CLUT.
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, ResolvePaletteTexId());
            glActiveTexture(GL_TEXTURE0);
        }
    }

    world_viewport(vp_x, vp_y_gl, screen_w, screen_h);
    draw_particles(); /* (Endless Keeper) */
    glBindVertexArray(0);
    glUseProgram(0);
    glActiveTexture(GL_TEXTURE0);
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    world_viewport(0, 0, m_full_screen_w, m_full_screen_h);

    m_rt_draw_cmds.clear();
    m_rt_kspr_ir.clear();
    m_rt_shadow_cmds.clear();
    m_cmd_vert_start = 0;
}

/******************************************************************************/

void GLWorldViewRenderer::DrawIsometricView()
{
    if (!m_initialized)
    {
        ERRORLOG("GLWorldViewRenderer asked to draw ISO but not initialised — frame dropped");
        return;
    }
    if (!m_world_write_cmds)
        return;

    render_fade_tables = pixmap.fade_tables;
    render_ghost        = pixmap.ghost;
    render_alpha        = (unsigned char *)&alpha_sprite_table;

    union {
        struct BasicQ *b;
        struct BucketKindPolygonStandard *polygonStandard;
        struct BucketKindPolygonNearFP *polygonNearFP;
        struct BucketKindJontySprite *jontySprite;
        struct BucketKindCreatureShadow *creatureShadow;
        struct BucketKindRoomFlag *roomFlag;
        struct BucketKindFloatingGoldText *floatingGoldText;
        struct BucketKindCreatureStatus *creatureStatus;
        struct BucketKindSlabSelector *slabSelector;
    } item;
    struct Camera *cam;
    /* the drawing cores (RENDER_THREADS, 2026-12-11): the ground's triangles are gathered in the walk and turned into
       vertices afterwards, in parts at once, in the same order (they are drawn as one batch before everything else) */
    forest_mist_view(m_world_write_cmds->forest_mist);
    const unsigned char* crust = wb_floor_mask(m_world_write_cmds->fracture);
    if (crust && m_resource_mapper && m_fracture_handle == kInvalidGpuResource)
    {
        GpuTextureDesc desc;
        desc.width = desc.height = WB_FLOOR_MAP_SIZE;
        desc.format = GpuTextureFormat::RGBA8;
        desc.min_filter = desc.mag_filter = GpuTextureFilter::Linear;
        desc.debug_name = "fractured_clay";
        desc.initial_pixels.assign(crust,crust + WB_FLOOR_MAP_SIZE*WB_FLOOR_MAP_SIZE*4);
        m_fracture_handle = m_resource_mapper->RequestCreateTexture(desc);
    }
    const bool gather = (render_threads_mode > 0);
    bool gathered_world = false;
    m_mt_tris.clear();
    m_fountain_tris.clear();

    for (long bucket_num = BUCKETS_COUNT - 1; bucket_num > 0; bucket_num--)
    {
        m_current_bucket = (int)bucket_num;

        for (item.b = bucket_item(buckets[bucket_num]); item.b != NULL; item.b = bucket_item(item.b->next))
        {
            switch (item.b->kind)
            {
            case QK_TileTop:
            {
                if (gather)
                {
                    m_mt_tris.push_back(MtTri{item.b, (int)bucket_num, 2});
                    gathered_world = true;
                    break;
                }
                struct BucketKindPolygonStandard p;
                tile_top_expand((const TileTop *)item.b, &p);
                const int32_t (*wp)[3] = p.world;
                m_tri_world = true;
                append_triangle(p.block, &p.vertex_first, &p.vertex_second, &p.vertex_third, 0, 0, 0,
                    wp[0][0], wp[0][1], wp[0][2], wp[1][0], wp[1][1], wp[1][2], wp[2][0], wp[2][1], wp[2][2],
                    p.ground, p.gx, p.gy);
                m_tri_world = false;
                break;
            }
            case QK_PolygonStandard: // All textured polygons for isometric and 'far' textures in 1st person view
                if (gather)
                {
                    m_mt_tris.push_back(MtTri{item.b, (int)bucket_num, 1});
                    gathered_world |= (item.polygonStandard->world_known != 0);
                    break;
                }
                if (item.polygonStandard->world_known) /* (depth effects: the corners' places, engine_render.c) */
                {
                    const int32_t (*wp)[3] = item.polygonStandard->world;
                    m_tri_world = true;
                    append_triangle(item.polygonStandard->block,
                                    &item.polygonStandard->vertex_first,
                                    &item.polygonStandard->vertex_second,
                                    &item.polygonStandard->vertex_third, 0, 0, 0,
                                    wp[0][0], wp[0][1], wp[0][2], wp[1][0], wp[1][1], wp[1][2], wp[2][0], wp[2][1], wp[2][2],
                                    item.polygonStandard->ground, item.polygonStandard->gx, item.polygonStandard->gy);
                    m_tri_world = false;
                    break;
                }
                append_triangle(item.polygonStandard->block,
                                &item.polygonStandard->vertex_first,
                                &item.polygonStandard->vertex_second,
                                &item.polygonStandard->vertex_third,
                                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                item.polygonStandard->ground, item.polygonStandard->gx, item.polygonStandard->gy);
                break;
            case QK_JontySprite:
                draw_jonty_mapwho(item.jontySprite);
                break;
            case QK_JontyISOSprite:
                cam = get_local_active_camera();
                if (cam != NULL)
                {
                    if (cam->view_mode == PVM_IsoWibbleView || cam->view_mode == PVM_IsoStraightView) {
                        draw_jonty_mapwho(item.jontySprite);
                    }
                }
                break;
            case QK_CreatureShadow:
            {
                if (item.creatureShadow->color_value > 0) {
                    append_shadow_quad(item.creatureShadow, -1, nullptr, 0, 0);
                    break;
                }
                int32_t draw_idx;
                const unsigned char* data;
                int src_w, src_h;
                if (resolve_keepersprite_draw_data(item.creatureShadow->anim_sprite,
                        (short)item.creatureShadow->angle, item.creatureShadow->current_frame,
                        &draw_idx, &data, &src_w, &src_h, nullptr))
                {
                    append_shadow_quad(item.creatureShadow, draw_idx, data, src_w, src_h);
                }
                break;
            }
            case QK_RoomFlagBottomPole: // Room-flag pole
            {
                const float ndc_z = 2.0f * ((float)m_current_bucket - 0.5f) / (float)(BUCKETS_COUNT - 1) - 1.0f;
                RendererSetWorldOverlayFlat(ndc_z);
                draw_engine_room_flagpole(item.roomFlag);
                RendererClearWorldOverlayFlat();
                break;
            }
            case QK_RoomFlagStatusBox: // Room-flag top status box
            {
                const float ndc_z = 2.0f * ((float)m_current_bucket - 0.5f) / (float)(BUCKETS_COUNT - 1) - 1.0f;
                RendererSetWorldOverlayFlat(ndc_z);
                draw_engine_room_flag_top(item.roomFlag);
                RendererClearWorldOverlayFlat();
                break;
            }
            case QK_FloatingGoldText: // Floating gold/damage/experience numbers
            {
                const float ndc_z = 2.0f * ((float)m_current_bucket - 0.5f) / (float)(BUCKETS_COUNT - 1) - 1.0f;
                RendererSetWorldOverlayFlat(ndc_z);
                draw_engine_number(item.floatingGoldText);
                RendererClearWorldOverlayFlat();
                break;
            }
            case QK_CreatureStatus: // Health-flower/anger/state icon above a creature.
            {
                const float ndc_z = 2.0f * ((float)m_current_bucket - 0.5f) / (float)(BUCKETS_COUNT - 1) - 1.0f;
                RendererSetWorldOverlay(ndc_z);
                draw_status_sprites(item.creatureStatus->x, item.creatureStatus->y, item.creatureStatus->thing);
                RendererClearWorldOverlay();
                break;
            }

            case QK_PolygonNearFP:
                // Terrain uses painter order. Defer the perspective sculpture
                // to one depth-tested batch so the back of a fold or rib
                // cannot cover its front, even within one painter bucket.
                if (item.polygonNearFP->ground >= FOUNTAIN_STONE &&
                    item.polygonNearFP->ground <= FOUNTAIN_FLOW &&
                    near_tri_depth(&item.polygonNearFP->coordinate_first))
                {
                    m_fountain_tris.push_back(MtTri{item.b, (int)bucket_num, 0});
                    break;
                }
                if (gather)
                {
                    m_mt_tris.push_back(MtTri{item.b, (int)bucket_num, 0});
                    break;
                }
                /* Endless Keeper (2026-12-16): with the corners' depths (near_tri_depth), as the GPU then lays the
                   texture on in perspective */
                append_triangle(item.polygonNearFP->block,
                                &item.polygonNearFP->vertex_first,
                                &item.polygonNearFP->vertex_second,
                                &item.polygonNearFP->vertex_third,
                                near_tri_depth(&item.polygonNearFP->coordinate_first),
                                near_tri_depth(&item.polygonNearFP->coordinate_second),
                                near_tri_depth(&item.polygonNearFP->coordinate_third),
                                0, 0, 0, 0, 0, 0, 0, 0, 0,
                                item.polygonNearFP->ground, item.polygonNearFP->gx, item.polygonNearFP->gy);
                break;

            case QK_SlabSelector: // Selection outline box for placing/digging slabs
            {
                // fudge the position of the slab selector to look more like CPU
                const float true_bucket = (float)m_current_bucket + 2.0f;
                const float ndc_z = 2.0f * (true_bucket - 0.5f) / (float)(BUCKETS_COUNT - 1) - 1.0f;
                RendererSetWorldOverlay(ndc_z);
                draw_clipped_line(item.slabSelector->p.X, item.slabSelector->p.Y,
                                  item.slabSelector->p.U, item.slabSelector->p.V,
                                  item.slabSelector->p.S);
                RendererClearWorldOverlay();
                break;
            }

            default:
                break;
            }
        }
    }
    if (gather && !m_mt_tris.empty() && m_world_write_cmds)
    {
        std::vector<WorldVertex>& verts_vec = m_world_write_cmds->tile_verts;
        MtConvertJob job;
        static const int expand = [] {
            const char* value = std::getenv("KFX_ISO_EXPAND");
            return value && !std::strcmp(value,"2") ? 2 : value && !std::strcmp(value,"1") ? 1 : 0;
        }();
        auto& hist = m_world_write_cmds->tops;
        if (expand && m_vert_count == 0 && verts_vec.empty() && m_mt_tris.size() >= 4096 &&
            world_mode_active() && !network_is_active())
        {
            if (!hist.previous.empty()) verts_vec.swap(hist.previous);
            if (hist.width != m_screen_w || hist.height != m_screen_h)
                hist.keys.clear();
            hist.width = m_screen_w;
            hist.height = m_screen_h;
            // Preserve only keys that still have live vertices in this slot.
            if (hist.keys.size() > verts_vec.size() / 3) hist.keys.resize(verts_vec.size() / 3);
            job.limit = std::min<size_t>(196608, m_mt_tris.size());
            hist.keys.resize(job.limit);
            hist.recorded = true;
            job.keys = hist.keys.data();
            job.check = expand == 2;
        }
        else if (expand)
        {
            hist.recorded = false;
            hist.keys.clear();
            if (verts_vec.empty() && !hist.previous.empty())
            {
                verts_vec.swap(hist.previous);
                verts_vec.clear();
            }
            hist.previous.clear();
        }
        verts_vec.resize((size_t)m_vert_count + 3 * m_mt_tris.size());
        job.self = this;
        job.base = verts_vec.data() + m_vert_count;
        job.tris = m_mt_tris.data();
        job.count = m_mt_tris.size();
        const int parts = render_threads_parts((long)job.count, 60000);
        render_threads_run(parts, &GLWorldViewRenderer::mt_convert_part, &job);
        for (int i = 0; i < parts; i++)
            if (job.snow_layer[i] >= 0)
            {
                m_snow_cap_layer = job.snow_layer[i];
                m_snow_cap_tile = job.snow_tile[i];
            }
        if (job.keys && job.check)
        {
            unsigned hits = 0, eligible = 0, errors = 0;
            for (int i = 0; i < parts; ++i)
            {
                hits += job.stats[i].hits;
                eligible += job.stats[i].eligible;
                errors += job.stats[i].errors;
            }
            SYNCLOG("ExpandCheck %u %u %u", eligible, hits, errors);
            if (errors) ERRORLOG("Retained terrain DIFFERENT on %u triangles", errors);
        }
        m_vert_count += (int)(3 * m_mt_tris.size());
        if (gathered_world)
        {
            m_world_write_cmds->depth_world = true;
            m_world_write_cmds->depth_origin[0] = (float)(((engine_world_ox % 4096) + 4096) % 4096);
            m_world_write_cmds->depth_origin[1] = (float)(((engine_world_oy % 4096) + 4096) % 4096);
        }
    }

    gpu_flush();
    if (!m_fountain_tris.empty() && m_world_write_cmds)
    {
        auto& verts = m_world_write_cmds->tile_verts;
        MtConvertJob job;
        job.self = this;
        job.count = m_fountain_tris.size();
        job.tris = m_fountain_tris.data();
        verts.resize((size_t)m_vert_count + 3 * job.count);
        job.base = verts.data() + m_vert_count;
        if (gather)
            render_threads_run(render_threads_parts((long)job.count, 8000), &GLWorldViewRenderer::mt_convert_part, &job);
        else
            mt_convert_part(0, 1, &job);
        m_vert_count += (int)(3 * job.count);
        gpu_flush(true);
    }


    {
        const int ir_count = (int)(m_kspr_ir.size() - m_kspr_pass_start);
        if (ir_count > 0)
        {
            DrawCmd cmd;
            cmd.type            = DrawCmd::CMD_IR_KEEPER_SPRITES;
            cmd.sprite_ir_start = (int)m_kspr_pass_start;
            cmd.sprite_ir_count = ir_count;
            m_draw_cmds.push_back(cmd);
            m_kspr_pass_start = m_kspr_ir.size();
        }
    }
}

void GLWorldViewRenderer::DrawFrontView(struct Camera* cam)
{
    if (!m_initialized)
        return;
    if (!m_world_write_cmds)
        return;

    render_fade_tables = pixmap.fade_tables;
    render_ghost        = pixmap.ghost;
    render_alpha        = (unsigned char *)&alpha_sprite_table;

    for (long bucket_num = BUCKETS_COUNT - 1; bucket_num >= 0; bucket_num--)
    {
        m_current_bucket = (int)bucket_num;
        const float ndc_z = 2.0f * ((float)m_current_bucket - 0.5f) / (float)(BUCKETS_COUNT - 1) - 1.0f;
        for (struct BasicQ* b = bucket_item(buckets[bucket_num]); b != NULL; b = bucket_item(b->next))
        {
            if (b->kind == QK_TextureQuad)
                append_frontview_quad((const struct BucketKindTexturedQuad*)b);
            else if (b->kind == QK_JontySprite)
                draw_fastview_mapwho(cam, (struct BucketKindJontySprite*)b);
            else if (b->kind == QK_JontyISOSprite)
                draw_iso_only_fastview_mapwho(cam, (struct BucketKindJontySprite*)b);
            else if (b->kind == QK_PolygonNearFP)
            {
                const struct BucketKindPolygonNearFP* p = (const struct BucketKindPolygonNearFP*)b;
                append_triangle((int)p->block, &p->vertex_first, &p->vertex_second, &p->vertex_third,
                    0,0,0, 0,0,0, 0,0,0, 0,0,0, p->ground, p->gx, p->gy);
            }
            else if (b->kind == QK_PolygonStandard)
            {
                const struct BucketKindPolygonStandard* p = (const struct BucketKindPolygonStandard*)b;
                append_triangle((int)p->block, &p->vertex_first, &p->vertex_second, &p->vertex_third);
            }
            else if (b->kind == QK_SlabSelector) // Selection outline box for placing/digging slabs
            {
                const struct BucketKindSlabSelector* p = (const struct BucketKindSlabSelector*)b;
                RendererSetWorldOverlay(ndc_z);
                draw_clipped_line(p->p.X, p->p.Y, p->p.U, p->p.V, p->p.S);
                RendererClearWorldOverlay();
            }
            else if (b->kind == QK_CreatureStatus) // Health-flower/anger/state icon above a creature
            {
                const struct BucketKindCreatureStatus* p = (const struct BucketKindCreatureStatus*)b;
                RendererSetWorldOverlayFlat(ndc_z);
                draw_status_sprites(p->x, p->y, p->thing);
                RendererClearWorldOverlayFlat();
            }
            else if (b->kind == QK_FloatingGoldText) // Floating gold/damage/experience numbers
            {
                RendererSetWorldOverlayFlat(ndc_z);
                draw_engine_number((struct BucketKindFloatingGoldText*)b);
                RendererClearWorldOverlayFlat();
            }
            else if (b->kind == QK_RoomFlagBottomPole) // Room-flag pole
            {
                RendererSetWorldOverlayFlat(ndc_z);
                draw_engine_room_flagpole((struct BucketKindRoomFlag*)b);
                RendererClearWorldOverlayFlat();
            }
            else if (b->kind == QK_RoomFlagStatusBox) // Room-flag top status box
            {
                RendererSetWorldOverlayFlat(ndc_z);
                draw_engine_room_flag_top((struct BucketKindRoomFlag*)b);
                RendererClearWorldOverlayFlat();
            }
        }
    }

    gpu_flush();
    {
        const int ir_count = (int)(m_kspr_ir.size() - m_kspr_pass_start);
        if (ir_count > 0)
        {
            DrawCmd cmd;
            cmd.type            = DrawCmd::CMD_IR_KEEPER_SPRITES;
            cmd.sprite_ir_start = (int)m_kspr_pass_start;
            cmd.sprite_ir_count = ir_count;
            m_draw_cmds.push_back(cmd);
            m_kspr_pass_start = m_kspr_ir.size();
        }
    }
}

/* ICE_SHADER (2026-12-05): fxdata/icetex.dat, the user's 4K ice textures shrunk to 1024 and packed (make_icetex.c):
   "EKIT", u32 version 1, u32 size, u32 layers (4), u32 zsize, zlib(layers x size x size x RGBA8). Layer 0 colour +
   height, 1 normal x, y + roughness + occlusion, 2 and 3 the same blurred (the far view: the textures have no mipmaps) */
static bool load_ice_tex_file(std::vector<uint8_t>& px, int& size, int& layers)
{
    const char* fname = prepare_file_path(FGrp_FxData, "icetex.dat");
    FILE* f = (fname != nullptr) ? fopen(fname, "rb") : nullptr;
    if (f == nullptr)
    {
        SYNCLOG("Ice shader: no %s, ice stays as its tiles", (fname != nullptr) ? fname : "icetex.dat");
        return false;
    }
    std::vector<unsigned char> file;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        file.insert(file.end(), buf, buf + n);
    fclose(f);
    auto rd32 = [&](size_t o) { return (uint32_t)file[o] | ((uint32_t)file[o + 1] << 8) | ((uint32_t)file[o + 2] << 16) | ((uint32_t)file[o + 3] << 24); };
    if ((file.size() < 20) || (memcmp(file.data(), "EKIT", 4) != 0) || (rd32(4) != 1))
    {
        ERRORLOG("Ice shader: %s is not an ice texture file", fname);
        return false;
    }
    size = (int)rd32(8);
    layers = (int)rd32(12);
    const uint32_t zsize = rd32(16);
    if ((size < 16) || (size > 2048) || (layers != 4) || (20 + (size_t)zsize > file.size()))
    {
        ERRORLOG("Ice shader: %s is damaged", fname);
        return false;
    }
    px.resize((size_t)size * size * 4 * layers);
    uLongf out_len = (uLongf)px.size();
    if ((uncompress(px.data(), &out_len, &file[20], zsize) != Z_OK) || (out_len != px.size()))
    {
        ERRORLOG("Ice shader: %s does not unpack", fname);
        return false;
    }
    SYNCLOG("Ice shader: textures %dx%d, %d layers", size, size, layers);
    return true;
}

/* VOLUMETRIC_FOG (game thread, each frame): the slabs round the camera into m_fogmap (world_fog_map; a slab a texel,
   wrapping, two layers), made whole when the camera has gone far, else a band of rows a frame looked at again; to the
   graphics card when changed, at most every few frames */
void GLWorldViewRenderer::update_fog_map()
{
    const int n = 256, half = 96, band = 16;
    const size_t layer = (size_t)n * n * 4;
    if (m_fogmap.empty())
        m_fogmap.assign(layer * 2, 0);
    /* (the camera's slab from its subtile: engine_ground_cam_slb_x is set only with the ground effects on) */
    const long cx = (engine_world_ox >= 0) ? engine_world_ox / 3 : -((2 - engine_world_ox) / 3);
    const long cy = (engine_world_oy >= 0) ? engine_world_oy / 3 : -((2 - engine_world_oy) / 3);
    long y0, y1;
    if (!m_fogmap_made || (labs(cx - m_fogmap_cx) > 40) || (labs(cy - m_fogmap_cy) > 40))
    {
        m_fogmap_made = true;
        m_fogmap_cx = cx;
        m_fogmap_cy = cy;
        m_fogmap_row = 0;
        y0 = cy - half;
        y1 = cy + half;
    } else
    {
        y0 = cy - half + m_fogmap_row;
        y1 = y0 + band;
        m_fogmap_row = (m_fogmap_row + band) % (2 * half);
    }
    if (world_fog_map(m_fogmap.data(), m_fogmap.data() + layer, n, cx - half, cx + half, y0, y1) > 0)
        m_fogmap_dirty = true;
    if (m_fogmap_wait > 0)
        m_fogmap_wait--;
    if (!m_fogmap_dirty || (m_fogmap_wait > 0) || (m_resource_mapper == nullptr))
        return;
    GpuTextureDesc desc;
    desc.width = n;
    desc.height = n;
    desc.array_layers = 2;
    desc.format = GpuTextureFormat::RGBA8;
    desc.min_filter = GpuTextureFilter::Linear;
    desc.mag_filter = GpuTextureFilter::Linear;
    desc.wrap = GpuTextureWrap::Repeat;
    desc.debug_name = "fog_map";
    desc.initial_pixels = m_fogmap;
    m_fogmap_handle = (m_fogmap_handle == kInvalidGpuResource) ? m_resource_mapper->RequestCreateTexture(desc)
                                                               : m_resource_mapper->RequestReloadTexture(m_fogmap_handle, desc);
    m_fogmap_dirty = false;
    m_fogmap_wait = 4;
}

/* ICE_SHADER edges (game thread, each frame): the ice and snow slabs round the camera into m_gmask (a slab a texel,
   wrapping), made whole when the camera has gone far, else a band of rows a frame looked at again; to the graphics
   card when changed, at most every few frames */
void GLWorldViewRenderer::update_ground_mask()
{
    const int n = 256, half = 96, band = 16;
    if (m_gmask.empty())
    {
        m_gmask.assign((size_t)n * n * 4, 0);
        m_gbin.assign((size_t)n * n, 0);
    }
    const long cx = engine_ground_cam_slb_x, cy = engine_ground_cam_slb_y;
    long y0, y1;
    if (!m_gmask_made || (labs(cx - m_gmask_cx) > 40) || (labs(cy - m_gmask_cy) > 40))
    {
        m_gmask_made = true;
        m_gmask_cx = cx;
        m_gmask_cy = cy;
        m_gmask_row = 0;
        y0 = cy - half;
        y1 = cy + half;
    } else
    {
        y0 = cy - half + m_gmask_row;
        y1 = y0 + band;
        m_gmask_row = (m_gmask_row + band) % (2 * half);
    }
    if (world_grade_ground_mask(m_gbin.data(), n, cx - half, cx + half, y0, y1) > 0)
    {
        /* the distances of every slab within reach of a change (4 slabs) */
        ground_distances(cx - half, cx + half, y0 - 4, y1 + 4);
        m_gmask_dirty = true;
    }
    if (m_gmask_wait > 0)
        m_gmask_wait--;
    if (!m_gmask_dirty || (m_gmask_wait > 0) || (m_resource_mapper == nullptr))
        return;
    GpuTextureDesc desc;
    desc.width = n;
    desc.height = n;
    desc.array_layers = 2;   /* (an array, as the ice's textures: the same binding on GL and Vulkan; layer 0 used) */
    desc.format = GpuTextureFormat::RGBA8;
    desc.min_filter = GpuTextureFilter::Linear;
    desc.mag_filter = GpuTextureFilter::Linear;
    desc.wrap = GpuTextureWrap::Repeat;
    desc.debug_name = "ground_mask";
    desc.initial_pixels.resize(m_gmask.size() * 2);
    memcpy(desc.initial_pixels.data(), m_gmask.data(), m_gmask.size());
    memcpy(desc.initial_pixels.data() + m_gmask.size(), m_gmask.data(), m_gmask.size());
    m_gmask_handle = (m_gmask_handle == kInvalidGpuResource) ? m_resource_mapper->RequestCreateTexture(desc)
                                                             : m_resource_mapper->RequestReloadTexture(m_gmask_handle, desc);
    m_gmask_dirty = false;
    m_gmask_wait = 4;
}

/* ICE_SHADER edges: how near the nearest ice and snow slab is (slab middles apart, up to 4), for the slabs x0..x1-1 of
   rows y0..y1-1, into m_gmask from m_gbin (both wrapping 256 x 256) */
void GLWorldViewRenderer::ground_distances(long x0, long x1, long y0, long y1)
{
    const int n = 256, reach = 4;
    struct Off { int dx, dy; float d; };
    static std::vector<Off> offs;
    if (offs.empty())
    {
        for (int dy = -reach; dy <= reach; dy++)
            for (int dx = -reach; dx <= reach; dx++)
            {
                const float d = sqrtf((float)(dx * dx + dy * dy));
                if (d <= (float)reach)
                    offs.push_back({ dx, dy, d });
            }
        std::sort(offs.begin(), offs.end(), [](const Off& a, const Off& b) { return a.d < b.d; });
    }
    for (long y = y0; y < y1; y++)
        for (long x = x0; x < x1; x++)
        {
            float di = (float)reach, ds = (float)reach;
            for (const Off& o : offs)
            {
                if ((o.d >= di) && (o.d >= ds))
                    break;
                const long xx = x + o.dx, yy = y + o.dy;
                const unsigned char t = m_gbin[(size_t)(((yy % n) + n) % n) * n + (size_t)(((xx % n) + n) % n)];
                if (((t == 1) || (t == 3)) && (o.d < di))
                    di = o.d;
                else if ((t == 2) && (o.d < ds))
                    ds = o.d;
            }
            const unsigned char tc = m_gbin[(size_t)(((y % n) + n) % n) * n + (size_t)(((x % n) + n) % n)];
            unsigned char* p = &m_gmask[((size_t)(((y % n) + n) % n) * n + (size_t)(((x % n) + n) % n)) * 4];
            p[0] = (unsigned char)lrintf(255.0f * (1.0f - di / (float)reach));
            p[1] = (unsigned char)lrintf(255.0f * (1.0f - ds / (float)reach));
            p[2] = (tc == 3) ? 255 : 0;
            p[3] = 255;
        }
}
