/* Additional boot check in pipe-check.iso only. Use the production launcher
 * and two existing payloads, without adding a test command to Terminal. */
#define program_self_test normal_program_self_test
#include "arch/x86_64/program.c"
#undef program_self_test

void program_self_test(void) {
    normal_program_self_test();
    /* Duet keeps the read end open for four slices without consuming
     * anything. The real fold program must block on byte 65, then see the
     * closed endpoint, report failure and leave its peer's output intact. */
    char input[PIPE_BYTES+1];
    memset(input,'Q',sizeof input);
    struct launch jobs[2] = {
        {.input=input,.length=sizeof input}, {.input="B",.length=1}
    };
    size_t size = (uintptr_t)_binary_fold_elf_end - (uintptr_t)_binary_fold_elf_start;
    if (!elf_load(_binary_fold_elf_start,size,&jobs[0].image)) panic("test fold image");
    size = (uintptr_t)_binary_duet_elf_end - (uintptr_t)_binary_duet_elf_start;
    if (!elf_load(_binary_duet_elf_start,size,&jobs[1].image)) panic("test duet image");

    struct outcome reports[2];
    struct metrics stats;
    size_t before = memory_stats().free_pages;
    if (!run(jobs,2,TICKS_PER_SECOND,reports,&stats,true) || stats.waits != 1 ||
        reports[0].result != FAULT || reports[1].result != EXITED ||
        strcmp(reports[1].output,"B") || memory_stats().free_pages != before)
        panic("blocked producer did not recover from early reader exit");

    /* A subsequent launch must see neither queued Qs nor a stale close. */
    if (strcmp(user_letters("aZz",3),"3 letters, 2 distinct, top z (2)") ||
        memory_stats().free_pages != before || !memory_check())
        panic("pipe reuse after reader exit failed");
    klog("INFO","early reader exit released blocked sender, fresh pipe and frames checked");
}
