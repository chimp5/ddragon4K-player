/* Which code writes the shared-RAM sprite list ($2081-$21FC main / $8081-$81FC sub). */
#include "../src/dd.h"
#include <stdio.h>
#include <stdlib.h>
static uint8_t *load(const char *name, long want) { char p[256]; snprintf(p, sizeof p, "roms/extracted/%s", name); FILE *f = fopen(p, "rb"); uint8_t *b = malloc(want); fread(b, 1, want, f); fclose(f); return b; }
static Dd *D;
static void (*orig)(void *, uint16_t, uint8_t), (*sorig)(void *, uint16_t, uint8_t);
static long pcs[0x20000], spcs[0x10000];
static void wr(void *c, uint16_t a, uint8_t v) { if (a >= 0x2000 && a < 0x2800 && (a & 0x1ff) < 0x81) pcs[D->cpu.pc < 0x8000 ? (D->cpu.pc & 0x3fff) | (D->bank << 14) : D->cpu.pc]++; orig(c, a, v); }
static void swr(void *c, uint16_t a, uint8_t v) { if (a >= 0x8081 && a < 0x81fd) spcs[D->sub.pc]++; sorig(c, a, v); }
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
    orig = D->cpu.wr; D->cpu.wr = wr; sorig = D->sub.wr; D->sub.wr = swr;
    for (int fr = 0; fr < 2000; fr++) { int p1 = 0, p2 = 0; if (fr >= 650 && fr < 660) p2 = 0x40; if (fr >= 700 && fr < 710) p1 = 0x40; if (fr >= 900) p1 = 1; dd_set_inputs(D, p1, p2, 0); dd_run_frame(D); }
    for (int i = 0; i < 0x10000; i++) { if (pcs[i]) printf("main %04x %ld\n", i, pcs[i]); if (spcs[i]) printf("sub %04x %ld\n", i, spcs[i]); }
    return 0;
}
