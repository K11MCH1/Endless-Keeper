/** @file RenderThreads.cpp
 *  Endless Keeper (2026-12-11): the drawing's helper threads (see RenderThreads.h). The helpers are made the first
 *  time they are needed and wait between jobs; a job hands each its part and waits for all of them.
 */
#include "RenderThreads.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

int render_threads_mode = 0; /* (C linkage from the header) */

namespace {

constexpr int kMaxParts = 16;

struct Pool {
    std::mutex mutex;
    std::condition_variable wake;
    std::condition_variable done;
    std::vector<std::thread> threads;
    unsigned long generation = 0;
    int parts = 0;
    int pending = 0;
    void (*fn)(int, int, void *) = nullptr;
    void *ctx = nullptr;
    bool stopping = false;

    ~Pool()
    {
        // Renderer shutdown has drained the last job. Wake and join all
        // helpers before destroying the condition variables they wait on.
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        wake.notify_all();
        for (auto &worker : threads)
            worker.join();
    }
};

Pool &pool()
{
    static Pool p;
    return p;
}

void helper_main(int index)
{
    Pool &p = pool();
    unsigned long seen = 0;
    for (;;)
    {
        void (*fn)(int, int, void *);
        void *ctx;
        int parts;
        {
            std::unique_lock<std::mutex> lock(p.mutex);
            p.wake.wait(lock, [&] { return p.stopping || p.generation != seen; });
            if (p.stopping)
                return;
            seen = p.generation;
            fn = p.fn;
            ctx = p.ctx;
            parts = p.parts;
        }
        if (index < parts)
        {
            fn(index, parts, ctx);
            std::lock_guard<std::mutex> lock(p.mutex);
            if (--p.pending == 0)
                p.done.notify_one();
        }
    }
}

int cores()
{
    static int n = 0;
    if (n == 0)
        n = std::clamp((int)std::thread::hardware_concurrency(), 1, kMaxParts);
    return n;
}

} // namespace

extern "C" int render_threads_parts(long items, long items_per_part)
{
    if ((render_threads_mode <= 0) || (cores() < 2) || (items <= 0))
        return 1;
    if (render_threads_mode >= 2)
        return cores(); /* FULL: every core */
    /* AUTO: one part for each so many items, leaving one core for the rest of the game */
    const long want = (items + std::max(1L, items_per_part) - 1) / std::max(1L, items_per_part);
    return (int)std::clamp(want, 1L, (long)std::max(1, cores() - 1));
}

extern "C" void render_threads_run(int parts, void (*fn)(int part, int parts, void *ctx), void *ctx)
{
    parts = std::clamp(parts, 1, kMaxParts);
    if (parts == 1)
    {
        fn(0, 1, ctx);
        return;
    }
    Pool &p = pool();
    {
        std::lock_guard<std::mutex> lock(p.mutex);
        while ((int)p.threads.size() < parts - 1)
        {
            const int index = (int)p.threads.size() + 1;
            p.threads.emplace_back(helper_main, index);
        }
        p.fn = fn;
        p.ctx = ctx;
        p.parts = parts;
        p.pending = parts - 1;
        p.generation++;
    }
    p.wake.notify_all();
    fn(0, parts, ctx);
    std::unique_lock<std::mutex> lock(p.mutex);
    p.done.wait(lock, [&] { return p.pending == 0; });
}
