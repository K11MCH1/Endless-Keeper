/******************************************************************************/
/** @file SaveGameFile.cpp
 *     Savegame files: the KFXS container built from and read into the game state.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "game_legacy.h"
#include "game_merge.h"
#include "kfx/platform/IPlatform.h"
#include "kfx/platform/SaveTrace.h"
#include "lua_base.h"
#include "kfx_jobs.h"
#include "world_stream.h"
#include "post_inc.h"

#include <SDL3/SDL.h>
#include <cstdlib>
#include <cstring>

#include "kfx/save/SaveManager_Internal.h"
#include "kfx/save/core/save_game_probe.h"
#include "kfx/save/core/save_bytes.h"
#include "kfx/save/core/save_inspect.h"
#include "kfx/save/core/save_migrate.h"
#include "kfx/save/core/save_config_overlay.h"
#include "kfx/save/core/save_names.h"
#include "kfx/save/core/save_schema.h"
#include "kfx/save/core/save_tables.h"
#include "kfx/save/core/schema/save_tables_decl.h"

namespace savegame {

enum SaveResult Build(const Game *game_state, const IntralevelData *ilvl, const Configs *baseline,
    const char *lua_data, uint32_t lua_len, const CatalogueEntry *centry, SaveBuffer *out, SaveError *err,
    SaveBuffer *record_cache, SaveRecordIndex *index)
{
    SaveBufferOwner meta, schema_buffer, nams, conf, gamebuf, ilvlbuf;
    int64_t bt[8] = {0}; /* (singleplayer pass 2026-11-28: where building a save goes) */
    bt[0] = get_time_tick_ns();
    uint32_t root_count;
    const SaveStructDesc *const *roots = save_root_structs(&root_count);
    enum SaveResult result = save_encode_record(&meta, &save_desc_CatalogueEntry, centry, SVM_Save, err);
    if (result == SVR_Ok)
        result = save_schema_encode(&schema_buffer, roots, root_count, SVM_Save, err);
    bt[1] = get_time_tick_ns();
    if (result == SVR_Ok)
        result = save_names_write(game_state, &nams, err);
    bt[2] = get_time_tick_ns();
    if (result == SVR_Ok)
    {
        if (baseline != nullptr)
            result = save_config_overlay_write(&game_state->conf, baseline, &conf, err);
        else if (save_buf_u32(&conf, 0) != 0) /* no level set up yet: an overlay with no entries */
            result = save_fail(err, SVR_NoMemory, "out of memory");
    }
    const bool trace = getenv("KFX_SAVE_TRACE") != nullptr;
    const uint32_t faults = trace ? kfx_process_faults() : 0;
    const uint64_t cycles = trace ? kfx_thread_cycles() : 0;
    bt[3] = get_time_tick_ns();
    if (result == SVR_Ok)
    {
        /* Endless GAME records are about 126 MB. Reserve the final growth
         * step once to avoid copying earlier buffers on a fragmented heap.
         * The normal growable writer also handles a failed reservation. */
        const char *sparse = getenv("KFX_SAVE_ZERO_RUNS");
        // Reuse canonical groups only with a matching input mirror and index.
        // Otherwise use the allocation alone and rewrite all bytes.
        auto encode_game = [&]() {
            if (!index)
                return save_encode_record(&gamebuf, &save_desc_Game, game_state, SVM_Save, err);
            index->profile = nullptr;
            if (trace && getenv("KFX_SAVE_FIELDS"))
                index->profile = [](const char *name, uint32_t bytes, uint32_t reused, uint64_t ns) {
                    if (ns >= 100000 || bytes >= 262144)
                        SAVELOG("RecordField %s %u %u %llu", name, bytes, reused, (unsigned long long)ns);
                };
            const auto status = save_encode_indexed(&gamebuf, &save_desc_Game, game_state, err, index);
            if (trace)
            {
                SAVELOG("RecordReuse %u %u %u %u", index->count, index->reused, index->moved, gamebuf.len);
                if (index->local_defaults || getenv("KFX_SAVE_THINGS"))
                    SAVELOG("ThingGroups %u %u %u", index->thing_group, index->thing_checked, index->thing_reused);
                if (index->local_defaults || getenv("KFX_SAVE_BOOL"))
                    SAVELOG("RecordFlags %u", index->normalized);
                if (index->local_defaults || getenv("KFX_SAVE_SHIFT"))
                    SAVELOG("RecordShift %u", index->shifted);
            }
            return status;
        };
        if (record_cache && record_cache->data)
        {
            gamebuf.data = record_cache->data;
            gamebuf.cap = record_cache->cap;
            *record_cache = SaveBuffer{};
            if (trace) SAVELOG("GAME writer reusing %u bytes", (unsigned)gamebuf.cap);
            result = encode_game();
        }
        else if (!record_cache && sizeof(Game) >= (128u << 20) && sparse && atoi(sparse) > 0)
        {
            uint32_t skipped = 0;
            result = save_encode_reserved(&gamebuf, &save_desc_Game, game_state, SVM_Save, err, &skipped);
            SAVELOG("GAME zero runs skipped %u bytes", (unsigned)skipped);
        }
        else
        {
            if (sizeof(Game) >= (128u << 20)) {
                gamebuf.data = static_cast<uint8_t *>(malloc(128u << 20));
                if (gamebuf.data) gamebuf.cap = 128u << 20;
            }
            if (index) index->count = 0;
            result = encode_game();
        }
    }
    bt[4] = get_time_tick_ns();
    if (trace)
        SAVELOG("BenchRecord %lld %lld %llu %u", (long long)bt[3], (long long)bt[4],
            (unsigned long long)(kfx_thread_cycles() - cycles), (unsigned)(kfx_process_faults() - faults));
    if ((result == SVR_Ok) && (getenv("KFX_SAVE_ENCCHECK") != nullptr))
    {
        /* test switch: the GAME record built again field by field, compared byte for byte */
        SaveBufferOwner walk;
        SaveError werr;
        const bool same = (save_encode_record_walk(&walk, &save_desc_Game, game_state, SVM_Save, &werr) == SVR_Ok) &&
            (walk.len == gamebuf.len) && (memcmp(walk.data, gamebuf.data, gamebuf.len) == 0) &&
            (walk.has_raw_bytes == gamebuf.has_raw_bytes);
        SAVELOG("encode check: GAME record %u bytes, %s", (unsigned)gamebuf.len, same ? "identical to the field walk" : "DIFFERENT");
        bt[4] = get_time_tick_ns();
    }
    if (result == SVR_Ok)
        result = save_encode_record(&ilvlbuf, &save_desc_IntralevelData, ilvl, SVM_Save, err);
    bt[5] = get_time_tick_ns();

    // The container: the header, then the chunks in this order.
    bool succeeded = (result == SVR_Ok) && (save_file_begin(out, SFK_Save) == 0);
    auto add = [&](uint32_t id, const SaveBuffer &payload, bool compress) {
        succeeded = succeeded && (save_chunk_add_buffer(out, id, SCF_Required, &payload, compress) == 0);
    };
    add(SCID_Meta, meta, false);
    add(SCID_Schema, schema_buffer, true);
    add(SCID_Names, nams, true);
    add(SCID_Config, conf, true);
    const char *early = getenv("KFX_SAVE_EARLY_ZERO");
    SaveGameProbe probe{};
    probe.index = index;
    probe.early = early && atoi(early) == 1 && save_codec_choice() == SCC_Zstd;
    const int64_t game_t0 = get_time_tick_ns();
    const uint32_t game_at = out->len;
    if (save_codec_choice() == SCC_Ksc)
        succeeded = succeeded && (save_chunk_add_ksc(out, SCID_Game, SCF_Required, &gamebuf, schema_buffer.data,
            schema_buffer.len, "Game") == 0); /* KFX_SAVE_CODEC=ksc (research prototype 2026-11-28) */
    else if (trace || probe.early || (index && index->frames))
        succeeded = succeeded && (save_game_chunk(out, &gamebuf, &probe) == 0);
    else
        add(SCID_Game, gamebuf, true);
    if (succeeded && index && index->frames)
    {
        if (!probe.frames)
            SAVELOG("GAME frame fallback to ordinary compression");
        else if (trace)
            SAVELOG("FrameCache %u %u %u %u", probe.frames, probe.reused_frames, probe.reused_bytes, index->frames->target);
        if (getenv("KFX_SAVE_ENCCHECK"))
        {
            SaveChunk chunk{};
            uint8_t *decoded = nullptr;
            uint32_t length = 0;
            SaveError check{};
            const uint8_t *head = out->data + game_at;
            bool same = save_chunk_head(head, out->len - game_at - SAVE_CHUNK_HEADER_SIZE, &chunk, &check) == SVR_Ok;
            chunk.body = head + SAVE_CHUNK_HEADER_SIZE;
            same = same && save_chunk_unpack(&chunk, &decoded, &length, &check) == SVR_Ok &&
                length == gamebuf.len && !memcmp(decoded, gamebuf.data, length);
            free(decoded);
            SAVELOG("FrameCheck %s", same ? "identical" : "DIFFERENT");
            if (!same) return save_fail(err, SVR_Damaged, "GAME frame verification failed");
        }
    }
    if (succeeded && (trace || probe.early))
        SAVELOG("BenchChunk %lld %lld %lld %lld %u %u %u", (long long)game_t0, (long long)get_time_tick_ns(),
            (long long)probe.pack_ns, (long long)probe.crc_ns, probe.hits, probe.attempts,
            (unsigned)(out->len - game_at - 20));
    if (succeeded)
        SAVELOG("GAME chunk: %u bytes stored as %u (%s) in %.1f ms", (unsigned)gamebuf.len, (unsigned)(out->len - game_at - 20),
            (save_codec_choice() == SCC_Ksc) ? "ksc" : (save_codec_choice() == SCC_Zstd) ? "zstd" : "zlib",
            (double)(get_time_tick_ns() - game_t0) / 1e6);
    // Never pin a grown allocation. Release as usual on encoding or chunk failure.
    if (succeeded && record_cache && gamebuf.cap == (128u << 20))
    {
        record_cache->data = gamebuf.data;
        record_cache->cap = gamebuf.cap;
        gamebuf.data = nullptr;
    }
    save_buf_free(&gamebuf); /* the container now owns its own copy */
    add(SCID_Level, ilvlbuf, true);
    if (lua_len > 0)
        succeeded = succeeded && (save_chunk_add(out, SCID_Lua, 0, lua_data, lua_len, true) == 0);
    bt[6] = get_time_tick_ns();
    if (succeeded && (game_state == &game) && world_mode_active())
    {
        unsigned char *world_data = nullptr;
        uint32_t world_len = 0;
        if (world_save_blob(&world_data, &world_len))
            succeeded = (save_chunk_add(out, SCID_World, 0, world_data, world_len, false) == 0);
        else
        {
            /* a save without its world couldn't be loaded: fail it */
            SAVEWARN("the endless world could not be saved");
            succeeded = false;
        }
        free(world_data);
    }
    bt[7] = get_time_tick_ns();
    SAVELOG("building: schema %.1f ms, names %.1f, config %.1f, GAME record %.1f, level %.1f, chunks %.1f, world %.1f",
        (double)(bt[1] - bt[0]) / 1e6, (double)(bt[2] - bt[1]) / 1e6, (double)(bt[3] - bt[2]) / 1e6,
        (double)(bt[4] - bt[3]) / 1e6, (double)(bt[5] - bt[4]) / 1e6, (double)(bt[6] - bt[5]) / 1e6,
        (double)(bt[7] - bt[6]) / 1e6);
    if ((result == SVR_Ok) && !succeeded)
        result = save_fail(err, SVR_NoMemory, "out of memory");
    if (result != SVR_Ok)
        save_buf_free(out);
    return result;
}

