/******************************************************************************/
// Dungeon Keeper - Renderer Abstraction Layer
/******************************************************************************/
/** @file GLWorldViewRenderer.h
 *     Desktop OpenGL world-geometry renderer. 
 */
#pragma once

#include "kfx/renderer/opengl/GLFunctions.h"
#include "kfx/renderer/IWorldViewRenderer.h"
#include "kfx/renderer/WorldVertex.h"
#include "kfx/renderer/ir/WorldCommands.h"
#include "kfx/renderer/ir/IRCommandBuffer.h"
#include "kfx/renderer/GpuResourceHandle.h"
#include "kfx/renderer/GpuResourceDesc.h"
#include "kfx/renderer/PaletteTransform.h"
#include "kfx/renderer/opengl/SpriteCells.h"

class GLResourceMapper;

#include <vector>
#include <unordered_map>
#include <array>
#include <memory>

class SpriteDecodeWorker;

struct PolyPoint;
struct BucketKindTexturedQuad;
struct BucketKindCreatureShadow;
class ITileAtlas;
class GLTileAtlas;

/** Creature models: a draw's rows (view pixels, depth bucket, divisor; CreatureModel.h) into clip space for a
 *  sw x sh view. */
CreatureMeshDraw creature_mesh_to_clip(const CreatureMeshDraw& d, float sw, float sh);

/******************************************************************************/

class GLWorldViewRenderer : public IWorldViewRenderer {
public:
    // Deferred draw command (built during DrawIsometricView/DrawFrontView,
    // executed by GPURenderNow).
    struct DrawCmd {
        enum Type {
            CMD_TILES,
            CMD_IR_KEEPER_SPRITES,
            CMD_PRELOAD_KSPR_ATLAS,
            CMD_CLEAR_KSPR_ATLAS,
            CMD_UPDATE_ANIMATED_TILES,
        } type;
        bool depth_test = false;  // opaque overlapping geometry after terrain
        int vert_start = 0;       // CMD_TILES
        int vert_count = 0;       // CMD_TILES
        int sprite_ir_start = 0;  // CMD_IR_KEEPER_SPRITES
        int sprite_ir_count = 0;  // CMD_IR_KEEPER_SPRITES
    };

    /** Per-instance record for the instanced keeper-sprite pass. */
    struct KsprInstance {
        float    rect[4];   // dst x, y, w, h (whole screen px)
        float    src[2];    // src_w, content_h
        float    map[4];    // phase x/y, step x/y (SpriteScaleAxis)
        float    layer;     // the frame's place in the sprite pages (SpriteCells::PlaceOf)
        float    clut_v;    // CLUT row V coord (row 0 = identity)
        float    alpha;     // 1.0 / transpar4 / transpar8
        float    z_ndc;     // pre-computed NDC depth
        uint32_t flags;     // bit0 = flip_h, bit1 = glow, bit2 = darken pass
        float    light[4];  // SPRITE_RELIEF: light direction (screen) + strength
    };

    /** Consecutive instances drawn with one blend: added, or subtracted for the darken pass. */
    struct KsprInstanceRun {
        uint32_t count;
        bool     darken;
    };

    struct KsprOutlineInstance {
        float rect[4];
        float src[2];
        float map[4];
        float layer;        // the frame's place in the sprite pages
        float z_ndc;        // sprite z + outline bias
        float flip;         // 0/1
        float color[4];     // owner colour + outline alpha
    };

    /** One creature-shadow quad captured at DrawIsometricView() time */
    struct ShadowSubmission {
        float x[4], y[4], u[4], v[4];
        float z_ndc;
        float darken;
        bool canopy;
        int32_t draw_idx;
        const unsigned char* data;
        int src_w, src_h;
    };
    /** Soft shadows (SOFT_SHADOWS): the softness for the level (0 = the hard shadow), and the quad widened round the
     *  sprite so its blur has room: corners and UVs taken further out along the quad's own bilinear mapping. */
    static float shadow_softness();
    static void soften_shadow_quad(const ShadowSubmission& in, float soft, float x[4], float y[4], float u[4], float v[4]);

    GLWorldViewRenderer();
    ~GLWorldViewRenderer() override;

    /** Tile atlas providing GL texture handles. Owned externally
     *  (RendererOpenGL); must outlive this. */
    void PublishMemory(const GLTileAtlas& atlas, int width, int height, uint64_t buffers);
    void SetAtlas(ITileAtlas* atlas) { m_atlas = atlas; }
    /** Re-upload the animated tile rows of the tile atlas. Queued as a
     *  render-thread command, same shape as ClearKeeperSpriteAtlas() below --
     *  call before drawing, after update_animating_texture_maps() reports changes. */
    void UpdateAnimatedTiles() override;
    // Palette/fade textures: only the handle is stored, resolved fresh at
    // each point of use rather than cached as a raw GLuint, so it stays
    // valid across a reload of the underlying texture.
    void SetResourceMapper(GLResourceMapper* mapper) { m_resource_mapper = mapper; }
    /** GPU resource handle for the 256x256 fade/lighting LUT. */
    void SetFadeTexture(GpuResourceHandle tex) { m_fade_tex_handle = tex; }
    void SetPaletteIndexTexture(GpuResourceHandle tex) { m_palette_index_tex_handle = tex; }
    /** GPU resource handle for the 256x1 RGBA palette. */
    void SetPaletteTexture(GpuResourceHandle tex) { m_palette_tex_handle = tex; }

    /** Re-uploads the fade/lighting LUT from pixmap.fade_tables and re-pushes
     *  the shade uniforms from g_renderer_settings. Both are snapshotted too
     *  early at CompileShaders() time (before init_fades_table()/
     *  RendererSettings_Load() have run); the caller invokes this once,
     *  after both are confirmed ready. */
    virtual void RefreshFadeTableAndSettings();

    // IWorldViewRenderer
    void BeginWorldPass(int w, int h, int vp_x, int vp_y) override;
    void DrawIsometricView() override;
    void DrawFrontView(struct Camera* cam) override;
    const char* GetName() const override { return "GLWorldViewRenderer"; }

    /** Compile all GLSL programs owned by this renderer. Idempotent (safe to
     *  call after construction). */
    bool CompileShaders() { return init_gl_resources(); }

