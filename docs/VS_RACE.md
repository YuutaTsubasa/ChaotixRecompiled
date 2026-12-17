# VS RACE (issue #203)

Two players race through a level, each with the team they pick; the first to
the goal wins. On one screen the window is split between the two games; online
each player sees their own game with the other drawn in it as a ghost, as a
TIME ATTACK ghost is.

This is the race only. Item boxes, random monitors, speed changes, swapping
characters and the like (the issue's "modifiers") are not part of it yet; see
[Phase two](#phase-two-modifiers).

![VS RACE on one screen](images/issue-203-vs-race.png)

## Playing

**VS RACE** is on the front menu, after NETPLAY (and on the pause menu while a
race is on, to see it or leave it).

* **MODE**: LOCAL (one screen, two controllers) or ONLINE.
* **ZONE**, **ACT**, **TIME OF DAY**: the stage. Every zone with a clock can
  be raced (not INTRODUCTION). Online the host's stage is raced.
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
pause stops the clock but not the race.

The result is shown when it is decided ("PLAYER 1 WINS", "A DEAD HEAT",
"YOU WIN - YOUR RIVAL LEFT", ...) with both times, filled in as they come (a
time settles a few frames after the goal, and reads GOAL until then). When
both have finished (or ten seconds after it was decided, for the one still on
the way) the games go back to the title and the VS RACE page opens with the
result. A winner who is still on the way, because the other left or ran out
of level, is not cut short: the race goes on until they reach the goal, so
the result has their time.

* A player whose level ends without the goal (the ten-minute limit) loses.
* Online, a player who leaves, closes the program or is not heard from for
  five seconds loses.
* A bonus ring is part of the race (below).

### Bonus rings

A level's bonus ring takes the player into the bonus stage and back to the
level, as in the game alone; the race goes on through it. The race's frames
keep counting while a player is in the bonus stage, since that is real time
spent: a trip there is a detour, and the other player can get ahead. The time
shown is the level's own clock, as the HUD shows it, which counts the bonus
stage the game's way (at the stage's half rate; it stands still on the way in
and out). As with a pause, the winner is the first to the goal in frames, and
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
NETPLAY (the host turns away a player whose game differs, saying why). The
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
is changed: the stage is asked for the way LEVEL SELECT asks for it, and each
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

**On one screen** the app runs a second `Machine`: a copy of player 1's game
at the title (through a save state), asked for the same stage with player 2's
team. Each frame player 1's game runs, then player 2's, the recompiled code
bound to each in turn (`bind_recompiled_code`, as netplay's tests and the
music player already do on one thread). Player 2's game takes player 1's
settings (widescreen, six-button pad, ...), player 2's pad and its own
sprite recorder.

**Online** (`net/vs_link.h`) reuses netplay's UDP socket, its address and
port, and its check that both games are the same (`Identity`), but not its
lockstep: there is nothing to keep in step. The link ("CXVS", protocol 1):

* **HELLO / WELCOME / REJECT**: the joiner's identity and team; the host's
  stage and team, or why not.
* **RUN**, every 15 ms at most: the sender's progress (frames run, goal and
  its frame, time, out), its start state's size and CRC, and its pads (up to
  240 a message, from the first the other side does not yet hold, with any
  settings changes among them), the other side's pads it holds (an
  acknowledgement), and send / echo times for the ping. Lost messages need
  nothing more: the next one carries the same pads again.
* **STATE_REQUEST / STATE_CHUNK**: the start state in 1 KB chunks, asked for
  by number until all have come and the CRC matches.
* **BYE**: leaving (sent twice). Five seconds of silence is the same.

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
* `tests/test_time_attack.cpp`: TIME ATTACK's run still ends in the bonus
  stage; a race's goes on through it on the level's own clock.
* `tests/test_vs_race_app.py` (`vs_race_split_screen`): the program itself,
  split one over the other in 16:9 and side by side in 32:9.

By hand: `chaotix_headless --vs-race FRAME:PLACE:LEVEL:TIME:P1:P1C:P2:P2C`
(or `--vs-ghost1 / --vs-ghost2 FILE` to play recorded runs), with
`--vs-press P:FRAME:BUTTON[:DUR]`, `--vs-fuzz P:SEED`, `--vs-pause P:FRAME:N`,
`--vs-delay P:N[:FROM]`, `--vs-poke P:FRAME:ADDR:VALUE`,
`--vs-layout`, `--vs-shot FRAME:PNG`, `--vs-loopback MS:MS:PCT`,
`--vs-host PORT` / `--vs-join ADDR`, `--vs-leave P:FRAME`, `--vs-cut P:FRAME`.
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
