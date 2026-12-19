# VS RACE (issue #203)

Two players race through a level, each with the team they pick; the first to
the goal wins. On one screen the window is split between the two games; online
each player sees their own game with the other drawn in it as a ghost, as a
TIME ATTACK ghost is.

The two can race again without starting over, pause together, give up, and
pick the rules; see [Rules and names](#rules-and-names) and
[During a race](#during-a-race).

This is the race only. Item boxes, random monitors, speed changes, swapping
characters and the like (the issue's "modifiers") are not part of it yet; see
[Phase two](#phase-two-modifiers).

![VS RACE on one screen](images/issue-203-vs-race.png)

## Playing

**VS RACE** is on the front menu, after NETPLAY.

* **MODE**: LOCAL (one screen, two controllers) or ONLINE.
* **ZONE**, **ACT**, **TIME OF DAY**: the stage. Every zone with a clock can
  be raced (not INTRODUCTION). Online the host's stage is raced.
* **RULES AND NAMES**: below.
* **1P / 2P PLAYER** and **PARTNER** (online: **YOUR PLAYER** / **PARTNER**):
  each player's team. Both may pick the same characters.
* **SPLIT SCREEN** (LOCAL): AUTO, TOP / BOTTOM or SIDE BY SIDE.
* **START RACE** (LOCAL), or **HOST A RACE** / **JOIN A RACE** (ONLINE, on
  NETPLAY's **PORT** and **ADDRESS**, which this page shows too).
* **STATUS**: what the race is doing (once it is over, the last race's
  result and times); **LEAVE THE RACE** ends it (online, leaving is losing).

Each game starts from the title screen and is taken to the stage the way
LEVEL SELECT does (no save is written). The race starts for each player the
frame their game takes the stage, and is counted in frames from there: the
first to reach the goal in fewer frames wins; the same frame is a **dead
heat**. The times shown are the level clock, as TIME ATTACK shows them; a
pause holds the clock and the race alike (below).

The result is shown when it is decided ("PLAYER 1 WINS", "A DEAD HEAT",
"YOU WIN - YOUR RIVAL LEFT", ...) with both times, filled in as they come (a
time settles a few frames after the goal, and reads GOAL until then). When
the race ends (by its **RACE ENDS** rule) the games go back to the title and the VS RACE page opens with the
result. A winner who is still on the way, because the other left or ran out
of level, is not cut short: the race goes on until they reach the goal, so
the result has their time.

* A player whose level ends without the goal (the ten-minute limit) loses.
* Online, a player who leaves, closes the program or is not heard from for
  five seconds loses.
* A bonus ring is part of the race (below).

### Rules and names

**VS RACE > RULES AND NAMES**. Online the host's rules count, and the other
player gets them with the race. As they come, a race is as it was in 0.18.3,
except that a pause now holds both players.

| | | |
| --- | --- | --- |
| **PAUSING** | ON (default), OFF | whether a player can pause; a pause holds both |
| **RACE ENDS** | 10 S AFTER THE FIRST (default) | once both are done, or ten seconds after it was decided |
| | THE FIRST FINISHES | as soon as the winner has their time |
| | BOTH FINISH | once both are done, however long it takes: both times show |
| **BOSSES** | ON (default), OFF | off: act 5 ends where its boss would begin ([below](#bosses-off)) |
| **HIT WITH NO RINGS** | AS IN THE GAME (default), LOSES | a hit on the player's own character (not the partner) with no rings loses the race; a shield or invincibility protects as ever |
| **1P / 2P NAME** (online **YOUR NAME**) | none by default | up to 12 letters, digits, spaces and `- . ! ?` |
| **SHOW NAMES** | ON (default), OFF | the names over the characters' heads, small and yellow on a translucent black box; this is each player's own choice, not the host's |

A name is typed on the keyboard, or with a controller as NETPLAY's address is
(up and down step the last letter, right adds one, left deletes). A player
with no name has nothing over their head and is PLAYER 1, PLAYER 2 or YOUR
RIVAL in the results.

![Names, the race's pause page, and the rules](images/issue-203-vs-features.png)

### During a race

**START**, or the menu key or button, opens the race's page: **RESUME**,
**SURRENDER** and **LEAVE THE RACE**. (START does not reach the games: their
own pause would stop one player only.)

* With **PAUSING** on, both games stand still while it is open, and both
  players see who paused; online the other player can open their own page
  meanwhile, and the race goes on when both have closed theirs. No frame of
  either game is run, so a pause, however long, changes nothing: not the race's
  frames, the times, the ghosts, nor the ten seconds at the end.
* With it off the race goes on behind the page. On one screen the other
  player plays on with their own controls.
* **SURRENDER** has to be pressed twice. The other player wins, and the race
  ends for both three seconds later. On one screen each player has a row of
  their own. A player already at the goal cannot give up.

### Another race

On one screen the page has **REMATCH** after a race, selected.

Online the two stay connected. The page has **RACE AGAIN**: the next race
starts when both players have pressed it. Until then the host can change the
stage and the rules, and the other player sees them as they change (a change
asks them again whether they are ready); each can pick another team. LEAVE THE
RACE, or five seconds without a word, ends the connection, and the other
player is told.

### Bonus rings

A level's bonus ring takes the player into the bonus stage and back to the
level, as in the game alone; the race goes on through it. The race's frames
keep counting while a player is in the bonus stage, since that is real time
spent: a trip there is a detour, and the other player can get ahead. The time
shown is the level's own clock, as the HUD shows it, which counts the bonus
stage the game's way (at the stage's half rate; it stands still on the way in
and out). The winner is the first to the goal in frames, and
the clocks may read otherwise.

While a player is in the bonus stage they are not drawn in the other's
picture (the bonus stage is not the level the other is in), and nothing is
drawn over theirs; they appear again when they are back in the level. Online
the ghost follows the other player into the bonus stage and back the same
way, frame for frame.

The special stage, through the goal's giant ring, comes after the goal: the
race is decided by then.

### On one screen (LOCAL)

Player 1 plays with player 1's controls and player 2 with player 2's, as
OPTIONS > CONTROLS has them (with AUTO, each takes a pad the other has not
claimed). Each has their own rumble: player 2's controller feels player 2's
game.

**Layout.** AUTO puts the two pictures one over the other unless side by side
would show them clearly larger (by more than 15%). In a 16:9 window with
widescreen on (the usual case) one over the other is the larger: each half is
a very wide window, so each game gets the widest view ahead, which is what a
race is run by; in a tall or very wide window side by side wins. Either can be
chosen. With widescreen on, each game's margins follow its half of the window.

**Sound.** Player 1's music and both players' sound effects. Player 2's music
is muted: the two games play the same stage's tune slightly apart, which
sounds like an echo. Sound effects replaced by sample mods are heard from
player 1's game only; player 2's are the originals.

### Online

Both players need the same release, ROM and game-changing mods, as for
NETPLAY (the host turns away a player whose game differs, saying why; a
release whose races do not fit together, as 0.18.3 and earlier with this one,
is told so with both versions). The
host forwards UDP port 7845 or both use a VPN, as for NETPLAY.

Each side runs only its own game. Nothing waits for the other: a slow link
never holds your game up. The other player is a ghost played from what the
link brings: their start (their game the moment it took the stage, about
120-145 KB) and then their pads frame by frame. Until their start has arrived
(a second or so) there is no ghost; after that, if their pads are late the
ghost holds where it is and catches up as they come, so it is never drawn
anywhere the other player was not.

## What does not change

A race is two ordinary games and a referee watching them. Nothing in the game
is changed (but for act 5 when BOSSES is off, in that race only): the stage is asked for the way LEVEL SELECT asks for it, and each
game runs exactly as it would on its own. Normal play, TIME ATTACK, LEVEL
SELECT, netplay, saves and lockstep are as they were (the full test suite and
the lockstep sweep of every configuration pass unchanged).

During a race, as during a TIME ATTACK run:

* Achievements and RetroAchievements are paused ("VS RACE").
* Cheats, lobby shortcuts, the ring tether and Chaos Forms are off (the online
  ghost replays the other game without the other side's options, so neither
  side has any).
* Save states, rewind and fast-forward are off.
* NETPLAY, TIME ATTACK, LEVEL SELECT and ZONE TOUR cannot be started.

## How it works

`frontend/vs_race.h`:

* **`Follower`** watches one game: the frame it took the stage, every frame
  after, the goal (TIME ATTACK's own tracker, `time_attack::Run`), the time
  once the clock has settled, or the level ending without the goal. Its run
  goes on through the bonus stage (`Run::through_bonus`; TIME ATTACK's runs
  still end there, as they always have): the bonus stage keeps the level's
  game mode and its zone and level, but for a moment of WORLD ENTRANCE 3 as
  it loads, which ended the run (issue #203: the player lost). What tells it
  apart is the routine the level engine runs each frame, the long at
  `FFC032`: `$884D58` in play, `$8BE27A` from the touch of the bonus ring
  until the player is back. The time after a trip is the HUD's clock,
  `FFE010` (minutes, seconds and frames), plus the HUD's lag, which is what
  the counter-based time gives without one; the counter itself runs on
  through the bonus stage at full rate.
* **`Race`** is the referee. It is told each player's progress (on one screen
  by both followers, online by this side's and by the link) and decides as
  soon as the result is certain: a player at the goal on frame N wins once the
  other is known to have run frame N without reaching it. It is put away
  once both are done, or once the winner is done and ten seconds have passed
  (`Race::winner_done`).
* **`Characters`** keeps what a game's characters looked like each frame (the
  32X sprites the game drew, recorded by the sprite recorder) and the camera,
  with TIME ATTACK's one-frame lag so a picture and its characters match.
* **`compose`** draws the other player into a picture at their place in the
  world (`ghost::compose`), so they appear where they really are relative to
  you, and only when that is on screen.

* **`Pause`**: who holds the race. While either does, the app runs no frame of
  any game in it, online on both sides (each says in RUN whether it holds). A
  side hears of the other's pause a moment late, so the two stop a few frames
  apart; each ghost just waits for pads as it does on a slow link, and the race
  is decided by frame numbers, not by when they were run.
* **Surrender, a hit with no rings and a level that ended without the goal**
  are a loss on a frame of that player's race. Online both can lose before either hears of the other: the earlier
  frame lost, the same on both sides; the same frame is no winner. The hit is
  read where the game decides what a hit does (`$88FC32`, after shields,
  invincibility and flashing have been ruled out) by a hook that only counts.

### Bosses off

`runtime/boss_skip.h`, with `Machine::bosses_off` set for the race. The
level's own end is used, not a warp: every attraction's act 5 makes its boss as
an object when the arena is reached, and the last hit on any boss sets off the
same ending (the explosions, then the goal). With bosses off the object made
there is a boss already past its last hit, so the level goes on from that point
as after a won fight. The race's goal is the same one as ever.

It works in **all five** attractions (BOTANIC BASE, SPEED SLIDER, AMAZING
ARENA, TECHNO TOWER, MARINA MADNESS), checked at all four times of day with
the widescreen view on, and in 4:3, each to the goal and back to the lobby, the
recompiled code and the interpreter in lockstep. (The checks put the characters
at the arena; nobody played the way there.) AMAZING ARENA reached with its
lights still off has no fight in the original either, and is as it was. Other acts and places have no boss and
are not touched. It is part of `ghost::Settings`, so the other side's ghost
plays by it too.

**On one screen** the app runs a second `Machine`: a copy of player 1's game
at the title (through a save state), asked for the same stage with player 2's
team. Each frame player 1's game runs, then player 2's, the recompiled code
bound to each in turn (`bind_recompiled_code`, as netplay's tests and the
music player already do on one thread). Player 2's game takes player 1's
settings (widescreen, six-button pad, ...), player 2's pad and its own
sprite recorder.

**Online** (`net/vs_link.h`) reuses netplay's UDP socket, its address and
port, and its check that both games are the same (`Identity`), but not its
lockstep: there is nothing to keep in step. The link ("CXVS", protocol 2;
0.18.0 to 0.18.3 spoke protocol 1):

* **HELLO / WELCOME / REJECT**: the joiner's identity, team and name; the
  host's stage, rules, team and name, or why not. HELLO and REJECT are laid out
  as in protocol 1, so either version can tell the other that they differ.
* **RUN**, every 15 ms at most: the sender's progress (frames run, goal and
  its frame, time, out, whether it holds the pause, a loss or the end of its level and that frame),
  which race it is about, its start state's size and CRC, and its pads (up to
  240 a message, from the first the other side does not yet hold, with any
  settings changes among them), the other side's pads it holds (an
  acknowledgement), and send / echo times for the ping. Lost messages need
  nothing more: the next one carries the same pads again.
* **STATE_REQUEST / STATE_CHUNK**: the start state in 1 KB chunks, asked for
  by number until all have come and the CRC matches.
* **LOBBY**, between races: the host's offer (stage and rules, numbered: a
  change is a new one), each side's team and name, and whether it is ready for
  that offer. **START**: the host, once both are ready for the same one. What
  is still on the way from the race before carries its number and is dropped.
* **BYE**: leaving (sent twice). Five seconds of silence is the same.

Nothing received is trusted: lengths, counts and the state's size are bounded,
stages, teams, rules, frames and margins outside what the game has are
refused, and names and reasons are cut to length and to the characters allowed
before they are kept or shown.

The ghost is a `ghost::Player` in live mode, on a machine of its own on its
own thread (the interpreters, as TIME ATTACK's ghost): fed the pads as they
arrive, it runs no further than it has pads for.

## Cost

Measured on the development PC (`chaotix_headless --vs-race`, BOTANIC BASE 1,
the recorded run on both sides, recompiled code):

| | ms a frame |
| --- | --- |
| one game, recompiled code, with the sprite recorder | 0.61-0.63 |
| both games of a race on one screen, the rebinding included | 1.25 average, 2.26 worst |
| for comparison: one game without the recorder | about 0.43 |

So a race on one screen costs about three times one game's emulation (two
games plus the sprite recorders). On a PC that is nothing (16.7 ms a frame).
A phone is roughly 3-10 times slower than the PC (MENU_ART.md), so both games
together would take some 4-13 ms a frame, and the split picture is drawn
twice: a recent phone keeps up, an older or 32-bit one may not (SHOW FPS's
EMU says, 60.0 is full speed).

Online costs one game plus its ghost on another core, exactly as a TIME ATTACK
run with a ghost (GHOSTS.md: some 12-40 ms a frame for the ghost on a phone's
core). Your own game is not held up by it; on a slow phone the ghost lags
behind instead.

## Testing it

* `tests/test_vs_race.cpp` (no ROM): the referee (start, finish, winner, dead
  heat, leaving, a level ended without the goal, a winner still on the way
  waited for), a follower through a bonus stage, the split, and the link over
  the in-process network with latency, jitter and loss (start and every pad
  carried in order, leaving, silence, another ROM turned away, a host that
  never answers).
* `tests/test_vs_race.py` (`vs_race`): a finished run's ghost played by both
  players. On one screen the same run is a dead heat, each picture has the
  other drawn exactly where its own characters are, and the split screen is
  written; a half-second pause loses; online, each side's ghost of the other
  is that game frame for frame; leaving and going silent lose; and two
  processes race over real UDP. Issue #203's two bugs: the winner whose rival
  left goes on to the goal and has their time; and a bonus ring put on
  player 1 near the end of the run (`--vs-poke`, as
  `bonus_stage_from_a_level` does) takes it into the bonus stage and back,
  on one screen and online, the race going on to both goals, player 1's time
  the HUD's (0'48"63), nothing drawn for or over it in the bonus stage, and
  the online ghost the other game frame for frame through it.
* `tests/test_vs_features.py` (`vs_race_features`): pauses, surrender, the end
  rules, hit with no rings, bosses off in all five attractions, three races on
  one connection, the second on another stage, and a player lost while paused
  or between races, through 5% loss; every ghost the other game frame for
  frame and both sides' results the same; and two processes over real UDP.
  `tests/test_vs_race.cpp` and `tests/test_menu.cpp` have the rules, names,
  link and pages without the ROM.
* `tests/test_time_attack.cpp`: TIME ATTACK's run still ends in the bonus
  stage; a race's goes on through it on the level's own clock.
* `tests/test_vs_race_app.py` (`vs_race_split_screen`): the program itself,
  split one over the other in 16:9 and side by side in 32:9; pausing,
  surrendering and a rematch on one screen, and two programs racing twice on
  one connection over UDP.

By hand: `chaotix_headless --vs-race FRAME:PLACE:LEVEL:TIME:P1:P1C:P2:P2C`
(or `--vs-ghost1 / --vs-ghost2 FILE` to play recorded runs), with
`--vs-press P:FRAME:BUTTON[:DUR]`, `--vs-fuzz P:SEED`, `--vs-pause P:FRAME:N`,
`--vs-delay P:N[:FROM]`, `--vs-poke P:FRAME:ADDR:VALUE`,
`--vs-layout`, `--vs-shot FRAME:PNG`, `--vs-loopback MS:MS:PCT`,
`--vs-host PORT` / `--vs-join ADDR`, `--vs-leave P:FRAME`, `--vs-cut P:FRAME`,
`--vs-rules pause=0,end=first|both|after,bosses=0,rings=1`, `--vs-name P:NAME`,
`--vs-hold P:FRAME:N` (the race's pause; `--vs-pause` is the game's own),
`--vs-surrender P:FRAME`, `--vs-races N`, `--vs-next PLACE:LEVEL:TIME[:RULES]`,
`--vs-leave-between P`, `--vs-cut-between P` (a frame may be `RACE/FRAME`).
`--no-boss` is BOSSES OFF for a single game.
The program takes `--vs-race` (the same spec, started at FRAME),
`--vs-press FRAME:BUTTON:DUR` for player 2, `--vs-layout`, and
`--vs-host PORT` / `--vs-join ADDR` (the stage and team from `--vs-race`).

## Phase two: modifiers

Items, random monitors, speed changes and swaps act on a game, so they need
more than watching it:

* **A shared random stream.** Both games must get the same items at the same
  moments: a seed agreed at the start (online, in WELCOME) and events keyed to
  race frames.
* **Writing into a game.** A speed change or a monitor's effect is a change to
  the game's RAM (as cheats and the ring tether make) or a patch of its code,
  applied at a frame boundary. Each needs its own research into the game's
  variables, like the tether's.
* **Effects on the other player** (slowing the leader, swapping places) cross
  from one game to the other: on one screen that is direct; online it is a
  new message, applied at a frame the receiver has not run yet, so the
  sender's ghost of the receiver must learn of it too (the receiver's pads
  are no longer the whole story: its effects list goes with them).
* **Ghost replay with modifiers**: `ghost::Settings` (or a new event list)
  carrying the effects, so the online ghost stays the other game frame for
  frame.

The race itself (start, referee, results, transport) stays as it is.
