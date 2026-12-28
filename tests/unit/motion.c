#include <assert.h>
#include <stdio.h>
#include "desktop/motion.h"

int main(void) {
    struct lift s = {0};
    uint64_t start = UINT64_MAX - LIFT_TICKS / 2;
    assert(!lift_step(&s,start,true,true));
    int previous = 0;
    for (int i = 1; i <= LIFT_TICKS; ++i) {
        bool dirty = lift_step(&s,start+i,true,true);
        assert(dirty == (s.offset != previous));
        assert(s.offset >= previous && s.offset <= LIFT_PIXELS);
        if (i == LIFT_TICKS/2) assert(s.offset > 0 && s.offset < LIFT_PIXELS);
        previous = s.offset;
    }
    assert(s.offset == LIFT_PIXELS && !lift_step(&s,100,true,true));
    assert(!lift_step(&s,101,false,true));
    assert(lift_step(&s,104,false,true));
    /* Reverse the hover at the same tick. The icon should start its
     * return trip from its current height without jumping. */
    int partial = s.offset;
    assert(partial > 0 && partial < LIFT_PIXELS);
    assert(!lift_step(&s,104,true,true) && s.offset == partial);
    assert(lift_step(&s,204,true,true) && s.offset == LIFT_PIXELS);
    assert(lift_step(&s,205,true,false) && !s.offset);
    assert(!lift_step(&s,305,true,false) && !s.offset);
    puts("PASS dock easing, idle suppression, reversal, tick wrap and motion preference");
}
