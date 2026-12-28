#ifndef YUTI_IDE_H
#define YUTI_IDE_H

#include <stdbool.h>
#include <stdint.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* The dedicated 2 MiB image uses sector numbers. Byte offsets in the
 * snapshot codec must be converted before reaching this interface. */
#define IDE_SECTORS 4096u
#define IDE_SECTOR_SIZE 512u

enum ide_status { IDE_ABSENT, IDE_REJECTED, IDE_ERROR, IDE_READY };

/* QEMU PC primary master only. Probe once after platform_init. Call on
 * the main thread with interrupts enabled. I/O errors disable the disk. */
enum ide_status ide_probe(void);
bool ide_read(uint32_t lba, void *sector);
bool ide_write(uint32_t lba, const void *sector);
bool ide_flush(void);
YUTI_END_DECLS

#endif
