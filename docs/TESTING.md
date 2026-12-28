# Reproduce tests from the root

| Command | Evidence |
|---|---|
| make test-unit | Host assertions on runtime, memory, input, files, editor, search, calculator, graphics and QMP startup |
| make test-boot | New offline SeaBIOS guest, serial markers through desktop, one entry and no panic |
| make test-uefi | Boot OVMF, run hello, wc, letters, duet and hello again, check output and frame recovery, then assert shutdown. Set OVMF to an OVMF_CODE_4M.fd path if needed |
| make test-splash | Pause at platform initialization to inspect the real splash title, version and amber seam, then continue boot |
| make test-exceptions | GDB on private QEMU sockets triggers guest faults and checks vector, error, instruction address and registers |
| make test-integration | QMP injects actual key and mouse events. Checks framebuffer text against glyphs, app events, reboot and clean shutdown |
| make test-storage | Throwaway images, refusal checks, GUI and terminal saves, snapshot CRCs, reboots, Search, recovery and corruption |
| make test-clipboard | Text transfer between four apps, input safety and clipboard reset |
| make test-search | Shell phrases, filter clicks and keys, result counts and opening in Notes |
| make test-tasks | Restore minimized Notes, cancel a close, close Terminal and switch to Overview |
| make test-graphics | Integration plus host pitch, mask, clipping and rendering checks |

`make -j4 verify` builds the ISO and host suites, then runs the guest
suites sequentially. `make test` runs host suites and BIOS boot. Use `MODE=release` to test optimized
code. Check the command exit status and current build directory. Run boot and
integration serially as both write serial.log. Frame captures use the default
1280x720 mode. The error tests intentionally panic separate guests and never
write faulting code to the ELF. Only disposable VMs are supported.

On shared hosts, run one verification mode at a time. A new boot has
45 seconds to reach kernel entry. The normal 15-second desktop wait
starts after that marker. For QMP `system_reset`, use `wait_reset()`.
For the guest reboot command, use `wait_reboot()`, which also requires
the guest's reset log entry. Both wait for the new kernel and desktop
and restore the relative mouse coordinates to the center. The first GDB
batch in the exception and privilege tests includes firmware startup,
so it has a combined 60-second limit.

The snapshot and storage host suites run under `make test-unit`. The first
checks bounded encoding and invalid records. The second injects failures
at each operation of a multi-sector save, including partial sector writes.
These simulate disk errors. The separate QEMU test alters disposable raw
files with the guest stopped. It never opens your usual Home image.

## Clock and display sizes

`make test-clock` uses the virtual RTC set to 29 February 2024 and boots
1280x720 and 800x600 ISOs. It checks the visible date, rollover, daily note
round trip, Settings toggle, split and reset, background timing, one expiry,
input returning to Terminal and shutdown. The time host suite additionally
checks all 4,800 months in a Gregorian cycle, invalid dates, paused spans,
counter rollover and missed polls.

