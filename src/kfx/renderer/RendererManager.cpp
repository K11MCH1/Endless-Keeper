#include "pre_inc.h"
#include "kfx/renderer/RendererManager.h"
#include "kfx/renderer/RendererManager_Internal.h"
#include "kfx/renderer/RendererSoftware.h"
#include "kfx/renderer/RendererOpenGL.h"
#include "kfx/renderer/RendererVulkan.h"
#include "bflib_basics.h"
#include "bflib_mouse.h"
#include "bflib_video.h"
#include "kfx/renderer/ITextRenderer.h"
#include "kfx/renderer/IUIRenderer.h"
#include "kfx/renderer/ICursorLayer.h"
#include "kfx/renderer/IWorldViewRenderer.h"
#include "kfx/renderer/ir/WorldCommands.h"
#include "kfx/lense/LensManager.h"
#include "kfx/renderer/RendererSettings.h"
#include "kfx/renderer/ITileAtlas.h"   // TileAtlas_SetChanged
#include "kfx/renderer/PointerPicture.h"
#include "bflib_sprite.h"
#include <atomic>
#include <mutex>
#include "kfx/renderer/RendererCosts.h"
#include "kfx/renderer/RendererFrameCounter.h"
#include <cstring>          // memcpy (s_last_palette_rgb8 buffering)
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <SDL3/SDL.h>
#include "post_inc.h"

static IRenderer*   s_active_renderer = nullptr;
static RendererType s_active_type     = RENDERER_INVALID;
static bool         s_frame_open      = false;
static unsigned char s_draw_colour = 0;
static unsigned short s_draw_flags = 0;

static unsigned char s_last_palette_rgb8[PALETTE_SIZE];
static bool          s_have_last_palette = false;

// Allocate a backend for the requested type, or nullptr if unknown.
static IRenderer* create_renderer(RendererType type)
{
    switch (type)
    {
        case RENDERER_SOFTWARE: return new RendererSoftware();
        case RENDERER_OPENGL:   return new RendererOpenGL();
        case RENDERER_VULKAN:   return new RendererVulkan();
        default:                return nullptr;
    }
}

/* Renderer fallbacks (Endless Keeper, 2026-11-21): what was asked for, what started, and why not the first. */
static std::string s_last_init_failure;
static std::string s_fallback_note;      // "Vulkan unavailable" etc., shown with the startup notice
static int s_vulkan_probe = -1;          // -1 not probed, 0 unusable, 1 usable
static std::string s_vulkan_probe_reason;

static const char* renderer_type_name(RendererType t)
{
    switch (t)
    {
    case RENDERER_SOFTWARE: return "Software";
    case RENDERER_OPENGL:   return "OpenGL";
    case RENDERER_VULKAN:   return "Vulkan";
    default:                return "?";
    }
}

RendererType RendererFallbackAfter(RendererType failed)
{
#ifdef KFX_ANDROID
    (void)failed;
    return RENDERER_SOFTWARE; // no desktop OpenGL on Android
#else
    return (failed == RENDERER_VULKAN) ? RENDERER_OPENGL : RENDERER_SOFTWARE;
#endif
}

void RendererNoteFallback(RendererType from, RendererType to, const char* reason)
{
    WARNLOG("Renderer: %s unavailable (%s); starting %s instead", renderer_type_name(from),
            (reason && reason[0]) ? reason : "no reason given", renderer_type_name(to));
    if (s_fallback_note.empty())
        s_fallback_note = std::string(renderer_type_name(from)) + " unavailable";
}

const char* RendererLastInitFailure(void)
{
    return s_last_init_failure.c_str();
}

const char* RendererFallbackNote(void)
{
    return s_fallback_note.c_str();
}

RendererType RendererResolveType(RendererType requested)
{
    if (requested == RENDERER_AUTO)
        requested = RENDERER_VULKAN;
    if (requested == RENDERER_VULKAN)
    {
        // probed once, before the window exists (its flags depend on the answer)
        if (s_vulkan_probe < 0)
        {
            std::string device;
            s_vulkan_probe = RendererVulkan_Probe(s_vulkan_probe_reason, device) ? 1 : 0;
            if (s_vulkan_probe)
                SYNCLOG("Renderer: Vulkan available on '%s'", device.c_str());
            else
                RendererNoteFallback(RENDERER_VULKAN, RendererFallbackAfter(RENDERER_VULKAN), s_vulkan_probe_reason.c_str());
        }
        return s_vulkan_probe ? RENDERER_VULKAN : RendererFallbackAfter(RENDERER_VULKAN);
    }
    /* Android's seam replaces the line below (software there for everything but Vulkan): keep it unchanged */
    return (requested == RENDERER_AUTO) ? RENDERER_SOFTWARE : requested;
}

