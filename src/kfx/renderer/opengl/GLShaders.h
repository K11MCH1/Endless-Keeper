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
flat out float v_ice;       // 1: ice (ICE_SHADER)
flat out float v_gflags;    // ICE_SHADER edges: 1 a floor-level top (+2 its slab is ice, +4 snow)
flat out float v_plan;      // 1: a door plan's see-through cube (Endless Keeper)
noperspective out vec2 v_ndc;   // the point on the screen, straight across it (WATER_EFFECTS' ground map)
out vec3  vWorldPos;
flat out float v_known;     // 1: aWorldPos is the vertex's place in the world (depth effects, Endless Keeper)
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
    v_water     = ((tile & 1048576) != 0) ? 2.0 : (((tile & 8192) != 0) ? 1.0 : 0.0);
    int fountain = (tile >> 21) & 3;
    if (fountain != 0) v_water = fountain == 1 ? -1.0 : float(fountain + 1);
    v_ice       = ((tile & 65536) != 0) ? 1.0 : 0.0;
    v_gflags    = float((tile >> 17) & 7);   // ICE_SHADER edges: 1 a ground top, +2 ice, +4 snow (its ground on a_stl)
    v_plan      = ((tile & 16384) != 0) ? 1.0 : 0.0;
    v_ndc       = a_pos.xy;
    vWorldPos   = aWorldPos;
    v_known     = ((tile & 32768) != 0) ? 1.0 : 0.0;
}
)glsl";

// One volume shared by terrain and skinned meshes. Coordinates are local
// subtiles, z=1 at the path and z=2.7 at the taller blades.
#define FOREST_MIST_COMMON R"glsl(
uniform vec4 u_mist[5]; // origin/mode/time, eye, three inverse camera axes
float mistHash(vec2 p)
{
    vec3 v = fract(vec3(p.xyx) * vec3(.1031,.1030,.0973));
    v += dot(v, v.yzx + 33.33);
    return fract((v.x + v.y)*v.z);
}
float mistNoise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f*f*(3.0-2.0*f);
    return mix(mix(mistHash(i),mistHash(i+vec2(1,0)),f.x),
               mix(mistHash(i+vec2(0,1)),mistHash(i+1.0),f.x),f.y);
}
vec3 forestMist(vec3 col, vec3 p)
{
    bool inside = u_mist[0].z > 1.5;
    vec3 ray = inside ? u_mist[1].xyz-p : -u_mist[4].xyz;
    if (!inside && ray.z < 0.0) ray = -ray;
    float dist = inside ? length(ray) : 6.0;
    if (inside) ray /= max(dist,0.001);
    // Clip to the layer and to the visible surface before integrating.
    float lo = 0.0, hi = dist;
    if (abs(ray.z) > .0001)
    {
        vec2 t = (vec2(.95,3.08)-p.z)/ray.z;
        lo = max(lo,min(t.x,t.y));
        hi = min(hi,max(t.x,t.y));
    }
    else if (p.z < .95 || p.z > 3.08) return col;
    if (hi <= lo) return col;
    vec2 reach = max(abs(u_mist[1].xy)-vec2(14.,11.),vec2(0));
    if (inside && length(reach)>dist) return col;
    // Both motions close on the renderer's time wrap. Wisps drift slowly
    // through broader banks, with a little shear between the roots and tips.
    float angle = .1*u_mist[0].w;
    vec2 flow = vec2(sin(angle), cos(angle));
    float sum = 0.;
    const int steps = 4;
    for (int i=0; i<steps; ++i)
    {
        vec3 q = p + ray*mix(lo,hi,(float(i)+.5)/float(steps));
        vec2 bank = 1.-smoothstep(vec2(12.,9.),vec2(13.8,10.8),abs(q.xy));
        if (bank.x*bank.y <= 0.) continue;
        vec2 uv = q.xy + vec2(.42,-.19)*q.z + flow*1.35;
        float a = mistNoise(uv*vec2(.30,.45));
        float b = mistNoise(uv*vec2(.67,1.37) + 1.7*a + flow.yx*.7);
        float plumes = smoothstep(.24,.82,.66*a+.34*b);
        float layer = 1.-smoothstep(1.58,2.89+.19*plumes,q.z);
        sum += bank.x*bank.y*layer*(.48+1.32*plumes);
    }
    // A ground-level view crosses a much longer column than the keeper's.
    const float density = 1.10;
    float optical = density*sum*(hi-lo)/float(steps)*(inside ? .082 : .142);
    vec3 fog = vec3(.45,.53,.535);
    return mix(col,fog,1.-exp(-optical));
}
)glsl"
constexpr const char* WORLD_FRAGMENT_SHADER = R"glsl(
#version 330 core
)glsl" FOREST_MIST_COMMON R"glsl(
in vec2  v_uv;                          // texel coords within the tile, wrapped below
in float v_shade;
in vec2  v_stl;                         // subtile coords [0..511], mode 1 only
flat in float v_layer;                  // texture array layer (atlas variation)
flat in int v_tile;                     // tile index within the layer
flat in float v_heat;                   // 1: lava (heat shimmer)
flat in float v_water;                  // 1: water (WATER_EFFECTS)
flat in float v_ice;                    // 1: ice (ICE_SHADER)
flat in float v_gflags;                 // ICE_SHADER edges: 1 a floor-level top, its ground in v_stl (+2 ice, +4 snow)
flat in float v_plan;                   // 1: a door plan's see-through cube (every other pixel left out)
noperspective in vec2 v_ndc;            // the point on the screen (NDC), for the water's ground map
in vec3  vWorldPos;                     // reserved for future dynamic lighting / shadow mapping
flat in float v_known;                  // (depth effects: WORLD_GBUF_FRAGMENT_SHADER reads it)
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
uniform vec3       u_water_mz;         //   both divided by dot(u_water_mz, (ndc, 1)) (Possession; 0,0,1 otherwise)
uniform float      u_water_mapped;     // 1: the map above is this frame's (2: and its grid drawn); 0: none (tile texels)
uniform float      u_lava;             // LAVA_SHADER: 0 the tiles, 1 lava drawn here at the tiles' texel size, 2 smooth
uniform float      u_water_shader;     // WATER_SHADER: 0 the tiles, 1 water drawn here (water_nv)
uniform sampler2DArray u_water_tex;    // WATER_SHADER: fxdata/watertex.dat (unit 7)
uniform float      u_wm_n;             // WATER_SHADER: the marks in the water below (creature_submerge.c), at most 8:
uniform vec4       u_wm0, u_wm1, u_wm2, u_wm3, u_wm4, u_wm5, u_wm6, u_wm7; // xy = ground texels; z > 0: a shadow that
                                       // strong, z < 0: a bubble -z through its life; w = its seed
uniform vec4       u_lava_ph0;         // the lava's clock, each term already wrapped (lava_clock in GLWorldViewRenderer.cpp)
uniform vec4       u_lava_ph1;
uniform float      u_ice;              // ICE_SHADER: 0 the tiles, 1 ice drawn here (ice_look)
uniform sampler2DArray u_ice_tex;      // ICE_SHADER: 4 RGBA layers (unit 8): colour+height, normal+rough+occl., x2 blurred
uniform sampler2D u_crust;  // fractured clay relief: cavity, lip, reserved, distance
uniform vec4 u_break;       // radius, propagation, reserved, fade
uniform sampler2DArray u_ground_mask;  // ICE_SHADER edges: ice (r), snow (g) slabs round the camera, 256 x 256 wrapping (unit 9)
uniform vec4       u_ground;           // x 1: the mask is there; y, z: texels added to q for it; w 1: KFX_GROUND_DEBUG
uniform vec2       u_snow_src;         // a snow top's atlas layer and tile (x < 0: none seen)
uniform vec2       u_world_origin;     // the subtile vWorldPos is measured from (mod 4096; depth effects' u_origin)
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

// the same, of another tile (ICE_SHADER edges: the snow's)
float tile_index_of(int tile, float layer, ivec2 texel)
{
    int cols = textureSize(u_tile_atlas, 0).x / 32;
    ivec2 origin = ivec2(tile % cols, tile / cols) * 32;
    return texelFetch(u_tile_atlas, ivec3(origin + (texel & 31), int(layer + 0.5)), 0).r;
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

// the same, of another tile (ICE_SHADER edges: the snow drawn beside the snow takes its relief too)
float relief_of(int tile, float layer, ivec2 t)
{
    int cols = textureSize(u_tile_atlas, 0).x / 32;
    ivec2 origin = ivec2(tile % cols, tile / cols) * 32;
    float h = texelFetch(u_tile_depth, ivec3(origin + (t & 31), int(layer + 0.5)), 0).r;
    return clamp(1.0 + u_relief * ((h * 255.0 - 128.0) * RELIEF_STEP), 0.55, 1.5);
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

// Endless Keeper (WATER_SHADER, 2026-12-05): water drawn with the sums of #NVJOB Simple Water Shaders' "Water Surface"
// (MIT licence; Copyright (c) 2016 #NVJOB Nicholas Veselov, https://nvjob.github.io; Copyright (c) 2016 Unity
// Technologies; both notices in docs/third-party/nvjob-water-LICENSE.txt) and its textures (fxdata/watertex.dat,
// u_water_tex: layer 0 = normal maps 0 and 1 (xy), layer 1 = albedo 0, albedo 1, height). Its material's numbers: two
// normal maps drifting along a current that turns slowly round (0.4 degrees a second), micro waves, parallax, an albedo
// with little contrast, metallic 0.95 and gloss 0.91, so what shows is mostly what the surface reflects. Unity reflects a
// sky there; here the reflection is the cave lit as the tile is (ls), so dark water stays dark. q = the ground in texels
// (32 a subtile), from the world-fixed base (a multiple of 102400): one repeat every 256 texels, and every tiling below
// times 400 is whole, so there is no seam where the base steps.
vec3 nv_unpack(vec2 xy)
{
    vec2 n = xy * 2.0 - 1.0;
    return vec3(n, sqrt(max(1.0 - dot(n, n), 0.0)));
}
vec2 nv_turn(float deg, float dist)   // Quaternion.AngleAxis(deg, forward) * Vector2.one * dist
{
    float a = radians(deg);
    return dist * vec2(cos(a) - sin(a), sin(a) + cos(a));
}
// WATER_SHADER (2026-12-05): the water tile's mean colour, 16 texels spread over it. The game's own water moves its
// spots about under the ripples (user: "It has green moving spots"); its mean keeps the water's colour without them.
vec3 water_tile_mean()
{
    vec3 s = vec3(0.0);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            s += texture(u_palette, vec2(tile_index(ivec2(x * 8 + 3, y * 8 + 3)), 0.5)).rgb;
    return s / 16.0;
}
vec3 water_nv(vec2 q, float t, vec2 toward_eye, float ls, vec3 tile)
{
    vec2 uv = q / 256.0;
    vec2 offA = nv_turn(t * 0.4, 2.0);    // UvRotateSpeed 0.4, UvRotateDistance 2
    vec2 offN = nv_turn(t * 0.4, 4.0);    // UvBumpRotateSpeed 0.4, UvBumpRotateDistance 4
    vec3 V = normalize(vec3(toward_eye * 0.62, 0.78));   // to the eye (the dungeon view's tilt)
    // how many texture texels a pixel spans: the detail fades out before it shimmers
    float tpp = max(length(dFdx(uv)), length(dFdy(uv))) * 512.0;
    float detail = 1.0 - smoothstep(1.5, 6.0, tpp);
    float micro = 1.0 - smoothstep(0.6, 2.5, tpp);
    // parallax (_ParallaxAmount 0.1, _ParallaxMapTiling 0.51, _ParallaxFlow 2.3, _ParallaxNormal2Offset 2)
    float h = texture(u_water_tex, vec3((uv + offN * -2.3) * 0.51, 1.0)).b;
    vec2 off = (h * 0.1 - 0.05) * V.xy / (V.z + 0.42) * detail;
    vec2 uvA = uv - off + offA;
    vec2 uvN = uv + off + offN;
    vec2 uvN2 = uv + off * 2.0 + offN * -0.2;   // _NormalMap2Flow -0.2
    vec2 uvA2 = uv - off + offA * 0.9;          // _Albedo2Flow 0.9
    // normals: map 1 x 0.8 + map 2 (tiling 1.2) x 0.5 - micro waves (map 2 at (uv + uv2) x 2) x 0.91, over 3
    vec3 n = nv_unpack(texture(u_water_tex, vec3(uvN, 0.0)).rg) * 0.8
           + nv_unpack(texture(u_water_tex, vec3(uvN2 * 1.2, 0.0)).ba) * 0.5
           - nv_unpack(texture(u_water_tex, vec3((uvA + uvN2) * 2.0, 0.0)).ba) * (0.91 * micro);
    n = normalize(mix(vec3(0.0, 0.0, 1.0), normalize(n / 3.0), detail));
    // albedo: A0 x colour x A1 (tiling 0.9) x 4.2, contrast 0.13
    float a0 = texture(u_water_tex, vec3(uvA, 1.0)).r;
    float a1 = texture(u_water_tex, vec3(uvA2 * 0.9, 1.0)).g;
    vec3 alb = (vec3(1.0, 0.792, 0.553) * a0 * a1 * 4.2 - 0.5) * 0.13 + 0.5;
    // lit as Unity's Standard: metallic 0.95, smoothness 0.91
    vec3 L = normalize(vec3(-0.3, -0.6, 0.75));
    vec3 H = normalize(L + V);
    float nl = max(dot(n, L), 0.0), nv = max(dot(n, V), 1e-3), nh = max(dot(n, H), 0.0);
    vec3 f0 = mix(vec3(0.04), alb, 0.95);
    vec3 F = f0 + (1.0 - f0) * pow(1.0 - nv, 5.0);
    float a2 = 0.004 + 0.02 * (1.0 - detail);     // (0.09 squared twice is a needle; wider when the pixels are big)
    float d = nh * nh * (a2 - 1.0) + 1.0;
    float D = a2 / (3.14159265 * d * d);
    vec3 spec = F * min(D * 0.25 / nv, 40.0) * nl;
    // the reflection: the cave round about, lit as this place is (the sky in Unity's scenes)
    vec3 R = reflect(-V, n);
    vec3 cave = mix(vec3(0.20, 0.27, 0.36), vec3(0.05, 0.07, 0.10), smoothstep(0.0, 0.8, R.z));
    // the body: the game's own water as lit (its colour and the torches' pools of light), shaded by the ripples
    float rip = clamp(0.55 + 0.9 * dot(n, L), 0.45, 1.6);
    vec3 col = tile * (1.0 - 0.45 * F) * rip;
    // on it, the reflection and the glints, as bright as the place is lit
    col += cave * F * ls * 0.9 + alb * 0.05 * nl * ls + spec * ls * 0.25;
    return col;
}

// Endless Keeper (2026-12-15, the Sahuagin): one mark in the water below. A shadow: a soft dark shape about a subtile
// across whose rim sways slowly, darkening the water it is under (so it is always the water's own colour, only
// darker). A bubble (its life a, 0..1): a small bright dome swelling on the surface, then popping into a ring that runs
// out and fades, both a lighter shade of the water, eased in and out. q, c: the ground (texels) and the water drawn.
vec3 water_mark(vec2 q, vec3 c, vec4 m, float t, vec3 tl)
{
    vec2 d = q - m.xy;
    float r = length(d);
    if (m.z > 0.0)
    {
        if (r > 48.0)
            return c;
        float ang = atan(d.y, d.x);
        float sway = 1.0 + 0.10 * sin(3.0 * ang + t * 1.3 + m.w) + 0.06 * sin(5.0 * ang - t * 0.9 + 2.0 * m.w);
        float k = 1.0 - smoothstep(10.0, 32.0, r / sway);
        // darker in the middle; the ripples' light on it dimmed more than the water's body, so it reads under them
        return c * (1.0 - 0.72 * m.z * k * k * (3.0 - 2.0 * k));
    }
    if (r > 34.0)
        return c;
    // A staggered group of air pockets. Reflections stay in the water's own light.
    vec3 foam = tl * 2.1 + vec3(0.105);
    float age = -m.z;
    float shine = 0.0;
    float shadow = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        float j = float(i);
        float a = (age - 0.135 * j) / 0.73;
        if (a <= 0.0 || a >= 1.0)
            continue;
        float angle = m.w + 2.4 * j;
        vec2 drift = vec2(cos(angle), sin(angle));
        vec2 v = d - drift * (3.5 + 4.0*j + 3.0*a);
        v.y *= 1.10;
        float len = length(v);
        float size = 6.0 - j * 1.22;
        float radius = size * mix(0.22, 1.0, smoothstep(0.0, 0.43, a));
        float bubble = smoothstep(0.0, 0.17, a) * (1.0 - smoothstep(0.40, 0.49, a));
        float rim = 1.0 - smoothstep(0.35, 1.45, abs(len - radius));
        vec2 spec = v + vec2(0.36,0.45) * radius;
        float glint = 1.0 - smoothstep(0.3, 1.9, length(spec));
        shadow += bubble * (1.0 - smoothstep(0.0, radius, len));
        shine += bubble * (0.70 * rim + 1.55 * glint);
        float u = clamp((a - 0.41) / 0.59, 0.0, 1.0);
        float wave = len - size - 14.0 * u * (2.0 - u);
        float crest = 1.0 - smoothstep(0.1, 1.45 + u, abs(wave));
        float wake = 1.0 - smoothstep(0.0, 1.6, abs(wave + 4.0));
        shine += smoothstep(0.0, 0.08, u) * (1.0 - u) * (crest + 0.32 * wake);
    }
    return c * (1.0 - 0.48 * min(shadow, 1.0)) + foam * min(shine, 1.6);
}

vec3 water_marks(vec2 q, vec3 c, float t, vec3 tl)
{
    if (u_wm_n < 0.5) return c;
    c = water_mark(q, c, u_wm0, t, tl);
    if (u_wm_n < 1.5) return c;
    c = water_mark(q, c, u_wm1, t, tl);
    if (u_wm_n < 2.5) return c;
    c = water_mark(q, c, u_wm2, t, tl);
    if (u_wm_n < 3.5) return c;
    c = water_mark(q, c, u_wm3, t, tl);
    if (u_wm_n < 4.5) return c;
    c = water_mark(q, c, u_wm4, t, tl);
    if (u_wm_n < 5.5) return c;
    c = water_mark(q, c, u_wm5, t, tl);
    if (u_wm_n < 6.5) return c;
    c = water_mark(q, c, u_wm6, t, tl);
    if (u_wm_n < 7.5) return c;
    return water_mark(q, c, u_wm7, t, tl);
}

// Endless Keeper (LAVA_SHADER, 2026-12-05): lava drawn here instead of its tiles. Everything is a
// function of the ground under the pixel (q: texels, 32 a subtile, from the world-fixed base of water_map_base: a
// multiple of 102400) and the time. The noise lattices repeat every 102400 texels (a cell of 64 texels: 1600 cells), so
// the pattern has no seam where the base steps.
float lq_hash(ivec2 c, int per)
{
    c -= per * ivec2(floor(vec2(c) / float(per)));
    uint h = uint(c.x) * 1597334677u ^ uint(c.y) * 3812015801u;
    h ^= h >> 16;
    h *= 2246822519u;
    h ^= h >> 13;
    h *= 3266489917u;
    h ^= h >> 16;
    return float(h) * (1.0 / 4294967295.0);
}
float lq_noise(vec2 x, int per)
{
    ivec2 i = ivec2(floor(x));
    vec2 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(lq_hash(i, per), lq_hash(i + ivec2(1, 0), per), f.x),
               mix(lq_hash(i + ivec2(0, 1), per), lq_hash(i + ivec2(1, 1), per), f.x), f.y);
}
float lq_fbm(vec2 x, int per, int octaves)
{
    float v = 0.0, a = 0.5, n = 0.0;
    for (int k = 0; k < octaves; k++)
    {
        v += a * lq_noise(x, per);
        n += a;
        x = x * 2.0 + vec2(17.3, 9.1);
        per *= 2;
        a *= 0.5;
    }
    return v / n;
}
// Endless Keeper (ICE_SHADER, 2026-12-05): the Ice slab drawn from the user's 4K ice textures (colour, height, normal,
// roughness, occlusion; shrunk to 1024 in fxdata/icetex.dat), in true colour, on the ground (q: texels, 32 a subtile,
// from the world-fixed base; one repeat every 1024 texels, 32 subtiles, which divides the base's 102400, so no seam;
// a texel of it to a texel of the stock tiles). The user: "The
// current Ice slab is almost indistinguishable from the existing Snow slab". Lit by the place's own light (ls), its
// relief shading the light, the deeper parts (low height) a darker blue, glossy where it is smooth (roughness), and a
// cool reflection of the cave at grazing angles. Far off the blurred layers take over (the textures have no mipmaps).
// a texel of another tile as the tiles show it: through the fade tables in the palette modes (ICE_SHADER edges: snow)
vec3 snow_texel(int tile, float layer, ivec2 t, float fade_v)
{
    float idx = tile_index_of(tile, layer, t);
    if (u_darkness_mode != 0)
        idx = texture(u_fade_table, vec2(idx, fade_v)).r;
    return texture(u_palette, vec2(idx, 0.5)).rgb;
}

// The light the stock tiles get here (ICE_SHADER): in the palette modes the fade tables are far brighter than raw_shade
// reads (a curve), so 16 palette colours spread over the palette, faded to this row, against themselves unfaded
float ice_light(float raw_shade, float fade_v)
{
    float ls = pow(clamp(max(raw_shade, u_ambient) * u_shade_scale, 0.0, max(u_shade_max, 1.0)), u_shade_gamma);
    if (u_darkness_mode != 0)
    {
        float lit = 0.0, full = 0.0;
        for (int i = 0; i < 16; i++)
        {
            float idx = (float(i * 16 + 8)) / 255.0;
            vec3 u0 = texture(u_palette, vec2(idx, 0.5)).rgb;
            vec3 u1 = texture(u_palette, vec2(texture(u_fade_table, vec2(idx, fade_v)).r, 0.5)).rgb;
            lit += dot(u1, vec3(0.3, 0.5, 0.2));
            full += dot(u0, vec3(0.3, 0.5, 0.2));
        }
        ls = min(lit / max(full, 1e-3) * 1.4, 1.15);   // (the dark colours fade sooner than the light ones)
    }
    return ls;
}

float ice_hash1(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

vec2 ice_hash2(vec2 p)
{
    p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)));
    return fract(sin(p) * 43758.5453);
}

