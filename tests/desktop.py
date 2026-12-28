"""Drive the emulated PS/2 devices via QMP and inspect real framebuffer captures."""
import sys
import time

from PIL import Image

from boot import Guest


class Desktop(Guest):
    def __init__(self, iso, firmware=None, *, resolution=(1280, 720), **options):
        self.width, self.height = resolution
        self.mode = f"{self.width}x{self.height}"
        self.prefix = "" if resolution == (1280, 720) else self.mode + "-"
        if self.prefix:
            options.setdefault("log_name", self.prefix + ("uefi.log" if firmware else "serial.log"))
        super().__init__(iso, firmware, **options)

    def boot(self):
        super().boot()
        self.reset_pointer()
        assert f"framebuffer {self.mode}x32 " in self.log(), self.log()

    def reset_pointer(self):
        # The guest starts every desktop in the center. QMP sends relative
        # displacements, so forget the old position after a warm reboot too.
        self.x, self.y = self.width // 2, self.height // 2

    def wait_reboot(self, count=1):
        self.wait("Reboot via", count)
        self.wait_reset(count)

    def wait_reset(self, count=1):
        # QMP system_reset bypasses the guest's reboot command and log line.
        self.wait_kernel(count + 1)
        self.wait("desktop ready", count + 1)
        self.reset_pointer()

    def events(self, *events):
        self.call("input-send-event", events=events)

    def key(self, combo):
        keys = combo.split("-")

        def event(code, down):
            return {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": code}}}

        self.events(*(event(code, True) for code in keys),
                    *(event(code, False) for code in reversed(keys)))
        time.sleep(0.025)

    def repeat_key(self, code):
        """One physical press, one auto-repeat make code, then release."""
        self.events(*({"type": "key", "data": {"down": down,
                       "key": {"type": "qcode", "data": code}}}
                      for down in (True, True, False)))

    def type(self, text):
        names = {"(": "shift-9", ")": "shift-0",
                 " ": "spc", ".": "dot", "/": "slash", "\n": "ret", "-": "minus",
                 "+": "shift-equal", "*": "shift-8", '"': "shift-apostrophe", ":": "shift-semicolon"}
        for c in text:
            self.key(names.get(c, c))

    def move(self, x, y):
        # Keep each relative displacement representable by a PS/2 packet.
        while self.x != x or self.y != y:
            dx = max(-100, min(100, x-self.x))
            dy = max(-100, min(100, y-self.y))
            self.events({"type": "rel", "data": {"axis": "x", "value": dx}},
                        {"type": "rel", "data": {"axis": "y", "value": dy}})
            self.x += dx
            self.y += dy
            time.sleep(0.025)

    def click(self, x, y, drag=None):
        self.move(x, y)
        self.events({"type": "btn", "data": {"button": "left", "down": True}})
        time.sleep(0.06)
        if drag:
            self.move(*drag)
        self.events({"type": "btn", "data": {"button": "left", "down": False}})
        time.sleep(0.06)

    def shot(self, name):
        self.check()
        path = self.out / (self.prefix + name + ".ppm")
        self.call("screendump", filename=str(path))
        with Image.open(path) as frame:
            assert frame.size == (self.width, self.height), (self.mode, frame.size)
            frame.save(path.with_suffix(".png"))
            return frame.copy()

    def expect_text(self, name, text, font=3, timeout=5, channel="G", threshold=124,
                    similarity=0.95, region=None):
        """Match several rows of a rendered phrase against the actual boot font."""
        # Use a bright channel for the target text against a dark surface.
        atlas = (self.out / "assets.bin").read_bytes()[:5*95*1025]
        rows = [bytearray() for _ in range(32)]
        for ch in text:
            base = (font*95+ord(ch)-32)*1025
            advance = atlas[base]
            for y, row in enumerate(rows):
                # Skip the advance byte and column zero. The renderer draws
                # each mask one pixel to the left of the text position.
                start = base+2+32*y
                row.extend(atlas[start:start+advance])
        expected = [(y, bytes(a > 110 for a in row)) for y, row in enumerate(rows) if max(row)>150]
        end = time.monotonic()+timeout
        while True:
            frame = self.shot(name)
            view = frame.crop(region) if region else frame
            raw = view.getchannel(channel).point([int(i > threshold) for i in range(256)]).tobytes()
            # A single exact row is enough to locate a candidate. Check the
            # whole ink pattern to tolerate different window backgrounds.
            for y, pattern in expected:
                if sum(pattern) < 3:
                    continue
                start = 0
                while (at := raw.find(pattern[2:-2], start)) >= 0:
                    start = at+1
                    pos = at-2-y*view.width
                    if pos < 0:
                        continue
                    matches = 0
                    for dy, row in expected:
                        p = pos+dy*view.width
                        matches += sum(a == b for a,b in zip(raw[p:p+len(row)], row))
                    if matches > len(expected)*len(pattern)*similarity:
                        return frame
            if time.monotonic() >= end:
                raise AssertionError(f"{name}: could not find {text!r}\n{self.log()}")
            time.sleep(0.08)


def workflow(iso):
    with Desktop(iso) as d:
        d.boot()
        frame = d.shot("desktop")
        assert frame.size == (1280,720)
        assert frame.getpixel((640,360)) == (245,242,236)
        assert frame.getpixel((100,90))[0] > 200
        d.expect_text("desktop", "Harsh Khatri", 1, threshold=94, region=(470, 0, 810, 36))
        d.expect_text("desktop", "(GitHub @Harsh02709)", 0, threshold=80, region=(470, 0, 810, 36))
        d.click(500,675)
        d.wait("focus Terminal")
        d.move(1160,355)
        d.expect_text("terminal-credit", "Created by Harsh Khatri (GitHub @Harsh02709)",
                      threshold=94, region=(320, 230, 960, 515))
        d.type("sysinfo\nmemory\ncalc 2+3*4\n")
        d.wait("terminal command complete",3)
        terminal = d.expect_text("terminal","= 14")
        assert terminal.getpixel((1160,355)) == (245,242,236)
        d.key("alt-4")
        d.type("2+3*4\n")
        d.expect_text("calculator","14",4)
        d.click(610,145,(770,155))
        d.wait("move Calculator")
        d.click(1025,607,(1090,627))
        d.wait("resize Calculator")
        d.key("alt-tab")
        d.wait("focus Terminal",2)
        d.key("alt-m")
        d.wait("minimize Terminal")
        d.click(500,675)
        d.wait("focus Terminal",3)
        d.key("alt-ret")
        d.wait("maximize Terminal")
        d.key("alt-ret")
        d.wait("restore Terminal")
        d.key("alt-f4")
        d.wait("close Terminal")
        d.key("alt-f4")
        d.wait("close Calculator")
        print("PASS mouse, terminal, calculator and window operations",flush=True)

        d.key("alt-1")
        d.wait("focus Files")
        d.key("ctrl-shift-n")
        d.type("draft\n")
        d.expect_text("files","draft",1)
        d.key("ret")
        d.key("ctrl-n")
        d.type("entry.txt\n")
        d.wait("document opened")
        d.type("a field journal\nrose rose rose")
        d.key("ctrl-h")
        d.expect_text("notes-replace","Replace all",2)
        d.type("rose")
        d.repeat_key("ret")
        d.expect_text("notes-count","3 matches.",0,threshold=92)
        # A distinctive replacement ties the later Search result to this
        # edit. Close Notes before searching to rule out an unsaved buffer.
        d.type("sundial487\n")
        d.expect_text("notes-changed","sundial487 sundial487 sundial487")
        d.key("ctrl-z")
        d.expect_text("notes-undo","rose rose rose")
        d.key("ctrl-y")
        d.expect_text("notes-redo","sundial487 sundial487 sundial487")
        d.key("ctrl-s")
        d.expect_text("saved","sundial487")
        d.key("alt-f4")
        d.wait("close Notes")
        d.key("ctrl-spc")
        d.wait("focus Search")
        d.type("sundial487")
        d.expect_text("search","draft/entry.txt",2)
        d.key("ret")
        d.wait("document opened",2)
        d.expect_text("reopened","sundial487 sundial487 sundial487")
        assert "sundial487" not in d.log()
        print("PASS create, replace all, undo, redo, save, index, search and reopen through Notes",flush=True)
        d.key("alt-6")
        d.wait("focus System")
        d.expect_text("system","Free memory",1)
        d.expect_text("system", "Harsh Khatri", 1, threshold=94, region=(380, 450, 980, 635))
        d.expect_text("system", "(GitHub @Harsh02709)", 0, threshold=80, region=(380, 450, 980, 635))
        d.key("alt-7")
        d.wait("focus Settings")
        d.expect_text("settings","Preferences",4)
        d.key("alt-2")
        d.type("reboot\n")
        d.wait_reboot()
        d.key("alt-2")
        d.type("shutdown\n")
        assert d.proc.wait(timeout=10) == 0
        assert "Shutdown via" in d.log() and "[PANIC]" not in d.log()
        print("PASS system, settings, reboot and shutdown")


def terminal_history(iso):
    with Desktop(iso, log_name="terminal-history.log") as d:
        d.boot()
        d.move(1100, 420)
        d.key("alt-2")
        d.type("echo ")
        d.key("shift-dot")
        d.type(" meadow\n")
        output = (328, 478, 480, 498)
        frame = d.expect_text("terminal-echo", "> meadow", region=output)
        # Only the typed line should have the amber accent.
        amber = (255, 179, 107)
        command = frame.crop((328, 458, 480, 478))
        assert amber in {color for _, color in command.getcolors(4096)}
        assert amber not in {color for _, color in frame.crop(output).getcolors(4096)}

        d.type("w"*56 + "brook")
        d.key("ctrl-shift-c")
        d.key("ctrl-c")
        for cmd in ("mkdir ", "cd "):
            d.type(cmd)
            d.key("ctrl-shift-v")
            d.key("ret")
        d.type("help\nhelp\n")
        d.wait("terminal command complete", 5)
        # Repeated Page Up must stop with the oldest line still visible.
        for _ in range(3):
            d.key("pgup")
        d.expect_text("terminal-top", "Type help to list commands.")
        d.expect_text("terminal-path", "brook", 0, channel="R", region=(328, 178, 950, 216))
        d.key("pgdn")
        d.key("pgdn")
        d.expect_text("terminal-bottom", "Try help", region=output)
        d.type("clip ")
        d.key("ctrl-shift-v")
        d.key("ctrl-shift-v")
        d.type("finish")
        d.expect_text("terminal-end", "finish", region=(835, 499, 953, 520))
        d.key("home")
        frame = d.expect_text("terminal-start", "clip", region=(328, 499, 410, 520))
        assert frame.crop((948, 499, 958, 520)).getchannel("R").getextrema()[1] < 100
        print("PASS Terminal prompt colors, long path, input clipping and scroll limits", flush=True)


def folder_search(iso):
    with Desktop(iso, log_name="folder-search.log") as d:
        d.boot()
        d.move(1100, 420)
        d.key("alt-2")
        # A descendant and a sibling with the same path prefix have the
        # same keyword. Only the descendant belongs in the scoped results.
        d.type("mkdir map\nmkdir map/day\nmkdir maps\n")
        d.wait("terminal command complete", 3)
        d.type("write map/day/bird.txt comet917 inside valley\n")
        d.type("write maps/out.txt comet917 outside\n")
        d.wait("terminal command complete", 5)
        d.key("alt-f4")
        d.wait("close Terminal")
        d.key("alt-1")
        d.key("ctrl-l")
        d.type("map\n")
        d.expect_text("folder-files", "/home/Harsh/map", 1)
        d.key("ctrl-f")
        d.wait("focus Search")
        d.expect_text("folder-blank", "map/day/bird.txt", 2)
        d.type("comet917")
        d.expect_text("folder-query", "comet917", 1)
        d.expect_text("folder-query", "1 result", 0, threshold=92, similarity=0.995)
        d.key("tab")
        d.expect_text("folder-all", "2 results", 0, threshold=92, similarity=0.995)
        d.expect_text("folder-all", "maps/out.txt", 2)
        d.key("shift-tab")
        d.expect_text("folder-back", "1 result", 0, threshold=92, similarity=0.995)
        d.key("f2")
        d.expect_text("folder-preview", "inside valley")

        # Requesting a new folder search must leave the old preview.
        d.key("alt-1")
        d.key("ctrl-f")
        d.wait("focus Search", 2)
        d.expect_text("folder-reset", "1 result", 0, threshold=92, similarity=0.995)
        d.type("comet917")
        d.expect_text("folder-again", "comet917", 1)
        d.expect_text("folder-again", "map/day/bird.txt", 2)
        d.key("alt-2")
        d.type("mv map renamed\n")
        d.wait("terminal command complete", 6)
        d.key("ctrl-spc")
        d.expect_text("folder-moved", "0 results", 0, threshold=92, similarity=0.995)
        d.key("ret")
        d.key("tab")
        d.expect_text("folder-relocated", "renamed/day/bird.txt", 2)
        d.key("esc")
        d.expect_text("folder-clear", "Find a note, file or topic", 4)
        assert "document opened" not in d.log() and "comet917" not in d.log()
        print("PASS Files folder search, nested results, scope switching, preview and rename")


if __name__ == "__main__":
    workflow(sys.argv[1])
    terminal_history(sys.argv[1])
    folder_search(sys.argv[1])
