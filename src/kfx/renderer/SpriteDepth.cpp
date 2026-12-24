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
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include "kfx/renderer/SpriteArchive.h"
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_thread.h>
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
SpriteArchive g_height;

uint32_t rd32(const unsigned char* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

struct LoadProfile {
    bool enabled;
    size_t length;
    uint64_t read, unpack, index;
} timing{};

// Only the renderer owns the handle and marks the load complete. The loader
// has exclusive access to the tables until the renderer joins it.
SDL_Thread* loader = nullptr;
char load_path[FULLPATH_SIZE];

enum LoadResult { Loaded, Missing, InvalidHeader, Damaged, UnpackFailed };

LoadResult load(const char* fname)
{
    const char* option = std::getenv("KFX_SPRITE_PROFILE");
    const bool profile = option && std::strcmp(option, "1") == 0;
    const uint64_t start = profile ? SDL_GetTicksNS() : 0;
    FILE* f = (fname != nullptr) ? fopen(fname, "rb") : nullptr;
    if (f == nullptr)
        return Missing;
    std::vector<unsigned char> file;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        file.insert(file.end(), buf, buf + n);
    fclose(f);
    if ((file.size() < 16) || (memcmp(file.data(), "EKSD", 4) != 0) || (rd32(&file[4]) != 1))
        return InvalidHeader;
    const uint32_t count = rd32(&file[8]), zsize = rd32(&file[12]);
    if ((count == 0) || (count > 200000) || (zsize > file.size() - 16))
        return Damaged;
    std::vector<uint8_t> scratch;
    const uint64_t read = profile ? SDL_GetTicksNS() : 0;
    if (!g_height.Unpack(&file[16], zsize, (size_t)count * 4096, (size_t)256 << 20, scratch))
        return UnpackFailed;
    const uint64_t unpacked = profile ? SDL_GetTicksNS() : 0;
    const uint8_t* body = g_height.Indexed() ? g_height.data() : scratch.data();
    const size_t length = g_height.Indexed() ? g_height.size() : scratch.size();
    g_entries.reserve(count);
    size_t p = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        if (length - p < 12)
            break;
        Entry e;
        e.hash = 0;
        for (int b = 7; b >= 0; b--)
            e.hash = (e.hash << 8) | body[p + b];
        e.w = (uint16_t)(body[p + 8] | (body[p + 9] << 8));
        e.h = (uint16_t)(body[p + 10] | (body[p + 11] << 8));
        p += 12;
        const size_t len = (size_t)e.w * e.h;
        if (len > length - p)
            break;
        e.offset = g_height.Keep(body, p, len);
        p += len;
        g_entries.push_back(e);
    }
    if (profile)
        timing = {true, length, read - start, unpacked - read, SDL_GetTicksNS() - unpacked};
    if (g_entries.size() != count ||
        !std::is_sorted(g_entries.begin(), g_entries.end(), [](const Entry& a, const Entry& b) { return a.hash < b.hash; }))
        return Damaged;
    return Loaded;
}

// The log macros read the game turn. Keep them out of the background reader.
void publish(const char* fname, int result)
{
    g_loaded = true;
    g_ok = result == Loaded;
    if (timing.enabled)
        SYNCLOG("SpriteArchive depth %u %llu %llu %llu %llu", (unsigned)g_height.Indexed(),
            (unsigned long long)timing.length, (unsigned long long)timing.read,
            (unsigned long long)timing.unpack, (unsigned long long)timing.index);
    switch (result)
    {
    case Loaded:
        SYNCLOG("Sprite relief: depth maps for %u frames", (unsigned)g_entries.size());
        break;
    case Missing:
        SYNCLOG("Sprite relief: no %s, sprites stay flat", fname ? fname : "spritedepth.dat");
        break;
    case InvalidHeader:
        ERRORLOG("Sprite relief: %s is not a sprite depth file", fname);
        break;
    case UnpackFailed:
        ERRORLOG("Sprite relief: %s does not unpack", fname);
        break;
    default:
        ERRORLOG("Sprite relief: %s is damaged", fname);
        break;
    }
}

int SDLCALL preload(void*)
{
    const int result = load(load_path);
    kfx_zlib_release_decompressor();
    return result;
}

} // namespace

