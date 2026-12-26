/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_genahead.c
 *     Endless world: chunks generated ahead on a worker thread (streaming study 2026-11-28; on by default,
 *     KFX_WORLD_GENAHEAD=0 turns it off).
 * @par Why it keeps the game the same:
 *     The generator's answer for a chunk depends only on the seed, its version and the chunk (tests/world_gen/
 *     order_test.c: two worlds, any order, byte-identical), so a second generator on a worker gives the very bytes the
 *     game's own would. The game asks the worker ahead (the chunk manager's next candidates, a raid's search box) and,
 *     when it needs a chunk, takes the worker's copy if it is there, else generates it itself as before. What the
 *     game does never depends on whether the copy was ready: only how long it took. Replays, servers and joiners see
 *     the same world.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_genahead.h"
#include "world_stronghold.h"
#include "globals.h"

#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
/* A simultaneous wake of 40 keepers asks for about 6,800 previews.
 * Store only the coordinates here. Full requests have a separate queue. */
#define WGA_QUEUE 32768 /* a pass over 100 awake keepers can ask for 20,000 previews */
/* slab and owner in one byte, 272 B per slot: 2.1 MiB in a 32-bit game, 17 MiB on a 64-bit one (a server with 100 awake keepers asks
   for some 15,000 chunks of raid search boxes) */
#define WGA_PEEK_SLOTS ((sizeof(void *) >= 8) ? 65536 : 8192)
#define WGA_FULL_SLOTS 64   /* whole chunks (~17 KB each) for the chunk manager's next loads */
#define WGA_PROBE 16

enum { WgaFree = 0, WgaPending, WgaRunning, WgaReady };

struct WgaPeek {
    int32_t cx, cy;
    uint8_t state;
    uint32_t age;
    uint8_t cells[WG_CHUNK_CELLS];
};
_Static_assert(WgS_COUNT <= 64 && WgO_Keeper < 4, "preview cell encoding");

/* Only the disposable worker cache uses this representation. Decline a
 * preview outside the encoding rather than returning a truncated value. */
static void publish_peek(struct WgaPeek *p, const struct WgChunk *ch)
{
    for (int i = 0; i < WG_CHUNK_CELLS; i++) {
        if (ch->slabs[i] >= 64 || ch->owners[i] >= 4) {
            p->state = WgaFree;
            return;
        }
        p->cells[i] = ch->slabs[i] | (ch->owners[i] << 6);
    }
    p->state = WgaReady;
}
struct WgaFull {
    int32_t cx, cy;
    uint8_t state;
    uint32_t age;
    struct WgChunk ch;
};
struct WgaJob {
    int32_t cx, cy;
    uint8_t full;
};

static int wga_on = -1;
#define WGA_WORKERS 3
static SDL_Thread *workers[WGA_WORKERS];
static struct WgWorld *generators[WGA_WORKERS];
static int worker_count;
static struct WgaJob urgent[WGA_FULL_SLOTS];
static uint32_t urgent_head, urgent_tail;
static SDL_Mutex *wga_lock;
static SDL_Condition *wga_cond;
static volatile int wga_quit;
static struct WgaJob wga_q[WGA_QUEUE];
static uint32_t wga_qhead, wga_qtail; /* (tail - head) jobs waiting */
static struct WgaPeek *wga_peeks;
static uint32_t peek_slots, peek_inserts;
static TbBool tried_growing;
static struct WgaFull *wga_fulls;
static uint32_t wga_clock;
static unsigned long st_requested, st_used, st_made, st_dropped;

TbBool wga_enabled(void)
{
    if (wga_on < 0)
    {
        const char *v = getenv("KFX_WORLD_GENAHEAD");
        wga_on = ((v == NULL) || (strcmp(v, "0") != 0)) ? 1 : 0;
    }
    return wga_on > 0;
}

static uint32_t wga_hash(int32_t cx, int32_t cy)
{
    const uint64_t key = ((uint64_t)(uint32_t)cx << 32) | (uint32_t)cy;
    return (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 32);
}

