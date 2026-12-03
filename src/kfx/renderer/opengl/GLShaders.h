#ifndef RENDERER_OPENGL_GLSHADERS_H
#define RENDERER_OPENGL_GLSHADERS_H

#include "KsprNeural.h"

/**
 * @brief Shader source code for the OpenGL renderer.
 * 
 * I really don't like this.
 * 
 * The eventual plan is the define shaders like this;;
 * 
 * inline constexpr std::string_view UI_VERTEX_SHADER = R"( 
 * foo...) and have a shader manager that can compile and cache them. 
 * This will allow us to have a single source of truth for shaders,
 *  and will also allow us to have a single place to manage shader compilation and caching.
 * 
 * It'll also allow us to implement a VFS and open up the possibility of having shaders be loaded from mod files
 */

constexpr const char* UI_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;
layout(location = 3) in float a_z;
uniform vec2 u_screen_size;
out vec2 v_uv;
out vec4 v_color;
void main()
{
    vec2 ndc;
    ndc.x = (a_pos.x / u_screen_size.x) * 2.0 - 1.0;
    ndc.y = 1.0 - (a_pos.y / u_screen_size.y) * 2.0;
    gl_Position = vec4(ndc, a_z, 1.0);
    v_uv = a_uv;
    v_color = a_color;
}
)glsl";

// Unit 0 = sprite atlas (R8 palette-index). Unit 1 = palette (256x1 RGBA8).
constexpr const char* UI_SPRITE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
in vec4 v_color;
uniform sampler2D u_sprite_atlas;
uniform sampler2D u_palette;
out vec4 fragColor;
void main()
{
    float idx = texture(u_sprite_atlas, v_uv).r;
    if (idx < (0.5 / 255.0)) discard;
    vec4 pal = texture(u_palette, vec2(idx, 0.5));
    fragColor = vec4(pal.rgb * v_color.rgb, v_color.a);
}
)glsl";

// Unit 0 = sprite atlas, mask-only (index 0 discarded); outputs flat vertex colour.
constexpr const char* UI_SPRITE_COLORED_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
in vec4 v_color;
uniform sampler2D u_sprite_atlas;
out vec4 fragColor;
void main()
{
    float idx = texture(u_sprite_atlas, v_uv).r;
    if (idx < (0.5 / 255.0)) discard;
    fragColor = v_color;
}
)glsl";

// Unit 0 = sprite atlas. Unit 1 = CLUT (256xN RGBA8).
// The CLUT row already contains the final current-palette colour for each
// source palette index, so this supports arbitrary 256-byte cmap tables.
constexpr const char* UI_CLUT_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
in vec4 v_color;
uniform sampler2D u_sprite_atlas;
uniform sampler2D u_clut;
uniform float u_clut_v;
out vec4 fragColor;
void main()
{
    float idx = texture(u_sprite_atlas, v_uv).r;
    if (idx < (0.5 / 255.0)) discard;
    vec4 color = texture(u_clut, vec2(idx, u_clut_v));
    fragColor = vec4(color.rgb * v_color.rgb, color.a * v_color.a);
}
)glsl";

// Unit 0 = sprite atlas. Unit 1 = palette. Unit 2 = fade table.
// pixmap.fade_tables is 64 rows x 256 columns (not 256 rows, unlike develop's
// table) -- u_remap_row indexes one of those 64 rows.
constexpr const char* UI_REMAP_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
in vec4 v_color;
uniform sampler2D u_sprite_atlas;
uniform sampler2D u_palette;
uniform sampler2D u_fade_table;
uniform float u_remap_row;
out vec4 fragColor;
void main()
{
    float idx_f = texture(u_sprite_atlas, v_uv).r;
    if (idx_f < (0.5 / 255.0)) discard;
    float remap_y = (u_remap_row + 0.5) / 64.0;
    float remapped_f = texture(u_fade_table, vec2(idx_f, remap_y)).r;
    vec4 pal = texture(u_palette, vec2(remapped_f, 0.5));
    fragColor = vec4(pal.rgb * v_color.rgb, v_color.a);
}
)glsl";

// Unit 0 = font atlas (R8 palette-index, same atlas as sprites -- glyphs are
// TbSprites too). Same shape as UI_SPRITE_FRAGMENT_SHADER.
constexpr const char* UI_FONT_FRAGMENT_SHADER = UI_SPRITE_FRAGMENT_SHADER;

constexpr const char* UI_SOLID_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec4 v_color;
out vec4 fragColor;
void main()
{
    fragColor = v_color;
}
)glsl";

// World rendering shaders (tile geometry only, no sprites/shadows)
constexpr const char* WORLD_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec3  a_pos;
layout(location = 1) in vec2  a_uv;
layout(location = 2) in float a_shade;
layout(location = 3) in vec2  a_stl;       // subtile coords for lightmap (mode 1)
layout(location = 4) in float a_camera_z;  // camera-space Z for perspective correction
layout(location = 5) in float a_layer;     // texture array layer (atlas variation)
layout(location = 6) in vec3  aWorldPos;   // pre-projection world-space position
layout(location = 7) in float a_tile;      // tile index within the atlas layer (+4096: lava, for the heat shimmer)
out vec2  v_uv;
out float v_shade;
out vec2  v_stl;
flat out float v_layer;
flat out int v_tile;
flat out float v_heat;
flat out float v_water;
flat out float v_plan;      // 1: a door plan's see-through cube (Endless Keeper)
noperspective out vec2 v_ndc;   // the point on the screen, straight across it (WATER_EFFECTS' ground map)
out vec3  vWorldPos;
void main()
{
    // Perspective-correct interpolation trick: multiply clip-space position by
    // camera_z (= gl_Position.w).  The rasterizer divides by w, restoring the
    // original NDC position, but now it also perspective-corrects all varyings
    // (v_uv, v_shade, v_stl) using the per-vertex w values.
    // When camera_z == 1.0 (unknown depth), this degrades to affine (no-op).
    float w = max(a_camera_z, 1.0);
    gl_Position = vec4(a_pos.xy * w, a_pos.z * w, w);
    v_uv        = a_uv;
    v_shade     = a_shade;
    v_stl       = a_stl;
    v_layer     = a_layer;
    int tile    = int(a_tile + 0.5);
    v_tile      = tile & 4095;
    v_heat      = ((tile & 4096) != 0) ? 1.0 : 0.0;
    v_water     = ((tile & 8192) != 0) ? 1.0 : 0.0;
    v_plan      = ((tile & 16384) != 0) ? 1.0 : 0.0;
    v_ndc       = a_pos.xy;
    vWorldPos   = aWorldPos;
}
)glsl";

constexpr const char* WORLD_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2  v_uv;                          // texel coords within the tile, wrapped below
in float v_shade;
in vec2  v_stl;                         // subtile coords [0..511], mode 1 only
flat in float v_layer;                  // texture array layer (atlas variation)
flat in int v_tile;                     // tile index within the layer
flat in float v_heat;                   // 1: lava (heat shimmer)
flat in float v_water;                  // 1: water (WATER_EFFECTS)
flat in float v_plan;                   // 1: a door plan's see-through cube (every other pixel left out)
noperspective in vec2 v_ndc;            // the point on the screen (NDC), for the water's ground map
in vec3  vWorldPos;                     // reserved for future dynamic lighting / shadow mapping
uniform sampler2DArray u_tile_atlas;    // R8 palette-index atlas array (unit 0)
uniform sampler2D  u_palette;           // RGBA8 256×1 palette (unit 1)
uniform usampler2D u_lightmap;          // R16UI subtile_lightness map (unit 2), mode 1
uniform sampler2D  u_fade_table;        // R8 256x64 fade/remap LUT (unit 3), palette mode
uniform float      u_fullbright;        // 0=normal shading, 1=bypass shade
uniform float      u_ambient;           // darkness floor added to shade [0,1]
uniform float      u_shade_scale;       // brightness multiplier (1.0=original)
uniform float      u_shade_gamma;       // shade curve exponent  (1.0=linear)
uniform int        u_lighting_mode;     // 0=software-accurate, 1=modern (Phase 3+)
uniform int        u_darkness_mode;     // 0=linear, 1=palette LUT, 2=animated fog
uniform int        u_tile_filter;       // 0=nearest, 1=palette-correct bilinear
uniform float      u_missing_tile;      // 1.0 = no valid atlas bound — show diagnostic
uniform float      u_time;             // seconds since start (fog animation)
uniform float      u_fog_speed;        // fog scroll speed multiplier
uniform float      u_fog_density;      // fog opacity [0,1]
uniform float      u_heat_mask;        // 1: lava writes alpha 0 (the heat shimmer's mask, Endless Keeper)
uniform float      u_shade_max;        // LINEAR: the brightest a shade goes (1; dynamic lighting 1.6, as the palette's bright rows)
uniform sampler2DArray u_tile_depth;   // R8 heights laid out as the atlas (unit 4; Endless Keeper RELIEF)
uniform float      u_relief;           // 0: off; else the relief's strength
uniform float      u_water;            // 0: off; else the water's ripples and glints (WATER_EFFECTS)
uniform vec3       u_water_mx;         // the ground under a point, in texels: x = dot(u_water_mx, (ndc, 1))
uniform vec3       u_water_my;         //   y = dot(u_water_my, (ndc, 1))
uniform float      u_water_mapped;     // 1: the map above is this frame's (2: and its grid drawn); 0: none (tile texels)
out vec4 fragColor;

// Simple 2D hash for procedural noise (fog mode)
float hash21(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

// Value noise with smooth interpolation
float noise2d(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);  // smoothstep
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

// Fractal Brownian Motion — 3 octaves
float fbm(vec2 p)
{
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 3; i++)
    {
        v += a * noise2d(p);
        p *= 2.0;
        a *= 0.5;
    }
    return v;
}

// Palette index of a tile texel. The coordinates wrap within the 32x32 tile, as the
// software rasteriser masks them, so scrolled liquid textures repeat.
float tile_index(ivec2 texel)
{
    int cols = textureSize(u_tile_atlas, 0).x / 32;
    ivec2 origin = ivec2(v_tile % cols, v_tile / cols) * 32;
    return texelFetch(u_tile_atlas, ivec3(origin + (texel & 31), int(v_layer + 0.5)), 0).r;
}

// Endless Keeper (RELIEF): the tile's relief shading code at a texel, wrapped as tile_index
float tile_height(ivec2 texel)
{
    int cols = textureSize(u_tile_atlas, 0).x / 32;
    ivec2 origin = ivec2(v_tile % cols, v_tile / cols) * 32;
    return texelFetch(u_tile_depth, ivec3(origin + (texel & 31), int(v_layer + 0.5)), 0).r;
}

// how a texel catches the light by its shape (ridges lighter, crevices darker, slopes facing up lighter): worked
// out once per texture on the CPU (TileDepth.cpp, Bake), 128 = unchanged; RELIEF_STEP = tile_depth::kStep
const float RELIEF_STEP = 0.8 / 127.0;
float relief_at(ivec2 t)
{
    float step = (tile_height(t) * 255.0 - 128.0) * RELIEF_STEP;
    return clamp(1.0 + u_relief * step, 0.55, 1.5);
}

// Endless Keeper (WATER_EFFECTS, 2026-12-02): water's texels sway (a few texels, waves whose whole-number frequencies
// repeat every 32 texels, so tiles meet without seams) and moving glints play over it, brighter where it is lit.
const float WATER_TAU = 6.2831853;
vec2 water_ripple(vec2 uv)
{
    vec2 p = uv * (WATER_TAU / 32.0);
    float a = sin(2.0 * p.y + u_time * 1.6) + 0.5 * sin(3.0 * p.x + 2.0 * p.y - u_time * 1.1);
    float b = sin(2.0 * p.x - u_time * 1.3) + 0.5 * sin(3.0 * p.y - p.x + u_time * 0.9);
    return vec2(a, b) * (0.55 * u_water);
}
// glints: small twinkles where two drifting noise layers are both high, on the water itself (q = the ground in texels,
// 32 a subtile), so they stay where they are as the view moves (2026-12-02: laid on the screen they slid with the camera
// as big pale shapes)
float water_glint(vec2 q)
{
    float n = noise2d(q / 7.0 + u_time * vec2(0.35, 0.12)) * noise2d(q / 5.0 - u_time * vec2(0.18, 0.31));
    return smoothstep(0.52, 0.80, n);
}

