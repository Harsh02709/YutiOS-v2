#ifndef YUTI_IDENTITY_H
#define YUTI_IDENTITY_H

#include <yuti/ui.h>

#define YUTI_CREATOR "Harsh Khatri"
#define YUTI_PROFILE "(GitHub @Harsh02709)"
#define YUTI_CREDIT "Created by " YUTI_CREATOR " " YUTI_PROFILE

static inline int creator_width(void) {
    return measure(BODY, YUTI_CREATOR) + 8 + measure(SMALL, YUTI_PROFILE);
}

static inline void draw_creator(int x, int y) {
    text(x, y, BODY, MUTED, YUTI_CREATOR);
    text(x + measure(BODY, YUTI_CREATOR) + 8, y + 2, SMALL, DIM, YUTI_PROFILE);
}

#endif
