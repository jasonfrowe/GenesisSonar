#!/usr/bin/env python3
"""Sonar's three tunes for the Genesis: music/fur/<Track>.fur (to master in Furnace) and res/music/<Track>.vgm.

  python3 gtools/generate_music.py title dive hunt   # make the .fur, then its .vgm
  python3 gtools/generate_music.py --export dive     # the .vgm again, from a .fur you have edited

A .fur that exists is never overwritten without --force: it may have been mastered by hand.

Title is RP6502_Sonar's music/fur/Title.fur, on the Genesis channels (musicgen/genesis.py). Dive and Hunt
are its hand-written four-bar loops, whose notes are in its git history (tools/gen_music.py at 8fe5ad6): each
OPL2 patch becomes two pairs of YM2612 operators with the same envelopes, a little apart in pitch.
Channels: FM1 lead, FM2 harmony, FM3 bass, FM4 pad, FM5 drums, noise hats. FM6 is the sound effects'.
gtools/make_mixes.py then cuts Dive and Hunt into the mixes the game plays (tools/build.sh runs it).
"""
import argparse
import importlib.util
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "gtools"))
from musicgen import genbank, genesis  # noqa: E402
from musicgen.furreader import read_fur  # noqa: E402
from musicgen.furwriter import NOTE_OFF, FurSong, RowCell, note_value, write_fur  # noqa: E402

FURNACE = os.environ.get("FURNACE", "/Applications/Furnace.app/Contents/MacOS/furnace")
RPS_COMMIT = "8fe5ad6"
# RPTracker's channels for the composer's roles, which RP6502_Sonar's Title.fur keeps
ROLES = {"lead": 0, "arp": 1, "bass": 2, "kick": 3, "snare": 4, "hat": 5, "pad": 6}
GROOVE = {"dive": [10, 9, 9, 10, 9, 9, 10, 9], "hunt": [6]}  # frames a row: 96 and 150 beats a minute
KICK, SNARE, HAT, OPEN_HAT = 253, 254, 255, 180  # genbank's
NOTES = {"C": 0, "C#": 1, "D": 2, "D#": 3, "Eb": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "Bb": 10, "B": 11}


def opn_patch(name, p):
    """An OPL2 patch (gen_music.py's patch() arguments) on four YM2612 operators.

    Levels, sustain levels and feedback are on the same scales. Rates: OPL2's 4 bits are twice OPN's 5, whose
    envelopes run 2.8 times slower, so 3 more. OPL2's half sine (car_wave 1) has a strong octave: the second
    pair plays it."""
    def op(w, detune, mult=None, quieter=0):
        rate = lambda r: 31 if r >= 15 else min(31, 2 * r + 3)
        g = lambda k, d: p.get(f"{w}_{k}", d)
        mod = w == "mod"
        dr, rr = g("dr", 6 if mod else 5), g("rr", 6)
        return genbank.FmOp(ar=rate(g("ar", 15)), dr=rate(dr), sl=g("sl", 4 if mod else 3), rr=min(15, rr + 1),
                            d2r=0 if p.get("sustain", 1) else rate(rr), mult=mult or g("mult", 1), dt=detune,
                            tl=max(0, min(127, g("tl", 20 if mod else 12) + quieter)))
    half = p.get("car_wave", 0) == 1
    ops = [op("mod", 2), op("mod", 4), op("car", 2), op("car", 4, 2 if half else None, 8 if half else 0)]
    return genbank.FmPatch(name=name, alg=4, fb=p.get("feedback", 2), fms=0, ams=0, ops=ops)


