# Home snapshots in QEMU

Use disposable test data. `make run` starts in RAM with no storage image.
On a Linux or WSL2 host with graphical QEMU, `make run-home` creates a
private 2 MiB raw image at `.local/home.img` or reuses the existing one.
It survives `make clean` and stays out of Git. Each checkout has its own
local data. Never attach a device or a personal disk image.

1. Open Files with Alt+1. Create a file in Home and open it in Notes.
2. Type a unique word. Press Ctrl+S to save the document to RAM.
3. Open **Storage** in Files or Settings. Check the file count and select
   **Save snapshot** or press Ctrl+S in that panel. Wait for the snapshot
   number and **Up to date**.
4. Restart the guest. Press Ctrl+Space and search for the word to reopen
   the note. On the next host launch, use `make run-home` again.

The same operation works from Terminal. Alt+2 opens it.

```text
disk
mkdir draft
write draft/entry.txt sundial487
snapshot
reboot
```

Only saved files and directories under `/home/Harsh` are included.
Other paths, open edits, unsaved preferences and command history stay in RAM.
Changes after the last snapshot disappear on restart. The 64-entry RAM
volume and 4,095-byte file limit still apply. The panel counts Home's
descendants and file text bytes. The shell reports usage for the entire
RAM volume. A change anywhere in Home marks the tree as pending.

![Home storage after committing a note in QEMU](screenshots/storage.png)

## Keep desktop preferences

1. Open Settings with Alt+7. Choose the accent, pointer size, mouse speed,
   clock format, dock motion and wallpaper. **Save preset** (Ctrl+S)
   writes `/home/Harsh/Yuti.prefs` in RAM. **Load** (Ctrl+O) reapplies it.
2. With `make run-home`, open **Storage** and choose **Save snapshot**
   (Ctrl+S on Storage). This saves the entire Home tree. Startup applies
   a valid preset after restoring Home. Without a snapshot, the previous
   on-disk version, if any, still applies on restart.

The preset uses one ordinary, searchable file entry. Eclipse uses the
original five-field v1 format. Frost and Midnight use v2 with a sixth
line, `paper=frost` or `paper=midnight`. Both formats require fewer than
128 bytes, exact field order and a final newline. Loading a v1 file
restores the original sketch, even after selecting a different finish.
Settings only replaces a file matching the last preset loaded or saved
this boot. If it has changed, load it first or rename it in Files. A folder
at that path also needs renaming. Loading a missing or malformed file
leaves all settings unchanged. To restore defaults on the next boot,
rename the preset and take another snapshot.

## Failure and recovery

Startup never writes to the image. A blank image must contain only zeros.
A failed device check, an unrecognized nonempty volume, two unusable
copies, an unsupported format or an I/O error disables writes. An
interrupted first save may leave no recoverable version. On a disk with
one usable copy, verify the recovered contents before making a fresh
snapshot. The guest never silently repairs or reformats an image.

If a save reports a disk error, keep the guest open while reviewing RAM
edits. The new version may or may not have reached the image. After
shutting down, set aside the original file before trying recovery on a
copy. To start fresh, move the image to an unused backup name while QEMU
is stopped, then run `make run-home`. Keep backups outside the repository.
Snapshots and unused sectors can contain old plaintext, even after deletion.
CRC-32 detects accidental corruption. There is no encryption, authentication,
secure erase or support for untrusted or concurrently edited images.

## Format and ordering

`drivers/storage/ide.c` polls QEMU PC's primary ATA master with bounded
timeouts. IDENTIFY must report model `YUTI HOME`, serial `YUTI-HOME-0001`
and 4,096 logical sectors of 512 bytes. A device error disables I/O for
that boot. The Linux launcher pins the checked regular file by descriptor,
rejects links and refuses to resize existing files.

`filesystem/home.cpp` alternates 1 MiB slots starting at LBA 0 and 2048.
Odd generations use the first slot. All numeric fields are little-endian.
The first sector of each slot has the following layout.

| Offset | Meaning |
|---|---|
| 0 | Eight ASCII bytes `YUTIHOME` |
| 8 | u32 version, currently 1 |
| 12 | u32 generation, first commit 1, wrap disabled |
| 16 | u32 payload length in bytes, excluding sector padding |
| 20 | IEEE CRC-32 of the payload |
| 24–507 | Reserved, written as zero |
| 508 | IEEE CRC-32 of the first 508 header bytes |

`filesystem/snapshot.cpp` encodes a one-byte entry count and parent-first
records. Each has a one-byte parent number (0 means Home, otherwise an
earlier directory), kind (1 file, 2 folder), name length, two-byte text
length and raw name. Files also include their text and a final NUL outside
the length. The parser validates the whole tree before applying it through
the RAM filesystem, which repopulates the search index.

The inactive slot gets an uncommitted header and a flush, the padded
payload and a flush, then a committed header and a flush. The guest reads
back all written sectors before reporting success. Startup tries the
newest valid header first and falls back on integrity or structure
failure. It stops after a successful restore. I/O is synchronous on the
main thread. Larger saves can briefly pause input processing.
