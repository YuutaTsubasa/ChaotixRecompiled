#!/usr/bin/env python3
"""VS RACE's rules, pause, surrender and rematch (issue #203) on the real game.

As test_vs_race.py, a recorded run (recordings/finished_run.txt) is played by
each player; here with what the two can do besides racing:

 - a pause by either side holds both games, and neither the race's frames, the
   times nor the ghosts know of it, on one screen and online through loss;
   without the rule nobody can pause;
 - giving up, also while the other side has it paused, and both at once;
 - the race ends as the rule says: with the first, or with both;
 - three races on one connection, with a pause and a surrender on the way, the
   later ones on another stage and by other rules;
 - a player lost or leaving while paused and between races;
 - hit with no rings loses (METAL SONIC comes for a player who has stood still
   for a minute), or does not;
 - bosses off: act 5 of all five attractions reaches its goal without the
   fight, the same on both sides;
 - over real UDP: two processes, a pause, a second race and a surrender in it.

Online the ghost has to be the other game frame for frame every time.

usage: test_vs_features.py <chaotix_headless> <rom> <recordings dir>
"""
import os
import random
import re
import socket
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HEADLESS, ROM, RECORDINGS = (os.path.abspath(p) for p in sys.argv[1:4])
LOOP = ["--vs-loopback", "60:20:5"]
RUN_TIME = "0'34\"66"   # the recorded run's, reached at race frame 2522


def run(args, timeout=900):
    p = subprocess.run([HEADLESS, "--rom", ROM] + args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       universal_newlines=True, timeout=timeout)
    return p.returncode, p.stdout


def free_port():
    while True:
        port = random.randint(20000, 60000)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            try:
                s.bind(("", port))
                return port
            except OSError:
                continue


def ghosts_match(out):
    checked = re.findall(r"(\d+) frames checked against the other's game, (\d+) different", out)
    return len(checked) == 2 and all(int(n) > 300 and bad == "0" for n, bad in checked)


def results(out):
    m = re.search(r"^vs: each side's results: (.*)$", out, re.M)
    return m.group(1) if m else ""


# Where each attraction's boss arena begins, and the two characters' objects
# with KNUCKLES & ESPIO (as FFE034 and FFE036 point to): put there, the level's
# end comes with nobody having to play the way to it.
ARENAS = {
    "BOTANIC BASE": (0, 0x0CA0, 0x4B0, 0xAE10, 0xAED0),
    "SPEED SLIDER": (1, 0x1900, 0x890, 0xAD50, 0xAE10),
    "AMAZING ARENA": (2, 0x0E80, 0x100, 0xAD50, 0xAE10),
    "TECHNO TOWER": (3, 0x0A60, 0x260, 0xAED0, 0xAF90),
    "MARINA MADNESS": (4, 0x0F60, 0x0B0, 0xAD90, 0xAE50),
}


def boss_args(name, bosses):
    place, x, y, player, partner = ARENAS[name]
    args = ["--vs-race", "300:%d:5:0:2:7:2:7" % place, "--vs-rules", "bosses=%d" % bosses] + LOOP
    pokes = []
    for obj, at in ((player, x), (partner, x - 16)):
        for addr, v in ((obj, at >> 8), (obj + 1, at & 255), (obj + 4, y >> 8), (obj + 5, y & 255)):
            pokes.append((addr, v))
    if name == "AMAZING ARENA":
        pokes.append((0xC21D, 0x20))   # its lights on
    for p in (1, 2):
        for addr, v in pokes:
            args += ["--vs-poke", "%d:600:%04X:%02X" % (p, addr, v)]
        if name == "BOTANIC BASE":
            args += ["--vs-press", "%d:700:right:400" % p]
    return args + ["--frames", "6000" if not bosses else "3000"]


