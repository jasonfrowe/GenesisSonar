#!/usr/bin/env python3
"""The music's mixes join on the beat: python3 tests/music.py  (needs numpy; out/music/*.wav to listen to)

Records the ROM in MAME while the sub goes down and up again, and checks that the hats, which every mix has,
keep their time across each change, that the mixes sound as they should, and that sound effects play.
"""
import os
import subprocess
import sys
import wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "out" / ("music_pal" if os.environ.get("SYS") else "music")
PAL = os.environ.get("SYS") == "megadriv"  # SYS=megadriv: on a PAL console, 50 frames a second
FPS = 49.701460 if PAL else 59.922751
BEAT = 18.75 * (FPS / 59.922751 if PAL else 1)  # frames from hat to hat, at most


def record(name, lines, end):
    OUT.mkdir(parents=True, exist_ok=True)
    script, wav = OUT / f"{name}.txt", OUT / f"{name}.wav"
    lines = lines + [(f, "peek {music_track} 2") for f in range(171, end, 2)] + [(end, "exit")]
    script.write_text("".join(f"{f} {c}\n" for f, c in sorted(lines, key=lambda l: l[0])))
    env = dict(os.environ, MAME_ARGS=f"-sound sdl -samplerate 44100 -wavwrite {wav}")
    subprocess.run([ROOT / "tools" / "play.sh", script, OUT / name], check=True, stdout=subprocess.DEVNULL, env=env)
    with wave.open(str(wav)) as w:
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, w.getnchannels()).mean(1) / 32768
        rate = w.getframerate()
    tracks, last = [], None
    for l in (OUT / name / "play.txt").read_text().splitlines():
        p = l.split()
        if len(p) != 4:
            continue  # another peek
        f, _, a, b = p
        if (a, b) != last:
            tracks.append((int(f), int(a + b, 16)))
            last = a, b
    return x, rate, tracks


def band(x, rate, lo, hi):
    X = np.fft.rfft(x, 1 << int(np.ceil(np.log2(len(x)))))
    f = np.fft.rfftfreq(1 << int(np.ceil(np.log2(len(x)))), 1 / rate)
    X[(f < lo) | (f > hi)] = 0
    return np.fft.irfft(X)[:len(x)]


