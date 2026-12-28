#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <yuti/elf.h>
#include <yuti/memory.h>
#include <yuti/paging.h>

/* A sectionless file built by field offset, independent of the parser's
 * struct layouts. The file starts one byte past an aligned address. */
enum { TEXT_SIZE = 8, FILE_SIZE = PAGE_SIZE + TEXT_SIZE };
static _Alignas(8) uint8_t storage[1 + 2*PAGE_SIZE + 1];
static uint8_t *const file = storage + 1;

static void put(unsigned offset, uint64_t value, unsigned width) {
    while (width--) {
        file[offset++] = (uint8_t)value;
        value >>= 8;
    }
}

static void fixture(void) {
    memset(storage, 0, sizeof storage);
    memcpy(file, "\177ELF\2\1\1", 7);
    put(16, 2, 2);
    put(18, 62, 2);
    put(20, 1, 4);
    put(24, VM_PROBE_CODE + 3, 8);
    put(32, 64, 8);
    put(52, 64, 2);
    put(54, 56, 2);
    put(56, 1, 2);
    put(64, 1, 4);
    put(68, 5, 4);
    put(72, PAGE_SIZE, 8);
    put(80, VM_PROBE_CODE, 8);
    put(88, VM_PROBE_CODE, 8);
    put(96, TEXT_SIZE, 8);
    put(104, TEXT_SIZE, 8);
    put(112, PAGE_SIZE, 8);
    memset(file + PAGE_SIZE, 0x90, TEXT_SIZE);
}

static void reject(const void *data, size_t size) {
    struct elf_image out = {file, 1, 1};
    assert(!elf_load(data, size, &out));
    assert(!out.text && !out.length && !out.entry);
}

/* Feed the loader exactly the stripped blob linked into this kernel. The
 * synthetic fixtures below separately check malformed inputs and bounds. */
extern const uint8_t _binary_hello_elf_start[], _binary_hello_elf_end[];
extern const uint8_t _binary_wc_elf_start[], _binary_wc_elf_end[];
extern const uint8_t _binary_duet_elf_start[], _binary_duet_elf_end[];

extern const uint8_t _binary_fold_elf_start[], _binary_fold_elf_end[];
extern const uint8_t _binary_letters_elf_start[], _binary_letters_elf_end[];

static void bundled(const uint8_t *start, const uint8_t *end) {
    size_t size = (uintptr_t)end - (uintptr_t)start;
    struct elf_image image;
    assert(elf_load(start, size, &image));
    assert(image.entry == VM_PROBE_CODE);
    assert(image.length && image.length <= PAGE_SIZE);
    size_t offset = (uintptr_t)image.text - (uintptr_t)start;
    assert(offset < size && image.length <= size - offset);
    reject(start, offset + image.length - 1);
}

int main(void) {
    bundled(_binary_hello_elf_start, _binary_hello_elf_end);
    bundled(_binary_wc_elf_start, _binary_wc_elf_end);
    bundled(_binary_duet_elf_start, _binary_duet_elf_end);
    bundled(_binary_fold_elf_start, _binary_fold_elf_end);
    bundled(_binary_letters_elf_start, _binary_letters_elf_end);
    puts("PASS five linked ELF entries, segments and truncated payloads");
    struct elf_image out;
    fixture();
    assert(!elf_load(file, FILE_SIZE, NULL));
    reject(NULL, FILE_SIZE);
    for (size_t n = 0; n < FILE_SIZE; n++) reject(file, n);
    assert(elf_load(file, FILE_SIZE, &out));
    assert(out.text == file + PAGE_SIZE && out.length == TEXT_SIZE);
    assert(out.entry == VM_PROBE_CODE + 3 && out.text[3] == 0x90);

    /* Test each rejection against an otherwise valid image. */
    static const struct { unsigned offset, width; uint64_t value; } bad[] = {
        {0,1,0}, {4,1,1}, {5,1,2}, {6,1,0}, {7,1,3}, {8,1,1},
        {16,2,3}, {18,2,3}, {20,4,2}, {48,4,1}, {52,2,63},
        {32,8,0}, {32,8,UINT64_MAX}, {54,2,55}, {56,2,0}, {56,2,2},
        {64,4,2}, {64,4,3}, {68,4,4}, {68,4,7}, {68,4,0x80000005},
        {72,8,0}, {72,8,PAGE_SIZE-1}, {72,8,2*PAGE_SIZE},
        {72,8,UINT64_MAX-PAGE_SIZE+1}, {80,8,VM_PROBE_CODE+PAGE_SIZE},
        {88,8,VM_PROBE_CODE+1}, {96,8,0}, {96,8,UINT64_MAX},
        {104,8,TEXT_SIZE+1}, {112,8,0}, {112,8,16},
        {24,8,VM_PROBE_CODE-1}, {24,8,VM_PROBE_CODE+TEXT_SIZE}, {24,8,UINT64_MAX}
    };
    for (size_t i = 0; i < sizeof bad/sizeof *bad; i++) {
        fixture();
        put(bad[i].offset, bad[i].value, bad[i].width);
        reject(file, FILE_SIZE);
    }

    fixture();
    put(96, 0, 8);
    put(104, 0, 8);
    reject(file, FILE_SIZE);
    put(96, PAGE_SIZE, 8);
    put(104, PAGE_SIZE, 8);
    put(24, VM_PROBE_CODE + PAGE_SIZE - 1, 8);
    assert(elf_load(file, 2*PAGE_SIZE, &out));
    assert(out.length == PAGE_SIZE && out.entry == VM_PROBE_CODE + PAGE_SIZE - 1);
    put(96, PAGE_SIZE+1, 8);
    put(104, PAGE_SIZE+1, 8);
    reject(file, 2*PAGE_SIZE+1);
    puts("PASS ELF64 unaligned input, RX profile, size, offsets and entry bounds");
    return 0;
}
