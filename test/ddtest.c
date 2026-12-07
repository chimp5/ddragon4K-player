/* Native test driver: boots Double Dragon from roms/extracted, runs frames with optional scripted input, writes BMP snapshots. */
#include "../src/dd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *load(const char *name, long want) {
    char p[256]; snprintf(p, sizeof p, "roms/extracted/%s", name);
    FILE *f = fopen(p, "rb"); if (!f) { fprintf(stderr, "missing %s\n", p); exit(1); }
    uint8_t *b = malloc(want); long n = (long)fread(b, 1, want, f); fclose(f);
    if (n != want) { fprintf(stderr, "%s: %ld bytes\n", p, n); exit(1); }
    return b;
}
static void bmp(const char *path, const uint32_t *px, int w, int h) {
    FILE *f = fopen(path, "wb"); int row = w * 3, pad = (4 - row % 4) % 4, sz = 54 + (row + pad) * h;
    uint8_t hd[54] = { 'B', 'M' }; memcpy(hd + 2, &sz, 4); hd[10] = 54; hd[14] = 40; memcpy(hd + 18, &w, 4); memcpy(hd + 22, &h, 4); hd[26] = 1; hd[28] = 24;
    fwrite(hd, 1, 54, f);
    for (int y = h - 1; y >= 0; y--) { for (int x = 0; x < w; x++) { uint32_t c = px[y * w + x]; uint8_t b3[3] = { c & 255, (c >> 8) & 255, (c >> 16) & 255 }; fwrite(b3, 1, 3, f); } fwrite("\0\0\0", 1, pad, f); }
    fclose(f);
}
int main(int argc, char **argv) {
    int frames = argc > 1 ? atoi(argv[1]) : 600;
    int wide = argc > 2 ? atoi(argv[2]) : 0;
    const char *script = argc > 3 ? argv[3] : "";      /* "frame:p1:p2:extra,..." hex values held from that frame on */
    DdRoms r;
    r.main[0] = load("21a-1-5.26", 0x8000); r.main[1] = load("21j-2-3.25", 0x8000); r.main[2] = load("21a-3.24", 0x8000); r.main[3] = load("21a-4.23", 0x8000);
    r.sub = load("21jm-0.ic55", 0x4000); r.sound = load("21j-0-1", 0x8000); r.chars = load("21j-5", 0x8000);
    const char *sp[8] = { "21j-a", "21j-b", "21j-c", "21j-d", "21j-e", "21j-f", "21j-g", "21j-h" };
    for (int i = 0; i < 8; i++) r.sprites[i] = load(sp[i], 0x10000);
    const char *tl[4] = { "21j-8", "21j-9", "21j-i", "21j-j" };
    for (int i = 0; i < 4; i++) r.tiles[i] = load(tl[i], 0x10000);
    r.adpcm[0] = load("21j-6", 0x10000); r.adpcm[1] = load("21j-7", 0x10000);
    Dd *d = calloc(1, sizeof(Dd));
    dd_init(d, &r);
    d->wide_n = wide;
    FILE *wav = fopen("build/dd.raw", "wb");
    int maxspr = 0; long peak = 0;
    for (int f = 0; f < frames; f++) {
        /* scripted input */
        const char *s = script; int p1 = -1, p2 = 0, ex = 0;
        while (*s) { int fr, a, b, c; if (sscanf(s, "%d:%x:%x:%x", &fr, &a, &b, &c) == 4 && fr <= f) { p1 = a; p2 = b; ex = c; } s = strchr(s, ','); if (!s) break; s++; }
        if (p1 >= 0) dd_set_inputs(d, (uint8_t)p1, (uint8_t)p2, (uint8_t)ex);
        dd_run_frame(d);
        fwrite(d->audio, 2, d->audio_count, wav);
        for (int i = 0; i < d->audio_count; i++) { long v = labs(d->audio[i]); if (v > peak) peak = v; }
        for (int i = 0; i + 4 < 0x800; i += 5) if (d->sprram[i + 1] & 0x80) { if (i / 5 > maxspr) maxspr = i / 5; }
        if ((f + 1) % 100 == 0 || f == frames - 1) {
            char p[64]; snprintf(p, sizeof p, "build/f%05d.bmp", f + 1); bmp(p, d->fb, DD_W, DD_H);
            if (d->fbw_n) { snprintf(p, sizeof p, "build/w%05d.bmp", f + 1); bmp(p, d->fbw, d->fbw_n, DD_H); }
            printf("  wide_left %d world %d camx %d camy %d scroll %d,%d%c", d->wide_left, d->wide_world, d->ram[0xa46]<<8|d->ram[0xa47], d->ram[0xa62]<<8|d->ram[0xa63], d->scrollx, d->scrolly, 10);
            printf("frame %d: main pc %04x bad %u (%02x@%04x)  sub pc %04x rst %d halt %d bad %u (%02x@%04x)  snd pc %04x bad %u  bank %d scroll %d,%d maxspr %d peak %ld\n",
                   f + 1, d->cpu.pc, d->cpu.bad_ops, d->cpu.bad_op, d->cpu.bad_pc, d->sub.pc, d->sub_reset, d->sub_halt, d->sub.bad_ops, d->sub.bad_op, d->sub.bad_pc,
                   d->snd.pc, d->snd.bad_ops, d->bank, d->scrollx, d->scrolly, maxspr, peak);
        }
    }
    fclose(wav);
    return 0;
}
