"""Verify that firmware-specific ACPI shutdown actually exits QEMU."""
import re
import sys

from desktop import Desktop


def check_duet(guest, name):
    guest.wait("duet: PIT switches=")
    # Check the last output line against the actual switch count from
    # this boot. Timer interrupts can change the count between runs.
    last = (326, 478, 900, 498)
    guest.expect_text(name, "Duet AB   /   Ring 3   /   PIT switches", region=last)
    log = guest.log()
    records = re.findall(r"duet: PIT switches=(\d+) slices=(\d+)/(\d+) frames recovered", log)
    assert len(records) == 1, log
    switches, a, b = map(int, records[0])
    assert switches >= 8 and min(a, b) >= 4, records
    guest.expect_text(name, f"Duet AB   /   Ring 3   /   PIT switches {switches}", region=last)


def shutdown(iso, firmware=None):
    with Desktop(iso, firmware) as guest:
        guest.boot()
        assert "Home: RAM only" in guest.log(), guest.log()
        guest.key("alt-2")
        guest.wait("focus Terminal")
        guest.move(90, 240)
        guest.type("run hello\n")
        guest.wait("user ELF exited, frames recovered")
        guest.expect_text("uefi-hello" if firmware else "bios-hello",
                          "Hello from ring 3 at tick", region=(326, 478, 900, 498))
        guest.type("wc /docs/memory.txt\n")
        guest.wait("user ELF exited, frames recovered", 2)
        guest.expect_text("uefi-wc" if firmware else "bios-wc",
                          "0 lines, 18 words, 124 bytes", region=(326, 478, 900, 498))
        guest.type("letters /docs/memory.txt\n")
        guest.wait("pipe: waits=")
        guest.expect_text("uefi-pipe" if firmware else "bios-pipe",
                          "105 letters, 21 distinct, top a (14)", region=(326, 478, 900, 498))
        guest.type("run duet\n")
        check_duet(guest, "uefi-duet" if firmware else "bios-duet")
        guest.type("run hello\n")
        guest.wait("user ELF exited, frames recovered", 3)
        guest.expect_text("uefi-return" if firmware else "bios-return",
                          "Hello from ring 3 at tick", region=(326, 478, 900, 498))
        guest.type("shutdown\n")
        status = guest.proc.wait(timeout=10)
        log = guest.log()
        assert status == 0 and "[PANIC]" not in log, log
        assert log.count("user ELF exited") == 3, log
        assert "Shutdown via QEMU PC ACPI" in log, log
        print(log, end="")
        print("PASS QEMU", "UEFI" if firmware else "BIOS", "boot, hello, wc, pipe, duet, return and shutdown")


if __name__ == "__main__":
    shutdown(*sys.argv[1:])
