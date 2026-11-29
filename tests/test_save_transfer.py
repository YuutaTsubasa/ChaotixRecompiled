#!/usr/bin/env python3
"""OPTIONS > SAVE DATA (issue #157) in the program itself.

A real DATA save (the finished run recording, played into DATA 1 and written
out with chaotix_headless --sram-out) is exported from one user data folder
and imported into another that has a save of its own. The archive must be an
ordinary ZIP holding that save; the import must install it, keep the save it
replaced under Backups/, and start the game again with it loaded. The file
dialogs are stood in for by --save-transfer.

usage: test_save_transfer.py <chaotix> <chaotix_headless> <rom>
"""
import hashlib
import os
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main():
    app, headless, rom = sys.argv[1:4]
    sha8 = hashlib.sha1(Path(rom).read_bytes()).hexdigest()[:8]
    srm_name = f"chaotix_{sha8}.srm"
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_AUDIO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
    failures = []

    def check(ok, what):
        print(("ok   " if ok else "FAIL ") + what)
        if not ok:
            failures.append(what)

    with tempfile.TemporaryDirectory(prefix="chaotix-saves-") as tmp:
        tmp = Path(tmp)
        real = tmp / "real.srm"
        out = subprocess.run([headless, "--rom", rom, "--frames", "4700", "--replay-input",
                              str(HERE / "recordings" / "finished_run.txt"), "--poke", "1000:E01C:00",
                              "--poke", "1000:E01D:00", "--sram-out", str(real)],
                             capture_output=True, text=True, errors="replace", timeout=600).stdout
        check("save RAM changed on 1 frames" in out and real.stat().st_size == 0x8000,
              "the finished run saves to DATA 1")
        saved = real.read_bytes()

        def run_app(store, *args):
            r = subprocess.run([app, "--user-dir", str(store), "--windowed", *args], cwd=tmp, env=env,
                               capture_output=True, text=True, errors="replace", timeout=600)
            return r.returncode, r.stdout + r.stderr

        def make_store(name, srm):
            store = tmp / name
            code, log = run_app(store, "--install", rom)
            check(code == 0, f"{name}: the ROM installs")
            (store / "SaveData").mkdir(parents=True, exist_ok=True)
            (store / "SaveData" / srm_name).write_bytes(srm)
            return store

        # Export from A, which has the real save.
        a = make_store("A", saved)
        archive = tmp / "saves.zip"
        code, log = run_app(a, "--autotest", "60", "--save-transfer", f"export:5:{archive}")
        check(code == 0 and "exported 1 file(s)" in log, "A: EXPORT SAVES writes the archive")
        with zipfile.ZipFile(archive) as z:
            check(z.testzip() is None, "the archive is an ordinary ZIP")
            check(z.namelist() == [f"SaveData/{srm_name}"], "the archive holds the DATA save and nothing else")
            check(z.read(f"SaveData/{srm_name}") == saved, "the archived save is the save")

        # Import into B, which has a save of its own.
        own = bytes([0xA5]) * 0x8000
        b = make_store("B", own)
        code, log = run_app(b, "--autotest", "120", "--save-transfer", f"import:5:{archive}")
        check(code == 0 and "imported 1 file(s)" in log and "1 replaced" in log,
              "B: IMPORT SAVES installs the archive over B's save")
        check((b / "SaveData" / srm_name).read_bytes() == saved, "B's save is now the exported one")
        backups = list((b / "Backups").glob(f"*/SaveData/{srm_name}"))
        check(len(backups) == 1 and backups[0].read_bytes() == own, "B's own save is kept under Backups/")
        # Autotests never load a save at start, so this line is the restart.
        check("loaded 32768 bytes of cartridge SRAM from" in log, "the game starts again with the save loaded")

        # A file that is not an archive changes nothing.
        junk = tmp / "junk.zip"
        junk.write_bytes(b"not a zip at all")
        code, log = run_app(b, "--autotest", "30", "--save-transfer", f"import:5:{junk}")
        check("IMPORT FAILED" in log and (b / "SaveData" / srm_name).read_bytes() == saved,
              "a file that is not an archive is refused and changes nothing")

    if failures:
        print(f"{len(failures)} check(s) failed")
        return 1
    print("save transfer: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
