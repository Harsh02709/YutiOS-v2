#ifndef YUTI_SEARCH_PREVIEW_H
#define YUTI_SEARCH_PREVIEW_H

#include <yuti/fs.h>
#include <yuti/ui.h>

/* Copy the path here because a later search may reorder the hits. */
void preview_begin(const struct fs_match *hit);
void preview_close(void);
bool preview_active(void);
/* Consume input while previewing. Reacquire the selected path from
 * current matches before drawing or opening a file. */
bool preview_event(struct ui_event e, const struct fs_match *hits, int count, int *selected);

#endif
