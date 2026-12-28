"""Verify the requested Limine mode, real pixels, dock and maximized windows."""
from pathlib import Path
import sys
import time

from desktop import Desktop


def dock_motion(d):
    # The cursor stays below the icon. Inspect the first Files slot on an
    # 800x600 desktop, with identical hover state before and after toggling.
    d.move(80, 240)
    d.key("alt-7")
    d.wait("focus Settings")
    d.expect_text("motion-settings", "Dock motion", 1)
    dock = (165, 484, 635, 590)
    original = d.shot("motion-rest").crop(dock).tobytes()

    def hover(name):
        d.move(179, 580)
        d.expect_text(name, "Files", 0, region=(160, 485, 248, 517))
        time.sleep(0.25)
        shot = d.shot(name)
        amber = []
        for y in range(530, 568):
            for x in range(188, 220):
                r, g, b = shot.getpixel((x, y))
                if r > 200 and r-g > 45 and g-b > 45:
                    amber.append(y)
        assert len(amber) > 10, (name, len(amber))
        return min(amber)

    lifted = hover("motion-raised")
    d.move(80, 240)
    end = time.monotonic() + 5
    while d.shot("motion-return").crop(dock).tobytes() != original:
        assert time.monotonic() < end, "dock did not return to rest"
        time.sleep(0.04)
    d.click(548, 386)
    d.move(80, 240)
    d.expect_text("motion-off", "Off", 1, region=(490, 368, 630, 409))
    fixed = hover("motion-fixed")
    assert fixed - lifted == 6, (fixed, lifted)
    d.click(179, 580)
    d.wait("focus Files")
    print("PASS six-pixel lift, exact dock restoration, motion off and stable hit target")


def check(iso):
    mode = Path(iso).stem.removeprefix("yuti-")
    width, height = (int(n) for n in mode.split("x"))
    with Desktop(iso, resolution=(width, height)) as d:
        d.boot()
        frame = d.shot("desktop")
        assert frame.getpixel((width // 2, height // 2)) == (245, 242, 236)
        d.click(width // 2 + 84, height - 43)  # System dock icon
        d.wait("focus System")
        d.move(width - 56, height // 2)
        d.expect_text("system", f"{width} x {height}   RGB32", 1)
        if width == 800:
            d.key("p")
            d.expect_text("activity-small", "Mouse interrupts", 1)
            d.key("p")
            d.expect_text("activity-back", "Free memory", 1)
        d.key("alt-ret")
        d.wait("maximize System")
        d.expect_text("maximized", "Open applications", 1, threshold=92,
                      region=(20, 412, 196, 460))
        d.click(width - 26, 59)  # Close at the maximized upper-right corner
        d.wait("close System")
        if width == 800:
            dock_motion(d)
            d.key("ctrl-spc")
            d.key("alt-left")
            d.move(764, 410)
            d.type("interrupts")
            d.key("f2")
            d.expect_text("preview-compact", "processor react")
            d.key("esc")
            d.expect_text("results-compact", "docs/interrupts.txt", 2,
                          region=(4,190,514,262))
            print("PASS compact Search preview and results")
        print(f"PASS {mode} desktop, dock click, System resolution and maximize", flush=True)


if __name__ == "__main__":
    for image in sys.argv[1:]:
        check(image)
