/******************************************************************************/
/** @file SaveManager.cpp
 *     The save manager: savegame slots (save, load, check) and the C entry points of everything it does.
 */
/******************************************************************************/
#include "pre_inc.h"
#include <chrono>
#include <string>
#include "game_saves.h"
#include "kernel_memtracker.h"

#include "globals.h"
#include "bflib_basics.h"
#include "bflib_dernc.h"

#include "config.h"
#include "config_campaigns.h"
#include "config_settings.h"
#include "dungeon_stats.h"
#include "config_creature.h"
#include "config_crtrmodel.h"
#include "config_compp.h"
#include "sound_manager.h"
#include "custom_sprites.h"
#include "front_simple.h"
#include "frontend.h"
#include "frontmenu_ingame_tabs.h"
#include "front_landview.h"
#include "front_highscore.h"
#include "front_lvlstats.h"
#include "front_network.h"
#include "lens_api.h"
#include "local_camera.h"
#include "gui_soundmsgs.h"
#include "game_legacy.h"
#include "thing_list.h"
#include "game_merge.h"
#include "frontmenu_ingame_map.h"
#include "gui_boxmenu.h"
#include "net_exchange_gameplay.h"
#include "packets.h"
#include "player_data.h"
#include "roomspace.h"
#include "config_keeperfx.h"
#include "keeperfx.hpp"
#include "api.h"
#include "lvl_filesdk1.h"
#include "lua_base.h"
#include "lua_triggers.h"
#include "moonphase.h"
#include "ariadne_update.h"
#include "replay.h"
#include "world_pages.h"
#include "user_prefs.h"
#include "light_data.h"
#include "net_state.h"
#include "player_utils.h"
#include "thing_objects.h"
#include "map_ceiling.h"
#include "map_columns.h"
#include "map_data.h"
#include "thing_creature.h"
#include "kfx/platform/IPlatform.h"
#include "world_stream.h"
#include "kfx/LocalPerformance.h"
#include "world_undead.h"
#include "world_rules.h"
#include "bflib_datetm.h"
#include "kfx_jobs.h"
#include "kfx/platform/SaveTrace.h"
#include "post_inc.h"

#include <cstdlib>
#include <cstring>

#include <algorithm>
#include <memory>
#include <new>
#include <string>

#include <SDL3/SDL.h>

#include "kfx/save/SaveManager_Internal.h"
#include "kfx/save/core/save_bytes.h"
#include "kfx/save/core/save_game_probe.h"
#include "kfx/save/core/save_config_overlay.h"
#include "kfx/save/core/save_names.h"
#include "kfx/save/core/schema/save_tables_decl.h"

namespace {

IFileSystem &Fs() { return *GetPlatform()->GetFileSystem(); }

void set_detail(char *detail, size_t detail_len, const char *text)
{
    if ((detail != nullptr) && (detail_len > 0))
        snprintf(detail, detail_len, "%s", text);
}

} // namespace

/******************************************************************************/

/******************************************************************************/
/* A save written on its own thread. Building a savegame of an endless world takes most of a second (2026-11-13: the
 * 124 MB game record 0.5 s to encode and 0.27 s to pack), and the dawn autosave held every player's game up for it.
 * The main thread now only makes what the save is made of - a copy of the game and the level data, the Lua state, the
 * endless world's blob, the slot's entry - and a thread builds the file from those and writes it.
 * The thread reads nothing of the running game: only what is in this struct, the save tables (constants), the
 * config baseline (the main thread leaves it alone while a save is being written: take_conf_baseline waits) and,
 * for a thing's union, the object config (read only). It writes no log line; what it found is logged when the main
 * thread takes the result. */
