"""Exercise opt-in Home snapshots in QEMU using only throwaway raw files."""
from pathlib import Path
import os
import sys
import tempfile
import zlib

from desktop import Desktop

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from scripts.home import SIZE, drive_args, open_home


SLOT = 1024 * 1024
SECTOR = 512


def guest(iso, image, name, **identity):
    return Desktop(iso, extra_args=drive_args(image, **identity),
                   log_name=f"storage-{name}.log")


def check_refusal(iso, image, name, status, **identity):
    before = image.read_bytes()
    with guest(iso, image, name, **identity) as d:
        d.boot()
        d.wait(f"Home: {status}")
        d.key("alt-2")
        d.type("write test refuse483\nsnapshot\n")
        d.wait("terminal command complete", 2)
        assert "Home: saved" not in d.log(), d.log()
    assert image.read_bytes() == before, f"{name} disk was modified"


def find_note(d, term, name):
    d.key("ctrl-spc")
    d.type(term)
    d.expect_text(f"storage-{name}-search", "draft/entry.txt", 2)
    opened = d.log().count("document opened")
    d.key("ret")
    d.wait("document opened", opened + 1)
    d.expect_text(f"storage-{name}-note", term)
    assert term not in d.log(), "private file content leaked to serial"


def save_and_reboot(iso, image):
    with guest(iso, image, "save") as d:
        d.boot()
        d.wait("Home: blank")
        d.key("alt-1")
        d.key("ctrl-shift-n")
        d.type("draft\n")
        d.key("ret")
        d.key("ctrl-n")
        d.type("entry.txt\n")
        d.wait("document opened")
        d.type("sundial487")
        d.key("ctrl-s")
        d.key("alt-f4")
        d.wait("close Notes")
        d.expect_text("storage-files", "In RAM", 0)
        d.click(375, 430)  # Files > Storage
        d.wait("focus Settings")
        d.expect_text("storage-ready", "Home storage", 4)
        d.key("esc")
        d.expect_text("preset-ready", "Save preset", 1)
        d.click(830, 288)  # Sage
        d.click(830, 426)  # 12-hour clock
        d.click(830, 472)  # Dock motion off
        d.click(675, 240)  # Wallpaper
        d.expect_text("preset-paper", "Midnight", 1)
        d.click(816, 384)
        d.key("esc")
        # Both pages have a Save preset button. Wait for the Preferences
        # controls before sampling the newly applied wallpaper.
        dark = d.expect_text("preset-night", "Dock motion", 1)
        assert max(dark.getpixel((100,90))) < 95
        d.click(842, 530)  # Save preset to RAM
        d.move(1070, 565)
        d.expect_text("preset-saved", "Saved in Home.", 0)
        d.click(830, 426)
        d.move(1070, 565)
        d.expect_text("preset-changed", "24 hours", 1)
        d.key("ctrl-o")
        d.expect_text("preset-reloaded", "12 hours", 1)
        d.click(837, 240)
        d.expect_text("storage-preset", "Home storage", 4)
        assert not any(image.read_bytes()), "RAM save unexpectedly wrote the disk"
        d.click(817, 516)  # Save snapshot
        d.wait("Home: saved")
        d.move(1070, 565)
        d.expect_text("storage-saved", "Snapshot #1", 1, channel="G")
        d.key("alt-2")
        d.type("disk\nwrite /temp/skip transient835\n")
        # Only the explicit snapshot should survive, even for files in Home.
        d.type("write draft/entry.txt unsaved172\nreboot\n")
        d.wait_reboot()
        d.wait("Home: restored")
        d.key("alt-7")
        d.move(1070, 565)
        d.expect_text("preset-restored", "12 hours", 1)
        restored = d.expect_text("preset-restored", "Off", 1, region=(748,427,875,466))
        assert restored.crop((0,36,200,300)).tobytes() == dark.crop((0,36,200,300)).tobytes()
        assert restored.getpixel((804,262)) == (173,213,182)
        # The selected color has an ivory halo outside its swatch.
        assert restored.getpixel((818,262)) == (245,242,236)
        d.key("alt-f4")
        d.wait("close Settings")
        find_note(d, "sundial487", "restored")

        d.key("alt-2")
        d.type("write /temp/skip transient835\nwrite draft/entry.txt lantern239\nsnapshot\n")
        d.wait("Home: saved", 2)
        d.type("reboot\n")
        d.wait_reboot(2)
        d.wait("Home: restored", 2)
        find_note(d, "lantern239", "latest")

    data = image.read_bytes()
    for slot in (0, 1):
        start = slot * SLOT
        header = data[start:start + SECTOR]
        assert header[:8] == b"YUTIHOME"
        assert int.from_bytes(header[12:16], "little") == slot + 1
        assert zlib.crc32(header[:-4]) == int.from_bytes(header[-4:], "little")
        length = int.from_bytes(header[16:20], "little")
        payload = data[start + SECTOR:start + SECTOR + length]
        assert zlib.crc32(payload) == int.from_bytes(header[20:24], "little")
    assert b"sundial487" in data[:SLOT] and b"lantern239" in data[SLOT:]
    assert b"transient835" not in data and b"unsaved172" not in data
    preset = (b"Yuti preferences v2\naccent=sage\nlarge_pointer=off\n"
              b"mouse_speed=1\nclock_24=off\ndock_motion=off\npaper=midnight\n")
    assert preset in data[:SLOT] and preset in data[SLOT:]
    print("PASS explicit preset, RAM-only save, reload, snapshot, reboot and restored controls")
    print("PASS explicit Home snapshots, two reboots, offline Search and Notes", flush=True)


