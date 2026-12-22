#!/usr/bin/env python3
"""The rules of the dive, checked in the ROM: python3 tests/mechanics.py [name...]

RP6502_Sonar's tools/test_mechanics.py and more, as play scripts for tools/play.sh, all run at once.
Each check's pictures and log are in out/mech/<name>/. Every one must also have 0 lag frames.
"""
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "out" / "mech"
ROOMS = (ROOT / "res" / "rooms.bin").read_bytes()  # 460 cell codes a room: 0 water, 84 the surface
PATROL, CHASE, DECOY, HUNT, SEARCH = range(5)
CAUGHT, NO_AIR, WIN = 1, 2, 3
TITLE, PLAY, CHART, QUIT, OVER, FINALE = range(6)
START = 170  # the dive has begun: test_dive starts it, from the title, in cave 0427
# g_son's fields (game.h): offset, size; g_hun's first nine bytes are wx(2) wy dir prog speed_n state face scr
SX, SY, SCR, HELD, BACK, AIR, AIRC = "0 4", "4 4", "14 1", "17 1", "18 1", "27 1", "28 1"


class Play:
    """Collects a script's lines, runs it, and gives back what it peeked, by label."""
    def __init__(self, name):
        self.name, self.lines, self.labels = name, [], []
        self.poke(30, "test_dive", 0, 1)

    def do(self, f, cmd):
        self.lines.append((f, cmd))

    def peek(self, f, label, sym, field="0 1"):
        off, n = field.split()
        self.lines.append((f, f"peek {{{sym}}}+{off} {n}"))
        self.labels.append((f, label))

    def poke(self, f, sym, off, *vals):
        self.do(f, f"poke {{{sym}}}+{off} " + " ".join(f"{v:02x}" for v in vals))

    def sub_at(self, f, x, y):
        self.poke(f, "g_son", 0, 0, x >> 8, x & 255, 0, 0, 0, y, 0, 0, 0, 0, 0)

    def goto(self, f, scr, x, y):
        self.sub_at(f, x, y)
        self.poke(f, "test_goto", 0, scr + 1)

    def hunter_at(self, f, wx, wy):
        self.poke(f, "g_hun", 0, wx >> 8, wx & 255, wy, 255, 0)

    def run(self, end, nvram=None):
        self.peek(end - 1, "lag", "lag_frames", "0 2")
        self.peek(end - 1, "line", "frame_end_max", "0 2")
        self.do(end, "exit")
        out = OUT / self.name
        out.mkdir(parents=True, exist_ok=True)
        script = OUT / f"{self.name}.txt"
        # play.lua runs a frame's lines in order: keep it, sorted by frame only
        script.write_text("".join(f"{f} {c}\n" for f, c in sorted(self.lines, key=lambda l: l[0])))
        env = dict(os.environ, NVRAM=str(nvram)) if nvram else None
        subprocess.run([ROOT / "tools" / "play.sh", script, out], check=True, stdout=subprocess.DEVNULL, env=env)
        rows = [l.split(None, 2) for l in (out / "play.txt").read_text().splitlines()]
        labels = [l for _, l in sorted(self.labels, key=lambda l: l[0])]
        assert len(rows) == len(labels), "the ROM stopped early"
        got = {}
        for (_, _, h), l in zip(rows, labels):
            got.setdefault(l, []).append(bytes.fromhex(h))
        self.lag = int.from_bytes(got["lag"][0], "big")
        self.line = int.from_bytes(got["line"][0], "big")
        return got