namespace {

struct BackgroundSave {
    bool cache_record = false;
    SDL_Thread *thread = nullptr;
    SDL_Semaphore *terrain = nullptr;
    bool pending = false; // main thread only
    SDL_AtomicInt finished = {0};
    /* what the save is made of (the thread only reads these) */
    Game *game_copy = nullptr;
    IntralevelData *ilvl_copy = nullptr;
    const Configs *baseline = nullptr;
    char *lua_data = nullptr;
    uint32_t lua_len = 0;
    unsigned char *world_data = nullptr;
    uint32_t world_len = 0;
    WorldSaveScratch scratch{};
    unsigned char *world_check = nullptr;
    uint32_t check_len = 0;
    bool has_world = false;
    TbBool deferred = false;
    bool retain = false;
    int mode = 0;
    CatalogueEntry centry = {};
    IFileSystem *filesystem = nullptr;
    std::string fname;
    int slot = -1;
    /* what came of it (written by the thread before it sets finished) */
    bool ok = false;
    char error[400] = "";
    uint32_t file_len = 0;
    int64_t held_ns = 0, copy_ns = 0, world_ns = 0, build_ns = 0, write_ns = 0;
    /* a finished save's result, until it is taken */
    enum SaveBackgroundState result = SBg_None;
} background_save;

// Only the main thread can start a new save, after joining the previous worker.
Game *retained_game = nullptr;
#ifdef ENDLESS_WIN_WRITE_WATCH
// Main-thread only. A partial mirror is private until the first capture.
Game *idle_mirror = nullptr;
size_t idle_bytes = 0;
bool idle_allowed = false;
#endif
int64_t last_terrain_ns = 0;
static void release_terrain_wait(BackgroundSave &save)
{
    if (save.pending)
    {
        save.pending = false;
        SDL_SignalSemaphore(save.terrain);
    }
}
// Owned by one background writer at a time. No main-thread access before join.
SaveBufferOwner retained_record;
std::unique_ptr<SaveRecordIndex> record_index;
std::unique_ptr<SaveFrameCache> frame_cache;
uint8_t record_changes[(sizeof(Game) + 4095) / 4096];
/* The cold range uses OS-aligned pages. The input mirror uses offsets
 * relative to Game. A partial intersection always takes the normal scan. */
struct ColdRange {
    size_t begin, end;
    const unsigned char *written;
};
static bool cold_lease;
static bool cold_dense;
// One byte per page. Untouched pages equal the same hot zero page, even on
// later saves. Avoid faulting in the mirror just to compare two zero pages.
uint8_t snapshot_used[(sizeof(Game) + 4095) / 4096] = {};
#ifdef ENDLESS_RUST_SNAPSHOT
extern "C" size_t ek_snapshot_pages(unsigned char *dst, const unsigned char *src, size_t n, unsigned char *used);
#endif

/* The copy of the game, a block a job. */
constexpr size_t COPY_BLOCK = 2u << 20;
constexpr size_t MIN_COPY_BLOCK = 256u << 10;
constexpr size_t MAX_COPY_TASKS = (sizeof(Game) + MIN_COPY_BLOCK - 1) / MIN_COPY_BLOCK;
struct CopySample {
    int64_t enter, leave;
    uint32_t thread, bytes;
};
struct CopyBlocks {
    uint8_t *dst;
    const uint8_t *src;
    size_t len;
    bool zeroed = false;
    int mode = 0;
    size_t *changed = nullptr;
    uint8_t *record_changes = nullptr;
    ColdRange cold = {};
    size_t grain = COPY_BLOCK;
    CopySample *samples = nullptr;
    int64_t enqueued = 0, joined = 0;
};

void copy_blocks_job(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    const CopyBlocks *blocks = static_cast<const CopyBlocks *>(args);
    const size_t from = static_cast<size_t>(start) * blocks->grain;
    const size_t to = std::min(static_cast<size_t>(end) * blocks->grain, blocks->len);
    if (from >= to)
        return;
    if (blocks->mode)
    {
        CopySample *sample = blocks->samples ? &blocks->samples[start] : nullptr;
        if (sample) sample->enter = get_time_tick_ns();
        size_t changed = 0;
#ifdef ENDLESS_RUST_SNAPSHOT
        if (blocks->mode == 2)
            changed = ek_snapshot_pages(blocks->dst + from, blocks->src + from, to - from, snapshot_used + from / 4096);
        else
#endif
        for (size_t at = from; at < to; at += 4096)
        {
            const size_t n = std::min<size_t>(4096, to - at);
            const ColdRange &cold = blocks->cold;
            if (cold.written && at >= cold.begin && at + n <= cold.end &&
                !cold.written[(at - cold.begin) / 4096] &&
                !cold.written[(at + n - 1 - cold.begin) / 4096])
                continue;
            static const uint8_t zero[4096] = {};
            uint8_t& used = snapshot_used[at / 4096];
            if (memcmp(blocks->src + at, used ? blocks->dst + at : zero, n) != 0)
            {
                used = 1;
                if (blocks->record_changes) blocks->record_changes[at / 4096] = 1;
                memcpy(blocks->dst + at, blocks->src + at, n);
                changed += n;
            }
        }
        blocks->changed[start] = changed;
        if (sample)
        {
            sample->thread = thread;
            sample->bytes = static_cast<uint32_t>(to - from);
            sample->leave = get_time_tick_ns();
        }
        return;
    }
    if (!blocks->zeroed)
    {
        memcpy(blocks->dst + from, blocks->src + from, to - from);
        return;
    }
    /* A new snapshot starts as demand-zero memory. Leave empty pages
     * untouched. Loading into the live game still copies zeros too. */
    static const uint8_t zero[4096] = {};
    for (size_t at = from; at < to; at += sizeof(zero))
    {
        const size_t n = std::min(sizeof(zero), to - at);
        if (memcmp(blocks->src + at, zero, n) != 0)
            memcpy(blocks->dst + at, blocks->src + at, n);
    }
}

static void copy_snapshot(CopyBlocks &blocks)
{
    if (blocks.samples) blocks.enqueued = get_time_tick_ns();
    kfx_parallel_for(static_cast<uint32_t>((blocks.len + blocks.grain - 1) / blocks.grain), 1, copy_blocks_job, &blocks);
    if (blocks.samples) blocks.joined = get_time_tick_ns();
}

static void report_copy(const CopyBlocks &blocks)
{
    if (!blocks.samples || !blocks.joined) return;
    int64_t first = blocks.joined, last = 0, latest = 0, longest = 0, work = 0;
    uint32_t tasks = 0, slow_thread = 0, bytes = 0;
    for (size_t i = 0; i < (blocks.len + blocks.grain - 1) / blocks.grain; ++i)
    {
        const CopySample& s = blocks.samples[i];
        if (!s.leave) continue;
        ++tasks;
        bytes += s.bytes;
        first = std::min(first, s.enter);
        latest = std::max(latest, s.enter);
        if (s.leave > last) { last = s.leave; slow_thread = s.thread; }
        work += s.leave - s.enter;
        longest = std::max(longest, s.leave - s.enter);
    }
    if (tasks)
        SAVELOG("CopyJobs %u %u %u %lld %lld %lld %lld %lld %lld %u", (unsigned)blocks.grain, tasks, bytes,
            (long long)(first - blocks.enqueued), (long long)(latest - blocks.enqueued),
            (long long)(last - blocks.enqueued), (long long)(blocks.joined - last),
            (long long)longest, (long long)work, slow_thread);
}

/* Keep the active prefix and every other game field writable. A page
 * written in the tail joins the comparison set until the mirror is dropped.
 * This avoids trapping again on the next turn of every subsequent save. */
static void hybrid_copy(CopyBlocks &blocks, bool reused, bool trace, bool grouped)
{
    constexpr size_t page = 4096;
    constexpr size_t prefix = 1024;
    static unsigned char written[sizeof(Game) / page];
    const uintptr_t base = reinterpret_cast<uintptr_t>(blocks.src);
    const size_t first = offsetof(Game, cctrl_data) + prefix * sizeof(game.cctrl_data[0]);
    const size_t last = offsetof(Game, cctrl_data) + sizeof(game.cctrl_data);
    const size_t begin = first + (page - (base + first) % page) % page;
    const size_t end = last - (base + last) % page;
    const size_t pages = end > begin ? (end - begin) / page : 0;
    if (!reused)
    {
        kernel_save_watch_end();
        cold_lease = cold_dense = false;
    }
    const bool tracked = cold_lease && kernel_save_watch_read(written, pages);
    size_t touched = 0;
    if (tracked)
    {
        touched = std::count(written, written + pages, 1);
        if (touched > pages / 4)
        {
            kernel_save_watch_end();
            cold_lease = false;
            cold_dense = true;
        }
        else
            blocks.cold = {begin, end, written};
    }
    copy_snapshot(blocks);
    if (!tracked && !cold_dense && pages)
        cold_lease = kernel_save_watch_begin(reinterpret_cast<uint8_t *>(&game) + begin, pages * page);
    kernel_save_watch_group(grouped);
    if (trace)
        SAVELOG("HybridPages %d %u %u %d", (int)cold_lease, (unsigned)pages, (unsigned)touched, (int)(blocks.cold.written != nullptr));
}

/* The tracker works on OS pages fully inside the global game. Always copy the
 * two partial edges, including transitions back to zero. Never arm the mirror. */
static bool refresh_watched(CopyBlocks &blocks, bool reused, bool trace)
{
    constexpr size_t page = 4096;
    static unsigned char dirty[sizeof(Game) / page];
    const size_t begin = (page - (reinterpret_cast<uintptr_t>(blocks.src) % page)) % page;
    const size_t pages = (sizeof(Game) - begin) / page;
    const size_t end = begin + pages * page;
    const bool tracked = reused && kernel_save_watch_read(dirty, pages);
    if (!tracked)
        return false;
    memcpy(blocks.dst, blocks.src, begin);
    memcpy(blocks.dst + end, blocks.src + end, blocks.len - end);
    size_t bytes = begin + blocks.len - end;
    for (size_t i = 0; i < pages;)
    {
        if (!dirty[i]) { ++i; continue; }
        const size_t start = i++;
        while (i < pages && dirty[i]) ++i;
        const size_t offset = begin + start * page;
        const size_t len = (i - start) * page;
        memcpy(blocks.dst + offset, blocks.src + offset, len);
        bytes += len;
    }
    // A later full scan must compare against every page of this mirror.
    memset(snapshot_used, 1, sizeof(snapshot_used));
    blocks.changed[0] = bytes;
    if (trace)
        SAVELOG("WatchCopy %u %u", (unsigned)pages, (unsigned)bytes);
    return true;
}

void background_save_free(BackgroundSave &save)
{
    if (save.retain && save.game_copy && save.ok)
        retained_game = save.game_copy;
    else
        kernel_zero_pages_free(save.game_copy, sizeof(Game));
    free(save.ilvl_copy);
    free(save.lua_data);
    free(save.world_data);
    world_release_capture(&save.scratch);
    free(save.world_check);
    save.world_check = nullptr;
    save.game_copy = nullptr;
    save.ilvl_copy = nullptr;
    save.lua_data = nullptr;
    save.world_data = nullptr;
}

int background_save_thread(void *)
{
    BackgroundSave &save = background_save;
    /* (below the game's own thread: on a machine with one core free it works while the game waits for its next turn) */
    const bool lowered = SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    const bool trace = getenv("KFX_SAVE_TRACE") != nullptr;
    const int64_t entered = trace ? get_time_tick_ns() : 0;
    // A skipped draw, background window or renderer change cannot block
    // a save indefinitely. Joining also releases the worker immediately.
    if (save.terrain)
    {
        const bool signalled = SDL_WaitSemaphoreTimeout(save.terrain, 25);
        if (trace) SAVELOG("TerrainWake %d %lld", (int)signalled, (long long)(get_time_tick_ns() - entered));
    }
    const char *delay = getenv("KFX_SAVE_STAGGER_MS");
    const long ms = delay ? strtol(delay, nullptr, 10) : 0;
    if (ms > 0 && ms <= 100)
        SDL_Delay(static_cast<uint32_t>(ms));
    const uint64_t cycles = trace ? kfx_thread_cycles() : 0;
    const uint32_t faults = trace ? kfx_process_faults() : 0;
    const int64_t t0 = get_time_tick_ns();
    SaveBufferOwner out;
    SaveError err;
    bool ok = true;
    if (save.deferred)
    {
        unsigned char *packed = nullptr;
        uint32_t size = 0;
        ok = world_finish_capture(&save.scratch, save.world_data, save.world_len)
            && world_pack_capture(save.world_data, save.world_len, &packed, &size);
        if (save.scratch.mode == 2 && save.scratch.cap && ok)
            save.scratch.data = save.world_data;
        else
            free(save.world_data);
        save.world_data = packed;
        save.world_len = size;
        if (!ok)
            snprintf(save.error, sizeof(save.error), "world snapshot compression failed");
        else if (save.world_check)
        {
            ok = size == save.check_len && !memcmp(packed, save.world_check, size);
            if (!ok)
                snprintf(save.error, sizeof(save.error), "immutable world DIFFERENT");
            else
                SAVELOG("immutable world identical");
        }
    }
    /* (the copy is not the running game, so Build leaves the endless world out: its blob, made with the copy, follows) */
    const bool use_cache = save.cache_record;
    if (ok && savegame::Build(save.game_copy, save.ilvl_copy, save.baseline, save.lua_data, save.lua_len, &save.centry, &out,
        &err, use_cache ? &retained_record : nullptr, use_cache ? record_index.get() : nullptr) != SVR_Ok)
    {
        snprintf(save.error, sizeof(save.error), "can't build the save: %s", err.message);
        ok = false;
    }
    if (ok && save.has_world && (save_chunk_add(&out, SCID_World, 0, save.world_data, save.world_len, false) != 0))
    {
        snprintf(save.error, sizeof(save.error), "can't build the save: out of memory");
        ok = false;
    }
    /* The container owns its bytes now, even if writing or polling stalls. */
    save.ok = ok;
    background_save_free(save);
    const int64_t t1 = get_time_tick_ns();
    if (ok && (save.filesystem->WriteAll(save.fname.c_str(), out.data, out.len) != FsStatus::Ok))
    {
        snprintf(save.error, sizeof(save.error), "the file could not be written");
        ok = false;
    }
    save.build_ns = t1 - t0;
    save.write_ns = get_time_tick_ns() - t1;
    if (trace)
        SAVELOG("BenchWorker %lld %lld %lld %lld %llu %u %d", (long long)entered, (long long)t0,
            (long long)t1, (long long)(t1 + save.write_ns), (unsigned long long)(kfx_thread_cycles() - cycles),
            (unsigned)(kfx_process_faults() - faults), (int)lowered);
    save.file_len = out.len;
    save.ok = ok;
    SDL_SetAtomicInt(&save.finished, 1);
    return 0;
}

} // namespace