float ice_tri_wave(float t)
{
    return abs(2.0 * (t - floor(t + 0.5))) * 2.0 - 1.0;
}

// Noisy crystalline translucent ice-shatter field: returns vec4(cobalt_line, blue_bevel, white_glint, shard_tilt).
vec4 ice_crack_field(vec2 q, out float center_frost)
{
    const float NUM_RAYS = 10.0;
    vec2 sp = q / 96.0;
    vec2 cell = floor(sp);
    vec2 f = sp - cell;

    // Multi-scale noise: medium organic wobble + fine chipped ice grain.
    vec2 n_med = vec2(lq_fbm(sp * 3.8, 400, 3), lq_fbm(sp * 3.8 + vec2(7.4, 2.9), 400, 3)) - 0.5;
    float n_fine = lq_fbm(sp * 18.0 + vec2(2.1, 5.7), 1600, 2) - 0.5;
    float n_grain = lq_fbm(sp * 36.0 + vec2(9.3, 1.4), 3200, 2);

    vec2 j = ice_hash2(cell);
    vec2 dxy = (f - (vec2(0.5) + (j - 0.5) * 0.22)) + n_med * 0.085 + vec2(n_fine) * 0.022;
    float r = length(dxy) + 1e-5;
    float rot = ice_hash1(cell + vec2(13.1, 27.7)) * 6.2831853;
    float a0 = mod(atan(dxy.y, dxy.x) + rot + 6.2831853, 6.2831853);
    float ua = a0 / 6.2831853 * NUM_RAYS;
    float sec = floor(ua);

    float line_sharp = 0.0, bevel_blue = 0.0, glint_edge = 0.0, ru_self = 0.0;
    for (int ds = -1; ds <= 1; ds++)
    {
        float sm = mod(sec + float(ds) + NUM_RAYS, NUM_RAYS);
        float ha = ice_hash1(vec2(cell.x * 11.3 + sm * 7.7, cell.y * 17.9 + sm * 4.3));
        float hb = ice_hash1(vec2(cell.x * 23.1 + sm * 3.9, cell.y * 7.1 + sm * 13.1));
        float hc = ice_hash1(vec2(cell.x * 37.3 + sm * 5.1, cell.y * 13.7 + sm * 11.3));
        float hd = ice_hash1(vec2(cell.x * 41.7 + sm * 9.1, cell.y * 19.1 + sm * 6.3));

        float curve = (hb - 0.5) * 0.55 * r * r;
        float jog_r = 0.16 + 0.28 * hc;
        float jog = (hd - 0.5) * 0.28 * smoothstep(jog_r - 0.03, jog_r + 0.03, r) * ((hc > 0.35) ? 1.0 : 0.0);
        float ray_u = sm + 0.15 + 0.70 * ha + curve + jog;
        if (ds == 0)
            ru_self = ray_u;

        float du = mod(ua - ray_u + NUM_RAYS * 0.5, NUM_RAYS) - NUM_RAYS * 0.5;
        float d_signed = du * (6.2831853 / NUM_RAYS) * r + n_fine * 0.0075;
        float d_abs = abs(d_signed);

        float strength = (0.42 + 0.58 * hd) * (0.68 + 0.64 * n_grain);
        float reach = 0.42 + 0.30 * hb;
        float taper = 1.0 - smoothstep(reach * 0.60, reach, r);

        float w_line = (0.0045 + 0.0055 * hd) * (0.75 + 0.50 * n_grain);
        float c_line = (1.0 - smoothstep(w_line * 0.12, w_line * 1.45, d_abs)) * strength * taper;

        float bevel_side = (hb > 0.5) ? d_signed : -d_signed;
        float w_bev = (0.020 + 0.028 * hd * (0.4 + 0.6 * smoothstep(0.05, 0.45, r))) * (0.7 + 0.6 * n_grain);
        float c_bev = smoothstep(-0.004, 0.006, bevel_side) * (1.0 - smoothstep(0.004, w_bev, bevel_side)) * strength * taper;
        float c_glint = smoothstep(-0.004, 0.005, -bevel_side) * (1.0 - smoothstep(0.003, 0.016, -bevel_side)) * strength * taper;

        line_sharp = max(line_sharp, c_line);
        bevel_blue = max(bevel_blue, c_bev);
        glint_edge = max(glint_edge, c_glint);
    }

    float pane_id = mod(((ua >= ru_self) ? sec : (sec - 1.0)) + NUM_RAYS, NUM_RAYS);
    float cross_line = 0.0;
    for (int ri = 0; ri < 3; ri++)
    {
        float rb   = (ri == 0) ? 0.13 : ((ri == 1) ? 0.28 : 0.43);
        float prob = (ri == 0) ? 0.70 : ((ri == 1) ? 0.45 : 0.30);
        float fri  = float(ri);
        float h1 = ice_hash1(vec2(cell.x * 19.1 + pane_id * 6.3 + fri * 17.0, cell.y * 11.7 + pane_id * 8.9 + fri * 13.0));
        float h2 = ice_hash1(vec2(cell.x * 7.9 + pane_id * 14.3 + fri * 23.0, cell.y * 29.3 + pane_id * 3.7 + fri * 5.0));
        float dr = abs(r - (rb + (h1 - 0.5) * 0.07) + n_fine * 0.012);
        float ok = (h2 < prob) ? 1.0 : 0.0;
        cross_line = max(cross_line, (1.0 - smoothstep(0.0012, 0.0072, dr)) * ok * (0.42 + 0.40 * n_grain));
    }

    float shard_h = ice_hash1(vec2(cell.x * 9.7 + pane_id * 13.1, cell.y * 21.3 + pane_id * 7.9));
    float shard_tilt = (shard_h - 0.5) * 0.18 * (1.0 - smoothstep(0.25, 0.58, r)) * (0.7 + 0.6 * n_grain);
    float center_blue = (1.0 - smoothstep(0.005, 0.036, r)) * 0.30;
    float edge_d = min(min(f.x, 1.0 - f.x), min(f.y, 1.0 - f.y));
    float edge_fade = smoothstep(0.0, 0.07, edge_d);

    center_frost = (1.0 - smoothstep(0.015, 0.11, r)) * (0.28 + 0.22 * n_grain) * edge_fade;
    float sharp = clamp(max(max(line_sharp, cross_line), center_blue), 0.0, 1.0) * edge_fade;
    return vec4(sharp, clamp(bevel_blue, 0.0, 1.0) * edge_fade, clamp(glint_edge, 0.0, 1.0) * edge_fade, shard_tilt * edge_fade);
}

