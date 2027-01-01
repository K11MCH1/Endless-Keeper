/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file net_state.c
 *     Thin-client network play: the server streams the game state, clients only draw it (see net_state.h).
 * @par Records:
 *     One record a turn, zlib-compressed, sent reliably and in order:
 *       header (magic, turn, flags)
 *       entries, each starting with a kind byte:
 *         MemLines   region u8, page u32, line mask u64, then per line a word mask u8 and per word a byte mask u8
 *                    followed by the new bytes (absolute values, not XOR: bytes a client keeps for itself survive)
 *         MemFull    region u8, length u32, raw bytes (keyframes)
 *         PageAdd    cx i32, cy i32, the page's payload (keyframes and new chunks)
 *         PageLines  cx i32, cy i32, page u32, line mask u64, lines as MemLines
 *         PageFree   cx i32, cy i32
 *         PageSetEnd (keyframes: pages not named are freed)
 *         Events     count u16, events
 *         End
 *     The regions are `game` and the rewindable statics (replay rewind's set). Bytes that belong to one machine are
 *     never sent: the server copies them into its shadow before diffing.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "net_state.h"
#include "world_cards.h"
#include "dm_lobby.h"
#include "net_playout.h"

#include <string.h>
#include <stdlib.h>
#include <zlib.h>
#define XXH_INLINE_ALL
#include "../deps/xxhash/xxhash.h"
#include <SDL3/SDL.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "game_legacy.h"
#include "net_main.h"
#include "bflib_enet.h"
#include "net_game.h"
#include "net_exchange_common.h"
#include "net_exchange_gameplay.h"
#include "net_spectator.h"
#include "packets.h"
#include "player_data.h"
#include "thing_data.h"
#include "thing_list.h"
#include "map_data.h"
#include "local_camera.h"
#include "player_instances.h"
#include "dungeon_data.h"
#include "world_hellhound.h"
#include "frontmenu_ingame_map.h"
#include "creature_control.h"
#include "sounds.h"
#include "config_sounds.h"
#include "bflib_sound.h"
#include "gui_soundmsgs.h"
#include "room_data.h"
#include "replay_rewind.h"
#include "world_stream.h"
#include "world_game_menu.h"
#include "world_pages.h"
#include "world_net.h"
#include "keeperfx.hpp"
#include "gui_topmsg.h"
#include "kfx_deflate.h"
#include "kfx_jobs.h"
#include "kernel_memtracker.h"
#include "../deps/zstd/zstd.h"
#include "net_zdict.h"
#include "kfx/profiling/KfxProfilingC.h"
#include "server_roles.h"
#include "server_admin.h"
#include "chat_box.h"
#include "bflib_sndlib.h"
#include "scrcapt.h"
#include "gui_parchment.h"
#include "world_colours.h"
#include "world_daynight.h"
#include "world_debug_menu.h"
#include "world_hand_predict.h"
#include "net_anticheat.h"
#include "net_kscm.h"
#include "kfx/save/core/save_schema.h"
#include "kfx/save/core/schema/save_tables_decl.h"
#include "builtin_server.h"
#include "world_rules.h"
#include "world_intimidate.h"
#include "world_boss.h"
#include "creature_states.h"
#include "world_text.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#define NS_MAGIC 0x3154534Eu /* "NST1" */
#define NS_PAGE 4096u
#define NS_LINE 64u
#define NS_LINES_PER_PAGE (NS_PAGE / NS_LINE)
#define NS_QUEUE_MAX 4096           /* turns a client may hold (over 3 minutes) before it asks for a keyframe */
#define NS_MAX_EVENTS 1024

enum NsKind {
    NsK_End = 0,
    NsK_MemLines,
    NsK_MemFull,
    NsK_PageAdd,
    NsK_PageLines,
    NsK_PageFree,
    NsK_PageSetEnd,
    NsK_Events,
    NsK_ThingLines,    /* thing u16, then lines as MemLines (one thing, as this client has it) */
    NsK_MemRuns,       /* region u8, page varint, runs varint, then per run: gap varint (from the last run's end), length
                          varint, the bytes (KFX_NET_RUNS, 2026-11-28: a few changed bytes cost 6-9 bytes, not 24) */
};

enum NsFlags {
    NsF_Keyframe = 0x01,
    NsF_Batch = 0x02, /* turns before this one weren't recorded: a built-in server fast-forwarding (2026-12-11) */
};

/* a built-in server fast-forwarding: a record every NS_BATCH_MS at most (builtin_server_child_batches) */
#define NS_BATCH_MS 50

enum NsRegion {
    NsR_Game = 0,
    NsR_Statics,
    NsR_Count,
};

#pragma pack(1)
struct NsHeader {
    uint32_t magic;
    uint32_t turn;
    uint32_t flags;
};
struct NsWire {                 /* after the message type byte */
    uint32_t raw_len;               /* the whole record; NS_WIRE_ZSTD set: both parts are zstd with the dictionaries */
    uint32_t comp_len;              /* the bytes after this header */
    uint32_t shared_raw;            /* 0, or: the record's first shared_raw bytes come compressed apart, in the */
    uint32_t shared_comp;           /*   first shared_comp bytes (the turn's shared part, compressed once for all) */
};
#pragma pack()

/** A byte range a machine keeps for itself: `count` ranges `stride` apart (count 1: a plain range). */
struct NsExcl {
    size_t off, len, stride;
    uint32_t count;
};

struct NsRegionDef {
    uint8_t *base;
    size_t len;
};

/******************************************************************************/
/* shared */
static struct NsRegionDef regions[NsR_Count];
static struct NsExcl excl[96];
static int excl_count;
static size_t excl_total; /* the exclusions' bytes, all elements (a joined machine keeps them packed: excl_pack) */

/* server */
static uint8_t *shadow[NsR_Count];
/* the shadows' memory (2026-12-07): zeroed pages from the system (kernel_zero_pages_alloc), and a byte a 4 KB page: 1 once
   the page may hold other than zeros (copied in or written); a page still 0 is all zeros and was never touched, so it
   takes no physical memory (shadow_page_zero_same) */
static uint8_t *shadow_used[NsR_Count];
static size_t shadow_len[NsR_Count];
static const uint8_t ns_zero_page[NS_PAGE];

/** A shadow page never written is all zeros: when the live page is all zeros too, nothing changed and the page is left
 *  alone (neither shadow page is read or written). Otherwise the shadow page is marked used. */
static TbBool shadow_page_zero_same(int r, size_t off, size_t n)
{
    uint8_t *used = shadow_used[r];
    const size_t pg = off / NS_PAGE;
    if ((used == NULL) || (used[pg] != 0))
        return false;
    if (memcmp(regions[r].base + off, ns_zero_page, n) == 0)
        return true;
    used[pg] = 1;
    return false;
}
struct NsPageShadow {
    int32_t cx, cy;
    uint32_t seen;
    struct NsPageShadow *next;
    NetUserMask known;              /* clients that have this page */
    PlayerBitFlags fog_players;     /* players that have revealed something in this chunk (sampled, fog_refresh_pages) */
    NetUserMask fog_near;           /* clients whose player has revealed this chunk or one beside it: they may have it */
    uint8_t fog_looked;             /* fog_players has been looked up at least once */
    uint32_t diff_pass, diff_off, diff_len; /* this turn's lines of it, in the shared record */
    uint8_t stale;                  /* no client had it, so it wasn't compared: data is older than the page */
    uint8_t data[];
};
#define NS_PAGE_BUCKETS 1024
static struct NsPageShadow *page_shadows[NS_PAGE_BUCKETS];
static uint32_t page_pass;
/* the record being written (the main thread's; the clients' thing lines go through an NsWriter on the workers) */
static uint8_t *rec;
static size_t rec_len, rec_cap;
static TbBool rec_failed;
static NetUserMask keyframe_wanted; /* users that need a keyframe */
static TbBool client_music_started; /* a thin client started the level's music (once a session) */
static NetUserMask known_clients;   /* users that have had a keyframe since they connected */
static uint32_t next_input_seq[MAX_NET_USERS];
static struct Packet last_input[MAX_NET_USERS];
static int idle_turns[MAX_NET_USERS];
static uint8_t events_buf[NS_MAX_EVENTS * 24];
static size_t events_len;
static uint16_t events_count;
static TbBool server_started;
static uint32_t stats_bytes, stats_records;
enum NsPart { NsP_Things, NsP_Cctrl, NsP_Game, NsP_Statics, NsP_Pages, NsP_Events, NsP_Count };
static uint64_t stats_part[NsP_Count];
static int64_t stats_ns;
/* the server's time by part: the shared diff of game and statics, the chunk pages, each client's things,
   compressing and sending, and keyframes */
enum NsTime { NsT_Shared, NsT_Pages, NsT_Things, NsT_Compress, NsT_Send, NsT_Keyframes, NsT_Count };
static int64_t stats_t[NsT_Count];
static uint64_t stats_pages_compared, stats_pages_changed;
static int64_t stats_sim_ns;
static double last_sim_ms, last_stream_ms; /* the last 200 turns' (keeperserver's status line) */

void netstate_server_timing(double *sim_ms, double *stream_ms)
{
    *sim_ms = last_sim_ms;
    *stream_ms = last_stream_ms;
}

void netstate_server_sim_time(int64_t ns)
{
    stats_sim_ns += ns;
}

/* the server's view of each client: its copy of the things it was sent. Sparse: a thing without a copy is all zero
   to the client (a keyframe zeroes the things not sent; a thing leaving goes back to zero). A copy costs a Thing
   (196 bytes since the wind lists left it; it was 2244, a whole array 27.6 MB a client). */
struct NsClientState {
    uint16_t *slot;          /* per thing index: 0 none, else 1 + its copy in pool */
    struct Thing *pool;
    uint16_t *free_slots;
    int nfree, used, cap;
    ThingIndex hi;           /* no copy above this thing index */
} __attribute__((aligned(64))); /* a cache line each: the stream workers write different clients' at once */
/* no thing exists above this index (found each turn before the clients' things are compared) */
static ThingIndex live_hi = THINGS_COUNT - 1;
/* each thing's hash at the end of the last turn's stream, and whether it is the same this turn: a client's copy of a
   thing that is the same needs no compare (every copy is brought up to date each turn, or rebuilt by a keyframe) */
static uint64_t thing_hash[THINGS_COUNT];
static uint8_t thing_same[THINGS_COUNT];
/* the live things of the turn, in index order, with what deciding a client's interest needs: scanning every thing slot
   for every client cost a cache miss a slot */
struct NsLive {
    ThingIndex idx;
    int32_t cx, cy;
    PlayerNumber owner;
    uint8_t limbo;
};
static struct NsLive live_list[THINGS_COUNT];
static int live_count;
static uint8_t live_bits[(THINGS_COUNT + 7) / 8];

static uint64_t hash_thing(const struct Thing *t)
{
    /* XXH3 (deps/xxhash): many times faster than the one-word-at-a-time hash it replaces, over every live thing
       each turn (2026-11-09); only the server's "unchanged since the last turn" test reads it */
    return XXH3_64bits(t, sizeof(struct Thing));
}

static TbBool parcheck_turn(void);
static void parcheck_note(const char *what, TbBool same, size_t a, size_t b);

/* the hashes of things [start, end) (a job): the same per thing as hash_things' loop */
static void hash_things_job(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    (void)thread;
    (void)args;
    for (uint32_t i = (start > 0) ? start : 1; i < end; i++)
    {
        const struct Thing *t = &game.things_data[i];
        if ((t->alloc_flags & TAlF_Exists) == 0)
        {
            thing_same[i] = 0;
            thing_hash[i] = 0;
            continue;
        }
        const uint64_t h = hash_thing(t);
        thing_same[i] = (h == thing_hash[i]);
        thing_hash[i] = h;
    }
}

/** Before the clients' things: the highest live thing, and which things are the same as at the last turn. */
static void hash_things(void)
{
    live_hi = 0;
    for (ThingIndex i = THINGS_COUNT - 1; i > 0; i--)
    {
        if ((game.things_data[i].alloc_flags & TAlF_Exists) != 0)
        {
            live_hi = i;
            break;
        }
    }
    if (kfx_job_threads() > 1)
    {
        /* the hashes on the job threads (2026-11-09); the list in index order after them, as below */
        static uint64_t prev_hash[THINGS_COUNT];
        const TbBool check = parcheck_turn();
        if (check)
            memcpy(prev_hash, thing_hash, sizeof(prev_hash));
        kfx_parallel_for((uint32_t)live_hi + 1, 512, hash_things_job, NULL);
        if (check)
        {
            TbBool same = true;
            for (ThingIndex i = 1; (i <= live_hi) && same; i++)
            {
                const struct Thing *t = &game.things_data[i];
                const TbBool live = ((t->alloc_flags & TAlF_Exists) != 0);
                const uint64_t h = live ? hash_thing(t) : 0;
                same = (thing_hash[i] == h) && ((thing_same[i] != 0) == (live && (h == prev_hash[i])));
            }
            parcheck_note("thing hashes", same, 0, 0);
        }
        live_count = 0;
        memset(live_bits, 0, sizeof(live_bits));
        for (ThingIndex i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *t = &game.things_data[i];
            if ((i > live_hi) || ((t->alloc_flags & TAlF_Exists) == 0))
            {
                thing_same[i] = 0;
                thing_hash[i] = 0;
                continue;
            }
            struct NsLive *li = &live_list[live_count++];
            li->idx = i;
            li->cx = t->mappos.x.stl.num / WP_CHUNK_STL;
            li->cy = t->mappos.y.stl.num / WP_CHUNK_STL;
            li->owner = t->owner;
            li->limbo = (t->alloc_flags & TAlF_IsInLimbo) ? 1 : 0;
            live_bits[i >> 3] |= (uint8_t)(1u << (i & 7));
        }
        return;
    }
    live_count = 0;
    memset(live_bits, 0, sizeof(live_bits));
    for (ThingIndex i = 1; i < THINGS_COUNT; i++)
    {
        const struct Thing *t = &game.things_data[i];
        if ((i > live_hi) || ((t->alloc_flags & TAlF_Exists) == 0))
        {
            thing_same[i] = 0;
            thing_hash[i] = 0;
            continue;
        }
        const uint64_t h = hash_thing(t);
        thing_same[i] = (h == thing_hash[i]);
        thing_hash[i] = h;
        struct NsLive *li = &live_list[live_count++];
        li->idx = i;
        li->cx = t->mappos.x.stl.num / WP_CHUNK_STL;
        li->cy = t->mappos.y.stl.num / WP_CHUNK_STL;
        li->owner = t->owner;
        li->limbo = (t->alloc_flags & TAlF_IsInLimbo) ? 1 : 0;
        live_bits[i >> 3] |= (uint8_t)(1u << (i & 7));
    }
}
static struct NsClientState ns_cl[MAX_NET_CONNECTIONS];

static void cc_free(NetUserId c);
static void cc_note_keyframe(NetUserId c);

static void cl_free(NetUserId c)
{
    cc_free(c);
    free(ns_cl[c].slot);
    free(ns_cl[c].pool);
    free(ns_cl[c].free_slots);
    memset(&ns_cl[c], 0, sizeof(ns_cl[c]));
}

/** A fresh, empty copy for a client (its keyframe). */
static TbBool cl_init(NetUserId c)
{
    cl_free(c);
    ns_cl[c].slot = (uint16_t *)calloc(THINGS_COUNT, sizeof(uint16_t));
    return ns_cl[c].slot != NULL;
}

static struct Thing *cl_copy(NetUserId c, ThingIndex i)
{
    const uint16_t k = ns_cl[c].slot[i];
    return (k > 0) ? &ns_cl[c].pool[k - 1] : NULL;
}

/** A copy for thing i, all zero (as the client has it); NULL when out of memory. */
static struct Thing *cl_new_copy(NetUserId c, ThingIndex i)
{
    struct NsClientState *cl = &ns_cl[c];
    int k;
    if (cl->nfree > 0)
        k = cl->free_slots[--cl->nfree];
    else
    {
        if (cl->used >= cl->cap)
        {
            const int ncap = min((cl->cap > 0) ? cl->cap * 2 : 256, (int)THINGS_COUNT);
            if (cl->used >= ncap)
                return NULL;
            struct Thing *np = (struct Thing *)realloc(cl->pool, (size_t)ncap * sizeof(struct Thing));
            if (np == NULL)
                return NULL;
            cl->pool = np;
            uint16_t *nf = (uint16_t *)realloc(cl->free_slots, (size_t)ncap * sizeof(uint16_t));
            if (nf == NULL)
                return NULL;
            cl->free_slots = nf;
            cl->cap = ncap;
        }
        k = cl->used++;
    }
    memset(&cl->pool[k], 0, sizeof(struct Thing));
    cl->slot[i] = (uint16_t)(k + 1);
    if (i > cl->hi)
        cl->hi = i;
    return &cl->pool[k];
}

static uint32_t stats_dropped_copies; /* things gone from a client's area or gone (for the statistics) */

static void cl_drop_copy(NetUserId c, ThingIndex i)
{
    struct NsClientState *cl = &ns_cl[c];
    __atomic_fetch_add(&stats_dropped_copies, 1, __ATOMIC_RELAXED); /* worker threads too */
    const uint16_t k = cl->slot[i];
    if (k == 0)
        return;
    cl->slot[i] = 0;
    cl->free_slots[cl->nfree++] = (uint16_t)(k - 1);
}
static uint8_t *crec;
static size_t crec_len, crec_cap;
static TbBool crec_failed;
#define NS_GONE_MAX 256
static struct { int32_t cx, cy; NetUserMask known; } gone_pages[NS_GONE_MAX];
static int gone_count;
#define NS_VIEW_CHUNKS 3   /* a client's area: chunks this far from its view (the view is about 2 chunks across) */
#define NS_HEART_CHUNKS 2  /* ... and from its heart */

/* client */
/* Optional trailer on ordinary turns only. Kept out of shared compressed
 * data and out of Game. Acknowledgements travel with the *applied* pose. */
struct NsTiming {
    uint32_t turn, sent_ms, input, retries;
};
static struct NetPlayout playback;
static uint32_t applied_input, last_service, service_gap, server_retries;
static double playback_tick(void)
{
    return 1000.0 / max(1, turns_per_second);
}

struct NsQueued {
    struct NsTiming timing;
    uint8_t *data;
    size_t len;
    TbClockMSec ready; /* test switch KFX_NET_SIMJITTER: not played before then (0: at once) */
    TbClockMSec came;  /* when it was queued here (how long a turn waits to be shown: logged) */
};
static struct NsQueued queue[NS_QUEUE_MAX];

/** Test switch KFX_NET_SIMJITTER=<ms>: a thin client plays each server turn only 0..ms later than it came (random,
 *  in order), as a real connection's uneven arrival would; for measuring stalls and bursts on one machine. */
static TbClockMSec sim_jitter_ready(void)
{
    static int jitter = -1;
    static TbClockMSec last_ready = 0;
    if (jitter < 0)
    {
        const char *v = getenv("KFX_NET_SIMJITTER");
        jitter = (v != NULL) ? max(0, atoi(v)) : 0;
        if (jitter > 0)
            SYNCLOG("Thin client: test switch KFX_NET_SIMJITTER: turns come up to %d ms late", jitter);
    }
    if (jitter == 0)
        return 0;
    TbClockMSec ready = LbTimerClock() + (TbClockMSec)(UNSYNC_RANDOM(jitter + 1));
    if (ready < last_ready)
        ready = last_ready;
    last_ready = ready;
    return ready;
}
static uint8_t *excl_save;  /* the client's own bytes of `game` (the exclusions), packed (excl_pack), kept through what the
                               server sends */
static size_t excl_save_len; /* its size: excl_total when it was made */
static int queue_head, queue_count;
static TbBool client_has_keyframe;
static TbBool client_keyframe_asked;
static struct Packet client_last_input;
static TbBool client_last_input_valid = false;
static TbClockMSec client_last_turn_ms = 0;
/* game.operation_flags comes from the server, but 'play one level, then exit' is this machine's own */
static TbBool client_single_level = false;
static uint32_t input_seq;

/******************************************************************************/
static TbBool dedicated;
static int startup_load_slot = -1;

void netstate_set_dedicated(TbBool on)
{
    dedicated = on;
}

TbBool netstate_dedicated(void)
{
    return dedicated;
}

void netstate_set_startup_load_slot(int slot)
{
    startup_load_slot = slot;
}

int netstate_take_startup_load_slot_peek(void)
{
    return startup_load_slot;
}

int netstate_take_startup_load_slot(void)
{
    const int slot = startup_load_slot;
    startup_load_slot = -1;
    return slot;
}

TbBool netstate_thin_mode(void)
{
    static int lockstep = -1;
    if (lockstep < 0)
        lockstep = (getenv("KFX_NET_LOCKSTEP") != NULL) ? 1 : 0;
    return !lockstep && network_is_active() && world_mode_active();
}

/** An endless world takes users 4-7 too (a stock network game keeps its lobby's 4). Called when the world is active. */
void netstate_take_all_users(void)
{
    if (netstate_thin_mode() && (netstate.max_users < MAX_NET_USERS))
    {
        SYNCLOG("Thin-client play: up to %d users (was %u)", MAX_NET_USERS, netstate.max_users);
        netstate.max_users = MAX_NET_USERS;
    }
}

TbBool netstate_is_server(void)
{
    return netstate_thin_mode() && network_is_host();
}

TbBool netstate_is_client(void)
{
    return netstate_thin_mode() && !network_is_host();
}

/******************************************************************************/
/* the page payload: the parts of a chunk page that are game state */
#define NS_PG_MAP (sizeof(struct MapRecord) * WP_CHUNK_STL_CELLS)
#define NS_PG_STAT (sizeof(unsigned short) * WP_CHUNK_STL_CELLS)
#define NS_PG_LIGHT (sizeof(unsigned short) * WP_CHUNK_STL_CELLS)
#define NS_PG_SLAB (sizeof(struct SlabMap) * WP_CHUNK_SLAB_CELLS)
#define NS_PG_EXT (WP_CHUNK_SLAB_CELLS)
#define NS_PG_SIZE (NS_PG_MAP + NS_PG_STAT + NS_PG_LIGHT + NS_PG_SLAB + NS_PG_EXT + NS_PG_EXT)

static void page_gather(const struct WorldPage *pg, uint8_t *out)
{
    wp_export_map(pg, out); out += NS_PG_MAP;
    memcpy(out, pg->stat_light, NS_PG_STAT); out += NS_PG_STAT;
    memcpy(out, pg->lightness, NS_PG_LIGHT); out += NS_PG_LIGHT;
    memcpy(out, pg->slab, NS_PG_SLAB); out += NS_PG_SLAB;
    memcpy(out, pg->ext, NS_PG_EXT); out += NS_PG_EXT;
    memcpy(out, pg->ext_initial, NS_PG_EXT);
}

/* Thin-client page scatter: pg->stat_light and pg->lightness are local render
 * caches owned by this client. A dedicated/built-in server never renders lights
 * and leaves them at ambient/zero; overwriting them here wipes lit areas when
 * a page diff arrives without re-setting LgtF_NeedUpdate. */
static TbBool page_scatter_client(struct WorldPage *pg, const uint8_t *in, TbBool fresh_page)
{
    if (!wp_import_map(pg, in))
        return false;
    in += NS_PG_MAP + NS_PG_STAT + NS_PG_LIGHT;
    if (fresh_page)
    {
        const unsigned short ambient = (unsigned short)(game.lish.global_ambient_light << 8);
        for (int i = 0; i < WP_CHUNK_STL_CELLS; i++)
        {
            pg->stat_light[i] = ambient;
            pg->lightness[i] = ambient;
        }
    }
    memcpy(pg->slab, in, NS_PG_SLAB); in += NS_PG_SLAB;
    memcpy(pg->ext, in, NS_PG_EXT); in += NS_PG_EXT;
    memcpy(pg->ext_initial, in, NS_PG_EXT);
    return true;
}

/******************************************************************************/
/* exclusions: the bytes of `game` that belong to one machine */
static void excl_add(size_t off, size_t len, size_t stride, uint32_t count)
{
    if ((excl_count >= (int)(sizeof(excl) / sizeof(excl[0]))) || (len == 0))
        return;
    excl[excl_count].off = off;
    excl[excl_count].len = len;
    excl[excl_count].stride = stride;
    excl[excl_count].count = count;
    excl_count++;
    excl_total += len * (size_t)((count > 0) ? count : 1);
}
#define EXCL_FIELD(field) excl_add(offsetof(struct Game, field), sizeof(((struct Game *)0)->field), 0, 1)
#define EXCL_THING_FIELD(field) excl_add(offsetof(struct Game, things_data) + offsetof(struct Thing, field), \
    sizeof(((struct Thing *)0)->field), sizeof(struct Thing), THINGS_COUNT)

#define EXCL_CCTRL_FIELD(field) excl_add(offsetof(struct Game, cctrl_data) + offsetof(struct CreatureControl, field), \
    sizeof(((struct CreatureControl *)0)->field), sizeof(struct CreatureControl), CREATURES_COUNT)
#define EXCL_USER_FIELD(field) excl_add(offsetof(struct Game, user_states) + offsetof(struct UserState, field), \
    sizeof(((struct UserState *)0)->field), sizeof(struct UserState), MAX_NET_USERS)

/** The lists in game.thing_lists that hold things; the static and dynamic light lists come after them. */
#define NS_THING_CLASS_LISTS TngList_StaticLights

static void excl_setup(void)
{
    excl_count = 0;
    excl_total = 0;
    /* Every thing is streamed, the effects too: the server makes effects round every human player's view, and they
       share the light pool, the lists and the map with the synced things. A client runs no thing updates at all. */
    EXCL_FIELD(unsync_random_seed);
    EXCL_FIELD(sound_random_seed);
    /* chains of things on map blocks: each client rebuilds them from the things' in-map flags */
    EXCL_THING_FIELD(next_on_mapblk);
    EXCL_THING_FIELD(prev_on_mapblk);
    /* sound handles and drawing bookkeeping of this machine */
    EXCL_THING_FIELD(snd_emitter_id);
    EXCL_THING_FIELD(last_turn_drawn);
    EXCL_CCTRL_FIELD(thought_bubble_last_turn_drawn);
    EXCL_CCTRL_FIELD(thought_bubble_display_timer);
    EXCL_CCTRL_FIELD(footstep_variant);
    EXCL_CCTRL_FIELD(footstep_counter);
    EXCL_USER_FIELD(render_roomspace);
    EXCL_FIELD(sound_settings);  /* holds pointers */
    /* each client rebuilds the thing lists from the things it has; the light lists after them stay replicated */
    excl_add(offsetof(struct Game, thing_lists), sizeof(game.thing_lists[0]) * NS_THING_CLASS_LISTS, 0, 1);
    EXCL_FIELD(bookmark);
    EXCL_FIELD(creatures_tend_imprison);
    EXCL_FIELD(creatures_tend_flee);
    EXCL_FIELD(frame_step);
    /* this machine's input, checks and GUI */
    EXCL_FIELD(packets);
    EXCL_FIELD(host_checksums);
    EXCL_FIELD(log_snapshot);
    EXCL_FIELD(view_mode_flags);
    /* (flags_gui is streamed since 2026-12-07, D39: its bits are the level script's timer, countdown and variable
       displays; the others are read off line only) */
    EXCL_FIELD(local_plyr_idx);
    EXCL_FIELD(music_track);
    EXCL_FIELD(music_fname);
    EXCL_FIELD(eastegg01_cntr);
    EXCL_FIELD(eastegg02_cntr);
    EXCL_FIELD(save_game_slot);
    EXCL_FIELD(small_map_state);
    EXCL_FIELD(mouse_light_pos);
    EXCL_FIELD(something_light_x);
    EXCL_FIELD(something_light_y);
    EXCL_FIELD(flash_button_index);
    EXCL_FIELD(flash_button_time);
    EXCL_FIELD(active_panel_mnu_idx);
    EXCL_FIELD(hand_over_subtile_x);
    EXCL_FIELD(hand_over_subtile_y);
    EXCL_FIELD(chosen_room_kind);
    EXCL_FIELD(chosen_room_spridx);
    EXCL_FIELD(chosen_room_tooltip);
    EXCL_FIELD(chosen_spell_type);
    EXCL_FIELD(chosen_spell_spridx);
    EXCL_FIELD(chosen_spell_tooltip);
    EXCL_FIELD(manufactr_element);
    EXCL_FIELD(manufactr_spridx);
    EXCL_FIELD(manufactr_tooltip);
    EXCL_FIELD(messages);
    EXCL_FIELD(active_messages_count);
    EXCL_FIELD(evntbox_text_buffer);
    EXCL_FIELD(evntbox_scroll_window);
    EXCL_FIELD(input_lag_turns);
    EXCL_FIELD(skip_initial_input_turns);
    /* static configuration: loaded the same on every machine, and large */
    EXCL_FIELD(conf);
    /* only the server runs these */
    EXCL_FIELD(computer);
    EXCL_FIELD(computer_task);
    EXCL_FIELD(script);
    EXCL_FIELD(navigation_map);
    /* Streaming study 2026-11-28 (on by default, KFX_NET_TRIM=0 turns it off; on the server and the client): fields only the server's
       simulation reads, which changed every turn and were most of the shared part at 100 keepers (field stats:
       82% of its bytes). Clients never read them: no update runs there, and the effects they drive (room flames,
       hatchery chickens, wandering) reach clients as things. */
    const char *trim = getenv("KFX_NET_TRIM");
    if ((trim == NULL) || (strcmp(trim, "0") != 0))
    {
        /* set for every light that follows a thing, every turn (light_set_light_position): 54% */
        excl_add(offsetof(struct Game, lish) + offsetof(struct LightsShadows, lights) + offsetof(struct Light, last_turn_moved),
            sizeof(((struct Light *)0)->last_turn_moved), sizeof(struct Light), LIGHTS_COUNT);
        /* where each room's next flame goes (process_room_surrounding_flames): 19% */
#define EXCL_ROOM_FIELD(field) excl_add(offsetof(struct Game, rooms) + offsetof(struct Room, field), \
    sizeof(((struct Room *)0)->field), sizeof(struct Room), ROOMS_COUNT)
        EXCL_ROOM_FIELD(flame_stl);
        EXCL_ROOM_FIELD(flame_slb);
        EXCL_ROOM_FIELD(flames_around_idx);
        EXCL_ROOM_FIELD(hatch_gameturn); /* a hatchery's last chicken turn: 3% */
#undef EXCL_ROOM_FIELD
        /* the keepers' wander points (wander_point_update), read only by creatures' wandering: 7% */
        excl_add(offsetof(struct Game, players) + offsetof(struct PlayerInfo, wandr_within),
            sizeof(((struct PlayerInfo *)0)->wandr_within), sizeof(struct PlayerInfo), PLAYERS_MAX);
        excl_add(offsetof(struct Game, players) + offsetof(struct PlayerInfo, wandr_outside),
            sizeof(((struct PlayerInfo *)0)->wandr_outside), sizeof(struct PlayerInfo), PLAYERS_MAX);
    }
}

/** Copies the excluded bytes of `src` into `dst` (both laid out as `game`). */
/** The excluded bytes within [off, off+n), from src to dst: only the pages compared pay for them (the excluded
 *  fields of all things and creature controls, copied whole, cost more than the comparing). */
static void excl_copy_page(uint8_t *dst, const uint8_t *src, size_t off, size_t n)
{
    const size_t end = off + n;
    for (int i = 0; i < excl_count; i++)
    {
        const struct NsExcl *e = &excl[i];
        const size_t stride = (e->count > 1) ? e->stride : 0;
        const size_t last = e->off + (stride * (e->count - 1)) + e->len;
        if ((end <= e->off) || (off >= last))
            continue;
        /* the elements that overlap the page */
        uint32_t k0 = 0, k1 = 0;
        if (stride > 0)
        {
            k0 = (off >= e->off + e->len) ? (uint32_t)((off - e->off - e->len) / stride + 1) : 0;
            k1 = (uint32_t)min((size_t)(e->count - 1), (end - 1 - e->off) / stride);
        }
        for (uint32_t k = k0; k <= k1; k++)
        {
            const size_t a = e->off + k * stride;
            const size_t lo = max(a, off), hi = min(a + e->len, end);
            if (lo < hi)
                memcpy(dst + lo, src + lo, hi - lo);
        }
    }
}

static void excl_copy(uint8_t *dst, const uint8_t *src)
{
    for (int i = 0; i < excl_count; i++)
    {
        const struct NsExcl *e = &excl[i];
        for (uint32_t k = 0; k < e->count; k++)
        {
            const size_t off = e->off + k * e->stride;
            memcpy(dst + off, src + off, e->len);
        }
    }
}

/** A joined machine's own bytes of `game`, packed (exclusion after exclusion, element after element: excl_total
 *  bytes), kept through what the server sends. save: packed <- base, else base <- packed; the elements within
 *  [off, off + n), or all of them (n == 0). As excl_copy_page, without a buffer the size of the whole state. */
