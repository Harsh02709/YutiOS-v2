# From power-on to a searchable note

```text
SeaBIOS or OVMF -> Limine -> _start -> kernel_main
                                  |-> COM1 diagnostics
                                  |-> memory map / HHDM -> frames -> heap
                                  |-> RGB framebuffer -> splash -> cached wallpaper
                                  |-> GDT / TSS / IDT -> PIC -> PIT and PS/2
                                  '-> desktop loop
                                        |-> focus, capture, input events
                                        |-> native apps -> RAM files -> prefix index
                                        '-> clipped backbuffer -> display
```

The linker places the kernel at 0xffffffff80000000. It keeps the writable
Limine requests, executable code, read-only constants and writable state
in separate page-aligned segments. Limine enters long mode and provides
the initial page tables. The assembly entry switches to a private 128 KiB
stack. C uses the SysV ABI with no red zone, vector state or host runtime.

Only Limine usable intervals reach the frame allocator. Descriptors live
inside each interval. Page zero, partial pages and metadata are excluded.
The higher-half direct map (HHDM) gives the CPU an address for each physical
frame. The heap obtains contiguous runs, splits blocks, coalesces neighbors
and returns fully free runs. The desktop owns its pixel buffers for the boot.

PS/2 interrupts enqueue keyboard and mouse events. A PIT interrupt can
switch between bundled tasks when it interrupts ring 3. The desktop loop
drains events, routes text to the focused app and captures a pointer drag
until release.
Apps share privilege and the filesystem. One window per app is tracked in
a fixed table. A compact z-order list contains only visible windows. A close
can be vetoed, for example by a dirty Notes document. The idle path checks
the input queue with interrupts masked before STI and HLT.

Alt+Tab copies the visible stack in front-to-back order, then appends
minimized apps in dock order. Cycling changes only the highlighted tile.
Releasing Alt, pressing Enter or clicking a tile uses the normal launch
path to focus or restore the selection. Esc leaves the stack unchanged.

The compositor draws in RGB into kernel RAM, clips app painting to its
content rectangle and copies rows using the bootloader pitch. The native
renderer reads coverage masks generated from DejaVu and vector dock symbols.
The renderer samples the original sketch when building the wallpaper
cache at boot and on each change of finish. All three styles reuse the
same allocation. Settings draws clipped previews from the source pixels.
Storage, input, display and power behavior is targeted to the QEMU PC configuration.

## Guarded kernel mappings

After frame initialization the kernel checks four-level paging and EFER.NXE.
It attaches one supervisor-only subtree to an unused PML4 entry in Limine's
active address space. A permanent 66-frame run holds the PDPT, directory and
64 leaf tables. The first 128 MiB at 0xffffc00000000000 is available to
vm_alloc. Each run maps zeroed, independently allocated frames as writable,
non-executable kernel data. Unmapped pages flank the rounded run. Adjacent
allocations may share a guard. A software bit identifies valid run starts.

vm_free removes translations and invalidates each TLB entry before releasing
the underlying frame. The single-CPU desktop calls these functions outside
interrupt handlers. The direct map still aliases physical memory. This
protects access through the new addresses and leaves the existing kernel
trust model in place. Pixel buffers now use this arena, so their memory
counts toward physical usage and no longer appears in the heap counters.

## Home storage

After IRQ setup the desktop initializes RAM files and probes the optional
QEMU ATA device. Loading and saving run on the same thread as the apps.
Settings reads `Yuti.prefs` through the RAM API after Home initialization.
It checks the complete versioned text record in a temporary structure
before applying any field. See [Home snapshots](STORAGE.md) for the
preset workflow, disk format, commit ordering and recovery rules.

## Application services

The guest text clipboard holds one bounded selection. Notes accepts
multiline text. Terminal and Search check capacity and reject control
characters before changing a line. Clipboard contents are separate from
the filesystem and have no host bridge. Files uses a separate path buffer.

The Task Manager view queries the window table on each event and reads
the same physical allocator counters as System. It calls the normal
launch and close paths. A close veto brings the app forward for the user
to decide. No per-process scheduling or resource accounting exists yet.

