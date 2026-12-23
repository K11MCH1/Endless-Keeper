/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file kernel_memtracker.h
 *     Header file for kernel_memtracker.c.
 * @par Purpose:
 *     Asks the OS which memory pages were written since the last clear.
 * @par Comment:
 *      Presently only supports one tracker at a time, and up to 32 distinct memory ranges.
 * @author   KeeperFX Team
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#ifndef DK_KERNEL_MEMTRACKER_H
#define DK_KERNEL_MEMTRACKER_H

#include "bflib_basics.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#define KMT_MAX_RANGES 4 /* maximum distinct contiguous memory regions we can track (easily changed) */

TbBool kernel_memtracker_init(void);

/* A temporary, single-range lease for local saves. Rewind takes precedence.
 * Snapshot calls occur on the game thread with all simulation writers stopped. */
TbBool kernel_save_watch_begin(void *ptr, size_t len);
TbBool kernel_save_watch_read(unsigned char *dirty, size_t pages);
/* Local cold-tail tracking only. A whole group becomes writable on first touch. */
void kernel_save_watch_group(TbBool enabled);
void kernel_save_watch_end(void);

// Constant, power of 2, >= 4096.
size_t kernel_memtracker_chunk_size(void);

// ptr and len must be aligned to chunk size.
// Should point to statically-allocated memory.
// returns false on failure to add.
TbBool kernel_memtracker_add(void *ptr, size_t len);
size_t kernel_memtracker_get_chunk_count(void);

// mark all chunks as non-dirty
void kernel_memtracker_clear(void);

// get dirty bits (one per unsigned char)
// dirty must point to uint8_t[kernel_memtracker_get_chunk_count()]
TbBool kernel_memtracker_collect(unsigned char *dirty);

// stop tracking chunk writes
void kernel_memtracker_disarm(void);

/** Zeroed memory straight from the system (2026-12-07): a page takes no physical memory until it is touched (a thin-
 *  client server's shadow of the game's state, mostly zeros). Free with kernel_zero_pages_free and the same length. */
#ifdef ENDLESS_WIN_WRITE_WATCH
void *kernel_game_watch_alloc(size_t len);
/* Returns the number of touched 4 KiB pages, or -1 for a full comparison. */
int kernel_game_watch_read(void *base, size_t len, unsigned char *flags, size_t pages);
TbBool kernel_game_watch_reset(void *base, size_t len);
#endif
void *kernel_zero_pages_alloc(size_t len);
void kernel_zero_pages_free(void *ptr, size_t len);

/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
