#!/usr/bin/env python3
"""Level mods with the real ROM (issue #229).

BOTANIC BASE 1 (morning) is dumped with --dump-levels as the game loads it,
then:

- the dump put back unchanged (--levels) leaves the game exactly as it was:
  the same work RAM the frame the level is in place, the same state hashes
  for the next thousand frames, and lockstep holds;
- a ring row added in objects.txt, near where the level starts, is there:
  the player runs through it and the ring counter goes up (without the mod,
  it stays 0);
- a chunk swapped in layout_a.txt is in the level's layout in memory, and
  plane A's bounds from level.ini are in its struct;
- a damaged file, or a layout of another width, is refused with a message
  and the game is the original;
- a save state made in a level whose objects a mod placed loads again with
  them (they live in the ROM, not in the state).

Only the dump this test makes is read; nothing of the ROM is kept.

usage: test_level_mods.py HEADLESS ROM
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HEADLESS, ROM = sys.argv[1:3]
del sys.argv[1:3]

STAGE = "300:0:1:0:2:7:0"  # BOTANIC BASE 1, morning, Knuckles and Charmy
NAME = "BOTANIC_BASE_1_MORNING"
RINGS = 0xE008             # the ring counter (word)
PLANE_A = 0xC1DE           # plane A's struct
LAID = 600                 # a frame after the level is in place


def run(*args, frames=1100):
    r = subprocess.run([HEADLESS, "--rom", ROM, "--frames", str(frames), "--stage", STAGE,
                        "--state-hash-every", "50", *args],
                       capture_output=True, text=True, timeout=900)
    out = r.stdout + r.stderr
    if r.returncode != 0:
        raise AssertionError("headless failed (%d):\n%s" % (r.returncode, out[-3000:]))
    return out, re.findall(r"^statehash (\d+) ([0-9a-f]+)$", out, re.M)


def word(ram, addr):
    return ram[addr] << 8 | ram[addr + 1]


def long(ram, addr):
    return word(ram, addr) << 16 | word(ram, addr + 2)


class LevelMods(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="chaotix_level_mods_")
        cls.dump = os.path.join(cls.tmp, "dump")
        out, cls.hashes = run("--dump-levels", cls.dump)
        assert "levels: dumped" in out, out[-2000:]
        cls.level = os.path.join(cls.dump, NAME)
        assert os.path.isfile(os.path.join(cls.level, "level.ini")), os.listdir(cls.dump)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def ram(self, *args, frame=LAID):
        path = os.path.join(self.tmp, "ram_%d.bin" % len(os.listdir(self.tmp)))
        run("--dump-wram", "%d:%s" % (frame, path), *args, frames=frame + 1)
        with open(path, "rb") as f:
            return f.read()

    def mod(self, name, files):
        """A Levels folder with the dump's level.ini and the files given."""
        levels = os.path.join(self.tmp, name)
        folder = os.path.join(levels, "BB1")
        os.makedirs(folder)
        shutil.copy(os.path.join(self.level, "level.ini"), folder)
        for file, text in files.items():
            with open(os.path.join(folder, file), "w", newline="\n") as f:
                f.write(text)
        return levels

    def read(self, file):
        with open(os.path.join(self.level, file)) as f:
            return f.read()

    def test_the_dump_has_every_part(self):
        for f in ("level.ini", "layout_a.txt", "layout_b.txt", "chunks_a.txt", "blocks_a.txt", "collision.txt",
                  "objects.txt"):
            self.assertTrue(os.path.isfile(os.path.join(self.level, f)), f)
        objects = [l for l in self.read("objects.txt").splitlines() if l and not l.startswith("#")]
        self.assertGreater(len(objects), 50)
        self.assertTrue(any(l.split()[2] == "0024" for l in objects))  # ring rows

    def test_the_dump_put_back_is_the_original(self):
        out, hashes = run("--levels", self.dump)
        self.assertIn("level replaced", out)
        self.assertEqual(hashes, self.hashes)
        self.assertEqual(self.ram("--levels", self.dump), self.ram())
        out, _ = run("--levels", self.dump, "--lockstep", frames=900)
        self.assertRegex(out, r"lockstep: \d+ frames bit-identical")

    def test_a_ring_row_added_is_collected(self):
        objects = "0100 0640 0024 0F1B\n" + self.read("objects.txt")
        levels = self.mod("rings", {"objects.txt": objects})
        out, hashes = run("--levels", levels)
        self.assertIn("objects placed", out)
        self.assertNotEqual(hashes, self.hashes)
        self.assertEqual(word(self.ram(frame=1000), RINGS), 0)
        self.assertGreater(word(self.ram("--levels", levels, frame=1000), RINGS), 0)
        out, _ = run("--levels", levels, "--lockstep", frames=900)
        self.assertRegex(out, r"lockstep: \d+ frames bit-identical")

    def test_a_chunk_swapped_and_bounds_are_in_memory(self):
        rows = [l for l in self.read("layout_a.txt").splitlines() if l and not l.startswith("#")]
        cells = rows[12].split()
        old = cells[2]
        cells[2] = "00" if old != "00" else "01"
        rows[12] = " ".join(cells)
        ini = self.read("level.ini").replace("right = 4032", "right = 3000", 1)
        self.assertIn("right = 3000", ini)
        levels = self.mod("chunk", {"layout_a.txt": "\n".join(rows) + "\n"})
        with open(os.path.join(levels, "BB1", "level.ini"), "w", newline="\n") as f:
            f.write(ini)
        orig, ram = self.ram(), self.ram("--levels", levels)
        layout = long(ram, PLANE_A + 0x20) & 0xFFFF
        self.assertEqual(layout, long(orig, PLANE_A + 0x20) & 0xFFFF)
        stride = 1 << ram[PLANE_A + 6]
        self.assertEqual(stride, len(rows[0].split()))
        self.assertEqual(ram[layout + 12 * stride + 2], int(cells[2], 16))
        self.assertEqual(orig[layout + 12 * stride + 2], int(old, 16))
        self.assertEqual(word(ram, PLANE_A + 8), 3000)
        diff = [i for i in range(len(ram)) if ram[i] != orig[i]]
        self.assertTrue(diff)

    def test_damaged_files_are_refused(self):
        bad = self.mod("bad", {"layout_a.txt": "01 02\nzz\n"})
        out, hashes = run("--levels", bad)
        self.assertIn("refused", out)
        self.assertEqual(hashes, self.hashes)
        rows = [l for l in self.read("layout_a.txt").splitlines() if l and not l.startswith("#")]
        narrow = self.mod("narrow", {"layout_a.txt": "\n".join(" ".join(r.split()[:32]) for r in rows) + "\n"})
        out, hashes = run("--levels", narrow)
        self.assertIn("not used", out)
        self.assertEqual(hashes, self.hashes)

    def test_a_save_state_keeps_the_placed_objects(self):
        objects = "0100 0640 0024 0F1B\n" + self.read("objects.txt")
        levels = self.mod("state", {"objects.txt": objects})
        state = os.path.join(self.tmp, "level.state")
        run("--levels", levels, "--save-state", "%d:%s" % (LAID, state), frames=LAID + 1)
        self.assertTrue(os.path.isfile(state))
        _, straight = run("--levels", levels)
        _, loaded = run("--levels", levels, "--load-state", state)
        # The run from the state is the straight run's from that frame on.
        by_frame = dict(straight)
        later = [(f, h) for f, h in loaded if int(f) > LAID]
        self.assertTrue(later)
        for f, h in later:
            self.assertEqual(h, by_frame.get(f), "frame " + f)
        # Without the mod, the state's objects are not another level's: the
        # list is emptied, and the game goes on.
        out, _ = run("--load-state", state)
        self.assertIn("loaded without that mod", out)


if __name__ == "__main__":
    unittest.main()
