/* zstd (deps/zstd, BSD licence): built from src/ so that every build of the game compiles it; single-threaded */
#define KFX_ZSTD_SINGLE_THREAD 1
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wunused-function"
#define KFX_SAVE_ZERO_BLOCK 1
#include "../deps/zstd/zstd.c"

/* Scope the early RLE experiment to this call. No shared switch or reusable context. */
size_t kfx_save_zstd_zero(void *dst, size_t capacity, const void *src, size_t len, unsigned *hits)
{
    ZSTD_CCtx *ctx = ZSTD_createCCtx();
    size_t result;
    *hits = 0;
    if (!ctx)
        return ERROR(memory_allocation);
    ctx->kfxZeroHits = hits;
    result = ZSTD_compressCCtx(ctx, dst, capacity, src, len, 1);
    ZSTD_freeCCtx(ctx);
    return result;
}
