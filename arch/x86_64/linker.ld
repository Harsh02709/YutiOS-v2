OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)
/* boot/limine.conf selects this ELF. Each PT_LOAD asks the loader for a
 * separate mapping. Flags combine read (4), write (2) and execute (1). */
PHDRS {
    requests PT_LOAD FLAGS(6);
    text PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
}
SECTIONS {
    . = 0xffffffff80000000;
    /* The loader scans between the two markers and fills in the response
     * pointers that kernel/main.c uses to locate RAM and the framebuffer. */
    .limine_requests : {
        KEEP(*(.requests_start))
        KEEP(*(.requests))
        KEEP(*(.requests_end))
    } :requests
    .text ALIGN(4096) : { *(.text .text.*) } :text
    .rodata ALIGN(4096) : { *(.rodata .rodata.*) } :rodata
    .data ALIGN(4096) : { *(.data .data.*) } :data
    .bss ALIGN(4096) : { *(.bss .bss.*) *(COMMON) } :data
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment) }
}
