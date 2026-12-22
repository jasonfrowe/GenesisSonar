"""Arranges a composed song (compose.py: seven role channels, RPTracker bank indices, OPL
0-63 volumes) for the Genesis channels (furwriter.py):

  FM1 lead   FM2 arp   FM3 bass   FM4 pad
  FM5 drums  kick, snare, toms and other pitched percussion on one channel; on a row
             where two land, snare beats tom beats kick
  FM6        left empty: XGM2 plays PCM (sound effects, sampled drums) through FM6's DAC
  PSG 1-3    left empty, for hand-written parts in Furnace
  noise      hats, cymbals, shakers (genbank.NOISE)

Only the instruments the song uses are written, in first-use order, each named
"<bank index> <fui file name>" so `--patch` values can be read off Furnace's list.
"""

from __future__ import annotations

from pathlib import Path
from typing import Dict, List, Optional, Tuple

from . import genbank
from .furwriter import CHANNEL_COUNT, NOTE_OFF, FurSong, RowCell, note_value

FM1, FM2, FM3, FM4, FM5, FM6, SQ1, SQ2, SQ3, NOISE = range(CHANNEL_COUNT)
CHANNEL_NAMES = ["Lead", "Arp", "Bass", "Pad", "Drums", "PCM (sfx)", "Square 1", "Square 2", "Square 3", "Noise"]
MELODIC = {"lead": FM1, "arp": FM2, "bass": FM3, "pad": FM4}
DRUM_PRIORITY = ("snare", "hat", "kick")  # on FM5; "hat" here = its pitched notes (toms etc.)
NOISE_OCTAVE = 4


class _Instruments:
    """Bank index -> compact instrument index, one instrument per distinct patch."""

    def __init__(self) -> None:
        self.list: List[object] = []
        self.by_key: Dict[str, int] = {}

    def index(self, bank_index: int) -> int:
        r = genbank.resolve(bank_index)
        key = r.name if isinstance(r, genbank.NoisePatch) else r
        if key not in self.by_key:
            p = genbank.patch(bank_index)
            if isinstance(p, genbank.FmPatch):
                p = genbank.replace(p, name=f"{bank_index:02X} {Path(p.source).stem}")
            self.by_key[key] = len(self.list)
            self.list.append(p)
        return self.by_key[key]


def _fm_vol(v: Optional[int]) -> Optional[int]:
    return None if v is None else max(0, min(127, round(v * 127 / 63)))


def _psg_vol(v: Optional[int]) -> Optional[int]:
    return None if v is None else max(0, min(15, round(v * 15 / 63)))


def _fm_cell(c: RowCell, ins: _Instruments) -> RowCell:
    note = c.note
    if note is not None and note < NOTE_OFF and c.ins is not None:
        note = max(0, min(179, note + genbank.DRUM_TRANSPOSE.get(c.ins, 0)))
    return RowCell(note=note, ins=None if c.ins is None else ins.index(c.ins), vol=_fm_vol(c.vol))


def _noise_cell(c: RowCell, ins: _Instruments) -> RowCell:
    if c.note is None or c.note >= NOTE_OFF or c.ins is None:
        return RowCell(note=c.note)
    p = genbank.resolve(c.ins)
    return RowCell(note=note_value(NOISE_OCTAVE, p.note_semitone), ins=ins.index(c.ins), vol=_psg_vol(c.vol))


def _is_note(c: Optional[RowCell]) -> bool:
    return c is not None and c.note is not None and c.note < NOTE_OFF


def arrange(song: FurSong, role_channel: Dict[str, int], comment: str = "") -> FurSong:
    """`song` is compose.generate_track's result, `role_channel` compose.ROLE_TO_CHANNEL."""
    ins = _Instruments()
    n_orders = len(song.orders[0])
    out = FurSong(name=song.name, hz=song.hz, speed=song.speed, pattern_len=song.pattern_len,
                  channel_names=CHANNEL_NAMES, comment=comment)
    out.orders = [[] for _ in range(CHANNEL_COUNT)]

    # Melodic roles: same patterns, converted cells.
    for role, ch in MELODIC.items():
        src = role_channel[role]
        out.orders[ch] = list(song.orders[src])
        for p in set(song.orders[src]):
            rows = song.patterns.get((src, p), {})
            out.patterns[(ch, p)] = {r: _fm_cell(c, ins) for r, c in rows.items()}

    # Drums: one merged FM5 pattern and one noise pattern per distinct combination.
    kick_ch, snare_ch, hat_ch = (role_channel[r] for r in ("kick", "snare", "hat"))
    merged: Dict[Tuple[int, int, int], int] = {}
    noise_pats: Dict[int, int] = {}
    for o in range(n_orders):
        key = (song.orders[kick_ch][o], song.orders[snare_ch][o], song.orders[hat_ch][o])
        if key not in merged:
            merged[key] = len(merged)
            src = {"kick": song.patterns.get((kick_ch, key[0]), {}),
                   "snare": song.patterns.get((snare_ch, key[1]), {}),
                   "hat": {r: c for r, c in song.patterns.get((hat_ch, key[2]), {}).items()
                           if not genbank.is_noise(c.ins)}}
            rows: Dict[int, RowCell] = {}
            for r in range(song.pattern_len):
                hit = next((src[role][r] for role in DRUM_PRIORITY if _is_note(src[role].get(r))), None)
                if hit is not None:
                    rows[r] = _fm_cell(hit, ins)
                elif any(src[role].get(r) is not None and src[role][r].note == NOTE_OFF for role in ("kick", "snare")):
                    rows[r] = RowCell(note=NOTE_OFF)
            out.patterns[(FM5, merged[key])] = rows
        out.orders[FM5].append(merged[key])

        hp = song.orders[hat_ch][o]
        if hp not in noise_pats:
            noise_pats[hp] = len(noise_pats)
            rows = {r: _noise_cell(c, ins) for r, c in song.patterns.get((hat_ch, hp), {}).items()
                    if genbank.is_noise(c.ins) or (c.note == NOTE_OFF)}
            out.patterns[(NOISE, noise_pats[hp])] = rows
        out.orders[NOISE].append(noise_pats[hp])

    for ch in (FM6, SQ1, SQ2, SQ3):
        out.orders[ch] = [0] * n_orders
        out.patterns[(ch, 0)] = {}

    out.instruments = ins.list
    return out