bool SaveManager::SaveInBackground(int slot)
{
    BackgroundSave &save = background_save;
    if (save.thread != nullptr)
    {
        if (!SDL_GetAtomicInt(&save.finished))
            return false; /* the last one is still being written */
        BackgroundWait();
    }
    if (!EnsureSlot(slot))
        return false;
    const int64_t t0 = get_time_tick_ns();
    const bool trace = getenv("KFX_SAVE_TRACE") != nullptr;
    const uint32_t faults = trace ? kfx_process_faults() : 0;
    const uint64_t cycles = trace ? kfx_thread_cycles() : 0;
    /* In the order a save made here takes them: the lights, the Lua state, the game, the endless world. */
    light_export_system_state(&game.lightst);
    size_t lua_len = 0;
    save.lua_data = lua_get_serialised_data(&lua_len);
    const bool defaults = kfx_local_performance() && world_mode_active() && !network_is_active();
    const char *requested = kfx_perf_option("KFX_SAVE_INCREMENTAL", "1", defaults);
    save.mode = requested && atoi(requested) > 0 ? 1 : 0;
#ifdef ENDLESS_RUST_SNAPSHOT
    if (requested && atoi(requested) == 2)
        save.mode = 2;
#endif
    save.retain = save.mode != 0;
    const bool local = save.mode == 1 && !network_is_active();
    save.ok = false;
    save.deferred = false;
#ifdef ENDLESS_WIN_WRITE_WATCH
    size_t mirror_limit = sizeof(Game);
    if (idle_mirror)
    {
        if (local && !retained_game)
        {
            retained_game = idle_mirror;
            mirror_limit = idle_bytes;
            if (trace) SAVELOG("IdleUse %u %u", (unsigned)idle_bytes, (unsigned)sizeof(Game));
        }
        else
            kernel_zero_pages_free(idle_mirror, sizeof(Game));
        idle_mirror = nullptr;
        idle_bytes = 0;
    }
#endif
    const bool reused = save.retain && retained_game;
    save.game_copy = reused ? retained_game : static_cast<Game *>(kernel_zero_pages_alloc(sizeof(Game)));
    if (reused)
        retained_game = nullptr;
    else if (save.retain)
        memset(snapshot_used, 0, sizeof(snapshot_used));
    save.ilvl_copy = static_cast<IntralevelData *>(malloc(sizeof(IntralevelData)));
    if ((save.lua_data == nullptr) || (lua_len > INT32_MAX) || (save.game_copy == nullptr) || (save.ilvl_copy == nullptr))
    {
        background_save_free(save); /* (no memory for the copy, or no Lua state: a save made here says why) */
        return false;
    }
    const int64_t t1 = get_time_tick_ns();
    /* (the game is 138 MB: copied in blocks on the job threads, a third of the time one thread takes) */
    size_t changed[MAX_COPY_TASKS] = {};
    CopyBlocks blocks = { reinterpret_cast<uint8_t *>(save.game_copy), reinterpret_cast<const uint8_t *>(&game),
        sizeof(Game), true, save.mode, changed };
    const char *watch = getenv("KFX_SAVE_WATCH");
    static CopySample samples[MAX_COPY_TASKS]; // single producer, joined before reuse
    const char *grain = local ? kfx_perf_option("KFX_SAVE_JOB_KIB", "512", defaults) : nullptr;
    if (grain && (!strcmp(grain, "256") || !strcmp(grain, "512")))
        blocks.grain = static_cast<size_t>(atoi(grain)) << 10;
    if (local && trace)
    {
        memset(samples, 0, sizeof(samples));
        blocks.samples = samples;
    }
    const bool grouped = local && watch && atoi(watch) == 3;
    const bool hybrid = grouped || (local && watch && atoi(watch) == 2);
    const bool watching = local && watch && atoi(watch) == 1;
    const char *spans = kfx_perf_option("KFX_SAVE_SPANS", "1", defaults);
    const char *cache = kfx_perf_option("KFX_SAVE_RECORD_CACHE", "1", defaults);
    save.cache_record = cache && atoi(cache) > 0;
    if (local && !watching && spans && atoi(spans) == 1 && save.cache_record)
    {
        if (!record_index) record_index.reset(new (std::nothrow) SaveRecordIndex{});
        if (record_index)
        {
            if (!reused) record_index->count = 0;
            memset(record_changes, 0, sizeof(record_changes));
            blocks.record_changes = record_changes;
            record_index->changed = record_changes;
            record_index->local_defaults = defaults;
        }
    }
    else
        record_index.reset();
    // The synchronous reference writes one Zstd frame. Whole-file checks
    // need that layout too. ENCCHECK covers the independent frames.
    const char *compare = getenv("KFX_SAVE_BGCHECK");
    const bool same_file = compare && atoi(compare) > 0;
    const char *frames = record_index ? kfx_perf_option("KFX_SAVE_FRAMES", "1024", defaults && !same_file) : nullptr;
    if (frames && (!strcmp(frames, "256") || !strcmp(frames, "1024")) && save_codec_choice() == SCC_Zstd)
    {
        if (!frame_cache) frame_cache.reset(new (std::nothrow) SaveFrameCache);
        if (frame_cache)
            frame_cache->target = static_cast<uint32_t>(atoi(frames)) << 10;
    }
    else
        frame_cache.reset();
    if (record_index) record_index->frames = frame_cache.get();
    if (!hybrid && cold_lease)
    {
        kernel_save_watch_end();
        cold_lease = false;
    }
#ifdef ENDLESS_WIN_WRITE_WATCH
    const char *native = local && !hybrid && !watching ? kfx_perf_option("KFX_SAVE_NATIVE", "1", defaults) : nullptr;
    if (native && !strcmp(native, "1"))
    {
        static unsigned char touched[(sizeof(Game) + 4095) / 4096];
        const int64_t query = trace ? get_time_tick_ns() : 0;
        const char *start = !reused ? kfx_perf_option("KFX_SAVE_START", "1", defaults) : nullptr;
        const bool reset = start && !strcmp(start, "1") && kernel_game_watch_reset(&game, sizeof(game));
        const int count = reset ? 0 : kernel_game_watch_read(&game, sizeof(game), touched, sizeof(touched));
        if (trace && start) SAVELOG("FirstReset %d", (int)reset);
        // Pages after an interrupted idle prime have never been copied.
        // Compare them all, even if Windows saw no writes since reset.
        if (count >= 0 && reused) blocks.cold = {0, mirror_limit, touched};
        if (trace)
            SAVELOG("NativePages %d %u %d %lld", count, (unsigned)sizeof(touched),
                (int)(blocks.cold.written != nullptr), (long long)(get_time_tick_ns() - query));
    }
#endif
    if (hybrid)
    {
        if (!cold_lease) kernel_save_watch_end();
        hybrid_copy(blocks, reused, trace, grouped);
    }
    else if (!watching || !refresh_watched(blocks, reused, trace))
        copy_snapshot(blocks);
    if (watching)
    {
        const size_t offset = (4096 - (reinterpret_cast<uintptr_t>(&game) % 4096)) % 4096;
        const int64_t mark = trace ? get_time_tick_ns() : 0;
        const bool armed = kernel_save_watch_begin(reinterpret_cast<uint8_t *>(&game) + offset,
            (sizeof(Game) - offset) / 4096 * 4096);
        if (trace)
            SAVELOG("WatchArm %d %lld", (int)armed, (long long)(get_time_tick_ns() - mark));
    }
    else if (!hybrid)
        kernel_save_watch_end();
    if (getenv("KFX_SAVE_ENCCHECK"))
    {
        if (memcmp(save.game_copy, &game, sizeof(Game)) != 0)
        {
            SAVEERR("snapshot check: DIFFERENT");
            background_save_free(save);
            return false;
        }
        SAVELOG("snapshot check: identical");
    }
    memcpy(save.ilvl_copy, &intralvl, sizeof(IntralevelData));
    const int64_t t2 = get_time_tick_ns();
    save.has_world = world_mode_active();
    save.world_len = 0;
    const char *async = kfx_perf_option("KFX_SAVE_PACK_WORKER", "1", defaults);
    const char *arena = !network_is_active() ? kfx_perf_option("KFX_SAVE_ARENA", "2", defaults) : nullptr;
    save.scratch.local_defaults = defaults;
    save.scratch.mode = arena && !strcmp(arena, "2") ? 2 : arena && !strcmp(arena, "1") ? 1 : 0;
    if (save.has_world && !(async && atoi(async) > 0
            ? world_capture_save(&save.world_data, &save.world_len, &save.deferred, &save.scratch)
            : world_save_blob(&save.world_data, &save.world_len)))
    {
        background_save_free(save);
        return false;
    }
    if (save.deferred && save.scratch.pages && getenv("KFX_SAVE_ENCCHECK")
        && !world_save_blob(&save.world_check, &save.check_len))
    {
        background_save_free(save);
        return false;
    }
    save.copy_ns = t2 - t1;
    save.world_ns = get_time_tick_ns() - t2;
    save.lua_len = static_cast<uint32_t>(lua_len);
    save.baseline = conf_baseline;
    save.centry = catalogue_[slot];
    save.filesystem = &Fs();
    save.fname = prepare_file_fmtpath(FGrp_Save, SAVED_GAME_FILENAME, slot);
    save.slot = slot;
    save.ok = false;
    save.error[0] = '\0';
    save.result = SBg_None;
    const char *gate = local && save.deferred && !getenv("KFX_SAVE_STAGGER_MS")
        ? getenv("KFX_SAVE_HANDOFF") : nullptr;
    const bool wait = gate && (!strcmp(gate, "2") || (!strcmp(gate, "1") && last_terrain_ns >= 6000000));
    if (wait) save.terrain = SDL_CreateSemaphore(0);
    save.pending = save.terrain != nullptr;
    if (gate && trace)
        SAVELOG("TerrainGate %lld %d %d", (long long)last_terrain_ns, (int)wait, (int)save.pending);
    save.held_ns = get_time_tick_ns() - t0;
    SDL_SetAtomicInt(&save.finished, 0);
    if ((trace || !defaults) && (save.mode || save.deferred))
    {
        size_t total = 0;
        for (size_t bytes : changed)
            total += bytes;
        SAVELOG("snapshot mode %d reuse %d copied %u bytes deferred %d", save.mode, (int)reused, (unsigned)total, (int)save.deferred);
    }
    if (trace)
        SAVELOG("BenchSnapshot %lld %lld %lld %lld %llu %u", (long long)t0, (long long)t1, (long long)t2,
            (long long)(t0 + save.held_ns), (unsigned long long)(kfx_thread_cycles() - cycles),
            (unsigned)(kfx_process_faults() - faults));
    report_copy(blocks);
    save.thread = SDL_CreateThread(background_save_thread, "save", nullptr);
    if (save.thread == nullptr)
    {
        if (save.terrain) SDL_DestroySemaphore(save.terrain);
        save.terrain = nullptr;
        save.pending = false;
        background_save_free(save);
        return false;
    }
    return true;
}

