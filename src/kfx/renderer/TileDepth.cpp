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
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>
#include <zlib.h>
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
    float h[32][32];
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++)
            h[y][x] = height[y * 32 + x] / 255.0f;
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