static void excl_pack(uint8_t *packed, uint8_t *base, size_t off, size_t n, TbBool save)
{
    const size_t end = off + n;
    size_t at = 0; /* the exclusion's first element in packed */
    for (int i = 0; i < excl_count; i++)
    {
        const struct NsExcl *e = &excl[i];
        const uint32_t cnt = (e->count > 0) ? e->count : 1;
        const size_t stride = (cnt > 1) ? e->stride : 0;
        const size_t last = e->off + (stride * (cnt - 1)) + e->len;
        if ((n != 0) && ((end <= e->off) || (off >= last)))
        {
            at += e->len * (size_t)cnt;
            continue;
        }
        uint32_t k0 = 0, k1 = cnt - 1;
        if ((n != 0) && (stride > 0))
        {
            k0 = (off >= e->off + e->len) ? (uint32_t)((off - e->off - e->len) / stride + 1) : 0;
            k1 = (uint32_t)min((size_t)(cnt - 1), (end - 1 - e->off) / stride);
        }
        for (uint32_t k = k0; k <= k1; k++)
        {
            const size_t a = e->off + k * stride;
            const size_t lo = (n != 0) ? max(a, off) : a;
            const size_t hi = (n != 0) ? min(a + e->len, end) : a + e->len;
            if (lo >= hi)
                continue;
            uint8_t *p = packed + at + (size_t)k * e->len + (lo - a);
            if (save)
                memcpy(p, base + lo, hi - lo);
            else
                memcpy(base + lo, p, hi - lo);
        }
        at += e->len * (size_t)cnt;
    }
}

/******************************************************************************/
/* record writing (server) */
static void rec_reserve(size_t more)
{
    if (rec_len + more <= rec_cap)
        return;
    size_t cap = (rec_cap == 0) ? (1u << 20) : rec_cap;
    while (cap < rec_len + more)
        cap *= 2;
    uint8_t *nb = (uint8_t *)realloc(rec, cap);
    if (nb == NULL)
    {
        rec_failed = true;
        return;
    }
    rec = nb;
    rec_cap = cap;
}

static void rec_put(const void *p, size_t n)
{
    rec_reserve(n);
    if (rec_failed)
        return;
    memcpy(rec + rec_len, p, n);
    rec_len += n;
}

static void rec_u8(uint8_t v) { rec_put(&v, 1); }

/* a writer of lines that isn't the main thread's record: a stream worker's thing lines */
struct NsWriter {
    uint8_t *buf;
    size_t len, cap;
    TbBool failed;
};

static void w_put(struct NsWriter *w, const void *p, size_t n)
{
    if (w->len + n > w->cap)
    {
        size_t cap = (w->cap == 0) ? (1u << 16) : w->cap;
        while (cap < w->len + n)
            cap *= 2;
        uint8_t *nb = (uint8_t *)realloc(w->buf, cap);
        if (nb == NULL)
        {
            w->failed = true;
            return;
        }
        w->buf = nb;
        w->cap = cap;
    }
    if (w->failed)
        return;
    memcpy(w->buf + w->len, p, n);
    w->len += n;
}

/** diff_page, writing to w (head(w, ctx) writes the entry head). */
static void diff_page_w(struct NsWriter *w, uint8_t *shad, const uint8_t *live, size_t len,
    void (*head)(struct NsWriter *, const void *), const void *ctx)
{
    if (memcmp(shad, live, len) == 0)
        return;
    uint64_t line_mask = 0;
    const int lines = (int)((len + NS_LINE - 1) / NS_LINE);
    for (int ln = 0; ln < lines; ln++)
    {
        const size_t o = (size_t)ln * NS_LINE;
        const size_t n = (o + NS_LINE <= len) ? NS_LINE : len - o;
        if (memcmp(shad + o, live + o, n) != 0)
            line_mask |= (uint64_t)1 << ln;
    }
    head(w, ctx);
    w_put(w, &line_mask, sizeof(line_mask));
    for (int ln = 0; ln < lines; ln++)
    {
        if (((line_mask >> ln) & 1u) == 0)
            continue;
        const size_t o = (size_t)ln * NS_LINE;
        uint8_t word_mask = 0;
        const size_t wm_at = w->len;
        const uint8_t zero = 0;
        w_put(w, &zero, 1);
        for (int k = 0; k < 8; k++)
        {
            const size_t wo = o + (size_t)k * 8;
            if (wo >= len)
                break;
            const size_t wn = (wo + 8 <= len) ? 8 : len - wo;
            if (memcmp(shad + wo, live + wo, wn) == 0)
                continue;
            word_mask |= (uint8_t)(1u << k);
            uint8_t byte_mask = 0;
            uint8_t bytes[8];
            int nb = 0;
            for (size_t b = 0; b < wn; b++)
            {
                if (shad[wo + b] != live[wo + b])
                {
                    byte_mask |= (uint8_t)(1u << b);
                    bytes[nb++] = live[wo + b];
                }
            }
            w_put(w, &byte_mask, 1);
            w_put(w, bytes, (size_t)nb);
        }
        if (!w->failed)
            w->buf[wm_at] = word_mask;
        memcpy(shad + o, live + o, (o + NS_LINE <= len) ? NS_LINE : len - o);
    }
}
static void rec_u32(uint32_t v) { rec_put(&v, 4); }
static void rec_i32(int32_t v) { rec_put(&v, 4); }

/** Appends the lines of one 4 KB page of `live` that differ from `shad` (new bytes), and updates `shad`.
 *  `len` may be short of a page (the end of a region). The entry head (kind and id) is written by `head` only when
 *  something changed. */
static void diff_page(uint8_t *shad, const uint8_t *live, size_t len, void (*head)(const void *), const void *ctx)
{
    if (memcmp(shad, live, len) == 0)
        return;
    uint64_t line_mask = 0;
    const int lines = (int)((len + NS_LINE - 1) / NS_LINE);
    for (int ln = 0; ln < lines; ln++)
    {
        const size_t o = (size_t)ln * NS_LINE;
        const size_t n = (o + NS_LINE <= len) ? NS_LINE : len - o;
        if (memcmp(shad + o, live + o, n) != 0)
            line_mask |= (uint64_t)1 << ln;
    }
    head(ctx);
    rec_put(&line_mask, sizeof(line_mask));
    for (int ln = 0; ln < lines; ln++)
    {
        if (((line_mask >> ln) & 1u) == 0)
            continue;
        const size_t o = (size_t)ln * NS_LINE;
        uint8_t word_mask = 0;
        const size_t wm_at = rec_len;
        rec_u8(0);
        for (int w = 0; w < 8; w++)
        {
            const size_t wo = o + (size_t)w * 8;
            if (wo >= len)
                break;
            const size_t wn = (wo + 8 <= len) ? 8 : len - wo;
            if (memcmp(shad + wo, live + wo, wn) == 0)
                continue;
            word_mask |= (uint8_t)(1u << w);
            uint8_t byte_mask = 0;
            uint8_t bytes[8];
            int nb = 0;
            for (size_t b = 0; b < wn; b++)
            {
                if (shad[wo + b] != live[wo + b])
                {
                    byte_mask |= (uint8_t)(1u << b);
                    bytes[nb++] = live[wo + b];
                }
            }
            rec_u8(byte_mask);
            rec_put(bytes, nb);
        }
        if (!rec_failed)
            rec[wm_at] = word_mask;
        memcpy(shad + o, live + o, (o + NS_LINE <= len) ? NS_LINE : len - o);
    }
}

/* Test switch KFX_NET_FIELDSTATS=1 (streaming study, 2026-11-28): the shared part's changed bytes are put down to the
 * field of struct Game they lie in (and the field of its element, for arrays of structs), by the build's own save
 * tables; the 30 largest go to the log every 200 turns. The shared diff runs on the main thread meanwhile. A changed
 * byte counts 1, a changed 8-byte word 1 more (its byte mask): what the record carries for it, before compression. */
static int fieldstats = -1;
static uint64_t fs_shared_z, fs_shared_zs; /* the shared part compressed (zlib, zstd), summed over the 200 turns */
/* counts by field path ("lish.lights.mappos"; array indices left out), in a small open hash table */
#define FS_SLOTS 4096
static struct FsSlot { uint64_t key; uint64_t count; char path[96]; } *fs_slot;
static TbBool fieldstats_on(void)
{
    if (fieldstats < 0)
    {
        fieldstats = (getenv("KFX_NET_FIELDSTATS") != NULL) ? 1 : 0;
        if (fieldstats)
        {
            fs_slot = (struct FsSlot *)calloc(FS_SLOTS, sizeof(struct FsSlot));
            if (fs_slot == NULL)
                fieldstats = 0;
        }
    }
    return fieldstats > 0;
}

static int fs_find(const struct SaveStructDesc *d, size_t off)
{
    for (uint32_t i = 0; i < d->field_count; i++)
    {
        const struct SaveFieldDesc *f = &d->fields[i];
        if ((off >= f->offset) && (off < (size_t)f->offset + f->mem_size))
            return (int)i;
    }
    return -1;
}

static void fs_add(const char *path, uint64_t cost)
{
    uint64_t h = 1469598103934665603ull;
    for (const char *c = path; *c; c++)
        h = (h ^ (uint8_t)*c) * 1099511628211ull;
    h |= 1;
    for (uint32_t i = 0; i < FS_SLOTS; i++)
    {
        struct FsSlot *sl = &fs_slot[(h + i) & (FS_SLOTS - 1)];
        if (sl->key == 0)
        {
            sl->key = h;
            snprintf(sl->path, sizeof(sl->path), "%s", path);
        }
        if (sl->key == h)
        {
            sl->count += cost;
            return;
        }
    }
}

static void fs_path_of(size_t goff, char *path, size_t room)
{
    int n = 0;
    path[0] = 0;
    const struct SaveStructDesc *d = &save_desc_Game;
    size_t off = goff;
    for (int depth = 0; (depth < 4) && (d != NULL); depth++)
    {
        const int i = fs_find(d, off);
        if (i < 0)
        {
            n += snprintf(path + n, room - n, "%s(gap)", (depth > 0) ? "." : "");
            break;
        }
        const struct SaveFieldDesc *f = &d->fields[i];
        n += snprintf(path + n, room - n, "%s%s", (depth > 0) ? "." : "", f->name);
        if (n >= (int)room - 24)
            break;
        off -= f->offset;
        if ((f->sub == NULL) || (f->sub->size == 0))
            break;
        off %= f->sub->size;
        d = f->sub;
    }
}

static void fs_note(size_t goff, uint64_t cost)
{
    char path[96];
    int n = 0;
    const struct SaveStructDesc *d = &save_desc_Game;
    size_t off = goff;
    for (int depth = 0; (depth < 4) && (d != NULL); depth++)
    {
        const int i = fs_find(d, off);
        if (i < 0)
        {
            n += snprintf(path + n, sizeof(path) - n, "%s(gap)", (depth > 0) ? "." : "");
            break;
        }
        const struct SaveFieldDesc *f = &d->fields[i];
        n += snprintf(path + n, sizeof(path) - n, "%s%s", (depth > 0) ? "." : "", f->name);
        if (n >= (int)sizeof(path) - 24)
            break;
        off -= f->offset;
        if ((f->sub == NULL) || (f->sub->size == 0))
            break;
        off %= f->sub->size;
        d = f->sub;
    }
    fs_add(path, cost);
}

/** Before diff_page of a `game` page: what it is going to send, by field. */
static void fs_page(const uint8_t *shad, const uint8_t *live, size_t off, size_t len)
{
    for (size_t wo = 0; wo < len; wo += 8)
    {
        const size_t wn = (wo + 8 <= len) ? 8 : len - wo;
        if (memcmp(shad + wo, live + wo, wn) == 0)
            continue;
        TbBool first = true;
        for (size_t b = 0; b < wn; b++)
            if (shad[wo + b] != live[wo + b])
            {
                fs_note(off + wo + b, first ? 2 : 1);
                first = false;
            }
    }
}

static void fs_report(void)
{
    uint64_t total = 0;
    for (uint32_t e = 0; e < FS_SLOTS; e++)
        total += fs_slot[e].count;
    char line[3000];
    int n = 0;
    for (int pick = 0; (pick < 40) && (n < (int)sizeof(line) - 140); pick++)
    {
        int best = -1;
        for (uint32_t e = 0; e < FS_SLOTS; e++)
            if ((fs_slot[e].count > 0) && ((best < 0) || (fs_slot[e].count > fs_slot[best].count)))
                best = (int)e;
        if (best < 0)
            break;
        n += snprintf(line + n, sizeof(line) - n, " %s %llu;", fs_slot[best].path,
            (unsigned long long)(fs_slot[best].count / 200));
        fs_slot[best].count = 0;
    }
    SYNCLOG("Thin-client server: field stats, shared bytes a turn before compression (%llu in all; compressed: zlib %llu, "
        "zstd %llu):%s", (unsigned long long)(total / 200), (unsigned long long)(fs_shared_z / 200),
        (unsigned long long)(fs_shared_zs / 200), line);
    fs_shared_z = fs_shared_zs = 0;
    for (uint32_t e = 0; e < FS_SLOTS; e++)
        fs_slot[e].count = 0;
}

struct MemHeadCtx {
    uint8_t region;
    uint32_t page;
};
static void mem_head(const void *ctx)
{
    const struct MemHeadCtx *c = (const struct MemHeadCtx *)ctx;
    rec_u8(NsK_MemLines);
    rec_u8(c->region);
    rec_u32(c->page);
}

/* Test switch KFX_NET_RUNS=1 (server; streaming study, 2026-11-28): the shared part's pages go as runs of changed
 * bytes (NsK_MemRuns) instead of line, word and byte masks, when every streaming client reads them (NS_CAP_RUNS1).
 * At 100 keepers most changed pages of `game` hold a few changed bytes, and the masks and page head were two thirds of
 * the shared part once the server-only fields were left out (KFX_NET_TRIM). */
static TbBool ns_runs_turn; /* this turn's shared part goes as runs */
#define NS_RUNS_GAP 2       /* equal bytes between two changed ones that are sent rather than starting a new run */

static size_t put_varint(uint8_t *o, uint32_t v)
{
    size_t n = 0;
    while (v >= 0x80)
    {
        o[n++] = (uint8_t)(v | 0x80);
        v >>= 7;
    }
    o[n++] = (uint8_t)v;
    return n;
}

/** The runs of one page (len <= NS_PAGE) into out (room 5 * NS_PAGE): head written by the caller first. Returns the
 *  body's length, 0 when nothing changed; the shadow takes the live bytes. */
static size_t runs_encode(uint8_t *out, uint8_t *shad, const uint8_t *live, size_t len)
{
    if (memcmp(shad, live, len) == 0)
        return 0;
    /* first the runs into a list, then their count, then the runs */
    static __thread uint16_t rs[NS_PAGE / 2 + 1], rl[NS_PAGE / 2 + 1];
    uint32_t nr = 0;
    size_t i = 0;
    while (i < len)
    {
        if (shad[i] == live[i])
        {
            i++;
            continue;
        }
        size_t j = i + 1, last = i;
        while (j < len)
        {
            if (shad[j] != live[j])
                last = j;
            else if (j - last > NS_RUNS_GAP)
                break;
            j++;
        }
        rs[nr] = (uint16_t)i;
        rl[nr] = (uint16_t)(last - i + 1);
        nr++;
        i = last + 1;
    }
    size_t n = put_varint(out, nr), prev_end = 0;
    for (uint32_t k = 0; k < nr; k++)
    {
        n += put_varint(out + n, (uint32_t)(rs[k] - prev_end));
        n += put_varint(out + n, rl[k]);
        memcpy(out + n, live + rs[k], rl[k]);
        n += rl[k];
        prev_end = (size_t)rs[k] + rl[k];
    }
    memcpy(shad, live, len);
    return n;
}

static size_t runs_head(uint8_t *o, uint8_t region, uint32_t page)
{
    o[0] = NsK_MemRuns;
    o[1] = region;
    return 2 + put_varint(o + 2, page);
}

static void diff_page_runs(uint8_t *shad, const uint8_t *live, size_t len, uint8_t region, uint32_t page)
{
    static uint8_t body[5 * NS_PAGE + 16];
    uint8_t head[8];
    const size_t bn = runs_encode(body, shad, live, len);
    if (bn == 0)
        return;
    rec_put(head, runs_head(head, region, page));
    rec_put(body, bn);
}

struct PageHeadCtx {
    int32_t cx, cy;
    uint32_t page;
};
static void page_head(const void *ctx)
{
    const struct PageHeadCtx *c = (const struct PageHeadCtx *)ctx;
    rec_u8(NsK_PageLines);
    rec_i32(c->cx);
    rec_i32(c->cy);
    rec_u32(c->page);
}

/* parts of `game` no client needs, skipped whole when diffing (they are excluded too, or unused) */
struct NsSkip {
    size_t off, len;
};
static struct NsSkip skips[16];
static int skip_count;
// The region addresses and skip ranges are fixed at start. The plan contains offsets only.
static TbBool shared_plan_ready;
static int shared_plan = -1;
static int local_diff_test = -1;
#define SKIP_FIELD(field) do { if (skip_count < 16) { skips[skip_count].off = offsetof(struct Game, field); \
    skips[skip_count].len = sizeof(((struct Game *)0)->field); skip_count++; } } while (0)

static void skips_setup(void)
{
    shared_plan_ready = false;
    const char *mode = getenv("KFX_NET_PAGEPLAN");
    shared_plan = mode ? atoi(mode) : 0;
    if (getenv("KFX_TEST_LOOPBACK"))
        SYNCLOG("Shared page plan active %d", shared_plan);
    skip_count = 0;
    SKIP_FIELD(conf);
    SKIP_FIELD(computer);
    SKIP_FIELD(computer_task);
    SKIP_FIELD(script);
    SKIP_FIELD(navigation_map);
    SKIP_FIELD(things_data); /* per client */
    SKIP_FIELD(cctrl_data);  /* per client too (2026-11-09): its own creatures' and those of the things it has */
    if (world_paged)
    {
        /* the chunked world keeps its map in pages; the flat arrays are left behind */
        SKIP_FIELD(map);
        SKIP_FIELD(slabmap);
        SKIP_FIELD(slab_ext_data);
        SKIP_FIELD(slab_ext_data_initial);
    }
}

static size_t skipped_end(size_t off, size_t n)
{
    for (int i = 0; i < skip_count; i++)
    {
        if ((off >= skips[i].off) && (off + n <= skips[i].off + skips[i].len))
            return skips[i].off + skips[i].len;
    }
    return 0;
}

/** Are all elements of an array (things, creature controls) on this page unused, now and as the clients have them? */
static TbBool page_elements_idle(const uint8_t *live, const uint8_t *shad, size_t off, size_t n, size_t arr_off,
    size_t elem_size, uint32_t count, size_t flag_off, uint32_t flag_mask, size_t flag_size)
{
    if ((off < arr_off) || (off + n > arr_off + (size_t)count * elem_size))
        return false; /* not inside the array: diffed */
    const size_t first = (off - arr_off) / elem_size, last = (off + n - 1 - arr_off) / elem_size;
    for (size_t e = first; e <= last; e++)
    {
        const size_t fo = arr_off + e * elem_size + flag_off;
        uint32_t a = 0, b = 0;
        memcpy(&a, live + fo, flag_size);
        memcpy(&b, shad + fo, flag_size);
        if (((a | b) & flag_mask) != 0)
            return false;
    }
    return true;
}

static void diff_region(int r)
{
    const struct NsRegionDef *rd = &regions[r];
    if ((rd->base == NULL) || (shadow[r] == NULL))
        return;
    for (size_t off = 0; off < rd->len; off += NS_PAGE)
    {
        const size_t n = (off + NS_PAGE <= rd->len) ? NS_PAGE : rd->len - off;
        if (r == NsR_Game && skipped_end(off, n))
            continue;
        if (shadow_page_zero_same(r, off, n))
            continue; /* (zeros, and zeros on its clients: nothing to send) */
        if (r == NsR_Game)
        {
            /* a page that holds the first or last bytes of the things: those bytes go per client */
            const size_t t1 = offsetof(struct Game, things_data), t2 = t1 + sizeof(game.things_data);
            if ((off < t2) && (off + n > t1))
            {
                const size_t a = max(off, t1), b = min(off + n, t2);
                memcpy(shadow[r] + a, rd->base + a, b - a);
            }
            if (page_elements_idle(rd->base, shadow[r], off, n, offsetof(struct Game, things_data), sizeof(struct Thing),
                    THINGS_COUNT, offsetof(struct Thing, alloc_flags), TAlF_Exists, sizeof(((struct Thing *)0)->alloc_flags)))
                continue;
            if (page_elements_idle(rd->base, shadow[r], off, n, offsetof(struct Game, cctrl_data),
                    sizeof(struct CreatureControl), CREATURES_COUNT, offsetof(struct CreatureControl, creature_control_flags),
                    CCFlg_Exists, sizeof(((struct CreatureControl *)0)->creature_control_flags)))
                continue;
        }
        if (r == NsR_Game)
            excl_copy_page(shadow[r], rd->base, off, n); /* never sent */
        struct MemHeadCtx c = {(uint8_t)r, (uint32_t)(off / NS_PAGE)};
        stats_pages_compared++;
        const size_t before = rec_len;
        if ((r == NsR_Game) && fieldstats_on())
            fs_page(shadow[r] + off, rd->base + off, off, n);
        if (ns_runs_turn)
            diff_page_runs(shadow[r] + off, rd->base + off, n, c.region, c.page);
        else
            diff_page(shadow[r] + off, rd->base + off, n, mem_head, &c);
        if (rec_len != before)
            stats_pages_changed++;
        int part = NsP_Statics;
        if (r == NsR_Game)
        {
            part = NsP_Game;
            if ((off >= offsetof(struct Game, things_data)) && (off < offsetof(struct Game, things_data) + sizeof(game.things_data)))
                part = NsP_Things;
            else if ((off >= offsetof(struct Game, cctrl_data)) && (off < offsetof(struct Game, cctrl_data) + sizeof(game.cctrl_data)))
                part = NsP_Cctrl;
        }
        stats_part[part] += rec_len - before;
    }
}

/******************************************************************************/
/* The shared part and the chunk pages on the job threads (2026-11-09): the entries (4 KB pages of the regions, loaded
 * chunk pages) are cut into pieces of consecutive entries; each piece is written into its own writer by whichever
 * thread takes it, and the pieces are joined in order, so the record is byte for byte the serial one. */
#define NS_PIECES 64
struct NsPiece {
    struct NsWriter w;
    uint32_t compared, changed;
    uint64_t part[NsP_Count];
};
static struct NsPiece ns_piece[NS_PIECES];
struct NsMemEntry {
    uint8_t r;
    uint32_t off;
};
static struct NsMemEntry *mem_entry;
static uint32_t mem_entry_count, mem_entry_cap;
static uint32_t piece_count, piece_size;

static void mem_head_w(struct NsWriter *w, const void *ctx)
{
    const struct MemHeadCtx *c = (const struct MemHeadCtx *)ctx;
    const uint8_t k = NsK_MemLines;
    w_put(w, &k, 1);
    w_put(w, &c->region, 1);
    w_put(w, &c->page, 4);
}

/** One 4 KB page of region r into a piece: diff_region's loop body. */
static void diff_region_page_w(struct NsPiece *pc, int r, size_t off)
{
    const struct NsRegionDef *rd = &regions[r];
    const size_t n = (off + NS_PAGE <= rd->len) ? NS_PAGE : rd->len - off;
    if (shadow_page_zero_same(r, off, n))
        return; /* (zeros, and zeros on its clients: nothing to send) */
    if (r == NsR_Game)
    {
        const size_t t1 = offsetof(struct Game, things_data), t2 = t1 + sizeof(game.things_data);
        if ((off < t2) && (off + n > t1))
        {
            const size_t a = max(off, t1), b = min(off + n, t2);
            memcpy(shadow[r] + a, rd->base + a, b - a);
        }
        if (page_elements_idle(rd->base, shadow[r], off, n, offsetof(struct Game, things_data), sizeof(struct Thing),
                THINGS_COUNT, offsetof(struct Thing, alloc_flags), TAlF_Exists, sizeof(((struct Thing *)0)->alloc_flags)))
            return;
        if (page_elements_idle(rd->base, shadow[r], off, n, offsetof(struct Game, cctrl_data),
                sizeof(struct CreatureControl), CREATURES_COUNT, offsetof(struct CreatureControl, creature_control_flags),
                CCFlg_Exists, sizeof(((struct CreatureControl *)0)->creature_control_flags)))
            return;
        // Compare before walking every exclusion. Do not skip changed-to-zero pages.
        if (shared_plan && memcmp(shadow[r] + off, rd->base + off, n) == 0)
        {
            pc->compared++;
            return;
        }
        excl_copy_page(shadow[r], rd->base, off, n);
    }
    struct MemHeadCtx c = {(uint8_t)r, (uint32_t)(off / NS_PAGE)};
    pc->compared++;
    const size_t before = pc->w.len;
    if (ns_runs_turn)
    {
        static __thread uint8_t body[5 * NS_PAGE + 16];
        uint8_t head[8];
        const size_t bn = runs_encode(body, shadow[r] + off, rd->base + off, n);
        if (bn > 0)
        {
            w_put(&pc->w, head, runs_head(head, c.region, c.page));
            w_put(&pc->w, body, bn);
        }
    }
    else
        diff_page_w(&pc->w, shadow[r] + off, rd->base + off, n, mem_head_w, &c);
    if (pc->w.len != before)
        pc->changed++;
    int part = NsP_Statics;
    if (r == NsR_Game)
    {
        part = NsP_Game;
        if ((off >= offsetof(struct Game, things_data)) && (off < offsetof(struct Game, things_data) + sizeof(game.things_data)))
            part = NsP_Things;
        else if ((off >= offsetof(struct Game, cctrl_data)) && (off < offsetof(struct Game, cctrl_data) + sizeof(game.cctrl_data)))
            part = NsP_Cctrl;
    }
    pc->part[part] += pc->w.len - before;
}

static void pieces_reset(uint32_t entries, uint32_t per_piece)
{
    piece_count = min((uint32_t)NS_PIECES, max(1u, entries / per_piece));
    piece_size = (entries + piece_count - 1) / max(1u, piece_count);
    for (uint32_t p = 0; p < piece_count; p++)
    {
        ns_piece[p].w.len = 0;
        ns_piece[p].w.failed = false;
        ns_piece[p].compared = 0;
        ns_piece[p].changed = 0;
        memset(ns_piece[p].part, 0, sizeof(ns_piece[p].part));
    }
}

static void diff_regions_job(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    (void)thread;
    (void)args;
    for (uint32_t p = start; p < end; p++)
    {
        const uint32_t e1 = p * piece_size, e2 = min(e1 + piece_size, mem_entry_count);
        for (uint32_t e = e1; e < e2; e++)
            diff_region_page_w(&ns_piece[p], mem_entry[e].r, mem_entry[e].off);
    }
}

static void prepare_shared_pages(void)
{
    mem_entry_count = 0;
    for (int r = 0; r < NsR_Count; r++)
    {
        if ((regions[r].base == NULL) || (shadow[r] == NULL))
            continue;
        for (size_t off = 0; off < regions[r].len; off += NS_PAGE)
        {
            /* Exclude whole pages before scheduling or reading them. The
             * two boundary pages can also carry shared fields, so keep
             * those unless the entire remaining page is excluded. */
            if (r == NsR_Game)
            {
                const size_t n = min((size_t)NS_PAGE, regions[r].len - off);
                const size_t end = skipped_end(off, n);
                if (end)
                {
                    if (n == NS_PAGE)
                        off = (end / NS_PAGE - 1) * NS_PAGE;
                    continue;
                }
            }
            if (mem_entry_count >= mem_entry_cap)
            {
                const uint32_t cap = (mem_entry_cap == 0) ? 16384 : mem_entry_cap * 2;
                struct NsMemEntry *grown = (struct NsMemEntry *)realloc(mem_entry, sizeof(struct NsMemEntry) * cap);
                if (grown == NULL)
                {
                    rec_failed = true;
                    return;
                }
                mem_entry = grown;
                mem_entry_cap = cap;
            }
            mem_entry[mem_entry_count].r = (uint8_t)r;
            mem_entry[mem_entry_count].off = (uint32_t)off;
            mem_entry_count++;
        }
    }
    shared_plan_ready = true;
}

/** Every page still checks current bytes. Only the list of eligible offsets is reused. */
static void diff_regions_parallel(void)
{
    if (!shared_plan || !shared_plan_ready)
        prepare_shared_pages();
    if (rec_failed)
        return;
    pieces_reset(mem_entry_count, 16);
    kfx_parallel_for(piece_count, 1, diff_regions_job, NULL);
    for (uint32_t p = 0; p < piece_count; p++)
    {
        struct NsPiece *pc = &ns_piece[p];
        if (pc->w.failed)
            rec_failed = true;
        if (pc->w.len > 0)
            rec_put(pc->w.buf, pc->w.len);
        stats_pages_compared += pc->compared;
        stats_pages_changed += pc->changed;
        for (int k = 0; k < NsP_Count; k++)
            stats_part[k] += pc->part[k];
    }
}

static struct NsPageShadow **page_slot(int32_t cx, int32_t cy)
{
    const uint32_t h = ((uint32_t)cx * 73856093u) ^ ((uint32_t)cy * 19349663u);
    struct NsPageShadow **pp = &page_shadows[h % NS_PAGE_BUCKETS];
    while ((*pp != NULL) && (((*pp)->cx != cx) || ((*pp)->cy != cy)))
        pp = &(*pp)->next;
    return pp;
}

static uint8_t page_tmp[NS_PG_SIZE];

/** Is the page as the clients have it? The map blocks' chain heads don't count (each client rebuilds its chains), so
 *  the shadow takes the live ones first. */
static TbBool page_unchanged(const struct WorldPage *pg, uint8_t *sh)
{
    struct MapRecord *smap = (struct MapRecord *)sh;
    TbBool same = true;
    for (int i = 0; i < WP_CHUNK_STL_CELLS; i++)
    {
        smap[i].block.mapwho = pg->map[i].mapwho;
        if (!same)
            continue; // still update every chain head before taking the delta
        same = memcmp(&smap[i].block, &pg->map[i], sizeof(struct Map)) == 0;
        for (int j = 0; j < PLAYER_MASK_WORDS - 1; j++)
            if (smap[i].revealed_hi[j] != (pg->visibility[j] ? pg->visibility[j]->words[i] : 0))
                same = false;
    }
    if (!same) return false;
    sh += NS_PG_MAP;
    if (memcmp(sh, pg->stat_light, NS_PG_STAT) != 0) return false;
    sh += NS_PG_STAT;
    if (memcmp(sh, pg->lightness, NS_PG_LIGHT) != 0) return false;
    sh += NS_PG_LIGHT;
    if (memcmp(sh, pg->slab, NS_PG_SLAB) != 0) return false;
    sh += NS_PG_SLAB;
    if (memcmp(sh, pg->ext, NS_PG_EXT) != 0) return false;
    sh += NS_PG_EXT;
    return memcmp(sh, pg->ext_initial, NS_PG_EXT) == 0;
}

/** A page's shadow brought up to date before a client gets it whole (it wasn't compared while no client had it). */
static void page_fresh(struct NsPageShadow *ps)
{
    if (!ps->stale)
        return;
    struct WorldPage *pg = wp_page(ps->cx, ps->cy);
    if (pg != NULL)
        page_gather(pg, ps->data);
    ps->stale = 0;
}

static void diff_pages(void)
{
    if (!world_paged)
        return;
    page_pass++;
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
    {
        struct NsPageShadow **pp = page_slot(pg->cx, pg->cy);
        if ((*pp != NULL) && !numask_any((*pp)->known))
        {
            /* no client has it: compared when one gets it (page_fresh) */
            (*pp)->stale = 1;
            (*pp)->seen = page_pass;
            continue;
        }
        if ((*pp != NULL) && page_unchanged(pg, (*pp)->data))
        {
            (*pp)->seen = page_pass;
            continue;
        }
        page_gather(pg, page_tmp);
        if (*pp == NULL)
        {
            /* a new page: each client gets it whole when it is in its area */
            struct NsPageShadow *ps = (struct NsPageShadow *)calloc(1, sizeof(struct NsPageShadow) + NS_PG_SIZE);
            if (ps == NULL)
            {
                rec_failed = true;
                return;
            }
            ps->cx = pg->cx;
            ps->cy = pg->cy;
            memcpy(ps->data, page_tmp, NS_PG_SIZE);
            *pp = ps;
        } else
        {
            (*pp)->diff_off = (uint32_t)rec_len;
            for (size_t off = 0; off < NS_PG_SIZE; off += NS_PAGE)
            {
                struct PageHeadCtx c = {pg->cx, pg->cy, (uint32_t)(off / NS_PAGE)};
                const size_t n = (off + NS_PAGE <= NS_PG_SIZE) ? NS_PAGE : NS_PG_SIZE - off;
                diff_page((*pp)->data + off, page_tmp + off, n, page_head, &c);
            }
            (*pp)->diff_len = (uint32_t)(rec_len - (*pp)->diff_off);
            (*pp)->diff_pass = page_pass;
        }
        (*pp)->seen = page_pass;
    }
    /* pages the server let go */
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
    {
        struct NsPageShadow **pp = &page_shadows[b];
        while (*pp != NULL)
        {
            if ((*pp)->seen != page_pass)
            {
                struct NsPageShadow *gone = *pp;
                if (numask_any(gone->known) && (gone_count < NS_GONE_MAX))
                {
                    gone_pages[gone_count].cx = gone->cx;
                    gone_pages[gone_count].cy = gone->cy;
                    gone_pages[gone_count].known = gone->known;
                    gone_count++;
                }
                *pp = gone->next;
                free(gone);
                continue;
            }
            pp = &(*pp)->next;
        }
    }
}

struct NsPageWork {
    struct WorldPage *pg;
    struct NsPageShadow *ps;
    uint32_t off, len;
    uint8_t changed;
};
static struct NsPageWork *page_work;
static uint32_t page_work_count, page_work_cap;
static uint8_t *page_tmp_of[64]; /* a gather buffer for each job thread */

static void page_head_w(struct NsWriter *w, const void *ctx)
{
    const struct PageHeadCtx *c = (const struct PageHeadCtx *)ctx;
    const uint8_t k = NsK_PageLines;
    w_put(w, &k, 1);
    w_put(w, &c->cx, 4);
    w_put(w, &c->cy, 4);
    w_put(w, &c->page, 4);
}

