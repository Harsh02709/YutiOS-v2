# Desktop walkthrough

Use `make run` with a graphical QEMU install. On a headless host use
`make test-integration` and inspect the captures in build/debug.

1. Watch the Y splash and sketched landscape. Click Terminal in the dock
   or use Ctrl+T. Type `sysinfo`, `memory`, `help` and `calc 2+3*4`.
2. Use Alt+4, enter `sqrt(144)` and press Enter. Switch modes with Tab.
   Drag the title bar or resize at the lower right. Try Alt+Tab, Alt+M
   (minimize), the dock (restore), Alt+Enter (maximize) and Alt+F4 (close).
3. Alt+1 opens Files. Ctrl+Shift+N creates a folder. Type `draft`, Enter,
   then Enter to open the selection. Ctrl+N creates a file. Type `entry.txt`
   then Enter. In Notes type `a field journal` and on a second line type
   `sundial487`. Save with Ctrl+S and close Notes.
4. Ctrl+Space opens Search. Type `sundial487`. Select a result with arrows,
   then Enter to open the saved text. Esc clears a query or closes Search.
5. Alt+6 opens live System information. Alt+7 changes session preferences.
   The Yuti menu at top left and Alt+Space show app and power controls.
   Finish using Terminal's `reboot` or `shutdown`. RAM files are temporary.

For a recording use the host's window recorder on QEMU only. Start before
boot, use disposable test content and capture the steps above. No playback
or special demonstration mode is built into the guest.

For a second run, follow the [Home snapshot walkthrough](STORAGE.md).
The optional storage test saves a note, reboots, reopens it through Search
and recovers the older version after damaging the newer one.

## Record a guest tour

With FFmpeg and its libx264 encoder installed, run
`make -j4 MODE=release record` from the configured checkout. The script
saves `build/release/demo.mp4`, a silent 1280×720 capture at 12 frames
per second. Run it separately from other tests in the same build folder.

The [recorder](../tests/record.py) boots a new RAM-only guest and captures
its framebuffer through QMP. It sends keyboard and mouse input to run
`hello`, analyze the sample file from [the quick tour](QUICKSTART.txt),
snap Calculator beside Terminal, search by content, inspect Notes, draw a
mountain ridge in Paint and change the wallpaper. Text and pixel checks
guard the main transitions. Timing follows the host and VM.

![Notes analyzes the file created by the Terminal command](screenshots/note-analysis.png)

## Move text between apps

1. Open Calculator, enter `12*345` and press Enter. Use **Copy** or Ctrl+C.
2. Press Alt+5 for Notes and paste with Ctrl+V. Check for `4140`.
   Select with Ctrl+A and copy or cut with Ctrl+C or Ctrl+X.
3. In Terminal use Ctrl+Shift+V to insert text at the caret. Enter runs
   the command. Ctrl+Shift+C copies the full command line. Ctrl+C still
   cancels the line. Only printable single-line text can be pasted here.
4. In Search, Ctrl+V pastes at the end of the query. A reboot clears the
   guest text clipboard. Files keeps its own path for copy and move.

## Find a phrase

Search for `"keyboard interrupts"`. Use Tab and Shift+Tab or click
**All**, **Home** or **Guides**. A filter with no words lists the files
in that location. Up and Down select a result and Enter opens it. Esc
clears the query and filter. A second Esc closes Search.

![A phrase in an indexed guide and a user note](screenshots/search.png)

In Terminal, try `search in:docs "keyboard interrupts"` and
`search in:home`. Quotes match contiguous text, including punctuation and
spaces. Outside quotes, words are prefixes. Matching ignores ASCII case.
Search commands stay out of command history. The terminal can still show
them in scrollback during the session.

## Inspect open applications

Ctrl+Shift+Esc opens Task Manager in System. Use the arrows to select an
app and Enter to bring it forward. Delete requests a normal close. Try
this with an edited note minimized using Alt+M. Cancel the discard prompt
to verify the note is still present.

