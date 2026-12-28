#!/bin/sh
# Official Limine v8.7.0 binary distribution, including its protocol header.
set -eu
pin=aad3edd370955449717a334f0289dee10e2c5f01
dir=.deps/limine
if ! test -d "$dir"; then
    git clone --depth=1 --branch=v8.7.0-binary https://github.com/limine-bootloader/limine.git "$dir"
fi
# Check reused checkouts too. The header used to compile the kernel and
# the boot files copied by iso.sh must come from the pinned revision.
test "$(git -C "$dir" rev-parse HEAD)" = "$pin"
git -C "$dir" diff --quiet "$pin" --
make -C "$dir" CC=cc
