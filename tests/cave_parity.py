#!/usr/bin/env python3
"""The ROM makes the same caves as Sonar 7800: python3 tests/cave_parity.py [seeds]

Runs the ROM headless (tools/play.sh), has it make a cave for each seed, and compares every room,
opening, prize, air pocket and the start with the Atari game's own tools/seedlib.py.
"""
import random
import re
import subprocess
import sys
from pathlib import Path

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parent.parent / "Atari7800" / "Sonar_7800" / "tools"))
import seedlib  # noqa: E402

N = int(sys.argv[1]) if len(sys.argv) > 1 else 25
SIZE, STEP = 605, 120  # bytes of g_world up to the pockets; frames allowed for a cave
seeds = ["0427", "0000", "9999"] + [f"{s:04d}" for s in random.Random(7800).sample(range(10000), N)]
out = ROOT / "out" / "parity"
out.mkdir(parents=True, exist_ok=True)
script = out.parent / "parity.txt"
lines, f = [], 90
for s in seeds:
    lines += [f"{f} poke {{g_world}} " + " ".join(f"0{d}" for d in s), f"{f} poke {{test_dive}} 01",
              f"{f + STEP - 1} peek {{test_dive}} 1", f"{f + STEP - 1} peek {{g_world}} {SIZE}"]
    f += STEP
script.write_text("\n".join(lines + [f"{f} exit"]) + "\n")
subprocess.run([ROOT / "tools" / "play.sh", script, out], check=True, stdout=subprocess.DEVNULL)

rows = [bytes.fromhex(l.split(None, 2)[2]) for l in (out / "play.txt").read_text().splitlines()]
lib, bad = seedlib.rooms(), 0
assert len(rows) == 2 * len(seeds), "the ROM stopped early"
for s, busy, w in zip(seeds, rows[::2], rows[1::2]):
    cave = seedlib.generate([int(d) for d in s], lib)
    u16 = lambda o: w[o] << 8 | w[o + 1]

    def spots(o, n):  # screen, cell x, cell y arrays -> (room, cell in it)
        return [(w[o + i] * 2 + (w[o + n + i] >= 20), (w[o + n + i] % 20, w[o + 2 * n + i])) for i in range(n)]
    c0, (sx, sy) = cave["start"]
    checks = {
        "done": busy[0] == 0 and w[:4] == bytes(int(d) for d in s),
        "rooms": list(w[5:205]) == cave["rmap"],
        "openings": list(w[205:405]) == [m & 15 for m in cave["mask"]],
        "start": (w[405], u16(406), u16(408)) == (c0 // 2, (sx + 20 * (c0 & 1)) * 8 + 4, sy * 8 + 4),
        "prizes": spots(410, 40) == cave["prizes"],
        "pockets": spots(530, 25) == cave["pockets"],
    }
    wrong = [k for k, ok in checks.items() if not ok]
    if wrong:
        bad += 1
        print(f"cave {s}: {', '.join(wrong)} differ")
print(f"{len(seeds) - bad} of {len(seeds)} caves the same as Sonar 7800's")
sys.exit(bad != 0)
