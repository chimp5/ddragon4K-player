/* Checks: (1) the arcade (4:3) picture is identical with widescreen on and off, (2) save state -> load -> same future,
   (3) the core never executes an undefined opcode on any CPU. Plays a scripted game with random inputs. */
#include "../src/dd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t *load(const char *name, long want) { char p[256]; snprintf(p, sizeof p, "roms/extracted/%s", name); FILE *f = fopen(p, "rb"); if (!f) { printf("missing %s\n", p); exit(2); } uint8_t *b = malloc(want); fread(b, 1, want, f); fclose(f); return b; }
static uint64_t fnv(const void *p, size_t n, uint64_t h) { const uint8_t *b = p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; } return h; }
static unsigned rng = 12345; static unsigned rnd(void) { rng = rng * 1103515245 + 12345; return rng >> 16; }
static void inputs(Dd *d, int fr) {
    static int held; int p1 = 0, p2 = 0;
    if (fr % 4000 == 650) p2 = 0x40;
    if (fr % 4000 == 700) p1 = 0x40;
    if (fr > 900) { if (fr % 40 == 0) held = (rnd() & 1) ? 1 : (rnd() & 1) ? 2 : 0; p1 |= held | ((rnd() & 7) == 0 ? 0x10 : 0) | ((rnd() & 7) == 1 ? 0x20 : 0); if (rnd() % 6 == 0) p1 |= 4 << (rnd() & 1); }
    dd_set_inputs(d, (uint8_t)p1, (uint8_t)p2, (rnd() & 15) == 0 ? DD_P1_BTN3 : 0);
}
int main(int argc, char **argv) {
    int frames = argc > 1 ? atoi(argv[1]) : 12000;
    DdRoms r;
    r.main[0] = load("21a-1-5.26", 0x8000); r.main[1] = load("21j-2-3.25", 0x8000); r.main[2] = load("21a-3.24", 0x8000); r.main[3] = load("21a-4.23", 0x8000);
    r.sub = load("21jm-0.ic55", 0x4000); r.sound = load("21j-0-1", 0x8000); r.chars = load("21j-5", 0x8000);
    const char *sp[8] = { "21j-a", "21j-b", "21j-c", "21j-d", "21j-e", "21j-f", "21j-g", "21j-h" };
    for (int i = 0; i < 8; i++) r.sprites[i] = load(sp[i], 0x10000);
    const char *tl[4] = { "21j-8", "21j-9", "21j-i", "21j-j" };
    for (int i = 0; i < 4; i++) r.tiles[i] = load(tl[i], 0x10000);
    r.adpcm[0] = load("21j-6", 0x10000); r.adpcm[1] = load("21j-7", 0x10000);
    Dd *a = calloc(1, sizeof(Dd)), *b = calloc(1, sizeof(Dd));
    dd_init(a, &r); dd_init(b, &r);
    a->wide_n = 428; b->wide_n = 0;                       /* a: widescreen on, b: off */
    int edge = argc > 2 ? atoi(argv[2]) : 0;              /* the 'enemies enter from the widescreen edge' option */
    a->edge_spawn = b->edge_spawn = edge ? 428 : 0;
    int diff = 0; uint64_t h = 1469598103934665603ULL;
    uint8_t *st = malloc(dd_state_max()); int stn = 0, save_at = frames / 2;
    uint64_t hash_after = 0;
    for (int f = 0; f < frames; f++) {
        unsigned keep = rng; inputs(a, f); rng = keep; inputs(b, f);
        dd_run_frame(a); dd_run_frame(b);
        if (memcmp(a->fb, b->fb, sizeof a->fb)) diff++;
        h = fnv(a->fb, sizeof a->fb, h); h = fnv(a->audio, a->audio_count * 2, h);
        if (f == save_at) { stn = dd_save_state(a, st); hash_after = 1469598103934665603ULL; }
        if (f > save_at && f <= save_at + 600) hash_after = fnv(a->fb, sizeof a->fb, fnv(a->audio, a->audio_count * 2, hash_after));
    }
    /* replay the 600 frames after the save from the saved state */
    Dd *c = calloc(1, sizeof(Dd)); dd_init(c, &r); c->wide_n = 428; c->edge_spawn = edge ? 428 : 0;
    int ok = dd_load_state(c, st, stn);
    unsigned rr = 12345; rng = rr;
    /* re-derive the RNG position: replay inputs from frame 0 without running */
    for (int f = 0; f <= save_at; f++) { Dd tmp; (void)tmp; static int held2; (void)held2; }
    uint64_t h2 = 1469598103934665603ULL;
    {   /* regenerate the exact input sequence */
        Dd *dummy = calloc(1, sizeof(Dd)); rng = 12345;
        for (int f = 0; f <= save_at; f++) { unsigned keep = rng; inputs(dummy, f); rng = keep; inputs(dummy, f); }
        for (int f = save_at + 1; f <= save_at + 600; f++) { unsigned keep = rng; inputs(c, f); rng = keep; inputs(dummy, f); dd_run_frame(c); h2 = fnv(c->fb, sizeof c->fb, fnv(c->audio, c->audio_count * 2, h2)); }
        free(dummy);
    }
    printf("edge spawn %s, frames %d  arcade view differs (wide on vs off): %d frames\n", edge ? "on" : "off", frames, diff);
    printf("state: %d bytes, load %s, replay %s\n", stn, ok ? "ok" : "FAILED", h2 == hash_after ? "IDENTICAL" : "DIFFERENT");
    printf("undefined opcodes: main %u sub %u sound %u\n", a->cpu.bad_ops, a->sub.bad_ops, a->snd.bad_ops);
    printf("run hash %016llx\n", (unsigned long long)h);
    return diff || !ok || h2 != hash_after || a->cpu.bad_ops || a->sub.bad_ops || a->snd.bad_ops;
}