unsigned int RendererGetRequiredWindowFlags(RendererType type)
{
    switch (RendererResolveType(type))
    {
        // GL presents can bypass the compositor when the window exactly covers a
        // monitor, and a real display mode change does the same, so GL scales
        // into a composited desktop fullscreen window instead.
        case RENDERER_OPENGL: return KFX_WF_OPENGL | KFX_WF_KEEP_COMPOSITED | KFX_WF_DESKTOP_FULLSCREEN_ONLY;
        // Vulkan keeps OpenGL's composited desktop fullscreen, so HDR monitors and alt-tab behave the same
        case RENDERER_VULKAN: return KFX_WF_VULKAN | KFX_WF_KEEP_COMPOSITED | KFX_WF_DESKTOP_FULLSCREEN_ONLY;
        default:               return 0;
    }
}

// Scope updates stay on the worker. Only the completed-frame totals are shared.
static thread_local RenderCosts recording{};
static thread_local uint64_t render_start;
static std::mutex cost_mutex;
static RenderCosts completed{};
static std::atomic<bool> memory_requested{false};
static RenderMemory memory_sample{};

void renderer_request_memory(void)
{
    memory_requested.store(true, std::memory_order_relaxed);
}

bool render_memory_requested()
{
    return memory_requested.load(std::memory_order_relaxed) && memory_requested.exchange(false);
}

void render_memory_publish(const RenderMemory& sample)
{
    std::lock_guard<std::mutex> lock(cost_mutex);
    memory_sample = sample;
}

void renderer_read_memory(RenderMemory *out)
{
    std::lock_guard<std::mutex> lock(cost_mutex);
    *out = memory_sample;
}

uint64_t renderer_last_sealed_frame(void)
{
    // Present advances the producer counter immediately after sealing the frame.
    const uint64_t next = RendererFrameCounter_Current();
    return next ? next - 1 : 0;
}

void render_cost_begin(uint64_t frame)
{
    recording = {};
    recording.peak_frame = frame;
    render_start = SDL_GetTicksNS();
}

void render_cost_add(RenderCost kind, uint64_t ns)
{
    recording.ns[kind] += ns;
}

void render_cost_gpu(uint64_t world, uint64_t post, uint64_t tail)
{
    recording.gpu_world = world;
    recording.gpu_post = post;
    recording.gpu_tail = tail;
    recording.gpu_samples = 1;
}

void render_cost_end()
{
    const uint64_t elapsed = SDL_GetTicksNS() - render_start;
    uint64_t known = 0;
    for (uint64_t ns : recording.ns)
        known += ns;
    recording.ns[RcOther] = elapsed > known ? elapsed - known : 0;
    std::lock_guard<std::mutex> lock(cost_mutex);
    for (int i = 0; i < RcCount; ++i)
        completed.ns[i] += recording.ns[i];
    completed.gpu_world += recording.gpu_world;
    completed.gpu_post += recording.gpu_post;
    completed.gpu_tail += recording.gpu_tail;
    completed.gpu_samples += recording.gpu_samples;
    if (elapsed > completed.peak_ns)
    {
        completed.peak_ns = elapsed;
        completed.peak_frame = recording.peak_frame;
        completed.peak_fence = recording.ns[RcFence];
        completed.peak_present = recording.ns[RcPresent];
    }
    ++completed.frames;
}

RenderCostScope::RenderCostScope(RenderCost cost) : kind(cost), start(SDL_GetTicksNS()) {}
RenderCostScope::~RenderCostScope()
{
    render_cost_add(kind, SDL_GetTicksNS() - start);
}

void renderer_take_costs(RenderCosts *out)
{
    std::lock_guard<std::mutex> lock(cost_mutex);
    *out = completed;
    completed = {};
}