void SaveManager::BackgroundWait()
{
    BackgroundSave &save = background_save;
    if (save.thread == nullptr)
        return;
    release_terrain_wait(save);
    SDL_WaitThread(save.thread, nullptr);
    if (save.terrain) SDL_DestroySemaphore(save.terrain);
    save.terrain = nullptr;
    save.thread = nullptr;
    background_save_free(save);
    if (save.ok)
    {
        UpdateLastFileAfterSave(save.slot);
        api_event("GAME_SAVED");
        SAVELOG("slot %d written on its own thread: the game was held %.1f ms for it (its copy %.1f, the endless world "
            "%.1f); building %.1f ms, the file %.1f ms (%u bytes)", save.slot, (double)save.held_ns / 1e6,
            (double)save.copy_ns / 1e6, (double)save.world_ns / 1e6, (double)save.build_ns / 1e6,
            (double)save.write_ns / 1e6, (unsigned)save.file_len);
    } else
    {
        SAVEWARN("can't write save file \"%s\": %s", save.fname.c_str(), save.error);
    }
    save.result = save.ok ? SBg_Done : SBg_Failed;
}

enum SaveBackgroundState SaveManager::BackgroundPoll()
{
    BackgroundSave &save = background_save;
    if (save.thread != nullptr)
    {
        if (!SDL_GetAtomicInt(&save.finished))
            return SBg_Busy;
        BackgroundWait();
    }
    const enum SaveBackgroundState result = save.result;
    save.result = SBg_None;
    return result;
}

