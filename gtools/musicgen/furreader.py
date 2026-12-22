"""Reads the song of a Furnace module (format 240 and up: INF2, SNG2, PATN blocks), enough to
re-arrange a hand-made one: the first subsong's orders and its patterns' notes, instruments and
volumes. Effects are read past and dropped (see papers/format.md in Furnace's source)."""

from __future__ import annotations

import re
import struct
import zlib
from pathlib import Path

from .furwriter import FurSong, RowCell


def _str(d: bytes, p: int):
    e = d.index(b"\0", p)
    return d[p:e].decode("latin1"), e + 1


def read_fur(path: Path) -> FurSong:
    d = Path(path).read_bytes()
    if not d.startswith(b"-Furnace module-"):
        d = zlib.decompress(d)
    # Song info: names, then the channel count.
    p = d.index(b"INF2") + 8
    name, p = _str(d, p)
    for _ in range(7):
        _, p = _str(d, p)
    p += 4 + 1 + 4  # tuning, automatic name, master volume
    channels, = struct.unpack_from("<H", d, p)
    # The first subsong.
    p = d.index(b"SNG2") + 8
    hz, = struct.unpack_from("<f", d, p)
    p += 4 + 2
    plen, olen = struct.unpack_from("<HH", d, p)
    p += 4
    hl_a, hl_b = d[p], d[p + 1]
    p += 2 + 4
    n_speeds = d[p]
    speeds = struct.unpack_from("<16H", d, p + 1)[:n_speeds]
    p += 1 + 32
    _, p = _str(d, p)
    _, p = _str(d, p)
    song = FurSong(name=name, hz=hz, speed=speeds[0], pattern_len=plen, highlight_a=hl_a, highlight_b=hl_b,
                   channels=channels)
    song.orders = [list(d[p + c * olen:p + (c + 1) * olen]) for c in range(channels)]
    for m in re.finditer(b"PATN", d):
        p = m.start() + 8
        sub, ch = d[p], d[p + 1]
        idx, = struct.unpack_from("<H", d, p + 2)
        _, p = _str(d, p + 4)
        if sub != 0 or ch >= channels:
            continue
        rows, r = {}, 0
        while r < plen:
            b = d[p]
            p += 1
            if b == 0xFF:
                break
            if b & 0x80:
                r += (b & 0x7F) + 2
                continue
            if b == 0:
                r += 1
                continue
            fx = (b >> 3) & 3
            if b & 0x20:
                fx = d[p]
                p += 1
            if b & 0x40:
                fx |= d[p] << 8
                p += 1
            cell = RowCell()
            if b & 1:
                cell.note = d[p]
                p += 1
                if cell.note == 183:  # raw frequency
                    p += 4
            if b & 2:
                cell.ins = d[p]
                p += 1
            if b & 4:
                cell.vol = d[p]
                p += 1
            p += bin(fx).count("1")  # effects and their values, a byte each
            if not cell.is_empty():
                rows[r] = cell
            r += 1
        song.patterns[(ch, idx)] = rows
    return song
