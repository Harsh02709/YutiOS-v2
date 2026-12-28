#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <yuti/fs.h>
#include <yuti/home.h>
#include <yuti/ide.h>
#include <yuti/log.h>

/* A failed write can leave a partial sector on media. All successful writes
 * are visible in this model. A failed flush can also leave a valid new copy. */
#define SECOND (IDE_SECTORS / 2)
static uint8_t disk[IDE_SECTORS][IDE_SECTOR_SIZE], baseline[sizeof disk];
static enum ide_status device;
static unsigned calls, fail_at, writes, flushes;
static bool tear;

enum ide_status ide_probe(void) { return device; }
void klog(const char *level, const char *fmt, ...) { (void)level; (void)fmt; }

bool ide_read(uint32_t lba, void *sector)
{
    assert(device == IDE_READY && lba < IDE_SECTORS);
    if (++calls == fail_at)
        return false;
    memcpy(sector, disk[lba], IDE_SECTOR_SIZE);
    return true;
}

bool ide_write(uint32_t lba, const void *sector)
{
    assert(device == IDE_READY && lba < IDE_SECTORS);
    ++writes;
    if (++calls == fail_at) {
        if (tear)
            memcpy(disk[lba], sector, IDE_SECTOR_SIZE / 2);
        return false;
    }
    memcpy(disk[lba], sector, IDE_SECTOR_SIZE);
    return true;
}

bool ide_flush(void)
{
    assert(device == IDE_READY);
    ++flushes;
    return ++calls != fail_at;
}

static void boot(void)
{
    fs_init();
    calls = writes = flushes = 0;
    home_init();
    assert(!writes && !flushes && !fs_home_dirty());
}

static void expect(const char *value)
{
    const struct fs_entry *e;
    assert(fs_open("journal", &e) == FS_OK);
    assert(!strcmp(e->text, value));
}

static void refuse(enum home_state expected)
{
    boot();
    assert(home_state() == expected && !home_writable());
    assert(fs_write("journal", "in RAM") == FS_OK && !home_save());
    assert(!writes && !flushes);
    expect("in RAM");
}

static void probe(void)
{
    device = IDE_ABSENT;
    refuse(HOME_RAM);
    device = IDE_REJECTED;
    refuse(HOME_REJECTED);
    device = IDE_ERROR;
    refuse(HOME_IO_ERROR);
    device = IDE_READY;
    fail_at = 3;
    refuse(HOME_IO_ERROR);
    fail_at = 0;
    disk[IDE_SECTORS-1][511] = 1;
    refuse(HOME_DAMAGED);
    disk[IDE_SECTORS-1][511] = 0;
    boot();
    assert(home_state() == HOME_BLANK && home_writable());
    assert(fs_write("journal", "pending") == FS_OK);
    calls = 0;
    fail_at = 3; /* No prior snapshot. Fail after flushing the in-progress header. */
    assert(!home_save());
    fail_at = 0;
    refuse(HOME_DAMAGED);
    memset(disk, 0, sizeof disk);
    boot();
}

static void changes(void)
{
    assert(fs_mkdir("/temp/a") == FS_OK && !fs_home_dirty());
    assert(fs_touch("/temp/a/note") == FS_OK && !fs_home_dirty());
    assert(fs_move("/temp/a", "moves") == FS_OK && fs_home_dirty());
    struct home_usage usage = fs_home_usage();
    assert(usage.files == 1 && usage.folders == 1 && usage.bytes == 0);
    fs_home_mark_clean();
    assert(fs_touch("moves/note") == FS_OK && !fs_home_dirty());
    assert(fs_move("moves", "/temp/b") == FS_OK && fs_home_dirty());
    fs_home_mark_clean();
    assert(fs_touch("empty") == FS_OK && fs_home_dirty());
    struct fs_match match;
    assert(fs_search("empty", &match, 1) == 1);
    fs_home_mark_clean();
    assert(fs_remove("empty") == FS_OK && fs_home_dirty());
}

static void interrupted(void)
{
    assert(fs_write("journal", "first") == FS_OK && home_save());
    assert(home_generation() == 1 && !fs_home_dirty());
    assert(fs_write("journal", "second") == FS_OK && home_save());
    assert(home_generation() == 2 && !fs_home_dirty());
    memcpy(baseline, disk, sizeof disk);

    char large[FS_TEXT_MAX + 1];
    memset(large, 'a', FS_TEXT_MAX);
    large[FS_TEXT_MAX] = 0;
    calls = flushes = 0;
    assert(fs_write("journal", large) == FS_OK && home_save());
    assert(flushes == 3 && home_generation() == 3);
    unsigned steps = calls;
    boot();
    expect(large);

    /* Replay the same save from generation 2, failing each operation
     * in turn. Recovery must yield one complete version of the journal. */
    for (unsigned step = 1; step <= steps; ++step) {
        for (unsigned partial = 0; partial <= 1; ++partial) {
            memcpy(disk, baseline, sizeof disk);
            boot();
            assert(home_state() == HOME_RESTORED && home_generation() == 2);
            assert(fs_write("journal", large) == FS_OK);
            calls = 0;
            tear = partial;
            fail_at = step;
            assert(!home_save() && calls == step && home_state() == HOME_IO_ERROR);
            assert(!home_save() && calls == step && fs_home_dirty());
            expect(large);
            assert(!memcmp(disk[SECOND], baseline + sizeof disk / 2, sizeof disk / 2));
            fail_at = 0;
            boot();
            assert(home_generation() == 2 || home_generation() == 3);
            expect(home_generation() == 2 ? "second" : large);
        }
    }
    printf("PASS interruption and torn-sector variants at %u save operations\n", steps);
}

static void corruption(void)
{
    memcpy(disk, baseline, sizeof disk);
    disk[SECOND][12] ^= 8; /* Generation is covered by the header CRC. */
    boot();
    assert(home_state() == HOME_RECOVERED && home_generation() == 1);
    expect("first");
    disk[SECOND][12] ^= 8;
    disk[SECOND+1][0] ^= 1;
    boot();
    assert(home_state() == HOME_RECOVERED && home_generation() == 1);
    expect("first");
    disk[1][0] ^= 1;
    refuse(HOME_DAMAGED);
    disk[1][0] ^= 1;
    boot();
    assert(fs_remove("journal") == FS_OK && home_save());
    boot();
    assert(home_state() == HOME_RESTORED && home_generation() == 2);
    const struct fs_entry *e;
    assert(fs_open("journal", &e) == FS_NOT_FOUND);
    assert(fs_open("/temp/b", &e) == FS_NOT_FOUND);
}

int main(void)
{
    probe();
    changes();
    interrupted();
    corruption();
    puts("PASS disk refusal, Home changes, snapshot fallback and repair");
}
