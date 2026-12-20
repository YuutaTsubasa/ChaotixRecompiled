#!/usr/bin/env python3
"""VS RACE (issue #203) with three and four players on the real game.

As test_vs_race.py, a recorded run (recordings/finished_run.txt) is played by
every player; the game's own pause, of a different length for each, puts them
at the goal one after the other, so the ranking is known.

 - four on one screen, each game on a thread of its own: the same race, to the
   last line, as the games run in turn;
 - online in every mix of devices (2+1+1, 2+2, 3+1, 1+1+1, 1+1+1+1) through
   latency and loss: every device has the same ranking and times, and every
   ghost is its owner's game frame for frame;
 - a pause by a player who only joined, giving up, a device leaving and one cut
   off: only those players are out, and the race goes on to its end;
 - the host leaving: no race, and everyone is told;
 - a second race on the same connections, one player giving up in it;
 - over real UDP: three processes, 2+1+1.

usage: test_vs_four.py <chaotix_headless> <rom> <recordings dir>
"""
import os
import re
import socket
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HEADLESS, ROM, RECORDINGS = (os.path.abspath(p) for p in sys.argv[1:4])
LOOP = ["--vs-loopback", "50:15:4"]
# The goal's frame and time with a pause of so many frames at frame 800 (0:
# the recorded run). Who pauses longer is there later, whatever the clock says.
PAUSES = {0: 2522, 30: 2546}


def run(args, timeout=1200):
    p = subprocess.run([HEADLESS, "--rom", ROM] + args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       universal_newlines=True, timeout=timeout)
    return p.returncode, p.stdout


def results(out):
    m = re.search(r"^vs: each side's results: (.*)$", out, re.M)
    return m.group(1) if m else ""


def ranking(out):
    return re.findall(r"^vs: ranking: (\S+) player (\d), (.+)$", out, re.M)


def checked(out):
    return re.findall(r"(\d+) frames checked against the other's game, (\d+) different", out)


def without_times(out):
    """The output but for what took how long (and how the games were run)."""
    return [line for line in out.splitlines() if " ms a frame on average" not in line]


