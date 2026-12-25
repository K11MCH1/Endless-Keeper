/******************************************************************************/
// Endless Keeper - Vulkan renderer
/******************************************************************************/
/** @file VkWorldViewRenderer.cpp
 *     The 3D world for Vulkan: GLWorldViewRenderer's render-thread draws, call for call, with the same shaders
 *     (VkProgram) and the same fixed-function state. The game-thread capture (DrawIsometricView, sprites,
 *     shadows, lens commands) is GLWorldViewRenderer's own, inherited.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/RenderScale.h"
#include "kfx/renderer/vulkan/VkWorldViewRenderer.h"
#include "kfx/renderer/vulkan/VkProgram.h"
#include "kfx/renderer/ITileAtlas.h"
#include "kfx/renderer/RendererSettings.h"
#include "kfx/renderer/RendererManager.h"
#include "kfx/renderer/SpriteDepth.h"
#include "kfx/renderer/SpriteHd.h"
#include "kfx/profiling/KfxProfiling.h"
#include "engine_buckets.h"
#include "engine_render.h"
#include "engine_textures.h"
#include "creature_graphics.h"
#include "bflib_video.h"
#include "bflib_basics.h"
#include "globals.h"
#include "vidmode.h"
#include "player_data.h"
#include "world_colours.h"
#include "config_keeperfx.h"   // dynamic_light_level
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include "sprite_recolour.h"
#include "kfx/renderer/RendererCosts.h"
#include "post_inc.h"

static constexpr int k_kspr_decode_dim = 512;   // (upscaled frames are twice the 255 a frame can be)
static uint8_t s_vk_kspr_decode_buf[k_kspr_decode_dim * k_kspr_decode_dim * 2];

// GLWorldViewRenderer.cpp's file-local helpers, the same code (they are static there).
static bool vk_decoded_sprite_darkens(const uint8_t* pixels, int w, int h)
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

static void vk_decode_keeper_rle(uint8_t* dst, const uint8_t* data, int w, int h)
{
    if (!data || w <= 0 || h <= 0) return;
    for (int y = 0; y < h; ++y)
        memset(dst + y * k_kspr_decode_dim * 2, 0, k_kspr_decode_dim * 2);
    const signed char* sp     = reinterpret_cast<const signed char*>(data);
    const signed char* sp_end = sp + (ptrdiff_t)w * h * 3 + h;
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

namespace {
struct ShadowVkVertex { float x, y, u, v, layer, z_ndc, darken, umax, vmax, soft; };
/** Creature models (CREATURE_MODELS): a model's buffers and textures, made the first time it is drawn. */
struct VkMeshRes { VkBufferObj vb, ib; VkImageObj tex, bones; bool ready = false, failed = false; };
}

struct VkWorldViewRenderer::Impl {
    VkCore* core = nullptr;
    VkProgram world, shadow;
    VkProgram kspr, kspr_glow, kspr_outline, kspr_edge;          // per-sprite fallback (single texture)
    VkProgram kspr_array, kspr_array_glow, kspr_array_outline, kspr_array_edge;
    VkProgram kspr_inst, kspr_inst_outline, kspr_inst_edge;
    VkProgram lens_mist, lens_remap, lens_overlay, lens_copy;
    VkProgram post_down, post_fxaa;   // (Endless Keeper: supersampling, anti-aliasing)
    uint8_t l_post_down = 0, l_post_fxaa = 0;
    VkProgram bloom_down, bloom_up, bloom_comp;   // (bloom)
    uint8_t l_bloom_down = 0, l_bloom_up = 0, l_bloom_comp = 0;
    VkProgram grade;                              // (colour grading, vignette, grain)
    uint8_t l_grade = 0;
    VkProgram fog;                                // (depth fog)
    uint8_t l_fog = 0;
    VkProgram vfog, vfog_comp;                    // (volumetric fog: the march, laid over the view)
    uint8_t l_vfog = 0, l_vfog_comp = 0;
    VkProgram heat;                               // (heat shimmer)
    uint8_t l_heat = 0;
    VkProgram gbuf;                               // (depth effects: the tiles' world places)
    uint8_t l_gbuf = 0;
    VkProgram dfx;                                // (depth effects: the effects from them)
    uint8_t l_dfx = 0;
    VkProgram particle;                           // (particles)
    uint8_t l_particle = 0;
    VkProgram dyn_light;                          // (dynamic lighting: one light into the buffer)
    uint8_t l_dyn_light = 0;
    VkProgram post_light;                         // (dynamic lighting: the view times the buffer)
    uint8_t l_post_light = 0;
    VkProgram mesh;                               // (creature models)
    uint8_t l_mesh = 0;
    std::unordered_map<const CreatureModel*, VkMeshRes> meshes;
    uint8_t l_world = 0, l_shadow = 0, l_kspr[4] = {}, l_karr[4] = {}, l_inst = 0, l_inst_ol = 0, l_inst_edge = 0;
    uint8_t l_lens[4] = {};
    bool cleared_this_frame = false;   // the sprite atlas was cleared mid-frame: later uploads go in draw order
    bool depth_off = false;            // the cursor's sprites: OpenGL's depth test is off for them
    std::vector<ShadowVkVertex> shadow_verts;
};

/** The program's uniforms by name: shortcuts. */
static inline void set_f(VkProgram& p, const char* n, float x) { p.Set1f(n, x); }

static void mat3_from_xform(const PaletteTransform& xf, float out[9])
{
    // glUniformMatrix3fv(..., GL_TRUE, &m[0][0]): m is row-major; std140 wants columns
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++)
            out[c * 3 + r] = xf.m[r][c];
}

VkWorldViewRenderer::~VkWorldViewRenderer()
{
    delete m_vk;
    m_vk = nullptr;
}

static VkVertexLayout world_layout()
{
    VkVertexLayout l;
    l.stride = sizeof(WorldVertex);
    l.attrs = {
        { "a_pos",      VK_FORMAT_R32G32B32_SFLOAT, 0,                  0 },
        { "a_uv",       VK_FORMAT_R32G32_SFLOAT,    3 * sizeof(float),  0 },
        { "a_shade",    VK_FORMAT_R32_SFLOAT,       5 * sizeof(float),  0 },
        { "a_stl",      VK_FORMAT_R32G32_SFLOAT,    6 * sizeof(float),  0 },
        { "a_camera_z", VK_FORMAT_R32_SFLOAT,       8 * sizeof(float),  0 },
        { "a_layer",    VK_FORMAT_R32_SFLOAT,       9 * sizeof(float),  0 },
        { "aWorldPos",  VK_FORMAT_R32G32B32_SFLOAT, 10 * sizeof(float), 0 },
        { "a_tile",     VK_FORMAT_R32_SFLOAT,       13 * sizeof(float), 0 },
    };
    return l;
}

bool VkWorldViewRenderer::init_gl_resources()
{
    if (m_initialized)
        return true;
    if (m_resource_mapper == nullptr || vk()->Core() == nullptr)
        return false;
    delete m_vk;
    m_vk = new Impl();
    m_vk->core = vk()->Core();
    if (!compile_world_shaders())
    {
        ERRORLOG("VkWorldViewRenderer: world pipelines failed");
        return false;
    }
    push_shade_uniforms();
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
            ERRORLOG("VkWorldViewRenderer: lightmap texture failed");
            return false;
        }
    }
    if (!init_keeper_sprite_shader())
    {
        ERRORLOG("VkWorldViewRenderer: keeper-sprite pipelines failed");
        return false;
    }
    if (!init_shadow_shader())
        WARNLOG("VkWorldViewRenderer: shadow pipeline unavailable -- creature shadows disabled");
    if (!init_lens_shaders())
        WARNLOG("VkWorldViewRenderer: lens pipelines unavailable -- possession lens distortion disabled");
    if (!init_post_shaders())
        WARNLOG("VkWorldViewRenderer: supersampling/anti-aliasing pipelines unavailable");
    m_initialized = true;
    SYNCLOG("VkWorldViewRenderer: initialised");
    return true;
}

void VkWorldViewRenderer::free_gl_resources()
{
    GLWorldViewRenderer::free_gl_resources();
    if (m_vk != nullptr)
    {
        VkProgram* all[] = { &m_vk->world, &m_vk->shadow, &m_vk->kspr, &m_vk->kspr_glow, &m_vk->kspr_outline,
                             &m_vk->kspr_edge, &m_vk->kspr_array, &m_vk->kspr_array_glow, &m_vk->kspr_array_outline,
                             &m_vk->kspr_array_edge, &m_vk->kspr_inst, &m_vk->kspr_inst_outline, &m_vk->kspr_inst_edge,
                             &m_vk->lens_mist, &m_vk->lens_remap, &m_vk->lens_overlay, &m_vk->lens_copy,
                             &m_vk->post_down, &m_vk->post_fxaa, &m_vk->bloom_down, &m_vk->bloom_up,
                             &m_vk->bloom_comp, &m_vk->grade, &m_vk->fog, &m_vk->heat, &m_vk->gbuf, &m_vk->dfx, &m_vk->particle, &m_vk->dyn_light, &m_vk->post_light,
                             &m_vk->mesh };
        for (VkProgram* p : all)
            p->Destroy();
        for (auto& it : m_vk->meshes)
        {
            VkMeshRes& r = it.second;
            if (r.vb.buffer != VK_NULL_HANDLE) m_vk->core->DestroyBuffer(r.vb);
            if (r.ib.buffer != VK_NULL_HANDLE) m_vk->core->DestroyBuffer(r.ib);
            if (r.tex.image != VK_NULL_HANDLE) m_vk->core->DestroyImage(r.tex);
            if (r.bones.image != VK_NULL_HANDLE) m_vk->core->DestroyImage(r.bones);
        }
        m_vk->meshes.clear();
        m_mesh_ok = false;
    }
}

bool VkWorldViewRenderer::compile_world_shaders()
{
    if (!m_vk->world.Create(m_vk->core, "world"))
        return false;
    m_vk->l_world = m_vk->world.AddLayout(world_layout());
    m_shader_handle = 0x7F00000000000201ull; // tells the shared code the world shader exists
    m_vk->world.Set1f("u_time", 0.0f);
    m_vk->world.Set1f("u_missing_tile", 0.0f);
    m_vk->world.Set1f("u_heat_mask", 0.0f);
    return true;
}

void VkWorldViewRenderer::push_shade_uniforms()
{
    if (m_vk == nullptr) return;
    VkProgram& w = m_vk->world;
    w.Set1f("u_fullbright",  g_renderer_settings.shade_fullbright);
    w.Set1f("u_ambient",     g_renderer_settings.shade_ambient);
    w.Set1f("u_shade_scale", g_renderer_settings.shade_scale);
    w.Set1f("u_shade_gamma", g_renderer_settings.shade_gamma);
    w.Set1i("u_lighting_mode", g_renderer_settings.lighting_mode);
    w.Set1i("u_darkness_mode", (dynamic_light_level > 0) ? 0 : g_renderer_settings.darkness_mode);
    w.Set1f("u_shade_max", (dynamic_light_level > 0) ? 1.6f : 1.0f);
    w.Set1f("u_fog_speed",   g_renderer_settings.fog_speed);
    w.Set1f("u_fog_density", g_renderer_settings.fog_density);
    w.Set1i("u_tile_filter", g_renderer_settings.tile_filter);
    m_tile_filter_applied = -1;
}

void VkWorldViewRenderer::RefreshFadeTableAndSettings()
{
    if (m_vk != nullptr)
    {
        VkImageObj* fade = vk()->TextureImage(m_fade_tex_handle);
        if (fade != nullptr)
            m_vk->core->UploadImage(*fade, 0, 0, 0, 256, 64, pixmap.fade_tables, 256, 1);
    }
    push_shade_uniforms();
}

/******************************************************************************/
/* shadows                                                                    */
/******************************************************************************/

bool VkWorldViewRenderer::init_shadow_shader()
{
    if (!m_vk->shadow.Create(m_vk->core, "shadow"))
        return false;
    VkVertexLayout l;
    l.stride = sizeof(ShadowVkVertex);
    l.attrs = {
        { "a_pos",    VK_FORMAT_R32G32_SFLOAT, 0,                 0 },
        { "a_uv",     VK_FORMAT_R32G32_SFLOAT, 2 * sizeof(float), 0 },
        { "a_layer",  VK_FORMAT_R32_SFLOAT,    4 * sizeof(float), 0 },
        { "a_z_ndc",  VK_FORMAT_R32_SFLOAT,    5 * sizeof(float), 0 },
        { "a_darken", VK_FORMAT_R32_SFLOAT,    6 * sizeof(float), 0 },
        { "a_soft",   VK_FORMAT_R32G32B32_SFLOAT, 7 * sizeof(float), 0 },
    };
    // the shader's own attribute names are matched; any it does not have are skipped
    m_vk->l_shadow = m_vk->shadow.AddLayout(l);
    m_shadow_shader_handle = 0x7F00000000000202ull;
    return true;
}

