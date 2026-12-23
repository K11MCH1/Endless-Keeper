/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file kernel_memtracker.c
 * @par Purpose:
 *     OS tracks which parts of memory change. Allows efficient diffs.
 * @par Comment:
 *     Linux: soft-dirty bits (/proc/self/clear_refs; /proc/self/pagemap).
 *     Windows: page fault + vectored exception handler
 * @author   KeeperFX Team
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kernel_memtracker.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define KMT_WINDOWS 1
#elif defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#define KMT_LINUX 1
#endif
#include "globals.h"
#include "bflib_math.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/

struct KmtRange {
    unsigned char *ptr; // page-aligned
    size_t len; // multiple of page size
    size_t first_chunk;
};

static struct KmtRange ranges[KMT_MAX_RANGES];
static unsigned chunk_bitshift;
static int ranges_count;
static size_t total_chunks;
static TbBool available;

#define KMT_MIN_CHUNKSIZE 4096
static TbBool armed;
static TbBool save_lease;
static volatile TbBool save_group;

/******************************************************************************/
#if defined(KMT_LINUX)

/* On Linux x86-64 kernel, a "soft dirty bit" (sdb) is tracked for
 * each page, which tracks "has changed since last time sdb cleared"
 *
 * FIXME: This approach doesn't work on ARM, nor 32-bit x86
 */
static int clear_fd = -1;
static int map_fd = -1;

// buffer long enough to read all page descriptors for the longest chunk.
static uint64_t *map_buf;
static size_t map_buf_count;

#define SOFT_DIRTY_BIT (1ULL << 55)

static TbBool clear_soft_dirty(void)
{
    // magic system call to clear all soft dirty bits
    return (
        write(clear_fd, "4", 1) == 1
    );
}

static TbBool read_soft_dirty(const void *addr, TbBool *dirty)
{
    uint64_t entry;
    const off_t off = (off_t)((uintptr_t)addr / kernel_memtracker_chunk_size()) * sizeof(entry);
    if (pread(map_fd, &entry, sizeof(entry), off) != (ssize_t)sizeof(entry))
        return false;
    *dirty = !!(entry & SOFT_DIRTY_BIT);
    return true;
}

extern char __bss_start[];
extern char _end[];

// run before main() to ensure bss is not irreversibly hugepaged
__attribute__((constructor))
static void disable_hugepages(void)
{
    // disable Huge Pages, which breaks our 4kb-page assumption.
    const uintptr_t ps = sysconf(_SC_PAGESIZE);
    const uintptr_t start = (uintptr_t)__bss_start / ps * ps;
    const uintptr_t end = ((uintptr_t)_end + ps - 1) / ps * ps;
    madvise((void *)start, end - start, MADV_NOHUGEPAGE);
}

static size_t platform_page_size(void)
{
    const long ps = sysconf(_SC_PAGESIZE);
    return (ps > 0) ? (size_t)ps : 0;
}

