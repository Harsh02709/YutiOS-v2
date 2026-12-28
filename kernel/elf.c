#include <string.h>
#include <yuti/elf.h>
#include <yuti/memory.h>
#include <yuti/paging.h>

/* ELF64 for the native little-endian x86-64 target. Only the program
 * header describes the load. Section and symbol tables are never read. */
struct file_header {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};

struct program_header {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
};

_Static_assert(sizeof(struct file_header) == 64, "ELF64 file header");
_Static_assert(sizeof(struct program_header) == 56, "ELF64 program header");
_Static_assert(VM_PROBE_CODE % PAGE_SIZE == 0, "aligned user text");

enum { ET_EXEC = 2, EM_X86_64 = 62, PT_LOAD = 1, PF_X = 1, PF_R = 4 };

bool elf_load(const void *file, size_t size, struct elf_image *image) {
    /* ELF64, little endian, current version, System V ABI. */
    static const uint8_t ident[16] = {0x7f, 'E', 'L', 'F', 2, 1, 1};
    if (!image) return false;
    *image = (struct elf_image){0};

    struct file_header h;
    struct program_header p;
    const uint8_t *bytes = file;
    if (!bytes || size < sizeof h + sizeof p) return false;
    /* The embedded blob need not have natural alignment. */
    memcpy(&h, bytes, sizeof h);
    if (memcmp(h.ident, ident, sizeof ident) || h.type != ET_EXEC ||
        h.machine != EM_X86_64 || h.version != 1 || h.flags ||
        h.ehsize != sizeof h || h.phoff != sizeof h ||
        h.phentsize != sizeof p || h.phnum != 1)
        return false;

    /* Exactly one RX segment excludes interpreters, dynamic loading and
     * extra writable data. The page begins after the two headers. */
    memcpy(&p, bytes + h.phoff, sizeof p);
    if (p.type != PT_LOAD || p.flags != (PF_R | PF_X) ||
        p.vaddr != VM_PROBE_CODE || p.paddr != p.vaddr ||
        p.align != PAGE_SIZE || p.offset < sizeof h + sizeof p ||
        p.offset % PAGE_SIZE || p.offset > size ||
        !p.filesz || p.filesz > PAGE_SIZE || p.filesz != p.memsz ||
        p.filesz > size - p.offset ||
        h.entry < p.vaddr || h.entry - p.vaddr >= p.filesz)
        return false;

    /* This view still points into the embedded file. vm_probe_create
     * copies the validated segment into a private page for each launch. */
    *image = (struct elf_image){bytes + p.offset, p.filesz, h.entry};
    return true;
}
