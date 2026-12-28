"""Exercise read-only kernel workers, app switching and close vetoes."""
import sys
import time

from desktop import Desktop


def check_workers(d):
    # The only other visible window is Terminal. System opens at (386,139).
    d.key("w")
    d.expect_text("workers", "Kernel workers", 4)
    d.expect_text("workers", "Desktop", 1, region=(496, 300, 610, 333))
    d.expect_text("workers", "running", 0, threshold=92, region=(604, 300, 706, 333))
    first = d.expect_text("workers", "Clock", 1, region=(496, 332, 610, 365))
    d.expect_text("workers", "waiting", 0, threshold=92, region=(604, 332, 706, 365))
    counter = (756, 335, 922, 359)
    d.key("delete")
    d.key("ret")
    # Verify the Clock worker still runs and the live view refreshes.
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        time.sleep(0.25)
        frame = d.shot("workers-live")
        if frame.crop(counter).tobytes() != first.crop(counter).tobytes():
            break
    else:
        raise AssertionError("Clock switch count failed to refresh")
    d.expect_text("workers-live", "Clock", 1, region=(496, 332, 610, 365))
    assert "close Terminal" not in d.log()
    d.click(714, 211)  # Apps (W)
    d.expect_text("tasks-again", "Restore", 1)
    print("PASS worker names, state, live switches and read-only controls", flush=True)


def activity(d):
    d.click(714, 211)  # Activity in the System overview
    d.expect_text("activity-open", "Pixels copied", 1)
    d.move(1120, 370)
    end = time.monotonic() + 7
    colors = ((255, 179, 107), (194, 146, 106))
    i = 0
    # The newest four bars must acquire nonzero heights from actual
    # updates and PS/2 interrupts, then move into the history column.
    while time.monotonic() < end:
        d.key("right")
        d.move(1110 + (i % 2)*30, 370)
        time.sleep(0.12)
        frame = d.shot("activity-live")
        if all(frame.getpixel((x, y)) == color
               for x, color in zip((906, 898), colors) for y in (328, 406, 484, 562)):
            break
        i += 1
    else:
        raise AssertionError("activity samples did not advance")
    d.key("esc")
    d.expect_text("activity-return", "Free memory", 1)
    print("PASS live clipped display transfers and keyboard and mouse interrupt history")


def workflow(iso):
    with Desktop(iso, log_name="tasks.log") as d:
        d.boot()
        d.key("alt-2")
        d.key("alt-5")
        d.type("preserve487")
        d.key("alt-m")
        d.wait("minimize Notes")
        d.key("ctrl-shift-esc")
        d.wait("focus System")
        d.move(1120, 390)
        d.expect_text("tasks", "Restore", 1)
        check_workers(d)
        d.click(805, 330)  # Second row, Notes
        d.wait("focus Notes", 2)
        d.expect_text("tasks-restored", "preserve487")
        d.key("alt-m")
        d.key("ctrl-shift-esc")
        d.wait("focus System", 2)
        d.key("delete")
        d.wait("focus Notes", 3)
        d.expect_text("tasks-veto", "Close without saving?", 2)
        assert "close Notes" not in d.log()
        d.key("esc")
        d.expect_text("tasks-canceled", "preserve487")
        d.key("ctrl-shift-esc")
        d.wait("focus System", 3)
        d.key("up")
        d.key("delete")
        d.wait("close Terminal")
        d.key("tab")
        d.expect_text("tasks-overview", "Free memory", 1)
        activity(d)
        assert "preserve487" not in d.log()
        print("PASS task list, mouse restore, unsaved close veto, cancel and close")


def switcher(d):
    def alt(pressed):
        d.events({"type": "key", "data": {"down": pressed,
                  "key": {"type": "qcode", "data": "alt"}}})

    d.key("alt-m")
    d.wait("minimize Paint")
    d.move(710, 480)
    header = (115, 172, 340, 216)
    alt(True)
    d.key("shift-tab")
    d.expect_text("switcher", "Switch to Paint", 2, region=header)
    d.expect_text("switcher", "Minimized", 0, channel="R", threshold=138,
                  region=(545, 370, 673, 405))
    d.key("esc")
    alt(False)
    d.expect_text("switch-cancel", "Settings", 0, region=(118, 0, 230, 34))
    assert d.log().count("focus Paint") == 1
    alt(True)
    d.key("tab")
    d.expect_text("switch-next", "Switch to System", 2, region=header)
    d.key("tab")
    d.expect_text("switch-twice", "Switch to Notes", 2, region=header)
    d.key("shift-tab")
    d.expect_text("switch-reverse", "Switch to System", 2, region=header)
    visits = d.log().count("focus System")
    alt(False)
    d.wait("focus System", visits + 1)
    alt(True)
    d.key("tab")
    d.expect_text("switch-pick", "Switch to Settings", 2, region=header)
    d.click(610, 360)  # Paint remains last until explicitly restored.
    alt(False)
    d.wait("focus Paint", 2)
    d.expect_text("switch-restored", "Paint", 0, region=(118, 0, 230, 34))
    print("PASS Alt+Tab eight-window traversal, reverse, cancel, release and mouse restore")


def compact(iso):
    with Desktop(iso, resolution=(800, 600), log_name="tasks-small.log") as d:
        d.boot()
        d.move(735, 469)
        d.key("alt-6")
        d.key("p")
        d.expect_text("activity-small", "Activity", 4, region=(130, 98, 350, 153))
        d.expect_text("activity-small", "Mouse interrupts", 1, region=(134, 385, 367, 450))
        d.key("p")
        d.expect_text("activity-back", "Free memory", 1)
        d.key("alt-f4")
        d.wait("close System")
        print("PASS Activity keyboard toggle and fourth graph at 800x600")
        for i in range(1, 9):
            d.key(f"alt-{i}")
        d.wait("focus Paint")
        switcher(d)
        d.key("ctrl-shift-esc")
        d.key("alt-right")
        d.expect_text("tasks-full", "8 open", 0, threshold=92)
        d.expect_text("tasks-full", "Paint", 1, region=(342, 426, 440, 476))
        d.key("up")  # wrap from Files to Paint
        d.repeat_key("delete")
        d.wait("close Paint")
        d.expect_text("tasks-seven", "7 open", 0, threshold=92)
        assert "close Files" not in d.log()
        print("PASS eight windows and last-row close in compact Task Manager")


if __name__ == "__main__":
    workflow(sys.argv[1])
    compact(sys.argv[2])