bool Write(IFileSystem &filesystem, const char *fname, const CatalogueEntry *centry)
{
    SaveBufferOwner out;
    SaveError err;
    size_t lua_len = 0;
    char *lua_data = lua_get_serialised_data(&lua_len);
    if (lua_data == NULL)
    {
        SAVEWARN("can't build the save: the Lua state could not be serialised");
        return false;
    }
    if (lua_len > INT32_MAX)
    {
        SAVEWARN("can't build the save: the Lua state is too large");
        free(lua_data);
        return false;
    }
    enum SaveResult result = Build(&game, &intralvl, conf_baseline, lua_data, (uint32_t)lua_len, centry, &out, &err);
    free(lua_data);
    if (result != SVR_Ok)
    {
        SAVEWARN("can't build the save: %s", err.message);
        return false;
    }
    return savefile::WriteFile(filesystem, fname, out.data, out.len);
}

/******************************************************************************/
namespace {

/** One unpacked chunk of a save, and whether the file had it. */
struct RawChunk {
    savebytes::MallocBytes data;
    uint32_t len = 0;
    uint32_t flags = 0;     /* the chunk's flags in the file */
    bool present = false;
};

struct RawChunks {
    RawChunk meta, schema, nams, conf, game_chunk, ilvl, lua, world;
    uint16_t minor = 0;     /* the file's schema revision */
};

RawChunk *chunk_for(RawChunks &chunks, uint32_t id)
{
    switch (id)
    {
    case SCID_Meta:   return &chunks.meta;
    case SCID_Schema: return &chunks.schema;
    case SCID_Names:  return &chunks.nams;
    case SCID_Config: return &chunks.conf;
    case SCID_Game:   return &chunks.game_chunk;
    case SCID_Level:  return &chunks.ilvl;
    case SCID_Lua:    return &chunks.lua;
    case SCID_World:  return &chunks.world;
    default:          return nullptr;   /* a chunk from a newer build that isn't required: skipped */
    }
}

/* The large Zstd GAME chunk has no schema dependency. Start it while the
 * main thread unpacks the smaller records. Publish in file order and join
 * even on a refused save. The shared input buffer is immutable. */
struct GameUnpack {
    SaveChunk chunk{};
    SaveError error{};
    uint8_t *bytes = nullptr;
    uint32_t size = 0;
    SaveResult result = SVR_Ok;
    SDL_Thread *worker = nullptr;
    static int SDLCALL run(void *opaque) {
        auto *job = static_cast<GameUnpack *>(opaque);
        job->result = save_chunk_unpack(&job->chunk, &job->bytes, &job->size, &job->error);
        return 0;
    }
    void start(SaveReader scan) {
        const char *v = getenv("KFX_PARALLEL_LOAD");
        if (!v || !atoi(v)) return;
        SaveError ignored{};
        while (save_reader_next(&scan, &chunk, &ignored) == SVR_Ok) {
            if (chunk.id != SCID_Game) continue;
            if ((chunk.flags & SCF_Zstd) && !(chunk.flags & SCF_Ksc) && chunk.raw_len >= (1u << 20))
                worker = SDL_CreateThread(run, "save-unpack", this);
            break;
        }
    }
    void finish() {
        if (worker) SDL_WaitThread(worker, nullptr);
        worker = nullptr;
    }
    ~GameUnpack() { finish(); free(bytes); }
};

enum SaveResult read_raw_chunks(const uint8_t *filebuf, uint32_t filelen, RawChunks &chunks, SaveError *err)
{
    SaveReader reader;
    enum SaveResult result = save_reader_open(&reader, filebuf, filelen, err);
    if (result != SVR_Ok)
        return result;
    chunks.minor = reader.minor;
    GameUnpack job;
    job.start(reader);
    SaveChunk chunk;
    while ((result = save_reader_next(&reader, &chunk, err)) == SVR_Ok)
    {
        RawChunk *dst = chunk_for(chunks, chunk.id);
        if (dst == nullptr)
            continue;
        uint8_t *raw = nullptr;
        /* a KSC chunk (KFX_SAVE_CODEC=ksc) is decoded with the schema, which a writer puts before it */
        if (job.worker && chunk.id == SCID_Game && chunk.body == job.chunk.body) {
            job.finish();
            if (job.result != SVR_Ok) {
                if (err) *err = job.error;
                return job.result;
            }
            raw = job.bytes;
            job.bytes = nullptr;
            dst->len = job.size;
        } else {
            result = save_chunk_unpack_schema(&chunk, chunks.schema.present ? chunks.schema.data.get() : nullptr,
                chunks.schema.len, &raw, &dst->len, err);
        }
        dst->data.reset(raw);
        if (result != SVR_Ok)
            return result;
        dst->flags = chunk.flags;
        dst->present = true;
    }
    return (result == SVR_NotFound) ? SVR_Ok : result;   /* SVR_NotFound from save_reader_next is a clean end of file */
}

int reader_read_at(void *context, uint32_t offset, void *dst, uint32_t len)
{
    return static_cast<IFileReader *>(context)->ReadAt(offset, dst, len) ? 0 : -1;
}

} // namespace