    /** Release all GL resources. Must be called on the render thread (the
     *  only thread where the context is current) before the context itself
     *  is destroyed */
    void Shutdown() { free_gl_resources(); }

    /** Notify of the full OS-window dimensions (not the world viewport). */
    void SetScreenSize(int w, int h) override { m_full_screen_w = w; m_full_screen_h = h; }

    void GPURenderNow(const WorldCommandBuffers& cmds);

    void FlipBuffers();

    bool HasPendingCommands() const
    {
        return !m_draw_cmds.empty()
            || (m_vert_count > m_cmd_vert_start)
            || !m_kspr_ir.empty()
            || !m_shadow_cmds.empty();
    }

    // ── IR (Intermediate Representation) path ─────────────────────────────────

    /** Set the IR write target for this frame. Tile vertex data is
     *  written into @p cmds by append_triangle(); ordering is recorded
     *  separately in m_draw_cmds. Call with nullptr to close the write window. */
    void SetWorldCommandBuffers(WorldCommandBuffers* cmds) override { m_world_write_cmds = cmds; }

    /** Replay the captured tile geometry on the render thread. */
    void ExecuteFromIR(const WorldCommandBuffers& cmds) override { GPURenderNow(cmds); }

    /** Attempt to initialise GL resources outside of a world pass, e.g. from
     *  RendererOpenGL::BeginFrame(). No-op when already initialised.
     *  Returns true when initialisation is complete. */
    bool TryEarlyInit() { return init_gl_resources(); }

    // ── Keeper sprites  ───────────────────────────────────────────────

    void SetPaletteSource(const uint8_t* palette) override { m_palette_data = palette; }

    /** Clear the keeper-sprite atlas + CLUT caches (called between levels). */
    void ClearKeeperSpriteAtlas() override;

    /** Queue a bulk decode+upload of every currently-RAM-resident keeper
     *  sprite into the atlas, executed on the render thread. */
    void PreloadKeeperSpriteAtlas() override;

    // ── Possession lens  ─────────────────────────────────────────────

    void SubmitPossessionLens(const IRWorldLensCmd& cmd) override;

    virtual bool BeginLensCapture(const float* clear_rgba);

    virtual void ResolveLensComposite();

    // ── Endless Keeper: supersampling and anti-aliasing of the 3D view (the user, 2026-12-02) ──
    // keeperfx.cfg SUPERSAMPLING (percent) and ANTI_ALIASING, the launcher's Graphics page. Render thread, inside the
    // frame graph's world bracket: BeginSupersample before the world, ResolveSupersample after its layers, then
    // ApplyAntiAliasing; the UI is drawn after them at the screen's own size.

    /** The 3D view has something to draw this frame (render thread, before GPURenderNow; menus and housekeeping-only
     *  frames such as CMD_UPDATE_ANIMATED_TILES / CMD_CLEAR_KSPR_ATLAS have no 3D world geometry). */
    bool HasWorldThisFrameRT() const
    {
        for (const auto& cmd : m_rt_draw_cmds)
        {
            if ((cmd.type == DrawCmd::CMD_TILES) || (cmd.type == DrawCmd::CMD_IR_KEEPER_SPRITES))
                return true;
        }
        return false;
    }
    /** The world goes into the bigger target this frame: true = it is bound and cleared, and the world's
     *  viewports are scaled (RenderScaleX/Y) until ResolveSupersample. */
    virtual bool BeginSupersample(const float* clear_rgba);
    /** The big picture scaled down onto the screen; the scale is 1 again. */
    virtual void ResolveSupersample();
    /** FXAA over the screen (the world only: the UI is not drawn yet). */
    virtual void ApplyAntiAliasing();
    /** Bloom over the screen (after the anti-aliasing, before the UI). */
    virtual void ApplyBloom();
    /** Colour grading, vignette and film grain over the screen (after the bloom, before the UI). */
    virtual void ApplyGrade();
    /** Depth fog over the 3D view, before the supersampling's resolve and the anti-aliasing (into the supersampling
     *  target when it was drawn there). */
    virtual void ApplyDepthFog(bool supersampled);
    /** Heat shimmer: before the 3D view is drawn, whether lava marks itself this frame (it needs the world's target
     *  copy at the right size); after it, the shimmer itself (before the depth fog). */
    virtual bool BeginHeatMask(bool wanted, bool supersampled);
    virtual void ApplyHeatShimmer(bool supersampled);
    /** Depth effects (DEPTH_SHADOWS): before the 3D view is drawn, whether they run this frame (the targets must be
     *  at the world's size). They run inside the world pass, after the tiles and before the shadows and sprites
     *  (ApplyDepthFx from gpu_execute_passes): the tiles drawn again into the world-position target, then the effects
     *  laid over the view from it. */
    virtual bool BeginDepthFx(bool wanted, bool supersampled);
    virtual void ApplyDepthFx(int vp_x, int vp_y_gl, int screen_w, int screen_h, const std::vector<WorldVertex>& tile_verts);
    /** Dynamic lighting (RT, first of the world's own passes): the lights into the light buffer, the 3D view
     *  multiplied by it. */
    virtual void ApplyDynamicLight(bool supersampled);
    /** Volumetric fog (VOLUMETRIC_FOG, RT, after the heat shimmer): the march through the mist at half size from
     *  the world places drawn this frame (BeginDepthFx / ApplyDepthFx draw them when it is on), then laid over the
     *  view. The dungeon view only. */
    virtual void ApplyVolumetricFog(bool supersampled);
    void SetVolumetricFog(const float* d, int n) override;
    void SetWaterMap(const float* m6) override;
    void SetWaterMarks(const float* v, int n) override;
    void AddLight(float sx, float sy, float radius_px, int32_t bucket, float radius_world, float r, float g, float b,
                  float strength) override;
    void AddShield(const ShieldVertex *grid, int slices, int stacks, float beat, float phase) override;
    /** Particles (game thread): one soft dot into this frame's commands. */
    void AddParticle(float sx, float sy, float size_px, int32_t bucket, float r, float g, float b, float a,
                     bool additive) override;
    /** Creature models (game thread): whether the program is there; one creature into this frame's commands. */
    bool CreatureMeshesAvailable() const override { return m_mesh_ok; }
    void AddCreatureMesh(const struct CreatureMeshDraw& d) override;
    void AddCursorCreatureMesh(const struct CreatureMeshDraw& d) override;
    float RenderScaleX() const { return m_rs_x; }
    float RenderScaleY() const { return m_rs_y; }

