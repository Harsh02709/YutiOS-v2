#ifndef YUTI_HOME_H
#define YUTI_HOME_H

#include <stdbool.h>
#include <stdint.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* Single main thread. Call home_init once, immediately after fs_init. */
enum home_state {
    HOME_RAM, HOME_REJECTED, HOME_DAMAGED, HOME_IO_ERROR,
    HOME_BLANK, HOME_RESTORED, HOME_RECOVERED, HOME_SAVED, HOME_INCOMPATIBLE
};

void home_init(void);
enum home_state home_state(void);
const char *home_message(void);
uint32_t home_generation(void);
bool home_writable(void);
/* Commit the saved Home tree to the other disk slot. Unsaved editor
 * buffers never enter the snapshot. Check home_message() on failure. */
bool home_save(void);
YUTI_END_DECLS

#endif
