#ifndef YUTI_INDEX_H
#define YUTI_INDEX_H

#include <yuti/fs.h>

/* Slot IDs are private to this volume. Remove a document BEFORE changing it. */
void index_reset(void);
/* The index borrows entry. Removal reads its old path and text to
 * find which prefix buckets need this slot's bit cleared. */
void index_insert(size_t id, const struct fs_entry *entry);
void index_remove(size_t id);

#endif
