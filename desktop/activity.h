#ifndef YUTI_ACTIVITY_H
#define YUTI_ACTIVITY_H

#include <yuti/platform.h>

enum { REGIONS, PIXELS, KEY_IRQS, MOUSE_IRQS, METRICS, SAMPLES = 60 };
struct counters { uint64_t tick, value[METRICS]; };
/* The first reading sets a baseline. Each subsequent sample stores
 * rates for all four metrics at the same ring position. */
struct activity_log {
    struct counters previous;
    uint32_t rate[METRICS][SAMPLES];
    unsigned count, next;
    bool started;
};

/* PIT time, not the number of redraws, determines the denominator.
 * Subtract unsigned totals before scaling so one wrap is harmless. */
static inline void record_activity(struct activity_log *log, struct counters now) {
    if (log->started) {
        uint64_t elapsed = now.tick - log->previous.tick;
        if (elapsed < TICKS_PER_SECOND) return;
        for (int m = 0; m < METRICS; ++m) {
            uint64_t delta = now.value[m] - log->previous.value[m];
            uint64_t rate = delta > UINT64_MAX/TICKS_PER_SECOND ? UINT64_MAX :
                            delta*TICKS_PER_SECOND/elapsed;
            log->rate[m][log->next] = rate > UINT32_MAX ? UINT32_MAX : (uint32_t)rate;
        }
        log->next = (log->next+1)%SAMPLES;
        if (log->count < SAMPLES) ++log->count;
    }
    log->previous = now;
    log->started = true;
}

void activity_sample(uint64_t now);
struct rect;
void activity_draw(struct rect client);
#endif
