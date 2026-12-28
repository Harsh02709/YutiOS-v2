#!/bin/sh
set -eu
# Debian's SeaBIOS is in a sibling directory in a user-local tool prefix.
if test -d .deps/tools/usr/share/seabios; then
    set -- -L .deps/tools/usr/share/seabios -L .deps/tools/usr/share/qemu "$@"
fi
# TCG emulates the CPU even on hosts without hardware virtualization.
# Callers add the CD and choose an interactive display or a test monitor.
exec qemu-system-x86_64 -machine pc -accel tcg -smp 1 -m 256M -vga std -nic none -boot d "$@"
