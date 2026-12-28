#include <yuti/ide.h>
#include <yuti/platform.h>
#include "../../arch/x86_64/io.h"

/* Legacy primary channel, polling PIO. No slave, DMA, hotplug or IRQs. */
enum {
    DATA = 0x1f0, COUNT = 0x1f2, LOW = 0x1f3, MID = 0x1f4, HIGH = 0x1f5,
    DEVICE = 0x1f6, COMMAND = 0x1f7, CONTROL = 0x3f6, ALT_STATUS = CONTROL,
    NO_IRQ = 2, MASTER = 0xa0, LBA = 0x40,
    ERR = 1, DRQ = 8, FAULT = 0x20, READY = 0x40, BUSY = 0x80,
    IDENTIFY = 0xec, READ = 0x20, WRITE = 0x30, FLUSH = 0xe7
};

static bool enabled;

static void settle(void)
{
    /* Give ATA time to change status after selection or command issue. */
    for (int i = 0; i < 4; ++i)
        (void)in8(ALT_STATUS);
}

/* The data phase needs DRQ set. Completion needs it clear. A failed
 * handshake disables further transfers so the next request cannot
 * accidentally finish an earlier command. */
static bool wait_status(bool data)
{
    uint64_t start = ticks();
    for (unsigned i = 0; i < 2000000 && ticks() - start < 2 * TICKS_PER_SECOND; ++i) {
        uint8_t status = in8(ALT_STATUS);
        if (!status || status == 0xff)
            break;
        if (!(status & BUSY)) {
            if (status & (ERR | FAULT))
                break;
            if ((status & READY) && ((status & DRQ) != 0) == data)
                return true;
        }
        __asm__ volatile("pause");
    }
    enabled = false;
    return false;
}

static void read_words(void *sector)
{
    unsigned words = IDE_SECTOR_SIZE / 2;
    __asm__ volatile("rep insw" : "+D"(sector), "+c"(words) : "d"((uint16_t)DATA) : "memory");
}

/* ATA strings are space padded, high byte first within each word. */
static bool matches(const uint16_t *field, unsigned bytes, const char *expected)
{
    for (unsigned i = 0; i < bytes; ++i) {
        uint8_t byte = field[i / 2] >> (i % 2 ? 0 : 8);
        if (byte != (*expected ? *expected++ : ' '))
            return false;
    }
    return !*expected;
}

/* scripts/home.py attaches a dedicated 2 MiB snapshot drive. Leave
 * sector I/O disabled until IDENTIFY matches its model, serial number
 * and capacity, even if another disk responds here. */
enum ide_status ide_probe(void)
{
    enabled = false;
    out8(CONTROL, NO_IRQ);
    out8(DEVICE, MASTER);
    settle();
    uint8_t status = in8(ALT_STATUS);
    if (!status || status == 0xff)
        return IDE_ABSENT;
    if (!wait_status(false))
        return IDE_ERROR;
    out8(COUNT, 0);
    out8(LOW, 0);
    out8(MID, 0);
    out8(HIGH, 0);
    out8(COMMAND, IDENTIFY);
    settle();
    if (!wait_status(true))
        return in8(MID) || in8(HIGH) ? IDE_REJECTED : IDE_ERROR;

    uint16_t id[IDE_SECTOR_SIZE / 2];
    read_words(id);
    if (!wait_status(false))
        return IDE_ERROR;

    /* Require ATA with 512-byte logical sectors. Check both sector counts
     * when the device also advertises 48-bit addressing. */
    if ((id[0] & 0x8000) || !(id[49] & (1u << 9)) ||
        !matches(id + 27, 40, "YUTI HOME") || !matches(id + 10, 20, "YUTI-HOME-0001") ||
        id[60] != IDE_SECTORS || id[61] ||
        ((id[83] & (1u << 10)) && (id[100] != IDE_SECTORS || id[101] || id[102] || id[103])) ||
        (id[106] & 0xd000) == 0x5000)
        return IDE_REJECTED;

    enabled = true;
    return IDE_READY;
}

static bool begin(uint32_t lba, uint8_t command)
{
    if (!enabled || lba >= IDE_SECTORS)
        return false;
    out8(DEVICE, MASTER | LBA);
    settle();
    if (!wait_status(false))
        return false;
    out8(COUNT, 1);
    out8(LOW, (uint8_t)lba);
    out8(MID, (uint8_t)(lba >> 8));
    out8(HIGH, 0);
    out8(COMMAND, command);
    settle();
    return wait_status(true);
}

bool ide_read(uint32_t lba, void *sector)
{
    if (!sector || !begin(lba, READ))
        return false;
    read_words(sector);
    return wait_status(false);
}

bool ide_write(uint32_t lba, const void *sector)
{
    if (!sector || !begin(lba, WRITE))
        return false;
    unsigned words = IDE_SECTOR_SIZE / 2;
    __asm__ volatile("rep outsw" : "+S"(sector), "+c"(words) : "d"((uint16_t)DATA) : "memory");
    settle();
    return wait_status(false);
}

/* filesystem/home.c flushes between invalidating the target slot,
 * writing the snapshot body and publishing its new header. A successful
 * sector write alone could leave those writes in the device cache. */
bool ide_flush(void)
{
    if (!enabled)
        return false;
    out8(COMMAND, FLUSH);
    settle();
    return wait_status(false);
}
