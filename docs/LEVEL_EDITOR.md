# Level editor

Phase 1 of issue #229: a level editor inside the program, on top of the
level mods of [LEVEL_MODS.md](LEVEL_MODS.md). It edits what a level mod can
change (the objects, the chunk layout of both planes, the level's bounds),
saves it as an ordinary level mod in a mod pack, and plays it straight away.

![The editor over BOTANIC BASE 1](images/level-editor-objects.png)

## Opening it

![LEVEL EDITOR in the pause menu](images/level-editor-pause.png)

Pause in a level and choose **LEVEL EDITOR**. The pause menu offers it only
in a level the editor can change: BOTANIC BASE, SPEED SLIDER, AMAZING ARENA,
TECHNO TOWER, MARINA MADNESS and TRAINING, played from the attraction
(WORLD ENTRANCE) or from LEVEL SELECT. It is not there, and opening it any
other way is refused, in:

- a TIME ATTACK run, a VS RACE or netplay (they always play the original
  levels, so an edited level could not be tried there anyway);
- WORLD ENTRANCE itself, the bonus and special stages, the introduction and
  the ending;
- while rewinding.

The editor holds the game: no frame of it runs while it is open, and the
level carries on where it was when the editor closes. Edits do not change the
level being played; they take effect in a TEST, and in every later visit
once saved.

## Looking around

![The whole of BOTANIC BASE 1 zoomed out](images/level-editor-overview.png)

The level is drawn from the game's own tiles and colours as it has them when
the editor opens, plane A over its background colour, with a marker for every
object (coloured by type, its type number under it) and the level's bounds as
a magenta frame (where the camera can go, a screen wider and taller than
the bounds themselves).

| | Keyboard and mouse | Controller |
| --- | --- | --- |
| Scroll | arrows or WASD (Shift faster), drag with the right or middle button, or drag empty space | left stick or D-pad |
| Zoom | mouse wheel, `+` and `-` | right stick up and down |
| Mode | Tab, `1` objects, `2` plane A, `3` plane B, or the tabs at the top | click the right stick |
| Menu | Esc or MENU at the top right | START (or the button set as the menu button) |
| Undo | Ctrl+Z or U | click the left stick |
| Save | Ctrl+S | (the menu) |

A touch screen's taps come as mouse clicks, so the tabs, the MENU button and
the chunk strip already work by touch; editing by touch (pinch to zoom, long
press for the right button) is a next step.

## Objects

| | Keyboard and mouse | Controller |
| --- | --- | --- |
| Select | click it | A on it (the crosshair is the middle of the screen) |
| Move | drag it | A picks it up, scroll, A puts it down (B lets go where it was) |
| Delete | Del, Backspace or X | X |
| Add | N or Insert, at the pointer | Y |
| Type to add | Q and E | LB and RB |
| Parameter | `,` and `.` (Shift: by 16) | (the menu) |

Only object types this level already uses can be added, each with the
parameter its first one has; the parameter (a word, in hex) is changed after.
What a parameter means depends on the type (see `objects.txt` in
LEVEL_MODS.md). The list stays in the order the game walks it (by X), and
holds at most 255 objects.

## Chunks

![Painting plane A](images/level-editor-chunks.png)

In PLANE A or PLANE B mode the chunk under the pointer is outlined and the
strip at the bottom shows the chunks of the level, the one to paint in a
yellow frame.

| | Keyboard and mouse | Controller |
| --- | --- | --- |
| Paint | click or drag | A (held: paints as you scroll) |
| Pick the chunk under the pointer | right click or P | Y |
| Choose the chunk | Q and E (Shift: by 16), or click it in the strip | LB and RB |

Only the level's own chunks can be painted, into cells the layout already
has; the layout does not grow.

## Bounds

MENU > LEVEL BOUNDS changes left, right, top and bottom of either plane, 16
pixels at a time. They are the `[PlaneA]`/`[PlaneB]` values of `level.ini`;
the camera stays inside them. The start position is not part of the level
mod format, so it is not here.

## Save, TEST and leaving

![The editor's menu](images/level-editor-menu.png)

- **SAVE** writes the level into the mod pack `Mods/LevelEditor` (made the
  first time, with its `mod.ini`) as `Levels/<LEVEL NAME>/`, the folder of
  [LEVEL_MODS.md](LEVEL_MODS.md), and turns the pack on at the top of the
  mod order, so the edited level is played from then on (turn the pack off
  under OPTIONS > EXTRAS > MODS to play the original again). Only what was
  changed is written, plus the parts another mod gave the level when the
  editor opened. The folder is plain text: copy it into a pack of your own to
  share it.
- **TEST** restarts the level, as LEVEL SELECT starts one (a NO SAVE
  practice run with the same characters), with the edits as they are, saved
  or not. Pause and choose LEVEL EDITOR again to go on editing; unsaved edits
  are still there.
- **EXIT EDITOR** with unsaved edits asks: SAVE AND EXIT, EXIT WITHOUT SAVING
  or KEEP EDITING.

While the editor is open, and while an edited level is played (saved or in a
TEST), awards, RetroAchievements and speedrun bests are paused, as for any
level mod.

## For tests

- `chaotix_headless --edit-level FRAME:EDITS:PACKDIR` opens the editor at that
  frame, makes the edits and saves into `PACKDIR`. `EDITS` is a list split by
  `;`: `move I X Y`, `delete I`, `add X Y TYPE PARAM`, `param I PARAM`,
  `cell A|B COLUMN ROW CHUNK`, `bounds A|B LEFT RIGHT TOP BOTTOM` (numbers in
  hex but bounds, `I` the object's place in the list).
- The program: `--editor FRAME` opens it at that frame as the pause menu
  would (or logs why it is refused), `--keys` and `--mouse
  FRAME:down|up|right|move|wheelup|wheeldown:X:Y,...` drive it, and
  `--autotest` logs `editor: autotest: ...` with its mode, selection, zoom
  and camera, and `menu: autotest: entries ...` when a menu is open.
  Saving from an autotest needs `--mods-dir`, so tests never write the real
  Mods folder.
- `tests/test_level_editor.cpp` (edits, files written, round trip, drawing,
  where it opens) and `tests/test_level_editor.py` (with the ROM: saved edits
  are in the game, an unchanged save is the original game, the pause menu
  entry, paint, SAVE and TEST in the program).

## Next steps

Not in phase 1, roughly in the order they could come:

- Touch editing (pinch zoom, long press), and a bigger hit area on phones.
- Setting the start position and the checkpoints, which needs the format to
  carry them (and a hook where the game reads them).
- Drawing new chunks from the level's blocks, then new blocks from its tiles:
  a chunk and block editor writing `chunks_x.txt` and `blocks_x.txt`.
- New tiles (art), which needs a tile file in the format and loading it into
  VRAM where the level's tiles go.
- New collision shapes (`collision.txt` is per block solidity; shapes are the
  game's height maps, shared by all levels).
- Wider or taller levels: a layout with more cells than the level's
  memory holds needs room found or made in work RAM.
- Custom music (already possible with music mods, by id) and backgrounds.
- Object names and parameter meanings shown in the editor instead of numbers.
