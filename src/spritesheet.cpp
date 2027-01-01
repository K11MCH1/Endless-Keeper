#include "pre_inc.h"
#include "bflib_sprite.h"
#include "bflib_sprfnt.h"
#include "bflib_filelst.h"
#include "bflib_dernc.h"
#include "globals.h"        // SYNCLOG
#include "kfx/renderer/RendererBridge_UI.h" // RendererForgetSprites
#include <vector>
#include <memory>
#include <utility>
#include <algorithm>
#include "post_inc.h"

struct TbSpriteSheet {
    std::vector<TbSprite> sprites; // needs to be contiguous to avoid crashing some code
    // File sprites share one fixed allocation. Appending a custom sprite
    // must never move the pixels of a previously published sprite.
    std::vector<unsigned char> storage;
    std::vector<std::vector<unsigned char>> data;
};

namespace {

#pragma pack(1)
#ifdef SPRITE_FORMAT_V2
    struct sprite_entry {
        uint32_t offset;
        uint16_t width;
        uint16_t height;
    };
#else
    struct sprite_entry {
        uint32_t offset;
        uint8_t width;
        uint8_t height;
    };
#endif
#pragma pack(0)

using offset_list = std::vector<std::pair<uint32_t, size_t>>;

bool load_index_file(TbSpriteSheet & sheet, offset_list & offsets, const char * filename)
{
    const auto fname = modify_data_load_filename_function(filename);
    const long index_size = LbFileLengthRnc(fname);
    if (index_size <= 0 || index_size % sizeof(sprite_entry) != 0) return false;
    const size_t num_sprites = index_size / sizeof(sprite_entry);
    std::vector<sprite_entry> entries(num_sprites);
    if (!LbFileLoadExact(fname, entries.data(), index_size)) return false;
    sheet.sprites.reserve(num_sprites);
    offsets.reserve(num_sprites);
    for (size_t i = 0; i < num_sprites; ++i) {
        const auto & entry = entries[i];
        sheet.sprites.emplace_back(TbSprite{nullptr, entry.width, entry.height});
        const uint32_t offset = entry.offset; // The packed field may be unaligned.
        offsets.emplace_back(offset, i);
    }
    return true;
}

// File sprites have no length field. Check each row once at load time so
// both the software blitter and the atlas decoder can read up to its zero.
bool valid_rows(const TbSprite & sprite, const unsigned char *bytes, size_t length)
{
    size_t at = 0;
    for (unsigned y = 0; y < sprite.SHeight; ++y) {
        int remaining = sprite.SWidth;
        for (;;) {
            if (at >= length) return false;
            const int run = static_cast<int8_t>(bytes[at++]);
            if (run == 0) break;
            remaining -= run < 0 ? -run : run;
            if (remaining < 0) return false;
            if (run > 0) {
                if (static_cast<size_t>(run) > length - at) return false;
                at += run;
            }
        }
    }
    return true;
}

bool load_data_file(TbSpriteSheet & sheet, offset_list & offsets, const char * filename)
{
    const auto fname = modify_data_load_filename_function(filename);
    const long length = LbFileLengthRnc(fname);
    if (length <= 0) return false;
    const size_t data_size = length;
    if (!std::is_sorted(offsets.begin(), offsets.end()))
        std::sort(offsets.begin(), offsets.end());
    if (offsets.back().first > data_size) return false;
    sheet.storage.resize(data_size);
    if (!LbFileLoadExact(fname, sheet.storage.data(), data_size)) return false;

    // IDs stay in index order. Entries at the same offset share the entire
    // range up to the next distinct offset, including when ID zero is blank.
    for (size_t i = 0; i < offsets.size(); ) {
        const size_t start = offsets[i].first;
        size_t next = i + 1;
        while (next < offsets.size() && offsets[next].first == start) ++next;
        const size_t end = next < offsets.size() ? offsets[next].first : data_size;
        for (; i < next; ++i) {
            auto & sprite = sheet.sprites[offsets[i].second];
            if (!sprite.SWidth && !sprite.SHeight) continue;
            const auto bytes = sheet.storage.data() + start;
            if (!valid_rows(sprite, bytes, end - start)) return false;
            sprite.Data = bytes;
        }
    }
    return true;
}

} // local