    /** Submit one keeper-sprite (creature/object) for GPU rendering.*/
    void SubmitKeeperSprite(const struct SpriteScale* scale,
                            const unsigned char* data, int src_w, int src_h, int32_t content_h,
                            unsigned int draw_flags, const unsigned char* remap,
                            int32_t sprite_id) override;
    void BeginWorldSpriteCapture(int32_t bucket_idx) override;

    // ── Cursor keeper-sprite ───────────────────────────────────────────────────
    void BeginCursorCapture();

    /** Game thread: end the redirect started by BeginCursorCapture(). */
    void EndCursorCapture();

    virtual void DrawCursorKeeperSprites();

protected:
    virtual bool init_gl_resources();
    virtual void free_gl_resources();
    virtual bool compile_world_shaders();
    virtual void push_shade_uniforms();

    bool append_triangle(int tile_id,
                         const struct PolyPoint* p0,
                         const struct PolyPoint* p1,
                         const struct PolyPoint* p2,
                         int32_t cam_z0 = 0, int32_t cam_z1 = 0, int32_t cam_z2 = 0,
                         int32_t wx0 = 0, int32_t wy0 = 0, int32_t wz0 = 0,
                         int32_t wx1 = 0, int32_t wy1 = 0, int32_t wz1 = 0,
                         int32_t wx2 = 0, int32_t wy2 = 0, int32_t wz2 = 0,
                         int ground = 0, int32_t gx = 0, int32_t gy = 0);   // (a floor-level top: ICE_SHADER edges)

    // append_triangle's work without the list: the three vertices written to out (bucket: the painter's bucket,
    // tri_world: its corners' world places carried); a snow top seen sets *snow_layer/*snow_tile. Reads only:
    // drawing cores (RENDER_THREADS, 2026-12-11) run it at once on parts of the frame's triangles.
    void fill_triangle(struct WorldVertex* out, int bucket, bool tri_world, int tile_id,
                       const struct PolyPoint* p0, const struct PolyPoint* p1, const struct PolyPoint* p2,
                       int32_t cam_z0, int32_t cam_z1, int32_t cam_z2,
                       int32_t wx0, int32_t wy0, int32_t wz0, int32_t wx1, int32_t wy1, int32_t wz1,
                       int32_t wx2, int32_t wy2, int32_t wz2,
                       int ground, int32_t gx, int32_t gy, int* snow_layer, int* snow_tile) const;
    static void mt_convert_part(int part, int parts, void* ctx);
    struct MtTri { const void* item; int bucket; int standard; };
    std::vector<MtTri> m_fountain_tris;     // possession only, shared by GL and Vulkan
    std::vector<MtTri> m_mt_tris;           // the frame's ground triangles, gathered for the drawing cores

    // Append a front-view textured quad (2 triangles = 6 vertices) from a BucketKindTexturedQuad.
    // Converts the axis-aligned screen quad to WorldVertex format using the tile atlas.
    bool append_frontview_quad(const struct BucketKindTexturedQuad* txquad);

    // Record the current tile batch as a deferred draw command; advances the
    // batch start pointer. No GL calls are issued -- everything is replayed
    // in GPURenderNow().
    void gpu_flush(bool depth_test = false);

    /** Core GL draw pass: uploads the vertex buffer, executes the tile
     *  draw commands in order, then resets the viewport to the full
     *  screen and clears the draw-command list. */
    virtual void gpu_execute_passes(int vp_x, int vp_y_gl, int screen_w, int screen_h,
                            const std::vector<WorldVertex>& tile_verts);

    // ── Keeper sprites ───────────────────────────────────────────────────────
    virtual bool init_keeper_sprite_shader();
    virtual bool init_keeper_sprite_instancing();
    void free_keeper_sprite_resources();  // called from free_gl_resources()

    /** Render-thread, at a level's start: readies the palette rows (Endless Keeper, 2026-12-03: frames are no longer
     *  decoded ahead; each is decoded into the sprite pages the first time it is drawn). */
    virtual void execute_preload_atlas();

    void execute_clear_atlas();

    /** Rebuild CLUT row 0 (identity) when the palette has changed since the
     *  last check; invalidates every cached remap row (they bake in RGB
     *  values from the old palette). Called at the top of gpu_execute_passes(). */
    virtual void ensure_clut_valid();

    /** Look up (or decode + upload) a sprite frame's place in the sprite pages (SpriteCells::PlaceOf; drawn where
     *  the layer number used to go). Keyed by @p sprite_id (stable across sprite-heap reload, unlike a raw data
     *  pointer -- see the .cpp file header). Returns -1 when there are no pages, no place for it this pass (it is
     *  drawn the slow way) or sprite_id is unknown (< 0). */
    virtual int resolve_atlas_layer(int32_t sprite_id, const unsigned char* data, int src_w, int src_h,
                            bool* darkens = nullptr);

    // ── Endless Keeper (2026-12-03): the sprite pages ──
    /** The texture for @p pages pages. */
    GpuTextureDesc kspr_pages_desc(int32_t pages) const;
    /** Render thread, at init: makes the first pages (fewer if refused) under @p driver_most layers; false: none. */
    bool make_first_kspr_pages(int32_t driver_most, const char* who);
    /** Render thread, at the top of each world pass: takes up pages the game thread remade, and decides whether
     *  more (frames found no room, or they are 85% full) or fewer (frames drawn in the last 30 s took under a
     *  quarter) are wanted. */
    void kspr_pages_before_pass();
    /** Game thread (FlipBuffers): remakes the pages at the size the render thread wants. */
    void kspr_pages_at_flip();
    virtual bool copy_sprite_pages(GpuResourceHandle from, GpuResourceHandle to, int side, int pages);
    std::unique_ptr<SpriteDecodeWorker> m_sprite_worker;
    const uint8_t* decode_sprite_frame(int32_t id, const uint8_t* data, int w, int h, uint8_t* local_pixels,
        void (*decode)(uint8_t*, const uint8_t*, int, int));
    bool m_copy_pages = false;
    GpuResourceHandle m_growth_source = kInvalidGpuResource;
    GpuResourceHandle m_retire_pages = kInvalidGpuResource;
    /** A place for a newly decoded frame, or -1 (no room this pass: it is drawn the slow way). */
    int32_t kspr_place_new(int32_t sprite_id, int src_w, int src_h, bool darkens);
    void log_kspr_pages(const char* when);
    void push_keeper_sprite_instance(const KsprInstance& inst, bool darken);

