# opl2render

Renders an OPL2 (YM3812) register stream to a mono 16-bit WAV, with
[Nuked OPL2 Lite](https://github.com/nukeykt/Nuked-OPL2-Lite) (`opl2.c`, `opl2.h`: GPL-2.0-or-later,
see `LICENSE`; copied from Furnace's `extern/`, which notes small changes for its oscilloscope).

`gtools/generate_sfx.py` builds it with the system `cc` and runs it on MegaGammaForce's sound effects.

    render in.vgm out.wav rate max_seconds

The input is a VGM, or MegaGammaForce's bare sfx stream (a "Vgm " header with nothing else set):
0x5A reg val, 0x61 wait16, 0x62, 0x63, 0x70-0x7F waits, 0x66 end. After the end it keeps rendering
(the release tail) up to max_seconds; the caller trims the silence.
