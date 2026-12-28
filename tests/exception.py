"""Check both x86 exception stack layouts in disposable, offline QEMU guests."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

from boot import GDB_BOOT_TIMEOUT


def test_exception(iso, instruction, vector, error, filename, address=None):
    iso = Path(iso).resolve()
    elf = iso.with_suffix(".elf")
    log = iso.with_name(filename)
    log.write_text("")
    with tempfile.TemporaryDirectory(prefix="yuti-") as tmp:
        sock = Path(tmp) / "gdb"
        cmd = ["sh", "scripts/qemu.sh", "-cdrom", str(iso), "-display", "none",
               "-serial", f"file:{log}", "-monitor", "none", "-no-reboot", "-S",
               "-gdb", f"unix:{sock},server=on,wait=off"]
        with subprocess.Popen(cmd) as qemu:
            try:
                deadline = time.monotonic() + 5
                while not sock.exists():
                    if qemu.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError("QEMU GDB socket unavailable")
                    time.sleep(0.02)

                # A hardware breakpoint leaves the guest code untouched until the
                # first idle call, after platform_init and the timer smoke check.
                target = []
                if address:
                    target = ["-ex", f"set $rcx = {address}",
                              "-ex", 'printf "fault-address=%lx\\n", $rcx']
                trigger = ("set $rip = $rcx" if instruction is None else
                           f"set {{unsigned short}}$rip = {instruction}")
                result = subprocess.run([
                    "gdb", "--batch", "-nx", "-iex", "set auto-load off", str(elf),
                    "-ex", f"target remote {sock}",
                    "-ex", "hbreak *platform_idle", "-ex", "continue",
                    "-ex", "set $rax = 0x11228000",
                    "-ex", "set $r15 = 0x55667788",
                    *target, "-ex", trigger,
                    "-ex", 'printf "fault-ip=%lx\\n", $rip',
                    "-ex", "detach",
                ], check=True, timeout=GDB_BOOT_TIMEOUT, text=True, stdout=subprocess.PIPE)
                fault_ip = re.search(r"fault-ip=([0-9a-f]+)", result.stdout)
                fault_address = re.search(r"fault-address=([0-9a-f]+)", result.stdout)
                if not fault_ip or (address and not fault_address):
                    raise RuntimeError(result.stdout)
                cr2 = f" cr2={fault_address[1]}\n" if address else " cr2="
                deadline = time.monotonic() + 5
                while time.monotonic() < deadline:
                    serial = log.read_text(errors="replace")
                    panic = f"[PANIC] exception vector={vector} error={error:x} rip={fault_ip[1]} "
                    if (serial.count("kernel entry") == 1 and "timer live, kernel ready" in serial
                            and "rax=11228000 " in serial and "r15=55667788" in serial
                            and panic in serial and cr2 in serial):
                        print(f"PASS QEMU exception vector {vector} error={error:x} at {fault_ip[1]}")
                        return
                    if qemu.poll() is not None:
                        break
                    time.sleep(0.02)
                raise RuntimeError(f"Expected vector {vector} panic at {fault_ip[1]}\n{serial}")
            finally:
                if qemu.poll() is None:
                    qemu.terminate()
                    try:
                        qemu.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        qemu.kill()


if __name__ == "__main__":
    # UD2 (#UD) has no hardware error word. MOV DS, AX with an out-of-range
    # selector (#GP) pushes the invalid selector as a hardware error word.
    test_exception(sys.argv[1], 0x0b0f, 6, 0, "exception.log")
    test_exception(sys.argv[1], 0xd88e, 13, 0x8000, "exception-gp.log")

    # Use the live desktop drawing buffer. MOV [RCX], AL and MOV AL, [RCX]
    # fault on the lower and upper guards. An instruction fetch from the
    # buffer itself must report both present and instruction-fetch bits.
    pixels = "(unsigned long)'render.cpp'::pixels"
    test_exception(sys.argv[1], 0x0188, 14, 2, "exception-lower.log", f"{pixels} - 1")
    test_exception(sys.argv[1], 0x018a, 14, 0, "exception-upper.log",
                   f"{pixels} + ((width * height * 4 + 4095) & -4096)")
    test_exception(sys.argv[1], None, 14, 0x11, "exception-nx.log", pixels)

    # The cooperative Clock worker owns the first non-desktop stack. Probe
    # its low guard from the desktop stack so #PF itself has space to run.
    stack = "(unsigned long)'workers.c'::workers[1].stack"
    test_exception(sys.argv[1], 0x0188, 14, 2, "exception-stack.log", f"{stack} - 1")
