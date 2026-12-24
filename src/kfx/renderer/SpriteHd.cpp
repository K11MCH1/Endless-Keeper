/******************************************************************************/
// Endless Keeper - upscaled sprite frames
/******************************************************************************/
/** @file SpriteHd.cpp
 *     Creature and object frames upscaled 2x (see SpriteHd.h).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/SpriteHd.h"
#include "kfx/renderer/SpriteDepth.h"

#include "bflib_basics.h"
#include "config.h"
#include "config_keeperfx.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>
#include "kfx/renderer/SpriteArchive.h"
#include <SDL3/SDL_timer.h>
#include "post_inc.h"

namespace {

struct Entry {
    uint64_t hash;      // the original frame's
    uint16_t w, h;      // the original frame's size
    uint8_t scale;
    uint32_t offset;    // into g_rle
    uint32_t size;
};

std::atomic<bool> g_loaded{false};
bool g_ok = false;
std::vector<Entry> g_entries;   // by hash; offsets rise in the same order
SpriteArchive g_rle;
std::unordered_map<const uint8_t*, int32_t> g_by_data;   // game thread: original frame data -> entry (-1 none)

uint32_t rd32(const unsigned char* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

void load()
{
    const char* option = std::getenv("KFX_SPRITE_PROFILE");
    const bool profile = option && std::strcmp(option, "1") == 0;
    const uint64_t start = profile ? SDL_GetTicksNS() : 0;
    const char* fname = prepare_file_path(FGrp_FxData, "spritehd.dat");
    FILE* f = (fname != nullptr) ? fopen(fname, "rb") : nullptr;
    if (f == nullptr)
    {
        SYNCLOG("Upscaled sprites: no %s, sprites stay original", (fname != nullptr) ? fname : "spritehd.dat");
        g_loaded = true;
        return;
    }
    std::vector<unsigned char> file;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        file.insert(file.end(), buf, buf + n);
    fclose(f);
    if ((file.size() < 16) || (memcmp(file.data(), "EKSH", 4) != 0) || (rd32(&file[4]) != 1))
    {
        ERRORLOG("Upscaled sprites: %s is not an upscaled sprite file", fname);
        g_loaded = true;
        return;
    }
    const uint32_t count = rd32(&file[8]), zsize = rd32(&file[12]);
    if ((count == 0) || (count > 200000) || (16 + (size_t)zsize > file.size()))
    {
        ERRORLOG("Upscaled sprites: %s is damaged", fname);
        g_loaded = true;
        return;
    }
    std::vector<uint8_t> scratch;
    const uint64_t read = profile ? SDL_GetTicksNS() : 0;
    if (!g_rle.Unpack(&file[16], zsize, (size_t)count * 8192, (size_t)1024 << 20, scratch))
    {
        ERRORLOG("Upscaled sprites: %s does not unpack", fname);
        g_loaded = true;
        return;
    }
    const uint64_t unpacked = profile ? SDL_GetTicksNS() : 0;
    const uint8_t* body = g_rle.Indexed() ? g_rle.data() : scratch.data();
    const size_t length = g_rle.Indexed() ? g_rle.size() : scratch.size();
    g_entries.reserve(count);
    size_t p = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        if (length - p < 18)
            break;
        Entry e;
        e.hash = 0;
        for (int b = 7; b >= 0; b--)
            e.hash = (e.hash << 8) | body[p + b];
        e.w = (uint16_t)(body[p + 8] | (body[p + 9] << 8));
        e.h = (uint16_t)(body[p + 10] | (body[p + 11] << 8));
        e.scale = body[p + 12];
        e.size = rd32(&body[p + 14]);
        p += 18;
        if ((e.scale != 2) || (e.size > length - p))
            break;
        e.offset = g_rle.Keep(body, p, e.size);
        p += e.size;
        g_entries.push_back(e);
    }
    if (profile)
        SYNCLOG("SpriteArchive hd %u %llu %llu %llu %llu", (unsigned)g_rle.Indexed(),
            (unsigned long long)length, (unsigned long long)(read - start),
            (unsigned long long)(unpacked - read), (unsigned long long)(SDL_GetTicksNS() - unpacked));
    g_ok = (g_entries.size() == count) &&
        std::is_sorted(g_entries.begin(), g_entries.end(), [](const Entry& a, const Entry& b) { return a.hash < b.hash; });
    if (!g_ok)
        ERRORLOG("Upscaled sprites: %s is damaged", fname);
    else
        SYNCLOG("Upscaled sprites: %u frames at 2x", (unsigned)count);
    g_loaded = true;
}

} // namespace

namespace sprite_hd {

bool Find(const uint8_t* rle, int w, int h, Frame& out)
{
    if ((sprite_upscaling_on == 0) || (rle == nullptr) || (w <= 0) || (h <= 0))
        return false;
    if (!g_loaded)
        load();
    if (!g_ok)
        return false;
    auto it = g_by_data.find(rle);
    if (it == g_by_data.end())
    {
        int32_t found = -1;
        bool ok = false;
        const uint64_t hash = sprite_depth::FrameHash(rle, w, h, &ok);
        if (ok)
        {
            const auto pos = std::lower_bound(g_entries.begin(), g_entries.end(), hash,
                [](const Entry& e, uint64_t v) { return e.hash < v; });
            if ((pos != g_entries.end()) && (pos->hash == hash) && (pos->w == w) && (pos->h == h))
                found = (int32_t)(pos - g_entries.begin());
        }
        it = g_by_data.emplace(rle, found).first;
    }
    if (it->second < 0)
        return false;
    const Entry& e = g_entries[(size_t)it->second];
    out.rle = g_rle.data() + e.offset;
    out.scale = e.scale;
    return true;
}

bool ApplyDepth(uint8_t* rg, int stride, const uint8_t* rle, int w, int h)
{
    if (!g_loaded || !g_ok || g_rle.size() == 0 || (rle < g_rle.data()) || (rle >= g_rle.data() + g_rle.size()))
        return false;
    const uint32_t off = (uint32_t)(rle - g_rle.data());
    const auto pos = std::lower_bound(g_entries.begin(), g_entries.end(), off,
        [](const Entry& e, uint32_t v) { return e.offset < v; });
    if ((pos == g_entries.end()) || (pos->offset != off))
        return true;   // (inside our frames but not a frame start: nothing to add)
    if ((w == pos->w * pos->scale) && (h == pos->h * pos->scale))
        sprite_depth::ApplyScaled(rg, stride, pos->hash, pos->w, pos->h, pos->scale);
    return true;
}

} // namespace sprite_hd
