#!/usr/bin/env python3
"""VS RACE (issue #203) on the real game.

A recorded session that finishes a level (recordings/finished_run.txt, BOTANIC
BASE 1 in 0'34"66) is turned into a ghost (chaotix_headless --ghost-record);
its start and pads are then played by each player of a race, so both reach
the goal (chaotix_headless --vs-race, frontend/vs_race_headless.cpp):

 - on one screen, both the same run: both reach the goal on the same frame,
   a dead heat; each picture has the other drawn in it, exactly where its
   own characters are (the same run, so the same place), and the split
   screen is written;
 - player 2 pauses for half a second: player 1 wins, both are timed;
 - online over the in-process network with latency, jitter and loss: the
   other player's start arrives, the ghost played from what the link carried
   is the other game, frame for frame, and the player who paused loses;
 - a player who leaves loses at once, and the winner goes on to the goal so
   the result has their time (issue #203: it was blank); one who goes silent
   is lost after the timeout, and the other wins;
 - a bonus ring (issue #203: it lost the race): player 1 is put into the
   bonus stage near the end of the run and comes back to the level; the race
   goes on, on one screen and online, the time is the level's own clock as
   the HUD shows it, nothing is drawn for or over a player in the bonus
   stage, and the ghost is the other game frame for frame through it;
 - over real UDP: two processes on this machine race to a result.

usage: test_vs_race.py <chaotix_headless> <rom> <recordings dir>
"""
import os
import random
import re
import socket
import subprocess
import sys
import tempfile


def run(headless, rom, args, timeout=600):
    p = subprocess.run([headless, "--rom", rom] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       universal_newlines=True, timeout=timeout)
    return p.returncode, p.stdout + "\n" + p.stderr


def free_port():
    for _ in range(20):
        port = random.randint(20000, 60000)
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            s.bind(("", port))
            return port
        except OSError:
            continue
        finally:
            s.close()
    return 47903


