OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)
/* One read/execute segment holds code and constants. The loader
 * supplies a separate writable stack for local state. */
PHDRS { text PT_LOAD FLAGS(5); }
SECTIONS {
    . = 0x400000;
    .text : { *(.text.start) *(.text .text.*) *(.rodata .rodata.*) } :text
    .writable : { *(.data .data.*) *(.bss .bss.*) *(COMMON) } :text
    ASSERT(SIZEOF(.writable) == 0, "user image cannot contain writable globals")
    ASSERT(SIZEOF(.text) <= 4096, "user image must fit one page")
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment) }
}