def main():
    failed = []

    def check(cond, what, out=""):
        print(("ok: " if cond else "FAIL: ") + what, flush=True)
        if not cond:
            failed.append(what)
            if out:
                print(out[-3000:])

    with tempfile.TemporaryDirectory() as tmp:
        g = os.path.join(tmp, "run.ghost").replace("\\", "/")
        code, out = run(["--frames", "4700", "--replay-input", os.path.join(RECORDINGS, "finished_run.txt"),
                         "--ghost-record", g])
        check(code == 0 and os.path.exists(g), "a finished run is recorded as a ghost", out)
        if failed:
            return 1
        both = ["--vs-ghost1", g, "--vs-ghost2", g]
        hold = ["--vs-hold", "1:800:200", "--vs-hold", "2:1200:100"]
        idle = ["--vs-race", "300:0:1:0:2:7:2:7", "--vs-press", "1:200:right:4000", "--frames", "4600"]
        jobs = {
            "hold_local": both + hold,
            "hold": both + LOOP + hold,
            "hold_off": both + LOOP + hold + ["--vs-rules", "pause=0"],
            "surrender_local": both + ["--vs-surrender", "2:900"],
            "surrender_both": both + LOOP + ["--vs-surrender", "2:900", "--vs-surrender", "1:902"],
            "surrender_paused": both + LOOP + ["--vs-hold", "1:800:400", "--vs-surrender", "2:780:60"],
            "first": both + LOOP + ["--vs-rules", "end=first", "--vs-delay", "2:100"],
            "both": both + LOOP + ["--vs-rules", "end=both", "--vs-delay", "2:900", "--vs-press", "2:3000:right:6000",
                                   "--frames", "40000"],
            "sequence": both + LOOP + ["--vs-races", "3", "--vs-hold", "1:800:200", "--vs-hold", "2:2/300:90",
                                       "--vs-surrender", "2:2/700"],
            "other_stage": both + LOOP + ["--vs-races", "2", "--vs-next", "1:2:4:pause=0,bosses=0",
                                          "--vs-surrender", "1:2/500"],
            "cut_paused": both + LOOP + ["--vs-hold", "1:800:2000", "--vs-cut", "1:800:60"],
            "cut_between": both + LOOP + ["--vs-races", "2", "--vs-cut-between", "2"],
            "leave_between": both + LOOP + ["--vs-races", "2", "--vs-leave-between", "1"],
            "no_rings": idle + LOOP + ["--vs-rules", "rings=1"],
            "no_rings_off": idle + LOOP,
        }
        for name in ARENAS:
            jobs["boss " + name] = boss_args(name, 0)
        jobs["boss on"] = boss_args("SPEED SLIDER", 1)
        with ThreadPoolExecutor(4) as pool:
            done = dict(zip(jobs, pool.map(run, jobs.values())))

        def job(name):
            return done[name][1]

        for name, (code, out) in done.items():
            check(code == 0, "%s: runs to its end" % name, out)
            if "--vs-loopback" in jobs[name]:
                check(ghosts_match(out), "%s: each ghost is the other game, frame for frame" % name, out)
            if "--vs-loopback" in jobs[name] and not name.startswith("cut"):
                check("the same on both" in results(out), "%s: both sides have the same results" % name, out)

        # Pausing.
        tie = "race 1: A DEAD HEAT (%s, %s)" % (RUN_TIME, RUN_TIME)
        out = job("hold_local")
        goals = re.findall(r"^vs: player \d \(.*\): goal at frame (\d+), (\S+)$", out, re.M)
        check(goals == [("2522", RUN_TIME)] * 2 and "both games stood still for 300 frames" in out,
              "on one screen a pause holds both games; frames and times know nothing of it", out)
        out = job("hold")
        check(results(out).startswith(tie), "online a pause changes neither the result nor the times", out)
        still = [int(n) for n in re.findall(r"game stood still for (\d+) frames' time", out)]
        check(len(still) == 2 and all(250 <= n <= 330 for n in still), "both games stood still for it (%s)" % still, out)
        check(re.search(r"player 2: paused by the other side", out) is not None and
              re.search(r"player 1: paused by the other side", out) is not None, "each side sees who paused", out)
        out = job("hold_off")
        check("paused" not in out and "stood still" not in out and results(out).startswith(tie),
              "with pausing off nobody can", out)

        # Giving up.
        lost = "PLAYER 1 WINS - PLAYER 2 SURRENDERED"
        check(re.search("^vs: result: %s$" % lost, job("surrender_local"), re.M) is not None,
              "giving up on one screen gives the other the win", job("surrender_local"))
        check(("race 1: " + lost) in results(job("surrender_both")),
              "both giving up at once: the first frame counts, on both sides", job("surrender_both"))
        check(("race 1: " + lost) in results(job("surrender_paused")),
              "giving up while the other side has it paused", job("surrender_paused"))

        # The end.
        check(("race 1: PLAYER 1 WINS (%s, --'--\"--)" % RUN_TIME) in results(job("first")),
              "ending with the first: the other has no time", job("first"))
        m = re.search(r"race 1: PLAYER 1 WINS \((\S+), (\S+)\)", results(job("both")))
        check(m is not None and m.group(1) == RUN_TIME and "--" not in m.group(2),
              "ending with both: both times show", job("both"))

        # Another race.
        out = job("sequence")
        check(re.search(r"race 1: A DEAD HEAT .*; race 2: %s .*; race 3: A DEAD HEAT" % lost, results(out)) is not None,
              "three races on one connection, a pause and a surrender on the way", out)
        out = job("other_stage")
        check(len(re.findall(r"race 2 on place 1 level 2, .*no pausing.*no bosses", out, re.I)) == 2 and
              "race 2: PLAYER 2 WINS - PLAYER 1 SURRENDERED" in results(out),
              "the second race on another stage by other rules, on both sides", out)

        # Lost on the way.
        out = job("cut_paused")
        check("player 2: decided" in out and "PLAYER 2 WINS - PLAYER 1 LEFT" in out and
              re.search(r"player 2 \(.*\): goal at frame 2522", out) is not None,
              "a player lost while pausing: the other is let go and wins", out)
        out = job("cut_between")
        check(re.search(r"player 1: link: a player lost the connection", out) is not None,
              "a player lost between races is noticed", out)
        out = job("leave_between")
        check(re.search(r"player 2: link ended - the host left", out) is not None and
              results(out).startswith(tie), "leaving between races does not change the last result", out)

        # Hit with no rings.
        check("PLAYER 1 WINS - PLAYER 2 WAS HIT WITH NO RINGS" in results(job("no_rings")),
              "hit with no rings loses when the rule is on", job("no_rings"))
        check("NO RINGS" not in job("no_rings_off"), "and does not when it is off", job("no_rings_off"))

        # Bosses off.
        for name in ARENAS:
            out = job("boss " + name)
            check(re.search(r"race 1: A DEAD HEAT", results(out)) is not None and
                  len(re.findall(r"^vs: player \d \(.*\): goal at frame \d+", out, re.M)) == 2,
                  "%s act 5 reaches its goal without the boss" % name, out)
            times = re.findall(r"goal at frame \d+, (\d+'\d\d\"\d\d)", out)
            check(len(times) == 2 and "0'00\"00" not in times, "%s act 5 has a time" % name, out)
        out = job("boss on")
        check("goal at frame" not in out, "with bosses on the fight is still there", out)
        check("race 1: NO WINNER" in results(out), "both beaten by it on the same frame is no winner, on both sides", out)

        # Two processes over UDP.
        port = free_port()
        common = [HEADLESS, "--rom", ROM, "--vs-timeout", "200", "--vs-races", "2"]
        host = subprocess.Popen(common + ["--vs-ghost1", g, "--vs-name", "1:HOST", "--vs-rules", "end=both",
                                          "--vs-hold", "1:600:60", "--vs-host", str(port)],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
        try:
            guest = subprocess.run(common + ["--vs-ghost2", g, "--vs-name", "2:GUEST", "--vs-surrender", "2:2/600",
                                             "--vs-join", "127.0.0.1:%d" % port],
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True,
                                   timeout=500)
            host_out, _ = host.communicate(timeout=500)
        finally:
            if host.poll() is None:
                host.kill()
        for who, code, out, other in (("host", host.returncode, host_out, "GUEST"),
                                      ("guest", guest.returncode, guest.stdout, "HOST")):
            check(code == 0 and 'against "%s"' % other in out, "over UDP, the %s has the other's name" % who, out)
            check(re.search(r"paused by (this|the other) side at race frame", out) is not None,
                  "over UDP, the %s is paused" % who, out)
            check(re.search(r"race 1 over at frame \d+: A DEAD HEAT", out) is not None and
                  re.search(r"^vs: result: %s$" % lost, out, re.M) is not None,
                  "over UDP, the %s has both races' results" % who, out)

    if failed:
        print("%d check(s) failed" % len(failed))
        return 1
    print("VS RACE's rules, pause, surrender and rematch: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