static void diff_pages_job(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    (void)args;
    uint8_t *tmp = page_tmp_of[thread];
    for (uint32_t p = start; p < end; p++)
    {
        struct NsWriter *w = &ns_piece[p].w;
        const uint32_t e1 = p * piece_size, e2 = min(e1 + piece_size, page_work_count);
        for (uint32_t e = e1; e < e2; e++)
        {
            struct NsPageWork *pw = &page_work[e];
            if (page_unchanged(pw->pg, pw->ps->data))
                continue;
            page_gather(pw->pg, tmp);
            pw->off = (uint32_t)w->len;
            for (size_t off = 0; off < NS_PG_SIZE; off += NS_PAGE)
            {
                struct PageHeadCtx c = {pw->pg->cx, pw->pg->cy, (uint32_t)(off / NS_PAGE)};
                const size_t n = (off + NS_PAGE <= NS_PG_SIZE) ? NS_PAGE : NS_PG_SIZE - off;
                diff_page_w(w, pw->ps->data + off, tmp + off, n, page_head_w, &c);
            }
            pw->len = (uint32_t)(w->len - pw->off);
            pw->changed = 1;
        }
    }
}

/** diff_pages on the job threads: the same record, shadows and bookkeeping. */
static void diff_pages_parallel(void)
{
    if (!world_paged)
        return;
    page_pass++;
    const int threads = min(kfx_job_threads(), 64);
    for (int t = 0; t < threads; t++)
    {
        if (page_tmp_of[t] == NULL)
            page_tmp_of[t] = (uint8_t *)malloc(NS_PG_SIZE);
        if (page_tmp_of[t] == NULL)
        {
            rec_failed = true;
            return;
        }
    }
    /* first, in list order: pages no client has, new pages (whole, no lines), and the work list */
    page_work_count = 0;
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
    {
        struct NsPageShadow **pp = page_slot(pg->cx, pg->cy);
        if ((*pp != NULL) && !numask_any((*pp)->known))
        {
            (*pp)->stale = 1;
            (*pp)->seen = page_pass;
            continue;
        }
        if (*pp == NULL)
        {
            struct NsPageShadow *ps = (struct NsPageShadow *)calloc(1, sizeof(struct NsPageShadow) + NS_PG_SIZE);
            if (ps == NULL)
            {
                rec_failed = true;
                return;
            }
            ps->cx = pg->cx;
            ps->cy = pg->cy;
            page_gather(pg, ps->data);
            ps->seen = page_pass;
            *pp = ps;
            continue;
        }
        (*pp)->seen = page_pass;
        if (page_work_count >= page_work_cap)
        {
            const uint32_t cap = (page_work_cap == 0) ? 1024 : page_work_cap * 2;
            struct NsPageWork *grown = (struct NsPageWork *)realloc(page_work, sizeof(struct NsPageWork) * cap);
            if (grown == NULL)
            {
                rec_failed = true;
                return;
            }
            page_work = grown;
            page_work_cap = cap;
        }
        struct NsPageWork *pw = &page_work[page_work_count++];
        pw->pg = pg;
        pw->ps = *pp;
        pw->off = pw->len = 0;
        pw->changed = 0;
    }
    /* the pages that may have changed, on the job threads; their lines joined in list order */
    pieces_reset(page_work_count, 4);
    kfx_parallel_for(piece_count, 1, diff_pages_job, NULL);
    for (uint32_t p = 0; p < piece_count; p++)
    {
        struct NsPiece *pc = &ns_piece[p];
        if (pc->w.failed)
            rec_failed = true;
        const size_t base = rec_len;
        if (pc->w.len > 0)
            rec_put(pc->w.buf, pc->w.len);
        const uint32_t e1 = p * piece_size, e2 = min(e1 + piece_size, page_work_count);
        for (uint32_t e = e1; e < e2; e++)
        {
            struct NsPageWork *pw = &page_work[e];
            if (!pw->changed)
                continue;
            pw->ps->diff_off = (uint32_t)(base + pw->off);
            pw->ps->diff_len = pw->len;
            pw->ps->diff_pass = page_pass;
        }
    }
    /* pages the server let go (as diff_pages) */
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
    {
        struct NsPageShadow **pp = &page_shadows[b];
        while (*pp != NULL)
        {
            if ((*pp)->seen != page_pass)
            {
                struct NsPageShadow *gone = *pp;
                if (numask_any(gone->known) && (gone_count < NS_GONE_MAX))
                {
                    gone_pages[gone_count].cx = gone->cx;
                    gone_pages[gone_count].cy = gone->cy;
                    gone_pages[gone_count].known = gone->known;
                    gone_count++;
                }
                *pp = gone->next;
                free(gone);
                continue;
            }
            pp = &(*pp)->next;
        }
    }
}

/******************************************************************************/
/* Test hook KFX_NET_PARCHECK=n: every n turns the job threads' work is done twice, on the same state, by the job
 * threads and by the serial code, and the two compared byte for byte (record, shadows, page bookkeeping, thing hashes);
 * the serial result is kept. */
static int parcheck_every = -1;
static uint32_t parcheck_runs, parcheck_bad;

static TbBool parcheck_turn(void)
{
    if (parcheck_every < 0)
    {
        const char *v = getenv("KFX_NET_PARCHECK");
        parcheck_every = (v != NULL) ? max(1, atoi(v)) : 0;
    }
    return (parcheck_every > 0) && (kfx_job_threads() > 1) && ((game.play_gameturn % (GameTurn)parcheck_every) == 0);
}

static void parcheck_note(const char *what, TbBool same, size_t a, size_t b)
{
    parcheck_runs++;
    if (!same)
    {
        parcheck_bad++;
        WARNLOG("Thin-client server: parallel check at turn %lu: %s DIFFERENT (%u bytes on the job threads, %u serial)",
            (unsigned long)game.play_gameturn, what, (unsigned)a, (unsigned)b);
    }
    if ((parcheck_runs % 30) == 0)
        SYNCLOG("Thin-client server: parallel checks: %u done, %u different", (unsigned)parcheck_runs, (unsigned)parcheck_bad);
}

static void parcheck_shared(void)
{
    uint8_t *bk[NsR_Count] = {NULL};
    for (int r = 0; r < NsR_Count; r++)
    {
        if ((regions[r].base == NULL) || (shadow[r] == NULL))
            continue;
        bk[r] = (uint8_t *)malloc(regions[r].len);
        if (bk[r] == NULL)
        {
            for (int k = 0; k < r; k++)
                free(bk[k]);
            diff_regions_parallel();
            return;
        }
        memcpy(bk[r], shadow[r], regions[r].len);
    }
    const size_t a0 = rec_len;
    diff_regions_parallel();
    const size_t a1 = rec_len;
    uint64_t hp[NsR_Count] = {0};
    for (int r = 0; r < NsR_Count; r++)
    {
        if (bk[r] == NULL)
            continue;
        hp[r] = XXH3_64bits(shadow[r], regions[r].len);
        memcpy(shadow[r], bk[r], regions[r].len);
        free(bk[r]);
    }
    for (int r = 0; r < NsR_Count; r++)
        diff_region(r);
    const size_t b1 = rec_len;
    TbBool same = ((a1 - a0) == (b1 - a1)) && (memcmp(rec + a0, rec + a1, a1 - a0) == 0);
    for (int r = 0; r < NsR_Count; r++)
        if ((regions[r].base != NULL) && (shadow[r] != NULL))
            same = same && (XXH3_64bits(shadow[r], regions[r].len) == hp[r]);
    memmove(rec + a0, rec + a1, b1 - a1); /* the serial record, which the shadows now match */
    rec_len = a0 + (b1 - a1);
    parcheck_note("shared part", same, a1 - a0, b1 - a1);
}

static void free_shadow_list(struct NsPageShadow *n)
{
    while (n != NULL)
    {
        struct NsPageShadow *next = n->next;
        free(n);
        n = next;
    }
}

static void parcheck_pages(void)
{
    static struct NsPageShadow *real[NS_PAGE_BUCKETS], *par[NS_PAGE_BUCKETS];
    memcpy(real, page_shadows, sizeof(real));
    /* the job threads work on a copy of the shadows */
    TbBool ok = true;
    for (int b = 0; (b < NS_PAGE_BUCKETS) && ok; b++)
    {
        struct NsPageShadow **tail = &page_shadows[b];
        *tail = NULL;
        for (struct NsPageShadow *n = real[b]; n != NULL; n = n->next)
        {
            struct NsPageShadow *c = (struct NsPageShadow *)malloc(sizeof(struct NsPageShadow) + NS_PG_SIZE);
            if (c == NULL)
            {
                ok = false;
                break;
            }
            memcpy(c, n, sizeof(struct NsPageShadow) + NS_PG_SIZE);
            c->next = NULL;
            *tail = c;
            tail = &c->next;
        }
    }
    if (!ok)
    {
        for (int b = 0; b < NS_PAGE_BUCKETS; b++)
            free_shadow_list(page_shadows[b]);
        memcpy(page_shadows, real, sizeof(real));
        diff_pages_parallel();
        return;
    }
    const int gone0 = gone_count;
    const size_t a0 = rec_len;
    diff_pages_parallel();
    const size_t a1 = rec_len;
    const uint32_t pass_par = page_pass;
    memcpy(par, page_shadows, sizeof(par));
    memcpy(page_shadows, real, sizeof(real));
    gone_count = gone0;
    diff_pages();
    const size_t b1 = rec_len;
    TbBool same = ((a1 - a0) == (b1 - a1)) && (memcmp(rec + a0, rec + a1, a1 - a0) == 0);
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
    {
        const struct NsPageShadow *x = par[b], *y = page_shadows[b];
        for (; (x != NULL) && (y != NULL); x = x->next, y = y->next)
        {
            same = same && (x->cx == y->cx) && (x->cy == y->cy) && (x->stale == y->stale) &&
                (memcmp(&x->known, &y->known, sizeof(x->known)) == 0) && ((x->seen == pass_par) == (y->seen == page_pass)) &&
                ((x->diff_pass == pass_par) == (y->diff_pass == page_pass)) &&
                (memcmp(x->data, y->data, NS_PG_SIZE) == 0);
            if ((x->diff_pass == pass_par) && (y->diff_pass == page_pass))
                same = same && (x->diff_off - a0 == y->diff_off - a1) && (x->diff_len == y->diff_len);
        }
        same = same && (x == NULL) && (y == NULL);
        free_shadow_list(par[b]);
    }
    /* the serial record, its pages' places moved with it */
    memmove(rec + a0, rec + a1, b1 - a1);
    rec_len = a0 + (b1 - a1);
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
        for (struct NsPageShadow *y = page_shadows[b]; y != NULL; y = y->next)
            if (y->diff_pass == page_pass)
                y->diff_off -= (uint32_t)(a1 - a0);
    parcheck_note("chunk pages", same, a1 - a0, b1 - a1);
}

static void free_page_shadows(void)
{
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
    {
        while (page_shadows[b] != NULL)
        {
            struct NsPageShadow *n = page_shadows[b]->next;
            free(page_shadows[b]);
            page_shadows[b] = n;
        }
    }
}

static void rec_begin(uint32_t flags)
{
    rec_len = 0;
    rec_failed = false;
    struct NsHeader h = {NS_MAGIC, (uint32_t)game.play_gameturn, flags};
    rec_put(&h, sizeof(h));
}

/** The clients the stream goes to: seated users other than the host, and spectators, that are logged in. */
/* test switch KFX_NET_SIMCLIENTS=N: simulated clients on free spectator slots (records made, compressed, not sent) */
static NetUserMask sim_mask;
static int sim_wanted = -1;
static ThingIndex sim_follow[MAX_NET_CONNECTIONS];

static NetUserId simcheck_client; /* KFX_NET_SIMCHECK: below */

static NetUserMask client_mask(void)
{
    NetUserMask m = numask_none();
    for (NetUserId id = SERVER_ID + 1; id < MAX_NET_CONNECTIONS; id++)
    {
        if (IsUserActive(id))
            numask_add(&m, id);
    }
    if (sim_wanted < 0)
    {
        const char *v = getenv("KFX_NET_SIMCLIENTS");
        sim_wanted = (v != NULL) ? max(0, min(atoi(v), MAX_NET_SPECTATORS)) : 0;
    }
    /* a real client taking a slot ends the simulated one there; free spectator slots fill up to the number asked
       (the self-check stops if it was that one: its copy was made for the simulated client) */
    if ((simcheck_client >= 0) && numask_has(m, simcheck_client) && numask_has(sim_mask, simcheck_client))
    {
        SYNCLOG("Thin-client server: a real client took the self-checked slot %d; the self-check stops", (int)simcheck_client);
        simcheck_client = -2;
    }
    sim_mask = numask_andnot(sim_mask, m);
    for (NetUserId id = MAX_NET_USERS; (id < MAX_NET_CONNECTIONS) && (numask_count(sim_mask) < sim_wanted); id++)
    {
        if (!numask_has(m, id) && !numask_has(sim_mask, id))
        {
            numask_add(&sim_mask, id);
            sim_follow[id] = 0;
        }
    }
    return numask_or(m, sim_mask);
}

/* KFX_NET_SIMCHECK=1: the first simulated client's things, as a client would have them */
static struct Thing *simcheck_things;
static NetUserId simcheck_client = -1;
static uint32_t simcheck_bad, simcheck_turns;
/* the creature controls per client (below): the game region's pages wholly inside cctrl_data */
#define NS_CC_OFF (offsetof(struct Game, cctrl_data))
#define NS_CC_LEN (sizeof(game.cctrl_data))
#define NS_CC_SIZE (sizeof(struct CreatureControl))
#define NS_CC_PAGE_FIRST ((uint32_t)((NS_CC_OFF + NS_PAGE - 1) / NS_PAGE))
#define NS_CC_PAGE_END ((uint32_t)((NS_CC_OFF + NS_CC_LEN) / NS_PAGE))
#define NS_CC_PAGES (NS_CC_PAGE_END - NS_CC_PAGE_FIRST)
/* KFX_NET_SIMCHECK: the creature controls as the checked client has them (from its keyframe and its lines) */
static uint8_t *simcheck_cc;

/* zstd with trained dictionaries (2026-11-09): only to clients that said they read it (NETMSG_STATE_CAPS after each
   keyframe; a keyframe forgets it, so a client that reconnects in the slot starts on zlib); the others, and every
   keyframe, zlib (KFX_NET_KFZSTD: keyframes too, for a client that asked; see NS_CAP_KFZ1) */
#define NS_CAP_ZSTD1 0x1u           /* zstd with the dictionaries 17001 (shared part) and 17002 (own part) */
#define NS_WIRE_ZSTD 0x80000000u    /* in NsWire.raw_len */
#define NS_CAP_DUAL1 0x2u           /* takes each turn twice: reliably, and an unreliable copy (the first to come is used) */
#define NS_CAP_ROLES1 NETSTATE_CAP_ROLES /* reads NETMSG_ROLES (2026-11-10) */
/* the game state's layout (2026-11-11): things of 196 bytes, the wind shots' lists in Game.wind_nodes. A client
   without it has things of 2244 bytes: it can't use this server's state (its keyframe check says so in its log only),
   so the server turns it away as a different version */
#define NS_CAP_LAYOUT2 0x8u
/* after the caps word (audit 2026-11-28): "LAY1", the client's sizeof(struct Game) and its page payload size */
#define NS_LAYOUT_MAGIC 0x3159414Cu
#define NS_WIRE_COPY 0x40000000u    /* in NsWire.raw_len: this is the unreliable copy of a turn */
#define NS_ZSTD_LEVEL 3
static uint32_t ns_caps[MAX_NET_CONNECTIONS];
static uint8_t ns_caps_changes[MAX_NET_CONNECTIONS]; /* changes since its last keyframe */
/* Keyframes in zstd (2026-11-28; on by default on a server, KFX_NET_KFZSTD=0 turns it off). A keyframe clears what a client
   reads (above), so a client says before each keyframe that the NEXT one may be zstd: NS_CAP_KFZ1 in the caps it sends
   at level start, before it asks for a keyframe and after each keyframe. The server keeps that apart (kf_zcaps), uses
   it for one keyframe and forgets it, and forgets it when the slot gets a new occupant: an older client never says it
   and always gets zlib. A new client's first keyframe waits up to NS_KF_CAPS_WAIT turns for its caps. */
#define NS_CAP_KFZ1 0x10u           /* its next keyframe may be zstd with the own-part dictionary */
#define NS_KF_CAPS_WAIT 20
static TbBool kf_zcaps[MAX_NET_CONNECTIONS];     /* said NS_CAP_KFZ1 since its last keyframe */
static TbBool kf_use_zstd[MAX_NET_CONNECTIONS];  /* the keyframe being made for it is zstd */
static GameTurn kf_caps_wait[MAX_NET_CONNECTIONS]; /* a new client's first keyframe waits for its caps until this turn */
/* KSC-M keyframes (net_kscm.c, 2026-11-28; on by default on a server, KFX_NET_KFKSC=0 turns it off): the same handshake with
   NS_CAP_KFM1. The body carries a hash of the save tables it was made with: a client of another build refuses it, asks
   for a keyframe again and stops saying NS_CAP_KFM1 (client_kscm_refused). */
#define NS_CAP_KFM1 0x20u           /* its next keyframe may be KSC-M */
#define NS_CAP_RUNS1 0x40u          /* reads NsK_MemRuns (KFX_NET_RUNS, 2026-11-28) */
#define NS_CAP_TIMING 0x80u
#define NS_WIRE_TIMING 0x80000000u /* comp_len high bit, cleared before length checks */
#define NS_WIRE_KSCM 0x20000000u    /* in NsWire.raw_len: the record is a KSC-M body */
static TbBool kf_mcaps[MAX_NET_CONNECTIONS];     /* said NS_CAP_KFM1 since its last keyframe */
static TbBool kf_use_kscm[MAX_NET_CONNECTIONS];  /* the keyframe being made for it is KSC-M */
static TbBool client_kscm_ready, client_kscm_refused;
static TbBool kf_kscm_switch(void)
{
    static int on = -1;
    if (on < 0)
        on = ((getenv("KFX_NET_KFKSC") != NULL) && (atoi(getenv("KFX_NET_KFKSC")) <= 0)) ? 0 : 1; /* (on unless =0) */
    return on != 0;
}
/** This game's Endless release, after the layout in the caps (audit 2026-12-16 MP-1: every release logs in as KeeperFX
 *  1.4.0.5593, and a hotfix keeps struct Game's size, so a friend on 31 played a 31.1 world with mismatched code):
 *  FNV-1a of "Endless <release>". Test switch KFX_NET_TESTRELEASE=1: as a client of another release. */
static uint32_t ns_release_hash(void)
{
    uint32_t h = 2166136261u;
    for (const char *s = NET_ENDLESS_TAG; *s != '\0'; s++)
    {
        h ^= (uint8_t)*s;
        h *= 16777619u;
    }
    return (getenv("KFX_NET_TESTRELEASE") != NULL) ? (h ^ 0x5A5A5A5Au) : h;
}

/** A client says what it reads (after each keyframe, and before one: level start, asking for one). KFX_NET_NOZSTD=1:
 *  zlib only, as older clients; KFX_NET_NOKSCM=1: no KSC-M keyframes. */
static void client_send_caps(void)
{
    const TbBool zstd = (getenv("KFX_NET_NOZSTD") == NULL);
    const TbBool kscm = zstd && client_kscm_ready && !client_kscm_refused && (getenv("KFX_NET_NOKSCM") == NULL);
    const uint32_t timing = !builtin_server_playing() && !network_user_is_spectator(netstate.my_id)
        ? NS_CAP_TIMING : 0;
    const uint32_t caps = timing | (zstd ? (NS_CAP_ZSTD1 | NS_CAP_KFZ1) : 0u) | (kscm ? NS_CAP_KFM1 : 0u) |
        ((getenv("KFX_NET_NODUAL") != NULL) ? 0u : NS_CAP_DUAL1) | NS_CAP_ROLES1 | NETSTATE_CAP_PROFILE |
        ((getenv("KFX_NET_OLDLAYOUT") != NULL) ? 0u : NS_CAP_LAYOUT2) | /* test hook: as an older client says */
        ((getenv("KFX_NET_NORUNS") != NULL) ? 0u : NS_CAP_RUNS1);
    /* and the size of what the stream copies (audit 2026-11-28): a client of another release, whose struct Game is
       another size, is turned away by the server; it used to wait for ever on keyframes it could not use (its log
       said "a different version", its screen nothing; World List servers and their players run any release).
       Older servers read the first 4 bytes only. Test switch KFX_NET_TESTLAYOUT=1: as a client of another release. */
    const uint32_t layout[4] = {NS_LAYOUT_MAGIC,
        (uint32_t)sizeof(struct Game) + ((getenv("KFX_NET_TESTLAYOUT") != NULL) ? 8u : 0u), (uint32_t)NS_PG_SIZE,
        ns_release_hash()}; /* (older servers read the first three) */
    char *wp = begin_net_message(NETMSG_STATE_CAPS);
    memcpy(wp, &caps, 4);
    memcpy(wp + 4, layout, sizeof(layout));
    send_message_buffer(SERVER_ID, wp + 4 + sizeof(layout));
}

static TbBool kf_zstd_switch(void)
{
    static int on = -1;
    if (on < 0)
        on = ((getenv("KFX_NET_KFZSTD") != NULL) && (atoi(getenv("KFX_NET_KFZSTD")) <= 0)) ? 0 : 1; /* (on unless =0) */
    return on != 0;
}
static ZSTD_CDict *ns_cdict_shared, *ns_cdict_own;
static ZSTD_DDict *ns_ddict_shared, *ns_ddict_own;
static __thread ZSTD_CCtx *ns_cctx;
static __thread ZSTD_DCtx *ns_dctx;
static uint8_t *shared_zs;                       /* the turn's shared part in zstd (when a client reads it) */
static size_t shared_zs_len, shared_zs_cap, shared_zs_raw;
static uint32_t stats_zstd_records, stats_zstd_bytes, stats_copy_bytes;

static TbBool ns_zstd_ready(void)
{
    if (ns_cdict_shared == NULL)
        ns_cdict_shared = ZSTD_createCDict(ns_zdict_shared, ns_zdict_shared_len, NS_ZSTD_LEVEL);
    if (ns_cdict_own == NULL)
        ns_cdict_own = ZSTD_createCDict(ns_zdict_own, ns_zdict_own_len, NS_ZSTD_LEVEL);
    return (ns_cdict_shared != NULL) && (ns_cdict_own != NULL);
}

/** zstd with a dictionary (thread-safe: each thread its own context; the dictionaries are read only). */
static TbBool ns_zstd_compress(uint8_t *dst, size_t *dst_len, const uint8_t *src, size_t len, const ZSTD_CDict *cdict)
{
    if ((cdict == NULL) || ((ns_cctx == NULL) && ((ns_cctx = ZSTD_createCCtx()) == NULL)))
        return false;
    const size_t n = ZSTD_compress_usingCDict(ns_cctx, dst, *dst_len, src, len, cdict);
    if (ZSTD_isError(n))
        return false;
    *dst_len = n;
    return true;
}

static TbBool ns_zstd_decompress(uint8_t *dst, size_t room, const uint8_t *src, size_t len, TbBool shared, size_t *out)
{
    if (shared && (ns_ddict_shared == NULL))
        ns_ddict_shared = ZSTD_createDDict(ns_zdict_shared, ns_zdict_shared_len);
    if (!shared && (ns_ddict_own == NULL))
        ns_ddict_own = ZSTD_createDDict(ns_zdict_own, ns_zdict_own_len);
    const ZSTD_DDict *dd = shared ? ns_ddict_shared : ns_ddict_own;
    if ((dd == NULL) || ((ns_dctx == NULL) && ((ns_dctx = ZSTD_createDCtx()) == NULL)))
        return false;
    const size_t n = ZSTD_decompress_usingDDict(ns_dctx, dst, room, src, len, dd);
    if (ZSTD_isError(n))
        return false;
    *out = n;
    return true;
}

void netstate_server_caps(NetUserId source, const char *buffer, size_t size)
{
    if ((source <= SERVER_ID) || (source >= MAX_NET_CONNECTIONS) || (size < 4))
        return;
    uint32_t caps;
    memcpy(&caps, buffer, 4);
    if ((caps & NS_CAP_LAYOUT2) == 0)
    {
        WARNLOG("Thin-client server: user %d is an older version (its game state has another layout): turned away", (int)source);
        if ((netstate.sp != NULL) && (netstate.sp->drop_user != NULL))
            netstate.sp->drop_user(source, NetJoin_Version);
        return;
    }
    if (size >= 4 + 3 * sizeof(uint32_t))
    {
        uint32_t layout[3];
        memcpy(layout, buffer + 4, sizeof(layout));
        if ((layout[0] == NS_LAYOUT_MAGIC) && ((layout[1] != (uint32_t)sizeof(struct Game)) || (layout[2] != (uint32_t)NS_PG_SIZE)))
        {
            /* another release (audit 2026-11-28): its game state can't take this server's */
            WARNLOG("Thin-client server: user %d's game state is %u bytes with pages of %u (here %u and %u): another version, "
                "turned away", (int)source, (unsigned)layout[1], (unsigned)layout[2], (unsigned)sizeof(struct Game),
                (unsigned)NS_PG_SIZE);
            server_admin_log("warn", "%s runs another version of the game: turned away", netstate.users[source].name);
            if ((netstate.sp != NULL) && (netstate.sp->drop_user != NULL))
                netstate.sp->drop_user(source, NetJoin_Version);
            return;
        }
        /* and the Endless release (audit 2026-12-16 MP-1): a client of an earlier build sends no fourth word */
        uint32_t release = 0;
        if (size >= 4 + 4 * sizeof(uint32_t))
            memcpy(&release, buffer + 4 + 3 * sizeof(uint32_t), sizeof(release));
        if ((layout[0] == NS_LAYOUT_MAGIC) && (release != ns_release_hash()))
        {
            WARNLOG("Thin-client server: user %d runs another Endless release (%s here): turned away", (int)source,
                NET_ENDLESS_TAG);
            server_admin_log("warn", "%s runs another version of the game: turned away", netstate.users[source].name);
            if ((netstate.sp != NULL) && (netstate.sp->drop_user != NULL))
                netstate.sp->drop_user(source, NetJoin_Version);
            return;
        }
    }
    if ((caps & NS_CAP_ZSTD1) && !ns_zstd_ready())
        caps &= ~NS_CAP_ZSTD1;
    kf_zcaps[source] = ((caps & NS_CAP_KFZ1) != 0) && ((caps & NS_CAP_ZSTD1) != 0);
    kf_mcaps[source] = ((caps & NS_CAP_KFM1) != 0);
    kf_caps_wait[source] = 0; /* (it has spoken: its first keyframe waits no longer) */
    caps &= ~(NS_CAP_KFZ1 | NS_CAP_KFM1); /* (not lasting caps: they are for the next keyframe) */
    /* a client says its caps once or twice a connection; one that flips them on and on wrote a log line and got the
       roles table every time (audit 2026-11-21): after eight changes its caps stay as they are */
    if ((ns_caps[source] != caps) && (ns_caps_changes[source] >= 8))
        return;
    if (ns_caps[source] != caps)
        ns_caps_changes[source]++;
    if (ns_caps[source] != caps)
        SYNCLOG("Thin-client server: user %d reads%s%s", (int)source, (caps & NS_CAP_ZSTD1) ? " zstd with the dictionaries" : " zlib only",
            (caps & NS_CAP_DUAL1) ? ", and takes each turn's unreliable copy too" : "");
    if (ns_caps[source] != caps)
        server_roles_caps_changed(source); /* it gets the roles table again */
    ns_caps[source] = caps;
}

uint32_t netstate_client_caps(NetUserId user)
{
    return ((user >= 0) && (user < MAX_NET_CONNECTIONS)) ? ns_caps[user] : 0;
}

/** The turn's shared part in zstd, when a streaming client reads it. */
static void compress_shared_zstd(const uint8_t *buf, size_t len, NetUserMask clients)
{
    shared_zs_raw = 0;
    TbBool any = false;
    for (NetUserId c = 0; (c < MAX_NET_CONNECTIONS) && !any; c++)
        any = numask_has(clients, c) && ((ns_caps[c] & NS_CAP_ZSTD1) != 0);
    if (!any || (len == 0) || !ns_zstd_ready())
        return;
    const int64_t t0 = get_time_tick_ns();
    size_t room = ZSTD_compressBound(len);
    if (shared_zs_cap < room)
    {
        uint8_t *grown = (uint8_t *)realloc(shared_zs, room);
        if (grown == NULL)
            return;
        shared_zs = grown;
        shared_zs_cap = room;
    }
    if (!ns_zstd_compress(shared_zs, &room, buf, len, ns_cdict_shared))
        return;
    shared_zs_len = room;
    shared_zs_raw = len;
    stats_t[NsT_Compress] += get_time_tick_ns() - t0;
}
static void simcheck_apply(const uint8_t *from, const uint8_t *to);
static void simcheck_compare(NetUserId c);

static TbBool sim_client(NetUserId c)
{
    return (c >= 0) && (c < MAX_NET_CONNECTIONS) && numask_has(sim_mask, c);
}

/** A simulated client's view: the creature it follows, the k-th one of the creature list when it has none. */
static TbBool sim_view(NetUserId c, MapSubtlCoord *vx, MapSubtlCoord *vy)
{
    struct Thing *thing = thing_get(sim_follow[c]);
    if (!thing_exists(thing) || (thing->class_id != TCls_Creature))
    {
        const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
        int k = (int)c - MAX_NET_USERS;
        long guard = 0;
        thing = INVALID_THING;
        for (long i = slist->index; (i > 0) && (guard++ <= (long)slist->count);)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t))
                break;
            i = t->next_of_class;
            thing = t;
            if (k-- <= 0)
                break;
        }
        if (!thing_exists(thing))
            return false;
        sim_follow[c] = thing->index;
    }
    *vx = thing->mappos.x.stl.num;
    *vy = thing->mappos.y.stl.num;
    return true;
}

/** A client's area. */
struct NsInterest {
    TbBool all;                 /* spectators, and a player whose map is open */
    PlayerNumber plyr;
    TbBool fog;                 /* a player: only what its keeper (or its ally) has revealed */
    PlayerBitFlags vision;      /* the players whose revealed ground counts for it */
    TbBool view, heart;
    int32_t vcx, vcy, hcx, hcy; /* chunks */
    uint8_t in_hand[(THINGS_COUNT+7)/8]; /* this keeper and visible allied creatures */
};

static TbBool fog_filter_on(void);
static void fog_forget_user(NetUserId c);

/* Held things still have coordinates at the pickup site. Index the
 * visible hands once per viewer, not once for every thing in limbo. */
static void include_hand(struct NsInterest *in, PlayerNumber holder, NetUserId user)
{
    const struct Dungeon *d = get_players_num_dungeon(holder);
    if (dungeon_invalid(d)) return;
    const TbBool guest = hh_guest(user);
    const ThingIndex *items = guest ? game.hh_items[user] : d->things_in_hand;
    const int count = guest ? game.hh_count[user] : d->num_things_in_hand;
    for (int j=0; j<min(count,MAX_THINGS_IN_HAND); ++j) {
        const unsigned i=items[j];
        if (i>0 && i<THINGS_COUNT && (holder==in->plyr || game.things_data[i].class_id==TCls_Creature))
            in->in_hand[i>>3] |= (uint8_t)(1u << (i&7));
    }
}

static TbBool in_visible_hand(const struct NsInterest *in, ThingIndex i)
{
    return (in->in_hand[i>>3] & (1u << (i&7))) != 0;
}

static void interest_of(NetUserId c, struct NsInterest *in)
{
    memset(in, 0, sizeof(*in));
    in->plyr = PLAYER_NONE;
    if (sim_client(c))
    {
        /* Exercise the real spectator stream without attaching a network peer. */
        const char *check = getenv("KFX_NET_SIMCHECK");
        if (check && !strcmp(check, "watch"))
        {
            in->all = true;
            return;
        }
        MapSubtlCoord vx, vy;
        if (sim_view(c, &vx, &vy))
        {
            in->view = true;
            in->vcx = vx / WP_CHUNK_STL;
            in->vcy = vy / WP_CHUNK_STL;
        }
        return;
    }
    if ((c < 0) || (c >= MAX_NET_USERS))
    {
        /* a joiner not seated yet gets no ground and no other things until it has its seat; seatless watchers of a full
           world the whole world, as before (audit 2026-11-21: every joiner was sent the whole world unfogged) */
        in->all = !fog_filter_on() || thin_user_watching(c);
        return;
    }
    in->plyr = get_net_user_player_number(c);
    const struct UserState *ustate = get_user_state(c);
    if ((in->plyr >= 0) && !user_state_invalid(ustate) && fog_filter_on())
    {
        in->fog = true;
        in->vision = get_player_vision_mask(in->plyr);
        if (world_debug_player_sees_all(in->plyr))
            in->fog = false; /* (the debug menu, cheats on: the fog off for this player, on its machine and here) */
    }
    if ((in->plyr < 0) || user_state_invalid(ustate))
    {
        in->all = !fog_filter_on(); /* (a seat being handed over: nothing meanwhile) */
        return;
    }
    include_hand(in,in->plyr,get_player_primary_user(get_player(in->plyr)));
    if (hh_shared(in->plyr)) {
        for (NetUserId user=0; user<MAX_NET_USERS; ++user)
            if (game.user_states[user].player_id==in->plyr && hh_guest(user))
                include_hand(in,in->plyr,user);
    }
    if (world_mode_active() && get_user_view_type(c)==PVT_DungeonTop) {
        for (NetUserId user=0; user<MAX_NET_USERS; ++user) {
            const struct UserState *u=&game.user_states[user];
            const PlayerNumber p=u->player_id;
            if (p>=0 && p<PLAYERS_COUNT && p!=in->plyr && u->mouse_on_map && u->view_type==PVT_DungeonTop &&
                players_are_mutual_allies(in->plyr,p))
                include_hand(in,p,user);
        }
    }
    if (get_user_view_type(c) == PVT_MapScreen)
    {
        in->all = true; /* every loaded page, through the fog filter */
        return;
    }
    MapSubtlCoord vx = ustate->dungeon_camera.x / COORD_PER_STL, vy = ustate->dungeon_camera.y / COORD_PER_STL;
    const struct Thing *ctrl = thing_get(ustate->controlled_thing_idx);
    if ((ustate->controlled_thing_idx > 0) && thing_exists(ctrl))
    {
        const struct HellhoundMember *m = (c > SERVER_ID && c < MAX_NET_USERS) ? &game.hh_members[c] : NULL;
        vx = m && m->carrier ? coord_subtile(m->hand_x) : ctrl->mappos.x.stl.num;
        vy = m && m->carrier ? coord_subtile(m->hand_y) : ctrl->mappos.y.stl.num;
    }
    in->view = true;
    in->vcx = vx / WP_CHUNK_STL;
    in->vcy = vy / WP_CHUNK_STL;
    const struct Thing *heart = find_players_dungeon_heart(in->plyr);
    if (thing_exists(heart))
    {
        in->heart = true;
        in->hcx = heart->mappos.x.stl.num / WP_CHUNK_STL;
        in->hcy = heart->mappos.y.stl.num / WP_CHUNK_STL;
    }
}

