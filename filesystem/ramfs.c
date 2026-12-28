#include <yuti/fs.h>
#include <yuti/xpm.h>
#include "index.h"

#include <string.h>

/* Stable slots keep working-directory IDs valid across a rename. Never
 * expose IDs to applications since deleted slots may be reused. */
struct node {
    struct fs_entry entry;
    size_t parent;
    bool pinned;
    char data[FS_TEXT_MAX + 1];
};

static struct node nodes[FS_MAX_ENTRIES];
static size_t cwd;
static bool home_dirty;
#define ROOT 0

bool fs_in_home(const char *path)
{
    return !strncmp(path, FS_HOME "/", sizeof FS_HOME) || !strcmp(path, FS_HOME);
}

bool fs_home_dirty(void) { return home_dirty; }
void fs_home_mark_clean(void) { home_dirty = false; }

const char *fs_error(enum fs_status status)
{
    static const char *const messages[] = {
        [FS_OK] = "ok",
        [FS_INVALID] = "invalid path or argument",
        [FS_TOO_LONG] = "name or path too long",
        [FS_NOT_FOUND] = "not found",
        [FS_NO_PARENT] = "parent directory missing",
        [FS_NOT_DIR] = "not a directory",
        [FS_IS_DIR] = "is a directory",
        [FS_EXISTS] = "destination already exists",
        [FS_NOT_EMPTY] = "directory not empty",
        [FS_READ_ONLY] = "read-only or protected path",
        [FS_BUSY] = "working directory in use",
        [FS_FULL] = "RAM filesystem full",
        [FS_TOO_LARGE] = "file exceeds RAM file size limit"
    };
    return (unsigned)status < sizeof messages / sizeof *messages
           ? messages[status] : "unknown file error";
}

static bool active(size_t id)
{
    return nodes[id].entry.path[0] != '\0';
}

static size_t lookup(const char *absolute)
{
    for (size_t i = 0; i < FS_MAX_ENTRIES; ++i)
        if (active(i) && strcmp(nodes[i].entry.path, absolute) == 0)
            return i;
    return FS_MAX_ENTRIES;
}

struct location {
    size_t id, parent;
    char path[FS_PATH_MAX + 1];
};

/* Resolve each component, including intermediate directories before "..".
 * FS_NOT_FOUND is reserved for a valid, absent final component. In that
 * case parent and path describe the location a create operation can use. */
static enum fs_status resolve(const char *path, bool creating_dir, struct location *out)
{
    if (!path || !*path)
        return FS_INVALID;
    if (strlen(path) > FS_PATH_MAX)
        return FS_TOO_LONG;
    size_t id = *path == '/' ? ROOT : cwd;
    while (*path) {
        while (*path == '/')
            ++path;
        if (!*path)
            break;
        const char *part = path;
        while (*path && *path != '/') {
            if ((unsigned char)*path < ' ' || *path == 127)
                return FS_INVALID;
            ++path;
        }
        size_t n = (size_t)(path - part);
        if (n > FS_NAME_MAX)
            return FS_TOO_LONG;
        if (n == 1 && part[0] == '.')
            continue;
        if (n == 2 && part[0] == '.' && part[1] == '.') {
            id = nodes[id].parent;
            continue;
        }
        const char *parent = nodes[id].entry.path;
        size_t base = id == ROOT ? 0 : strlen(parent);
        if (base + 1 + n > FS_PATH_MAX)
            return FS_TOO_LONG;
        memcpy(out->path, parent, base);
        out->path[base] = '/';
        memcpy(out->path + base + 1, part, n);
        out->path[base + 1 + n] = '\0';
        out->parent = id;
        id = lookup(out->path);
        if (id == FS_MAX_ENTRIES) {
            bool trailing = *path != '\0';
            while (*path == '/')
                ++path;
            if (*path)
                return FS_NO_PARENT;
            return trailing && !creating_dir ? FS_NOT_DIR : FS_NOT_FOUND;
        }
        if (*path && !nodes[id].entry.directory)
            return FS_NOT_DIR;
    }
    out->id = id;
    return FS_OK;
}

const char *fs_cwd(void)
{
    return nodes[cwd].entry.path;
}

enum fs_status fs_cd(const char *path)
{
    struct location loc;
    enum fs_status status = resolve(path, false, &loc);
    if (status != FS_OK)
        return status;
    if (!nodes[loc.id].entry.directory)
        return FS_NOT_DIR;
    cwd = loc.id;
    return FS_OK;
}

enum fs_status fs_open(const char *path, const struct fs_entry **entry)
{
    if (!entry)
        return FS_INVALID;
    struct location loc;
    enum fs_status status = resolve(path, false, &loc);
    *entry = status == FS_OK ? &nodes[loc.id].entry : NULL;
    return status;
}

