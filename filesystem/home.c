#include "snapshot.h"
#include <string.h>
#include <yuti/home.h>
#include <yuti/ide.h>
#include <yuti/log.h>

/* Two independent slots. The header sector is the commit record. */
#define SLOT_SECTORS (IDE_SECTORS / 2)
#define SECTOR IDE_SECTOR_SIZE
#define ROUND_UP(n) (((n) + SECTOR - 1) / SECTOR * SECTOR)
_Static_assert(ROUND_UP(SNAPSHOT_MAX) <= (SLOT_SECTORS - 1) * SECTOR, "Home slot too small");

static const uint8_t magic[8] = "YUTIHOME";
enum { VERSION = 8, GENERATION = 12, LENGTH = 16, BODY_CRC = 20, HEADER_CRC = SECTOR - 4 };
static uint8_t body[ROUND_UP(SNAPSHOT_MAX)];
static enum home_state state;
static uint32_t generation;

enum home_state home_state(void) { return state; }
uint32_t home_generation(void) { return generation; }

bool home_writable(void)
{
    return generation < UINT32_MAX &&
           (state == HOME_BLANK || state == HOME_RESTORED ||
            state == HOME_RECOVERED || state == HOME_SAVED);
}

const char *home_message(void)
{
    static const char *const messages[] = {
        [HOME_RAM] = "RAM only. Files disappear on reboot.",
        [HOME_REJECTED] = "Wrong disk. Using RAM only.",
        [HOME_DAMAGED] = "No valid snapshot. Disk locked.",
        [HOME_IO_ERROR] = "Disk error. Snapshot unconfirmed.",
        [HOME_BLANK] = "Ready for the first Home snapshot.",
        [HOME_RESTORED] = "Restored Home from disk.",
        [HOME_RECOVERED] = "Recovered Home from one valid copy.",
        [HOME_SAVED] = "Home snapshot saved.",
        [HOME_INCOMPATIBLE] = "Incompatible disk. Writes disabled."
    };
    if (generation == UINT32_MAX)
        return "Snapshot limit reached. Disk locked.";
    return messages[state];
}

static void report(enum home_state next)
{
    static const char *const labels[] = {
        "RAM only", "rejected", "damaged", "I/O error", "blank", "restored", "recovered", "saved",
        "incompatible"
    };
    state = next;
    klog(home_writable() || state == HOME_RAM ? "INFO" : "WARN",
         "Home: %s (generation %u)", labels[next], generation);
}

static uint32_t crc32(const uint8_t *bytes, size_t n)
{
    uint32_t crc = UINT32_MAX;
    while (n--) {
        crc ^= *bytes++;
        for (int i = 0; i < 8; ++i)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    return ~crc;
}

static uint32_t get32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(value >> (8*i));
}

static bool empty(const uint8_t *sector)
{
    for (size_t i = 0; i < SECTOR; ++i)
        if (sector[i])
            return false;
    return true;
}

/* Never infer "blank" from two missing headers. Foreign data or a failed
 * first save must be preserved for inspection outside the guest. */
static enum home_state check_blank(void)
{
    uint8_t sector[SECTOR];
    for (uint32_t i = 1; i < IDE_SECTORS; ++i) {
        if (!ide_read(i, sector))
            return HOME_IO_ERROR;
        if (!empty(sector))
            return HOME_DAMAGED;
    }
    return HOME_BLANK;
}

static uint32_t sequence(const uint8_t *h, unsigned slot)
{
    uint32_t seq = get32(h + GENERATION);
    uint32_t len = get32(h + LENGTH);
    if (!seq || (seq-1) % 2 != slot || !len || len > SNAPSHOT_MAX)
        return 0;
    return seq;
}

static enum home_state mount(void)
{
    switch (ide_probe()) {
    case IDE_ABSENT: return HOME_RAM;
    case IDE_REJECTED: return HOME_REJECTED;
    case IDE_ERROR: return HOME_IO_ERROR;
    case IDE_READY: break;
    }

    uint8_t headers[2][SECTOR];
    if (!ide_read(0, headers[0]) || !ide_read(SLOT_SECTORS, headers[1]))
        return HOME_IO_ERROR;
    if (empty(headers[0]) && empty(headers[1]))
        return check_blank();

    /* Don't let an older build replace an intact snapshot it cannot read. */
    uint32_t seq[2] = {0};
    for (unsigned slot = 0; slot < 2; ++slot) {
        const uint8_t *h = headers[slot];
        if (memcmp(h, magic, sizeof magic) || crc32(h, HEADER_CRC) != get32(h + HEADER_CRC))
            continue;
        if (get32(h + VERSION) != 1)
            return HOME_INCOMPATIBLE;
        seq[slot] = sequence(h, slot);
    }
    /* The newest valid header is only a starting point. If its body is
     * corrupt, the other slot may still hold a complete older snapshot. */
    unsigned first = seq[1] > seq[0];
    for (unsigned i = 0; i < 2; ++i) {
        unsigned slot = first ^ i;
        if (!seq[slot])
            continue;
        const uint8_t *h = headers[slot];
        uint32_t len = get32(h + LENGTH);
        for (uint32_t offset = 0; offset < len; offset += SECTOR)
            if (!ide_read(slot * SLOT_SECTORS + 1 + offset / SECTOR, body + offset))
                return HOME_IO_ERROR;
        if (crc32(body, len) != get32(h + BODY_CRC))
            continue;
        if (body[0] > FS_MAX_ENTRIES - fs_count())
            return HOME_INCOMPATIBLE;
        if (!snapshot_restore(body, len))
            continue;
        generation = seq[slot];
        fs_home_mark_clean();
        bool other_bad = !seq[!slot] && (generation > 1 || !empty(headers[!slot]));
        return i || other_bad ? HOME_RECOVERED : HOME_RESTORED;
    }
    return HOME_DAMAGED;
}

void home_init(void)
{
    generation = 0;
    report(mount());
}

/* Leave the current slot untouched. Order invalidation, data and commit
 * through separate flushes. A failure at any stage locks further writes
 * until the next boot, where the disk can be examined afresh. */
static bool commit(uint32_t len)
{
    const uint32_t base = (generation % 2) * SLOT_SECTORS;
    uint8_t h[SECTOR] = {0}, check[SECTOR];
    memcpy(h, magic, sizeof magic);
    put32(h + VERSION, 1);
    if (!ide_write(base, h) || !ide_flush())
        return false;

    memset(body + len, 0, ROUND_UP(len) - len);
    for (uint32_t offset = 0; offset < len; offset += SECTOR)
        if (!ide_write(base + 1 + offset / SECTOR, body + offset))
            return false;
    if (!ide_flush())
        return false;

    put32(h + GENERATION, generation + 1);
    put32(h + LENGTH, len);
    put32(h + BODY_CRC, crc32(body, len));
    put32(h + HEADER_CRC, crc32(h, HEADER_CRC));
    if (!ide_write(base, h) || !ide_flush() ||
        !ide_read(base, check) || memcmp(h, check, SECTOR))
        return false;
    for (uint32_t offset = 0; offset < len; offset += SECTOR)
        if (!ide_read(base + 1 + offset / SECTOR, check) ||
            memcmp(check, body + offset, SECTOR))
            return false;
    return true;
}

bool home_save(void)
{
    if (!home_writable())
        return false;
    size_t len = snapshot_encode(body);
    if (!len || !commit(len)) {
        report(HOME_IO_ERROR);
        return false;
    }
    ++generation;
    fs_home_mark_clean();
    report(HOME_SAVED);
    return true;
}
