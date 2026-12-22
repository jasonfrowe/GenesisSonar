#!/usr/bin/env python3
"""Cuts Dive and Hunt into the mixes the game plays: res/music/{Dive,Hunt}.vgm -> res/music/mix/<Track><mix><bar>.vgm.

RP6502_Sonar brings instruments in as the sub goes deeper, or the hunter nearer, by muting OPL2 channels. XGM2
can't mute one, but it can start another track. So each mix is a track with only its channels, and there is
one for each of the four bars to start at: the game changes on a bar line, and the tune goes on from there.

    python3 gtools/make_mixes.py [--out dir]     (tools/build.sh runs it when a track is newer)
"""
import argparse
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LEAD, HARM, BASS, PAD, DRUMS, HATS = 0, 1, 2, 3, 4, 9  # FM1-5 are 0-4, FM6 5, the PSG's tones 6-8, noise 9
MIXES = {  # RP6502_Sonar's masks (its update_music_director)
    "Dive": [{BASS, HATS}, {BASS, HATS, PAD, DRUMS}, {BASS, HATS, PAD, DRUMS, LEAD, HARM}],
    "Hunt": [{BASS, DRUMS, HATS}, {BASS, DRUMS, HATS, HARM}, {BASS, DRUMS, HATS, HARM, LEAD, PAD}],
}
BARS = 4


def read_vgm(path):
    """[(time, chip, reg, value)], loop start and end in samples. Chip: 0, 1 the YM2612's ports, 2 the PSG."""
    d = path.read_bytes()
    assert d[:4] == b"Vgm ", path
    loop_at = struct.unpack_from("<I", d, 0x1C)[0] + 0x1C
    p, t, ev, loop = struct.unpack_from("<I", d, 0x34)[0] + 0x34, 0, [], 0
    while True:
        if p == loop_at:
            loop = t
        c = d[p]
        if c in (0x52, 0x53):
            if d[p + 1] not in (0x2A, 0x2B):  # samples: XGM2's
                ev.append((t, c - 0x52, d[p + 1], d[p + 2]))
            p += 3
        elif c == 0x50:
            ev.append((t, 2, 0, d[p + 1]))
            p += 2
        elif c == 0x61:
            t += d[p + 1] | d[p + 2] << 8
            p += 3
        elif c in (0x62, 0x63):
            t += 735 if c == 0x62 else 882
            p += 1
        elif 0x70 <= c <= 0x7F:
            t += (c & 15) + 1
            p += 1
        elif 0x90 <= c <= 0x95:  # Furnace sets up its sample channel, which has no notes
            p += (5, 5, 6, 11, 2, 5)[c - 0x90]
        elif c == 0x67:
            p += 7 + struct.unpack_from("<I", d, p + 3)[0]
        elif c == 0x4F:
            p += 2
        elif c == 0x66:
            return ev, loop, t
        else:
            raise SystemExit(f"{path}: VGM command {c:02x} not handled")


def channels(events):
    """Adds each event's channel (None for the chip's global registers)."""
    psg, out = 6, []
    for t, chip, reg, val in events:
        if chip == 2:
            if val & 0x80:
                psg = 6 + (val >> 5 & 3)
            ch = psg
        elif reg == 0x28:
            ch = (val & 3) + (3 if val & 4 else 0)
        elif reg >= 0x30:
            ch = (reg & 3) + 3 * chip
        else:
            ch = None
        out.append((t, chip, reg, val, ch))
    return out


def state_after(events):
    """The writes that put the chips where these events leave them."""
    regs, keys, psg = {}, {}, {}
    latch = None
    for _, chip, reg, val, ch in events:
        if chip == 2:
            if val & 0x80:
                latch = val & 0xF0
                psg[latch] = [val]
            elif latch is not None:
                psg[latch] = [psg[latch][0], val]
        elif reg == 0x28:
            keys[ch] = val
        else:
            regs[(chip, reg)] = val
    out = [(1, 0, 0x28, v & 7) for v in keys.values()]
    # a frequency's high byte (A4-AE) waits for its low one
    order = lambda k: (k[1] >= 0xA0 and k[1] < 0xB0, k[0], k[1] & 3 if 0xA0 <= k[1] < 0xB0 else 0, not k[1] & 4, k[1])
    out += [(1, c, r, regs[(c, r)]) for c, r in sorted(regs, key=order)]
    out += [(1, 0, 0x28, v) for v in keys.values() if v & 0xF0]
    return [e[1:] for e in out] + [(2, 0, v) for w in psg.values() for v in w]


def write_vgm(path, first, events, length):
    b = bytearray()
    put = lambda c, r, v: b.extend((0x50, v) if c == 2 else (0x52 + c, r, v))
    for e in first:
        put(*e)
    loop_at, t = len(b), 0

    def wait(n):
        while n:
            step = min(n, 65535)
            if n == 735:
                b.append(0x62)
            else:
                b.extend((0x61, step & 255, step >> 8))
            n -= step
    for at, c, r, v in events:
        wait(at - t)
        t = at
        put(c, r, v)
    wait(length - t)
    b.append(0x66)
    h = bytearray(0x80)
    h[:4] = b"Vgm "
    for at, v in ((4, 0x80 + len(b) - 4), (8, 0x150), (0x0C, 3579545), (0x18, length), (0x1C, 0x80 + loop_at - 0x1C),
                  (0x20, length), (0x24, 60), (0x2C, 7670454), (0x34, 0x80 - 0x34)):
        struct.pack_into("<I", h, at, v)
    struct.pack_into("<HBB", h, 0x28, 9, 16, 0)  # Sega's PSG
    path.write_bytes(h + b)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", type=Path, default=ROOT / "res" / "music" / "mix")
    ap.add_argument("--solo", action="store_true", help="each channel by itself instead, to measure")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    for name, mixes in MIXES.items():
        raw, loop, end = read_vgm(ROOT / "res" / "music" / f"{name}.vgm")
        ev, length = channels(raw), end - loop
        assert length % (BARS * 735) == 0, f"{name}: {length} samples aren't {BARS} bars of whole frames"
        bar = length // BARS
        body = [e for e in ev if e[0] >= loop]
        if a.solo:
            mixes = [{c} for c in (LEAD, HARM, BASS, PAD, DRUMS, HATS)]
        for m, mix in enumerate(mixes):
            has = lambda e: e[4] is None or e[4] in mix
            for b in range(1 if a.solo else BARS):
                cut = loop + b * bar
                # as the second time round, when the loop has set what it leaves behind
                first = state_after([e for e in ev + [x for x in body if x[0] < cut] if has(e)])
                order = [e for e in body if e[0] >= cut and e[0] < end] + [e for e in body if e[0] < cut]
                events = [((e[0] - cut) % length, *e[1:4]) for e in order if has(e)]
                write_vgm(a.out / f"{name}{m}{b}.vgm", first, events, length)
        print(f"{name}: {len(mixes)} mixes, a bar is {bar // 735} frames")


if __name__ == "__main__":
    main()
