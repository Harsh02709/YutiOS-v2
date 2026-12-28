"""Drive exact and scoped Search through the desktop and shell."""
import sys

from desktop import Desktop


def workflow(iso):
    with Desktop(iso, log_name="search-queries.log") as d:
        d.boot()
        d.key("alt-2")
        d.type("write first.txt keyboard interrupts today\n")
        d.type("write second.txt keyboard and interrupts\n")
        d.type('search type:text in:home "keyboard interrupts"\n')
        d.wait("terminal command complete", 3)
        d.expect_text("search-terminal", "/home/Harsh/first.txt")
        d.key("alt-f4")
        d.wait("close Terminal")

        d.key("ctrl-spc")
        d.wait("focus Search")
        d.move(1100, 420)
        d.expect_text("search-empty", "Esc   Close", 0, threshold=92)
        d.type('"keyboard interrupts"')
        first = d.expect_text("search-phrase", "2 results", 0, threshold=92, similarity=0.995)
        # With the pointer outside Search, Preview and the accent bar
        # must both follow the keyboard selection.
        d.key("down")
        second = d.expect_text("search-selected", "Preview", 1, region=(848,335,936,368))
        amber = (255, 179, 107)
        assert first.getpixel((334,284)) == second.getpixel((334,346)) == amber
        assert second.getpixel((334,284)) != amber
        d.key("tab")
        d.expect_text("search-home", "first.txt", 2)
        d.expect_text("search-one", "1 result", 0, threshold=92, similarity=0.995)
        d.click(517, 237)  # Guides
        d.move(1100, 420)
        d.expect_text("search-guides", "docs/interrupts.txt", 2)
        d.click(890, 287)  # Preview the selected guide without opening Notes
        d.move(1100, 420)
        d.expect_text("preview-guide", "processor react")
        assert "document opened" not in d.log()
        d.repeat_key("esc")
        d.expect_text("preview-back", "docs/interrupts.txt", 2, region=(315,254,965,324))
        d.key("shift-tab")
        d.expect_text("search-home", "first.txt", 2)
        d.key("ret")
        d.wait("document opened")
        d.expect_text("search-opened", "keyboard interrupts today")
        assert "keyboard" not in d.log().split("desktop ready", 1)[1].lower()
        print("PASS shell phrases and file type, two scopes, mouse and keyboard selection, Notes")

        # The first body hit is below the fold. Home and End must scroll
        # inside the read-only preview, without editing the open document.
        d.key("ctrl-a")
        d.type("top of journal\n" + "row\n"*18 + "marker final paragraph")
        d.key("ctrl-s")
        d.key("alt-f4")
        d.wait("close Notes")
        d.key("ctrl-spc")
        d.key("ctrl-l")
        d.type("marker")
        d.expect_text("preview-match", "first.txt", 2)
        d.key("f2")
        d.expect_text("preview-hit", "final paragraph")
        d.key("home")
        d.expect_text("preview-top", "top of journal")
        d.key("end")
        d.expect_text("preview-end", "final paragraph")

        # Remove the selected path while it is being previewed. Enter
        # must not open the new first result.
        d.key("alt-2")
        d.type("write third.txt marker replacement\nrm first.txt\n")
        d.wait("terminal command complete", 5)
        d.key("ctrl-spc")
        d.expect_text("preview-missing", "This file is no longer in the results", 1, threshold=92)
        d.key("ret")
        d.key("esc")
        d.expect_text("preview-remaining", "third.txt", 2)
        assert d.log().count("document opened") == 1
        d.key("f2")
        d.repeat_key("ret")
        d.wait("document opened", 2)
        d.expect_text("preview-open", "marker replacement")
        d.key("alt-f4")
        d.wait("close Notes", 2)  # A leaked Enter would cause a dirty close veto
        assert "marker" not in d.log()
        print("PASS Search preview, match positioning, scrolling, deletion, Back and Open")

        d.key("ctrl-spc")
        d.key("ctrl-l")
        d.type("in:docs keybaord")
        d.expect_text("search-typo", "Enter   Try suggestion", 0, threshold=77)
        d.key("ret")
        d.expect_text("search-corrected", "in:docs Keyboard", 1)
        d.expect_text("search-corrected", "docs/interrupts.txt", 2)
        d.key("ctrl-l")
        # second.txt already contains keyboard. Use another word found
        # only in the guide so an in:home miss cannot have a candidate.
        d.type("in:home proecssor")
        d.expect_text("search-hidden", "in:home proecssor", 1)
        d.expect_text("search-hidden", "Try a shorter word", 1, threshold=92)
        # Add a matching candidate in the active scope without touching
        # the query. The old miss must be invalidated on return.
        d.key("alt-2")
        d.type("write bird.txt processor lesson\n")
        d.wait("terminal command complete", 6)
        d.type("index\n")
        d.wait("terminal command complete", 7)
        d.expect_text("index-size", "bytes for postings and file pointers")
        d.key("ctrl-spc")
        d.expect_text("search-hint", "Enter   Try suggestion", 0, threshold=77)
        d.click(640, 415)
        d.move(1100, 420)
        d.expect_text("search-accepted", "bird.txt", 2)
        assert "keybaord" not in d.log() and "proecssor" not in d.log()
        print("PASS offline spelling, filters, cache invalidation, mouse acceptance and index size")


if __name__ == "__main__":
    workflow(sys.argv[1])
