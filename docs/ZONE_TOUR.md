# ZONE TOUR (issue #160)

The game as one straight road, the way the classic Sonic games go, for players
who find the original's lobby long and its levels scattered. ZONE TOUR is the
second entry of the title screen's menu. START GAME and the original game are
as they were.

    ISOLATED ISLAND -> BOTANIC BASE -> SPEED SLIDER -> MARINA MADNESS
        -> AMAZING ARENA -> TECHNO TOWER -> WORLD ENTRANCE (final battle) -> ending

Three levels of each attraction, the game's 3, 4 and 5 (the last, with its
boss), shown as act 1/3, 2/3 and 3/3. The lobby, the roulette room and the
Combi Catcher are left out. (Until 0.16.x it was two, 4 and 5; see "The file"
for how those slots go on.)

## Playing it

![The slots](images/issue-160-slots.png)

- **Three slots** of its own, apart from the game's DATA slots. A slot shows
  where it is (`SPEED SLIDER 2/3`), its characters and its Chaos Rings. DELETE
  SLOT (press it twice) empties one, to start it over.
- **A slot's page** shows the stop that comes next and picks PLAYER, PARTNER
  and PLAYERS, as LEVEL SELECT does. They can be changed every time the slot is
  opened from here. ISOLATED ISLAND is always Knuckles, who finds Espio there:
  the choice counts from BOTANIC BASE on.
- **PARTNER NONE** (1 player) plays the attractions alone, as PARTNER SOLO does
  (RING_TETHER.md), except that the partner is called back for a moment where
  the game cannot go on without one (see "Alone" below), so a tour alone can
  always be finished. The island and the final battle keep a partner, but
  awards are paused at every stop while NONE is picked, the final battle and
  the ending included: a tour finished with NONE earns none of the tour's
  awards.
- **The route screen** comes up after each level: how it went, where you are,
  what comes next. Any button goes on; Escape or the menu button (LEAVE on a
  touch screen) goes to the slots.
- **The slot is saved after each level.** BACK TO TITLE loses only the level
  being played.
- A level that ends without being cleared (time over, no rings left) comes
  again. So does AMAZING ARENA when its lights are still out at the goal: that
  is the game's own rule, and the route screen says THE LIGHTS ARE STILL OUT.
- **Time of day**: each zone starts at a random one, and a cleared level moves
  it one step on (NIGHT goes round to MORNING).
- **Chaos Rings**: the giant ring at a goal (50 rings) leads to the special
  stages as ever, and the number won decides the ending as ever.
- Not during netplay: the pages say so, and a session cannot be started from
  within the tour.
- Save states, rewind, fast-forward and cheats work as in story mode (cheats
  stop the awards). A save state of some other scene, loaded during the tour,
  leaves it: that game goes on, and the tour waits in its slot.

![A slot's page](images/issue-160-slot.png)
![The route screen](images/issue-160-route-3.png)
![BOTANIC BASE, started by the tour](images/issue-160-level.png)

## Alone

PARTNER SOLO sends the partner away the game's own way and counts the player
twice in the objects that wait for both characters (RING_TETHER.md, section
3). A few places in levels 3-5 need more than that, and ZONE TOUR with PARTNER
NONE plays a SOLO of its own (`tether::Partner::Tour`) that also handles them.
Only the tour picks it (`tether::partner_in_force`). AMAZING ARENA's springs
and platforms, below, were first handled for the tour only; since issue #206
GAMEPLAY > PARTNER SOLO, LEVEL SELECT's NONE and the lobby shortcut's NONE
count the player twice there as well. The boss's claw is still the tour's
only (with SOLO, CALL brings the partner back for it); the original game is
as it was.

- **BOTANIC BASE 5's boss.** Walking into its arena shuts it (`FFC21C` bit 2,
  $8A6CB8). A claw ($8B36F8, of the boss object at $8B4A68) then waits for
  both characters in play (`FFFCEA` bit 0), flies to the partner, takes it up
  to Eggman's robot and the fight starts with the partner held (`FFC21D` bit
  4). With the partner away it waits for ever: an empty, locked arena. The
  tour lends the partner: while the arena is shut and the claw waits, the
  partner is let come back (the game's return to the player's side, as CALL
  does) and is not sent away again until 60 frames after the claw last waited
  for it. The claw takes it, the robot holds it as in the original, and each
  time the claw waits again (the partner was knocked away) it is lent again.
  Once the partner is free and nothing waits, it is sent away as before.