vec3 ice_look_ex(vec2 q, vec2 toward_eye, float ls, bool cracked)
{
    vec2 uv = q / 1024.0;
    vec3 V = normalize(vec3(toward_eye * 0.62, 0.78));   // to the eye (the dungeon view's tilt)
    float tpp = max(length(dFdx(uv)), length(dFdy(uv))) * 1024.0;   // texture texels a pixel spans
    float far = smoothstep(1.5, 6.0, tpp);
    float h0 = mix(texture(u_ice_tex, vec3(uv, 0.0)).a, texture(u_ice_tex, vec3(uv, 2.0)).a, far);
    uv += (h0 - 0.5) * 0.009 * V.xy / (V.z + 0.42) * (1.0 - far);   // parallax: the ice has depth
    vec4 c = mix(texture(u_ice_tex, vec3(uv, 0.0)), texture(u_ice_tex, vec3(uv, 2.0)), far);
    vec4 m = mix(texture(u_ice_tex, vec3(uv, 1.0)), texture(u_ice_tex, vec3(uv, 3.0)), far);
    vec2 nxy = m.rg * 2.0 - 1.0;
    vec3 n = normalize(vec3(nxy, sqrt(max(1.0 - dot(nxy, nxy), 0.0))));
    float rough = clamp(m.b, 0.05, 1.0), ao = m.a, h = c.a;
    vec4 cf = vec4(0.0);
    float cfrost = 0.0;
    if (cracked)
    {
        cf = ice_crack_field(q, cfrost);
        float d0 = cf.x + cf.y * 0.35;
        float unused_f = 0.0;
        vec4 cfx = ice_crack_field(q + vec2(0.75, 0.0), unused_f);
        vec4 cfy = ice_crack_field(q + vec2(0.0, 0.75), unused_f);
        vec2 grad = vec2((cfx.x + cfx.y * 0.35) - d0, (cfy.x + cfy.y * 0.35) - d0);
        n = normalize(vec3(n.xy - grad * 1.8, n.z));
    }
    vec3 L = normalize(vec3(-0.3, -0.6, 0.75));
    vec3 H = normalize(L + V);
    float nl = max(dot(n, L), 0.0), nv = max(dot(n, V), 1e-3), nh = max(dot(n, H), 0.0);
    float F = 0.02 + 0.98 * pow(1.0 - nv, 5.0);           // ice: a water-like Fresnel
    float a = max(rough * rough, 0.01), a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    float spec = min(a2 / (3.14159265 * d * d) * 0.25 / nv, 30.0) * nl * (0.04 + F);
    vec3 R = reflect(-V, n);
    vec3 cave = mix(vec3(0.22, 0.30, 0.40), vec3(0.05, 0.08, 0.12), smoothstep(0.0, 0.8, R.z));
    vec3 body = mix(c.rgb, vec3(0.93, 0.97, 1.0), 0.35) * 1.25 * mix(vec3(0.88, 0.93, 1.0), vec3(1.0), smoothstep(0.1, 0.7, h));
    if (cracked)
    {
        body *= (1.0 + cf.w);
        body = mix(body, vec3(0.36, 0.64, 0.88), cf.y * 0.38);
        body = mix(body, vec3(0.96, 0.99, 1.04), cfrost);
        body = mix(body, vec3(0.11, 0.31, 0.56), cf.x * 0.68);
        body += vec3(0.95, 0.99, 1.04) * (cf.z * 0.34);
    }
    float shape = clamp(0.75 + 0.35 * dot(n, L), 0.5, 1.3);   // flat ice: 1
    vec3 col = body * mix(0.8, 1.0, ao) * shape * ls * (1.0 - 0.3 * F);
    col += cave * F * ls + vec3(0.92, 0.97, 1.0) * spec * ls * 0.5;
    return col;
}

vec3 ice_look(vec2 q, vec2 toward_eye, float ls)
{
    return ice_look_ex(q, toward_eye, ls, false);
}