The desktop samples display transfers and PS/2 keyboard and mouse IRQ
counts even while System is closed. It divides each change by elapsed
PIT time, waiting at least one second between samples. System's Activity
view plots the last 60 rates and each metric's peak over that history.
The renderer counts nonempty clipped rectangles and their pixel areas.
Several transfers can contribute to a single repaint.

The QEMU PC power path checks the PIIX4 function at PCI 00:01.3 and reads
the firmware-configured power I/O base. The PM1 control register is four
bytes above that base. Shutdown tests require the emulator process to exit.

## Cooperative kernel workers

The boot CPU becomes worker 1 (Desktop) after the PIT starts. Two short-lived
probe workers verify the ABI and reclaim their stacks. The Clock worker
waits for the earlier of the next one-second CMOS sample and a countdown
deadline. Timer controls can wake it early by setting a notification bit.
The desktop yields before handling input. It consumes the worker's cached
time and one-shot expiry flag and owns all painting and notifications.

The fixed eight-slot table in kernel/scheduler/workers.c holds scheduling
state. Advancing to the next ready slot takes at most eight checks. Sleep
uses unsigned elapsed ticks so a single counter wrap during a wait is safe.
Notifications target live worker IDs. Sending ORs the requested bits into
a pending mask. A matching waiter becomes ready without switching in the
sender. On resumption only requested bits are consumed. A zero return
means the deadline passed. Repeated signals coalesce. The desktop and
interrupt handlers never wait. Returning from a worker marks it finished. The next stack frees its guarded
32 KiB mapping. The permanent desktop stays runnable and uses HLT to wait
for interrupts. A blocking foreground handler delays other workers until
the next yield. Timer preemption applies only to ring 3 tasks.

The NASM switch saves RBP, RBX and R12 through R15 on the outgoing stack.
Saving RSP therefore captures both those six registers and the return
address. A new zeroed stack ends with the same seven-word frame. Its first
return reaches worker_entry, which calls C with the SysV alignment. The
kernel uses integer registers only. IRQ entry preserves the interrupted
context independently. Kernel workers can yield only outside interrupt
handlers with interrupts enabled. All workers share CR3, kernel privilege
and memory.

## Compositing and damage

The compositor walks the stack front to back to determine which parts
of the dirty rectangle need a backdrop. Each window covers its full
width from ten rows below its title through the bottom of the client.
The rounded corners above that band and all shadows stay transparent.
Subtracting a rectangle produces up to four disjoint strips. If splitting
would exceed 32 fragments, the compositor keeps the larger rectangle.
This can add work but cannot leave a hole.

The second pass copies exposed wallpaper and draws windows back to front,
once per visible bounding box. The ten shadow passes omit the opaque
interior. A fully hidden client may receive no DRAW. Apps must validate
borrowed file references on input and must never depend on DRAW to save
state. Clock and System refresh live data. Quiet seconds need only a bar
refresh on a static desktop. The pointer path invalidates the focused
window for hover state and both cursor footprints. Popups, live statistics
and drag operations use conservative full repaints.

## Paint documents

Each image is 80 by 48 palette indices. The undo ring retains sixteen
states and a separate pending image lets a line or rectangle preview
change without extending history. Scanlines are rendered in runs of equal
color. A bounded queue marks cells on insertion during four-way fill.
The 4,038-byte XPM2 profile includes eleven fixed symbols and colors.
The parser validates the whole profile before Files or Search routes to
Paint. Other text goes to Notes. Home stores drawings as ordinary files
in the existing snapshot format.

## User privilege and the boot check

After a live PIT tick, the boot CPU runs six entry points from a trusted
embedded assembly program. Each receives its own four-level root. Four
new table frames connect just two lower-half pages. The first, at
0x400000, contains read-only executable code. The second ends at 0x404000
and holds the non-executable user stack. All neighboring pages are absent.
Shared upper entries have the user bit cleared. Mapping ownership lives
outside the tables so teardown never walks shared structures.

