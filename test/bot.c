/* Bot run with the 'infinite lives' DIP: walks right and fights, saves widescreen snapshots whenever the camera has moved. */
#include "../src/dd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *load(const char *name, long want) { char p[256]; snprintf(p, sizeof p, "roms/extracted/%s", name); FILE *f = fopen(p, "rb"); uint8_t *b = malloc(want); fread(b, 1, want, f); fclose(f); return b; }
static void bmp(const char *path, const uint32_t *px, int w, int h) {
    FILE *f = fopen(path, "wb"); int row = w * 3, pad = (4 - row % 4) % 4, sz = 54 + (row + pad) * h;
    uint8_t hd[54] = { 'B', 'M' }; memcpy(hd + 2, &sz, 4); hd[10] = 54; hd[14] = 40; memcpy(hd + 18, &w, 4); memcpy(hd + 22, &h, 4); hd[26] = 1; hd[28] = 24;
    fwrite(hd, 1, 54, f);
    for (int y = h - 1; y >= 0; y--) { for (int x = 0; x < w; x++) { uint32_t c = px[y * w + x]; uint8_t b3[3] = { c & 255, (c >> 8) & 255, (c >> 16) & 255 }; fwrite(b3, 1, 3, f); } fwrite("\0\0\0", 1, pad, f); }
    fclose(f);
}
static unsigned rng = 777; static unsigned rnd(void) { rng = rng * 1103515245 + 12345; return rng >> 16; }
int main(int argc, char **argv) {
    int frames = argc > 1 ? atoi(argv[1]) : 60000;
    DdRoms r;
    r.main[0] = load("21a-1-5.26", 0x8000); r.main[1] = load("21j-2-3.25", 0x8000); r.main[2] = load("21a-3.24", 0x8000); r.main[3] = load("21a-4.23", 0x8000);
    r.sub = load("21jm-0.ic55", 0x4000); r.sound = load("21j-0-1", 0x8000); r.chars = load("21j-5", 0x8000);
    const char *sp[8] = { "21j-a", "21j-b", "21j-c", "21j-d", "21j-e", "21j-f", "21j-g", "21j-h" };
    for (int i = 0; i < 8; i++) r.sprites[i] = load(sp[i], 0x10000);
    const char *tl[4] = { "21j-8", "21j-9", "21j-i", "21j-j" };
    for (int i = 0; i < 4; i++) r.tiles[i] = load(tl[i], 0x10000);
    r.adpcm[0] = load("21j-6", 0x10000); r.adpcm[1] = load("21j-7", 0x10000);
    Dd *d = calloc(1, sizeof(Dd)); dd_init(d, &r);
    d->dsw1 = 0x3f;                                      /* infinite lives (cheat setting), rest default */
    dd_reset(d);
    d->wide_n = 428;
    int lastx = -1, lasty = -1, shots = 0, held = 0, nonworld = 0;
    for (int f = 0; f < frames; f++) {
        int p1 = 0, p2 = 0, ex = 0;
        if (f % 3000 == 650) p2 = 0x40;
        if (f % 3000 == 700) p1 = 0x40;
        if (f > 900) {
            if (f % 30 == 0) { int k = rnd() % 10; held = k < 6 ? 1 : k < 7 ? 2 : k < 8 ? 4 : k < 9 ? 8 : 0; }
            p1 |= held;
            if ((f & 7) == 0) p1 |= (rnd() & 1) ? 0x10 : 0x20;
            if (rnd() % 50 == 0) ex |= DD_P1_BTN3;
        }
        dd_set_inputs(d, p1, p2, ex);
        dd_run_frame(d);
        int cx = d->ram[0xa46] << 8 | d->ram[0xa47], cy = d->ram[0xa62] << 8 | d->ram[0xa63];
        if (d->fbw_n && !d->wide_world) nonworld++;
        if ((abs(cx - lastx) >= 160 || abs(cy - lasty) >= 64) && shots < 200) {
            char p[64]; snprintf(p, sizeof p, "build/bot_%05d.bmp", f); bmp(p, d->fbw, d->fbw_n, DD_H);
            printf("f%d cam %d,%d scroll %d,%d left %d world %d\n", f, cx, cy, d->scrollx, d->scrolly, d->wide_left, d->wide_world);
            lastx = cx; lasty = cy; shots++;
        }
    }
    printf("frames with non-world margins: %d\n", nonworld);
    return 0;
}