void main()
{
    // Endless Keeper: a door plan (placed, its box not yet brought) is drawn see-through: every other pixel (with
    // supersampling or anti-aliasing they blend into a half-transparent door), tinted pale blue at the end
    if ((v_plan > 0.5) && (((int(gl_FragCoord.x) + int(gl_FragCoord.y)) & 1) != 0))
        discard;
    // When the tile atlas slot is missing (atlas not yet loaded or variation out of
    // range), show a magenta/black checkerboard so the problem is immediately visible
    // rather than a silent black tile.
    if (u_missing_tile > 0.5)
    {
        ivec2 cell = ivec2(gl_FragCoord.xy / 8.0);
        fragColor  = ((cell.x + cell.y) & 1) == 0
                     ? vec4(1.0, 0.0, 1.0, 1.0)  // magenta
                     : vec4(0.0, 0.0, 0.0, 1.0);  // black
        return;
    }

    vec2 t_uv = v_uv;   // the texel position, swayed on water (WATER_EFFECTS)
    if ((v_water > 0.5) && (u_water > 0.0))
        t_uv += water_ripple(v_uv);

    // --- Compute raw shade (fade table row) ---
    // v_shade = (S>>16) / 32.0 where S = shade_intensity<<8.
    // This directly maps to fade table rows: 0.0 = row 0 (black),
    // 1.0 = row 32 (full brightness).  Used as-is for palette LUT modes.
    float raw_shade;
    if (u_lighting_mode == 0) {
        raw_shade = mix(v_shade, 1.0, u_fullbright);
    } else {
        vec2 lm_uv  = v_stl / vec2(511.0, 511.0);
        uint lm_raw = texture(u_lightmap, lm_uv).r;
        raw_shade = float(lm_raw) / 8192.0;
        raw_shade = mix(raw_shade, 1.0, u_fullbright);
    }

    // Pre-compute fade_v for palette-mode darkness so bilinear path can use it
    // per-neighbour without repeating the arithmetic.
    // Only valid when u_darkness_mode != 0 (avoids unit-3 access before load).
    float fade_v = 0.0;
    if (u_darkness_mode != 0)
    {
        float fade_row = raw_shade * 32.0;
        // pixmap.fade_tables is 64 rows x 256 columns (not 256 rows) --
        // matches UI_REMAP_FRAGMENT_SHADER's identical /64.0 normalisation.
        fade_v = (clamp(fade_row, 0.0, 63.0) + 0.5) / 64.0;
    }

    // --- Sample palette index from atlas (always needed) ---
    float pal_idx;  // raw palette index [0,1] from R8 atlas (nearest or non-bilinear)
    vec4  col;      // decoded RGBA colour (after palette lookup + optional shading)

    if (u_tile_filter == 1) {
        // Palette-correct bilinear: sample 4 neighbours, decode each, then lerp.
        vec2 px    = t_uv - 0.5;
        vec2 f     = fract(px);
        ivec2 base = ivec2(floor(px));
        float idx00 = tile_index(base);
        float idx10 = tile_index(base + ivec2(1, 0));
        float idx01 = tile_index(base + ivec2(0, 1));
        float idx11 = tile_index(base + ivec2(1, 1));

        if (u_darkness_mode != 0) {
            // Palette-mode darkness: shade each neighbour through the fade table
            // independently before blending.  This prevents shading discontinuities
            // at tile boundaries (the "crawling" artifact seen when idx00 alone was
            // used for the LUT, snapping to a new palette row on each texel crossing).
            float r00 = texture(u_fade_table, vec2(idx00, fade_v)).r;
            float r10 = texture(u_fade_table, vec2(idx10, fade_v)).r;
            float r01 = texture(u_fade_table, vec2(idx01, fade_v)).r;
            float r11 = texture(u_fade_table, vec2(idx11, fade_v)).r;
            vec4 c00 = texture(u_palette, vec2(r00, 0.5));
            vec4 c10 = texture(u_palette, vec2(r10, 0.5));
            vec4 c01 = texture(u_palette, vec2(r01, 0.5));
            vec4 c11 = texture(u_palette, vec2(r11, 0.5));
            col = mix(mix(c00, c10, f.x), mix(c01, c11, f.x), f.y);
        } else {
            vec4 c00 = texture(u_palette, vec2(idx00, 0.5));
            vec4 c10 = texture(u_palette, vec2(idx10, 0.5));
            vec4 c01 = texture(u_palette, vec2(idx01, 0.5));
            vec4 c11 = texture(u_palette, vec2(idx11, 0.5));
            col = mix(mix(c00, c10, f.x), mix(c01, c11, f.x), f.y);
        }
        pal_idx = idx00;  // kept for LINEAR shade multiply below
    } else {
        pal_idx = tile_index(ivec2(floor(t_uv)));
        col = texture(u_palette, vec2(pal_idx, 0.5));
    }

    // --- Palette fade-table lookup (PALETTE and FOG modes, nearest path only) ---
    // In the bilinear path (u_tile_filter == 1) each neighbour is already shaded
    // above, so col already contains the fully shaded and blended colour.
    // In the nearest path we do the LUT lookup here.
    // Only sampled when darkness_mode != LINEAR: avoids reading unit 3 when the
    // fade-table texture may not yet be loaded, which would produce undefined colours.
    // Replicates the software renderer's pixmap.fade_tables[] exactly:
    //   fade_tables[row * 256 + palette_index] → remapped palette index.
    // Row 0 = fully dark, row 32 = full brightness (identity).
    // The texture is 256 wide x 64 tall -- all 64 rows are fade data.
    float remapped = pal_idx;      // fallback for LINEAR mode: identity remap
    vec3 pal_color = col.rgb;      // fallback for LINEAR mode: direct colour
    if (u_darkness_mode != 0 && u_tile_filter != 1)
    {
        remapped   = texture(u_fade_table, vec2(pal_idx, fade_v)).r;
        pal_color  = texture(u_palette,    vec2(remapped, 0.5)).rgb;
    }
    else if (u_darkness_mode != 0)
    {
        // Bilinear path: col already contains the blended shaded colour.
        // pal_color mirrors col for the fog/overlay code below.
        pal_color = col.rgb;
    }

    // --- Apply darkness mode ---
    if (u_darkness_mode == 1)
    {
        // Palette LUT: exact software renderer output — no further processing.
        fragColor = vec4(pal_color, 1.0);
    }
    else if (u_darkness_mode == 2)
    {
        // Animated fog: uses the palette LUT as the base colour (preserving
        // the authentic green-tinted darkness), then overlays scrolling fog
        // in dark areas for atmosphere.
        float fog_mask = 1.0 - clamp(raw_shade, 0.0, 1.0);

        if (fog_mask > 0.01)
        {
            vec2 fog_uv = gl_FragCoord.xy * 0.008
                        + vec2(u_time * u_fog_speed * 0.4,
                               u_time * u_fog_speed * 0.25);
            float n = fbm(fog_uv);
            vec3 fog_color = vec3(0.06, 0.10, 0.06);
            float fog_alpha = smoothstep(0.25, 0.65, n) * fog_mask * u_fog_density;
            fragColor = vec4(mix(pal_color, fog_color, fog_alpha), 1.0);
        }
        else
        {
            fragColor = vec4(pal_color, 1.0);
        }
    }
    else
    {
        // LINEAR: classic linear RGB multiply with tuning knobs.
        float shade = max(raw_shade, u_ambient);
        shade = pow(clamp(shade * u_shade_scale, 0.0, max(u_shade_max, 1.0)), u_shade_gamma);
        fragColor = vec4(col.rgb * shade, 1.0);
    }
    if (u_relief > 0.0)
        fragColor.rgb *= relief_at(ivec2(floor(t_uv)));
    if ((v_water > 0.5) && (u_water > 0.0))
    {
        // the ground under this point in texels (the engine's map for this frame), else the tile's own texels
        vec3 p = vec3(v_ndc, 1.0);
        vec2 q = (u_water_mapped > 0.5) ? vec2(dot(u_water_mx, p), dot(u_water_my, p)) : t_uv;
        float sheen = noise2d(q / 70.0 + u_time * vec2(0.05, 0.03));
        fragColor.rgb *= 1.0 + u_water * 0.18 * (sheen - 0.45);
        float lit = clamp(raw_shade, 0.0, 1.0);
        fragColor.rgb += u_water * water_glint(q) * (0.12 * vec3(0.6, 0.75, 0.9) + 0.55 * fragColor.rgb) * (0.25 + 0.75 * lit);
        if (u_water_mapped > 1.5)   // KFX_WATER_DEBUG: the map's subtile grid
        {
            vec2 g = abs(fract(q / 32.0 + 0.5) - 0.5) * 32.0;
            if (min(g.x, g.y) < 0.7)
                fragColor.rgb = vec3(1.0, 0.0, 1.0);
            vec2 g5 = abs(fract(q / 160.0 + 0.5) - 0.5) * 160.0;   // and every 5 subtiles in cyan
            if (min(g5.x, g5.y) < 1.5)
                fragColor.rgb = vec3(0.0, 1.0, 1.0);
        }
    }
    if (v_plan > 0.5)
    {
        // a door plan's pale blue ghost, as an unarmed trap reads over the floor (the user, 2026-12-03)
        float lum = dot(fragColor.rgb, vec3(0.3, 0.5, 0.2));
        fragColor.rgb = mix(fragColor.rgb, lum * vec3(0.80, 0.95, 1.45) + vec3(0.03, 0.05, 0.10), 0.7);
    }
    if (u_heat_mask > 0.5)
        fragColor.a = 1.0 - v_heat;
}
)glsl";

// Keeper-sprite (creature/object) shaders. Every variant picks the source
// texel for a destination pixel with kspr_source_texel(), the GLSL form of
// sprite_scale_axis() in SpriteScale.h, so GL lands on the same pixels as the
// software scaling tables. The quad always covers whole pixels.
#define KSPR_SOURCE_TEXEL_GLSL R"glsl(
// local = position inside the quad in pixels; map = phase x/y, step x/y (16.16);
// src = content size in source pixels.
ivec2 kspr_source_texel(vec2 local, vec4 map, vec2 src, float flip)
{
    ivec2 q     = ivec2(floor(local));
    ivec2 phase = ivec2(map.xy);
    ivec2 step  = max(ivec2(map.zw), ivec2(1));
    ivec2 j     = max(((q + 1) << 16) - phase - 1, ivec2(0)) / step;
    ivec2 last  = max(ivec2(src) - 1, ivec2(0));
    j = min(j, last);
    if (flip > 0.5)
        j.x = last.x - j.x;
    return j;
}
)glsl"