extern "C" TbSpriteSheet * create_spritesheet()
{
    try {
        return new TbSpriteSheet();
    } catch (const std::exception & e) {
        ERRORLOG("Failed to create sprite sheet: %s", e.what());
    }
    return nullptr;
}

extern "C" TbSpriteSheet * load_spritesheet(const char * data_fname, const char * index_fname)
{
    try {
        auto sheet = std::make_unique<TbSpriteSheet>();
        offset_list offsets;
        if (!load_index_file(*sheet, offsets, index_fname)) return nullptr;
        if (!load_data_file(*sheet, offsets, data_fname)) return nullptr;
        return sheet.release();
    } catch (const std::exception & e) {
        ERRORLOG("Failed to load sprite sheet from %s %s: %s", data_fname, index_fname, e.what());
    }
    return nullptr;
}

extern "C" void free_spritesheet(TbSpriteSheet ** sheet)
{
    if (sheet && *sheet) {
        if (lbFontPtr == *sheet) {
            lbFontPtr = NULL;
        }
        if (!(*sheet)->sprites.empty()) {
            // IUIRenderer::ResolveSprite() caches handles keyed by TbSprite*; the
            // next sheet loaded can reuse this memory, so drop this sheet's entries.
            int32_t forgotten = RendererForgetSprites((*sheet)->sprites.data(), (long)(*sheet)->sprites.size());
            if (forgotten > 0) {
                SYNCDBG(7,"forgot %d cached UI sprite handle(s) before freeing a sprite sheet", (int)forgotten);
            }
        }
    }
    if (sheet) {
        delete *sheet;
        *sheet = NULL;
    }
}

extern "C" const TbSprite * get_sprite(const TbSpriteSheet * sheet, const long index)
{
    if (!sheet) {
        return NULL;
    } else if (index < 0 || static_cast<size_t>(index) >= sheet->sprites.size()) {
        return NULL;
    }
    return &sheet->sprites[index];
}

#ifdef SPRITE_FORMAT_V2
extern "C" TbBool add_sprite(TbSpriteSheet * sheet, unsigned short width, unsigned short height, int size, const void * data)
#else
extern "C" TbBool add_sprite(TbSpriteSheet * sheet, unsigned char width, unsigned char height, int size, const void * data)
#endif
{
    if (!sheet || !data || size <= 0) return false;
    try {
        const auto bytes = static_cast<const unsigned char *>(data);
        sheet->data.emplace_back(bytes, bytes + size);
        const size_t old_count = sheet->sprites.size();
        try {
            // Forget the range before reallocation invalidates its addresses.
            if (old_count && old_count == sheet->sprites.capacity())
                RendererForgetSprites(sheet->sprites.data(), (long)old_count);
            sheet->sprites.emplace_back(TbSprite{sheet->data.back().data(), width, height});
        } catch (...) {
            sheet->data.pop_back();
            throw;
        }
        return true;
    } catch (const std::exception & e) {
        ERRORLOG("Failed to add sprite: %s", e.what());
    }
    return false;
}

extern "C" TbBool discard_appended_sprites(TbSpriteSheet *sheet, long count)
{
    if (!sheet || count < 0 || static_cast<size_t>(count) > sheet->data.size()) return false;
    if (count == 0) return true;
    const size_t keep = sheet->sprites.size() - count;
    RendererForgetSprites(sheet->sprites.data() + keep, count);
    while (sheet->sprites.size() > keep) {
        sheet->sprites.pop_back();
        sheet->data.pop_back();
    }
    return true;
}

extern "C" long num_sprites(const TbSpriteSheet * sheet)
{
    if (!sheet) {
        return 0;
    }
    return sheet->sprites.size();
}
