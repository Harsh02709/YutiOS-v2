# Yuti OS

Yuti OS is a small x86-64 operating system written in C++17, C17 and assembly.
It boots from a live ISO into a desktop with eight apps. The kernel handles
interrupts, manages memory and draws each window in software.

[Watch the QEMU demo](https://raw.githubusercontent.com/Harsh02709/YutiOS-v2/main/docs/Yuti-OS-Tour.mp4) ·
[Architecture](docs/ARCHITECTURE.md) · [Tests](docs/TESTING.md)

![Yuti OS running in QEMU with the launcher open](docs/screenshots/desktop.png)

## Build and run

Install the [build tools](docs/BUILD.md) on x86-64 Linux or WSL2, then run

```sh
git clone https://github.com/Harsh02709/YutiOS-v2.git
cd YutiOS-v2
make setup
make -j4
make test
make run
```

The VM uses one CPU, 256 MiB of RAM and no network card. Files disappear
on reboot unless you use a [Home snapshot disk](docs/STORAGE.md).

You can also download **YUTI-OS-v0.1-QEMU-kit** from a successful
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
run. v0.1 targets QEMU with SeaBIOS or OVMF. It has no installer or
support for third-party executables.

Run `make -j4 verify` and then `make -j4 MODE=release verify` for the host
tests and headless QEMU suites. `make package` builds the release ISO
twice from the current commit, compares the images and tests the kit.

[Desktop tour](docs/DEMO.md) · [Security boundaries](docs/SECURITY.md) ·
[Headless Debian setup](docs/CLOUD.md)
