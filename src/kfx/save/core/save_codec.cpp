/******************************************************************************/
/** @file save_codec.cpp
 *     KFXS container: file header, chunks, CRC and zlib. No game dependencies.
 */
/******************************************************************************/
#include "save_codec.h"
#include "save_game_probe.h"
#include "save_schema.h"
#include <new>
#include <chrono>

extern "C" size_t kfx_save_zstd_zero(void *, size_t, const void *, size_t, unsigned *);
#include "save_bytes.h"

#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <zlib.h>
#include "save_ksc.h"
#include "../../../../deps/zstd/zstd.h"
#include "../../../../deps/libdeflate/libdeflate.h"

using savebytes::LoadLE;
using savebytes::StoreLE;

enum SaveCodecChoice save_codec_choice(void)
{
    static int choice = -1;
    if (choice < 0)
    {
        /* zstd since 2026-11-28 (singleplayer pass): a save's GAME chunk 322 -> 38 ms to write, every chunk unpacked
           5x faster, files a third the size; older builds can't read these files. "zlib": as before. */
        const char *v = getenv("KFX_SAVE_CODEC");
        choice = SCC_Zstd;
        if ((v != nullptr) && (strcmp(v, "zlib") == 0))
            choice = SCC_Zlib;
        else if ((v != nullptr) && (strcmp(v, "ksc") == 0))
            choice = SCC_Ksc;
    }
    return static_cast<enum SaveCodecChoice>(choice);
}

uint32_t save_crc32(const void *data, uint32_t len)
{
    return libdeflate_crc32(0, data, len); /* zlib's crc32, the same value about four times faster (28 -> 6.5 ms for GAME) */
}
/******************************************************************************/
static const char *fourcc_str(uint32_t id, char *text)
{
    for (int index = 0; index < 4; index++)
    {
        const auto byte = static_cast<uint8_t>(id >> (8 * index));
        text[index] = ((byte >= 32) && (byte < 127)) ? static_cast<char>(byte) : '?';
    }
    text[4] = 0;
    return text;
}

enum SaveResult save_fail(struct SaveError *err, enum SaveResult result, const char *fmt, ...)
{
    if (err != nullptr)
    {
        va_list args;
        err->result = result;
        va_start(args, fmt);
        vsnprintf(err->message, sizeof(err->message), fmt, args);
        va_end(args);
    }
    return result;
}

void save_buf_free(struct SaveBuffer *buffer)
{
    free(buffer->data);
    buffer->data = nullptr;
    buffer->len = buffer->cap = 0;
}

int save_buf_append(struct SaveBuffer *buffer, const void *data, uint32_t len)
{
    if (len > UINT32_MAX - buffer->len)
        return -1;
    if (buffer->len + len > buffer->cap)
    {
        uint64_t cap = buffer->cap ? buffer->cap : 256;
        while (cap < static_cast<uint64_t>(buffer->len) + len)
            cap *= 2;
        if (cap > UINT32_MAX)
            cap = UINT32_MAX;
        auto *grown = static_cast<uint8_t *>(realloc(buffer->data, static_cast<size_t>(cap)));
        if (grown == nullptr)
            return -1;
        buffer->data = grown;
        buffer->cap = static_cast<uint32_t>(cap);
    }
    if (len > 0)
        memcpy(buffer->data + buffer->len, data, len);
    buffer->len += len;
    return 0;
}

template <typename T>
static int buf_put(struct SaveBuffer *buffer, T value)
{
    std::array<uint8_t, sizeof(T)> bytes;
    StoreLE<T>(bytes.data(), value);
    return save_buf_append(buffer, bytes.data(), sizeof(T));
}

int save_buf_u8(struct SaveBuffer *buffer, uint8_t value) { return buf_put<uint8_t>(buffer, value); }
int save_buf_u16(struct SaveBuffer *buffer, uint16_t value) { return buf_put<uint16_t>(buffer, value); }
int save_buf_u32(struct SaveBuffer *buffer, uint32_t value) { return buf_put<uint32_t>(buffer, value); }

bool save_host_is_little_endian(void)
{
    const uint16_t one = 1;
    return *reinterpret_cast<const uint8_t *>(&one) == 1;
}

static int chunk_impl(SaveBuffer *buffer, uint32_t id, uint32_t flags, const void *raw, uint32_t raw_len,
    int compress, SaveGameProbe *probe);