const struct fs_entry *fs_next(const struct fs_entry *dir, size_t *cursor)
{
    if (!dir || !dir->directory || !cursor)
        return NULL;
    while (*cursor < FS_MAX_ENTRIES) {
        size_t id = (*cursor)++;
        if (id != ROOT && active(id) && &nodes[nodes[id].parent].entry == dir)
            return &nodes[id].entry;
    }
    return NULL;
}

static const char *basename_of(const char *path)
{
    const char *name = path;
    while (*path)
        if (*path++ == '/')
            name = path;
    return name;
}

static enum fs_status create(struct location *loc, bool directory)
{
    if (nodes[loc->parent].entry.read_only)
        return FS_READ_ONLY;
    for (size_t i = 1; i < FS_MAX_ENTRIES; ++i) {
        if (active(i))
            continue;
        struct node *node = &nodes[i];
        node->parent = loc->parent;
        strcpy(node->entry.path, loc->path);
        node->entry.name = basename_of(node->entry.path);
        node->entry.directory = directory;
        node->entry.text = directory ? NULL : node->data;
        home_dirty |= fs_in_home(loc->path);
        loc->id = i;
        return FS_OK;
    }
    return FS_FULL;
}

enum fs_status fs_mkdir(const char *path)
{
    struct location loc;
    enum fs_status status = resolve(path, true, &loc);
    if (status == FS_OK)
        return FS_EXISTS;
    return status == FS_NOT_FOUND ? create(&loc, true) : status;
}

enum write_mode { REPLACE, APPEND, EXCLUSIVE };

/* Terminal, Notes and Paint all save through this path. Updating the
 * index here lets Search see a change as soon as the write returns. */
static enum fs_status write_text(const char *path, const char *text, enum write_mode mode)
{
    if (!text)
        return FS_INVALID;
    size_t length = strlen(text);
    if (length > FS_TEXT_MAX)
        return FS_TOO_LARGE;
    struct location loc;
    enum fs_status status = resolve(path, false, &loc);
    bool existing = status == FS_OK;
    if (existing && mode == EXCLUSIVE)
        return FS_EXISTS;
    if (status == FS_NOT_FOUND)
        status = create(&loc, false);
    if (status != FS_OK)
        return status;
    struct node *node = &nodes[loc.id];
    if (node->entry.directory)
        return FS_IS_DIR;
    if (node->entry.read_only)
        return FS_READ_ONLY;
    size_t offset = mode == APPEND ? node->entry.size : 0;
    if (length > FS_TEXT_MAX - offset)
        return FS_TOO_LARGE;
    if (existing && ((mode == APPEND && !length) ||
                     (mode == REPLACE && !strcmp(node->data, text))))
        return FS_OK;
    home_dirty |= fs_in_home(node->entry.path);
    /* Remove postings while the old words are still readable. Recompute
     * the file type from the new contents before publishing them. */
    index_remove(loc.id);
    memmove(node->data + offset, text, length + 1);
    node->entry.size = offset + length;
    node->entry.drawing = xpm_decode(&node->entry, NULL);
    index_insert(loc.id, &node->entry);
    return FS_OK;
}

enum fs_status fs_touch(const char *path)
{
    return write_text(path, "", APPEND);
}

enum fs_status fs_write(const char *path, const char *text)
{
    return write_text(path, text, REPLACE);
}

enum fs_status fs_append(const char *path, const char *text)
{
    return write_text(path, text, APPEND);
}

enum fs_status fs_copy(const char *from, const char *to)
{
    const struct fs_entry *file;
    enum fs_status status = fs_open(from, &file);
    if (status != FS_OK)
        return status;
    if (file->directory)
        return FS_IS_DIR;
    return write_text(to, file->text, EXCLUSIVE);
}

enum fs_status fs_remove(const char *path)
{
    struct location loc;
    enum fs_status status = resolve(path, false, &loc);
    if (status != FS_OK)
        return status;
    if (nodes[loc.id].pinned)
        return FS_READ_ONLY;
    if (loc.id == cwd)
        return FS_BUSY;
    size_t cursor = 0;
    if (fs_next(&nodes[loc.id].entry, &cursor))
        return FS_NOT_EMPTY;
    home_dirty |= fs_in_home(nodes[loc.id].entry.path);
    index_remove(loc.id);
    memset(&nodes[loc.id], 0, sizeof nodes[loc.id]);
    return FS_OK;
}

static bool in_subtree(size_t id, size_t ancestor)
{
    while (id != ancestor && id != ROOT)
        id = nodes[id].parent;
    return id == ancestor;
}

