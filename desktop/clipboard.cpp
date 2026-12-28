#include <string.h>
#include <yuti/clipboard.h>
#include <yuti/fs.h>

/* A complete Notes document fits, including line breaks. */
namespace {
char selection[FS_TEXT_MAX + 1];
}

void clipboard_clear()
{
    memset(selection, 0, sizeof selection);
}

bool clipboard_copy(const char *text, size_t length)
{
    if (!text || !length || length >= sizeof selection)
        return false;
    for (size_t i = 0; i < length; ++i)
        if (!text[i])
            return false;
    memmove(selection, text, length);
    memset(selection + length, 0, sizeof selection - length);
    return true;
}

const char *clipboard_text()
{
    return selection;
}

const char *clipboard_paste_line(char *line, size_t capacity, size_t offset)
{
    if (!*selection)
        return "Clipboard is empty";
    size_t used = 0;
    while (line && used < capacity && line[used])
        ++used;
    if (!line || used == capacity || offset > used)
        return "Invalid paste position";

    size_t n = strlen(selection);
    if (n >= capacity - used)
        return "Text is too long to paste here";
    for (size_t i = 0; i < n; ++i)
        if (selection[i] < ' ' || selection[i] > '~')
            return "Paste requires one line of printable text";

    /* Use memmove for overlapping ranges and carry the terminator along. */
    memmove(line + offset + n, line + offset, used - offset + 1);
    memcpy(line + offset, selection, n);
    return nullptr;
}