// Edge smoothing (keeperfx.cfg EDGE_SMOOTHING=XBRZ, 2026-12-02; own code in the spirit of xBR/xBRZ and Scale2x, not
// their source): where a sprite is drawn enlarged, each screen pixel knows where inside its source texel it falls;
// when the two neighbours toward that corner match each other (by colour, or both clear) and not the texel, and the
// rule of Scale2x keeps lines and single pixels whole, the corner is cut along a diagonal, anti-aliased by how many
// texels a pixel covers. So stair-steps become slopes, along the outline too (clear counts as a colour).
// EDGE_SMOOTHING=NEURAL (2026-12-02): a small network trained on the game's own creature frames (halved, then given
// back; tools/sprite-upscaler/train_upscaler.py writes KsprNeural.h) looks at the 4x4 texels around the point and
// gives weights for the 2x2 whose centres surround it, so every answer is a mix of real neighbouring texels (no ringing,
// no new colours). Trained at 2x; drawn larger, its weights are sharpened (softmax temperature) to stay crisp.
// EDGE_SMOOTHING=CRISP (2026-12-03): each source texel is drawn as a sharp block and only the one screen pixel where
// two texels meet is a mix of them (by where the texel edge falls inside it), so enlarged art shows its real pixels
// without the smear of plain blending or the stair-step shimmer of nearest pixels; the outline is anti-aliased the same way.
// The shader defines vec4 kspr_px(ivec2 t) first: the texel's colour (rgb) and coverage (a, 0 or 1), clear outside.
#define KSPR_SMOOTH_GLSL KSPR_NEURAL_NET_GLSL R"glsl(
uniform float u_smooth;   // 0 off, 1 the corners rounded, 2 the same shown in magenta, 3 the neural upscaler, 4 crisp
vec2 kspr_source_frac(vec2 local, vec4 map, float flip)
{
    vec2 step = max(map.zw, vec2(1.0));
    vec2 s = ((local + 0.5) * 65536.0 - map.xy - 1.0) / step;  // at the pixel's middle, floor(s) is kspr_source_texel's
    vec2 f = fract(s);
    if (flip > 0.5)
        f.x = 1.0 - f.x;
    return f;
}
bool kspr_same(vec4 a, vec4 b)
{
    if ((a.a < 0.5) || (b.a < 0.5))
        return (a.a < 0.5) == (b.a < 0.5);
    vec3 d = a.rgb - b.rgb;
    return dot(d, d) < 0.025;
}
vec4 kspr_neural(ivec2 t, vec2 f, float tpp)
{
    vec2 p = vec2(t) + f - 0.5;   // in texel centres
    ivec2 q = ivec2(floor(p));
    vec2 g = p - vec2(q);
    vec4 n[16];
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
        {
            vec4 s = kspr_px(q + ivec2(x - 1, y - 1));
            n[y * 4 + x] = vec4(s.rgb * s.a, s.a);
        }
    vec4 l = kspr_neural_logits(n, g) / clamp(2.0 * tpp, 0.25, 1.0);
    vec4 w = exp(l - max(max(l.x, l.y), max(l.z, l.w)));
    vec4 r = (w.x * n[5] + w.y * n[6] + w.z * n[9] + w.w * n[10]) / (w.x + w.y + w.z + w.w);
    return (r.a > 0.001) ? vec4(r.rgb / r.a, r.a) : vec4(0.0);
}
vec4 kspr_crisp(ivec2 t, vec2 f, vec4 map)
{
    vec2 tp = 65536.0 / max(map.zw, vec2(1.0));   // source texels per screen pixel, each axis
    vec2 p = vec2(t) + f - 0.5;                    // in texel centres
    ivec2 q = ivec2(floor(p));
    vec2 w = clamp((p - vec2(q) - 0.5) / tp + 0.5, 0.0, 1.0);   // 0 or 1 except within one screen pixel of the edge
    vec4 a = kspr_px(q), b = kspr_px(q + ivec2(1, 0)), c = kspr_px(q + ivec2(0, 1)), d = kspr_px(q + ivec2(1, 1));
    vec4 r = mix(mix(vec4(a.rgb * a.a, a.a), vec4(b.rgb * b.a, b.a), w.x),
                 mix(vec4(c.rgb * c.a, c.a), vec4(d.rgb * d.a, d.a), w.x), w.y);
    return (r.a > 0.001) ? vec4(r.rgb / r.a, r.a) : vec4(0.0);
}
vec4 kspr_smooth(ivec2 t, vec2 f, vec4 c, vec4 map)
{
    float tpp = 65536.0 / max(min(map.z, map.w), 1.0);   // source texels per screen pixel (step = pixels per texel, 16.16)
    if ((u_smooth <= 0.0) || (tpp > 0.8))
        return c;
    if (u_smooth > 3.5)
        return kspr_crisp(t, f, map);
    if (u_smooth > 2.5)
        return kspr_neural(t, f, tpp);
    ivec2 sx = ivec2((f.x < 0.5) ? -1 : 1, 0);
    ivec2 sy = ivec2(0, (f.y < 0.5) ? -1 : 1);
    vec4 h = kspr_px(t + sx);
    vec4 v = kspr_px(t + sy);
    if (!kspr_same(h, v) || kspr_same(h, c))
        return c;
    if (kspr_same(v, kspr_px(t - sx)) || kspr_same(h, kspr_px(t - sy)))
        return c;
    float u = (f.x < 0.5) ? f.x : 1.0 - f.x;   // from the side toward h
    float w = (f.y < 0.5) ? f.y : 1.0 - f.y;   // from the side toward v
    // the slope: 45 degrees, or 2:1 where the other colour runs on along one side (as xBR's second level)
    bool along_h = kspr_same(h, kspr_px(t + sx - sy));   // it runs on past h, away from v: steep
    bool along_v = kspr_same(v, kspr_px(t + sy - sx));   // it runs on past v, away from h: shallow
    float e = u + w;
    if (along_h && !along_v)
        e = u + 0.5 * w;
    else if (along_v && !along_h)
        e = 0.5 * u + w;
    float k = 1.0 - smoothstep(0.5 - tpp, 0.5 + tpp, e);
    vec4 n = (h.a < 0.5) ? vec4(0.0) : vec4((h.rgb + v.rgb) * 0.5, 1.0);
    if ((u_smooth > 1.5) && (k > 0.01))
        return vec4(1.0, 0.0, 1.0, 1.0);   // KFX_EDGE_DEBUG: the rounded corners in magenta
    vec4 r = mix(vec4(c.rgb * c.a, c.a), vec4(n.rgb * n.a, n.a), k);   // premultiplied, so a clear side fades out
    return (r.a > 0.0) ? vec4(r.rgb / r.a, r.a) : vec4(0.0);
}
)glsl"

// Sprite relief (keeperfx.cfg SPRITE_RELIEF, 2026-12-02): the atlas's coverage byte carries an AI-made height per
// texel (SpriteDepth.cpp: 0 clear, 128 + height in half texels). The heights' slope at the point (central differences
// at the 4 texels around it, blended, so enlarged sprites shade smoothly) gives a normal in screen space; the light on
// this sprite (where the nearby lights are, engine_render.c) brightens the sides that face it and darkens the others,
// leaving surfaces that face the viewer as they were. The shader defines float kspr_ht(ivec2 t) first: the texel's
// height in texels, -1 where clear.
#define KSPR_RELIEF_GLSL R"glsl(
uniform float u_srelief;   // 0 off, else strength
float kspr_relief(ivec2 t, vec2 f, float flip, vec4 light)
{
    if ((u_srelief <= 0.0) || (light.w <= 0.0))
        return 1.0;
    vec2 p = vec2(t) + f - 0.5;
    ivec2 q = ivec2(floor(p));
    vec2 g = p - vec2(q);
    float h[16];
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            h[y * 4 + x] = kspr_ht(q + ivec2(x - 1, y - 1));
    vec2 d00 = vec2(h[6] - h[4], h[9] - h[1]);
    vec2 d10 = vec2(h[7] - h[5], h[10] - h[2]);
    vec2 d01 = vec2(h[10] - h[8], h[13] - h[5]);
    vec2 d11 = vec2(h[11] - h[9], h[14] - h[6]);
    vec2 grad = clamp(0.5 * mix(mix(d00, d10, g.x), mix(d01, d11, g.x), g.y), -2.5, 2.5);
    if (flip > 0.5)
        grad.x = -grad.x;
    vec3 n = normalize(vec3(-grad, 1.0));
    vec3 l = normalize(light.xyz);
    float d = dot(n, l) - l.z;   // 0 for a surface facing the viewer
    if (d < 0.0)
        d *= 0.6;                 // the far side darkens less than the near side brightens
    return clamp(1.0 + 0.8 * u_srelief * light.w * d, 0.6, 1.45);
}
)glsl"

#define KSPR_GLOW_GLSL R"glsl(
// Per-strength RGB step, (dR*4, dG*4, dB*4) / 255 from compute_alpha_tables().
// Black's step is subtracted.
const vec3 k_glow_step[8] = vec3[8](
    vec3(16.0, 16.0, 16.0) / 255.0,  // white:  dR=4, dG=4, dB=4
    vec3(24.0, 16.0,  0.0) / 255.0,  // yellow: dR=6, dG=4, dB=0
    vec3(24.0,  4.0,  4.0) / 255.0,  // red:    dR=6, dG=1, dB=1
    vec3( 8.0,  8.0, 24.0) / 255.0,  // blue:   dR=2, dG=2, dB=6
    vec3( 8.0, 24.0,  8.0) / 255.0,  // green:  dR=2, dG=6, dB=2
    vec3(12.0,  0.0, 12.0) / 255.0,  // purple: dR=3, dG=0, dB=3
    vec3( 8.0,  8.0,  8.0) / 255.0,  // black:  dR=-2, dG=-2, dB=-2
    vec3(24.0, 12.0,  4.0) / 255.0   // orange: dR=6, dG=3, dB=1
);
// False when the pixel isn't drawn by this pass; the darken pass draws only black.
bool kspr_glow_delta(int px, bool darken, mat3 palette_xform, out vec3 delta)
{
    delta = vec3(0.0);
    if (px < 1 || px > 64) return false;
    int code   = px - 1;
    int family = code / 8;
    int row    = code % 8;
    if (row == 0 || (family == 6) != darken) return false;
    delta = clamp(palette_xform * (k_glow_step[family] * float(row)), 0.0, 1.0);
    return true;
}
)glsl"

constexpr const char* KSPR_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec2  a_pos;
layout(location = 1) in vec2  a_local;  // position inside the quad, pixels
layout(location = 2) in vec4  a_map;    // phase x/y, step x/y
layout(location = 3) in vec2  a_src;    // src_w, content_h
layout(location = 4) in float a_flip;
uniform vec2  u_viewport;
uniform float u_z_ndc;
out vec2 v_local;
flat out vec4  v_map;
flat out vec2  v_src;
flat out float v_flip;
void main()
{
    vec2 ndc;
    ndc.x = a_pos.x / u_viewport.x * 2.0 - 1.0;
    ndc.y = 1.0 - a_pos.y / u_viewport.y * 2.0;
    gl_Position = vec4(ndc, u_z_ndc, 1.0);
    v_local = a_local;
    v_map   = a_map;
    v_src   = a_src;
    v_flip  = a_flip;
}
)glsl";

constexpr const char* KSPR_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_flip;
uniform sampler2D u_sprite;    // GL_RG8 palette index (R) + coverage (G), 256x256
uniform sampler2D u_palette;   // GL_RGBA8 colour table  (256x1)
uniform float     u_alpha;     // 1.0=solid, 0.5=transpar4, 0.25=transpar8
out vec4 fragColor;
vec4 kspr_px(ivec2 t)
{
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, ivec2(v_src))))
        return vec4(0.0);
    vec4 texel = texelFetch(u_sprite, t, 0);
    if (texel.g < 0.5)
        return vec4(0.0);
    return vec4(texture(u_palette, vec2(texel.r, 0.5)).rgb, 1.0);
}
uniform vec4 u_slight;   // SPRITE_RELIEF: the light's direction (screen) + strength
float kspr_ht(ivec2 t)
{
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, ivec2(v_src))))
        return -1.0;
    float v = texelFetch(u_sprite, t, 0).g * 255.0;   // 0 clear, 128 + half texels
    return (v < 127.5) ? -1.0 : (v - 128.0) * 0.5;
}
)glsl" KSPR_SOURCE_TEXEL_GLSL KSPR_SMOOTH_GLSL KSPR_RELIEF_GLSL R"glsl(
void main()
{
    ivec2 t = kspr_source_texel(v_local, v_map, v_src, v_flip);
    vec2 f = kspr_source_frac(v_local, v_map, v_flip);
    vec4 s = kspr_smooth(t, f, kspr_px(t), v_map);
    if (s.a < 0.01) discard;
    s.rgb *= kspr_relief(t, f, v_flip, u_slight);
    fragColor = vec4(s.rgb, u_alpha * s.a);
}
)glsl";

