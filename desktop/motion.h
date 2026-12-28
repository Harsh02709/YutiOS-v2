#ifndef YUTI_MOTION_H
#define YUTI_MOTION_H
#include <yuti/platform.h>

/* A reversal starts at the last displayed position. Motion is derived
 * from PIT time, so delayed repaints skip intermediate positions. */
enum { LIFT_PIXELS = 6, LIFT_TICKS = TICKS_PER_SECOND * 12 / 100 };
struct lift {
    uint64_t since;
    int from, goal, offset;
};

/* Report a visible pixel change so the desktop can skip repaints. */
static inline bool lift_step(struct lift *s, uint64_t now, bool hot, bool enabled) {
    int old = s->offset;
    int goal = hot ? LIFT_PIXELS : 0;
    if (!enabled) {
        const struct lift idle = {0, 0, 0, 0};
        *s = idle;
    } else if (goal != s->goal) {
        s->from = old;
        s->goal = goal;
        s->since = now;
    } else if (old != goal) {
        uint64_t elapsed = now - s->since;
        if (elapsed >= LIFT_TICKS) s->offset = goal;
        else {
            /* Ease out with a quadratic curve and round to a whole pixel. */
            int left = LIFT_TICKS - (int)elapsed;
            int distance = s->from > goal ? s->from-goal : goal-s->from;
            int square = LIFT_TICKS * LIFT_TICKS;
            int remaining = (distance*left*left + square/2) / square;
            s->offset = goal + (s->from > goal ? remaining : -remaining);
        }
    }
    return old != s->offset;
}
#endif