`make -j4 test-resolutions` builds separate Limine ISOs for 800x600,
1024x768 and 1920x1080. It checks serial resolution, actual frame size,
cursor, dock clicks, System display text and maximized window controls.
Alternate builds keep separate staging directories, serial logs and captures.
The normal ISO stays at 1280x720. The host graphics suite also covers
1366x768, including padded stride. See [display limits](ARCHITECTURE.md#limits).

## Cooperative scheduling

The scheduler host test links the same NASM switch as the kernel with
a controlled tick source. It checks register preservation, first-entry ABI,
capacity, failed allocation, sleep across wrap, ordering and 128 reuse
cycles. At boot two guarded probe workers must bring the physical page
count back to its starting value. The exception suite additionally checks
the low guard of Clock's stack. Use Ctrl+Shift+Esc then W for the live
worker table. The task test checks updating counts and read-only behavior.
The clock test checks a second countdown with the panel visible.

## Windows, compositing and Paint

`make test-snap` checks paired windows, keyboard restore, edge drag,
preview and compact bounds. It covers a Terminal with maximized Paint
and compares every client pixel after minimizing Paint. The graphics
host suite compares the current compositor with a reference full draw
using identical mock clients, clipped fonts, overlapping frames and
100 seeded partial updates. Timing uses host process CPU time for one
scene. It excludes presentation and is informational.

`make test-paint` checks the actual canvas and eraser at 800x600, and
gestures, undo/redo, close veto, Files properties, snapshots, restart and
Search at 1280x720. The test sends a repeated Enter into Save As and
checks that the original drawing survives. The Task Manager test sends
a repeated Delete and checks the next window remains open.

## Scientific functions and viewer

`make test-calculator` drives the keypad, units, history, inverse
functions, errors and Terminal radians on the default and minimum
screens. With the optional Python package mpmath,
`python3 tests/science_precision.py` compiles the evaluator into a
temporary host library and compares deterministic samples with 50-digit
references. It runs separately from the standard suite. The Paint test
also checks rendered pixels after zoom, arrow and mouse panning and
returning to an unsaved canvas.

## Privilege transitions

`make test-privilege` uses four temporary GDB hardware breakpoints in
an offline QEMU guest. It checks kernel and user selectors, the change
of CR3, entry RIP and user stack, the supervisor stack in the guarded
arena and restoration of the original CR3. Every boot requires the
protection check marker. `build/unit/probe` tests mapping layout,
allocation failure at each step, wiping and reuse with simulated CR3s.
The separate kernel fault tests must still panic on all six cases.

## Desktop, user mode and packaging

`make test-unit` checks all five stripped ELF images embedded in the
selected kernel, truncated copies and independent malformed ELF fixtures. The test executable lives under build/debug/unit or
build/release/unit to follow the selected image. The privilege test also
checks refusal of an unknown program, repeated hello and wc launches,
two-task pipe processing and a subsequent duet. GDB samples four ring 3
timer frames with alternating CR3 roots and checks the restored desktop
root. Boot times out a spinning producer while the real reader blocks,
checks EOF and requires both sets of pages back. Notes doubles a two-line document around a newline ten
times to reach exactly 4,095 bytes. The final hello checks that no
input bytes remain accessible. The UEFI test checks the output row
after each launch before shutdown. Keep Python assertions enabled.
Use a short local TMPDIR for QEMU and GDB sockets.

The [verification workflow](../.github/workflows/verify.yml) runs debug
and release on separate Ubuntu 24.04 runners for code pushes to `main` and `finals`.
Each job serializes guests. Release also runs `make package`. The kit
test repeats BIOS boot, OVMF, splash and privilege checks in an extracted
tree. See [Build](BUILD.md#local-qemu-test-kit) for outputs and limits.

## Content types, previews and widths

- `make test-paint` samples all 3,840 logical cell centers, independently
  parses the XPM2 palette and rows in the temporary snapshot and checks
  the same colors after opening through Files and Search. Use
  `Desktop.wait_reboot()` for later boots to synchronize relative motion.
- `make test-search` exercises preview navigation, edits from another
  application, and deletion while a file is previewed. Compact text and
  drawing previews are covered by the resolution and Paint suites.
  The test opens Notes with a repeated Enter and closes it immediately.
  A stray newline would cause an unsaved-changes veto. The same suite
  accepts corrections with Enter and mouse input and checks that an
  unchanged query sees a new file saved in another window.
- `make test-calculator` also exercises Programmer at both display sizes.
  The host suite round-trips all 256 byte values through three bases.
  A full-width shift must fail before executing a C shift.

`make test-tasks` holds Alt down across separate PS/2 events. It checks
the selected title, reverse traversal, cancellation, the focused app
after release, and restoration of a minimized app by clicking its tile.

## Input, accessibility and text statistics

- `make test-keyboard` boots 1280×720 and 800×600 guests. It checks a
  focus outline, named swatch, held Space, clock and motion changes,
  wallpaper switching and pixel restoration, Storage, System,
  whole-document and selection statistics, a subsequent
  edit, undo and dirty close. The host Notes test checks that a redraw
  causes no extra launches.
- `make test-unit` exercises FIFO capacity, wrap and endpoint closure.
  The input suite evicts releases from a wrapped PS/2 queue and checks
  delivery before retained keys. It also evicts a press and checks
  that later movement cannot turn into a new click.
- `make test-privilege` compares zero, short and full input, including
  repeated launches after teardown. The long jobs must block and resume.
- `make test-pipe` boots a separate `pipe-check.iso` under SeaBIOS and
  OVMF. The producer tries to send 65 bytes into a 64-byte channel. Its
  peer exits without reading. The test requires one wait, failed send,
  normal peer output and full frame recovery. A subsequent analysis of
  `aZz` must return three letters, two distinct and two occurrences of z.
  The diagnostic has its own logs and does not ship on the normal ISO.


## Desktop presentation

- The graphics and preferences host tests check preview clipping, reuse of
  the wallpaper allocation, all 192 preset combinations and invalid files.
  `make test-storage` selects Midnight by mouse, verifies that a preset
  stays in RAM until a snapshot and compares a patch of the restored lake
  sketch after reboot.
- `make test-integration` compares command and output colors for text
  beginning with a prompt, scrolls to the oldest line, and exercises
  clipped paths and long pasted input. `make test-search` checks that
  the result marker and Preview button follow keyboard selection.
