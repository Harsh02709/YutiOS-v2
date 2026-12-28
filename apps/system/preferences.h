#ifndef YUTI_PREFERENCES_H
#define YUTI_PREFERENCES_H

#include <stdbool.h>
#include <yuti/graphics.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
enum { ACCENTS = 4 };
/* The accent is an index shared by the color names in preferences.cpp
 * and the RGB values in system.cpp. Keep both arrays in the same order. */
struct preferences {
    unsigned color, speed;
    enum paper_style paper;
    bool large, clock24, motion;
};

/* NULL on success. A failed read leaves every setting unchanged.
 * Saving updates a RAM file. Only the existing snapshot action writes disk. */
const char *preferences_load(struct preferences *out);
const char *preferences_save(const struct preferences *value);
YUTI_END_DECLS

#endif