def loop_song(which):
    """Dive or Hunt, from the script that wrote them."""
    rps = ROOT.parent.parent / "rp6502" / "RP6502_Sonar"
    src = subprocess.run(["git", "-C", str(rps), "show", f"{RPS_COMMIT}:tools/gen_music.py"], check=True,
                         capture_output=True, text=True).stdout
    with tempfile.TemporaryDirectory() as d:
        f = Path(d) / "gen_music_old.py"
        f.write_text(src)
        spec = importlib.util.spec_from_file_location("gen_music_old", f)
        old = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(old)
    got = {}
    old.render_song = lambda bpm, patches, bars: got.update(patches=patches, bars=bars)
    getattr(old, f"build_{which}")()
    parts = [("lead", 0, genesis.FM1), ("harm", 2, genesis.FM2), ("bass", 1, genesis.FM3), ("pad", 3, genesis.FM4)]
    # Measured against RP6502_Sonar's: each part as loud beside the others as there.
    if which == "hunt":  # its feedback of 5 turns to hiss on the YM2612
        got["patches"][0].update(feedback=2, mod_tl=16)
    song = FurSong(name=f"Sonar - {which.title()}", author="Jason Rowe", speed=GROOVE[which][0], speeds=GROOVE[which],
                   pattern_len=16, channel_names=["Lead", "Harmony", "Bass", "Pad", "Drums", "(effects)", "", "", "", "Hats"],
                   comment="Four bars. The game adds and drops whole channels: keep each part on its own.")
    song.instruments = [opn_patch(n.title(), got["patches"][i]) for n, i, _ in parts]
    song.instruments += [genbank.patch(i) for i in (KICK, SNARE, HAT, OPEN_HAT)]
    song.orders = [[b if c in (0, 1, 2, 3, 4, 9) else 0 for b in range(len(got["bars"]))] for c in range(song.channels)]
    for b, bar in enumerate(got["bars"]):
        for ins, (n, _, ch) in enumerate(parts):
            rows = song.patterns[(ch, b)] = {}
            for r, t in enumerate(bar[n]):
                if t == ".":
                    rows[r] = RowCell(note=NOTE_OFF)
                elif t != "-":
                    rows[r] = RowCell(note=note_value(int(t[-1]), NOTES[t[:-1]]), ins=ins, vol=127)
        drum = {"K": (KICK, 4), "S": (SNARE, 5)}
        song.patterns[(genesis.FM5, b)] = {
            r: RowCell(note=note_value(3, 0) + genbank.DRUM_TRANSPOSE.get(drum[t][0], 0), ins=drum[t][1], vol=104)
            for r, t in enumerate(bar["drums"]) if t in drum}
        hat = {"H": (HAT, 6), "O": (OPEN_HAT, 7)}
        song.patterns[(genesis.NOISE, b)] = {
            r: RowCell(note=note_value(4, genbank.patch(hat[t][0]).note_semitone), ins=hat[t][1], vol=9)
            for r, t in enumerate(bar["hats"]) if t in hat}
    return song


def title_song():
    song = read_fur(ROOT.parent.parent / "rp6502" / "RP6502_Sonar" / "music" / "fur" / "Title.fur")
    song = genesis.arrange(song, ROLES, comment="From RP6502_Sonar's music/fur/Title.fur")
    song.name, song.author = "Sonar - Title", "Jason Rowe"
    # RP6502_Sonar's balance, measured: these patches are not its bank's
    for ch, steps in {genesis.FM1: 9, genesis.FM2: -2, genesis.FM3: -10, genesis.FM4: 7, genesis.FM5: -6}.items():
        for (c, _), rows in song.patterns.items():
            for cell in rows.values() if c == ch else ():
                if cell.vol is not None:
                    cell.vol = max(0, min(127, cell.vol + steps))
    return song


def furnace(args, made):
    """Headless; it now and then aborts by itself, so a failed run is tried again."""
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
    for _ in range(3):
        r = subprocess.run([FURNACE, "-loglevel", "error", *map(str, args)], capture_output=True, text=True, timeout=120, env=env)
        if r.returncode == 0 and made.exists() and made.stat().st_size:
            return
    sys.exit(f"Furnace failed: {r.stdout}{r.stderr}")


def export(name):
    fur, vgm = ROOT / "music" / "fur" / f"{name}.fur", ROOT / "res" / "music" / f"{name}.vgm"
    tmp = vgm.with_suffix(".tmp.vgm")
    furnace(["-subsong", "0", "-loops", "1", "-vgmout", tmp, fur], tmp)
    tmp.replace(vgm)
    print(f"{vgm.relative_to(ROOT)}: {vgm.stat().st_size} bytes")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("tracks", nargs="+", choices=["title", "dive", "hunt"])
    ap.add_argument("--export", action="store_true", help="only write the .vgm, from the .fur there is")
    ap.add_argument("--force", action="store_true", help="overwrite the .fur, and any work done on it")
    a = ap.parse_args()
    for t in a.tracks:
        fur = ROOT / "music" / "fur" / f"{t.title()}.fur"
        if not a.export:
            if fur.exists() and not a.force:
                sys.exit(f"{fur.relative_to(ROOT)} exists and may have been mastered: --export, or --force to lose it")
            write_fur(str(fur), title_song() if t == "title" else loop_song(t))
        export(t.title())


if __name__ == "__main__":
    main()