/* The temporary camera needs the throne even for distant keepers. Limit
 * the exception to pages touching the shot. Do not add these to fog_near. */
static TbBool lion_page(int32_t cx,int32_t cy)
{
    if (!game.lion_scene) return false;
    const int x=game.lion_x/COORD_PER_STL, y=game.lion_y/COORD_PER_STL;
    return cx>=(x-24)/WP_CHUNK_STL && cx<=(x+24)/WP_CHUNK_STL &&
           cy>=(y-24)/WP_CHUNK_STL && cy<=(y+24)/WP_CHUNK_STL;
}

static TbBool chunk_in_interest(const struct NsInterest *in, int32_t cx, int32_t cy)
{
    if (lion_page(cx,cy)) return true;
    if (in->all)
        return true;
    if (in->view && (abs(cx - in->vcx) <= NS_VIEW_CHUNKS) && (abs(cy - in->vcy) <= NS_VIEW_CHUNKS))
        return true;
    return in->heart && (abs(cx - in->hcx) <= NS_HEART_CHUNKS) && (abs(cy - in->hcy) <= NS_HEART_CHUNKS);
}

/******************************************************************************/
/* Fog of war in the stream (anti-cheat). A player's game draws only what its keeper has revealed, but a changed game
 * could draw everything it is sent. So a player is sent:
 *  - a chunk's page only when its keeper (or its ally) has revealed something in that chunk or in one beside it
 *    (the chunks round its own heart always): a changed game sees at most one chunk past what the keeper has seen;
 *  - a thing that is not its own only when it stands on revealed ground, and an enemy's trap only once it is
 *    revealed.
 * Spectators and simulated test clients get everything. KFX_NET_NOFOG=1 turns the filter off (for comparing). */
static TbBool fog_filter_on(void)
{
    static int on = -1;
    if (on < 0)
    {
        const char *v = getenv("KFX_NET_NOFOG");
        on = ((v != NULL) && (atoi(v) != 0)) ? 0 : 1;
    }
    return on != 0;
}

/** The players that have revealed something in a loaded chunk: one map block a slab is looked at. */
static PlayerBitFlags fog_players_of_chunk(int32_t cx, int32_t cy)
{
    PlayerBitFlags players = pmask_none();
    const struct WorldPage *pg = wp_page(cx, cy);
    if (pg != NULL)
        for (int sy = 1; sy < WP_CHUNK_STL; sy += STL_PER_SLB)
            for (int sx = 1; sx < WP_CHUNK_STL; sx += STL_PER_SLB)
                players = pmask_or(players, wp_visibility(pg, sy * WP_CHUNK_STL + sx));
    return players;
}

/** Once a turn (main thread): a share of the pages have their revealed-by set looked up again; a new page at once. */
static void fog_refresh_pages(void)
{
    if (!fog_filter_on())
        return;
    const uint32_t phase = (uint32_t)game.play_gameturn & 7;
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
    {
        for (struct NsPageShadow *ps = page_shadows[b]; ps != NULL; ps = ps->next)
        {
            const uint32_t h = ((uint32_t)ps->cx * 31u + (uint32_t)ps->cy * 17u) & 7;
            if ((h == phase) || !ps->fog_looked)
            {
                ps->fog_players = fog_players_of_chunk(ps->cx, ps->cy);
                ps->fog_looked = 1;
            }
        }
    }
}

static TbBool fog_chunk_revealed_to(int32_t cx, int32_t cy, PlayerBitFlags vision)
{
    const struct NsPageShadow *ps = *page_slot(cx, cy);
    return (ps != NULL) && pmask_intersects(ps->fog_players, vision);
}

/** A client's pages (main thread, before its record is made): the ones in its area that it may not have yet are
 *  looked at again; once a page is allowed it stays allowed (revealed ground stays revealed). */
static void fog_update_client(NetUserId c, const struct NsInterest *in)
{
    if (!in->fog)
        return;
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
    {
        for (struct NsPageShadow *ps = page_shadows[b]; ps != NULL; ps = ps->next)
        {
            if (numask_has(ps->fog_near, c) || !chunk_in_interest(in, ps->cx, ps->cy))
                continue;
            TbBool near = false;
            for (int dy = -1; (dy <= 1) && !near; dy++)
                for (int dx = -1; (dx <= 1) && !near; dx++)
                    near = fog_chunk_revealed_to(ps->cx + dx, ps->cy + dy, in->vision);
            if (near)
                numask_add(&ps->fog_near, c);
        }
    }
}

/** May this client have this page? */
static TbBool fog_page_ok(const struct NsInterest *in, const struct NsPageShadow *ps, NetUserId c)
{
    if (!in->fog || lion_page(ps->cx,ps->cy) || numask_has(ps->fog_near, c))
        return true;
    return in->heart && (abs(ps->cx - in->hcx) <= NS_HEART_CHUNKS) && (abs(ps->cy - in->hcy) <= NS_HEART_CHUNKS);
}

/** May this client have this thing (one that is not its own)? */
static TbBool fog_thing_ok(const struct NsInterest *in, const struct Thing *t)
{
    if (!in->fog || pmask_has(in->vision, t->owner))
        return true;
    /* All players fighting in the shared World Boss arena always see each other's creatures and the boss. */
    if ((in->plyr >= 0) && world_boss_player_away(in->plyr) && world_apart_thing(t))
        return true;
    if ((t->class_id == TCls_Trap) && !t->trap.revealed)
        return false;
    if (game.lion_scene && abs(t->mappos.x.val-game.lion_x)<24*COORD_PER_STL &&
        abs(t->mappos.y.val-game.lion_y)<24*COORD_PER_STL) return true;
    return map_block_revealed_to_players(get_map_block_at(t->mappos.x.stl.num, t->mappos.y.stl.num), in->vision);
}

/** A user left or its seat has a new occupant: nothing is allowed to it any more. */
static void fog_forget_user(NetUserId c)
{
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
        for (struct NsPageShadow *ps = page_shadows[b]; ps != NULL; ps = ps->next)
            numask_del(&ps->fog_near, c);
}

static TbBool thing_in_interest(const struct NsInterest *in, const struct Thing *t)
{
    return chunk_in_interest(in, t->mappos.x.stl.num / WP_CHUNK_STL, t->mappos.y.stl.num / WP_CHUNK_STL);
}

/** A hero of a day raid on this client's keeper (world_daynight.c), wherever it is (2026-12-09): the keeper's game draws
 *  its raiders on the minimap and the map from the moment they land, blinking, as single player always did. Raiders land
 *  40 to 105 slabs out on ground the keeper hasn't seen, beyond the area a client is sent and under the fog filter
 *  (D44, D45), so once single player became a client of its built-in server the dots never showed ("raiders no longer
 *  spawn", audit 2026-12-09). Only that keeper's raiders, and no ground with them: the rest of the fog stays. */
static TbBool raider_for_client(const struct NsInterest *in, const struct Thing *t)
{
    if ((in->plyr < 0) || (t->owner != PLAYER_GOOD) || (t->class_id != TCls_Creature))
        return false;
    return world_raid_hero_target(t) == in->plyr;
}

static TbBool prisoner_of_client(const struct NsInterest *in, const struct Thing *t)
{
    if ((in->plyr < 0) || (t->class_id != TCls_Creature) || (t->owner == in->plyr) || !creature_is_kept_in_prison(t))
        return false;
    const struct Room *room = get_room_thing_is_on(t);
    return !room_is_invalid(room) && (room->owner == in->plyr);
}

/** Whether a client gets a live thing: its own, one in its area, its keeper's raiders, or one in its hand (a body
 *  carried out of it). */
static TbBool thing_relevant(const struct NsInterest *in, const struct Thing *t)
{
    if (t->owner == in->plyr)
        return true;
    if ((in->plyr >= 0) && world_boss_player_away(in->plyr) && world_apart_thing(t))
        return true;
    if (raider_for_client(in, t) || prisoner_of_client(in, t))
        return true;
    if ((in->all || thing_in_interest(in, t)) && fog_thing_ok(in, t))
        return true;
    return (in->plyr >= 0) && ((t->alloc_flags & TAlF_IsInLimbo) != 0) && in_visible_hand(in,t->index);
}

static void crec_put(const void *p, size_t n)
{
    if (crec_len + n > crec_cap)
    {
        size_t cap = (crec_cap == 0) ? (1u << 20) : crec_cap;
        while (cap < crec_len + n)
            cap *= 2;
        uint8_t *nb = (uint8_t *)realloc(crec, cap);
        if (nb == NULL)
        {
            crec_failed = true;
            return;
        }
        crec = nb;
        crec_cap = cap;
    }
    memcpy(crec + crec_len, p, n);
    crec_len += n;
}

/** Compresses a record and sends it reliably to one client. */
/** zlib at Z_BEST_SPEED, as compress2 makes it, but with one stream kept and reset for each record: setting a
 *  stream up costs more than compressing a turn's record. */
static TbBool ns_compress(uint8_t *dst, uLongf *dst_len, const uint8_t *src, size_t len)
{
    /* libdeflate at level 1: zlib's format (clients of any version read it), about twice as fast; each thread keeps
       its own compressor (2026-11-09) */
    size_t n = (size_t)*dst_len;
    if (!kfx_zlib_compress(dst, &n, src, len, 1))
        return false;
    *dst_len = (uLongf)n;
    return true;
}

/** A state message (made by send_record, or by a keyframe worker) to one client, reliably. */
static void send_state_message(const char *msg, size_t total, NetUserId c)
{
    const int64_t t0 = get_time_tick_ns();
    if (!sim_client(c))
        send_to_active_peers(1, NetSend_Reliable, msg, total, numask_of(c));
    stats_bytes += (uint32_t)total;
    stats_records++;
    stats_t[NsT_Send] += get_time_tick_ns() - t0;
}

static void send_record(const uint8_t *buf, size_t len, NetUserId c)
{
    uLongf comp_len = kfx_zlib_bound(len);
    char *msg = (char *)malloc(1 + sizeof(struct NsWire) + comp_len);
    if (msg == NULL)
        return;
    int64_t t0 = get_time_tick_ns();
    if (!ns_compress((uint8_t *)(msg + 1 + sizeof(struct NsWire)), &comp_len, buf, len))
    {
        free(msg);
        return;
    }
    const int64_t t1 = get_time_tick_ns();
    stats_t[NsT_Compress] += t1 - t0;
    t0 = t1;
    msg[0] = NETMSG_STATE_TURN;
    struct NsWire w = {(uint32_t)len, (uint32_t)comp_len, 0, 0};
    memcpy(msg + 1, &w, sizeof(w));
    const size_t total = 1 + sizeof(struct NsWire) + comp_len;
    if (!sim_client(c))
        send_to_active_peers(1, NetSend_Reliable, msg, total, numask_of(c));
    stats_bytes += (uint32_t)total;
    stats_records++;
    free(msg);
    stats_t[NsT_Send] += get_time_tick_ns() - t0;
}

/* the turn's shared part, compressed once (send_split_record) */
static uint8_t *shared_z;
static size_t shared_z_len, shared_z_cap, shared_z_raw;

/** Compresses the first `len` bytes of the turn's record, the part every client's record starts with. */
static TbBool compress_shared(const uint8_t *buf, size_t len)
{
    const int64_t t0 = get_time_tick_ns();
    uLongf comp_len = kfx_zlib_bound(len);
    if (shared_z_cap < comp_len)
    {
        uint8_t *grown = (uint8_t *)realloc(shared_z, comp_len);
        if (grown == NULL)
            return false;
        shared_z = grown;
        shared_z_cap = comp_len;
    }
    if (!ns_compress(shared_z, &comp_len, buf, len))
        return false;
    shared_z_len = comp_len;
    shared_z_raw = len;
    stats_t[NsT_Compress] += get_time_tick_ns() - t0;
    return true;
}


/******************************************************************************/
/* keyframes, compressed off the main thread */
/* A keyframe is the whole state, about 55 MB before compression. Compressing it on the main thread took the
   server's turn about 140 ms, a hitch every player saw when someone joined. The record is still made on the main
   thread (the state as it is that turn); a worker thread compresses it. Until it is sent, the client's turn records
   are held, and then go after it, in order (the reliable channel keeps the order). */
#define NS_KF_JOBS 3     /* each holds a keyframe and its compressed copy: about 110 MB */
#define NS_KF_PAGES_BYTES ((size_t)224 << 20) /* a keyframe takes pages up to this size (records may be 256 MiB) */
#define NS_PAGE_ADDS_TURN 128 /* pages added to one client's record in a turn at most (~8.6 MB); the rest next turn */
#define NS_KF_PER_TURN 2 /* keyframes started a turn */
struct NsKfJob {
    SDL_Thread *thread;
    SDL_AtomicInt done;
    NetUserId client;
    uint32_t gen;
    GameTurn turn;
    uint8_t *raw;
    size_t raw_len;
    char *msg;
    size_t msg_len;
    int64_t build_ns, compress_ns;
    TbBool zstd;               /* zstd level 1 with the own-part dictionary (KFX_NET_KFZSTD; the client reads zstd) */
    TbBool kscm;               /* KSC-M (KFX_NET_KFKSC; the client said it reads it) */
    int check;                 /* KFX_NET_KSCMCHECK: 1 decoded back the same, 2 not */
    int used;                  /* what it went as: 0 zlib, 1 zstd, 2 KSC-M */
};
static struct NsKfJob kf_jobs[NS_KF_JOBS];
/* Test switch KFX_NET_KFZSTD=1 (research prototype 2026-11-28): a keyframe for a client that reads zstd goes as zstd
   level 1 with the own-part dictionary instead of zlib: such clients already read any record marked NS_WIRE_ZSTD with
   that dictionary, so nothing changes for them. libdeflate took 330-400 ms a keyframe on a worker. */
static ZSTD_CDict *ns_cdict_kf;
static TbBool kf_zstd_wanted(NetUserId c)
{
    /* (decided as the keyframe was built: the client's caps are cleared there) */
    if (!kf_use_zstd[c] || !ns_zstd_ready())
        return false;
    if (ns_cdict_kf == NULL)
        ns_cdict_kf = ZSTD_createCDict(ns_zdict_own, ns_zdict_own_len, 1);
    return ns_cdict_kf != NULL;
}
struct NsHeld {
    struct NsHeld *next;
    size_t len;
    uint8_t data[];
};
static struct {
    uint32_t gen;              /* bumped by each keyframe made for the client: an older one still compressing is dropped */
    TbBool waiting;            /* its newest keyframe isn't sent yet: its turn records are held */
    struct NsHeld *held, *held_tail;
} kf_cl[MAX_NET_CONNECTIONS];
/* the first turn a client may get its next keyframe: one every NS_KF_GAP turns at most, whatever it asks */
#define NS_KF_GAP 40
static GameTurn kf_next_turn[MAX_NET_CONNECTIONS];
static GameTurn kf_last_turn[MAX_NET_CONNECTIONS]; /* the last keyframe's turn */
static uint8_t kf_streak[MAX_NET_CONNECTIONS];     /* keyframes close together: the gap doubles with each */

/** zlib's format at its fastest level in a message; thread-safe (each thread has its own compressor). */
static char *make_state_message(const uint8_t *raw, size_t len, size_t *msg_len, TbBool zstd, TbBool kscm, int *used)
{
    *used = 0;
    if ((zstd || kscm) && (len > (256u << 20)))
        return NULL;
    if (kscm)
    {
        uint8_t *body = NULL;
        size_t bl = 0;
        char *km = NULL;
        if (kscm_encode(raw, len, &body, &bl))
            km = (char *)malloc(1 + sizeof(struct NsWire) + bl);
        if (km != NULL)
        {
            km[0] = NETMSG_STATE_TURN;
            struct NsWire kw = {(uint32_t)len | NS_WIRE_KSCM, (uint32_t)bl, 0, 0};
            memcpy(km + 1, &kw, sizeof(kw));
            memcpy(km + 1 + sizeof(kw), body, bl);
            *msg_len = 1 + sizeof(struct NsWire) + bl;
            free(body);
            *used = 2;
            return km;
        }
        free(body); /* (it couldn't be made: zstd or zlib, as the client also reads) */
    }
    uLongf comp_len = zstd ? (uLongf)ZSTD_COMPRESSBOUND(len) : kfx_zlib_bound(len);
    char *msg = (char *)malloc(1 + sizeof(struct NsWire) + comp_len);
    if (msg == NULL)
        return NULL;
    if (zstd)
    {
        size_t zl = comp_len;
        if (!ns_zstd_compress((uint8_t *)(msg + 1 + sizeof(struct NsWire)), &zl, raw, len, ns_cdict_kf))
        {
            free(msg);
            return NULL;
        }
        msg[0] = NETMSG_STATE_TURN;
        struct NsWire zw = {(uint32_t)len | NS_WIRE_ZSTD, (uint32_t)zl, 0, 0};
        memcpy(msg + 1, &zw, sizeof(zw));
        *msg_len = 1 + sizeof(struct NsWire) + zl;
        *used = 1;
        return msg;
    }
    if (!ns_compress((uint8_t *)(msg + 1 + sizeof(struct NsWire)), &comp_len, raw, len))
    {
        free(msg);
        return NULL;
    }
    msg[0] = NETMSG_STATE_TURN;
    struct NsWire w = {(uint32_t)len, (uint32_t)comp_len, 0, 0};
    memcpy(msg + 1, &w, sizeof(w));
    *msg_len = 1 + sizeof(struct NsWire) + comp_len;
    return msg;
}

static int kf_worker(void *data)
{
    struct NsKfJob *job = (struct NsKfJob *)data;
    const uint64_t t0 = SDL_GetTicksNS();
    job->msg = make_state_message(job->raw, job->raw_len, &job->msg_len, job->zstd, job->kscm, &job->used);
    job->compress_ns = (int64_t)(SDL_GetTicksNS() - t0);
    job->check = 0;
    if ((job->used == 2) && (job->msg != NULL) && (getenv("KFX_NET_KSCMCHECK") != NULL))
    {
        /* test hook: the body decoded again here and compared with the record (logged by kf_poll) */
        uint8_t *back = (uint8_t *)malloc(job->raw_len);
        job->check = 2;
        if ((back != NULL) && kscm_decode((const uint8_t *)job->msg + 1 + sizeof(struct NsWire), job->msg_len - 1 - sizeof(struct NsWire),
            back, job->raw_len) && (memcmp(back, job->raw, job->raw_len) == 0))
            job->check = 1;
        free(back);
    }
    free(job->raw);
    job->raw = NULL;
    SDL_SetAtomicInt(&job->done, 1);
    return 0;
}

static void held_drop(NetUserId c)
{
    while (kf_cl[c].held != NULL)
    {
        struct NsHeld *h = kf_cl[c].held;
        kf_cl[c].held = h->next;
        free(h);
    }
    kf_cl[c].held_tail = NULL;
}

static void held_add(NetUserId c, const uint8_t *buf, size_t len)
{
    struct NsHeld *h = (struct NsHeld *)malloc(sizeof(struct NsHeld) + len);
    if (h == NULL)
    {
        /* can't keep it: the client starts again from a keyframe */
        held_drop(c);
        numask_add(&keyframe_wanted, c);
        return;
    }
    h->next = NULL;
    h->len = len;
    memcpy(h->data, buf, len);
    if (kf_cl[c].held_tail != NULL)
        kf_cl[c].held_tail->next = h;
    else
        kf_cl[c].held = h;
    kf_cl[c].held_tail = h;
}

/** The keyframe record just made in `rec` for client c goes to a worker (the record buffer goes with it; the next
 *  record gets a new one). Without a worker it is compressed and sent here, as before. */
/* Test hook KFX_NET_DUMPKF=<folder> (research 2026-11-28): raw keyframes (kf_<n>.bin) and, once, the
   memory layout of struct Game, Map and SlabMap from the save tables (layout.bin), for trying other compressors;
   up to four keyframes, of different turns. */
static const struct SaveStructDesc *kfd_structs[512];
static int kfd_count;
static int kfd_add(const struct SaveStructDesc *d)
{
    for (int i = 0; i < kfd_count; i++)
        if (kfd_structs[i] == d)
            return i;
    if (kfd_count >= (int)(sizeof(kfd_structs) / sizeof(kfd_structs[0])))
        return -1;
    const int me = kfd_count++;
    kfd_structs[me] = d;
    for (uint32_t f = 0; f < d->field_count; f++)
        if (d->fields[f].sub != NULL)
            kfd_add(d->fields[f].sub);
    return me;
}
static void kfd_str(FILE *f, const char *s)
{
    const uint16_t l = (uint16_t)strlen(s);
    fwrite(&l, 2, 1, f);
    fwrite(s, 1, l, f);
}
static void kfd_u32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }
static void kf_dump(const uint8_t *data, size_t len)
{
    static int dumped = 0;
    static GameTurn last_turn = 0;
    const char *dir = getenv("KFX_NET_DUMPKF");
    if ((dir == NULL) || (dir[0] == '\0') || (dumped >= 4) || ((dumped > 0) && (game.play_gameturn == last_turn)))
        return;
    last_turn = game.play_gameturn;
    char path[300];
    if (dumped == 0)
    {
        kfd_add(&save_desc_Game);
        kfd_add(&save_desc_Map);
        kfd_add(&save_desc_SlabMap);
        snprintf(path, sizeof(path), "%s/layout.bin", dir);
        FILE *f = fopen(path, "wb");
        if (f != NULL)
        {
            fwrite("KLY1", 1, 4, f);
            kfd_u32(f, (uint32_t)sizeof(struct NsHeader));
            kfd_u32(f, (uint32_t)NS_PG_MAP); kfd_u32(f, (uint32_t)NS_PG_STAT); kfd_u32(f, (uint32_t)NS_PG_LIGHT);
            kfd_u32(f, (uint32_t)NS_PG_SLAB); kfd_u32(f, (uint32_t)NS_PG_EXT);
            kfd_u32(f, (uint32_t)kfd_count);
            for (int i = 0; i < kfd_count; i++)
            {
                const struct SaveStructDesc *d = kfd_structs[i];
                kfd_str(f, d->name);
                kfd_u32(f, d->size);
                kfd_u32(f, d->field_count);
                for (uint32_t k = 0; k < d->field_count; k++)
                {
                    const struct SaveFieldDesc *fd = &d->fields[k];
                    uint32_t count = 1;
                    for (int dd = 0; (dd < 3) && (fd->dims[dd] != 0); dd++)
                        count *= fd->dims[dd];
                    kfd_str(f, fd->name);
                    kfd_u32(f, fd->offset);
                    kfd_u32(f, fd->mem_size);
                    kfd_u32(f, count);
                    fwrite(&fd->stored_type, 1, 1, f);
                    int sub = -1;
                    for (int j = 0; (fd->sub != NULL) && (j < kfd_count); j++)
                        if (kfd_structs[j] == fd->sub)
                            sub = j;
                    kfd_u32(f, (uint32_t)sub);
                    const uint8_t uni = (fd->uni != NULL) ? 1 : 0;
                    fwrite(&uni, 1, 1, f);
                }
            }
            fclose(f);
        }
    }
    snprintf(path, sizeof(path), "%s/kf_%d.bin", dir, dumped);
    FILE *f = fopen(path, "wb");
    if (f != NULL)
    {
        fwrite(data, 1, len, f);
        fclose(f);
    }
    dumped++;
}

static void kf_start(NetUserId c, int64_t build_ns)
{
    kf_dump(rec, rec_len);
    kf_cl[c].gen++;
    held_drop(c);
    kf_cl[c].waiting = false;
    struct NsKfJob *job = NULL;
    for (int i = 0; (i < NS_KF_JOBS) && (job == NULL); i++)
        if (kf_jobs[i].thread == NULL)
            job = &kf_jobs[i];
    if (job != NULL)
    {
        job->client = c;
        job->gen = kf_cl[c].gen;
        job->turn = game.play_gameturn;
        job->raw = rec;
        job->raw_len = rec_len;
        job->msg = NULL;
        job->msg_len = 0;
        job->build_ns = build_ns;
        job->compress_ns = 0;
        job->zstd = kf_zstd_wanted(c);
        job->kscm = kf_use_kscm[c] && client_kscm_ready; /* (its plan is made at level start) */
        SDL_SetAtomicInt(&job->done, 0);
        job->thread = SDL_CreateThread(kf_worker, "keyframe_compress", job);
        if (job->thread != NULL)
        {
            rec = NULL;
            rec_len = 0;
            rec_cap = 0;
            kf_cl[c].waiting = true;
            return;
        }
        job->raw = NULL;
    }
    send_record(rec, rec_len, c);
    SYNCLOG("Thin-client server: keyframe of turn %lu for user %d sent from the main thread (made in %.1f ms)",
        (unsigned long)game.play_gameturn, (int)c, (double)build_ns / 1e6);
}

/** Workers free for a keyframe now. */
static int kf_free_jobs(void)
{
    int n = 0;
    for (int i = 0; i < NS_KF_JOBS; i++)
        if (kf_jobs[i].thread == NULL)
            n++;
    return n;
}

/** Keyframes the workers have finished: each goes out, then its client's held records, in order. A keyframe whose
 *  client left, or that a newer one replaced, is dropped. */
static void kf_poll(NetUserMask clients)
{
    for (int i = 0; i < NS_KF_JOBS; i++)
    {
        struct NsKfJob *job = &kf_jobs[i];
        if ((job->thread == NULL) || !SDL_GetAtomicInt(&job->done))
            continue;
        SDL_WaitThread(job->thread, NULL);
        job->thread = NULL;
        const NetUserId c = job->client;
        if (numask_has(clients, c) && (job->gen == kf_cl[c].gen) && kf_cl[c].waiting)
        {
            kf_cl[c].waiting = false;
            if (job->msg != NULL)
            {
                send_state_message(job->msg, job->msg_len, c);
                int held = 0;
                for (struct NsHeld *h = kf_cl[c].held; h != NULL; h = h->next, held++)
                    send_record(h->data, h->len, c);
                SYNCLOG("Thin-client server: keyframe of turn %lu for user %d sent at turn %lu, then %d held turns "
                    "(made in %.1f ms, compressed in %.1f ms on a worker, %u bytes%s)", (unsigned long)job->turn, (int)c,
                    (unsigned long)game.play_gameturn, held, (double)job->build_ns / 1e6, (double)job->compress_ns / 1e6,
                    (unsigned)job->msg_len, (job->used == 2) ? ((job->check == 1) ? ", kscm, checked: same" : (job->check == 2) ? ", kscm, CHECK FAILED" : ", kscm") : (job->used == 1) ? ", zstd" : "");
            } else
            {
                WARNLOG("Thin-client server: the keyframe for user %d couldn't be compressed; another one is made", (int)c);
                numask_add(&keyframe_wanted, c);
            }
            held_drop(c);
        }
        free(job->msg);
        job->msg = NULL;
    }
}

/** Level end: the workers finish, and everything waiting goes. */
static void kf_stop_all(void)
{
    for (int i = 0; i < NS_KF_JOBS; i++)
    {
        struct NsKfJob *job = &kf_jobs[i];
        if (job->thread != NULL)
            SDL_WaitThread(job->thread, NULL);
        job->thread = NULL;
        free(job->msg);
        job->msg = NULL;
        free(job->raw);
        job->raw = NULL;
    }
    for (NetUserId c = 0; c < MAX_NET_CONNECTIONS; c++)
    {
        held_drop(c);
        kf_cl[c].waiting = false;
        kf_cl[c].gen++;
    }
}

static void thing_head_w(struct NsWriter *w, const void *ctx)
{
    const uint8_t k = NsK_ThingLines;
    w_put(w, &k, 1);
    w_put(w, ctx, sizeof(uint16_t));
}

/** The bytes each client keeps for itself (its lists, its sound emitter): never compared, never sent. */
static void keep_client_bytes(struct Thing *dst, const struct Thing *src)
{
    dst->next_on_mapblk = src->next_on_mapblk;
    dst->prev_on_mapblk = src->prev_on_mapblk;
    dst->next_of_class = src->next_of_class;
    dst->prev_of_class = src->prev_of_class;
    dst->snd_emitter_id = src->snd_emitter_id;
    dst->last_turn_drawn = src->last_turn_drawn;
}

/** A client rewrites some things' rendering flags itself (thin_client_creature_rendering: its own view of creatures,
 *  e.g. TRF_Invisible), so its byte may differ from this copy's. When the slot's thing goes, or another thing takes
 *  the slot, the byte is always sent: otherwise the next thing there kept the client's flags (2026-12-14: a Keepsakes
 *  diamond made in the slot of a creature the client had hidden stayed invisible on the joined machine). */
static void force_rendering_flags(struct Thing *mine, const struct Thing *target)
{
    mine->rendering_flags = (unsigned char)~target->rendering_flags;
}

/** The changes of the things in a client's area (and of its own), against its copy; appended to `rec`. */
/** A client's copy of a thing that is gone, or not to be sent to it: dropped when it is gone from the client's area
 *  too (to the client the thing goes back to zero); else the client sees it go. */
static void client_thing_leaves(struct NsWriter *w, NetUserId c, const struct NsInterest *in, ThingIndex i, struct Thing *mine)
{
    static const struct Thing zero_thing;
    const uint16_t idx = (uint16_t)i;
    const TbBool me = (mine->alloc_flags & TAlF_Exists) != 0;
    /* (a thing that walked from revealed ground into the fog is gone to the client at once: it is still in the
       client's area, and would otherwise be followed there) */
    const TbBool fogged = in->fog && me && (mine->owner != in->plyr) && !fog_thing_ok(in, &game.things_data[i]);
    if (!me || fogged || !thing_in_interest(in, mine))
    {
        struct Thing target = zero_thing;
        keep_client_bytes(&target, mine);
        force_rendering_flags(mine, &target);
        diff_page_w(w, (uint8_t *)mine, (const uint8_t *)&target, sizeof(struct Thing), thing_head_w, &idx);
        cl_drop_copy(c, i);
        return;
    }
    const struct Thing *live = &game.things_data[i];
    keep_client_bytes(mine, live);
    diff_page_w(w, (uint8_t *)mine, (const uint8_t *)live, sizeof(struct Thing), thing_head_w, &idx);
}

static void diff_client_things(struct NsWriter *w, NetUserId c, const struct NsInterest *in)
{
    /* the live things (the compact list of the turn) */
    for (int n = 0; n < live_count; n++)
    {
        const struct NsLive *li = &live_list[n];
        const ThingIndex i = li->idx;
        struct Thing *mine = cl_copy(c, i);
        TbBool rel = in->all || (li->owner == in->plyr) || chunk_in_interest(in, li->cx, li->cy);
        if (!rel && (in->plyr >= 0) && world_boss_player_away(in->plyr) && world_apart_thing(&game.things_data[i]))
            rel = true;
        if (rel && in->fog && (li->owner != in->plyr) && !fog_thing_ok(in, &game.things_data[i]))
            rel = false; /* on ground its keeper has not revealed */
        if (!rel && li->limbo && (in->plyr >= 0))
            rel = in_visible_hand(in,i);
        if (!rel && (li->owner == PLAYER_GOOD))
            rel = raider_for_client(in, &game.things_data[i]); /* its keeper's raiders, wherever they are */
        if (!rel && (in->plyr >= 0) && (li->owner != in->plyr))
            rel = prisoner_of_client(in, &game.things_data[i]); /* prisoners held in this keeper's Prison (for Trade panel) */
        if (!rel)
        {
            if (mine != NULL)
                client_thing_leaves(w, c, in, i, mine);
            continue;
        }
        TbBool fresh = false;
        if (mine == NULL)
        {
            mine = cl_new_copy(c, i);
            if (mine == NULL)
            {
                w->failed = true;
                return;
            }
            fresh = true;
        } else if (thing_same[i])
        {
            continue; /* the same as at the last turn, when this copy was brought up to date */
        }
        const struct Thing *live = &game.things_data[i];
        const uint16_t idx = (uint16_t)i;
        if (fresh || (mine->creation_turn != live->creation_turn) || (mine->class_id != live->class_id) ||
            (mine->model != live->model))
            force_rendering_flags(mine, live); /* (a new thing in the slot) */
        keep_client_bytes(mine, live);
        diff_page_w(w, (uint8_t *)mine, (const uint8_t *)live, sizeof(struct Thing), thing_head_w, &idx);
    }
    /* the client's copies of things that are gone */
    const ThingIndex end = (ThingIndex)min((long)THINGS_COUNT, (long)ns_cl[c].hi + 1);
    for (ThingIndex i = 1; i < end; i++)
    {
        if ((ns_cl[c].slot[i] == 0) || (live_bits[i >> 3] & (1u << (i & 7))))
            continue;
        client_thing_leaves(w, c, in, i, cl_copy(c, i));
    }
}

