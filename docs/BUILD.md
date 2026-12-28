# Build on Ubuntu / WSL2 or Debian x86-64

Install git, build-essential, binutils, nasm, xorriso, qemu-system-x86,
qemu-system-gui (for interactive use), gdb, ovmf, python3, python3-pil and
fonts-dejavu-core. On Debian 13 also install fonts-dejavu-mono. In the
checkout run:

```sh
make setup
make -j4
make test
make run
```

Use make debug for a paused guest and in a second terminal use
`gdb build/debug/yuti.elf -ex 'target remote :1234' -ex 'break kernel_main' -ex continue`.
For optimization use `make MODE=release test`. make clean clears build outputs.
Local tools and the pinned Limine checkout in .deps survive. All build rules
run from the repository root. Use CROSS=x86_64-elf- for a dedicated toolchain.
The native build uses GCC and G++ from build-essential. A cross toolchain
also needs both compilers. Apps, the desktop, graphics and the filesystem
use freestanding C++17. The kernel core, memory manager, drivers and user
ELFs remain C17. Shared headers use C linkage. The static kernel has no
host runtime, exception handling, RTTI or startup constructor loop.
Keep global objects constant-initialized. The kernel uses no red zone,
SIMD or physical disk.
The VM has one CPU, 256 MiB RAM, a CD-ROM and no network card.

For opt-in virtual storage on Linux or WSL2 use `make run-home`.
See [Home snapshots](STORAGE.md) for the dedicated test image and limits.
`make test-storage` uses independent temporary images in headless QEMU.

## Try a prebuilt ISO

With graphical QEMU installed, run this from the directory containing
`YUTI-OS-v0.1.1.iso`. This starts an offline, RAM-only guest with a CD.

```sh
qemu-system-x86_64 -machine pc -accel tcg -smp 1 -m 256M -vga std -nic none -boot d -cdrom YUTI-OS-v0.1.1.iso -serial stdio
```

For the optional Home disk, use the repository launcher instead. It selects
a dedicated image and supplies the identity the kernel expects.

## Local QEMU test kit

Run `make package` from a Git checkout with Python 3.12 or newer and
GNU coreutils. The script archives **committed HEAD**. Commit any changes
you intend to include and check `git status` before packaging.

The script extracts two copies of the archive, shares the provisioned
toolchain and pinned Limine, then builds release images in separate
directories. It compares their SHA-256 digests, exercises one image in
QEMU and checks the copied image against the independent build. This
checks repeatability with the same host dependencies. Fonts, compiler
versions and SOURCE_DATE_EPOCH can change the bytes between machines.

The printed directory under `build/packages/` contains the ISO, source
archive, full commit in `REVISION` and a [quick tour](QUICKSTART.txt)
copied from the archived source. Check all four files against
`SHA256SUMS` before booting. From that directory run

```sh
sha256sum --check SHA256SUMS
cat REVISION
```

Follow [the boot instructions](#try-a-prebuilt-iso) or open
`QUICKSTART.txt` in the kit. The kit is unsigned. The local command does
not upload files. On `main`, the release job also attaches its verified
kit to the workflow run for 14 days. Sign in to GitHub to download it.
Run `make -j4 verify` and `make -j4 MODE=release verify` before
treating a kit as a candidate.
