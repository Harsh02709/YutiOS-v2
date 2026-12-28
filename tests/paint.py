"""Draw in QEMU, inspect the canvas, then restore the drawing from Home."""
from pathlib import Path
import sys
import tempfile
import time

from desktop import Desktop
from storage import SIZE, guest

INK = (36, 33, 42)
PAPER = (255, 247, 233)
GOLD = (236, 187, 77)


def expect_pixels(d, name, samples):
    deadline = time.monotonic() + 6
    while True:
        frame = d.shot(name)
        actual = {pos: frame.getpixel(pos) for pos in samples}
        if actual == samples:
            return
        if time.monotonic() >= deadline:
            wrong = [(p, c, actual[p]) for p, c in samples.items() if c != actual[p]]
            raise AssertionError((name, len(wrong), wrong[:8], d.log()))
        time.sleep(0.05)


def draw(d):
    d.click(836, 676)  # Paint is the rightmost dock item
    d.wait("focus Paint")
    d.move(1100, 560)
    expect_pixels(d, "paint-blank", {(550, 300): PAPER})
    d.click(500, 300, (650, 300))
    expect_pixels(d, "paint-pencil", {(550, 300): INK})
    d.key("ctrl-z")
    expect_pixels(d, "paint-undo", {(550, 300): PAPER})
    d.key("ctrl-y")
    expect_pixels(d, "paint-redo", {(550, 300): INK})
    d.key("alt-f4")
    d.expect_text("paint-veto", "Close without saving?", 2)
    d.key("esc")
    d.key("delete")
    expect_pixels(d, "paint-clear", {(550, 300): PAPER})
    d.key("r")
    d.click(500, 260, (720, 380))
    d.move(1080, 470)
    expect_pixels(d, "paint-box", {(500, 320): INK, (600, 260): INK, (600, 320): PAPER})
    d.key("ctrl-z")
    # Draw a mountain skyline. The guest rasterizes strokes and flood fill.
    d.key("l")
    ridge = [(433, 403), (561, 270), (663, 384), (764, 293), (943, 403)]
    for start, end in zip(ridge, ridge[1:]):
        d.click(*start, drag=end)
    d.key("f")
    d.key("5")
    d.click(650, 234)
    d.key("1")
    d.click(650, 432)
    d.move(1120, 540)
    expect_pixels(d, "paint-mountains", {(650, 245): GOLD, (650, 410): INK})
    d.key("ctrl-s")
    d.expect_text("paint-save", "Save drawing", 2)
    d.type("ridge\n")
    saved = d.expect_text("paint", "ridge.xpm", 0, threshold=92)
    # At 1280x720 the fitted sheet is 511x307. Sample all logical cells
    # away from their edges before changing or closing the document.
    pixels = [saved.getpixel((433 + (2*x+1)*511//160, 203 + (2*y+1)*307//96))
              for y in range(48) for x in range(80)]
    assert set(pixels) == {GOLD, INK}
    # Browse the saved copy while a different canvas is still unsaved.
    d.key("delete")
    d.click(913, 538)
    d.expect_text("viewer", "Image viewer", 0, channel="R")
    expect_pixels(d, "viewer-unsaved", {(650, 245): PAPER})
    d.key("pgdn")
    expect_pixels(d, "viewer-fit", {(420, 300): GOLD, (500, 260): GOLD, (650, 410): INK})
    d.click(934, 175)
    expect_pixels(d, "viewer-zoom", {(420, 300): INK, (500, 260): GOLD})
    d.key("left")
    expect_pixels(d, "viewer-left", {(500, 260): INK, (660, 350): GOLD})
    d.click(577, 377, (577, 300))
    expect_pixels(d, "viewer-pan", {(660, 350): INK})
    d.click(882, 175)
    expect_pixels(d, "viewer-reset", {(420, 300): GOLD})
    d.key("esc")
    expect_pixels(d, "viewer-back", {(650, 245): PAPER, (650, 410): PAPER})
    d.key("ctrl-z")
    expect_pixels(d, "viewer-undo", {(650, 245): GOLD, (650, 410): INK})
    print("PASS viewer fit, folder browse, 2x zoom, keyboard and drag pan, intact edits", flush=True)
    d.key("alt-f4")
    d.wait("close Paint")
    assert d.log().count("close Paint") == 1
    return pixels


def check_drawing(d, name, pixels):
    # With Files or Search behind Paint, its frame is offset by 26.
    samples = {(459 + (2*x+1)*511//160, 229 + (2*y+1)*307//96): pixels[y*80+x]
               for y in range(48) for x in range(80)}
    expect_pixels(d, name, samples)


def check_disk(image, pixels):
    # Decode the saved palette here and compare it to the original screen.
    # Reopening alone could hide a mistake shared by the writer and reader.
    data = image.read_bytes()
    header = b"! XPM2\n80 48 11 1\n"
    assert data.count(header) == 1
    rows = data.split(header, 1)[1].split(b"\0", 1)[0].splitlines()
    assert len(rows) == 11 + 48
    palette = {}
    for row in rows[:11]:
        key, rgb = row.split(b" c #")
        assert len(key) == 1 and len(rgb) == 6
        palette[key[0]] = tuple(bytes.fromhex(rgb.decode("ascii")))
    assert len(palette) == 11 and all(len(row) == 80 for row in rows[11:])
    assert [palette[c] for row in rows[11:] for c in row] == pixels


def persist(iso):
    with tempfile.TemporaryDirectory() as tmp:
        image = Path(tmp) / "test.raw"
        image.write_bytes(bytes(SIZE))
        with guest(iso, image, "paint") as d:
            d.boot()
            pixels = draw(d)
            assert not any(image.read_bytes())
            d.key("alt-1")
            d.expect_text("paint-files", "ridge.xpm", 1)
            d.key("home")
            d.key("f3")
            d.key("f3")
            d.key("ctrl-i")
            d.expect_text("paint-properties", "Properties", 2)
            d.expect_text("paint-properties", "Paint drawing (XPM2)", 1)
            d.expect_text("paint-properties", "Home has unsaved changes", 1)
            d.key("esc")
            d.key("ret")
            d.wait("drawing opened")
            check_drawing(d, "paint-reopen", pixels)
            d.key("alt-2")
            d.type("snapshot\n")
            d.wait("Home: saved")
            d.type("reboot\n")
            d.wait_reboot()
            d.wait("Home: restored")
            d.key("ctrl-spc")
            d.move(1100, 420)
            expect_pixels(d, "paint-pointer", {(1100, 420): (245, 242, 236)})
            d.type("ridge")
            d.expect_text("paint-search", "ridge.xpm", 2)
            d.expect_text("paint-search", "Paint drawing", 0, threshold=92)
            d.key("f3")  # Text excludes the drawing
            d.expect_text("paint-excluded", "No matches", 4)
            d.click(590, 237)  # Cycle to Paint
            d.move(1100, 420)
            d.expect_text("paint-filter", "Paint drawing", 0, threshold=92)
            d.key("f2")
            expect_pixels(d, "preview-paint", {(640,260): GOLD, (640,460): INK})
            assert d.log().count("drawing opened") == 1
            d.click(372, 172)  # Back
            d.move(1100, 420)
            d.expect_text("preview-return", "Paint drawing", 0, threshold=92,
                          region=(315,254,965,324))
            d.key("shift-f3")
            d.expect_text("paint-excluded-again", "No matches", 4)
            d.key("f3")
            d.key("ret")
            d.wait("drawing opened", 2)
            check_drawing(d, "paint-restored", pixels)
            # Submit a conflicting name with Enter held. The repeat must
            # not accept the resulting overwrite prompt in the same batch.
            d.key("alt-5")
            d.type("other")
            d.key("ctrl-s")
            d.type("ridge.xpm")
            d.repeat_key("ret")
            d.expect_text("held-enter", "Overwrite existing file?", 2)
            d.key("esc")
            d.key("alt-1")
            d.key("home")
            d.key("ctrl-i")
            d.expect_text("paint-safe", "Paint drawing (XPM2)", 1)
            d.expect_text("paint-safe", "Home saved to disk", 1)
            assert "ridge" not in d.log()
        check_disk(image, pixels)
    print("PASS Paint gestures, undo/redo, close veto, Properties, 3840 cells on disk and after reboot, Search type filters and held Enter", flush=True)


def compact(iso):
    with Desktop(iso, resolution=(800, 600), log_name="paint-small.log") as d:
        d.boot()
        d.key("alt-8")
        d.key("alt-right")
        d.move(80, 400)
        d.expect_text("paint-small", "80 x 48", 0, threshold=92)
        d.click(450, 270, (710, 270))
        expect_pixels(d, "paint-small-stroke", {(568, 270): INK})
        d.key("e")
        d.click(568, 270)
        d.move(120, 480)
        expect_pixels(d, "paint-small-erase", {(568, 270): PAPER, (600, 270): INK})
        d.key("v")
        d.key("shift-equal")
        d.expect_text("viewer-small", "Drag or arrows to pan", 0, threshold=92)
        d.key("0")
        d.expect_text("viewer-small-fit", "PgUp / PgDn", 0, threshold=92)
    print("PASS compact Paint snapped to minimum width, eraser and viewer")


if __name__ == "__main__":
    persist(sys.argv[1])
    compact(sys.argv[2])
