/******************************************************************************/
// Endless Keeper - tile depth maps
/******************************************************************************/
/** @file TileDepth.cpp
 *     AI-made depth maps for the 3D view's tile textures (see TileDepth.h).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/TileDepth.h"

#include "bflib_basics.h"
#include "config.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>
#include <zlib.h>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif
#include "post_inc.h"

namespace {

bool g_loaded = false;
bool g_ok = false;
std::vector<uint64_t> g_hash;
std::vector<uint8_t> g_height;   // count x 1024
std::vector<uint8_t> g_code;     // count x 1024: the shading worked out from the heights (Bake), on first use
std::vector<uint8_t> g_baked;    // count: whether g_code holds that entry yet
std::unordered_map<const uint8_t*, const uint8_t*> g_cache;

uint32_t rd32(const unsigned char* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

void load()
{
    g_loaded = true;
    const char* fname = prepare_file_path(FGrp_FxData, "tiledepth.dat");
    FILE* f = (fname != nullptr) ? fopen(fname, "rb") : nullptr;
    if (f == nullptr)
    {
        SYNCLOG("Relief: no %s, tiles stay flat", (fname != nullptr) ? fname : "tiledepth.dat");
        return;
    }
    std::vector<unsigned char> file;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        file.insert(file.end(), buf, buf + n);
    fclose(f);
    if ((file.size() < 16) || (memcmp(file.data(), "EKTD", 4) != 0) || (rd32(&file[4]) != 1))
    {
        ERRORLOG("Relief: %s is not a tile depth file", fname);
        return;
    }
    const uint32_t count = rd32(&file[8]), zsize = rd32(&file[12]);
    if ((count == 0) || (count > 200000) || (16 + (size_t)zsize > file.size()))
    {
        ERRORLOG("Relief: %s is damaged", fname);
        return;
    }
    std::vector<unsigned char> body((size_t)count * 1032);
    uLongf out_len = (uLongf)body.size();
    if ((uncompress(body.data(), &out_len, &file[16], zsize) != Z_OK) || (out_len != body.size()))
    {
        ERRORLOG("Relief: %s does not unpack", fname);
        return;
    }
    g_hash.resize(count);
    g_height.resize((size_t)count * 1024);
    g_code.resize((size_t)count * 1024);
    g_baked.assign(count, 0);
    for (uint32_t i = 0; i < count; i++)
    {
        const unsigned char* e = &body[(size_t)i * 1032];
        uint64_t h = 0;
        for (int b = 7; b >= 0; b--)
            h = (h << 8) | e[b];
        g_hash[i] = h;
        memcpy(&g_height[(size_t)i * 1024], e + 8, 1024);
    }
    g_ok = std::is_sorted(g_hash.begin(), g_hash.end());
    if (!g_ok)
        ERRORLOG("Relief: %s is not sorted", fname);
    else
        SYNCLOG("Relief: depth maps for %u tile textures", (unsigned)count);
}

uint64_t fnv1a64(const uint8_t* src, int stride)
{
    uint64_t h = 0xCBF29CE484222325ull;
    for (int y = 0; y < 32; y++)
    {
        const uint8_t* row = src + (size_t)y * stride;
        for (int x = 0; x < 32; x++)
        {
            h ^= row[x];
            h *= 0x100000001B3ull;
        }
    }
    return h;
}

/** The shading of one tile from its heights, as the shader did it per pixel until 2026-12-02: ridges lighter,
 *  crevices darker (the height against the eight texels round it), slopes facing up lighter; wrapped at the tile's
 *  edges as the texture repeats. Stored as 128 + step / kStep. */
