#!/usr/bin/env python3
"""VS RACE on one screen in the real program (issue #203); supply a locally
owned ROM.

The program is run headless (SDL's dummy video driver, the software
renderer) with --vs-race, as START RACE on the VS RACE page would start it:
two games of BOTANIC BASE 1, player 1 and player 2 each with their own team
and pad (--press, --vs-press). The window is split between them: one over the
other in a 16:9 window (widescreen's wide pictures are larger that way), side
by side in a 32:9 one. Each half holds a game's picture; the gap between them
is black. A bonus ring put on player 1 (as bonus_stage_from_a_level does)
takes it into the bonus stage and back without ending the race (issue #203:
it was a loss).

The race's own page: START stops both games and shows who paused, SURRENDER
asked twice ends the race, and a rematch goes on from there; with pausing off
the race runs on behind the page. Two programs race online over UDP: one's
pause holds the other, one gives up, and both race again on the same
connection.

usage: test_vs_race_app.py <ChaotixRecompiled> <rom>
"""
import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

EXE, ROM = (Path(p).resolve() for p in sys.argv[1:3])
# A real gamepad connected to this PC is not read for any player.
NOBODY = "[Achievements]\nEnabled = false\n[Input]\n" + "".join("Device%d = none\n" % p for p in range(1, 5))


def read_png(path):
    """The pixels of a PNG as the program writes it (8-bit RGB or RGBA, any filter)."""
    with open(path, "rb") as f:
        data = f.read()
    pos, idat, w, h, bpp = 8, b"", 0, 0, 3
    while pos < len(data):
        n, = struct.unpack(">I", data[pos:pos + 4])
        kind, body = data[pos + 4:pos + 8], data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            assert depth == 8 and ctype in (2, 6), (depth, ctype)
            bpp = 3 if ctype == 2 else 4
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride = w * bpp
    rows, prev = [], bytearray(stride)
    for y in range(h):
        ft = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if ft == 1: line[i] = (line[i] + a) & 255
            elif ft == 2: line[i] = (line[i] + b) & 255
            elif ft == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif ft == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        rows.append(line)
    return w, h, bpp, rows


def lit(rows, bpp, x0, y0, x1, y1, step=7):
    """The share of sampled pixels in the box that are not black."""
    n = on = 0
    for y in range(y0, y1, step):
        row = rows[y]
        for x in range(x0, x1, step):
            n += 1
            if row[x * bpp] + row[x * bpp + 1] + row[x * bpp + 2] > 30:
                on += 1
    return on / max(n, 1)