/**
 * Saves the game state file (savegame).
 * @note FillSlot() should be called before to fill level information.
 */
bool SaveManager::Save(int slot)
{
    BackgroundWait(); /* (a save still being written on its own thread: this one comes after it) */
    if (!EnsureSlot(slot))
    {
        SAVEERR("can't save: slot index %d is out of range", slot);
        return false;
    }
    const char *fname = prepare_file_fmtpath(FGrp_Save, SAVED_GAME_FILENAME, slot);
    // Some game data lives outside the saved structs; make sure it's current first.
    light_export_system_state(&game.lightst);
    if (!savegame::Write(Fs(), fname, &catalogue_[slot]))
    {
        SAVEWARN("can't write save file \"%s\"", fname);
        return false;
    }
    UpdateLastFileAfterSave(slot);
    api_event("GAME_SAVED");
    return true;
}

enum SaveCheckResult SaveManager::Check(int slot, char *detail, size_t detail_len)
{
    if ((slot < 0) || (slot >= SAVE_SLOTS_LIMIT))
        return SvChk_Missing;
    char reason[256];
    int title_ok;
    char fname[DISKPATH_SIZE];
    snprintf(fname, sizeof(fname), "%s", prepare_file_fmtpath(FGrp_Save, SAVED_GAME_FILENAME, slot));
    enum SaveCheckResult result = savegame::CheckFile(Fs(), fname, nullptr, &title_ok, reason, sizeof(reason));
    // An endless world this build can't restore is refused here, before a load changes anything.
    if (result == SvChk_Loadable)
        result = savegame::CheckWorld(Fs(), fname, reason, sizeof(reason));
    if (result != SvChk_Loadable)
        SAVEWARN("slot %d can't be loaded: %s", slot, reason);
    set_detail(detail, detail_len, reason);
    return result;
}

enum SaveCheckResult SaveManager::Verify(int slot, char *detail, size_t detail_len)
{
    enum SaveCheckResult result = Check(slot, detail, detail_len);
    if (result != SvChk_Loadable)
        return result;
    SaveError err;
    enum SaveResult file_result = savegame::Verify(Fs(), prepare_file_fmtpath(FGrp_Save, SAVED_GAME_FILENAME, slot), &err);
    if (file_result != SVR_Ok)
        set_detail(detail, detail_len, err.message);
    return savegame::Classify(file_result);
}

TextStringId SaveManager::CheckMessage(SaveCheckResult result)
{
    switch (result)
    {
    case SvChk_Incompatible:
        return GUIStr_SaveIncompatible;
    case SvChk_Damaged:
        return GUIStr_SaveDamaged;
    default:
        return GUIStr_SaveLoadFailed;
    }
}

bool SaveManager::KeepUnreadableFile(const char *fname)
{
    return savefile::KeepUnreadable(Fs(), fname);
}

/******************************************************************************/

/** A save read into scratch memory. Nothing in the running game changes until all of it has been read. */
struct LoadedSave {
    std::unique_ptr<Game, savebytes::FreeDeleter> image;
    std::unique_ptr<IntralevelData, savebytes::FreeDeleter> ilvl;
    CatalogueEntry centry = {};
    savegame::ReadResult read_result = {};

    ~LoadedSave() { Release(); }
    void Release()
    {
        savegame::FreeReadResult(&read_result);
        image.reset();
        ilvl.reset();
    }
};

/** Reads and decodes a KFXS save (already known to be loadable by Check) into scratch memory. */
/** Where a load's time goes (2026-11-24: Continue Game took 2.6 s with OpenGL ES and 4-6 s with Vulkan on a phone
 *  after a fresh start): one log line at the end, the steps over 20 ms. */
