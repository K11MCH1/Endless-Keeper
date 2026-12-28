/** @file net_playout.h
 * Endless world: remote playback in milliseconds. No game or transport state.
 * The client can test this controller against captured arrival traces. */
#ifndef DK_NET_PLAYOUT_H
#define DK_NET_PLAYOUT_H
#include <stdint.h>

struct NetPlayout {
    uint32_t arrival, sent, underruns, bursts, late, stalls, client_gaps;
    double jitter, target, depth, period, arrival_period;
    int started, starved;
};

static inline double playout_limit(double x, double lo, double hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

/* Record only contiguous, usable updates. A copy waiting for its predecessor
 * cannot feed interpolation yet. Differences work across timer wrap and do
 * not require synchronized clocks. */
static inline void playout_arrive(struct NetPlayout *p, uint32_t now, uint32_t sent,
    int stamped, double tick, uint32_t service_gap)
{
    if (p->started) {
        const double dt = now - p->arrival;
        const double server = stamped ? (double)(uint32_t)(sent - p->sent) : tick;
        p->arrival_period += (playout_limit(dt, 0, 10*tick) - p->arrival_period) / 24;
        p->period += (playout_limit(server, 0, 10*tick) - p->period) / 24;
        if (server > 2*tick) p->stalls++;
        if (service_gap > 2*tick) p->client_gaps++;
        if (dt < tick/4) p->bursts++;
        if (dt > server + tick/2) p->late++;
        if (service_gap <= 2*tick && server <= 2*tick) {
            double diff = dt - server;
            if (diff < 0) diff = -diff;
            p->jitter += (playout_limit(diff, 0, 2*tick) - p->jitter) / 16;
        }
        double want = playout_limit(1.6*p->jitter, 0, 1.6*tick);
        if (p->starved && dt > server + tick/3 && server <= 2*tick && service_gap <= 2*tick)
            want = playout_limit(want + (dt-server)*.45, 0, 1.8*tick);
        if (want > p->target + 2) p->target += (want-p->target)*.65;
        else if (want < p->target - 2) p->target += (want-p->target)/64;
    } else {
        p->period = p->arrival_period = tick;
        p->started = 1;
    }
    p->sent = sent;
    p->arrival = now;
    p->starved = 0;
}

static inline void playout_empty(struct NetPlayout *p, uint32_t now, double tick)
{
    if (p->started && !p->starved && now-p->arrival > tick*1.25) {
        p->starved = 1;
        p->underruns++;
    }
}

static inline double playout_rate(struct NetPlayout *p, int queued, double waited, double tick)
{
    /* Age of the oldest record measures fractional depth. Also account for
       several turns delivered together whose local timestamps are equal. */
    const double floor_ms = (queued-1)*tick;
    const double depth = playout_limit(waited, floor_ms, floor_ms + tick);
    p->depth += (depth-p->depth)*.22;
    if (queued >= 7) return 1.30;
    if (queued >= 5) return 1.12;
    const double error = p->depth - p->target - 7;
    if (error > -5 && error < 5) return 1;
    return 1 + playout_limit(error/(14*tick), -.06, .06);
}
#endif
