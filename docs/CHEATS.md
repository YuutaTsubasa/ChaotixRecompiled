# Cheats

Requested in issue #20, from the codes collected on Sonic Retro's Knuckles'
Chaotix page.

## What is supported

**Action Replay codes**: a byte or word of the game's work RAM
(`$FF0000-$FFFFFF`) set before every frame. These work exactly as on a cheat
cartridge, in the interpreter and the recompiled code alike.

**Not Game Genie codes.** Those patch ROM bytes, and most of them patch
instructions. This program runs the game as statically recompiled code, so a
patched instruction in the ROM is not the one that executes. They are
rejected rather than silently doing nothing.

## Using them

OPTIONS > EXTRAS > CHEATS switches the built-in ones on and off:

| key | menu | effect | checked by |
| --- | --- | --- | --- |
| `rings` | 99 RINGS | the ring count stays at 99 (`FFE009:63`) | the HUD and RAM read 99 throughout a level |
| `speed` | SPEED SHOES | both characters keep speed shoes (the timer at +$34 of each one's status object kept at `$0100` or more) | holding right in BOTANIC BASE 1 takes the camera over 100 px further than without; AMAZING ARENA 1 with PARTNER SOLO keeps running (issue #216) |
| `chaosrings` | ALL CHAOS RINGS | you hold all six Chaos Rings (`FFE01B` raised to 6, never lowered) | with `ChaosForms` on, 50 rings and a jump in the air transform both characters |

SPEED SHOES is not the community's code `FFADFC:01+FFAEBC:01` as it was up
to 0.18.1 (issue #216). Those two bytes are the speed shoes timers only where
the level puts the characters' status objects at `$FFADC8` and `$FFAE88`
(BOTANIC BASE 1 and most first levels). Other levels put the objects
elsewhere: in AMAZING ARENA 1 the partner's own object is at `$FFADC8`, and
`FFADFC` is its +$34. With PARTNER SOLO the partner is kept away there, and
+$34 is how far its shrinking has got: held at `$01xx` it shrank on to
nothing, and the game, dividing by that size ($928F40), stopped with a
division by zero two seconds into the level. The built-in cheat now finds
each character's status object (the word at +$3A of its object, the objects
at `$FFE034` and `$FFE036`) every frame, in the attractions' levels and the
final battle only, and only raises the timer's high byte to 1, so a monitor's
longer time or a Chaos Form's is kept. The community's code can still be
typed in CODES, as a cheat cartridge would take it.

![AMAZING ARENA 1, PARTNER SOLO, SPEED SHOES and 99 RINGS: stopped at 0'02"10 in 0.18.1, running on now](images/issue-216-solo-speed-shoes.png)

Any other codes go in CHEATS > CODES (issue #181):

- **ADD A CODE** starts typing: the keyboard, the on-screen keyboard on a
  phone or tablet, or a gamepad (d-pad up and down step the last character
  through `0-9 A-F : +` and then the other letters, right adds a character,
  left deletes one; confirm keeps the code, back cancels). A code is
  `ADDRESS:BYTE` or `ADDRESS:WORD` in hex; several parts joined by `+` are
  one code (`FFE008:00+FFE009:63`).
- A code that is not one is not added. It stays in the row to be put right,
  and the row says why: not `ADDRESS:VALUE`, not hex, not a six-digit address,
  outside work RAM (`FF0000-FFFFFF`), a value that is not 2 or 4 digits, a
  Game Genie code, or a code already in the list.
- Each code is switched on and off like the built-in cheats (left/right,
  Enter, a tap), and deleted with its DELETE row, pressed twice.

![CHEATS > CODES](images/issue-181-codes.png)

![Typing a code](images/issue-181-codes-typing.png)

![A Game Genie code, not added](images/issue-181-codes-rejected.png)

They are kept in `Config/chaotix.ini`:

```ini
[Cheats]
Enabled = rings, speed
Codes = FFE01B:06, FFADB8:01+FFAE78:01
CodesOff = FFFCEA:00
```

`Codes` holds the codes switched on, separated by commas, which is what it
held before CODES came (older versions read the new file the same way);
`CodesOff` the ones switched off. A file from before, with parts joined by
`+`, commas or spaces on one `Codes` line, still loads: each comma starts a
new code. One code that is not a code (shown INVALID on the page) no longer
stops the others from working.

On Android the config is in the app's private storage
(`/data/data/org.chaotixrecompiled/files/Config/chaotix.ini`), which is out
of reach without root; that is why the codes are entered in the game.

While any cheat is on, achievements are not earned and a time attack run is
not recorded as a best time ("Cheats were on: not recorded").

## Codes that were tried and left out

These codes from the same list showed no effect when tried, so they are not
offered in the menu as cheats of their own. They can still be added in CODES:

- `FFADB8:01` / `FFAE78:01` "always have shield": no barrier appears, and the
  frame is pixel-identical to a run without it.
- `FFFFEC:FF00` "debug mode": pressing B in a level does nothing new.
- `FFFCEA:00` "not attached to partner": the partner stays tethered.

`FFE01B:06` (all Chaos Rings) was not tried: its effect is the ending.

Headless runs take `--cheat KEY` or `--cheat CODES`, which is how the tests
drive them (`cheats.*`, `menu.cheats_are_switched_on_from_options`). The
program takes `--type FRAME:TEXT`, text typed at a frame as the system's text
input types it, which is how `cheat_codes_typed_in_the_menu_work_in_game`
adds `FFE009:63` on the CODES page and checks 99 rings in BOTANIC BASE 1
(`menu.cheat_codes_*` test the page itself).
