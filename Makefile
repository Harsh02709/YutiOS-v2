# Read the default build backwards from $(ISO). It needs the linked kernel
# $(ELF), whose inputs include the artwork and five separately linked programs.
# For a first check, "make test" runs host tests and one BIOS boot.
.DEFAULT_GOAL := all
MODE ?= debug
OUT := build/$(MODE)
ISO := $(OUT)/yuti.iso
ELF := $(OUT)/yuti.elf
LIMINE := .deps/limine
TOOLS := $(CURDIR)/.deps/tools/usr
ifneq ($(wildcard $(TOOLS)/bin),)
export PATH := $(TOOLS)/bin:$(PATH)
export LD_LIBRARY_PATH := $(TOOLS)/lib/x86_64-linux-gnu
export QEMU_MODULE_DIR := $(TOOLS)/lib/x86_64-linux-gnu/qemu
endif

KCC := $(CROSS)gcc
KLD := $(CROSS)ld
WARN := -Wall -Wextra -Werror
# Interrupts during kernel code can push a frame onto the current stack.
# Disable the red zone so GCC keeps live data above that frame.
KFLAGS := -std=c17 $(WARN) -Iinclude -I. -I$(LIMINE) -ffreestanding -m64 -mcmodel=kernel \
          -mno-red-zone -mgeneral-regs-only -fno-stack-protector -fno-pie -fno-pic \
          -fno-asynchronous-unwind-tables -fno-omit-frame-pointer -MMD -MP -g