// Non-instanced glow fragment shader (see KSPR_GLOW_GLSL). Reuses KSPR_VERTEX_SHADER.
// Drawn with glBlendFunc(GL_ONE, GL_ONE): added, or reverse-subtracted when u_darken is set.
constexpr const char* KSPR_GLOW_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_flip;
uniform sampler2D u_sprite;
// Glow steps are engine-palette colours; this moves them into the palette drawn with.
uniform mat3 u_palette_xform;
uniform bool u_darken;
out vec4 fragColor;
)glsl" KSPR_SOURCE_TEXEL_GLSL KSPR_GLOW_GLSL R"glsl(
void main()
{
    int px = int(texelFetch(u_sprite, kspr_source_texel(v_local, v_map, v_src, v_flip), 0).r * 255.0 + 0.5);
    vec3 delta;
    if (!kspr_glow_delta(px, u_darken, u_palette_xform, delta)) discard;
    fragColor = vec4(delta, u_darken ? 0.0 : 1.0);
}
)glsl";


// Endless Keeper (2026-12-03): the sprite pages. A frame's place (where the layer number used to go) is
// page * 4096 + cell row * 64 + cell column, in cells of 16 texels (SpriteCells.h); its texels start there.
#define KSPR_PLACE_GLSL R"glsl(
ivec3 kspr_place(float place)
{
    int p = int(place + 0.5);
    return ivec3((p & 63) * 16, ((p >> 6) & 63) * 16, p >> 12);
}
vec4 kspr_page_texel(float place, ivec2 t)
{
    ivec3 at = kspr_place(place);
    return texelFetch(u_sprite, ivec3(at.xy + t, at.z), 0);
}
)glsl"

// Atlas variant: u_sprite is the sprite pages (GL_TEXTURE_2D_ARRAY);
// u_layer is the frame's place in them (KSPR_PLACE_GLSL).
constexpr const char* KSPR_ARRAY_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_flip;
uniform sampler2DArray u_sprite;   // the sprite pages: GL_RG8 (index, coverage), frames side by side
uniform sampler2D      u_clut;     // GL_RGBA8 256xN CLUT -- row 0=identity, rows 1..N-1=remaps
uniform float          u_alpha;    // 1.0=solid, 0.5=transpar4, 0.25=transpar8
uniform float          u_layer;    // the frame's place in the pages
uniform float          u_clut_v;   // V texcoord selecting the CLUT row
out vec4 fragColor;
)glsl" KSPR_PLACE_GLSL R"glsl(
vec4 kspr_px(ivec2 t)
{
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, ivec2(v_src))))
        return vec4(0.0);
    vec4 texel = kspr_page_texel(u_layer, t);
    if (texel.g < 0.5)
        return vec4(0.0);
    return vec4(texture(u_clut, vec2(texel.r, u_clut_v)).rgb, 1.0);
}
uniform vec4 u_slight;   // SPRITE_RELIEF: the light's direction (screen) + strength
float kspr_ht(ivec2 t)
{
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, ivec2(v_src))))
        return -1.0;
    float v = kspr_page_texel(u_layer, t).g * 255.0;   // 0 clear, 128 + half texels
    return (v < 127.5) ? -1.0 : (v - 128.0) * 0.5;
}
)glsl" KSPR_SOURCE_TEXEL_GLSL KSPR_SMOOTH_GLSL KSPR_RELIEF_GLSL R"glsl(
void main()
{
    ivec2 t = kspr_source_texel(v_local, v_map, v_src, v_flip);
    vec4 texel = kspr_page_texel(u_layer, t);
    vec4 color = texture(u_clut, vec2(texel.r, u_clut_v));
    vec4 c = vec4(color.rgb, (texel.g < 0.5) ? 0.0 : 1.0);
    vec2 f = kspr_source_frac(v_local, v_map, v_flip);
    vec4 s = kspr_smooth(t, f, c, v_map);
    if (s.a < 0.01) discard;
    s.rgb *= kspr_relief(t, f, v_flip, u_slight);
    fragColor = vec4(s.rgb, ((c.a > 0.5) ? color.a : 1.0) * u_alpha * s.a);
}
)glsl";

// Array-atlas variant of the glow shader -- glow sprites cached in atlas.
constexpr const char* KSPR_ARRAY_GLOW_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_flip;
uniform sampler2DArray u_sprite;
uniform float          u_layer;
// Glow steps are engine-palette colours; this moves them into the palette drawn with.
uniform mat3 u_palette_xform;
uniform bool u_darken;
out vec4 fragColor;
)glsl" KSPR_PLACE_GLSL KSPR_SOURCE_TEXEL_GLSL KSPR_GLOW_GLSL R"glsl(
void main()
{
    ivec2 t = kspr_source_texel(v_local, v_map, v_src, v_flip);
    int px = int(kspr_page_texel(u_layer, t).r * 255.0 + 0.5);
    vec3 delta;
    if (!kspr_glow_delta(px, u_darken, u_palette_xform, delta)) discard;
    fragColor = vec4(delta, u_darken ? 0.0 : 1.0);
}
)glsl";

// Depth-fail outline shaders -- draw a flat owner-colour silhouette
// only where the creature sprite is occluded by geometry (depth test =
// GL_GREATER, set at the draw call site, not here).
constexpr const char* KSPR_OUTLINE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_flip;
uniform sampler2D u_sprite;
uniform vec4      u_outline_color;
out vec4 fragColor;
)glsl" KSPR_SOURCE_TEXEL_GLSL R"glsl(
void main()
{
    if (texelFetch(u_sprite, kspr_source_texel(v_local, v_map, v_src, v_flip), 0).g < 0.5) discard;
    fragColor = u_outline_color;
}
)glsl";

// Array-atlas variant of the outline shader (sampler2DArray).
constexpr const char* KSPR_ARRAY_OUTLINE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_flip;
uniform sampler2DArray u_sprite;
uniform float          u_layer;
uniform vec4           u_outline_color;
out vec4 fragColor;
)glsl" KSPR_PLACE_GLSL KSPR_SOURCE_TEXEL_GLSL R"glsl(
void main()
{
    ivec2 t = kspr_source_texel(v_local, v_map, v_src, v_flip);
    if (kspr_page_texel(u_layer, t).g < 0.5) discard;
    fragColor = u_outline_color;
}
)glsl";

// Edge-detect variant of the outline shader (sampler2D). Emits outline
// colour only at sprite boundary pixels (where at least one cardinal
// neighbouring source texel is transparent).
constexpr const char* KSPR_EDGE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_flip;
uniform sampler2D u_sprite;
uniform vec4      u_outline_color;
out vec4 fragColor;
const float kThr = 0.5;
)glsl" KSPR_SOURCE_TEXEL_GLSL R"glsl(
float coverage(ivec2 t)
{
    ivec2 size = textureSize(u_sprite, 0);
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, size)))
        return 0.0;
    return texelFetch(u_sprite, t, 0).g;
}
void main()
{
    ivec2 t = kspr_source_texel(v_local, v_map, v_src, v_flip);
    if (coverage(t) < kThr) discard;
    if (coverage(t + ivec2(-1, 0)) >= kThr && coverage(t + ivec2(1, 0)) >= kThr &&
        coverage(t + ivec2(0, -1)) >= kThr && coverage(t + ivec2(0, 1)) >= kThr) discard;
    fragColor = u_outline_color;
}
)glsl";

// Edge-detect variant -- array-atlas (sampler2DArray + u_layer).
constexpr const char* KSPR_ARRAY_EDGE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_flip;
uniform sampler2DArray u_sprite;
uniform float          u_layer;
uniform vec4           u_outline_color;
out vec4 fragColor;
const float kThr = 0.5;
)glsl" KSPR_PLACE_GLSL KSPR_SOURCE_TEXEL_GLSL R"glsl(
float coverage(ivec2 t)
{
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, ivec2(v_src))))
        return 0.0;   // past the frame lie other frames
    return kspr_page_texel(u_layer, t).g;
}
void main()
{
    ivec2 t = kspr_source_texel(v_local, v_map, v_src, v_flip);
    if (coverage(t) < kThr) discard;
    if (coverage(t + ivec2(-1, 0)) >= kThr && coverage(t + ivec2(1, 0)) >= kThr &&
        coverage(t + ivec2(0, -1)) >= kThr && coverage(t + ivec2(0, 1)) >= kThr) discard;
    fragColor = u_outline_color;
}
)glsl";

constexpr const char* KSPR_INST_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec2 a_corner;  // unit quad corner, (0,0)..(1,1)
layout(location = 1) in vec4 a_rect;    // instance: dst x, y, w, h (whole screen px)
layout(location = 2) in vec2 a_src;     // instance: src_w, content_h
layout(location = 3) in vec4 a_misc;    // instance: place in the sprite pages, clut_v, alpha, z_ndc
layout(location = 4) in uint a_flags;   // instance: bit0 = flip_h, bit1 = glow, bit2 = darken pass
layout(location = 5) in vec4 a_map;     // instance: phase x/y, step x/y
layout(location = 6) in vec4 a_light;   // instance: SPRITE_RELIEF light direction (screen) + strength
uniform vec2 u_viewport;
out vec2 v_local;
flat out vec4 v_map;
flat out vec2 v_src;
flat out vec3 v_lca;    // place, clut_v, alpha
flat out uint v_flags;
flat out vec4 v_light;
void main()
{
    vec2 px = a_rect.xy + a_corner * a_rect.zw;
    vec2 ndc;
    ndc.x = px.x / u_viewport.x * 2.0 - 1.0;
    ndc.y = 1.0 - px.y / u_viewport.y * 2.0;
    gl_Position = vec4(ndc, a_misc.w, 1.0);
    v_local = a_corner * a_rect.zw;
    v_map   = a_map;
    v_src   = a_src;
    v_lca   = a_misc.xyz;
    v_flags = a_flags;
    v_light = a_light;
}
)glsl";