static std::string s_device_name;

void RendererSetDeviceName(const char *name)
{
    s_device_name = name ? name : "";
}

const char *RendererGetDeviceName(void)
{
    return s_device_name.c_str();
}

int RendererInit(RendererType type)
{
    static int s_settings_initialised = 0;
    if (!s_settings_initialised) {
        RendererSettings_Reset();
        s_settings_initialised = 1;
    }

    if (s_active_renderer != nullptr)
        RendererShutdown();

    RendererType resolved = RendererResolveType(type);
    s_device_name.clear();
    IRenderer* rend = create_renderer(resolved);
    if (rend == nullptr)
    {
        ERRORLOG("Unknown renderer type %d", (int)type);
        return 0;
    }
    if (!rend->Init())
    {
        ERRORLOG("Renderer '%s' failed to initialise", rend->GetName());
        s_last_init_failure = (resolved == RENDERER_VULKAN) ? static_cast<RendererVulkan*>(rend)->FailReason()
                                                            : std::string("initialisation failed");
        delete rend;
        return 0;
    }
    s_active_renderer = rend;
    s_active_type     = resolved;
    if (s_have_last_palette)
        s_active_renderer->SetDisplayPalette(s_last_palette_rgb8);
    SYNCDBG(0, "Renderer backend '%s' active", rend->GetName());
    return 1;
}

void RendererShutdown(void)
{
    if (s_active_renderer == nullptr)
        return;
    s_active_renderer->Shutdown();
    memory_requested = false;
    render_memory_publish({});
    delete s_active_renderer;
    s_active_renderer = nullptr;
    s_active_type     = RENDERER_INVALID;
    s_frame_open      = false;
}

RendererType RendererGetActiveType(void)
{
    return s_active_type;
}

TbBool RendererIsGPUBackend(void)
{
    return (s_active_type == RENDERER_OPENGL || s_active_type == RENDERER_VULKAN) ? 1 : 0;
}

const unsigned char* RendererGetActivePalette(void)
{
    return LbPaletteGetReadonly();
}

// Palette channels are stored 6-bit (0..63) - because of VGA constraint, convert to 8-bit (0..255) for display.
TbResult RendererPaletteSet(unsigned char *palette)
{
    if (!lbScreenInitialised)
        return Lb_FAIL;
    TbResult ret = LbPaletteStore(palette);
    if (ret == Lb_SUCCESS)
    {
        const unsigned char* pal6 = LbPaletteGetReadonly();
        unsigned char rgb8[PALETTE_SIZE];
        for (int i = 0; i < PALETTE_SIZE; i++)
            rgb8[i] = RendererPaletteChannel8(pal6[i]);
        RendererSetDisplayPalette(rgb8);
        RendererSetPaletteForRenderers(pal6);
    }
    return ret;
}

void RendererSetDisplayPalette(const unsigned char *rgb8)
{
    memcpy(s_last_palette_rgb8, rgb8, PALETTE_SIZE);
    s_have_last_palette = true;
    if (s_active_renderer != nullptr)
        s_active_renderer->SetDisplayPalette(rgb8);
}

void RendererClearScreen(unsigned char colour)
{
    if (s_active_renderer != nullptr)
        s_active_renderer->ClearScreen(colour);
}

/* Test hook (Vulkan work, 2026-11-21): KFX_RENDER_SHOTS="120,300" saves the renderer's own screenshot of those
   presented frames as scrshots/rshot_<renderer>_<frame>.png, for comparing the renderers' pictures. */
static void render_shots_hook(void)
{
    static int s_parsed = 0;
    static std::vector<long> s_frames;
    static long s_count = 0;
    if (!s_parsed)
    {
        s_parsed = 1;
        const char* v = SDL_getenv("KFX_RENDER_SHOTS");
        while (v != nullptr && *v != '\0')
        {
            s_frames.push_back(strtol(v, (char**)&v, 10));
            while (*v == ',' || *v == ' ') v++;
        }
    }
    s_count++;
    if (s_frames.empty() || s_active_renderer == nullptr)
        return;
    for (long f : s_frames)
    {
        if (f != s_count)
            continue;
        char path[128];
        snprintf(path, sizeof(path), "scrshots/rshot_%s_%ld.png", s_active_renderer->GetName(), f);
        if (!s_active_renderer->ScheduleScreenshot(path, 1))
            WARNLOG("KFX_RENDER_SHOTS: the %s renderer takes no screenshots", s_active_renderer->GetName());
        else
            SYNCLOG("KFX_RENDER_SHOTS: frame %ld -> %s", f, path);
    }
}

