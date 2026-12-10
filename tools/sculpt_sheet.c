/* SPDX-License-Identifier: AGPL-3.0-only
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio)
 * Every sculpture at rest and while a chord plays, without an engine: one PNG per sculpture, two frames side by side.
 *   sculpt-sheet <out folder> */
#include "sculptures.h"
#include <stdio.h>
#include <zlib.h>

static void png(const char *path, const uint32_t *px, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    uLongf raw_n = (uLongf)(w * 3 + 1) * h, z_n = compressBound(raw_n);
    unsigned char *raw = malloc(raw_n), *z = malloc(z_n);
    for (int y = 0; y < h; ++y) {
        unsigned char *r = raw + (size_t)y * (w * 3 + 1);
        r[0] = 0;
        for (int x = 0; x < w; ++x) { uint32_t c = px[y * w + x]; r[1 + x * 3] = c >> 16; r[2 + x * 3] = c >> 8; r[3 + x * 3] = c; }
    }
    compress2(z, &z_n, raw, raw_n, 9);
    unsigned char ihdr[13] = {w >> 24, w >> 16, w >> 8, w, h >> 24, h >> 16, h >> 8, h, 8, 2, 0, 0, 0};
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    struct { const char *t; const unsigned char *d; uLong n; } chunks[] = {{"IHDR", ihdr, 13}, {"IDAT", z, z_n}, {"IEND", NULL, 0}};
    for (int i = 0; i < 3; ++i) {
        unsigned char len[4] = {chunks[i].n >> 24, chunks[i].n >> 16, chunks[i].n >> 8, chunks[i].n};
        fwrite(len, 1, 4, f); fwrite(chunks[i].t, 1, 4, f);
        if (chunks[i].n) fwrite(chunks[i].d, 1, chunks[i].n, f);
        uLong crc = crc32(crc32(0, (const Bytef *)chunks[i].t, 4), chunks[i].d, chunks[i].n);
        unsigned char c[4] = {crc >> 24, crc >> 16, crc >> 8, crc};
        fwrite(c, 1, 4, f);
    }
    fclose(f); free(raw); free(z);
}

int main(int argc, char **argv)
{
    static const char *names[] = {"Sophie", "Aphex", "Elixir Kit", "FM-106", "FMini-1", "CS-1", "OberVave", "K-WASUB",
                                  "Hera", "Braids", "Plaits", "Hortator Kit", "MONO2K", "Prophet", "S1Vave", "Dexed",
                                  "Guru-600", "Acid Engine", "Kit", "Break Engine", "Frodhes", "Tenebrae", "Amino",
                                  "Fizzik", "Chordism", "HUSH ONE", "Other"};
    const int W = 320, H = 162;
    static uint32_t px[162 * 644];
    static sculpt_t s;
    for (unsigned k = 0; k < sizeof names / sizeof *names; ++k) {
        for (size_t i = 0; i < sizeof px / sizeof *px; ++i) px[i] = 0x202020;
        sculpt_init(&s, names[k]);
        sc_canvas cv = {px, 644, 644, H};
        for (int pass = 0; pass < 2; ++pass) {
            sculpt_signal_t sig = {0};
            for (int i = 0; i < SC_HELD; ++i) sig.held[i] = -1;
            sig.preset = "Factory 1"; sig.last_note = 60; sig.selected = 2;
            uint64_t t0 = 10000;
            if (pass) { sig.held[0] = 38; sig.held[1] = 64; sig.level = .6f; }
            for (int step = 0; step <= (pass ? 12 : 0); ++step) {   /* let the motion run a few frames */
                sig.now = t0 + (uint64_t)step * 33;
                for (int y = 0; y < H; ++y) for (int x = pass * 324; x < pass * 324 + W; ++x) px[y * 644 + x] = 0;
                sculpt_draw(&s, &sig, &cv, pass * 324, 0, W, H, 0xffffff);
            }
        }
        char path[512];
        snprintf(path, sizeof path, "%s/%02u %s.png", argv[1], k, names[k]);
        png(path, px, 644, H);
    }
    return 0;
}