enum SaveResult Inspect(IFileSystem &filesystem, const char *fname, CatalogueEntry *centry, int *title_ok, SaveError *err)
{
    *title_ok = 0;
    std::unique_ptr<IFileReader> reader = filesystem.OpenReader(fname);
    if (!reader)
        return save_fail(err, SVR_NotFound, "can't open \"%s\"", fname);
    return save_inspect_game(reader_read_at, reader.get(), reader->Size(), &save_desc_CatalogueEntry, centry,
        title_ok, err);
}

enum SaveResult Verify(IFileSystem &filesystem, const char *fname, SaveError *err)
{
    std::unique_ptr<Game, savebytes::FreeDeleter> game_state(static_cast<Game *>(calloc(1, sizeof(Game))));
    std::unique_ptr<IntralevelData, savebytes::FreeDeleter> ilvl(static_cast<IntralevelData *>(calloc(1, sizeof(IntralevelData))));
    if (!game_state || !ilvl)
        return save_fail(err, SVR_NoMemory, "out of memory");
    CatalogueEntry centry;
    ReadResult read_result;
    enum SaveResult result = Read(filesystem, fname, &centry, game_state.get(), ilvl.get(), &read_result, err);
    FreeReadResult(&read_result);
    return result;
}

enum SaveResult Read(IFileSystem &filesystem, const char *fname, CatalogueEntry *centry, Game *game_state, IntralevelData *ilvl,
    ReadResult *out, SaveError *err, bool parallel_clear)
{
    memset(out, 0, sizeof(*out));
    std::vector<uint8_t> filebuf;
    enum SaveResult result = savefile::ReadFile(filesystem, fname, filebuf, err);
    if (result != SVR_Ok)
        return result;
    RawChunks chunks;
    const int64_t read_t0 = get_time_tick_ns();
    result = read_raw_chunks(filebuf.data(), (uint32_t)filebuf.size(), chunks, err);
    if (result != SVR_Ok)
        return result;
    SAVELOG("read \"%s\": %u bytes, chunks unpacked in %.1f ms (GAME %s)", fname, (unsigned)filebuf.size(),
        (double)(get_time_tick_ns() - read_t0) / 1e6,
        (chunks.game_chunk.flags & SCF_Ksc) ? "ksc" : (chunks.game_chunk.flags & SCF_Zstd) ? "zstd" : (chunks.game_chunk.flags & SCF_Zlib) ? "zlib" : "raw");
    if (!chunks.meta.present || !chunks.schema.present || !chunks.game_chunk.present || !chunks.ilvl.present)
        return save_fail(err, SVR_Damaged, "the save is missing a required chunk");

    SaveFileSchemaOwner file_schema;
    result = save_schema_decode(chunks.schema.data.get(), chunks.schema.len, &file_schema, err);
    if (result != SVR_Ok)
        return result;
    {
        SaveDecoderOwner decoder;
        save_decoder_init(&decoder, &file_schema, SVM_Save);
        uint32_t used;
        memset(centry, 0, sizeof(*centry));
        /* conf is SVF_RUNTIME and must also be zero before decoding. The
         * file verifier can run off-thread and always uses the serial path. */
        if (parallel_clear)
        {
            constexpr size_t block = 2u << 20;
            kfx_parallel_for((sizeof(Game) + block - 1) / block, 1,
                [](uint32_t first, uint32_t last, uint32_t, void *dst) {
                    const size_t start = first * block, end = last * block;
                    memset(static_cast<uint8_t *>(dst) + start, 0, (end < sizeof(Game) ? end : sizeof(Game)) - start);
                }, game_state);
        } else {
            // cppcheck-suppress memsetClassFloat
            memset(game_state, 0, sizeof(*game_state));
        }
        memset(ilvl, 0, sizeof(*ilvl));
        save_decoder_set_chunk_flags(&decoder, chunks.meta.flags);
        result = save_decode_record(&decoder, &save_desc_CatalogueEntry, chunks.meta.data.get(), chunks.meta.len, &used, centry, err);
        if (result == SVR_Ok)
        {
            save_decoder_set_chunk_flags(&decoder, chunks.game_chunk.flags);
            const int64_t dt0 = get_time_tick_ns();
            result = save_decode_record(&decoder, &save_desc_Game, chunks.game_chunk.data.get(), chunks.game_chunk.len, &used, game_state, err);
            SAVELOG("GAME record read in %.1f ms", (double)(get_time_tick_ns() - dt0) / 1e6);
            if ((result == SVR_Ok) && (getenv("KFX_SAVE_DECCHECK") != nullptr))
            {
                /* test switch: the GAME record read again field by field into another copy, compared byte for byte */
                Game *walk = static_cast<Game *>(calloc(1, sizeof(Game)));
                SaveDecoderOwner d2;
                save_decoder_init(&d2, &file_schema, SVM_Save);
                save_decoder_set_chunk_flags(&d2, chunks.game_chunk.flags);
                uint32_t used2 = 0;
                SaveError e2;
                const bool same = (walk != nullptr) &&
                    (save_decode_record_walk(&d2, &save_desc_Game, chunks.game_chunk.data.get(), chunks.game_chunk.len, &used2, walk, &e2) == SVR_Ok) &&
                    (used2 == used) && (memcmp(walk, game_state, sizeof(Game)) == 0);
                SAVELOG("decode check: GAME record %s", same ? "identical to the field walk" : "DIFFERENT");
                free(walk);
            }
        }
        if (result == SVR_Ok)
        {
            save_decoder_set_chunk_flags(&decoder, chunks.ilvl.flags);
            result = save_decode_record(&decoder, &save_desc_IntralevelData, chunks.ilvl.data.get(), chunks.ilvl.len, &used, ilvl, err);
        }
        if (result == SVR_Ok)
        {
            SaveLoadCtx context = { game_state, &decoder, chunks.minor };
            result = save_migrations_run(&context, "Game", err);
            context.state = ilvl;
            if (result == SVR_Ok)
                result = save_migrations_run(&context, "IntralevelData", err);
        }
    }
    if (result == SVR_Ok)
    {
        /* Hand the raw NAMS/CONF/LUA bytes to the caller: applying them needs
           config-loading side effects only the load knows how to sequence. */
        out->nams_data = chunks.nams.data.release(); out->nams_len = chunks.nams.len;
        out->conf_data = chunks.conf.data.release(); out->conf_len = chunks.conf.len;
        out->lua_data = reinterpret_cast<char *>(chunks.lua.data.release()); out->lua_len = chunks.lua.len;
        out->world_data = chunks.world.data.release(); out->world_len = chunks.world.len;
    }
    return result;
}

