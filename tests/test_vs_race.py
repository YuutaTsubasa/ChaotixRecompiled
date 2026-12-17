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
 - a player who leaves loses at once; one who goes silent is lost after the
   timeout, and the other wins;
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