    /** Look up (or lazily build) the CLUT row for a remap table. Returns the
     *  row's V texcoord; identity row 0 when the CLUT is full. */
    virtual float resolve_clut_v(const unsigned char* remap);

    void append_keeper_sprite_instance(const IRWorldKeeperSpriteCmd& cmd);
    virtual void flush_keeper_sprite_instances();

    virtual int render_keepersprite_gpu(const IRWorldKeeperSpriteCmd& cmd);
    void DrawKeeperSpriteGL(const IRWorldKeeperSpriteCmd& cmd);

    virtual bool init_lens_shaders();
    virtual bool init_post_shaders();   // (supersampling, anti-aliasing; after init_lens_shaders: its quad)
    void EnsurePostTargets();           // GT, FlipBuffers: the targets for this frame's settings
    void world_viewport(int x, int y_gl, int w, int h);   // glViewport at the render scale
    void free_lens_resources();  // called from free_gl_resources()
    void ensure_lens_fbo(int w, int h);
    virtual void upload_lens_textures_if_dirty();

    virtual bool init_shadow_shader();
    void free_shadow_resources();  // called from free_gl_resources()

    void append_shadow_quad(const struct BucketKindCreatureShadow* sh,
                            int32_t draw_idx, const unsigned char* data,
                            int src_w, int src_h);

    virtual void draw_shadows_gpu();
    void draw_shadow_pass(bool canopy);

    GLuint ResolvePaletteTexId() const;
    GLuint ResolveShaderId(GpuResourceHandle handle) const;
    GLuint ResolveFadeTexId() const;

    // Injected resources (not owned)
    ITileAtlas* m_atlas       = nullptr;
    GLResourceMapper* m_resource_mapper = nullptr;
    GpuResourceHandle m_fade_tex_handle    = kInvalidGpuResource;
    GpuResourceHandle m_palette_tex_handle = kInvalidGpuResource;
    GpuResourceHandle m_palette_index_tex_handle = kInvalidGpuResource;

    // Tile GL objects
    GpuResourceHandle m_geom_handle   = kInvalidGpuResource; // VAO+VBO bundle
    GpuResourceHandle m_shader_handle = kInvalidGpuResource;

    // Uniform locations (cached at shader compile time)
    GLint  m_loc_tile_atlas  = -1;
    GLint  m_loc_palette     = -1;   // sampler2D u_palette (unit 1)
    // Shade / lighting uniforms (world fragment shader)
    GLint  m_loc_fullbright    = -1;  // u_fullbright
    GLint  m_loc_ambient       = -1;  // u_ambient
    GLint  m_loc_shade_scale   = -1;  // u_shade_scale
    GLint  m_loc_shade_gamma   = -1;  // u_shade_gamma
    GLint  m_loc_lighting_mode = -1;  // u_lighting_mode (0=software-accurate, 1=modern)
    GLint  m_loc_darkness_mode = -1;  // u_darkness_mode (0=linear, 1=palette LUT, 2=fog)
    GLint  m_loc_fade_table    = -1;  // sampler2D u_fade_table (unit 3)
    GLint  m_loc_time          = -1;  // u_time (seconds, fog animation)
    GLint  m_loc_fog_speed     = -1;  // u_fog_speed
    GLint  m_loc_fog_density   = -1;  // u_fog_density
    GLint  m_loc_lightmap      = -1;  // usampler2D u_lightmap (unit 2)
    GLint  m_loc_tile_filter   = -1;  // u_tile_filter (0=nearest, 1=palette-correct bilinear)
    GLint  m_loc_missing_tile  = -1;  // u_missing_tile -- diagnostic checkerboard when atlas absent
    int    m_tile_filter_applied = -1; // last GL filter mode applied; -1 = force re-apply on next flush
    // Lightmap texture (unit 2): mirrors game.lish.subtile_lightness[] as GL_R16UI
    GpuResourceHandle m_lightmap_tex_handle = kInvalidGpuResource;

    // Full OS-window dimensions -- set by SetScreenSize(), used for the
    // full-screen viewport reset in gpu_execute_passes().
    int m_full_screen_w = 0;  // GT:
    int m_full_screen_h = 0;  // GT:

    // Per-frame state -- game-thread write, snapshotted at FlipBuffers
    int m_screen_w     = 0;   // GT:
    int m_screen_h     = 0;   // GT:
    int m_vp_x         = 0;   // GT: viewport left edge in screen pixels
    int m_vp_y         = 0;   // GT: viewport top edge in screen pixels
    int m_current_bucket = 0; // GT: bucket index being processed
    int m_draw_screen_w = 0;  // RT: active viewport width for GL draw calls
    int m_draw_screen_h = 0;  // RT: active viewport height for GL draw calls

    // CPU-side vertex staging buffer (dynamic VBO)
    static const int k_initial_verts = 65536;   // starting VBO size; grows to fit the frame
    int m_vert_count     = 0;   // GT: vertex count in WorldCommandBuffers::tile_verts
    int m_cmd_vert_start = 0;   // GT: start index of current accumulating tile batch

    // GT: Deferred draw list -- built during DrawIsometricView()/DrawFrontView(),
    // executed in GPURenderNow().
    std::vector<DrawCmd> m_draw_cmds;

    std::vector<DrawCmd> m_rt_draw_cmds;  // RT:
    int m_rt_screen_w = 0;   // RT:
    int m_rt_screen_h = 0;   // RT:
    int m_rt_vp_x     = 0;   // RT:
    int m_rt_vp_y     = 0;   // RT:

    static constexpr int k_lightmap_w = 511;
    static constexpr int k_lightmap_h = 511;
    uint16_t m_rt_lightmap[k_lightmap_w * k_lightmap_h] = {};

    bool m_initialized = false;
    // Set to true in BeginWorldPass(); not currently consumed by anything in
    // this slice, kept for parity with the reference's frame-activity tracking.
    bool m_world_pass_active = false;  // GT:

    // IR write target -- set by SetWorldCommandBuffers(); used as sentinel.
    WorldCommandBuffers* m_world_write_cmds = nullptr;