void RendererPresentFrame(void)
{
    renderer_notice_draw(s_active_renderer ? s_active_renderer->GetName() : nullptr, s_fallback_note.c_str());
    render_shots_hook();
    if (s_active_renderer != nullptr) {
        s_active_renderer->PresentFrame();
    }
    LbMouseSetDrawPosition(nullptr);
}

TbBool RendererBeginFrame(void)
{
    if (!lbScreenInitialised || s_active_renderer == nullptr)
        return 0;
    if (!s_active_renderer->BeginFrame())
        return 0;
    s_frame_open = true;
    return 1;
}

TbBool RendererIsFrameOpen(void)
{
    return s_frame_open ? 1 : 0;
}

void RendererEndFrame(void)
{
    s_frame_open = false;
    if (s_active_renderer != nullptr)
        s_active_renderer->EndFrame();
}

TbBool RendererPresentImage(const struct RendererPresentImageDesc* desc)
{
    if (s_active_renderer == nullptr || desc == nullptr || desc->src == nullptr)
        return 0;
    return s_active_renderer->PresentImage(desc) ? 1 : 0;
}

void RendererPresentHugeSprite(const struct TbHugeSprite* spr, int32_t sp_len,
                               int32_t x_shift, int32_t y_shift, int32_t units_per_px)
{
    if (s_active_renderer != nullptr && spr != nullptr)
        s_active_renderer->PresentHugeSprite(spr, sp_len, x_shift, y_shift, units_per_px);
}

void RendererSubmitZoomBoxTiles(const unsigned short* tile_block_ids, int tiles_x, int tiles_y,
                                int dst_x, int dst_y, int tile_w, int tile_h)
{
    if (s_active_renderer != nullptr && tile_block_ids != nullptr)
        s_active_renderer->SubmitZoomBoxTiles(tile_block_ids, tiles_x, tiles_y,
                                              dst_x, dst_y, tile_w, tile_h);
}

TbBool RendererSubmitLandviewZoom(const unsigned char *src_buf, int src_w, int src_h,
                                  float center_map_x, float center_map_y,
                                  float screen_cx,    float screen_cy,
                                  float scale)
{
    if (s_active_renderer == nullptr || src_buf == nullptr)
        return 0;
    return s_active_renderer->SubmitLandviewZoom(src_buf, src_w, src_h, center_map_x, center_map_y,
                                                 screen_cx, screen_cy, scale) ? 1 : 0;
}

TbBool RendererCompositesMinimapBackground(void)
{
    return (s_active_renderer != nullptr) ? (TbBool)s_active_renderer->GetCapabilities().compositesMinimapBackground : 0;
}

TbBool RendererCanDraw(void)
{
    return (s_active_renderer != nullptr && s_active_renderer->CanDraw()) ? 1 : 0;
}

TbBool RendererCanPresent(void)
{
    return s_active_renderer != nullptr && s_active_renderer->CanPresent();
}

static TbBool s_renderer_paces_frames = 0;
TbBool RendererPacesFramesItself(void) { return s_renderer_paces_frames; }
void   RendererSetPacesFramesItself(TbBool on) { s_renderer_paces_frames = on ? 1 : 0; }

TbBool RendererScheduleScreenshot(const char* path, int fmt)
{
    return (s_active_renderer != nullptr) ? s_active_renderer->ScheduleScreenshot(path, fmt) : 0;
}

TbBool RendererSubmitUIImage(int slot, int32_t x, int32_t y, int32_t w, int32_t h, const unsigned char* rgba, uint32_t gen)
{
    return (s_active_renderer != nullptr) ? s_active_renderer->SubmitUIImage(slot, x, y, w, h, rgba, gen) : 0;
}

TbBool RendererSubmitUIImageSized(int slot, int32_t x, int32_t y, int32_t w, int32_t h, const unsigned char* rgba, uint32_t gen,
    int32_t dw, int32_t dh)
{
    return (s_active_renderer != nullptr) ? s_active_renderer->SubmitUIImageSized(slot, x, y, w, h, rgba, gen, dw, dh) : 0;
}

