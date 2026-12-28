#include "desktop/activity.h"
#include <yuti/graphics.h>
#include <yuti/log.h>

static struct activity_log history;

/* Sample in the desktop loop so opening System reveals recent activity. */
void activity_sample(uint64_t now) {
    if (history.started && now-history.previous.tick < TICKS_PER_SECOND) return;
    struct display_stats screen = display_stats();
    record_activity(&history,(struct counters){now,{
        screen.regions, screen.pixels, irq_count(1), irq_count(12)
    }});
}

static void plot(struct rect r, int metric, const char *name) {
    const uint32_t *data = history.rate[metric];
    uint32_t peak = 0;
    for (unsigned i = 0; i < history.count; ++i)
        if (data[i] > peak) peak = data[i];
    text(r.x,r.y,BODY,INK,name);
    char value[64];
    if (history.count) {
        uint32_t current = data[(history.next+SAMPLES-1)%SAMPLES];
        format(value,sizeof value,"%u / s     Peak %u",current,peak);
        text(r.x+r.w-measure(SMALL,value),r.y+2,SMALL,accent,value);
    }
    struct rect graph = {r.x,r.y+23,r.w,r.h-33};
    round_box(graph,5,PANEL);
    int span = graph.w-12, h = graph.h-9;
    for (int i = 1; i < 4; ++i) {
        int x = graph.x+6+span*i/4;
        line(x,graph.y+4,x,graph.y+graph.h-5,RAISED);
    }
    if (!peak) return;
    for (unsigned ago = 0; ago < history.count; ++ago) {
        uint32_t v = data[(history.next+SAMPLES-1-ago)%SAMPLES];
        if (!v) continue;
        int x = graph.x+6+span*(SAMPLES-1-(int)ago)/SAMPLES;
        int high = (int)(((uint64_t)v*h+peak-1)/peak);
        fill((struct rect){x,graph.y+graph.h-4-high,span/SAMPLES-1,high},
             ago ? 0xc2926a : accent);
    }
}

void activity_draw(struct rect b) {
    int x = b.x+26;
    text(x,b.y+22,LARGE,INK,"Activity");
    char summary[80];
    if (history.count)
        format(summary,sizeof summary,"Guest rates    /    %u of %u samples    /    Newest at right",
               history.count,(unsigned)SAMPLES);
    else
        format(summary,sizeof summary,"Waiting for the first sample");
    text(x,b.y+60,SMALL,MUTED,summary);
    static const char *const names[METRICS] = {
        "Display regions", "Pixels copied", "Keyboard interrupts", "Mouse interrupts"
    };
    int step = (b.h-100)/METRICS;
    for (int i = 0; i < METRICS; ++i)
        plot((struct rect){x,b.y+88+i*step,b.w-52,step},i,names[i]);
}