The kernel saves its continuation, switches CR3 and uses IRETQ to enter
ring 3 with interrupts enabled and IOPL zero. Only interrupt gate 0x80
is user callable. Hardware uses the guarded supervisor stack in TSS.RSP0.
The check reads ticks, verifies rejection of an unknown call, reports
a computed exit argument and returns to the original kernel stack.
Subsequent trials check the vector, faulting instruction, error bits
and page fault address for a write to code, stack execution, a guard
access, a kernel read and a privileged HLT. Unexpected exceptions
still reach the normal panic handler.

Each exit restores the kernel CR3 before the six private frames are
cleared and freed. The entry stack is released after the last trial.
The boot check requires the starting free-frame count and a consistent
allocator before starting the scheduler. The desktop apps still run at
kernel privilege.

## Bundled user programs

The build links hello, wc, duet, fold and letters separately at
0x400000. All use [runtime.h](../user/runtime.h). The
linker rejects writable globals and text larger than a page. Objcopy
strips debug sections before embedding the resulting ELF as read-only
kernel data. Keep the original ELF alongside the kernel for debugging.

Terminal accepts `run hello`, `run duet`, `wc path` and `letters path`. The [loader](../kernel/elf.c) copies fixed
size ELF64 headers into aligned variables. It accepts one file-backed
read/execute segment at the designated address and an entry within it.
It checks the offset before subtracting from the file size. Section
headers play no role. Validation takes constant time for this profile.

The [launcher](../arch/x86_64/program.c) creates a fresh private mapping
and guarded supervisor stack and enters ring 3 synchronously. The hello program
reads CS and the PIT ticks, converts the tick count to decimal and sends
one printable character per call. Each ordinary task has a budget of 100 user-mode PIT interrupts.
The desktop resumes after a clean exit, handled user fault or timeout.
Teardown restores the kernel root and checks allocator consistency and
the original free-page count. Boot also exercises fault and timeout
recovery with two fixed instruction sequences.

For `wc`, Terminal resolves one regular file. The launcher copies up
to 4,095 bytes into a kernel buffer. The user program reads one byte
per scalar call until UINT64_MAX. It counts LF, ASCII whitespace
transitions into words and total bytes. Indices are checked at 64-bit
width before any subscript. A bad path never starts a program. The
program cannot follow a path or modify a file. This costs one privilege
transition per byte, an intentional trade-off for the bounded input.

## Preemption and blocking pipes

The launcher can allocate two independent lower-half mappings before
the first dispatch. Both share one supervisor-only entry stack. The
timer path acknowledges IRQ0 before replacing an interrupted user
frame. The scheduler saves registers and the IRET frame, loads the
next runnable task's frame and switches CR3. It never preempts kernel
workers. A task budget counts its own timer interrupts, so it cannot
serve as a wall-clock limit for a pair. Duet verifies that two copies
retain different stack data at the same virtual addresses.

The letters command launches [fold](../user/fold.c) with one snapshot
and [letters](../user/letters.c) with no file access. The producer sends
lowercase ASCII letters through a launch-local 64-byte FIFO. The
consumer counts occurrences and breaks ties alphabetically. An empty
read or full write saves a waiting frame. After the other endpoint makes
progress the kernel completes the pending call in that frame's RAX.
There is one reader and one writer, so they cannot both be waiting.
Exit, timeout and handled faults also wake the peer. A waiting reader
receives EOF. A pending send to a closed reader fails. The kernel
wipes the buffer, private frames and saved state during teardown.

Notes runs wc and the pair only when the user requests statistics.
It copies their results once and draws from those copies. A nonempty
selection restricts the snapshot. All graphical apps still run at
ring 0 and wait synchronously during user execution.

## Limits

- The default guest uses 1280×720. An exact 1366×768 mode depends on
  firmware. SeaBIOS selected 1024×768 in testing. With OVMF the framebuffer
  reported 1366 pixels but the QEMU capture measured 1360. On narrow screens
  two snapped windows at minimum width can overlap.
- Home snapshots use synchronous writes. Input may queue during a save.
  A failed first save may leave no previous version to recover.
- Text files hold up to 4,095 bytes. Paint uses 4,038 bytes for its
  80×48, eleven-color XPM2 format. The clipboard stays inside the VM.
- Native apps share one event loop. A blocked app can stall the desktop.
  Task Manager requests a normal close and cannot terminate a blocked app.