static TbBool client_has_thing(NetUserId c, ThingIndex i)
{
    if ((ns_cl[c].slot == NULL) || (i <= 0) || (i >= THINGS_COUNT))
        return false;
    const struct Thing *mine = cl_copy(c, i);
    return (mine != NULL) && ((mine->alloc_flags & TAlF_Exists) != 0);
}


static TbBool server_alloc(void)
{
    for (int r = 0; r < NsR_Count; r++)
    {
        if ((regions[r].base == NULL) || (shadow[r] != NULL))
            continue;
        const size_t len = regions[r].len;
        shadow[r] = (uint8_t *)kernel_zero_pages_alloc(len);
        if (shadow[r] == NULL)
            return false;
        shadow_len[r] = len;
        free(shadow_used[r]);
        shadow_used[r] = (uint8_t *)calloc(len / NS_PAGE + 1, 1);
        if (shadow_used[r] == NULL)
        {
            memcpy(shadow[r], regions[r].base, len); /* (no page bytes: every page is compared, as before) */
            continue;
        }
        /* the state's pages that aren't all zeros; the rest stay untouched zeros */
        for (size_t off = 0; off < len; off += NS_PAGE)
        {
            const size_t n = min((size_t)NS_PAGE, len - off);
            if (memcmp(regions[r].base + off, ns_zero_page, n) == 0)
                continue;
            memcpy(shadow[r] + off, regions[r].base + off, n);
            shadow_used[r][off / NS_PAGE] = 1;
        }
    }
    return true;
}

/** A keyframe for one client: the whole state, the pages of its area; its copy of the things is the whole. */
static void build_keyframe_for(NetUserId c)
{
    struct NsInterest in;
    interest_of(c, &in);
    fog_update_client(c, &in);
    kf_use_zstd[c] = kf_zstd_switch() && kf_zcaps[c]; /* (its word for this keyframe, used once) */
    kf_use_kscm[c] = kf_kscm_switch() && kf_mcaps[c];
    kf_zcaps[c] = false;
    kf_mcaps[c] = false;
    ns_caps[c] = 0; /* it says again what it reads once it has this keyframe */
    ns_caps_changes[c] = 0;
    if (!cl_init(c))
    {
        rec_failed = true;
        return;
    }
    rec_begin(NsF_Keyframe);
    size_t game_at = 0;
    for (int r = 0; r < NsR_Count; r++)
    {
        if (regions[r].base == NULL)
            continue;
        rec_u8(NsK_MemFull);
        rec_u8((uint8_t)r);
        rec_u32((uint32_t)regions[r].len);
        if (r == NsR_Game)
            game_at = rec_len;
        rec_put(regions[r].base, regions[r].len);
    }
    /* only the things relevant to it: the other slots go empty in the record; the ones sent get a copy kept here */
    if (!rec_failed && (regions[NsR_Game].base == (uint8_t *)&game))
    {
        for (ThingIndex i = 1; (i < THINGS_COUNT) && !rec_failed; i++)
        {
            const struct Thing *live = &game.things_data[i];
            if (((live->alloc_flags & TAlF_Exists) != 0) && thing_relevant(&in, live))
            {
                struct Thing *mine = cl_new_copy(c, i);
                if (mine == NULL)
                    rec_failed = true;
                else
                    *mine = *live;
                continue;
            }
            const size_t off = offsetof(struct Game, things_data) + (size_t)i * sizeof(struct Thing);
            memset(rec + game_at + off, 0, sizeof(struct Thing));
        }
        if (!rec_failed)
            cc_note_keyframe(c);
        if (!rec_failed && sim_client(c) && (getenv("KFX_NET_SIMCHECK") != NULL) &&
            ((simcheck_client < 0) || (simcheck_client == c)))
        {
            if (simcheck_things == NULL)
                simcheck_things = (struct Thing *)malloc(sizeof(game.things_data));
            if (simcheck_things != NULL)
            {
                memcpy(simcheck_things, rec + game_at + offsetof(struct Game, things_data), sizeof(game.things_data));
                if (simcheck_cc == NULL)
                    simcheck_cc = (uint8_t *)malloc(NS_CC_LEN);
                if (simcheck_cc != NULL)
                    memcpy(simcheck_cc, rec + game_at + NS_CC_OFF, NS_CC_LEN);
                simcheck_client = c;
                SYNCLOG("Thin-client server: checking user %d's things against a client's", (int)c);
            }
        }
    }
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
    {
        for (struct NsPageShadow *ps = page_shadows[b]; ps != NULL; ps = ps->next)
        {
            numask_del(&ps->known, c);
            if (!chunk_in_interest(&in, ps->cx, ps->cy) || !fog_page_ok(&in, ps, c))
                continue;
            /* (a keyframe stays well under the 256 MiB a record may be: a full world's watcher had every loaded page, and
               from about 1,925 pages its keyframe could not be made in zstd/KSC-M or was thrown away by the client; the
               pages left out come in the next turns, as any page coming into a client's area: audit 2026-11-28) */
            if (rec_len + 9 + NS_PG_SIZE > NS_KF_PAGES_BYTES)
                continue;
            page_fresh(ps);
            rec_u8(NsK_PageAdd);
            rec_i32(ps->cx);
            rec_i32(ps->cy);
            rec_put(ps->data, NS_PG_SIZE);
            numask_add(&ps->known, c);
        }
    }
    rec_u8(NsK_PageSetEnd);
}

/******************************************************************************/
/* the clients' own parts of a turn on worker threads (KFX_NET_STREAM_THREADS=n; 0: all on the main thread). The main
   thread decides each client's area and its page lines (the page shadows are shared), the workers compare its things,
   add its events and compress, the main thread sends in client order. A client's record is the same whichever thread
   made it. */
struct NsClientJob {
    NetUserId c;
    struct NsInterest in;
    uint8_t *own;                   /* the client's part: page lines, thing lines, events, the end */
    size_t own_len, own_cap;
    uint8_t *z;                     /* own, compressed */
    size_t z_len, z_cap;
    TbBool failed;                  /* out of memory: the client gets a keyframe instead */
    TbBool held;                    /* its keyframe is being compressed: the record waits, raw */
    TbBool zstd;                    /* z is zstd with the own-part dictionary */
    uint32_t things_bytes, control_bytes, event_bytes;
} __attribute__((aligned(64)));     /* a cache line or two each: the workers write them at the same time */
static struct NsClientJob cjobs[MAX_NET_CONNECTIONS];
static int cjob_count;
static SDL_AtomicInt cjob_next;
static SDL_Semaphore *cjob_go, *cjob_done;
static int cworker_count = -1;
/* each thread's writer for the thing lines it makes */
static __thread struct NsWriter tl_writer;

static void job_put(struct NsClientJob *j, const void *p, size_t n)
{
    if (j->failed || (n == 0))
        return;
    if (j->own_len + n > j->own_cap)
    {
        size_t cap = (j->own_cap > 0) ? j->own_cap : 65536;
        while (cap < j->own_len + n)
            cap *= 2;
        uint8_t *nb = (uint8_t *)realloc(j->own, cap);
        if (nb == NULL)
        {
            j->failed = true;
            return;
        }
        j->own = nb;
        j->own_cap = cap;
    }
    memcpy(j->own + j->own_len, p, n);
    j->own_len += n;
}

static void job_events(struct NsClientJob *j); /* below, after the event types */


/** A client's own part: its things, its events, the end; compressed unless the record waits for its keyframe. */
/******************************************************************************/
/* Creature controls per client (2026-11-09). The shared part carried every creature's control to every client: 73% of
 * it in a busy world, creatures thousands of slabs away included. Now each client gets the controls of its own
 * creatures and of the creatures whose things it has, as MemLines of the game region's pages wholly inside cctrl_data
 * (the pages at its two ends stay in the shared part), in its own part of the record. Clients of any version apply
 * them as before. Per client, the server keeps what the client has of those pages (copies of 4 KB pages, made as they
 * are needed) and which creatures' bytes it knows the client has; a creature it doesn't (never sent since the client's
 * keyframe) is sent whole. */
struct NsCcClient {
    uint8_t known[(CREATURES_COUNT + 7) / 8]; /* the client has what the page copies hold of this creature's control */
    uint8_t wanted[(CREATURES_COUNT + 7) / 8];
    uint8_t active[(CREATURES_COUNT + 7) / 8]; /* controls live in the last state sent to this client */
    uint8_t **page;                           /* [NS_CC_PAGES]: what the client has of each page (NULL: none yet) */
} __attribute__((aligned(64)));
static struct NsCcClient ns_cc[MAX_NET_CONNECTIONS];
static __thread uint8_t cc_target[NS_PAGE];
static __thread uint8_t cc_pages_set[(NS_CC_PAGES + 7) / 8 + 1];

static void cc_free(NetUserId c)
{
    if ((c < 0) || (c >= MAX_NET_CONNECTIONS))
        return;
    struct NsCcClient *cc = &ns_cc[c];
    if (cc->page != NULL)
    {
        for (uint32_t p = 0; p < NS_CC_PAGES; p++)
            free(cc->page[p]);
        free(cc->page);
    }
    memset(cc, 0, sizeof(*cc));
}

/* A keyframe contains the controls, including ones that may be deleted
 * before the first delta. cl_init has already cleared the previous state. */
static void cc_note_keyframe(NetUserId c)
{
    struct NsCcClient *cc = &ns_cc[c];
    for (uint32_t k = 1; k < CREATURES_COUNT; ++k)
        if (game.cctrl_data[k].creature_control_flags & CCFlg_Exists)
            cc->active[k >> 3] |= (uint8_t)(1u << (k & 7));
}

/** excl_copy_page for buffers holding only the page at `off` of the game region. */
static void excl_copy_local(uint8_t *dst, const uint8_t *src, size_t off, size_t n)
{
    const size_t end = off + n;
    for (int i = 0; i < excl_count; i++)
    {
        const struct NsExcl *e = &excl[i];
        const size_t stride = (e->count > 1) ? e->stride : 0;
        const size_t last = e->off + (stride * (e->count - 1)) + e->len;
        if ((end <= e->off) || (off >= last))
            continue;
        uint32_t k0 = 0, k1 = 0;
        if (stride > 0)
        {
            k0 = (off >= e->off + e->len) ? (uint32_t)((off - e->off - e->len) / stride + 1) : 0;
            k1 = (uint32_t)min((size_t)(e->count - 1), (end - 1 - e->off) / stride);
        }
        for (uint32_t k = k0; k <= k1; k++)
        {
            const size_t a = e->off + k * stride;
            const size_t lo = max(a, off), hi = min(a + e->len, end);
            if (lo < hi)
                memcpy(dst + (lo - off), src + (lo - off), hi - lo);
        }
    }
}

static void cc_want_thing(struct NsCcClient *cc, const struct Thing *t)
{
    if ((t->class_id != TCls_Creature) || (t->ccontrol_idx <= 0) || (t->ccontrol_idx >= CREATURES_COUNT))
        return;
    cc->wanted[t->ccontrol_idx >> 3] |= (uint8_t)(1u << (t->ccontrol_idx & 7));
}

/** The client's creature-control lines of the turn, into w. */
static void diff_client_cctrls(struct NsWriter *w, NetUserId c, const struct NsInterest *in)
{
    struct NsCcClient *cc = &ns_cc[c];
    if (cc->page == NULL)
    {
        cc->page = (uint8_t **)calloc(NS_CC_PAGES, sizeof(uint8_t *));
        if (cc->page == NULL)
        {
            w->failed = true;
            return;
        }
    }
    memset(cc->wanted, 0, sizeof(cc->wanted));
    /* the creatures whose things it has */
    for (int n = 0; n < live_count; n++)
        if (cl_copy(c, live_list[n].idx) != NULL)
            cc_want_thing(cc, &game.things_data[live_list[n].idx]);
    /* its own creatures, wherever they are (its panel lists them); all of them only for a client without fog (a player
       with the map open got every creature's control, enemies in the fog too: audit 2026-11-21) */
    const TbBool whole = in->all && !in->fog;
    if (!whole && (in->plyr >= 0) && (in->plyr < PLAYERS_COUNT))
    {
        const struct Dungeon *dungeon = get_players_num_dungeon(in->plyr);
        if (!dungeon_invalid(dungeon))
        {
            const ThingIndex lists[2] = {dungeon->creatr_list_start, dungeon->digger_list_start};
            for (int l = 0; l < 2; l++)
            {
                long guard = 0;
                for (ThingIndex i = lists[l]; (i > 0) && (i < THINGS_COUNT) && (guard++ < CREATURES_COUNT);)
                {
                    const struct Thing *t = &game.things_data[i];
                    if (((t->alloc_flags & TAlF_Exists) == 0) || (t->class_id != TCls_Creature) || (t->ccontrol_idx <= 0) ||
                        (t->ccontrol_idx >= CREATURES_COUNT))
                        break;
                    cc_want_thing(cc, t);
                    i = game.cctrl_data[t->ccontrol_idx].players_next_creature_idx;
                }
            }
        }
    }
    cc->wanted[0] &= (uint8_t)~1u; /* control 0 is never a creature's */
    /* the pages they touch; a creature the client doesn't have: its bytes in the copies made unlike the live ones, so
       that they are all sent */
    memset(cc_pages_set, 0, sizeof(cc_pages_set));
    for (uint32_t k = 1; k < CREATURES_COUNT; k++)
    {
        const uint8_t bit = (uint8_t)(1u << (k & 7));
        if (!whole && !(cc->wanted[k >> 3] & bit))
            continue;
        const TbBool live_now = (game.cctrl_data[k].creature_control_flags & CCFlg_Exists) != 0;
        if (whole)
        {
            /* A spectator needs every live control and a final clear when one
             * disappears. Allocation and deletion both zero the entire slot.
             * Do not materialize pages for thousands of unused controls. */
            if (!live_now && !((cc->active[k >> 3] | cc->wanted[k >> 3]) & bit))
                continue;
            cc->wanted[k >> 3] |= bit;
        }
        if (live_now)
            cc->active[k >> 3] |= bit;
        else
            cc->active[k >> 3] &= (uint8_t)~bit;
        const size_t a = NS_CC_OFF + (size_t)k * NS_CC_SIZE, b = a + NS_CC_SIZE;
        const TbBool known = (cc->known[k >> 3] & (1u << (k & 7))) != 0;
        for (uint32_t p = (uint32_t)(a / NS_PAGE); p <= (uint32_t)((b - 1) / NS_PAGE); p++)
        {
            if ((p < NS_CC_PAGE_FIRST) || (p >= NS_CC_PAGE_END))
                continue; /* an end page: in the shared part */
            const uint32_t q = p - NS_CC_PAGE_FIRST;
            if (cc->page[q] == NULL)
            {
                cc->page[q] = (uint8_t *)calloc(1, NS_PAGE);
                if (cc->page[q] == NULL)
                {
                    w->failed = true;
                    return;
                }
            }
            cc_pages_set[q >> 3] |= (uint8_t)(1u << (q & 7));
            if (!known)
            {
                const size_t lo = max(a, (size_t)p * NS_PAGE), hi = min(b, (size_t)(p + 1) * NS_PAGE);
                const uint8_t *live = (const uint8_t *)&game + lo;
                uint8_t *sh = cc->page[q] + (lo - (size_t)p * NS_PAGE);
                for (size_t x = 0; x < hi - lo; x++)
                    sh[x] = (uint8_t)~live[x];
            }
        }
    }
    /* each page: what the client has, with the wanted creatures' live bytes over it (its own bytes kept) */
    for (uint32_t q = 0; q < NS_CC_PAGES; q++)
    {
        if ((cc_pages_set[q >> 3] & (1u << (q & 7))) == 0)
            continue;
        const uint32_t p = NS_CC_PAGE_FIRST + q;
        const size_t off = (size_t)p * NS_PAGE;
        uint8_t *sh = cc->page[q];
        memcpy(cc_target, sh, NS_PAGE);
        const size_t k_lo = (off - NS_CC_OFF) / NS_CC_SIZE, k_hi = min((size_t)CREATURES_COUNT - 1, (off + NS_PAGE - 1 - NS_CC_OFF) / NS_CC_SIZE);
        for (size_t k = k_lo; k <= k_hi; k++)
        {
            if ((cc->wanted[k >> 3] & (1u << (k & 7))) == 0)
                continue;
            const size_t a = NS_CC_OFF + k * NS_CC_SIZE, b = a + NS_CC_SIZE;
            const size_t lo = max(a, off), hi = min(b, off + NS_PAGE);
            if (lo < hi)
                memcpy(cc_target + (lo - off), (const uint8_t *)&game + lo, hi - lo);
        }
        excl_copy_local(cc_target, sh, off, NS_PAGE);
        struct MemHeadCtx hc = {(uint8_t)NsR_Game, p};
        diff_page_w(w, sh, cc_target, NS_PAGE, mem_head_w, &hc);
    }
    for (size_t b = 0; b < sizeof(cc->known); b++)
        cc->known[b] |= cc->wanted[b];
}

static void simcheck_cc_apply_compare(NetUserId c, const uint8_t *from, const uint8_t *to, TbBool whole);

static void job_run_inner(struct NsClientJob *j);

static void job_run(struct NsClientJob *j)
{
    KFX_C_ZONE_BEGIN(z_job, "stream: one client's record");
    job_run_inner(j);
    KFX_C_ZONE_END(z_job);
}

static void job_run_inner(struct NsClientJob *j)
{
    /* the thing lines go to this thread's writer (the main thread's rec holds the turn's shared part) */
    struct NsWriter *w = &tl_writer;
    w->len = 0;
    w->failed = false;
    diff_client_things(w, j->c, &j->in);
    if ((j->c == simcheck_client) && (simcheck_things != NULL) && !w->failed)
    {
        simcheck_apply(w->buf, w->buf + w->len);
        simcheck_compare(j->c);
    }
    j->things_bytes = (uint32_t)w->len;
    if (w->failed)
    {
        j->failed = true;
        return;
    }
    job_put(j, w->buf, w->len);
    /* its creature controls (2026-11-09) */
    w->len = 0;
    w->failed = false;
    diff_client_cctrls(w, j->c, &j->in);
    if (w->failed)
    {
        j->failed = true;
        return;
    }
    if ((j->c == simcheck_client) && (simcheck_things != NULL))
        simcheck_cc_apply_compare(j->c, w->buf, w->buf + w->len, j->in.all && !j->in.fog);
    j->control_bytes = (uint32_t)w->len;
    job_put(j, w->buf, w->len);
    const size_t before_events = j->own_len;
    job_events(j);
    j->event_bytes = (uint32_t)(j->own_len - before_events);
    const uint8_t end = NsK_End;
    job_put(j, &end, 1);
    if (j->failed || j->held)
        return;
    j->zstd = ((ns_caps[j->c] & NS_CAP_ZSTD1) != 0) && (ns_cdict_own != NULL);
    uLongf comp_len = j->zstd ? (uLongf)ZSTD_compressBound(j->own_len) : kfx_zlib_bound(j->own_len);
    if (j->z_cap < comp_len)
    {
        uint8_t *nz = (uint8_t *)realloc(j->z, comp_len);
        if (nz == NULL)
        {
            j->failed = true;
            return;
        }
        j->z = nz;
        j->z_cap = comp_len;
    }
    if (j->zstd)
    {
        size_t n = (size_t)comp_len;
        if (ns_zstd_compress(j->z, &n, j->own, j->own_len, ns_cdict_own))
        {
            j->z_len = n;
            return;
        }
        j->zstd = false; /* zlib then */
    }
    if (!ns_compress(j->z, &comp_len, j->own, j->own_len))
    {
        j->failed = true;
        return;
    }
    j->z_len = comp_len;
}

static int cworker_main(void *data)
{
    (void)data;
#ifdef TRACY_ENABLE
    TracyCSetThreadName("stream client worker");
#endif
    for (;;)
    {
        SDL_WaitSemaphore(cjob_go);
        for (int k = SDL_AddAtomicInt(&cjob_next, 1); k < cjob_count; k = SDL_AddAtomicInt(&cjob_next, 1))
            job_run(&cjobs[k]);
        SDL_SignalSemaphore(cjob_done);
    }
    return 0;
}

static void cworkers_start(void)
{
    if (cworker_count >= 0)
        return;
    cworker_count = 0;
    const char *v = getenv("KFX_NET_STREAM_THREADS");
    int n = (v != NULL) ? atoi(v) : min(8, max(0, SDL_GetNumLogicalCPUCores() - 2));
    if (n > 16)
        n = 16;
    if (n <= 0)
        return;
    cjob_go = SDL_CreateSemaphore(0);
    cjob_done = SDL_CreateSemaphore(0);
    if ((cjob_go == NULL) || (cjob_done == NULL))
        return;
    for (int i = 0; i < n; i++)
    {
        SDL_Thread *t = SDL_CreateThread(cworker_main, "stream_client", NULL);
        if (t == NULL)
            break;
        SDL_DetachThread(t);
        cworker_count++;
    }
    SYNCLOG("Thin-client server: %d threads make the clients' records", cworker_count);
}

/** A client's record whose own part a job compressed: the shared part as compressed once, then that. */
/** Test hook KFX_NET_DUMPREC=<folder>: the raw (uncompressed) records of every 5th turn from turn 600 to 3000: the
 *  shared part once (shared_<turn>.bin) and each real client's own part (own_<user>_<turn>.bin), the data the
 *  compressor sees, for trying other compressors and training dictionaries on. */
static void dump_record_part(const char *kind, int user, const uint8_t *data, size_t len)
{
    static int on = -1;
    static char dir[200];
    if (on < 0)
    {
        const char *v = getenv("KFX_NET_DUMPREC");
        on = ((v != NULL) && (v[0] != '\0')) ? 1 : 0;
        if (on)
            snprintf(dir, sizeof(dir), "%s", v);
    }
    if (!on || (len == 0) || (game.play_gameturn < 600) || (game.play_gameturn > 3000) || ((game.play_gameturn % 5) != 0))
        return;
    char path[300];
    if (user < 0)
        snprintf(path, sizeof(path), "%s/%s_%lu.bin", dir, kind, (unsigned long)game.play_gameturn);
    else
        snprintf(path, sizeof(path), "%s/%s_%d_%lu.bin", dir, kind, user, (unsigned long)game.play_gameturn);
    FILE *f = fopen(path, "wb");
    if (f == NULL)
        return;
    fwrite(data, 1, len, f);
    fclose(f);
}

/** A turn's record to a client: reliably, and as an unreliable copy (marked so) to a client that takes one: a lost
 *  datagram then holds that client up only when both copies are lost (2026-11-09).
 *  The copy uses UNRELIABLE_FRAGMENT on channel 1. Bound its cost per
 *  connection, including when a turn spans several datagrams. */
static void send_turn_message(char *msg, size_t total, NetUserId c)
{
    if (sim_client(c))
        return;
    const TbBool timed = (ns_caps[c] & NS_CAP_TIMING) && c < MAX_NET_USERS;
    uint32_t retries = 0;
    const TbBool owner = builtin_server_child() && c == builtin_server_owner_user();
    const TbBool protect = !owner &&
        enet_protect_turn(c, total + (timed ? sizeof(struct NsTiming) : 0), &retries);
    if (timed)
    {
        struct NsWire header;
        memcpy(&header, msg+1, sizeof(header));
        header.comp_len |= NS_WIRE_TIMING;
        memcpy(msg+1, &header, sizeof(header));
        const struct NsTiming timing = {game.play_gameturn, (uint32_t)LbTimerClock(), last_input[c].turn, retries};
        memcpy(msg+total, &timing, sizeof(timing));
        total += sizeof(timing);
    }
    send_to_active_peers(1, NetSend_Reliable, msg, total, numask_of(c));
    if ((ns_caps[c] & NS_CAP_DUAL1) == 0)
        return;
    if (owner)
    {
        /* Preserve the direct owner's existing delivery and wake-up cadence. */
        int rtt_ms = 0, loss_permille = 0;
        if (total > 1200 || (enet_user_link((int)c, &rtt_ms, &loss_permille) == 0 &&
            loss_permille == 0 && rtt_ms < 40))
            return;
    }
    else if (!protect)
        return;
    struct NsWire w;
    memcpy(&w, msg + 1, sizeof(w));
    w.raw_len |= NS_WIRE_COPY;
    memcpy(msg + 1, &w, sizeof(w));
    send_to_active_peers(1, NetSend_Unsequenced, msg, total, numask_of(c));
    stats_bytes += (uint32_t)total;
    stats_copy_bytes += (uint32_t)total;
}

static void send_job_record(const struct NsClientJob *j, size_t shared_end)
{
    {
        static GameTurn dumped_shared = 0;
        if (dumped_shared != game.play_gameturn)
        {
            dumped_shared = game.play_gameturn;
            dump_record_part("shared", -1, rec, shared_end);
        }
        if (!sim_client(j->c))
            dump_record_part("own", (int)j->c, j->own, j->own_len);
    }
    const TbBool zstd = j->zstd && (shared_zs_raw == shared_end) && (shared_end > 0);
    if (j->zstd && !zstd)
    {
        /* its own part is zstd but the shared part isn't: the whole record in zlib */
        crec_len = 0;
        crec_failed = false;
        crec_put(rec, shared_end);
        crec_put(j->own, j->own_len);
        if (!crec_failed)
            send_record(crec, crec_len, j->c);
        return;
    }
    if (zstd)
    {
        const int64_t t0 = get_time_tick_ns();
        char *msg = (char *)malloc(1 + sizeof(struct NsWire) + shared_zs_len + j->z_len + sizeof(struct NsTiming));
        if (msg == NULL)
            return;
        msg[0] = NETMSG_STATE_TURN;
        struct NsWire w = {(uint32_t)(shared_zs_raw + j->own_len) | NS_WIRE_ZSTD, (uint32_t)(shared_zs_len + j->z_len),
            (uint32_t)shared_zs_raw, (uint32_t)shared_zs_len};
        memcpy(msg + 1, &w, sizeof(w));
        memcpy(msg + 1 + sizeof(struct NsWire), shared_zs, shared_zs_len);
        memcpy(msg + 1 + sizeof(struct NsWire) + shared_zs_len, j->z, j->z_len);
        const size_t total = 1 + sizeof(struct NsWire) + shared_zs_len + j->z_len;
        {
            /* test hook KFX_NET_ZCHECK=1: each zstd record decompressed again here and compared with what was meant */
            static int zcheck = -1;
            static uint32_t zc_records, zc_bad;
            if (zcheck < 0)
                zcheck = (getenv("KFX_NET_ZCHECK") != NULL) ? 1 : 0;
            if (zcheck)
            {
                uint8_t *back = (uint8_t *)malloc(shared_zs_raw + j->own_len + 1);
                size_t n1 = 0, n2 = 0;
                const TbBool ok = (back != NULL) &&
                    ns_zstd_decompress(back, shared_zs_raw, shared_zs, shared_zs_len, true, &n1) && (n1 == shared_zs_raw) &&
                    ns_zstd_decompress(back + shared_zs_raw, j->own_len, j->z, j->z_len, false, &n2) && (n2 == j->own_len) &&
                    (memcmp(back, rec, shared_zs_raw) == 0) && (memcmp(back + shared_zs_raw, j->own, j->own_len) == 0);
                free(back);
                zc_records++;
                if (!ok)
                    zc_bad++;
                if ((zc_records % 500) == 0)
                    SYNCLOG("Thin-client server: zstd round trips: %u records, %u wrong", (unsigned)zc_records, (unsigned)zc_bad);
            }
        }
        send_turn_message(msg, total, j->c);
        stats_bytes += (uint32_t)total;
        stats_records++;
        stats_zstd_records++;
        stats_zstd_bytes += (uint32_t)total;
        free(msg);
        stats_t[NsT_Send] += get_time_tick_ns() - t0;
        return;
    }
    if ((shared_z_raw == 0) || (shared_z_raw != shared_end))
    {
        /* the shared part wasn't compressed apart: the whole record, compressed here */
        crec_len = 0;
        crec_failed = false;
        crec_put(rec, shared_end);
        crec_put(j->own, j->own_len);
        if (!crec_failed)
            send_record(crec, crec_len, j->c);
        return;
    }
    const int64_t t0 = get_time_tick_ns();
    char *msg = (char *)malloc(1 + sizeof(struct NsWire) + shared_z_len + j->z_len + sizeof(struct NsTiming));
    if (msg == NULL)
        return;
    msg[0] = NETMSG_STATE_TURN;
    struct NsWire w = {(uint32_t)(shared_z_raw + j->own_len), (uint32_t)(shared_z_len + j->z_len), (uint32_t)shared_z_raw,
        (uint32_t)shared_z_len};
    memcpy(msg + 1, &w, sizeof(w));
    memcpy(msg + 1 + sizeof(struct NsWire), shared_z, shared_z_len);
    memcpy(msg + 1 + sizeof(struct NsWire) + shared_z_len, j->z, j->z_len);
    const size_t total = 1 + sizeof(struct NsWire) + shared_z_len + j->z_len;
    send_turn_message(msg, total, j->c);
    stats_bytes += (uint32_t)total;
    stats_records++;
    free(msg);
    stats_t[NsT_Send] += get_time_tick_ns() - t0;
}

/** Each streaming client's record of the turn: the shared part, the pages of its area, the things near it, the events
 *  it can hear. */
static void stream_clients(NetUserMask clients, size_t shared_end)
{
    cworkers_start();
    cjob_count = 0;
    for (NetUserId c = SERVER_ID + 1; c < MAX_NET_CONNECTIONS; c++)
    {
        if (!numask_has(clients, c) || numask_has(keyframe_wanted, c) || (ns_cl[c].slot == NULL))
            continue;
        struct NsClientJob *j = &cjobs[cjob_count++];
        j->c = c;
        interest_of(c, &j->in);
        if (j->in.all ? ((((uint32_t)game.play_gameturn + (uint32_t)c) & 15) == 0) : ((((uint32_t)game.play_gameturn + (uint32_t)c) & 3) == 0))
            fog_update_client(c, &j->in); /* a player with the map open has every loaded page in its area: less often */
        j->own_len = 0;
        j->z_len = 0;
        j->failed = false;
        j->held = kf_cl[c].waiting;
        j->things_bytes = j->control_bytes = j->event_bytes = 0;
        int page_adds = 0;
        for (int b = 0; b < NS_PAGE_BUCKETS; b++)
        {
            for (struct NsPageShadow *ps = page_shadows[b]; ps != NULL; ps = ps->next)
            {
                const TbBool want = chunk_in_interest(&j->in, ps->cx, ps->cy) && fog_page_ok(&j->in, ps, c), has = numask_has(ps->known, c);
                if (want && has)
                {
                    if ((ps->diff_pass == page_pass) && (ps->diff_len > 0))
                        job_put(j, rec + ps->diff_off, ps->diff_len);
                } else if (want)
                {
                    if (page_adds >= NS_PAGE_ADDS_TURN)
                        continue; /* (the rest in the next turns: one record never carries hundreds of pages; audit 2026-11-28) */
                    page_adds++;
                    page_fresh(ps);
                    const uint8_t k = NsK_PageAdd;
                    job_put(j, &k, 1);
                    job_put(j, &ps->cx, 4);
                    job_put(j, &ps->cy, 4);
                    job_put(j, ps->data, NS_PG_SIZE);
                    numask_add(&ps->known, c);
                } else if (has)
                {
                    const uint8_t k = NsK_PageFree;
                    job_put(j, &k, 1);
                    job_put(j, &ps->cx, 4);
                    job_put(j, &ps->cy, 4);
                    numask_del(&ps->known, c);
                }
            }
        }
        for (int g = 0; g < gone_count; g++)
        {
            if (!numask_has(gone_pages[g].known, c))
                continue;
            const uint8_t k = NsK_PageFree;
            job_put(j, &k, 1);
            job_put(j, &gone_pages[g].cx, 4);
            job_put(j, &gone_pages[g].cy, 4);
        }
    }
    /* the clients' things, events and compression */
    const int64_t t0 = get_time_tick_ns();
    SDL_SetAtomicInt(&cjob_next, 0);
    if ((cworker_count > 0) && (cjob_count > 1))
    {
        for (int i = 0; i < cworker_count; i++)
            SDL_SignalSemaphore(cjob_go);
        for (int i = 0; i < cworker_count; i++)
            SDL_WaitSemaphore(cjob_done);
    } else
    {
        for (int k = 0; k < cjob_count; k++)
            job_run(&cjobs[k]);
    }
    stats_t[NsT_Things] += get_time_tick_ns() - t0;
    /* sent in client order */
    for (int k = 0; k < cjob_count; k++)
    {
        struct NsClientJob *j = &cjobs[k];
        /* Workers own their counters. Add the private records to the
         * shared-region totals only after every worker has finished. */
        stats_part[NsP_Things] += j->things_bytes;
        stats_part[NsP_Cctrl] += j->control_bytes;
        stats_part[NsP_Events] += j->event_bytes;
        if (j->failed)
        {
            WARNLOG("Thin-client server: no memory for user %d's record at turn %lu; it gets a keyframe", (int)j->c,
                (unsigned long)game.play_gameturn);
            numask_add(&keyframe_wanted, j->c);
            continue;
        }
        if (j->held)
        {
            crec_len = 0;
            crec_failed = false;
            crec_put(rec, shared_end);
            crec_put(j->own, j->own_len);
            if (!crec_failed)
                held_add(j->c, crec, crec_len); /* after its keyframe, which a worker is compressing */
            continue;
        }
        send_job_record(j, shared_end);
    }
}