def onsets(x, rate):
    """Times, in frames, at which the hats strike."""
    hop = rate // 1000
    h = band(x, rate, 9000, 16000)
    e = np.sqrt((h[:len(h) // hop * hop].reshape(-1, hop) ** 2).mean(1))
    e = np.convolve(e, np.ones(4) / 4, "same")
    up = e[6:] - e[:-6]
    out = []
    for i in np.nonzero(up > 0.5 * np.sort(up)[-len(up) // 400:].mean())[0]:
        if not out or i - out[-1] > 60:
            out.append(i)
    return np.array(out) / 1000 * FPS


def rms(x):
    return 20 * np.log10(np.std(x) + 1e-9)


def dive():
    # screens of column A, rows 0, 4, 8, 4, 0: mixes 0, 1, 2, 1, 0
    lines = [(30, "poke {test_dive} 01")]
    for f, scr in ((520, 40), (1100, 80), (1700, 40), (2300, 0)):
        lines.append((f, f"poke {{test_goto}} {scr + 1:02x}"))
    x, rate, tracks = record("dive", lines, 2900)
    on = onsets(x[int(200 / FPS * rate):], rate) + 200
    print("dive: tracks", tracks)
    # The hats fall 18.75 music frames apart. Each stretch between changes gets its own phase, all of them one
    # beat, as the recording's clock is a little off the frames', and the hunter's far pings have some hiss too.
    # A change that came early or late shows as a jump from one stretch's phase to the next's. On PAL a video frame
    # is 1.2 of the music's, so a change can only be right to about a frame.
    parts = [on[(on > a + 2) & (on < b)] for (a, _), (b, _) in zip(tracks, tracks[1:] + [(2890, 0)])]
    off = lambda s, b, p: (s - p + b / 2) % b - b / 2

    def phase(s, b):
        err = np.abs(off(s[None, :], b, np.arange(0, b, 0.1)[:, None]))
        n = (err < 1).sum(1)
        return n.max(), 0.1 * np.flatnonzero(n == n.max())[np.argmin(np.minimum(err, 1).sum(1)[n == n.max()])]

    beat = max(np.arange(BEAT * 0.997, BEAT * 1.012, 0.005), key=lambda b: sum(phase(s, b)[0] for s in parts))
    fits = [phase(s, beat) for s in parts]
    held = sum((np.abs(off(s, beat, p)) < 1.5).sum() for s, (_, p) in zip(parts, fits)) / sum(map(len, parts))
    jumps = [round(float(off(q, beat, p)), 1) for (_, p), (_, q) in zip(fits, fits[1:])]
    print(f"  {len(on)} strikes, {held:.0%} of them on a beat of {beat / FPS * 1000:.1f} ms; jumps at the changes: {jumps} frames")
    lev = []
    for (a, t), (b, _) in zip(tracks, tracks[1:] + [(2890, 0)]):
        s = x[int((a + 20) / FPS * rate):int((b - 5) / FPS * rate)]
        lev.append((t, round(rms(band(s, rate, 30, 180)), 1), round(rms(band(s, rate, 250, 3000)), 1)))
    print("  track, low dB, middle dB:", lev)
    assert len(tracks) == 5, "a mix is missing"
    assert held > 0.85, "no steady beat"
    # one reading is good to about a frame (a masked strike moves it); a change 5 frames early reads 4 in each
    assert np.mean(np.abs(jumps)) < 1.5 and max(map(abs, jumps)) < 2.5, "a change broke the beat"
    assert lev[2][2] > lev[1][2] > lev[0][2] and abs(lev[4][2] - lev[0][2]) < 2, "the mixes sound wrong"


def hunt():
    """Its music starts at once when the hunter sees the sub, and stops when it has it."""
    lines = [(30, "poke {test_dive} 01"), (300, "poke {g_son} 00 00 3c 00 00 00 5c 00 00 00 00 00"),
             (300, "poke {g_hun} 01 78 0b ff 00"), (301, "press P1 Left"), (314, "release P1 Left")]
    x, rate, tracks = record("hunt", lines, 560)
    print("hunt: tracks", tracks)
    seen = [t for _, t in tracks]
    at = next(f for f, t in tracks if t >= 13)
    end = next(f for f, t in tracks if t == 0xFFFF)
    quiet = rms(x[int((end + 85) / FPS * rate):int((end + 140) / FPS * rate)])
    print(f"  starts {at - 300} frames after they meet, stops at {end}; then {quiet:.0f} dB")
    assert at - 300 < 25 and all(t in range(13, 25) or t in (1, 0xFFFF) for t in seen), "the wrong music"
    assert quiet < -55, "it goes on after the end"


def effects():
    lines = [(30, "poke {test_dive} 01"), (300, "tap P1 B"), (380, "peek {sfx_count} 4")]
    x, rate, _ = record("ping", lines, 420)
    p = band(x, rate, 1200, 1450)
    before, after = rms(p[int(240 / FPS * rate):int(298 / FPS * rate)]), rms(p[int(302 / FPS * rate):int(312 / FPS * rate)])
    print(f"ping: at 1320 Hz, {before:.0f} dB before and {after:.0f} dB after; loudest sample {np.abs(x).max():.2f}")
    x = x[int(170 / FPS * rate):]
    k = int(np.argmax(np.abs(band(x, rate, 1200, 1450)) > 0.008))
    ratio = rms(band(x, rate, 900, 3000)[k:k + rate // 10]) - rms(x[:k - rate // 10])
    print(f"  {ratio:.1f} dB over the music (RP6502_Sonar's is 18.5)")
    assert after > before + 15, "no ping"


if __name__ == "__main__":
    with ThreadPoolExecutor(3) as ex:
        jobs = [ex.submit(dive), ex.submit(hunt), ex.submit(effects)]
    bad = 0
    for j in jobs:
        try:
            j.result()
        except AssertionError as e:
            print("FAIL", e)
            bad = 1
    print("FAILED" if bad else "ok")
    sys.exit(bad)