void VkWorldViewRenderer::draw_shadows_gpu()
{
    if (m_rt_shadow_cmds.empty() || m_vk == nullptr || !m_vk->shadow.Valid())
        return;
    std::vector<ShadowVkVertex>& sv = m_vk->shadow_verts;
    sv.clear();
    sv.reserve(m_rt_shadow_cmds.size() * 6);
    const float soft = shadow_softness();
    for (const auto& cmd : m_rt_shadow_cmds)
    {
        const int layer = resolve_atlas_layer(cmd.draw_idx, cmd.data, cmd.src_w, cmd.src_h);
        if (layer < 0)
            continue;
        float qx[4], qy[4], qu[4], qv[4];
        if (soft > 0.0f)
            soften_shadow_quad(cmd, soft, qx, qy, qu, qv);
        else
            for (int i = 0; i < 4; i++) { qx[i] = cmd.x[i]; qy[i] = cmd.y[i]; qu[i] = cmd.u[i]; qv[i] = cmd.v[i]; }
        const int tri[6] = { 0, 1, 2, 0, 2, 3 };
        for (int t : tri)
            sv.push_back({ qx[t], qy[t], qu[t], qv[t], (float)layer, cmd.z_ndc, cmd.darken, cmd.u[2], cmd.v[0], soft });
    }
    if (sv.empty())
        return;
    VkProgram& p = m_vk->shadow;
    p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
    p.SetTexture("u_sprite", vk()->TextureImage(m_kspr_sprite_array_handle));
    VkPipeState st;
    st.Blend(VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_SRC_COLOR);
    st.Depth(true, false, VK_COMPARE_OP_LESS_OR_EQUAL); // shadows test against tile depth, don't occlude each other
    st.layout_id = m_vk->l_shadow;
    if (!p.Bind(st))
        return;
    m_vk->core->BindVertices(sv.data(), sv.size() * sizeof(ShadowVkVertex));
    vkCmdDraw(m_vk->core->Cmd(), (uint32_t)sv.size(), 1, 0, 0);
}

/******************************************************************************/
/* keeper sprites                                                             */
/******************************************************************************/

static VkVertexLayout kspr_layout()
{
    // 6 vertices x (pos, local px, map, src, flip) = 11 floats each
    VkVertexLayout l;
    l.stride = 11 * sizeof(float);
    l.attrs = {
        { "a_pos",   VK_FORMAT_R32G32_SFLOAT,       0,                  0 },
        { "a_local", VK_FORMAT_R32G32_SFLOAT,       2 * sizeof(float),  0 },
        { "a_map",   VK_FORMAT_R32G32B32A32_SFLOAT, 4 * sizeof(float),  0 },
        { "a_src",   VK_FORMAT_R32G32_SFLOAT,       8 * sizeof(float),  0 },
        { "a_flip",  VK_FORMAT_R32_SFLOAT,          10 * sizeof(float), 0 },
    };
    return l;
}

bool VkWorldViewRenderer::init_keeper_sprite_shader()
{
    Impl& v = *m_vk;
    const VkVertexLayout kl = kspr_layout();
    struct { VkProgram* p; const char* name; uint8_t* layout; } progs[] = {
        { &v.kspr, "kspr", &v.l_kspr[0] }, { &v.kspr_glow, "kspr_glow", &v.l_kspr[1] },
        { &v.kspr_outline, "kspr_outline", &v.l_kspr[2] }, { &v.kspr_edge, "kspr_edge", &v.l_kspr[3] },
        { &v.kspr_array, "kspr_array", &v.l_karr[0] }, { &v.kspr_array_glow, "kspr_array_glow", &v.l_karr[1] },
        { &v.kspr_array_outline, "kspr_array_outline", &v.l_karr[2] }, { &v.kspr_array_edge, "kspr_array_edge", &v.l_karr[3] },
    };
    for (auto& e : progs)
    {
        if (!e.p->Create(v.core, e.name))
            return false;
        *e.layout = e.p->AddLayout(kl);
    }
    // the shared code tests these handles; here they only say the programs exist
    m_kspr_shader_handle            = 0x7F00000000000210ull;
    m_kspr_glow_shader_handle       = 0x7F00000000000211ull;
    m_kspr_outline_shader_handle    = 0x7F00000000000212ull;
    m_kspr_edge_shader_handle       = 0x7F00000000000213ull;
    m_kspr_atlas_shader_handle      = 0x7F00000000000214ull;
    m_kspr_atlas_glow_shader_handle = 0x7F00000000000215ull;
    m_kspr_atlas_outline_shader_handle = 0x7F00000000000216ull;
    m_kspr_atlas_edge_shader_handle = 0x7F00000000000217ull;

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
            return false;
    }
    // the sprite pages (Endless Keeper, 2026-12-03; as OpenGL's): a few at first, more as frames come in
    if (!make_first_kspr_pages((int32_t)v.core->props.limits.maxImageArrayLayers, "VkWorldViewRenderer"))
    {
        m_kspr_atlas_shader_handle = kInvalidGpuResource;
        m_kspr_atlas_glow_shader_handle = kInvalidGpuResource;
    }
    if (m_kspr_atlas_shader_handle != kInvalidGpuResource && m_kspr_clut_tex_handle == kInvalidGpuResource)
    {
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
        m_resource_mapper->ResolveTexture(m_kspr_clut_tex_handle);
        m_kspr_clut_used = 1;
    }
    if (m_kspr_sprite_array_handle != kInvalidGpuResource && !init_keeper_sprite_instancing())
        WARNLOG("VkWorldViewRenderer: sprite instancing unavailable, using the per-sprite path");
    return true;
}

bool VkWorldViewRenderer::init_keeper_sprite_instancing()
{
    Impl& v = *m_vk;
    if (!v.kspr_inst.Create(v.core, "kspr_inst"))
        return false;
    static_assert(sizeof(KsprInstance) == 76, "KsprInstance layout changed -- update attrib offsets");
    VkVertexLayout il;
    il.stride = 2 * sizeof(float);          // the unit quad
    il.instance_stride = sizeof(KsprInstance);
    il.attrs = {
        { "a_corner", VK_FORMAT_R32G32_SFLOAT,       0,  0 },
        { "a_rect",   VK_FORMAT_R32G32B32A32_SFLOAT, 0,  1 },
        { "a_src",    VK_FORMAT_R32G32_SFLOAT,       16, 1 },
        { "a_misc",   VK_FORMAT_R32G32B32A32_SFLOAT, 40, 1 },
        { "a_flags",  VK_FORMAT_R32_UINT,            56, 1 },
        { "a_map",    VK_FORMAT_R32G32B32A32_SFLOAT, 24, 1 },
        { "a_light",  VK_FORMAT_R32G32B32A32_SFLOAT, 60, 1 },
    };
    v.l_inst = v.kspr_inst.AddLayout(il);
    m_kspr_inst_shader_handle = 0x7F00000000000220ull;

    static_assert(sizeof(KsprOutlineInstance) == 68, "KsprOutlineInstance layout changed -- update attrib offsets");
    VkVertexLayout ol;
    ol.stride = 2 * sizeof(float);
    ol.instance_stride = sizeof(KsprOutlineInstance);
    ol.attrs = {
        { "a_corner", VK_FORMAT_R32G32_SFLOAT,       0,  0 },
        { "a_rect",   VK_FORMAT_R32G32B32A32_SFLOAT, 0,  1 },
        { "a_src",    VK_FORMAT_R32G32_SFLOAT,       16, 1 },
        { "a_lzf",    VK_FORMAT_R32G32B32_SFLOAT,    40, 1 },
        { "a_color",  VK_FORMAT_R32G32B32A32_SFLOAT, 52, 1 },
        { "a_map",    VK_FORMAT_R32G32B32A32_SFLOAT, 24, 1 },
    };
    if (v.kspr_inst_outline.Create(v.core, "kspr_inst_outline"))
    {
        v.l_inst_ol = v.kspr_inst_outline.AddLayout(ol);
        m_kspr_inst_outline_shader_handle = 0x7F00000000000221ull;
    }
    if (v.kspr_inst_edge.Create(v.core, "kspr_inst_edge"))
    {
        v.l_inst_edge = v.kspr_inst_edge.AddLayout(ol);
        m_kspr_inst_edge_shader_handle = 0x7F00000000000222ull;
    }
    SYNCLOG("VkWorldViewRenderer: instanced keeper-sprite path ready");
    return true;
}

// Uploads a decoded frame to its place in the sprite pages: before the frame's draws, or in draw order when its
// cells may have held another frame drawn earlier in this frame (the pages were cleared, or frames were dropped for
// room, in this pass).
static void upload_sprite_frame(VkCore& core, VkImageObj& pages, int32_t place, int src_w, int src_h, const uint8_t* pixels, bool inline_upload)
{
    const int32_t x = SpriteCells::PlaceX(place), y = SpriteCells::PlaceY(place), page = SpriteCells::PlacePage(place);
    if (inline_upload)
        core.UploadImageInline(pages, x, y, page, src_w, src_h, pixels, k_kspr_decode_dim * 2, 2);
    else
        core.UploadImage(pages, x, y, page, src_w, src_h, pixels, k_kspr_decode_dim * 2, 2);
}

bool VkWorldViewRenderer::copy_sprite_pages(GpuResourceHandle from, GpuResourceHandle to, int side, int pages)
{
    VkImageObj* src = vk()->TextureImage(from);
    VkImageObj* dst = vk()->TextureImage(to);
    return src && dst && m_vk->core->CopySampledLayers(*src, *dst, side, pages);
}

void VkWorldViewRenderer::execute_preload_atlas()
{
    // Endless Keeper (2026-12-03): frames are decoded into the sprite pages when first drawn
    if (m_vk == nullptr) return;
    ensure_clut_valid();
}

void VkWorldViewRenderer::ensure_clut_valid()
{
    if (m_vk == nullptr) return;
    VkImageObj* clut = vk()->TextureImage(m_kspr_clut_tex_handle);
    if (!clut) return;
    if (memcmp(m_rt_palette, m_kspr_clut_palette_snap, sizeof(m_rt_palette)) == 0) return;
    memcpy(m_kspr_clut_palette_snap, m_rt_palette, sizeof(m_rt_palette));
    uint8_t row[256 * 4];
    for (int i = 0; i < 256; i++) {
        row[i*4+0] = RendererPaletteChannel8(m_rt_palette[i*3+0]);
        row[i*4+1] = RendererPaletteChannel8(m_rt_palette[i*3+1]);
        row[i*4+2] = RendererPaletteChannel8(m_rt_palette[i*3+2]);
        row[i*4+3] = 255;
    }
    m_vk->core->UploadImage(*clut, 0, 0, 0, 256, 1, row, sizeof(row), 4);
    m_kspr_clut_remaps.clear();
    m_kspr_clut_used = 1;
}

int VkWorldViewRenderer::resolve_atlas_layer(int32_t sprite_id, const unsigned char* data, int src_w, int src_h,
                                             bool* darkens)
{
    if (darkens) *darkens = false;
    if (m_vk == nullptr) return -1;
    VkImageObj* arr = vk()->TextureImage(m_kspr_sprite_array_handle);
    VkImageObj* clut = vk()->TextureImage(m_kspr_clut_tex_handle);
    if (!arr || m_kspr_atlas_shader_handle == kInvalidGpuResource || !clut)
        return -1;
    if (sprite_id < 0)
        return -1;
    int32_t place = -1;
    bool sprite_darkens = false;
    if (!m_kspr_cells.Lookup(sprite_id, m_kspr_pass, place, sprite_darkens))
    {
        const uint8_t* pixels;
        {
            SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Decode);
            pixels = decode_sprite_frame(sprite_id, data, src_w, src_h, s_vk_kspr_decode_buf, vk_decode_keeper_rle);
            sprite_darkens = vk_decoded_sprite_darkens(pixels, src_w, src_h);
        }
        place = kspr_place_new(sprite_id, src_w, src_h, sprite_darkens);
        if (place < 0)
            return -1;
        SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Upload);
        if (m_kspr_cells.Profiling())
        {
            m_kspr_cells.Metrics().uploaded += (uint64_t)src_w * src_h * 2;
            if (m_vk->cleared_this_frame || m_kspr_cells.LastDropPass() == m_kspr_pass)
                ++m_kspr_cells.Metrics().inline_uploads;
        }
        upload_sprite_frame(*m_vk->core, *arr, place, src_w, src_h, pixels,
                            m_vk->cleared_this_frame || (m_kspr_cells.LastDropPass() == m_kspr_pass));
    }
    if (darkens) *darkens = sprite_darkens;
    return place;
}

