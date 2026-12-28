#include "snapshot.h"

#include <string.h>

/* The enclosing slot versions and checksums this payload. Entries are
 * numbered from one, with zero reserved for the implicit Home directory.
 * Wire fields: parent u8, kind u8, name length u8, text length LE16.
 * No RAM pointers, slot numbers or structure padding reach the disk. */
enum { FILE_KIND = 1, DIR_KIND = 2, HEADER_BYTES = 5 };
_Static_assert(FS_MAX_ENTRIES <= UINT8_MAX && FS_NAME_MAX <= UINT8_MAX &&
               FS_TEXT_MAX <= UINT16_MAX, "snapshot fields too small");

size_t snapshot_encode(uint8_t *out)
{
    const struct fs_entry *queue[FS_MAX_ENTRIES];
    if (!out || fs_open(FS_HOME, &queue[0]) != FS_OK)
        return 0;

    /* Breadth first: even after moves or slot reuse a directory always
     * precedes its children. Its queue index is its on-disk number. */
    size_t count = 1;
    uint8_t *p = out + 1;
    for (size_t parent = 0; parent < count; ++parent) {
        size_t cursor = 0;
        const struct fs_entry *e;
        while ((e = fs_next(queue[parent], &cursor))) {
            size_t n = strlen(e->name);
            if (count >= FS_MAX_ENTRIES || n > FS_NAME_MAX || e->size > FS_TEXT_MAX)
                return 0;
            queue[count++] = e;
            *p++ = (uint8_t)parent;
            *p++ = e->directory ? DIR_KIND : FILE_KIND;
            *p++ = (uint8_t)n;
            *p++ = (uint8_t)e->size;
            *p++ = (uint8_t)(e->size >> 8);
            memcpy(p, e->name, n);
            p += n;
            if (!e->directory) {
                memcpy(p, e->text, e->size + 1);
                p += e->size + 1;
            }
        }
    }
    out[0] = (uint8_t)(count - 1);
    return (size_t)(p - out);
}

struct record {
    const uint8_t *name;
    const char *text; /* NULL for directories */
    size_t path_len;
    uint8_t parent, name_len;
};

static bool valid_name(const uint8_t *name, size_t n)
{
    if (!n || n > FS_NAME_MAX || (n == 1 && name[0] == '.') ||
        (n == 2 && name[0] == '.' && name[1] == '.'))
        return false;
    for (size_t i = 0; i < n; ++i)
        if (name[i] < ' ' || name[i] == 127 || name[i] == '/')
            return false;
    return true;
}

/* Verify all records before issuing any filesystem mutations. Keep views
 * into the immutable input, rather than copying a second volume to RAM. */
static bool parse(const uint8_t *p, size_t len, struct record *records)
{
    const uint8_t *end = p + len;
    size_t count = *p++;
    if (count >= FS_MAX_ENTRIES || count > FS_MAX_ENTRIES - fs_count())
        return false;
    records[0] = (struct record){.path_len = sizeof FS_HOME - 1};
    for (size_t i = 1; i <= count; ++i) {
        if ((size_t)(end - p) < HEADER_BYTES)
            return false;
        uint8_t parent = p[0], kind = p[1], n = p[2];
        size_t size = p[3] | (p[4] << 8);
        p += HEADER_BYTES;
        if (parent >= i || records[parent].text ||
            (kind != FILE_KIND && kind != DIR_KIND) ||
            (size_t)(end - p) < n || !valid_name(p, n))
            return false;
        size_t path_len = records[parent].path_len + 1 + n;
        if (path_len > FS_PATH_MAX)
            return false;
        for (size_t j = 1; j < i; ++j)
            if (records[j].parent == parent && records[j].name_len == n &&
                memcmp(records[j].name, p, n) == 0)
                return false;

        records[i] = (struct record){.name = p, .parent = parent, .name_len = n,
                                     .path_len = path_len};
        p += n;
        if (kind == DIR_KIND) {
            if (size != 0)
                return false;
        } else {
            if (size > FS_TEXT_MAX || (size_t)(end - p) <= size || p[size] != 0)
                return false;
            for (size_t j = 0; j < size; ++j)
                if (!p[j])
                    return false;
            records[i].text = (const char *)p;
            p += size + 1;
        }
    }
    return p == end;
}

/* Every link points to a lower index, so reconstruction is bounded and
 * never needs recursion or a full path buffer per record. */
static void build_path(char *path, const struct record *records, size_t i)
{
    memcpy(path, FS_HOME, sizeof FS_HOME - 1);
    path[records[i].path_len] = '\0';
    while (i) {
        const struct record *r = &records[i];
        i = r->parent;
        size_t pos = records[i].path_len;
        path[pos] = '/';
        memcpy(path + pos + 1, r->name, r->name_len);
    }
}

bool snapshot_restore(const uint8_t *data, size_t len)
{
    const struct fs_entry *home;
    size_t cursor = 0;
    struct record records[FS_MAX_ENTRIES];
    if (!data || !len || len > SNAPSHOT_MAX ||
        fs_open(FS_HOME, &home) != FS_OK || fs_next(home, &cursor) ||
        !parse(data, len, records))
        return false;

    /* Replay through the normal file API. This rebuilds the search index
     * and drawing flags without storing either in the snapshot. */
    char path[FS_PATH_MAX + 1];
    for (size_t i = 1; i <= data[0]; ++i) {
        build_path(path, records, i);
        const char *text = records[i].text;
        if ((text ? fs_write(path, text) : fs_mkdir(path)) != FS_OK) {
            /* Defensive rollback if RAM filesystem rules change. */
            while (--i) {
                build_path(path, records, i);
                fs_remove(path);
            }
            return false;
        }
    }
    return true;
}
