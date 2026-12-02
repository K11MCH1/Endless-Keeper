/******************************************************************************/
// Endless Keeper - sprite depth maps
/******************************************************************************/
/** @file SpriteDepth.cpp
 *     AI-made height maps for creature and object frames (see SpriteDepth.h).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/SpriteDepth.h"

#include "bflib_basics.h"
#include "config.h"
#include "config_keeperfx.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#include <zlib.h>
#include "post_inc.h"

namespace {

struct Entry {
    uint64_t hash;
    uint16_t w, h;
    uint32_t offset;   // into g_height
};

bool g_loaded = false;
bool g_ok = false;
std::vector<Entry> g_entries;   // by hash
std::vector<uint8_t> g_height;

uint32_t rd32(const unsigned char* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

void load()
{
    g_loaded = true;
    const char* fname = prepare_file_path(FGrp_FxData, "spritedepth.dat");
    FILE* f = (fname != nullptr) ? fopen(fname, "rb") : nullptr;
    if (f == nullptr)
    {
        SYNCLOG("Sprite relief: no %s, sprites stay flat", (fname != nullptr) ? fname : "spritedepth.dat");
        return;
    }
    std::vector<unsigned char> file;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        file.insert(file.end(), buf, buf + n);
    fclose(f);
    if ((file.size() < 16) || (memcmp(file.data(), "EKSD", 4) != 0) || (rd32(&file[4]) != 1))
    {
        ERRORLOG("Sprite relief: %s is not a sprite depth file", fname);
        return;
    }
    const uint32_t count = rd32(&file[8]), zsize = rd32(&file[12]);
    if ((count == 0) || (count > 200000) || (16 + (size_t)zsize > file.size()))
    {
        ERRORLOG("Sprite relief: %s is damaged", fname);
        return;
    }
    // The unpacked size isn't stored: grow until it fits (a few tens of MB at most).
    std::vector<unsigned char> body((size_t)count * 4096);
    for (;;)
    {
        uLongf out_len = (uLongf)body.size();
        const int r = uncompress(body.data(), &out_len, &file[16], zsize);
        if (r == Z_OK)
        {
            body.resize(out_len);
            break;
        }
        if ((r != Z_BUF_ERROR) || (body.size() > ((size_t)256 << 20)))
        {
            ERRORLOG("Sprite relief: %s does not unpack", fname);
            return;
        }
        body.resize(body.size() * 2);
    }
    g_entries.reserve(count);
    g_height.reserve(body.size());
    size_t p = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        if (p + 12 > body.size())
            break;
        Entry e;
        e.hash = 0;
        for (int b = 7; b >= 0; b--)
            e.hash = (e.hash << 8) | body[p + b];
        e.w = (uint16_t)(body[p + 8] | (body[p + 9] << 8));
        e.h = (uint16_t)(body[p + 10] | (body[p + 11] << 8));
        p += 12;
        const size_t len = (size_t)e.w * e.h;
        if (p + len > body.size())
            break;
        e.offset = (uint32_t)g_height.size();
        g_height.insert(g_height.end(), body.begin() + p, body.begin() + p + len);
        p += len;
        g_entries.push_back(e);
    }
    g_ok = (g_entries.size() == count) &&
        std::is_sorted(g_entries.begin(), g_entries.end(), [](const Entry& a, const Entry& b) { return a.hash < b.hash; });
    if (!g_ok)
        ERRORLOG("Sprite relief: %s is damaged", fname);
    else
        SYNCLOG("Sprite relief: depth maps for %u frames", (unsigned)count);
}

} // namespace

namespace sprite_depth {

void Apply(uint8_t* rg, int stride, const uint8_t* rle, int w, int h)
{
    if ((sprite_relief_level == 0) || (rg == nullptr) || (rle == nullptr) || (w <= 0) || (h <= 0))
        return;
    if (!g_loaded)
        load();
    if (!g_ok)
        return;
    // The frame's RLE length, read the way the decoders read it.
    const signed char* sp = reinterpret_cast<const signed char*>(rle);
    const signed char* sp_end = sp + (ptrdiff_t)w * h * 3 + h;
    for (int y = 0; y < h; ++y)
    {
        for (;;)
        {
            if (sp >= sp_end)
                return;
            const signed char cmd = *sp++;
            if (cmd == 0)
                break;
            if (cmd > 0)
                sp += cmd;
        }
    }
    uint64_t hash = 0xCBF29CE484222325ull;
    for (const uint8_t* b = rle; b < reinterpret_cast<const uint8_t*>(sp); ++b)
    {
        hash ^= *b;
        hash *= 0x100000001B3ull;
    }
    const auto pos = std::lower_bound(g_entries.begin(), g_entries.end(), hash,
        [](const Entry& e, uint64_t v) { return e.hash < v; });
    if ((pos == g_entries.end()) || (pos->hash != hash) || (pos->w != w) || (pos->h != h))
        return;
    const uint8_t* src = &g_height[pos->offset];
    for (int y = 0; y < h; ++y)
    {
        uint8_t* row = rg + (size_t)y * stride;
        for (int x = 0; x < w; ++x)
        {
            const uint8_t v = src[y * w + x];
            if ((row[x * 2 + 1] != 0) && (v != 0))
                row[x * 2 + 1] = (uint8_t)(128 + std::min(127, v - 1));
        }
    }
}

} // namespace sprite_depth
