"""Run Yuti with a dedicated 2 MiB raw image. Never accept a disk path on the CLI."""
import os
from pathlib import Path
import stat
import sys

SIZE = 2 * 1024 * 1024
MODEL = "YUTI HOME"
SERIAL = "YUTI-HOME-0001"


# The IDE driver checks the drive identity as well as capacity before
# allowing snapshots. The refusal tests vary one of these fields at a time.
def _options(filename, model, serial):
    return [
        "-drive", f"if=none,format=raw,id=home,file={filename},rerror=report,werror=report",
        "-device", f"ide-hd,bus=ide.0,unit=0,drive=home,model={model},serial={serial}",
    ]


def _check(info):
    if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or info.st_uid != os.getuid():
        raise ValueError("Home requires your own regular file without links")


def drive_args(image, *, model=MODEL, serial=SERIAL):
    """For private, temporary QEMU test fixtures, including mismatched devices."""
    path = Path(image).absolute()
    _check(path.lstat())
    return _options(str(path).replace(",", ",,"), model, serial)


def open_home():
    folder = Path(".local")
    folder.mkdir(mode=0o700, exist_ok=True)
    directory = os.open(folder, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        try:
            flags = os.O_RDWR | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW
            fd = os.open("home.img", flags, 0o600, dir_fd=directory)
        except FileExistsError:
            # Linux O_PATH pins an inode without opening it as a disk device.
            fd = os.open("home.img", os.O_PATH | os.O_NOFOLLOW, dir_fd=directory)
        else:
            os.ftruncate(fd, SIZE)
        try:
            info = os.fstat(fd)
            _check(info)
            if info.st_size != SIZE:
                raise ValueError("Refusing to resize .local/home.img (expected 2 MiB)")
            return fd
        except (OSError, ValueError):
            os.close(fd)
            raise
    finally:
        os.close(directory)


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 scripts/home.py <Yuti ISO>")
    # Pass the checked, open file to QEMU. It never reopens the original path.
    fd = open_home()
    os.set_inheritable(fd, True)
    args = ["sh", "scripts/qemu.sh", "-cdrom", sys.argv[1], "-serial", "stdio",
            *_options(f"/proc/self/fd/{fd}", MODEL, SERIAL)]
    os.execvp(args[0], args)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        raise SystemExit(f"Cannot start with Home: {error}") from error
