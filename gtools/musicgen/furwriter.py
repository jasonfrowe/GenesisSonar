"""Writes Furnace (.fur) modules for the Sega Genesis: YM2612 (6 FM) + SN76489 (3 square + noise).

Targets Furnace format version 228 (Furnace 0.6.8.1, /Applications/Furnace.app), as
MegaGammaForce's OPL2 writer does; the module layout follows Furnace's papers/format.md,
the instrument blocks papers/newIns.md. Files are written uncompressed, which Furnace accepts.

Channels: 0-5 FM1-FM6, 6-8 PSG squares 1-3, 9 PSG noise. Instruments are genbank patches:
FmPatch -> FM (OPN) instrument, NoisePatch -> SN76489 instrument with a volume envelope and a
noise-mode macro (white noise, preset rate).
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

from .genbank import FmOp, FmPatch, NoisePatch

FORMAT_VERSION = 228
SYSTEMS = [(0x83, 6), (0x03, 4)]  # (Furnace file id, channels): YM2612, TI SN76489 (Sega PSG by default)
CHANNEL_COUNT = sum(n for _, n in SYSTEMS)
INS_STD, INS_FM = 0, 1
MAX_CHIPS = 32

FurInstrument = object  # FmPatch | NoisePatch (name kept for compose.py's imports)


@dataclass
class RowCell:
    note: Optional[int] = None  # 0=C-(-5) .. 179=B-9, 180=off, 181=release
    ins: Optional[int] = None
    vol: Optional[int] = None

    def is_empty(self) -> bool:
        return self.note is None and self.ins is None and self.vol is None


NOTE_OFF = 180
NOTE_RELEASE = 181


def note_value(octave: int, semitone: int) -> int:
    """semitone: 0=C, 1=C#, ... 11=B. octave: Furnace octave numbering."""
    return (octave + 5) * 12 + semitone


@dataclass
class FurSong:
    name: str
    author: str = "GenesisSonar"
    category: str = "GenesisSonar"
    system_name: str = "Sega Genesis/Mega Drive"
    hz: float = 60.0
    speed: int = 6
    speeds: List[int] = field(default_factory=list)  # a groove: ticks of each row in turn, at most 16
    pattern_len: int = 64
    highlight_a: int = 4
    highlight_b: int = 16
    channels: int = CHANNEL_COUNT
    instruments: List[object] = field(default_factory=list)
    channel_names: List[str] = field(default_factory=list)
    orders: List[List[int]] = field(default_factory=list)  # orders[channel] -> pattern indices
    patterns: Dict[Tuple[int, int], Dict[int, RowCell]] = field(default_factory=dict)
    comment: str = ""


class Buf:
    def __init__(self) -> None:
        self.data = bytearray()

    def tell(self) -> int:
        return len(self.data)

    def u8(self, v: int) -> None:
        self.data += struct.pack("<B", v & 0xFF)

    def u16(self, v: int) -> None:
        self.data += struct.pack("<H", v & 0xFFFF)

    def i32(self, v: int) -> None:
        self.data += struct.pack("<i", v)

    def u32(self, v: int) -> None:
        self.data += struct.pack("<I", v & 0xFFFFFFFF)

    def f32(self, v: float) -> None:
        self.data += struct.pack("<f", v)

    def raw(self, b: bytes) -> None:
        self.data += b

    def cstr(self, s: str) -> None:
        self.data += s.encode("utf-8") + b"\x00"

    def pad(self, n: int) -> None:
        self.data += bytes(n)

    def patch_u32(self, pos: int, v: int) -> None:
        struct.pack_into("<I", self.data, pos, v & 0xFFFFFFFF)

    def patch_i32(self, pos: int, v: int) -> None:
        struct.pack_into("<i", self.data, pos, v)


# ---------------------------------------------------------------------------
# instruments (INS2)

def _feature(out: Buf, code: bytes, payload: bytes) -> None:
    out.raw(code)
    out.u16(len(payload))
    out.raw(payload)