/** The slot of a chunk (state != WgaFree), or with `make` a slot for it (the oldest in its probe window). Locked. */
static struct WgaPeek *peek_slot(int32_t cx, int32_t cy, TbBool make)
{
    const uint32_t h = wga_hash(cx, cy);
    struct WgaPeek *oldest = NULL;
    for (int i = 0; i < WGA_PROBE; i++)
    {
        struct WgaPeek *p = &wga_peeks[(h + i) & (peek_slots - 1)];
        if ((p->state != WgaFree) && (p->cx == cx) && (p->cy == cy))
            return p;
        if (p->state == WgaFree)
        {
            if ((oldest == NULL) || (oldest->state != WgaFree))
                oldest = p; /* the first free one */
        } else if ((oldest == NULL) || ((oldest->state != WgaFree) && (p->age < oldest->age)))
            oldest = p;     /* else the oldest */
    }
    if (!make)
        return NULL;
    oldest->cx = cx;
    oldest->cy = cy;
    oldest->state = WgaFree;
    oldest->age = ++wga_clock;
    ++peek_inserts;
    return oldest;
}

/* Under wga_lock, before acquiring any slot pointers. Pending and running
 * jobs carry coordinates and look up their slots again on completion.
 * A crowded 32-bit table used to evict previews faster than the worker
 * could finish them, even with the same search boxes every pass. */
static void grow_preview_table(void)
{
    if (tried_growing || peek_slots >= 32768 || peek_inserts < peek_slots * 3 / 4)
        return;
    tried_growing = true;
    struct WgaPeek *larger = (struct WgaPeek *)calloc(32768, sizeof(*larger));
    if (!larger)
        return; /* optional cache, preserve the old one */
    struct WgaPeek *old = wga_peeks;
    const uint32_t count = peek_slots;
    wga_peeks = larger;
    peek_slots = 32768;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (old[i].state == WgaFree)
            continue;
        struct WgaPeek *p = peek_slot(old[i].cx, old[i].cy, true);
        *p = old[i];
    }
    free(old);
}

static struct WgaFull *full_slot(int32_t cx, int32_t cy, TbBool make)
{
    struct WgaFull *oldest = NULL;
    for (int i = 0; i < WGA_FULL_SLOTS; i++)
    {
        struct WgaFull *f = &wga_fulls[i];
        if ((f->state != WgaFree) && (f->cx == cx) && (f->cy == cy))
            return f;
        if (f->state == WgaFree)
        {
            if ((oldest == NULL) || (oldest->state != WgaFree))
                oldest = f;
        } else if ((oldest == NULL) || ((oldest->state != WgaFree) && (f->age < oldest->age)))
            oldest = f;
    }
    if (!make)
        return NULL;
    oldest->cx = cx;
    oldest->cy = cy;
    oldest->state = WgaFree;
    oldest->age = ++wga_clock;
    return oldest;
}

/* A stronghold is decided up to several chunks before its footprint is
 * needed. Only natural terrain, the pure layout and approach are safe
 * here. The game still decides sites, assigns contents and places them. */
#define WGA_GROUNDS 16
struct WgaGround {
    struct WgaSite site;
    int side, rows;
    uint32_t age;
    TbBool busy, finished, prepared;
    uint8_t ground[SH_SIDE * SH_SIDE];
    struct ShLayout layout;
    struct ShApproach approach;
};
static struct WgaGround grounds[WGA_GROUNDS];

static TbBool same_site(const struct WgaSite *a, const struct WgaSite *b)
{
    return a->cx == b->cx && a->cy == b->cy && a->world == b->world && a->seed == b->seed &&
        a->fort == b->fort && a->tier == b->tier && a->bridges == b->bridges && a->version == b->version;
}

void wga_request_ground(const struct WgaSite *site)
{
    if (!worker_count) return;
    const int side = sh_layout_size(site->fort, site->tier);
    if (side <= 0 || side > SH_SIDE) return;
    SDL_LockMutex(wga_lock);
    struct WgaGround *slot = &grounds[0];
    for (int i = 0; i < WGA_GROUNDS; ++i) {
        struct WgaGround *g = &grounds[i];
        if (g->side && same_site(&g->site, site)) {
            SDL_UnlockMutex(wga_lock);
            return;
        }
        if (!g->side || (slot->side && g->age < slot->age)) slot = g;
    }
    slot->site = *site;
    slot->side = side;
    slot->rows = 0;
    slot->busy = slot->finished = slot->prepared = false;
    slot->age = ++wga_clock;
    SDL_SignalCondition(wga_cond);
    SDL_UnlockMutex(wga_lock);
}

