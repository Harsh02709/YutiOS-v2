"""Run the isolated early-close image and require a successful desktop boot."""
import sys

from boot import Guest

for firmware in (None, sys.argv[2]):
    mode = "UEFI" if firmware else "BIOS"
    with Guest(sys.argv[1], firmware, log_name=f"pipe-check-{mode}.log") as guest:
        guest.boot()
        assert guest.log().count("early reader exit released blocked sender, "
                                 "fresh pipe and frames checked") == 1, guest.log()
        print("PASS", mode, "reader exit, blocked writer and reuse")
