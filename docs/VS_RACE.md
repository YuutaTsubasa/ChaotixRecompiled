# VS RACE (issue #203)

Two to four players race through a level, each with the team they pick; the
first to the goal wins. They can be on one screen, each on a device of their
own, or any mix of the two: a PC with two players, a handheld with one and a
Mac with one, say. A device's window is split between its own players' games
only, and everybody sees all the others as ghosts, as a TIME ATTACK ghost is.

They can race again without starting over, pause together, give up, and
pick the rules; see [Rules and names](#rules-and-names) and
[During a race](#during-a-race).

This is the race only. Item boxes, random monitors, speed changes, swapping
characters and the like (the issue's "modifiers") are not part of it yet; see
[Phase two](#phase-two-modifiers).

![Four players on one screen, the lobby and the ranking](images/issue-203-four-players.png)

![VS RACE on one screen](images/issue-203-vs-race.png)

## Playing

**VS RACE** is on the front menu, after NETPLAY.

* **MODE**: LOCAL (one screen, two controllers) or ONLINE.
* **PLAYERS** (LOCAL, 2 to 4) or **PLAYERS HERE** (ONLINE, 1 to 4: how many
  play on this device).
* **ZONE**, **ACT**, **TIME OF DAY**: the stage. Every zone with a clock can
  be raced (not INTRODUCTION). Online the host's stage is raced.
* **RULES AND NAMES**: below.
* **1P / 2P PLAYER** and **PARTNER** (online: **YOUR PLAYER** / **PARTNER**):
  each player's team; with more than two here they are on a page of their
  own, **TEAMS**. All may pick the same characters.
* **SPLIT SCREEN** (two players here): AUTO, TOP / BOTTOM or SIDE BY SIDE.
* **CONTROLLERS** (more than one player here): whether everyone has something
  to play with; it opens CONTROLS.
* **START RACE** (LOCAL), or **HOST A RACE** (**OPEN FOR UP TO** so many
  players) / **JOIN A RACE** (ONLINE, on NETPLAY's **PORT** and **ADDRESS**,
  which this page shows too).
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

### The lobby (ONLINE)

Hosting and joining lead to the lobby, on the same page. It lists every device
with its players and whether it is ready, and how many of the places are
taken. Everyone presses **READY TO RACE**; the race starts once all devices
are ready and there are two at least (the host with two players of its own
waits for somebody to join as well). Meanwhile the host can change the stage and the rules, which
everybody sees and has to be ready for again, and can take a device out (press
its row twice). Teams and names can be changed too; how many players a device
brings is fixed while it is connected.

A device that does not fit is told so ("the race has room for 1 more, and you
bring 2 players"). One that joins while a race is on is let into the lobby, sees that a
race is on, and is in the next one.

### The result

With two players: who won and both times, as before. With more: a ranking.
Those at the goal come first, by the frame they reached it (the same frame is
the same place); then those still on the way when the race ended; then those
who gave up, were hit with no rings (if that loses) or ran out of level,
the last to go ahead of the first; last, those who left. The ranking is the host's, so it is the
same on every device.

With more than two, whoever goes out or leaves is out of the race alone, and it goes on
while two are still in it. The last one left in has won.

* A player whose level ends without the goal (the ten-minute limit) loses.
* Online, a device that leaves, closes the program or is not heard from for
  five seconds takes its own players out. If it is the host, the race is over
  for everybody, with no result ("NO RESULT - THE HOST LEFT"); nobody takes
  over as host. (With two players the one who is left has won, as before.)
* A device whose game stands still for 20 seconds with nobody pausing, or
  which is not where the first one finished two minutes after they did, is
  taken out by the host.
* A bonus ring is part of the race (below).

### Rules and names

**VS RACE > RULES AND NAMES**. Online the host's rules count, and the other
player gets them with the race. As they come, a race is as it was in 0.18.3,
except that a pause now holds both players.

| | | |
| --- | --- | --- |
| **PAUSING** | ON (default), OFF | whether a player can pause; a pause holds everyone |
| **RACE ENDS** | 10 S AFTER THE FIRST (default) | once all are done, or ten seconds after it was decided |
| | THE FIRST FINISHES | as soon as the winner has their time |
| | ALL FINISH | once all are done, however long it takes: all times show |
| **BOSSES** | ON (default), OFF | off: act 5 ends where its boss would begin ([below](#bosses-off)) |
| **HIT WITH NO RINGS** | AS IN THE GAME (default), LOSES | a hit on the player's own character (not the partner) with no rings loses the race; a shield or invincibility protects as ever |
| **1P / 2P / 3P / 4P NAME** (online **YOUR NAME**) | none by default | up to 12 letters, digits, spaces and `- . ! ?` |
| **SHOW NAMES** | ON (default), OFF | the names over the characters' heads, small and yellow on a translucent black box; this is each player's own choice, not the host's |

A name is typed on the keyboard, or with a controller as NETPLAY's address is
(up and down step the last letter, right adds one, left deletes). A player
with no name has nothing over their head and is PLAYER 1, PLAYER 2 or YOUR
RIVAL in the results; in a race of more than two they have P1 to P4 over their
head. The boxes of names close together are moved clear of each other.

![Names, the race's pause page, and the rules](images/issue-203-vs-features.png)

### During a race

**START**, or the menu key or button, opens the race's page: **RESUME**,
**SURRENDER** and **LEAVE THE RACE**. (START does not reach the games: their
own pause would stop one player only.)

* With **PAUSING** on, every game stands still while it is open, and everyone
  sees who paused; online the others can open their own page meanwhile, and the
  race goes on when all have closed theirs. No frame of
  any game is run, so a pause, however long, changes nothing: not the race's
  frames, the times, the ghosts, nor the ten seconds at the end.
* With it off the race goes on behind the page. On one screen the others
  play on with their own controls.
* **SURRENDER** has to be pressed twice. With two players the other one wins;
  with more, the race goes on without the one who gave up, whose game runs on
  in their picture. On one screen each player has a row of their own. A player already at the goal cannot give up.

### Another race

On one screen the page has **REMATCH** after a race, selected.

Online everyone stays connected, back in the lobby: its first row is now
**RACE AGAIN**, and the last race's ranking is listed. LEAVE THE RACE, or five
seconds without a word, ends that device's connection, and the others are
told; they can race on without it, and others can join.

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

Each player plays with their own controls, as OPTIONS > CONTROLS has them;
players 3 and 4 are under its **PLAYERS 3 AND UP** (device, keyboard and
gamepad bindings each). AUTO is the default but for player 2, who has NONE
until something is chosen: one player on AUTO has the keyboard and every pad
nobody chose by number, as ever; several share those pads out, one each in
order, and if there is one too few the first goes without and has the
keyboard. The keyboard can be anyone's. The VS RACE page and a notice at the
start say who has nothing to play with. Each has their own rumble: player 2's controller feels player
2's game.

These are settings of the program, in `chaotix.ini`: `Device1` to `Device4`,
`Key.` / `Key2.` / `Key3.` / `Key4.` and `Pad.` to `Pad4.` under `[Input]`,
and `Player3`, `Partner3`, `Name3`, ..., `PlayersOnOneScreen`,
`PlayersHereOnline` and `HostForUpTo` under `[VsRace]`. Files from before mean
what they did.

**Layout.** Three or four pictures are a grid, two by two; with three the
fourth cell lists how the race stands. With two, AUTO puts the two pictures one over the other unless side by side
would show them clearly larger (by more than 15%). In a 16:9 window with
widescreen on (the usual case) one over the other is the larger: each half is
a very wide window, so each game gets the widest view ahead, which is what a
race is run by; in a tall or very wide window side by side wins. Either can be
chosen. With widescreen on, each game's margins follow its half of the window.

**Sound.** Player 1's music and every player's sound effects, mixed so that
they cannot clip (the loudest parts are pressed down, not cut). The others' music
is muted: the games play the same stage's tune slightly apart, which
sounds like an echo. Sound effects replaced by sample mods are heard from
player 1's game only; the others' are the originals.

### Online

All devices need the same release, ROM and game-changing mods, as for
NETPLAY (the host turns away a device whose game differs, saying why; a
release whose races do not fit together, as 0.19.0 and earlier with this one,
is told so with both versions). The
host forwards UDP port 7845 or all use a VPN, as for NETPLAY. Only the host
has to be reachable: what the others send each other goes through it.

Each device runs only its own players' games. Nothing waits for another: a slow link
never holds your game up. Every other player is a ghost played from what the
link brings: their start (their game the moment it took the stage, about
120-145 KB) and then their pads frame by frame. Until their start has arrived
(a second or so) there is no ghost; after that, if their pads are late the
ghost holds where it is and catches up as they come, so it is never drawn
anywhere the other player was not.

## What does not change

A race is two to four ordinary games and a referee watching them. Nothing in the game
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
* **`Race`** is the referee, for any number up to `kVsMaxPlayers`
  (`frontend/vs_limits.h`, the one place that says four). It is told each
  player's progress (on one screen by the followers, online by this device's and by the link) and decides as
  soon as the result is certain: a player at the goal on frame N wins once every
  other still in the race is known to have run frame N without reaching it.
  `ranking()` and `place()` are the order, `finished()` the end rule.
* **`Characters`** keeps what a game's characters looked like each frame (the
  32X sprites the game drew, recorded by the sprite recorder) and the camera,
  with TIME ATTACK's one-frame lag so a picture and its characters match.
* **`compose`** draws the other player into a picture at their place in the
  world (`ghost::compose`), so they appear where they really are relative to
  you, and only when that is on screen.

* **`Pause`**: who holds the race. While anyone does, the app runs no frame of
  any game in it, online on every device (each says in RUN whether its players hold). A
  device hears of another's pause a moment late, so they stop a few frames
  apart; each ghost just waits for pads as it does on a slow link, and the race
  is decided by frame numbers, not by when they were run.
* **Surrender, a hit with no rings and a level that ended without the goal**
  are a loss on a frame of that player's race. Online several can lose before
  any hears of the others: the earlier frame lost, the same on every device; with two
  players the same frame is no winner. The hit is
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

**On one screen** the app runs a `Machine` more for each further player: a
copy of player 1's game at the title (through a save state), asked for the
same stage with that player's team. Each frame player 1's game runs on the
app's thread and each of the others on one of its own (`frontend/vs_crew.h`),
at the same time; the frame goes on when all are done. The recompiled code's
dispatch tables belong to the machine, so any number can run side by side, and
each further game has copies of what changes as it draws (tile mods,
character palettes), so one cannot affect another: the race is the same as
with the games in turn, bit for bit. They take player 1's settings
(widescreen, six-button pad, ...), and each its own pad and sprite recorder.

**Online** (`net/vs_link.h`) reuses netplay's UDP socket, its address and
port, and its check that the games are the same (`Identity`), but not its
lockstep: there is nothing to keep in step. The link ("CXVS") speaks protocol
3; 0.18.0 to 0.18.3 spoke 1, 0.19.0 spoke 2. The devices form a star: each
talks to the host only, which keeps what they send for its own ghosts, passes
it on to the others, and is the referee.

* **HELLO / WELCOME / REJECT**: the joiner's identity and how many players it
  brings; a session number, or why not. They are laid out as in protocols 1
  and 2 as far as those read, so either version can tell the other that they
  differ, and which each is.
* **LOBBY**, ten times a second: from a device its players' teams and names, and whether it
  is ready for the host's offer it has seen; from the host its offer (stage
  and rules, numbered: a change is a new one), the places, and everyone who is
  there. **START**: the host, once all are ready for the same offer: the
  race's number and its players, each with their device.
* **RUN**, every 15 ms at most: for each player the receiver does not run
  itself, their progress (frames run, goal and its frame, time, out, whether
  they hold the pause, a loss and its frame, gone), their start state's size
  and CRC, and their pads (up to 240 a message, from the first the receiver
  does not yet hold, with any settings changes among them); then how many pads
  of the others the sender holds (an acknowledgement), and send / echo times
  for the ping. Lost messages need nothing more: the next one carries the same
  pads again.
* **STATE_REQUEST / STATE_CHUNK**: a start state in 1 KB chunks, asked for
  by number until all have come and the CRC matches. The host asks a device
  once and serves all the others from its copy.
* **RESULT**: the race as the host judged it, every player's goal, loss and
  time. A device takes it as it is, so all show the same ranking, and is back
  in the lobby.
* **BYE**: leaving (sent twice). Five seconds of silence is the same.

Nothing received is trusted. Lengths and counts are bounded, and stages,
teams, rules, frames and margins outside what the game has are refused; names
and reasons are cut to length and to the characters allowed before they are
kept or shown. On top of that the host

* hears a device only about its own players (it cannot speak for another's, nor
  end the race), and only with the session number it was given;
* gives an unknown address one short answer to a HELLO and keeps nothing of
  it: the session number is made from the address with a secret, and only a
  device that sends it back has a place. So a forged sender address gets
  nobody much traffic, and cannot fill the lobby;
* keeps at most 1 MB of start state, an hour of pads and 65,536 settings
  changes for a player (taking more is refused), for at most four players;
* looks at 64 messages from a device and 16 from strangers each pass, and
  sends at most 96 chunks of start states in 100 ms, to all devices together,
  so one device cannot use up the host's time or its upload;
* takes out a device that stands still or never arrives (above).

For the host's upload: in a race of four devices it sends each of the other
three the pads of three players about 60 times a second, some 300 bytes each
time, so about 60 KB/s in all; and at the start some 1.3 MB of start states,
at most about 1 MB/s. On a slower upload part of that is lost and asked for
again, so the ghosts appear later.

The ghost is a `ghost::Player` in live mode, on a machine of its own on its
own thread (the interpreters, as TIME ATTACK's ghost): fed the pads as they
arrive, it runs no further than it has pads for.

## Cost

Measured on the development PC (`chaotix_headless`, BOTANIC BASE 1, the
recorded run for every player, 2525 frames, the recompiled code), all games of
a frame together:

| | in turn, on one thread | each on a thread (the program) |
| --- | --- | --- |
| two games | 2.1 ms average, 6.7 worst | 1.1 ms average, 3.6 worst |
| four games | 4.2 ms average, 9.7 worst | 1.1 ms average, 3.2 worst |

A frame is 16.7 ms. This is the emulation alone; drawing the pictures comes on
top. On an AYN Thor (Snapdragon 8 Gen 2), measured before this with 0.19.0's
code, two games in turn took 1.5 to 2.5 ms, and four on two threads the same.
SHOW FPS's EMU says how a device does, 60.0 is full speed.

Online costs a device its own players' games plus a ghost for every other
player, each on a thread of its own, as in a TIME ATTACK run with a ghost
(GHOSTS.md: some 12-40 ms a frame for the ghost on a phone's core). The games
here are not held up by them; on a slow phone the ghosts lag behind instead.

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
  `tests/test_vs_race.cpp` and `tests/test_menu.cpp` have the rules, names
  and pages without the ROM.
* `tests/test_vs_link.cpp` (no ROM): the link with two to four devices in
  every mix of players, through latency, jitter and loss: the lobby, the race,
  pauses, giving up, a device leaving or cut off at each stage, the host going,
  further races, a late joiner, one that does not fit, both directions of a
  version mismatch, and hostile messages (another's players, floods, garbage,
  oversized and damaged start states, goals in the past).
* `tests/test_vs_players.cpp` (no ROM): who has which controller, the threads,
  the mix of sounds, and the settings of four players and of a 0.19.0 file.
* `tests/test_vs_four.py` (`vs_race_four`): the real game with three and four
  players: on one screen, in turn and on threads, the same to the last line;
  online as 2+1+1, 2+2, 3+1, 1+1+1 and 1+1+1+1 through latency and loss, every
  ghost its owner's game frame for frame and every device with the same
  ranking; pauses, giving up, a device leaving and one cut off, the host
  going, a second race; and three processes (2+1+1) over UDP.
* `tests/test_time_attack.cpp`: TIME ATTACK's run still ends in the bonus
  stage; a race's goes on through it on the level's own clock.
* `tests/test_vs_race_app.py` (`vs_race_split_screen`): the program itself,
  split one over the other in 16:9 and side by side in 32:9; pausing,
  surrendering and a rematch on one screen, two programs racing twice on
  one connection over UDP, and three (2+1+1) with a ranking.

By hand: `chaotix_headless --vs-race FRAME:PLACE:LEVEL:TIME:P1:P1C:P2:P2C[:P3:P3C[:P4:P4C]]`
(or `--vs-ghost1 FILE` to `--vs-ghost4` to play recorded runs), with
`--vs-press P:FRAME:BUTTON[:DUR]`, `--vs-fuzz P:SEED`, `--vs-pause P:FRAME:N`,
`--vs-delay P:N[:FROM]`, `--vs-poke P:FRAME:ADDR:VALUE`,
`--vs-layout`, `--vs-shot FRAME:PNG`, `--vs-loopback MS:MS:PCT`,
`--vs-host PORT` / `--vs-join ADDR`, `--vs-leave P:FRAME`, `--vs-cut P:FRAME`,
`--vs-rules pause=0,end=first|both|after,bosses=0,rings=1`, `--vs-name P:NAME`,
`--vs-hold P:FRAME:N` (the race's pause; `--vs-pause` is the game's own),
`--vs-surrender P:FRAME`, `--vs-races N`, `--vs-next PLACE:LEVEL:TIME[:RULES]`,
`--vs-leave-between P`, `--vs-cut-between P` (a frame may be `RACE/FRAME`).
`--no-boss` is BOSSES OFF for a single game. `--vs-together` runs a device's
games on threads, as the program does. With `--vs-loopback`, `--vs-devices
2+1+1` says who is on which device. Over UDP, `--vs-here N` players are here,
whose options are those of player `--vs-first P` and on, and the device is
ready once `--vs-wait N` are in the lobby.

A race between a PC with two players, a handheld and a Mac, each playing a
recorded run (`--ghost-record`; two of them set off 60 and 90 frames late):

```
PC:       chaotix_headless --rom ROM --vs-host 7845 --vs-here 2 --vs-wait 4 --vs-ghost1 run.ghost --vs-ghost2 run.ghost --vs-delay 2:60 --vs-threaded --vs-together --vs-name 1:PC1 --vs-name 2:PC2
Handheld: chaotix_headless --rom ROM --vs-join PC-ADDRESS:7845 --vs-first 3 --vs-wait 4 --vs-ghost3 run.ghost --vs-threaded --vs-name 3:THOR
Mac:      chaotix_headless --rom ROM --vs-join PC-ADDRESS:7845 --vs-first 4 --vs-wait 4 --vs-ghost4 run.ghost --vs-delay 4:90 --vs-threaded --vs-name 4:MAC
```

The program takes `--vs-race` (the same spec, started at FRAME),
`--vs-press [P3:]FRAME:BUTTON:DUR` for player 2 (or P), `--vs-layout`, and
`--vs-host PORT` / `--vs-join ADDR` (the stage and team from `--vs-race`) with
`--vs-here N`, `--vs-up-to N`, `--vs-names A,B,...`, and `--vs-ready N`: ready
for the first race once N players are in the lobby.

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
