/** @file RenderThreads.h
 *  Endless Keeper (2026-12-11): the drawing's helper threads (keeperfx.cfg RENDER_THREADS: OFF, AUTO or FULL; the Game
 *  options' "Drawing Cores"). A job is split into parts run at once, the game thread doing part 0 itself.
 */
#ifndef KFX_RENDER_THREADS_H
#define KFX_RENDER_THREADS_H

#ifdef __cplusplus
extern "C" {
#endif

/* 0 OFF (one core, as before), 1 AUTO (as many as the work needs), 2 FULL (every core) */
extern int render_threads_mode;

/** How many parts a job of this many items is split into (1: none; then it runs on the game thread alone) */
int render_threads_parts(long items, long items_per_part);

/** Runs fn(part, parts, ctx) for part 0..parts-1 at once, part 0 on the calling thread; returns when all are done */
void render_threads_run(int parts, void (*fn)(int part, int parts, void *ctx), void *ctx);

#ifdef __cplusplus
}
#endif
#endif
