# Yuti OS

Yuti OS boots from a live x86-64 ISO into a desktop with eight native apps.
The desktop, graphics renderer and filesystem use C++17. The kernel core
and hardware drivers use C17 and x86-64 assembly.

**[Download Yuti OS v0.1.1 (.iso)](https://github.com/Harsh02709/YutiOS-v2/releases/download/v0.1.1/YUTI-OS-v0.1.1.iso)** ·
[SHA-256 checksum](https://github.com/Harsh02709/YutiOS-v2/releases/download/v0.1.1/SHA256SUMS) ·
[Release notes](https://github.com/Harsh02709/YutiOS-v2/releases/tag/v0.1.1)

[Watch the QEMU demo](https://raw.githubusercontent.com/Harsh02709/YutiOS-v2/main/docs/Yuti-OS-Tour.mp4) ·
[Architecture](docs/ARCHITECTURE.md) · [Tests](docs/TESTING.md)

![Yuti OS running in QEMU with the launcher open](docs/screenshots/desktop.png)

[Previous release (v0.1)](https://github.com/Harsh02709/YutiOS-v2/releases/tag/v0.1)

## Boot the ISO

Download `YUTI-OS-v0.1.1.iso` and boot it as a virtual CD. The Y logo and
creator credit stay visible for about 5½ seconds before the desktop opens.
No installer or virtual hard disk is needed. Files disappear on restart unless you use
the optional [Home snapshot disk](docs/STORAGE.md) in QEMU.

### QEMU

Run this command in the download folder with QEMU installed.

```sh
qemu-system-x86_64 -machine pc -accel tcg -smp 1 -m 256M -vga std -nic none -boot d -cdrom YUTI-OS-v0.1.1.iso
```

### VirtualBox

1. On an x86-64 host, create an **Other (64-bit)** VM with one CPU and 512 MB of RAM.
2. Skip unattended installation and virtual hard disk creation. Disable networking.
3. In **Settings → Storage**, select the optical drive and choose `YUTI-OS-v0.1.1.iso`.
4. Start the VM. Press **Alt+2** to open Terminal.

## Build from source

Install the [build tools](docs/BUILD.md) on x86-64 Linux or WSL2, then run

```sh
git clone https://github.com/Harsh02709/YutiOS-v2.git
cd YutiOS-v2
make setup
make -j4
make test
make run
```

You can also download **YUTI-OS-v0.1.1-QEMU-kit** from a successful
[main build](https://github.com/Harsh02709/YutiOS-v2/actions/workflows/verify.yml?query=branch%3Amain)
and use the [quick start](docs/QUICKSTART.txt).

## Try it

Press **Alt+2** for Terminal and run

```text
run hello
write sky.txt winter solstice
letters sky.txt
```

The first program prints its privilege level and tick count. The last
command connects two user programs with a blocking pipe. They count
**14 letters** and **10 distinct letters**.

Press **Alt+3**, search for `solstice` and press **Enter**. In Notes,
**Ctrl+I** shows the same counts. Try it again with a few letters selected.

![Terminal and Calculator side by side in QEMU](docs/screenshots/calculator.png)

## Inside the kernel

Limine loads the [kernel](kernel/main.c). The [window manager](desktop/windows.cpp)
handles focus and input. Saving a note in the [RAM filesystem](filesystem/ramfs.cpp)
updates the [search index](filesystem/search.cpp) immediately.

The desktop apps share kernel privileges. Five bundled [ELF programs](user/)
run in ring 3 with private address spaces. The desktop waits while they
run. v0.1.1 targets QEMU with SeaBIOS or OVMF. It has no installer or
support for third-party executables.

Run `make -j4 verify` and then `make -j4 MODE=release verify` for the host
tests and headless QEMU suites. `make package` builds the release ISO
twice from the current commit, compares the images and tests the kit.

[Desktop tour](docs/DEMO.md) · [Security boundaries](docs/SECURITY.md) ·
[Headless Debian setup](docs/CLOUD.md)