static int add_buffer_impl(struct SaveBuffer *buffer, uint32_t id, uint32_t flags, const struct SaveBuffer *payload,
    int compress, SaveGameProbe *probe)
{
    if (payload->has_raw_bytes)
    {
        flags |= SCF_RawBytes;
        if (!save_host_is_little_endian())
            flags |= SCF_RawBigEndian;
    }
    return chunk_impl(buffer, id, flags, payload->data, payload->len, compress, probe);
}

int save_chunk_add_buffer(SaveBuffer *buffer, uint32_t id, uint32_t flags, const SaveBuffer *payload, int compress)
{
    return add_buffer_impl(buffer, id, flags, payload, compress, nullptr);
}

int save_game_chunk(SaveBuffer *out, const SaveBuffer *gamebuf, SaveGameProbe *probe)
{
    return add_buffer_impl(out, SCID_Game, SCF_Required, gamebuf, true, probe);
}

static constexpr std::array<uint8_t, SAVE_MAGIC_SIZE> save_magic = { 'K', 'F', 'X', 'S', 0x00, 0xFF, 0x1A, 0x0A };

bool save_magic_matches(const void *bytes, uint32_t len)
{
    return (len >= SAVE_MAGIC_SIZE) && (memcmp(bytes, save_magic.data(), SAVE_MAGIC_SIZE) == 0);
}

int save_file_begin(struct SaveBuffer *buffer, uint32_t kind)
{
    uint8_t head[SAVE_HEADER_SIZE - 4];
    memcpy(head, save_magic.data(), SAVE_MAGIC_SIZE);
    StoreLE<uint16_t>(head + 8, SAVE_FORMAT_MAJOR);
    StoreLE<uint16_t>(head + 10, SAVE_FORMAT_MINOR);
    StoreLE<uint32_t>(head + 12, kind);
    if (save_buf_append(buffer, head, sizeof(head)) != 0)
        return -1;
    return save_buf_u32(buffer, static_cast<uint32_t>(crc32(0, head, sizeof(head))));
}

int save_chunk_add(struct SaveBuffer *buffer, uint32_t id, uint32_t flags, const void *raw, uint32_t raw_len, int compress)
{
    return chunk_impl(buffer, id, flags, raw, raw_len, compress, nullptr);
}

// Preserve one ordinary KFXS GAME chunk. Each Zstd frame decompresses
// independently and their concatenation produces the original payload.
// Only complete, consecutive groups proven unchanged by the input mirror
// can refer to the previous image. Always rebuild the gaps between groups.
static bool pack_game_frames(const uint8_t *raw, uint32_t length, SaveGameProbe& probe,
    const void *&body, uint32_t& stored, uint32_t& crc)
{
    using Clock = std::chrono::steady_clock;
    using Ns = std::chrono::nanoseconds;
    const auto start = Clock::now();
    const SaveRecordIndex& index = *probe.index;
    SaveFrameCache& cache = *index.frames;
    const auto& prev = cache.images[cache.current];
    auto& next = cache.images[cache.current ^ 1u];
    if (!index.count || index.count > sizeof(index.spans)/sizeof(index.spans[0]) ||
        length != index.length || !cache.target)
        return false;
    if (!next.bytes) next.bytes.reset(new (std::nothrow) uint8_t[SaveFrameCache::Capacity]);
    if (!next.bytes) return false;
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> ctx(
        probe.early ? nullptr : ZSTD_createCCtx(), ZSTD_freeCCtx);
    if (!probe.early && !ctx) return false;

    next.count = 0;
    uint32_t pos = 0, dst = 0, old = 0, combined = 0;
    auto emit = [&](uint32_t first, uint32_t end, uint32_t size, bool clean) {
        if (!size) return true;
        if (next.count == SaveFrameCache::MaxFrames || size > length - pos) return false;
        const uint32_t left = SaveFrameCache::Capacity - dst;
        uint32_t bytes, part_crc;
        while (old < prev.count && prev.entries[old].end <= first) ++old;
        const auto *hit = clean && old < prev.count ? &prev.entries[old] : nullptr;
        if (hit && hit->first == first && hit->end == end && hit->raw == size)
        {
            if (hit->stored > left) return false;
            bytes = hit->stored;
            memcpy(next.bytes.get() + dst, prev.bytes.get() + hit->offset, bytes);
            part_crc = hit->crc;
            ++probe.reused_frames;
            probe.reused_bytes += size;
        }
        else
        {
            ++probe.attempts;
            unsigned hits = 0;
            const size_t z = probe.early ?
                kfx_save_zstd_zero(next.bytes.get() + dst, left, raw + pos, size, &hits) :
                ZSTD_compressCCtx(ctx.get(), next.bytes.get() + dst, left, raw + pos, size, 1);
            if (ZSTD_isError(z) || z > left) return false;
            probe.hits += hits;
            bytes = static_cast<uint32_t>(z);
            const auto t = Clock::now();
            part_crc = save_crc32(raw + pos, size);
            probe.crc_ns += std::chrono::duration_cast<Ns>(Clock::now() - t).count();
        }
        const auto t = Clock::now();
        combined = pos ? static_cast<uint32_t>(crc32_combine(combined, part_crc, size)) : part_crc;
        probe.crc_ns += std::chrono::duration_cast<Ns>(Clock::now() - t).count();
        next.entries[next.count++] = {first, end, size, dst, bytes, part_crc};
        pos += size;
        dst += bytes;
        return true;
    };
    for (uint32_t i = 0; i < index.count; )
    {
        const uint32_t begin = index.spans[i].start;
        if (begin < pos || begin > length || !emit(i, i, begin - pos, false)) return false;
        const uint32_t first = i;
        bool clean = true;
        uint32_t size = 0;
        do {
            const auto& span = index.spans[i++];
            if (span.size > length - pos - size) return false;
            size += span.size;
            clean &= span.unchanged;
        } while (size < cache.target && i < index.count && index.spans[i].start == pos + size);
        if (!emit(first, i, size, clean)) return false;
    }
    if (!emit(index.count, index.count, length - pos, false) || dst >= length) return false;
    cache.current ^= 1u;
    probe.frames = next.count;
    probe.pack_ns = std::chrono::duration_cast<Ns>(Clock::now() - start).count() - probe.crc_ns;
    body = next.bytes.get();
    stored = dst;
    crc = combined;
    return true;
}

