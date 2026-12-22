#!/usr/bin/env python3
"""The manual: docs/manual/manual.html, a 5 x 7 inch booklet, to PDF.

    python3 gtools/make_manual.py              print docs/manual/Sonar_Genesis_Manual_5x7.pdf (Google Chrome)
    python3 gtools/make_manual.py --shots      first take the pictures again: out/rom.bin in MAME, cave 0427,
                                               and the cover and sprites, by RP6502_Sonar's tools/make_manual.py
Standard library only. Write in manual.html; the pictures in docs/manual/img are made here.
"""
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAN = ROOT / "docs" / "manual"
IMG = MAN / "img"
OUT = ROOT / "out" / "manual"
PDF = MAN / "Sonar_Genesis_Manual_5x7.pdf"
RPS = ROOT.parent.parent / "rp6502" / "RP6502_Sonar"
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
T = 170  # the dive has begun


def sub(f, x, y):
    return f"{f} poke {{g_son}} 00 {x >> 8:02x} {x & 255:02x} 00 00 00 {y:02x} 00 00 00 00 00"


def hunter(f, wx, wy):  # in cells of the whole cave: 40 x 23 a screen
    return f"{f} poke {{g_hun}} {wx >> 8:02x} {wx & 255:02x} {wy:02x} ff 00"


def goto(f, scr, x, y):
    return [sub(f, x, y), f"{f} poke {{test_goto}} {scr + 1:02x}"]


def world(f, off, screens):
    return [f"{f} poke {{g_world}}+{off + s} 01" for s in screens]


# Where the sub has been in the chart's picture; the prizes and air pockets are where cave 0427 has them
SEEN = [5, 6, 7, 8, 9, 16, 17, 18, 19, 26, 27, 28, 29, 36, 37, 38, 47, 48]
SHOTS = {
    "surface": [f"{T} tap P1 B", f"{T + 24} snap surface"],
    "prize": goto(T, 5, 100, 84) + [f"{T + 4} tap P1 B", f"{T + 30} snap prize"],
    "pocket": goto(T, 14, 108, 100) + [f"{T + 4} tap P1 B", f"{T + 34} snap pocket"],
    "glow": goto(T, 5, 112, 72) + [f"{T + 2} press P1 Right", f"{T + 40} snap glow"],
    "hunter": [sub(T, 90, 84), hunter(T, 360 + 22, 11), f"{T + 1} tap P1 B", f"{T + 24} snap hunter"],
    "decoy": [sub(T, 180, 92), f"{T + 2} tap P1 A", sub(T + 20, 84, 56), hunter(T + 40, 360 + 33, 12),
              f"{T + 60} snap decoy"],
    "bearing": goto(T, 5, 100, 84) + [hunter(T, 160 + 30, 10), f"{T + 4} tap P1 B"]
               + [f"{T + n} snap bearing{n}" for n in (30, 45, 60)],
    "chart": goto(T, 28, 100, 92) + world(T, 605, SEEN) + world(T, 705, [16, 19, 26, 29, 47]) + world(T, 805, [7, 17, 27, 38])
             + [f"{T} poke {{g_world}}+905 {len(SEEN):02x}", f"{T} poke {{g_son}}+17 02 05", f"{T + 4} tap P1 C",
                f"{T + 20} snap chart"],
    "quit": [f"{T} tap P1 B", f"{T + 40} tap P1 Start", f"{T + 55} snap quit"],
    "ending": world(T, 605, SEEN) + [f"{T} poke {{g_world}}+905 {len(SEEN):02x}", f"{T} poke {{g_son}}+18 0e",
              sub(T, 90, 84), hunter(T, 360 + 12, 10), f"{T + 380} snap ending", f"{T + 385} tap P1 B"]
              + [f"{T + n} snap title{n}" for n in range(426, 444, 3)],
}


def shoot(name):
    OUT.mkdir(parents=True, exist_ok=True)
    script = OUT / f"{name}.txt"
    lines = sorted(["30 poke {test_dive} 01"] + SHOTS[name], key=lambda l: int(l.split()[0]))
    script.write_text("\n".join(lines + [f"{int(lines[-1].split()[0]) + 2} exit"]) + "\n")
    subprocess.run([ROOT / "tools" / "play.sh", script, OUT / name], check=True, stdout=subprocess.DEVNULL)


def pictures():
    with ThreadPoolExecutor(5) as ex:
        list(ex.map(shoot, SHOTS))
    sys.path.insert(0, str(RPS / "tools"))
    sys.dont_write_bytecode = True
    import make_manual as rps
    rps.IMG = IMG
    IMG.mkdir(parents=True, exist_ok=True)
    for name in SHOTS:
        shutil.copy(OUT / name / f"{PICK.get(name, name)}.png", IMG / f"{name}.png")
    shutil.copy(OUT / "ending" / f"{PICK['title']}.png", IMG / "title.png")

    def cut(src, dst, x, y, w, h, k):
        W, H, px = rps.read_png_rgba(IMG / src)
        rps.write_png_rgba(IMG / dst, *rps.scale_rgba(*rps.crop_rgba(W, H, px, x, y, w, h), k))
    cut("prize.png", "hud.png", 0, 200, 320, 24, 2)
    cut("glow.png", "glow.png", 70, 24, 128, 84, 2)
    rps.extract_sprites()
    rps.make_cover()


PICK = {"title": "title432", "bearing": "bearing45"}  # of the series above


def main():
    if "--shots" in sys.argv:
        pictures()
    subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--no-pdf-header-footer",
                    f"--user-data-dir={OUT / 'chrome'}", "--run-all-compositor-stages-before-draw",
                    "--virtual-time-budget=4000", f"--print-to-pdf={PDF}", (MAN / "manual.html").as_uri()],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print(f"{PDF.relative_to(ROOT)}: {PDF.stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