/******************************************************************************/
/* Fade-cache preservation / forced UI flip                                   */
/******************************************************************************/

static int s_fade_cache_preserve = 0;
static int s_force_ui_flip = 0;

void RendererPreserveFadeCache(int active)
{
    s_fade_cache_preserve = active;
}

int RendererIsFadeCachePreserved(void)
{
    return s_fade_cache_preserve;
}

void RendererForceUIFlipNextFrame(void)
{
    s_force_ui_flip = 1;
}

int RendererConsumeForceUIFlip(void)
{
    int v = s_force_ui_flip;
    s_force_ui_flip = 0;
    return v;
}

void RendererApplyPossessionPalette(long step, const unsigned char *main_palette)
{
    unsigned char palette[PALETTE_SIZE];
    for (int i = 0; i < PALETTE_COLORS; i++)
    {
        const unsigned char *src = &main_palette[3 * i];
        unsigned char       *dst = &palette[3 * i];
        unsigned long pix = ((step * (((long)src[0]) - 63)) / 120) + 63;
        if (pix > 63) pix = 63;
        dst[0] = (unsigned char)pix;
        pix = (step * ((long)src[1])) / 120;
        if (pix > 63) pix = 63;
        dst[1] = (unsigned char)pix;
        pix = (step * ((long)src[2])) / 120;
        if (pix > 63) pix = 63;
        dst[2] = (unsigned char)pix;
    }
    LbScreenWaitVbi();
    RendererPaletteSet(palette);
}

TbResult RendererSetupScreen(TbScreenMode mode, TbScreenCoord width, TbScreenCoord height,
    unsigned char *palette, short buffers_count, TbBool wscreen_vid)
{
    return LbScreenSetup(mode, width, height, palette, buffers_count, wscreen_vid);
}

TbResult RendererResetScreen(TbBool exiting_application)
{
    return LbScreenReset(exiting_application);
}

TbResult RendererScreenInitialize(void)
{
    return LbScreenInitialize();
}

TbResult RendererSetDoubleBuffering(TbBool state)
{
    return LbScreenSetDoubleBuffering(state);
}

TbBool RendererTextDrawResized(int posx, int posy, int units_per_px, const char *text)
{
    ITextRenderer* tr = (s_active_renderer != nullptr) ? s_active_renderer->GetTextRenderer() : nullptr;
    if (tr == nullptr)
        return false;
    return tr->DrawTextResized(posx, posy, units_per_px, text);
}

IUIRenderer* RendererGetActiveUIRenderer(void)
{
    return (s_active_renderer != nullptr) ? s_active_renderer->GetUIRenderer() : nullptr;
}

void RendererSetWorldOverlay(float ndc_z)
{
    IUIRenderer* ui = RendererGetActiveUIRenderer();
    if (ui != nullptr) ui->SetWorldOverlay(ndc_z);
}

void RendererClearWorldOverlay(void)
{
    IUIRenderer* ui = RendererGetActiveUIRenderer();
    if (ui != nullptr) ui->ClearWorldOverlay();
}

void RendererSetWorldOverlayFlat(float ndc_z)
{
    IUIRenderer* ui = RendererGetActiveUIRenderer();
    if (ui != nullptr) ui->SetWorldOverlayFlat(ndc_z);
}

void RendererClearWorldOverlayFlat(void)
{
    IUIRenderer* ui = RendererGetActiveUIRenderer();
    if (ui != nullptr) ui->ClearWorldOverlayFlat();
}

void RendererSetGameViewport(int x, int y, int w, int h)
{
    IUIRenderer* ui = RendererGetActiveUIRenderer();
    if (ui != nullptr) ui->SetGameViewport(x, y, w, h);
}

void RendererUpdateSlabTexture(const unsigned char* data, int dim)
{
    IUIRenderer* ui = RendererGetActiveUIRenderer();
    if (ui != nullptr) ui->UpdateSlabTexture(data, dim);
}

unsigned char RendererGetDrawColour(void) { return s_draw_colour; }
void RendererSetDrawColour(unsigned char colour) { s_draw_colour = colour; }

