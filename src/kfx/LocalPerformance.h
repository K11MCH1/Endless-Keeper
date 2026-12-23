#ifndef KFX_LOCAL_PERFORMANCE_H
#define KFX_LOCAL_PERFORMANCE_H

#include <stdlib.h>
#include <string.h>

/* Startup must decide how to allocate Game before a world exists. Callers
 * selecting gameplay defaults also require a local Endless world. */
static inline int kfx_local_performance(void)
{
#ifdef ENDLESS_LOCAL_PERFORMANCE
    const char *value = getenv("KFX_LOCAL_PERFORMANCE");
    return !value || strcmp(value, "0") != 0;
#else
    return 0;
#endif
}

/* Preserve explicit diagnostics and per-feature opt-outs, including "0". */
static inline const char *kfx_perf_option(const char *key, const char *fallback, int enabled)
{
    const char *value = getenv(key);
    return value ? value : (enabled ? fallback : NULL);
}

#endif