def _fm_feature(p: FmPatch, version: int) -> bytes:
    """The FM feature, packed as DivInstrument::writeFeatureFM does."""
    fm = bytearray()
    fm.append(sum(16 << i for i, op in enumerate(p.ops) if op.enable) | 4)
    fm.append(((p.alg & 7) << 4) | (p.fb & 7))
    fm.append(((p.ams & 3) << 3) | (p.fms & 7))
    fm.append(32)  # 4-op
    if version >= 224:
        fm.append(0)  # block
    for op in p.ops:
        fm += bytes([
            ((op.ksr & 1) << 7) | ((op.dt & 7) << 4) | (op.mult & 15),
            ((op.sus & 1) << 7) | (op.tl & 127),
            ((op.rs & 3) << 6) | ((op.vib & 1) << 5) | (op.ar & 31),
            ((op.am & 1) << 7) | ((op.ksl & 3) << 5) | (op.dr & 31),
            ((op.egt & 1) << 7) | ((op.kvs & 3) << 5) | (op.d2r & 31),
            ((op.sl & 15) << 4) | (op.rr & 15),
            ((op.dvb & 15) << 4) | (op.ssg & 15),
            ((op.dam & 7) << 5) | ((op.dt2 & 3) << 3) | (op.ws & 7),
        ])
    return bytes(fm)


def _macro_feature(macros: List[Tuple[int, List[int], int]]) -> bytes:
    """MA feature, as DivInstrument::writeFeatureMA/writeMacro."""
    out = Buf()
    out.u16(8)  # macro header length
    for code, vals, loop in macros:
        lo, hi = min(vals), max(vals)
        if lo >= 0 and hi <= 255:
            ws, fmt = 0, "B"
        elif lo >= -128 and hi <= 127:
            ws, fmt = 64, "b"
        elif lo >= -32768 and hi <= 32767:
            ws, fmt = 128, "h"
        else:
            ws, fmt = 192, "i"
        out.raw(bytes([code, len(vals), loop & 255, 255, 0, ws | 1, 0, 1]))  # rel none, normal, open, speed 1
        out.raw(struct.pack(f"<{len(vals)}{fmt}", *vals))
    out.u8(255)
    return bytes(out.data)


def _instrument_block(ins) -> bytes:
    out = Buf()
    out.raw(b"INS2")
    size_pos = out.tell()
    out.u32(0)
    start = out.tell()
    if isinstance(ins, FmPatch):
        # Furnace reads a module's instruments by the module's version, not their own: writing an older
        # .fui's (as GenesisGammaForce's copy of this file does) shifts every operator by a byte.
        version = FORMAT_VERSION
        out.u16(version)
        out.u16(INS_FM)
        _feature(out, b"NA", ins.name.encode("utf-8") + b"\0")
        _feature(out, b"FM", _fm_feature(ins, version))
        if ins.macros:
            _feature(out, b"MA", _macro_feature(ins.macros))
        for code, body in ins.extra:
            _feature(out, code, body)
    elif isinstance(ins, NoisePatch):
        out.u16(FORMAT_VERSION)
        out.u16(INS_STD)
        _feature(out, b"NA", ins.name.encode("utf-8") + b"\0")
        # vol envelope (0-15); duty (noise mode) 1 = white noise, preset rate
        _feature(out, b"MA", _macro_feature([(0, ins.env, 255), (2, [1], 255)]))
    else:
        raise TypeError(f"not an instrument: {ins!r}")
    out.raw(b"EN")
    out.patch_u32(size_pos, out.tell() - start)
    return bytes(out.data)


# ---------------------------------------------------------------------------
# patterns (PATN)

def _encode_rows(rows: Dict[int, RowCell], pattern_len: int) -> bytes:
    out = Buf()
    row = 0
    while row < pattern_len:
        cell = rows.get(row)
        if cell is None or cell.is_empty():
            end = row
            while end < pattern_len and (rows.get(end) is None or rows[end].is_empty()):
                end += 1
            left = end - row
            while left > 0:
                if left == 1:
                    out.u8(0x00)
                    left -= 1
                else:
                    chunk = min(left, 129)
                    out.u8(0x80 | (chunk - 2))
                    left -= chunk
            row = end
            continue
        mask = (1 if cell.note is not None else 0) | (2 if cell.ins is not None else 0) | \
               (4 if cell.vol is not None else 0)
        out.u8(mask)
        for v in (cell.note, cell.ins, cell.vol):
            if v is not None:
                out.u8(v)
        row += 1
    out.u8(0xFF)
    return bytes(out.data)


def _pattern_block(channel: int, index: int, rows: Dict[int, RowCell], pattern_len: int) -> bytes:
    out = Buf()
    out.raw(b"PATN")
    size_pos = out.tell()
    out.u32(0)
    start = out.tell()
    out.u8(0)  # subsong
    out.u8(channel)
    out.u16(index)
    out.cstr("")
    out.raw(_encode_rows(rows, pattern_len))
    out.patch_u32(size_pos, out.tell() - start)
    return bytes(out.data)


# ---------------------------------------------------------------------------
# module