def corrupt_payload(image, slot):
    # Damage a payload byte, leaving the committed header intact.
    data = bytearray(image.read_bytes())
    data[slot * SLOT + SECTOR] ^= 1
    image.write_bytes(data)


def check_launcher():
    def refuse():
        try:
            fd = open_home()
        except (OSError, ValueError):
            return
        os.close(fd)
        raise AssertionError("unsafe image was accepted")

    cwd = Path.cwd()
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        try:
            os.chdir(tmp)
            name = Path(".local/home.img")
            os.close(open_home())
            assert name.stat().st_size == SIZE and not any(name.read_bytes())
            name.write_bytes(b"keep")
            refuse()
            assert name.read_bytes() == b"keep"
            name.write_bytes(b"x" * SIZE)
            os.close(open_home())
            link = Path("other")
            os.link(name, link)
            refuse()
            name.unlink()
            name.symlink_to(link.absolute())
            refuse()
            assert link.read_bytes() == b"x" * SIZE
            name.unlink()
            os.mkfifo(name)
            refuse()
            name.unlink()
            Path(".local").rename("data")
            Path(".local").symlink_to("data")
            refuse()
            assert not name.exists()
        finally:
            os.chdir(cwd)
    print("PASS launcher creation, reuse and refusal of unsafe files", flush=True)


def workflow(iso):
    check_launcher()
    with tempfile.TemporaryDirectory(dir=Path(iso).resolve().parent) as tmp:
        image = Path(tmp) / "test.img"
        image.write_bytes(bytes(SLOT))
        check_refusal(iso, image, "capacity", "rejected")
        image.write_bytes(bytes(2 * SLOT))
        check_refusal(iso, image, "model", "rejected", model="YUTI TEST")
        check_refusal(iso, image, "serial", "rejected", serial="YUTI-HOME-0002")
        print("PASS wrong capacity, model and serial remain untouched", flush=True)

        save_and_reboot(iso, image)
        # A sound newer format must not be overwritten by an older guest.
        original = image.read_bytes()
        newer = bytearray(original)
        newer[SLOT + 8] = 2
        crc = zlib.crc32(newer[SLOT:SLOT + SECTOR - 4])
        newer[SLOT + SECTOR - 4:SLOT + SECTOR] = crc.to_bytes(4, "little")
        image.write_bytes(newer)
        check_refusal(iso, image, "future", "incompatible")
        image.write_bytes(original)
        corrupt_payload(image, 1)
        before = image.read_bytes()
        with guest(iso, image, "recovery") as d:
            d.boot()
            d.wait("Home: recovered")
            find_note(d, "sundial487", "recovered")
        assert image.read_bytes() == before, "recovery changed the disk without a snapshot"
        corrupt_payload(image, 0)
        check_refusal(iso, image, "damaged", "damaged")
        print("PASS recovery from one bad slot and no writes with both slots damaged")


if __name__ == "__main__":
    workflow(sys.argv[1])