static void runs_check(size_t shared_end);
// Exercise the real region diff on a local world without listening or sending any records.
static void local_diff_probe(void)
{
    if (!world_mode_active() || network_is_active() || !regions[NsR_Game].base || kfx_job_threads() < 2)
        return;
    if (!server_started)
    {
        skips_setup();
        if (!server_alloc())
            return;
        server_started = true;
    }
    const uint32_t before = parcheck_runs;
    rec_begin(0);
    const int64_t start = get_time_tick_ns();
    if (parcheck_turn())
        parcheck_shared();
    else
        diff_regions_parallel();
    const int64_t elapsed = get_time_tick_ns() - start;
    SYNCLOG("Local shared plan %d entries %u diff %.3f ms bytes %u checks %u mismatches %u failed %d",
        shared_plan, (unsigned)mem_entry_count, (double)elapsed / 1e6, (unsigned)rec_len,
        (unsigned)(parcheck_runs - before), (unsigned)parcheck_bad, (int)rec_failed);
}

void netstate_server_after_turn(void)
{
    if (!netstate_is_server())
    {
        if (local_diff_test < 0)
            local_diff_test = getenv("KFX_NET_LOCALCHECK") != NULL;
        if (local_diff_test)
            local_diff_probe();
        return;
    }
    {
        /* the world list: the players seated and the seats there are; the hub, if this server runs one */
        int seated = 0;
        for (NetUserId u = 0; u < MAX_NET_USERS; u++)
            if (user_present(u))
                seated++;
        const PlayerNumber *seats = NULL;
        if (dm_room.active) dm_advertise();
        else wnet_server_tick(seated, world_seat_players(&seats));
        wnet_hub_poll();
    }
    const int64_t t0 = get_time_tick_ns();
    const NetUserMask clients = client_mask();
    world_cards_server(clients);
    fog_refresh_pages();
    {
        /* diagnostics (2026-11-08, cameras jumping on far dig orders): a player's camera that moved more than 16
           slabs since the last turn (a minimap click, or something wrong), with what this turn's packet held */
        static MapCoord cam_x[MAX_NET_USERS], cam_y[MAX_NET_USERS];
        static TbBool cam_known[MAX_NET_USERS];
        for (NetUserId u = SERVER_ID + 1; u < MAX_NET_USERS; u++)
        {
            if (!numask_has(clients, u))
            {
                cam_known[u] = false;
                continue;
            }
            const struct UserState *ustate = get_user_state(u);
            const MapCoord x = ustate->dungeon_camera.x, y = ustate->dungeon_camera.y;
            if (cam_known[u])
            {
                const long jump = labs((long)x - (long)cam_x[u]) + labs((long)y - (long)cam_y[u]);
                if (jump > 16 * STL_PER_SLB * COORD_PER_STL)
                {
                    const struct Packet *pk = get_packet(u);
                    SYNCLOG("Server: user %d's camera moved %ld slabs this turn, slab (%d,%d) to (%d,%d); packet action %d (%d,%d), "
                            "flags 0x%lx, cam %u,%u, view type %d, instance %d", (int)u, jump / (STL_PER_SLB * COORD_PER_STL),
                        (int)coord_slab(cam_x[u]), (int)coord_slab(cam_y[u]), (int)coord_slab(x), (int)coord_slab(y),
                        (int)pk->action, (int)pk->actn_par1, (int)pk->actn_par2, (unsigned long)pk->control_flags,
                        (unsigned)pk->cam_x, (unsigned)pk->cam_y, (int)get_user_view_type(u), (int)ustate->instance_num);
                }
            }
            cam_x[u] = x;
            cam_y[u] = y;
            cam_known[u] = true;
        }
    }
    if (!server_started)
    {
        skips_setup();
        if (!server_alloc())
        {
            ERRORLOG("Thin-client server: out of memory for the shadow state");
            return;
        }
        server_started = true;
        SYNCLOG("Thin-client server started at turn %lu: %u bytes of game state, %u of statics",
            (unsigned long)game.play_gameturn, (unsigned)regions[NsR_Game].len, (unsigned)regions[NsR_Statics].len);
    }
    kf_poll(clients);
    /* a client that is new (it joined late, took a seat back, or reconnected) starts from the whole state */
    known_clients = numask_and(known_clients, clients);
    const NetUserMask new_clients = numask_andnot(clients, known_clients);
    for (NetUserId c = 0; c < MAX_NET_CONNECTIONS; c++)
        if (numask_has(new_clients, c))
        {
            kf_next_turn[c] = 0; /* a new client in this slot: no waiting */
            kf_streak[c] = 0;
            kf_last_turn[c] = 0;
            kf_caps_wait[c] = game.play_gameturn + NS_KF_CAPS_WAIT; /* (KFX_NET_KFZSTD: a moment for its caps) */
        }
    keyframe_wanted = numask_or(keyframe_wanted, new_clients);
    known_clients = numask_or(known_clients, clients);
    /* clients that left: their copies go */
    for (NetUserId c = 0; c < MAX_NET_CONNECTIONS; c++)
    {
        if (!numask_has(clients, c) && (kf_cl[c].waiting || (kf_cl[c].held != NULL)))
        {
            held_drop(c);
            kf_cl[c].waiting = false;
            kf_cl[c].gen++;
        }
        if ((ns_cl[c].slot != NULL) && !numask_has(clients, c))
            cl_free(c);
        if (!numask_has(clients, c))
        {
            ns_caps[c] = 0;
            kf_zcaps[c] = false;
            kf_mcaps[c] = false;
        }
    }
    uint32_t record_flags = 0;
    {
        /* A record carries the game turn, and a client takes each turn once. On a pass where the turn hasn't moved
           (the host paused) a second record of the same turn was made: clients dropped it as had already, while the
           shadows here took its changes, so those were never sent again - the pause itself, and whatever packets did
           in that pass (audit 2026-11-11; since the unreliable copies, 7e0bc6c). Such a pass makes no record: what
           changed goes out with the next turn's. If a client is waiting for its first keyframe on such a pass,
           everyone gets a keyframe instead: nobody is left with a record it can't take. */
        static GameTurn last_record_turn;
        static TbBool last_record_known = false;
        if (last_record_known && (game.play_gameturn == last_record_turn))
        {
            if (numask_count(keyframe_wanted) == 0)
                return;
            if (game.lion_scene || dm_room.loading) {
                /* With the simulation held, service only the joiners. A second
                   keyframe for every seated player would reset the shot and
                   prevent a large lobby draining its queue of first keyframes.
                 */
                for (NetUserId u=0;u<MAX_NET_CONNECTIONS;u++)
                    if (numask_has(keyframe_wanted,u)) kf_caps_wait[u]=game.play_gameturn;
            } else keyframe_wanted = clients;
        }
        /* a built-in server fast-forwarding: a record every NS_BATCH_MS (and on every 200th turn, for the numbers
           below); what changed meanwhile goes out with it, as after a paused pass. Events wait for it too. */
        static TbClockMSec last_record_ms;
        static TbBool batch_skipped = false;
        const TbClockMSec now_ms = LbTimerClock();
        if (!game.lion_scene && builtin_server_child_batches() && (numask_count(keyframe_wanted) == 0) && ((game.play_gameturn % 200) != 0) &&
            (now_ms - last_record_ms < NS_BATCH_MS))
        {
            batch_skipped = true;
            return;
        }
        last_record_ms = now_ms;
        record_flags = batch_skipped ? NsF_Batch : 0;
        batch_skipped = false;
        last_record_turn = game.play_gameturn;
        last_record_known = true;
    }
    /* the shared part of the turn: everything but the things, and the chunk pages' changes (kept per page) */
    {
        static int runs_switch = -1;
        if (runs_switch < 0)
            runs_switch = (getenv("KFX_NET_RUNS") != NULL) ? 1 : 0;
        ns_runs_turn = (runs_switch > 0);
        for (NetUserId c = 0; (c < MAX_NET_CONNECTIONS) && ns_runs_turn; c++)
            if (numask_has(clients, c) && !sim_client(c) && ((ns_caps[c] & NS_CAP_RUNS1) == 0))
                ns_runs_turn = false; /* one that doesn't read them: lines for all (the shared part is made once) */
    }
    rec_begin(record_flags);
    KFX_C_PLOT("Stream: clients", numask_count(clients));
    int64_t tp = get_time_tick_ns();
    KFX_C_ZONE_BEGIN(z_shared, "stream: shared diff");
    if ((kfx_job_threads() > 1) && !fieldstats_on())
    {
        if (parcheck_turn())
            parcheck_shared();
        else
            diff_regions_parallel(); /* on the job threads (2026-11-09) */
    }
    else
        for (int r = 0; r < NsR_Count; r++)
            diff_region(r);
    KFX_C_ZONE_END(z_shared);
    const size_t shared_end = rec_len;
    runs_check(shared_end);
    int64_t tn = get_time_tick_ns();
    stats_t[NsT_Shared] += tn - tp;
    KFX_C_ZONE_BEGIN(z_scomp, "stream: shared compress");
    shared_z_raw = 0;
    if (!rec_failed && (shared_end > 0) && !compress_shared(rec, shared_end))
        shared_z_raw = 0; /* each record is compressed whole then */
    if (!rec_failed)
        compress_shared_zstd(rec, shared_end, clients);
    else
        shared_zs_raw = 0;
    if (fieldstats_on())
    {
        fs_shared_z += (shared_z_raw == shared_end) ? shared_z_len : 0;
        fs_shared_zs += (shared_zs_raw == shared_end) ? shared_zs_len : 0;
    }
    KFX_C_ZONE_END(z_scomp);
    tp = tn;
    gone_count = 0;
    KFX_C_ZONE_BEGIN(z_pages, "stream: chunk page diffs");
    if (kfx_job_threads() > 1)
    {
        if (parcheck_turn())
            parcheck_pages();
        else
            diff_pages_parallel();
    }
    else
        diff_pages();
    KFX_C_ZONE_END(z_pages);
    const size_t pages_end = rec_len;
    {
        /* test hook KFX_NET_STREAMHASH=1: a fingerprint of the shared part and the pages' lines, every 200 turns (the
           same world run with KFX_NET_THREADS=1 and without must give the same ones) */
        static int on = -1;
        static uint64_t fp_shared, fp_pages;
        if (on < 0)
            on = (getenv("KFX_NET_STREAMHASH") != NULL) ? 1 : 0;
        if (on && !rec_failed)
        {
            fp_shared = XXH3_64bits_withSeed(rec, shared_end, fp_shared);
            fp_pages = XXH3_64bits_withSeed(rec + shared_end, pages_end - shared_end, fp_pages);
            if ((game.play_gameturn % 200) == 0)
                SYNCLOG("Thin-client server: stream fingerprint at turn %lu: shared %016llx, pages %016llx (%d job threads)",
                    (unsigned long)game.play_gameturn, (unsigned long long)fp_shared, (unsigned long long)fp_pages,
                    kfx_job_threads());
        }
    }
    if (rec_failed)
    {
        /* the shadows took changes that can't be sent: every client starts again from a keyframe */
        WARNLOG("Thin-client server: the turn's changes couldn't be recorded (out of memory); keyframes for everyone");
        keyframe_wanted = numask_or(keyframe_wanted, clients);
    }
    stats_part[NsP_Pages] += pages_end - shared_end;
    tn = get_time_tick_ns();
    stats_t[NsT_Pages] += tn - tp;
    /* each streaming client: the shared part, the pages of its area, the things near it, the events it can hear */
    tp = get_time_tick_ns();
    KFX_C_ZONE_BEGIN(z_hash, "stream: hash things");
    hash_things();
    KFX_C_ZONE_END(z_hash);
    stats_t[NsT_Things] += get_time_tick_ns() - tp;
    KFX_C_ZONE_BEGIN(z_clients, "stream: clients' records");
    if (!rec_failed)
        stream_clients(clients, shared_end);
    KFX_C_ZONE_END(z_clients);
    events_count = 0;
    events_len = 0;
    /* keyframes: the whole state as it is now, for the clients that asked */
    /* a keyframe is about 55 MB before compression (and as much again while a worker compresses it): at most
       NS_KF_PER_TURN start a turn, the others wait their turn; one that couldn't be made is tried again */
    const NetUserMask kf = numask_and(keyframe_wanted, clients);
    keyframe_wanted = numask_and(keyframe_wanted, clients);
    tp = get_time_tick_ns();
    int kf_started = 0;
    const int kf_room = min(NS_KF_PER_TURN, kf_free_jobs()); /* all workers busy: they wait (no main-thread hitch) */
    for (NetUserId c = SERVER_ID + 1; (c < MAX_NET_CONNECTIONS) && numask_any(kf) && (kf_started < kf_room); c++)
    {
        if (!numask_has(kf, c) || (game.play_gameturn < kf_next_turn[c]))
            continue; /* not asked, or it had one a moment ago: it waits (still wanted) */
        if ((kf_zstd_switch() || kf_kscm_switch()) && (game.play_gameturn < kf_caps_wait[c]) && !sim_client(c))
            continue; /* a new client: its caps may be on the way (an older client never sends them: zlib after the wait) */
        const int64_t kt0 = get_time_tick_ns();
        build_keyframe_for(c);
        rec_u8(NsK_End);
        kf_started++;
        if (rec_failed)
        {
            WARNLOG("Thin-client server: no memory for a keyframe for user %d at turn %lu; it is tried again", (int)c,
                (unsigned long)game.play_gameturn);
            break;
        }
        SYNCLOG("Thin-client server: keyframe at turn %lu for user %d, %u bytes before compression",
            (unsigned long)game.play_gameturn, (int)c, (unsigned)rec_len);
        kf_start(c, get_time_tick_ns() - kt0);
        numask_del(&keyframe_wanted, c);
        /* keyframes close together wait longer each time (audit 2026-11-21: any client could ask for one every
           2 seconds and keep the keyframe workers busy, ~55 MB each): 2, 4, 8, 16, then 32 s; a minute calm resets it */
        if ((kf_last_turn[c] != 0) && (game.play_gameturn - kf_last_turn[c] < 1200))
            kf_streak[c] = (uint8_t)min(kf_streak[c] + 1, 4);
        else
            kf_streak[c] = 0;
        kf_last_turn[c] = game.play_gameturn;
        kf_next_turn[c] = game.play_gameturn + ((GameTurn)NS_KF_GAP << kf_streak[c]);
    }
    tn = get_time_tick_ns();
    stats_t[NsT_Keyframes] += tn - tp;
    stats_ns += tn - t0;
    if ((game.play_gameturn % 200) == 0)
    {
        last_stream_ms = (double)stats_ns / 200e6;
        last_sim_ms = (double)stats_sim_ns / 200e6;
        SYNCLOG("Thin-client server: %u records, %u bytes in the last 200 turns (%u bytes a turn per client), %.2f ms a turn"
            " (%d clients, %d of them simulated; %u records in zstd, %u bytes each; %u bytes of unreliable copies)",
            (unsigned)stats_records, (unsigned)stats_bytes,
            (unsigned)(stats_bytes / max(1u, stats_records)), (double)stats_ns / 200e6, numask_count(clients),
            numask_count(numask_and(sim_mask, clients)), (unsigned)stats_zstd_records,
            (unsigned)(stats_zstd_bytes / max(1u, stats_zstd_records)), (unsigned)stats_copy_bytes);
        stats_zstd_records = 0;
        stats_zstd_bytes = 0;
        stats_copy_bytes = 0;
        SYNCLOG("Thin-client server: raw bytes a turn by part: things %u, creature controls %u, other game %u, statics %u, "
            "pages %u, events %u", (unsigned)(stats_part[NsP_Things] / 200), (unsigned)(stats_part[NsP_Cctrl] / 200),
            (unsigned)(stats_part[NsP_Game] / 200), (unsigned)(stats_part[NsP_Statics] / 200),
            (unsigned)(stats_part[NsP_Pages] / 200), (unsigned)(stats_part[NsP_Events] / 200));
        SYNCLOG("Thin-client server: the simulation took %.2f ms a turn", (double)stats_sim_ns / 200e6);
        stats_sim_ns = 0;
        if (fieldstats_on())
            fs_report();
        SYNCLOG("Thin-client server: ms a turn by part: shared diff %.2f (4 KB pages: %u compared, %u changed), chunk pages %.2f, "
            "client things %.2f, compress %.2f, send %.2f, keyframes %.2f",
            (double)stats_t[NsT_Shared] / 200e6, (unsigned)(stats_pages_compared / 200), (unsigned)(stats_pages_changed / 200),
            (double)stats_t[NsT_Pages] / 200e6, (double)stats_t[NsT_Things] / 200e6, (double)stats_t[NsT_Compress] / 200e6,
            (double)stats_t[NsT_Send] / 200e6,
            (double)stats_t[NsT_Keyframes] / 200e6);
        memset(stats_t, 0, sizeof(stats_t));
        stats_pages_compared = 0;
        stats_pages_changed = 0;
        memset(stats_part, 0, sizeof(stats_part));
        stats_bytes = 0;
        stats_records = 0;
        stats_ns = 0;
    }
}

void netstate_server_user_reset(NetUserId user)
{
    if ((user <= SERVER_ID) || (user >= MAX_NET_USERS))
        return;
    world_cards_forget(user);
    next_input_seq[user] = 0;
    memset(&last_input[user], 0, sizeof(last_input[user]));
    idle_turns[user] = 0;
    clear_user_packet_history(user);
    numask_del(&known_clients, user); /* a keyframe goes to the new occupant */
    kf_zcaps[user] = false;
    kf_mcaps[user] = false;
    kf_next_turn[user] = 0;
    kf_streak[user] = 0;
    kf_last_turn[user] = 0;
    anticheat_user_reset(user);
    fog_forget_user(user);
}

void netstate_server_request_keyframe(NetUserId user)
{
    if ((user > SERVER_ID) && (user < MAX_NET_CONNECTIONS))
        numask_add(&keyframe_wanted, user);
}

/******************************************************************************/
/* inputs (server & client) */
TbBool netstate_packet_has_event(const struct Packet *p)
{
    return (p != NULL) && ((p->action != PckA_None) ||
        ((p->control_flags & (PCtr_LBtnClick | PCtr_RBtnClick | PCtr_LBtnRelease | PCtr_RBtnRelease)) != 0));
}

static TbBool packet_has_event(const struct Packet *p)
{
    return netstate_packet_has_event(p);
}

void netstate_memory_text(char *out, size_t len)
{
    size_t whole_kb = 0, used_kb = 0, pages = 0, cc_pages = 0, pool_kb = 0;
    for (int r = 0; r < NsR_Count; r++)
        if (shadow[r] != NULL)
        {
            whole_kb += regions[r].len / 1024;
            for (size_t pg = 0; pg * NS_PAGE < regions[r].len; pg++)
                if ((shadow_used[r] == NULL) || (shadow_used[r][pg] != 0))
                    used_kb += NS_PAGE / 1024;
        }
    for (int b = 0; b < NS_PAGE_BUCKETS; b++)
        for (const struct NsPageShadow *ps = page_shadows[b]; ps != NULL; ps = ps->next)
            pages++;
    for (int c = 0; c < MAX_NET_CONNECTIONS; c++)
    {
        pool_kb += ((size_t)ns_cl[c].cap * sizeof(struct Thing)) / 1024;
        if (ns_cc[c].page != NULL)
            for (uint32_t q = 0; q < NS_CC_PAGES; q++)
                if (ns_cc[c].page[q] != NULL)
                    cc_pages++;
    }
    size_t zero_kb = 0; /* the game's state: its 4 KB pages that are all zero */
    if (regions[NsR_Game].base != NULL)
    {
        static const uint8_t zeros[4096];
        for (size_t o = 0; o + 4096 <= regions[NsR_Game].len; o += 4096)
            if (memcmp(regions[NsR_Game].base + o, zeros, 4096) == 0)
                zero_kb += 4;
    }
    snprintf(out, len, "the stream: the game's state %zu KB (all-zero pages %zu KB) and statics %zu KB; the server's copies: "
        "the whole %zu KB (pages in use %zu KB), %zu chunk pages of %zu KB = %zu KB, its clients' thing copies %zu KB, creature "
        "control pages %zu KB; a client's own bytes %zu KB", regions[NsR_Game].len / 1024, zero_kb, regions[NsR_Statics].len / 1024,
        whole_kb, used_kb, pages,
        (size_t)(sizeof(struct NsPageShadow) + NS_PG_SIZE) / 1024, pages * (sizeof(struct NsPageShadow) + NS_PG_SIZE) / 1024,
        pool_kb, cc_pages * NS_PAGE / 1024, (excl_save != NULL) ? excl_save_len / 1024 : 0);
}

TbBool netstate_server_input_waiting(NetUserId user)
{
    if ((user <= SERVER_ID) || (user >= MAX_NET_USERS))
        return false;
    for (GameTurn t = next_input_seq[user]; t < next_input_seq[user] + PACKET_HISTORY_SIZE; t++)
        if (get_history_packet(user, t) != NULL)
            return true;
    const struct Packet *latest = get_latest_history_packet(user); /* (after a gap: as netstate_server_take_input) */
    return (latest != NULL) && ((GameTurnDelta)(latest->turn - next_input_seq[user]) >= PACKET_HISTORY_SIZE);
}

TbBool netstate_server_input_seen(NetUserId user)
{
    return (user > SERVER_ID) && (user < MAX_NET_USERS) && (next_input_seq[user] > 0);
}

/* Thin inputs do not run lockstep checksums. Echo the live team session in
 * that field to discard old cursor, camera and action packets across a seat
 * change. This is a freshness check, never used to grant permissions. */
static TbBigChecksum input_team_session(NetUserId u)
{
    const struct HellhoundMember *m = &game.hh_members[u];
    return m->state == HH_Playing ? m->session : 0;
}

void netstate_server_take_input(NetUserId user, struct Packet *out)
{
    const GameTurn turn = game.play_gameturn;
    if ((user < 0) || (user >= MAX_NET_USERS))
    {
        memset(out, 0, sizeof(*out));
        return;
    }
    if (!network_user_active(user))
    {
        /* a user who left: the packets the host makes for it (leaving the game) */
        const struct Packet *p = get_history_packet(user, turn);
        if (p != NULL)
            *out = *p;
        else
            memset(out, 0, sizeof(*out));
        out->turn = turn;
        return;
    }
    for (;;)
    {
        /* the oldest input not taken yet */
        const struct Packet *best = NULL;
        TbBool later = false;
        for (GameTurn t = next_input_seq[user]; t < next_input_seq[user] + PACKET_HISTORY_SIZE; t++)
        {
            const struct Packet *p = get_history_packet(user, t);
            if (p == NULL)
                continue;
            if (best == NULL)
                best = p;
            else
            {
                later = true;
                break;
            }
        }
        if (best == NULL)
        {
            /* nothing new arrived after a gap: an input number may have been skipped (a keyframe on the client
               restarts nothing, numbers only grow), so look further ahead once */
            const struct Packet *latest = get_latest_history_packet(user);
            if ((latest != NULL) && ((GameTurnDelta)(latest->turn - next_input_seq[user]) >= PACKET_HISTORY_SIZE))
            {
                next_input_seq[user] = latest->turn;
                continue;
            }
            break;
        }
        next_input_seq[user] = best->turn + 1;
        if (best->checksum != input_team_session(user))
            continue;
        /* The returning client has actually seen its new seat. */
        game.hh_members[user].syncing = 0;
        if (later && !packet_has_event(best))
        {
            if (builtin_server_child() && builtin_server_direct_log_on())
                SYNCLOG("Direct: turn %lu skips input %lu (action %d): a later one is here", (unsigned long)turn,
                    (unsigned long)best->turn, (int)best->action);
            continue; /* superseded by a later input: a backlog drains */
        }
        if (builtin_server_child() && builtin_server_direct_log_on())
            SYNCLOG("Direct: turn %lu takes input %lu (action %d)", (unsigned long)turn, (unsigned long)best->turn,
                (int)best->action);
        *out = *best;
        anticheat_check_packet(user, out); /* a command the player may not give never reaches the simulation */
        last_input[user] = *out;
        idle_turns[user] = 0;
        out->turn = turn;
        return;
    }
    /* nothing new: the user keeps still (movement goes on for half a second, to ride out jitter) */
    if (last_input[user].checksum != input_team_session(user)) {
        memset(out, 0, sizeof(*out));
        out->turn = turn;
        return;
    }
    const TbBool had_camera = packet_action_has_camera_position((enum TbPacketAction)last_input[user].action);
    *out = last_input[user];
    out->action = PckA_None;
    out->actn_par1 = 0;
    out->actn_par2 = 0;
    if (!had_camera)
    {
        /* its par3/par4 sit where the camera position goes (a union): kept with no action, they read as a camera
           position (2026-11-08: a dig mark's previous slab and untag mode threw the camera up to 85 slabs away and
           back, turn after turn, while a dig mark was dragged) */
        out->actn_par3 = 0;
        out->actn_par4 = 0;
    }
    out->control_flags &= ~(uint32_t)(PCtr_LBtnClick | PCtr_RBtnClick | PCtr_LBtnRelease | PCtr_RBtnRelease);
    if (++idle_turns[user] > 10)
    {
        out->control_flags &= ~(uint32_t)(PCtr_MoveUp | PCtr_MoveDown | PCtr_MoveLeft | PCtr_MoveRight |
            PCtr_ViewZoomIn | PCtr_ViewZoomOut | PCtr_ViewTiltUp | PCtr_ViewTiltDown | PCtr_ViewTiltReset |
            PCtr_Ascend | PCtr_Descend | PCtr_ViewZoomPos);
    }
    out->turn = turn;
    if (is_packet_empty(out))
        out->turn = turn; /* keep it non-empty for the turn's bookkeeping */
}

/******************************************************************************/
/* events (server) */
static void event_put(const void *p, size_t n)
{
    if ((events_count >= NS_MAX_EVENTS) || (events_len + n > sizeof(events_buf)))
        return;
    memcpy(events_buf + events_len, p, n);
    events_len += n;
}

static int events_suppressed;

enum NsEventKind {
    NsE_ThingSample = 1,
    NsE_PlayerMessage,
    NsE_RoomMessage,
    NsE_PlayerSample,
    NsE_PlayerThingSample,   /* a creature's own sound for one player (D26, 2026-12-07) */
    NsE_PlayerMessageFar,    /* a message for one player, out of earshot of a place (D36, 2026-12-07) */
    NsE_Intimidate,          /* a Tank's Intimidation: its picture (world_intimidate.c, 2026-12-11) */
};

#pragma pack(1)
/* the class of the thing a client last played a sound on, a slot each (its sounds when it is gone) */
static uint8_t sound_thing_class[THINGS_COUNT];

struct NsEvThingSample {
    uint8_t kind;
    uint16_t thing_idx;
    int16_t smptbl_idx;
    uint16_t pitch;
    int8_t fil1D;
    uint8_t ctype;
    uint8_t flags;
    int32_t priority;
    uint32_t loudness;
    uint8_t once;       /* played only where the thing isn't playing it already (the server asked first; 2026-12-12) */
};
struct NsEvPlayerMessage {   /* also NsE_RoomMessage (msg_idx: room kind, delay: message kind) and NsE_PlayerSample */
    uint8_t kind;
    int8_t plyr_idx;
    int32_t msg_idx;
    int32_t delay;
};
struct NsEvPlayerThingSample {
    uint8_t kind;
    int8_t plyr_idx;
    uint16_t thing_idx;
    int16_t smptbl_idx;
    uint8_t snd_kind;   /* the creature's sound kind (CrSnd_*): not again while one of its samples of the kind plays */
    uint8_t flags;      /* thing_play_sample's */
    uint8_t restart;    /* stop the creature's samples of the kind first (a drop's voice) */
    int32_t priority;
    int32_t x, y, z;    /* where the thing was */
};
struct NsEvPlayerMessageFar {
    uint8_t kind;
    int8_t plyr_idx;
    int32_t msg_idx;
    int32_t delay;
    int32_t x, y, z;    /* the place whose earshot the message waits to be out of */
};
struct NsEvIntimidate {
    uint8_t kind;
    uint16_t thing_idx; /* the caster */
    int8_t owner;
    int32_t x, y, z;    /* where it stood */
};
#pragma pack()

/** An event's size by its kind (0: no kind this build records). */
static size_t event_len(uint8_t kind)
{
    switch (kind)
    {
    case NsE_ThingSample:
        return sizeof(struct NsEvThingSample);
    case NsE_PlayerMessage:
    case NsE_RoomMessage:
    case NsE_PlayerSample:
        return sizeof(struct NsEvPlayerMessage);
    case NsE_PlayerThingSample:
        return sizeof(struct NsEvPlayerThingSample);
    case NsE_PlayerMessageFar:
        return sizeof(struct NsEvPlayerMessageFar);
    case NsE_Intimidate:
        return sizeof(struct NsEvIntimidate);
    default:
        return 0;
    }
}

/** The turn's events for one client, into its record. */
/** The turn's events this client can hear (the events a thing it has makes, and the players' ones). */
static void job_events(struct NsClientJob *j)
{
    if (events_count == 0)
        return;
    const size_t at = j->own_len;
    uint16_t n = 0;
    const uint8_t kind = NsK_Events;
    job_put(j, &kind, 1);
    job_put(j, &n, 2);
    for (size_t pos = 0; pos < events_len;)
    {
        const uint8_t k = events_buf[pos];
        const size_t len = event_len(k);
        if (len == 0)
            break; /* (never: only this file records them) */
        if ((k == NsE_ThingSample) || (k == NsE_Intimidate))
        {
            uint16_t idx;
            memcpy(&idx, events_buf + pos + 1, 2);
            if (!client_has_thing(j->c, idx))
            {
                pos += len;
                continue;
            }
        }
        job_put(j, events_buf + pos, len);
        n++;
        pos += len;
    }
    if (j->failed)
        return;
    if (n == 0)
        j->own_len = at;
    else
        memcpy(j->own + at + 1, &n, 2);
}

void netstate_events_suppress(TbBool on)
{
    events_suppressed += on ? 1 : -1;
    if (events_suppressed < 0)
        events_suppressed = 0;
}

void netstate_event_thing_sample(ThingIndex thing_idx, short smptbl_idx, unsigned short pitch, char fil1D, unsigned char ctype,
    unsigned char flags, long priority, unsigned long loudness)
{
    if ((events_suppressed > 0) || !netstate_is_server() || (thing_idx <= 0) || (thing_idx >= THINGS_COUNT))
        return;
    const uint8_t once = ((smptbl_idx != 0) && (smptbl_idx == s3d_last_unplayed_query)) ? 1 : 0;
    s3d_last_unplayed_query = 0;
    /* (a custom sound as -(bank index + 1): the world's machine numbers its custom bank apart, AUD-1) */
    struct NsEvThingSample e = {NsE_ThingSample, (uint16_t)thing_idx, sound_id_for_network(smptbl_idx), pitch, (int8_t)fil1D,
        ctype, flags, (int32_t)priority, (uint32_t)loudness, once};
    event_put(&e, sizeof(e));
    events_count++;
}

/** A message for one player: recorded only when it is a client's (the host plays its own). */
static void event_for_player(uint8_t kind, PlayerNumber plyr_idx, long a, long b)
{
    if ((events_suppressed > 0) || !netstate_is_server() || (!netstate_dedicated() && (plyr_idx == my_player_number)) || (plyr_idx < 0) ||
        (plyr_idx >= PLAYERS_COUNT))
        return;
    struct NsEvPlayerMessage e = {kind, (int8_t)plyr_idx, (int32_t)a, (int32_t)b};
    event_put(&e, sizeof(e));
    events_count++;
}

void netstate_event_player_message(PlayerNumber plyr_idx, long msg_idx, long delay)
{
    event_for_player(NsE_PlayerMessage, plyr_idx, msg_idx, delay);
}

void netstate_event_room_message(PlayerNumber plyr_idx, long rkind, long msg_kind)
{
    event_for_player(NsE_RoomMessage, plyr_idx, rkind, msg_kind);
}

void netstate_event_player_sample(PlayerNumber plyr_idx, long smptbl_idx)
{
    event_for_player(NsE_PlayerSample, plyr_idx, sound_id_for_network((SoundSmplTblID)smptbl_idx), 0);
}

TbBool netstate_player_gets_events(PlayerNumber plyr_idx)
{
    if ((events_suppressed > 0) || !netstate_is_server() || (!netstate_dedicated() && (plyr_idx == my_player_number)))
        return false;
    /* (the computer keepers, heroes and the neutral player have no machine: a spectator's has the neutral player's
       number) */
    return world_player_is_human(plyr_idx);
}