unsigned short RendererGetDrawFlags(void) { return s_draw_flags; }
void RendererSetDrawFlags(unsigned short flags) { s_draw_flags = flags; }
void RendererAddDrawFlags(unsigned short flags) { s_draw_flags |= flags; }
void RendererClearDrawFlags(unsigned short flags) { s_draw_flags &= ~flags; }
void RendererToggleDrawFlags(unsigned short flags) { s_draw_flags ^= flags; }

TbScreenCoord RendererPhysicalWidth(void)  { return lbDisplay.PhysicalScreenWidth;  }
TbScreenCoord RendererPhysicalHeight(void) { return lbDisplay.PhysicalScreenHeight; }
TbScreenCoord RendererScreenWidth(void)    { return lbDisplay.GraphicsScreenWidth;  }
TbScreenCoord RendererScreenHeight(void)   { return lbDisplay.GraphicsScreenHeight; }

void RendererApplySettings(const RendererSettings* s)
{
    if (!s) return;
    g_renderer_settings = *s;
}

const RendererSettings* RendererGetSettings(void)
{
    return &g_renderer_settings;
}

TbResult RendererPaletteGet(unsigned char *palette)
{
    return LbPaletteGet(palette);
}

static ICursorLayer* active_cursor_layer(void)
{
    return (s_active_renderer != nullptr) ? s_active_renderer->GetCursorLayer() : nullptr;
}

void CursorLayer_Draw(void)
{
    ICursorLayer* cursor = active_cursor_layer();
    if (cursor != nullptr)
        cursor->Draw();
}

void CursorLayer_Clear(void)
{
    ICursorLayer* cursor = active_cursor_layer();
    if (cursor != nullptr)
        cursor->Clear();
}

void CursorLayer_SubmitPointerSprite(const struct TbSprite* spr, int32_t x, int32_t y, int units_per_px)
{
    ICursorLayer* cursor = active_cursor_layer();
    if (cursor != nullptr)
        cursor->SubmitPointerSprite(spr, x, y, units_per_px);
}

/* Endless Keeper: the pointer's true-colour picture (PointerPicture.h); game thread */
static PointerPicture s_pointer_picture;
static uint32_t s_pointer_picture_gen = 0;

void RendererSetPointerPicture(const struct TbSprite* spr, const unsigned char* rgba, int w, int h, int hot_x, int hot_y,
    int draw_w)
{
    if ((spr == nullptr) || (rgba == nullptr) || (w <= 0) || (h <= 0) || (draw_w <= 0))
    {
        s_pointer_picture = PointerPicture();
        return;
    }
    PointerPicture& p = s_pointer_picture;
    if ((p.spr == spr) && (p.spr_w == (int)spr->SWidth) && (p.spr_h == (int)spr->SHeight) && (p.rgba == rgba)
        && (p.w == w) && (p.h == h) && (p.hot_x == hot_x) && (p.hot_y == hot_y) && (p.draw_w == draw_w))
        return; // (the same again: the made copy stays)
    p.spr = spr;
    p.spr_w = (int)spr->SWidth;
    p.spr_h = (int)spr->SHeight;
    p.rgba = rgba;
    p.w = w;
    p.h = h;
    p.hot_x = hot_x;
    p.hot_y = hot_y;
    p.draw_w = draw_w;
    p.gen = ++s_pointer_picture_gen;
}

const PointerPicture* RendererPointerPictureFor(const struct TbSprite* spr)
{
    const PointerPicture& p = s_pointer_picture;
    if ((spr == nullptr) || (p.spr != spr) || (p.rgba == nullptr) || ((int)spr->SWidth != p.spr_w)
        || ((int)spr->SHeight != p.spr_h))
        return nullptr;
    return &p;
}

static IWorldViewRenderer* active_world_renderer(void)
{
    return (s_active_renderer != nullptr) ? s_active_renderer->GetWorldViewRenderer() : nullptr;
}

void RendererSetPaletteForRenderers(const unsigned char* pal6)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->SetPaletteSource(pal6);
}

void WorldViewRenderer_BeginWorldPass(int w, int h, int vp_x, int vp_y)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->BeginWorldPass(w, h, vp_x, vp_y);
}

void WorldViewRenderer_DrawIsometricView(void)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->DrawIsometricView();
}

