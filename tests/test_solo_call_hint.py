"""PARTNER SOLO's hint at BOTANIC BASE 5's boss in the real program (issue #206).

Run: python tests/test_solo_call_hint.py path/to/ChaotixRecompiled.exe path/to/game.32x [shot.png]

BOTANIC BASE 5's boss does not start until a claw has taken the partner up
to Eggman's robot. PARTNER SOLO keeps the partner away, so the arena stays
shut and empty until CALL is held (ZONE TOUR lends the partner instead). The
program then shows a notice saying to hold CALL. Run headless (SDL's dummy
drivers) into the arena with each PARTNER setting: the notice is logged with
SOLO and only with SOLO. Only temporary user data is touched; a third argument
keeps SOLO's window capture there.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

EXE, ROM = (Path(p).resolve() for p in sys.argv[1:3])
KEEP = Path(sys.argv[3]).resolve() if len(sys.argv) > 3 else None
HINT = "hint: HOLD CALL (A) TO BRING YOUR PARTNER BACK"

# BOTANIC BASE 5 with Knuckles and Espio, put next to the boss's arena and
# walked into it (as tests/CMakeLists.txt's tether tests at the boss do).
ARENA = ["--level-select", "--stage", "300:0:5:0:2:7:0",
         "--poke", "900:AE10:0C", "--poke", "900:AE11:C0", "--poke", "900:AE14:04", "--poke", "900:AE15:B0",
         "--poke", "900:AED0:0C", "--poke", "900:AED1:A0", "--poke", "900:AED4:04", "--poke", "900:AED5:B0",
         "--press", "1000:right:400"]


def run(root, partner):
    store = root / partner
    (store / "Config").mkdir(parents=True, exist_ok=True)
    (store / "Config" / "chaotix.ini").write_text(
        f"[Achievements]\nEnabled = false\n\n[Tether]\nPartner = {partner}\n", encoding="utf-8")
    shot = root / f"{partner}.png"
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_AUDIO_DRIVER="dummy", SDL_RENDER_DRIVER="software")
    args = [str(EXE), "--user-dir", str(store), "--windowed", "--window-size", "1280x720",
            "--autotest", "1500", "--autotest-shot", str(shot), *ARENA, str(ROM)]
    r = subprocess.run(args, cwd=root, env=env, capture_output=True, text=True, errors="replace", timeout=300)
    out = r.stdout + r.stderr
    if r.returncode != 0:
        print(out[-2000:])
        raise SystemExit(f"{partner}: exit {r.returncode}")
    return out, shot


def main():
    ok = True
    with tempfile.TemporaryDirectory(prefix="chaotix-solo-hint-") as tmp:
        root = Path(tmp)
        for partner in ("Solo", "Normal", "Follow"):
            out, shot = run(root, partner)
            shown = HINT in out
            print(f"{partner}: hint {'shown' if shown else 'not shown'}")
            if shown != (partner == "Solo"):
                ok = False
                print(out[-2000:])
            if partner == "Solo" and KEEP and shot.exists():
                shutil.copyfile(shot, KEEP)
    # ZONE TOUR's SOLO lends the partner instead (it cannot be set from
    # chaotix.ini): tether::waiting_for_partner is false for it, which
    # chaotix_headless --tether-partner tour checks.
    print("solo call hint: OK" if ok else "solo call hint: FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