void netstate_event_player_thing_sample(PlayerNumber plyr_idx, const struct Thing *thing, unsigned char snd_kind,
    short smptbl_idx, unsigned char flags, long priority, TbBool restart)
{
    if (!netstate_player_gets_events(plyr_idx) || (thing == NULL) || (thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return;
    struct NsEvPlayerThingSample e = {NsE_PlayerThingSample, (int8_t)plyr_idx, (uint16_t)thing->index,
        sound_id_for_network(smptbl_idx), snd_kind,
        flags, (uint8_t)(restart ? 1 : 0), (int32_t)priority, thing->mappos.x.val, thing->mappos.y.val, thing->mappos.z.val};
    event_put(&e, sizeof(e));
    events_count++;
}

void netstate_event_player_message_far(PlayerNumber plyr_idx, long msg_idx, long delay, const struct Coord3d *pos)
{
    if (!netstate_player_gets_events(plyr_idx) || (pos == NULL))
        return;
    struct NsEvPlayerMessageFar e = {NsE_PlayerMessageFar, (int8_t)plyr_idx, (int32_t)msg_idx, (int32_t)delay, pos->x.val,
        pos->y.val, pos->z.val};
    event_put(&e, sizeof(e));
    events_count++;
}

void netstate_event_intimidate(const struct Thing *caster)
{
    if ((events_suppressed > 0) || !netstate_is_server() || (caster == NULL) || (caster->index <= 0) ||
        (caster->index >= THINGS_COUNT))
        return;
    struct NsEvIntimidate e = {NsE_Intimidate, (uint16_t)caster->index, (int8_t)caster->owner, caster->mappos.x.val,
        caster->mappos.y.val, caster->mappos.z.val};
    event_put(&e, sizeof(e));
    events_count++;
}

TbBool netstate_event_log_on(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_NET_EVENTLOG") != NULL) ? 1 : 0;
    return on != 0;
}

/******************************************************************************/
/* client */
/* the turns that came early (unreliable copies ahead of a lost turn), until the turns before them come */
#define NS_EARLY_MAX 64
#define GAMETURN_MAX_ORDER ((GameTurn)-1)
static struct { uint8_t *raw; size_t len; GameTurn turn; struct NsTiming timing; TbClockMSec came; } order_early[NS_EARLY_MAX];
static int order_early_count;
static GameTurn order_next;
static TbBool order_known;

static void order_hold(uint8_t *raw, size_t len, GameTurn turn, struct NsTiming timing)
{
    for (int i = 0; i < order_early_count; i++)
    {
        if (order_early[i].turn == turn)
        {
            free(raw);
            return;
        }
    }
    if (order_early_count >= NS_EARLY_MAX)
    {
        free(raw); /* its reliable one will come */
        return;
    }
    order_early[order_early_count].timing = timing;
    order_early[order_early_count].came = LbTimerClock();
    order_early[order_early_count].raw = raw;
    order_early[order_early_count].len = len;
    order_early[order_early_count].turn = turn;
    order_early_count++;
}

/** The held turns before `turn` go (they can't be used any more). */
static void order_drop_early(GameTurn turn)
{
    int k = 0;
    for (int i = 0; i < order_early_count; i++)
    {
        if (order_early[i].turn < turn)
            free(order_early[i].raw);
        else
            order_early[k++] = order_early[i];
    }
    order_early_count = k;
}

/** The held turns that are next now, into the queue in order. */
static void order_release(void)
{
    for (TbBool found = true; found && (queue_count < NS_QUEUE_MAX);)
    {
        found = false;
        for (int i = 0; i < order_early_count; i++)
        {
            if (order_early[i].turn != order_next)
                continue;
            const int at = (queue_head + queue_count) % NS_QUEUE_MAX;
            queue[at].data = order_early[i].raw;
            queue[at].len = order_early[i].len;
            queue[at].ready = sim_jitter_ready();
            queue[at].came = order_early[i].came;
            queue[at].timing = order_early[i].timing;
            if (netstate_remote_play())
                playout_arrive(&playback, LbTimerClock(), queue[at].timing.sent_ms,
                    queue[at].timing.turn != 0, playback_tick(), 0);
            queue_count++;
            order_next++;
            order_early[i] = order_early[--order_early_count];
            found = true;
            break;
        }
    }
}

TbError netstate_client_receive(const char *buffer, size_t size)
{
    if (size < sizeof(struct NsWire))
        return Lb_OK;
    struct NsWire w;
    memcpy(&w, buffer, sizeof(w));
    const TbBool zstd = (w.raw_len & NS_WIRE_ZSTD) != 0;
    const TbBool copy = (w.raw_len & NS_WIRE_COPY) != 0;
    const TbBool kscm = (w.raw_len & NS_WIRE_KSCM) != 0;
    w.raw_len &= ~(NS_WIRE_ZSTD | NS_WIRE_COPY | NS_WIRE_KSCM);
    struct NsTiming timing = {0};
    const TbBool stamped = (w.comp_len & NS_WIRE_TIMING) != 0;
    if (stamped)
    {
        if (size < sizeof(w) + sizeof(timing) || kscm)
            return Lb_OK;
        size -= sizeof(timing);
        memcpy(&timing, buffer + size, sizeof(timing));
        w.comp_len &= ~NS_WIRE_TIMING;
    }
    if ((w.comp_len != size - sizeof(w)) || (w.raw_len < sizeof(struct NsHeader)) || (w.raw_len > (256u << 20)) ||
        (w.shared_raw > w.raw_len) || (w.shared_comp > w.comp_len) || ((w.shared_raw == 0) != (w.shared_comp == 0)))
    {
        WARNLOG("Thin client: bad state record (%u bytes)", (unsigned)size);
        return Lb_OK;
    }
    /* The first complete copy was already decoded and queued. Do not
       allocate and decompress it again when reliable delivery catches up. */
    if (stamped && order_known && timing.turn < order_next)
        return Lb_OK;
    uint8_t *raw = (uint8_t *)malloc(w.raw_len);
    if (raw == NULL)
        return Lb_OK;
    const Bytef *z = (const Bytef *)buffer + sizeof(w);
    size_t shared_len = 0, own_len = 0;
    TbBool ok = true;
    if (kscm)
    {
        /* a KSC-M keyframe (this client said it reads it): another build's layout, or damaged, is refused; then it asks
           for a keyframe again and no longer says it reads KSC-M */
        static TbBool spoiled;
        if (!spoiled && (getenv("KFX_NET_KSCMTESTBAD") != NULL))
        {
            spoiled = true;
            kscm_test_spoil_layout(); /* test hook: as a client with another layout (it must refuse KSC-M and carry on) */
        }
        const int64_t kt0 = get_time_tick_ns();
        ok = (w.shared_raw == 0) && kscm_decode(z, w.comp_len, raw, w.raw_len);
        if (ok)
            SYNCLOG("Thin client: KSC-M keyframe, %u bytes from %u, decoded in %.1f ms", (unsigned)w.raw_len, (unsigned)w.comp_len,
                (double)(get_time_tick_ns() - kt0) / 1e6);
        else
        {
            WARNLOG("Thin client: a KSC-M keyframe could not be decoded; asking for another without it");
            client_kscm_refused = true;
            client_send_caps();
            network_spectator_request_resync();
            client_keyframe_asked = true;
        }
    } else
    if (zstd)
    {
        /* zstd with the trained dictionaries (a client says it reads them; 2026-11-09) */
        if (w.shared_raw > 0)
            ok = ns_zstd_decompress(raw, w.shared_raw, z, w.shared_comp, true, &shared_len) && (shared_len == w.shared_raw);
        if (ok)
            ok = ns_zstd_decompress(raw + w.shared_raw, w.raw_len - w.shared_raw, z + w.shared_comp, w.comp_len - w.shared_comp,
                false, &own_len) && (own_len == w.raw_len - w.shared_raw);
    } else
    {
        if (w.shared_raw > 0)
            ok = kfx_zlib_uncompress(raw, w.shared_raw, z, w.shared_comp, &shared_len) && (shared_len == w.shared_raw);
        if (ok)
            ok = kfx_zlib_uncompress(raw + w.shared_raw, w.raw_len - w.shared_raw, z + w.shared_comp, w.comp_len - w.shared_comp,
                &own_len) && (own_len == w.raw_len - w.shared_raw);
    }
    if (!ok)
    {
        free(raw);
        WARNLOG("Thin client: a state record didn't decompress");
        return Lb_OK;
    }
    struct NsHeader h;
    memcpy(&h, raw, sizeof(h));
    if (h.magic != NS_MAGIC)
    {
        free(raw);
        return Lb_OK;
    }
    if (stamped && (timing.turn != h.turn || (h.flags & NsF_Keyframe)))
    {
        free(raw);
        return Lb_OK;
    }
    if ((h.flags & NsF_Keyframe) && network_user_is_spectator(netstate.my_id))
        network_spectator_resync_pending = true; /* ends a joining spectator's wait */
    if (h.flags & NsF_Keyframe)
    {
        /* everything before the keyframe is superseded */
        while (queue_count > 0)
        {
            free(queue[queue_head].data);
            queue_head = (queue_head + 1) % NS_QUEUE_MAX;
            queue_count--;
        }
        client_keyframe_asked = false;
        order_drop_early(GAMETURN_MAX_ORDER);
        order_next = h.turn + 1;
        order_known = true;
        memset(&playback, 0, sizeof(playback));
        applied_input = 0;
    } else if (order_known)
    {
        /* each turn comes twice to a client that takes copies (2026-11-09): the first one is used, in turn order. A
           reliable one is the next the server sent (turns it never sent are skipped); an unreliable copy that came
           early waits for the turns before it */
        if (h.turn < order_next)
        {
            free(raw);
            return Lb_OK; /* had it already */
        }
        if (copy && (h.turn > order_next))
        {
            order_hold(raw, w.raw_len, h.turn, timing);
            return Lb_OK;
        }
        if (h.turn != order_next && !(h.flags & NsF_Batch))
        {
            /* Reliable delivery passing a hole means a record was rejected,
               never sent, or failed allocation. No later delta can repair
               those bytes. Keep showing the last complete state. */
            free(raw);
            if (!client_keyframe_asked)
            {
                WARNLOG("Thin client: missing turn %lu before %lu, requesting a keyframe",
                    (unsigned long)order_next, (unsigned long)h.turn);
                client_send_caps();
                network_spectator_request_resync();
                client_keyframe_asked = true;
            }
            return Lb_OK;
        }
        order_drop_early(h.turn); /* the held ones before it can't come any more (a reliable one came after them) */
        order_next = h.turn + 1;
    }
    if (queue_count >= NS_QUEUE_MAX)
    {
        order_next = h.turn; /* a full queue did not actually accept this delta */
        free(raw);
        if (!client_keyframe_asked)
        {
            WARNLOG("Thin client: %d turns behind the server; asking for a keyframe", queue_count);
            client_send_caps(); /* (before it: its keyframe may be zstd) */
            network_spectator_request_resync();
            client_keyframe_asked = true;
        }
        return Lb_OK;
    }
    const int at = (queue_head + queue_count) % NS_QUEUE_MAX;
    queue[at].data = raw;
    queue[at].len = w.raw_len;
    queue[at].ready = sim_jitter_ready();
    queue[at].came = LbTimerClock();
    queue[at].timing = timing;
    if (netstate_remote_play() && !(h.flags & (NsF_Keyframe | NsF_Batch)))
    {
        playout_arrive(&playback, queue[at].came, timing.sent_ms, stamped, playback_tick(), service_gap);
        service_gap = 0;
    }
    queue_count++;
    order_release();
    {
        /* how evenly the server's turns arrive (a turn every 50 ms when all is well): gaps and the longest, every 400
           turns, once the client plays (a stall the player sees is a long gap) */
        static TbClockMSec last_ms;
        static uint32_t n, over150, over300, over500, over1000, longest;
        const TbClockMSec now = LbTimerClock();
        if (client_has_keyframe && (last_ms != 0))
        {
            const uint32_t gap = (uint32_t)(now - last_ms);
            n++;
            over150 += (gap > 150);
            over300 += (gap > 300);
            over500 += (gap > 500);
            over1000 += (gap > 1000);
            longest = max(longest, gap);
            if (n == 400)
            {
                SYNCLOG("Thin client: turn arrivals: 400, gaps over 150 / 300 / 500 / 1000 ms: %u / %u / %u / %u, longest %u ms",
                    (unsigned)over150, (unsigned)over300, (unsigned)over500, (unsigned)over1000, (unsigned)longest);
                n = over150 = over300 = over500 = over1000 = longest = 0;
            }
        }
        last_ms = now;
    }
    return Lb_OK;
}

void netstate_client_await_keyframe(void)
{
    client_has_keyframe = false;
    if (netstate_is_client()) /* mp: net */
        client_send_caps(); /* (its next keyframe may be zstd) */
}

int netstate_client_queued(void)
{
    if ((queue_count > 0) && (queue[(queue_head + queue_count - 1) % NS_QUEUE_MAX].ready != 0))
    {
        /* (test switch KFX_NET_SIMJITTER: only the turns whose time has come) */
        const TbClockMSec now = LbTimerClock();
        int n = 0;
        while ((n < queue_count) && (queue[(queue_head + n) % NS_QUEUE_MAX].ready <= now))
            n++;
        return n;
    }
    return queue_count;
}

/* reading a record */
struct NsReader {
    const uint8_t *p, *end;
    TbBool bad;
};

static TbBool rd_get(struct NsReader *r, void *dst, size_t n)
{
    if (r->bad || ((size_t)(r->end - r->p) < n))
    {
        r->bad = true;
        return false;
    }
    if (dst != NULL)
        memcpy(dst, r->p, n);
    r->p += n;
    return true;
}

static void rd_varint(struct NsReader *r, uint32_t *v)
{
    uint32_t x = 0;
    for (int shift = 0; shift < 35; shift += 7)
    {
        uint8_t b;
        if (!rd_get(r, &b, 1))
            return;
        x |= (uint32_t)(b & 0x7F) << shift;
        if ((b & 0x80) == 0)
        {
            *v = x;
            return;
        }
    }
    r->bad = true;
}

/** Applies the lines of one page entry to `dst` (`len` bytes long from the page's start). */
static void apply_lines(struct NsReader *r, uint8_t *dst, size_t len)
{
    uint64_t line_mask;
    if (!rd_get(r, &line_mask, sizeof(line_mask)))
        return;
    for (int ln = 0; ln < (int)NS_LINES_PER_PAGE; ln++)
    {
        if (((line_mask >> ln) & 1u) == 0)
            continue;
        uint8_t word_mask;
        if (!rd_get(r, &word_mask, 1))
            return;
        for (int w = 0; w < 8; w++)
        {
            if (((word_mask >> w) & 1u) == 0)
                continue;
            uint8_t byte_mask;
            if (!rd_get(r, &byte_mask, 1))
                return;
            for (int b = 0; b < 8; b++)
            {
                if (((byte_mask >> b) & 1u) == 0)
                    continue;
                uint8_t v;
                if (!rd_get(r, &v, 1))
                    return;
                const size_t off = (size_t)ln * NS_LINE + (size_t)w * 8 + (size_t)b;
                if (off < len)
                    dst[off] = v;
            }
        }
    }
}


static void client_keyframe_mem(int region, const uint8_t *src, size_t len)
{
    if ((region < 0) || (region >= NsR_Count) || (regions[region].base == NULL) || (len != regions[region].len))
        return;
    if (region == NsR_Game)
    {
        /* this machine's own bytes stay */
        if ((excl_save != NULL) && (excl_save_len != max(excl_total, (size_t)1)))
        {
            free(excl_save);
            excl_save = NULL;
        }
        if (excl_save == NULL)
        {
            excl_save_len = max(excl_total, (size_t)1);
            excl_save = (uint8_t *)malloc(excl_save_len);
            if (excl_save != NULL)
                SYNCLOG("Thin client: its own bytes of the game's state kept packed, %lu KB (the state is %lu KB)",
                    (unsigned long)(excl_save_len / 1024), (unsigned long)(regions[region].len / 1024));
        }
        if (excl_save == NULL)
            return;
        excl_pack(excl_save, regions[region].base, 0, 0, true);
        memcpy(regions[region].base, src, len);
        excl_pack(excl_save, regions[region].base, 0, 0, false);
    } else
        memcpy(regions[region].base, src, len);
}

static uint32_t keyframe_pass;
/* the server's rewindable statics are laid out by its compiler and linker: another platform's (a PC server and a
   phone) can't be applied here, so they are left out (what clients show of them is in struct Game) */
static TbBool statics_foreign = false;
static TbBool layout_warned = false;

/* the chunk page a record is changing, gathered once */
static struct WorldPage *cache_pg;
static uint8_t cache_buf[NS_PG_SIZE];

static TbBool cache_flush(void)
{
    TbBool ok = cache_pg == NULL || page_scatter_client(cache_pg, cache_buf, false);
    cache_pg = NULL;
    return ok;
}

/** After the state changed under the client: its own indexes into the state are rebuilt. */
static void client_rebuild_local(void)
{
    /* chains of things on map blocks: from scratch, synced things from the server and this machine's effects */
    if (world_paged)
    {
        for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
        {
            for (int i = 0; i < WP_CHUNK_STL_CELLS; i++)
                pg->map[i].mapwho = 0;
        }
    } else
    {
        for (size_t i = 0; i < sizeof(game.map) / sizeof(game.map[0]); i++)
            game.map[i].block.mapwho = 0;
    }
    /* the thing lists: from the things this client has (the server sends only those near it) */
    static uint8_t in_list[THINGS_COUNT];
    for (ThingIndex i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        if (!thing_exists(thing) && (thing->snd_emitter_id != 0))
        {
            /* a thing gone from this client: its sounds go with it (single player's delete_thing_structure does it).
               Kept, the emitter stayed taken for good (128 in all, then new sounds had none: slaps unheard) and a later
               thing in the slot played from where this one was (2026-12-07). An effect's sounds play on to their end,
               as single player's destroy_effect_thing has it (2026-12-12, "Library research sound doesn't play
               completely": the Library's sparkles last 8 turns, their sound longer; an explosion's too) */
            if ((sound_thing_class[i] == TCls_Effect) || (sound_thing_class[i] == TCls_EffectElem))
                S3DDestroySoundEmitter(thing->snd_emitter_id);
            else
                S3DDestroySoundEmitterAndSamples(thing->snd_emitter_id);
            thing->snd_emitter_id = 0;
            sound_thing_class[i] = 0;
        }
        in_list[i] = thing_exists(thing) && ((thing->alloc_flags & TAlF_IsInStrucList) != 0);
        thing->alloc_flags &= ~TAlF_IsInStrucList;
        thing->next_of_class = 0;
        thing->prev_of_class = 0;
    }
    for (size_t l = 0; l < NS_THING_CLASS_LISTS; l++)
    {
        game.thing_lists[l].index = 0;
        game.thing_lists[l].count = 0;
    }
    for (ThingIndex i = THINGS_COUNT - 1; i > 0; i--)
    {
        if (in_list[i])
            add_thing_to_its_class_list(thing_get(i));
    }
    /* which things are on the map: the server's flag for synced things, this machine's for its own */
    static uint8_t on_map[THINGS_COUNT];
    for (ThingIndex i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        on_map[i] = thing_exists(thing) && ((thing->alloc_flags & TAlF_IsInMapWho) != 0);
        thing->next_on_mapblk = 0;
        thing->prev_on_mapblk = 0;
        thing->alloc_flags &= ~TAlF_IsInMapWho;
    }
    for (ThingIndex i = 1; i < THINGS_COUNT; i++)
    {
        if (!on_map[i])
            continue;
        struct Thing *thing = thing_get(i);
        if (world_paged && map_block_invalid(get_map_block_at(thing->mappos.x.stl.num, thing->mappos.y.stl.num)))
        {
            /* on ground this machine hasn't got (yet): not placed, but its flag stays as the server has it. The server
               sends a flag again only when it changes there, so clearing it here hid the thing for good, even once
               the ground came (2026-11-08: imps an offline keeper had sent far away stayed invisible) */
            thing->alloc_flags |= TAlF_IsInMapWho;
            continue;
        }
        place_thing_in_mapwho(thing);
    }
}

static void client_play_events(struct NsReader *r);

/* the camera positions this client sent lately (a change each), to tell its own moves coming back from the server
   from moves the server made (a new heart after "Start again", a zoom to an event) */
#define NS_SENT_CAMS 512
static MapCoord sent_cam_x[NS_SENT_CAMS], sent_cam_y[NS_SENT_CAMS];
static int sent_cam_head, sent_cam_count;

void netstate_client_sent_camera(MapCoord x, MapCoord y)
{
    if (!netstate_is_client()) /* mp: D18 */
        return;
    if (sent_cam_count > 0)
    {
        const int last = (sent_cam_head + NS_SENT_CAMS - 1) % NS_SENT_CAMS;
        if ((sent_cam_x[last] == x) && (sent_cam_y[last] == y))
            return;
    }
    sent_cam_x[sent_cam_head] = x;
    sent_cam_y[sent_cam_head] = y;
    sent_cam_head = (sent_cam_head + 1) % NS_SENT_CAMS;
    if (sent_cam_count < NS_SENT_CAMS)
        sent_cam_count++;
}

static TbBool camera_sent_recently(MapCoord x, MapCoord y)
{
    const long near = 2 * COORD_PER_STL; /* the packet carries it to 2 map units; the server may clamp it */
    for (int i = 0; i < sent_cam_count; i++)
    {
        const int k = (sent_cam_head + NS_SENT_CAMS - 1 - i) % NS_SENT_CAMS;
        if ((labs((long)sent_cam_x[k] - (long)x) <= near) && (labs((long)sent_cam_y[k] - (long)y) <= near))
            return true;
    }
    return false;
}

#define NS_TOUCHED_MAX 512
static int32_t touched_cx[NS_TOUCHED_MAX], touched_cy[NS_TOUCHED_MAX];
static int touched_count;
static TbBool touched_overflow;

static void touch_page(int32_t cx, int32_t cy)
{
    for (int i = touched_count - 1; i >= 0; i--)
    {
        if ((touched_cx[i] == cx) && (touched_cy[i] == cy))
            return;
    }
    if (touched_count >= NS_TOUCHED_MAX)
    {
        touched_overflow = true;
        return;
    }
    touched_cx[touched_count] = cx;
    touched_cy[touched_count] = cy;
    touched_count++;
}

/* Client static-lighting invalidation boxes collected while applying one record. */
#define NS_LIGHT_BOX_MAX 256
static MapSubtlCoord light_box_x1[NS_LIGHT_BOX_MAX], light_box_y1[NS_LIGHT_BOX_MAX];
static MapSubtlCoord light_box_x2[NS_LIGHT_BOX_MAX], light_box_y2[NS_LIGHT_BOX_MAX];
static int light_box_count;
static TbBool light_box_overflow;

static void light_dirty_box(long x1, long y1, long x2, long y2)
{
    if (light_box_overflow)
        return;
    if (light_box_count >= NS_LIGHT_BOX_MAX)
    {
        light_box_overflow = true;
        return;
    }
    light_box_x1[light_box_count] = (MapSubtlCoord)max(0L, x1);
    light_box_y1[light_box_count] = (MapSubtlCoord)max(0L, y1);
    light_box_x2[light_box_count] = (MapSubtlCoord)min((long)game.map_subtiles_x, x2);
    light_box_y2[light_box_count] = (MapSubtlCoord)min((long)game.map_subtiles_y, y2);
    light_box_count++;
}

static void light_dirty_chunk(int32_t cx, int32_t cy)
{
    const long x1 = (long)cx * WP_CHUNK_STL - 16;
    const long y1 = (long)cy * WP_CHUNK_STL - 16;
    const long x2 = (long)(cx + 1) * WP_CHUNK_STL - 1 + 16;
    const long y2 = (long)(cy + 1) * WP_CHUNK_STL - 1 + 16;
    for (int i = light_box_count - 1; i >= 0; i--)
    {
        if ((light_box_x1[i] == max(0L, x1)) && (light_box_y1[i] == max(0L, y1)) &&
            (light_box_x2[i] == min((long)game.map_subtiles_x, x2)) &&
            (light_box_y2[i] == min((long)game.map_subtiles_y, y2)))
            return;
    }
    light_dirty_box(x1, y1, x2, y2);
}

#define NS_LIGHT_SNAP_MAX ((NS_PAGE / sizeof(struct Light)) + 4)

static int client_lights_overlap(uint8_t region, size_t off, size_t n, int *idx0, int *idx1)
{
    if (region != NsR_Game)
        return 0;
    const size_t base = offsetof(struct Game, lish) + offsetof(struct LightsShadows, lights);
    const size_t end = base + sizeof(game.lish.lights);
    const size_t lo = max(off, base);
    const size_t hi = min(off + n, end);
    if (lo >= hi)
        return 0;
    int i0 = (int)((lo - base) / sizeof(struct Light));
    int i1 = (int)((hi - 1 - base) / sizeof(struct Light));
    if (i0 < 1) i0 = 1;
    if (i1 >= LIGHTS_COUNT) i1 = LIGHTS_COUNT - 1;
    if (i0 > i1)
        return 0;
    *idx0 = i0;
    *idx1 = i1;
    return i1 - i0 + 1;
}

static void client_lights_reconcile(const struct Light *snap, int idx0, int count)
{
    for (int k = 0; k < count; k++)
    {
        const struct Light *old = &snap[k];
        struct Light *cur = &game.lish.lights[idx0 + k];
        const TbBool was_stat = ((old->flags & (LgtF_Allocated | LgtF_Dynamic | LgtF_CanTurnOff)) == (LgtF_Allocated | LgtF_CanTurnOff));
        const TbBool now_stat = ((cur->flags & (LgtF_Allocated | LgtF_Dynamic | LgtF_CanTurnOff)) == (LgtF_Allocated | LgtF_CanTurnOff));
        const TbBool changed = (was_stat != now_stat) ||
            (now_stat && ((old->mappos.x.val != cur->mappos.x.val) || (old->mappos.y.val != cur->mappos.y.val) ||
                          (old->mappos.z.val != cur->mappos.z.val) || (old->radius != cur->radius) ||
                          (old->intensity != cur->intensity)));
        if (!changed && now_stat)
        {
            /* Preserve this client's own rendered state so a host rendering or
             * a dedicated server keeping LgtF_NeedUpdate / range==0 never
             * clobbers our static light tracking. */
            cur->flags = (unsigned char)((cur->flags & ~(LgtF_NeedUpdate | LgtF_OutOfDate)) |
                                         (old->flags & (LgtF_NeedUpdate | LgtF_OutOfDate)));
            if (old->range > 0)
                cur->range = old->range;
            else
                light_seed_range(cur);
            continue;
        }
        if (was_stat)
        {
            const long rad = max((long)old->range, 16L);
            light_dirty_box((long)old->mappos.x.stl.num - rad, (long)old->mappos.y.stl.num - rad,
                (long)old->mappos.x.stl.num + rad, (long)old->mappos.y.stl.num + rad);
        }
        if (now_stat)
        {
            light_seed_range(cur);
            cur->flags |= LgtF_NeedUpdate;
            if (was_stat)
            {
                const long rad = max((long)cur->range, 16L);
                light_dirty_box((long)cur->mappos.x.stl.num - rad, (long)cur->mappos.y.stl.num - rad,
                    (long)cur->mappos.x.stl.num + rad, (long)cur->mappos.y.stl.num + rad);
            }
        }
    }
}

/** Applies one record. */
/* the view goes where the server has this player's camera (a keyframe; a jump the server made, not this machine's own
   packets): the screen layer takes it at the turn's end (local_screen_turns; the layer split, stage 3) */
static TbBool client_view_resync;

TbBool netstate_take_view_resync(void)
{
    const TbBool resync = client_view_resync;
    client_view_resync = false;
    return resync;
}

/* the keyframes this client took: the screen layer takes a keyframe's state as it is (local_ui.c) */
static uint32_t client_keyframes;

uint32_t netstate_keyframes(void)
{
    return client_keyframes;
}

/* test hook KFX_NET_TESTSAY="<s>:<text>|...": chat lines this client sends that many seconds after its first keyframe
   ("#shot": a screenshot instead; "#map": this machine's full-screen map, a test of its screen) */
static void client_test_say(void)
{
    static Uint64 say_from = 0;
    static int say_next = 0;
    const char *ts = getenv("KFX_NET_TESTSAY");
    if ((ts != NULL) && client_has_keyframe && !network_user_is_spectator(netstate.my_id))
    {
        if (say_from == 0)
            say_from = SDL_GetTicks();
        const char *item = ts;
        for (int i = 0; (i < say_next) && (item != NULL); i++)
        {
            item = strchr(item, '|');
            if (item != NULL)
                item++;
        }
        const char *colon = ((item != NULL) && (*item != '\0')) ? strchr(item, ':') : NULL;
        if ((colon != NULL) && (SDL_GetTicks() - say_from >= (Uint64)atol(item) * 1000))
        {
            const char *end = strchr(colon + 1, '|');
            char text[128];
            snprintf(text, sizeof(text), "%.*s", (int)((end != NULL) ? (size_t)(end - colon - 1) : strlen(colon + 1)), colon + 1);
            if (strncmp(text, "#cheat ", 7) == 0)
                anticheat_test(text + 7); /* the anti-cheat: a client that sends what a changed game would */
            else if (strncmp(text, "#cb ", 4) == 0)
                chat_box_test(text + 4); /* the chat box: "#cb eye", "#cb type hello", ... */
            else if (strcmp(text, "#grab") == 0)
                world_colours_test_grab(); /* co-op: an imp into the hand */
            else if (strcmp(text, "#drop") == 0)
                world_colours_test_drop(); /* co-op: the hand's box over the ally's floor */
            else if (strcmp(text, "#map") == 0)
                zoom_to_parchment_map(); /* the full-screen map */
            else if (strcmp(text, "#unmap") == 0)
                zoom_from_parchment_map();
            else if (strcmp(text, "#shot") == 0)
            {
                char fname[64];
                snprintf(fname, sizeof(fname), "scrshots/say_p%d_%d.png", (int)my_player_number, say_next);
                take_screenshot(fname);
            } else
                send_network_chat_message(netstate.my_id, text);
            say_next++;
        }
    }
}

static void client_apply(const uint8_t *data, size_t len)
{
    struct NsReader r = {data, data + len, false};
    struct NsHeader h;
    memset(&h, 0, sizeof(h)); /* (a record shorter than its header: no keyframe flag and turn 0, not whatever was here) */
    rd_get(&r, &h, sizeof(h));
    const TbBool keyframe = (h.flags & NsF_Keyframe) != 0;
    if (keyframe)
        keyframe_pass++;
    touched_count = 0;
    touched_overflow = false;
    light_box_count = 0;
    light_box_overflow = false;
    static uint8_t tmp[NS_PG_SIZE];
    static struct Light light_snap[NS_LIGHT_SNAP_MAX];
    for (;;)
    {
        uint8_t kind;
        if (!rd_get(&r, &kind, 1) || (kind == NsK_End))
            break;
        switch (kind)
        {
        case NsK_MemLines:
        {
            uint8_t region;
            uint32_t page;
            rd_get(&r, &region, 1);
            rd_get(&r, &page, 4);
            if (!r.bad && (region == NsR_Statics) && statics_foreign)
            {
                apply_lines(&r, tmp, NS_PAGE); /* another platform's statics: read past them */
                break;
            }
            if (r.bad || (region >= NsR_Count) || (regions[region].base == NULL) ||
                ((size_t)page * NS_PAGE >= regions[region].len))
            {
                r.bad = true;
                break;
            }
            const size_t off = (size_t)page * NS_PAGE;
            /* this machine's own bytes (the exclusions) stay, whatever the lines say */
            const TbBool keep_own = (region == NsR_Game) && (excl_save != NULL) && (excl_save_len == max(excl_total, (size_t)1));
            const size_t n = min((size_t)NS_PAGE, regions[region].len - off);
            int lgt_i0 = 0, lgt_i1 = -1;
            const int lgt_n = client_lights_overlap(region, off, n, &lgt_i0, &lgt_i1);
            if ((lgt_n > 0) && (lgt_n <= (int)NS_LIGHT_SNAP_MAX))
                memcpy(light_snap, &game.lish.lights[lgt_i0], sizeof(struct Light) * (size_t)lgt_n);
            if (keep_own)
                excl_pack(excl_save, regions[region].base, off, n, true);
            apply_lines(&r, regions[region].base + off, regions[region].len - off);
            if (keep_own)
                excl_pack(excl_save, regions[region].base, off, n, false);
            if ((lgt_n > 0) && (lgt_n <= (int)NS_LIGHT_SNAP_MAX))
                client_lights_reconcile(light_snap, lgt_i0, lgt_n);
            break;
        }
        case NsK_MemRuns:
        {
            uint8_t region = 0;
            uint32_t page = 0, nr = 0;
            rd_get(&r, &region, 1);
            rd_varint(&r, &page);
            rd_varint(&r, &nr);
            const TbBool skip = !r.bad && (region == NsR_Statics) && statics_foreign;
            if (!skip && (r.bad || (region >= NsR_Count) || (regions[region].base == NULL) ||
                ((size_t)page * NS_PAGE >= regions[region].len) || (nr > NS_PAGE)))
            {
                r.bad = true;
                break;
            }
            const size_t off = (size_t)page * NS_PAGE;
            const size_t n = skip ? NS_PAGE : min((size_t)NS_PAGE, regions[region].len - off);
            uint8_t *dst = skip ? tmp : regions[region].base + off;
            const TbBool keep_own = !skip && (region == NsR_Game) && (excl_save != NULL)
                && (excl_save_len == max(excl_total, (size_t)1));
            int lgt_i0 = 0, lgt_i1 = -1;
            const int lgt_n = skip ? 0 : client_lights_overlap(region, off, n, &lgt_i0, &lgt_i1);
            if ((lgt_n > 0) && (lgt_n <= (int)NS_LIGHT_SNAP_MAX))
                memcpy(light_snap, &game.lish.lights[lgt_i0], sizeof(struct Light) * (size_t)lgt_n);
            if (keep_own)
                excl_pack(excl_save, regions[region].base, off, n, true);
            size_t at = 0;
            for (uint32_t k = 0; (k < nr) && !r.bad; k++)
            {
                uint32_t gap = 0, rl = 0;
                rd_varint(&r, &gap);
                rd_varint(&r, &rl);
                if (r.bad || ((size_t)gap + rl > n - at) || (rl == 0))
                {
                    r.bad = true;
                    break;
                }
                at += gap;
                rd_get(&r, dst + at, rl);
                at += rl;
            }
            if (keep_own)
                excl_pack(excl_save, regions[region].base, off, n, false);
            if ((lgt_n > 0) && (lgt_n <= (int)NS_LIGHT_SNAP_MAX))
                client_lights_reconcile(light_snap, lgt_i0, lgt_n);
            break;
        }
        case NsK_MemFull:
        {
            uint8_t region;
            uint32_t n;
            rd_get(&r, &region, 1);
            rd_get(&r, &n, 4);
            if (r.bad || ((size_t)(r.end - r.p) < n))
            {
                r.bad = true;
                break;
            }
            if ((region < NsR_Count) && (regions[region].base != NULL) && (n != regions[region].len))
            {
                if (region == NsR_Statics)
                    statics_foreign = true;
                if (!layout_warned || (region == NsR_Game))
                {
                    layout_warned = true;
                    WARNLOG("Thin client: the server's %s are %u bytes, here %u: %s", (region == NsR_Game) ? "game state" : "statics",
                        (unsigned)n, (unsigned)regions[region].len, (region == NsR_Game) ? "a different version: its state can't be used"
                        : "another platform: left out");
                }
            } else if (region == NsR_Statics)
                statics_foreign = false;
            client_keyframe_mem(region, r.p, n);
            r.p += n;
            break;
        }
        case NsK_PageAdd:
        {
            int32_t cx, cy;
            rd_get(&r, &cx, 4);
            rd_get(&r, &cy, 4);
            if (r.bad || ((size_t)(r.end - r.p) < NS_PG_SIZE))
            {
                r.bad = true;
                break;
            }
            r.bad |= !cache_flush();
            struct WorldPage *pg = world_paged ? wp_create(cx, cy) : NULL;
            if (pg != NULL)
            {
                r.bad |= !page_scatter_client(pg, r.p, true);
                pg->wanted_turn = keyframe_pass; /* marks pages named by this keyframe */
                touch_page(cx, cy);
                light_dirty_chunk(cx, cy);
            }
            r.p += NS_PG_SIZE;
            break;
        }
        case NsK_PageLines:
        {
            int32_t cx, cy;
            uint32_t page;
            rd_get(&r, &cx, 4);
            rd_get(&r, &cy, 4);
            rd_get(&r, &page, 4);
            if (r.bad || ((size_t)page * NS_PAGE >= NS_PG_SIZE))
            {
                r.bad = true;
                break;
            }
            struct WorldPage *pg = world_paged ? wp_page(cx, cy) : NULL;
            if (pg == NULL)
            {
                /* a page this client doesn't have: read past the lines */
                apply_lines(&r, tmp, 0);
                break;
            }
            if (cache_pg != pg)
            {
                r.bad |= !cache_flush();
                page_gather(pg, cache_buf);
                cache_pg = pg;
            }
            const size_t off = (size_t)page * NS_PAGE;
            apply_lines(&r, cache_buf + off, NS_PG_SIZE - off);
            touch_page(cx, cy);
            if (off < NS_PG_MAP)
                light_dirty_chunk(cx, cy);
            break;
        }
        case NsK_PageFree:
        {
            int32_t cx, cy;
            rd_get(&r, &cx, 4);
            rd_get(&r, &cy, 4);
            r.bad |= !cache_flush();
            if (!r.bad && world_paged)
            {
                const struct WorldPage *gone = wp_page_of_subtile((MapSubtlCoord)cx * WP_CHUNK_STL, (MapSubtlCoord)cy * WP_CHUNK_STL);
                if (gone != NULL)
                    world_memory_remember_page(gone->cx, gone->cy, gone->panel); /* (the minimap keeps it) */
                wp_free(cx, cy);
                light_dirty_chunk(cx, cy);
            }
            break;
        }
        case NsK_PageSetEnd:
        {
            r.bad |= !cache_flush();
            if (!world_paged)
                break;
            /* the keyframe named every page the server has: the others go */
            for (struct WorldPage *pg = wp_first(); pg != NULL;)
            {
                struct WorldPage *next = pg->next;
                if (pg->wanted_turn != keyframe_pass)
                {
                    world_memory_remember_page(pg->cx, pg->cy, pg->panel); /* (the minimap keeps it) */
                    wp_free(pg->cx, pg->cy);
                }
                pg = next;
            }
            break;
        }
        case NsK_Events:
            client_play_events(&r);
            break;
        case NsK_ThingLines:
        {
            uint16_t idx;
            rd_get(&r, &idx, 2);
            if (r.bad || (idx == 0) || (idx >= THINGS_COUNT))
            {
                r.bad = true;
                break;
            }
            apply_lines(&r, (uint8_t *)&game.things_data[idx], sizeof(struct Thing));
            break;
        }
        default:
            r.bad = true;
            break;
        }
        if (r.bad)
            break;
    }
    r.bad |= !cache_flush();
    if (r.bad)
    {
        client_has_keyframe = false;
        WARNLOG("Thin client: a broken record at turn %lu; asking for a keyframe", (unsigned long)h.turn);
        if (!client_keyframe_asked)
        {
            client_send_caps(); /* (before it: its keyframe may be zstd) */
            network_spectator_request_resync();
            client_keyframe_asked = true;
        }
        return;
    }
    if (keyframe)
    {
        client_has_keyframe = true;
        SYNCLOG("Thin client: keyframe applied at turn %lu", (unsigned long)h.turn);
        world_rules_keyframe(); /* (the level loaded as its world's was?) */
        if (!client_music_started)
        {
            /* the level's music: a new game starts it in init_player (the local player's set-up), which a thin client
               never runs; the same track, once a session (it keeps playing through later keyframes) */
            client_music_started = true;
            const LevelNumber lvnum = get_loaded_level_number();
            const long safe_lvnum = (lvnum > 0) ? lvnum : 1;
            play_music_track(3 + (int)((safe_lvnum - 1) % 4)); /* tracks 3..6 */
        }
        client_send_caps();
        {
            /* test hook KFX_NET_TESTCHAT=<user>:<text>: once seated, one chat line naming that user as its sender
               (an endless server makes it this client's own) */
            static TbBool test_chat_sent;
            const char *tc = getenv("KFX_NET_TESTCHAT");
            const char *colon = (tc != NULL) ? strchr(tc, ':') : NULL;
            if ((colon != NULL) && !test_chat_sent && !network_user_is_spectator(netstate.my_id))
            {
                test_chat_sent = true;
                send_network_chat_message((NetUserId)atoi(tc), colon + 1);
            }
        }
    }
    /* A live Hellhound handoff changes the local Keeper without changing
       the network user. Follow the authoritative mapping in this frame. */
    const NetUserId self = get_local_user();
    const PlayerNumber seat = get_net_user_player_number(self);
    if (self > SERVER_ID && self < MAX_NET_USERS && seat >= 0 && seat < PLAYERS_COUNT &&
        !network_user_is_spectator(self) && my_player_number != seat)
    {
        SYNCLOG("Hellhound: local user %d moved from Keeper %d to %d", self, (int)my_player_number, (int)seat);
        my_player_number = seat;
        client_view_resync = true;
        touched_overflow = true;
    }
    client_rebuild_local();
    client_test_say(); /* test hook KFX_NET_TESTSAY */
    {
        static struct DungeonCamera last_cam;
        static TbBool last_cam_valid = false;
        const struct DungeonCamera *cam = &get_user_state(get_my_user())->dungeon_camera;
        const long jump = labs((long)cam->x - last_cam.x) + labs((long)cam->y - last_cam.y);
        /* a jump this client's own packets made (its panning, a minimap click, coming back a few turns later) is not
           followed: following it threw the view back to where it was those turns ago, a rubber band while panning */
        /* nor one a camera instance makes (a possession, the zoom to an event, the zoom out of the heart): its camera
           part moves the view, as in single player (local_screen_turns; 2026-12-07, the layer split: a joined
           client jumped to an event clicked, single player's view went there in eight turns) */
        if (!keyframe && last_cam_valid && (jump > 6 * STL_PER_SLB * COORD_PER_STL) && !camera_sent_recently(cam->x, cam->y)
         && !player_instance_controls_camera(get_user_state(get_my_user())->instance_num))
        {
            SYNCLOG("Thin client: the server moved this player's camera %ld slabs, from slab (%d,%d) to (%d,%d): the view follows",
                jump / (STL_PER_SLB * COORD_PER_STL), (int)coord_slab(last_cam.x), (int)coord_slab(last_cam.y),
                (int)coord_slab(cam->x), (int)coord_slab(cam->y));
            client_view_resync = true;
        }
        last_cam = *cam;
        last_cam_valid = true;
    }
    if (keyframe || touched_overflow)
    {
        /* minimap colours and codes of everything; the view goes where the server has this player's camera */
        rederive_local_state();
        if (keyframe)
        {
            network_spectator_finish_seat(); /* a spectator just given a seat: the player's cameras and panel */
            client_view_resync = true;
            client_keyframes++;
        }
    } else
    {
        for (int i = 0; i < touched_count; i++)
            panel_map_update((long)touched_cx[i] * WP_CHUNK_STL, (long)touched_cy[i] * WP_CHUNK_STL, WP_CHUNK_STL, WP_CHUNK_STL);
    }
    if (keyframe || light_box_overflow)
        light_rebuild_after_load();
    else
    {
        for (int i = 0; i < light_box_count; i++)
            light_stat_refresh_area(light_box_x1[i], light_box_y1[i], light_box_x2[i], light_box_y2[i]);
    }
}

TbBool netstate_client_apply_next(void)
{
    if (netstate_client_queued() == 0)
        return false;
    struct NsQueued *q = &queue[queue_head];
    struct NsHeader h;
    memcpy(&h, q->data, sizeof(h));
    {
        /* the turns are applied one after another: a turn skipped or applied twice would be a fault (counted, with
           the record arrival statistics) */
        static GameTurn last_applied;
        static uint32_t applied, out_of_step;
        if ((h.flags & NsF_Keyframe) == 0)
        {
            /* (a record after a batch follows turns that weren't sent: a built-in server fast-forwarding) */
            if (client_has_keyframe && (h.turn != last_applied + 1) && !((h.flags & NsF_Batch) && (h.turn > last_applied)))
            {
                out_of_step++;
                if (out_of_step <= 5)
                    WARNLOG("Thin client: turn %lu applied after turn %lu", (unsigned long)h.turn, (unsigned long)last_applied);
            }
            if ((++applied % 2000) == 0)
                SYNCLOG("Thin client: %u turns applied, %u out of step", (unsigned)applied, (unsigned)out_of_step);
            /* how long each turn of the server's waited here before this machine showed it: added to every action's
               delay on a joined game (2026-12-07, the input lag) */
            static uint64_t waited_sum;
            static TbClockMSec waited_most;
            const TbClockMSec waited = LbTimerClock() - q->came;
            waited_sum += (uint64_t)waited;
            waited_most = max(waited_most, waited);
            if ((applied % 400) == 0)
            {
                SYNCLOG("Thin client: a server turn waited %.1f ms on average (most %lu) before it was shown",
                    (double)waited_sum / 400.0, (unsigned long)waited_most);
                waited_sum = 0;
                waited_most = 0;
            }
        }
        last_applied = h.turn;
    }
    applied_input = q->timing.input;
    server_retries = q->timing.retries;
    if (client_has_keyframe || (h.flags & NsF_Keyframe))
        client_apply(q->data, q->len);
    set_flag_value(game.operation_flags, GOF_SingleLevel, client_single_level);
    builtin_server_pause_keep(); /* (the server's pause as it told it: a paused server streams no turns; B2) */
    client_last_turn_ms = LbTimerClock();
    free(q->data);
    q->data = NULL;
    queue_head = (queue_head + 1) % NS_QUEUE_MAX;
    queue_count--;
    return client_has_keyframe;
}

const struct NetPlayout *netstate_playout(void) { return &playback; }
uint32_t netstate_input_ack(void) { return applied_input; }
uint32_t netstate_server_retries(void) { return server_retries; }

void netstate_service_tick(void)
{
    const uint32_t now = (uint32_t)LbTimerClock();
    if (last_service && now-last_service > service_gap)
        service_gap = now-last_service;
    last_service = now;
}

double netstate_playback_rate(void)
{
    const int queued = netstate_client_queued();
    if (queued <= 0 || !playback.started)
        return 1;
    const double rate = playout_rate(&playback, queued, LbTimerClock()-queue[queue_head].came, playback_tick());
    return rate;
}

TbBool netstate_remote_play(void)
{
    return client_has_keyframe && netstate_is_client() && !builtin_server_playing() /* mp: D19 */
        && !network_user_is_spectator(netstate.my_id);
}

TbBool netstate_client_has_world(void)
{
    return client_has_keyframe;
}

/** The input this thin client sent last (NULL before the first). Its own presentation (the camera, the dig marks)
 *  reads this where lockstep play reads the packet history: a thin client keeps that history by input number. */
const struct Packet *netstate_client_last_input(void)
{
    return client_last_input_valid ? &client_last_input : NULL;
}

/** No turn from the server for a while: say so (the connection times out after 60 s, or comes back). */
void netstate_client_note_stall(void)
{
    static TbClockMSec shown = 0;
    static TbClockMSec paused_at = 0;
    const TbClockMSec now = LbTimerClock();
    if (netstate_remote_play() && !flag_is_set(game.operation_flags, GOF_Paused))
        playout_empty(&playback, now, playback_tick());
    if (flag_is_set(game.operation_flags, GOF_Paused))
        paused_at = now; /* (a paused server sends no turns: B2; nor is it late just after its pause) */
    if (!client_has_keyframe || (client_last_turn_ms == 0) || flag_is_set(game.operation_flags, GOF_Paused))
        return;
    if (dm_result_visible() || (now - client_last_turn_ms < 3000) || (now - paused_at < 3000) || (now - shown < 2000))
        return;
    shown = now;
    show_onscreen_msg(2 * turns_per_second, "%s", world_text("Waiting for the server..."));
}

void netstate_client_send_input(void)
{
    if (!netstate_is_client() || network_user_is_spectator(netstate.my_id)) /* mp: D9 */
        return;
    /* nothing before the first keyframe: this machine's camera isn't where the server has the player yet, and the
       server would move the player's camera to it */
    if (!client_has_keyframe)
        return;
    struct Packet *pckt = get_local_packet();
    world_cards_client();
    pckt->turn = ++input_seq;
    pckt->checksum = input_team_session(netstate.my_id);
    world_hand_predict_input(pckt); /* the Hand picks up and drops at once on this screen (world_hand_predict.c) */
    store_packet_history(netstate.my_id, pckt);
    client_last_input = *pckt;
    client_last_input_valid = true;
    if (exchange_frame_message(pckt, game.packets, sizeof(struct Packet), NETMSG_GAMEPLAY_UNSEQUENCED) != Lb_OK)
        WARNLOG("Thin client: input not sent");
}

/******************************************************************************/
/* events (client) */
static void client_play_events(struct NsReader *r)
{
    uint16_t n;
    if (!rd_get(r, &n, 2))
        return;
    for (uint16_t i = 0; (i < n) && !r->bad; i++)
    {
        uint8_t kind;
        if (!rd_get(r, &kind, 1))
            return;
        r->p--; /* each event starts with its kind */
        switch (kind)
        {
        case NsE_ThingSample:
        {
            struct NsEvThingSample e;
            if (!rd_get(r, &e, sizeof(e)))
                return;
            struct Thing *thing = thing_get(e.thing_idx);
            if (thing_exists(thing) && e.once && (thing->snd_emitter_id != 0) &&
                S3DEmitterIsPlayingSample(thing->snd_emitter_id,
                    (e.smptbl_idx < 0) ? (SoundSmplTblID)(get_custom_offset() + (-e.smptbl_idx) - 1) : e.smptbl_idx))
                break; /* (2026-12-12, "Wizards' fire ball spell sound are buggy": restarted every turn) */
            if (thing_exists(thing))
            {
                sound_thing_class[e.thing_idx] = thing->class_id;
                if ((snd_reinforce_hit > 0) && (e.smptbl_idx >= snd_reinforce_hit) && (e.smptbl_idx < snd_reinforce_hit + snd_reinforce_hit_count))
                {
                    /* an imp's hit on a wall it fortifies: as loud as single player has it for this machine's view (the
                       server chose by its own view; instf_reinforce) */
                    const unsigned short vt = get_user_view_type(get_my_user());
                    e.loudness = ((vt == PVT_CreatureContrl) || (vt == PVT_CreaturePasngr)) ? FULL_LOUDNESS : 32;
                }
                thing_play_sample(thing, e.smptbl_idx, e.pitch, e.fil1D, e.ctype, e.flags, e.priority, e.loudness);
                world_test_note_sample(e.smptbl_idx); /* test hook KFX_WORLD_TESTLIQUID */
            }
            break;
        }
        case NsE_PlayerMessage:
        case NsE_RoomMessage:
        case NsE_PlayerSample:
        {
            struct NsEvPlayerMessage e;
            if (!rd_get(r, &e, sizeof(e)))
                return;
            if (e.plyr_idx != my_player_number)
                break;
            if (kind == NsE_PlayerMessage)
                output_message(e.msg_idx, e.delay);
            else if (kind == NsE_RoomMessage)
                output_room_message(e.plyr_idx, (RoomKind)e.msg_idx, (OutputMessageKind)e.delay);
            else
                play_non_3d_sample(sound_id_from_network((SoundSmplTblID)e.msg_idx));
            if (netstate_event_log_on())
                SYNCLOG("Event test: %s %d for this keeper (%d)", (kind == NsE_PlayerMessage) ? "message" :
                    ((kind == NsE_RoomMessage) ? "room message" : "sample"), (int)e.msg_idx, (int)e.delay);
            break;
        }
        case NsE_PlayerThingSample:
        {
            struct NsEvPlayerThingSample e;
            if (!rd_get(r, &e, sizeof(e)))
                return;
            if (e.plyr_idx != my_player_number)
                break;
            /* a creature's own sound for this keeper (D26): from the creature, as single player plays it (not again
               while one of its samples of the kind plays: play_creature_sound); from where it was if this machine
               hasn't the creature */
            struct Thing *thing = thing_get(e.thing_idx);
            const TbBool here = thing_exists(thing) && (thing->class_id == TCls_Creature);
            TbBool played = false;
            if (here)
            {
                if (e.restart)
                    stop_creature_sound(thing, e.snd_kind);
                if (!playing_creature_sound(thing, e.snd_kind))
                {
                    thing_play_sample(thing, e.smptbl_idx, (SoundPitch)creature_voice_pitch(thing, e.snd_kind), 0, 3, e.flags, e.priority,
                        FULL_LOUDNESS);
                    played = true;
                }
            } else
            {
                struct Coord3d pos;
                pos.x.val = e.x;
                pos.y.val = e.y;
                pos.z.val = e.z;
                play_sound_if_close_to_receiver(&pos, sound_id_from_network(e.smptbl_idx));
                played = true;
            }
            if (netstate_event_log_on())
                SYNCLOG("Event test: creature sound kind %d, sample %d, thing %d (%s)%s", (int)e.snd_kind, (int)e.smptbl_idx,
                    (int)e.thing_idx, here ? "here" : "not here: at its place", played ? "" : ", already playing");
            break;
        }
        case NsE_Intimidate:
        {
            struct NsEvIntimidate e;
            if (!rd_get(r, &e, sizeof(e)))
                return;
            world_intimidate_show(e.thing_idx, e.owner, e.x, e.y, e.z);
            if (netstate_event_log_on())
                SYNCLOG("Event test: Intimidation by thing %d", (int)e.thing_idx);
            break;
        }
        case NsE_PlayerMessageFar:
        {
            struct NsEvPlayerMessageFar e;
            if (!rd_get(r, &e, sizeof(e)))
                return;
            if (e.plyr_idx != my_player_number)
                break;
            /* a fight voice or battle lost/won for this keeper (D36): only out of this machine's earshot, as single
               player judges it for its own listener */
            struct Coord3d pos;
            pos.x.val = e.x;
            pos.y.val = e.y;
            pos.z.val = e.z;
            const TbBool played = output_message_far_from_place(&pos, e.msg_idx, e.delay);
            if (netstate_event_log_on())
                SYNCLOG("Event test: far message %d at (%d,%d): %s", (int)e.msg_idx, (int)(e.x / COORD_PER_STL),
                    (int)(e.y / COORD_PER_STL), played ? "played" : "not played (near, or played recently)");
            break;
        }
        default:
            r->bad = true;
            return;
        }
    }
}

/******************************************************************************/
/* Test switch KFX_NET_RUNSCHECK=1 (server; streaming study, 2026-11-28): the turn's shared part is read back as a
 * client reads it (MemLines and MemRuns) into a mirror of the regions, and every 20 turns the mirror is compared with
 * the shadows (what every client has); a difference outside the excluded bytes is logged. Checks the record formats
 * and what the server leaves out, not the network. */
static void runs_check(size_t shared_end)
{
    static int on = -1;
    static uint8_t *mirror[NsR_Count];
    static uint32_t checks, bad_checks;
    if (on < 0)
        on = (getenv("KFX_NET_RUNSCHECK") != NULL) ? 1 : 0;
    if (!on || rec_failed)
        return;
    TbBool started = false;
    for (int g = 0; g < NsR_Count; g++)
    {
        if ((mirror[g] == NULL) && (shadow[g] != NULL))
        {
            /* every region's mirror starts in the same turn, as the shadows are after this turn's lines */
            mirror[g] = (uint8_t *)malloc(regions[g].len);
            if (mirror[g] == NULL)
            {
                on = 0;
                return;
            }
            memcpy(mirror[g], shadow[g], regions[g].len);
            started = true;
        }
    }
    if (started)
        return; /* this turn's lines are in the shadows already: read from the next turn on */
    struct NsReader r = {rec + sizeof(struct NsHeader), rec + shared_end, false};
    while (r.p < r.end && !r.bad)
    {
        uint8_t kind = 0, region = 0;
        rd_get(&r, &kind, 1);
        rd_get(&r, &region, 1);
        if (r.bad || (region >= NsR_Count) || (mirror[region] == NULL))
        {
            r.bad = true;
            break;
        }
        if (kind == NsK_MemLines)
        {
            uint32_t page = 0;
            rd_get(&r, &page, 4);
            const size_t off = (size_t)page * NS_PAGE;
            if (off >= regions[region].len) { r.bad = true; break; }
            apply_lines(&r, mirror[region] + off, regions[region].len - off);
        } else if (kind == NsK_MemRuns)
        {
            uint32_t page = 0, nr = 0;
            rd_varint(&r, &page);
            rd_varint(&r, &nr);
            const size_t off = (size_t)page * NS_PAGE;
            if (off >= regions[region].len) { r.bad = true; break; }
            const size_t n = min((size_t)NS_PAGE, regions[region].len - off);
            size_t at = 0;
            for (uint32_t k = 0; (k < nr) && !r.bad; k++)
            {
                uint32_t gap = 0, rl = 0;
                rd_varint(&r, &gap);
                rd_varint(&r, &rl);
                if (r.bad || ((size_t)gap + rl > n - at) || (rl == 0)) { r.bad = true; break; }
                at += gap;
                rd_get(&r, mirror[region] + off + at, rl);
                at += rl;
            }
        } else
            r.bad = true;
    }
    if (r.bad)
    {
        bad_checks++;
        WARNLOG("Thin-client server: runs check: the shared part could not be read back at turn %lu", (unsigned long)game.play_gameturn);
        return;
    }
    if ((game.play_gameturn % 20) != 0)
        return;
    checks++;
    size_t differ = 0, first = (size_t)-1;
    int first_region = -1;
    if (mirror[NsR_Game] != NULL)
    {
        /* what never goes in the shared part: the excluded bytes, the things and creature controls (per client), the
           skipped fields - taken as the shadow has them */
        excl_copy(mirror[NsR_Game], shadow[NsR_Game]);
        const size_t t1 = offsetof(struct Game, things_data), c1 = offsetof(struct Game, cctrl_data);
        memcpy(mirror[NsR_Game] + t1, shadow[NsR_Game] + t1, sizeof(game.things_data));
        memcpy(mirror[NsR_Game] + c1, shadow[NsR_Game] + c1, sizeof(game.cctrl_data));
        for (int i = 0; i < skip_count; i++)
            memcpy(mirror[NsR_Game] + skips[i].off, shadow[NsR_Game] + skips[i].off, skips[i].len);
    }
    for (int g = 0; g < NsR_Count; g++)
    {
        if (mirror[g] == NULL)
            continue;
        for (size_t off = 0; off < regions[g].len; off += NS_PAGE)
        {
            const size_t n = min((size_t)NS_PAGE, regions[g].len - off);
            if (memcmp(mirror[g] + off, shadow[g] + off, n) == 0)
                continue;
            for (size_t b = 0; b < n; b++)
                if (mirror[g][off + b] != shadow[g][off + b])
                {
                    differ++;
                    if (first == (size_t)-1)
                    {
                        first = off + b;
                        first_region = g;
                    }
                }
        }
    }
    if (differ > 0)
        bad_checks++;
    char where[96] = "";
    if ((first_region == NsR_Game) && (first != (size_t)-1))
        fs_path_of(first, where, sizeof(where));
    if (differ > 0)
        SYNCLOG("Thin-client server: runs check: first difference in region %d, %s", first_region, where);
    if ((differ > 0) || ((checks % 50) == 0))
        SYNCLOG("Thin-client server: runs check at turn %lu: %s (%lu bytes differ, first at %ld; %u checks, %u bad; this turn %s)",
            (unsigned long)game.play_gameturn, (differ == 0) ? "identical" : "DIFFERENT", (unsigned long)differ,
            (long)((first == (size_t)-1) ? -1 : (long)first), (unsigned)checks, (unsigned)bad_checks, ns_runs_turn ? "runs" : "lines");
}

/* KFX_NET_SIMCHECK */
static void simcheck_apply(const uint8_t *from, const uint8_t *to)
{
    struct NsReader r = {from, to, false};
    while ((r.p < r.end) && !r.bad)
    {
        uint8_t kind;
        uint16_t idx;
        if (!rd_get(&r, &kind, 1) || (kind != NsK_ThingLines) || !rd_get(&r, &idx, 2) || (idx == 0) || (idx >= THINGS_COUNT))
        {
            r.bad = true;
            break;
        }
        apply_lines(&r, (uint8_t *)&simcheck_things[idx], sizeof(struct Thing));
    }
    if (r.bad)
        simcheck_bad += 1000000;
}

static void simcheck_compare(NetUserId c)
{
    static const struct Thing zero_thing;
    for (ThingIndex i = 1; i < THINGS_COUNT; i++)
    {
        const struct Thing *mine = cl_copy(c, i);
        struct Thing want = (mine != NULL) ? *mine : zero_thing;
        keep_client_bytes(&want, &simcheck_things[i]);
        if (memcmp(&want, &simcheck_things[i], sizeof(struct Thing)) != 0)
            simcheck_bad++;
    }
    simcheck_turns++;
    if ((simcheck_turns % 200) == 0)
    {
        SYNCLOG("Thin-client server: user %d's things against a client's: %u mismatches in %u turns (%d copies kept, %u dropped by all clients)",
            (int)c, (unsigned)simcheck_bad, (unsigned)simcheck_turns, ns_cl[c].used - ns_cl[c].nfree, (unsigned)stats_dropped_copies);
    }
}

static uint32_t simcheck_cc_bad, simcheck_cc_compared;

static void simcheck_cc_apply_compare(NetUserId c, const uint8_t *from, const uint8_t *to, TbBool whole)
{
    if (simcheck_cc == NULL)
        return;
    struct NsReader r = {from, to, false};
    while ((r.p < r.end) && !r.bad)
    {
        uint8_t kind, region;
        uint32_t page;
        if (!rd_get(&r, &kind, 1) || (kind != NsK_MemLines) || !rd_get(&r, &region, 1) || !rd_get(&r, &page, 4) ||
            (region != NsR_Game) || (page < NS_CC_PAGE_FIRST) || (page >= NS_CC_PAGE_END))
        {
            r.bad = true;
            break;
        }
        const size_t off = (size_t)page * NS_PAGE - NS_CC_OFF;
        apply_lines(&r, simcheck_cc + off, NS_CC_LEN - off);
    }
    if (r.bad)
        simcheck_cc_bad += 1000000;
    /* the wanted creatures, as the client has them, against the live ones (the client's own bytes aside), in the pages
       wholly inside the controls */
    const struct NsCcClient *cc = &ns_cc[c];
    static uint8_t want[sizeof(struct CreatureControl)];
    for (uint32_t k = 1; k < CREATURES_COUNT; k++)
    {
        /* For a simulated watcher, verify skipped slots too, including retired controls. */
        if (!whole && (cc->wanted[k >> 3] & (1u << (k & 7))) == 0)
            continue;
        const size_t a = NS_CC_OFF + (size_t)k * NS_CC_SIZE;
        if ((a < (size_t)NS_CC_PAGE_FIRST * NS_PAGE) || (a + NS_CC_SIZE > (size_t)NS_CC_PAGE_END * NS_PAGE))
            continue;
        memcpy(want, (const uint8_t *)&game + a, NS_CC_SIZE);
        /* the client's own bytes: as the client has them */
        for (int i = 0; i < excl_count; i++)
        {
            const struct NsExcl *e = &excl[i];
            if ((e->count <= 1) || (e->off < NS_CC_OFF) || (e->off >= NS_CC_OFF + NS_CC_SIZE))
                continue;
            const size_t fo = e->off - NS_CC_OFF;
            memcpy(want + fo, simcheck_cc + (a - NS_CC_OFF) + fo, e->len);
        }
        simcheck_cc_compared++;
        if (memcmp(want, simcheck_cc + (a - NS_CC_OFF), NS_CC_SIZE) != 0)
            simcheck_cc_bad++;
    }
    if ((simcheck_turns % 200) == 0)
        SYNCLOG("Thin-client server: user %d's creature controls against a client's: %u mismatches in %u compared",
            (int)c, (unsigned)simcheck_cc_bad, (unsigned)simcheck_cc_compared);
}


/******************************************************************************/
void netstate_level_start(void)
{
    world_cards_reset();
    client_last_input_valid = false;
    applied_input = last_service = service_gap = server_retries = 0;
    memset(&playback, 0, sizeof(playback));
    client_last_turn_ms = 0;
    client_single_level = flag_is_set(game.operation_flags, GOF_SingleLevel);
    builtin_server_pause_reset();
    regions[NsR_Game].base = (uint8_t *)&game;
    regions[NsR_Game].len = sizeof(game);
    unsigned char *st = NULL;
    size_t st_len = 0;
    replay_rewind_tracked_statics(&st, &st_len);
    regions[NsR_Statics].base = st;
    regions[NsR_Statics].len = st_len;
    {
        /* KSC-M keyframes: the plan from the save tables (a client says it reads them only once this is ready) */
        const struct KscmFrame kfr = {(uint32_t)sizeof(struct NsHeader), (uint8_t)NsK_MemFull, (uint8_t)NsK_PageAdd, (uint8_t)NsR_Game,
            (uint32_t)NS_PG_MAP, (uint32_t)NS_PG_STAT, (uint32_t)NS_PG_LIGHT, (uint32_t)NS_PG_SLAB, (uint32_t)NS_PG_EXT};
        client_kscm_ready = (kscm_init(&kfr) != 0);
    }
    excl_setup();
    netstate_take_all_users();
    if (netstate_is_client()) /* mp: net */
        client_send_caps(); /* (a joiner says it before its first keyframe) */
    /* a thin client that stops for a while (a dragged window, a hang) holds nobody up, so it is kept for a minute */
    if (network_is_active() && (getenv("KFX_NET_LOCKSTEP") == NULL))
        LbNetwork_SetPeerTimeout(60000);
    server_started = false;
    keyframe_wanted = numask_none();
    known_clients = numask_none();
    sim_mask = numask_none();
    memset(next_input_seq, 0, sizeof(next_input_seq));
    memset(last_input, 0, sizeof(last_input));
    memset(idle_turns, 0, sizeof(idle_turns));
    events_count = 0;
    events_len = 0;
    client_has_keyframe = false;
    client_keyframe_asked = false;
    client_music_started = false;
    roles_client_reset(); /* the next server says its own */
    chat_box_reset();
}

void netstate_level_end(void)
{
    world_cards_reset();
    shared_plan_ready = false;
    free(mem_entry);
    mem_entry = NULL;
    mem_entry_count = mem_entry_cap = 0;
    for (int r = 0; r < NsR_Count; r++)
    {
        kernel_zero_pages_free(shadow[r], shadow_len[r]);
        shadow[r] = NULL;
        shadow_len[r] = 0;
        free(shadow_used[r]);
        shadow_used[r] = NULL;
    }
    free_page_shadows();
    for (NetUserId c = 0; c < MAX_NET_CONNECTIONS; c++)
        cl_free(c);
    while (queue_count > 0)
    {
        free(queue[queue_head].data);
        queue_head = (queue_head + 1) % NS_QUEUE_MAX;
        queue_count--;
    }
    queue_head = 0;
    while (order_early_count)
        free(order_early[--order_early_count].raw);
    order_known = false;
    order_next = 0;
    kf_stop_all();
    if (!dm_room.host) wnet_server_end();
    wnet_hub_stop();
    free(excl_save);
    excl_save = NULL;
    excl_save_len = 0;
    server_started = false;
    client_has_keyframe = false;
    LbNetwork_SetPeerTimeout(PEER_TIMEOUT_MS);
}

#ifdef __cplusplus
}
#endif