void WorldViewRenderer_DrawFrontView(struct Camera* cam)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->DrawFrontView(cam);
}

void RendererSubmitKeeperHandSprite(short x, short y, unsigned short kspr_base,
    short angle, unsigned char sprgroup, int32_t scale, TbDrawFlagsMask draw_flags)
{
    ICursorLayer* cursor = active_cursor_layer();
    if (cursor != nullptr)
        cursor->SubmitKeeperHandSprite(x, y, kspr_base, angle, sprgroup, scale, draw_flags);
}

void RendererAddWorldParticle(float sx, float sy, float size_px, int32_t bucket, float r, float g, float b, float a,
                              int additive)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->AddParticle(sx, sy, size_px, bucket, r, g, b, a, additive != 0);
}

void RendererAddShield(const ShieldVertex *grid, int slices, int stacks, float beat, float phase)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->AddShield(grid,slices,stacks,beat,phase);
}

void RendererAddWorldLight(float sx, float sy, float radius_px, int32_t bucket, float radius_world, float r, float g,
                           float b, float strength)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->AddLight(sx, sy, radius_px, bucket, radius_world, r, g, b, strength);
}

void RendererSetWaterMarks(const float* v, int n)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->SetWaterMarks(v, n);
}

void RendererSetWaterMap(const float* m9)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->SetWaterMap(m9);
}

void RendererSetVolumetricFog(const float* d, int n)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->SetVolumetricFog(d, n);
}

int RendererCreatureMeshesAvailable(void)
{
    IWorldViewRenderer* world = active_world_renderer();
    return ((world != nullptr) && world->CreatureMeshesAvailable()) ? 1 : 0;
}

void RendererSubmitCreatureMesh(const struct CreatureMeshDraw* d)
{
    IWorldViewRenderer* world = active_world_renderer();
    if ((world != nullptr) && (d != nullptr))
        world->AddCreatureMesh(*d);
}

void RendererSubmitCursorCreatureMesh(const struct CreatureMeshDraw* d)
{
    IWorldViewRenderer* world = active_world_renderer();
    if ((world != nullptr) && (d != nullptr))
        world->AddCursorCreatureMesh(*d);
}

void RendererBeginWorldSpriteCapture(int32_t bucket_idx)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->BeginWorldSpriteCapture(bucket_idx);
}

void RendererSubmitKeeperSprite(const struct SpriteScale* scale,
    const unsigned char* data, int src_w, int src_h, int32_t content_h,
    unsigned int draw_flags, const unsigned char* remap, int32_t sprite_id)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->SubmitKeeperSprite(scale, data, src_w, src_h,
                                  content_h, draw_flags, remap, sprite_id);
}

/******************************************************************************/
/* Sprite-owner tracking for the depth-fail creature outline                 */
/******************************************************************************/

static int s_current_sprite_owner         = -1;
static int s_current_sprite_wants_outline =  0;

static float s_current_sprite_light[4] = {0.0f, 0.0f, 0.0f, 0.0f};
static float s_current_sprite_glow[4] = {0.0f, 0.0f, 0.0f, 0.0f};

void RendererSetCurrentSpriteContext(int player_idx, int wants_outline)
{
    s_current_sprite_owner         = player_idx;
    s_current_sprite_wants_outline = wants_outline;
    s_current_sprite_light[0] = s_current_sprite_light[1] = s_current_sprite_light[2] = s_current_sprite_light[3] = 0.0f;
    s_current_sprite_glow[0] = s_current_sprite_glow[1] = s_current_sprite_glow[2] = s_current_sprite_glow[3] = 0.0f;
}

void RendererSetCurrentSpriteGlow(float r, float g, float b, float a)
{
    s_current_sprite_glow[0] = r;
    s_current_sprite_glow[1] = g;
    s_current_sprite_glow[2] = b;
    s_current_sprite_glow[3] = a;
}

void RendererGetCurrentSpriteGlow(float out[4])
{
    memcpy(out, s_current_sprite_glow, sizeof(s_current_sprite_glow));
}

void RendererSetCurrentSpriteLight(float x, float y, float z, float strength)
{
    s_current_sprite_light[0] = x;
    s_current_sprite_light[1] = y;
    s_current_sprite_light[2] = z;
    s_current_sprite_light[3] = strength;
}

