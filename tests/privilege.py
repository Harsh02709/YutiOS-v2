"""Observe a real CPL and CR3 transition using read-only GDB breakpoints."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

from boot import GDB_BOOT_TIMEOUT
from desktop import Desktop
from shutdown import check_duet


def sample_duet(guest, debugger, kernel_root):
    guest.type("run duet")
    guest.call("stop")
    # Break before the C prologue. RDI still points to the interrupt frame
    # even if the compiler moved the parameter in the optimized function.
    cmd = debugger + ["-ex", "hbreak *program_tick"]
    for _ in range(4):
        cmd += ["-ex", "continue", "-ex", "set $frameptr=(struct interrupt_frame *)$rdi",
                "-ex", 'printf "slice=%lx,%lx,%lx,%lx,%lx,%lx\\n",$cr3,$frameptr->vector,'
                       '$frameptr->cs,$frameptr->ss,$frameptr->rip,$frameptr->rsp']
    # The next desktop sample occurs after the synchronous launch returns.
    cmd += ["-ex", "disable breakpoints", "-ex", "thbreak *activity_sample", "-ex", "continue",
            "-ex", 'printf "desktop=%lx,%lx\\n",$cs,$cr3', "-ex", "detach"]
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) as gdb:
        try:
            # Only GDB can resume this paused guest. Wait for its first
            # continue so Enter cannot race the installation of the breakpoint.
            end = time.monotonic() + 10
            while not guest.call("query-status")["running"]:
                if gdb.poll() is not None:
                    raise AssertionError(gdb.communicate()[0])
                if time.monotonic() >= end:
                    raise TimeoutError("GDB did not resume the guest for duet")
                time.sleep(0.02)
            guest.key("ret")
            output, _ = gdb.communicate(timeout=20)
        except BaseException:
            gdb.kill()
            raise
    assert gdb.returncode == 0, output
    samples = [[int(n, 16) for n in row.split(",")] for row in
               re.findall(r"slice=([0-9a-f,]+)", output)]
    assert len(samples) == 4, output
    for root, vector, cs, ss, rip, rsp in samples:
        assert root and root != kernel_root and (vector, cs, ss) == (32, 0x33, 0x2b), output
        assert 0x400000 <= rip < 0x401000 and 0x403000 <= rsp <= 0x404000, output
    a, b, c, d = (sample[0] for sample in samples)
    assert a != b and a == c and b == d, output
    assert re.findall(r"desktop=([0-9a-f,]+)", output) == [f"8,{kernel_root:x}"], output
    check_duet(guest, "bios-duet")
    print("PASS four user PIT frames, alternating CR3 A/B/A/B and original desktop CR3 restored")


def verify(iso):
    image = Path(iso).resolve()
    with tempfile.TemporaryDirectory(prefix="yuti-") as tmp:
        sock = Path(tmp) / "debugger"
        flags = ("-S", "-gdb", f"unix:{sock},server=on,wait=off")
        with Desktop(image, extra_args=flags, log_name="privilege.log") as guest:
            debugger = ["gdb", "--batch", "-nx", "-iex", "set auto-load off",
                        str(image.with_suffix(".elf")), "-ex", f"target remote {sock}"]
            cmd = debugger.copy()
            for location in ("probe_enter", "0x400000", "probe_trap", "scheduler_init"):
                cmd += ["-ex", "thbreak *" + location, "-ex", "continue", "-ex",
                        'printf "sample=%lx,%lx,%lx,%lx,%lx\\n",$cs,$ss,$cr3,$rip,$rsp']
            cmd += ["-ex", "detach"]
            log = subprocess.run(cmd, capture_output=True, text=True, check=True, timeout=GDB_BOOT_TIMEOUT)
            records = [[int(n, 16) for n in row.split(",")] for row in
                       re.findall(r"sample=([0-9a-f,]+)", log.stdout)]
            assert len(records) == 4, (log.stdout, log.stderr)
            # The low two bits of CS give the privilege level. On trap entry
            # the CPU is already in ring 0, but CR3 still selects the user
            # page tables until the kernel explicitly restores its own.
            before, user, trap, after = records
            assert before[:2] == after[:2] == [8, 16], records
            assert user[:2] == [0x33, 0x2b] and user[3:] == [0x400000, 0x404000], records
            assert before[2] == after[2] and before[2] != user[2] == trap[2], records
            assert trap[0] == 8 and 0xffffc00000000000 < trap[4] < 0xffffc00008000000, records
            guest.boot()
            print("PASS CPL 0 to 3, private CR3, guarded supervisor stack and original CR3 restored")
            guest.key("alt-2")
            guest.move(90, 240)
            guest.type("run other\n")
            guest.expect_text("elf-refusal", "Use run hello, run duet, wc path or letters path")
            assert "user ELF exited" not in guest.log()
            for count in range(1, 4):
                guest.type("run hello\n")
                guest.wait("user ELF exited, frames recovered", count)
            guest.expect_text("elf-program", "Hello from ring 3 at tick")
            last = (326, 478, 900, 498)
            guest.type("wc nowhere\n")
            guest.expect_text("wc-missing", "wc: not found", region=last)
            guest.type("wc /docs\n")
            guest.expect_text("wc-directory", "wc: is a directory", region=last)
            assert guest.log().count("user ELF exited") == 3
            guest.type("write sample.txt one two three\nwc sample.txt\n")
            guest.wait("user ELF exited, frames recovered", 4)
            guest.expect_text("wc-short", "0 lines, 3 words, 13 bytes", region=last)
            guest.type("touch blank\nwc blank\n")
            guest.wait("user ELF exited, frames recovered", 5)
            guest.expect_text("wc-empty", "0 lines, 0 words, 0 bytes", region=last)

            # Build a maximum-length RAM file using the actual guest
            # clipboard. Doubling 3 bytes around a LF ten times gives 4095.
            guest.key("alt-5")
            guest.type("a\nb")
            for _ in range(10):
                for key in ("ctrl-a", "ctrl-c", "ctrl-end", "ret", "ctrl-v"):
                    guest.key(key)
            guest.key("ctrl-s")
            guest.type("full.txt\n")
            guest.key("alt-f4")
            guest.wait("close Notes")
            guest.type("wc full.txt\n")
            guest.wait("user ELF exited, frames recovered", 6)
            guest.expect_text("wc-full", "2047 lines, 2048 words, 4095 bytes", region=last)
            guest.type("run hello\n")
            guest.wait("user ELF exited, frames recovered", 7)
            guest.expect_text("elf-after-wc", "Hello from ring 3 at tick", region=last)
            guest.type("calc 73+8\n")
            guest.expect_text("elf-return", "= 81", region=last)
            assert guest.log().count("user ELF exited") == 7
            assert "full.txt" not in guest.log() and "one two three" not in guest.log()
            print("PASS seven ELF launches, refusal, empty and full wc inputs, isolation and shell return")
            guest.type("letters /docs\n")
            guest.expect_text("pipe-directory", "letters: is a directory", region=last)
            guest.type("letters nowhere\n")
            guest.expect_text("pipe-missing", "letters: not found", region=last)
            assert "pipe: waits=" not in guest.log()
            for n, (path, expected) in enumerate((
                ("sample.txt", "11 letters, 7 distinct, top e (3)"),
                ("full.txt", "2048 letters, 2 distinct, top a (1024)"),
                ("blank", "0 letters, 0 distinct"),
                ("full.txt", "2048 letters, 2 distinct, top a (1024)"),
            ), 1):
                guest.type(f"letters {path}\n")
                guest.wait("pipe: waits=", n)
                guest.expect_text(f"pipe-{n}", expected, region=last)
            waits = re.findall(r"pipe: waits=(\d+) frames recovered", guest.log())
            assert len(waits) == 4 and int(waits[1]) > 0 and int(waits[3]) > 0, waits
            assert "full.txt" not in guest.log() and "one two three" not in guest.log()
            print("PASS paired ELFs, pipe blocking, EOF, repeated full input and shell return")
            sample_duet(guest, debugger, before[2])
            guest.type("run hello\n")
            guest.wait("user ELF exited, frames recovered", 8)
            guest.expect_text("elf-after-duet", "Hello from ring 3 at tick", region=last)
            print("PASS single program launch after duet")


if __name__ == "__main__":
    verify(sys.argv[1])
