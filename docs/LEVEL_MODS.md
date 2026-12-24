# Level mods

Issue #229, step 1. A mod pack can change an existing level — where the
chunks go, what the chunks and blocks are made of, the blocks' collision,
the camera's bounds and where the objects (rings, monitors, enemies,
springs, ...) are — with plain text files in its `Levels` folder. No ROM
hacking tool is needed, and the ROM is not changed on disk.

The format is meant to be the one a level editor (issue #229, step 2) reads
and writes too: every file is a plain list a program can read back exactly,
and a level dumped from the game and put back unchanged is the game itself
(see [How it was verified](#how-it-was-verified)).

## Making one

1. Turn on OPTIONS > EXTRAS > MODS > DUMP LEVELS (`DumpLevels = true` in the
   config; `chaotix_headless --dump-levels DIR` from the command line).
2. Play the level. As it loads, it is written to
   `Mods/Levels/Dump/<ZONE>_<LEVEL>_<TIME>`, for example
   `Mods/Levels/Dump/BOTANIC_BASE_1_MORNING`.
3. Copy that folder into a pack's `Levels` folder (or `Mods/Levels` for loose
   files), give it any name, edit the files, and delete the ones you did not
   change: a file left out keeps that part of the level as the game has it.
   `level.ini` is needed.
4. OPTIONS > EXTRAS > MODS > RELOAD MODS, or start the game again. The level
   is changed the next time it loads (entering it, or dying and starting
   again).

```
Mods/
  MyLevels/                    a pack
    mod.ini
    Levels/
      BB1Rings/                any name; level.ini says which level it is
        level.ini
        objects.txt
      TT3Shortcut/
        level.ini
        layout_a.txt
        chunks_a.txt
```

A level mod for a level of a pack lower in the order is replaced whole by a
higher pack's for the same zone, level and time of day; a folder that names
a time of day (`time = 2`) wins over one that does not (every time of day).

Messages about level mods go to the log under `levels`; headless prints them
as `levels: ...`. A mod that cannot be used says why and the level is the
original — never half of each.

## The files

Numbers are hexadecimal unless said otherwise; `$1F`, `0x1F` and `1f` are
all fine. `#` or `;` starts a comment. Lines may be in any order only where
said.

### level.ini

```ini
[Level]
zone = 0      # 0 BOTANIC BASE, 1 SPEED SLIDER, 2 AMAZING ARENA, 3 TECHNO TOWER,
              # 4 MARINA MADNESS, 5 TRAINING, 6 INTRODUCTION, 7 WORLD ENTRANCE, 9 BONUS
level = 1     # as the game counts them (1-5 are a zone's five levels)
time = 0      # 0 MORNING, 1 DAY, 2 SUNSET, 3 NIGHT; leave out for every time of day

[PlaneA]      # the camera's bounds, in pixels (decimal)
left = 0
right = 4032
top = 0
bottom = 2048

[PlaneB]      # the background plane's
left = 0
right = 192
top = 0
bottom = 384
blocks = own  # own: blocks_b.txt; shared: plane B uses plane A's blocks
chunks = own  # the same for chunks
```

Zone, level and time are decimal. The plane sections may be left out; a
plane's bounds are given all four or none.

### layout_a.txt, layout_b.txt

The chunk (128 × 128 pixels) at each place of plane A (the level) or plane B
(the background), one byte each, a row per line, top to bottom:

```
01 01 0B 01 01 0B 01 01 ...   64 to a row in BOTANIC BASE 1
01 02 10 63 64 10 63 64 ...
```

- Every row is as wide as the level's layout (the dump's row width). The game
  finds a place by its row and column with that width, a power of two set by
  the level, so it cannot change; a layout of another width is not used.
- Rows may be added or taken away, as long as the level's memory holds it
  (see [Limits](#limits)). The last row may be shorter, as the game's own
  last rows are.
- A chunk number must be one `chunks_a.txt` (`chunks_b.txt`, or `chunks_a.txt`
  when plane B shares plane A's) has.

### chunks_a.txt, chunks_b.txt

Each chunk is 8 rows of 8 blocks (16 × 16 pixels each), in order from 00:

```
chunk 00
0000 0000 0000 0000 0000 0000 0000 0000
... 7 more rows
chunk 01
F0A3 F0A4 ...
```

A block word is:

| Bits | Meaning |
| --- | --- |
| 0-9 | the block (a number in `blocks_a.txt` / `blocks_b.txt`) |
| 10 | flipped left-right |
| 11 | upside down |
| 12-13 | solid on path 1 |
| 14-15 | solid on path 0 |

Solidity is 0 none, 1 top only, 2 sides and bottom, 3 all (the game's own
table at `$FFE1AA`). At most 256 chunks (a layout byte).

### blocks_a.txt, blocks_b.txt

Each block is four 8 × 8 tiles — top left, top right, bottom left, bottom
right — as Mega Drive nametable words, in order from 000:

```
000: 0000 0000 0000 0000
001: 2101 2102 2103 2104
```

Bits 0-10 the tile in video memory, 11 flipped left-right, 12 upside down,
13-14 the palette line, 15 in front of the sprites. At most 1024 blocks. The
tiles' pictures are the level's art, changed with graphics mods
([TEXTURE_MODS.md](TEXTURE_MODS.md)), not here.

### collision.txt

For each block, the collision shape it has on path 0 and on path 1: a number
into the game's table of height maps (00 none).

```
000: 00 00
012: 1F 1F
```

A block not listed keeps the level's own; a line for every block is fine
(the dump writes all 1024). Which sides are solid comes from the chunks'
bits 12-15.

### objects.txt

One object a line: X, Y, type, parameter — four hex words. X and Y are the
level's pixels.

```
00B3 0280 0164 0000
00BD 051C 0024 0F1B
```

- Keep the list in order of X. The game walks it as the camera moves and
  makes each object as it comes near; the game's own lists are in that
  order (with a few exceptions, kept as they are).
- At most 255 objects (the game keeps a byte per object for "already
  collected" and counts them with a byte).
- The type picks the object's code: a multiple of 4 from 0004 to 0320. Some
  seen in the game's lists: `0024` a row of rings (the parameter says how
  many, which way and how far apart; copy one from a dump), `010C` a
  monitor, `0164` a spring. An object from another zone may need graphics
  this level does not load; it then looks wrong or not at all.
- X `FFFF` ends the game's list, so it is not allowed.

## Limits

- **Memory.** The game unpacks a level's blocks, chunks and layouts into one
  area of work RAM starting at `$FF0D08`. A level mod may use as many bytes
  as that level's own data did (the dump's total: blocks × 8 + chunks × 128 +
  layout bytes, for both planes; the log says `level replaced (N of M bytes
  of level memory)`). More is refused: the RAM after it holds other things in
  some levels.
- **Layout width** stays the level's (see above).
- **Objects** are placed in an unused part of the ROM image as the game reads
  it (the 6 KB of `$FF` padding at ROM `$04E800`, 68K `$8CE800`). If a ROM
  patch uses that place, a level mod's objects are not used, with a message.
- **Not here** (and why):
  - The collision *shapes* (height maps at ROM `$92D000`/`$92C000`, angles at
    `$92E000`) are shared by every level, not per level: change them with a
    ROM patch ([ROM_PATCHES.md](ROM_PATCHES.md)).
  - The level's art and palettes: graphics mods.
  - Start positions, the goal, music, the time of day's colours: not part of
    this step.
  - WORLD ENTRANCE (the lobby) uses chunks its own code keeps outside the
    level's memory, so it is neither dumped nor changed (the log says so).
    The ending's loaders (`$8AF5D4`, `$8B02B2`) unpack some layouts again
    outside the level loader; what they unpack is not changed. The bonus and
    special stages are other game modes with their own loaders: not covered.
  - What can be changed: the five zones' levels (BOTANIC BASE to MARINA
    MADNESS, 1-5), TRAINING and the INTRODUCTION scenes the level loader
    loads.

## Safety

- **No level mod, no change.** The two hooks return at once when there is no
  level mod and DUMP LEVELS is off. With a mod whose files are the dump
  unchanged, the game is also the original (the data written is the same
  bytes; an unchanged object list is left where the game has it).
- **Damaged files** are refused whole, with the file, line and reason in the
  log: a bad number, a row of the wrong width, chunks or blocks out of order,
  a layout using a chunk that is not there, a chunk using a block that is not
  there, an object type that is no object, too many objects, a file over
  4 MB. The level is then the original. A mod that does not fit the level
  in the game (too big, another width) is checked as the level loads and is
  not used, with a message.
- **What is off or paused while a level mod is in use.** Level mods change
  what is played, so:
  - TIME ATTACK, VS RACE and netplay always play the original levels (their
    times, ghosts and the other players must compare like with like); level
    mods are simply not given to the game there. DUMP LEVELS still works.
  - Awards are paused, as with cheats.
  - RetroAchievements pauses with `LEVEL MODS ON` (hardcore never sees a
    changed level).
  - A speedrun with a changed level is not kept as a best.

  "In use" means: the level being played is one a level mod changed (its
  objects placed or its data replaced). Other levels in the same session
  count as normal.
- **Save states and rewind** save work RAM, so the changed level is in them.
  The objects a mod placed are in the ROM image instead, so loading a state
  puts them back from the mod; a state made with a level mod loaded without
  it empties the object list (the objects already made stay), with a
  message, rather than read another level's.

## Where the game keeps a level

What was found in the ROM (Knuckles' Chaotix (Japan, USA)) and how it was
checked. 68K addresses; during a level, `$900000-$9FFFFF` shows ROM bank 2
(`$200000-$2FFFFF`), and `$880000-$8FFFFF` the ROM's first 512 KB.

- **The loader** is at `$8B192A`. A table at `$8B207A` picks the level's entry
  by zone, level and time of day (`zone × $38 + level × 8 + (time & 6)`). The
  entry is a group of Enigma-compressed pointers (bit 24 marks the group's
  last, bit 25 that plane B shares plane A's data); the decompressor is at
  `$8F4CE6`. In order it unpacks plane A's blocks to `$FF0D08`, plane B's
  blocks (or shares A's), plane A's chunks, plane B's chunks (or shares),
  plane A's layout and plane B's layout, each right after the last, and
  stores where each went in the planes' structs.
- **The planes' structs** are at `$FFC1DE` (A) and `$FFC21E` (B), set up from
  a table at `$9B4B74` (`$889390`): +0 X, +4 X mask, +6 the layout's width
  as a power of two, +8 right, +A left, +C bottom, +E top bound, +10 Y,
  +14 Y mask, +16 Y shift, +20 the layout, +24 the chunks, +28 the blocks.
- **Collision** indices are copied uncompressed from a per-level table at
  `$92F1AC` to `$FF0200` (path 0) and `$FF0600` (path 1), 1024 bytes each
  (`$889480`). The chunk words' solidity bits are read at `$8F5380`.
- **Objects**: `$884EB8` picks the level's list (zone → level → time) and
  `$8B1804` stores its address at `$FFE09C`; the lists are 8-byte entries
  ending with `$FFFF`. `$FFE0A2` keeps a byte per object (256) for "already
  used", indexed by the byte at `$FFE0A0`. The objects' code is dispatched by
  type through the table at `$891D72`.

The hooks (in `src/runtime/patches.h`, run before these instructions in both
the interpreter and the recompiled code):

| Address | Instruction | What the hook does |
| --- | --- | --- |
| `$8B1804` | `move.l a0,($FFE09C).w` | reads the level's object list for the dump; with a mod's objects, writes them to the ROM slot and points `a0` at it |
| `$8B1BA8` | `lea ($C1DE).w,a1`, just before the first full draw | reads the unpacked level (checking it is laid out as the loader lays it out) for the dump; with a mod, merges it over that, checks it, and writes blocks, chunks, layouts, the planes' pointers and bounds and the collision back in the loader's order |

The format's names and checks are in `src/runtime/level_mods.h`.

## How it was verified

- `tests/test_level_mods.cpp` (unit): every file written and read back the
  same; a folder with only `level.ini` changes nothing; edits merge; damaged
  files of every kind (including random bytes) are refused with the line;
  references between files, the layout width and the memory budget are
  checked; `Levels/Dump` is not a mod; a pack's Levels folder is found.
- `tests/test_level_mods.py` (with the ROM, in ctest): BOTANIC BASE 1 is
  dumped, then
  - put back unchanged: the same work RAM, the same state hashes for 1100
    frames, lockstep bit-identical;
  - a ring row added near the start: the player runs through it and the ring
    counter (`$FFE008`) goes up, lockstep bit-identical;
  - a chunk swapped and plane A's right bound changed: both are in memory;
  - a damaged file and a layout of another width are refused and the game is
    the original;
  - a save state made with the mod's objects loads back to the same state
    hashes; loaded without the mod, the list is emptied with a message.
- Every zone, level and time of day reachable with `--stage` (zones 0-7 and
  9, levels 0-5, two times of day; 108 scenes) was tried: the 87 the level
  loader loads were dumped and put back unchanged with the same state hashes
  as the original run; WORLD ENTRANCE is refused (see above), the bonus and
  special stages never reach the loader.
- With no level mod: the 33-configuration lockstep sweep and ctest.