    // ── Keeper sprites  ───────────────────────────────────────────────

    // Non-instanced fallback: single-texture, palette+CLUT shader.
    GpuResourceHandle m_kspr_shader_handle     = kInvalidGpuResource;
    GpuResourceHandle m_kspr_sprite_tex_handle = kInvalidGpuResource;  // 256x256 GL_R8, overwritten per sprite
    GpuResourceHandle m_kspr_geom_handle       = kInvalidGpuResource;  // VAO+VBO bundle
    GLint  m_kspr_loc_viewport  = -1;
    GLint  m_kspr_loc_sprite    = -1;
    GLint  m_kspr_loc_palette   = -1;
    GLint  m_kspr_loc_alpha     = -1;
    GLint  m_kspr_loc_smooth    = -1;  // u_smooth (EDGE_SMOOTHING)
    GLint  m_kspr_loc_srelief   = -1;  // u_srelief (SPRITE_RELIEF)
    GLint  m_kspr_loc_slight    = -1;  // u_slight
    GLint  m_kspr_loc_z_ndc     = -1;

    GpuResourceHandle m_kspr_glow_shader_handle = kInvalidGpuResource;
    GLint  m_kspr_glow_loc_viewport = -1;
    GLint  m_kspr_glow_loc_sprite   = -1;
    GLint  m_kspr_glow_loc_z_ndc    = -1;
    GLint  m_kspr_glow_loc_palette_xform = -1;
    GLint  m_kspr_glow_loc_darken = -1;

    // Depth-fail outline shaders
    GpuResourceHandle m_kspr_outline_shader_handle = kInvalidGpuResource;
    GLint  m_kspr_outline_loc_viewport = -1;
    GLint  m_kspr_outline_loc_sprite   = -1;
    GLint  m_kspr_outline_loc_z_ndc    = -1;
    GLint  m_kspr_outline_loc_color    = -1;
    // Array-atlas variant (normal sprites using GL_TEXTURE_2D_ARRAY):
    GpuResourceHandle m_kspr_atlas_outline_shader_handle = kInvalidGpuResource;
    GLint  m_kspr_atlas_outline_loc_viewport = -1;
    GLint  m_kspr_atlas_outline_loc_sprite   = -1;
    GLint  m_kspr_atlas_outline_loc_z_ndc    = -1;
    GLint  m_kspr_atlas_outline_loc_color    = -1;
    GLint  m_kspr_atlas_outline_loc_layer    = -1;

    GpuResourceHandle m_kspr_edge_shader_handle = kInvalidGpuResource;
    GLint  m_kspr_edge_loc_viewport     = -1;
    GLint  m_kspr_edge_loc_sprite       = -1;
    GLint  m_kspr_edge_loc_z_ndc        = -1;
    GLint  m_kspr_edge_loc_color        = -1;

    // Array-atlas variant:
    GpuResourceHandle m_kspr_atlas_edge_shader_handle = kInvalidGpuResource;
    GLint  m_kspr_atlas_edge_loc_viewport = -1;
    GLint  m_kspr_atlas_edge_loc_sprite   = -1;
    GLint  m_kspr_atlas_edge_loc_z_ndc    = -1;
    GLint  m_kspr_atlas_edge_loc_color    = -1;
    GLint  m_kspr_atlas_edge_loc_layer    = -1;

    // The sprite pages (Endless Keeper, 2026-12-03; was a 2048-layer array of 256x256, one frame per layer,
    // 256 MB): GL_TEXTURE_2D_ARRAY of 1024x1024 RG8 pages, frames placed in them by SpriteCells as they are first
    // drawn. Starts at k_kspr_first_pages; the render thread asks for more or fewer between passes, the game thread
    // remakes the texture at its next FlipBuffers (RequestReloadTexture) and frames are drawn into it afresh.
    // Fallback to m_kspr_sprite_tex_handle for a frame with no place.
    static const int32_t k_kspr_first_pages = 4;    // 8 MB
    GpuResourceHandle m_kspr_sprite_array_handle = kInvalidGpuResource;
    SpriteCells m_kspr_cells;
    uint64_t m_kspr_pass = 1;             // world passes begun, for "drawn in this pass"
    int32_t  m_kspr_pages_wanted = 0;     // render thread -> FlipBuffers: remake at this many pages (0: no change)
    int32_t  m_kspr_pages_asked = 0;      // FlipBuffers -> render thread: the size last remade at
    bool     m_kspr_pages_remade = false; // FlipBuffers -> render thread: take up the new texture
    uint64_t m_kspr_window_ms = 0;        // the 30 s window for giving pages back: its start
    uint64_t m_kspr_window_pass = 0;      // ... and the pass it started at
    uint64_t m_kspr_mark_ms = 0;          // every 3 s a mark: the frames drawn since the one before the last are
    uint64_t m_kspr_mark_pass = 0;        //   "drawn of late" (3 to 6 s), what more pages are made for
    uint64_t m_kspr_late_pass = 0;
    uint64_t m_kspr_refused_seen = 0;     // frames with no place at all, as of the last pass
    uint32_t m_kspr_grew = 0, m_kspr_shrank = 0;
    bool     m_kspr_full_warned = false;
    GpuResourceHandle m_kspr_atlas_shader_handle = kInvalidGpuResource;  // sampler2DArray variant
    GLint  m_kspr_atlas_loc_viewport = -1;
    GLint  m_kspr_atlas_loc_sprite   = -1;
    GLint  m_kspr_atlas_loc_clut     = -1;
    GLint  m_kspr_atlas_loc_alpha    = -1;
    GLint  m_kspr_atlas_loc_z_ndc    = -1;
    GLint  m_kspr_atlas_loc_layer    = -1;
    GLint  m_kspr_atlas_loc_clut_v   = -1;
    GLint  m_kspr_atlas_loc_smooth   = -1;  // u_smooth (EDGE_SMOOTHING)
    GLint  m_kspr_atlas_loc_srelief  = -1;  // u_srelief (SPRITE_RELIEF)
    GLint  m_kspr_atlas_loc_slight   = -1;  // u_slight