def main():
    failed = []

    def check(cond, what, out=""):
        print(("ok: " if cond else "FAIL: ") + what)
        if not cond:
            failed.append(what)
            if out:
                print(out[-2500:])

    with tempfile.TemporaryDirectory() as tmp:
        store = Path(tmp) / "store"
        (store / "Config").mkdir(parents=True)
        # Device1 = none: a real gamepad connected to this PC is not read, so one
        # in use does not walk player 1 away from where the test needs it.
        (store / "Config" / "chaotix.ini").write_text(NOBODY, encoding="utf-8")
        env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_AUDIO_DRIVER="dummy", SDL_AUDIODRIVER="dummy",
                   SDL_RENDER_DRIVER="software")
        for window, layout in (("1280x720", "stacked"), ("1440x405", "side")):
            shot = Path(tmp) / ("%s.png" % layout)
            args = [str(EXE), "--user-dir", str(store), "--windowed", "--window-size", window,
                    "--autotest", "1100", "--autotest-shot", str(shot),
                    # KNUCKLES & ESPIO against MIGHTY & CHARMY BEE.
                    "--vs-race", "100:0:1:0:2:7:0:3", "--press", "500:right:400", "--vs-press", "520:right:400",
                    str(ROM)]
            p = subprocess.run(args, cwd=tmp, env=env, capture_output=True, text=True, errors="replace",
                               timeout=300)
            out = p.stdout + p.stderr
            check(p.returncode == 0 and shot.exists(), "%s: the program runs the race and captures it" % window, out)
            check(re.search(r"\[vs\] local race: place 0 level 1 time 0, player 1 KNUCKLES & ESPIO, "
                            r"player 2 MIGHTY & CHARMY BEE", out) is not None,
                  "%s: the race starts with each player's team" % window, out)
            if not shot.exists():
                continue
            w, h, bpp, rows = read_png(shot)
            if layout == "stacked":
                # Two pictures, one over the other, a black gap between.
                top = lit(rows, bpp, w // 4, 10, 3 * w // 4, h // 2 - 10)
                bottom = lit(rows, bpp, w // 4, h // 2 + 10, 3 * w // 4, h - 10)
                gap = lit(rows, bpp, 0, h // 2 - 1, w, h // 2 + 1, 1)
                check(top > 0.9 and bottom > 0.9 and gap == 0,
                      "%s: one picture over the other (lit %.2f / %.2f, gap %.2f)" % (window, top, bottom, gap))
            else:
                left = lit(rows, bpp, 10, h // 4, w // 2 - 10, 3 * h // 4)
                right = lit(rows, bpp, w // 2 + 10, h // 4, w - 10, 3 * h // 4)
                gap = lit(rows, bpp, w // 2 - 1, 0, w // 2 + 1, h, 1)
                check(left > 0.9 and right > 0.9 and gap == 0,
                      "%s: the pictures side by side (lit %.2f / %.2f, gap %.2f)" % (window, left, right, gap))
        # A bonus ring on player 1, standing at the start of BOTANIC BASE 1 at
        # SUNSET (object 0x30 at its feet, 50 rings): into the bonus stage and,
        # with nothing pressed, back to the level some 2800 frames later. The
        # race goes on: nothing is decided.
        args = [str(EXE), "--user-dir", str(store), "--windowed", "--window-size", "1280x720",
                "--autotest", "4500", "--vs-race", "300:0:1:4:2:7:2:7"]
        for kv in ("8046:00", "8047:30", "8068:00", "8048:01", "8049:08", "804C:06", "804D:6C", "E008:00",
                   "E009:32"):
            args += ["--poke", "1100:" + kv]
        p = subprocess.run(args + [str(ROM)], cwd=tmp, env=env, capture_output=True, text=True, errors="replace",
                           timeout=300)
        out = p.stdout + p.stderr
        check(p.returncode == 0 and re.search(r"\[vs\] player 1: into the bonus stage at race frame \d+", out) is not None
              and re.search(r"\[vs\] player 1: back in the level from the bonus stage at race frame \d+", out)
              is not None, "a bonus ring takes player 1 into the bonus stage and back", out)
        check(re.search(r"\[vs\] decided", out) is None and re.search(r"\[vs\] race over: RACING", out) is not None,
              "the race goes on through the bonus stage (nobody lost)", out)
        def settings(name, text):
            d = Path(tmp) / name
            (d / "Config").mkdir(parents=True)
            (d / "Config" / "chaotix.ini").write_text(NOBODY + "[VsRace]\n" + text,
                                                      encoding="utf-8")
            return [str(EXE), "--user-dir", str(d), "--windowed", "--window-size", "1280x720", "--vs-race",
                    "100:0:1:0:2:7:0:3"]

        def vs_lines(args):
            p = subprocess.run(args + [str(ROM)], cwd=tmp, env=env, capture_output=True, text=True, errors="replace",
                               timeout=300)
            return p.returncode, p.stdout + p.stderr

        # One screen: player 1 pauses with START, gives up, and REMATCH (where
        # the page is then) races again.
        code, out = vs_lines(settings("pause", "Name1 = KNUX\nName2 = RGX-203\n") +
                             ["--autotest", "4500", "--press", "500:start:4",
                              "--keys", "560:down,580:return,600:return,3500:return"])
        check(code == 0 and re.search(r"paused by KNUX at race frame (\d+)[\s\S]*KNUX surrendered at race frame \1\b"
                                      r"[\s\S]*result shown: RGX-203 WINS - KNUX SURRENDERED", out) is not None,
              "START pauses both, and SURRENDER asked twice ends the race", out)
        check(len(re.findall(r"\[vs\] local race:", out)) == 2, "REMATCH races again", out)
        # Pausing off: the race goes on behind the page, which can still
        # surrender.
        code, out = vs_lines(settings("nopause", "Pausing = false\n") +
                             ["--autotest", "2500", "--press", "500:start:4",
                              "--keys", "700:down,720:return,740:return"])
        m = re.search(r"PLAYER 1 surrendered at race frame (\d+)", out)
        check(code == 0 and "paused by" not in out and m is not None and int(m.group(1)) > 400,
              "with pausing off the race runs on behind the page, and SURRENDER is there", out)

        # Online, two programs: the host's rules, each other's names, a pause
        # by each, a surrender, and a second race without connecting again.
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(("", 0))
            port = s.getsockname()[1]
        host = subprocess.Popen(settings("host", "Name1 = KNUX\nHitWithNoRingsLoses = true\n") +
                                ["--autotest", "7000", "--vs-ready", "2", "--vs-host", str(port), "--keys",
                                 "700:escape,950:escape,5200:return", str(ROM)],
                                cwd=tmp, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                errors="replace")
        try:
            code, guest = vs_lines(settings("guest", "Name1 = RGX-203\nPausing = false\n") +
                                   ["--autotest", "7000", "--vs-ready", "2", "--vs-join", "127.0.0.1:%d" % port, "--keys",
                                    "1500:escape,1800:down,1820:return,1840:return,5400:return"])
            out, _ = host.communicate(timeout=300)
        finally:
            if host.poll() is None:
                host.kill()
        for who, text, other in (("host", out, "RGX-203"), ("guest", guest, "KNUX")):
            check(len(re.findall(r'race [12]: .*rules: A HIT WITH NO RINGS LOSES; against "%s"' % other, text)) == 2,
                  "online, the %s races twice on one connection, by the host's rules" % who, text)
            check("paused by YOU" in text and "paused by " + other in text,
                  "online, the %s sees both pauses" % who, text)
            check(("YOU WIN - RGX-203 SURRENDERED" if who == "host" else "KNUX WINS - YOU SURRENDERED") in text,
                  "online, the %s sees the surrender" % who, text)
        # The other side holds the pause and does not let go: START still opens
        # this side's page, and it can give up.
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(("", 0))
            port = s.getsockname()[1]
        host = subprocess.Popen(settings("host2", "Name1 = KNUX\n") +
                                ["--autotest", "5000", "--vs-ready", "2", "--vs-host", str(port), "--press", "2000:start:4", "--keys",
                                 "2040:down,2060:return,2080:return", str(ROM)],
                                cwd=tmp, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                errors="replace")
        try:
            code, guest = vs_lines(settings("guest2", "Name1 = RGX-203\n") +
                                   ["--autotest", "5000", "--vs-ready", "2", "--vs-join", "127.0.0.1:%d" % port, "--keys",
                                    "940:escape"])
            out, _ = host.communicate(timeout=300)
        finally:
            if host.poll() is None:
                host.kill()
        check(re.search(r"paused by RGX-203 at race frame (\d+)[\s\S]*YOU surrendered at race frame \1\b", out) is not None
              and "YOU WIN - KNUX SURRENDERED" in guest,
              "START opens the page while the other side has it paused, and giving up works", out + guest)
        # Between races a player who joined starts a game of their own, and the
        # host goes away: the game goes on, only the connection is over.
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(("", 0))
            port = s.getsockname()[1]
        host = subprocess.Popen(settings("host3", "Name1 = KNUX\n") +
                                ["--autotest", "4000", "--vs-ready", "2", "--vs-host", str(port), str(ROM)],
                                cwd=tmp, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                errors="replace")
        try:
            code, guest = vs_lines(settings("guest3", "Name1 = RGX-203\n") +
                                   ["--autotest", "6000", "--vs-ready", "2", "--vs-join", "127.0.0.1:%d" % port,
                                    "--press", "1500:start:4", "--keys",
                                    "1540:down,1560:return,1580:return,2600:escape,2640:return,2680:return"])
            out, _ = host.communicate(timeout=300)
        finally:
            if host.poll() is None:
                host.kill()
        check("still connected: race 1 over" in guest and "this side's own game goes on" in guest,
              "a game of one's own between races goes on when the host leaves", guest)
        # Three programs, two players on the host and one each on the others.
        # All but one give up, one after the other; the ranking is the same
        # everywhere, and the first out sees the rest of the race.
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(("", 0))
            port = s.getsockname()[1]
        join = ["--vs-join", "127.0.0.1:%d" % port, "--vs-ready", "4"]
        give_up = lambda f: "%d:escape,%d:down,%d:return,%d:return" % (f, f + 60, f + 80, f + 100)
        runs = {
            "host": settings("four_a", "Name1 = KNUX\nName2 = RGX-203\nHostForUpTo = 4\n") +
            ["--vs-host", str(port), "--vs-here", "2", "--vs-ready", "4", "--keys", give_up(3000), "--autotest", "4400"],
            "thor": settings("four_b", "Name1 = THOR\n") + join + ["--keys", give_up(1500), "--autotest", "4100"],
            "mac": settings("four_c", "Name1 = MAC\n") + join + ["--keys", give_up(2200), "--autotest", "4100"],
        }
        logs = {name: open(Path(tmp) / (name + ".log"), "w+", encoding="utf-8", errors="replace") for name in runs}
        procs = {}
        try:
            for name, args in runs.items():
                procs[name] = subprocess.Popen(args + [str(ROM)], cwd=tmp, env=env, stdout=logs[name],
                                               stderr=subprocess.STDOUT)
            for p in procs.values():
                p.wait(timeout=300)
        finally:
            for p in procs.values():
                if p.poll() is None:
                    p.kill()
                    p.wait()
        outs = {}
        for name, f in logs.items():
            f.seek(0)
            outs[name] = f.read()
            f.close()
        # (The only player of a device is YOU to them.)
        own = {"host": "", "thor": "THOR", "mac": "MAC"}
        for name, out in outs.items():
            ranked = [who if who != "YOU" else own[name] for who in
                      re.findall(r"\[vs\] ranking: \S+ (\S+) ", out)]
            check(re.search(r"race 1: .*, 4 players", out) is not None and
                  len(re.findall(r"player \d's start arrived", out)) == (2 if name == "host" else 3),
                  "2+1+1, %s: a race of four, with everyone else's ghost" % name, out)
            check(ranked == ["RGX-203", "KNUX", "MAC", "THOR"], "2+1+1, %s: ranked %s" % (name, ranked), out)
            check("still connected: race 1 over" in out, "2+1+1, %s: back in the lobby" % name, out)
    if failed:
        print("%d check(s) failed" % len(failed))
        return 1
    print("VS RACE in the program: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
