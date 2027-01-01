#ifndef RENDERER_RENDERERMANAGER_H
#define RENDERER_RENDERERMANAGER_H

#include "bflib_basics.h"  // TbResult
#include "bflib_video.h"   // TbScreenMode, TbScreenCoord
#include "kfx/renderer/DrawState.h" // TbDrawFlagsMask

// RendererType/OverlayCaptureKind are C++ enums; C translation units see
// them as opaque ints.
#ifdef __cplusplus
#  include "kfx/renderer/IRenderer.h"
#else
typedef int RendererType;
#  define RENDERER_INVALID  (-1)
#  define RENDERER_AUTO     0
#  define RENDERER_SOFTWARE 1
#  define RENDERER_OPENGL   2
#  define RENDERER_VULKAN   3

typedef int OverlayCaptureKind;
#  define OVERLAY_CAPTURE_PARCHMENT 0
#  define OVERLAY_CAPTURE_SWIPE     1
#  define OVERLAY_CAPTURE_TOOLTIP   2
#endif

// UIRenderer_Submit*/Begin*/End* free-function wrappers, implemented in
// their own translation unit (RendererBridge_UI.cpp).
#include "kfx/renderer/RendererBridge_UI.h"

#ifdef __cplusplus
extern "C" {
#endif

// Lifecycle: initialise the requested backend (nonzero on success) / shut it down.
int          RendererInit(RendererType type);
void         RendererShutdown(void);
RendererType RendererGetActiveType(void);
/** The device actually chosen, recorded during backend initialisation while its context is current. */
void RendererSetDeviceName(const char *name);
const char *RendererGetDeviceName(void);
/** OpenGL or Vulkan: the GPU backends draw the same picture from the same IR. */
TbBool RendererIsGPUBackend(void);

RendererType RendererResolveType(RendererType requested);

/** The backend tried after `failed` (Vulkan -> OpenGL -> software; on Android straight to software). */
RendererType RendererFallbackAfter(RendererType failed);
/** A backend could not be used and `to` is tried next (logged; noted for the startup notice). */
void RendererNoteFallback(RendererType from, RendererType to, const char* reason);
/** Why the last RendererInit() failed. */
const char* RendererLastInitFailure(void);
/** "Vulkan unavailable" after a fallback, else "". */
const char* RendererFallbackNote(void);
/** Draws the startup notice (the renderer the game started on, top right, 4 s). renderer_notice.c */
void renderer_notice_draw(const char* renderer_name, const char* fallback_note);

// Window flags (KfxWindowFlags, bflib_video.h) required by a given backend --
// e.g. KFX_WF_OPENGL for RENDERER_OPENGL. Queried by
// LbScreenSetup() before the one-and-only SDL_CreateWindow() call, so the
// window is born with the correct flags instead of being destroyed and
// recreated later to add them.
unsigned int RendererGetRequiredWindowFlags(RendererType type);

// The currently-active 6-bit VGA palette (768 bytes) that indexed drawing samples.
const unsigned char* RendererGetActivePalette(void);

// Expands a 6-bit palette channel to 8 bits, the way the display palette does.
static inline unsigned char RendererPaletteChannel8(unsigned char v)
{
    return (unsigned char)((v * 255) / 63);
}

// Set / read back the active game palette (the seam entry points engine code uses).
TbResult RendererPaletteSet(unsigned char *palette);
TbResult RendererPaletteGet(unsigned char *palette);

// Apply an 8-bit RGB palette (256*3 bytes) directly to the display
void RendererSetDisplayPalette(const unsigned char *rgb8);

// Forward the raw 6-bit VGA palette to the active world-view renderer's
// SetPaletteSource() (keeper-sprite CLUT / outline colour resolution).
void RendererSetPaletteForRenderers(const unsigned char *pal6);

// Clear the whole display to a palette index.
void RendererClearScreen(unsigned char colour);

// Present the drawn frame to the window (blit draw surface + flip).
void RendererPresentFrame(void);

TbBool RendererBeginFrame(void);
void   RendererEndFrame(void);

// True between a successful RendererBeginFrame() and its RendererEndFrame().
TbBool RendererIsFrameOpen(void);

// Palette source for RendererPresentImageDesc::palette.
#define PRESENT_PALETTE_GAME     0  /* live game palette (default -- existing zero-initialised callers) */
#define PRESENT_PALETTE_EMBEDDED 1  /* per-present palette carried in embedded_palette (FMV, 256x4 BGRA) */

// Compositing behaviour for RendererPresentImageDesc::kind.
#define PRESENT_KIND_OPAQUE      0  /* whole-screen present: fills the dest rect, letterboxing
                                        (clearing) everything outside it too (default) */
#define PRESENT_KIND_TRANSPARENT 1  /* draws over whatever's already there; index 0 = see-through
                                        unless coverage below is set */
#define PRESENT_KIND_COMPOSITE   2  /* draws over whatever's already there, like TRANSPARENT, but
                                        index 0 is a literal opaque colour, not see-through -- for a
                                        sub-rect present (e.g. the parchment overhead map) that owns
                                        every pixel in its own rect and none outside it */

// Source pixel format for RendererPresentImageDesc::format. Only INDEXED8
// exists today (every present source -- FMV frames, splash bitmaps, the
// parchment background -- is 8-bit indexed); true-colour formats are future
// work, not scaffolded here.
#define PRESENT_FORMAT_INDEXED8  0

struct RendererPresentImageDesc {
    int dst_x, dst_y, dst_w, dst_h;
    const unsigned char* src;
    int src_pitch;
    int src_w, src_h;
    int format;                             /* PRESENT_FORMAT_* */
    int palette;                            /* PRESENT_PALETTE_* */
    const unsigned char* embedded_palette;  /* 256x4 BGRA, PRESENT_PALETTE_EMBEDDED only, else NULL */
    int kind;                               /* PRESENT_KIND_* */
    /* Optional, PRESENT_KIND_TRANSPARENT only: per-pixel opacity, src_w*src_h
       tightly packed (255 = opaque, 0 = transparent), same dimensions as
       src. NULL (default) keeps the index-0-key behaviour. Set this when the
       source legitimately paints with palette index 0 as an opaque colour
       (e.g. the landview window frame). */
    const unsigned char* coverage;
};
TbBool RendererPresentImage(const struct RendererPresentImageDesc* desc);

struct TbHugeSprite;
/** Draw a full-screen RLE huge sprite (the landview window frame) over
 *  whatever is already on screen. */
void RendererPresentHugeSprite(const struct TbHugeSprite* spr, int32_t sp_len,
                               int32_t x_shift, int32_t y_shift, int32_t units_per_px);

/** Draw the zoom box's terrain from texture-block-indexed tiles.
 *  @param tile_block_ids  tiles_x*tiles_y, row-major; 0xFFFF = unrevealed
 *                         (skipped -- caller draws those separately).
 *  @param dst_x/dst_y     Screen top-left of the tile grid (pixels).
 *  @param tile_w/tile_h   On-screen size of each tile (pixels). */
void RendererSubmitZoomBoxTiles(const unsigned short* tile_block_ids, int tiles_x, int tiles_y,
                                int dst_x, int dst_y, int tile_w, int tile_h);

/** Draw the landview zoom-in/out transition frame.
 *  @param src_buf     map_screen -- 8-bit indexed pixels (src_w x src_h).
 *                     Must stay unchanged for the duration of one zoom; it is
 *                     read again when the next zoom starts.
 *  @param center_map_x/y  Zoom centre, in source texel coordinates.
 *  @param screen_cx/cy    Zoom centre, in screen pixel coordinates (y-down).
 *  @param scale           Source texels per screen pixel (src_delta/256.0 in
 *                         frontzoom_to_point()'s own terms).
 *  @return true if the active backend drew the frame. */
TbBool RendererSubmitLandviewZoom(const unsigned char *src_buf, int src_w, int src_h,
                                  float center_map_x, float center_map_y,
                                  float screen_cx,    float screen_cy,
                                  float scale);

// Save the current frame to a file via the active backend (fmt: 1=PNG, 2=BMP).
TbBool RendererScheduleScreenshot(const char* path, int fmt);

/** Endless Keeper: a true-colour window (premultiplied RGBA, w x h, top row first) laid over this frame's UI, under
 *  the pointer (kfx/renderer/UIImage.h), in `slot` (0-3: drawn in that order; one slot a window). Call each frame it
 *  shows; its pixels are copied only when gen changes. False when the active backend cannot (software): draw the
 *  palette version instead. */
TbBool RendererSubmitUIImage(int slot, int32_t x, int32_t y, int32_t w, int32_t h, const unsigned char* rgba, uint32_t gen);
/** The same, drawn dw x dh, smoothly scaled by the GPU (the Pentagram's web while it zooms). */
TbBool RendererSubmitUIImageSized(int slot, int32_t x, int32_t y, int32_t w, int32_t h, const unsigned char* rgba, uint32_t gen,
    int32_t dw, int32_t dh);

/** True when the active backend composites the minimap over the panel
 *  artwork itself (draw-order layering) -- index 0 in its minimap buffer is
 *  transparent, so callers must draw black with another index.
 *  See IRenderer::BackendCapabilities::compositesMinimapBackground. */
TbBool RendererCompositesMinimapBackground(void);

/** True when draws made now reach the current frame: the software framebuffer
 *  is locked, or the backend records draws to render later. */
TbBool RendererCanDraw(void);
TbBool RendererCanPresent(void);
/** True when the renderer itself holds each frame to the screen's refresh (Android Vulkan with vsync: its swapchain
 *  waits for a free image, as an OpenGL swap does); the game's own frame-rate limiter then stays off. */
TbBool RendererPacesFramesItself(void);
void   RendererSetPacesFramesItself(TbBool on);

/** Tell the GPU renderer to preserve the last real frame's content across
 *  PresentFrame() (world/UI/image-present buffers not flipped, only the
 *  palette refreshed). Call with 1 before entering a blocking palette-
 *  fade loop, 0 after -- without it, a fade loop's repeated PresentFrame()
 *  calls advance to buffers nothing was freshly submitted into. */
void RendererPreserveFadeCache(int active);
int  RendererIsFadeCachePreserved(void);

/** Force the next PresentFrame() to perform a real flip even if
 *  RendererIsFadeCachePreserved() is currently true. One-shot: cleared as
 *  soon as it's consumed. Call whenever a player's view_type changes in a
 *  way that affects what the UI submits (set_player_mode(), player_data.c)
 *  so the new content commits to the read-side buffer before any subsequent
 *  fade-preserve window replays stale content over it. */
void RendererForceUIFlipNextFrame(void);
int  RendererConsumeForceUIFlip(void);

void RendererApplyPossessionPalette(long step, const unsigned char *main_palette);

// Screen lifecycle (window + draw surface).
TbResult RendererSetupScreen(TbScreenMode mode, TbScreenCoord width, TbScreenCoord height,
    unsigned char *palette, short buffers_count, TbBool wscreen_vid);
TbResult RendererResetScreen(TbBool exiting_application);
TbResult RendererScreenInitialize(void);
TbResult RendererSetDoubleBuffering(TbBool state);

/******************************************************************************/
/* Display property accessors                                                 */
/******************************************************************************/

/** Visible display width in pixels (window or fullscreen). */
TbScreenCoord RendererPhysicalWidth(void);

/** Visible display height in pixels (window or fullscreen). */
TbScreenCoord RendererPhysicalHeight(void);

/** Graphics buffer scanline width (pitch) in pixels.
 *  Use for pixel address arithmetic (ptr + y * stride + x). */
TbScreenCoord RendererScreenWidth(void);

/** Graphics buffer height in pixels. */
TbScreenCoord RendererScreenHeight(void);

TbBool RendererTextDrawResized(int posx, int posy, int units_per_px, const char *text);

struct TbSprite;
struct Camera;

unsigned char RendererGetDrawColour(void);
void RendererSetDrawColour(unsigned char colour);


void CursorLayer_Draw(void);
void CursorLayer_Clear(void);
void CursorLayer_SubmitPointerSprite(const struct TbSprite* spr, int32_t x, int32_t y, int units_per_px);
/** Endless Keeper (2026-12-07, the user: the main menu's cursor in high resolution): a true-colour picture that
 *  OpenGL and Vulkan draw in place of the pointer sprite `spr` (PointerPicture.h). `rgba` is premultiplied, w x h,
 *  top row first, and stays the caller's while it is set. It is drawn `draw_w` sprite units wide (scaled as the
 *  sprite: bigger with the resolution and UI_SCALE), its pixel (hot_x, hot_y) on the spot where the sprite's top-left
 *  corner would be drawn (the pointer's spot when the sprite's hotspot is 0,0). `spr` NULL takes it away. The
 *  software renderer keeps drawing the sprite. Game thread. */
void RendererSetPointerPicture(const struct TbSprite* spr, const unsigned char* rgba, int w, int h, int hot_x, int hot_y,
    int draw_w);
void RendererSubmitKeeperHandSprite(short x, short y, unsigned short kspr_base,
    short angle, unsigned char sprgroup, int32_t scale, TbDrawFlagsMask draw_flags);

void WorldViewRenderer_BeginWorldPass(int w, int h, int vp_x, int vp_y);
void WorldViewRenderer_DrawIsometricView(void);
void WorldViewRenderer_DrawFrontView(struct Camera* cam);


void RendererBeginWorldSpriteCapture(int32_t bucket_idx);
// scale = where the frame lands and where the content sits in it (SpriteScale.h).
// content_h = visible rows out of src_h for this draw (water/lava
// clipping) -- pass == src_h for "no clipping".
struct SpriteScale;
void RendererSubmitKeeperSprite(const struct SpriteScale* scale,
    const unsigned char* data, int src_w, int src_h, int32_t content_h,
    unsigned int draw_flags, const unsigned char* remap, int32_t sprite_id);

void RendererSetCurrentSpriteContext(int player_idx, int wants_outline);
int  RendererGetCurrentSpriteOwner(void);
int  RendererGetCurrentSpriteWantsOutline(void);
/** SPRITE_RELIEF: where the light on the sprite drawn next comes from, in screen space (x right, y down, z toward the
 *  viewer, unit length) and how strong it is (0..1). Reset by RendererSetCurrentSpriteContext. */
void RendererSetCurrentSpriteLight(float x, float y, float z, float strength);
void RendererGetCurrentSpriteLight(float out[4]);
/** Endless Keeper (Intimidation, 2026-12-11): a coloured edge along the outline of the sprite drawn next (rgb, strength
 *  0..1; 0: none). Reset by RendererSetCurrentSpriteContext. GL and Vulkan's batched sprites draw it. */
void RendererSetCurrentSpriteGlow(float r, float g, float b, float a);
void RendererGetCurrentSpriteGlow(float out[4]);

void RendererClearKeeperSpriteAtlas(void);
void RendererPreloadKeeperSpriteAtlas(void);

/** Re-upload the tile atlas's animated rows (lava, water, dig-tag
 *  cross-hatch). Call before drawing, after update_animating_texture_maps()
 *  reports changes. No-op when no renderer is active. */
void RendererUpdateAnimatedTiles(void);

/** Endless Keeper (2026-12-03): one "Video memory" log line from the GPU backend `delay_frames` presented frames from
 *  now (so the level's textures and targets are made first); `when` names the moment (a string literal). Any thread. */
/** Endless Keeper (2026-12-03): a tile set's pixels were (re)loaded; the GPU tile atlas uploads it again. Any thread. */
void RendererTileSetChanged(int set);
/** Reserve a layer so a prepared scenery set uploads before the camera arrives. */
void RendererPrepareTileSet(int set);
void RendererRequestVideoMemoryLog(const char* when, int delay_frames);
/** Render thread, once a frame: the `when` of a request that is due now (and takes it), else NULL. */
const char* RendererTakeVideoMemoryLogDue(void);

/** Endless Keeper (particles, world_particles.c): one soft dot in the 3D view at (sx, sy) view pixels, size_px
 *  across, at a sprite's bucket; colour r,g,b with strength a; additive (glow) or laid over (dust). */
void RendererAddWorldParticle(float sx, float sy, float size_px, int32_t bucket, float r, float g, float b, float a,
                              int additive);
/* Projected vertices in latitude rows, with true depth and world normals. */
struct ShieldVertex {
    float x,y,bucket;
    float nx,ny,nz;
    float facing;
};
void RendererAddShield(const struct ShieldVertex *grid, int slices, int stacks, float beat, float phase);

/** Endless Keeper (dynamic lighting, world_dynlight.c): one coloured light at (sx, sy) view pixels reaching
 *  radius_px on the screen and radius_world map units, at a sprite's bucket. */
void RendererAddWorldLight(float sx, float sy, float radius_px, int32_t bucket, float radius_world, float r, float g,
                           float b, float strength);
/** Endless Keeper (WATER_EFFECTS, 2026-12-02): where the ground under the 3D view lies, as a map from view pixels to
 *  map texels (32 a subtile): x = m6[0] vx + m6[1] vy + m6[2], y = m6[3] vx + m6[4] vy + m6[5]; NULL when unknown.
 *  The water's sheen and glints are laid on the ground with it, so they stay put as the view moves. */
void RendererSetWaterMarks(const float *v, int n); /* WATER_SHADER: n (at most 8) marks in the water: ground texels x, y;
                                                    z > 0 a shadow that strong, z < 0 a bubble -z through its life; w seed */
void RendererSetWaterMap(const float *m9);   /* 3x3, view pixels -> ground texels (x, y, w): x/w, y/w */
/** Endless Keeper (VOLUMETRIC_FOG, world_fog.c): this frame's fog data, n floats (world_fog.h WORLD_FOG_DATA). */
void RendererSetVolumetricFog(const float *d, int n);
struct CreatureMeshDraw;
/** Endless Keeper (CREATURE_MODELS, 2026-12-04): 1 when the world renderer draws creature models (OpenGL, Vulkan). */
int RendererCreatureMeshesAvailable(void);
/** Endless Keeper (CREATURE_MODELS): one creature drawn as its 3D model this frame (CreatureModel.h). */
void RendererSubmitCreatureMesh(const struct CreatureMeshDraw *d);
/** Endless Keeper: a creature the Hand holds, as its model (screen pixels; drawn with the cursor). */
void RendererSubmitCursorCreatureMesh(const struct CreatureMeshDraw *d);
void RendererSetWorldOverlay(float ndc_z);
void RendererClearWorldOverlay(void);
void RendererSetWorldOverlayFlat(float ndc_z);
void RendererClearWorldOverlayFlat(void);
void RendererSetGameViewport(int x, int y, int w, int h);

void RendererUpdateSlabTexture(const unsigned char* data, int dim);

void RendererSubmitPossessionLens(long viewport_x, long viewport_y, long viewport_w, long viewport_h);

/** @param ghost_table the 256x256 map-fade ghost table used for this transition. */
void RendererSubmitMapFadeStep(TbBool starting, float display_step, float warp_scale,
                               const unsigned char *ghost_table);
TbBool MapFadePass_SupportsNativeResolution(void);

// See OverlayCaptureKind's own comment (IRenderer.h) for each kind's caller.
void RendererBeginOverlayCapture(OverlayCaptureKind kind);
void RendererEndOverlayCapture(OverlayCaptureKind kind);

/******************************************************************************/
/* Zoom-box ambient state                                                     */
/******************************************************************************/

/** Screen-space rect of the active zoom box for the current frame. Set by
 *  draw_zoom_box() before terrain/things are submitted so draw_overhead_*
 *  can skip markers that fall inside the box. Half-open: [x0,x1) x [y0,y1). */
void RendererSetZoomBoxScreenRect(int x0, int y0, int x1, int y1);
void RendererClearZoomBoxScreenRect(void);
int  RendererPointInZoomBoxScreenRect(int x, int y);

// Current draw flags (TbDrawFlags bitmask) — ambient draw-call state, held off lbDisplay.
unsigned short RendererGetDrawFlags(void);
void RendererSetDrawFlags(unsigned short flags);   // = flags
void RendererAddDrawFlags(unsigned short flags);    // |= flags
void RendererClearDrawFlags(unsigned short flags);  // &= ~flags
void RendererToggleDrawFlags(unsigned short flags); // ^= flags

struct RendererSettings;
void RendererApplySettings(const struct RendererSettings* s);
const struct RendererSettings* RendererGetSettings(void);

#ifdef __cplusplus
}
#endif

#endif // RENDERER_RENDERERMANAGER_H