    // Additive-glow variant of the atlas shader
    GpuResourceHandle m_kspr_atlas_glow_shader_handle = kInvalidGpuResource;
    GLint  m_kspr_atlas_glow_loc_viewport = -1;
    GLint  m_kspr_atlas_glow_loc_sprite   = -1;
    GLint  m_kspr_atlas_glow_loc_z_ndc    = -1;
    GLint  m_kspr_atlas_glow_loc_layer    = -1;
    GLint  m_kspr_atlas_glow_loc_palette_xform = -1;
    GLint  m_kspr_atlas_glow_loc_darken = -1;


    static const int k_clut_rows = 128;
    GpuResourceHandle m_kspr_clut_tex_handle = kInvalidGpuResource;
    int    m_kspr_clut_used     = 1;   // next free row (0 = identity, always allocated)
    std::vector<std::array<uint8_t, 256>> m_kspr_clut_remaps;
    uint8_t m_kspr_clut_palette_snap[768] = {};

    GpuResourceHandle m_kspr_inst_shader_handle = kInvalidGpuResource;
    GpuResourceHandle m_kspr_inst_quad_geom_handle = kInvalidGpuResource;
    GpuResourceHandle m_kspr_inst_geom_handle = kInvalidGpuResource;
    GLint  m_kspr_inst_loc_viewport = -1;
    GLint  m_kspr_inst_loc_palette_xform = -1;
    GLint  m_kspr_inst_loc_smooth = -1;  // u_smooth (EDGE_SMOOTHING)
    GLint  m_kspr_inst_loc_srelief = -1;  // u_srelief (SPRITE_RELIEF)
    std::vector<KsprInstance> m_kspr_instances;  // RT: batch scratch
    std::vector<KsprInstanceRun> m_kspr_instance_runs;  // RT: batch scratch

    // Instanced depth-fail outline/edge pass
    GpuResourceHandle m_kspr_inst_outline_shader_handle = kInvalidGpuResource;
    GpuResourceHandle m_kspr_inst_edge_shader_handle    = kInvalidGpuResource;
    GpuResourceHandle m_kspr_inst_outline_geom_handle   = kInvalidGpuResource;
    GLint  m_kspr_inst_outline_loc_viewport = -1;
    GLint  m_kspr_inst_edge_loc_viewport    = -1;
    std::vector<KsprOutlineInstance> m_kspr_outline_instances;  // RT: batch scratch
    std::vector<KsprOutlineInstance> m_kspr_glow_instances;     // RT: Endless Keeper's coloured edges (Intimidation)

    const uint8_t* m_palette_data = nullptr;  // GT:
    uint8_t m_rt_palette[768] = {};           // RT: snapshotted at FlipBuffers()
    PaletteTransform m_rt_palette_xform;      // RT: engine palette to m_rt_palette, for glow

    float    m_current_sprite_z       = 0.0f;
    uint64_t m_current_sprite_sort_key = 0;
    uint32_t m_sprite_entry_seq        = 0;
    size_t   m_kspr_pass_start         = 0;

    std::vector<IRWorldKeeperSpriteCmd> m_kspr_ir;
    std::vector<IRWorldKeeperSpriteCmd> m_rt_kspr_ir;
    std::vector<int> m_kspr_sorted_idx;

    bool m_capturing_cursor = false;  // GT
    std::vector<IRWorldKeeperSpriteCmd> m_cursor_kspr_ir;
    std::vector<IRWorldKeeperSpriteCmd> m_rt_cursor_kspr_ir;

    GpuResourceHandle m_shadow_shader_handle = kInvalidGpuResource;
    GpuResourceHandle m_shadow_geom_handle   = kInvalidGpuResource; // VAO+VBO bundle
    GLint  m_shadow_loc_viewport = -1;
    GLint  m_shadow_loc_sprite   = -1;
    std::vector<ShadowSubmission> m_shadow_cmds;
    std::vector<ShadowSubmission> m_rt_shadow_cmds;

    IRWorldLensCmd m_lens_cmd;
    IRWorldLensCmd m_rt_lens_cmd;

    void EnsureLensSceneRT(int w, int h);
    void EnsureLensRemapTexture(int w, int h);
    void EnsureLensOverlayTexture(int w, int h);

    GpuResourceHandle m_lens_scene_rt_handle = kInvalidGpuResource; // RGBA8 color + Depth24Stencil8
    int m_lens_scene_gt_w = 0, m_lens_scene_gt_h = 0; // GT: size last committed at

    GpuResourceHandle m_lens_quad_geom_handle = kInvalidGpuResource; // shared unit quad, all three passes

