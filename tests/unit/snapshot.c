#include "filesystem/snapshot.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t image[SNAPSHOT_MAX];

static void round_trip(void)
{
    fs_init();
    assert(snapshot_encode(NULL) == 0);
    assert(snapshot_encode(image) == 1 && !image[0]);
    assert(snapshot_restore(image, 1));
    assert(fs_write("/temp/drop", "temporary87") == FS_OK);
    /* A moved file can occupy a lower RAM slot than its parent. */
    assert(fs_write("first", "two lines\nmarigold82") == FS_OK);
    assert(fs_mkdir("folder") == FS_OK);
    assert(fs_mkdir("folder/empty") == FS_OK);
    assert(fs_move("first", "folder/a b") == FS_OK);
    assert(fs_touch("a b") == FS_OK);
    assert(fs_cd("/temp") == FS_OK);
    size_t n = snapshot_encode(image);
    assert(n > 1 && image[0] == 4);
    assert(strcmp(fs_cwd(), "/temp") == 0);
    assert(!snapshot_restore(image, n)); /* Never merge into a live Home. */

    fs_init();
    assert(snapshot_restore(image, n));
    const struct fs_entry *e;
    assert(fs_open("folder/empty", &e) == FS_OK && e->directory);
    assert(fs_open("a b", &e) == FS_OK && !e->directory && e->size == 0);
    assert(fs_open("/temp/drop", &e) == FS_NOT_FOUND);
    assert(fs_open("/docs/start.txt", &e) == FS_OK && e->read_only);
    assert(fs_open("folder/a b", &e) == FS_OK);
    assert(strcmp(e->text, "two lines\nmarigold82") == 0);
    struct fs_match match;
    assert(fs_search("marigold82", &match, 1) == 1 && match.file == e);
    assert(fs_search("temporary87", &match, 1) == 0);
}

static void limits(void)
{
    fs_init();
    char path[FS_PATH_MAX + 1] = FS_HOME;
    char content[FS_TEXT_MAX + 1];
    memset(content, 'q', FS_TEXT_MAX);
    content[FS_TEXT_MAX] = 0;
    while (strlen(path) < FS_PATH_MAX) {
        size_t at = strlen(path);
        size_t n = FS_PATH_MAX - at - 1;
        if (n > FS_NAME_MAX)
            n = FS_NAME_MAX;
        path[at++] = '/';
        memset(path + at, 'b', n);
        path[at + n] = 0;
        assert(fs_mkdir(path) == FS_OK);
    }
    size_t len = snapshot_encode(image);
    assert(len > 1);
    /* Add a child to the deepest directory. The path would overflow. */
    const uint8_t child[] = {image[0], 2, 1, 0, 0, 'x'};
    memcpy(image + len, child, sizeof child);
    ++image[0];
    fs_init();
    size_t before = fs_count();
    assert(!snapshot_restore(image, len + sizeof child) && fs_count() == before);
    --image[0];
    assert(snapshot_restore(image, len));
    const struct fs_entry *e;
    assert(fs_open(path, &e) == FS_OK && e->directory);

    for (char name[] = "fA"; fs_count() < FS_MAX_ENTRIES; ++name[1])
        assert(fs_write(name, content) == FS_OK);
    len = snapshot_encode(image);
    assert(len > FS_TEXT_MAX && len <= sizeof image);
    fs_init();
    assert(snapshot_restore(image, len) && fs_count() == FS_MAX_ENTRIES);
    assert(fs_open("fA", &e) == FS_OK && !strcmp(e->text, content));
}

static void malformed(void)
{
    static const uint8_t fixture[] = {
        3,
        0, 2, 1, 0, 0, 'a',
        1, 1, 2, 3, 0, 'b', 'b', 'x', 'y', 'z', 0,
        0, 2, 1, 0, 0, 'c'
    };
    static const struct { size_t offset; uint8_t value; } edits[] = {
        {0, 0}, {0, FS_MAX_ENTRIES}, {0, 255}, /* wrong count */
        {1, 1}, {1, 3}, {18, 2},               /* cycle, forward, file parent */
        {2, 0}, {2, 3}, {4, 1},                /* invalid kind or directory size */
        {3, 0}, {3, FS_NAME_MAX + 1}, {6, '.'}, {6, '/'}, {6, 0}, {6, 127},
        {11, 16}, {12, '/'}, {13, '\n'},       /* oversized text or invalid name */
        {15, 0}, {17, 'x'}, {23, 'a'}          /* embedded NUL, no NUL, duplicate */
    };
    fs_init();
    size_t before = fs_count();
    assert(!snapshot_restore(NULL, 1));
    assert(!snapshot_restore(image, sizeof image + 1));
    for (size_t n = 0; n < sizeof fixture; ++n)
        assert(!snapshot_restore(fixture, n) && fs_count() == before);
    for (size_t i = 0; i < sizeof edits / sizeof *edits; ++i) {
        memcpy(image, fixture, sizeof fixture);
        image[edits[i].offset] = edits[i].value;
        assert(!snapshot_restore(image, sizeof fixture) && fs_count() == before);
    }
    memcpy(image, fixture, sizeof fixture);
    image[sizeof fixture] = 0;
    assert(!snapshot_restore(image, sizeof fixture + 1));
    image[12] = image[13] = '.';
    assert(!snapshot_restore(image, sizeof fixture));
    assert(fs_count() == before);
    assert(snapshot_restore(fixture, sizeof fixture));
}

int main(void)
{
    round_trip();
    limits();
    malformed();
    puts("PASS Home snapshot round trip, limits, search and malformed records");
}