// Lava: a molten surface, red to orange, mottled with yellow-hot blobs that well up and fade, a few darker cooling
// streaks, all carried along a slow, churning current. heat: 0 (cool) .. 1 (white-hot); it shines by itself.
// The clock (2026-12-05): each moving term arrives wrapped at its own lattice's repeat (ph0 = flow x, flow y, the
// current's drift x, y; ph1 = swirl x, swirl y, pulse), worked out from the seconds in doubles, so the pattern never
// jumps; u_time restarts every hour, and then the whole lava jumped at once.
vec3 lava_look(vec2 q, vec4 ph0, vec4 ph1, out float heat)
{
    vec2 x = q / 64.0;
    // the current: world-fixed, slowly churning; everything below is carried along it
    vec2 flow = vec2(lq_fbm(x * 0.25 + vec2(0.0, ph0.x), 400, 3), lq_fbm(x * 0.25 + vec2(4.7, 1.9) - vec2(ph0.y, 0.0), 400, 3));
    vec2 p = x + 2.0 * (flow - 0.5) + ph0.zw;
    // the mottling: blobs of a third of a subtile and smaller, folded by their own slow swirl
    vec2 sw = vec2(lq_fbm(p * 2.0 + vec2(ph1.x, 0.0), 3200, 2), lq_fbm(p * 2.0 + vec2(5.3, 3.1) - vec2(0.0, ph1.y), 3200, 2));
    float m = lq_fbm(p * 4.0 + 1.3 * sw, 6400, 3);
    float fine = lq_fbm(p * 14.0 + 2.0 * sw, 22400, 2);   // the speckle
    float big = lq_fbm(p * 0.5 + vec2(1.3, 8.2), 800, 2);
    float cool = smoothstep(0.58, 0.76, lq_fbm(p * 1.1 + vec2(9.4, 1.7) + 0.6 * sw, 1760, 3));
    float pulse = 0.94 + 0.06 * sin(ph1.z + 6.2831853 * big);
    heat = 0.24 + 0.56 * m + 0.16 * (big - 0.5) + 0.22 * (fine - 0.5);
    heat += 0.26 * smoothstep(0.60, 0.78, m) + 0.18 * smoothstep(0.62, 0.80, fine);   // the hot blobs and specks
    heat -= 0.26 * cool;                        // the cooling streaks
    heat = clamp(heat * pulse, 0.0, 1.0);
    vec3 c = mix(vec3(0.10, 0.012, 0.004), vec3(0.50, 0.035, 0.005), smoothstep(0.05, 0.32, heat));
    c = mix(c, vec3(0.88, 0.13, 0.010), smoothstep(0.30, 0.55, heat));
    c = mix(c, vec3(1.00, 0.40, 0.030), smoothstep(0.52, 0.74, heat));
    c = mix(c, vec3(1.00, 0.74, 0.200), smoothstep(0.72, 0.90, heat));
    c = mix(c, vec3(1.00, 0.95, 0.620), smoothstep(0.90, 1.00, heat));
    return c;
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
    // Use the bowls' local UVs. On the jets V increases with flight time.
    if (v_water > 3.5) t_uv.y -= 80.0 * u_time;
    if ((v_water > 0.5) && (u_water > 0.0))
        t_uv += water_ripple(t_uv);

    // --- Compute raw shade (fade table row) ---
    // v_shade = (S>>16) / 32.0 where S = shade_intensity<<8.
    // This directly maps to fade table rows: 0.0 = row 0 (black),
    // 1.0 = row 32 (full brightness).  Used as-is for palette LUT modes.
    float raw_shade;
    bool broken = (v_gflags == 6.0);
    if (u_lighting_mode == 0 || broken) {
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
    // LAVA_SHADER: lava drawn here, shining by itself (its cooler parts lit as the tile would be)
    if ((u_lava > 0.5) && (u_water_mapped > 0.5) && (v_heat > 0.5))
    {
        vec3 p = vec3(v_ndc, 1.0);
        vec2 q = vec2(dot(u_water_mx, p), dot(u_water_my, p)) / max(dot(u_water_mz, p), 1e-6);
        if (u_lava < 1.5)
            q = floor(q) + 0.5;   // the tiles' texel size (32 a subtile)
        float ls = (u_darkness_mode == 0)
            ? pow(clamp(max(raw_shade, u_ambient) * u_shade_scale, 0.0, max(u_shade_max, 1.0)), u_shade_gamma)
            : clamp(raw_shade, 0.0, 1.0);
        float heat;
        vec3 c = lava_look(q, u_lava_ph0, u_lava_ph1, heat);
        fragColor.rgb = c * mix(max(ls, 0.3), 1.0, smoothstep(0.2, 0.55, heat));
    }
    // WATER_SHADER: water drawn here (water_nv), on the ground map
    if ((u_water_shader > 0.5) && (u_water_mapped > 0.5) && (v_water > 0.5))
    {
        vec3 p = vec3(v_ndc, 1.0);
        vec2 q = vec2(dot(u_water_mx, p), dot(u_water_my, p)) / max(dot(u_water_mz, p), 1e-6);
        if (v_water > 2.5) q = t_uv;
        vec2 up = vec2(u_water_mx.y, u_water_my.y);   // the ground's way up the screen: away from the eye
        vec2 toward_eye = (dot(up, up) > 1e-12) ? -normalize(up) : vec2(0.0, 1.0);
        float ls = (u_darkness_mode == 0)
            ? pow(clamp(max(raw_shade, u_ambient) * u_shade_scale, 0.0, max(u_shade_max, 1.0)), u_shade_gamma)
            : clamp(raw_shade, 0.0, 1.0);
        vec3 wtl = water_tile_mean() * ls;
        fragColor.rgb = water_marks(q, water_nv(q, u_time, toward_eye, ls, wtl), u_time, wtl);
    }
    // ICE_SHADER: ice drawn here. A floor-level top knows its ground exactly (its subtile and texel: v_stl + v_uv),
    // others take the ground map. ICE_SHADER edges (the user, 2026-12-05: "Ice now needs procedurally generated
    // blending with its adjacent different kind slabs. Snow would need this too"): floors beside ice and snow take
    // them in a ragged edge (noise on the ground), with a thin veil of frost or powder beyond, so the slabs' straight
    // sides are not seen. Ice and snow only spread outward: their own tiles stay whole; ice goes over snow.
    // The fault is a property of the original dirt, before any sprites.
    // Local coordinates arrive in map units, eight per texture pixel.
    if (broken && u_break.x > 0.0)
    {
        vec2 local = v_stl + floor(v_uv)*8.0 + 4.0;
        vec2 uv = local/(2.0*u_break.x) + 0.5;
        vec4 clay = texture(u_crust,uv);
        float f = u_break.w * smoothstep(0.0,0.085,u_break.y-clay.a);
        vec3 soil = fragColor.rgb;
        vec3 torn = soil*(1.0-0.91*clay.r) + (soil*0.74+vec3(0.22,0.12,0.042))*clay.g;
        fragColor.rgb = mix(soil,torn,f);
    }
    bool gnd = (v_gflags > 0.5 && !broken);
    if ((u_ice > 0.5) && (gnd || (u_water_mapped > 0.5) || (v_known > 0.5)))
    {
        vec2 q;
        // an upright face (an Abyss pit's wall under ice, 2026-12-05): the ice laid on the wall itself, along it and
        // down it, fixed to the world (the dungeon view knows its corners' places); without its place (Possession), the
        // tile's own texels; the ground map would smear it down the wall
        vec3 wn = (v_known > 0.5) ? cross(dFdx(vWorldPos), dFdy(vWorldPos)) : vec3(0.0, 0.0, 1.0);
        bool upright = !gnd && (v_ice > 0.5) && ((v_known < 0.5) || (abs(wn.z) < 0.7 * length(wn)));
        if (gnd)
            q = v_stl + v_uv;
        else if (upright && (v_known > 0.5))
        {
            vec2 w = u_world_origin * 32.0 + vWorldPos.xy / 8.0;   // texels: 32 a subtile (256 map units)
            q = vec2((abs(wn.x) > abs(wn.y)) ? w.y : w.x, 512.0 - vWorldPos.z / 8.0);
        }
        else if (upright)
            q = v_uv + vec2(512.0);
        else
        {
            vec3 p = vec3(v_ndc, 1.0);
            q = vec2(dot(u_water_mx, p), dot(u_water_my, p)) / max(dot(u_water_mz, p), 1e-6);
        }
        vec2 up = vec2(u_water_mx.y, u_water_my.y);   // the ground's way up the screen: away from the eye
        vec2 toward_eye = ((u_water_mapped > 0.5) && (dot(up, up) > 1e-12)) ? -normalize(up) : vec2(0.0, 1.0);
        int gf = int(v_gflags + 0.5);
        if (v_ice > 0.5)
        {
            bool cracked_ice = (gnd && (gf == 7)) ||
                ((u_ground.x > 0.5) && (texture(u_ground_mask, vec3((q + u_ground.yz) / (96.0 * 256.0), 0.0)).b > 0.45));
            fragColor.rgb = ice_look_ex(q, toward_eye, ice_light(raw_shade, fade_v), cracked_ice);
        }
        else if (gnd && (u_ground.x > 0.5) && ((gf & 2) == 0))
        {
            // the mask, a slab a texel: how near the nearest ice (r) and snow (g) slab is, 1 on it, 0 four slabs off
            // (slab middles apart), so here 4 (1 - m) - 0.5 slabs from its side
            vec4 m = texture(u_ground_mask, vec3((q + u_ground.yz) / (96.0 * 256.0), 0.0));
            if (m.r + m.g > 0.004)
            {
                // the ragged edge: noise on the ground, two scales (lattices repeat every 102400 texels: no seam)
                // (the user: "let it procedurally blend up to 3 slabs": whole at the side, thinning into patches and
                // islands, none past 3 slabs; a veil of frost or powder round them)
                float e = (0.45 * lq_fbm(q / 256.0, 400, 2) + 0.35 * lq_fbm(q / 64.0, 1600, 2) + 0.2 * lq_fbm(q / 16.0, 6400, 2) - 0.5) * 3.0;
                e = clamp(e, -0.5, 0.5);   // (so the farthest patches reach 3 slabs)
                if (((gf & 4) == 0) && (m.g > 0.004) && (u_snow_src.x > -0.5))
                {
                    float v = 1.0 - (4.0 * (1.0 - m.g) - 0.5) / 3.0 + e;   // 1 at the side, 0 three slabs out, + noise
                    float a = max(smoothstep(0.47, 0.53, v), 0.3 * smoothstep(0.3, 0.47, v));
                    if (a > 0.0)
                    {
                        // drawn as the snow tiles are: shaded by the fade tables (or the linear light), the
                        // palette-correct bilinear filter when it is on, and its relief (the user, 2026-12-05: "Why is
                        // the blend to dirt a different textured snow?" - it had the snow's colours only)
                        int st = int(u_snow_src.y + 0.5);
                        vec2 qs = q;
                        float sl = u_snow_src.x;
                        float lin = (u_darkness_mode != 0) ? 1.0
                            : pow(clamp(max(raw_shade, u_ambient) * u_shade_scale, 0.0, max(u_shade_max, 1.0)), u_shade_gamma);
                        vec3 sc;
                        if (u_tile_filter == 1)
                        {
                            vec2 px = qs - 0.5;
                            vec2 f = fract(px);
                            ivec2 b0 = ivec2(floor(px));
                            vec3 c00 = snow_texel(st, sl, b0, fade_v), c10 = snow_texel(st, sl, b0 + ivec2(1, 0), fade_v);
                            vec3 c01 = snow_texel(st, sl, b0 + ivec2(0, 1), fade_v), c11 = snow_texel(st, sl, b0 + ivec2(1, 1), fade_v);
                            sc = mix(mix(c00, c10, f.x), mix(c01, c11, f.x), f.y);
                        }
                        else
                            sc = snow_texel(st, sl, ivec2(floor(qs)), fade_v);
                        sc *= lin;
                        if (u_relief > 0.0)
                            sc *= relief_of(st, sl, ivec2(floor(qs)));
                        fragColor.rgb = mix(fragColor.rgb, sc, a);
                    }
                }
                if (m.r > 0.004)
                {
                    float v = 1.0 - (4.0 * (1.0 - m.r) - 0.5) / 3.0 + e;
                    float a = max(smoothstep(0.47, 0.53, v), 0.35 * smoothstep(0.3, 0.47, v));
                    if (a > 0.0)
                        fragColor.rgb = mix(fragColor.rgb, ice_look(q, toward_eye, ice_light(raw_shade, fade_v)), a);
                }
            }
        }
        if ((u_ground.w > 2.5) && gnd)   // KFX_GROUND_DEBUG=3: the ground position, ramps 8 subtiles long (must be smooth)
            fragColor.rgb = vec3(fract(q / 256.0), 0.0);
        else if ((u_ground.w > 1.5) && gnd && (u_water_mapped > 0.5))   // KFX_GROUND_DEBUG=2: how the tile's U, V run on the ground
        {
            vec3 p = vec3(v_ndc, 1.0);
            vec2 qm = vec2(dot(u_water_mx, p), dot(u_water_my, p)) / max(dot(u_water_mz, p), 1e-6);
            mat2 je = mat2(dFdx(v_uv), dFdy(v_uv)), jm = mat2(dFdx(qm), dFdy(qm));
            mat2 mm = je * inverse(jm);   // ground -> U, V
            fragColor.rgb = vec3(mm[0][0], mm[1][0], mm[0][1]) * 0.5 + 0.5;   // (dU/dx, dU/dy, dV/dx)
        }
        else if ((u_ground.w > 0.5) && gnd)   // KFX_GROUND_DEBUG: subtile edges in magenta, the mask in red (ice) and green (snow)
        {
            vec4 m = texture(u_ground_mask, vec3((q + u_ground.yz) / (96.0 * 256.0), 0.0));
            fragColor.rgb = mix(fragColor.rgb, vec3(m.r, m.g, 0.0), 0.5 * max(m.r, m.g));
            vec2 gq = abs(fract(q / 32.0 + 0.5) - 0.5) * 32.0;
            if (min(gq.x, gq.y) < 0.8)
                fragColor.rgb = vec3(1.0, 0.0, 1.0);
        }
    }
    if ((v_water > 0.5) && (u_water > 0.0))
    {
        // the ground under this point in texels (the engine's map for this frame), else the tile's own texels
        vec3 p = vec3(v_ndc, 1.0);
        vec2 q = (u_water_mapped > 0.5) ? vec2(dot(u_water_mx, p), dot(u_water_my, p)) / max(dot(u_water_mz, p), 1e-6)
                                        : t_uv;
        if (v_water > 2.5) q = t_uv;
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
    if (v_water < -0.5) {
        // The plinths use the gold inlay on tile 519 (blood_fountain.inc).
        // Preserve its patina, with a narrow highlight on the raised lips.
        if (v_tile == 519) {
            float grain = noise2d(v_uv * vec2(1.65, 2.35));
            float polish = smoothstep(0.85, 1.30, v_shade) * smoothstep(0.48, 0.92, fragColor.r);
            fragColor.rgb *= vec3(0.89, 0.69, 0.55) * (0.90 + 0.19*grain);
            fragColor.rgb += vec3(0.16, 0.14, 0.10) * polish;
        } else {
            float grain = noise2d(v_uv * 0.55) + noise2d(v_uv * 0.13);
            fragColor.rgb = vec3(0.52,0.35,0.19) * v_shade * (0.62 + 0.32*grain);
        }
    }
    if (v_water > 3.5) {
        // Rounded strands and highlights travelling with the water.
        float crest = noise2d(t_uv * vec2(0.16,0.24));
        fragColor.rgb *= 0.80 + 0.45 * crest + 0.18*cos(0.392699*v_uv.x);
        fragColor.rgb += vec3(0.26) * smoothstep(0.55,0.90,crest) * v_shade;
    }
    // Bloody Pool. Deep crimson even in the palette's lavender highlights.
    // Keep the lit water's contrast, ripples, marks and moving reflections.
    if (v_water > 1.5)
    {
        float light = dot(fragColor.rgb, vec3(0.73,0.18,0.09));
        float gleam = smoothstep(0.72,1.0,light);
        float red = 0.72 * light / (1.0 + 0.23*light);
        fragColor.rgb = red * vec3(1.0,0.075,0.105) + gleam * vec3(0.10,0.06,0.035);
    }
    // Dynamic lighting permits shades up to 1.6. Roll off the bright end before the
    // first colour target clips it. Scale RGB together to keep the texture's hue.
    if (u_shade_max > 1.0)
    {
        float peak = max(fragColor.r, max(fragColor.g, fragColor.b));
        if (peak > 0.5)
            fragColor.rgb *= (1.0 - 0.25 / peak) / peak;
    }
    if (v_plan > 0.5)
    {
        // a door plan's pale blue ghost, as an unarmed trap reads over the floor (the user, 2026-12-03)
        float lum = dot(fragColor.rgb, vec3(0.3, 0.5, 0.2));
        fragColor.rgb = mix(fragColor.rgb, lum * vec3(0.80, 0.95, 1.45) + vec3(0.03, 0.05, 0.10), 0.7);
    }
    if (u_mist[0].z > 1.5)
    {
        // Possession uses perspective-correct near triangles. Far ones
        // keep their view depth in 16-unit painter buckets.
        float depth = gl_FragCoord.w < .5 ? 1./(256.*gl_FragCoord.w) : gl_FragCoord.z*u_mist[1].w;
        vec3 axis = u_mist[4].xyz + v_ndc.x*u_mist[2].xyz + v_ndc.y*u_mist[3].xyz;
        fragColor.rgb = forestMist(fragColor.rgb, u_mist[1].xyz + axis*depth);
    }
    else if (u_mist[0].z > .5 && v_known > .5)
        fragColor.rgb = forestMist(fragColor.rgb, vWorldPos/256. + vec3(u_mist[0].xy,0.));
    if (u_heat_mask > 0.5)
        fragColor.a = 1.0 - v_heat;
}
)glsl";

// Depth effects (keeperfx.cfg DEPTH_SHADOWS, 2026-12-04): the tiles drawn a second time, into the world-position target
// (RGBA16F): where each pixel is in the world (x, y in subtiles from the camera's subtile, h in cubes), and which way its
// face looks in alpha (1 up, 2/3 +x/-x, 4/5 +y/-y; 0 = nothing known). The engine's depth buffer only holds each
// polygon's painter bucket; this holds the true place. The face's direction comes from the place's change across the
// pixel (one flat face per triangle); u_flip = -1 turns it round because the map's y runs south (a left-handed world;
// checked with KFX_DEPTHFX_DEBUG=1: the faces seen from the south must come out +y).
// The inputs are those of WORLD_FRAGMENT_SHADER, in its order (Vulkan matches them by position).
constexpr const char* WORLD_GBUF_FRAGMENT_SHADER = R"glsl(
#version 330 core
in vec2  v_uv;
in float v_shade;
in vec2  v_stl;
flat in float v_layer;
flat in int v_tile;
flat in float v_heat;
flat in float v_water;
flat in float v_plan;
noperspective in vec2 v_ndc;
in vec3  vWorldPos;
flat in float v_known;
uniform float u_flip;
out vec4 fragColor;
void main()
{
    if (v_known < 0.5)
    {
        fragColor = vec4(0.0);
        return;
    }
    vec3 p = vWorldPos / 256.0;
    vec3 n = cross(dFdx(p), dFdy(p)) * u_flip;
    vec3 a = abs(n);
    float code;
    if ((a.z >= a.x) && (a.z >= a.y))
        code = (v_heat > 0.5) ? 1.25 : 1.0;   // (lava: 1.25, still "up" to every test; the depth effects spare it)
    else if (a.x >= a.y)
        code = (n.x > 0.0) ? 2.0 : 3.0;
    else
        code = (n.y > 0.0) ? 4.0 : 5.0;
    fragColor = vec4(p, code);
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
    if (v_layer < 0.0)
    {
        // A sphere's shadow under the pine. The floor projection supplies the foreshortening.
        float radius = length(2.0 * v_uv - 1.0);
        float coverage = 1.0 - smoothstep(0.38, 1.0, radius);
        fragColor = vec4(vec3(1.0 - v_darken * coverage), 1.0);
        return;
    }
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
uniform float u_dynamic_lighting;
uniform vec2 u_dst_size;
uniform float u_strength;
void main()
{
    vec2 dp = floor(v_uv * u_dst_size) + 0.5;
    vec3 c = post_px(u_scene, ivec2(dp));
    vec3 g = post_bilinear(u_bloom, dp / u_dst_size * vec2(textureSize(u_bloom, 0)));
    // Keep the halo over dark surroundings, but leave detail in the lit surface.
    if (u_dynamic_lighting > 0.5)
    {
        float peak = max(c.r, max(c.g, c.b));
        g *= (1.0 - peak) * (1.0 - 0.5 * peak);
    }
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
    // A stack of lights may use up to half the remaining headroom. Keep the
    // tint's darker channels and scale the added light by one common factor.
    vec3 extra = max(c - s.rgb, vec3(0.0));
    float lift = max(extra.r, max(extra.g, extra.b));
    float room = max(1.0 - max(s.r, max(s.g, s.b)), 0.0);
    fragColor = vec4(min(c, s.rgb) + extra * (room / max(room + 2.0 * lift, 1e-6)), s.a);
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
// Interpolated lattice noise in local sphere space, continuous across the seam.
float mistHash(vec3 p)
{
    p = fract(p*vec3(0.1031,0.1030,0.0973));
    p += dot(p,p.yzx+33.33);
    return fract((p.x+p.y)*p.z);
}
float mistNoise(vec3 p)
{
    vec3 b = floor(p), f = fract(p);
    f = f*f*(3.0-2.0*f);
    vec3 x = vec3(1,0,0), y = vec3(0,1,0), z = vec3(0,0,1);
    return mix(mix(mix(mistHash(b),mistHash(b+x),f.x),
                   mix(mistHash(b+y),mistHash(b+x+y),f.x),f.y),
               mix(mix(mistHash(b+z),mistHash(b+x+z),f.x),
                   mix(mistHash(b+y+z),mistHash(b+x+y+z),f.x),f.y),f.z);
}
void main()
{
    if (v_add > 1.5)
    {
        vec3 n = normalize(v_color.xyz);
        // The Wight uses both sides of a floor-cut dome. Bend thin layers
        // with a slower current and taper them away at grazing angles.
        if (v_color.w < 0.0) {
            float t = v_uv.y;
            vec3 flow = vec3(cos(t),sin(t),0.42*sin(t+1.6));
            vec3 p = n*3.1 + flow*0.67;
            float cloud = mistNoise(p);
            float curl = mistNoise(p*2.3-flow);
            vec3 strands = n*vec3(5.0,5.0,19.0) + flow;
            strands.z += 4.4*cloud + 1.9*curl;
            float folds = 0.66*mistNoise(strands) + 0.24*mistNoise(strands*2.1)
                        + 0.10*mistNoise(strands*4.3);
            float density = smoothstep(0.36,0.79,folds)*smoothstep(0.17,0.78,cloud);
            float fade = smoothstep(0.02,0.36,abs(v_uv.x));
            float a = (-v_color.w)*fade*(0.016 + 0.33*density);
            fragColor = vec4(vec3(0.012,0.46,0.039)*a,a);
            return;
        }
        // The Soul Container lights only the near side of its glass.
        if (v_uv.x < 0.0) discard;
        float facing = clamp(v_uv.x, 0.0, 1.0);
        float pulse = 0.76 + 0.24*v_color.w;
        float rim = pow(1.0-facing, 2.4);
        float a = v_uv.y;
        vec3 light = normalize(vec3(-0.52 + 0.11*cos(a),0.14 + 0.12*sin(a),0.84));
        float spec = pow(max(0.0, dot(n,light)), 32.0);
        float sky = smoothstep(-0.7,0.98,n.z);
        float opacity = (0.14 + 0.21*sky + 0.26*rim) * pulse;
        vec3 glass = mix(vec3(0.015,0.06,0.37),vec3(0.045,0.44,1.0),sky);
        vec3 shine = (vec3(0.04,0.48,1.0)*rim + vec3(0.42,0.88,1.0)*spec*0.70) * pulse;
        fragColor = vec4(glass*opacity + shine, opacity);
        return;
    }
    float d = length(v_uv);
    if (d >= 1.0)
        discard;
    float a = v_color.a * (1.0 - smoothstep(0.25, 1.0, d));
    vec3 c = v_color.rgb * (v_add > 0.5 ? (1.0 + 0.8 * (1.0 - smoothstep(0.0, 0.35, d))) : 1.0);
    fragColor = vec4(c * a, v_add > 0.5 ? 0.0 : a);
}
)glsl";

// Creature models (keeperfx.cfg CREATURE_MODELS, 2026-12-04): a rigged mesh skinned here from its baked bone table
// (u_bones: a row a frame, three texels a bone = its 3x4 matrix, rest pose -> posed), two frames mixed. u_xf maps
// model space to NDC (the dungeon view's projection is affine: engine_render.c works it out per creature), u_nm to
// screen-space normals. The true-colour texture is lit by the creature's shade and the direction of its nearest
// lights; depth is written (LEQUAL, the painter buckets' depth), so the mesh hides itself and walls hide it.
constexpr const char* CREATURE_MESH_VERTEX_SHADER = R"glsl(
#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_nrm;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_joints;
layout(location = 4) in vec4 a_weights;
uniform sampler2D u_bones;
uniform vec4 u_xf0;
uniform vec4 u_xf1;
uniform vec4 u_xf2;
uniform vec4 u_xfw;      // the divisor's row: (0,0,0,1) for the dungeon view, the view depth in Possession
uniform vec4 u_nm0;
uniform vec4 u_nm1;
uniform vec4 u_nm2;
uniform vec4 u_frames;   // bone-table row of frame A, of frame B, the mix
out vec2 v_uv;
out vec3 v_nrm;
uniform vec3 u_mist_pose[2];
out vec3 v_mist_point;
vec4 bone_row(int b, int r, int f)
{
    return texelFetch(u_bones, ivec2(b * 3 + r, f), 0);
}
void main()
{
    int fa = int(u_frames.x + 0.5);
    int fb = int(u_frames.y + 0.5);
    vec4 hp = vec4(a_pos, 1.0);
    vec3 p = vec3(0.0);
    vec3 n = vec3(0.0);
    for (int i = 0; i < 4; i++)
    {
        float w = a_weights[i];
        if (w <= 0.0)
            continue;
        int b = int(a_joints[i] * 255.0 + 0.5);   // normalized bytes (Vulkan has no required scaled format)
        vec4 r0 = mix(bone_row(b, 0, fa), bone_row(b, 0, fb), u_frames.z);
        vec4 r1 = mix(bone_row(b, 1, fa), bone_row(b, 1, fb), u_frames.z);
        vec4 r2 = mix(bone_row(b, 2, fa), bone_row(b, 2, fb), u_frames.z);
        p += w * vec3(dot(r0, hp), dot(r1, hp), dot(r2, hp));
        n += w * vec3(dot(r0.xyz, a_nrm), dot(r1.xyz, a_nrm), dot(r2.xyz, a_nrm));
    }
    vec3 sc = u_mist_pose[1];
    v_mist_point = u_mist_pose[0] + vec3(dot(sc.xy,p.xy),dot(vec2(sc.y,-sc.x),p.xy),sc.z*p.z);
    vec4 mp = vec4(p, 1.0);
    float w = dot(u_xfw, mp);
    gl_Position = vec4(dot(u_xf0, mp), dot(u_xf1, mp), dot(u_xf2, mp) * w, w);
    v_nrm = vec3(dot(u_nm0.xyz, n), dot(u_nm1.xyz, n), dot(u_nm2.xyz, n));
    v_uv = a_uv;
}
)glsl";

constexpr const char* CREATURE_MESH_FRAGMENT_SHADER = R"glsl(
#version 330 core
)glsl" FOREST_MIST_COMMON R"glsl(
in vec3 v_mist_point;
uniform vec3 u_mist_pose[2];
vec3 meshMist(vec3 c)
{
    if (u_mist[0].z < .5 || u_mist_pose[1].z <= 0.) return c;
    return forestMist(c, v_mist_point+vec3(u_mist[0].xy,0.));
}
uniform sampler2D u_tex;
uniform vec4 u_light;   // screen-space direction toward the light (x right, y down, z toward the viewer)
uniform vec4 u_shade;   // x: brightness (1 = fully lit)
uniform vec4 u_flash;   // rgb, amount (hit, the Hand's blink)
uniform vec4 u_shine;   // gem shine (Keepsakes diamonds): sparkle, fire, rim, on (w = 1); 0 for creatures
in vec2 v_uv;
in vec3 v_nrm;
out vec4 fragColor;
// Gem shine (2026-12-14, same maths as the diamond model's Blender material "Diamond Shine"): the view
// direction mirrored on the facet's normal is compared with 12 light directions (a tilted icosahedron round the
// gem, in screen space); a facet flashes white whole when its mirror direction comes within 9 degrees of one
// (smoothstep, flat normals), the same lights split 4.5 degrees apart into red, green and blue (11-degree lobes)
// give the rainbow fire, and a fresnel rim lights the edges turning away. The gem turning makes the flashes jump.
const vec3 GEM_L[12] = vec3[12](
    vec3(-0.5161, 0.7842, 0.3446), vec3(0.5161, 0.8428, 0.1528), vec3(-0.5161, -0.8428, -0.1528),
    vec3(0.5161, -0.7842, -0.3446), vec3(0.1623, -0.7469, 0.6448), vec3(0.1623, 0.2586, 0.9522),
    vec3(-0.1623, -0.2586, -0.9522), vec3(-0.1623, 0.7469, -0.6448), vec3(0.7347, 0.1983, -0.6487),
    vec3(0.9353, -0.1034, 0.3383), vec3(-0.9353, 0.1034, -0.3383), vec3(-0.7347, -0.1983, 0.6487));
// a flash: a bell curve of the angle between the reflection and a light, exp(-angle^2 / (2 k)) with k = sigma^2
// (1 - cos a ~ a^2 / 2), so a facet's flash swells and fades as the gem turns (user 2026-12-14: "the shine while
// turning appears too instant"; it was a 9-degree step with a flat top, on and off in about 0.15 s)
float gem_lobe(vec3 r, vec3 l, float k)
{
    return exp((dot(r, l) - 1.0) / k);
}
vec3 gem_turn(vec3 l, float a)   // about the screen's vertical axis
{
    float c = cos(a), s = sin(a);
    return vec3(c * l.x + s * l.z, l.y, -s * l.x + c * l.z);
}
void main()
{
    // Forest study only. Match terrain texels, stepped light and warm palette shadows.
    if (u_light.w > 1.5)
    {
        ivec2 sz = textureSize(u_tex, 0);
        ivec2 p = clamp(ivec2(v_uv * vec2(sz)), ivec2(0), sz-1);
        vec4 ink = texelFetch(u_tex,p,0);
        if (ink.a < 0.5) discard;
        vec3 n = normalize(v_nrm);
        float key = max(dot(n, u_light.xyz), 0.0);
        float l = (0.57 + 0.44*key + 0.11*max(n.z,0.0))*u_shade.x;
        float d = float((p.x ^ p.y) & 1);
        l = floor(l*12.0 + 0.23 + 0.54*d)/12.0;
        vec3 rgb = ink.rgb * vec3(1.08,1.0,0.84) * l;
        fragColor = vec4(meshMist(floor(rgb*63.0+0.5)/63.0),1.0);
        return;
    }
    vec4 c = texture(u_tex, v_uv);
    if (c.a < 0.5)
        discard;
    vec3 n = normalize(v_nrm);
    float key = max(dot(n, u_light.xyz), 0.0);
    float lit = 0.42 + 0.5 * key + 0.16 * max(n.z, 0.0);
    if (u_shine.w > 0.5)
    {
        // body: the texture with deeper darks (Blender: Contrast 1.6; lighter here, the dungeon is dark)
        vec3 body = pow(c.rgb, vec3(1.35)) * 0.95;
        vec3 col = body * (0.55 + 0.45 * key + 0.25 * max(n.z, 0.0)) * max(u_shade.x, 0.45);
        // R = reflect(-V, n) with V = (0, 0, 1) toward the viewer
        vec3 r = vec3(2.0 * n.z * n.x, 2.0 * n.z * n.y, 2.0 * n.z * n.z - 1.0);
        const float WK = 0.01493;   // white: sigma 7 degrees
        const float FK = 0.02467;   // fire: sigma 9 degrees
        const float SPLIT = 0.07854;              // 4.5 degrees
        float white = 0.0;
        vec3 fire = vec3(0.0);
        for (int i = 0; i < 12; i++)
        {
            vec3 l = GEM_L[i];
            white += gem_lobe(r, l, WK);
            fire += vec3(gem_lobe(r, gem_turn(l, -SPLIT), FK), gem_lobe(r, l, FK),
                         gem_lobe(r, gem_turn(l, SPLIT), FK));
        }
        float rim = pow(1.0 - max(n.z, 0.0), 3.0);
        // the flashes are the gem's own light: shown even in the dark, a little weaker there
        float glow = 0.6 + 0.4 * clamp(u_shade.x, 0.0, 1.0);
        col += (vec3(white * u_shine.x) + fire * u_shine.y + vec3(rim * u_shine.z)) * glow;
        fragColor = vec4(mix(col, u_flash.rgb, u_flash.a), 1.0);
        return;
    }
    vec3 col = meshMist(c.rgb * lit * u_shade.x);
    fragColor = vec4(mix(col, u_flash.rgb, u_flash.a), 1.0);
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
// Possession (2026-12-04): a perspective view, where the waves are laid on the lava itself: the ground under a pixel in
// texels is (dot(u_gx, n), dot(u_gy, n)) / dot(u_gz, n), n = (the 3D view's NDC, 1); u_vp: that view in this target
uniform float u_ground;
uniform vec3 u_gx;
uniform vec3 u_gy;
uniform vec3 u_gz;
uniform vec4 u_vp;
const float HEAT_F = 6.2831853 / 560.0;
const float HEAT_G = HEAT_F * 0.7;    // (a texel counted as 0.7 of a 480-line pixel, as the dungeon view: period 800)
vec3 ground_at(vec2 d)   // xy: texels; z: 1 on the ground in front of the camera, else 0
{
    vec3 n = vec3((d - u_vp.xy) / u_vp.zw * 2.0 - 1.0, 1.0);
    float w = dot(u_gz, n);
    if (w <= 0.0)
        return vec3(0.0);
    return vec3(dot(u_gx, n) / w, dot(u_gy, n) / w, 1.0);
}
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
        vec2 q;
        float fade = 1.0;
        if (u_ground > 0.5)
        {
            // on the ground; where its texels shrink below a few pixels the waves fade (they would only flicker)
            vec3 g0 = ground_at(dp), g1 = ground_at(dp + vec2(1.0, 0.0)), g2 = ground_at(dp + vec2(0.0, 1.0));
            float tpp = max(length(g1.xy - g0.xy), length(g2.xy - g0.xy)) * u_scale;   // texels a 480-line pixel
            fade = g0.z * g1.z * g2.z * smoothstep(4.0, 8.0, 16.6 / max(tpp, 1e-4));
            q = g0.xy * HEAT_G;
        }
        else
            q = (dp / u_scale - u_origin) * HEAT_F;
        float t = u_time;
        float wx = sin(q.y * 21.0 - t * 3.3 + 2.0 * sin(q.x * 4.0 + t * 0.6))
                 + 0.5 * sin(q.y * 45.0 - t * 5.1 + q.x * 3.0);
        float wy = sin(q.x * 17.0 + t * 2.1 + 2.0 * sin(q.y * 5.0 - t * 0.8))
                 + 0.5 * sin(q.x * 38.0 - t * 4.3);
        vec2 off = vec2(wx, 0.6 * wy) * (u_amp * u_scale * h * fade / 1.5);
        c = post_bilinear(u_scene, dp + off);
    }
    if (u_debug > 0.5)
    {
        c = mix(c, vec3(1.0, 0.0, 0.0), 0.6 * h);
        if (u_ground > 0.5)
        {
            // Possession: the ground's subtile grid (32 texels): it must sit on the tiles' edges
            vec3 g0 = ground_at(dp), g1 = ground_at(dp + vec2(1.0, 1.0));
            vec2 g = abs(fract(g0.xy / 32.0 + 0.5) - 0.5) * 32.0;
            if ((g0.z > 0.5) && (min(g.x, g.y) < 0.8 * max(length(g1.xy - g0.xy), 0.05)))
                c = vec3(1.0, 1.0, 0.0);
        }
        else
        {
            vec2 g = abs(fract((dp / u_scale - u_origin) / 56.0 + 0.5) - 0.5) * 56.0;   // the waves' grid: it rides the ground
            if (min(g.x, g.y) < 0.6)
                c = vec3(1.0, 1.0, 0.0);
        }
    }
    fragColor = vec4(c, 1.0);
}
)glsl";