    // Endless Keeper: supersampling (RGBA8 + depth, the screen x SUPERSAMPLING%) and the anti-aliasing's copy of
    // the screen (RGBA8)
    GpuResourceHandle m_ss_rt_handle = kInvalidGpuResource;
    int m_ss_gt_w = 0, m_ss_gt_h = 0;       // GT: size last committed at
    GpuResourceHandle m_fxaa_rt_handle = kInvalidGpuResource; // (the screen's copy: anti-aliasing, bloom)
    int m_fxaa_gt_w = 0, m_fxaa_gt_h = 0;   // GT
    static const int k_bloom_levels = 5;    // 1/2 .. 1/32 of the screen
    GpuResourceHandle m_bloom_down[k_bloom_levels] = {}, m_bloom_up[k_bloom_levels - 1] = {}; // RGBA16F
    int m_bloom_gt_w = 0, m_bloom_gt_h = 0; // GT: the screen size the chain was made for
    int m_rt_bloom = 0;                     // RT: bloom level this frame (0 = off)
    GpuResourceHandle m_post_bloom_down_handle = kInvalidGpuResource, m_post_bloom_up_handle = kInvalidGpuResource,
                      m_post_bloom_comp_handle = kInvalidGpuResource;
    static float bloom_strength(int level);
    GpuResourceHandle m_post_grade_handle = kInvalidGpuResource;
    float m_rt_forest_mist[20] = {};
    float m_rt_fracture[4] = {};
    GpuResourceHandle m_fracture_handle = kInvalidGpuResource;
    float m_rt_forest_shade = 0.f;
    bool m_rt_grade_on = false;             // RT: colour grading this frame
    float m_rt_grade[8] = {};               // RT: lift rgb, gain rgb, saturation, contrast (world_grade_current)
    int m_rt_vignette = 0, m_rt_grain = 0;  // RT: levels this frame
    int m_rt_sharpen = 0;                   // RT: SHARPEN's level this frame (done in the grade pass)
    unsigned m_rt_grain_frame = 0;          // RT: counts frames (the grain moves)
    bool grade_wanted() const { return (m_rt_forest_shade > 0.f) || m_rt_grade_on || (m_rt_vignette > 0) || (m_rt_grain > 0) || (m_rt_sharpen > 0); }
    float sharpen_uniform() const;
    void grade_uniform_values(float vp[4], float& vignette, float& grain) const;
    GpuResourceHandle m_post_fog_handle = kInvalidGpuResource;
    GpuResourceHandle m_fog_rt_handle = kInvalidGpuResource; // (the world target's copy: colour and depth)
    int m_fog_gt_w = 0, m_fog_gt_h = 0;     // GT
    int m_rt_fog = 0;                       // RT: depth fog level this frame
    float m_rt_fog_colour[3] = {};          // RT
    static float fog_strength(int level);
    GpuResourceHandle m_post_heat_handle = kInvalidGpuResource;
    GLint m_loc_heat_mask = -1;             // u_heat_mask (the tile shader)
    int m_rt_heat = 0;                      // RT: heat shimmer level this frame
    bool m_rt_heat_mask = false;            // RT: lava marks itself in the tiles drawn now
    float m_rt_time = 0.0f;                 // RT: seconds, for the shimmer's waves
    float m_rt_lava_ph[8] = {};             // RT: the lava's clock, each term wrapped (u_lava_ph0, u_lava_ph1)
    bool m_heat_tiles_on = false;           // GT: lava tiles get +4096 on a_tile
    unsigned char m_heat_tiles[4096] = {};  // GT: 1 = a lava texture block
    GpuResourceHandle m_water_tex_handle = kInvalidGpuResource;   // WATER_SHADER: fxdata/watertex.dat (2 RGBA8 layers)
    bool m_water_tex_tried = false;
    bool m_water_tiles_on = false;          // GT: water tiles get +8192 on a_tile (WATER_EFFECTS)
    unsigned char m_water_tiles[4096] = {}; // GT: 1 = a water texture block
    bool m_ice_tiles_on = false;            // GT: ice tiles get +65536 on a_tile (ICE_SHADER)
    unsigned char m_ice_tiles[4096] = {};   // GT: 1 = an ice texture block
    GpuResourceHandle m_ice_tex_handle = kInvalidGpuResource; // ICE_SHADER: fxdata/icetex.dat (4 RGBA layers)
    bool m_ice_tex_tried = false;
    /* ICE_SHADER edges (GT): ice and snow slabs round the camera, a wrapping 256 x 256 map, a slab a texel: m_gbin
       1 ice, 2 snow; m_gmask RGBA, R and G how near the nearest ice and snow slab is (255 on it, 0 four slabs off) */
    std::vector<unsigned char> m_gbin;
    std::vector<unsigned char> m_gmask;
    void ground_distances(long x0, long x1, long y0, long y1);
    GpuResourceHandle m_gmask_handle = kInvalidGpuResource;
    long m_gmask_cx = 0, m_gmask_cy = 0;    // where it was last made whole
    bool m_gmask_made = false;
    int m_gmask_row = 0;                    // the next band of rows to look at again
    bool m_gmask_dirty = false;
    int m_gmask_wait = 0;                   // frames before it may go to the card again
    int m_snow_cap_layer = -1, m_snow_cap_tile = -1;   // a snow top seen this frame (its atlas layer and tile)
    int m_snow_layer = -1, m_snow_tile = -1;           // and the last frame's, which the shader takes
    void update_ground_mask();
    static float water_strength();
    void heat_uniform_values(int target_w, int target_h, float& amp, float& scale, float& debug, float origin[2]) const;
    GpuResourceHandle m_gbuf_prog_handle = kInvalidGpuResource;   // (depth effects: the tiles' world places)
    GpuResourceHandle m_post_dfx_handle = kInvalidGpuResource;    // (depth effects: the effects from them)
    GpuResourceHandle m_gbuf_rt_handle = kInvalidGpuResource;     // RGBA16F world-position target, the world's size
    int m_gbuf_gt_w = 0, m_gbuf_gt_h = 0;   // GT
    int m_rt_dfx_shadows = 0;               // RT: DEPTH_SHADOWS level
    int m_rt_dfx_rims = 0;                  // RT: WALL_RIMS level
    int m_rt_dfx_waves = 0;                 // RT: ROUGH_EDGES level
    int m_rt_dfx_grid = 0;                  // RT: HIDE_TILE_GRID level
    int m_rt_dfx_gaps = 0;                  // RT: DARK_WALL_SIDES level
    float m_rt_depth_origin[2] = {};        // RT: the subtile the world places are measured from (mod 4096)
    bool m_rt_dfx = false;                  // RT: the depth effects run in this frame's world pass
    bool m_rt_dfx_ss = false;               // RT: ... into the supersampling target
    bool m_rt_depth_world = false;          // RT: this frame's tiles carry their world places
    bool m_rt_dfx_any = false;              // RT: some depth effect is on (else the world places are drawn for the fog alone)
    /* VOLUMETRIC_FOG (2026-12-06) */
    GpuResourceHandle m_post_vfog_handle = kInvalidGpuResource;        // program: the march (half size)
    GpuResourceHandle m_post_vfog_comp_handle = kInvalidGpuResource;   // program: laid over the view
    GpuResourceHandle m_vfog_rt_handle = kInvalidGpuResource;          // RGBA16F, half the world target: light, through
    int m_vfog_gt_w = 0, m_vfog_gt_h = 0;   // GT
    int m_rt_vfog = 0;                      // RT: VOLUMETRIC_FOG level this frame
    bool m_rt_vfog_ready = false;           // RT: the world places were drawn in this frame's world pass
    float m_rt_vfog_data[72] = {};          // RT: world_fog_iso's floats (WorldCommandBuffers::vfog)
    /* the fog map (GT): the slabs round the camera, a wrapping 256 x 256 map, a slab a texel, two RGBA layers one
       after the other (world_fog_map) */
    std::vector<unsigned char> m_fogmap;
    GpuResourceHandle m_fogmap_handle = kInvalidGpuResource;
    long m_fogmap_cx = 0, m_fogmap_cy = 0;  // where it was last made whole
    bool m_fogmap_made = false;
    int m_fogmap_row = 0;                   // the next band of rows to look at again
    bool m_fogmap_dirty = false;
    int m_fogmap_wait = 0;                  // frames before it may go to the card again
    void update_fog_map();
    /** The march's settings for this frame's level: steps, the lights' shadow samples, thickness, debug. */
    void vfog_values(float& steps, float& shadow, float& density, float& debug) const;
    bool m_tri_world = false;               // GT: the triangles appended now carry their world places (+32768 a_tile)
    void dfx_uniform_values(float& shadows, float& radius, float& debug) const;
    bool heat_ground_values(int target_w, int target_h, float g[9], float vp[4]) const;
    void dfx_rim_values(float& rims, float& rim_w) const;
    float dfx_wave_value() const;
    void dfx_grid_values(float& band, float& tint) const;
    void dfx_gap_values(float& dark, float& soft) const;
    GpuResourceHandle m_particle_handle = kInvalidGpuResource;        // program
    GpuResourceHandle m_particle_geom_handle = kInvalidGpuResource;   // dynamic VBO
    const std::vector<float>* m_rt_particles = nullptr;                // RT: this frame's (GPURenderNow)
    GpuResourceHandle m_dyn_light_handle = kInvalidGpuResource;       // program: one light into the buffer
    GpuResourceHandle m_post_light_handle = kInvalidGpuResource;      // program: the view times the buffer
    GpuResourceHandle m_light_rt_handle = kInvalidGpuResource;        // RGBA16F light buffer, the world's size
    int m_light_gt_w = 0, m_light_gt_h = 0;                           // GT
    int m_rt_light = 0;                                               // RT: dynamic lighting level this frame
    std::vector<float> m_rt_light_verts;                              // RT: this frame's lights (GPURenderNow)
    float m_rt_water_marks[33] = {};                                   // RT: this frame's marks in the water (u_wm*)
    float m_rt_water_map[16] = {};                                     // RT: this frame's ground map (WorldCommandBuffers)
    static float light_keep(int level);
    /** RELIEF's strength (0 off). */
    static float relief_strength();
    /** RT, at the end of the world pass (its viewport and depth still bound): the particles. */
    virtual void draw_particles();
    // Creature models (CREATURE_MODELS, 2026-12-04)
    GpuResourceHandle m_mesh_handle = kInvalidGpuResource;           // program (OpenGL)
    bool m_mesh_ok = false;                                           // OpenGL's or Vulkan's program is there
    const std::vector<CreatureMeshDraw>* m_rt_meshes = nullptr;       // RT: this frame's (GPURenderNow)
    struct GLMeshRes { GLuint vao = 0, vbo = 0, ibo = 0, tex = 0, bones = 0; bool failed = false; };
    std::unordered_map<const CreatureModel*, GLMeshRes> m_mesh_res;   // RT: by model, made on first draw
    const GLMeshRes* gl_mesh_res(const CreatureModel* m);
    void free_mesh_resources();
    /** RT, after the shadows and before the sprites (depth bound): the creatures drawn as models. */
    void draw_meshes();
    /** RT: the models in `list` (already in clip space); `cursor`: the Hand's, each over its own cleared depth. */
    virtual void draw_mesh_list(const std::vector<CreatureMeshDraw>& list, bool cursor);
    std::vector<CreatureMeshDraw> m_cursor_meshes;      // GT: the Hand's models, in screen pixels
    std::vector<CreatureMeshDraw> m_rt_cursor_meshes;   // RT
    /** RT: the Hand's models into clip space for the full window, drawn (before the Hand's sprites). */
    void draw_cursor_meshes();
    void fog_uniform_values(int target_w, int target_h, float vp[4], float& debug) const;
    static void bloom_size(int screen, int level, int& out);
    int m_rt_ss_w = 0, m_rt_ss_h = 0;       // RT: this frame's supersampling size (0 = off)
    bool m_rt_fxaa = false;                 // RT: anti-aliasing this frame
    float m_rs_x = 1.0f, m_rs_y = 1.0f;     // RT: the scale the world is being drawn at now
    GpuResourceHandle m_post_down_handle = kInvalidGpuResource, m_post_fxaa_handle = kInvalidGpuResource;
    GLint m_post_down_loc_dst = -1, m_post_down_loc_scale = -1, m_post_fxaa_loc_size = -1;

