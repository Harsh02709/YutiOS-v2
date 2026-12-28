# Rootless builds on the Debian cloud image

Use a YutiOS-v2 checkout on `main`. The following commands run
from the repository root on the x86-64 Debian 13 cloud image.

```sh
python3 scripts/cloud-tools.py
make setup
make -j4 iso
make test
```

The first command is needed on a fresh machine without the build tools, or
to refresh them. It requires the image's Python 3.13, curl, sqv, Debian
archive keyring, dpkg-deb and access to deb.debian.org over HTTPS. The
build also uses the host GCC, G++, binutils, Make, Git and Pillow. `make setup` needs
access to the pinned Limine distribution on github.com on first use.

The helper verifies Debian's signed trixie InRelease with sqv, checks the
SHA-256 digest of the amd64 package index, then checks each package against
that index before extracting it. It follows Debian 13 package updates.
It reuses matching archives in `.deps/debian` and writes tools under
`.deps/tools` without sudo, package installation hooks or system changes.
Both locations are ignored by Git. In case of an interrupted download,
run the same command again. A persistent verification error requires
investigating the mirror, network and local trust store before proceeding.

The Makefile picks up the private tools automatically. This selection
supports headless QEMU, SeaBIOS, OVMF, NASM, xorriso and GDB. Interactive
graphical QEMU display modules require a separate desktop installation.
For individual commands outside Make use a shell in the same directory.

```sh
export PATH="$PWD/.deps/tools/usr/bin:$PATH"
export LD_LIBRARY_PATH="$PWD/.deps/tools/usr/lib/x86_64-linux-gnu"
export QEMU_MODULE_DIR="$LD_LIBRARY_PATH/qemu"
sh scripts/qemu.sh -cdrom build/debug/yuti.iso -display none -serial stdio -monitor none
```

The last command runs the guest until you interrupt QEMU. Serial output
includes initialization diagnostics. The automated tests use QEMU's
monitor interface for headless control. Do not pass a physical disk.