int wga_take_ground(const struct WgaSite *site, uint8_t *out, struct ShLayout *layout,
    struct ShApproach *approach, TbBool *prepared)
{
    *prepared = false;
    if (!worker_count) return 0;
    int rows = 0;
    SDL_LockMutex(wga_lock);
    for (int i = 0; i < WGA_GROUNDS; ++i) {
        struct WgaGround *g = &grounds[i];
        if (!g->side || !same_site(&g->site, site)) continue;
        rows = g->rows;
        memcpy(out, g->ground, rows * g->side);
        if (g->prepared) {
            *layout = g->layout;
            *approach = g->approach;
            *prepared = true;
        }
        g->side = 0;
        break;
    }
    SDL_UnlockMutex(wga_lock);
    return rows;
}

/* Enter and leave locked. Snapshot private inputs, then release the lock
 * during generation. A consumed or evicted slot discards any late result. */
static TbBool wga_ground_row(struct WgWorld *gen)
{
    struct WgaGround *slot = NULL;
    for (int i = 0; i < WGA_GROUNDS; ++i) {
        struct WgaGround *g = &grounds[i];
        if (g->side && !g->finished && !g->busy && (!slot || g->age < slot->age)) slot = g;
    }
    if (!slot) return false;
    const uint32_t age = slot->age;
    const int row = slot->rows, n = slot->side;
    const struct WgaSite s = slot->site;
    slot->busy = true;
    if (row < n) {
        SDL_UnlockMutex(wga_lock);
        uint8_t cells[SH_SIDE];
        for (int i = 0; i < n; ++i)
            cells[i] = (uint8_t)wg_terrain_at(gen, s.cx-n/2+i, s.cy-n/2+row);
        SDL_LockMutex(wga_lock);
        if (slot->age == age && slot->side == n) {
            memcpy(slot->ground + row*n, cells, n);
            slot->rows++;
            slot->busy = false;
        }
        return true;
    }
    uint8_t terrain[SH_SIDE * SH_SIDE], rotated[SH_SIDE * SH_SIDE];
    memcpy(terrain, slot->ground, n*n);
    SDL_UnlockMutex(wga_lock);
    struct OpRng rng;
    int dir, mirror;
    sh_orientation(s.tier, s.seed, &dir, &mirror, &rng);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            int u, v;
            sh_rotate(n, dir, mirror ? n-1-x : x, y, &u, &v);
            rotated[y*n+x] = terrain[v*n+u];
        }
    struct ShLayout layout;
    struct ShApproach approach = {0};
    const struct ShLand land = {s.world, s.cx, s.cy, wg_biome_at(gen, s.cx, s.cy), rotated};
    const TbBool ok = sh_land_layout(&layout, s.fort, s.tier, s.seed, s.bridges, s.version, &land);
    if (ok && s.version >= WG_BLEND_VERSION)
        sh_approach(&approach, gen, wg_terrain_at, s.cx, s.cy, n, dir, land.biome);
    SDL_LockMutex(wga_lock);
    if (slot->age == age && slot->side == n) {
        if (ok) {
            slot->layout = layout;
            slot->approach = approach;
            slot->prepared = true;
        }
        slot->finished = true;
        slot->busy = false;
    }
    return true;
}

/* A full freeze pass touches many pages on the game thread. Only defer
 * speculative jobs, always honour new loads, and wake even if turns stop. */
static Uint64 preview_after;
void wga_yield_previews(void)
{
    if (!worker_count) return;
    SDL_LockMutex(wga_lock);
    if (wga_qhead != wga_qtail)
        preview_after = SDL_GetTicks() + 40;
    SDL_UnlockMutex(wga_lock);
}

