"""Check the live splash and its duration during an uninterrupted QEMU boot."""
import sys
import time

from desktop import Desktop


def verify(iso):
    with Desktop(iso, log_name="splash.log") as guest:
        guest.wait_kernel()
        guest.wait("splash presented")
        start = time.monotonic()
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

        # The same pixels should still be visible well past a fast boot.
        time.sleep(max(0, start + 4.5 - time.monotonic()))
        assert guest.shot("splash-held").tobytes() == frame.tobytes()
        guest.boot()
        elapsed = time.monotonic() - start
        # Slow hosts can delay the desktop. Allow for serial polling jitter.
        assert elapsed >= 5.0, f"splash ended early after {elapsed:.2f}s"
        assert guest.shot("after-splash").tobytes() != frame.tobytes()
        print(f"PASS branded splash, creator and desktop after {elapsed:.2f}s")


if __name__ == "__main__":
    verify(sys.argv[1])
