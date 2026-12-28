#ifndef YUTI_ELF_H
#define YUTI_ELF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct elf_image {
    const uint8_t *text;
    size_t length;
    uintptr_t entry;
};

/* Validate the trusted embedded executable and borrow its file-backed
 * bytes. No mapping or execution. Pass a separate output object, which
 * is cleared on error. Keep file bytes alive until copied into the VM. */
bool elf_load(const void *file, size_t size, struct elf_image *image);

#endif
