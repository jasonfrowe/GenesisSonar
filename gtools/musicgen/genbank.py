"""The Genesis instrument bank: General MIDI program numbers -> YM2612 (OPN) patches from
Furnace's instrument library, and the PSG noise kit.

The composer (compose.py, silvergun.py, arcade.py) names instruments by RPTracker's bank
index: 0-127 are GM programs, 128-168 are "variant 2" of GM 0-40, 169-255 are drums. This
module maps every index to a patch file in `fui/` (copied from Furnace's `instruments/OPN`,
GPL-2.0-or-later; see fui/README.md), or, for cymbals and hats, to a PSG noise instrument.

Both .fui formats are read: the old "-Furnace instr.-"/INST one (most of the library) and
the new FINS one. Only the FM parameters are kept; they are written back out by
furwriter.py in the new layout.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field, replace
from pathlib import Path
from typing import Dict, List, Optional, Tuple

FUI_DIR = Path(__file__).resolve().parent / "fui"

# Furnace instrument types (new format numbering, papers/newIns.md).
INS_STD = 0  # SN76489
INS_FM = 1  # OPN
INS_OPM = 33  # OPM: same parameters, read and used as OPN

# FM operator array order is Furnace's internal 1/3/2/4. Carrier operators per algorithm,
# as indices into that array.
CARRIERS = {0: (3,), 1: (3,), 2: (3,), 3: (3,), 4: (2, 3), 5: (1, 2, 3), 6: (1, 2, 3), 7: (0, 1, 2, 3)}
# Every patch is shifted so its loudest carrier has this total level (0 = loudest).
CARRIER_TL = 4


@dataclass
class FmOp:
    am: int = 0
    ar: int = 31
    dr: int = 0
    mult: int = 1
    rr: int = 15
    sl: int = 0
    tl: int = 0
    dt2: int = 0
    rs: int = 0
    dt: int = 3
    d2r: int = 0
    ssg: int = 0
    dam: int = 0
    dvb: int = 0
    egt: int = 0
    ksl: int = 0
    sus: int = 0
    vib: int = 0
    ws: int = 0
    ksr: int = 0
    enable: bool = True
    kvs: int = 2


@dataclass
class FmPatch:
    name: str
    alg: int
    fb: int
    fms: int
    ams: int
    ops: List[FmOp]
    source: str = ""  # path under fui/
    # New-format (FINS) files: their version, and every feature but NA/FM/EN, kept verbatim
    # and written back at that version (features are read per instrument version).
    fins_version: Optional[int] = None
    extra: List[Tuple[bytes, bytes]] = field(default_factory=list)
    # Old-format files: their standard macros as (code, values, loop), loop 255 = none.
    # Codes: 0 vol, 1 arp, 2 duty, 3 wave, 4 pitch, 5-7 ex1-3. Kicks and snares are arp sweeps.
    macros: List[Tuple[int, List[int], int]] = field(default_factory=list)

    def normalized(self) -> "FmPatch":
        carriers = CARRIERS[self.alg & 7]
        shift = CARRIER_TL - min(self.ops[i].tl for i in carriers)
        ops = [replace(op, tl=max(0, min(127, op.tl + shift))) if i in carriers else op
               for i, op in enumerate(self.ops)]
        return replace(self, ops=ops)


@dataclass
class NoisePatch:
    """A PSG noise-channel instrument: a volume envelope (0-15 per tick), white noise at
    one of the three preset rates, chosen by the note (D = highest, C# = mid, C = low)."""
    name: str
    env: List[int]
    note_semitone: int = 2  # D
    source: str = "PSG"


Patch = object  # FmPatch | NoisePatch


# ---------------------------------------------------------------------------
# .fui reading

def _cstr(data: bytes, pos: int) -> Tuple[str, int]:
    end = data.index(b"\0", pos)
    return data[pos:end].decode("utf-8", "replace"), end + 1


def _read_old(data: bytes, ptr: int) -> Tuple[int, FmPatch]:
    """INST block (oldIns.md); mirrors DivInstrument::readInsDataOld."""
    assert data[ptr:ptr + 4] == b"INST", "no INST block"
    pos = ptr + 8
    version, ins_type = struct.unpack_from("<hB", data, pos)
    pos += 4
    name, pos = _cstr(data, pos)
    alg, fb, fms, ams = data[pos:pos + 4]
    pos += 8
    ops = []
    for _ in range(4):
        b = data[pos:pos + 32]
        pos += 32
        ops.append(FmOp(am=b[0], ar=b[1], dr=b[2], mult=b[3], rr=b[4], sl=b[5], tl=b[6], dt2=b[7], rs=b[8],
                        dt=b[9], d2r=b[10], ssg=b[11] & 15, dam=b[12], dvb=b[13], egt=b[14], ksl=b[15],
                        sus=b[16], vib=b[17], ws=b[18], ksr=b[19],
                        enable=bool(b[20]) if version >= 114 else True, kvs=b[21] if version >= 115 else 2))
    # Game Boy (4), C64 (24) and Amiga (16) data, then the standard macros.
    pos += 4 + 24 + 16
    lens = struct.unpack_from("<8i", data, pos)
    loops = struct.unpack_from("<8i", data, pos + 32)
    arp_fixed = data[pos + 64]
    pos += 68
    macros = []
    for code, (n, loop) in enumerate(zip(lens, loops)):
        vals = list(struct.unpack_from(f"<{n}i", data, pos))
        pos += 4 * n
        if n:
            if code == 1 and arp_fixed and version < 112:
                raise ValueError("fixed-mode arp macro (pre-112) is not converted")
            macros.append((code, vals, 255 if loop < 0 else loop))
    return ins_type, FmPatch(name, alg, fb, fms, ams, ops, macros=macros)


def _read_new(data: bytes) -> Tuple[int, FmPatch]:
    """FINS file (newIns.md): the NA and FM features."""
    version, ins_type = struct.unpack_from("<HH", data, 4)
    pos, name, fm, extra = 8, "", None, []
    while pos + 4 <= len(data):
        code, length = data[pos:pos + 2], struct.unpack_from("<H", data, pos + 2)[0]
        body = data[pos + 4:pos + 4 + length]
        pos += 4 + length
        if code == b"EN":
            break
        if code == b"NA":
            name = body.split(b"\0")[0].decode("utf-8", "replace")
        elif code != b"FM":
            extra.append((code, body))
        else:
            flags = body[0]
            count = flags & 15
            alg, fb = (body[1] >> 4) & 7, body[1] & 7
            ams, fms = (body[2] >> 3) & 3, body[2] & 7
            ops = []
            for i in range(count):
                b = body[5 + 8 * i:13 + 8 * i] if version >= 224 else body[4 + 8 * i:12 + 8 * i]
                ops.append(FmOp(ksr=b[0] >> 7, dt=(b[0] >> 4) & 7, mult=b[0] & 15, sus=b[1] >> 7, tl=b[1] & 127,
                                rs=b[2] >> 6, vib=(b[2] >> 5) & 1, ar=b[2] & 31, am=b[3] >> 7,
                                ksl=(b[3] >> 5) & 3, dr=b[3] & 31, egt=b[4] >> 7, kvs=(b[4] >> 5) & 3,
                                d2r=b[4] & 31, sl=b[5] >> 4, rr=b[5] & 15, dvb=b[6] >> 4, ssg=b[6] & 15,
                                dam=b[7] >> 5, dt2=(b[7] >> 3) & 3, ws=b[7] & 7,
                                enable=bool(flags & (16 << i))))  # writeFeatureFM: bit 4+i = op[i]
            while len(ops) < 4:
                ops.append(FmOp(enable=False))
            fm = FmPatch(name, alg, fb, fms, ams, ops)
    if fm is None:
        raise ValueError("no FM feature")
    fm.name, fm.fins_version, fm.extra = name, version, extra
    return ins_type, fm


def read_fui(path: Path) -> FmPatch:
    data = path.read_bytes()
    if data.startswith(b"-Furnace instr.-"):
        version = struct.unpack_from("<H", data, 16)[0]
        ptr = struct.unpack_from("<I", data, 20)[0]
        ins_type, patch = _read_old(data, ptr)
    elif data.startswith(b"FINS"):
        ins_type, patch = _read_new(data)
    else:
        raise ValueError(f"{path}: not a Furnace instrument")
    if ins_type not in (INS_FM, INS_OPM):
        raise ValueError(f"{path}: instrument type {ins_type} is not FM")
    patch.source = str(path.relative_to(FUI_DIR))
    patch.name = patch.name or path.stem
    if ins_type == INS_OPM:  # OPM's DT2 and fixed waveforms do not exist on the YM2612
        patch.ops = [replace(op, dt2=0, ws=0) for op in patch.ops]
    return patch


# ---------------------------------------------------------------------------
# the map

# GM program -> fui/ path. Programs not listed take their GM family's first entry
# (FAMILY below); 128-168 ("variant 2" of 0-40) take the family's second.
GM: Dict[int, str] = {
    0: "keys/Piano.fui", 1: "keys/PianoMD.fui", 2: "keys/Digital Piano 1.fui", 3: "keys/fmpiano.fui",
    4: "keys/Acoustic E-Piano.fui", 5: "keys/YM2151_E-PIANO.fui", 6: "keys/Digital Clav 1.fui",
    7: "keys/Digital Clav 1.fui",
    8: "percussion/bell_00_glockenspiel.fui", 9: "percussion/bell_01_glockenspiel_echoing.fui",
    10: "percussion/Music_Box.fui", 11: "percussion/BellMD.fui", 12: "percussion/Marimba.fui",
    13: "percussion/Kalimba.fui", 14: "percussion/dx7tubularbell_opn.fui", 15: "percussion/octave_8_bell.fui",
    16: "keys/Organ 3.fui", 17: "keys/Organ 4.fui", 18: "keys/ElisOrgan.fui", 19: "keys/Circus Organ.fui",
    20: "wind/Harmonica 2.fui", 21: "wind/Harmonica 2.fui", 22: "wind/Harmonica 2.fui", 23: "wind/Harmonica 2.fui",
    24: "guitar/ElectricGuitar.fui", 25: "guitar/ElectricGuitar.fui", 26: "guitar/Funk Guitar.fui",
    27: "guitar/ElectricGuitar.fui", 28: "guitar/Funk Guitar.fui", 29: "guitar/Hard Guitar.fui",
    30: "guitar/distguitar_00.fui", 31: "guitar/powerchord.fui",
    32: "bass/A.Bass1.fui", 33: "bass/Finger Bass.fui", 34: "bass/PickBass.fui", 35: "bass/E.Bass5.fui",
    36: "bass/Slap Bass.fui", 37: "bass/Slap Bass 2.fui", 38: "bass/fm_bass1.fui", 39: "bass/Digi.Bass1.fui",
    40: "strings/Violin.fui", 41: "strings/ViolinMD.fui", 42: "strings/Slow Strings.fui", 43: "bass/A.Bass2b.fui",
    44: "strings/strings_00.fui", 45: "bass/bass_picked_01_snappy.fui", 46: "percussion/Kalimba.fui",
    47: "percussion/Timpani (OPN).fui",
    48: "strings/String.fui", 49: "strings/Slow Strings.fui", 50: "strings/strings_00.fui", 51: "strings/5thsPad.fui",
    52: "synth/Kirby SNES Synth Pad.fui", 53: "synth/Reverby_Live_Chords.fui", 54: "synth/Kirby SNES Synth Pad.fui",
    55: "horn/SynthBrass.fui",
    56: "horn/Trumpet 1.fui", 57: "horn/brass_01_bassish.fui", 58: "horn/Tuba.fui", 59: "horn/Trumpet 2.fui",
    60: "horn/brass_02_boring.fui", 61: "horn/Brass Lead 2.fui", 62: "horn/SynthBrass.fui",
    63: "horn/brass_03_boring2.fui",
    64: "wind/Sax 1.fui", 65: "wind/Sax 1.fui", 66: "wind/FM_4OP_-_Tenor_Sax.fui", 67: "wind/Sax 2 (Bari).fui",
    68: "wind/woodwind_00.fui", 69: "wind/bassoon_clarinet.fui", 70: "wind/bassoon.fui", 71: "wind/Clarinet.fui",
    72: "wind/fm_pipeflute.fui", 73: "wind/fm_pipeflute.fui", 74: "wind/fm_pipeflute.fui", 75: "wind/fm_pipeflute.fui",
    76: "wind/BottleBlow.fui", 77: "wind/BottleBlow.fui", 78: "wind/fm_pipeflute.fui", 79: "wind/fm_pipeflute.fui",
    80: "synth/Square.fui", 81: "synth/Saw Lead.fui", 82: "synth/Octave_Square.fui", 83: "synth/Octave_Square2.fui",
    84: "synth/Metallic FM Lead.fui", 85: "synth/pateta.fui", 86: "synth/fm_noname2.fui", 87: "synth/growl.fui",
    88: "synth/Kirby SNES Synth Pad.fui", 89: "strings/5thsPad.fui", 90: "synth/Reverby_Live_Chords.fui",
    91: "synth/Kirby SNES Synth Pad.fui", 92: "strings/Slow Strings.fui", 93: "synth/Cricket Chorus.fui",
    94: "synth/fm_noname3.fui", 95: "synth/fm_noname4.fui",
}

# Second choices, for RPTracker's "variant 2" programs (128 + GM).
VARIANT: Dict[int, str] = {
    0: "keys/Digital Piano 2.fui", 2: "keys/Digital Piano 2.fui", 4: "keys/Digital Piano 3.fui",
    6: "keys/YM2151_E-PIANO.fui", 7: "keys/Digital Clav 1.fui",
    16: "keys/Organ 4.fui", 18: "keys/Organ 4.fui",
    28: "guitar/ElectricGuitar.fui", 29: "guitar/distortion2.fui", 30: "guitar/YM2151_DistGuitar.fui",
    32: "bass/A.Bass2a.fui", 33: "bass/FingerBass.fui", 34: "bass/PickMD.fui", 35: "bass/E.Bass6.fui",
    36: "bass/Slap Bass 3.fui", 37: "bass/Slap Bass 4.fui", 38: "bass/fm_bass2.fui", 39: "bass/House Bass.fui",
    40: "strings/ViolinMD.fui",
}

# Drums on the FM drum channel (kick, snare, toms, percussion), by RPTracker index.
FM_DRUMS: Dict[int, str] = {
    253: "drums/kick_00_classic.fui", 169: "drums/kick_06_fat.fui", 170: "drums/kick_01_power.fui",
    211: "drums/kick_02_power2.fui",
    254: "drums/snare_00_simple.fui", 172: "drums/snare_01_curvy.fui", 174: "drums/powersnare.fui",
    213: "drums/snare_03_weak2.fui", 215: "drums/Compressed FM Snare Drum.fui",
    171: "drums/snare_02_weak.fui", 212: "drums/snare_02_weak.fui",
    173: "drums/fmclap.fui", 214: "drums/fmclap2.fui",
    189: "percussion/fm_cowbell.fui", 230: "percussion/fm_cowbell.fui",
    200: "percussion/agogo.fui", 201: "percussion/agogo.fui", 241: "percussion/agogo.fui", 242: "percussion/agogo.fui",
}
TOM = "drums/GB Tom.fui"  # every tom, conga, bongo, timbale and block not listed above

# Semitones added to the composer's drum note (always C-3) per bank index, measured by rendering
# in Furnace: the kicks sit right at C-3 (~195 Hz attack falling to ~50 Hz); snares and claps are
# dull there (~150 Hz) and crisp an octave up; one tom patch plays every tom, so the GM high/mid/
# low names become pitches.
DRUM_TRANSPOSE: Dict[int, int] = {
    254: 12, 172: 12, 174: 12, 213: 12, 215: 12, 171: 12, 212: 12, 173: 12, 214: 12,
    184: 7, 225: 7, 182: 4, 223: 4, 181: 2, 222: 2, 177: 0, 218: 0, 179: -2, 220: -2, 175: -4, 216: -4,
    193: 12, 234: 12, 194: 7, 235: 7, 195: 9, 236: 9, 196: 9, 237: 9, 197: 4, 238: 4,
    198: 10, 239: 10, 199: 5, 240: 5, 204: 19, 245: 19, 205: 17, 246: 17, 206: 12, 247: 12,
}

# Hats, cymbals and shakers: PSG noise. The envelopes run at 60 Hz.
_HAT = NoisePatch("PSG Hat", [14, 10, 6, 3, 1, 0])
_OPEN_HAT = NoisePatch("PSG Open Hat", [14, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0])
_CRASH = NoisePatch("PSG Crash", [15, 14, 13, 12, 12, 11, 11, 10, 10, 9, 9, 8, 8, 7, 7, 6, 6, 5, 5, 4, 4, 3, 3,
                                  2, 2, 1, 1, 0], note_semitone=1)
_RIDE = NoisePatch("PSG Ride", [11, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0])
_SHAKER = NoisePatch("PSG Shaker", [6, 9, 7, 4, 2, 0])
NOISE: Dict[int, NoisePatch] = {
    255: _HAT, 176: _HAT, 178: _HAT, 217: _HAT, 219: _HAT,
    180: _OPEN_HAT, 221: _OPEN_HAT,
    183: _CRASH, 186: _CRASH, 188: _CRASH, 190: _CRASH, 224: _CRASH, 227: _CRASH, 229: _CRASH, 231: _CRASH,
    185: _RIDE, 187: _RIDE, 192: _RIDE, 226: _RIDE, 228: _RIDE, 233: _RIDE,
    202: _SHAKER, 203: _SHAKER, 210: _SHAKER, 243: _SHAKER, 244: _SHAKER,
}

# Fallback per GM family (program // 8): [first choice, second choice].
FAMILY: Dict[int, List[str]] = {}
for _p in range(0, 96, 8):
    _fam = [GM[p] for p in range(_p, _p + 8) if p in GM]
    FAMILY[_p // 8] = [_fam[0], _fam[min(1, len(_fam) - 1)]]
FAMILY.update({12: ["synth/fm_noname5.fui", "synth/fm_noname6.fui"],  # synth FX
               13: ["percussion/Kalimba.fui", "guitar/Funk Guitar.fui"],  # ethnic
               14: ["percussion/agogo.fui", "percussion/fm_cowbell.fui"],  # percussive
               15: ["effect/Wind.fui", "effect/weird.fui"]})  # sound effects


def resolve(index: int) -> str | NoisePatch:
    """The fui/ path (or noise patch) that RPTracker bank index `index` plays as."""
    if index in NOISE:
        return NOISE[index]
    if index in FM_DRUMS:
        return FM_DRUMS[index]
    if 169 <= index <= 252:
        return TOM
    if index >= 128:
        gm = index - 128
        return VARIANT.get(gm) or FAMILY[gm // 8][1]
    return GM.get(index) or FAMILY[index // 8][0]


def is_noise(index: Optional[int]) -> bool:
    return index is not None and isinstance(resolve(index), NoisePatch)


_cache: Dict[str, FmPatch] = {}


def patch(index: int) -> Patch:
    """The (normalized) patch for a bank index."""
    r = resolve(index)
    if isinstance(r, NoisePatch):
        return r
    if r not in _cache:
        _cache[r] = read_fui(FUI_DIR / r).normalized()
    return _cache[r]


def all_paths() -> List[str]:
    """Every fui/ path the map can name (for vendoring and checks)."""
    paths = set(GM.values()) | set(VARIANT.values()) | set(FM_DRUMS.values()) | {TOM}
    for pair in FAMILY.values():
        paths.update(pair)
    return sorted(paths)


# Role pools for RPDemo's styles 0-8 (compose._pick_instrument), as GM ranges.
ROLE_RANGES = {
    "lead": [(80, 87), (24, 31), (40, 40)],
    "bass": [(32, 39), (42, 43)],
    "pad": [(16, 20), (88, 95), (48, 51)],
    "pluck": [(8, 15), (104, 111)],
    "keys": [(0, 1), (4, 7)],
    "brass_stab": [(56, 63)],
    "perc": [(253, 255)],
    "lead_synth": [(80, 87)],
    "bass_synth": [(38, 39)],
    "pad_synth": [(88, 95)],
}


def role_candidates(role: str) -> List[int]:
    out: List[int] = []
    for lo, hi in ROLE_RANGES[role]:
        out.extend(range(lo, hi + 1))
    return out