static int chunk_impl(SaveBuffer *buffer, uint32_t id, uint32_t flags, const void *raw, uint32_t raw_len,
    int compress, SaveGameProbe *probe)
{
    using Clock = std::chrono::steady_clock;
    using Ns = std::chrono::nanoseconds;
    // Keep the writer inside the reader's limit even for highly compressible chunks.
    if (raw_len > SAVE_MAX_RAW_LEN)
        return -1;
    const void *body = raw;
    uint32_t stored_len = raw_len;
    std::vector<uint8_t> packed;
    savebytes::MallocBytes zpacked; /* (not a vector: resizing one zero-fills the whole bound, 124 MB for GAME, ~60 ms) */
    flags &= ~static_cast<uint32_t>(SCF_PACKED);
    uint32_t combined = 0;
    bool segmented = false;
    if (probe && probe->index && probe->index->frames && save_codec_choice() == SCC_Zstd)
    {
        segmented = pack_game_frames(static_cast<const uint8_t *>(raw), raw_len, *probe, body, stored_len, combined);
        if (!segmented)
        {
            // A skipped generation invalidates every old frame, even if
            // the next save finds a perfectly unchanged input mirror.
            auto& cache = *probe->index->frames;
            cache.images[cache.current].count = 0;
            probe->reused_bytes = probe->reused_frames = probe->hits = probe->attempts = 0;
        }
    }
    if (segmented)
        flags |= SCF_Zstd;
    else if (compress && (raw_len > 0) && ((compress == SAVE_PACK_ZSTD) || (save_codec_choice() != SCC_Zlib)))
    {
        auto pack = [&](size_t capacity) -> size_t {
            if (!zpacked) return (size_t)-1;
            if (probe) {
                ++probe->attempts;
                if (probe->early)
                    return kfx_save_zstd_zero(zpacked.get(), capacity, raw, raw_len, &probe->hits);
            }
            return ZSTD_compress(zpacked.get(), capacity, raw, raw_len, 1);
        };
        const auto start = probe ? Clock::now() : Clock::time_point{};
        const size_t cap = (size_t)raw_len + (raw_len >> 8) + 64; /* >= ZSTD_COMPRESSBOUND (not the macro: always-false test for a u32 on 64-bit) */
        /* Sparse GAME records usually fit well under 4 MiB. Retry with
         * the full bound for a busy world or incompressible payload. */
        const size_t first = (id == SCID_Game && cap > (4u << 20)) ? (4u << 20) : cap;
        zpacked.reset(static_cast<uint8_t *>(malloc(first)));
        size_t zl = pack(first);
        if (first < cap && (!zpacked || ZSTD_isError(zl))) {
            zpacked.reset();
            zpacked.reset(static_cast<uint8_t *>(malloc(cap)));
            zl = pack(cap);
        }
        if (probe)
            probe->pack_ns = std::chrono::duration_cast<Ns>(Clock::now() - start).count();
        if (zpacked && !ZSTD_isError(zl) && (zl < raw_len))
        {
            body = zpacked.get();
            stored_len = static_cast<uint32_t>(zl);
            flags |= SCF_Zstd;
        }
    } else
    if (compress && raw_len > 0)
    {
        uLongf plen = compressBound(raw_len);
        packed.resize(plen);
        if ((compress2(packed.data(), &plen, static_cast<const Bytef *>(raw), raw_len, 1) == Z_OK) && (plen < raw_len))
        {
            body = packed.data();
            stored_len = static_cast<uint32_t>(plen);
            flags |= SCF_Zlib;
        }
    }
    int failed = save_buf_u32(buffer, id);
    failed |= save_buf_u32(buffer, flags);
    failed |= save_buf_u32(buffer, stored_len);
    failed |= save_buf_u32(buffer, raw_len);
    const auto crc_start = probe ? Clock::now() : Clock::time_point{};
    failed |= save_buf_u32(buffer, segmented ? combined : save_crc32(raw, raw_len));
    if (probe && !segmented)
        probe->crc_ns = std::chrono::duration_cast<Ns>(Clock::now() - crc_start).count();
    failed |= save_buf_append(buffer, body, stored_len);
    return (failed != 0) ? -1 : 0;
}

