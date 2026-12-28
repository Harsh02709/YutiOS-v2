#include <assert.h>
#include <stdio.h>
#include "desktop/activity.h"

int main(void) {
    struct activity_log log = {0};
    /* Start just before rollover so the first sample crosses zero in
     * both the clock and the count of updated screen regions. */
    struct counters c = {UINT64_MAX-30, {UINT64_MAX-2, 42, 1, 0}};
    record_activity(&log,c);
    assert(!log.count);
    c.tick += TICKS_PER_SECOND-1;
    c.value[REGIONS] += 14;
    record_activity(&log,c);
    assert(!log.count);
    ++c.tick;
    c.value[PIXELS] += 1920*1080;
    record_activity(&log,c);
    assert(log.count == 1 && log.next == 1);
    assert(log.rate[REGIONS][0] == 14 && log.rate[PIXELS][0] == 1920*1080);
    /* A delayed refresh still reports events per second. */
    c.tick += 2*TICKS_PER_SECOND;
    c.value[KEY_IRQS] += 24;
    c.value[MOUSE_IRQS] += 40;
    c.value[PIXELS] += (uint64_t)UINT32_MAX*3;
    record_activity(&log,c);
    assert(log.rate[KEY_IRQS][1] == 12 && log.rate[MOUSE_IRQS][1] == 20);
    assert(log.rate[PIXELS][1] == UINT32_MAX && log.rate[REGIONS][1] == 0);
    for (unsigned i = 0; i < SAMPLES; ++i) {
        c.tick += TICKS_PER_SECOND;
        c.value[REGIONS] += i;
        record_activity(&log,c);
    }
    assert(log.next == 2 && log.count == SAMPLES);
    for (unsigned i = 0; i < SAMPLES; ++i)
        assert(log.rate[REGIONS][(log.next+i)%SAMPLES] == i);
    puts("PASS measured rates, delayed sample, saturation, timer and history rollover");
}
