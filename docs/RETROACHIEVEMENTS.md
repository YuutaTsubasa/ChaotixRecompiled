# RetroAchievements (casual mode)

Requested in issue #167. This page is in two parts: what RetroAchievements
(RA) allows a recompilation to do, with the sources, and how this program
does it.


![OPTIONS > EXTRAS > RETROACHIEVEMENTS, logged in, paused while a cheat is on](images/issue-167-retroachievements.png)
## 1. The rules

### 1.1 The announcement (2026-12-06)

RA's own post is
<https://retroachievements.org/forums/topic/38675?comment=453458>, a locked
announcement on its forum. **It could not be read while this was written**:
retroachievements.org answers automated readers with a bot check (HTTP 403),
and that check is not something to get around. Everything below about the
announcement is therefore what several independent reports quote or
summarise, and they agree with each other. **Read the post yourself before
releasing this** and correct this section if it says anything else.

What the reports quote from RA directly:

- "Over the last few months, we've seen a lot of questions and confusion
  about whether recomps/decomps are allowed on RetroAchievements."
  ([Handheld Guru](https://handheld.guru/retroachievements-recomp-decomp-casual-mode-support/),
  [Steam Deck HQ](https://steamdeckhq.com/news/recomp-projects-get-retroachievements-support/))
- "developers are welcome to integrate with existing RA sets in casual mode
  starting today, with no approval process whatsoever required."
  (same sources)
- Hardcore: RA's position is "currently evolving", with no date
  ([Arcade Punks](https://www.arcadepunks.com/retroachievements-opens-up-to-recomps-and-decomps-but-only-in-casual-mode/),
  [Tgames](https://www.tgames.fr/en/news/12624-retroachievements-ouvre-ses-succes-aux-portages-natifs)).

The conditions, as the reports summarise them (not RA's wording):

| Condition | Where it is reported |
| --- | --- |
| Casual mode only; **no hardcore unlocks may be submitted** | Recalbox ("no Hardcore unlocks must be submitted from these ports"), Steam Deck HQ, Tgames, Arcade Punks |
| Use the original game's existing set **as is, unmodified**; no new sets for PC versions | Recalbox, Steam Deck HQ ("use their sets as is, so no modifications"), Arcade Punks |
| Requests carry a **clear, unique identifier**: a User-Agent of the project's own | Steam Deck HQ ("send a clear, unique header for network requests"), Arcade Punks ("a clear, unique User-Agent header"), Tgames |
| No approval, no registration, no key | every report |
| Start from the rcheevos library emulators use | Arcade Punks |

Sources: [Recalbox, 2026-12-09](https://www.recalbox.com/blog/2026-12-09-retroachievements-recomp-decomp-portages-pc-succes-mode-casual-recalbox-retrogaming-emulation),
[Steam Deck HQ](https://steamdeckhq.com/news/recomp-projects-get-retroachievements-support/),
[Handheld Guru](https://handheld.guru/retroachievements-recomp-decomp-casual-mode-support/),
[Arcade Punks](https://www.arcadepunks.com/retroachievements-opens-up-to-recomps-and-decomps-but-only-in-casual-mode/),
[Tgames, 2026-12-08](https://www.tgames.fr/en/news/12624-retroachievements-ouvre-ses-succes-aux-portages-natifs).

So nothing has to be registered or approved, and no key is needed: the
player logs in with their own RA account, and the program identifies itself.

### 1.2 What rcheevos requires of a client

The client library is [rcheevos](https://github.com/RetroAchievements/rcheevos)
(MIT licence, compatible with this repository's MIT licence). Its
[integration guide](https://github.com/RetroAchievements/rcheevos/wiki/rc_client-integration)
says, among other things:

- **User-Agent**: `<product>/<product-version> (<system-information>) <extensions>`;
  `<product>` "must uniquely identify the client and should contain no
  spaces", the version "must be numeric and increase via semantic
  versioning". Without a recognised User-Agent "the server will turn
  hardcore unlock requests into softcore unlock requests". This program
  sends `ChaotixRecompiled/<version> (<OS>) rcheevos/<version>` — product,
  version and OS name only, nothing about the player or the machine.
- **Login**: log in once with the password, then "Capture the token for
  future logins so we don't have to store the password anywhere."
- **Every frame**: `rc_client_do_frame` "should be called for every frame,
  whether or not the emulator actually displays them" (fast-forward
  included); while paused, `rc_client_idle` instead, at least once a second.
- **Reset**: "When the emulator is reset, the runtime should be as well."
- **Save states**: the runtime's state goes with a save state; "When loading
  a save state that does not have runtime state information,
  rc_client_deserialize_progress should be called with NULL", and the same
  applies to internal states such as rewind.
- **Hardcore** is the library's default and restricts loading states,
  cheats, "widescreen enhancements", rewind, slow motion and input playback.
  Casual (softcore) restricts none of these. This program never turns
  hardcore on (`rc_client_set_hardcore_enabled(client, 0)`).
- No networking is included: the program makes the HTTPS requests itself.

### 1.3 Identifying the game

RA identifies a game by a hash of its ROM, computed per system
([Game Identification](https://docs.retroachievements.org/developer-docs/game-identification)).
For the 32X (`RC_CONSOLE_SEGA_32X`, console 10) rcheevos' `rc_hash` takes
the MD5 of the whole file (`rhash/hash.c`: the 32X is among the systems
hashed with `rc_hash_buffer`).

The only ROM this program runs, SHA-1 `0c2fff7bc79ed26507c08ac47464c3af19f7ced7`
(3,145,728 bytes), has the MD5 `47b1095e68b053125cd2cd5b1ac4eb50`. Asked on
2026-12-12, RA's server resolves it (`dorequest.php?r=gameid&m=<md5>`, no
login needed) to **game 10023**, Knuckles' Chaotix (32X), the set the issue
names. The program hashes the bytes of the user's ROM as it was installed
(not the in-memory copy, which is padded to 4 MB, and not a patched one).

### 1.4 The memory RA's 32X sets read

rcheevos' map for the 32X (`rcheevos/consoleinfo.c`,
`_rc_memory_regions_megadrive_32x`):

| RA address | Size | Real address | What |
| --- | --- | --- | --- |
| `$000000-$00FFFF` | 64 KB | `$FF0000` | Mega Drive work RAM |
| `$010000-$04FFFF` | 256 KB | `$06000000` | 32X SDRAM |
| `$050000-$05FFFF` | 64 KB | cartridge | cartridge (save) RAM |

The sets are written against PicoDrive in RetroArch (RA's 32X core), whose
libretro memory map exposes exactly those three blocks
(`platform/libretro/libretro.c`, `set_memory_maps`: `PicoMem.ram`,
`Pico32xMem->sdram`, `Pico.sv.data`). PicoDrive keeps work RAM and SDRAM as
16-bit words in the host's byte order (its `MEM_BE2(a)` is `a ^ 1` on a
little-endian machine), so on every platform RA plays on, **RA address `A`
is the real byte at `A ^ 1`**, and a "16-bit" read in RA order is the 68K's
big-endian word. This program keeps the real big-endian bytes
(`Machine::wram`, `Machine::sdram`), so it reads `wram[A ^ 1]` and
`sdram[(A - $10000) ^ 1]`.

Cartridge RAM: Chaotix's header (`$1B0`: `RA`, `$F820`, `$200001-$2003FF`)
asks for odd-byte SRAM, so PicoDrive's block is `$200000-$2003FF` byte for
byte (0x400 bytes), the game's bytes at the odd addresses. Here, RA
`$050000 + n` (n < 0x400) is `sram[n >> 1]` for odd `n` and 0 for even `n`;
past 0x400 nothing (PicoDrive has nothing there either).

Which addresses the Chaotix set actually reads cannot be checked without
logging in (the set's definitions are only served to a logged-in user, and
there is no account to use here). rcheevos itself marks any achievement whose
addresses fall outside the regions above as *unsupported*; the program logs
that count when the set loads, and the owner's checklist (section 3) asks
for it to be zero.

## 2. How this program does it

### 2.1 Pieces

| What | Where |
| --- | --- |
| rcheevos v12.5.0, unchanged | `third_party/rcheevos/`, built by `cmake/ChaotixRcheevos.cmake` (`-DCHAOTIX_RETROACHIEVEMENTS=OFF` leaves it out, and the menu row with it) |
| Memory map, hash, User-Agent, pause rules, the client | `src/frontend/retro_achievements.{h,cpp}` (library `chaotix_retro`) |
| HTTPS (GET and now POST) | `src/platform/http_get.{h,cpp}`, `http_get_apple.mm`, `ChaotixActivity.httpRequest` on Android |
| The page | `src/platform/menu.cpp`, `build_retro` |
| Wiring | `src/platform/sdl_main.cpp`: `ra_start`, `ra_stop`, `ra_pause_reason`, `ra_update` |
| Pop-up size and place (issue #207) | `src/platform/toast_layout.h`, drawn by `draw_toasts` in `sdl_main.cpp`; `--ra-notice FRAME:TITLE\|DESCRIPTION[\|POINTS]`, `--ra-popup-size small\|normal` and `--ra-popup-corner topright\|bottomleft` show them without logging in, for screenshots; an autotest run logs where each was drawn |
| Tests | `tests/test_retro_achievements.cpp`, `tests/test_menu.cpp` (`retroachievements_is_off_until_asked...`, `retroachievements_pop_up_size...`, `retroachievements_pop_up_corner...`), `tests/test_toast_queue.cpp` (`toast_layout.*`) |

### 2.2 Settings and the account

- `[RetroAchievements] Enabled` in `Config/chaotix.ini`, **false by
  default**. OPTIONS > EXTRAS > RETROACHIEVEMENTS (only in builds that have
  it) switches it and holds the login.
- USERNAME and PASSWORD are typed on the page (the system keyboard on a
  phone; a pad steps through the letters as on the NETPLAY page). The
  password keeps its capitals and symbols, is shown as stars, is handed to
  rcheevos once by LOG IN and then overwritten and dropped; leaving the page
  drops it too. It is never written anywhere and never logged.
- RA answers a login with a token. The name and token are kept in
  `Config/retroachievements.ini`, a file of their own so that
  `chaotix.ini` can be shared (in a bug report, say) without them; it is
  made readable by its owner only where the system has owners. On iOS the
  user data folder is the Documents folder the Files app shows, so there
  the file goes in the app's private Library folder instead
  (`SDL_GetPrefPath`). On Android the user data folder is already the app's
  private storage. SAVE DATA's export never includes `Config/`.
- At start, if switched on and a token is kept, it logs in with the token.
  A token RA refuses (`invalid_credentials`, expired) is forgotten, so it is
  not tried at every start. LOG OUT logs out and deletes the file.
- POP-UP SIZE (issue #207): `[RetroAchievements] PopupSize = Small`
  (the default, also for a file written before it) or `Normal`; see 2.5.
- POP-UP CORNER (issue #207): `[RetroAchievements] PopupCorner = TopRight`
  (the default, also for a file written before it or a value it does not
  know) or `BottomLeft`; see 2.5.
- STATUS shows NOT LOGGED IN, LOGGING IN, LOGIN FAILED, LOADING
  ACHIEVEMENTS, NO ACHIEVEMENTS, `n/m UNLOCKED`, or `PAUSED: <why>`.

### 2.3 Requests

rcheevos builds every request (all POSTs to
`https://retroachievements.org/dorequest.php`, the password and token in
the body, never in the URL). Each is made on a thread of its own with the
system's HTTPS (`http_request`), with the User-Agent
`ChaotixRecompiled/<version> (<Windows|macOS|Linux|Android|iOS>) rcheevos/12.5`.
The answer is queued, and the main loop hands it to rcheevos once a pass
(`Client::pump`), so rcheevos only ever runs on the main thread and no frame
waits for the network. An answer that never comes counts as "no answer",
which rcheevos retries where it must (unlocks are queued and re-sent;
`DISCONNECTED` / `RECONNECTED` show as banners). Autotests never start it:
they must not depend on the network.

### 2.4 Frames

After every emulated frame (`run_frame`), fast-forwarded ones included,
`Client::frame` either runs `rc_client_do_frame` or, when the frame is not
the original game's, `rc_client_idle` only. Frames the game does not run
(the menu open, the music player) and netplay's call `rc_client_idle` once
a pass, which keeps the session (and rich presence) alive.

What makes a frame "not the original game's" (`retro::pause_reason`, shown
as `PAUSED: ...`):

| Pauses RA | Why |
| --- | --- |
| CHEATS (built-in or Action Replay codes) | they write the game's RAM; the program's own awards stop for them too |
| ROM patches, character mods' stats (`Rom::patched` not empty) | a different game from the one the set was made for ("use the set as is") |
| CHAOS FORMS (built-in mod) | a mod that changes how the game plays; the awards stop too |
| Ring tether options changed | changes how the game plays; the awards stop too |
| LOBBY SHORTCUTS | the program chooses the partner and the time of day for the game |
| LEVEL SELECT | starts any stage directly, as a level-select cheat would; the awards stop too |
| TIME ATTACK, ZONE TOUR | also start stages directly, outside the game's own progression |
| Netplay | the session runs and re-runs (rolls back) frames itself |

Coming back from a pause, every achievement's progress starts again
(`rc_client_deserialize_progress(NULL)`), so nothing that happened while
paused can complete one: a condition has to become true again in the
original game. Loading a save state and each rewind step do the same (RA's
guide: a state without runtime data resets it); BACK TO TITLE resets the
runtime (`rc_client_reset`), as a console reset would.

What does **not** pause RA, and why:

- **Save states, rewind, fast-forward**: allowed in casual mode (rcheevos
  restricts them in hardcore only). Fast-forwarded frames are all
  processed, as rcheevos requires.
- **Widescreen** and the other picture-side changes (wide HUD, SMOOTH
  START, wide menus, texture, sprite, music and sample mods): they change
  what is drawn and heard. Widescreen does widen the range in which the game
  keeps objects and rings active; RA already accepts that in emulators: its
  libretro rules block only Genesis Plus GX Wide's region and lock-on
  settings, not the widescreen core itself (`rc_libretro.c`), and casual
  mode allows "widescreen enhancements" outright.
- **The recompilation's own fixes** to the game (`runtime/patches.cpp`):
  they keep the game running as it does on the console in this program's
  renderer; the game's state is the original's (the lockstep tests compare
  the recompiled code with the reference interpreter frame by frame).
- **The program's own awards**: separate, local, unaffected. They and RA's
  achievements can be earned side by side.

### 2.5 On screen

RA's notices are banners in the same queue as the program's, but never
counted as awards: they never wait their turn or fold into "N MORE
AWARDS". Their caption is `RETROACHIEVEMENTS` (an unlock's also says its
points), so they cannot be mistaken for the program's `AWARD GET!`:

- logged in (name, casual points), login failed (RA's reason);
- the set loaded: "n of m unlocked (casual)";
- an unlock: title, description, points;
- every achievement unlocked: "COMPLETED <game>" (casual mode completes;
  mastering is hardcore's);
- server errors, offline / back online.

How large (issue #207, `src/platform/toast_layout.h`): the first version
drew them as large as the program's own banners, and the two that come
together at the start (logged in, the set loaded) covered the lower half of
the screen, more so with the menu open at a larger MENU SIZE. Now, at
POP-UP SIZE **SMALL** (the default):

- two lines instead of three: the title in the game's letters, with the
  unlock's points (or `RA`) in gold on its right, and the description
  under it; the `RETROACHIEVEMENTS` caption is left out;
- about half the size: at a 720-line window 43 pixels tall instead of 72,
  as wide as the text needs between 160 and 300 pixels instead of 500 (the
  two above: about 210); everything three times that on a 4K screen;
- they do not grow with MENU SIZE, so over a menu opened at EXTRA LARGE
  they stay small (the program's own banners grow with it, as before);
- stacked 6 pixels apart in the corner POP-UP CORNER says (below).

NORMAL is the earlier look: the three-line banner the size of the program's
own (14 pixels from the edges and 10 apart, as those are).

Where (POP-UP CORNER, issue #207 again): the first version of SMALL put them
in the lower left, just above the program's own banners, and over a menu
they covered the yellow button hints along its bottom. Now, by default:

- **TOP RIGHT**: right-aligned 12 pixels in from the window's right edge
  (in the window, not the picture: with a 4:3 picture they reach into the
  black bar), stacked **downward**: the oldest at the top and each newer
  one under it, so a pop-up already up never moves when another arrives,
  and the rest move up when the top one goes. SCORE / TIME / RINGS are in
  the upper *left*, so nothing of the game's is covered.
- The program's own things in that corner come first; a pop-up that would
  come within 6 pixels of one goes under it (they may be stacked, each is
  checked in turn), whatever corner the player put it in:
  - the speedrun timer and splits (top right by default; any corner),
    and the input display (any corner);
  - the touch screen's award counter tab (top right, touch controls on);
  - SHOW FPS (top right, itself under the two above), placed before the
    pop-ups each frame so they go under it rather than it under them;
  - the netplay status (top left) and the REWIND label (top centre), which
    a pop-up could reach in a narrow portrait window;
  - every touch button (START top centre, MENU / FF / REW top left, the
    face buttons lower right) as SHOW FPS sees them, each button's circle
    padded to a square.
- A pop-up with no room left under the others (a small window, many at
  once) goes over the one before it, never over one of the above and never
  past the window's edges.
- NORMAL at TOP RIGHT: the same, with the NORMAL banners, right-aligned;
  they slide in from the right instead of the left.
- **BOTTOM LEFT** is the placement before: above the program's own banners
  and, with touch controls on, above the d-pad.

Over a menu the award counter, the speedrun overlays and SHOW FPS are not
drawn, so the pop-ups sit in the very corner; at a large MENU SIZE they can
touch the menu panel's top right corner, which is empty. The program's
other notices (awards, TIME ATTACK, save states, VS RACE, netplay) are not
affected by either setting: they stay in the lower left.

The layout is `toast_layout::place_top_right` (tests `toast_layout.top_right_*`
in `tests/test_toast_queue.cpp`, with the real touch layout and SHOW FPS
placement); a run with `--autotest` logs each pop-up's box and the things it
keeps clear of.

![RA's pop-ups at TOP RIGHT, SMALL (720p, 1440p's corner pixel for pixel, under the speedrun timer and SHOW FPS, over an EXTRA LARGE menu, a phone with touch controls) and at BOTTOM LEFT](images/issue-207-ra-popups.png)

Not drawn: badges (they would mean downloading and decoding images),
challenge and progress indicators, leaderboard trackers (rcheevos submits
no leaderboard entries in casual mode).

### 2.6 Never hardcore

`rc_client_set_hardcore_enabled(client, 0)` is called when the client is
made and there is no way to turn it on: no setting, no menu row, no code
path. The tests check that the session is started with `h=0` and that no
request ever carries `h=1`.

## 3. Tested here, and what only a real account can show

Tested without an account (`chaotix_tests`, `retro.*` and
`menu.retroachievements_*`):

- the memory map, byte by byte, against rcheevos' own 32X region table;
  work RAM, SDRAM and cartridge RAM in PicoDrive's byte order; nothing past
  the 0x400 bytes of cartridge RAM;
- in a real level (BOTANIC BASE 1, 99 RINGS cheat), RA's 16-bit value at
  `$E008` is the game's ring count, 99;
- the installed ROM's hash is `47b1095e...` (the 4 MB padded image would
  give another one; the file's is used);
- a whole session against a pretend server answering in rcheevos' own
  formats (as rcheevos' tests do): login with the password, the token kept,
  the set fetched by the hash, the session started casual (`h=0`), an
  achievement on work RAM and one on SDRAM unlocked and sent with `h=0`, an
  achievement on an address outside the map marked unsupported, nothing
  unlocked while paused or by a condition that was already true when the
  pause ended, logout;
- a refused token is forgotten; no answer from the network is not a crash;
- the account file: token kept, never a password, removed by LOG OUT;
- the page: off by default, not offered without the hooks, ON/OFF, the
  name's capitals, the password masked, passed on once and then gone
  (also when the page is left), LOG OUT, the setting kept and no token in
  `chaotix.ini`;
- the pop-ups (issue #207): SMALL by default and for older settings files,
  NORMAL kept once chosen; SMALL about half of NORMAL, the same over a larger
  MENU SIZE; TOP RIGHT by default and for older files (BOTTOM LEFT kept
  once chosen), stacked downward from the corner under the speedrun timer
  and splits, SHOW FPS and the award counter, clear of every touch button
  (the real touch layout at phone sizes, landscape and portrait) and inside
  the window; at BOTTOM LEFT stacked above the program's banners and the
  touch d-pad;
- with RA off nothing changes: full `ctest` and the 33-configuration
  lockstep sweep are bit-identical to before.

Only a logged-in test can confirm (the owner's checklist before release):

1. Read RA's announcement post yourself (section 1.1) and check this page
   against it: casual only, set unmodified, the User-Agent.
2. OPTIONS > EXTRAS > RETROACHIEVEMENTS: switch on, type the name and
   password, LOG IN. Expect "LOGGED IN AS ..." then "Knuckles' Chaotix — n
   of m unlocked (casual)". STATUS shows `n/m UNLOCKED`. The log (the
   program's standard error: start it from a terminal) shows
   `Game 10023 loaded, hardcore disabled` and
   `Set ...: N/N achievements active (0 unsupported)`. **Any unsupported
   achievement means an address outside the map: report it before release.**
3. `Config/retroachievements.ini` has `User` and `Token`, no password;
   `Config/chaotix.ini` has `[RetroAchievements] Enabled = true` and no
   token.
4. Earn an easy achievement of the set in story mode (from the title, no
   cheats, default settings, widescreen on). The banner appears; RA's site
   shows the unlock as **softcore**, and the user's recent activity names
   `ChaotixRecompiled`.
5. Rich presence: the user's page on RA shows what is being played.
6. Turn 99 RINGS on: STATUS says `PAUSED: CHEATS ON` and an achievement
   that would unlock does not. Turn it off: nothing unlocks for a condition
   already met; it does once the game meets it again. The same for LEVEL
   SELECT and TIME ATTACK (`PAUSED: ...`).
7. Quit and start again: it logs in by itself with the token.
8. LOG OUT: STATUS NOT LOGGED IN, `retroachievements.ini` gone.
9. Network off (airplane mode) while playing: an unlock shows OFFLINE,
   and is sent (BACK ONLINE) when the network returns.
10. The same login and one unlock on Android and on iOS / macOS (POST
    through `ChaotixActivity.httpRequest` and NSURLSession), and on Linux
    (libcurl).
