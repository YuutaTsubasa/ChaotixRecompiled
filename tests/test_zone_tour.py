#!/usr/bin/env python3
"""ZONE TOUR (issue #160) in the program itself.

From the title screen's menu into a slot that is at BOTANIC BASE 2/3 (level
4), through the level, and on past the route screen into 3/3. Then a slot
file of 0.16.x, when the tour had two levels of each attraction, at BOTANIC
BASE 5: it goes on there, and is written back in the new format. No script can play a level
of the game to its goal, so the goal comes to the player: an object of the
level is made the goal where the player stands (as the award tests do with the
giant ring). From there on everything is the game's and the program's own.

usage: test_zone_tour.py <chaotix> <rom>
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

# BOTANIC BASE 4: the object at FF813C, of 0x40 bytes: its kind (01C8, the
# goal), X and Y (the player's, 0138 and 084C), and its own state cleared.
OBJECT = 0x813C
GOAL = {0x06: 0x01, 0x07: 0xC8, 0x08: 0x01, 0x09: 0x38, 0x0A: 0, 0x0B: 0, 0x0C: 0x08, 0x0D: 0x4C, 0x0E: 0, 0x0F: 0}
GOAL.update({i: 0 for i in range(0x24, 0x32)})
# BOTANIC BASE 5 has a boss before its goal, so there the object is the goal
# already passed (+28), fading out after the tally (+2A: state 10, $890E88)
# with 0x40 frames to go (+26): the game's own end of a level ($890EB4).
OBJECT_5 = 0x82BC
END = {**GOAL, 0x26: 0x00, 0x27: 0x40, 0x28: 0xFF, 0x2A: 0x00, 0x2B: 0x10}


def main():
    app, rom = sys.argv[1:3]
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_AUDIO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
    failures = []

    def check(ok, what):
        print(("ok   " if ok else "FAIL ") + what)
        if not ok:
            failures.append(what)

    with tempfile.TemporaryDirectory(prefix="chaotix-tour-") as tmp:
        tmp = Path(tmp)
        slots = tmp / "tour.sav"
        # One frame a pass would wait for the screen every frame.
        for user in ("user", "user5"):
            (tmp / user / "Config").mkdir(parents=True)
            (tmp / user / "Config" / "chaotix.ini").write_text("[Video]\nVSync = false\n")
        # Slot 1: stop 2 (BOTANIC BASE 4), VECTOR and CHARMY, SUNSET, two Chaos Rings.
        slots.write_text("chaotix-zone-tour 2\nslot 1 2 4 3 0 0 4 2 1000\n")
        pokes = [a for off, v in GOAL.items() for a in ("--poke", f"1900:{OBJECT + off:X}:{v:X}")]
        # Down once to skip to the title, then ZONE TOUR, SLOT 1, START; and
        # Enter at the route screen. (--hold: one frame a pass, so that the
        # keys come one by one; the frame count goes back with the title.)
        r = subprocess.run([app, "--user-dir", str(tmp / "user"), "--windowed", "--window-size", "320x240",
                            "--autotest", "4600", "--tour-file", str(slots), "--hold", "5:mode:1", "--keys",
                            "700:Down,1200:Down,1210:Return,1220:Return,1230:Return,3900:Return", *pokes, rom],
                           cwd=tmp, env=env, capture_output=True, text=True, errors="replace", timeout=600)
        out = r.stdout + r.stderr
        check(r.returncode == 0, "the program runs")
        tour = re.findall(r"\[tour\] (.*)", out)
        print("\n".join(tour))
        check(len(tour) == 3 and tour[0] == "slot 1: BOTANIC BASE 2/3, 2 Chaos Rings", "the slot's stop starts")
        check(len(tour) == 3 and re.fullmatch(r"slot 1: cleared at frame \d+, next BOTANIC BASE 3/3, 2 Chaos Rings",
                                              tour[1]) is not None, "the goal clears it")
        check(len(tour) == 3 and tour[2] == "slot 1: BOTANIC BASE 3/3, 2 Chaos Rings",
              "a button at the route screen starts the next")
        check("game mode 0018" in out and "menu closed" in out, "and it is being played")
        line = [l.split() for l in slots.read_text().splitlines() if l.startswith("slot")]
        check(len(line) == 1 and line[0][:9] == "slot 1 3 4 3 0 0 6 2".split() and int(line[0][9]) > 1000,
              "the slot is on disk, at NIGHT, with the score")

        # The fifth level's end earns the attraction's award, though the
        # title screen is put back on the very frame its progress moves on;
        # starting at the fifth level is not "reaching" it. The slot is one of
        # 0.16.x's (its stop 2 was BOTANIC BASE 5).
        slots.write_text("chaotix-zone-tour 1\nslot 1 2 4 3 0 0 4 2 1000\n")
        pokes = [a for off, v in END.items() for a in ("--poke", f"1900:{OBJECT_5 + off:X}:{v:X}")]
        r = subprocess.run([app, "--user-dir", str(tmp / "user5"), "--windowed", "--window-size", "320x240",
                            "--autotest", "2400", "--tour-file", str(slots), "--hold", "5:mode:1", "--keys",
                            "700:Down,1200:Down,1210:Return,1220:Return,1230:Return", *pokes, rom],
                           cwd=tmp, env=env, capture_output=True, text=True, errors="replace", timeout=600)
        out = r.stdout + r.stderr
        print("\n".join(re.findall(r"\[tour\] .*|unlocked: .*", out)))
        check(re.search(r"\[tour\] slot 1: BOTANIC BASE 3/3, 2 Chaos Rings", out) is not None,
              "an old slot goes on at the level it was at")
        check(re.search(r"slot 1: cleared at frame \d+, next SPEED SLIDER 1/3", out) is not None,
              "the fifth level's end clears it")
        check("unlocked: WEED KILLER" in out, "and earns the attraction's award")
        check("LAST STOP" not in out and "HALFWAY" not in out, "but not the ones for reaching it")
        text = slots.read_text().splitlines()
        line = [l.split() for l in text if l.startswith("slot")]
        check(text[0] == "chaotix-zone-tour 2" and len(line) == 1 and line[0][:3] == ["slot", "1", "4"],
              "and the slot is written back in the new format, at SPEED SLIDER 3")

    if failures:
        print(f"{len(failures)} check(s) failed")
        return 1
    print("zone tour: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
