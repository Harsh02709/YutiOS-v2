#!/bin/sh
# Publish only a fully installed image. A fresh stage also keeps unrelated
# files from an earlier local build out of the ISO.
set -eu
work=$(mktemp -d "$(dirname "$2")/.iso-XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
trap 'exit 1' HUP INT TERM
stage=$work/root
loader=.deps/limine
mkdir -p "$stage/boot/limine" "$stage/EFI/BOOT"
# Strip only the copy on the CD. GDB uses the symbols in the original ELF
# to find code running at the same addresses in QEMU.
"${OBJCOPY:-objcopy}" --strip-debug "$1" "$stage/boot/yuti.elf"
if test -n "${3:-}"; then
    sed "s/resolution:.*/resolution: ${3}x32/" boot/limine.conf > "$stage/boot/limine/limine.conf"
else
    cp boot/limine.conf "$stage/boot/limine/"
fi
cp "$loader"/limine-bios.sys "$loader"/limine-bios-cd.bin \
    "$loader"/limine-uefi-cd.bin "$loader"/LICENSE "$stage/boot/limine/"
cp assets/DejaVu-LICENSE.txt "$stage/"
cat > "$stage/ORIGIN.TXT" <<'ORIGIN'
Yuti OS v0.1.1
Created by Harsh Khatri (GitHub @Harsh02709)
https://github.com/Harsh02709/YutiOS-v2
Compare the ISO with the SHA-256 checksum on the official release page.
ORIGIN
cp "$loader"/BOOTX64.EFI "$stage/EFI/BOOT/"
# Fixed metadata by default. Preserve SOURCE_DATE_EPOCH for distribution builds.
export TZ=UTC SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-1767225600}
stamp=$(date -u -d "@$SOURCE_DATE_EPOCH" +%Y%m%d%H%M%S00)
xorriso -as mkisofs -quiet -V YUTI -publisher "HARSH KHATRI / GITHUB.COM/HARSH02709" -b boot/limine/limine-bios-cd.bin \
    --modification-date="$stamp" --set_all_file_dates "$stamp" \
    --gpt_disk_guid modification-date -uid 0 -gid 0 -dir-mode 0755 -file-mode 0644 \
    -no-emul-boot -boot-load-size 4 -boot-info-table --efi-boot boot/limine/limine-uefi-cd.bin \
    -efi-boot-part --efi-boot-image --protective-msdos-label "$stage" -o "$work/yuti.iso"
"$loader"/limine bios-install "$work/yuti.iso"
mv "$work/yuti.iso" "$2"
