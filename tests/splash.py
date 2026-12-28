"""Capture the real framebuffer just before the kernel enables interrupts."""
from pathlib import Path
import subprocess
import sys
import tempfile

from desktop import Desktop


def verify(iso):
    image = Path(iso).resolve()
    with tempfile.TemporaryDirectory(prefix="yuti-") as tmp:
        sock = Path(tmp) / "debugger"
        flags = ("-S", "-gdb", f"unix:{sock},server=on,wait=off")
        with Desktop(image, extra_args=flags, log_name="splash.log") as guest:
            cmd = ["gdb", "--quiet", "-nx", "-iex", "set auto-load off",
                   str(image.with_suffix(".elf")), "-ex", "set pagination off",
                   "-ex", f"target remote {sock}", "-ex", "thbreak *platform_init",
                   "-ex", "continue"]
            # Hold GDB's input open so a fast guest cannot erase the splash
            # before screendump. No changes to the guest timing in production.
            with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, text=True) as debugger:
                try:
                    guest.wait_kernel()
                    guest.wait("splash presented")
                    guest.expect_text("splash", "Yuti OS", 4, threshold=100,
                                      region=(520, 80, 760, 160))
                    guest.expect_text("splash", "Created by Harsh Khatri", 1, threshold=78,
                                      region=(520, 560, 760, 600))
                    frame = guest.expect_text("splash", "(GitHub @Harsh02709)", 0, threshold=62,
                                              region=(520, 600, 760, 640))
                    assert frame.getpixel((639, 400)) == (255, 150, 54)
                    assert frame.getpixel((640, 400)) == (255, 192, 103)
                    assert frame.crop((0, 0, 510, 720)).getbbox() is None
                    assert frame.crop((770, 0, 1280, 720)).getbbox() is None
                    out, _ = debugger.communicate("detach\nquit\n", timeout=10)
                    assert debugger.returncode == 0, out
                finally:
                    if debugger.poll() is None:
                        debugger.kill()
                        debugger.communicate()
            guest.boot()
            print("PASS branded splash, title, amber seam, creator and boot continuation")


if __name__ == "__main__":
    verify(sys.argv[1])
