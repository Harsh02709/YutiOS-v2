"""Drive the popup, with a real RTC set to a known leap day in QEMU."""
import re
import sys
import time

from desktop import Desktop


def workflow(iso, resolution):
    width, height = resolution
    with Desktop(iso, resolution=resolution, log_name=f"clock-{width}.log",
                 extra_args=["-rtc", "base=2024-02-29T13:04:00,clock=vm"]) as d:
        d.boot()
        d.click(width-81, 16)
        d.wait("clock panel opened")
        d.move(90, 240)
        x = width - 382
        header = (x, 46, width-12, 120)
        footer = (x, 450, width-12, 508)
        d.expect_text("calendar", "Thursday, 29 February 2024", 0,
                      channel="R", threshold=92, region=header)
        d.expect_text("clock-24", "13:04", 4, region=header)
        d.click(width-44, 188)  # Next month
        d.expect_text("clock-march", "March 2024", 2)
        d.key("alt-c")
        d.wait("clock panel closed")
        d.key("alt-c")
        d.wait("clock panel opened", 2)
        d.key("pgup")
        d.key("right")
        d.expect_text("clock-roll", "1 March 2024", 1, threshold=92, region=footer)
        d.key("home")
        d.expect_text("clock-today", "29 February 2024", 1, threshold=92, region=footer)
        d.click(width-86, 476)
        d.wait("document opened")
        d.type("leapday487")
        d.key("ctrl-s")
        d.key("alt-f4")
        d.wait("close Notes")
        d.move(80, 240)
        d.key("alt-c")
        d.expect_text("clock-dated", "Open note", 1)
        d.key("ret")
        d.wait("document opened", 2)
        d.expect_text("clock-note", "leapday487")
        assert "leapday487" not in d.log()
        d.key("alt-f4")
        print(f"PASS {width}x{height} calendar, leap day, rollover and dated note", flush=True)

        d.key("alt-7")
        d.wait("focus Settings")
        d.click(width//2+155, (height-44-392)//2+38+66+3*46+17)
        d.move(80, 240)
        d.expect_text("clock-setting", "12 hours", 1)
        d.key("alt-f4")
        d.key("alt-c")
        d.expect_text("clock-12", "01:04", 4, region=header)
        d.key("tab")
        d.key("spc")
        d.wait("stopwatch started")
        d.key("alt-2")
        d.wait("focus Terminal")
        d.type("echo background\n")
        d.wait("terminal command complete")
        time.sleep(1.2)
        d.key("alt-c")
        d.key("l")
        d.key("spc")
        d.wait("stopwatch paused")
        paused = int(re.search(r"stopwatch paused at (\d+) ticks", d.log())[1])
        assert paused >= 100, d.log()
        d.expect_text("stopwatch", "Split 1", 0, threshold=92)
        d.key("r")
        d.expect_text("stopwatch-reset", "00:00:00.0", 4, similarity=0.99)

        d.click(width-155, 138)  # Timer
        d.click(x+53, 355)      # Five seconds
        d.move(96, 238)
        d.expect_text("timer", "00:00:05", 4, similarity=0.99)
        d.key("left")
        d.key("ret")
        d.wait("timer started")
        d.wait("clock deadline updated")
        d.key("spc")
        d.wait("timer paused")
        d.wait("clock deadline updated", 2)
        d.key("spc")
        d.wait("timer started", 2)
        d.wait("clock deadline updated", 3)
        d.key("esc")
        d.wait("clock panel closed", 2)
        d.type("echo countdown\n")
        d.wait("terminal command complete", 2)
        d.wait("countdown completed")
        d.expect_text("timer-notice", "Timer finished", 0)
        d.key("alt-c")
        d.expect_text("timer-finished", "Time is up", 1, threshold=92)
        time.sleep(1.1)
        assert d.log().count("countdown completed") == 1
        d.key("r")
        d.wait("clock deadline updated", 4)
        d.expect_text("timer-reset", "00:00:04", 4, similarity=0.99)
        # A second expiry while visible must update the panel and the toast.
        d.key("left")
        d.key("left")
        d.key("ret")
        d.wait("clock deadline updated", 5)
        d.wait("countdown completed", 2)
        d.expect_text("timer-visible", "Time is up", 1, threshold=92)
        d.expect_text("timer-visible", "Timer finished", 0)
        assert d.log().count("countdown completed") == 2
        d.click(20, 275)
        d.type("shutdown\n")
        assert d.proc.wait(timeout=10) == 0 and "Shutdown via" in d.log()
        print(f"PASS {width}x{height} 12-hour clock, split, hidden and visible timer notifications")


def expect_notice(d, text):
    """Check the complete small-font mask against the actual toast background."""
    atlas = (d.out / "assets.bin").read_bytes()
    glyphs = [(ord(c) - 32) * 1025 for c in text]
    advance = sum(atlas[g] for g in glyphs)
    width = advance + 4
    rows = 19
    expected = bytearray([50]) * (width * rows)  # green channel of RAISED
    x = 0
    for g in glyphs:
        for y in range(rows):
            for u in range(min(32, width - x)):
                alpha = atlas[g + 1 + y*32 + u]
                weight = alpha + (alpha >> 7)
                i = y*width + x + u
                expected[i] = (expected[i]*(256-weight) + 242*weight) >> 8
        x += atlas[g]
    # Right margin 14, horizontal padding 16, glyph overhang one pixel.
    left = d.width - 14 - 16 - advance - 1
    end = time.monotonic() + 4
    while True:
        frame = d.shot("alarm-notice")
        actual = frame.crop((left, 58, left+width, 58+rows)).getchannel("G").tobytes()
        if actual == expected:
            return
        assert time.monotonic() < end, ("alarm pixels", sum(a != b for a, b in zip(expected, actual)))
        time.sleep(0.04)


def alarm(iso):
    # The worker samples the real emulated RTC. Let it cross midnight with
    # Terminal in front and check a single, persistent visual reminder.
    with Desktop(iso, resolution=(800, 600), log_name="alarm.log",
                 extra_args=["-rtc", "base=2024-02-29T23:59:30,clock=vm"]) as d:
        d.boot()
        d.key("alt-2")
        d.wait("focus Terminal")
        d.key("alt-c")
        d.key("shift-tab")
        d.move(100, 240)
        d.expect_text("alarm-edit", "One-time alarm", 1, threshold=92)
        d.key("up")
        d.expect_text("alarm-hour", "01:00", 4, region=(430, 207, 770, 251))
        d.click(605, 355)  # Next minute
        d.move(100, 240)
        d.expect_text("alarm-rollover", "1 March 2024", 0, threshold=92)
        d.expect_text("alarm-midnight", "00:00", 4, region=(430, 207, 770, 251))
        d.key("ret")
        d.wait("wall alarm armed")
        d.key("spc")
        d.wait("wall alarm canceled")
        d.key("home")
        d.key("ret")
        d.wait("wall alarm armed", 2)
        d.key("tab")  # Leave Calendar selected. An overdue alarm takes priority.
        d.expect_text("alarm-calendar", "February 2024", 2)
        d.key("esc")
        d.type("echo waiting\n")
        d.wait("terminal command complete")
        d.wait("wall alarm reached", timeout=60)
        expect_notice(d, "Alarm reached")
        time.sleep(2.3)
        d.key("alt-c")
        d.expect_text("alarm-latched", "Dismiss to set another alarm", 1)
        d.click(606, 418)
        d.wait("wall alarm dismissed")
        d.expect_text("alarm-dismissed", "One-time alarm", 1, threshold=92)
        assert d.log().count("wall alarm reached") == 1
        print("PASS RTC alarm edit, cancel, leap midnight, background expiry and dismissal")


if __name__ == "__main__":
    workflow(sys.argv[1], (1280, 720))
    workflow(sys.argv[2], (800, 600))
    alarm(sys.argv[2])
