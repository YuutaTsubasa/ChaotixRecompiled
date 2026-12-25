#!/usr/bin/env python3
"""The level editor with the real ROM (issue #229, step 2).

With chaotix_headless --edit-level, the editor opens BOTANIC BASE 1 (morning)
as the game has it, makes edits and saves them as a level mod, which is then
played with --levels:

- saved without an edit, the game with it is the game without it (the same
  state hashes, lockstep bit-identical);
- a ring row added, a chunk swapped and plane A's right bound changed are
  all in the game: the ring counter goes up, the layout and the bound are in
  memory, and lockstep holds;
- in WORLD ENTRANCE the editor does not open.

And in the program itself (SDL's dummy drivers, temporary folders only):

- the pause menu offers LEVEL EDITOR in a LEVEL SELECT level and not in a
  TIME ATTACK run, where opening it is refused;
- painting a chunk, SAVE and TEST with the keys: the level mod is written to
  the pack and the TEST plays the edited level.

Only what this test makes is read; nothing of the ROM is kept.

usage: test_level_editor.py HEADLESS APP ROM
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HEADLESS, APP, ROM = sys.argv[1:4]
del sys.argv[1:4]

STAGE = "300:0:1:0:2:7:0"  # BOTANIC BASE 1, morning, Knuckles and Charmy
NAME = "BOTANIC_BASE_1_MORNING"
RINGS = 0xE008
PLANE_A = 0xC1DE
LAID = 600


def run(*args, frames=1100, stage=STAGE):
    r = subprocess.run([HEADLESS, "--rom", ROM, "--frames", str(frames), "--stage", stage,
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


def app(tmp, name, *args, frames):
    user = os.path.join(tmp, "user_" + name)
    os.makedirs(os.path.join(user, "Config"), exist_ok=True)
    with open(os.path.join(user, "Config", "chaotix.ini"), "w") as f:
        f.write("[Achievements]\nEnabled = false\n")
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_AUDIO_DRIVER="dummy", SDL_AUDIODRIVER="dummy",
               SDL_RENDER_DRIVER="software", SDL_JOYSTICK_DIRECTINPUT="0")
    r = subprocess.run([APP, "--user-dir", user, "--windowed", "--window-size", "1280x720",
                        "--autotest", str(frames), *args, ROM],
                       cwd=tmp, env=env, capture_output=True, text=True, errors="replace", timeout=600)
    out = r.stdout + r.stderr
    if r.returncode != 0:
        raise AssertionError("app failed (%d):\n%s" % (r.returncode, out[-3000:]))
    return out


class LevelEditor(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="chaotix_level_editor_")
        _, cls.hashes = run()

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def ram(self, *args, frame=LAID):
        path = os.path.join(self.tmp, "ram_%d.bin" % len(os.listdir(self.tmp)))
        run("--dump-wram", "%d:%s" % (frame, path), *args, frames=frame + 1)
        with open(path, "rb") as f:
            return f.read()

    def edit(self, name, edits):
        pack = os.path.join(self.tmp, name)
        out, _ = run("--edit-level", "%d:%s:%s" % (LAID, edits, pack), frames=LAID + 1)
        self.assertIn("editor: saved", out, out[-2000:])
        return pack, out

    def test_saved_unchanged_is_the_original(self):
        pack, out = self.edit("unchanged", "")
        self.assertRegex(out, r"editor: saved .*: level\.ini\n")
        out, hashes = run("--levels", os.path.join(pack, "Levels"))
        self.assertEqual(hashes, self.hashes)
        out, _ = run("--levels", os.path.join(pack, "Levels"), "--lockstep", frames=900)
        self.assertRegex(out, r"lockstep: \d+ frames bit-identical")

    def test_edits_are_in_the_game(self):
        orig = self.ram()
        layout = long(orig, PLANE_A + 0x20) & 0xFFFF
        stride = 1 << orig[PLANE_A + 6]
        old = orig[layout + 12 * stride + 2]
        new = 0 if old else 1
        pack, out = self.edit("edits", "add 0100 0640 0024 0F1B;cell A 2 12 %02X;bounds A 0 3000 0 2048" % new)
        for f in ("level.ini", "layout_a.txt", "objects.txt"):
            self.assertTrue(os.path.isfile(os.path.join(pack, "Levels", NAME, f)), f)
        self.assertTrue(os.path.isfile(os.path.join(pack, "mod.ini")))
        levels = os.path.join(pack, "Levels")
        out, hashes = run("--levels", levels)
        self.assertIn("objects placed", out)
        self.assertIn("level replaced", out)
        self.assertNotEqual(hashes, self.hashes)
        ram = self.ram("--levels", levels)
        self.assertEqual(ram[layout + 12 * stride + 2], new)
        self.assertEqual(word(ram, PLANE_A + 8), 3000)
        self.assertEqual(word(self.ram(frame=1000), RINGS), 0)
        self.assertGreater(word(self.ram("--levels", levels, frame=1000), RINGS), 0)
        out, _ = run("--levels", levels, "--lockstep", frames=900)
        self.assertRegex(out, r"lockstep: \d+ frames bit-identical")

    def test_not_in_world_entrance(self):
        out, _ = run("--edit-level", "%d::%s" % (LAID, os.path.join(self.tmp, "lobby")), frames=LAID + 1,
                     stage="300:7:0:0:2:7:0")
        self.assertIn("editor: refused", out)
        self.assertFalse(os.path.exists(os.path.join(self.tmp, "lobby")))

    def test_pause_menu_offers_it_only_where_it_opens(self):
        out = app(self.tmp, "ls_menu", "--level-select", "--stage", STAGE, "--keys", "1000:Escape", frames=1100)
        entries = re.search(r"\[menu\] autotest: entries (.*)", out)
        self.assertTrue(entries, out[-2000:])
        self.assertIn("LEVEL EDITOR", entries.group(1).split("|"))
        out = app(self.tmp, "ta_menu", "--stage", STAGE, "--keys", "1000:Escape", frames=1100)
        entries = re.search(r"\[menu\] autotest: entries (.*)", out)
        self.assertTrue(entries, out[-2000:])
        self.assertNotIn("LEVEL EDITOR", entries.group(1).split("|"))
        out = app(self.tmp, "ta_editor", "--stage", STAGE, "--editor", "900", frames=1000)
        self.assertIn("refused: NOT IN TIME ATTACK", out)
        self.assertIn("[editor] autotest: closed", out)

    def test_paint_save_and_test_in_the_program(self):
        mods = os.path.join(self.tmp, "mods")
        os.makedirs(mods)
        # PLANE A, the next chunk twice, paint at the middle; the menu: SAVE
        # (the fifth entry), then TEST (the sixth).
        keys = ("1100:Tab,1102:E,1103:E,1104:Return,1150:Escape,1151:Down,1152:Down,1153:Down,1154:Down,"
                "1155:Return,1160:Escape,1161:Down,1162:Down,1163:Down,1164:Down,1165:Down,1166:Return")
        out = app(self.tmp, "paint", "--mods-dir", mods, "--level-select", "--stage", STAGE, "--editor", "900",
                  "--keys", keys, frames=1800)
        self.assertIn("editor] open: " + NAME, out)
        self.assertRegex(out, r"editor\] saved .*: level\.ini layout_a\.txt")
        self.assertTrue(os.path.isfile(os.path.join(mods, "LevelEditor", "Levels", NAME, "layout_a.txt")))
        self.assertIn("editor] test: place 0 level 1", out)
        self.assertIn("LEVEL EDITOR: level replaced", out)


if __name__ == "__main__":
    unittest.main()