int save_chunk_add_ksc(struct SaveBuffer *buffer, uint32_t id, uint32_t flags, const struct SaveBuffer *payload,
    const uint8_t *schema, uint32_t schema_len, const char *root)
{
    if (payload->has_raw_bytes)
    {
        flags |= SCF_RawBytes;
        if (!save_host_is_little_endian())
            flags |= SCF_RawBigEndian;
    }
    if (payload->len > SAVE_MAX_RAW_LEN)
        return -1;
    SaveBufferOwner body;
    SaveError err;
    if ((payload->len == 0) ||
        (save_ksc_encode(schema, schema_len, root, payload->data, payload->len, &body, &err) != SVR_Ok) ||
        (body.len >= payload->len))
        return save_chunk_add(buffer, id, flags, payload->data, payload->len, SAVE_PACK_ZSTD);
    flags &= ~static_cast<uint32_t>(SCF_PACKED);
    flags |= SCF_Ksc;
    int failed = save_buf_u32(buffer, id);
    failed |= save_buf_u32(buffer, flags);
    failed |= save_buf_u32(buffer, body.len);
    failed |= save_buf_u32(buffer, payload->len);
    failed |= save_buf_u32(buffer, save_crc32(payload->data, payload->len));
    failed |= save_buf_append(buffer, body.data, body.len);
    return (failed != 0) ? -1 : 0;
}

enum SaveResult save_reader_open(struct SaveReader *reader, const void *data, uint32_t len, struct SaveError *err)
{
    const auto *bytes = static_cast<const uint8_t *>(data);
    memset(reader, 0, sizeof(*reader));
    if ((len < SAVE_HEADER_SIZE) || !save_magic_matches(bytes, len)) {
        // And let us never return to this place again, lest we be cursed with the wrath of the ancient save gods.
        return save_fail(err, SVR_TooOld, "not a KFXS file; it was made before the save format changed");
    }
    if (LoadLE<uint32_t>(bytes + 16) != static_cast<uint32_t>(crc32(0, bytes, 16)))
        return save_fail(err, SVR_Damaged, "file header is damaged");
    reader->major = LoadLE<uint16_t>(bytes + 8);
    reader->minor = LoadLE<uint16_t>(bytes + 10);
    reader->kind = LoadLE<uint32_t>(bytes + 12);
    if (reader->major > SAVE_FORMAT_MAJOR)
        return save_fail(err, SVR_TooNew, "made by a newer build (save format %u)", static_cast<unsigned>(reader->major));
    if (reader->major < SAVE_MIN_READABLE_MAJOR)
        return save_fail(err, SVR_TooOld, "made by an older build (save format %u)", static_cast<unsigned>(reader->major));
    reader->data = bytes;
    reader->len = len;
    reader->pos = SAVE_HEADER_SIZE;
    return SVR_Ok;
}

static bool chunk_id_known(uint32_t id)
{
    switch (id)
    {
    case SCID_Meta: case SCID_Schema: case SCID_Names: case SCID_Game: case SCID_Config: case SCID_Level:
    case SCID_Lua: case SCID_Records: case SCID_PacketHead: case SCID_TurnData:
        return true;
    default:
        return false;
    }
}