namespace {
struct LoadSteps {
    std::chrono::steady_clock::time_point start, last;
    std::string text;
    void Begin() { start = last = std::chrono::steady_clock::now(); text.clear(); }
    void Mark(const char* step)
    {
        const auto now = std::chrono::steady_clock::now();
        const long ms = (long)std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
        last = now;
        if (ms >= 20)
        {
            char buf[96];
            snprintf(buf, sizeof(buf), "%s%s %ld ms", text.empty() ? "" : ", ", step, ms);
            text += buf;
        }
    }
    long Total() const
    {
        return (long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    }
};
LoadSteps load_steps;
}

static enum SaveCheckResult read_game_kfxs(const char *fname, struct LoadedSave *loaded_save)
{
    struct SaveError err;
    loaded_save->image.reset(static_cast<Game *>(malloc(sizeof(Game))));
    loaded_save->ilvl.reset(static_cast<IntralevelData *>(malloc(sizeof(IntralevelData))));
    if (!loaded_save->image || !loaded_save->ilvl)
    {
        SAVEWARN("out of memory reading \"%s\"", fname);
        loaded_save->Release();
        return SvChk_Missing;
    }
    /* Only the main-thread load can use the shared job pool. */
    const char *parallel = getenv("KFX_PARALLEL_LOAD");
    enum SaveResult result = savegame::Read(Fs(), fname, &loaded_save->centry, loaded_save->image.get(),
        loaded_save->ilvl.get(), &loaded_save->read_result, &err, parallel && atoi(parallel));
    if (result != SVR_Ok)
    {
        SAVEWARN("can't read \"%s\": %s", fname, err.message);
        loaded_save->Release();
        return savegame::Classify(result);
    }
    return SvChk_Loadable;
}

/** Rebuilds the parts of struct Game that the save doesn't carry; they depend on the loaded map and config. */
static void rebuild_derived_game_state(void)
{
    set_map_size(game.map_tiles_x, game.map_tiles_y);
    ceiling_set_info(12, 4, 1);
    init_top_texture_to_cube_table();
    init_creature_scores();
}

/**
 * Puts a save that has been read in full into the running game. NAMS/CONF only mean anything once config
 * files are loaded for the save's own campaign and level, so that comes first. From here on the running
 * game is changed.
 */
static TbBool apply_game_kfxs(const char *fname, struct LoadedSave *loaded_save, struct CatalogueEntry *centry)
{
    const savegame::ReadResult *read_result = &loaded_save->read_result;
    struct SaveError err;
    *centry = loaded_save->centry;
    // Config loading reads the level numbers, and writes into parts of game (slab sets, research, ...)
    // that the save replaces afterwards, so the save goes in only after it.
    game.loaded_level_number = centry->level_num;
    game.selected_level_number = centry->level_num;
    if (!change_campaign(CampgnT_Default, centry->campaign_fname))
    {
        SAVEERR("can't load campaign \"%s\" for \"%s\"", centry->campaign_fname, fname);
        return false;
    }
    free_level_strings_data();
    load_map_string_data(&campaign, centry->level_num, get_level_fgroup(centry->level_num));
    load_steps.Mark("campaign + strings");
    // Load configs which may have per-campaign part, and can even be modified within a level
    recheck_all_mod_exist();
    /* endless (2026-12-12): with the mods or without, as a level's start has it (main_game.c). A save's load never
       said: a built-in server that loaded a saved world told its joiners "without the mods" (its last level's word,
       or none) while it had them, and their games drew no Zombie ("A Wild Pack creature was seen invisible by 2
       players") */
    world_rules_level_loading();
    load_steps.Mark("mods");
    init_custom_sprites(centry->level_num);
    load_steps.Mark("custom sprites");
    load_stats_files();
    load_steps.Mark("config files");
    snprintf(high_score_entry, PLAYER_NAME_LENGTH, "%s", centry->player_name);
    check_and_auto_fix_stats();
    // Same point as at a level start: the baseline the next save's config overlay is diffed against is the
    // config as loaded from files, without this save's own changes.
    take_conf_baseline();
    load_steps.Mark("config baseline");
    // The save replaces the game; the config just loaded and the process's own fields (timing, seeds, ...) stay.
    save_copy_runtime(&save_desc_Game, loaded_save->image.get(), &game);
    const char *parallel = getenv("KFX_PARALLEL_LOAD");
    if (parallel && atoi(parallel))
    {
        CopyBlocks blocks = { reinterpret_cast<uint8_t *>(&game), reinterpret_cast<const uint8_t *>(loaded_save->image.get()), sizeof(Game) };
        kfx_parallel_for(static_cast<uint32_t>((sizeof(Game) + COPY_BLOCK - 1) / COPY_BLOCK), 1, copy_blocks_job, &blocks);
    } else
        memcpy(&game, loaded_save->image.get(), sizeof(game));
    memcpy(&intralvl, loaded_save->ilvl.get(), sizeof(intralvl));
    // Apply the save's config changes on top of the fresh config.
    if (save_config_overlay_apply(read_result->conf_data, read_result->conf_len, &game.conf, &err) != SVR_Ok)
    {
        SAVEWARN("can't apply the config overlay of \"%s\": %s", fname, err.message);
        return false;
    }
    // Refuses if a used index no longer names the same config entry in this build.
    if (save_names_check(read_result->nams_data, read_result->nams_len, &game, &err) != SVR_Ok)
    {
        SAVEWARN("\"%s\" refused: %s (level %d of campaign \"%s\")", fname, err.message,
            (int)centry->level_num, centry->campaign_fname);
        return false;
    }
    if (read_result->lua_len > 0)
    {
        // has to be loaded here as level num only filled while gamestruct loaded, and need it for setting serialised_data
        if (!open_lua_script(get_loaded_level_number()) || !lua_set_serialised_data(read_result->lua_data, read_result->lua_len, lua_bytecode_in_saves))
        {
            SAVEWARN("can't restore the Lua state of \"%s\"", fname);
            return false;
        }
    }
    load_steps.Mark("game state + Lua");
    if (read_result->world_len > 0)
    {
        if (!world_load_blob(read_result->world_data, read_result->world_len))
        {
            /* without its world the level can't run (a chunked map would run on the flat arrays) */
            SAVEWARN("the endless world of \"%s\" could not be restored", fname);
            return false;
        }
    } else
    {
        if (game.map_tiles_x == WP_PAGED_TILES)
        {
            SAVEWARN("\"%s\" is a chunked endless world without its world data", fname);
            return false;
        }
        world_load_none();
    }
    load_steps.Mark("world");
    rebuild_derived_game_state();
    update_trap_tab_to_config();
    update_room_tab_to_config();
    load_steps.Mark("derived state");
    return true;
}

enum SaveLoadOutcome SaveManager::Load(int slot_num, enum SaveCheckResult *why)
{
    load_steps.Begin();
    BackgroundWait(); /* (a save still being written on its own thread may be this very slot's) */
    load_steps.Mark("waiting for a save");
    *why = SvChk_Loadable;
    if (!EnsureSlot(slot_num))
    {
        SAVEERR("can't load: slot index %d is out of range", (int)slot_num);
        *why = SvChk_Missing;
        return SvLoad_Refused;
    }
    SYNCDBG(6,"Starting");
    // Nothing may change before the save has been read in full: a refused save leaves the
    // frontend or the running game as it was.
    *why = Check(slot_num, nullptr, 0);
    if (*why != SvChk_Loadable)
        return SvLoad_Refused;
    // prepare_file_fmtpath()'s buffer is overwritten by its next call, and
    // apply_game_kfxs() below triggers several (change_campaign, load_stats_files...),
    // so take a stable copy now.
    char fname[DISKPATH_SIZE];
    snprintf(fname, sizeof(fname), "%s", prepare_file_fmtpath(FGrp_Save, SAVED_GAME_FILENAME, slot_num));
    if (!Fs().Exists(fname))
    {
        SAVEWARN("can't open saved game file \"%s\"", fname);
        DisableSlot(slot_num);
        *why = SvChk_Missing;
        return SvLoad_Refused;
    }
    struct LoadedSave loaded_save;
    load_steps.Mark("checking the slot");
    *why = read_game_kfxs(fname, &loaded_save);
    if (*why != SvChk_Loadable)
        return SvLoad_Refused;
    load_steps.Mark("reading the file");
    reset_eye_lenses();
    load_steps.Mark("eye lenses");
    struct CatalogueEntry* centry = &catalogue_[slot_num];

