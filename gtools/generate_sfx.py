#!/usr/bin/env python3
"""RP6502_Sonar's sound effects as samples for XGM2: res/sfx/*.wav, res/samples.res, src/gen/sfx_table.h.

RP6502_Sonar plays them on two OPL2 channels: 15 as register streams (music/sfx.bin), and four live (its
sfx.c's live_tone(): cave echoes pitched by distance, chase clicks, bubbles, the low-air pip). This plays the
same registers through Nuked OPL2 Lite (opl2render/), one sample for each pitch and loudness the game asks for.
One gain for all keeps their balance. The table has how long each holds its channel, as there: until the note
is let go, not until it has died away.

    ../GenesisGammaForce/.venv/bin/python gtools/generate_sfx.py     (needs numpy)
"""
import re
import struct
import subprocess
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
RPS = ROOT.parent.parent / "rp6502" / "RP6502_Sonar"
RENDER_RATE, RATE, HALF = 44100, 13300, 6650
FLOOR, FADE = 0.012, 0.03  # cut the tail below this; fade it over so many seconds
MAX_SECONDS = 1.3


def live_tone(car_tl, mod_tl, fb, fnum, block, frames):
    """sfx.c's, on channel 7."""
    ch, m, c = 7, 0x11, 0x14
    regs = [(0xB0 + ch, 0), (0x20 + m, 1), (0x20 + c, 1), (0x40 + m, mod_tl), (0x40 + c, car_tl), (0x60 + m, 0xFA),
            (0x60 + c, 0xFA), (0x80 + m, 0xAA), (0x80 + c, 0xAA), (0xE0 + m, 0), (0xE0 + c, 0), (0xC0 + ch, fb << 1),
            (0xA0 + ch, fnum & 255), (0xB0 + ch, 0x20 | block << 2 | fnum >> 8)]
    b = b"".join(bytes([0x5A, r, v]) for r, v in regs)
    return b + b"\x61" + struct.pack("<H", 735 * frames) + bytes([0x5A, 0xB0 + ch, 0, 0x66])


def effects():
    """name -> (register stream, sample rate)"""
    blob = (RPS / "music" / "sfx.bin").read_bytes()
    ids = (RPS / "src" / "gen" / "sfx_ids.h").read_text()
    offs = [int(o) for o in re.findall(r"^\s+(\d+)u, /\*", ids, re.M)]
    names = re.findall(r"^#define SFX_(\w+)\s+\d+u$", ids, re.M)
    names = [n for n in names if n not in ("BLOB_SIZE", "COUNT")]
    assert len(names) == len(offs) == 15
    fx = {n.lower(): (blob[a:b], RATE) for n, a, b in zip(names, offs, offs[1:] + [len(blob)])}
    # Echoes: 12 distances, 5 loudnesses (walls hit at once). Under 200 Hz, so half the rate will do.
    for d, f in enumerate((480, 440, 405, 370, 340, 310, 285, 260, 240, 220, 200, 185)):
        for h in range(1, 6):
            fx[f"echo_{d}_{h}"] = (live_tone(14 if h == 5 else 28 - 3 * h, 28, 1, f, 3, 3), HALF)
    for r in range(8):
        fx[f"bubble_{r}"] = (live_tone(14, 30, 0, 300 + 42 * r, 4, 3), RATE)
    fx["click"] = (live_tone(8, 6, 5, 0x240, 5, 2), RATE)
    fx["air_pip"] = (live_tone(10, 32, 0, 0x280, 5, 3), RATE)
    return fx


def held(stream):
    """Frames until the stream ends."""
    p = n = 0
    while stream[p] != 0x66:
        if stream[p] == 0x61:
            n += stream[p + 1] | stream[p + 2] << 8
        p += 3
    return -(-n // 735)


def resample(x, rate):
    n = 255
    t = np.arange(n) - (n - 1) / 2
    cut = rate * 0.45
    h = np.sinc(2 * cut / RENDER_RATE * t) * np.blackman(n)
    x = np.convolve(x, h / h.sum(), mode="same")
    return np.interp(np.arange(int(len(x) * rate / RENDER_RATE)) * RENDER_RATE / rate, np.arange(len(x)), x)


def main():
    out, tmp = ROOT / "res" / "sfx", ROOT / "out" / "sfx_tmp"
    out.mkdir(exist_ok=True)
    tmp.mkdir(parents=True, exist_ok=True)
    exe = ROOT / "out" / "opl2render"
    src = ROOT / "gtools" / "opl2render"
    subprocess.run(["cc", "-O2", "-o", exe, src / "render.c", src / "opl2.c"], check=True)
    made = {}
    for name, (stream, rate) in effects().items():
        # render.c wants a VGM header's worth before the commands
        head = bytearray(b"Vgm " + bytes(0x7C))
        struct.pack_into("<I", head, 0x34, 0x80 - 0x34)
        (tmp / "in.vgm").write_bytes(bytes(head) + stream)
        subprocess.run([exe, tmp / "in.vgm", tmp / "out.wav", str(RENDER_RATE), str(MAX_SECONDS)], check=True,
                       stdout=subprocess.DEVNULL)
        with wave.open(str(tmp / "out.wav")) as w:
            x = np.frombuffer(w.readframes(w.getnframes()), "<i2") / 32768
        made[name] = (resample(x, rate), rate, held(stream))
    gain = 0.98 / max(np.abs(x).max() for x, _, _ in made.values())
    res = ["// Written by gtools/generate_sfx.py: RP6502_Sonar's effects as samples.\n"]
    rows, total = [], 0
    for name, (x, rate, frames) in made.items():
        x = x * gain
        loud = np.nonzero(np.abs(x) > FLOOR)[0]
        # XGM2 plays whole blocks of 256 samples
        end = loud[-1] + 1
        n = -(-end // 256) * 256
        x = np.pad(x[:n], (0, max(0, n - len(x))))
        fade = min(int(FADE * rate), n // 3)
        x[n - fade:] *= np.linspace(1, 0, fade)
        with wave.open(str(out / f"{name}.wav"), "wb") as w:
            w.setparams((1, 2, rate, 0, "NONE", ""))
            w.writeframes((np.round(x * 127).astype(np.int16) * 256).astype("<i2").tobytes())
        total += n
        res.append(f'WAV smp_{name} "sfx/{name}.wav" XGM2 {rate}\n')
        rows.append(f"    {{smp_{name}, sizeof(smp_{name}), {frames}, {int(rate == HALF)}}},\n")
        if not name.startswith(("echo", "bubble")):
            print(f"  {name:12} {n / rate:5.2f} s  peak {np.abs(x).max():.2f}  holds {frames} frames")
    (ROOT / "res" / "samples.res").write_text("".join(res))
    (ROOT / "src" / "gen" / "sfx_table.h").write_text(
        "/* Generated by gtools/generate_sfx.py: do not edit. Included by sfx.c only. RPS's 15 effects by id,\n"
        " * then the live ones. */\n#define SFX_ECHO 15 /* + distance * 5 + loudness */\n#define SFX_BUBBLE 75\n"
        "#define SFX_CLICK 83\n#define SFX_AIR_PIP 84\n\nstatic const sample_t samples[] = {\n" + "".join(rows) + "};\n")
    print(f"{len(made)} samples, {total // 1024} KB")


if __name__ == "__main__":
    main()
