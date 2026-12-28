"""Check snapping, previews and floating bounds in two real QEMU modes."""
import sys
import time

from desktop import Desktop


def title(d, shot, name, x, y):
    # Match inside the title bar only, excluding panel and dock text.
    return d.expect_text(shot, name, 2, region=(x+30, y+5, x+155, y+34))


def normal(iso):
    with Desktop(iso, log_name="snap.log") as d:
        d.boot()
        d.key("alt-2")
        d.key("alt-left")
        title(d, "snap-left", "Terminal", 4, 40)
        d.key("alt-4")
        d.key("alt-right")
        frame = title(d, "snap-pair", "Calculator", 642, 40)
        assert frame.getpixel((24, 158)) == (25, 25, 27)
        assert frame.getpixel((1250, 625)) == (25, 25, 27)
        d.key("alt-up")
        title(d, "snap-maximized", "Calculator", 4, 40)
        d.key("alt-down")
        title(d, "snap-unmaximized", "Calculator", 642, 40)
        d.key("alt-f4")
        d.wait("close Calculator")

        # A drag from a snapped title bar briefly shows a preview on the
        # opposite edge, then places the window there upon button release.
        d.move(245, 60)
        d.events({"type": "btn", "data": {"button": "left", "down": True}})
        d.key("alt-4")
        d.key("alt-ret")
        d.move(1279, 190)
        deadline = time.monotonic() + 5
        while d.shot("snap-preview").getpixel((642, 320)) != (255, 179, 107):
            assert time.monotonic() < deadline, "missing right-edge outline"
            time.sleep(0.05)
        d.events({"type": "btn", "data": {"button": "left", "down": False}})
        title(d, "snap-drop", "Terminal", 642, 40)
        assert d.log().count("focus Calculator") == 1
        assert "maximize Terminal" not in d.log()
        d.key("alt-right")
        title(d, "snap-restored", "Terminal", 310, 139)
        d.click(530, 155, (600, 0))
        title(d, "snap-top", "Terminal", 4, 40)
        d.key("alt-down")
        title(d, "snap-float", "Terminal", 310, 139)
        # A completely covered client must reappear with its original pixels.
        d.move(1100, 500)
        d.type("echo uncovered487\n")
        d.wait("terminal command complete")
        client = (310, 177, 970, 537)
        # Serial command completion can precede the framebuffer copy.
        # Match the output row only, never the identical text still being
        # typed at the prompt. Compare the entire client as before.
        output = (326, 478, 478, 498)
        before = d.expect_text("before-cover", "uncovered487", region=output)
        d.key("alt-8")
        d.key("alt-up")
        title(d, "paint-cover", "Paint", 4, 40)
        d.key("alt-m")
        d.wait("minimize Paint")
        after = d.expect_text("after-cover", "uncovered487", region=output)
        assert before.crop(client).tobytes() == after.crop(client).tobytes()
        print("PASS opaque cover and pixel-exact Terminal reveal", flush=True)
        print("PASS paired windows, edge preview, keyboard and drag restore", flush=True)


def compact(iso):
    with Desktop(iso, resolution=(800, 600), log_name="snap-small.log") as d:
        d.boot()
        d.key("alt-5")
        d.key("alt-right")
        # Notes needs 530 px. A half screen here would clip the toolbar.
        title(d, "snap-right", "Notes", 266, 40)
        d.type("compact487")
        d.expect_text("snap-edit", "compact487", region=(330, 130, 530, 175))
        d.key("alt-down")
        title(d, "snap-restore", "Notes", 90, 59)
        print("PASS compact minimum width, editing and restore", flush=True)


if __name__ == "__main__":
    normal(sys.argv[1])
    compact(sys.argv[2])