    GpuResourceHandle m_lens_shader_mist_handle = kInvalidGpuResource;
    GLint  m_lens_mist_loc_src_x = -1, m_lens_mist_loc_view_size = -1;
    GLint  m_lens_mist_loc_pos     = -1, m_lens_mist_loc_sec       = -1, m_lens_mist_loc_lightness = -1;

    GpuResourceHandle m_lens_shader_remap_handle = kInvalidGpuResource;
    GLint  m_lens_remap_loc_src_x = -1, m_lens_remap_loc_view_size = -1;

    GpuResourceHandle m_lens_shader_overlay_handle = kInvalidGpuResource;
    GLint  m_lens_overlay_loc_src_x = -1, m_lens_overlay_loc_view_size = -1, m_lens_overlay_loc_alpha = -1;

    GpuResourceHandle m_lens_shader_copy_handle = kInvalidGpuResource;
    GLint  m_lens_copy_loc_src_x = -1, m_lens_copy_loc_view_size = -1, m_lens_copy_loc_blur = -1;

    // Uploaded-texture caches, so upload_lens_textures_if_dirty() can skip
    // a re-upload when *_version hasn't changed since last frame.
    GpuResourceHandle m_lens_mist_tex_handle = kInvalidGpuResource; // fixed 256x256, created lazily on RT
    uint32_t m_lens_mist_uploaded_version    = 0xFFFFFFFFu;   // never matches a real version 0-based frame 1
    GpuResourceHandle m_lens_remap_tex_handle = kInvalidGpuResource; // GL_RG16UI
    uint32_t m_lens_remap_uploaded_version   = 0xFFFFFFFFu;
    int      m_lens_remap_gt_w = 0, m_lens_remap_gt_h = 0; // GT: size last committed at
    GpuResourceHandle m_lens_overlay_tex_handle = kInvalidGpuResource;
    uint32_t m_lens_overlay_uploaded_version = 0xFFFFFFFFu;
    int      m_lens_overlay_gt_w = 0, m_lens_overlay_gt_h = 0; // GT: size last committed at
};

/******************************************************************************/