constexpr const char* KSPR_INST_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4 v_map;
flat in vec2 v_src;
flat in vec3 v_lca;    // place, clut_v, alpha
flat in uint v_flags;  // bit0 = flip_h, bit1 = glow, bit2 = darken pass
flat in vec4 v_light;  // SPRITE_RELIEF light direction (screen) + strength
uniform sampler2DArray u_sprite;   // the sprite pages: GL_RG8 (index, coverage), frames side by side
uniform sampler2D      u_clut;     // 256xN CLUT -- row 0 identity, rows 1..N remaps
// Glow steps are engine-palette colours; this moves them into the palette drawn with.
uniform mat3 u_palette_xform;
out vec4 fragColor;
)glsl" KSPR_PLACE_GLSL R"glsl(
vec4 kspr_px(ivec2 t)
{
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, ivec2(v_src))))
        return vec4(0.0);
    vec4 texel = kspr_page_texel(v_lca.x, t);
    if (texel.g < 0.5)
        return vec4(0.0);
    return vec4(texture(u_clut, vec2(texel.r, v_lca.y)).rgb, 1.0);
}
float kspr_ht(ivec2 t)
{
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, ivec2(v_src))))
        return -1.0;
    float v = kspr_page_texel(v_lca.x, t).g * 255.0;   // 0 clear, 128 + half texels
    return (v < 127.5) ? -1.0 : (v - 128.0) * 0.5;
}
)glsl" KSPR_SOURCE_TEXEL_GLSL KSPR_GLOW_GLSL KSPR_SMOOTH_GLSL KSPR_RELIEF_GLSL R"glsl(
void main()
{
    float flip = ((v_flags & 1u) != 0u) ? 1.0 : 0.0;
    ivec2 t = kspr_source_texel(v_local, v_map, v_src, flip);
    vec4 texel = kspr_page_texel(v_lca.x, t);
    float idx = texel.r;
    if ((v_flags & 2u) != 0u)
    {
        // Glow: alpha 0 makes (ONE, ONE_MINUS_SRC_ALPHA) act as (ONE, ONE).
        // The darken pass is drawn with a reverse-subtract blend.
        vec3 delta;
        if (!kspr_glow_delta(int(idx * 255.0 + 0.5), (v_flags & 4u) != 0u, u_palette_xform, delta)) discard;
        fragColor = vec4(delta, 0.0);
    }
    else
    {
        vec4 c = texture(u_clut, vec2(idx, v_lca.y));
        vec4 own = vec4(c.rgb, (texel.g < 0.5) ? 0.0 : 1.0);
        vec2 f = kspr_source_frac(v_local, v_map, flip);
        vec4 s = kspr_smooth(t, f, own, v_map);
        if (s.a < 0.01) discard;
        s.rgb *= kspr_relief(t, f, flip, v_light);
        float a = ((own.a > 0.5) ? c.a : 1.0) * v_lca.z * s.a;
        fragColor = vec4(s.rgb * a, a);  // premultiplied
    }
}
)glsl";

// Instanced depth-fail outline: flat owner colour where the sprite
// is behind geometry (drawn with glDepthFunc(GL_GREATER) before the main
// instanced pass -- see flush_keeper_sprite_instances()).
constexpr const char* KSPR_INST_OUTLINE_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec2 a_corner;
layout(location = 1) in vec4 a_rect;
layout(location = 2) in vec2 a_src;
layout(location = 3) in vec3 a_lzf;     // instance: place in the sprite pages, z_ndc, flip (0/1)
layout(location = 4) in vec4 a_color;   // instance: outline rgba
layout(location = 5) in vec4 a_map;
uniform vec2 u_viewport;
out vec2 v_local;
flat out vec4  v_map;
flat out vec2  v_src;
flat out float v_layer;
flat out float v_flip;
flat out vec4  v_color;
void main()
{
    vec2 px = a_rect.xy + a_corner * a_rect.zw;
    vec2 ndc;
    ndc.x = px.x / u_viewport.x * 2.0 - 1.0;
    ndc.y = 1.0 - px.y / u_viewport.y * 2.0;
    gl_Position = vec4(ndc, a_lzf.y, 1.0);
    v_local = a_corner * a_rect.zw;
    v_map   = a_map;
    v_src   = a_src;
    v_layer = a_lzf.x;
    v_flip  = a_lzf.z;
    v_color = a_color;
}
)glsl";

constexpr const char* KSPR_INST_OUTLINE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_layer;
flat in float v_flip;
flat in vec4  v_color;
uniform sampler2DArray u_sprite;
out vec4 fragColor;
)glsl" KSPR_PLACE_GLSL KSPR_SOURCE_TEXEL_GLSL R"glsl(
void main()
{
    ivec2 t = kspr_source_texel(v_local, v_map, v_src, v_flip);
    if (kspr_page_texel(v_layer, t).g < 0.5) discard;
    fragColor = vec4(v_color.rgb * v_color.a, v_color.a);  // premultiplied
}
)glsl";

// Instanced edge-detect: only emit colour at sprite boundary pixels.
// Shares the same vertex shader and VAO as the instanced outline.
constexpr const char* KSPR_INST_EDGE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_local;
flat in vec4  v_map;
flat in vec2  v_src;
flat in float v_layer;
flat in float v_flip;
flat in vec4  v_color;
uniform sampler2DArray u_sprite;
out vec4 fragColor;
const float kThr = 0.5;
)glsl" KSPR_PLACE_GLSL KSPR_SOURCE_TEXEL_GLSL R"glsl(
float coverage(ivec2 t)
{
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, ivec2(v_src))))
        return 0.0;   // past the frame lie other frames
    return kspr_page_texel(v_layer, t).g;
}
void main()
{
    ivec2 t = kspr_source_texel(v_local, v_map, v_src, v_flip);
    if (coverage(t) < kThr) discard;
    if (coverage(t + ivec2(-1, 0)) >= kThr && coverage(t + ivec2(1, 0)) >= kThr &&
        coverage(t + ivec2(0, -1)) >= kThr && coverage(t + ivec2(0, 1)) >= kThr) discard;
    fragColor = vec4(v_color.rgb * v_color.a, v_color.a);  // premultiplied
}
)glsl";

// Creature-shadow shaders. Samples the same GL_TEXTURE_2D_ARRAY
// the keeper-sprite atlas already builds (resolve_atlas_layer(), shared
// cache) as a binary silhouette mask, discarding transparent texels the
// same way KSPR_ARRAY_FRAGMENT_SHADER does. Where the mask is solid, the
// draw call (glBlendFunc(GL_ZERO, GL_SRC_COLOR)) multiplies the
// destination colour by this shader's output -- an approximation of
// trig_render_md10's destination-dependent palette darken (software has
// no RGBA framebuffer to sample the same way; see the .cpp file header).
constexpr const char* SHADOW_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec2  a_pos;     // screen px
layout(location = 1) in vec2  a_uv;      // within the frame, in page units (texels / 1024)
layout(location = 2) in float a_layer;   // the frame's place in the sprite pages
layout(location = 3) in float a_z_ndc;
layout(location = 4) in float a_darken;  // 0=no shadow, 1=fully black
layout(location = 5) in vec3  a_soft;    // the sprite's last u and v in the atlas, softness (0 = hard; SOFT_SHADOWS)
uniform vec2 u_viewport;
out vec2 v_uv;
flat out float v_layer;
flat out float v_darken;
flat out vec3 v_soft;
void main()
{
    float ndc_x = a_pos.x / u_viewport.x * 2.0 - 1.0;
    float ndc_y = 1.0 - a_pos.y / u_viewport.y * 2.0;
    gl_Position = vec4(ndc_x, ndc_y, a_z_ndc, 1.0);
    v_uv = a_uv;
    v_layer = a_layer;
    v_darken = a_darken;
    v_soft = a_soft;
}
)glsl";

// Soft shadows (keeperfx.cfg SOFT_SHADOWS, 2026-12-02): the silhouette is sampled 16 times round each pixel (a golden
// angle spiral) and the cover darkens, so the edge is a blur; sharp at the creature's feet (v = the sprite's last row)
// and wider and fainter toward the shadow's far end, like light from a lamp of some size. The quad was widened to make
// room (soften_shadow_quad); outside the sprite counts as clear.
constexpr const char* SHADOW_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
flat in float v_layer;
flat in float v_darken;
flat in vec3 v_soft;
uniform sampler2DArray u_sprite;
out vec4 fragColor;
)glsl" KSPR_PLACE_GLSL R"glsl(
const float kPageTexel = 1.0 / 1024.0;
float shadow_cover(vec2 q, vec2 last)
{
    if ((q.x < 0.0) || (q.y < 0.0) || (q.x > last.x) || (q.y > last.y))
        return 0.0;   // past the frame lie other frames
    ivec3 at = kspr_place(v_layer);
    return step(0.5, texture(u_sprite, vec3(vec2(at.xy) * kPageTexel + q, float(at.z))).g);
}
float shadow_mask(vec2 q)
{
    return shadow_cover(q, v_soft.xy);
}
void main()
{
    if (v_soft.z <= 0.0)
    {
        if (shadow_cover(v_uv, v_soft.xy + vec2(kPageTexel)) < 0.5) discard;   // (its last texel row and column too)
        float keep = 1.0 - v_darken;
        fragColor = vec4(keep, keep, keep, 1.0);
        return;
    }
    float far_t = clamp(1.0 - v_uv.y / max(v_soft.y, 1e-4), 0.0, 1.0);
    float r = v_soft.z * (0.02 + 0.12 * far_t) * max(v_soft.x, v_soft.y);
    float cov = 2.0 * shadow_mask(v_uv);
    for (int i = 0; i < 16; i++)
    {
        float a = float(i) * 2.39996;
        float d = sqrt((float(i) + 0.5) / 16.0);
        cov += shadow_mask(v_uv + vec2(cos(a), sin(a)) * (d * r));
    }
    cov /= 18.0;
    float dark = min(v_darken * cov * (1.25 - 0.6 * far_t), 0.85);   // darker at the feet, fainter far out
    if (dark < 0.003) discard;
    fragColor = vec4(vec3(1.0 - dark), 1.0);
}
)glsl";

/******************************************************************************/
// Possession lens
/******************************************************************************/

// Shared by all lens composite passes: a static NDC unit quad, drawn with
// glViewport already set to the destination viewport sub-rect, so a_pos's
// -1..1 range maps exactly onto that sub-rect.
constexpr const char* LENS_COMPOSITE_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
out vec2 v_uv;
void main()
{
    gl_Position = vec4(a_pos, 0.0, 1.0);
    v_uv = a_uv;
}
)glsl";

// Addressing shared by the lens fragment shaders, matching the CPU lens
// buffers exactly: the destination pixel is counted from the viewport's
// top-left, and the source is read at (viewport_x + x, y) from the top of the
// captured scene -- software never offsets the source row by viewport_y.
// All reads are texelFetch, so no filtering or rounding is involved.
#define LENS_FRAGMENT_COMMON R"glsl(
#version 330 core
in vec2 v_uv;
uniform sampler2D u_scene;
uniform float u_src_x;       // viewport left edge, in scene texels
uniform vec2  u_view_size;   // viewport size, in pixels
out vec4 fragColor;

ivec2 lens_dest_pixel()
{
    ivec2 size = ivec2(u_view_size);
    ivec2 d = clamp(ivec2(v_uv * u_view_size), ivec2(0), size - 1);
    return ivec2(d.x, size.y - 1 - d.y);
}

vec3 lens_scene(ivec2 src)
{
    ivec2 size = textureSize(u_scene, 0);
    ivec2 t = ivec2(int(u_src_x) + src.x, size.y - 1 - src.y);
    return texelFetch(u_scene, clamp(t, ivec2(0), size - 1), 0).rgb;
}
)glsl"

// Palette index recovery shared by passes that apply the game's index tables
// to a captured RGB image. Every colour drawn from the frame palette maps back
// to its own index (see GLPaletteIndexLookup), so the table results are the
// ones software produces for those pixels.
#define PALETTE_INDEX_COMMON R"glsl(
uniform sampler2D u_palette;        // 256x1 RGBA8, the frame palette
uniform sampler2D u_index_lookup;   // 512x512 R8, 6-bit RGB -> palette index
uniform sampler2D u_fade_table;     // 256x64 R8, pixmap.fade_tables

int palette_index(vec3 rgb)
{
    ivec3 c = ivec3(clamp(rgb, 0.0, 1.0) * 63.0 + 0.5);
    int key = (c.r << 12) | (c.g << 6) | c.b;
    return int(texelFetch(u_index_lookup, ivec2(key & 511, key >> 9), 0).r * 255.0 + 0.5);
}

int fade_index(int row, int idx)
{
    return int(texelFetch(u_fade_table, ivec2(idx, row), 0).r * 255.0 + 0.5);
}

vec3 palette_colour(int idx)
{
    return texelFetch(u_palette, ivec2(idx, 0), 0).rgb;
}
)glsl"

