#include "apps/system/preferences.h"
#include "filesystem/snapshot.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define PROFILE FS_HOME "/Yuti.prefs"
static const char preset[] = "Yuti preferences v1\naccent=amber\nlarge_pointer=off\n"
                             "mouse_speed=1\nclock_24=on\ndock_motion=on\n";
static const struct preferences sample = {
    .color = 3, .speed = 2, .large = true, .clock24 = false, .motion = false
};

static void same(struct preferences a, struct preferences b)
{
    assert(a.color == b.color && a.speed == b.speed && a.large == b.large);
    assert(a.clock24 == b.clock24 && a.motion == b.motion && a.paper == b.paper);
}

static void check_file(const char *text)
{
    const struct fs_entry *e;
    assert(fs_open(PROFILE, &e) == FS_OK && !e->directory);
    assert(e->size == strlen(text) && !strcmp(e->text, text));
}

static void conflicts(void)
{
    fs_init();
    struct preferences value = sample;
    assert(preferences_load(&value));
    same(value, sample);
    assert(!fs_home_dirty() && !fs_home_usage().files);

    /* Even a valid profile must be read before it can be replaced. */
    assert(fs_write(PROFILE, preset) == FS_OK);
    assert(preferences_save(&sample));
    check_file(preset);
    assert(!preferences_load(&value));
    same(value, (struct preferences){.speed = 1, .clock24 = true, .motion = true});
    assert(!preferences_save(&sample));
    assert(fs_write(PROFILE, preset) == FS_OK);
    fs_home_mark_clean();
    assert(preferences_save(&sample));
    assert(!fs_home_dirty());
    check_file(preset);
    assert(!preferences_load(&value));
    assert(!preferences_save(&sample));
    assert(fs_home_dirty());
}

static void round_trip(void)
{
    static uint8_t image[SNAPSHOT_MAX];
    static const char *const colors[] = {"amber", "coral", "sage", "lilac"};
    _Static_assert(ACCENTS == sizeof colors / sizeof colors[0], "color count");
    /* Six bits cover four accents, two speeds and three toggles.
     * Run those 64 combinations for each wallpaper. */
    for (unsigned i = 0; i < 64*PAPER_COUNT; ++i) {
        struct preferences p = {
            .color = i % 4, .speed = 1 + ((i >> 2) & 1), .paper = i / 64,
            .large = i & 8, .clock24 = i & 16, .motion = i & 32
        };
        char expected[128];
        snprintf(expected, sizeof expected,
                 "Yuti preferences v%u\naccent=%s\nlarge_pointer=%s\n"
                 "mouse_speed=%u\nclock_24=%s\ndock_motion=%s\n%s",
                 p.paper == ECLIPSE ? 1u : 2u,
                 colors[p.color], p.large ? "on" : "off", p.speed,
                 p.clock24 ? "on" : "off", p.motion ? "on" : "off",
                 p.paper == FROST ? "paper=frost\n" :
                 p.paper == MIDNIGHT ? "paper=midnight\n" : "");
        fs_init();
        assert(fs_cd("/temp") == FS_OK);
        assert(!preferences_save(&p));
        check_file(expected);
        size_t n = snapshot_encode(image);
        assert(n > 1 && image[0] == 1);
        fs_init();
        assert(snapshot_restore(image, n));
        fs_home_mark_clean();
        struct preferences loaded = {0};
        assert(!preferences_load(&loaded));
        same(loaded, p);
        uint64_t before = fs_index_revision();
        assert(!preferences_save(&loaded));
        assert(!fs_home_dirty() && before == fs_index_revision());
    }
}

static void reject(const char *text)
{
    assert(fs_write(PROFILE, text) == FS_OK);
    fs_home_mark_clean();
    struct preferences value = sample;
    assert(preferences_load(&value));
    same(value, sample);
    assert(preferences_save(&sample));
    assert(!fs_home_dirty());
    check_file(text);
}

static void malformed(void)
{
    fs_init();
    char bad[FS_TEXT_MAX + 1];
    reject("a personal note");
    for (size_t n = 0; n < sizeof preset - 1; ++n) {
        memcpy(bad, preset, n);
        bad[n] = 0;
        reject(bad);
    }
    const char *fields[] = {"preferences v", "accent=", "large_pointer=",
                            "mouse_speed=", "clock_24=", "dock_motion="};
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        strcpy(bad, preset);
        char *field = strstr(bad, fields[i]);
        assert(field);
        field[strlen(fields[i])] = '9';
        reject(bad);
    }
    strcpy(bad, preset);
    strcpy(bad + strlen(bad), "extra=on\n");
    reject(bad);
    strcpy(bad, preset);
    bad[strlen("Yuti preferences v")] = '2';
    reject(bad); /* missing v2 style */
    strcpy(bad + strlen(bad), "paper=other\n");
    reject(bad);
    strcpy(strstr(bad, "paper="), "paper=midnight\nextra");
    reject(bad);
    memset(bad, 'a', FS_TEXT_MAX);
    bad[FS_TEXT_MAX] = 0;
    reject(bad);
}

static void limits(void)
{
    fs_init();
    struct preferences value = sample;
    value.paper = PAPER_COUNT;
    assert(preferences_save(&value));
    value = sample;
    value.color = ACCENTS;
    assert(preferences_save(&value));
    value = sample;
    value.speed = 0;
    assert(preferences_save(&value));
    value.speed = 3;
    assert(preferences_save(&value));
    assert(!fs_home_dirty() && !fs_home_usage().files);

    assert(fs_mkdir(PROFILE) == FS_OK);
    value = sample;
    assert(preferences_load(&value));
    same(value, sample);
    assert(preferences_save(&sample));
    const struct fs_entry *entry;
    assert(fs_open(PROFILE, &entry) == FS_OK && entry->directory);
    assert(fs_remove(PROFILE) == FS_OK);
    for (unsigned i = 0; fs_count() < FS_MAX_ENTRIES; ++i) {
        char name[24];
        snprintf(name, sizeof name, "file%u", i);
        assert(fs_touch(name) == FS_OK);
    }
    fs_home_mark_clean();
    assert(preferences_save(&sample));
    assert(fs_open(PROFILE, &entry) == FS_NOT_FOUND && !fs_home_dirty());
    assert(fs_remove("file0") == FS_OK);
    assert(!preferences_save(&sample));
    value = sample;
    value.large = false;
    assert(!preferences_save(&value)); /* No free slot needed to update. */
}

int main(void)
{
    conflicts();
    round_trip();
    malformed();
    limits();
    puts("PASS all 192 preference snapshots, atomic parsing, conflicts and capacity");
}
