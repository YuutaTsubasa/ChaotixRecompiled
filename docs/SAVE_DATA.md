# Moving saves between devices (issue #157)

OPTIONS > SAVE DATA puts your progress in one file and reads such a file back,
to keep a copy, to carry it to another computer or phone, or to give it to a
friend. It works the same on Windows, macOS, Linux, Android and iOS, and a file
exported on one of them imports on any other.

- **EXPORT SAVES** asks where to put the file (on Android and iOS, the system's
  file picker: Downloads, Google Drive, iCloud Drive, Files and so on) and
  writes `ChaotixRecompiled-saves-<date>.zip` there.
- **IMPORT SAVES** (press it twice: it asks first) asks for such a file, copies
  what is in it over the saves here, and starts the game again from the
  beginning so that the game reads the imported DATA save, as it would after
  turning the console on.

![OPTIONS > SAVE DATA](images/issue-157-save-data-page.png)

On Android the system's page for saving a file opens with the name filled in,
and EXPORT SAVES says how many files went into it:

![Android: the name filled in](images/issue-157-android-export.png)

![Android: SAVES EXPORTED](images/issue-157-android-exported.png)

DATA 1 on a computer that had no save, before and after importing a file
exported from another one:

![Before: NEW](images/issue-157-before-import.png) ![After: the save from the other computer](images/issue-157-after-import.png)

## What is in the file

An ordinary ZIP archive, stored without compression (saves are small), so it
can also be opened on a computer. It holds the folders of the user data
directory that are progress:

| Folder | What |
|---|---|
| `SaveData/` | the cartridge save (the game's DATA slots), awards earned, the last run's input |
| `States/` | save states |
| `Ghosts/` | TIME ATTACK ghosts |
| `Splits/` | speedrun best splits |

Settings (`Config/`), controller mappings, mods and the game itself stay out of
it: they belong to the device, and the ROM must never be shared.

## Importing

- Every file the archive replaces is moved first to
  `Backups/<date>_<time>/` in the user data directory, so an import can be
  undone by copying those files back. Files the archive does not have are left
  alone.
- An import is all or nothing: if a file cannot be written (a full disk,
  say), the files already written are removed and the ones they replaced are
  moved back. Moving needs no room on the disk, so this works when it is full.
- Nothing is written through a symbolic link or junction inside the user
  data directory, which could point anywhere, and a folder is never replaced
  by a file.
- Names that differ only in case (`a.srm`, `A.srm`) stay two files where the
  disk keeps them apart (Linux, Android); on Windows and macOS they are one
  file and the last one in the archive is used. Either way the backup holds
  the file from before the import. Names ending in `.import` or `.tmp` (half
  written files) are never taken from an archive.
- Each import has a backup folder of its own, even two in the same second.
- The cartridge save is named after the ROM's hash
  (`SaveData/chaotix_<hash>.srm`). When the archive's only cartridge save is for
  another copy of the game, it is installed for the one being played as well.
- Only files inside the folders above are read; an archive with a path that
  tries to leave them (`..`, a drive letter, a backslash) is refused as a
  whole. Compressed or encrypted archives are refused too: use a file made with
  EXPORT SAVES.
- Not during netplay: both players must start from the same saves.

## Where the code is

- `src/frontend/save_transfer.{h,cpp}`: what goes in the archive, writing and
  reading it, and installing it with backups. Tests in
  `tests/test_save_transfer.cpp`.
- `src/platform/sdl_main.cpp` (`export_saves`, `import_saves`,
  `poll_save_transfer`, `restart_with_imported_saves`): the file dialogs and
  restarting the game. SDL's dialogs are used on desktop, and on Android to
  import; the file there is a `content://` document, opened through
  `SDL_IOStream`. Android exports through `ChaotixActivity.createSavesDocument`
  instead, because SDL's save dialog leaves the file name empty for the player
  to type. iOS uses the system's document picker
  (`src/platform/ios_document_picker.mm`) both ways.
- `src/platform/menu.cpp` (`build_save_data`): the page.

## Tests

- `tests/test_save_transfer.cpp`: the archive itself (what goes in, paths that
  are refused, damaged files, backups, a save from another copy of the game).
- `tests/test_save_transfer.py` (`save_data_exports_and_imports`, needs the
  ROM): a real DATA save, made by playing the finished run recording into
  DATA 1 (`chaotix_headless --sram-out`), exported from one user data folder
  and imported into another by the program itself. `--save-transfer
  export|import:FRAME:FILE` stands in for the file dialog.
