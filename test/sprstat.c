#include "../src/dd.h"
#include <stdio.h>
#include <stdlib.h>
static uint8_t *load(const char *name, long want) { char p[256]; snprintf(p, sizeof p, "roms/extracted/%s", name); FILE *f = fopen(p, "rb"); uint8_t *b = malloc(want); fread(b, 1, want, f); fclose(f); return b; }
int main(void) {
    DdRoms r;
    r.main[0] = load("21a-1-5.26", 0x8000); r.main[1] = load("21j-2-3.25", 0x8000); r.main[2] = load("21a-3.24", 0x8000); r.main[3] = load("21a-4.23", 0x8000);
    r.sub = load("21jm-0.ic55", 0x4000); r.sound = load("21j-0-1", 0x8000); r.chars = load("21j-5", 0x8000);
    const char *sp[8] = { "21j-a", "21j-b", "21j-c", "21j-d", "21j-e", "21j-f", "21j-g", "21j-h" };
    for (int i = 0; i < 8; i++) r.sprites[i] = load(sp[i], 0x10000);
    const char *tl[4] = { "21j-8", "21j-9", "21j-i", "21j-j" };
    for (int i = 0; i < 4; i++) r.tiles[i] = load(tl[i], 0x10000);
    r.adpcm[0] = load("21j-6", 0x10000); r.adpcm[1] = load("21j-7", 0x10000);
    Dd *d = calloc(1, sizeof(Dd)); dd_init(d, &r);
    long hist[33] = { 0 };
    srand(1);
    int held = 0;
    for (int fr = 0; fr < 20000; fr++) {
        int p1 = 0, p2 = 0;
        if (fr % 3000 == 650) p2 = 0x40;                    /* keep coining/starting so the game keeps going */
        if (fr % 3000 == 700) p1 = 0x40;
        if (fr > 900) { if (fr % 40 == 0) held = (rand() & 1) ? 1 : (rand() & 1) ? 2 : 0; p1 |= held | ((rand() & 7) == 0 ? 0x10 : 0) | ((rand() & 7) == 1 ? 0x20 : 0); if (rand() % 6 == 0) p1 |= 4 << (rand() & 1); }
        dd_set_inputs(d, p1, p2, 0);
        dd_run_frame(d);
        for (int i = 0; i + 4 < 0x800; i += 5) {
            uint8_t *s = &d->sprram[i];
            if (!(s[1] & 0x80)) continue;
            int sx = 240 - s[4] + ((s[1] & 2) << 7);
            hist[(sx + 16) / 16]++;
        }
    }
    for (int b = 0; b < 33; b++) printf("sx %4d..%4d : %ld\n", b * 16 - 16, b * 16 - 1, hist[b]);
    printf("camx %d\n", d->ram[0xa46] << 8 | d->ram[0xa47]);
    return 0;
}