void FreeReadResult(ReadResult *out)
{
    free(out->nams_data);
    free(out->conf_data);
    free(out->lua_data);
    free(out->world_data);
    memset(out, 0, sizeof(*out));
}

/******************************************************************************/

enum SaveCheckResult Classify(enum SaveResult result)
{
    switch (result)
    {
    case SVR_Ok:
        return SvChk_Loadable;
    case SVR_TooNew:
    case SVR_TooOld:
    case SVR_Unsupported:
        return SvChk_Incompatible;
    default:
        return SvChk_Damaged;
    }
}

static void set_detail(char *detail, size_t detail_len, const char *text)
{
    if ((detail != nullptr) && (detail_len > 0))
        snprintf(detail, detail_len, "%s", text);
}

bool ReadLegacyTitle(IFileSystem &filesystem, const char *fname, CatalogueEntry *centry)
{
    std::unique_ptr<IFileReader> reader = filesystem.OpenReader(fname);
    FileChunkHeader header;
    if (!reader || !reader->ReadAt(0, &header, sizeof(header)))
        return false;
    clear_flag(centry->flags, CEF_InUse);
    if ((header.id == SGC_InfoBlock) && (header.len == sizeof(CatalogueEntry)) && reader->ReadAt(sizeof(header), centry, sizeof(CatalogueEntry)))
        set_flag(centry->flags, CEF_InUse);
    centry->textname[SAVE_TEXTNAME_LEN-1] = '\0';
    centry->campaign_name[LINEMSG_SIZE-1] = '\0';
    centry->campaign_fname[DISKPATH_SIZE-1] = '\0';
    centry->player_name[PLAYER_NAME_LENGTH-1] = '\0';
    return ((centry->flags & CEF_InUse) != 0);
}