// Mist lens, following CMistFade::Render(): virtual 640x480 coordinates in
// 16.16 fixed point, two wrapped layers of the 256x256 density texture,
// n = (primary+secondary)>>3 clamped to 32, then each pixel's index goes
// through fade table row (mist_lightness + n).
// Units: 0 scene, 1 mist density, 2 palette, 3 index lookup, 4 fade table.
constexpr const char* LENS_MIST_FRAGMENT_SHADER = LENS_FRAGMENT_COMMON PALETTE_INDEX_COMMON R"glsl(
uniform sampler2D u_mist;
uniform vec2 u_pos;          // primary layer offset, 0..255
uniform vec2 u_sec;          // secondary layer offset, 0..255
uniform float u_lightness;   // fade table row base
void main()
{
    ivec2 d = lens_dest_pixel();

    ivec2 size = ivec2(u_view_size);
    int scale_x = (640 << 16) / size.x;
    int scale_y = (480 << 16) / size.y;
    int vx = (d.x * scale_x) >> 16;
    int vy = (d.y * scale_y) >> 16;

    int pos_x = int(u_pos.x), pos_y = int(u_pos.y);
    int sec_x = int(u_sec.x), sec_y = int(u_sec.y);
    int p2 = (pos_x + vx) & 255;
    int c2 = (pos_y + vy) & 255;
    int c1 = (sec_y + 0x10000 - vx) & 255;
    int p1 = (sec_x + 0x10000 - vy) & 255;

    int k = int(texelFetch(u_mist, ivec2(p2, c2), 0).r * 255.0 + 0.5);
    int i = int(texelFetch(u_mist, ivec2(p1, c1), 0).r * 255.0 + 0.5);
    int n = min((k + i) >> 3, 32);

    int row = min(int(u_lightness) + n, 63);
    int idx = fade_index(row, palette_index(lens_scene(d)));
    fragColor = vec4(palette_colour(idx), 1.0);
}
)glsl";

// Displacement/flyeye distortion through the CPU's own lookup table
// (DisplaceLookupEntry/FlyeyeLookupEntry: src_x,src_y per destination pixel,
// rows from the top). Unit 0 = captured scene. Unit 1 = GL_RG16UI table,
// sized viewport_w x viewport_h.
constexpr const char* LENS_REMAP_FRAGMENT_SHADER = LENS_FRAGMENT_COMMON R"glsl(
uniform usampler2D u_remap;
void main()
{
    ivec2 d = lens_dest_pixel();
    ivec2 table_size = textureSize(u_remap, 0);
    uvec2 src = texelFetch(u_remap, clamp(d, ivec2(0), table_size - 1), 0).rg;
    fragColor = vec4(lens_scene(ivec2(src)), 1.0);
}
)glsl";

// Overlay composite, following OverlayEffect's Render(): the overlay is
// stretched to the viewport with 16.16 nearest sampling, rows from the top;
// index 255 is transparent; otherwise the result is the index-number blend
// (overlay * alpha + scene * (256 - alpha)) >> 8, as software computes it.
// Units: 0 scene, 1 overlay (R8 palette index), 2 palette, 3 index lookup.
constexpr const char* LENS_OVERLAY_FRAGMENT_SHADER = LENS_FRAGMENT_COMMON PALETTE_INDEX_COMMON R"glsl(
uniform sampler2D u_overlay;
uniform int u_alpha;         // 0..256
void main()
{
    ivec2 d = lens_dest_pixel();
    vec3 scene = lens_scene(d);

    ivec2 size = ivec2(u_view_size);
    ivec2 overlay_size = textureSize(u_overlay, 0);
    int ox = min((d.x * ((overlay_size.x << 16) / size.x)) >> 16, overlay_size.x - 1);
    int oy = min((d.y * ((overlay_size.y << 16) / size.y)) >> 16, overlay_size.y - 1);

    int ov = int(texelFetch(u_overlay, ivec2(ox, oy), 0).r * 255.0 + 0.5);
    if (ov == 255)
    {
        fragColor = vec4(scene, 1.0);
        return;
    }
    int idx = (ov * u_alpha + palette_index(scene) * (256 - u_alpha)) >> 8;
    fragColor = vec4(palette_colour(idx), 1.0);
}
)glsl";

// Plain copy of the captured scene into the viewport, for a lens with no
// pixel effect (palette-only or custom lens) -- the software fallback's
// CopyBuffer(). Unit 0 = captured scene.
constexpr const char* LENS_COPY_FRAGMENT_SHADER = LENS_FRAGMENT_COMMON R"glsl(
uniform float u_blur;        // blur radius in pixels, 0 = plain copy
void main()
{
    ivec2 d = lens_dest_pixel();
    if (u_blur <= 0.0)
    {
        fragColor = vec4(lens_scene(d), 1.0);
        return;
    }
    // 5x5 Gaussian over the captured scene, taps spread across the radius
    const float w[3] = float[3](0.375, 0.25, 0.0625);
    ivec2 size = ivec2(u_view_size);
    vec3 sum = vec3(0.0);
    for (int j = -2; j <= 2; j++)
    {
        for (int i = -2; i <= 2; i++)
        {
            ivec2 o = ivec2(round(vec2(float(i), float(j)) * u_blur * 0.5));
            sum += lens_scene(clamp(d + o, ivec2(0), size - 1)) * (w[abs(i)] * w[abs(j)]);
        }
    }
    fragColor = vec4(sum, 1.0);
}
)glsl";

/******************************************************************************/
// Endless Keeper: supersampling and anti-aliasing of the 3D view (the user, 2026-12-02; keeperfx.cfg SUPERSAMPLING,
// ANTI_ALIASING, the launcher's Graphics page). Both are drawn with LENS_COMPOSITE_VERTEX_SHADER's quad over the whole
// screen and read their picture with texelFetch only (no sampler filtering is assumed), so OpenGL and Vulkan (whose
// render targets are sampled unfiltered) draw them the same.
/******************************************************************************/

// The 3D view drawn larger (u_scale times the screen) brought down to the screen: each screen pixel is the average of
// the big picture's pixels under it, weighted by how much of each it covers (exact for 2x, area-correct for 1.5x).
constexpr const char* POST_DOWNSAMPLE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
uniform sampler2D u_scene;    // the big picture (bottom row first, as the screen)
uniform vec2 u_dst_size;      // the screen, in pixels
uniform vec2 u_scale;         // big picture size / screen size, per axis
out vec4 fragColor;
void main()
{
    vec2 dp = floor(v_uv * u_dst_size);
    vec2 a = dp * u_scale, b = (dp + 1.0) * u_scale;
    ivec2 i0 = ivec2(floor(a)), i1 = ivec2(ceil(b)) - 1;
    ivec2 lim = textureSize(u_scene, 0) - 1;
    vec3 sum = vec3(0.0);
    float wsum = 0.0;
    for (int y = i0.y; y <= i1.y; y++)
    {
        for (int x = i0.x; x <= i1.x; x++)
        {
            vec2 lo = max(a, vec2(float(x), float(y))), hi = min(b, vec2(float(x + 1), float(y + 1)));
            float w = max(hi.x - lo.x, 0.0) * max(hi.y - lo.y, 0.0);
            sum += texelFetch(u_scene, clamp(ivec2(x, y), ivec2(0), lim), 0).rgb * w;
            wsum += w;
        }
    }
    fragColor = vec4(sum / max(wsum, 1e-6), 1.0);
}
)glsl";

// FXAA (after Timothy Lottes' public FXAA 2): the colour along an edge is blended across it, the edge found from the
// lightness of the corner neighbours. The picture is the screen's copy (u_scene, the screen's size).
constexpr const char* POST_FXAA_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
uniform sampler2D u_scene;
uniform vec2 u_size;          // the picture, in pixels
out vec4 fragColor;
vec3 px(ivec2 p)
{
    return texelFetch(u_scene, clamp(p, ivec2(0), ivec2(u_size) - 1), 0).rgb;
}
vec3 bilinear(vec2 p)         // p in pixels (pixel centres at .5)
{
    vec2 q = p - 0.5;
    ivec2 i = ivec2(floor(q));
    vec2 f = q - floor(q);
    return mix(mix(px(i), px(i + ivec2(1, 0)), f.x), mix(px(i + ivec2(0, 1)), px(i + ivec2(1, 1)), f.x), f.y);
}
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
void main()
{
    ivec2 c = ivec2(floor(v_uv * u_size));
    vec2 p = vec2(c) + 0.5;
    vec3 nw = px(c + ivec2(-1, -1)), ne = px(c + ivec2(1, -1)), sw = px(c + ivec2(-1, 1)), se = px(c + ivec2(1, 1));
    vec3 m = px(c);
    float lnw = luma(nw), lne = luma(ne), lsw = luma(sw), lse = luma(se), lm = luma(m);
    float lmin = min(lm, min(min(lnw, lne), min(lsw, lse)));
    float lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));
    if (lmax - lmin < max(0.0312, lmax * 0.125))
    {
        fragColor = vec4(m, 1.0);   // (no edge here: left as it is)
        return;
    }
    vec2 dir = vec2(-((lnw + lne) - (lsw + lse)), ((lnw + lsw) - (lne + lse)));
    float reduce = max((lnw + lne + lsw + lse) * 0.25 * (1.0 / 8.0), 1.0 / 128.0);
    float rcp_min = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);
    dir = clamp(dir * rcp_min, vec2(-8.0), vec2(8.0));
    vec3 ca = 0.5 * (bilinear(p + dir * (1.0 / 3.0 - 0.5)) + bilinear(p + dir * (2.0 / 3.0 - 0.5)));
    vec3 cb = ca * 0.5 + 0.25 * (bilinear(p - dir * 0.5) + bilinear(p + dir * 0.5));
    float lb = luma(cb);
    fragColor = vec4(((lb < lmin) || (lb > lmax)) ? ca : cb, 1.0);
}
)glsl";


// Shared by the screen effects below: unfiltered reads with a hand-made bilinear (render targets are sampled unfiltered
// in Vulkan), positions in pixels with pixel centres at .5.
#define POST_FRAGMENT_COMMON R"glsl(
#version 330 core
in vec2 v_uv;
out vec4 fragColor;
vec3 post_px(sampler2D t, ivec2 p)
{
    return texelFetch(t, clamp(p, ivec2(0), textureSize(t, 0) - 1), 0).rgb;
}
vec3 post_bilinear(sampler2D t, vec2 p)
{
    vec2 q = p - 0.5;
    ivec2 i = ivec2(floor(q));
    vec2 f = q - floor(q);
    return mix(mix(post_px(t, i), post_px(t, i + ivec2(1, 0)), f.x),
               mix(post_px(t, i + ivec2(0, 1)), post_px(t, i + ivec2(1, 1)), f.x), f.y);
}
float post_luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
)glsl"

// Bloom (keeperfx.cfg BLOOM, 2026-12-02): the bright parts of the 3D view (lava, fire, spells, the Heart) are taken
// down a chain of half-size pictures, spread back up, and added over the view as a soft glow.
// Down: this level from the one above it (four bilinear taps over a 4x4 area); the first step keeps only what is
// brighter than u_threshold (a soft knee), weighted against single bright pixels flickering (Karis average).
constexpr const char* POST_BLOOM_DOWN_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_src;
uniform vec2 u_dst_size;
uniform float u_threshold;    // < 0: no threshold (the later steps)
vec3 bright_part(vec3 c)
{
    float br = max(c.r, max(c.g, c.b));
    float knee = max(u_threshold * 0.5, 1e-4);
    float soft = clamp(br - u_threshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee);
    return c * (max(soft, br - u_threshold) / max(br, 1e-4));
}
void main()
{
    vec2 src_size = vec2(textureSize(u_src, 0));
    vec2 p = (floor(v_uv * u_dst_size) + 0.5) / u_dst_size * src_size;
    vec2 o = 0.5 * src_size / u_dst_size;
    vec3 a = post_bilinear(u_src, p + vec2(-o.x, -o.y)), b = post_bilinear(u_src, p + vec2(o.x, -o.y));
    vec3 c = post_bilinear(u_src, p + vec2(-o.x, o.y)), d = post_bilinear(u_src, p + vec2(o.x, o.y));
    if (u_threshold < 0.0)
    {
        fragColor = vec4((a + b + c + d) * 0.25, 1.0);
        return;
    }
    a = bright_part(a); b = bright_part(b); c = bright_part(c); d = bright_part(d);
    float wa = 1.0 / (1.0 + post_luma(a)), wb = 1.0 / (1.0 + post_luma(b));
    float wc = 1.0 / (1.0 + post_luma(c)), wd = 1.0 / (1.0 + post_luma(d));
    fragColor = vec4((a * wa + b * wb + c * wc + d * wd) / (wa + wb + wc + wd), 1.0);
}
)glsl";

