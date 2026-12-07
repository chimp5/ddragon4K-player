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
    for (int fr = 0; fr < 2000; fr++) {
        int p1 = 0, p2 = 0;
        if (fr >= 650 && fr < 660) p2 = 0x40;
        if (fr >= 700 && fr < 710) p1 = 0x40;
        if (fr >= 900) p1 = 1;
        dd_set_inputs(d, p1, p2, 0);
        dd_run_frame(d);
        uint8_t *m = d->ram;
        if (fr % 20 == 0 && fr > 600) printf("f%d scroll %3d,%3d  0A46=%02x%02x.%02x 0A5F=%02x%02x.%02x 0A62=%02x%02x.%02x 0A65=%02x%02x.%02x 0A68=%02x%02x  EA44=%02x %02x\n", fr, d->scrollx, d->scrolly,
            m[0xa46], m[0xa47], m[0xa48], m[0xa5f], m[0xa60], m[0xa61], m[0xa62], m[0xa63], m[0xa64], m[0xa65], m[0xa66], m[0xa67], m[0xa68], m[0xa69], d->rom_main[0xea44], d->rom_main[0xea45]);
    }
    {   /* render the whole world map with the current palette */
        int W = d->rom_main[0xea44] * 256, H = d->rom_main[0xea45] * 256;
        uint8_t *img = malloc((size_t)W * H * 3);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            int tx = x >> 4, ty = (H - 1 - y) >> 4, at, code, c = 0;
            if (dd_world_tile(d, tx, ty, &at, &code)) {
                int px = x & 15, py = y & 15; if (at & 0x40) px = 15 - px; if (at & 0x80) py = 15 - py;
                int pen = 256 + ((at >> 3) & 7) * 16 + d->g_tiles[(code | ((at & 7) << 8)) * 256 + py * 16 + px];
                int lo = d->pal[pen], hi = d->pal[0x200 + pen];
                c = ((lo & 15) * 17) << 16 | ((lo >> 4) * 17) << 8 | (hi & 15) * 17;
            }
            uint8_t *o = &img[((size_t)y * W + x) * 3]; o[0] = c >> 16; o[1] = c >> 8; o[2] = c;
        }
        FILE *f = fopen("build/world.ppm", "wb"); fprintf(f, "P6 %d %d 255%c", W, H, 10); fwrite(img, 1, (size_t)W * H * 3, f); fclose(f);
    }
    return 0;
}