        // Check if the game version is compatible
    if ((centry->game_ver_major != VER_MAJOR) || (centry->game_ver_minor != VER_MINOR) ||
        (centry->game_ver_release != VER_RELEASE) || (centry->game_ver_build != VER_BUILD))
    {
        SAVEWARN("\"%s\" was made by version %d.%d.%d.%d, this is %d.%d.%d.%d",
            fname, (int)centry->game_ver_major, (int)centry->game_ver_minor,
            (int)centry->game_ver_release, (int)centry->game_ver_build,
            VER_MAJOR, VER_MINOR, VER_RELEASE, VER_BUILD);
    }

    // Here is the actual loading
    TbBool applied = apply_game_kfxs(fname, &loaded_save, centry);
    loaded_save.Release();
    if (!applied)
    {
        if (game.loaded_level_number == 0)
        {
            game.loaded_level_number = centry->level_num;
        }
        SAVEWARN("slot %d didn't load correctly", (int)slot_num);
        return SvLoad_Broken;
    }
    my_player_number = game.local_plyr_idx;
    // Re-apply creature sound overrides: the config overlay (or a fresh config load)
    // may have restored session-specific negative bank indices; fix them to match
    // the current session's custom bank layout.
    sound_manager_reapply_creature_sounds();
    snprintf(game.campaign_fname, sizeof(game.campaign_fname), "%s", campaign.fname);
    local_state.show_gui = true;
    load_steps.Mark("sounds");
    init_navigation();
    load_steps.Mark("navigation");
    reinit_level_after_load();
    load_steps.Mark("level after load");
    take_game_timestamp();
    reinit_packets_after_load();
    initialize_packet_history();
    clear_packets();
    process_pause_packet(0, 0);
    clear_flag(game.operation_flags, GOF_Paused);
    clear_flag(game.operation_flags, GOF_WorldInfluence);
    close_main_cheat_menu();
    close_creature_cheat_menu();
    close_instance_cheat_menu();
    close_secondary_cheat_menu();
    output_message(SMsg_GameLoaded, 0);
    calculate_moon_phase(false,false);
    update_extra_levels_visibility();
    struct PlayerInfo* player = get_my_player();
    local_state.lightning_palette_active = false;
    local_state.freeze_palette_active = false;
    local_state.view_type = PVT_None;
    local_state.show_panel = true;
    local_state.palette_fade_step_pain = 0;
    local_state.palette_fade_step_possession = 0;
    local_state.lens_palette = 0;
    local_state.minimap_pos_x = 11;
    local_state.minimap_pos_y = 11;
    local_state.roomspace_size = DEFAULT_USER_ROOMSPACE_WIDTH;
    PaletteSetUserPalette(get_local_user(), engine_palette);
    apply_local_user_preferences(get_local_user(), UPF_ApplyOnLoad);
    // Restoring updates the user's pose, but a direct load has no join keyframe
    // to create the local cameras. Initialize them from the resulting pose.
    world_camera_restore_user(get_local_user(), player->id_number);
    init_local_cameras(player);
    // Update the lights system state
    load_steps.Mark("packets + state");
    // Endless Keeper: the things' tile lists checked, and built again when a save has them broken
    mapwho_repair_after_load();
    load_steps.Mark("tile lists");
    light_import_system_state(&game.lightst);
    light_rebuild_after_load();
    // Existing shadow slots must be marked in use before we allocate missing lights.
    if (world_mode_active() && !netstate_is_client())
    {
        for (NetUserId u = 0; u < MAX_NET_USERS; ++u)
            if (game.user_states[u].player_id != PLAYER_NONE && !game.user_states[u].cursor_light_idx)
                init_user_cursor_light(u);
        restore_wisp_lights();
        const int restored = restore_missing_object_lights();
        if (restored > 0)
            SYNCLOG("World: restored %d missing object lights on load (%d lights in use)", restored, light_count_lights());
    }
    load_steps.Mark("lights");
    // Victory state
    if (player->victory_state != VicS_Undecided)
    {
      frontstats_initialise();
      struct Dungeon* dungeon = get_players_dungeon(player);
      dungeon->lvstats.player_score = 0;
      dungeon->lvstats.allow_save_score = 1;
    }
    game.loaded_swipe_idx = -1;
    SAVELOG("loaded level %d of %s", game.continue_level_number, campaign.name);
    SYNCLOG("Save load timing: %ld ms; %s", load_steps.Total(), load_steps.text.empty() ? "no step over 20 ms" : load_steps.text.c_str());

    SaveManager_SetWorldSlot(slot_num);
    api_event("GAME_LOADED");

