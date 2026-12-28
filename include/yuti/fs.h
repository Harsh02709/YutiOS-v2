#ifndef YUTI_FS_H
#define YUTI_FS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
#define FS_HOME "/home/Harsh"
#define FS_MAX_ENTRIES 64
/* Length limits exclude the terminating NUL. */
#define FS_PATH_MAX 255
#define FS_NAME_MAX 63
#define FS_TEXT_MAX 4095

enum fs_status {
    FS_OK, FS_INVALID, FS_TOO_LONG, FS_NOT_FOUND, FS_NO_PARENT,
    FS_NOT_DIR, FS_IS_DIR, FS_EXISTS, FS_NOT_EMPTY, FS_READ_ONLY,
    FS_BUSY, FS_FULL, FS_TOO_LARGE
};

struct fs_entry {
    char path[FS_PATH_MAX + 1];
    const char *name; /* final component, "/" for root */
    const char *text; /* NULL for directories */
    size_t size;
    bool directory;
    bool read_only;
    bool drawing; /* Derived from validated contents on every write. */
};

/* A hit points into the live volume. If an app needs to reopen it later,
 * keep a copy of the path. Deleting a file makes its slot reusable. */
struct fs_match {
    const struct fs_entry *file;
    size_t score;
    size_t offset; /* first matching prefix in text, or file size for path-only hits */
    size_t length;
};

/* One RAM volume, one shell working directory. GUI clients can use absolute
 * paths independently. Call only from the main thread. Returned entries,
 * paths, text, listings and matches are borrowed until the next mutation. */
void fs_init(void);
/* Paths passed to fs_in_home must already be absolute and canonical. */
bool fs_in_home(const char *path);
struct home_usage { size_t files, folders, bytes; };
struct home_usage fs_home_usage(void);
bool fs_home_dirty(void);
void fs_home_mark_clean(void);
const char *fs_error(enum fs_status status);
const char *fs_cwd(void);
enum fs_status fs_cd(const char *path);
enum fs_status fs_open(const char *path, const struct fs_entry **entry);
/* Pass a directory from fs_open and a cursor initially set to zero.
 * Returns NULL at the end of a listing. */
const struct fs_entry *fs_next(const struct fs_entry *dir, size_t *cursor);
enum fs_status fs_mkdir(const char *path);
enum fs_status fs_touch(const char *path);
/* Create or replace a NUL-terminated text file. */
enum fs_status fs_write(const char *path, const char *text);
enum fs_status fs_append(const char *path, const char *text);
enum fs_status fs_remove(const char *path);
/* Destination is the full new path, must not exist. Only files can be copied. */
enum fs_status fs_copy(const char *from, const char *to);
enum fs_status fs_move(const char *from, const char *to);
size_t fs_count(void);
size_t fs_bytes(void);
/* ASCII word prefixes and double-quoted literal substrings, highest score
 * first. All terms required. Combine in:home or in:docs with
 * type:text or type:paint. Filters alone list matching files. */
size_t fs_search(const char *query, struct fs_match *matches, size_t capacity);

/* For a miss on a single unquoted word, return an optional one-edit
 * spelling suggestion. The byte range indexes the original query. */
struct fs_hint { size_t offset, length; char word[33]; };
size_t fs_search_hint(const char *query, struct fs_match *matches, size_t capacity,
                      struct fs_hint *hint);
/* Limit matches and hints to descendants of an absolute directory path.
 * A non-root folder acts as a filter even for an empty query. "/" gives
 * the usual global search. Missing or invalid folders return no results. */
size_t fs_search_in(const char *directory, const char *query, struct fs_match *matches,
                    size_t capacity, struct fs_hint *hint);

/* The desktop may reuse matches while this revision stays the same.
 * Check it on the desktop thread before dereferencing cached hits. */
uint64_t fs_index_revision(void);
struct fs_index_stats { size_t files, used, buckets, bytes; };
struct fs_index_stats fs_index_stats(void);
YUTI_END_DECLS

#endif
