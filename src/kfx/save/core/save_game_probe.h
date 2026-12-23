#pragma once
#include "save_codec.h"
#include <memory>

struct SaveRecordIndex;
// Two bounded compressed images. Publish only a complete set of frames.
// A frame key is the range of stable field-group ordinals, not a byte offset.
struct SaveFrameCache {
    static constexpr uint32_t Capacity = 4u << 20;
    static constexpr uint32_t MaxFrames = 2048;
    struct Entry {
        uint32_t first, end, raw, offset, stored, crc;
    };
    struct Image {
        std::unique_ptr<uint8_t[]> bytes;
        Entry entries[MaxFrames];
        uint32_t count = 0;
    } images[2];
    unsigned current = 0;
    uint32_t target = 0;
};

/** Optional one-call diagnostics for the GAME chunk in a local save. */
struct SaveGameProbe {
    bool early;
    unsigned hits;
    unsigned attempts;
    int64_t pack_ns;
    int64_t crc_ns;
    SaveRecordIndex *index;
    unsigned frames, reused_frames, reused_bytes;
};
int save_game_chunk(SaveBuffer *out, const SaveBuffer *gamebuf, SaveGameProbe *probe);
