#ifndef YUTI_CLIPBOARD_H
#define YUTI_CLIPBOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* A single guest-only text selection. Use on the desktop event thread.
 * The returned string is borrowed until the next successful copy or clear. */
void clipboard_clear(void);
bool clipboard_copy(const char *text, size_t length);
const char *clipboard_text(void);

/* Insert printable ASCII at a byte offset without interpreting keystrokes.
 * Capacity includes the terminator. Returns NULL on success or a user-facing
 * message on failure, leaving the destination unchanged. */
const char *clipboard_paste_line(char *line, size_t capacity, size_t offset);
YUTI_END_DECLS

#endif
