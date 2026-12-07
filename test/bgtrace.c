/* Logs main-CPU writes to background RAM while scrolling (which code draws new map columns). */
#include "../src/dd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *load(const char *name, long want) { char p[256]; snprintf(p, sizeof p, "roms/extracted/%s", name); FILE *f = fopen(p, "rb"); uint8_t *b = malloc(want); fread(b, 1, want, f); fclose(f); return b; }
static void (*orig_wr)(void *, uint16_t, uint8_t);
static Dd *D; static int fr; static int lastpc = -1, cnt;
static int pcs[0x10000];
typedef struct { uint16_t pc, x, y, u, s; uint8_t a, b, dp, op; } Tr; static Tr ring[4096]; static int rp; static int dumped;
static void tracefn(Dd *d) { Tr *t = &ring[rp++ & 4095]; t->pc = d->cpu.pc; t->x = d->cpu.x; t->y = d->cpu.y; t->u = d->cpu.u; t->s = d->cpu.s; t->a = d->cpu.a; t->b = d->cpu.b; t->dp = d->cpu.dp; t->op = d->rom_main[d->cpu.pc]; }
static void wr(void *c, uint16_t a, uint8_t v) {
    if (a >= 0x3000 && a < 0x3800 && fr >= 1500) {
        int t = (a - 0x3000) >> 1, col = (t & 15) | ((t >> 4) & 16), row = ((t >> 4) & 15) | ((t >> 5) & 16);
        pcs[D->cpu.pc]++;
        if (fr == 1532 && !dumped) { dumped = 1; for (int k = 0; k < 4096; k++) { Tr *t = &ring[(rp + k) & 4095]; printf("T %04x op%02x a%02x b%02x x%04x y%04x u%04x s%04x dp%02x%c", t->pc, t->op, t->a, t->b, t->x, t->y, t->u, t->s, t->dp, 10); } }
        if (fr < 1900 && cnt < 400) { printf("f%d sx%d pc%04x col%d row%d %s=%02x\n", fr, D->scrollx, D->cpu.pc, col, row, (a & 1) ? "code" : "attr", v); cnt++; }
    }
    orig_wr(c, a, v);
}
int main(void) {
    DdRoms r;
    r.main[0] = load("21a-1-5.26", 0x8000); r.main[1] = load("21j-2-3.25", 0x8000); r.main[2] = load("21a-3.24", 0x8000); r.main[3] = load("21a-4.23", 0x8000);
    r.sub = load("21jm-0.ic55", 0x4000); r.sound = load("21j-0-1", 0x8000); r.chars = load("21j-5", 0x8000);
    const char *sp[8] = { "21j-a", "21j-b", "21j-c", "21j-d", "21j-e", "21j-f", "21j-g", "21j-h" };
    for (int i = 0; i < 8; i++) r.sprites[i] = load(sp[i], 0x10000);
    const char *tl[4] = { "21j-8", "21j-9", "21j-i", "21j-j" };
    for (int i = 0; i < 4; i++) r.tiles[i] = load(tl[i], 0x10000);
    r.adpcm[0] = load("21j-6", 0x10000); r.adpcm[1] = load("21j-7", 0x10000);
    D = calloc(1, sizeof(Dd)); dd_init(D, &r);
    orig_wr = D->cpu.wr; D->cpu.wr = wr; D->trace = tracefn;
    for (fr = 0; fr < 2100; fr++) {
        int p1 = 0, p2 = 0;
        if (fr >= 650 && fr < 660) p2 = 0x40;
        if (fr >= 700 && fr < 710) p1 = 0x40;
        if (fr >= 900) p1 = 1;
        dd_set_inputs(D, p1, p2, 0);
        if (fr == 1532) { /* single-step this frame ourselves to fill the ring */
            uint64_t end = D->frame_start + DD_CLK_PER_FRAME; (void)end;
        }
        dd_run_frame(D);
    }
    for (int i = 0; i < 0x10000; i++) if (pcs[i]) printf("pc %04x: %d writes\n", i, pcs[i]);
    return 0;
}