// Up: this level's own picture plus the smaller level spread over it (a 3x3 tent).
constexpr const char* POST_BLOOM_UP_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_low;      // the smaller level, already spread
uniform sampler2D u_cur;      // this level's downsample (u_dst_size)
uniform vec2 u_dst_size;
void main()
{
    vec2 dp = floor(v_uv * u_dst_size) + 0.5;
    vec2 p = dp / u_dst_size * vec2(textureSize(u_low, 0));
    vec3 s = post_bilinear(u_low, p) * 4.0;
    s += (post_bilinear(u_low, p + vec2(-1.0, 0.0)) + post_bilinear(u_low, p + vec2(1.0, 0.0)) +
          post_bilinear(u_low, p + vec2(0.0, -1.0)) + post_bilinear(u_low, p + vec2(0.0, 1.0))) * 2.0;
    s += post_bilinear(u_low, p + vec2(-1.0, -1.0)) + post_bilinear(u_low, p + vec2(1.0, -1.0)) +
         post_bilinear(u_low, p + vec2(-1.0, 1.0)) + post_bilinear(u_low, p + vec2(1.0, 1.0));
    fragColor = vec4(post_px(u_cur, ivec2(dp)) + s / 16.0, 1.0);
}
)glsl";

// The glow added over the view (u_scene: the screen's copy, u_dst_size).
constexpr const char* POST_BLOOM_COMPOSITE_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_scene;
uniform sampler2D u_bloom;
uniform vec2 u_dst_size;
uniform float u_strength;
void main()
{
    vec2 dp = floor(v_uv * u_dst_size) + 0.5;
    vec3 c = post_px(u_scene, ivec2(dp));
    vec3 g = post_bilinear(u_bloom, dp / u_dst_size * vec2(textureSize(u_bloom, 0)));
    fragColor = vec4(c + g * u_strength, 1.0);
}
)glsl";


// Dynamic lighting (keeperfx.cfg DYNAMIC_LIGHTING, 2026-12-02). DYN_LIGHT: one light's quad (PARTICLE_VERTEX_SHADER,
// a_add = its reach in buckets) adds its colour into the light buffer by how far each pixel is from it: across the
// screen (the quad's uv) and in depth (the world's depth against the light's own).
constexpr const char* DYN_LIGHT_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
in vec4 v_color;
in float v_add;
uniform sampler2D u_depth;
uniform vec2 u_dst_size;
out vec4 fragColor;
void main()
{
    float d = texture(u_depth, gl_FragCoord.xy / u_dst_size).r;
    if (d >= 0.99999)
        discard;
    float dz = (d - gl_FragCoord.z) * 4097.0 / max(v_add, 1.0);
    float dist = length(vec3(v_uv, dz));
    if (dist >= 1.0)
        discard;
    float f = 1.0 - dist;
    f = f * f * (3.0 - 2.0 * f);
    fragColor = vec4(v_color.rgb * v_color.a * f, 0.0);
}
)glsl";

// POST_LIGHT: the 3D view times its light: tinted toward the lights' colours, a little brighter where they are.
constexpr const char* POST_LIGHT_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_scene;
uniform sampler2D u_light;
uniform vec2 u_dst_size;
uniform float u_keep;      // how much of the brightening is taken back (the engine's light is already in the picture)
void main()
{
    ivec2 p = ivec2(floor(v_uv * u_dst_size));
    vec4 s = texelFetch(u_scene, clamp(p, ivec2(0), textureSize(u_scene, 0) - 1), 0);
    vec3 l = min(post_px(u_light, p), vec3(3.0));
    vec3 c = s.rgb * (vec3(1.0) + l) / (1.0 + post_luma(l) * u_keep);
    fragColor = vec4(c, s.a);
}
)glsl";

// Particles (keeperfx.cfg PARTICLES, 2026-12-02): soft round dots in the 3D view, depth-tested against it without
// writing depth. Premultiplied: glows add (alpha 0), dust lays over (alpha = its strength).
constexpr const char* PARTICLE_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;
layout(location = 3) in float a_add;
out vec2 v_uv;
out vec4 v_color;
out float v_add;
void main()
{
    gl_Position = vec4(a_pos, 1.0);
    v_uv = a_uv;
    v_color = a_color;
    v_add = a_add;
}
)glsl";

constexpr const char* PARTICLE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
in vec4 v_color;
in float v_add;
out vec4 fragColor;
void main()
{
    float d = length(v_uv);
    if (d >= 1.0)
        discard;
    float a = v_color.a * (1.0 - smoothstep(0.25, 1.0, d));
    vec3 c = v_color.rgb * (v_add > 0.5 ? (1.0 + 0.8 * (1.0 - smoothstep(0.0, 0.35, d))) : 1.0);
    fragColor = vec4(c * a, v_add > 0.5 ? 0.0 : a);
}
)glsl";

// Heat shimmer (keeperfx.cfg HEAT_SHIMMER, 2026-12-02): the air over lava wavers. Lava tiles wrote alpha 0 (everything
// else in the 3D view leaves alpha at 0.75 or more); the heat round each pixel, reaching a little further up the screen
// as hot air rises, bends where the picture is read. Before the depth fog and the anti-aliasing, into the world's target.
// The waves are measured from where the ground's corner lies on the screen (u_origin), so they move with the lava as the
// camera pans (user 2026-12-02: "lava warps while the camera pans", laid on the screen the lava slid under them and the
// shimmer seemed to speed up). Their frequencies are whole multiples of HEAT_F (one 560-pixel period), so the origin is
// passed modulo 560 and the sines stay small numbers.
constexpr const char* POST_HEAT_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_scene;
uniform vec2 u_dst_size;
uniform float u_time;         // seconds
uniform float u_amp;          // the most a pixel moves, in pixels of a 480-line screen
uniform float u_scale;        // this target's height / 480
uniform float u_debug;        // 1: the heat shown in red (KFX_HEAT_DEBUG)
uniform vec2 u_origin;        // the ground's corner on the screen, in 480-line pixels, modulo 560 (0: none known)
const float HEAT_F = 6.2831853 / 560.0;
float heat_at(vec2 p)
{
    ivec2 q = clamp(ivec2(p), ivec2(0), ivec2(u_dst_size) - 1);
    return 1.0 - smoothstep(0.05, 0.7, texelFetch(u_scene, q, 0).a);
}
void main()
{
    vec2 dp = floor(v_uv * u_dst_size) + 0.5;
    float r = 5.0 * u_scale;
    float h = 2.0 * heat_at(dp)
            + heat_at(dp + vec2(r, 0.0)) + heat_at(dp - vec2(r, 0.0))
            + heat_at(dp + vec2(0.0, r)) + heat_at(dp - vec2(0.0, r))
            + heat_at(dp - vec2(0.0, 2.0 * r)) + heat_at(dp - vec2(r, 2.0 * r)) + heat_at(dp - vec2(-r, 2.0 * r))
            + heat_at(dp - vec2(0.0, 3.0 * r));
    h = clamp(h / 6.0, 0.0, 1.0);
    vec3 c;
    if (h <= 0.0)
        c = post_px(u_scene, ivec2(dp));
    else
    {
        vec2 q = (dp / u_scale - u_origin) * HEAT_F;
        float t = u_time;
        float wx = sin(q.y * 21.0 - t * 3.3 + 2.0 * sin(q.x * 4.0 + t * 0.6))
                 + 0.5 * sin(q.y * 45.0 - t * 5.1 + q.x * 3.0);
        float wy = sin(q.x * 17.0 + t * 2.1 + 2.0 * sin(q.y * 5.0 - t * 0.8))
                 + 0.5 * sin(q.x * 38.0 - t * 4.3);
        vec2 off = vec2(wx, 0.6 * wy) * (u_amp * u_scale * h / 1.5);
        c = post_bilinear(u_scene, dp + off);
    }
    if (u_debug > 0.5)
    {
        c = mix(c, vec3(1.0, 0.0, 0.0), 0.6 * h);
        vec2 g = abs(fract((dp / u_scale - u_origin) / 56.0 + 0.5) - 0.5) * 56.0;   // the waves' grid: it rides the ground
        if (min(g.x, g.y) < 0.6)
            c = vec3(1.0, 1.0, 0.0);
    }
    fragColor = vec4(c, 1.0);
}
)glsl";

// Depth fog (keeperfx.cfg DEPTH_FOG, 2026-12-02): before the anti-aliasing, ground further away than the middle of the
// 3D view fades into the biome's dark haze. The depth buffer holds the painter's bucket (camera distance / 16, linear),
// so the distance is measured against the average depth round the middle of the view: the same look at any zoom.
// Nothing drawn (depth 1) stays as it is.
constexpr const char* POST_FOG_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_scene;
uniform sampler2D u_depth;
uniform vec2 u_dst_size;
uniform vec4 u_view;          // the 3D view in this target: x, y (from the bottom), width, height, in pixels
uniform vec3 u_fog_colour;
uniform float u_fog;          // the haze's most
uniform float u_debug;        // 1: the relative distance shown in grey (KFX_FOG_DEBUG)
float fog_depth(vec2 p)
{
    ivec2 q = clamp(ivec2(p), ivec2(0), ivec2(u_dst_size) - 1);
    return texelFetch(u_depth, q, 0).r;
}
void main()
{
    vec2 dp = floor(v_uv * u_dst_size) + 0.5;
    vec3 c = post_px(u_scene, ivec2(dp));
    float d = fog_depth(dp);
    float s = 0.0, n = 0.0;
    for (int j = 0; j < 5; j++)
        for (int i = 0; i < 5; i++)
        {
            float r = fog_depth(u_view.xy + u_view.zw * (vec2(0.3) + 0.1 * vec2(float(i), float(j))));
            if (r < 0.99999) { s += r; n += 1.0; }
        }
    if ((n < 1.0) || (d >= 0.99999))
    {
        fragColor = vec4(u_debug > 0.5 ? vec3(0.0, 0.0, 0.4) : c, 1.0);
        return;
    }
    float zr = s / n;
    float t = (d - zr) / max(zr, 1e-4);   // past the middle of the view, relative to its distance
    if (u_debug > 0.5)
    {
        fragColor = vec4(vec3(clamp(0.5 + t * 2.0, 0.0, 1.0)), 1.0);
        return;
    }
    float f = u_fog * smoothstep(-0.10, 0.45, t);
    fragColor = vec4(mix(c, u_fog_colour, f), 1.0);
}
)glsl";

