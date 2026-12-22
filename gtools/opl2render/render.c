/* Renders an OPL2 register stream (VGM, or MegaGammaForce's sfx streams) to a
 * mono 16-bit WAV. See README.md. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "opl2.h"

static void put32(FILE *f, uint32_t v)
{
    fputc(v & 0xFF, f), fputc(v >> 8 & 0xFF, f), fputc(v >> 16 & 0xFF, f), fputc(v >> 24, f);
}

static void put16(FILE *f, uint16_t v)
{
    fputc(v & 0xFF, f), fputc(v >> 8, f);
}

int main(int argc, char **argv)
{
    if (argc != 5) {
        fprintf(stderr, "usage: render in.vgm out.wav rate max_seconds\n");
        return 2;
    }
    FILE *in = fopen(argv[1], "rb");
    if (!in) {
        perror(argv[1]);
        return 1;
    }
    fseek(in, 0, SEEK_END);
    long n = ftell(in);
    fseek(in, 0, SEEK_SET);
    uint8_t *d = malloc(n);
    if (fread(d, 1, n, in) != (size_t)n)
        return 1;
    fclose(in);
    uint32_t rate = (uint32_t)atoi(argv[3]);
    uint32_t max = (uint32_t)(atof(argv[4]) * rate);
    long pos = 0x40;
    if (n >= 0x38 && memcmp(d, "Vgm ", 4) == 0) {
        uint32_t ofs = d[0x34] | d[0x35] << 8 | d[0x36] << 16 | (uint32_t)d[0x37] << 24;
        if (ofs)
            pos = 0x34 + ofs;
    }
    int16_t *out = calloc(max, sizeof(int16_t));
    opl2_chip chip;
    OPL2_Reset(&chip, rate);
    OPL2_WriteReg(&chip, 0x01, 0x20); /* waveform select on, as MGF's opl_init */
    uint32_t at = 0;
    uint64_t vgm_t = 0; /* in 44.1 kHz VGM samples */
    int ended = 0;
    while (at < max) {
        uint32_t wait = 0;
        if (!ended && pos < n) {
            uint8_t c = d[pos];
            if (c == 0x5A) {
                OPL2_WriteReg(&chip, d[pos + 1], d[pos + 2]);
                pos += 3;
            } else if (c == 0x61) {
                wait = d[pos + 1] | d[pos + 2] << 8;
                pos += 3;
            } else if (c == 0x62) {
                wait = 735, pos++;
            } else if (c == 0x63) {
                wait = 882, pos++;
            } else if ((c & 0xF0) == 0x70) {
                wait = (c & 15) + 1, pos++;
            } else if (c == 0x66) {
                ended = 1;
            } else {
                fprintf(stderr, "%s: unknown command %02X at %lX\n", argv[1], c, pos);
                return 1;
            }
        } else {
            ended = 1;
        }
        if (ended)
            wait = 0xFFFFFFFF;
        /* Render until the stream's clock catches up. */
        vgm_t += wait == 0xFFFFFFFF ? 0 : wait;
        uint64_t until = ended ? max : vgm_t * rate / 44100;
        while (at < until && at < max)
            OPL2_GenerateResampled(&chip, &out[at++]);
    }
    FILE *f = fopen(argv[2], "wb");
    fwrite("RIFF", 1, 4, f), put32(f, 36 + max * 2), fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16), put16(f, 1), put16(f, 1), put32(f, rate), put32(f, rate * 2), put16(f, 2), put16(f, 16);
    fwrite("data", 1, 4, f), put32(f, max * 2);
    for (uint32_t i = 0; i < max; i++)
        put16(f, (uint16_t)out[i]);
    fclose(f);
    printf("%u\n", ended ? (unsigned)(vgm_t * rate / 44100) : max); /* where the stream ended */
    return 0;
}