static int wga_worker(void *data)
{
    struct WgWorld *generator = data;
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    struct WgChunk *ch = (struct WgChunk *)malloc(sizeof(struct WgChunk));
    if (ch == NULL)
        return 0;
    SDL_LockMutex(wga_lock);
    while (!wga_quit)
    {
        if (urgent_head == urgent_tail)
        {
            if (wga_ground_row(generator)) continue;
            if (wga_qhead == wga_qtail) {
                SDL_WaitCondition(wga_cond, wga_lock);
                continue;
            }
            if (preview_after) {
                const Uint64 now = SDL_GetTicks();
                if (now < preview_after) {
                    SDL_WaitConditionTimeout(wga_cond, wga_lock, (Sint32)(preview_after - now));
                    continue;
                }
                preview_after = 0;
            }
        }
        const struct WgaJob job = urgent_head != urgent_tail ?
            urgent[urgent_head++ % WGA_FULL_SLOTS] : wga_q[wga_qhead++ % WGA_QUEUE];
        struct WgaPeek *p = peek_slot(job.cx, job.cy, false);
        struct WgaFull *f = full_slot(job.cx, job.cy, false);
        /* A full request can promote a queued preview. Both jobs share one
           calculation, even when the second request arrives during generation. */
        if (job.full ? (!f || f->state != WgaPending) : (!p || p->state != WgaPending))
            continue;
        if (p && p->state == WgaPending) p->state = WgaRunning;
        if (f && f->state == WgaPending) f->state = WgaRunning;
        SDL_UnlockMutex(wga_lock);
        const int err = wg_generate_chunk(generator, job.cx, job.cy, ch);
        SDL_LockMutex(wga_lock);
        st_made++;
        p = peek_slot(job.cx, job.cy, false);
        f = full_slot(job.cx, job.cy, false);
        if (err != 0) {
            if (p && p->state == WgaRunning) p->state = WgaFree;
            if (f && f->state == WgaRunning) f->state = WgaFree;
            continue;
        }
        if ((p != NULL) && (p->state == WgaRunning))
        {
            publish_peek(p, ch);
        }
        if ((f != NULL) && (f->state == WgaRunning))
        {
            memcpy(&f->ch, ch, sizeof(*ch));
            f->state = WgaReady;
        }
    }
    SDL_UnlockMutex(wga_lock);
    free(ch);
    return 0;
}

void wga_start(uint64_t seed, int version, int rival_min_dist, const struct WgOptions *options)
{
    wga_stop();
    if (!wga_enabled())
        return;
    peek_slots = WGA_PEEK_SLOTS;
    peek_inserts = 0;
    tried_growing = false;
    wga_peeks = (struct WgaPeek *)calloc(peek_slots, sizeof(struct WgaPeek));
    wga_fulls = (struct WgaFull *)calloc(WGA_FULL_SLOTS, sizeof(struct WgaFull));
    wga_lock = SDL_CreateMutex();
    wga_cond = SDL_CreateCondition();
    if ((wga_peeks == NULL) || (wga_fulls == NULL) || (wga_lock == NULL) || (wga_cond == NULL))
    {
        wga_stop();
        return;
    }
    memset(grounds, 0, sizeof(grounds));
    wga_quit = 0;
    preview_after = 0;
    wga_qhead = wga_qtail = urgent_head = urgent_tail = 0;
    st_requested = st_made = st_used = st_dropped = 0;
    const char *v = getenv("KFX_WORLD_GENWORKERS");
    int count = v ? atoi(v) : 1;
    if (count < 1) count = 1;
    if (count > WGA_WORKERS) count = WGA_WORKERS;
    for (int i = 0; i < count; i++) {
        generators[i] = wg_world_custom(seed, version, options);
        if (!generators[i]) break;
        wg_defer_gem_end(generators[i]);
        if (rival_min_dist > 0) wg_world_set_rival_min_dist(generators[i], rival_min_dist);
        workers[i] = SDL_CreateThread(wga_worker, "genahead", generators[i]);
        if (!workers[i]) {
            wg_world_destroy(generators[i]);
            generators[i] = NULL;
            break;
        }
        worker_count++;
    }
    if (!worker_count) wga_stop();
    else SYNCLOG("World: chunks generated ahead by %d worker(s)", worker_count);
}

