#ifndef YUTI_SNAPSHOT_H
#define YUTI_SNAPSHOT_H

#include <stdint.h>
#include <yuti/fs.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* One count byte, then up to FS_MAX_ENTRIES records, each with a
 * five-byte header, raw basename and (for files) NUL-terminated text. */
#define SNAPSHOT_MAX (1u + FS_MAX_ENTRIES * (5u + FS_NAME_MAX + FS_TEXT_MAX + 1u))

/* home.cpp wraps the encoded directory tree in a checksummed disk slot. */
/* Main thread only. Caller provides SNAPSHOT_MAX writable bytes.
 * Returns the number of bytes used, or zero on failure. */
size_t snapshot_encode(uint8_t *out);

/* Boot only, after fs_init. Rejects a nonempty Home. A rejected image
 * leaves the RAM filesystem unchanged, so another slot can be tried. */
bool snapshot_restore(const uint8_t *data, size_t len);
YUTI_END_DECLS

#endif
