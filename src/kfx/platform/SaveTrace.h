/** Test-only counters for rendering and save overlap. */
#ifndef KFX_SAVE_TRACE_H
#define KFX_SAVE_TRACE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifdef _WIN32
uint64_t kfx_thread_cycles(void);
uint32_t kfx_process_faults(void);
#else
static inline uint64_t kfx_thread_cycles(void) { return 0; }
static inline uint32_t kfx_process_faults(void) { return 0; }
#endif
#ifdef __cplusplus
}
#endif
#endif
