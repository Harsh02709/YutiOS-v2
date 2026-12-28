#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <yuti/clipboard.h>
#include <yuti/fs.h>
#include <yuti/terminal.h>

int main(void)
{
    /* clipboard_paste_line returns NULL on success. On failure it must
     * return a message and leave both halves of the line untouched. */
    char line[TERMINAL_LINE_MAX + 1] = "ad";
    assert(!*clipboard_text());
    assert(clipboard_paste_line(line, sizeof line, 1));
    assert(!strcmp(line, "ad"));

    char selection[] = "bcde";
    assert(clipboard_copy(selection, 2));
    selection[0] = '?';
    assert(!clipboard_copy(NULL, 1));
    assert(!clipboard_copy("", 0));
    assert(!clipboard_copy("a\0b", 3));
    assert(!strcmp(clipboard_text(), "bc"));
    assert(clipboard_paste_line(line, 4, 1));
    assert(clipboard_paste_line(line, 5, 3));
    assert(clipboard_paste_line(line, 2, 1));
    assert(!strcmp(line, "ad"));
    assert(!clipboard_paste_line(line, 5, 1));
    assert(!strcmp(line, "abcd"));

    /* Notes can copy a whole document. A single-line destination must
     * reject every control byte, including CR, LF, tab, escape and DEL. */
    char full[FS_TEXT_MAX + 1];
    memset(full, '\n', sizeof full);
    assert(clipboard_copy(full, FS_TEXT_MAX));
    assert(!clipboard_copy(full, sizeof full));
    assert(strlen(clipboard_text()) == FS_TEXT_MAX);
    assert(clipboard_paste_line(line, sizeof line, 0));
    for (unsigned c = 1; c <= 255; ++c) {
        if (c >= ' ' && c <= '~')
            continue;
        char sample[] = {'a', (char)c, 'b'};
        assert(clipboard_copy(sample, sizeof sample));
        assert(clipboard_paste_line(line, sizeof line, 4));
        assert(!strcmp(line, "abcd"));
    }

    memset(full, 'x', TERMINAL_LINE_MAX);
    assert(clipboard_copy(full, TERMINAL_LINE_MAX - 4));
    assert(!clipboard_paste_line(line, sizeof line, 4));
    assert(strlen(line) == TERMINAL_LINE_MAX);
    assert(!strncmp(line, "abcd", 4));
    assert(!memcmp(line + 4, full, TERMINAL_LINE_MAX - 4));
    assert(clipboard_paste_line(line, sizeof line, 0));
    clipboard_clear();
    assert(!*clipboard_text());
    puts("PASS shared text clipboard, selection bounds and atomic line insertion");
    return 0;
}