// Depth shadows (keeperfx.cfg DEPTH_SHADOWS, 2026-12-04): soft, wide shadows where walls meet the floor and in narrow
// gaps, from the world-position target (WORLD_GBUF_FRAGMENT_SHADER). Round each pixel, points within u_radius subtiles
// (on the screen: that many subtiles at this zoom) are looked at; those above the pixel's face (toward its normal)
// close it in. A spiral of samples turned per pixel. Drawn inside the world pass after the tiles, before the shadows
// and sprites, so creatures are not darkened; alpha (the heat shimmer's lava mask) is kept.
constexpr const char* POST_DFX_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_scene;
uniform sampler2D u_gbuf;
uniform vec2 u_dst_size;
uniform float u_shadows;      // how dark a closed-in point gets (0: off)
uniform float u_radius;       // how far round a point is looked at, in subtiles
uniform float u_debug;        // KFX_DEPTHFX_DEBUG: 1 the faces' directions + the subtile grid, 2 the shadows alone,
                              // 3 the rims alone
uniform float u_rims;         // WALL_RIMS: how strongly the rounded edges are lit (0: off)
uniform float u_rim_w;        // ... how far from the edge the rounding reaches, in subtiles
uniform float u_wave;         // ROUGH_EDGES: how far an edge wanders either way, in subtiles (0: off)
uniform vec2 u_origin;        // the subtile the places are measured from (the waves stay with the world)
uniform float u_grid;         // HIDE_TILE_GRID: how wide a seam's band is either side, in subtiles (0: off)
uniform float u_grid_tint;    // ... how much the slow tint over the faces varies
uniform float u_gaps;         // DARK_WALL_SIDES: how dark the walls' sides get (0: off)
uniform float u_gap_soft;     // ... how much of their texture's contrast is taken away
// (the rims: a light from above, a little from the south-west; the map's y runs south)
const vec3 k_rim_light = vec3(-0.38, 0.52, 0.76);
float rim_lambert(vec3 n)
{
    return 0.42 + 0.58 * max(dot(n, k_rim_light), 0.0);
}
vec4 gb(ivec2 q)
{
    return texelFetch(u_gbuf, clamp(q, ivec2(0), ivec2(u_dst_size) - 1), 0);
}
vec3 face_normal(float code)
{
    if (code < 1.5) return vec3(0.0, 0.0, 1.0);
    if (code < 2.5) return vec3(1.0, 0.0, 0.0);
    if (code < 3.5) return vec3(-1.0, 0.0, 0.0);
    if (code < 4.5) return vec3(0.0, 1.0, 0.0);
    return vec3(0.0, -1.0, 0.0);
}
// a pixel's size in subtiles, from the neighbours on the same face
float px_size(ivec2 p, vec4 g)
{
    float wpp = 0.0;
    vec4 n1 = gb(p + ivec2(1, 0)), n2 = gb(p - ivec2(1, 0)), n3 = gb(p + ivec2(0, 1)), n4 = gb(p - ivec2(0, 1));
    if (abs(n1.a - g.a) < 0.5) wpp = max(wpp, distance(n1.xyz, g.xyz));
    if (abs(n2.a - g.a) < 0.5) wpp = max(wpp, distance(n2.xyz, g.xyz));
    if (abs(n3.a - g.a) < 0.5) wpp = max(wpp, distance(n3.xyz, g.xyz));
    if (abs(n4.a - g.a) < 0.5) wpp = max(wpp, distance(n4.xyz, g.xyz));
    return (wpp > 1e-4) ? wpp : 0.02;
}
float cell_hash(ivec3 c)
{
    uint h = (uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u) ^ (uint(c.z) * 83492791u);
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return float(h & 0xffffu) / 65535.0;
}
float value_noise(vec3 x)
{
    ivec3 i = ivec3(floor(x));
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    float a = mix(cell_hash(i), cell_hash(i + ivec3(1, 0, 0)), f.x);
    float b = mix(cell_hash(i + ivec3(0, 1, 0)), cell_hash(i + ivec3(1, 1, 0)), f.x);
    float c = mix(cell_hash(i + ivec3(0, 0, 1)), cell_hash(i + ivec3(1, 0, 1)), f.x);
    float d = mix(cell_hash(i + ivec3(0, 1, 1)), cell_hash(i + ivec3(1, 1, 1)), f.x);
    return mix(mix(a, b, f.y), mix(c, d, f.y), f.z);
}
// which side of an edge is the rock that wanders over the other: the higher one (a top a little above its own height)
float edge_rank(vec4 s)
{
    return s.z + ((s.a < 1.5) ? 0.5 : 0.0);
}
// Rough edges: near an edge between two faces (another face, or the same kind far away: a wall's top against the
// floor below), the edge is moved by a wave laid on the world at the higher side's place there; a pixel the edge
// passes over shows the other side, mirrored across the edge (so its texture runs on). Both sides of an edge find the
// same place and the same wave. Returns the pixel to show.
ivec2 wave_redirect(ivec2 p, vec4 g)
{
    float wpp = px_size(p, g);
    float amp = u_wave / wpp;   // in pixels
    if (amp < 1.0)
        return p;
    int maxk = int(min(ceil(amp), 24.0));
    float bestd = 1e9;      // the nearest edge decides alone (a slanting look must not flip a pixel: spikes)
    ivec2 best = p;
    bool best_over = false;
    for (int i = 0; i < 8; i++)
    {
        float ang = float(i) * 0.7853982;
        vec2 dir = vec2(cos(ang), sin(ang));
        vec4 prev = g;
        for (int k = 1; k <= 24; k++)
        {
            if (k > maxk)
                break;
            vec4 s = gb(p + ivec2(floor(dir * float(k) + 0.5)));
            if (s.a < 0.5)
                break;
            if ((abs(s.a - prev.a) < 0.5) && (distance(s.xyz, prev.xyz) < 4.0 * wpp + 0.05))
            {
                prev = s;
                continue;
            }
            float dist = float(k) - 0.5;
            bool mine_high = (edge_rank(prev) >= edge_rank(s));
            vec3 w = (mine_high ? prev.xyz : s.xyz) + vec3(u_origin, 0.0);
            float nz = 0.8 * value_noise(w * 1.3) + 0.2 * value_noise(w * 2.9 + 17.0);
            float shift = (nz * 2.0 - 1.0) * amp * 1.35;   // > 0: the higher side reaches over the other
            bool over = mine_high ? (-shift > dist) : (shift > dist);
            if (dist < bestd)
            {
                bestd = dist;
                best_over = over;
                best = p + ivec2(floor(dir * (2.0 * dist + 1.0) + 0.5));
            }
            break;
        }
    }
    if (!best_over)
        return p;
    return clamp(best, ivec2(0), ivec2(u_dst_size) - 1);
}
// Hide the tile grid: one axis of a face. U is the place across the seams, V along them. Within u_grid of a seam, the
// point is shown from inside one of the two tiles (mirrored at the band's edge, so it runs on from the band); which
// one changes along a line that wanders round the seam (world-fixed noise along V), with a short cross-fade.
// o0/o1: how far to move for the tile before/after the seam; w1: how much of the second.
void grid_seam(float U, float V, out float o0, out float o1, out float w1)
{
    o0 = 0.0;
    o1 = 0.0;
    w1 = 0.0;
    float L = floor(U + 0.5);
    float d = U - L;
    float b = u_grid;
    if (abs(d) >= b)
        return;
    float jit = (value_noise(vec3(V * 2.3, L * 0.73 + 41.0, 5.0)) * 2.0 - 1.0) * b * 0.6;
    o0 = 2.0 * (L - b) - 2.0 * U;
    o1 = 2.0 * (L + b) - 2.0 * U;
    w1 = smoothstep(-0.035, 0.035, d - jit);
}
// the scene at a place moved (wu, wv) along the face's axes, if that pixel is still this face there; else the pixel's own
vec4 grid_fetch(ivec2 p, vec4 g, vec4 own, mat2 inv, int au, int av, float wu, float wv, float tol)
{
    if ((wu == 0.0) && (wv == 0.0))
        return own;
    vec2 o = inv * vec2(wu, wv);
    ivec2 q = clamp(p + ivec2(floor(o + 0.5)), ivec2(0), ivec2(u_dst_size) - 1);
    vec4 s = gb(q);
    vec3 want = g.xyz;
    want[au] += wu;
    want[av] += wv;
    if ((abs(s.a - g.a) > 0.5) || (distance(s.xyz, want) > tol))
        return own;
    return texelFetch(u_scene, q, 0);
}
vec4 grid_sample(ivec2 p, vec4 g)
{
    vec4 own = texelFetch(u_scene, p, 0);
    int au = 0, av = 1;   // the face's own axes: a top x and y; a side across (y or x) and up
    if (g.a > 1.5)
    {
        au = (g.a < 3.5) ? 1 : 0;
        av = 2;
    }
    // how the place changes per pixel, from the neighbours on the same face
    vec4 gx = gb(p + ivec2(1, 0));
    float sx = 1.0;
    if ((abs(gx.a - g.a) > 0.5) || (distance(gx.xyz, g.xyz) > 0.5))
    {
        gx = gb(p - ivec2(1, 0));
        sx = -1.0;
    }
    vec4 gy = gb(p + ivec2(0, 1));
    float sy = 1.0;
    if ((abs(gy.a - g.a) > 0.5) || (distance(gy.xyz, g.xyz) > 0.5))
    {
        gy = gb(p - ivec2(0, 1));
        sy = -1.0;
    }
    if ((abs(gx.a - g.a) > 0.5) || (abs(gy.a - g.a) > 0.5))
        return own;
    vec3 dx = (gx.xyz - g.xyz) * sx, dy = (gy.xyz - g.xyz) * sy;
    mat2 J = mat2(vec2(dx[au], dx[av]), vec2(dy[au], dy[av]));   // (pixels -> place on the face)
    float det = determinant(J);
    if (abs(det) < 1e-9)
        return own;
    mat2 inv = inverse(J);
    float wpp = max(length(dx), length(dy));
    vec3 W = g.xyz + vec3(u_origin, 0.0);
    float u0 = 0.0, u1 = 0.0, uw = 0.0, v0 = 0.0, v1 = 0.0, vw = 0.0;
    if ((g.a > 1.5) || (g.z > 2.5))   // (floors keep their own patterns, the user's choice: walls' tops and sides only)
    {
        grid_seam(W[au], W[av], u0, u1, uw);
        grid_seam(W[av], W[au] + 57.0, v0, v1, vw);
    }
    vec4 c = own;
    if ((u0 != 0.0) || (u1 != 0.0) || (v0 != 0.0) || (v1 != 0.0))
    {
        float tol = 0.12 + 3.0 * wpp;
        vec4 c00 = grid_fetch(p, g, own, inv, au, av, u0, v0, tol);
        vec4 c10 = grid_fetch(p, g, own, inv, au, av, u1, v0, tol);
        vec4 c01 = grid_fetch(p, g, own, inv, au, av, u0, v1, tol);
        vec4 c11 = grid_fetch(p, g, own, inv, au, av, u1, v1, tol);
        c = mix(mix(c00, c10, uw), mix(c01, c11, uw), vw);
        c.a = own.a;
    }
    // a slow tint, fixed to the world, so the repeats of a texture do not line up
    float t = 0.65 * value_noise(W * 0.31 + 3.0) + 0.35 * value_noise(W * 0.83 + 11.0);
    c.rgb *= 1.0 + u_grid_tint * (2.0 * t - 1.0);
    return c;
}
// Lava's light (2026-12-05; the user: "Lava is not lighting up the short piece of wall ... It's too dark"): lava
// (place code 1.25) and what is round it are lit by the lava, so the depth effects' darkening (closed-in shadows,
// dark wall sides) is lifted there: 1 on lava, by how much lava lies within about 1.5 subtiles (16 looks round)
float lava_lit(ivec2 p, vec3 P, float code, float wpp)
{
    if (abs(code - 1.25) < 0.1)
        return 1.0;
    if (P.z > 3.0)
        return 0.0;   // (the engine's lava light is gone by then too)
    float rl = clamp(1.5 / wpp, 3.0, 160.0);
    float hit = 0.0;
    for (int i = 0; i < 16; i++)
    {
        float ang = float(i) * 0.7853982 + ((i >= 8) ? 0.3926991 : 0.0);
        vec2 o = vec2(cos(ang), sin(ang)) * rl * ((i >= 8) ? 1.0 : 0.5);
        vec4 s = gb(p + ivec2(floor(o + 0.5)));
        if ((abs(s.a - 1.25) < 0.1) && (distance(s.xyz, P) < 1.6))
            hit += 1.0;
    }
    return clamp(hit / 16.0 * 3.0, 0.0, 1.0);
}
vec4 dfx_at(ivec2 p, bool moved)
{
    vec4 src = texelFetch(u_scene, p, 0);
    vec4 g = gb(p);
    if (g.a < 0.5)
        return src;
    if (u_grid > 0.0)
        src = grid_sample(p, g);
    vec3 P = g.xyz;
    vec3 N = face_normal(g.a);
    float wpp = px_size(p, g);
    float rpx = clamp(u_radius / wpp, 3.0, 160.0);
    float occ = 0.0;
    float spin = 6.2831853 * fract(52.9829189 * fract(dot(vec2(p), vec2(0.06711056, 0.00583715))));
    const int K = 20;
    for (int i = 0; i < ((u_shadows > 0.0) ? K : 0); i++)
    {
        float t = (float(i) + 0.5) / float(K);
        float ang = spin + float(i) * 2.3999632;
        vec2 o = vec2(cos(ang), sin(ang)) * (rpx * sqrt(t));
        vec4 s = gb(p + ivec2(floor(o + 0.5)));
        if (s.a < 0.5)
            continue;
        vec3 v = s.xyz - P;
        float d = length(v);
        if (d < 1e-3)
            continue;
        float c = dot(N, v) / d;
        occ += max(c - 0.15, 0.0) * (1.0 - smoothstep(0.5 * u_radius, 1.5 * u_radius, d));
    }
    float ao = clamp(3.5 * occ / float(K), 0.0, 1.0);
    ao = ao * (2.0 - ao);   // (soft at the edge of the shadow, full in the corner)
    // Rims: near an outer edge, the face's direction is bent toward the face over the edge (45 degrees at the edge,
    // none u_rim_w away), as if the edge were rounded; lit by k_rim_light, with a highlight along the edge. The other
    // face is found by looking round (8 directions, 3 steps); an edge is outer when each face lies behind the other's
    // plane, and the distance to it is how far behind the other face's plane this point is (the faces are square).
    float rim_shade = 1.0;
    if (u_rims > 0.0)
    {
        float best[6] = float[6](9.0, 9.0, 9.0, 9.0, 9.0, 9.0);
        float rp = clamp(u_rim_w / wpp, 2.0, 64.0);
        for (int i = 0; i < 8; i++)
        {
            float ang = 0.3926991 + float(i) * 0.7853982;
            vec2 dir = vec2(cos(ang), sin(ang));
            for (int j = 1; j <= 3; j++)
            {
                vec4 s = gb(p + ivec2(floor(dir * (rp * float(j) / 3.0) + 0.5)));
                if ((s.a < 0.5) || (abs(s.a - g.a) < 0.5))
                    continue;
                vec3 v = s.xyz - P;
                if (length(v) > 2.5 * u_rim_w)
                    continue;      // (not the same edge: a wall's top against the floor far below)
                vec3 N2 = face_normal(s.a);
                float behind = dot(N2, v);   // how far this point is behind the other face's plane
                if ((behind <= 0.0) || (dot(N, v) > 0.04))
                    continue;      // (an inner corner, e.g. a wall's foot: the shadows' work)
                int k = int(s.a + 0.5);
                best[k] = min(best[k], behind);
            }
        }
        vec3 nr = N;
        float edge = 0.0;
        for (int k = 1; k <= 5; k++)
            if (best[k] < u_rim_w)
            {
                float t = 1.0 - best[k] / u_rim_w;
                nr += face_normal(float(k)) * t;
                edge = max(edge, t);
            }
        if (edge > 0.0)
        {
            nr = normalize(nr);
            float hl = edge * edge * max(dot(nr, k_rim_light), 0.0);
            rim_shade = mix(1.0, (rim_lambert(nr) / rim_lambert(N)) * (1.0 + 1.1 * hl), u_rims);
        }
    }
    float lava = ((u_shadows > 0.0) || (u_gaps > 0.0)) ? lava_lit(p, P, g.a, wpp) : 0.0;
    ao *= 1.0 - lava;
    vec3 c = src.rgb * rim_shade * (1.0 - u_shadows * ao);
    // Dark wall sides: a side reads as a soft dark gap between the floor and the tops: darker toward its foot (the
    // floor's top is at 1, a wall's at 5), its texture's contrast eased toward the average round it on the same face.
    if ((u_gaps > 0.0) && (g.a > 1.5))
    {
        float t = clamp((P.z - 1.0) / 4.0, 0.0, 1.0);
        float r = max(2.0, 0.12 / wpp);
        vec3 avg = c;
        float nw = 1.0;
        for (int i = 0; i < 6; i++)
        {
            float ang = float(i) * 1.0471976;
            ivec2 q = p + ivec2(floor(vec2(cos(ang), sin(ang)) * r + 0.5));
            vec4 s = gb(q);
            if ((abs(s.a - g.a) < 0.5) && (distance(s.xyz, P) < 0.4))
            {
                avg += texelFetch(u_scene, q, 0).rgb * rim_shade * (1.0 - u_shadows * ao);
                nw += 1.0;
            }
        }
        avg /= nw;
        c = mix(c, avg, u_gap_soft);
        c *= 1.0 - u_gaps * (1.0 - 0.45 * pow(t, 0.8)) * (1.0 - lava);
    }
    if (u_debug > 2.5)
        c = vec3(0.45 * rim_shade);
    else if (u_debug > 1.5)
        c = vec3(1.0 - ao);
    else if (u_debug > 0.5)
    {
        vec3 k = (g.a < 1.5) ? vec3(0.85) : (g.a < 2.5) ? vec3(0.9, 0.2, 0.2) : (g.a < 3.5) ? vec3(0.4, 0.05, 0.05)
               : (g.a < 4.5) ? vec3(0.2, 0.9, 0.2) : vec3(0.05, 0.4, 0.05);
        c = mix(src.rgb, k, 0.6);
        vec3 f = abs(fract(P + 0.5) - 0.5);   // the subtile grid on x and y, the cube levels on h
        float line = (N.z > 0.5) ? min(f.x, f.y) : ((abs(N.x) > 0.5) ? min(f.y, f.z) : min(f.x, f.z));
        if (line < 0.03)
            c = vec3(0.0);
    }
    if ((u_debug > 3.5) && moved)
        c = mix(c, vec3(1.0, 0.0, 1.0), 0.7);   // KFX_DEPTHFX_DEBUG=4: where the rough edges moved a pixel
    return vec4(c, src.a);
}
void main()
{
    ivec2 p = clamp(ivec2(floor(v_uv * u_dst_size)), ivec2(0), ivec2(u_dst_size) - 1);
    ivec2 q = p;
    if (u_wave > 0.0)
    {
        vec4 g = gb(p);
        if (g.a > 0.5)
            q = wave_redirect(p, g);
    }
    vec4 o = dfx_at(q, q != p);
    o.a = texelFetch(u_scene, p, 0).a;   // (the heat shimmer's lava mask stays where it was)
    fragColor = o;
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

// Volumetric fog (keeperfx.cfg VOLUMETRIC_FOG, 2026-12-06), at half the world target's size: from each pixel's ground
// point (the world places, WORLD_GBUF_FRAGMENT_SHADER) toward the camera (u_eye: the dungeon view has no perspective,
// one way for every pixel) up to the mist's top, in u_steps steps (jittered per pixel). The mist: low over open floor,
// moving with a slow 3D noise laid on the world; thicker over ice and snow, a white mist over water, an orange haze
// rising off lava; graveyards a low creeping mist with a faint green glow; portals a pale blue column swirling up round
// the room's middle, glowing by itself. The fog map (world_fog_map: a slab a texel, 256 x 256 wrapping, two layers) says
// where each is. Lit by the view's own colours round the point (the lit ground under it) and by up to 8 lights near the
// camera (Henyey-Greenstein, g 0.35), whose way through walls (the map's closed slabs under the walls' tops) dims them:
// u_shadow samples (Medium and High). Out: rgb the light the mist sends to the camera, a what of the ground shows
// through. POST_VFOG_COMPOSITE lays it over the view. KFX_VFOG_DEBUG=1 the mist alone, 2 the fog map.
constexpr const char* POST_VFOG_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_gbuf;
uniform sampler2DArray u_fogmap;
uniform sampler2D u_scene;
uniform vec2 u_dst_size;      // this (half-size) target
uniform vec2 u_src_size;      // the world places' and the view's
uniform vec3 u_eye;           // toward the camera, unit (subtiles east, subtiles south, cubes up)
uniform vec2 u_map_origin;    // the places' origin, subtiles modulo 768 (the fog map's 256 slabs)
uniform vec2 u_origin;        // the places' origin, subtiles modulo 4096 (the noise stays with the world)
uniform float u_time;
uniform float u_density;      // the mist's thickness (the level)
uniform float u_steps;        // steps from the ground to the top (at most 32)
uniform float u_shadow;       // samples of a light's way through the walls (0: none)
uniform vec3 u_ambient;       // the biome's haze
uniform float u_nlights;
uniform vec4 u_lp0;
uniform vec4 u_lp1;
uniform vec4 u_lp2;
uniform vec4 u_lp3;
uniform vec4 u_lp4;
uniform vec4 u_lp5;
uniform vec4 u_lp6;
uniform vec4 u_lp7;
uniform vec4 u_lc0;
uniform vec4 u_lc1;
uniform vec4 u_lc2;
uniform vec4 u_lc3;
uniform vec4 u_lc4;
uniform vec4 u_lc5;
uniform vec4 u_lc6;
uniform vec4 u_lc7;
uniform float u_debug;
float vf_hash(ivec3 c)
{
    uint h = (uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u) ^ (uint(c.z) * 83492791u);
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return float(h & 0xffffu) / 65535.0;
}
float vf_noise(vec3 x)
{
    ivec3 i = ivec3(floor(x));
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    float a = mix(vf_hash(i), vf_hash(i + ivec3(1, 0, 0)), f.x);
    float b = mix(vf_hash(i + ivec3(0, 1, 0)), vf_hash(i + ivec3(1, 1, 0)), f.x);
    float c = mix(vf_hash(i + ivec3(0, 0, 1)), vf_hash(i + ivec3(1, 0, 1)), f.x);
    float d = mix(vf_hash(i + ivec3(0, 1, 1)), vf_hash(i + ivec3(1, 1, 1)), f.x);
    return mix(mix(a, b, f.y), mix(c, d, f.y), f.z);
}
vec4 vf_map(vec2 q, float layer)
{
    return texture(u_fogmap, vec3((q + u_map_origin) / 768.0, layer));
}
// how much of a light gets from l to q: the walls on the way (closed slabs, under the walls' tops) dim it
float vf_shadow(vec3 q, vec3 l)
{
    float vis = 1.0;
    for (int i = 1; i <= 3; i++)
    {
        if (float(i) > u_shadow)
            break;
        vec3 s = mix(q, l, float(i) / (u_shadow + 1.0));
        float wall = (1.0 - vf_map(s.xy, 0.0).r) * smoothstep(4.6, 3.6, s.z);
        vis *= 1.0 - 0.92 * wall;
    }
    return vis;
}
vec3 vf_light(vec3 q, vec4 lp, vec4 lc)
{
    vec3 d = lp.xyz - q;
    float r2 = lp.w * lp.w;
    float d2 = dot(d, d);
    if (d2 >= r2)
        return vec3(0.0);
    float a = 1.0 - d2 / r2;
    a = a * a / (1.0 + d2 * 0.06);
    float cs = dot(-d * inversesqrt(max(d2, 1e-4)), u_eye);
    const float g = 0.35;
    float ph = 1.35 * (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * cs, 1.5);   // (1 when seen side on)
    float vis = (u_shadow > 0.5) ? vf_shadow(q, lp.xyz) : 1.0;
    return lc.rgb * (lc.a * a * ph * vis);
}
vec3 vf_lights(vec3 q)
{
    vec4 lp[8] = vec4[8](u_lp0, u_lp1, u_lp2, u_lp3, u_lp4, u_lp5, u_lp6, u_lp7);
    vec4 lc[8] = vec4[8](u_lc0, u_lc1, u_lc2, u_lc3, u_lc4, u_lc5, u_lc6, u_lc7);
    int nl = int(u_nlights + 0.5);
    vec3 s = vec3(0.0);
    for (int k = 0; k < 8; k++)
    {
        if (k >= nl)
            break;
        s += vf_light(q, lp[k], lc[k]);
    }
    return s;
}
void main()
{
    ivec2 hp = ivec2(floor(v_uv * u_dst_size));
    ivec2 smax = ivec2(u_src_size) - 1;
    ivec2 sp = clamp(ivec2((vec2(hp) + 0.5) * u_src_size / u_dst_size), ivec2(0), smax);
    vec4 g = texelFetch(u_gbuf, sp, 0);
    if (g.a < 0.5)
    {
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    vec3 p = g.xyz;
    if (u_debug > 1.5)
    {
        vec4 m0 = vf_map(p.xy, 0.0), m1 = vf_map(p.xy, 1.0);
        fragColor = vec4(m0.r * 0.4 + m0.a * 0.6, m0.g + m1.b * 0.5, m0.b + m1.a * 0.5, 0.35);
        return;
    }
    // the light round the point: the view's colours round it (the lit ground the mist hangs over), greyed a little,
    // and the biome's haze
    // (2026-12-12: the eight places round it turn with each pixel, and only the middle five of the nine by brightness
    // count; a creature or a chicken over a few of them is left out. Before, the same eight places for every pixel
    // drew eight faint copies of each sprite in the mist round it.)
    int rr = max(int(u_src_size.y * 0.035), 2);
    float turn = 6.2832 * fract(52.9829189 * fract(dot(vec2(hp), vec2(0.06711056, 0.00583715))) + 0.31);
    vec3 tap[9];
    float lum[9];
    tap[0] = post_px(u_scene, sp);
    for (int k = 0; k < 8; k++)
    {
        float an = turn + float(k) * 0.7854;
        float rk = float(rr) * ((k & 1) == 0 ? 1.0 : 2.0);
        tap[k + 1] = post_px(u_scene, clamp(sp + ivec2(vec2(cos(an), sin(an)) * rk), ivec2(0), smax));
    }
    for (int k = 0; k < 9; k++)
        lum[k] = dot(tap[k], vec3(0.3, 0.5, 0.2));
    vec3 amb = vec3(0.0);
    for (int k = 0; k < 9; k++)
    {
        int below = 0;
        for (int j = 0; j < 9; j++)
            below += ((lum[j] < lum[k]) || ((lum[j] == lum[k]) && (j < k))) ? 1 : 0;
        if ((below >= 2) && (below <= 6))
            amb += tap[k];
    }
    amb /= 5.0;
    amb = mix(amb, vec3(dot(amb, vec3(0.3, 0.5, 0.2))), 0.4) * 1.8 + u_ambient * 1.5;
    amb /= 1.0 + 0.9 * max(amb.r, max(amb.g, amb.b));   // (bright ground lights the mist, but it does not glare)
    // from the ground toward the camera: up to 4.5 cubes in u_steps steps (all of the mist), then on to 10 cubes in a
    // third as many (the sources' columns alone: portals, lava)
    float n = clamp(u_steps, 1.0, 32.0);
    float jit = fract(52.9829189 * fract(dot(vec2(hp), vec2(0.06711056, 0.00583715))));
    float ez = max(u_eye.z, 0.05);
    vec3 L = vec3(0.0);
    float T = 1.0;
    for (int seg = 0; seg < 2; seg++)
    {
        float z0 = (seg == 0) ? p.z : max(p.z, 4.5);
        float z1 = (seg == 0) ? 4.5 : 10.0;
        if (z1 <= z0)
            continue;
        float t0 = (z0 - p.z) / ez;
        float t1 = min((z1 - p.z) / ez, 60.0);
        float ns = (seg == 0) ? n : max(3.0, floor(n / 3.0));
        float dt = (t1 - t0) / ns;
        for (int i = 0; i < 32; i++)
        {
            if ((float(i) >= ns) || (T < 0.02))
                break;
            vec3 q = p + u_eye * (t0 + (float(i) + jit) * dt);
            vec4 a = vf_map(q.xy, 0.0);
            vec4 b = vf_map(q.xy, 1.0);
            if (((seg == 0) ? (a.r + a.b + b.b) : 0.0) + a.g + a.a < 0.004)
                continue;
            vec3 w = vec3(q.xy + u_origin, q.z);
            float h = max(q.z - 1.0, 0.0);
            vec3 nq = w * vec3(0.26, 0.26, 0.55) + vec3(u_time * 0.06, u_time * 0.035, -u_time * 0.025);
            float nz = vf_noise(nq) * 0.65 + vf_noise(nq * 2.31 + vec3(17.0, 5.0, 3.0)) * 0.35;
            float wisp = smoothstep(0.32, 0.82, nz);
            float base = 0.0, grave = 0.0;
            if (seg == 0)
            {
                base = a.r * exp(-h * 1.3) * (0.06 + 2.6 * wisp * wisp) * (1.0 + 1.2 * b.a);
                base += b.b * exp(-max(q.z - 0.3, 0.0) * 2.0) * (0.25 + 1.6 * wisp);
                if (a.b > 0.004)
                {
                    vec3 gq = w * vec3(0.42, 0.42, 0.9) + vec3(u_time * 0.11, u_time * 0.05, 0.0);
                    float gn = vf_noise(gq);
                    grave = a.b * exp(-h * 1.8) * (0.25 + smoothstep(0.25, 0.75, gn * 0.7 + nz * 0.5) * 4.0);
                }
            }
            float portal = 0.0, column = 0.0;
            if (a.g > 0.004)
            {
                vec2 rel = (b.rg - 0.50196) * -63.75;   // from the room's middle, subtiles
                float r = length(rel);
                float ang = u_time * (0.8 + 2.0 / (1.0 + 0.5 * r)) - q.z * 0.45;
                float ca = cos(ang), sa = sin(ang);
                vec2 rot = vec2(ca * rel.x - sa * rel.y, sa * rel.x + ca * rel.y);
                float pn = vf_noise(vec3(rot * 0.45, q.z * 0.8 - u_time * 0.7));
                column = exp(-r * r / 16.0) * smoothstep(10.0, 3.0, q.z) * smoothstep(0.0, 1.0, q.z);
                portal = a.g * (column * (0.15 + 1.3 * pn * pn) + exp(-h * 1.2) * smoothstep(0.35, 0.85, pn) * 0.5);
            }
            float lava = a.a * exp(-max(q.z - 0.2, 0.0) * 0.7) * (0.25 + 1.2 * wisp);
            vec4 s4 = vec4(base, grave, portal, lava) * u_density;
            float sig = s4.x + s4.y + s4.z + s4.w;
            if (sig < 1e-4)
                continue;
            vec3 lit = amb + vf_lights(q) * 2.0;
            vec3 tint = (s4.x * vec3(1.0) + s4.y * vec3(0.72, 0.9, 0.78) + s4.z * vec3(0.45, 0.5, 0.85) +
                         s4.w * vec3(1.0, 0.75, 0.55)) / sig;
            vec3 emit = s4.z * vec3(0.3, 0.38, 1.0) * (0.15 + 0.9 * column) + s4.y * vec3(0.06, 0.12, 0.08) +
                        s4.w * vec3(1.0, 0.36, 0.08) * 0.5;
            vec3 S = sig * lit * tint + emit;
            float tr = exp(-sig * dt);
            L += T * S * (1.0 - tr) / sig;
            T *= tr;
        }
    }
    fragColor = vec4(L, T);
}
)glsl";

// VOLUMETRIC_FOG's composite, at the view's size: each pixel takes the four nearest half-size marches, weighted by
// how near their ground points lie to its own (the mist does not bleed across a wall's edge), and shows the view
// through it: view * a + rgb. KFX_VFOG_DEBUG=1: the mist alone over grey.
constexpr const char* POST_VFOG_COMPOSITE_FRAGMENT_SHADER = POST_FRAGMENT_COMMON R"glsl(
uniform sampler2D u_scene;
uniform sampler2D u_vfog;
uniform sampler2D u_gbuf;
uniform vec2 u_dst_size;
uniform vec2 u_half_size;
uniform float u_debug;
void main()
{
    ivec2 p = ivec2(floor(v_uv * u_dst_size));
    ivec2 dmax = ivec2(u_dst_size) - 1;
    vec3 c = post_px(u_scene, p);
    vec4 g = texelFetch(u_gbuf, clamp(p, ivec2(0), dmax), 0);
    if (g.a < 0.5)
    {
        fragColor = vec4(c, 1.0);
        return;
    }
    vec2 hq = (vec2(p) + 0.5) * u_half_size / u_dst_size - 0.5;
    vec2 fl = floor(hq);
    vec2 f = hq - fl;
    ivec2 i0 = ivec2(fl);
    ivec2 hmax = ivec2(u_half_size) - 1;
    vec4 acc = vec4(0.0);
    float wsum = 0.0;
    for (int k = 0; k < 4; k++)
    {
        ivec2 o = ivec2(k & 1, k >> 1);
        ivec2 h = clamp(i0 + o, ivec2(0), hmax);
        float wb = ((o.x == 1) ? f.x : 1.0 - f.x) * ((o.y == 1) ? f.y : 1.0 - f.y);
        ivec2 rep = clamp(ivec2((vec2(h) + 0.5) * u_dst_size / u_half_size), ivec2(0), dmax);
        vec4 gr = texelFetch(u_gbuf, rep, 0);
        float dd = distance(gr.xyz, g.xyz);
        float w = (wb + 1e-3) * ((gr.a < 0.5) ? 1e-3 : 1.0 / (1.0 + dd * dd * 6.0));
        acc += w * texelFetch(u_vfog, h, 0);
        wsum += w;
    }
    vec4 fog = acc / max(wsum, 1e-6);
    if (u_debug > 1.5)
        fragColor = vec4(mix(c, fog.rgb, 1.0 - fog.a), 1.0);
    else if (u_debug > 0.5)
        fragColor = vec4(vec3(0.25) * fog.a + fog.rgb, 1.0);
    else
        fragColor = vec4(c * fog.a + fog.rgb, 1.0);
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
uniform float u_forest_shade;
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
    // Cool the undergrowth, keeping torch cores and other highlights legible.
    c *= 1.0 - u_forest_shade * vec3(0.392, 0.368, 0.320) * (1.0 - 0.68 * smoothstep(0.5, 0.95, l));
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