void wga_stop(void)
{
    if (worker_count) {
        SDL_LockMutex(wga_lock);
        wga_quit = 1;
        SDL_BroadcastCondition(wga_cond);
        SDL_UnlockMutex(wga_lock);
        for (int i = 0; i < worker_count; i++) {
            SDL_WaitThread(workers[i], NULL);
            wg_world_destroy(generators[i]);
            workers[i] = NULL;
            generators[i] = NULL;
        }
        worker_count = 0;
    }
    if (wga_cond != NULL)
        SDL_DestroyCondition(wga_cond);
    if (wga_lock != NULL)
        SDL_DestroyMutex(wga_lock);
    wga_cond = NULL;
    wga_lock = NULL;
    free(wga_peeks);
    free(wga_fulls);
    wga_peeks = NULL;
    wga_fulls = NULL;
}

void wga_request(int32_t cx, int32_t cy, TbBool full)
{
    if (!worker_count)
        return;
    SDL_LockMutex(wga_lock);
    if (!full)
        grow_preview_table();
    struct WgaPeek *p = peek_slot(cx, cy, false);
    if (!full && p) {
        SDL_UnlockMutex(wga_lock);
        return; /* already requested, no need to search the full-chunk cache */
    }
    struct WgaFull *f = full_slot(cx, cy, false);
    if (full && !f) {
        if (p && p->state == WgaRunning) {
            full_slot(cx, cy, true)->state = WgaRunning;
        } else if (urgent_tail - urgent_head < WGA_FULL_SLOTS) {
            full_slot(cx, cy, true)->state = WgaPending;
            urgent[urgent_tail++ % WGA_FULL_SLOTS] = (struct WgaJob){cx, cy, 1};
            st_requested++;
            SDL_SignalCondition(wga_cond);
        } else st_dropped++; /* no phantom pending slot: retry next pass */
    } else if (!full && !p) {
        if (f && f->state == WgaReady) {
            p = peek_slot(cx, cy, true);
            publish_peek(p, &f->ch);
        } else if (f && f->state == WgaRunning) {
            peek_slot(cx, cy, true)->state = WgaRunning;
        } else if (wga_qtail - wga_qhead < WGA_QUEUE) {
            peek_slot(cx, cy, true)->state = WgaPending;
            wga_q[wga_qtail++ % WGA_QUEUE] = (struct WgaJob){cx, cy, 0};
            st_requested++;
            SDL_SignalCondition(wga_cond);
        } else st_dropped++;
    }
    SDL_UnlockMutex(wga_lock);
}

TbBool wga_take_full(int32_t cx, int32_t cy, struct WgChunk *out)
{
    if (!worker_count)
        return false;
    TbBool got = false;
    SDL_LockMutex(wga_lock);
    struct WgaFull *f = full_slot(cx, cy, false);
    if ((f != NULL) && (f->state == WgaReady))
    {
        memcpy(out, &f->ch, sizeof(*out));
        f->state = WgaFree;
        got = true;
        st_used++;
    }
    if (f && f->state == WgaPending) f->state = WgaFree; /* game will generate now */
    SDL_UnlockMutex(wga_lock);
    return got;
}

TbBool wga_peek(int32_t cx, int32_t cy, uint8_t *slabs, uint8_t *owners)
{
    if (!worker_count)
        return false;
    TbBool got = false;
    SDL_LockMutex(wga_lock);
    struct WgaPeek *p = peek_slot(cx, cy, false);
    if ((p != NULL) && (p->state == WgaReady))
    {
        for (int i = 0; i < WG_CHUNK_CELLS; ++i) {
            slabs[i] = p->cells[i] & 63;
            owners[i] = p->cells[i] >> 6;
        }
        got = true;
    } else
    {
        struct WgaFull *f = full_slot(cx, cy, false);
        if ((f != NULL) && (f->state == WgaReady))
        {
            memcpy(slabs, f->ch.slabs, WG_CHUNK_CELLS);
            memcpy(owners, f->ch.owners, WG_CHUNK_CELLS);
            got = true;
        }
    }
    if (got)
        st_used++;
    SDL_UnlockMutex(wga_lock);
    return got;
}

void wga_stats(unsigned long *requested, unsigned long *used, unsigned long *made, unsigned long *dropped)
{
    if (worker_count) SDL_LockMutex(wga_lock);
    *requested = st_requested;
    *used = st_used;
    *made = st_made;
    *dropped = st_dropped;
    if (worker_count) SDL_UnlockMutex(wga_lock);
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
