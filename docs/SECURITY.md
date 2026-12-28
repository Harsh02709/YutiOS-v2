# Security boundaries in Yuti OS 0.1.1

Use **QEMU with disposable test data**. Keep the host bootloader, physical
disks and personal files out of every experiment. Run the repository tools
as an ordinary user. Never install this build on physical hardware.

## What the guest can access

- `make run` uses [scripts/qemu.sh](../scripts/qemu.sh) with one virtual CPU,
  software emulation, a boot CD, no network adapter and no writable disk.
  Host setup separately downloads tools and Limine. See [Build](BUILD.md)
  and [Cloud](CLOUD.md) for prerequisites and verification.
- Graphical apps and kernel workers share memory, devices and one filesystem.
  There are no user accounts or per-app permissions. A bad pointer can
  corrupt another app. A stalled worker can stall the desktop. Only the
  five bundled programs described below run with user privileges.
- [Guarded mappings](../memory/paging.c) place unmapped pages around the
  desktop buffers and allocated worker stacks. Their mapped pages are
  supervisor-only and non-executable. The direct map still aliases the
  frames. Bounds checks remain necessary, including within a mapped page.
  A CPU fault can halt the whole guest.

## Bundled program boundary

Five trusted programs are linked at build time. The run command accepts
hello and duet. The wc and letters commands use a bounded snapshot of
one file. Notes can supply unsaved text or a selection instead. In the
letters pair only the producer can read this snapshot. The consumer
receives folded letters through an anonymous single-direction pipe.
The two endpoints are assigned at launch and never inherited by later
jobs. The kernel clears the input and pipe during teardown. Returned
results may remain in the editor or terminal. No general file access
from ring 3 or execution from Home is supported.

Each private address space has one executable code page and one writable
non-executable user stack page. The calls accept scalars only. Execution
is synchronous, and the PIT charges each running user task independently. This limited interface
has no provision for third-party executables. The eight graphical apps
retain kernel privileges.

## Data lifetime

Search runs locally. Terminal excludes `search` from command history, but
queries and results can remain in scrollback or screenshots. The guest
clipboard holds one selection of up to 4,095 bytes across apps and resets
on boot. It has no host bridge. Use synthetic documents, never credentials.

Only `make run-home` attaches the dedicated 2 MiB `.local/home.img` through
the standard interactive launcher. Use a trusted checkout and image.
The launcher checks file ownership, links and size. The driver checks the
virtual device identity. These checks reduce accidental writes. They cannot
authenticate a disk. An explicit snapshot persists saved Home files in
plaintext. Any app with access to Home can change `Yuti.prefs`, which
Settings reads at startup. The parser accepts only a fixed set of display
and pointer options. Previous file versions may survive deletion. CRC-32
checks accidental damage. See [Storage](STORAGE.md) before recovery.

## Diagnostics and sharing

`make debug` exposes guest control to local clients on 127.0.0.1 port 1234.
Use it on a trusted host and leave the port unforwarded. Tests use local
QEMU monitor and debugger sockets. Treat serial logs, register dumps,
screenshots, raw images and backups as private. Review any evidence before
sharing it. Keep `build/`, `.deps/` and `.local/` out of commits.

For a fault, record the tested commit, firmware, command and minimal
reproduction with test data. Preserve a suspect image with QEMU stopped
and investigate using a disposable copy. Use `make test-storage` for
recovery tests and `make test-exceptions` for deliberate guest faults.