Press W to switch between applications and kernel workers. Tab takes you
back to Overview, where P toggles Activity. Move the mouse and watch the
input interrupt rate change. The memory bar shows allocated physical
frames as a share of all frames managed by the kernel. The eight desktop
apps share kernel memory, so the bar reports system-wide usage.

## Clock, calendar and daily notes

Click the time in the top bar or press **Alt+C**. Tab and Shift+Tab cycle
through Calendar, Stopwatch, Timer and Alarm. Esc closes the panel. Alt+7 opens
Settings, where Clock switches between 12-hour and 24-hour time.

- Use the arrow keys to move by day or week. Page Up and Page Down change
  months. Home or **Today** follows the current date again.
- Select a day and press Enter or click **New note**. This creates an empty
  Home file named YYYY-MM-DD.txt if necessary and opens it in Notes. Save
  your edits with Ctrl+S. A dot marks the file on the calendar. Reopening
  the day uses the same file. Its contents are searchable. Like any Home
  file it requires an explicit snapshot on the optional disk to persist.
- Space starts, pauses or resumes a duration. R resets it. L records a
  stopwatch split. The last three splits are shown. Before starting the
  timer or while paused, choose a preset or use Left/Right for seconds
  and Up/Down for minutes. Changing the duration resets progress.
- Switch to another app. Elapsed time keeps advancing. A finished timer
  shows one notification even when the panel is closed. Restarting the
  OS clears both durations.

![The native Calendar panel on an 800 by 600 QEMU desktop](screenshots/calendar.png)

## Snap a pair of windows

Use **Alt+Left** and **Alt+Right** or drag a title bar to either edge.
Release over the highlighted preview. **Alt+Up** or a drop at the top
maximizes. **Alt+Down** returns to the previous placement. Repeat it to
leave a side snap, or press the same side shortcut twice. Dragging a
snapped title detaches it. At small resolutions minimum widths take
priority and the two clients can overlap.

## Draw and inspect a file

1. Open Paint with **Alt+8**. Use P for pencil, L for line, R for an
   outline rectangle, F for flood fill or E for erase. Drag across the
   canvas and release to commit a stroke. Brackets change brush width.
   Select a swatch or use Ctrl+click to pick from the picture.
2. Delete clears the canvas. Ctrl+Z undoes a gesture and Ctrl+Y redoes
   it. Ctrl+S saves a drawing, Ctrl+Shift+S saves a copy and Ctrl+O opens
   one. Save As appends .xpm when needed. Open looks for the exact name
   before adding the suffix, so renamed drawings still work.
3. In Files use the Name and Size headings or F3 to change sort order.
   Folders stay first. Select the new file, then use **Info** or Ctrl+I
   for its full path, type, size, access and Home status. Esc dismisses.
4. Reopen the drawing with Enter. To keep it across boots, save a Home
   snapshot on the optional disk. Search for the filename after restart.

![A skyline drawn through emulated mouse input in Paint](screenshots/paint.png)

## Scientific calculations and viewing drawings

Use Alt+4 and select Scientific. Click Deg and enter `sin(30)` to get
0.5. Click asin and equals to get 30. Ctrl+D switches to radians and
reopens the last trigonometric expression. Press Enter to get 0.523599.
History lists both units. Selecting an entry restores its mode and unit.
Terminal's `calc` always uses radians.

In Paint press V or click View. Page Up and Page Down browse saved
drawings in the current folder. An untitled canvas starts in Home.
Zoom with the wheel or + and - to 2×, 4× or 8×. Drag or use the arrows
to pan and press 0 to fit. Esc returns to the canvas with its undo
history. Edit file explicitly loads a preview after checks for unsaved
edits and changes to the file.

## Run the bundled programs

Open Terminal with Alt+2. Type `run hello` twice. Each response includes
the program's current privilege level and the tick count. Try
`run other` to see the supported-program message. Then `calc 73+8`
checks that control returned to the command prompt.