// Colour grading, vignette and film grain (keeperfx.cfg COLOUR_GRADING, VIGNETTE, FILM_GRAIN, 2026-12-02), in one pass
// after the bloom: the biome's grade (lift in the shadows, gain in the highlights, saturation, contrast round a dark
// pivot, as the game is dark), the 3D view's edges darkened, then a fine grain that changes every frame.
// SHARPEN (2026-12-03) comes first in the same pass, inside the 3D view only: each pixel is pushed away from its four
// neighbours by an amount that shrinks where the five already span a wide range (so strong edges get no halo and flat
// dark areas no noise), weighted so the average brightness stays.
constexpr const char* POST_GRADE_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_scene;
uniform vec2 u_dst_size;
uniform vec3 u_lift;
uniform vec3 u_gain;
uniform float u_saturation;
uniform float u_contrast;
uniform vec4 u_view;          // the 3D view: x, y (from the bottom), width, height, in pixels
uniform float u_vignette;     // 0 = none
uniform float u_grain;        // 0 = none
uniform float u_frame;        // 0..1023, a new one every frame
uniform float u_sharpen;      // 0 = none, up to 0.2
float grain_hash(vec2 p)
{
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
void main()
{
    vec2 dp = floor(v_uv * u_dst_size) + 0.5;
    vec3 c = post_px(u_scene, ivec2(dp));
    if ((u_sharpen > 0.0) && all(greaterThanEqual(dp, u_view.xy)) && all(lessThan(dp, u_view.xy + u_view.zw)))
    {
        ivec2 lo = ivec2(u_view.xy), hi = ivec2(u_view.xy + u_view.zw) - 1, ip = ivec2(dp);
        vec3 n = post_px(u_scene, clamp(ip + ivec2(0, 1), lo, hi)), s = post_px(u_scene, clamp(ip - ivec2(0, 1), lo, hi));
        vec3 e = post_px(u_scene, clamp(ip + ivec2(1, 0), lo, hi)), w = post_px(u_scene, clamp(ip - ivec2(1, 0), lo, hi));
        vec3 mn = min(c, min(min(n, s), min(e, w))), mx = max(c, max(max(n, s), max(e, w)));
        vec3 room = sqrt(clamp(min(mn, 1.0 - mx) / max(mx, vec3(1e-4)), 0.0, 1.0));   // headroom: small where contrast is high
        vec3 k = -u_sharpen * room;
        c = clamp((c + (n + s + e + w) * k) / (1.0 + 4.0 * k), 0.0, 1.0);
    }
    float l = post_luma(c);
    c = c * mix(vec3(1.0), u_gain, smoothstep(0.15, 0.85, l)) + u_lift * (1.0 - smoothstep(0.0, 0.45, l));
    c = mix(vec3(post_luma(c)), c, u_saturation);
    c = max((c - 0.25) * u_contrast + 0.25, 0.0);
    if (u_vignette > 0.0)
    {
        vec2 h = max(0.5 * u_view.zw, vec2(1.0));
        float d = length((dp - (u_view.xy + h)) / h);
        c *= 1.0 - u_vignette * smoothstep(0.45, 1.35, d);
    }
    if (u_grain > 0.0)
    {
        float n = grain_hash(dp + vec2(u_frame * 37.0, u_frame * 61.0)) - 0.5;
        float lc = clamp(post_luma(c), 0.0, 1.0);
        c += n * u_grain * (0.4 + 0.6 * min(lc * 4.0, 1.0) * (1.0 - 0.5 * lc));
    }
    fragColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
)glsl";

/******************************************************************************/
// Parchment transition
/******************************************************************************/

// Parchment transition. The elastic-pinch warp is a GLSL port of the CPU
// map_fade() (engine_redraw.c), kept continuous so the delta-time step stays
// smooth. The blend is software's: each side's palette index goes through
// fade table row step (parchment) or 32-step (world), then the pair goes
// through the map-fade ghost table, ghost[world_row][parchment_col].
// Units: 0 parchment, 1 world, 2 palette, 3 index lookup, 4 fade table,
// 5 map-fade ghost table (256x256 R8).
constexpr const char* MAPFADE_FRAGMENT_SHADER = R"glsl(
#version 330 core
)glsl" PALETTE_INDEX_COMMON R"glsl(
in vec2 v_uv;
uniform sampler2D u_parchment;
uniform sampler2D u_world;
uniform sampler2D u_ghost;
uniform float u_step;        // 0.0..32.0
uniform float u_warp_scale;  // pinch strength, 1.0 for the original 8-turn fade
out vec4 fragColor;

vec3 fetch_nearest(sampler2D tex, vec2 uv)
{
    ivec2 size = textureSize(tex, 0);
    return texelFetch(tex, clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1), 0).rgb;
}

void main()
{
    float a6 = u_step;
    float fx = v_uv.x;
    float fy = 1.0 - v_uv.y;
    const float xmax = 320.0;
    float wp = (32.0 - a6) * u_warp_scale;
    float uv_px = clamp(fx + wp * (4.0 - 8.0 * fx) / xmax, 0.0, 1.0);
    float uv_py = clamp(fy + wp * 4.0 * (1.0 - 2.0 * fy) / xmax, 0.0, 1.0);
    float ww = a6 * u_warp_scale;
    float uv_wx = clamp(fx + ww * (4.0 - 8.0 * fx) / xmax, 0.0, 1.0);
    float uv_wy = clamp(fy + ww * 4.0 * (1.0 - 2.0 * fy) / xmax, 0.0, 1.0);

    vec3 c_parch = fetch_nearest(u_parchment, vec2(uv_px, 1.0 - uv_py));
    vec3 c_world = fetch_nearest(u_world,     vec2(uv_wx, 1.0 - uv_wy));

    int row = clamp(int(a6 + 0.5), 0, 32);
    int px1 = fade_index(row, palette_index(c_parch));
    int px2 = fade_index(32 - row, palette_index(c_world));
    int idx = int(texelFetch(u_ghost, ivec2(px1, px2), 0).r * 255.0 + 0.5);
    fragColor = vec4(palette_colour(idx), 1.0);
}
)glsl";

/******************************************************************************/
// Raw image present (BeginFrame/EndFrame/PresentImage port)
/******************************************************************************/

// FMV frame / splash bitmap blit to an arbitrary destination rect (screen
// pixels), same screen-space-to-NDC math as UI_VERTEX_SHADER. No discard on
// index 0 -- unlike sprites, these are opaque full-frame images.
constexpr const char* RAWIMAGE_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
uniform vec2 u_screen_size;
out vec2 v_uv;
void main()
{
    vec2 ndc;
    ndc.x = (a_pos.x / u_screen_size.x) * 2.0 - 1.0;
    ndc.y = 1.0 - (a_pos.y / u_screen_size.y) * 2.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    v_uv = a_uv;
}
)glsl";

// Unit 0 = image (R8 palette-index). Unit 1 = palette (256x1 RGBA8).
constexpr const char* RAWIMAGE_BLIT_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
uniform sampler2D u_image;
uniform sampler2D u_palette;
out vec4 fragColor;
void main()
{
    float idx = texture(u_image, v_uv).r;
    vec4 pal = texture(u_palette, vec2(idx, 0.5));
    fragColor = vec4(pal.rgb, 1.0);
}
)glsl";

// Endless Keeper (2026-11-25): a true-colour window painted on the CPU (UIImage.h), premultiplied RGBA, drawn as it
// is (blend ONE, ONE_MINUS_SRC_ALPHA). Vulkan draws it with its own copy of this, the "overlay_rgba" program.
constexpr const char* UI_RGBA_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
uniform sampler2D u_image;
out vec4 fragColor;
void main()
{
    fragColor = texture(u_image, v_uv);
}
)glsl";

// Window-frame overlay (compressed_window_draw(), front_landview.c)
// -- same as RAWIMAGE_BLIT_FRAGMENT_SHADER but index 0 is transparent instead
// of opaque black, so this draws over whatever the opaque present already put
// on screen (the zoomed landview background) instead of replacing it.
constexpr const char* RAWIMAGE_TRANSPARENT_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
uniform sampler2D u_image;
uniform sampler2D u_palette;
out vec4 fragColor;
void main()
{
    float idx = texture(u_image, v_uv).r;
    if (idx < (0.5 / 255.0)) discard;
    vec4 pal = texture(u_palette, vec2(idx, 0.5));
    fragColor = vec4(pal.rgb, 1.0);
}
)glsl";

// Coverage variant of RAWIMAGE_TRANSPARENT_FRAGMENT_SHADER: transparency
// comes from an explicit per-pixel coverage map (unit 2, R8: 255 = opaque,
// 0 = transparent) instead of the index-0 key, so a source image may
// legitimately paint with palette index 0 (e.g. the landview window frame's
// black stone) without being treated as see-through.
constexpr const char* RAWIMAGE_TRANSPARENT_COVERAGE_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
uniform sampler2D u_image;
uniform sampler2D u_palette;
uniform sampler2D u_coverage;
out vec4 fragColor;
void main()
{
    float cov = texture(u_coverage, v_uv).r;
    if (cov < 0.5) discard;
    float idx = texture(u_image, v_uv).r;
    vec4 pal = texture(u_palette, vec2(idx, 0.5));
    fragColor = vec4(pal.rgb, 1.0);
}
)glsl";

// Landview zoom-in/out transition (frontzoom_to_point(),
// front_landview.c). Reuses RAWIMAGE_VERTEX_SHADER over a full-screen quad;
// v_uv * u_screen_size recovers the destination screen pixel, which maps
// back to a source texel via the same linear "centre + (pixel - screen
// centre) * scale" relationship the CPU nearest-neighbour zoom loop computes
// per quadrant -- one continuous formula replaces that split (the CPU
// version only needed 4 quadrants to keep its rounding direction consistent
// around the centre pixel while writing into a real framebuffer; a GPU
// texture fetch has no equivalent constraint). floor() before normalizing
// matches the CPU's `>>8` truncation (round toward the source pixel's
// top-left, not nearest) even though GL_NEAREST would otherwise round to
// nearest.
constexpr const char* RAWIMAGE_ZOOM_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2 v_uv;
uniform sampler2D u_image;
uniform sampler2D u_palette;
uniform vec2 u_screen_size;
uniform vec2 u_zoom_center_map;
uniform vec2 u_zoom_screen_center;
uniform float u_zoom_scale;
uniform vec2 u_src_size;
out vec4 fragColor;
void main()
{
    vec2 screen_px = v_uv * u_screen_size;
    vec2 src_px = u_zoom_center_map + (screen_px - u_zoom_screen_center) * u_zoom_scale;
    vec2 src_uv = (floor(src_px) + 0.5) / u_src_size;
    if (src_uv.x < 0.0 || src_uv.x > 1.0 || src_uv.y < 0.0 || src_uv.y > 1.0)
    {
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    float idx = texture(u_image, src_uv).r;
    vec4 pal = texture(u_palette, vec2(idx, 0.5));
    fragColor = vec4(pal.rgb, 1.0);
}
)glsl";

// Zoom-box terrain tiles (draw_zoom_box_terrain(), gui_parchment.c): flat 2D
// textured quads sampling the world tile atlas (GLTileAtlas, GL_TEXTURE_2D_ARRAY,
// R8 palette-indexed -- same content the isometric world view samples, layer =
// tile_id / TEXTURE_BLOCKS_COUNT).
constexpr const char* ZOOMBOX_TILES_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec3 a_uvw;
uniform vec2 u_screen_size;
out vec3 v_uvw;
void main()
{
    vec2 ndc;
    ndc.x = (a_pos.x / u_screen_size.x) * 2.0 - 1.0;
    ndc.y = 1.0 - (a_pos.y / u_screen_size.y) * 2.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    v_uvw = a_uvw;
}
)glsl";

// Unit 0 = tile atlas (R8 palette-index, texture array). Unit 1 = palette (256x1 RGBA8).
constexpr const char* ZOOMBOX_TILES_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec3 v_uvw;
uniform sampler2DArray u_atlas;
uniform sampler2D u_palette;
out vec4 fragColor;
void main()
{
    float idx = texture(u_atlas, v_uvw).r;
    vec4 pal = texture(u_palette, vec2(idx, 0.5));
    fragColor = vec4(pal.rgb, 1.0);
}
)glsl";

#endif // RENDERER_OPENGL_GLSHADERS_H
