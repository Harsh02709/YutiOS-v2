"""Use real PS/2 keys to navigate Settings and analyze a live Notes selection."""
import sys

from desktop import Desktop


def exercise(iso, w, h):
    with Desktop(iso, resolution=(w, h), log_name=f"keys-{w}.log") as d:
        d.boot()
        d.move(45, 440)
        d.key("alt-7")
        d.key("tab")
        d.key("right")
        d.key("right")
        x = (w-504)//2
        y = (h-44-392)//2 + 38
        frame = d.expect_text("settings-focus", "Sage", 1, threshold=92)
        assert frame.getpixel((x+340, y+61)) == (173, 213, 182)
        d.key("down")
        d.repeat_key("spc")
        d.expect_text("keys-pointer", "On", 1, region=(x+340, y+110, x+490, y+148))
        d.key("down")
        d.key("down")
        d.key("ret")
        d.expect_text("keys-clock", "12 hours", 1)
        d.key("down")
        d.key("spc")
        d.expect_text("keys-motion", "Off", 1, region=(x+340, y+248, x+490, y+286))
        d.key("tab")
        d.key("ret")
        d.expect_text("paper-choices", "Frost", 1)
        d.key("end")
        d.key("esc")
        night = d.expect_text("paper-applied", "Dock motion", 1)
        assert max(night.getpixel((100,90))) < 95
        d.key("ret")
        d.expect_text("paper-midnight", "Midnight", 1, threshold=92)
        d.key("right")  # wrap around to the original sketch
        d.key("ret")
        day = d.expect_text("paper-back", "Dock motion", 1)
        region = (10,45,130,205)
        assert day.crop(region).tobytes() == frame.crop(region).tobytes()
        d.key("end")
        d.key("ret")
        d.expect_text("keys-storage", "Home storage", 4)
        d.key("esc")
        d.key("shift-tab")
        d.key("ret")
        d.wait("focus System")
        d.key("alt-f4")
        d.wait("close System")
        d.key("alt-f4")
        d.wait("close Settings")
        print(f"PASS {w}x{h} keyboard focus, repeat protection, wallpaper restoration, settings and storage", flush=True)

        d.key("alt-5")
        d.key("shift-h")
        d.type("i there\n")
        d.key("shift-y")
        d.type("uti")
        # The button is on the status line. No change to the unsaved note.
        d.click((w-620)//2+370, (h-44-438)//2+438-17)
        d.move(35, 220)
        d.expect_text("note-stats", "Document statistics", 2)
        d.expect_text("note-stats", "1 line, 3 words, 13 bytes", 1)
        d.expect_text("note-stats", "11 letters, 7 distinct, top e (2)", 1)
        d.key("ret")
        # Shift+End stops before the newline. The wc program counts newline
        # bytes, so this visible selection should report zero lines.
        d.key("ctrl-home")
        d.key("shift-end")
        d.key("ctrl-i")
        d.expect_text("selected-stats", "Selection statistics", 2)
        d.expect_text("selected-stats", "0 lines, 2 words, 8 bytes", 1)
        d.expect_text("selected-stats", "7 letters, 5 distinct, top e (2)", 1)
        d.key("esc")
        d.type("new")
        d.expect_text("stats-edit", "new")
        for _ in "new":  # Notes records each typed character separately.
            d.key("ctrl-z")
        d.key("right")  # collapse the restored selection before matching ink
        d.expect_text("stats-undo", "Hi there")
        d.key("alt-f4")
        d.expect_text("stats-veto", "Close without saving?", 2)
        log = d.log()
        assert log.count("pipe: waits=") == 2 and log.count("user ELF exited") == 2, log
        assert "Hi there" not in log and "close Notes" not in log
        print(f"PASS {w}x{h} unsaved text, selection, pipeline, undo and close veto", flush=True)


if __name__ == "__main__":
    exercise(sys.argv[1], 1280, 720)
    exercise(sys.argv[2], 800, 600)