enum fs_status fs_move(const char *from, const char *to)
{
    struct location src, dst;
    enum fs_status status = resolve(from, false, &src);
    if (status != FS_OK)
        return status;
    const struct node *root = &nodes[src.id];
    if (root->pinned)
        return FS_READ_ONLY;
    status = resolve(to, root->entry.directory, &dst);
    if (status == FS_OK)
        return FS_EXISTS;
    if (status != FS_NOT_FOUND)
        return status;
    if (nodes[dst.parent].entry.read_only)
        return FS_READ_ONLY;
    if (in_subtree(dst.parent, src.id))
        return FS_INVALID;

    /* Validate the entire subtree before changing any path or posting. */
    size_t old_len = strlen(root->entry.path);
    size_t new_len = strlen(dst.path);
    for (size_t i = 1; i < FS_MAX_ENTRIES; ++i)
        if (active(i) && in_subtree(i, src.id) &&
            strlen(nodes[i].entry.path) - old_len + new_len > FS_PATH_MAX)
            return FS_TOO_LONG;
    home_dirty |= fs_in_home(root->entry.path) || fs_in_home(dst.path);
    for (size_t i = 1; i < FS_MAX_ENTRIES; ++i) {
        if (!active(i) || !in_subtree(i, src.id))
            continue;
        index_remove(i);
        struct fs_entry *entry = &nodes[i].entry;
        char *path = entry->path;
        memmove(path + new_len, path + old_len, strlen(path + old_len) + 1);
        memcpy(path, dst.path, new_len);
        entry->name = basename_of(path);
        index_insert(i, entry);
    }
    nodes[src.id].parent = dst.parent;
    return FS_OK;
}

struct home_usage fs_home_usage(void)
{
    struct home_usage usage = {0};
    for (size_t i = 0; i < FS_MAX_ENTRIES; ++i) {
        const struct fs_entry *entry = &nodes[i].entry;
        if (!active(i) || nodes[i].pinned || !fs_in_home(entry->path))
            continue;
        if (entry->directory)
            ++usage.folders;
        else
            ++usage.files;
        usage.bytes += entry->size;
    }
    return usage;
}

size_t fs_count(void)
{
    size_t count = 0;
    for (size_t i = 0; i < FS_MAX_ENTRIES; ++i)
        count += active(i);
    return count;
}

size_t fs_bytes(void)
{
    size_t bytes = 0;
    for (size_t i = 0; i < FS_MAX_ENTRIES; ++i)
        bytes += nodes[i].entry.size;
    return bytes;
}

void fs_init(void)
{
    static const char *const dirs[] = {
        "/system", "/apps", "/docs", "/home", FS_HOME, "/temp"
    };
    static const struct { const char *path, *text; } docs[] = {
        {"/docs/start.txt", "Welcome to YUTI OS. Use help for commands and search for local guides. "
                            "Use disk to check storage. With a Home disk, run snapshot to keep files in "
                            "/home/Harsh across reboots. Other RAM files disappear on reboot."},
        {"/docs/interrupts.txt", "Keyboard interrupts let a processor react to a key without polling. "
                                 "An interrupt handler reads the scan code and acknowledges the controller."},
        {"/docs/buffer.txt", "A keyboard event queue stores input until an application can read it. "
                             "A ring buffer wraps its read and write positions around a fixed array."},
        {"/docs/memory.txt", "Physical memory holds page frames. Page tables translate virtual "
                             "addresses to frames and control which accesses are allowed."},
        {"/docs/files.txt", "Try mkdir draft, cd draft, write note.txt \"First line\", cat note.txt. "
                            "Use cp or mv with a complete destination path. rm deletes a file or empty directory."},
        {"/docs/search.txt", "Offline search indexes filenames, directories in paths and file text. "
                             "Use word prefixes together, such as search key inter. "
                             "Double quotes match an exact phrase. Limit results with in:home or in:docs. "
                             "Press Tab for location and F3 for file type. Combine type:paint "
                             "or type:text with words or a location."}
    };
    index_reset();
    memset(nodes, 0, sizeof nodes);
    cwd = ROOT;
    strcpy(nodes[ROOT].entry.path, "/");
    nodes[ROOT].entry.name = nodes[ROOT].entry.path;
    nodes[ROOT].entry.directory = true;
    nodes[ROOT].pinned = true;
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; ++i)
        fs_mkdir(dirs[i]);
    for (size_t i = 0; i < sizeof docs / sizeof *docs; ++i)
        fs_write(docs[i].path, docs[i].text);
    for (size_t i = 1; i < FS_MAX_ENTRIES; ++i) {
        if (!active(i))
            continue;
        nodes[i].pinned = true;
        nodes[i].entry.read_only = strcmp(nodes[i].entry.path, FS_HOME) != 0 &&
                                   strcmp(nodes[i].entry.path, "/temp") != 0;
    }
    fs_cd(FS_HOME);
    fs_home_mark_clean();
}