ifeq ($(MODE),release)
KFLAGS += -O2
else ifeq ($(MODE),debug)
KFLAGS += -Og
else
$(error MODE must be release or debug)
endif
CSRC := $(wildcard kernel/*.c kernel/scheduler/*.c lib/*.c arch/x86_64/*.c memory/*.c drivers/*/*.c graphics/*.c desktop/*.c filesystem/*.c apps/*/*.c)
ASM := $(wildcard arch/x86_64/*.asm arch/x86_64/assembly/*.asm)
USER_APPS := hello wc duet fold letters
USER_OBJECTS := $(USER_APPS:%=$(OUT)/user/%.o)
USER_ELFS := $(USER_APPS:%=$(OUT)/%.elf)
USER_IMAGES := $(USER_APPS:%=$(OUT)/%-image.o)
OBJ := $(CSRC:%.c=$(OUT)/%.o) $(ASM:%.asm=$(OUT)/%.o) $(OUT)/assets.o $(USER_IMAGES)
QEMU = sh scripts/qemu.sh -cdrom $(ISO) -serial stdio

.PHONY: all setup kernel iso run debug clean test test-boot test-unit
all: iso
.PHONY: package record
record: iso
	@command -v ffmpeg >/dev/null || { echo "Recording requires FFmpeg with libx264"; exit 1; }
	python3 tests/record.py $(ISO)
package:
	python3 scripts/package.py
setup:
	python3 -c "from PIL import Image, ImageFont"
	@for t in git make cc $(KCC) $(KLD) nasm xorriso qemu-system-x86_64 python3; do command -v $$t || exit 1; done
	sh scripts/limine.sh
kernel: $(ELF)
iso: $(ISO)
run: iso
	$(QEMU)
run-home: iso
	python3 scripts/home.py $(ISO)
debug: iso
	$(QEMU) -S -gdb tcp:127.0.0.1:1234
$(LIMINE)/limine:
	sh scripts/limine.sh
$(OUT)/%.o: %.c | $(LIMINE)/limine
	@mkdir -p $(@D)
	$(KCC) $(KFLAGS) -c $< -o $@
$(OUT)/%.o: %.asm
	@mkdir -p $(@D)
	nasm -f elf64 -g -F dwarf -Werror $< -o $@
# Each embedded ELF has a single loadable segment that fits in one page.
$(USER_OBJECTS): $(OUT)/user/%.o: user/%.c user/runtime.h include/yuti/user.h
	@mkdir -p $(@D)
	$(KCC) $(filter-out -mcmodel=kernel,$(KFLAGS)) -mcmodel=small -c $< -o $@
$(USER_ELFS): $(OUT)/%.elf: $(OUT)/user/%.o user/linker.ld
	$(KLD) -static -z max-page-size=0x1000 --fatal-warnings -T user/linker.ld -o $@ $<
	@test -z "$$(nm -u $@)"
# Run ld in the image directory so the generated symbols depend only on
# the filename. The launcher refers to _binary_hello_elf_start, for example.
$(USER_IMAGES): $(OUT)/%-image.o: $(OUT)/%.elf Makefile
	@mkdir -p $(OUT)/image
	$(CROSS)objcopy --strip-debug $< $(OUT)/image/$*.elf
	cd $(OUT)/image && $(KLD) -r -b binary $*.elf -o ../$*-image.o
	$(CROSS)objcopy --rename-section .data=.rodata,alloc,load,readonly,data,contents $@
# Link the pre-rendered assets as bytes just like the programs. The first
# frame can then be drawn before any filesystem is available.
$(OUT)/assets.bin: scripts/assets.py assets/eclipse.png
	@mkdir -p $(@D)
	python3 scripts/assets.py $@
$(OUT)/assets.o: $(OUT)/assets.bin
	cd $(OUT) && $(KLD) -r -b binary assets.bin -o assets.o
	$(CROSS)objcopy --rename-section .data=.rodata,alloc,load,readonly,data,contents $@
# The early-close test substitutes one translation unit in its own kernel.
# Normal boot and packaging always use the original launcher.
PIPE_OBJ := $(filter-out $(OUT)/arch/x86_64/program.o,$(OBJ)) $(OUT)/tests/pipe_check.o
$(OUT)/pipe-check.elf: $(PIPE_OBJ) arch/x86_64/linker.ld
$(ELF): $(OBJ) arch/x86_64/linker.ld
$(ELF) $(OUT)/pipe-check.elf:
	$(KLD) -static -z max-page-size=0x1000 -z noexecstack --fatal-warnings -T arch/x86_64/linker.ld -o $@ $(filter %.o,$^)
	@test -z "$$(nm -u $@)"
ISO_INPUTS := $(ELF) boot/limine.conf scripts/iso.sh $(LIMINE)/limine
$(ISO): $(ISO_INPUTS)
	OBJCOPY=$(CROSS)objcopy sh scripts/iso.sh $(ELF) $@
RESOLUTIONS := 800x600 1024x768 1920x1080
TEST_ISOS := $(addprefix $(OUT)/yuti-,$(addsuffix .iso,$(RESOLUTIONS)))
$(TEST_ISOS): $(OUT)/yuti-%.iso: $(ISO_INPUTS)
	OBJCOPY=$(CROSS)objcopy sh scripts/iso.sh $(ELF) $@ $*
.PHONY: test-snap test-paint test-keyboard
test-keyboard: $(ISO) $(OUT)/yuti-800x600.iso
	python3 tests/keyboard.py $^
test-snap: $(ISO) $(OUT)/yuti-800x600.iso
	python3 tests/snap.py $^
test-paint: $(ISO) $(OUT)/yuti-800x600.iso
	python3 tests/paint.py $^
.PHONY: test-calculator
test-calculator: $(ISO) $(OUT)/yuti-800x600.iso
	python3 tests/calculator.py $^
.PHONY: test-clock
test-clock: $(ISO) $(OUT)/yuti-800x600.iso
	python3 tests/clock.py $^
.PHONY: test-resolutions
test-resolutions: $(TEST_ISOS)
	python3 tests/resolutions.py $^
.PHONY: test-uefi test-exceptions
.PHONY: test-integration test-graphics run-home test-storage test-clipboard test-search test-tasks
test-tasks: $(ISO) $(OUT)/yuti-800x600.iso
	python3 tests/tasks.py $^
test-search: iso
	python3 tests/search.py $(ISO)
test-clipboard: iso
	python3 tests/clipboard.py $(ISO)
test-storage: iso
	python3 tests/storage.py $(ISO)
test-integration: iso
	python3 tests/desktop.py $(ISO)
test-graphics: test-integration build/unit/graphics
	build/unit/graphics
OVMF ?= $(firstword $(wildcard $(TOOLS)/share/OVMF/OVMF_CODE_4M.fd /usr/share/OVMF/OVMF_CODE_4M.fd))
.PHONY: test-pipe
$(OUT)/pipe-check.iso: $(OUT)/pipe-check.elf boot/limine.conf scripts/iso.sh $(LIMINE)/limine
	OBJCOPY=$(CROSS)objcopy sh scripts/iso.sh $< $@
test-pipe: $(OUT)/pipe-check.iso
	test -f "$(OVMF)"
	python3 tests/pipe_check.py $< "$(OVMF)"
test-uefi: iso
	test -f "$(OVMF)"
	python3 tests/shutdown.py $(ISO) "$(OVMF)"
.PHONY: test-splash
test-splash: iso
	python3 tests/splash.py $(ISO)
.PHONY: test-privilege
test-privilege: iso
	python3 tests/privilege.py $(ISO)
test-exceptions: iso
	python3 tests/exception.py $(ISO)
# Keep QEMU runs serial even under parallel Make. Each test starts a fresh
# guest and some use the same default serial log.
.PHONY: verify
verify: iso test-unit
	@set -e; for suite in test-boot test-uefi test-splash test-privilege test-exceptions test-integration test-clipboard test-search test-tasks test-storage test-clock test-resolutions test-snap test-paint test-calculator test-keyboard test-pipe; do \
		$(MAKE) --no-print-directory $$suite; \
	done

test: test-unit test-boot
test-boot: iso
	python3 tests/boot.py $(ISO)
# Host tests link selected production files into ordinary executables.
# Headers trigger rebuilds too, so the shared rule below filters $^ to .c
# files before passing it to cc. A few suites also need assembly or assets.
RAMFS := filesystem/ramfs.c filesystem/search.c include/yuti/fs.h filesystem/index.h \
         lib/xpm.c include/yuti/xpm.h lib/format.c include/yuti/log.h
SNAPSHOT := $(RAMFS) filesystem/snapshot.c filesystem/snapshot.h
STORAGE := $(SNAPSHOT) filesystem/home.c include/yuti/home.h include/yuti/ide.h include/yuti/log.h
CLIPBOARD := desktop/clipboard.c include/yuti/clipboard.h
build/unit/clipboard: tests/unit/clipboard.c $(CLIPBOARD) include/yuti/fs.h include/yuti/terminal.h
build/unit/search: tests/unit/search.c $(SNAPSHOT)
build/unit/time: tests/unit/time.c apps/clock/time.c lib/format.c include/yuti/time.h include/yuti/platform.h include/yuti/log.h
build/unit/snap: tests/unit/snap.c desktop/snap.c desktop/snap.h desktop/shell.h include/yuti/ui.h include/yuti/platform.h
build/unit/paint: tests/unit/paint.c apps/paint/paint.c graphics/image.c apps/dialog.h $(RAMFS) include/yuti/ui.h include/yuti/graphics.h include/yuti/home.h include/yuti/log.h
# Mode-specific so switching back to debug cannot use the release user image.
$(OUT)/unit/elf: tests/unit/elf.c kernel/elf.c $(USER_IMAGES) include/yuti/elf.h include/yuti/memory.h include/yuti/paging.h
	@mkdir -p $(@D)
	cc -std=c17 $(WARN) -O2 -fno-builtin -Iinclude -Wl,-z,noexecstack $(filter %.c %.o,$^) -o $@
build/unit/motion: tests/unit/motion.c desktop/motion.h include/yuti/platform.h
build/unit/activity: tests/unit/activity.c desktop/activity.h include/yuti/platform.h
build/unit/preferences: tests/unit/preferences.c apps/system/preferences.c apps/system/preferences.h include/yuti/graphics.h $(SNAPSHOT)
build/unit/pipe: tests/unit/pipe.c kernel/pipe.c include/yuti/pipe.h
UNIT_SUITES := pipe preferences activity motion probe paint snap scheduler time search clipboard snapshot storage files graphics memory runtime input terminal calc
test-unit: $(OUT)/unit/elf $(addprefix build/unit/,$(UNIT_SUITES))
	python3 tests/test_qmp.py
	@set -e; for t in $^; do $$t; done
build/unit/snapshot: tests/unit/snapshot.c $(SNAPSHOT)
build/unit/storage: tests/unit/storage.c $(STORAGE)
# This host test includes paging.c so the test can supply simulated CR3s.
build/unit/probe: tests/unit/probe.c memory/allocator.c memory/paging.c include/yuti/paging.h include/yuti/memory.h include/yuti/log.h
	@mkdir -p $(@D)
	cc -std=c17 $(WARN) -O2 -fno-builtin -Iinclude tests/unit/probe.c memory/allocator.c -o $@
build/unit/scheduler: tests/unit/scheduler.c kernel/scheduler/workers.c $(OUT)/arch/x86_64/assembly/switch.o include/yuti/scheduler.h
	@mkdir -p $(@D)
	cc -std=c17 $(WARN) -O2 -fno-omit-frame-pointer -Iinclude $(filter %.c %.o,$^) -o $@
build/unit/input: tests/unit/input.c drivers/input/decode.c drivers/input/decode.h include/yuti/platform.h
build/unit/terminal: tests/unit/terminal.c $(STORAGE) tests/unit/no_disk.c apps/terminal/terminal.c include/yuti/terminal.h
build/unit/calc: tests/unit/calc.c apps/calculator/eval.c include/yuti/calc.h
build/unit/memory: tests/unit/memory.c memory/allocator.c include/yuti/memory.h
build/unit/runtime: tests/unit/runtime.c lib/format.c lib/string.c include/yuti/log.h include/string.h
build/unit/%:
	@mkdir -p $(@D)
	cc -std=c17 $(WARN) -O2 -fno-builtin -Iinclude -I. $(filter %.c,$^) -o $@
clean:
	rm -rf build
-include $(OBJ:.o=.d) $(USER_OBJECTS:.o=.d) $(OUT)/tests/pipe_check.d

build/unit/files: tests/unit/files.c $(CLIPBOARD) apps/explorer/explorer.c apps/notes/notes.c apps/paint/paint.c graphics/image.c apps/dialog.h include/yuti/user.h $(STORAGE) tests/unit/no_disk.c include/yuti/ui.h include/yuti/platform.h include/yuti/graphics.h
build/unit/graphics: tests/unit/graphics.c tests/unit/compositor.c desktop/compositor.c desktop/shell.h graphics/render.c graphics/splash.c memory/allocator.c $(OUT)/assets.o include/yuti/graphics.h include/yuti/ui.h include/yuti/memory.h include/yuti/paging.h | $(LIMINE)/limine
	@mkdir -p $(@D)
	cc -std=c17 $(WARN) -fno-builtin -Iinclude -I$(LIMINE) -O2 -Wl,-z,noexecstack $(filter %.c %.o,$^) -o $@
