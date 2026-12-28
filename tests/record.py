"""Record the offline QEMU framebuffer, including input driven by this tour."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time

from desktop import Desktop
from paint import GOLD, INK, expect_pixels


class Camera(Desktop):
    def __init__(self, iso):
        super().__init__(iso, log_name="demo.log")
        self.monitor = threading.Lock()

    def call(self, cmd, **args):
        # QMP has one reply stream shared by screendumps and input.
        with self.monitor:
            return super().call(cmd, **args)

    def type(self, text):
        for char in text:
            super().type(char)
            time.sleep(0.045)

    def record(self, stopped, folder):
        path = folder / "frame.ppm"
        rate = 12
        cmd = ["ffmpeg", "-nostdin", "-loglevel", "error", "-f", "image2pipe",
               "-framerate", str(rate), "-c:v", "ppm", "-i", "-", "-an",
               "-c:v", "libx264", "-threads", "2", "-preset", "veryfast",
               "-crf", "15", "-pix_fmt", "yuv420p", "-movflags", "+faststart",
               str(folder / "demo.mp4")]
        with subprocess.Popen(cmd, stdin=subprocess.PIPE) as encoder:
            deadline = time.monotonic()
            while not stopped.is_set():
                self.call("screendump", filename=str(path))
                encoder.stdin.write(path.read_bytes())
                # Advance from the scheduled time so image capture and
                # encoding do not add a fresh delay to every frame.
                deadline += 1 / rate
                stopped.wait(max(0, deadline-time.monotonic()))
        if encoder.returncode:
            raise RuntimeError(f"ffmpeg exited with status {encoder.returncode}")


def tour(d):
    d.boot()
    d.move(1088, 543)
    time.sleep(1.2)
    d.key("alt-spc")
    d.expect_text("demo-menu", "Shut down", 1, channel="R")
    time.sleep(1)
    d.key("2")
    d.wait("focus Terminal")
    d.type("sysinfo\nrun hello\nwrite sky.txt winter solstice\nletters sky.txt\n")
    d.wait("terminal command complete", 4)
    d.expect_text("demo-terminal", "14 letters, 10 distinct, top e (2)")
    time.sleep(1)
    d.key("alt-left")
    d.key("alt-4")
    d.key("alt-right")
    d.key("tab")
    d.key("ctrl-d")
    d.type("sin(30)\n")
    d.move(628, 343)
    d.expect_text("demo-pair", "0.5", 4, region=(650,110,1276,190))
    time.sleep(1.6)
    d.key("alt-f4")
    d.key("alt-f4")
    d.move(1100, 540)
    d.key("ctrl-spc")
    d.type("solstice")
    d.expect_text("demo-search", "sky.txt", 2)
    time.sleep(1)
    d.key("ret")
    d.wait("document opened")
    d.key("ctrl-i")
    d.expect_text("demo-notes", "14 letters, 10 distinct, top e (2)", 1)
    time.sleep(1.7)
    d.key("esc")
    d.key("alt-f4")
    d.key("alt-f4")
    d.click(836, 676)
    d.wait("focus Paint")
    d.key("l")
    ridge = [(433, 403), (561, 270), (663, 384), (764, 293), (943, 403)]
    for start, end in zip(ridge, ridge[1:]):
        d.click(*start, drag=end)
        time.sleep(0.25)
    d.key("f")
    d.key("5")
    d.click(650, 234)
    time.sleep(0.4)
    d.key("1")
    d.click(650, 432)
    d.move(1120, 540)
    expect_pixels(d, "demo-paint", {(650, 245): GOLD, (650, 410): INK})
    time.sleep(1.2)
    d.key("alt-m")
    d.key("alt-7")
    d.expect_text("demo-settings", "Wallpaper", 1)
    d.click(647, 213)
    d.expect_text("demo-sketch", "Midnight", 1)
    time.sleep(0.6)
    d.click(788, 356)
    d.move(1110, 510)
    time.sleep(1)
    night = d.shot("demo-midnight")
    assert max(night.getpixel((100, 90))) < 95
    d.key("alt-f4")
    d.wait("close Settings")
    time.sleep(1.6)


def main(iso):
    with Camera(iso) as d, tempfile.TemporaryDirectory(dir=d.out) as temp:
        folder = Path(temp)
        stopped = threading.Event()
        d.wait_kernel()
        d.wait("splash presented")
        with ThreadPoolExecutor(max_workers=1) as pool:
            recording = pool.submit(d.record, stopped, folder)
            try:
                tour(d)
            finally:
                stopped.set()
                recording.result()
        d.check()
        target = d.out / "demo.mp4"
        (folder / "demo.mp4").replace(target)
        print("Recorded", target)


if __name__ == "__main__":
    main(sys.argv[1])