def main():
    headless, rom, recordings = sys.argv[1], sys.argv[2], sys.argv[3]
    failed = []

    def check(cond, what, out=""):
        if not cond:
            failed.append(what)
            print("FAIL: " + what)
            if out:
                print(out[-3000:])
        else:
            print("ok: " + what)

    with tempfile.TemporaryDirectory() as tmp:
        g = os.path.join(tmp, "run.ghost").replace("\\", "/")
        code, out = run(headless, rom, ["--frames", "4700", "--replay-input",
                                        os.path.join(recordings, "finished_run.txt"), "--ghost-record", g])
        check(code == 0 and os.path.exists(g), "a finished run is recorded as a ghost", out)
        if failed:
            return 1
        both = ["--vs-ghost1", g, "--vs-ghost2", g]

        # One screen: the same run on both sides.
        shot = os.path.join(tmp, "split.png").replace("\\", "/")
        code, out = run(headless, rom, both + ["--vs-shot", "1200:" + shot])
        check(code == 0 and re.search(r"^vs: result: A DEAD HEAT$", out, re.M) is not None,
              "the same run on both sides is a dead heat", out)
        goals = re.findall(r"^vs: player \d \(.*\): goal at frame (\d+), (\S+)$", out, re.M)
        check(len(goals) == 2 and goals[0] == goals[1] and goals[0][1] == "0'34\"66",
              "both reach the goal on the same frame, timed as the recorded run", out)
        drawn = re.findall(r"^vs: player \d's picture: the other player drawn on (\d+) frames \((\d+) pixels\), "
                           r"at its own place on (\d+) of them$", out, re.M)
        check(len(drawn) == 2 and all(int(d[0]) > 1500 and d[0] == d[2] for d in drawn),
              "each picture has the other drawn in it, where it is", out)
        check(re.search(r"^vs: split screen \d+x\d+ \(.*\) -> .*split\.png$", out, re.M) is not None
              and os.path.getsize(shot) > 10000, "the split screen picture is written", out)
        timing = re.search(r"^vs: both games: ([\d.]+) ms a frame on average", out, re.M)
        if timing:
            print("   both games: %s ms a frame" % timing.group(1))

        # Player 2 pauses for half a second: player 1 wins.
        code, out = run(headless, rom, both + ["--vs-pause", "2:800:30"])
        check(code == 0 and re.search(r"^vs: result: PLAYER 1 WINS$", out, re.M) is not None,
              "a player who pauses loses", out)
        goals = re.findall(r"^vs: player \d \(.*\): goal at frame (\d+), (\S+)$", out, re.M)
        check(len(goals) == 2 and int(goals[1][0]) == int(goals[0][0]) + 24,
              "both are timed, the second about the pause later", out)

        # Online, in one process over the in-process network.
        code, out = run(headless, rom, both + ["--vs-loopback", "60:20:5", "--vs-pause", "1:800:30"])
        check(code == 0 and re.search(r"^vs: result: PLAYER 2 WINS$", out, re.M) is not None,
              "online, the player who pauses loses", out)
        arrived = re.findall(r"^vs: player \d: the other player's start state arrived \((\d+) bytes\)", out, re.M)
        check(len(arrived) == 2, "each side gets the other's start", out)
        checked = re.findall(r"(\d+) frames checked against the other's game, (\d+) different", out)
        check(len(checked) == 2 and all(int(c[0]) > 1500 and c[1] == "0" for c in checked) and
              "match the games they came from, frame for frame" in out,
              "online, the ghost is the other game, frame for frame", out)

        code, out = run(headless, rom, both + ["--vs-loopback", "40:10:2", "--vs-leave", "2:1000"])
        check(re.search(r"^vs: result: PLAYER 1 WINS - PLAYER 2 LEFT$", out, re.M) is not None,
              "a player who leaves loses", out)
        check(re.search(r"^vs: player 1 \(.*\): goal at frame 2522, 0'34\"66$", out, re.M) is not None,
              "the winner whose rival left goes on to the goal, and the result has their time", out)

        # A bonus ring (object 0x30, as bonus_stage_from_a_level puts one, with
        # 50 rings) put on player 1 at race frame 2400, where the run passes
        # (FFAD50 is its X, 0x0C67 then). It comes back to the level at 4206
        # and runs right to the goal; player 2 pauses for 2000 frames, so it
        # comes by where player 1 is when it is back.
        poke = []
        for addr, value in (("8046", "00"), ("8047", "30"), ("8068", "00"), ("8048", "0C"), ("8049", "6F"),
                            ("804C", "02"), ("804D", "11"), ("E008", "00"), ("E009", "32")):
            poke += ["--vs-poke", "1:2400:%s:%s" % (addr, value)]
        bonus = both + poke + ["--vs-press", "1:4330:right:3000", "--vs-pause", "2:800:2000", "--frames", "9000"]
        for mode, extra in (("on one screen", []), ("online", ["--vs-loopback", "60:20:5"])):
            code, out = run(headless, rom, bonus + extra)
            check(re.search(r"^vs: player 1: into the bonus stage at race frame 2400$", out, re.M) is not None and
                  re.search(r"^vs: player 1: back in the level from the bonus stage at race frame 4206$", out,
                            re.M) is not None,
                  "%s: player 1 goes into the bonus stage and comes back" % mode, out)
            check(re.search(r"^vs: result: PLAYER 2 WINS$", out, re.M) is not None,
                  "%s: the bonus stage is not leaving the race (player 2 wins at the goal)" % mode, out)
            goals = re.findall(r"^vs: player (\d) \(.*\): goal at frame (\d+), (\S+)$", out, re.M)
            check(goals == [("1", "4527", "0'48\"63"), ("2", "4516", "0'34\"58")],
                  "%s: both reach the goal; player 1's time is the HUD's, the bonus stage counted" % mode, out)
            trip = re.search(r"^vs: player 1: 1 trip\(s\) into the bonus stage, 1 back; drawn for the other while "
                             r"there on (\d+) frames, the other drawn over it there on (\d+); the other drew it on "
                             r"(\d+) frames after$", out, re.M)
            check(trip is not None and trip.group(1) == "0" and trip.group(2) == "0" and int(trip.group(3)) > 50,
                  "%s: nothing is drawn for or over the bonus stage; player 1 is drawn again once back" % mode, out)
            if extra:
                checked = re.findall(r"(\d+) frames checked against the other's game, (\d+) different", out)
                check(len(checked) == 2 and all(int(c[0]) > 4000 and c[1] == "0" for c in checked),
                      "online, the ghost is the other game frame for frame through the bonus stage", out)

        code, out = run(headless, rom, both + ["--vs-loopback", "40:10:2", "--vs-cut", "1:1000"])
        check(re.search(r"^vs: result: PLAYER 2 WINS - PLAYER 1 LEFT$", out, re.M) is not None and
              re.search(r"player 2: link ended - .*(heard nothing|no word|silent|lost)", out, re.I) is not None,
              "a player who goes silent is lost, and the other wins", out)

        # Over real UDP, two processes.
        port = free_port()
        common = ["--rom", rom, "--vs-timeout", "150"]
        host = subprocess.Popen([headless] + common + ["--vs-ghost1", g, "--vs-host", str(port)],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
        try:
            guest = subprocess.run([headless] + common + ["--vs-ghost2", g, "--vs-pause", "2:600:40",
                                                          "--vs-join", "127.0.0.1:%d" % port],
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True,
                                   timeout=400)
            host_out, _ = host.communicate(timeout=400)
        finally:
            if host.poll() is None:
                host.kill()
        check(host.returncode == 0 and re.search(r"^vs: result: PLAYER 1 WINS$", host_out, re.M) is not None,
              "over UDP, the host (no pause) wins", host_out)
        check(guest.returncode == 0 and re.search(r"^vs: result: PLAYER 1 WINS$", guest.stdout, re.M) is not None,
              "over UDP, the guest sees the host win", guest.stdout)
        check(re.search(r"the other player's start state arrived", guest.stdout) is not None and
              re.search(r"the other player's ghost: played", host_out) is not None,
              "over UDP, each side plays the other's ghost", host_out + guest.stdout)

    if failed:
        print("%d check(s) failed" % len(failed))
        return 1
    print("VS RACE: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