enum SaveResult save_chunk_head(const uint8_t *bytes, uint32_t after, struct SaveChunk *chunk, struct SaveError *err)
{
    char fcc[5];
    chunk->id = LoadLE<uint32_t>(bytes);
    chunk->flags = LoadLE<uint32_t>(bytes + 4);
    chunk->stored_len = LoadLE<uint32_t>(bytes + 8);
    chunk->raw_len = LoadLE<uint32_t>(bytes + 12);
    chunk->crc32 = LoadLE<uint32_t>(bytes + 16);
    chunk->body = nullptr;
    if (chunk->stored_len > after)
        return save_fail(err, SVR_Damaged, "chunk %s is longer than the file", fourcc_str(chunk->id, fcc));
    if (chunk->raw_len > SAVE_MAX_RAW_LEN)
        return save_fail(err, SVR_Damaged, "chunk %s is too large", fourcc_str(chunk->id, fcc));
    if (((chunk->flags & SCF_PACKED) == 0) && (chunk->raw_len != chunk->stored_len))
        return save_fail(err, SVR_Damaged, "chunk %s has inconsistent lengths", fourcc_str(chunk->id, fcc));
    /* A chunk this build doesn't know is skipped by the loaders, unless the writer marked it required. */
    if (((chunk->flags & SCF_Required) != 0) && !chunk_id_known(chunk->id))
        return save_fail(err, SVR_TooNew, "made by a newer build (chunk %s)", fourcc_str(chunk->id, fcc));
    return SVR_Ok;
}

enum SaveResult save_reader_next(struct SaveReader *reader, struct SaveChunk *chunk, struct SaveError *err)
{
    if (reader->pos == reader->len)
        return SVR_NotFound;
    if (reader->len - reader->pos < SAVE_CHUNK_HEADER_SIZE)
        return save_fail(err, SVR_Damaged, "file ends inside a chunk header");
    const enum SaveResult result = save_chunk_head(reader->data + reader->pos, reader->len - reader->pos - SAVE_CHUNK_HEADER_SIZE, chunk, err);
    reader->pos += SAVE_CHUNK_HEADER_SIZE;
    if (result != SVR_Ok)
        return result;
    chunk->body = reader->data + reader->pos;
    reader->pos += chunk->stored_len;
    return SVR_Ok;
}

enum SaveResult save_chunk_unpack(const struct SaveChunk *chunk, uint8_t **out, uint32_t *out_len, struct SaveError *err)
{
    return save_chunk_unpack_schema(chunk, nullptr, 0, out, out_len, err);
}

enum SaveResult save_chunk_unpack_schema(const struct SaveChunk *chunk, const uint8_t *schema, uint32_t schema_len,
    uint8_t **out, uint32_t *out_len, struct SaveError *err)
{
    char fcc[5];
    if ((chunk->flags & SCF_Ksc) && (schema == nullptr))
        return save_fail(err, SVR_Damaged, "chunk %s needs the schema before it", fourcc_str(chunk->id, fcc));
    auto *raw = static_cast<uint8_t *>(malloc(chunk->raw_len ? chunk->raw_len : 1));
    if (raw == nullptr)
        return save_fail(err, SVR_NoMemory, "out of memory reading chunk %s", fourcc_str(chunk->id, fcc));
    if (chunk->flags & SCF_Ksc)
    {
        const enum SaveResult r = save_ksc_decode(schema, schema_len, chunk->body, chunk->stored_len, raw, chunk->raw_len, err);
        if (r != SVR_Ok)
        {
            free(raw);
            return r;
        }
    } else
    if (chunk->flags & SCF_Zstd)
    {
        const size_t got = ZSTD_decompress(raw, chunk->raw_len, chunk->body, chunk->stored_len);
        if (ZSTD_isError(got) || (got != chunk->raw_len))
        {
            free(raw);
            return save_fail(err, SVR_Damaged, "chunk %s can't be decompressed", fourcc_str(chunk->id, fcc));
        }
    } else
    if (chunk->flags & SCF_Zlib)
    {
        uLongf dlen = chunk->raw_len;
        if ((uncompress(raw, &dlen, chunk->body, chunk->stored_len) != Z_OK) || (dlen != chunk->raw_len))
        {
            free(raw);
            return save_fail(err, SVR_Damaged, "chunk %s can't be decompressed", fourcc_str(chunk->id, fcc));
        }
    } else
    {
        memcpy(raw, chunk->body, chunk->raw_len);
    }
    if (save_crc32(raw, chunk->raw_len) != chunk->crc32)
    {
        free(raw);
        return save_fail(err, SVR_Damaged, "chunk %s failed its checksum", fourcc_str(chunk->id, fcc));
    }
    *out = raw;
    *out_len = chunk->raw_len;
    return SVR_Ok;
}