Type `write sample.txt one two three`, then `wc sample.txt`. Expect
`0 lines, 3 words, 13 bytes`. The line counter counts newline bytes.
Use `wc /docs/memory.txt` for a read-only guide. A directory or a
missing path returns a shell error before any program starts.

## Set a visual alarm

Open Clock with Alt+C and choose Alarm. Adjust hours with Up and Down
and minutes with Left and Right. Home selects the next minute. Check the
date displayed under the time. A minute that has already begun selects
tomorrow. Enter or Space sets or cancels an alarm.

Close the panel with Esc and return to work. The clock worker compares
the emulated RTC against the target even when the panel is hidden.
A notification appears once and a dot by the clock stays until dismissal.
Reopen Clock and choose Dismiss. Alarms have no audio and reset at boot.

## Replace and preview

1. Type `rose rose rose` in Notes. Press Ctrl+H, enter `rose` and check
   the count before entering `iris`. Ctrl+Z restores all three words.
   Ctrl+Y repeats the edit. An empty replacement deletes the matches.
2. Save a note. In Search, Tab changes location and F3 cycles through
   Any file, Text and Paint. Shift reverses each cycle. Terminal accepts
   `search in:home type:paint`. The file contents determine the type.
3. Select a result and press F2 or click Preview. Scroll a document with
   the wheel, arrows, Page Up, Page Down, Home or End. Back or Esc returns
   to the query. Enter opens the file in Notes or Paint. Try removing
   a previewed scratch file in Terminal and returning to Search.
4. Hover over the dock and then turn off Dock motion in Settings. The
   click target stays in place with either setting.

![Search previewing the test drawing from a restored Home snapshot](screenshots/preview.png)

## Compare bit widths

Choose Programmer in Calculator. Select **8 bit** and evaluate `~1`.
The decimal result is 254. HEX shows FE, OCT shows 376 and BIN shows
11111110. Click BIN and paste in Notes to get `0b11111110`. Press
Ctrl+W in Programmer and evaluate the same expression at 16 bits to
get 65534. History restores the width with the expression. A left shift
drops bits that no longer fit. A shift of a full word or more is an error.
Only bitwise operations use this width. Ordinary arithmetic keeps its
fixed precision and the conversion rows require a fitting unsigned integer.

![Programmer in QEMU at 800×600 showing the 8-bit result of ~1](screenshots/programmer.png)

## Ask for an offline suggestion

Search for `in:docs keybaord`. Press Enter once or click the suggested
word to correct the spelling. The location filter stays intact. Press
Enter again to open a result. Try a quoted miss to see the difference
between a literal phrase and a single word. In Terminal enter `index`
to see how many documents and prefix buckets are in use.

## Switch several windows

Open a few apps, minimize one with Alt+M, then hold Alt and tap Tab.
Tab advances, Shift+Tab moves back and arrow keys change selection.
Release Alt to switch. Click a tile to choose it immediately, including
a minimized app. Esc cancels without raising a window.

## Inspect unsaved text

Type two lines in Notes. Choose **Stats** to count the whole document.
Select a few words and press **Ctrl+I** to count just that selection.
Esc returns to the same edit. The line count follows wc and counts
newline characters. Letter frequencies ignore case and nonletters.
For a saved file, try `letters /docs/memory.txt` in Terminal. Try
`run duet` to see the measured timer switches of two user tasks.

![Selected text and its statistics in a compact QEMU guest](screenshots/statistics.png)

## Navigate Settings from the keyboard

Open Settings with Alt+7. Use Tab or Down and Shift+Tab or Up to move
between controls. Left and Right change the color. Enter or Space
activates a control. Home selects the palette and End selects Storage.
Esc returns from Storage. For the wallpaper picker, press Down once
from Dock motion and press Enter. Choose Eclipse, Frost or Midnight with
Left and Right. Esc returns to Preferences with that choice applied.
Ctrl+S on either screen saves a preset in RAM.
Ctrl+S in Storage explicitly snapshots Home when a disk is available.

![The Sage swatch with keyboard focus in QEMU](screenshots/settings-focus.png)
