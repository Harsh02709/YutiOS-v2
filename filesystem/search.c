#include "index.h"

#include <stdint.h>
#include <string.h>

/* An inverted index with a fixed memory budget. Each bucket records a set of
 * documents containing a given word prefix. Longer words share an eight-byte
 * key; every candidate is verified so collisions never become results. */
#define BUCKETS 8192
#define PREFIX_LIMIT 8
_Static_assert(FS_MAX_ENTRIES <= 64, "posting bits must fit in a uint64_t");
static uint64_t postings[BUCKETS];
static const struct fs_entry *documents[FS_MAX_ENTRIES];
static uint64_t revision;

uint64_t fs_index_revision(void) { return revision; }

struct fs_index_stats fs_index_stats(void)
{
    struct fs_index_stats stats = {
        .buckets = BUCKETS, .bytes = sizeof postings + sizeof documents
    };
    for (size_t i = 0; i < BUCKETS; ++i)
        if (postings[i]) ++stats.used;
    for (size_t i = 0; i < FS_MAX_ENTRIES; ++i)
        if (documents[i]) ++stats.files;
    return stats;
}

struct word {
    const char *start;
    size_t length;
};

static unsigned char lowercase(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static unsigned char fold(unsigned char c)
{
    c = lowercase(c);
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : 0;
}

static bool next_word(const char **cursor, struct word *word)
{
    const char *p = *cursor;
    while (*p && !fold(*p))
        ++p;
    word->start = p;
    while (fold(*p))
        ++p;
    word->length = (size_t)(p - word->start);
    *cursor = p;
    return word->length != 0;
}

static size_t bucket(size_t hash, char c)
{
    return (hash * 33 + fold(c)) % BUCKETS;
}

/* For the word 'sky', set this file's bit in the buckets for 's', 'sk'
 * and 'sky'. A second occurrence sets the same bits again. */
static void update_field(const char *field, uint64_t bit, bool insert)
{
    struct word w;
    while (next_word(&field, &w)) {
        size_t hash = 0;
        for (size_t i = 0; i < w.length && i < PREFIX_LIMIT; ++i) {
            hash = bucket(hash, w.start[i]);
            if (insert)
                postings[hash] |= bit;
            else
                postings[hash] &= ~bit;
        }
    }
}

void index_reset(void)
{
    ++revision;
    memset(postings, 0, sizeof postings);
    memset(documents, 0, sizeof documents);
}

void index_insert(size_t id, const struct fs_entry *entry)
{
    ++revision;
    if (entry->directory)
        return;
    documents[id] = entry;
    update_field(entry->path, UINT64_C(1) << id, true);
    update_field(entry->text, UINT64_C(1) << id, true);
}

void index_remove(size_t id)
{
    ++revision;
    if (documents[id]) {
        update_field(documents[id]->path, UINT64_C(1) << id, false);
        update_field(documents[id]->text, UINT64_C(1) << id, false);
        documents[id] = NULL;
    }
}

static bool equal_bytes(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        if (lowercase(a[i]) != lowercase(b[i]))
            return false;
    return true;
}

static bool has_prefix(struct word word, struct word prefix)
{
    return word.length >= prefix.length &&
           equal_bytes(word.start, prefix.start, prefix.length);
}

enum token { END, PREFIX, PHRASE, IN_HOME, IN_DOCS, TYPE_TEXT, TYPE_PAINT, INVALID };

static bool space(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/* Terms borrow the query for this call only. Filters occupy whole tokens,
 * so a filename such as origin:home still uses the usual word splitting. */
static enum token next_term(const char *query, const char **cursor, struct word *term)
{
    const char *p = *cursor;
    while (*p && *p != '"' && !fold(*p))
        ++p;
    if (!*p)
        return END;
    if (*p == '"') {
        term->start = ++p;
        while (*p && *p != '"') {
            if ((size_t)(p - term->start) >= FS_TEXT_MAX)
                return INVALID;
            ++p;
        }
        if (!*p || p == term->start)
            return INVALID;
        term->length = (size_t)(p - term->start);
        *cursor = p + 1;
        return PHRASE;
    }
    bool location = fold(p[0]) == 'i' && fold(p[1]) == 'n' && p[2] == ':';
    bool type = fold(p[0]) == 't' && fold(p[1]) == 'y' && fold(p[2]) == 'p' &&
                fold(p[3]) == 'e' && p[4] == ':';
    if ((p == query || space(p[-1])) && (location || type)) {
        p += location ? 3 : 5;
        const char *name = p;
        while (*p && !space(*p))
            ++p;
        *cursor = p;
        if (type) {
            if (p - name == 4 && equal_bytes(name, "text", 4))
                return TYPE_TEXT;
            if (p - name == 5 && equal_bytes(name, "paint", 5))
                return TYPE_PAINT;
            return INVALID;
        }
        if (p - name == 4 && equal_bytes(name, "home", 4))
            return IN_HOME;
        if (p - name == 4 && equal_bytes(name, "docs", 4))
            return IN_DOCS;
        return INVALID;
    }
    *cursor = p;
    next_word(cursor, term);
    return PREFIX;
}

/* A phrase can begin inside a word. Only a word following an explicit
 * separator in the phrase is safe to look up as an indexed prefix. */
static uint64_t candidates_for(struct word term, enum token kind)
{
    size_t i = 0;
    if (kind == PHRASE) {
        for (i = 1; i < term.length; ++i)
            if (!fold(term.start[i - 1]) && fold(term.start[i]))
                break;
        if (i == term.length)
            return UINT64_MAX;
    }
    size_t hash = 0;
    size_t limit = i + PREFIX_LIMIT;
    for (; i < term.length && i < limit && fold(term.start[i]); ++i)
        hash = bucket(hash, term.start[i]);
    return postings[hash];
}

static const char *find_phrase(const char *s, size_t n, struct word phrase)
{
    if (phrase.length > n)
        return NULL;
    unsigned char last = lowercase(phrase.start[phrase.length - 1]);
    for (size_t i = 0; i <= n - phrase.length; ++i)
        if (lowercase(s[i + phrase.length - 1]) == last &&
            equal_bytes(s + i, phrase.start, phrase.length))
            return s + i;
    return NULL;
}

static size_t rank_phrase(struct fs_match *hit, struct word phrase)
{
    const struct fs_entry *file = hit->file;
    const char *body = find_phrase(file->text, file->size, phrase);
    if (body) {
        size_t offset = (size_t)(body - file->text);
        if (offset < hit->offset || (offset == hit->offset && phrase.length > hit->length)) {
            hit->offset = offset;
            hit->length = phrase.length;
        }
    }
    if (find_phrase(file->name, strlen(file->name), phrase))
        return 7;
    if (body)
        return 4;
    return find_phrase(file->path, strlen(file->path), phrase) ? 2 : 0;
}

/* Prefer exact matches to prefixes, filename to body, body to parent path. */
static size_t rank_prefix(struct fs_match *hit, struct word term)
{
    const struct fs_entry *file = hit->file;
    struct word word;
    size_t best = 0;
    const char *path = file->path;
    while (next_word(&path, &word)) {
        if (has_prefix(word, term)) {
            size_t points = (word.start >= file->name ? 6 : 1)
                            + (word.length == term.length);
            if (points > best)
                best = points;
        }
    }
    const char *body = file->text;
    while (next_word(&body, &word)) {
        if (!has_prefix(word, term))
            continue;
        size_t points = 3 + (word.length == term.length);
        if (points > best)
            best = points;
        size_t offset = (size_t)(word.start - file->text);
        if (offset < hit->offset) {
            hit->offset = offset;
            hit->length = term.length;
        }
    }
    return best;
}

struct filters {
    const char *directory;
    size_t length; /* Zero at the volume root. */
    enum token scope, type;
};

static bool allowed(const struct fs_entry *file, const struct filters *filter)
{
    size_t n = filter->length;
    return (!n || (!strncmp(file->path, filter->directory, n) && file->path[n] == '/')) &&
           (filter->type == END || file->drawing == (filter->type == TYPE_PAINT)) &&
           (filter->scope != IN_HOME || fs_in_home(file->path)) &&
           (filter->scope != IN_DOCS || !strncmp(file->path, "/docs/", sizeof "/docs"));
}

/* Once the first differing character is found, each possible single
 * edit has a fixed suffix to verify. No distance matrix or allocation. */
static bool one_edit(struct word a, struct word b)
{
    if (a.length > b.length) return one_edit(b, a);
    if (b.length - a.length > 1) return false;
    size_t i = 0;
    while (i < a.length && lowercase(a.start[i]) == lowercase(b.start[i])) ++i;
    if (a.length < b.length)
        return equal_bytes(a.start+i, b.start+i+1, a.length-i);
    if (i == a.length) return false;
    if (equal_bytes(a.start+i+1, b.start+i+1, a.length-i-1)) return true;
    return i+1 < a.length && lowercase(a.start[i]) == lowercase(b.start[i+1]) &&
           lowercase(a.start[i+1]) == lowercase(b.start[i]) &&
           equal_bytes(a.start+i+2, b.start+i+2, a.length-i-2);
}

static void suggest(const char *query, struct word term, const struct filters *filter,
                    struct fs_hint *hint)
{
    if (term.length < 4 || term.length > 32) return;
    bool filter_position = term.start[term.length] == ':' &&
                           (term.start == query || space(term.start[-1]));
    /* Prefer a matching filename. Ignore XPM palette syntax and rows.
     * Only offer words from files the active filters allow. */
    for (int body = 0; body <= 1; ++body) {
        for (size_t id = 0; id < FS_MAX_ENTRIES; ++id) {
            const struct fs_entry *file = documents[id];
            if (!file || !allowed(file,filter) || (body && file->drawing)) continue;
            const char *cursor = body ? file->text : file->name;
            struct word w;
            while (next_word(&cursor,&w)) {
                if (w.length >= sizeof hint->word || !one_edit(term,w)) continue;
                /* A spelling correction must not turn a word into a filter. */
                if (filter_position && ((w.length == 4 && equal_bytes(w.start,"type",4)) ||
                                        (w.length == 2 && equal_bytes(w.start,"in",2))))
                    continue;
                memcpy(hint->word,w.start,w.length);
                hint->word[w.length] = 0;
                hint->length = term.length;
                return;
            }
        }
    }
}

static struct fs_match rank_file(const struct fs_entry *file, const char *query,
                                 const struct filters *filter)
{
    if (!allowed(file,filter)) return (struct fs_match){0};

    struct fs_match hit = {.file = file, .offset = file->size};
    const char *cursor = query;
    enum token kind;
    struct word term;
    while ((kind = next_term(query, &cursor, &term)) != END) {
        if (kind != PREFIX && kind != PHRASE)
            continue;
        size_t best = kind == PHRASE ? rank_phrase(&hit, term) : rank_prefix(&hit, term);
        if (!best)
            return (struct fs_match){0};
        hit.score += best;
    }
    if (!hit.score && (filter->length || filter->scope != END || filter->type != END))
        hit.score = 1; /* Filters alone list all matching files. */
    return hit;
}

size_t fs_search_in(const char *directory, const char *query, struct fs_match *matches,
                    size_t capacity, struct fs_hint *hint)
{
    if (hint) *hint = (struct fs_hint){0};
    if (!directory || *directory != '/' || !query || !matches || !capacity)
        return 0;
    /* Always resolve the stored path again. A moved folder's old slot may
     * now belong to another entry, and the shell's cwd is independent. */
    const struct fs_entry *dir;
    if (fs_open(directory, &dir) != FS_OK || !dir->directory)
        return 0;
    struct filters filter = {
        .directory = dir->path,
        .length = dir->path[1] ? strlen(dir->path) : 0
    };
    struct word term;
    const char *cursor = query;
    enum token kind;
    struct word single = {0};
    unsigned terms = 0;
    /* Start with every slot eligible. AND the masks to keep files that
     * may contain every term, then let rank_file check the actual text. */
    uint64_t candidates = UINT64_MAX;
    while ((kind = next_term(query, &cursor, &term)) != END) {
        if (kind == INVALID)
            return 0;
        if (kind == IN_HOME || kind == IN_DOCS) {
            if (filter.scope != END && filter.scope != kind)
                return 0;
            filter.scope = kind;
        } else if (kind == TYPE_TEXT || kind == TYPE_PAINT) {
            if (filter.type != END && filter.type != kind)
                return 0;
            filter.type = kind;
        } else {
            ++terms;
            if (kind == PREFIX) single = term;
            candidates &= candidates_for(term, kind);
            if (!candidates && (!hint || terms > 1)) return 0;
        }
    }

    size_t count = 0;
    for (size_t id = 0; id < FS_MAX_ENTRIES; ++id) {
        if (!(candidates & (UINT64_C(1) << id)) || !documents[id])
            continue;
        struct fs_match hit = rank_file(documents[id], query, &filter);
        if (!hit.score)
            continue;
        size_t pos = count;
        while (pos && matches[pos - 1].score < hit.score) {
            if (pos < capacity)
                matches[pos] = matches[pos - 1];
            --pos;
        }
        if (pos < capacity) {
            matches[pos] = hit;
            if (count < capacity)
                ++count;
        }
    }
    if (!count && hint && terms == 1 && single.length) {
        suggest(query,single,&filter,hint);
        if (hint->length) hint->offset = (size_t)(single.start-query);
    }
    return count;
}

size_t fs_search_hint(const char *query, struct fs_match *matches, size_t capacity,
                      struct fs_hint *hint)
{
    return fs_search_in("/", query, matches, capacity, hint);
}

size_t fs_search(const char *query, struct fs_match *matches, size_t capacity)
{
    return fs_search_hint(query,matches,capacity,NULL);
}