def main():
    failed = []

    def check(cond, what, out=""):
        print(("ok: " if cond else "FAIL: ") + what, flush=True)
        if not cond:
            failed.append(what)
            if out:
                print(out[-3500:])

    with tempfile.TemporaryDirectory() as tmp:
        g = os.path.join(tmp, "run.ghost").replace("\\", "/")
        code, out = run(["--frames", "4700", "--replay-input", os.path.join(RECORDINGS, "finished_run.txt"),
                         "--ghost-record", g])
        check(code == 0 and os.path.exists(g), "a finished run is recorded as a ghost", out)
        if failed:
            return 1

        def players(n):
            args = []
            for p in range(1, n + 1):
                args += ["--vs-ghost%d" % p, g]
            return args

        # Player 3 first, then 1, 4 and 2.
        order = ["--vs-pause", "1:800:40", "--vs-pause", "4:800:80", "--vs-pause", "2:800:120"]
        three = ["--vs-pause", "1:800:40", "--vs-pause", "2:800:120"]
        both = ["--vs-rules", "end=both"]

        def mix(devices, n):
            return players(n) + (order if n == 4 else three) + both + LOOP + ["--vs-devices", devices]

        shot = os.path.join(tmp, "grid.png").replace("\\", "/")
        jobs = {
            "turn": players(4) + order + both,
            "together": players(4) + order + both + ["--vs-together", "--vs-shot", "1200:" + shot],
            "2+1+1": mix("2+1+1", 4) + ["--vs-together"],
            "2+2": mix("2+2", 4),
            "3+1": mix("3+1", 4),
            "1+1+1": mix("1+1+1", 3),
            "1+1+1+1": mix("1+1+1+1", 4),
            "pause": players(4) + both + LOOP + ["--vs-devices", "2+1+1", "--vs-hold", "4:700:150", "--vs-hold", "2:900:60",
                                                 "--vs-surrender", "3:1000", "--vs-surrender", "1:1100",
                                                 "--vs-surrender", "4:1200"],
            "leave": players(4) + LOOP + ["--vs-rules", "end=first", "--vs-devices", "1+2+1", "--vs-leave", "3:900"],
            "cut": players(3) + LOOP + ["--vs-rules", "end=first", "--vs-devices", "1+1+1", "--vs-hold", "2:900:4000",
                                        "--vs-cut", "2:900:60"],
            "host": players(3) + LOOP + ["--vs-devices", "1+1+1", "--vs-leave", "1:900"],
            "again": players(3) + LOOP + ["--vs-rules", "end=first", "--vs-devices", "2+1", "--vs-races", "2",
                                          "--vs-surrender", "1:400", "--vs-surrender", "2:500",
                                          "--vs-surrender", "3:2/400", "--vs-surrender", "1:2/600"],
        }
        with ThreadPoolExecutor(4) as pool:
            done = dict(zip(jobs, pool.map(run, jobs.values())))

        for name, (code, out) in done.items():
            check(code == 0, "%s: runs to its end" % name, out)
            if "--vs-loopback" not in jobs[name]:
                continue
            n = checked(out)
            least = 600 if name in ("host", "leave", "again") else 850
            check(len(n) > 0 and all(int(a) > least and b == "0" for a, b in n),
                  "%s: every ghost (%d) is its owner's game, frame for frame" % (name, len(n)), out)
            check("the same on" in results(out), "%s: every device has the same results" % name, out)

        # One screen, in turn and each on a thread.
        out = done["together"][1]
        check([(p, who) for p, who, _ in ranking(out)] == [("1ST", "3"), ("2ND", "1"), ("3RD", "4"), ("4TH", "2")] and
              ranking(out)[0][2] == "0'34\"66", "four on one screen are ranked by who was there first", out)
        same = [line for line in without_times(out) if "split screen" not in line]
        check(same == without_times(done["turn"][1]), "each game on a thread is the same race as in turn",
              out + done["turn"][1])
        check(os.path.getsize(shot) > 10000, "the four pictures are written as one", out)
        for name in ("turn", "together"):
            m = re.search(r"^vs: all games: (.*)$", done[name][1], re.M)
            print("   %s: %s" % (name, m.group(1) if m else "?"))

        # Every mix of devices.
        for name, n in (("2+1+1", 4), ("2+2", 4), ("3+1", 4), ("1+1+1", 3), ("1+1+1+1", 4)):
            out = done[name][1]
            want = ["3", "1", "4", "2"] if n == 4 else ["3", "1", "2"]
            check([who for _, who, _ in ranking(out)] == want and all("'" in t and "--" not in t for _, _, t in ranking(out)),
                  "%s: ranked by who was there first, all with a time" % name, out)
            devices = [int(d) for d in name.split("+")]
            check(len(checked(out)) == sum(n - d for d in devices), "%s: everyone sees everyone else" % name, out)

        # Who goes is out, and nobody else.
        out = done["pause"][1]
        check(re.search(r"players 1 and 2: paused by player 4 at race frame \d+", out) is not None and
              re.search(r"player 3: paused by player 4 at race frame \d+", out) is not None and
              re.search(r"player 4: paused by player 2 at race frame \d+", out) is not None,
              "a pause by a player who joined, or by the host's second, stops everyone", out)
        still = [int(x) for x in re.findall(r"game stood still for (\d+) frames' time", out)]
        check(len(still) == 4 and all(180 <= x <= 235 for x in still), "for as long as it was held (%s)" % still, out)
        check([(p, who) for p, who, _ in ranking(out)] == [("1ST", "2"), ("2ND", "4"), ("3RD", "1"), ("4TH", "3")] and
              "PLAYER 2 WINS - THE LAST ONE IN THE RACE" in results(out),
              "the last one who has not given up wins, the others by how long they were in it", out)
        out = done["leave"][1]
        check(ranking(out)[0][0] == "1ST" and [r for r in ranking(out) if r[2] == "LEFT"] and
              sorted(who for _, who, t in ranking(out) if t == "LEFT") == ["2", "3"] and
              sorted(who for p, who, t in ranking(out) if p == "1ST") == ["1", "4"],
              "a device that leaves takes its own two players out, and the others race to the goal", out)
        out = done["cut"][1]
        check([who for _, who, t in ranking(out) if t == "LEFT"] == ["2"] and
              [who for p, who, _ in ranking(out) if p == "1ST"] == ["1", "3"],
              "a device cut off while it holds the pause is out, and the others go on", out)
        out = done["host"][1]
        check(out.count("race 1 over at frame") == 2 and out.count("CALLED OFF, THE HOST LEFT") >= 2,
              "without the host the race is off, and the others are told", out)
        out = done["again"][1]
        check(re.search(r"race 1: PLAYER 3 WINS - THE LAST ONE IN THE RACE .*places 3 2 1; race 2: PLAYER 2 WINS - "
                        r"THE LAST ONE IN THE RACE .*places 2 1 3; the same on both", results(out)) is not None,
              "two races on the same connections", out)

        # Three processes over UDP, as a PC with two players, a handheld and a Mac.
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(("", 0))
            port = s.getsockname()[1]
        common = [HEADLESS, "--rom", ROM, "--vs-timeout", "200", "--vs-wait", "4", "--vs-threaded", "--vs-together"]
        join = ["--vs-join", "127.0.0.1:%d" % port]
        runs = {
            "two players": ["--vs-host", str(port), "--vs-here", "2", "--vs-ghost1", g, "--vs-ghost2", g, "--vs-pause",
                            "2:800:120", "--vs-name", "1:KNUX", "--vs-name", "2:RGX-203"] + both,
            "the third": join + ["--vs-first", "3", "--vs-ghost3", g, "--vs-pause", "3:800:40", "--vs-name", "3:THOR"],
            "the fourth": join + ["--vs-first", "4", "--vs-ghost4", g, "--vs-pause", "4:800:80", "--vs-name", "4:MAC"],
        }
        procs = {}
        try:
            for name, args in runs.items():
                procs[name] = subprocess.Popen(common + args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                               universal_newlines=True)
            with ThreadPoolExecutor(3) as pool:
                outs = dict(zip(procs, pool.map(lambda p: p.communicate(timeout=400)[0], procs.values())))
        finally:
            for p in procs.values():
                if p.poll() is None:
                    p.kill()
        seen = set()
        for name, out in outs.items():
            check(procs[name].returncode == 0 and len(ranking(out)) == 4 and
                  len(re.findall(r"ghost: played", out)) == (2 if name == "two players" else 3),
                  "over UDP, %s: raced to a ranking, with everyone else's ghosts" % name, out)
            # (Who joined first is player 3.)
            m = re.search(r"^vs: this side's results: (.*)$", out, re.M)
            seen.add(m.group(1) if m else name)
        check(len(seen) == 1 and "places 1 4" in next(iter(seen)), "over UDP, all three have the same ranking: %s" % seen)

    if failed:
        print("%d check(s) failed" % len(failed))
        return 1
    print("VS RACE with three and four players: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