def hunter(p):
    """Patrolling and searching, it never enters rock and never jumps."""
    p.peek(START, "rmap", "g_world", "5 200")
    p.do(START + 1, "tap P1 B")
    for f in range(START + 10, START + 2410, 6):
        p.peek(f, "hun", "g_hun", "0 9")
    got = p.run(START + 2420)
    rmap, prev, moved = got["rmap"][0], None, 0
    for i, h in enumerate(got["hun"]):
        wx, wy = h[0] << 8 | h[1], h[2]
        assert wx < 400 and wy < 230, f"out of the world at {wx},{wy}"
        lib = rmap[(wy // 23 * 10 + wx // 40) * 2 + (wx % 40 >= 20)]
        assert ROOMS[lib * 460 + wy % 23 * 20 + wx % 20] in (0, 84), f"sample {i}: in rock at {wx},{wy}"
        if prev:
            d = abs(wx - prev[0]) + abs(wy - prev[1])
            assert d <= 1, f"sample {i}: jumped {d} cells"
            moved += d
        prev = wx, wy
    assert moved > 150, f"moved only {moved} cells"
    return f"moved {moved} cells, never in rock"


def air(p):
    """A unit of air each 72 frames below; the surface fills the tanks and banks the prizes; 40 is a win."""
    p.sub_at(START, 76, 60)
    p.poke(START, "g_son", 27, 100, 72)
    p.peek(START + 60, "a", "g_son", AIR)
    p.peek(START + 80, "b", "g_son", AIR)
    p.peek(START + 152, "c", "g_son", AIR)
    p.poke(START + 160, "g_son", 17, 1, 39)
    p.do(START + 160, "press P1 Up")
    p.do(START + 230, "release P1 Up")
    for l, fld in (("held", HELD), ("back", BACK), ("full", AIR)):
        p.peek(START + 231, l, "g_son", fld)
    p.peek(START + 231, "end", "end_reason")
    p.do(START + 260, "snap won")
    g = p.run(START + 262)
    assert [g[k][0][0] for k in "abc"] == [100, 99, 98], [g[k][0][0] for k in "abc"]
    assert (g["held"][0][0], g["back"][0][0], g["full"][0][0], g["end"][0][0]) == (0, 40, 250, WIN), g
    return "72 frames a unit; refilled, banked, won"


def no_air(p):
    """The last unit gone ends the dive; B goes to the title, and B again dives."""
    p.sub_at(START, 76, 60)
    p.poke(START, "g_son", 27, 1, 10)
    p.peek(START + 20, "end", "end_reason")
    p.do(START + 40, "snap over")
    p.peek(START + 230, "states", "game_state")
    p.do(START + 240, "tap P1 B")
    p.peek(START + 270, "states", "game_state")
    p.do(START + 280, "tap P1 B")
    p.peek(START + 400, "states", "game_state")
    p.peek(START + 400, "again", "end_reason")
    p.peek(START + 400, "air", "g_son", AIR)
    g = p.run(START + 402)
    assert [s[0] for s in g["states"]] == [FINALE, TITLE, PLAY], g["states"]
    assert g["end"][0][0] == NO_AIR and g["again"][0][0] == 0 and g["air"][0][0] >= 248, g
    return "over, then a new dive"


def ping(p):
    """A ping lights the walls round the sub and they fade to nothing."""
    p.do(START, "tap P1 B")
    for f in (START - 1, START + 60, START + 400, START + 700):
        p.peek(f, "map", "cave_map", "0 920")
    for f in (8, 25, 60, 130, 220):
        p.do(START + f, f"snap ping{f:03d}")
    g = p.run(START + 702)
    lit = [sum(1 for c in m if c >> 2 < 20 and c & 3) for m in g["map"]]
    assert lit[0] == 0 and lit[1] > 40 and lit[2] < lit[1] and lit[3] == 0, lit
    return f"walls lit before, 60, 400 and 700 frames after: {lit}"


def prize(p):
    """Cave 0427's H6: a ping shows the gem and the air pocket; touching the gem takes it aboard."""
    p.goto(START, 67, 240, 92)
    p.do(START + 5, "tap P1 B")
    p.do(START + 60, "snap glint")
    p.peek(START + 60, "t", "g_son", "17 1")
    p.sub_at(START + 90, 16 * 8 + 160 + 4, 14 * 8 + 4)
    p.peek(START + 93, "held", "g_son", HELD)
    p.do(START + 100, "snap aboard")
    p.do(START + 101, "tap P1 C")
    p.do(START + 125, "snap chart")
    g = p.run(START + 127)
    assert g["t"][0][0] == 0 and g["held"][0][0] == 1, g
    return "taken aboard"


def pocket(p):
    """H6's air pocket fills the tanks a unit a frame."""
    p.goto(START, 67, 28, 60)
    p.poke(START, "g_son", 27, 30)
    p.peek(START + 5, "map", "cave_map", "0 920")
    g = p.run(START + 7)
    x, y = next((i % 40, i // 40) for i, c in enumerate(g["map"][0]) if c >> 2 == 23)
    q = Play("pocket")
    q.goto(START, 67, x * 8 + 12, y * 8 + 4)
    q.poke(START, "g_son", 27, 30)
    q.peek(START + 10, "a", "g_son", AIR)
    q.peek(START + 60, "b", "g_son", AIR)
    q.do(START + 60, "snap filling")
    g = q.run(START + 62)
    p.lag, p.line = q.lag, q.line
    assert g["b"][0][0] - g["a"][0][0] == 50, g
    return "50 units in 50 frames"


def caught(p):
    """It sees the sub, chases it and ends the dive."""
    p.sub_at(START, 60, 92)
    p.hunter_at(START, 360 + 7 + 9, 11)  # nine cells off: it sees 12 when the sub moves, 6 when not
    p.do(START + 1, "press P1 Left")
    p.peek(START + 14, "state", "g_hun", "6 1")
    p.do(START + 14, "release P1 Left")
    p.do(START + 16, "snap chase")
    for f in range(START + 20, START + 156, 4):
        p.peek(f, "end", "end_reason")
    p.do(START + 160, "snap caught")
    g = p.run(START + 162)
    assert g["state"][0][0] == CHASE and g["end"][-1][0] == CAUGHT, (g["state"], g["end"][-1])
    return "chased and caught"


def decoy(p):
    """A decoy's ping calls it from another screen, and destroys it when it comes."""
    p.sub_at(START, 200, 92)
    p.do(START + 2, "tap P1 A")
    p.peek(START + 40, "left", "g_dec")
    p.do(START + 55, "snap decoy")
    p.peek(START + 70, "state", "g_hun", "6 1")
    # then far from the sub (which has gone off west), a few cells from the decoy at cell 25, 11
    p.sub_at(START + 80, 20, 92)
    p.hunter_at(START + 80, 360 + 31, 11)
    for f in range(START + 82, START + 200, 2):
        p.peek(f, "hun", "g_hun", "0 9")
    for f in range(100, 160, 10):
        p.do(START + f, f"snap near{f}")
    g = p.run(START + 202)
    scr = [h[8] for h in g["hun"]]
    assert g["left"][0][0] == 2 and g["state"][0][0] == DECOY, (g["left"], g["state"])
    assert scr[0] == 9 and scr[-1] != 9 and g["hun"][-1][6] == PATROL, scr
    return f"drawn, destroyed, back in screen {scr[-1]}"


def heavy(p, step=7):
    """The worst frames: a ping every 13 frames, decoys, and a new screen every 40."""
    for f in range(START, START + 1400, 13):
        p.do(f, "tap P1 B 3")
    p.do(START + 30, "tap P1 A 3")
    for k, f in enumerate(range(START + 20, START + 1400, 40)):
        p.poke(f, "test_goto", 0, k * step % 100 + 1)
    p.peek(START + 1400, "frames", "frame_count", "0 2")
    p.run(START + 1402)
    return "35 screens, 108 pings"


def heavy2(p):
    """The same through other screens."""
    return heavy(p, 11)


def heavy3(p):
    return heavy(p, 23)


def chase(p):
    """The hunter's longest looks for the sub: near it, across open water, with the sub on the move."""
    for k, f in enumerate(range(START, START + 600, 60)):
        p.sub_at(f, 60 + k * 14, 92)
        p.hunter_at(f, 360 + 7 + k * 2 + 11, 11)
        p.do(f + 1, "tap P1 B 3")
        p.do(f + 2, f"press P1 {'Left' if k & 1 else 'Right'}")
        p.do(f + 26, f"release P1 {'Left' if k & 1 else 'Right'}")
    p.run(START + 602)
    return "ten encounters"


def pause(p):
    """The chart and the quit box stop the dive, and give it back as it was."""
    steps = [("C", CHART), ("Start", QUIT), ("B", CHART), ("C", PLAY), ("Start", QUIT), ("B", PLAY), ("Start", QUIT), ("C", TITLE)]
    p.sub_at(START, 76, 60)
    for k, (key, _) in enumerate(steps):
        f = START + 10 + k * 40
        p.peek(f, "before", "g_son", "0 41")
        p.do(f + 1, f"tap P1 {key}")
        p.peek(f + 20, "state", "game_state")
        p.peek(f + 38, "after", "g_son", "0 41")
    g = p.run(START + 340)
    got = [s[0] for s in g["state"]]
    assert got == [s for _, s in steps], got
    for k in (1, 2, 3, 5):  # frozen from the end of the step before to here: only the air's clock may have run
        x, y = g["before"][k], g["after"][k - 1]
        assert x == y, f"step {k}: the dive went on, {x.hex()} to {y.hex()}"
    assert g["after"][0] == g["after"][2], "the dive went on behind the chart and the quit box"
    return "chart, quit box and back"


def saves(p):
    """The best dive and the last cave are there after the power has been off."""
    nv = OUT / "saves.nvram"
    shutil.rmtree(nv, ignore_errors=True)
    p.poke(START, "g_son", 18, 7)
    p.poke(START, "g_son", 27, 1, 1)
    p.peek(START + 230, "save", "g_save", "0 6")
    p.do(START + 230, "snap finale")
    g = p.run(START + 240, nv)
    q = Play("saves2")
    q.lines = []
    q.peek(60, "save", "g_save", "0 6")
    q.do(60, "snap title")
    h = q.run(70, nv)
    assert g["save"][0] == h["save"][0] == bytes([7, 0, 0, 4, 2, 7]), (g["save"][0].hex(), h["save"][0].hex())
    return "7 prizes, cave 0427, kept"


CHECKS = [pause, saves, hunter, air, no_air, ping, prize, pocket, caught, decoy, heavy, heavy2, heavy3, chase]


def check(fn):
    p = Play(fn.__name__)
    try:
        note, ok = fn(p), True
        if p.lag:
            note, ok = f"{note}; {p.lag} LAG FRAMES", False
    except AssertionError as e:
        note, ok = str(e), False
    return ok, f"{'ok  ' if ok else 'FAIL'} {p.name:8} {note} (line {getattr(p, 'line', '?')} of 262)"


if __name__ == "__main__":
    pick = [c for c in CHECKS if not sys.argv[1:] or c.__name__ in sys.argv[1:]]
    OUT.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(5) as ex:
        results = list(ex.map(check, pick))
    print("\n".join(r for _, r in results))
    sys.exit(not all(ok for ok, _ in results))