static TbBool platform_init(void)
{
    // pagemap has one entry per page, so a chunk must be exactly one page
    const size_t chunk = kernel_memtracker_chunk_size();
    if (platform_page_size() != chunk)
        return false;
    clear_fd = open("/proc/self/clear_refs", O_WRONLY);
    map_fd = open("/proc/self/pagemap", O_RDONLY);
    if ((clear_fd < 0) || (map_fd < 0))
        return false;

    // confirm it all works
    volatile unsigned char *test = (volatile unsigned char *)mmap(NULL, chunk, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if ((void *)test == MAP_FAILED)
        return false;
    test[0] = 1;
    TbBool before = true;
    TbBool after = false;
    TbBool ok = clear_soft_dirty() && read_soft_dirty((const void *)test, &before);
    test[0] = 2;
    ok = ok && read_soft_dirty((const void *)test, &after);
    munmap((void *)test, chunk);
    return ok && !before && after;
}

static TbBool platform_add_range(struct KmtRange *rng)
{
    // disable hugepages
    madvise(rng->ptr, rng->len, MADV_NOHUGEPAGE);

    // resize map_buf to be able to store all page descriptors for this chunk
    const size_t pages = rng->len / kernel_memtracker_chunk_size();
    if (pages > map_buf_count)
    {
        uint64_t *buf = (uint64_t *)realloc(map_buf, pages * sizeof(uint64_t));
        if (buf == NULL)
            return false;
        map_buf = buf;
        map_buf_count = pages;
    }
    return true;
}

static void platform_clear(void)
{
    armed = clear_soft_dirty();
}

static TbBool platform_collect(unsigned char *dirty)
{
    // read dirty bits for all pages in all chunks
    const size_t chunk = kernel_memtracker_chunk_size();
    for (int r = 0; r < ranges_count; r++)
    {
        const struct KmtRange *rng = &ranges[r];
        const size_t pages = rng->len / chunk;
        const off_t off = (off_t)((uintptr_t)rng->ptr / chunk) * sizeof(uint64_t);
        if (pread(map_fd, map_buf, pages * sizeof(uint64_t), off) != (ssize_t)(pages * sizeof(uint64_t)))
            return false;
        for (size_t pg = 0; pg < pages; pg++)
            dirty[rng->first_chunk + pg] = !!(map_buf[pg] & SOFT_DIRTY_BIT);
    }
    return true;
}

static void platform_disarm(void)
{
    armed = false;
}
/******************************************************************************/
#elif defined(KMT_WINDOWS)

static volatile unsigned char *win_dirty;
static PVOID veh_handle;

// fires when a protected chunk is written to
static LONG CALLBACK memtracker_exception_handler(PEXCEPTION_POINTERS info)
{
    // filter out other kinds of exceptions
    const EXCEPTION_RECORD *er = info->ExceptionRecord;
    if ((er->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) || (er->NumberParameters < 2) || (er->ExceptionInformation[0] != 1))
        return EXCEPTION_CONTINUE_SEARCH;

    unsigned char *const addr = (unsigned char *)er->ExceptionInformation[1];
    for (int r = 0; r < ranges_count; r++)
    {
        const struct KmtRange *rng = &ranges[r];
        if ((addr < rng->ptr) || (addr >= rng->ptr + rng->len))
            continue;
        const size_t chunk = (size_t)(addr - rng->ptr) >> chunk_bitshift;
        size_t size = 1ULL << chunk_bitshift;

        /* Adjacent creature slots often come to life in one turn. Mark every
         * page we release, including untouched neighbours. Rewind and the
         * ordinary tracker retain single-page granularity. */
        if (save_lease && save_group)
        {
            const size_t first = chunk & ~(size_t)31;
            const size_t pages = rng->len >> chunk_bitshift;
            const size_t count = pages - first < 32 ? pages - first : 32;
            DWORD old;
            if (!VirtualProtect(rng->ptr + first * size, count * size, PAGE_READWRITE, &old))
                return EXCEPTION_CONTINUE_SEARCH;
            for (size_t j = 0; j < count; ++j)
                win_dirty[rng->first_chunk + first + j] = 1;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        // unprotect page and record dirtiness
        DWORD old;
        if (!VirtualProtect(rng->ptr + chunk * size, size, PAGE_READWRITE, &old))
            return EXCEPTION_CONTINUE_SEARCH;
        win_dirty[rng->first_chunk + chunk] = 1;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static size_t platform_page_size(void)
{
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return si.dwPageSize;
}

static TbBool platform_init(void)
{
    memset(ranges, 0, sizeof(ranges));
    // for efficiency, the exception handler unprotects one chunk at a time,
    // so a chunk must be exactly one page
    if (platform_page_size() != kernel_memtracker_chunk_size())
        return false;

    veh_handle = AddVectoredExceptionHandler(1, memtracker_exception_handler);
    return (veh_handle != NULL);
}

#ifdef ENDLESS_WIN_WRITE_WATCH
static unsigned char *watched_game;
static size_t watched_size;
static void **written_addresses;
typedef UINT (WINAPI *GameWriteWatch)(DWORD, PVOID, SIZE_T, PVOID *, ULONG_PTR *, PULONG);
static GameWriteWatch game_write_watch;

void *kernel_game_watch_alloc(size_t len)
{
    HMODULE module = GetModuleHandleA("kernel32.dll");
    if (!module || watched_game || platform_page_size() != 4096 || !len) return NULL;
    game_write_watch = (GameWriteWatch)(void *)GetProcAddress(module, "GetWriteWatch");
    if (!game_write_watch) return NULL;
    written_addresses = calloc((len + 4095) / 4096, sizeof(void *));
    if (!written_addresses) return NULL;
    watched_game = VirtualAlloc(NULL, len, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
    if (!watched_game)
    {
        free(written_addresses);
        written_addresses = NULL;
        return NULL;
    }
    watched_size = len;
    return watched_game;
}

TbBool kernel_game_watch_reset(void *base, size_t len)
{
    // The first mirror compares every page anyway. There is no need to
    // materialize the list of every address touched during level setup.
    if (!watched_game || base != watched_game || len != watched_size || ranges_count) return false;
    HMODULE module = GetModuleHandleA("kernel32.dll");
    typedef UINT (WINAPI *ResetFn)(PVOID, SIZE_T);
    ResetFn reset = module ? (ResetFn)(void *)GetProcAddress(module, "ResetWriteWatch") : NULL;
    return reset && !reset(base, len);
}

int kernel_game_watch_read(void *base, size_t len, unsigned char *flags, size_t pages)
{
    if (!watched_game || base != watched_game || len != watched_size || !flags ||
        pages != (len + 4095) / 4096 || ranges_count) return -1;
    ULONG_PTR count = pages;
    ULONG unit = 0;
    // Query and reset in one call at the simulation barrier. A failed
    // query always forces a fresh mirror, never a partial refresh.
    if (game_write_watch(WRITE_WATCH_FLAG_RESET, base, len, written_addresses, &count, &unit)
        || unit != 4096 || count > pages) return -1;
    memset(flags, 0, pages);
    for (ULONG_PTR i = 0; i < count; ++i)
    {
        const uintptr_t offset = (uintptr_t)written_addresses[i] - (uintptr_t)base;
        if (offset >= len || offset % 4096) return -1;
        flags[offset / 4096] = 1;
    }
    return (int)count;
}
#endif

static TbBool range_is_static_image(const unsigned char *ptr, size_t len)
{
#ifdef ENDLESS_WIN_WRITE_WATCH
    // This one allocation has the lifetime and fixed address rewind needs.
    const uintptr_t off = (uintptr_t)ptr - (uintptr_t)watched_game;
    if (watched_game && off <= watched_size && len <= watched_size - off) return true;
#endif
    const unsigned char *pos = ptr;
    while (pos < ptr + len)
    {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery(pos, &mbi, sizeof(mbi)) != sizeof(mbi))
            return false;
        if ((mbi.Type != MEM_IMAGE) || (mbi.State != MEM_COMMIT) || ((mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) == 0))
            return false;
        pos = (const unsigned char *)mbi.BaseAddress + mbi.RegionSize;
    }
    return true;
}

static TbBool platform_add_range(struct KmtRange *rng)
{
    if (!range_is_static_image(rng->ptr, rng->len))
    {
        ERRORLOG("Memory at %p (%u bytes) is not static; cannot do kernel-accelerated memtracking", (void *)rng->ptr, (unsigned)rng->len);
        return false;
    }
    unsigned char *buf = (unsigned char *)realloc((void *)win_dirty, total_chunks + rng->len / kernel_memtracker_chunk_size());
    if (buf == NULL)
        return false;
    win_dirty = buf;
    return true;
}

static void platform_disarm(void)
{
    for (int r = 0; r < ranges_count; r++)
    {
        DWORD old;
        VirtualProtect(ranges[r].ptr, ranges[r].len, PAGE_READWRITE, &old);
    }
    armed = false;
}

static void platform_clear(void)
{
    memset((void *)win_dirty, 0, total_chunks);
    armed = true;
    for (int r = 0; r < ranges_count; r++)
    {
        DWORD old;
        if (!VirtualProtect(ranges[r].ptr, ranges[r].len, PAGE_READONLY, &old))
        {
            platform_disarm();
            return;
        }
    }
}

static TbBool platform_collect(unsigned char *dirty)
{
    memcpy(dirty, (const void *)win_dirty, total_chunks);
    return true;
}
#endif
/******************************************************************************/

TbBool kernel_memtracker_init(void)
{
    static TbBool init_done = false;
    if (!init_done)
    {
        init_done = true;
#if defined(KMT_LINUX) || defined(KMT_WINDOWS)
        available = platform_init();
#endif
        if (!available)
        {
            WARNLOG("Kernel memory tracking is not available");
        }
    }
    return available;
}

size_t kernel_memtracker_chunk_size(void)
{
    static size_t size;
    if (size == 0)
    {
        size = KMT_MIN_CHUNKSIZE;
#if defined(KMT_LINUX) || defined(KMT_WINDOWS)
        while (size < platform_page_size())
            size *= 2;
#endif
        // size is a power of two, so the number of trailing zero bits is its base-2 logarithm
        chunk_bitshift = (unsigned)LbCtz64((uint64_t)size);
    }
    return size;
}

TbBool kernel_memtracker_add(void *ptr, size_t len)
{
    const size_t size = kernel_memtracker_chunk_size();
    if (!available || (len == 0) || ((uintptr_t)ptr % size != 0) || (len % size != 0))
        return false;
    if (ranges_count >= KMT_MAX_RANGES)
        return false;
    kernel_memtracker_disarm();
    if (save_lease)
        return false;
    struct KmtRange *rng = &ranges[ranges_count];
    rng->ptr = (unsigned char *)ptr;
    rng->len = len;
    rng->first_chunk = total_chunks;
#if defined(KMT_LINUX) || defined(KMT_WINDOWS)
    if (!platform_add_range(rng))
    {
        memset(rng, 0, sizeof(*rng));
        return false;
    }
#endif
    ranges_count++;
    total_chunks += len / size;
    return true;
}

size_t kernel_memtracker_get_chunk_count(void)
{
    return total_chunks;
}

void kernel_memtracker_clear(void)
{
#if defined(KMT_LINUX) || defined(KMT_WINDOWS)
    if (available && (ranges_count > 0))
        platform_clear();
#endif
}

TbBool kernel_memtracker_collect(unsigned char *dirty)
{
    if (!available || !armed)
        return false;
#if defined(KMT_LINUX) || defined(KMT_WINDOWS)
    return platform_collect(dirty);
#else
    return false;
#endif
}

void kernel_memtracker_disarm(void)
{
#if defined(KMT_LINUX) || defined(KMT_WINDOWS)
    if (available && armed)
        platform_disarm();
#endif
}

TbBool kernel_save_watch_begin(void *ptr, size_t len)
{
#if defined(KMT_WINDOWS)
    if (!save_lease)
    {
        if (ranges_count != 0 || !kernel_memtracker_init() || kernel_memtracker_chunk_size() != 4096 ||
            !kernel_memtracker_add(ptr, len))
            return false;
        save_lease = true;
    }
    if (ranges_count != 1 || ranges[0].ptr != ptr || ranges[0].len != len)
        return false;
    if (!armed)
    {
        kernel_memtracker_clear();
        return armed;
    }
    /* The game is quiescent here. Clean pages are still read-only. Only
     * restore protection on contiguous runs written since the last copy. */
    for (size_t i = 0; i < total_chunks;)
    {
        if (!win_dirty[i]) { ++i; continue; }
        const size_t first = i++;
        while (i < total_chunks && win_dirty[i]) ++i;
        DWORD old;
        if (!VirtualProtect(ranges[0].ptr + first * 4096, (i-first) * 4096, PAGE_READONLY, &old))
        {
            platform_disarm();
            return false;
        }
    }
    memset((void *)win_dirty, 0, total_chunks);
    return true;
#else
    (void)ptr;
    (void)len;
    return false;
#endif
}

TbBool kernel_save_watch_read(unsigned char *dirty, size_t pages)
{
    return save_lease && ranges_count == 1 && pages == total_chunks && kernel_memtracker_collect(dirty);
}

void kernel_save_watch_group(TbBool enabled)
{
    save_group = save_lease && enabled;
#if defined(KMT_WINDOWS)
    /* The fault handler observes this flag on the very next store. Do
     * not let an inlined caller move that store before this update. */
    MemoryBarrier();
#endif
}

void kernel_save_watch_end(void)
{
    save_group = false;
    if (!save_lease)
        return;
    kernel_memtracker_disarm();
    save_lease = false;
    memset(ranges, 0, sizeof(ranges));
    ranges_count = 0;
    total_chunks = 0;
}

void *kernel_zero_pages_alloc(size_t len)
{
    if (len == 0)
        return NULL;
#if defined(KMT_WINDOWS)
    return VirtualAlloc(NULL, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
#elif defined(KMT_LINUX)
    void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return (p == MAP_FAILED) ? NULL : p;
#else
    return calloc(1, len);
#endif
}

void kernel_zero_pages_free(void *ptr, size_t len)
{
    if (ptr == NULL)
        return;
#if defined(KMT_WINDOWS)
    (void)len;
    VirtualFree(ptr, 0, MEM_RELEASE);
#elif defined(KMT_LINUX)
    munmap(ptr, len);
#else
    (void)len;
    free(ptr);
#endif
}
/******************************************************************************/
#ifdef __cplusplus
}
#endif