def build_fur_bytes(song: FurSong) -> bytes:
    if len(song.orders) != song.channels or any(len(o) != len(song.orders[0]) for o in song.orders):
        raise ValueError("orders needs one equal-length list per channel")
    if not 0 < len(song.orders[0]) <= 256:
        raise ValueError("1-256 orders")
    if len(song.instruments) > 256:
        raise ValueError("too many instruments")
    orders_len, ins_len = len(song.orders[0]), len(song.instruments)
    pat_keys: List[Tuple[int, int]] = []
    for ch in range(song.channels):
        for p in song.orders[ch]:
            if (ch, p) not in pat_keys:
                pat_keys.append((ch, p))

    out = Buf()
    out.raw(b"-Furnace module-")
    out.u16(FORMAT_VERSION)
    out.pad(2)
    info_ptr_pos = out.tell()
    out.i32(0)
    out.pad(8)
    out.patch_i32(info_ptr_pos, out.tell())

    out.raw(b"INFO")
    info_size_pos = out.tell()
    out.u32(0)
    info_start = out.tell()
    out.u8(0)  # time base
    out.u8(song.speed)
    out.u8(song.speed)
    out.u8(1)  # arpeggio speed
    out.f32(song.hz)
    out.u16(song.pattern_len)
    out.u16(orders_len)
    out.u8(song.highlight_a)
    out.u8(song.highlight_b)
    out.u16(ins_len)
    out.u16(0)  # wavetables
    out.u16(0)  # samples
    out.i32(len(pat_keys))
    for sys_id, _ in SYSTEMS:
        out.u8(sys_id)
    out.pad(MAX_CHIPS - len(SYSTEMS))
    out.pad(MAX_CHIPS)  # chip volumes (legacy)
    out.pad(MAX_CHIPS)  # chip panning (legacy)
    out.pad(MAX_CHIPS * 4)  # chip flag pointers: 0 = defaults (NTSC Genesis clocks, Sega PSG)
    out.cstr(song.name)
    out.cstr(song.author)
    out.f32(440.0)
    out.pad(20)  # compat flags
    ins_ptr_pos = out.tell()
    out.pad(ins_len * 4)
    pat_ptr_pos = out.tell()
    out.pad(len(pat_keys) * 4)
    for ch in range(song.channels):
        for p in song.orders[ch]:
            out.u8(p)
    for _ in range(song.channels):
        out.u8(1)  # effect columns
    for _ in range(song.channels):
        out.u8(1)  # shown
    for _ in range(song.channels):
        out.u8(0)  # collapsed
    names = song.channel_names + [""] * (song.channels - len(song.channel_names))
    for n in names:
        out.cstr(n)
    for _ in range(song.channels):
        out.cstr("")  # short names
    out.cstr(song.comment)
    out.f32(1.0)  # master volume
    out.pad(28)  # extended compat flags
    out.u16(1)  # virtual tempo
    out.u16(1)
    out.cstr("")  # subsong name
    out.cstr("")  # subsong comment
    out.u8(0)  # additional subsongs
    out.pad(3)
    out.cstr(song.system_name)
    out.cstr(song.category)
    for _ in range(4):
        out.cstr("")
    for _ in SYSTEMS:  # chip volume, panning, front/rear
        out.f32(1.0)
        out.f32(0.0)
        out.f32(0.0)
    out.i32(0)  # patchbay connections
    out.u8(1)  # automatic patchbay
    out.pad(8)  # compat flags
    speeds = song.speeds or [song.speed]
    out.u8(len(speeds))  # speed pattern length
    for i in range(16):
        out.u8(speeds[i % len(speeds)])
    out.u8(0)  # grooves
    adir_ptr_pos = out.tell()
    out.pad(12)
    out.patch_u32(info_size_pos, out.tell() - info_start)

    for i in range(3):  # empty asset directories (read unconditionally from 156)
        off = out.tell()
        out.raw(b"ADIR")
        out.u32(4)
        out.i32(0)
        out.patch_i32(adir_ptr_pos + 4 * i, off)

    for i, ins in enumerate(song.instruments):
        out.patch_i32(ins_ptr_pos + 4 * i, out.tell())
        out.raw(_instrument_block(ins))
    for i, (ch, p) in enumerate(pat_keys):
        out.patch_i32(pat_ptr_pos + 4 * i, out.tell())
        out.raw(_pattern_block(ch, p, song.patterns.get((ch, p), {}), song.pattern_len))
    return bytes(out.data)


def write_fur(path: str, song: FurSong) -> None:
    with open(path, "wb") as f:
        f.write(build_fur_bytes(song))