void bake(const uint8_t* height, uint8_t* code)
{
    // Two wrapped neighbours on each side let four adjacent texels share each load.
    float rows[32][36];
    float* h[32];
    for (int y = 0; y < 32; y++)
    {
        h[y] = rows[y] + 2;
        for (int x = 0; x < 32; x++)
            h[y][x] = height[y * 32 + x] / 255.0f;
    }
    /* The depth maps were made a tile at a time, so many do not repeat: the height jumps where the right edge meets the
       left (or the bottom the top), and the shading, wrapped, drew a crease along every subtile's side (the user,
       2026-12-05, on snow: "any way to remove the vertical lines" - the WINTER snow tiles jump 20..30 at their sides,
       against 6..8 a texel inside). The jump is taken out as a gentle slope across the tile, smoothed along the edge,
       first across x, then across y; the shapes inside stay as they are. */
    for (int pass = 0; pass < 2; pass++)
    {
        float jump[32], smooth[32];
        for (int i = 0; i < 32; i++)
            jump[i] = (pass == 0) ? (h[i][31] - h[i][0]) : (h[31][i] - h[0][i]);
        for (int i = 0; i < 32; i++)
        {
            float s = 0.0f;
            for (int k = -2; k <= 2; k++)
                s += jump[(i + k) & 31];
            smooth[i] = s / 5.0f;
        }
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x++)
                h[y][x] -= (pass == 0) ? smooth[y] * (x / 31.0f - 0.5f) : smooth[x] * (y / 31.0f - 0.5f);
    }
    const float lx = -0.3f, ly = -0.6f, lz = 0.75f;
    const float ll = std::sqrt(lx * lx + ly * ly + lz * lz);
#if defined(__SSE2__)
    for (int y = 0; y < 32; ++y)
    {
        h[y][-2] = h[y][30];
        h[y][-1] = h[y][31];
        h[y][32] = h[y][0];
        h[y][33] = h[y][1];
    }
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; x += 4)
        {
            auto at = [&](int dx, int dy) { return _mm_loadu_ps(h[(y + dy) & 31] + x + dx); };
            const __m128 hl = at(-1, 0), hr = at(1, 0), hu = at(0, -1), hd = at(0, 1);
            // Keep the scalar sum order and exact divisions, including on rounding boundaries.
            __m128 sum = _mm_add_ps(_mm_add_ps(_mm_add_ps(hl, hr), hu), hd);
            sum = _mm_add_ps(_mm_add_ps(sum, at(-2, -2)), at(2, -2));
            sum = _mm_add_ps(_mm_add_ps(sum, at(-2, 2)), at(2, 2));
            const __m128 around = _mm_mul_ps(sum, _mm_set1_ps(0.125f));
            const __m128 nx = _mm_mul_ps(_mm_sub_ps(hl, hr), _mm_set1_ps(4.0f));
            const __m128 ny = _mm_mul_ps(_mm_sub_ps(hu, hd), _mm_set1_ps(4.0f));
            const __m128 len2 = _mm_add_ps(_mm_mul_ps(nx, nx), _mm_mul_ps(ny, ny));
            const __m128 nl = _mm_sqrt_ps(_mm_add_ps(len2, _mm_set1_ps(1.0f)));
            const __m128 xy = _mm_add_ps(_mm_mul_ps(nx, _mm_set1_ps(lx)), _mm_mul_ps(ny, _mm_set1_ps(ly)));
            const __m128 dot = _mm_add_ps(xy, _mm_set1_ps(lz));
            const __m128 facing = _mm_sub_ps(_mm_div_ps(dot, _mm_mul_ps(nl, _mm_set1_ps(ll))), _mm_set1_ps(0.75f));
            const __m128 ridge = _mm_mul_ps(_mm_set1_ps(2.2f), _mm_sub_ps(at(0, 0), around));
            const __m128 step = _mm_add_ps(ridge, _mm_mul_ps(_mm_set1_ps(0.6f), facing));
            const __m128 shade = _mm_add_ps(_mm_set1_ps(128.0f), _mm_div_ps(step, _mm_set1_ps(tile_depth::kStep)));
            // Values below 1 or above 255 saturate. Test the fractional part directly for lround's half-up ties.
            const __m128 value = _mm_min_ps(_mm_set1_ps(255.0f), _mm_max_ps(_mm_set1_ps(1.0f), shade));
            const __m128i whole = _mm_cvttps_epi32(value);
            const __m128 fraction = _mm_sub_ps(value, _mm_cvtepi32_ps(whole));
            const __m128i up = _mm_castps_si128(_mm_cmpge_ps(fraction, _mm_set1_ps(0.5f)));
            const __m128i words = _mm_packs_epi32(_mm_sub_epi32(whole, up), _mm_setzero_si128());
            const uint32_t bytes = _mm_cvtsi128_si32(_mm_packus_epi16(words, _mm_setzero_si128()));
            memcpy(code + y * 32 + x, &bytes, sizeof(bytes));
        }
