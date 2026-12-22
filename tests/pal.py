#!/usr/bin/env python3
"""On a PAL console (MAME's megadriv) the game keeps its NTSC pace: python3 tests/pal.py

It runs 50 frames a second there, not 60, so each stretch below must take five sixths of the frames.
"""
import os
import sys
from concurrent.futures import ThreadPoolExecutor

os.environ["SYS"] = "megadriv"
sys.dont_write_bytecode = True
import mechanics as m  # noqa: E402

m.OUT = m.ROOT / "out" / "pal"
START, AIR = m.START, m.AIR


def pace(p):
    """Steps, air, the sub's speed and the music's bars."""
    p.sub_at(START, 60, 92)
    p.poke(START, "g_son", 27, 100, 72)
    p.do(START, "press P1 Right")
    p.do(START + 40, "release P1 Right")
    p.peek(START, "x", "g_son", "0 4")
    p.peek(START + 40, "x", "g_son", "0 4")
    p.peek(START, "ticks", "tick_count", "0 2")
    p.peek(START + 600, "ticks", "tick_count", "0 2")
    p.peek(START, "air", "g_son", AIR)
    p.peek(START + 600, "air", "g_son", AIR)
    p.poke(START + 100, "test_goto", 0, 49)  # row 4: the next mix, at a bar line
    for f in range(START + 90, START + 620):
        p.peek(f, "track", "music_track", "0 2")
    p.do(START + 610, "snap pal")
    g = p.run(START + 640)
    u16 = lambda b: b[0] << 8 | b[1]
    ticks = u16(g["ticks"][1]) - u16(g["ticks"][0])
    air = g["air"][0][0] - g["air"][1][0]
    x = [int.from_bytes(b, "big") / 256 for b in g["x"]]
    assert abs(ticks - 720) <= 2, f"{ticks} steps in 600 frames"
    assert air == 10, f"{air} units of air in 600 frames"
    assert len({u16(t) for t in g["track"]}) == 2, "the music's mix did not change"
    return f"{ticks} steps and {air} units of air in 600 frames; {x[1] - x[0]:.0f} pixels in 40"


if __name__ == "__main__":
    m.OUT.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(5) as ex:
        results = list(ex.map(m.check, [pace, m.hunter, m.ping, m.caught, m.decoy, m.pause, m.heavy, m.heavy2, m.heavy3, m.chase]))
    print("\n".join(r.replace("of 262", "of 313") for _, r in results))
    sys.exit(not all(ok for ok, _ in results))