- **AMAZING ARENA's weighted springs** (object 0x38, put up by 0x34; 9-15 in
  each of levels 3-5): a spring counts the characters standing on it into
  `+2D` and only gives way under two ($89DBE2 waiting, $89DC46 pressed down);
  then it throws both up ($88FB26 sets their velocity). The tour counts the
  player twice there, as SOLO does in the objects of section 3. The partner
  stays away: the velocity it is given changes nothing while it is.
  GAMEPLAY > PARTNER SOLO (and the NONEs that play it) counts the player
  twice here too since issue #206, where a SOLO player stood on a spring for
  ever.
- **AMAZING ARENA's floating platforms** (object 0x1C, $89DD98; 5-6 in each
  of levels 3-5) wait for both to stand on them before they carry them along
  their track ($89DE66), and again at the far end ($89E03A). Counted twice
  the same way, by SOLO too (issue #206).

![BOTANIC BASE 5's boss, alone](images/issue-160-solo-boss.png)
![AMAZING ARENA's weighted spring, alone](images/issue-160-solo-spring.png)
![AMAZING ARENA's floating platform, alone](images/issue-160-solo-platform.png)

The rest of levels 3-5 and the bosses were looked over for anything else that
waits for the partner: every compare of a count of both characters with 2
after two `$88F980` calls on `[FFE034]` and `[FFE036]` (the pattern of section
3) is handled, and of the places that read `FFFCEA` bit 0 only the claw waits
on it (the others are the characters' own code, the camera, the tether, and
the clock's warning, $8A9D68, which only stays quiet). The other bosses'
arenas shut for the player alone (their trigger, $8A6C6A, looks at
`[FFE034]` only). ISOLATED ISLAND and the final battle are outside SOLO's
scope (they keep their partner).

## How it works

Nothing in the game is patched. Each stop is started as TIME ATTACK and LEVEL
SELECT start one (LEVEL_SELECT.md): a stage request, taken at the game's mode
dispatcher from the title screen, NO SAVE (`FFE01C` = `FFFF`). The front end
then watches the game's memory (`zone_tour::Session`), and when the stop is
over puts the title screen back, as LEVEL SELECT does.

The request (`stage_select::Request`) gained two things:

- `story`: what loading a DATA slot would have put there ($8BE4F6). The Chaos
  Ring count `FFE01A` and the score `FFE00A` from the tour's slot, and every
  attraction's progress byte (`FFDFFE` + place) at a new game's 1, the stop's
  own at the level being played.
- `new_game`: ISOLATED ISLAND as START on an empty slot of DATA LOAD starts it
  ($8BEF6C transcribed): the opening, mode `0x58`, Knuckles and Espio. The
  stage select's own INTRODUCTION will not do: it sets `FFDFE6`, and with it
  set the island goes back to the title instead of on to its next part
  ($888F68).

| The stop | is over, cleared | is over, not cleared |
| --- | --- | --- |
| ISOLATED ISLAND | mode `0x48`, PLAYER SELECT ($890FF0), or the lobby (under a minute, $890F5C leaves the choice to a stale register) | the title screen (its clock ran out, $8AB770) |
| an attraction's level | the lobby (mode `0x18`, WORLD ENTRANCE 0) with the progress byte moved on | the lobby with the byte as it was |
| the final battle | mode `0x28`, the ending ($894472); the slot is COMPLETE from here | the lobby |

The end of every level goes through $890EFC, special stage or not ($885C3E
goes back to it), and $890F88 is the only place that moves a progress byte on.
In AMAZING ARENA it is skipped unless bit 5 of `FFC21D`, the lights, is set
($890F7E). The lobby is told by its level 0: the bonus stage loads itself as
WORLD ENTRANCE 3 for a moment.

The final battle is entered as the lobby enters it ($8BBA0C: WORLD ENTRANCE 2,
time of day 0). The ending reads `FFE01A` ($885D00): with 5 the fifth ring's
place stays empty and Eggman is back, with 6 it is the good ending.

A level has at most one special stage, so the slot takes a count one higher
than it had, and no other (a save state of another tour cannot hand it six).

## The file

`SaveData/zone_tour.sav` in the user data folder, text, written after each
level and after every change in the menu. It is under `SaveData/`, so OPTIONS >
SAVE DATA exports and imports it (SAVE_DATA.md).

    chaotix-zone-tour 2
    # slot N STOP PLAYER PARTNER ALONE TWO-PLAYERS TIME CHAOS SCORE
    slot 1 5 2 7 0 0 4 3 123400

STOP is 0-16 (0 the island, 1-15 the attractions' levels 3, 4 and 5 in
order, 16 the final battle), or 17 for a finished tour. A line that makes no
sense leaves its slot empty, and the file as it was is kept as
`zone_tour.sav.bad`.

A file of 0.16.x (`chaotix-zone-tour 1`, two levels of each attraction: STOP
0-11, 12 finished) is read and its slots go on at the same level: a stop at
an attraction's level 4 goes on at its level 4, one at level 5 at level 5, the
battle at the battle, a finished tour stays finished (`zone_tour::stop_from_v1`).
Nothing already cleared is asked for again, and the level 3s of zones already
passed are not added behind the player. The file is written in the new format
the next time a slot is saved.

## Awards

| award | what | points |
| --- | --- | --- |
| GRAND TOUR | finish a tour | 40 |
| FIRST CLASS ALL THE WAY | finish one with all six Chaos Rings | 60 |
| FREQUENT TRAVELLERS | finish one with each of the seven as partner (a set; the partner at the final battle counts) | 50 |

The conditions need to know that a tour is being played, which the game's
memory does not say: a variable can now be `host KEY`, a value the program
gives (`Tracker::set_host`). HALFWAY THROUGH THE RIDE and LAST STOP ("reach the
third / fifth level") are not earned on the tour, which starts each attraction
at its third and so never "reaches" one, nor from a save state taken in such a level: they count on the way in from the
lobby (or the title, for TIME ATTACK). The awards look at each frame before the
front end puts the title back, as a level's end moves the progress on and
leaves for the lobby in one frame.
The others count as in story mode.

## Checks

- `chaotix_headless --zone-tour STOP[:TIME:PLAYER:PARTNER:CHAOS[:none]]` plays
  the tour from a stop on, title screen and all, and prints each stop's start
  and end.
- `zone_tour_*` in `tests/CMakeLists.txt` (with the ROM): the island into
  BOTANIC BASE; a Chaos Ring won in one level and held in the next; the arena
  with its lights out; the final battle into the ending; and the program itself
  from the menu through a level and the route screen into the next
  (`tests/test_zone_tour.py`). No script plays a level to its goal, so an
  object of the level is made the goal where the player stands.
- The fourth level of all five attractions was cleared that way. For a fifth
  level the program's test runs the game's own level end in BOTANIC BASE 5 (and
  expects WEED KILLER); the island was not played through by hand. The program's
  test also starts from a 0.16.x slot file and checks it goes on at the same
  level and is written back in the new format.
- Alone: `tether_tour_*` and their `tether_solo_*` counterparts, each in
  lockstep (`chaotix_headless --tether-partner tour` plays the tour's SOLO
  outside a tour): BOTANIC BASE 5's boss starts with the partner lent, and is
  beaten (the robot put one hit from its end, then jumps), the level cleared
  with the partner away again; SOLO waits in the empty arena. AMAZING ARENA 5's
  spring throws the player alone up its shaft and its platform carries him,
  with TOUR and (since issue #206) SOLO alike.
  `zone_tour_partner_none_lends_the_partner`: the tour with NONE plays TOUR.
- Only BOTANIC BASE 5's boss was fought this way; the other bosses were
  checked by reading their code, not beaten in a test.
- `tests/test_zone_tour.cpp`, `zone_tour_menu.*` in `tests/test_menu.cpp`.
