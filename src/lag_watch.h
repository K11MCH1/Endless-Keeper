/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file lag_watch.h
 *     Header file for lag_watch.c.
 * @par Purpose:
 *     Lag watch: slow turns, slow frames and a game running below speed, written into the log.
 */
/******************************************************************************/
#ifndef DK_LAG_WATCH_H
#define DK_LAG_WATCH_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

/** A game turn was worked out in ns nanoseconds; counted false while paused or fast-forwarding. */
void lag_watch_turn(int64_t ns, TbBool counted);
/** A frame was drawn: draw_ns building it, present_ns handing it to the graphics driver. */
void lag_watch_frame(int64_t draw_ns, int64_t present_ns);
/** The game waited on purpose (its window was not in front): this stretch of time is not judged. */
void lag_watch_idle(void);
/** A frame of the menus (the frontend's loop): frame_ns from the last one's start to this one's, draw_ns building it,
 *  present_ns handing it to the graphics driver; state the menu shown (FeSt_*); fixed_rate: the menu draws at the
 *  game's turn rate by design (not on delta time), so only its frames over 100 ms count as slow. "Menu lag: ..." lines
 *  when slow. */
void lag_watch_menu_frame(int64_t frame_ns, int64_t draw_ns, int64_t present_ns, int state, int fixed_rate);
/** "; memory: the game 312 MB, the computer 5120 of 15872 MB free, swap 0 MB in use" (Linux, Android) or "...,
 *  committed 9000 of 20000 MB" (Windows; the 32-bit game also its address space left). Parts not readable are left
 *  out; empty when none is. */
void lag_watch_memory_text(char *out, size_t len);
/** Process working set and private commit (Linux VmData), in KiB. Unavailable values are -1. */
void lag_watch_memory_stats(long long *resident, long long *allocated, long long *total, long long *available);
/** Test switch KFX_MEM_MARKS=1: the process's memory and the stream's at a mark (Option B's measurement) */
void lag_watch_memory_mark(const char *where);
/** True when memory is nearly gone (the computer's, Windows' commit limit, or the 32-bit game's address space), with
 *  why in plain words. */
TbBool lag_watch_memory_short(char *why, size_t len);

#ifdef __cplusplus
}
#endif
#endif
