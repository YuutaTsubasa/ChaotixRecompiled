#!/usr/bin/env python3
"""CHEATS > CODES (issue #181) in the program itself.

A code typed into ADD A CODE (as the on-screen keyboard types it) is on in
the game: FFE009:63 holds the ring count at 99 in BOTANIC BASE 1, and the
program counts it as a cheat on (no awards, no records). Switched off on the
page, it is no cheat at all; a code that is not one is not added.

usage: test_cheat_codes.py <chaotix> <rom>
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path


def main():
    app, rom = sys.argv[1:3]
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_VIDEODRIVER="dummy", SDL_AUDIO_DRIVER="dummy",
               SDL_AUDIODRIVER="dummy", SDL_RENDER_DRIVER="software")
    failures = []

    def check(ok, what):
        print(("ok   " if ok else "FAIL ") + what)
        if not ok:
            failures.append(what)

    def run(tmp, name, keys, text):
        user = tmp / name
        (user / "Config").mkdir(parents=True)
        (user / "Config" / "chaotix.ini").write_text("[Video]\nVSync = false\n")
        # The page opened at once; Enter starts typing, the text comes as the
        # system's text input, Enter keeps it; the menu is closed, and
        # BOTANIC BASE 1 started. (Each step a batch of frames apart, so they
        # come in order.)
        r = subprocess.run([app, "--user-dir", str(user), "--windowed", "--window-size", "640x480",
                            "--autotest", "2000", "--menu", "codes", "--keys", keys, "--type", text,
                            "--stage", "900:0:1:0:2:7:0", rom],
                           cwd=tmp, env=env, capture_output=True, text=True, errors="replace", timeout=600)
        out = r.stdout + r.stderr
        check(r.returncode == 0, f"{name}: the program runs")
        check("game mode 0018" in out and "menu closed" in out, f"{name}: and is in the level")
        m = re.search(r"\[cheats\] autotest: codes \[(.*)\], (cheating|no cheat on), rings (\d+)", out)
        check(m is not None, f"{name}: says how the codes stand")
        return m.groups() if m else ("?", "?", "?")

    closing = "700:Escape,701:Escape,702:Escape,703:Escape,704:Escape"
    with tempfile.TemporaryDirectory(prefix="chaotix-codes-") as tmp:
        tmp = Path(tmp)
        codes, state, rings = run(tmp, "on", "200:Return,400:Return," + closing, "300:ffe009:63")
        print("on:", codes, state, rings)
        check(codes == "FFE009:63 on", "the typed code is in the list, on")
        check(state == "cheating", "it is a cheat on: no awards or records")
        check(rings == "99", "and the ring count is 99 in the level")

        # Down to the code and Enter: switched off.
        codes, state, rings = run(tmp, "off", "200:Return,400:Return,500:Down,600:Return," + closing,
                                  "300:ffe009:63")
        print("off:", codes, state, rings)
        check(codes == "FFE009:63 off", "switched off on the page")
        check(state == "no cheat on", "then no cheat is on")
        check(rings == "0", "and the level's rings are the game's own")

        codes, state, rings = run(tmp, "invalid", "200:Return,400:Return," + closing, "300:a15120:01")
        print("invalid:", codes, state, rings)
        check(codes == "", "a code outside work RAM is not added")
        check(state == "no cheat on", "and nothing is on")

    if failures:
        print(f"{len(failures)} check(s) failed")
        return 1
    print("cheat codes: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
