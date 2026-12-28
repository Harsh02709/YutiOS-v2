"""Exercise the guest clipboard through hardware input and the framebuffer."""
import sys

from desktop import Desktop


def workflow(iso):
    with Desktop(iso, log_name="clipboard.log") as d:
        d.boot()
        d.key("alt-5")
        d.type("sundial487")
        d.key("ctrl-a")
        d.key("ctrl-c")

        # Paste inside an unfinished command. The suffix must survive, with
        # the caret after the inserted text. Only Enter can execute it.
        d.key("alt-2")
        d.type("write draft.txt 9")
        d.key("left")
        d.key("ctrl-shift-v")
        d.type("0")
        d.key("end")
        d.expect_text("clipboard-command", "sundial48709")
        assert "terminal command complete" not in d.log()
        d.key("ret")
        d.wait("terminal command complete")
        d.key("ctrl-spc")
        d.key("ctrl-v")
        d.expect_text("clipboard-search", "draft.txt", 2)

        d.key("alt-2")
        d.type("vine234")
        d.key("ctrl-shift-c")
        d.key("ctrl-c")
        d.key("alt-5")
        d.key("ctrl-v")
        d.key("alt-4")
        d.type("12*345\n")
        d.expect_text("clipboard-result", "4140", 4)
        d.key("ctrl-c")
        d.key("alt-5")
        d.key("ctrl-v")
        d.expect_text("clipboard-note", "vine2344140")
        print("PASS cross-app copy and paste through Notes, Terminal, Search and Calculator",
              flush=True)

        d.type("\nx")
        d.key("ctrl-a")
        d.key("ctrl-x")
        d.key("alt-2")
        d.type("calc 2")
        d.key("ctrl-shift-v")
        d.type("+3\n")
        d.wait("terminal command complete", 2)
        d.expect_text("clipboard-blocked", "= 5")
        assert d.log().count("terminal command complete") == 2
        assert "sundial487" not in d.log() and "vine234" not in d.log()

        # Verify that a number can be pasted, then reset the disposable
        # guest. If the clipboard survived, we would calculate 28132+3.
        d.type("8132")
        d.key("ctrl-shift-c")
        d.key("ctrl-c")
        d.key("ctrl-shift-v")
        d.type("09")
        d.expect_text("clipboard-copy", "813209")
        d.call("system_reset")
        d.wait_reset()
        d.key("alt-2")
        d.type("calc 2")
        d.key("ctrl-shift-v")
        d.type("+3\n")
        d.wait("terminal command complete", 3)
        d.expect_text("clipboard-cleared", "= 5")
        print("PASS multiline rejection, no implicit command execution and reset")


if __name__ == "__main__":
    workflow(sys.argv[1])
