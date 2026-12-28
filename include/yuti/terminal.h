#ifndef YUTI_TERMINAL_H
#define YUTI_TERMINAL_H

#include <stdbool.h>
#include <stddef.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
#define TERMINAL_LINE_MAX 255 /* excludes terminating NUL */
#define TERMINAL_HISTORY_MAX 16

/* Initializes both the shell and the RAM filesystem once at boot. */
void terminal_init(void);
/* The shell takes a complete line. Editing, history navigation and
 * rendering the prompt are handled separately in apps/terminal/console.cpp. */
void terminal_execute(const char *line);
const char *terminal_cwd(void);
const char *terminal_history(size_t age); /* zero is newest, NULL if absent */
const char *terminal_complete(const char *prefix); /* unique command or NULL */

/* Host console implements these two hooks. Output chunks may contain LF.
 * Args is empty for commands without arguments. Return false if unavailable. */
void terminal_output(const char *text);
bool terminal_system(const char *command, const char *args);
YUTI_END_DECLS

#endif