float VkWorldViewRenderer::resolve_clut_v(const unsigned char* remap)
{
    float clut_v = 0.5f / (float)k_clut_rows;
    if (m_vk == nullptr) return clut_v;
    VkImageObj* clut = vk()->TextureImage(m_kspr_clut_tex_handle);
    if (!remap || !clut)
        return clut_v;
    for (size_t i = 0; i < m_kspr_clut_remaps.size(); ++i)
        if (memcmp(m_kspr_clut_remaps[i].data(), remap, 256) == 0)
            return (float(i + 1) + 0.5f) / (float)k_clut_rows;
    if (m_kspr_clut_used >= k_clut_rows)
        return clut_v;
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
    // a new row: nothing drawn earlier this frame reads it
    m_vk->core->UploadImage(*clut, 0, row_idx, 0, 256, 1, row_data, sizeof(row_data), 4);
    std::array<uint8_t, 256> remap_copy;
    memcpy(remap_copy.data(), remap, remap_copy.size());
    m_kspr_clut_remaps.push_back(remap_copy);
    return (float(row_idx) + 0.5f) / (float)k_clut_rows;
}

void VkWorldViewRenderer::flush_keeper_sprite_instances()
{
    if (m_kspr_instances.empty() && m_kspr_outline_instances.empty() && m_kspr_glow_instances.empty())
        return;
    SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Batch);
    if (m_kspr_cells.Profiling())
        m_kspr_cells.Metrics().instances += m_kspr_instances.size() + m_kspr_outline_instances.size() + m_kspr_glow_instances.size();
    if (m_vk == nullptr) return;
    Impl& v = *m_vk;
    VkCore& core = *v.core;
    static const float k_unit_quad[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
    VkImageObj* clut = vk()->TextureImage(m_kspr_clut_tex_handle);
    VkImageObj* arr = vk()->TextureImage(m_kspr_sprite_array_handle);
    // premultiplied alpha: one blend for normal sprites (rgb*a, a) and additive glow (rgb, 0); depth test, no write
    VkPipeState base;
    base.Blend(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    base.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;

    if (!m_kspr_outline_instances.empty())
    {
        const bool use_edge = (g_renderer_settings.creature_outline_mode == RENDERER_OUTLINE_EDGE);
        VkProgram& p = use_edge ? v.kspr_inst_edge : v.kspr_inst_outline;
        if (p.Valid())
        {
            p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
            p.SetTexture("u_sprite", arr);
            VkPipeState st = base;
            st.Depth(true, false, v.depth_off ? VK_COMPARE_OP_ALWAYS : VK_COMPARE_OP_GREATER);
            st.layout_id = use_edge ? v.l_inst_edge : v.l_inst_ol;
            if (p.Bind(st))
            {
                core.BindVertices(k_unit_quad, sizeof(k_unit_quad), 0);
                core.BindVertices(m_kspr_outline_instances.data(), m_kspr_outline_instances.size() * sizeof(KsprOutlineInstance), 1);
                vkCmdDraw(core.Cmd(), 4, (uint32_t)m_kspr_outline_instances.size(), 0, 0);
            }
        }
    }
    if (!m_kspr_instances.empty() && v.kspr_inst.Valid())
    {
        VkProgram& p = v.kspr_inst;
        p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
        float m9[9];
        mat3_from_xform(m_rt_palette_xform, m9);
        p.SetMat3(p.Uniform("u_palette_xform"), m9);
        p.Set1f("u_smooth", edge_smoothing_uniform());
        p.Set1f("u_srelief", sprite_relief_uniform());
        p.SetTexture("u_sprite", arr);
        p.SetTexture("u_clut", clut);
        size_t first = 0;
        for (const KsprInstanceRun& run : m_kspr_instance_runs)
        {
            VkPipeState st = base;
            st.Depth(true, false, v.depth_off ? VK_COMPARE_OP_ALWAYS : VK_COMPARE_OP_LESS_OR_EQUAL);
            if (run.darken)
                st.color_op = st.alpha_op = VK_BLEND_OP_REVERSE_SUBTRACT;
            st.layout_id = v.l_inst;
            if (p.Bind(st))
            {
                core.BindVertices(k_unit_quad, sizeof(k_unit_quad), 0);
                core.BindVertices(m_kspr_instances.data() + first, run.count * sizeof(KsprInstance), 1);
                vkCmdDraw(core.Cmd(), 4, (uint32_t)run.count, 0, 0);
            }
            first += run.count;
        }
    }
    // Endless Keeper (Intimidation, 2026-12-11): the coloured edges over the sprites, where the sprites show
    if (!m_kspr_glow_instances.empty() && v.kspr_inst_edge.Valid())
    {
        VkProgram& p = v.kspr_inst_edge;
        p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
        p.SetTexture("u_sprite", arr);
        VkPipeState st = base;
        st.Depth(true, false, v.depth_off ? VK_COMPARE_OP_ALWAYS : VK_COMPARE_OP_LESS_OR_EQUAL);
        st.layout_id = v.l_inst_edge;
        if (p.Bind(st))
        {
            core.BindVertices(k_unit_quad, sizeof(k_unit_quad), 0);
            core.BindVertices(m_kspr_glow_instances.data(), m_kspr_glow_instances.size() * sizeof(KsprOutlineInstance), 1);
            vkCmdDraw(core.Cmd(), 4, (uint32_t)m_kspr_glow_instances.size(), 0, 0);
        }
    }
    m_kspr_instances.clear();
    m_kspr_instance_runs.clear();
    m_kspr_outline_instances.clear();
    m_kspr_glow_instances.clear();
}

int VkWorldViewRenderer::render_keepersprite_gpu(const IRWorldKeeperSpriteCmd& cmd)
{
    if (m_vk == nullptr) return 1;
    Impl& v = *m_vk;
    VkCore& core = *v.core;
    const unsigned char* data = cmd.data;
    const int src_w = cmd.src_w;
    const int src_h = cmd.src_h;
    int32_t content_h = cmd.content_h;
    const unsigned int draw_flags = cmd.draw_flags;
    const unsigned char* remap = cmd.remap_enabled ? cmd.remap_table : nullptr;
    const float z_ndc = cmd.z_ndc;
    VkImageObj* sprite_tex = vk()->TextureImage(m_kspr_sprite_tex_handle);
    VkImageObj* arr = vk()->TextureImage(m_kspr_sprite_array_handle);
    VkImageObj* clut = vk()->TextureImage(m_kspr_clut_tex_handle);
    VkImageObj* pal = vk()->TextureImage(m_palette_tex_handle);
    if (!sprite_tex || !pal)
        return 1;
    if (src_w <= 0 || src_h <= 0 || src_w > k_kspr_decode_dim || src_h > k_kspr_decode_dim)
        return 1;
    if (cmd.dst_w <= 0 || cmd.dst_h <= 0) return 1;
    if (content_h <= 0 || content_h > src_h) content_h = src_h;

    const bool additive = (draw_flags & Lb_SPRITE_ALPHA_ADDITIVE) != 0;
    const bool use_remap = remap && (draw_flags & Lb_SPRITE_REMAP) && !additive;
    const int atlas_layer = resolve_atlas_layer(cmd.sprite_id, data, src_w, src_h);
    float clut_v = 0.5f / (float)k_clut_rows;
    if (atlas_layer >= 0 && use_remap && clut)
        clut_v = resolve_clut_v(remap);

    const float vx0 = (float)cmd.dst_x, vy0 = (float)cmd.dst_y;
    const float vw  = (float)cmd.dst_w, vh  = (float)cmd.dst_h;
    const float mpx = (float)cmd.phase_x, mpy = (float)cmd.phase_y;
    const float msx = (float)cmd.step_x,  msy = (float)cmd.step_y;
    const float sw  = (float)src_w, sh = (float)content_h;
    const float flip = (draw_flags & Lb_SPRITE_FLIP_HORIZ) ? 1.0f : 0.0f;
    const float sv[6][11] = {
        { vx0,      vy0,      0.0f, 0.0f, mpx, mpy, msx, msy, sw, sh, flip },
        { vx0 + vw, vy0,      vw,   0.0f, mpx, mpy, msx, msy, sw, sh, flip },
        { vx0 + vw, vy0 + vh, vw,   vh,   mpx, mpy, msx, msy, sw, sh, flip },
        { vx0,      vy0,      0.0f, 0.0f, mpx, mpy, msx, msy, sw, sh, flip },
        { vx0 + vw, vy0 + vh, vw,   vh,   mpx, mpy, msx, msy, sw, sh, flip },
        { vx0,      vy0 + vh, 0.0f, vh,   mpx, mpy, msx, msy, sw, sh, flip },
    };
    const float alpha = draw_flags_source_weight(draw_flags);
    float m9[9];
    mat3_from_xform(m_rt_palette_xform, m9);
    auto draw6 = [&](VkProgram& p, const VkPipeState& st) {
        if (!p.Bind(st)) return;
        core.BindVertices(sv, sizeof(sv));
        vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
    };
    auto decode_upload = [&]() {
        SpriteCells::Timer timing(m_kspr_cells, SpriteCells::Fallback);
        vk_decode_keeper_rle(s_vk_kspr_decode_buf, data, src_w, src_h);
        if (use_remap)
            for (int y = 0; y < src_h; ++y) {
                uint8_t* row = s_vk_kspr_decode_buf + y * k_kspr_decode_dim * 2;
                for (int x = 0; x < src_w; ++x)
                    if (row[x * 2 + 1] != 0) row[x * 2] = remap[row[x * 2]];
            }
        // one reusable texture, overwritten per sprite: in draw order
        core.UploadImageInline(*sprite_tex, 0, 0, 0, src_w, src_h, s_vk_kspr_decode_buf, k_kspr_decode_dim * 2, 2);
    };

    bool uploaded = false;
    const bool wants_outline = cmd.wants_outline != 0;
    if (g_renderer_settings.creature_outline_mode != RENDERER_OUTLINE_NONE && !additive && wants_outline)
    {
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
        const float oc_a = g_renderer_settings.creature_outline_alpha;
        const float outline_z = z_ndc + 0.002f;
        const bool use_edge = (g_renderer_settings.creature_outline_mode == RENDERER_OUTLINE_EDGE);
        VkPipeState st;
        st.Blend(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
        st.Depth(true, false, VK_COMPARE_OP_GREATER);
        if (atlas_layer >= 0)
        {
            VkProgram& p = use_edge ? v.kspr_array_edge : v.kspr_array_outline;
            p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
            p.Set1f("u_z_ndc", outline_z);
            p.Set1f("u_layer", (float)atlas_layer);
            p.Set4f(p.Uniform("u_outline_color"), oc_r, oc_g, oc_b, oc_a);
            p.SetTexture("u_sprite", arr);
            st.layout_id = use_edge ? v.l_karr[3] : v.l_karr[2];
            draw6(p, st);
        }
        else
        {
            VkProgram& p = use_edge ? v.kspr_edge : v.kspr_outline;
            decode_upload();
            uploaded = true;
            p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
            p.Set1f("u_z_ndc", outline_z);
            p.Set4f(p.Uniform("u_outline_color"), oc_r, oc_g, oc_b, oc_a);
            p.SetTexture("u_sprite", sprite_tex);
            st.layout_id = use_edge ? v.l_kspr[3] : v.l_kspr[2];
            draw6(p, st);
        }
    }

    VkPipeState st;
    st.Depth(true, false, VK_COMPARE_OP_LESS_OR_EQUAL);
    if (atlas_layer >= 0)
    {
        if (additive)
        {
            VkProgram& p = v.kspr_array_glow;
            p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
            p.Set1f("u_z_ndc", z_ndc);
            p.Set1f("u_layer", (float)atlas_layer);
            p.SetMat3(p.Uniform("u_palette_xform"), m9);
            p.Set1i("u_darken", 0);
            p.SetTexture("u_sprite", arr);
            st.Blend(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE);
            st.layout_id = v.l_karr[1];
            draw6(p, st);
            p.Set1i("u_darken", 1);
            VkPipeState sd = st;
            sd.color_op = sd.alpha_op = VK_BLEND_OP_REVERSE_SUBTRACT;
            draw6(p, sd);
        }
        else
        {
            VkProgram& p = v.kspr_array;
            p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
            p.Set1f("u_alpha", alpha);
            p.Set1f("u_z_ndc", z_ndc);
            p.Set1f("u_layer", (float)atlas_layer);
            p.Set1f("u_clut_v", clut_v);
            p.Set1f("u_smooth", edge_smoothing_uniform());
            p.Set1f("u_srelief", sprite_relief_uniform());
            p.Set4f(p.Uniform("u_slight"), cmd.light[0], cmd.light[1], cmd.light[2], cmd.light[3]);
            p.SetTexture("u_clut", clut);
            p.SetTexture("u_sprite", arr);
            st.Blend(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
            st.layout_id = v.l_karr[0];
            draw6(p, st);
        }
        return 1;
    }
    if (!uploaded)
        decode_upload();
    if (additive)
    {
        VkProgram& p = v.kspr_glow;
        p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
        p.Set1f("u_z_ndc", z_ndc);
        p.SetMat3(p.Uniform("u_palette_xform"), m9);
        p.Set1i("u_darken", 0);
        p.SetTexture("u_sprite", sprite_tex);
        st.Blend(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE);
        st.layout_id = v.l_kspr[1];
        draw6(p, st);
        p.Set1i("u_darken", 1);
        VkPipeState sd = st;
        sd.color_op = sd.alpha_op = VK_BLEND_OP_REVERSE_SUBTRACT;
        draw6(p, sd);
    }
    else
    {
        VkProgram& p = v.kspr;
        p.Set2f("u_viewport", (float)m_draw_screen_w, (float)m_draw_screen_h);
        p.Set1f("u_alpha", alpha);
        p.Set1f("u_smooth", edge_smoothing_uniform());
        p.Set1f("u_srelief", sprite_relief_uniform());
        p.Set4f(p.Uniform("u_slight"), cmd.light[0], cmd.light[1], cmd.light[2], cmd.light[3]);
        p.Set1f("u_z_ndc", z_ndc);
        p.SetTexture("u_palette", pal);
        p.SetTexture("u_sprite", sprite_tex);
        st.Blend(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
        st.layout_id = v.l_kspr[0];
        draw6(p, st);
    }
    return 1;
}

void VkWorldViewRenderer::DrawCursorKeeperSprites()
{
    if (m_vk == nullptr)
        return;
    if (!m_rt_cursor_meshes.empty())
    {
        m_vk->core->SetViewport(0.0f, 0.0f, (float)m_full_screen_w, (float)m_full_screen_h);
        draw_cursor_meshes();
    }
    if (m_rt_cursor_kspr_ir.empty())
        return;
    ensure_clut_valid();
    const int saved_draw_w = m_draw_screen_w;
    const int saved_draw_h = m_draw_screen_h;
    const float saved_z    = m_current_sprite_z;
    m_draw_screen_w    = m_full_screen_w;
    m_draw_screen_h    = m_full_screen_h;
    m_current_sprite_z = -1.0f;
    m_vk->core->SetViewport(0.0f, 0.0f, (float)m_full_screen_w, (float)m_full_screen_h);
    // OpenGL draws these with the depth test off (both the outline and the sprite pass): depth_off below
    for (const IRWorldKeeperSpriteCmd& cmd : m_rt_cursor_kspr_ir)
        append_keeper_sprite_instance(cmd);
    m_vk->depth_off = true;
    flush_keeper_sprite_instances();
    m_vk->depth_off = false;
    m_draw_screen_w    = saved_draw_w;
    m_draw_screen_h    = saved_draw_h;
    m_current_sprite_z = saved_z;
}

/******************************************************************************/
/* the world pass                                                             */
/******************************************************************************/

void VkWorldViewRenderer::gpu_execute_passes(int vp_x, int vp_y_gl, int screen_w, int screen_h,
                                             const std::vector<WorldVertex>& tile_verts)
{
    KFX_ZONE_COLOR("VkWorldViewRenderer::gpu_execute_passes", KFX_COLOR_RENDER_GPU);
    if (m_vk == nullptr) return;
    Impl& v = *m_vk;
    VkCore& core = *v.core;
    v.cleared_this_frame = false;
    m_draw_screen_w = screen_w;
    m_draw_screen_h = screen_h;
    kspr_pages_before_pass();   // (Endless Keeper: the sprite pages)
    ensure_clut_valid();

    VkImageObj* lightmap = vk()->TextureImage(m_lightmap_tex_handle);
    if (!lightmap) return;
    {
        int cx = vp_x, cy = vp_y_gl, cw = screen_w, ch = screen_h;
        ek_scale_rect(m_rs_x, m_rs_y, cx, cy, cw, ch); // (supersampling)
        core.SetViewport((float)cx, (float)cy, (float)cw, (float)ch);
    }
    // the lightmap snapshot (taken in FlipBuffers on the game thread)
    core.UploadImage(*lightmap, 0, 0, 0, k_lightmap_w, k_lightmap_h, m_rt_lightmap, k_lightmap_w * 2, 2);

    VkProgram& w = v.world;
    w.SetTexture("u_lightmap", lightmap);
    VkImageObj* crust = (m_fracture_handle != kInvalidGpuResource) ? vk()->TextureImage(m_fracture_handle) : nullptr;
    w.SetTexture("u_crust",crust,core.GetSampler(true,false));
    w.Set4f(w.Uniform("u_break"),m_rt_fracture[0],m_rt_fracture[1],m_rt_fracture[2],m_rt_fracture[3]);
    w.SetTexture("u_fade_table", vk()->TextureImage(m_fade_tex_handle));
    w.SetTexture("u_palette", vk()->TextureImage(m_palette_tex_handle));
    // One allocation per view. Both ring slices and overflow buffers live until
    // this frame slot retires. A pass restart only needs to rebind the slice.
    VkRingSlice tiles;
    bool tiles_bound = false;
    for (const auto& cmd : m_rt_draw_cmds)
    {
        if (cmd.type == DrawCmd::CMD_TILES)
        {
            if (cmd.vert_count <= 0 || (size_t)(cmd.vert_start + cmd.vert_count) > tile_verts.size())
                continue;
            VkImageObj* atlas_img = (m_atlas && m_atlas->IsInitialized()) ? vk()->TextureImage(m_atlas->GetAtlasTextureArray()) : nullptr;
            w.Set1f("u_missing_tile", atlas_img == nullptr ? 1.0f : 0.0f);
            w.Set1f("u_heat_mask", m_rt_heat_mask ? 1.0f : 0.0f);
            // the filter OpenGL sets on the atlas texture is the sampler here
            w.SetTexture("u_tile_atlas", atlas_img,
                         core.GetSampler(g_renderer_settings.tile_filter == RENDERER_FILTER_LINEAR, false));
            {
                /* Endless Keeper (RELIEF): the heights; the atlas stands in when off (the shader leaves it) */
                VkImageObj* depth_img = (m_atlas && m_atlas->IsInitialized() &&
                                         (m_atlas->GetDepthTextureArray() != kInvalidGpuResource))
                    ? vk()->TextureImage(m_atlas->GetDepthTextureArray()) : nullptr;
                w.SetTexture("u_tile_depth", (depth_img != nullptr) ? depth_img : atlas_img,
                             core.GetSampler(false, false));
                w.Set1f("u_relief", (depth_img != nullptr) ? relief_strength() : 0.0f);
                w.Set1f("u_water", water_strength());
                w.Set3f(w.Uniform("u_water_mx"), m_rt_water_map[1], m_rt_water_map[2], m_rt_water_map[3]);
                w.Set3f(w.Uniform("u_water_my"), m_rt_water_map[4], m_rt_water_map[5], m_rt_water_map[6]);
                w.Set3f(w.Uniform("u_water_mz"), m_rt_water_map[7], m_rt_water_map[8], m_rt_water_map[9]);
                w.Set1f("u_water_mapped", m_rt_water_map[0]);
                w.Set1f("u_lava", (float)lava_shader_level);
                {
                    /* WATER_SHADER: the water's textures (the atlas stands in when there are none; the shader leaves it) */
                    VkImageObj* water_img = (m_water_tex_handle != kInvalidGpuResource)
                        ? vk()->TextureImage(m_water_tex_handle) : nullptr;
                    w.SetTexture("u_water_tex", (water_img != nullptr) ? water_img : atlas_img, core.GetSampler(true, true));
                    w.Set1f("u_water_shader", ((water_shader_level > 0) && (water_img != nullptr)) ? (float)water_shader_level : 0.0f);
                    {
                        /* WATER_SHADER: the marks in the water below */
                        static const char* const wm_names[8] = {"u_wm0", "u_wm1", "u_wm2", "u_wm3", "u_wm4", "u_wm5", "u_wm6", "u_wm7"};
                        w.Set1f("u_wm_n", m_rt_water_marks[0]);
                        for (int i = 0; i < 8; i++)
                            w.Set4f(w.Uniform(wm_names[i]), m_rt_water_marks[1 + 4 * i], m_rt_water_marks[2 + 4 * i],
                                    m_rt_water_marks[3 + 4 * i], m_rt_water_marks[4 + 4 * i]);
                    }
                    /* ICE_SHADER: the ice's textures (the atlas stands in when there are none; the shader leaves it) */
                    VkImageObj* ice_img = (m_ice_tex_handle != kInvalidGpuResource)
                        ? vk()->TextureImage(m_ice_tex_handle) : nullptr;
                    w.SetTexture("u_ice_tex", (ice_img != nullptr) ? ice_img : atlas_img, core.GetSampler(true, true));
                    w.Set1f("u_ice", ((ice_shader_level > 0) && (ice_img != nullptr)) ? 1.0f : 0.0f);
                    /* ICE_SHADER edges: the ice and snow slabs round the camera */
                    VkImageObj* gm_img = (m_gmask_handle != kInvalidGpuResource) ? vk()->TextureImage(m_gmask_handle) : nullptr;
                    w.SetTexture("u_ground_mask", (gm_img != nullptr) ? gm_img : atlas_img, core.GetSampler(true, true));
                    w.Set4f(w.Uniform("u_ground"), ((gm_img != nullptr) && (m_rt_water_map[10] > 0.5f)) ? 1.0f : 0.0f,
                            m_rt_water_map[11], m_rt_water_map[12], m_rt_water_map[15]);
                    w.Set2f(w.Uniform("u_snow_src"), m_rt_water_map[13], m_rt_water_map[14]);
                    w.Set2f(w.Uniform("u_world_origin"), m_rt_depth_origin[0], m_rt_depth_origin[1]);
                }
                w.Set4f(w.Uniform("u_lava_ph0"), m_rt_lava_ph[0], m_rt_lava_ph[1], m_rt_lava_ph[2], m_rt_lava_ph[3]);
                w.Set4f(w.Uniform("u_lava_ph1"), m_rt_lava_ph[4], m_rt_lava_ph[5], m_rt_lava_ph[6], m_rt_lava_ph[7]);
                w.Set1f("u_time", m_rt_time);
            }
            m_tile_filter_applied = g_renderer_settings.tile_filter;
            // Terrain writes in painter order. The following sculpture tests those depths.
            VkPipeState st;
            st.Depth(true, true, cmd.depth_test ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_ALWAYS);
            st.layout_id = v.l_world;
            if (!w.Bind(st))
                continue;
            if (!tiles_bound)
            {
                // the frame's vertices once, then every batch draws a range of them
                if (!tiles.ptr)
                {
                    tiles = core.UploadTerrain(tile_verts.data(), tile_verts.size() * sizeof(WorldVertex));
                    if (!tiles.ptr)
                        return;
                }
                vkCmdBindVertexBuffers(core.Cmd(), 0, 1, &tiles.buffer, &tiles.offset);
                tiles_bound = true;
            }
            vkCmdDraw(core.Cmd(), (uint32_t)cmd.vert_count, 1, (uint32_t)cmd.vert_start, 0);
        }
        else if (cmd.type == DrawCmd::CMD_PRELOAD_KSPR_ATLAS)
        {
            execute_preload_atlas();
            tiles_bound = false; // an inline upload may have restarted the pass (vertex bindings are kept, but be safe)
        }
        else if (cmd.type == DrawCmd::CMD_CLEAR_KSPR_ATLAS)
        {
            execute_clear_atlas();
            v.cleared_this_frame = true;
        }
        else if (cmd.type == DrawCmd::CMD_UPDATE_ANIMATED_TILES)
        {
            if (m_atlas)
                m_atlas->UpdateAnimatedTiles();
        }
    }

    apply_depth_with_tiles(vp_x, vp_y_gl, screen_w, screen_h, tile_verts, tiles);   /* (depth effects: after the tiles, before shadows and sprites) */
    draw_shadows_gpu();
    draw_meshes(); /* (Endless Keeper: creature models, before the sprites, which don't write depth) */

    bool any_sprites = false;
    for (const auto& cmd : m_rt_draw_cmds)
        if (cmd.type == DrawCmd::CMD_IR_KEEPER_SPRITES) { any_sprites = true; break; }
    if (any_sprites)
    {
        // scissor to the world viewport: sprites must not bleed into the sidebar
        {
            int cx = vp_x, cy = vp_y_gl, cw = screen_w, ch = screen_h;
            ek_scale_rect(m_rs_x, m_rs_y, cx, cy, cw, ch); // (supersampling)
            core.SetScissor(cx, cy, cw, ch);
        }
        core.SetScissorEnabled(true);
        auto sort_range = [&](const DrawCmd& cmd) -> const std::vector<int>& {
            m_kspr_sorted_idx.clear();
            const int end = cmd.sprite_ir_start + cmd.sprite_ir_count;
            for (int i = cmd.sprite_ir_start; i < end; ++i)
                m_kspr_sorted_idx.push_back(i);
            std::stable_sort(m_kspr_sorted_idx.begin(), m_kspr_sorted_idx.end(),
                             [this](int a, int b) {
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
        core.SetScissorEnabled(false);
    }
    {
        int cx = vp_x, cy = vp_y_gl, cw = screen_w, ch = screen_h;
        ek_scale_rect(m_rs_x, m_rs_y, cx, cy, cw, ch);
        core.SetViewport((float)cx, (float)cy, (float)cw, (float)ch);
    }
    draw_particles(); /* (Endless Keeper) */
    core.SetViewport(0.0f, 0.0f, (float)m_full_screen_w * m_rs_x, (float)m_full_screen_h * m_rs_y);
    m_rt_draw_cmds.clear();
    m_rt_kspr_ir.clear();
    m_rt_shadow_cmds.clear();
    m_cmd_vert_start = 0;
}

/******************************************************************************/
/* possession lens                                                            */
/******************************************************************************/

bool VkWorldViewRenderer::init_lens_shaders()
{
    Impl& v = *m_vk;
    VkVertexLayout l;
    l.stride = 4 * sizeof(float);
    l.attrs = {
        { "a_pos", VK_FORMAT_R32G32_SFLOAT, 0,                 0 },
        { "a_uv",  VK_FORMAT_R32G32_SFLOAT, 2 * sizeof(float), 0 },
    };
    bool any_ok = false;
    VkProgram* progs[4] = { &v.lens_mist, &v.lens_remap, &v.lens_overlay, &v.lens_copy };
    const char* names[4] = { "lens_mist", "lens_remap", "lens_overlay", "lens_copy" };
    GpuResourceHandle* handles[4] = { &m_lens_shader_mist_handle, &m_lens_shader_remap_handle,
                                      &m_lens_shader_overlay_handle, &m_lens_shader_copy_handle };
    for (int i = 0; i < 4; i++)
    {
        if (progs[i]->Create(v.core, names[i]))
        {
            v.l_lens[i] = progs[i]->AddLayout(l);
            *handles[i] = 0x7F00000000000230ull + (GpuResourceHandle)i;
            any_ok = true;
        }
        else
            WARNLOG("VkWorldViewRenderer: lens pipeline '%s' unavailable", names[i]);
    }
    return any_ok;
}

void VkWorldViewRenderer::upload_lens_textures_if_dirty()
{
    if (m_vk == nullptr) return;
    VkCore& core = *m_vk->core;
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
            VkImageObj* img = vk()->TextureImage(m_lens_mist_tex_handle);
            if (img)
            {
                core.UploadImage(*img, 0, 0, 0, 256, 256, m_rt_lens_cmd.mist_pixels.data(), 256, 1);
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
            VkImageObj* img = vk()->TextureImage(m_lens_remap_tex_handle);
            if (img)
            {
                core.UploadImage(*img, 0, 0, 0, m_rt_lens_cmd.remap_w, m_rt_lens_cmd.remap_h,
                                 m_rt_lens_cmd.remap_pixels.data(), (uint32_t)m_rt_lens_cmd.remap_w * 4, 4);
                m_lens_remap_uploaded_version = m_rt_lens_cmd.remap_version;
            }
        }
        break;
    case LensPixelEffectType::Overlay:
        if (m_rt_lens_cmd.overlay_w <= 0 || m_rt_lens_cmd.overlay_h <= 0 ||
            (size_t)(m_rt_lens_cmd.overlay_w * m_rt_lens_cmd.overlay_h) != m_rt_lens_cmd.overlay_pixels.size())
            break;
        if (m_rt_lens_cmd.overlay_version != m_lens_overlay_uploaded_version)
        {
            VkImageObj* img = vk()->TextureImage(m_lens_overlay_tex_handle);
            if (img)
            {
                core.UploadImage(*img, 0, 0, 0, m_rt_lens_cmd.overlay_w, m_rt_lens_cmd.overlay_h,
                                 m_rt_lens_cmd.overlay_pixels.data(), (uint32_t)m_rt_lens_cmd.overlay_w, 1);
                m_lens_overlay_uploaded_version = m_rt_lens_cmd.overlay_version;
            }
        }
        break;
    default:
        break;
    }
}

/******************************************************************************/
/* Endless Keeper: supersampling and anti-aliasing of the 3D view (2026-12-02) */
/******************************************************************************/

static const float k_post_quad[] = {
    -1.0f, -1.0f,  0.0f, 0.0f,
     1.0f, -1.0f,  1.0f, 0.0f,
     1.0f,  1.0f,  1.0f, 1.0f,
    -1.0f, -1.0f,  0.0f, 0.0f,
     1.0f,  1.0f,  1.0f, 1.0f,
    -1.0f,  1.0f,  0.0f, 1.0f,
};

bool VkWorldViewRenderer::init_post_shaders()
{
    Impl& v = *m_vk;
    VkVertexLayout l;
    l.stride = 4 * sizeof(float);
    l.attrs = {
        { "a_pos", VK_FORMAT_R32G32_SFLOAT, 0,                 0 },
        { "a_uv",  VK_FORMAT_R32G32_SFLOAT, 2 * sizeof(float), 0 },
    };
    bool ok = true;
    if (v.post_down.Create(v.core, "post_downsample"))
    {
        v.l_post_down = v.post_down.AddLayout(l);
        m_post_down_handle = 0x7F00000000000240ull; // (ResolveShaderId: available)
    }
    else
        ok = false;
    if (v.post_fxaa.Create(v.core, "post_fxaa"))
    {
        v.l_post_fxaa = v.post_fxaa.AddLayout(l);
        m_post_fxaa_handle = 0x7F00000000000241ull;
    }
    else
        ok = false;
    if (v.bloom_down.Create(v.core, "post_bloom_down") && v.bloom_up.Create(v.core, "post_bloom_up") &&
        v.bloom_comp.Create(v.core, "post_bloom_comp"))
    {
        v.l_bloom_down = v.bloom_down.AddLayout(l);
        v.l_bloom_up = v.bloom_up.AddLayout(l);
        v.l_bloom_comp = v.bloom_comp.AddLayout(l);
    }
    else
        ok = false;
    if (v.grade.Create(v.core, "post_grade"))
        v.l_grade = v.grade.AddLayout(l);
    else
        ok = false;
    if (v.fog.Create(v.core, "post_fog"))
        v.l_fog = v.fog.AddLayout(l);
    else
        ok = false;
    if (v.vfog.Create(v.core, "post_vfog") && v.vfog_comp.Create(v.core, "post_vfog_comp"))
    {
        v.l_vfog = v.vfog.AddLayout(l);
        v.l_vfog_comp = v.vfog_comp.AddLayout(l);
    }
    else
        WARNLOG("VkWorldViewRenderer: volumetric fog programs unavailable -- VOLUMETRIC_FOG stays off");   /* (optional) */
    if (v.heat.Create(v.core, "post_heat"))
        v.l_heat = v.heat.AddLayout(l);
    else
        ok = false;
    if (v.dfx.Create(v.core, "post_dfx"))
        v.l_dfx = v.dfx.AddLayout(l);
    else
        ok = false;
    if (v.gbuf.Create(v.core, "world_gbuf"))
        v.l_gbuf = v.gbuf.AddLayout(world_layout());
    else
        ok = false;
    if (v.particle.Create(v.core, "particle"))
    {
        VkVertexLayout pl;
        pl.stride = 10 * sizeof(float);
        pl.attrs = {
            { "a_pos",   VK_FORMAT_R32G32B32_SFLOAT,    0,                 0 },
            { "a_uv",    VK_FORMAT_R32G32_SFLOAT,       3 * sizeof(float), 0 },
            { "a_color", VK_FORMAT_R32G32B32A32_SFLOAT, 5 * sizeof(float), 0 },
            { "a_add",   VK_FORMAT_R32_SFLOAT,          9 * sizeof(float), 0 },
        };
        v.l_particle = v.particle.AddLayout(pl);
        /* creature models: optional, creatures stay sprites without it */
        if (v.mesh.Create(v.core, "creature_mesh"))
        {
            VkVertexLayout ml;
            ml.stride = 40;
            ml.attrs = {
                { "a_pos",     VK_FORMAT_R32G32B32_SFLOAT, 0,  0 },
                { "a_nrm",     VK_FORMAT_R32G32B32_SFLOAT, 12, 0 },
                { "a_uv",      VK_FORMAT_R32G32_SFLOAT,    24, 0 },
                { "a_joints",  VK_FORMAT_R8G8B8A8_UNORM,   32, 0 },
                { "a_weights", VK_FORMAT_R8G8B8A8_UNORM,   36, 0 },
            };
            v.l_mesh = v.mesh.AddLayout(ml);
            m_mesh_ok = true;
        }
        else
            WARNLOG("VkWorldViewRenderer: creature model pipeline unavailable -- creatures stay sprites");
        if (v.dyn_light.Create(v.core, "dyn_light"))
            v.l_dyn_light = v.dyn_light.AddLayout(pl);
        else
            ok = false;
    }
    else
        ok = false;
    if (v.post_light.Create(v.core, "post_light"))
        v.l_post_light = v.post_light.AddLayout(l);
    else
        ok = false;
    return ok;
}

bool VkWorldViewRenderer::BeginSupersample(const float* clear_rgba)
{
    m_rs_x = m_rs_y = 1.0f;
    if ((m_vk == nullptr) || (m_rt_ss_w <= 0) || (m_rt_ss_h <= 0) || !HasWorldThisFrameRT() ||
        (m_full_screen_w <= 0) || (m_full_screen_h <= 0) || !m_vk->post_down.Valid())
        return false;
    VkImageObj* color = vk()->TargetColor(m_ss_rt_handle);
    VkImageObj* depth = vk()->TargetDepth(m_ss_rt_handle);
    if ((color == nullptr) || (depth == nullptr) || (color->width != m_rt_ss_w) || (color->height != m_rt_ss_h))
        return false;
    VkCore& core = *m_vk->core;
    core.SetScissorEnabled(false);
    core.BeginPass(color, depth, clear_rgba, true);
    core.SetViewport(0.0f, 0.0f, (float)m_rt_ss_w, (float)m_rt_ss_h);
    m_rs_x = (float)m_rt_ss_w / (float)m_full_screen_w;
    m_rs_y = (float)m_rt_ss_h / (float)m_full_screen_h;
    return true;
}

void VkWorldViewRenderer::ResolveSupersample()
{
    m_rs_x = m_rs_y = 1.0f;
    if (m_vk == nullptr) return;
    RenderCostScope measure(RcScale);
    VkCore& core = *m_vk->core;
    vk()->BindScreen();
    core.SetViewport(0.0f, 0.0f, (float)m_full_screen_w, (float)m_full_screen_h);
    core.SetScissorEnabled(false);
    VkImageObj* scene = vk()->TargetColor(m_ss_rt_handle);
    if ((scene == nullptr) || !m_vk->post_down.Valid())
        return;
    VkProgram& p = m_vk->post_down;
    p.SetTexture("u_scene", scene);
    p.Set2f("u_dst_size", (float)m_full_screen_w, (float)m_full_screen_h);
    p.Set2f("u_scale", (float)scene->width / (float)m_full_screen_w, (float)scene->height / (float)m_full_screen_h);
    VkPipeState st;
    st.layout_id = m_vk->l_post_down;
    if (!p.Bind(st)) return;
    core.BindVertices(k_post_quad, sizeof(k_post_quad));
    vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
}

void VkWorldViewRenderer::ApplyBloom()
{
    if ((m_vk == nullptr) || (m_rt_bloom <= 0) || !m_vk->bloom_down.Valid() || !m_vk->bloom_up.Valid() ||
        !m_vk->bloom_comp.Valid() || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcBloom);
    VkCore& core = *m_vk->core;
    VkImageObj* copy = vk()->TargetColor(m_fxaa_rt_handle);
    VkImageObj* screen = vk()->ScreenColor();
    if ((copy == nullptr) || (screen == nullptr) || (copy->width != m_full_screen_w) || (copy->height != m_full_screen_h))
        return;
    VkImageObj* dn[k_bloom_levels];
    VkImageObj* up[k_bloom_levels - 1];
    for (int k = 0; k < k_bloom_levels; k++)
    {
        dn[k] = vk()->TargetColor(m_bloom_down[k]);
        if (dn[k] == nullptr)
            return;
        if (k < k_bloom_levels - 1)
        {
            up[k] = vk()->TargetColor(m_bloom_up[k]);
            if (up[k] == nullptr)
                return;
        }
    }
    /* the picture so far copied out */
    core.CopyImage(*screen, *copy, m_full_screen_w, m_full_screen_h);
    core.SetScissorEnabled(false);
    auto pass = [&](VkProgram& p, uint8_t layout, VkImageObj* dst) {
        if (dst != nullptr)
            core.BeginPass(dst, nullptr, nullptr, false);
        else
            vk()->BindScreen();
        const int w = (dst != nullptr) ? dst->width : m_full_screen_w, h = (dst != nullptr) ? dst->height : m_full_screen_h;
        core.SetViewport(0.0f, 0.0f, (float)w, (float)h);
        p.Set2f("u_dst_size", (float)w, (float)h);
        VkPipeState st;
        st.layout_id = layout;
        if (!p.Bind(st)) return;
        core.BindVertices(k_post_quad, sizeof(k_post_quad));
        vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
    };
    /* down: the bright parts, then smaller and smaller */
    for (int k = 0; k < k_bloom_levels; k++)
    {
        VkProgram& p = m_vk->bloom_down;
        p.SetTexture("u_src", (k == 0) ? copy : dn[k - 1]);
        p.Set1f("u_threshold", (k == 0) ? 0.62f : -1.0f);
        pass(p, m_vk->l_bloom_down, dn[k]);
    }
    /* up: each level gets the smaller ones spread over it */
    for (int k = k_bloom_levels - 2; k >= 0; k--)
    {
        VkProgram& p = m_vk->bloom_up;
        p.SetTexture("u_low", (k == k_bloom_levels - 2) ? dn[k + 1] : up[k + 1]);
        p.SetTexture("u_cur", dn[k]);
        pass(p, m_vk->l_bloom_up, up[k]);
    }
    /* the glow over the screen */
    VkProgram& p = m_vk->bloom_comp;
    p.SetTexture("u_scene", copy);
    p.SetTexture("u_bloom", up[0]);
    p.Set1f("u_strength", bloom_strength(m_rt_bloom));
    p.Set1f("u_dynamic_lighting", (m_rt_light > 0) ? 1.0f : 0.0f);
    pass(p, m_vk->l_bloom_comp, nullptr);
    core.SetViewport(0.0f, 0.0f, (float)m_full_screen_w, (float)m_full_screen_h);
}

void VkWorldViewRenderer::draw_particles()
{
    if ((m_vk == nullptr) || (m_rt_particles == nullptr) || m_rt_particles->empty() || !m_vk->particle.Valid())
        return;
    VkCore& core = *m_vk->core;
    core.SetScissorEnabled(false);
    VkPipeState st;
    st.Depth(true, false, VK_COMPARE_OP_LESS_OR_EQUAL);
    st.Blend(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    st.layout_id = m_vk->l_particle;
    if (!m_vk->particle.Bind(st))
        return;
    if (!core.BindVertices(m_rt_particles->data(), m_rt_particles->size() * sizeof(float)))
        return;
    vkCmdDraw(core.Cmd(), (uint32_t)(m_rt_particles->size() / 10), 1, 0, 0);
}

/* Creature models (RT): each creature's uniforms, its model's buffers, an indexed draw with depth writes */
static VkMeshRes* vk_mesh_res(VkCore& core, std::unordered_map<const CreatureModel*, VkMeshRes>& all,
                              const CreatureModel* m)
{
    VkMeshRes& r = all[m];
    if (r.failed)
        return nullptr;
    if (r.ready)
        return &r;
    r.failed = true;
    const size_t vbytes = m->vertices.size(), ibytes = m->indices.size() * sizeof(uint16_t);
    if (!core.CreateBuffer(r.vb, vbytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true) ||
        !core.CreateBuffer(r.ib, ibytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true) || (r.vb.mapped == nullptr) ||
        (r.ib.mapped == nullptr))
        return nullptr;
    memcpy(r.vb.mapped, m->vertices.data(), vbytes);
    memcpy(r.ib.mapped, m->indices.data(), ibytes);
    const VkImageUsageFlags use = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!core.CreateImage(r.tex, (int32_t)m->tex_w, (int32_t)m->tex_h, 1, VK_FORMAT_R8G8B8A8_UNORM, use,
                          "creature model texture") ||
        !core.CreateImage(r.bones, (int32_t)(m->bone_count * 3), (int32_t)m->row_count, 1,
                          VK_FORMAT_R32G32B32A32_SFLOAT, use, "creature model bones"))
        return nullptr;
    core.InitSampledImage(r.tex);
    core.InitSampledImage(r.bones);
    core.UploadImage(r.tex, 0, 0, 0, (int32_t)m->tex_w, (int32_t)m->tex_h, m->texture.data(), m->tex_w * 4, 4);
    core.UploadImage(r.bones, 0, 0, 0, (int32_t)(m->bone_count * 3), (int32_t)m->row_count, m->bones.data(),
                     m->bone_count * 3 * 16, 16);
    r.failed = false;
    r.ready = true;
    return &r;
}

void VkWorldViewRenderer::draw_mesh_list(const std::vector<CreatureMeshDraw>& list, bool cursor)
{
    if ((m_vk == nullptr) || list.empty() || !m_vk->mesh.Valid())
        return;
    VkCore& core = *m_vk->core;
    VkProgram& p = m_vk->mesh;
    const int u_xf0 = p.Uniform("u_xf0"), u_xf1 = p.Uniform("u_xf1"), u_xf2 = p.Uniform("u_xf2"),
              u_nm0 = p.Uniform("u_nm0"), u_nm1 = p.Uniform("u_nm1"), u_nm2 = p.Uniform("u_nm2"),
              u_frames = p.Uniform("u_frames"), u_light = p.Uniform("u_light"), u_shade = p.Uniform("u_shade"),
              u_flash = p.Uniform("u_flash"), u_xfw = p.Uniform("u_xfw"), u_shine = p.Uniform("u_shine");
    const int s_bones = p.Sampler("u_bones"), s_tex = p.Sampler("u_tex");
    VkPipeState st;
    st.Depth(true, true, VK_COMPARE_OP_LESS_OR_EQUAL);
    st.layout_id = m_vk->l_mesh;
    for (const CreatureMeshDraw& d : list)
    {
        VkMeshRes* r = vk_mesh_res(core, m_vk->meshes, d.model);
        if (r == nullptr)
            continue;
        p.Set4f(u_xf0, d.xf[0], d.xf[1], d.xf[2], d.xf[3]);
        p.Set4f(u_xf1, d.xf[4], d.xf[5], d.xf[6], d.xf[7]);
        p.Set4f(u_xf2, d.xf[8], d.xf[9], d.xf[10], d.xf[11]);
        p.Set4f(u_xfw, d.w[0], d.w[1], d.w[2], d.w[3]);
        p.Set4f(u_nm0, d.nrm[0], d.nrm[1], d.nrm[2], 0.0f);
        p.Set4f(u_nm1, d.nrm[3], d.nrm[4], d.nrm[5], 0.0f);
        p.Set4f(u_nm2, d.nrm[6], d.nrm[7], d.nrm[8], 0.0f);
        p.Set4f(u_frames, d.frames[0], d.frames[1], d.frames[2], 0.0f);
        p.Set4f(u_light, d.light[0], d.light[1], d.light[2], d.light[3]);
        p.Set4f(u_shade, d.shade, 0.0f, 0.0f, 0.0f);
        p.Set4f(u_flash, d.flash[0], d.flash[1], d.flash[2], d.flash[3]);
        p.Set4f(u_shine, d.shine[0], d.shine[1], d.shine[2], d.shine[3]);
        p.SetTexture(s_bones, &r->bones, core.GetSampler(false, false));
        p.SetTexture(s_tex, &r->tex, core.GetSampler(true, false));
        const VkDeviceSize off = 0;
        if (cursor)
        {
            /* the Hand's model hides only itself: first its own shape pushes the depth to the far end (no colour),
               then it is drawn as usual */
            VkPipeState reset = st;
            reset.Depth(true, true, VK_COMPARE_OP_ALWAYS);
            reset.write_mask = 0;
            p.Set4f(u_xf2, 0.0f, 0.0f, 0.0f, 0.99999f);
            if (p.Bind(reset))
            {
                vkCmdBindVertexBuffers(core.Cmd(), 0, 1, &r->vb.buffer, &off);
                vkCmdBindIndexBuffer(core.Cmd(), r->ib.buffer, 0, VK_INDEX_TYPE_UINT16);
                vkCmdDrawIndexed(core.Cmd(), d.model->index_count, 1, 0, 0, 0);
            }
            p.Set4f(u_xf2, d.xf[8], d.xf[9], d.xf[10], d.xf[11]);
        }
        if (!p.Bind(st))
            continue;
        vkCmdBindVertexBuffers(core.Cmd(), 0, 1, &r->vb.buffer, &off);
        vkCmdBindIndexBuffer(core.Cmd(), r->ib.buffer, 0, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(core.Cmd(), d.model->index_count, 1, 0, 0, 0);
    }
}

bool VkWorldViewRenderer::BeginHeatMask(bool wanted, bool supersampled)
{
    m_rt_heat_mask = false;
    if (!wanted || (m_vk == nullptr) || (m_rt_heat <= 0) || !m_vk->heat.Valid() || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return false;
    VkImageObj* color = supersampled ? vk()->TargetColor(m_ss_rt_handle) : vk()->ScreenColor();
    VkImageObj* copy = vk()->TargetColor(m_fog_rt_handle);
    if ((color == nullptr) || (copy == nullptr) || (copy->width != color->width) || (copy->height != color->height))
        return false;
    m_rt_heat_mask = true;
    return true;
}

void VkWorldViewRenderer::ApplyHeatShimmer(bool supersampled)
{
    if (!m_rt_heat_mask)
        return;
    RenderCostScope measure(RcHeat);
    m_rt_heat_mask = false;
    VkCore& core = *m_vk->core;
    VkImageObj* color = supersampled ? vk()->TargetColor(m_ss_rt_handle) : vk()->ScreenColor();
    VkImageObj* copy = vk()->TargetColor(m_fog_rt_handle);
    if ((color == nullptr) || (copy == nullptr))
        return;
    const int tw = color->width, th = color->height;
    core.CopyImage(*color, *copy, tw, th);
    VkProgram& p = m_vk->heat;
    p.SetTexture("u_scene", copy);
    core.BeginPass(color, nullptr, nullptr, false);
    core.SetViewport(0.0f, 0.0f, (float)tw, (float)th);
    core.SetScissorEnabled(false);
    float amp = 0.0f, scale = 1.0f, debug = 0.0f, origin[2];
    heat_uniform_values(tw, th, amp, scale, debug, origin);
    p.Set2f("u_dst_size", (float)tw, (float)th);
    p.Set2f("u_origin", origin[0], origin[1]);
    {
        float hg[9], hvp[4];
        const bool on = heat_ground_values(tw, th, hg, hvp);
        p.Set1f("u_ground", on ? 1.0f : 0.0f);
        p.Set3f(p.Uniform("u_gx"), hg[0], hg[1], hg[2]);
        p.Set3f(p.Uniform("u_gy"), hg[3], hg[4], hg[5]);
        p.Set3f(p.Uniform("u_gz"), hg[6], hg[7], hg[8]);
        p.Set4f(p.Uniform("u_vp"), hvp[0], hvp[1], hvp[2], hvp[3]);
    }
    p.Set1f("u_time", m_rt_time);
    p.Set1f("u_amp", amp);
    p.Set1f("u_scale", scale);
    p.Set1f("u_debug", debug);
    VkPipeState st;
    st.layout_id = m_vk->l_heat;
    if (!p.Bind(st)) return;
    core.BindVertices(k_post_quad, sizeof(k_post_quad));
    vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
}

bool VkWorldViewRenderer::BeginDepthFx(bool wanted, bool supersampled)
{
    m_rt_dfx = false;
    m_rt_vfog_ready = false;
    m_rt_dfx_any = (m_rt_dfx_shadows > 0) || (m_rt_dfx_rims > 0) || (m_rt_dfx_waves > 0) || (m_rt_dfx_grid > 0) ||
                   (m_rt_dfx_gaps > 0);
    const bool vfog = (m_vk != nullptr) && (m_rt_vfog > 0) && (m_rt_vfog_data[0] > 0.5f) && m_vk->vfog.Valid() &&
                      m_vk->vfog_comp.Valid();
    if (!wanted || (m_vk == nullptr) ||
        (!m_rt_dfx_any && !vfog) ||
        !m_vk->gbuf.Valid() ||
        (m_rt_dfx_any && !m_vk->dfx.Valid()) ||
        (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return false;
    VkImageObj* color = supersampled ? vk()->TargetColor(m_ss_rt_handle) : vk()->ScreenColor();
    VkImageObj* copy = vk()->TargetColor(m_fog_rt_handle);
    VkImageObj* gbuf = vk()->TargetColor(m_gbuf_rt_handle);
    if ((color == nullptr) || (copy == nullptr) || (gbuf == nullptr) || (copy->width != color->width) ||
        (copy->height != color->height) || (gbuf->width != color->width) || (gbuf->height != color->height))
        return false;
    m_rt_dfx = true;
    m_rt_dfx_ss = supersampled;
    return true;
}

void VkWorldViewRenderer::ApplyDepthFx(int vp_x, int vp_y_gl, int screen_w, int screen_h,
                                       const std::vector<WorldVertex>& tile_verts)
{
    apply_depth_with_tiles(vp_x, vp_y_gl, screen_w, screen_h, tile_verts, {});
}

void VkWorldViewRenderer::apply_depth_with_tiles(int vp_x, int vp_y_gl, int screen_w, int screen_h,
                                                 const std::vector<WorldVertex>& tile_verts, VkRingSlice tiles)
{
    if (!m_rt_dfx)
        return;
    m_rt_dfx = false;
    if (!m_rt_depth_world || (m_vk == nullptr) || tile_verts.empty())
        return;
    VkCore& core = *m_vk->core;
    /* inside the world pass: it is ended here and begun again on the same targets after */
    VkImageObj* color = core.PassColor();
    VkImageObj* depth = core.PassDepth();
    if (color == nullptr)
        color = m_rt_dfx_ss ? vk()->TargetColor(m_ss_rt_handle) : vk()->ScreenColor();
    VkImageObj* copy = vk()->TargetColor(m_fog_rt_handle);
    VkImageObj* gbuf = vk()->TargetColor(m_gbuf_rt_handle);
    if ((color == nullptr) || (copy == nullptr) || (gbuf == nullptr) || (copy->width != color->width) ||
        (copy->height != color->height) || (gbuf->width != color->width) || (gbuf->height != color->height))
        return;
    const int tw = color->width, th = color->height;
    int cx = vp_x, cy = vp_y_gl, cw = screen_w, ch = screen_h;
    ek_scale_rect(m_rs_x, m_rs_y, cx, cy, cw, ch);
    core.EndPass();
    VkBuffer indirect = VK_NULL_HANDLE;
    uint32_t groups = 0;
    if (core.GpuDepthEnabled() && tiles.ptr && tile_verts.size() <= UINT32_MAX)
    {
        static_assert(sizeof(WorldVertex) == 56 && offsetof(WorldVertex, x) == 0 && offsetof(WorldVertex, y) == 4,
                      "update tools/vulkan/terrain.comp with the vertex layout");
        size_t end = 0;
        for (const auto& cmd : m_rt_draw_cmds)
        {
            if (cmd.type != DrawCmd::CMD_TILES || cmd.vert_count <= 0)
                continue;
            if ((size_t)cmd.vert_start != end || cmd.vert_count % 3 || (size_t)cmd.vert_count > tile_verts.size() - end)
            {
                end = 0;
                break;
            }
            end += cmd.vert_count;
        }
        if (end == tile_verts.size())
            groups = core.PrepareDepthDraws(tiles, (uint32_t)end, indirect);
    }
    /* 1: the tiles again, in the same order and viewport, into the world-position target */
    static const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    core.BeginPass(gbuf, nullptr, zero, false);
    core.SetViewport((float)cx, (float)cy, (float)cw, (float)ch);
    core.SetScissorEnabled(false);
    {
        VkProgram& g = m_vk->gbuf;
        g.Set1f("u_flip", -1.0f);   /* (the map's y runs south: a left-handed world; the same as OpenGL) */
        VkPipeState st;
        st.layout_id = m_vk->l_gbuf;
        if (g.Bind(st))
        {
            const size_t bytes = tile_verts.size() * sizeof(WorldVertex);
            if (!tiles.ptr)
            {
                tiles = core.UploadTerrain(tile_verts.data(), bytes);
            }
            else
            {
                static const bool trace = getenv("KFX_RENDER_POOLLOG") != nullptr;
                static size_t peak = 0;
                if (trace && bytes > peak + peak / 10)
                {
                    peak = bytes;
                    SYNCLOG("Vulkan depth reused %lu bytes of terrain vertices", (unsigned long)bytes);
                }
            }
            if (tiles.ptr)
            {
                vkCmdBindVertexBuffers(core.Cmd(), 0, 1, &tiles.buffer, &tiles.offset);
                if (groups)
                {
                    vkCmdDrawIndirect(core.Cmd(), indirect, 0, groups, sizeof(VkDrawIndirectCommand));
                    static const bool trace = getenv("KFX_VK_TERRAIN_CHECK") != nullptr;
                    if (trace)
                        SYNCLOG("Vulkan indirect terrain groups %u", (unsigned)groups);
                }
                else
                {
                    // This pass replays tiles only, with one pipeline. Non-tile commands
                    // do not change state here. Preserve order and primitive boundaries.
                    static const bool batch = getenv("KFX_VK_DEPTH_BATCH") != nullptr;
                    uint32_t first = 0, count = 0, draws = 0, ranges = 0;
                    auto flush = [&]() {
                        if (!count) return;
                        vkCmdDraw(core.Cmd(), count, 1, first, 0);
                        ++draws;
                        count = 0;
                    };
                    for (const auto& cmd : m_rt_draw_cmds)
                    {
                        if (cmd.type != DrawCmd::CMD_TILES || cmd.vert_count <= 0 ||
                            (size_t)cmd.vert_start > tile_verts.size() ||
                            (size_t)cmd.vert_count > tile_verts.size() - (size_t)cmd.vert_start)
                            continue;
                        ++ranges;
                        if (!batch || (count % 3) || first + count != (uint32_t)cmd.vert_start ||
                            (uint32_t)cmd.vert_count > UINT32_MAX - count)
                            flush();
                        if (!count)
                            first = (uint32_t)cmd.vert_start;
                        count += (uint32_t)cmd.vert_count;
                    }
                    flush();
                    static const bool trace_batch = getenv("KFX_VK_TERRAIN_CHECK") != nullptr;
                    if (trace_batch && batch)
                        SYNCLOG("Vulkan depth ranges %u draws %u", (unsigned)ranges, (unsigned)draws);
                }
            }
        }
    }
    m_rt_vfog_ready = (m_rt_vfog > 0);   /* (the volumetric fog marches from them after the world pass) */
    if (!m_rt_dfx_any)
    {
        core.BeginPass(color, depth, nullptr, false);
        core.SetViewport((float)cx, (float)cy, (float)cw, (float)ch);
        core.SetScissorEnabled(false);
        return;
    }
    /* 2: the view so far, copied; the effects drawn over it from both */
    core.CopyImage(*color, *copy, tw, th);
    core.BeginPass(color, nullptr, nullptr, false);
    core.SetViewport(0.0f, 0.0f, (float)tw, (float)th);
    core.SetScissorEnabled(false);
    {
        VkProgram& p = m_vk->dfx;
        p.SetTexture("u_scene", copy);
        p.SetTexture("u_gbuf", gbuf);
        float shadows = 0.0f, radius = 1.0f, debug = 0.0f;
        dfx_uniform_values(shadows, radius, debug);
        p.Set2f("u_dst_size", (float)tw, (float)th);
        p.Set1f("u_shadows", shadows);
        p.Set1f("u_radius", radius);
        p.Set1f("u_debug", debug);
        float rims = 0.0f, rim_w = 0.3f;
        dfx_rim_values(rims, rim_w);
        p.Set1f("u_rims", rims);
        p.Set1f("u_rim_w", rim_w);
        p.Set1f("u_wave", dfx_wave_value());
        p.Set2f("u_origin", m_rt_depth_origin[0], m_rt_depth_origin[1]);
        float grid = 0.0f, grid_tint = 0.0f;
        dfx_grid_values(grid, grid_tint);
        p.Set1f("u_grid", grid);
        p.Set1f("u_grid_tint", grid_tint);
        float gaps = 0.0f, gap_soft = 0.0f;
        dfx_gap_values(gaps, gap_soft);
        p.Set1f("u_gaps", gaps);
        p.Set1f("u_gap_soft", gap_soft);
        VkPipeState st;
        st.layout_id = m_vk->l_dfx;
        if (p.Bind(st))
        {
            core.BindVertices(k_post_quad, sizeof(k_post_quad));
            vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
        }
    }
    /* the world pass goes on: shadows, sprites */
    core.BeginPass(color, depth, nullptr, false);
    core.SetViewport((float)cx, (float)cy, (float)cw, (float)ch);
    core.SetScissorEnabled(false);
}

void VkWorldViewRenderer::ApplyDynamicLight(bool supersampled)
{
    if ((m_vk == nullptr) || (m_rt_light <= 0) || m_rt_light_verts.empty() || !m_vk->dyn_light.Valid() ||
        !m_vk->post_light.Valid() || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcLights);
    VkCore& core = *m_vk->core;
    if (!core.depth_sampleable)
        return;
    VkImageObj* color = supersampled ? vk()->TargetColor(m_ss_rt_handle) : vk()->ScreenColor();
    VkImageObj* depth = supersampled ? vk()->TargetDepth(m_ss_rt_handle) : vk()->ScreenDepth();
    VkImageObj* copy = vk()->TargetColor(m_fog_rt_handle);
    VkImageObj* acc = vk()->TargetColor(m_light_rt_handle);
    if ((color == nullptr) || (depth == nullptr) || (copy == nullptr) || (acc == nullptr) ||
        (copy->width != color->width) || (copy->height != color->height) || (acc->width != color->width) ||
        (acc->height != color->height))
        return;
    const int tw = color->width, th = color->height;
    core.CopyImage(*color, *copy, tw, th);
    /* the lights, added up */
    VkProgram& pl = m_vk->dyn_light;
    pl.SetTexture("u_depth", depth);
    static const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    core.BeginPass(acc, nullptr, zero, false);
    float vp[4], debug = 0.0f;
    fog_uniform_values(tw, th, vp, debug);
    core.SetViewport(vp[0], vp[1], vp[2], vp[3]);
    core.SetScissorEnabled(false);
    pl.Set2f("u_dst_size", (float)tw, (float)th);
    {
        VkPipeState st;
        st.Blend(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE);
        st.layout_id = m_vk->l_dyn_light;
        if (!pl.Bind(st)) return;
        if (!core.BindVertices(m_rt_light_verts.data(), m_rt_light_verts.size() * sizeof(float))) return;
        vkCmdDraw(core.Cmd(), (uint32_t)(m_rt_light_verts.size() / 10), 1, 0, 0);
    }
    /* the world times its light */
    VkProgram& pc = m_vk->post_light;
    pc.SetTexture("u_scene", copy);
    pc.SetTexture("u_light", acc);
    core.BeginPass(color, nullptr, nullptr, false);
    core.SetViewport(0.0f, 0.0f, (float)tw, (float)th);
    core.SetScissorEnabled(false);
    pc.Set2f("u_dst_size", (float)tw, (float)th);
    pc.Set1f("u_keep", light_keep(m_rt_light));
    VkPipeState st;
    st.layout_id = m_vk->l_post_light;
    if (!pc.Bind(st)) return;
    core.BindVertices(k_post_quad, sizeof(k_post_quad));
    vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
}

void VkWorldViewRenderer::ApplyVolumetricFog(bool supersampled)
{
    const bool ready = m_rt_vfog_ready;
    m_rt_vfog_ready = false;
    if (!ready || (m_vk == nullptr) || (m_rt_vfog <= 0) || (m_rt_vfog_data[0] < 0.5f) || !m_vk->vfog.Valid() ||
        !m_vk->vfog_comp.Valid() || (m_full_screen_w <= 0) || (m_full_screen_h <= 0) ||
        (m_fogmap_handle == kInvalidGpuResource))
        return;
    RenderCostScope measure(RcVolume);
    VkCore& core = *m_vk->core;
    VkImageObj* color = supersampled ? vk()->TargetColor(m_ss_rt_handle) : vk()->ScreenColor();
    VkImageObj* copy = vk()->TargetColor(m_fog_rt_handle);
    VkImageObj* gbuf = vk()->TargetColor(m_gbuf_rt_handle);
    VkImageObj* half = vk()->TargetColor(m_vfog_rt_handle);
    VkImageObj* fmap = vk()->TextureImage(m_fogmap_handle);
    if ((color == nullptr) || (copy == nullptr) || (gbuf == nullptr) || (half == nullptr) || (fmap == nullptr) ||
        (copy->width != color->width) || (copy->height != color->height) || (gbuf->width != color->width) ||
        (gbuf->height != color->height))
        return;
    const int tw = color->width, th = color->height;
    /* 1: the view so far, copied (the mist takes its light from it, then is laid over it) */
    core.CopyImage(*color, *copy, tw, th);
    /* 2: the march, at half size */
    float steps = 0.0f, shadow = 0.0f, density = 0.0f, debug = 0.0f;
    vfog_values(steps, shadow, density, debug);
    const float* d = m_rt_vfog_data;
    {
        VkProgram& m = m_vk->vfog;
        m.SetTexture("u_gbuf", gbuf);
        m.SetTexture("u_fogmap", fmap, core.GetSampler(true, true));
        m.SetTexture("u_scene", copy);
        core.BeginPass(half, nullptr, nullptr, false);
        core.SetViewport(0.0f, 0.0f, (float)half->width, (float)half->height);
        core.SetScissorEnabled(false);
        m.Set2f("u_dst_size", (float)half->width, (float)half->height);
        m.Set2f("u_src_size", (float)tw, (float)th);
        m.Set3f(m.Uniform("u_eye"), d[1], d[2], d[3]);
        m.Set2f("u_map_origin", d[4], d[5]);
        m.Set2f("u_origin", m_rt_depth_origin[0], m_rt_depth_origin[1]);
        m.Set1f("u_time", m_rt_time);
        m.Set1f("u_density", density);
        m.Set1f("u_steps", steps);
        m.Set1f("u_shadow", shadow);
        m.Set3f(m.Uniform("u_ambient"), m_rt_fog_colour[0], m_rt_fog_colour[1], m_rt_fog_colour[2]);
        m.Set1f("u_nlights", d[6]);
        for (int i = 0; i < 8; i++)
        {
            char name[8];
            snprintf(name, sizeof(name), "u_lp%d", i);
            m.Set4f(m.Uniform(name), d[8 + 8 * i], d[9 + 8 * i], d[10 + 8 * i], d[11 + 8 * i]);
            snprintf(name, sizeof(name), "u_lc%d", i);
            m.Set4f(m.Uniform(name), d[12 + 8 * i], d[13 + 8 * i], d[14 + 8 * i], d[15 + 8 * i]);
        }
        m.Set1f("u_debug", debug);
        VkPipeState st;
        st.layout_id = m_vk->l_vfog;
        if (!m.Bind(st)) return;
        core.BindVertices(k_post_quad, sizeof(k_post_quad));
        vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
    }
    /* 3: laid over the view */
    VkProgram& c = m_vk->vfog_comp;
    c.SetTexture("u_scene", copy);
    c.SetTexture("u_vfog", half);
    c.SetTexture("u_gbuf", gbuf);
    core.BeginPass(color, nullptr, nullptr, false);
    core.SetViewport(0.0f, 0.0f, (float)tw, (float)th);
    core.SetScissorEnabled(false);
    c.Set2f("u_dst_size", (float)tw, (float)th);
    c.Set2f("u_half_size", (float)half->width, (float)half->height);
    c.Set1f("u_debug", debug);
    VkPipeState st;
    st.layout_id = m_vk->l_vfog_comp;
    if (!c.Bind(st)) return;
    core.BindVertices(k_post_quad, sizeof(k_post_quad));
    vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
}

void VkWorldViewRenderer::ApplyDepthFog(bool supersampled)
{
    if ((m_vk == nullptr) || (m_rt_fog <= 0) || !m_vk->fog.Valid() || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcFog);
    VkCore& core = *m_vk->core;
    if (!core.depth_sampleable)
        return;
    VkImageObj* color = supersampled ? vk()->TargetColor(m_ss_rt_handle) : vk()->ScreenColor();
    VkImageObj* depth = supersampled ? vk()->TargetDepth(m_ss_rt_handle) : vk()->ScreenDepth();
    VkImageObj* copy = vk()->TargetColor(m_fog_rt_handle);
    if ((color == nullptr) || (depth == nullptr) || (copy == nullptr) || (copy->width != color->width) ||
        (copy->height != color->height))
        return;
    const int tw = color->width, th = color->height;
    core.CopyImage(*color, *copy, tw, th);
    VkProgram& p = m_vk->fog;
    p.SetTexture("u_scene", copy);
    p.SetTexture("u_depth", depth);
    core.BeginPass(color, nullptr, nullptr, false);
    core.SetViewport(0.0f, 0.0f, (float)tw, (float)th);
    core.SetScissorEnabled(false);
    float vp[4], debug = 0.0f;
    fog_uniform_values(tw, th, vp, debug);
    p.Set2f("u_dst_size", (float)tw, (float)th);
    p.Set4f(p.Uniform("u_view"), vp[0], vp[1], vp[2], vp[3]);
    p.Set3f(p.Uniform("u_fog_colour"), m_rt_fog_colour[0], m_rt_fog_colour[1], m_rt_fog_colour[2]);
    p.Set1f("u_fog", fog_strength(m_rt_fog));
    p.Set1f("u_debug", debug);
    VkPipeState st;
    st.layout_id = m_vk->l_fog;
    if (!p.Bind(st)) return;
    core.BindVertices(k_post_quad, sizeof(k_post_quad));
    vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
}

void VkWorldViewRenderer::ApplyGrade()
{
    if ((m_vk == nullptr) || !grade_wanted() || !m_vk->grade.Valid() || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcGrade);
    VkCore& core = *m_vk->core;
    VkImageObj* copy = vk()->TargetColor(m_fxaa_rt_handle);
    VkImageObj* screen = vk()->ScreenColor();
    if ((copy == nullptr) || (screen == nullptr) || (copy->width != m_full_screen_w) || (copy->height != m_full_screen_h))
        return;
    core.CopyImage(*screen, *copy, m_full_screen_w, m_full_screen_h);
    vk()->BindScreen();
    core.SetViewport(0.0f, 0.0f, (float)m_full_screen_w, (float)m_full_screen_h);
    core.SetScissorEnabled(false);
    float vp[4], vignette = 0.0f, grain = 0.0f;
    grade_uniform_values(vp, vignette, grain);
    static const float flat[8] = { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    const float* g = m_rt_grade_on ? m_rt_grade : flat;
    VkProgram& p = m_vk->grade;
    p.SetTexture("u_scene", copy);
    p.Set2f("u_dst_size", (float)m_full_screen_w, (float)m_full_screen_h);
    p.Set3f(p.Uniform("u_lift"), g[0], g[1], g[2]);
    p.Set3f(p.Uniform("u_gain"), g[3], g[4], g[5]);
    p.Set1f("u_saturation", g[6]);
    p.Set1f("u_contrast", g[7]);
    p.Set4f(p.Uniform("u_view"), vp[0], vp[1], vp[2], vp[3]);
    p.Set1f("u_vignette", vignette);
    p.Set1f("u_grain", grain);
    p.Set1f("u_sharpen", sharpen_uniform());
    p.Set1f("u_frame", (float)(m_rt_grain_frame++ & 1023u));
    VkPipeState st;
    st.layout_id = m_vk->l_grade;
    if (!p.Bind(st)) return;
    core.BindVertices(k_post_quad, sizeof(k_post_quad));
    vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
}

void VkWorldViewRenderer::ApplyAntiAliasing()
{
    if ((m_vk == nullptr) || !m_rt_fxaa || !m_vk->post_fxaa.Valid() || (m_full_screen_w <= 0) || (m_full_screen_h <= 0))
        return;
    RenderCostScope measure(RcAA);
    VkCore& core = *m_vk->core;
    VkImageObj* copy = vk()->TargetColor(m_fxaa_rt_handle);
    VkImageObj* screen = vk()->ScreenColor();
    if ((copy == nullptr) || (screen == nullptr) || (copy->width != m_full_screen_w) || (copy->height != m_full_screen_h))
        return;
    /* the picture so far copied out, then drawn back smoothed */
    core.CopyImage(*screen, *copy, m_full_screen_w, m_full_screen_h);
    vk()->BindScreen();
    core.SetViewport(0.0f, 0.0f, (float)m_full_screen_w, (float)m_full_screen_h);
    core.SetScissorEnabled(false);
    VkProgram& p = m_vk->post_fxaa;
    p.SetTexture("u_scene", copy);
    p.Set2f("u_size", (float)m_full_screen_w, (float)m_full_screen_h);
    VkPipeState st;
    st.layout_id = m_vk->l_post_fxaa;
    if (!p.Bind(st)) return;
    core.BindVertices(k_post_quad, sizeof(k_post_quad));
    vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
}

bool VkWorldViewRenderer::BeginLensCapture(const float* clear_rgba)
{
    if (!m_rt_lens_cmd.active || m_vk == nullptr)
        return false;
    VkImageObj* color = vk()->TargetColor(m_lens_scene_rt_handle);
    VkImageObj* depth = vk()->TargetDepth(m_lens_scene_rt_handle);
    if (color == nullptr)
        return false;
    m_vk->core->BeginPass(color, depth, clear_rgba, true);
    return true;
}

void VkWorldViewRenderer::ResolveLensComposite()
{
    if (m_vk == nullptr) return;
    Impl& v = *m_vk;
    VkCore& core = *v.core;
    vk()->BindScreen();
    upload_lens_textures_if_dirty();
    VkImageObj* scene = vk()->TargetColor(m_lens_scene_rt_handle);
    if (scene == nullptr || m_rt_lens_cmd.viewport_w <= 0 || m_rt_lens_cmd.viewport_h <= 0)
        return;
    const float vp_x = (float)m_rt_lens_cmd.viewport_x;
    const float vp_w = (float)m_rt_lens_cmd.viewport_w;
    const float vp_h = (float)m_rt_lens_cmd.viewport_h;
    const int dest_vp_y_gl = m_full_screen_h - m_rt_lens_cmd.viewport_y - m_rt_lens_cmd.viewport_h;
    core.SetViewport((float)m_rt_lens_cmd.viewport_x, (float)dest_vp_y_gl, vp_w, vp_h);
    static const float k_quad[] = {
        -1.0f, -1.0f,  0.0f, 0.0f,
         1.0f, -1.0f,  1.0f, 0.0f,
         1.0f,  1.0f,  1.0f, 1.0f,
        -1.0f, -1.0f,  0.0f, 0.0f,
         1.0f,  1.0f,  1.0f, 1.0f,
        -1.0f,  1.0f,  0.0f, 1.0f,
    };
    VkImageObj* index_img = vk()->TextureImage(m_palette_index_tex_handle);
    VkImageObj* pal = vk()->TextureImage(m_palette_tex_handle);
    VkImageObj* fade = vk()->TextureImage(m_fade_tex_handle);
    const bool have_index_tables = index_img && pal && fade;
    auto draw = [&](VkProgram& p, uint8_t layout) -> bool {
        VkPipeState st;
        st.layout_id = layout;
        if (!p.Bind(st)) return false;
        core.BindVertices(k_quad, sizeof(k_quad));
        vkCmdDraw(core.Cmd(), 6, 1, 0, 0);
        return true;
    };
    bool drawn = false;
    switch (m_rt_lens_cmd.type)
    {
    case LensPixelEffectType::Mist:
    {
        VkImageObj* mist = vk()->TextureImage(m_lens_mist_tex_handle);
        if (v.lens_mist.Valid() && mist && have_index_tables)
        {
            VkProgram& p = v.lens_mist;
            p.SetTexture("u_scene", scene);
            p.SetTexture("u_mist", mist);
            p.SetTexture("u_palette", pal);
            p.SetTexture("u_index_lookup", index_img);
            p.SetTexture("u_fade_table", fade);
            p.Set1f("u_src_x", vp_x);
            p.Set2f("u_view_size", vp_w, vp_h);
            p.Set2f("u_pos", m_rt_lens_cmd.mist_pos_x, m_rt_lens_cmd.mist_pos_y);
            p.Set2f("u_sec", m_rt_lens_cmd.mist_sec_x, m_rt_lens_cmd.mist_sec_y);
            p.Set1f("u_lightness", (float)m_rt_lens_cmd.mist_lightness);
            drawn = draw(p, v.l_lens[0]);
        }
        break;
    }
    case LensPixelEffectType::Displacement:
    case LensPixelEffectType::Flyeye:
    {
        VkImageObj* remap = vk()->TextureImage(m_lens_remap_tex_handle);
        if (v.lens_remap.Valid() && remap)
        {
            VkProgram& p = v.lens_remap;
            p.SetTexture("u_scene", scene);
            p.SetTexture("u_remap", remap);
            p.Set1f("u_src_x", vp_x);
            p.Set2f("u_view_size", vp_w, vp_h);
            drawn = draw(p, v.l_lens[1]);
        }
        break;
    }
    case LensPixelEffectType::Overlay:
    {
        VkImageObj* overlay = vk()->TextureImage(m_lens_overlay_tex_handle);
        if (v.lens_overlay.Valid() && overlay && have_index_tables)
        {
            VkProgram& p = v.lens_overlay;
            p.SetTexture("u_scene", scene);
            p.SetTexture("u_overlay", overlay);
            p.SetTexture("u_palette", pal);
            p.SetTexture("u_index_lookup", index_img);
            p.Set1f("u_src_x", vp_x);
            p.Set2f("u_view_size", vp_w, vp_h);
            p.Set1i("u_alpha", (int)(m_rt_lens_cmd.overlay_alpha * 256.0f + 0.5f));
            drawn = draw(p, v.l_lens[2]);
        }
        break;
    }
    default:
        break;
    }
    if (!drawn && v.lens_copy.Valid())
    {
        VkProgram& p = v.lens_copy;
        p.SetTexture("u_scene", scene);
        p.Set1f("u_src_x", vp_x);
        p.Set2f("u_view_size", vp_w, vp_h);
        p.Set1f("u_blur", m_rt_lens_cmd.blur_radius);
        draw(p, v.l_lens[3]);
    }
    // everything drawn after the lens (UI, overlays) expects the full screen
    core.SetViewport(0.0f, 0.0f, (float)m_full_screen_w, (float)m_full_screen_h);
}
