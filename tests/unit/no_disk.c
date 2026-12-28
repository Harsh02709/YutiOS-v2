/* Link application tests against the default offline configuration. */
#include <assert.h>
#include <yuti/ide.h>
#include <yuti/log.h>

enum ide_status ide_probe(void) { return IDE_ABSENT; }
bool ide_read(uint32_t lba, void *sector) { (void)lba; (void)sector; assert(false); }
bool ide_write(uint32_t lba, const void *sector) { (void)lba; (void)sector; assert(false); }
bool ide_flush(void) { assert(false); }
void klog(const char *level, const char *fmt, ...) { (void)level; (void)fmt; }
