"""Use the on-screen scientific keypad and match the guest display glyphs."""
import sys

from desktop import Desktop


def workflow(iso, resolution):
    width, height = resolution
    with Desktop(iso, resolution=resolution, log_name=f"calc-{width}.log") as d:
        d.boot()
        d.key("alt-4")
        d.wait("focus Calculator")
        x = (width - 410) // 2
        y = max(40, (height - 44 - 478) // 2) + 38
        w, h = 386, min(height - 162, 440)
        display = (x + 12, y + 40, x + 398, y + 102)

        # Aim at the centers of seven columns and six rows. The keypad
        # gets shorter on the 800x600 guest.
        def key(column, row):
            d.click(x + 12 + (2*column+1)*(w+5)//14 - 2,
                    y + 140 + (2*row+1)*(h-147)//12 - 2)

        def result(name, expected):
            d.expect_text(name, expected, 4, similarity=0.985, region=display)

        def angle(name, unit):
            d.expect_text(name, unit, 0, threshold=90, region=display)

        d.click(x+158, y+19)  # Scientific
        angle("science-radians", "RAD")
        key(2, 5)  # Deg
        angle("science-degrees", "DEG")
        key(0, 0)  # sin(
        key(5, 4)  # 3
        key(3, 5)  # 0
        key(4, 1)  # )
        key(6, 5)  # =
        d.move(80, 200)
        result("science", "0.5")
        d.expect_text("science", "sin(30)", 1, threshold=95, region=display)
        key(0, 1)  # asin wraps the previous result
        d.key("ret")
        result("science-inverse", "30")
        d.key("ctrl-d")
        angle("science-toggle", "RAD")
        d.key("ret")
        result("science-inverse-rad", "0.523599")

        d.click(x+350, y+19)  # the two most recent entries use different units
        d.expect_text("science-history", "RAD", 0, threshold=90,
                      region=(x+12, y+140, x+94, y+185))
        d.expect_text("science-history", "DEG", 0, threshold=90,
                      region=(x+12, y+188, x+94, y+236))
        d.click(x+130, y+209)
        angle("science-recall", "DEG")
        d.key("ret")
        result("science-recalled", "30")
        d.type("tan(90)\n")
        d.expect_text("science-pole", "Undefined tangent", 4, channel="R", region=display)
        d.key("esc")
        key(1, 2)  # log(
        d.type("1000)\n")
        result("science-log", "3")
        d.type("ln(exp(2))\n")
        result("science-exp", "2")
        d.key("esc")
        d.click(x+253, y+19)  # Programmer
        d.click(x+224, y+118)  # 8-bit
        d.click(x+363, y+194+3*(h-201)//12-2)  # NOT
        d.type("1\n")
        d.move(80, 200)
        result("programmer-8", "254")
        forms = (x+12, y+136, x+398, y+188)
        d.expect_text("programmer-8", "11111110", region=forms, similarity=0.99)
        d.expect_text("programmer-oct", "376", region=forms, similarity=0.99)
        d.key("ctrl-w")
        d.key("ret")
        result("programmer-16", "65534")
        d.expect_text("programmer-16", "FFFE", region=forms, similarity=0.99)
        d.click(x+350, y+19)
        d.expect_text("programmer-history", "8 bit", 0, threshold=90,
                      region=(x+12, y+188, x+94, y+236))
        d.click(x+130, y+209)
        d.key("ret")
        result("programmer-recalled", "254")
        d.click(x+240, y+176)  # Copy the binary literal
        d.key("alt-5")
        d.key("ctrl-v")
        d.expect_text("programmer-paste", "0b11111110")
        d.key("alt-4")
        d.key("esc")
        d.type("0x81")
        d.click(x+239, y+194+7*(h-201)//12-2)  # <<
        d.type("1\n")
        d.move(80, 200)
        result("programmer-shift", "2")
        d.key("ctrl-w")
        d.key("ctrl-w")
        d.key("ret")
        result("programmer-32", "258")
        d.expect_text("programmer-32", "00000000000000000000000100000010", region=forms)
        print(f"PASS {d.mode} Programmer widths, conversions, history, clipboard and shift", flush=True)

        d.key("alt-2")
        d.type("calc sin(30)\n")
        d.wait("terminal command complete")
        d.expect_text("science-terminal", "= -0.988032")
        print(f"PASS {d.mode} scientific keypad, units, inverse, history, domain, logs and shell radians",
              flush=True)


if __name__ == "__main__":
    workflow(sys.argv[1], (1280, 720))
    workflow(sys.argv[2], (800, 600))