enum SaveCheckResult CheckFile(IFileSystem &filesystem, const char *fname, CatalogueEntry *centry, int *title_ok,
    char *detail, size_t detail_len)
{
    *title_ok = 0;
    set_detail(detail, detail_len, "");
    std::unique_ptr<IFileReader> reader = filesystem.OpenReader(fname);
    if (!reader)
    {
        set_detail(detail, detail_len, "no such file");
        return SvChk_Missing;
    }
    char magic[SAVE_MAGIC_SIZE];
    bool is_kfxs = reader->ReadAt(0, magic, sizeof(magic)) && save_magic_matches(magic, sizeof(magic));
    reader.reset();
    if (!is_kfxs)
    {
        // Written before the KFXS container. It is listed by the title it carries, if it has one, but can't be loaded.
        if ((centry != nullptr) && ReadLegacyTitle(filesystem, fname, centry))
            *title_ok = 1;
        set_detail(detail, detail_len, "made before the save format changed");
        return SvChk_Incompatible;
    }
    SaveError err;
    CatalogueEntry unused_title;
    if (centry == nullptr)
    {
        memset(&unused_title, 0, sizeof(unused_title));
        centry = &unused_title;
    }
    enum SaveResult result = Inspect(filesystem, fname, centry, title_ok, &err);
    if (*title_ok)
        centry->textname[SAVE_TEXTNAME_LEN-1] = '\0';
    if (result != SVR_Ok)
        set_detail(detail, detail_len, err.message);
    return Classify(result);
}