void RendererGetCurrentSpriteLight(float out[4])
{
    memcpy(out, s_current_sprite_light, sizeof(s_current_sprite_light));
}

int RendererGetCurrentSpriteOwner(void)
{
    return s_current_sprite_owner;
}

int RendererGetCurrentSpriteWantsOutline(void)
{
    return s_current_sprite_wants_outline;
}

void RendererClearKeeperSpriteAtlas(void)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->ClearKeeperSpriteAtlas();
}

void RendererPreloadKeeperSpriteAtlas(void)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->PreloadKeeperSpriteAtlas();
}

static std::atomic<const char*> s_vram_log_when{nullptr};
static std::atomic<int> s_vram_log_delay{0};

void RendererTileSetChanged(int set)
{
    TileAtlas_SetChanged(set);
}

void RendererPrepareTileSet(int set)
{
    TileAtlas_SetLayer(set);
}

void RendererRequestVideoMemoryLog(const char* when, int delay_frames)
{
    s_vram_log_delay = (delay_frames > 0) ? delay_frames : 0;
    s_vram_log_when = when;
}

const char* RendererTakeVideoMemoryLogDue(void)
{
    if (s_vram_log_when.load() == nullptr)
        return nullptr;
    if (s_vram_log_delay.fetch_sub(1) > 0)
        return nullptr;
    return s_vram_log_when.exchange(nullptr);
}

void RendererUpdateAnimatedTiles(void)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world != nullptr)
        world->UpdateAnimatedTiles();
}

void RendererSubmitMapFadeStep(TbBool starting, float display_step, float warp_scale,
                               const unsigned char *ghost_table)
{
    if (s_active_renderer != nullptr)
        s_active_renderer->SubmitMapFadeStep(starting != 0, display_step, warp_scale, ghost_table);
}

void RendererBeginOverlayCapture(OverlayCaptureKind kind)
{
    if (s_active_renderer != nullptr)
        s_active_renderer->BeginOverlayCapture(kind);
}

void RendererEndOverlayCapture(OverlayCaptureKind kind)
{
    if (s_active_renderer != nullptr)
        s_active_renderer->EndOverlayCapture(kind);
}

TbBool MapFadePass_SupportsNativeResolution(void)
{
    return (s_active_renderer != nullptr) && s_active_renderer->MapFadeSupportsNativeResolution();
}

/******************************************************************************/
/* Zoom-box ambient state                                                     */
/******************************************************************************/

static struct { int x0, y0, x1, y1; int active; } s_zoom_box_screen_rect = { 0, 0, 0, 0, 0 };

void RendererSetZoomBoxScreenRect(int x0, int y0, int x1, int y1)
{
    s_zoom_box_screen_rect.x0 = x0;
    s_zoom_box_screen_rect.y0 = y0;
    s_zoom_box_screen_rect.x1 = x1;
    s_zoom_box_screen_rect.y1 = y1;
    s_zoom_box_screen_rect.active = 1;
}

void RendererClearZoomBoxScreenRect(void)
{
    s_zoom_box_screen_rect.active = 0;
}

int RendererPointInZoomBoxScreenRect(int x, int y)
{
    if (!s_zoom_box_screen_rect.active) return 0;
    return (x >= s_zoom_box_screen_rect.x0 && x < s_zoom_box_screen_rect.x1 &&
            y >= s_zoom_box_screen_rect.y0 && y < s_zoom_box_screen_rect.y1);
}

void RendererSubmitPossessionLens(long viewport_x, long viewport_y, long viewport_w, long viewport_h)
{
    IWorldViewRenderer* world = active_world_renderer();
    if (world == nullptr)
        return;

    // The world was drawn into a full-screen capture, so a command is always
    // submitted: without one the capture would never be composited into the
    // viewport.
    IRWorldLensCmd cmd;
    cmd.active = true;
    LensManager* lm = LensManager::GetInstance();
    if (lm != nullptr)
        lm->BuildActiveGPULensCmd(viewport_w, viewport_h, cmd);
    cmd.viewport_x = viewport_x;
    cmd.viewport_y = viewport_y;
    cmd.viewport_w = viewport_w;
    cmd.viewport_h = viewport_h;
    world->SubmitPossessionLens(cmd);
}
