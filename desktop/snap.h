#ifndef YUTI_SNAP_H
#define YUTI_SNAP_H

#include "shell.h"
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* Called once per non-repeated Alt+arrow with a focused window. */
void snap_key(enum app app, enum key_code key);

/* Call detach once on the first motion of a title drag. Preview while
 * dragging, then drop once on release. A plain click leaves bounds alone. */
void snap_detach(enum app app, int *grab_x);
/* Use the same minimum sizes for the overlay and the dropped window. */
void snap_preview(enum app app);
void snap_drop(enum app app);
YUTI_END_DECLS

#endif