enum SaveCheckResult CheckWorld(IFileSystem &filesystem, const char *fname, char *detail, size_t detail_len)
{
    set_detail(detail, detail_len, "");
    std::vector<uint8_t> filebuf;
    SaveError err;
    enum SaveResult result = savefile::ReadFile(filesystem, fname, filebuf, &err);
    if (result != SVR_Ok)
    {
        set_detail(detail, detail_len, err.message);
        return Classify(result);
    }
    SaveReader reader;
    result = save_reader_open(&reader, filebuf.data(), (uint32_t)filebuf.size(), &err);
    SaveChunk chunk;
    while ((result == SVR_Ok) && ((result = save_reader_next(&reader, &chunk, &err)) == SVR_Ok))
    {
        if (chunk.id != SCID_World)
            continue;
        uint8_t *raw = nullptr;
        uint32_t raw_len = 0;
        result = save_chunk_unpack(&chunk, &raw, &raw_len, &err);
        savebytes::MallocBytes owned(raw);
        if (result != SVR_Ok)
            break;
        char why[200];
        const enum WorldBlobCheck world = world_blob_check(raw, raw_len, why, sizeof(why));
        if (world == WBC_Ok)
            return SvChk_Loadable;
        set_detail(detail, detail_len, why);
        return (world == WBC_Incompatible) ? SvChk_Incompatible : SvChk_Damaged;
    }
    if (result == SVR_NotFound)
        return SvChk_Loadable; /* no world in it */
    set_detail(detail, detail_len, err.message);
    return Classify(result);
}

int SlotFromFilename(const char *fname)
{
    if (strncasecmp(fname, "fx1g", 4) != 0)
        return -1;
    const char *text = fname + 4;
    if ((*text < '0') || (*text > '9'))
        return -1;
    long index = atol(text);
    while ((*text >= '0') && (*text <= '9'))
        text++;
    if (strcasecmp(text, ".sav") != 0)
        return -1;
    if ((index < 0) || (index >= SAVE_SLOTS_LIMIT))
        return -1;
    return (int)index;
}

} // namespace savegame
