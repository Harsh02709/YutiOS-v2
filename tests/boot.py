"""Boot a fresh offline QEMU guest. Timeouts or incomplete serial output fail."""
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time


if not __debug__:
    raise SystemExit("Guest tests require assertions. Disable PYTHONOPTIMIZE and omit -O.")

# TCG can spend most of a cold boot or a reset in firmware on shared hosts.
# A GDB batch that resumes a paused machine includes this same boot phase.
FIRMWARE_TIMEOUT = 45
GDB_BOOT_TIMEOUT = FIRMWARE_TIMEOUT + 15


# QMP (QEMU Machine Protocol) controls the VM. The kernel writes its own
# progress to the serial log. A QMP reply confirms that QEMU accepted an
# action, so wait for a guest marker or a screen change to check its effect.
class Guest:
    def __init__(self, iso, firmware=None, *, extra_args=(), log_name=None):
        self.iso = Path(iso).resolve()
        self.out = self.iso.parent
        self.firmware = firmware
        self.extra_args = extra_args
        self.serial = self.out / (log_name or ("uefi.log" if firmware else "serial.log"))

    def __enter__(self):
        # Linux limits Unix socket paths to 107 bytes. Nested package builds
        # can exceed that even with an ordinary checkout path.
        self.tmp = tempfile.TemporaryDirectory(prefix="yuti-")
        path = Path(self.tmp.name) / "qmp"
        self.serial.write_text("")
        cmd = ["sh", "scripts/qemu.sh", "-cdrom", str(self.iso), "-display", "none",
               "-serial", f"file:{self.serial}", "-qmp", f"unix:{path},server=on,wait=off"]
        if self.firmware:
            cmd += ["-drive", f"if=pflash,format=raw,readonly=on,file={self.firmware}"]
        cmd.extend(self.extra_args)
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(10)
        self.proc = subprocess.Popen(cmd)
        try:
            for _ in range(200):
                try:
                    self.sock.connect(str(path))
                    break
                except (FileNotFoundError, ConnectionRefusedError):
                    self.check()
                    time.sleep(0.05)
            self.stream = self.sock.makefile("rb")
            self.read_greeting()
            self.call("qmp_capabilities")
            return self
        except BaseException:
            self.__exit__()
            raise

    def __exit__(self, *args):
        if hasattr(self, "stream"):
            self.stream.close()
        self.sock.close()
        if self.proc.poll() is None:
            self.proc.terminate()
            self.proc.wait(timeout=5)
        self.tmp.cleanup()

    def log(self):
        return self.serial.read_text(errors="replace")

    def check(self):
        if self.proc.poll() is not None or "[PANIC]" in self.log():
            raise RuntimeError(f"guest failed: {self.proc.returncode}\n{self.log()}")

    def wait(self, marker, count=1, timeout=15):
        # A reboot appends to the same log. Count occurrences so an earlier
        # "desktop ready" cannot satisfy the wait for a new boot.
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            self.check()
            if self.log().count(marker) >= count:
                return
            time.sleep(0.04)
        raise TimeoutError(f"waiting for {marker!r}\n{self.log()}")

    def read_greeting(self):
        # With wait=off, QEMU can send RESUME before the greeting. Limit
        # early events so a busy monitor cannot keep startup waiting forever.
        for _ in range(16):
            line = self.stream.readline()
            if not line:
                raise RuntimeError(f"{self.iso.name}: EOF before QMP greeting")
            msg = json.loads(line)
            if isinstance(msg, dict):
                if isinstance(msg.get("QMP"), dict):
                    return
                if isinstance(msg.get("event"), str):
                    continue
            raise RuntimeError(f"{self.iso.name}: unexpected QMP greeting {msg!r}")
        raise TimeoutError(f"{self.iso.name}: too many events before QMP greeting, last {msg!r}")

    def call(self, cmd, **args):
        # With one command outstanding, skip unsolicited events until its
        # reply arrives. The tour recorder serializes calls for this reason.
        self.sock.sendall(json.dumps({"execute": cmd, "arguments": args}).encode() + b"\n")
        while True:
            msg = json.loads(self.stream.readline())
            if "error" in msg:
                raise RuntimeError(msg)
            if "return" in msg:
                return msg["return"]

    def wait_kernel(self, count=1):
        self.wait("kernel entry", count, timeout=FIRMWARE_TIMEOUT)

    def boot(self):
        self.wait_kernel()
        self.wait("timer live, kernel ready")
        self.wait("desktop ready")
        for token in ["kernel entry", "memory ready:", "paging ready: 4 levels",
                      "blocked pipe reader recovered EOF after writer timeout",
                      "user program fault and PIT timeout recovered after preemption",
                      "ring 3 probe passed: ticks, rejected call, exit, RX, NX, guard, supervisor, HLT, cleanup",
                      "scheduler ready: cooperative", "framebuffer ", "keyboard=ready",
                      "mouse=wheel", "GDT TSS IDT PIC ready"]:
            assert token in self.log(), self.log()
        assert self.log().count("kernel entry") == 1


if __name__ == "__main__":
    with Guest(*sys.argv[1:]) as guest:
        guest.boot()
        assert "Home: RAM only" in guest.log(), guest.log()
        print(guest.log(), end="")
        print("PASS QEMU boot")
