#pragma once
#include <stdint.h>

// Render-worker wall spans, published together after presentation.
enum RenderCost { RcWorld, RcAA, RcBloom, RcScale, RcLights, RcHeat, RcVolume, RcFog, RcGrade,
    RcUI, RcFence, RcAcquire, RcSubmit, RcPresent, RcOther, RcCount };
#ifdef __cplusplus
extern "C" {
#endif
struct RenderCosts {
    uint64_t ns[RcCount];
    uint64_t gpu_world, gpu_post, gpu_tail;
    unsigned frames, gpu_samples;
    uint64_t peak_frame, peak_ns, peak_fence, peak_present;
};
// Render-thread snapshot for F3+1. Memory is tracked resource storage, in bytes.
struct RenderMemory {
    uint64_t assets, targets, buffers;
    uint64_t hits, lookups, evictions;
    int width, height;
    int pages, capacity, peak, grows;
    int tiles, tile_capacity, tile_peak;
};
void renderer_request_memory(void);
void renderer_read_memory(struct RenderMemory *out);
void renderer_take_costs(struct RenderCosts *out);
uint64_t renderer_last_sealed_frame(void);
#ifdef __cplusplus
}
bool render_memory_requested();
void render_memory_publish(const RenderMemory& sample);
void render_cost_begin(uint64_t frame);
void render_cost_add(RenderCost kind, uint64_t ns);
void render_cost_gpu(uint64_t world, uint64_t post, uint64_t tail);
void render_cost_end();
class RenderCostScope {
    const RenderCost kind;
    const uint64_t start;
public:
    explicit RenderCostScope(RenderCost cost);
    ~RenderCostScope();
};
#endif