#else
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++)
        {
            auto at = [&](int dx, int dy) { return h[(y + dy) & 31][(x + dx) & 31]; };
            const float hl = at(-1, 0), hr = at(1, 0), hu = at(0, -1), hd = at(0, 1);
            const float around = (hl + hr + hu + hd + at(-2, -2) + at(2, -2) + at(-2, 2) + at(2, 2)) / 8.0f;
            const float nx = (hl - hr) * 4.0f, ny = (hu - hd) * 4.0f;
            const float nl = std::sqrt(nx * nx + ny * ny + 1.0f);
            const float facing = (nx * lx + ny * ly + lz) / (nl * ll) - 0.75f;
            const float step = 2.2f * (h[y][x] - around) + 0.6f * facing;
            const long c = std::lround(128.0f + step / tile_depth::kStep);
            code[y * 32 + x] = (uint8_t)std::min(255L, std::max(1L, c));
        }
#endif
}

} // namespace

namespace tile_depth {

const uint8_t* Find(const uint8_t* src, int stride)
{
    if (!g_loaded)
        load();
    if (!g_ok || (src == nullptr))
        return nullptr;
    auto it = g_cache.find(src);
    if (it != g_cache.end())
        return it->second;
    const uint64_t h = fnv1a64(src, stride);
    const auto pos = std::lower_bound(g_hash.begin(), g_hash.end(), h);
    const uint8_t* found = nullptr;
    if ((pos != g_hash.end()) && (*pos == h))
    {
        const size_t i = (size_t)(pos - g_hash.begin());
        if (!g_baked[i])
        {
            bake(&g_height[i * 1024], &g_code[i * 1024]);
            g_baked[i] = 1;
        }
        found = &g_code[i * 1024];
    }
    g_cache[src] = found;
    return found;
}

void OwnerMarks::Compare(const uint8_t* a, const uint8_t* b, int stride)
{
    uint32_t changed[32];
    int differ = 0;
    for (int y = 0; y < 32; ++y)
    {
        const uint8_t* pa = a + y * stride;
        const uint8_t* pb = b + y * stride;
#if defined(__SSE2__)
        const __m128i lo = _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)pa), _mm_loadu_si128((const __m128i*)pb));
        const __m128i hi = _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)(pa + 16)), _mm_loadu_si128((const __m128i*)(pb + 16)));
        changed[y] = ~((uint32_t)_mm_movemask_epi8(lo) | ((uint32_t)_mm_movemask_epi8(hi) << 16));
#else
        changed[y] = 0;
        for (int x = 0; x < 32; ++x)
            changed[y] |= (uint32_t)(pa[x] != pb[x]) << x;
#endif
        differ += std::popcount(changed[y]);
        // Different base textures (e.g. purple earth sides) must keep their relief.
        if (differ > 1024 * 8 / 10)
            return;
    }
    for (int y = 0; y < 32; ++y)
        rows[y + 1] |= changed[y];
}

void OwnerMarks::Flatten(uint8_t* dst, int stride) const
{
    for (int y = 0; y < 32; ++y)
    {
        const uint32_t mark = rows[y] | rows[y + 1] | rows[y + 2];
        // The unsigned shifts clip the rim at the tile's left and right edges.
        for (uint32_t rim = mark | (mark << 1) | (mark >> 1); rim; rim &= rim - 1)
            dst[y * stride + std::countr_zero(rim)] = 128;
    }
}

void ForgetCache()
{
    g_cache.clear();
}

bool Available()
{
    if (!g_loaded)
        load();
    return g_ok;
}

} // namespace tile_depth