namespace sprite_depth {

void StartLoading()
{
    if (loader || g_loaded || !sprite_relief_level) return;
    // Resolve here with a private buffer. get_game_file_path uses shared storage.
    if (!prepare_file_path_buf(load_path, sizeof(load_path), FGrp_FxData, "spritedepth.dat"))
        return;
    loader = SDL_CreateThread(preload, "sprite-relief", nullptr);
    if (loader)
        SYNCLOG("SpriteWarm started");
    else
        WARNLOG("Sprite relief: cannot start loader, loading on first use");
}

void FinishLoading()
{
    if (!loader) return;
    const uint64_t start = SDL_GetTicksNS();
    int result = Damaged;
    SDL_WaitThread(loader, &result);
    const uint64_t waited = SDL_GetTicksNS() - start;
    loader = nullptr;
    publish(load_path, result);
    SYNCLOG("SpriteWarm joined %llu", (unsigned long long)waited);
}

static void ensure_loaded()
{
    if (loader)
        FinishLoading();
    else
    {
        const char* fname = prepare_file_path(FGrp_FxData, "spritedepth.dat");
        publish(fname, load(fname));
    }
}

bool ReadyForWorker()
{
    // g_loaded and the vectors are read only after the loader has joined.
    return !loader && (g_loaded || !sprite_relief_level);
}

uint64_t FrameHash(const uint8_t* rle, int w, int h, bool* ok)
{
    *ok = false;
    if ((rle == nullptr) || (w <= 0) || (h <= 0))
        return 0;
    // The frame's RLE length, read the way the decoders read it.
    const signed char* sp = reinterpret_cast<const signed char*>(rle);
    const signed char* sp_end = sp + (ptrdiff_t)w * h * 3 + h;
    for (int y = 0; y < h; ++y)
    {
        for (;;)
        {
            if (sp >= sp_end)
                return 0;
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
    *ok = true;
    return hash;
}

static const Entry* find_entry(uint64_t hash, int w, int h)
{
    const auto pos = std::lower_bound(g_entries.begin(), g_entries.end(), hash,
        [](const Entry& e, uint64_t v) { return e.hash < v; });
    if ((pos == g_entries.end()) || (pos->hash != hash) || (pos->w != w) || (pos->h != h))
        return nullptr;
    return &*pos;
}

void ApplyScaled(uint8_t* rg, int stride, uint64_t hash, int ow, int oh, int scale)
{
    if ((sprite_relief_level == 0) || (rg == nullptr) || (ow <= 0) || (oh <= 0) || (scale < 1))
        return;
    if (!g_loaded)
        ensure_loaded();
    if (!g_ok)
        return;
    const Entry* e = find_entry(hash, ow, oh);
    if (e == nullptr)
        return;
    const uint8_t* src = g_height.data() + e->offset;
    const int w = ow * scale, h = oh * scale;
    for (int y = 0; y < h; ++y)
    {
        uint8_t* row = rg + (size_t)y * stride;
        const float sy = ((float)y + 0.5f) / (float)scale - 0.5f;
        const int y0 = (int)std::floor(sy);
        const float fy = sy - (float)y0;
        for (int x = 0; x < w; ++x)
        {
            if (row[x * 2 + 1] == 0)
                continue;
            const float sx = ((float)x + 0.5f) / (float)scale - 0.5f;
            const int x0 = (int)std::floor(sx);
            const float fx = sx - (float)x0;
            // blended from the drawn texels around (heights 1 + half texels; 0 = clear, left out)
            float sum = 0.0f, wsum = 0.0f;
            for (int k = 0; k < 4; ++k)
            {
                const int tx = x0 + (k & 1), ty = y0 + (k >> 1);
                if ((tx < 0) || (ty < 0) || (tx >= ow) || (ty >= oh))
                    continue;
                const uint8_t v = src[ty * ow + tx];
                if (v == 0)
                    continue;
                const float wt = ((k & 1) ? fx : 1.0f - fx) * ((k >> 1) ? fy : 1.0f - fy) + 1e-4f;
                sum += wt * (float)(v - 1);
                wsum += wt;
            }
            if (wsum > 0.0f)
                row[x * 2 + 1] = (uint8_t)(128 + std::min(127, (int)(sum / wsum * (float)scale + 0.5f)));
        }
    }
}

void Apply(uint8_t* rg, int stride, const uint8_t* rle, int w, int h)
{
    if ((sprite_relief_level == 0) || (rg == nullptr) || (rle == nullptr) || (w <= 0) || (h <= 0))
        return;
    if (!g_loaded)
        ensure_loaded();
    if (!g_ok)
        return;
    bool ok = false;
    const uint64_t hash = FrameHash(rle, w, h, &ok);
    if (!ok)
        return;
    const Entry* pos = find_entry(hash, w, h);
    if (pos == nullptr)
        return;
    const uint8_t* src = g_height.data() + pos->offset;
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