    return SvLoad_Done;
}

/******************************************************************************/

enum SaveResult SaveManager::ReadHighScores(const char *fname, HighScore **table, uint32_t *count, SaveError *err)
{
    std::vector<HighScore> scores;
    enum SaveResult result = savefile::ReadRecords(Fs(), fname, scores, err);
    *count = (uint32_t)scores.size();
    *table = nullptr;
    if (!scores.empty())
    {
        *table = static_cast<HighScore *>(malloc(scores.size() * sizeof(HighScore)));
        if (*table == nullptr)
        {
            *count = 0;
            return save_fail(err, SVR_NoMemory, "out of memory");
        }
        memcpy(*table, scores.data(), scores.size() * sizeof(HighScore));
    }
    return result;
}

bool SaveManager::WriteHighScores(const char *fname, const HighScore *table, uint32_t count)
{
    return savefile::WriteRecords(Fs(), fname, table, count);
}

/******************************************************************************/

SaveManager &GetSaveManager()
{
    static SaveManager manager;
    return manager;
}

extern "C" {

int SaveManager_Save(int slot) { return GetSaveManager().Save(slot); }
int SaveManager_SaveInBackground(int slot) { return GetSaveManager().SaveInBackground(slot); }
enum SaveBackgroundState SaveManager_BackgroundPoll(void) { return GetSaveManager().BackgroundPoll(); }
void SaveManager_BackgroundWait(void) { GetSaveManager().BackgroundWait(); }
void SaveManager_TerrainSubmitted(int64_t terrain_ns)
{
#ifdef ENDLESS_WIN_WRITE_WATCH
    // The gate can be polled hundreds of times for one outstanding frame.
    // Spend at most one idle slice per terrain submission.
    idle_allowed = idle_mirror != nullptr;
#endif
    last_terrain_ns = terrain_ns;
    release_terrain_wait(background_save);
}

void SaveManager_PrimeSnapshot(void)
{
#ifdef ENDLESS_WIN_WRITE_WATCH
    const bool defaults = kfx_local_performance();
    const char *prime = kfx_perf_option("KFX_SAVE_PRIME", "2", defaults);
    if (!prime || (strcmp(prime, "1") && strcmp(prime, "2")) || !world_mode_active() ||
        network_is_active() || background_save.thread || retained_game || idle_mirror ||
        record_index || retained_record.data) return;
    const char *inc = kfx_perf_option("KFX_SAVE_INCREMENTAL", "1", defaults);
    const char *native = kfx_perf_option("KFX_SAVE_NATIVE", "1", defaults);
    const char *watch = getenv("KFX_SAVE_WATCH");
    if (!inc || strcmp(inc, "1") || !native || strcmp(native, "1") || (watch && atoi(watch))) return;
    const int64_t t0 = get_time_tick_ns();
    Game *mirror = static_cast<Game *>(kernel_zero_pages_alloc(sizeof(Game)));
    if (!mirror) return;
    // Before the gameplay clock starts, with all simulation writers stopped.
    // Prime the input mirror only. The first real save still encodes a full
    // record, exports lights and captures the actual turn's world and Lua.
    if (!kernel_game_watch_reset(&game, sizeof(game)))
    {
        kernel_zero_pages_free(mirror, sizeof(Game));
        return;
    }
    const int64_t t1 = get_time_tick_ns();
    memset(snapshot_used, 0, sizeof(snapshot_used));
    if (!strcmp(prime, "2"))
    {
        idle_allowed = false;
        idle_mirror = mirror;
        idle_bytes = 0;
        if (getenv("KFX_SAVE_TRACE"))
            SAVELOG("IdleStart %lld", (long long)(get_time_tick_ns() - t0));
        return;
    }
    size_t changed[MAX_COPY_TASKS] = {};
    CopyBlocks setup = { reinterpret_cast<uint8_t *>(mirror), reinterpret_cast<const uint8_t *>(&game),
        sizeof(Game), true, 1, changed };
    copy_snapshot(setup);
    retained_game = mirror;
    if (getenv("KFX_SAVE_TRACE"))
        SAVELOG("PrimeGame %lld %lld", (long long)(t1 - t0), (long long)(get_time_tick_ns() - t0));
#endif
}

int SaveManager_PrimeIdle(void)
{
#ifdef ENDLESS_WIN_WRITE_WATCH
    if (!idle_allowed || !idle_mirror || idle_bytes == sizeof(Game) || network_is_active()) return 0;
    idle_allowed = false;
    const int64_t start = get_time_tick_ns();
    const size_t end = std::min(sizeof(Game), idle_bytes + (1u << 20));
    const auto *src = reinterpret_cast<const uint8_t *>(&game);
    auto *dst = reinterpret_cast<uint8_t *>(idle_mirror);
    static const uint8_t zero[4096] = {};
    for (size_t at = idle_bytes; at < end; at += 4096)
    {
        const size_t n = std::min<size_t>(4096, end - at);
        if (memcmp(src + at, zero, n))
        {
            memcpy(dst + at, src + at, n);
            snapshot_used[at / 4096] = 1;
        }
    }
    idle_bytes = end;
    if (getenv("KFX_SAVE_TRACE"))
        SAVELOG("IdleStep %u %lld", (unsigned)end, (long long)(get_time_tick_ns() - start));
    return 1;
#else
    return 0;
#endif
}

void SaveManager_DropSnapshot(void)
{
#ifdef ENDLESS_WIN_WRITE_WATCH
    kernel_zero_pages_free(idle_mirror, sizeof(Game));
    idle_mirror = nullptr;
    idle_bytes = 0;
#endif
    last_terrain_ns = 0;
    GetSaveManager().BackgroundWait();
    kernel_save_watch_end();
    cold_lease = cold_dense = false;
    record_index.reset();
    frame_cache.reset();
    free(background_save.scratch.data);
    background_save.scratch = {};
    world_drop_save_pages();
    save_buf_free(&retained_record);
    kernel_zero_pages_free(retained_game, sizeof(Game));
    retained_game = nullptr;
}
enum SaveLoadOutcome SaveManager_Load(int slot, enum SaveCheckResult *why) { return GetSaveManager().Load(slot, why); }
enum SaveCheckResult SaveManager_Check(int slot, char *detail, size_t detail_len) { return GetSaveManager().Check(slot, detail, detail_len); }
enum SaveCheckResult SaveManager_Verify(int slot, char *detail, size_t detail_len) { return GetSaveManager().Verify(slot, detail, detail_len); }
TextStringId SaveManager_CheckMessage(enum SaveCheckResult result) { return SaveManager::CheckMessage(result); }
int SaveManager_KeepUnreadableFile(const char *fname) { return SaveManager::KeepUnreadableFile(fname); }

int SaveManager_LoadCatalogue(void) { return GetSaveManager().LoadCatalogue(); }
int SaveManager_InitialiseSlots(void) { return GetSaveManager().InitialiseSlots(); }
int SaveManager_SavedGamesCount(void) { return GetSaveManager().SavedGamesCount(); }
int SaveManager_SlotCount(void) { return GetSaveManager().SlotCount(); }
struct CatalogueEntry *SaveManager_Entry(int slot) { return GetSaveManager().Entry(slot); }
int SaveManager_FillSlot(int slot, const char *textname) { return GetSaveManager().FillSlot(slot, textname); }
int SaveManager_FillEntry(struct CatalogueEntry *centry, const char *textname) { return SaveManager::FillEntry(centry, textname); }
int SaveManager_DisableSlot(int slot) { return GetSaveManager().DisableSlot(slot); }

int SaveManager_ContinueAvailable(void) { return GetSaveManager().ContinueAvailable(); }
enum ContinueTargets SaveManager_LoadContinue(void) { return GetSaveManager().LoadContinue(); }
int SaveManager_SaveLevelProgress(LevelNumber lvnum, unsigned char victory_state) { return GetSaveManager().SaveLevelProgress(lvnum, victory_state); }
int SaveManager_ResumeCampaign(const char *campaign_fname) { return GetSaveManager().ResumeCampaign(campaign_fname); }
int SaveManager_CampaignHasProgress(const struct GameCampaign *campgn) { return GetSaveManager().CampaignHasProgress(campgn); }
void SaveManager_UpdateCampaignPercents(struct CampaignsList *clist) { GetSaveManager().UpdateCampaignPercents(clist); }
void SaveManager_DeleteContinueLink(void) { GetSaveManager().DeleteContinueLink(); }

enum SaveResult SaveManager_ReadHighScores(const char *fname, struct HighScore **table, uint32_t *count,
    struct SaveError *err)
{
    return GetSaveManager().ReadHighScores(fname, table, count, err);
}

int SaveManager_WriteHighScores(const char *fname, const struct HighScore *table, uint32_t count)
{
    return GetSaveManager().WriteHighScores(fname, table, count);
}

} // extern "C"
