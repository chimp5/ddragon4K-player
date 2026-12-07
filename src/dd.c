/* Technos "Double Dragon" (1987, US set "ddragonu") arcade hardware emulation.
 * Hardware description derived from the MAME ddragon driver (BSD-3-Clause; Philip Bennett, Carlos A. Lozano,
 * Rob Rosenbrock, Phil Stroffolino, Ernesto Corvi, David Haywood, R. Belmont). */
#include "dd.h"
#include <string.h>
#include <stddef.h>
#include <stdlib.h>

#define NEVER (~(uint64_t)0)
#define YM_CLOCK 3579545ULL

static uint32_t pal_rgb[512]; static int pal_dirty = 1;
static uint8_t char_solid[1024];                 /* text characters with no transparent pixel (the game's edge mask) */
/* Sprite X is 9 bits: the game keeps objects up to ~368 on the right and down to ~-136 on the left (Marian on her rope
   in the last room sits at -128), so 376..511 are the left side in widescreen. */
#define SPR_WRAP 376
static int16_t tile_flat[2048];                  /* background tiles of one pen only: that pen, else -1 */

/* =============================================================== audio ==== */
static uint64_t ym_time(uint64_t n) { return n * 64ULL * DD_MASTER / YM_CLOCK; }   /* master clock of YM2151 sample n */

static void gen_out(Dd *d) {
    uint64_t T = d->out_next;
    while (d->ym_tb <= T) { d->ym_ta = d->ym_tb; d->ym_ya = d->ym_yb; d->ym_yb = ymw_generate(d->ym); d->ym_n++; d->ym_tb = ym_time(d->ym_n); }
    double f = (double)(T - d->ym_ta) / (double)(d->ym_tb - d->ym_ta);
    float ym = (float)(d->ym_ya + (d->ym_yb - d->ym_ya) * f) / 32768.0f * 0.35f;
    float mix = (ym + (float)(d->msm[0].signal + d->msm[1].signal) / 2048.0f) * d->gain;
    if (mix > 1.0f) mix = 1.0f;
    if (mix < -1.0f) mix = -1.0f;
    if (d->audio_count < DD_MAX_FRAME_SAMPLES) d->audio[d->audio_count++] = (int16_t)(mix * 32767.0f);
    d->out_next += 250;                                  /* 12 MHz / 48 kHz */
}
static void sound_sync(Dd *d, uint64_t t) { while (d->out_next <= t) gen_out(d); }

static void ym_poll(Dd *d, uint64_t base) {
    for (int t = 0; t < 2; t++) {
        int32_t c;
        if (ymw_timer_request(d->ym, t, &c))
            d->ym_deadline[t] = (c < 0) ? NEVER : base + ((uint64_t)c * DD_MASTER + YM_CLOCK / 2) / YM_CLOCK;
    }
}
static void ym_irq_cb(void *ctx, int asserted) { Dd *d = ctx; d->ym_irq = asserted; m6809_set_firq(&d->snd, asserted); }

/* ================================================================= MSM5205 == */
/* Two MSM5205 at 375 kHz (32 master clocks per chip clock), prescaler S48: VCK = 7812.5 Hz. */
static const int index_shift[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
static int diff_lookup[49 * 16]; static int diff_ready;
static void msm_tables(void) {
    static const int nbl2bit[16][4] = { {1,0,0,0},{1,0,0,1},{1,0,1,0},{1,0,1,1},{1,1,0,0},{1,1,0,1},{1,1,1,0},{1,1,1,1},
                                        {-1,0,0,0},{-1,0,0,1},{-1,0,1,0},{-1,0,1,1},{-1,1,0,0},{-1,1,0,1},{-1,1,1,0},{-1,1,1,1} };
    for (int step = 0; step <= 48; step++) {
        double v = 16.0; for (int i = 0; i < step; i++) v *= 1.1;
        int stepval = (int)v;
        for (int nib = 0; nib < 16; nib++)
            diff_lookup[step * 16 + nib] = nbl2bit[nib][0] * (stepval * nbl2bit[nib][1] + stepval / 2 * nbl2bit[nib][2] + stepval / 4 * nbl2bit[nib][3] + stepval / 8);
    }
    diff_ready = 1;
}
#define MSM_HALF (24 * 32)

static void adpcm_int(Dd *d, int c) {                     /* VCK rising edge: feed the next nibble */
    Msm *m = &d->msm[c];
    if (m->pos >= m->end || m->pos >= 0x10000) { m->idle = 1; m->reset = 1; }
    else if (m->pending != -1) { m->data = m->pending & 0x0f; m->pending = -1; }
    else { m->pending = d->adpcm_rom[c][m->pos++]; m->data = m->pending >> 4; }
}
static void msm_toggle(Dd *d, int c, uint64_t t) {
    Msm *m = &d->msm[c];
    m->vck = !m->vck;
    if (m->vck) adpcm_int(d, c);
    else m->capture_time = t + 6 * 32;
    m->next_toggle = t + MSM_HALF;
}
static void msm_capture(Dd *d, int c, uint64_t t) {
    Msm *m = &d->msm[c];
    sound_sync(d, t);
    int ns;
    if (m->reset) { ns = 0; m->step = 0; }
    else {
        int v = m->data;
        ns = m->signal + diff_lookup[m->step * 16 + (v & 15)];
        if (ns > 2047) ns = 2047; else if (ns < -2048) ns = -2048;
        m->step += index_shift[v & 7];
        if (m->step > 48) m->step = 48; else if (m->step < 0) m->step = 0;
    }
    m->signal = ns; m->capture_time = NEVER;
}

/* ================================================================= sub CPU == */
static int sub_suspended(Dd *d) { return d->sub_reset || d->sub_halt; }
static void sub_port6_w(void *ctx, uint8_t v) {
    Dd *d = ctx;
    if (!(v & 0x01)) m6801_set_nmi(&d->sub, 0);
    if ((v & 0x02) && !(d->sub_port & 0x02)) m6809_set_irq(&d->cpu, 1);
    d->sub_port = v;
}
static uint8_t sub_rd(void *ctx, uint16_t a) {
    Dd *d = ctx;
    if (a >= 0xc000) return d->rom_sub[a - 0xc000];
    if (a >= 0x8000 && a < 0x8200) return d->comram[a - 0x8000];
    return 0xff;
}
static void sub_wr(void *ctx, uint16_t a, uint8_t v) {
    Dd *d = ctx;
    if (a >= 0x8000 && a < 0x8200) d->comram[a - 0x8000] = v;
}

/* =========================================================== main CPU bus == */
/* The game's camera: $0A46 = world X of the view's left edge, $0A62 = world Y of its bottom edge (world Y grows up). */
static int cam_x(Dd *d) { return d->ram[0xa46] << 8 | d->ram[0xa47]; }
static int cam_y(Dd *d) { return d->ram[0xa62] << 8 | d->ram[0xa63]; }
static int nearest(int v, int target, int period) { int k = (target - v) / period; v += k * period; while (v - target > period / 2) v -= period; while (target - v > period / 2) v += period; return v; }

static void int_ack(Dd *d, int which, uint8_t v) {
    switch (which) {
    case 0: m6809_set_nmi(&d->cpu, 0); break;
    case 1: m6809_set_firq(&d->cpu, 0); break;
    case 2: m6809_set_irq(&d->cpu, 0); break;
    case 3: d->soundlatch = v; m6809_set_irq(&d->snd, 1); break;
    case 4: m6801_set_nmi(&d->sub, 1); break;
    }
}
/* Enemies entering from the edge of the widescreen picture (option; d->edge_spawn = the picture width, 0 = off).
   The arcade wakes or places enemies 8-32 px past the edge of its 4:3 view, i.e. inside the widescreen margins. Four places
   in the game's code are adjusted so they start just past the edge of the actual picture instead (the window can sit off
   centre, see wide_layout, so the edges are worked out the same way here):
   - $62A3 (bank 0) reads the distance at which a waiting enemy wakes (spawn record byte 3, 8-px units from the view's
     left edge; the game uses 36 = 288 px). Right-hand enemies wake just past the picture's right edge.
   - $630D (bank 0) places an enemy 8 px past the right or left edge of the view: placed past the picture's edge.
   - $6337 (bank 0) wakes an enemy: one that wakes already inside the right margin (wave loaded late) is moved out.
   - $46A3 (bank 0) is the game's "on screen" test for characters (X from camera-32 to camera+288): widened to the
     picture, or enemies out there would stand still, undrawn.
   - $6033 (bank 1): characters more than 64 px outside the 4:3 view are deleted: only beyond the widest picture.
   - $B9EA: enemies further than camera+304 to the right are frozen (no AI): widened to the widest picture.
   - $B765: the opening scene ends when the gang member carrying Marian reaches X 272: he walks off the picture first,
     and $8537 (which would end the scene on a timer) waits for that.
   Positions stay below 454 px right of the view (deletion below 470, and above -230 on the left) so the 9-bit sprite X
   never wraps into the 4:3 view. During the opening scene the gang is held at 470 px. */
static int layout_target(Dd *d, int W, int *world, int *set);
/* The opening scene (the gang carrying Marian off, $B426): <$4B set in mission 1 (<$36 = 0) with the camera at the start.
   <$4B alone is not enough: it is also set during later missions. */
#define LOCK_NONE (-0x100000)
#define LOCK_HELD 0x7fff
static int opening_scene(Dd *d) { return d->ram[0x4b] && d->ram[0x36] == 0 && d->ram[0xa46] == 0; }
/* Is the camera held on that side (it can't scroll that way now)? From the current level section (bank 0 $4E76 / $4F80):
   mode $0A56 = 0 no scrolling at all, 1 no scrolling left and none past the right limit $0A59, 2 no scrolling right and
   none past the left limit $0A57, 3 both limits, 4 and up scripted scrolling. The start of a level (camera 0) is held
   on the left too. While a side is held the players, and the enemies, may use the widescreen margin on that side. */
static int cam_held(Dd *d, int right) {
    int mode = d->ram[0xa56], cx = d->ram[0x3c] << 8 | d->ram[0x3d];
    if (right) { int lim = d->ram[0xa59] << 8 | d->ram[0xa5a]; return mode == 0 || mode == 2 || ((mode == 1 || mode == 3) && lim != 0xffff && cx >= lim); }
    int lim = d->ram[0xa57] << 8 | d->ram[0xa58];
    return mode == 0 || mode == 1 || ((mode == 2 || mode == 3) && cx <= lim) || cx == 0;
}
/* Enemies start just past the current picture's edge (edge_geom), but the range checks that decide whether a character
   acts, is drawn or is removed use the widest possible picture. The picture slides as the camera moves (see wide_layout):
   an enemy placed at the edge while it was slid must not end up outside a narrower range, frozen and invisible, while a
   camera lock waits for it to be beaten. */
#define EDGE_RMAX 454
#define EDGE_LMIN (-230)
static void edge_geom(Dd *d, int *rmax, int *lmin) {
    int W = d->edge_spawn, world, set;
    if (W > DD_WIDE_MAX) W = DD_WIDE_MAX;
    int left = layout_target(d, W, &world, &set);
    *rmax = W - left + 24; if (*rmax > EDGE_RMAX) *rmax = EDGE_RMAX; if (*rmax < 256 + 32) *rmax = 256 + 32;
    *lmin = -left - 24; if (*lmin < EDGE_LMIN) *lmin = EDGE_LMIN; if (*lmin > -8) *lmin = -8;
}
static uint8_t edge_wake(Dd *d, const uint8_t *rec3) {
    int v = rec3[0], rmax, lmin;
    if (!(rec3[1] & 0x20) && v >= 30) {                   /* right-hand enemies only */
        edge_geom(d, &rmax, &lmin);
        if (v < (rmax + 7) / 8) v = (rmax + 7) / 8;
    }
    return (uint8_t)v;
}
/* Props (barrels, boxes, rocks, a few scripted characters) are created by bank 5 code when the camera passes a
   threshold, 256-360 px before the prop's X, i.e. just past the 4:3 view: in widescreen they appeared out of thin air in
   the margin. The thresholds are read lower so a prop is created just past the edge of the picture, at its own position.
   Returns the byte to read, or -1 for a normal read. */
static int edge_prop(Dd *d, uint16_t a) {
    const uint8_t *b5 = &d->rom_main[0x10000 + 5 * 0x4000 - 0x4000];   /* bank 5 by CPU address */
    int rmax, lmin, thr, x, lo;
    if (d->cpu.pc == 0x5bb2 || d->cpu.pc == 0x5c28 || d->cpu.pc == 0x5b3c) {
        /* tables of 10-byte entries (camera threshold, X, Y, height, type, ...) at $5B6D, $5BCB and $5C55 */
        static const uint16_t tab[3] = { 0x5b6d, 0x5bcb, 0x5c55 };
        int e = -1;
        for (int i = 0; i < 3; i++) if (a >= tab[i] && a < tab[i] + 40 && (a - tab[i]) % 10 < 2) e = a - (a - tab[i]) % 10;
        if (e < 0) return -1;
        thr = b5[e] << 8 | b5[e + 1]; x = b5[e + 2] << 8 | b5[e + 3]; lo = a == e + 1;
    } else if (a == 0x5a52 || a == 0x5a53) {             /* $5A45: CMPD #$0680, the prop at $5A85 */
        thr = 0x0680; x = b5[0x5a85] << 8 | b5[0x5a86]; lo = a == 0x5a53;
    } else if (a == 0x5c74 || a == 0x5c75) {             /* $5C69: CMPD #$1A70, the prop at $5C94 */
        thr = 0x1a70; x = b5[0x5c94] << 8 | b5[0x5c95]; lo = a == 0x5c75;
    } else if (a == 0x5b12 || a == 0x5b13) {             /* $5B06: CMPD #$1610 gates the table at $5B6D */
        edge_geom(d, &rmax, &lmin);
        thr = 0x1610 - (rmax - 264); if (thr > 0x1610) thr = 0x1610;
        return a == 0x5b13 ? thr & 255 : thr >> 8;
    } else return -1;
    edge_geom(d, &rmax, &lmin);
    if (x - thr > 200 && x - thr < rmax) thr = x - rmax;
    if (thr < 0) thr = 0;
    return lo ? thr & 255 : thr >> 8;
}
static uint8_t main_rd(void *ctx, uint16_t a) {
    Dd *d = ctx;
    if (a < 0x1000) {
        /* opening scene: $8537 leaves the scene once $0E30 & 3 == 3; first let the gang walk off the picture ($4B clears) */
        if (a == 0x0e30 && d->edge_spawn && d->cpu.pc == 0x853a && opening_scene(d)) return d->ram[a] & ~1;
        if (d->edge_spawn && (a == 0x3c || a == 0x3d) && d->cpu.pc == 0x6043 && d->bank == 1) {
            /* bank 1 $6033: an enemy outside [camera, camera+256] is walked back into the arcade view (or removed if far
               out). While the camera is held, the view for this test is the picture on that side, so the enemies can
               follow the players into the margins. Here: the left end (LDD <$3C); the width is the ADDD at $604B. */
            int cx = d->ram[0x3c] << 8 | d->ram[0x3d], rmax, lmin, l = 0;
            edge_geom(d, &rmax, &lmin);
            if (cam_held(d, 0)) l = lmin + 24 < 0 ? lmin + 24 : 0;
            if (cx + l < 0) l = -cx;
            return (uint8_t)(a == 0x3c ? (cx + l) >> 8 : cx + l);
        }
        return d->ram[a];
    }
    if (a < 0x1400) return d->pal[a - 0x1000];
    if (a < 0x1800) return 0xff;
    if (a < 0x2000) return d->fgram[a - 0x1800];
    if (a < 0x2800) return sub_suspended(d) ? d->comram[a & 0x1ff] : 0xff;
    if (a < 0x3000) return d->sprram[a - 0x2800];
    if (a < 0x3800) return d->bgram[a - 0x3000];
    if (a >= 0x8000) {
        if (d->edge_spawn && (a == 0xb9ed || a == 0xb9ee)) {    /* ADDD #$0130: enemies further right than this don't act */
            int n = EDGE_RMAX + 16;                             /* the widest picture: see EDGE_RMAX */
            return (uint8_t)(a == 0xb9ed ? n >> 8 : n);
        }
        if (d->edge_spawn && (a == 0xb767 || a == 0xb768)) {    /* CMPD #$0110: end of the opening scene */
            int rmax, lmin, cx = d->ram[0xa46] << 8 | d->ram[0xa47];
            edge_geom(d, &rmax, &lmin);
            int t = cx + rmax + 8; if (t < 0x110) t = 0x110;
            return (uint8_t)(a == 0xb767 ? t >> 8 : t);
        }
        if (d->edge_spawn && a >= 0x8d60 && a <= 0x8d6d && (a <= 0x8d61 || a >= 0x8d6c)) {
            /* $8D5D keeps a player between camera+48 and camera+193 (ADDD #$00C1 / ADDD #$0030): the 4:3 view, minus the
               scroll zone. While the camera is held (see cam_held: a fight before the level moves on) that side is widened
               to the picture, with the arcade's distances from its edges (63 px on the right, 48 on the left, so enemies
               coming at a player from outside still stand in the picture): the players can use the whole picture. After a lock the bound goes back to the arcade's as the
               camera moves away: on the right it stays where the picture's edge was (the camera scrolls on towards a
               player out there and catches up), on the left it follows the camera at half its speed. Nobody is snapped. */
            int rmax, lmin, cx = d->ram[0x3c] << 8 | d->ram[0x3d], n;
            edge_geom(d, &rmax, &lmin);
            int r1 = (d->ram[0x3a6] << 8 | d->ram[0x3a7]) - cx, r2 = (d->ram[0x404] << 8 | d->ram[0x405]) - cx;
            int act1 = d->ram[0x3a2] & 0x80, act2 = d->ram[0x400] & 0x80;
            if (a <= 0x8d61) {
                int wide = rmax - 24 - 63 > 0xc1 ? rmax - 24 - 63 : 0xc1;   /* picture edge rmax-24 */
                int held = cam_held(d, 1);
                if (held) { d->lock_rcam = cx; d->lock_rrel = -1; }
                if (d->lock_rcam != LOCK_NONE && cx < d->lock_rcam) d->lock_rcam = LOCK_NONE;
                if (!held && d->lock_rcam != LOCK_NONE && d->lock_rrel < 0) {   /* the lock has just ended */
                    int m = 0xc1; if (act1 && r1 > m) m = r1; if (act2 && r2 > m) m = r2;
                    d->lock_rrel = m;
                }
                n = d->lock_rcam == LOCK_NONE ? 0xc1 : wide - (cx - d->lock_rcam);
                if (!held && d->lock_rcam != LOCK_NONE && d->lock_rrel >= 0 && n > d->lock_rrel) n = d->lock_rrel;
                if (n <= 0xc1) { n = 0xc1; d->lock_rcam = LOCK_NONE; }
                if (n > wide) n = wide;
            } else {
                int wide = lmin + 24 + 48 < 0x30 ? lmin + 24 + 48 : 0x30;   /* picture edge lmin+24 */
                int held = cam_held(d, 0);
                if (held) { d->lock_lcam = cx; d->lock_lrel = LOCK_HELD; }
                if (d->lock_lcam != LOCK_NONE && cx < d->lock_lcam) d->lock_lcam = LOCK_NONE;
                if (!held && d->lock_lcam != LOCK_NONE && d->lock_lrel == LOCK_HELD) {   /* the lock has just ended */
                    int m = 0x30; if (act1 && r1 < m) m = r1; if (act2 && r2 < m) m = r2;
                    d->lock_lrel = m;
                }
                n = d->lock_lcam == LOCK_NONE ? 0x30 : wide + (cx - d->lock_lcam) / 2;
                if (!held && d->lock_lcam != LOCK_NONE && d->lock_lrel <= 0x30 && n < d->lock_lrel) n = d->lock_lrel;
                if (n >= 0x30) { n = 0x30; d->lock_lcam = LOCK_NONE; }
                if (n < wide) n = wide;
            }
            if (cx + n < 0) n = -cx;
            return (uint8_t)((a & 1) ? n : n >> 8);   /* operands at $8D60/1 and $8D6C/D, high byte first */
        }
        return d->rom_main[a];
    }
    if (a >= 0x4000) {
        const uint8_t *r = &d->rom_main[0x10000 + d->bank * 0x4000 + (a - 0x4000)];
        if (d->edge_spawn && d->bank == 0 && d->cpu.pc == 0x62a5 && a == (uint16_t)(d->cpu.y + 3)) return edge_wake(d, r);
        if (d->edge_spawn && d->bank == 1 && (a == 0x604b || a == 0x604c || a == 0x646d || a == 0x646e || a == 0x4924 || a == 0x4925)) {
            int cx = d->ram[0x3c] << 8 | d->ram[0x3d], rmax, lmin, n;
            edge_geom(d, &rmax, &lmin);
            if (a <= 0x4925) {
                /* $4921: an enemy leaving on the left is removed at camera-16, in the margin: wait until it is 16 px
                   past the picture's edge (not below camera 0, where the unsigned test would remove it at once) */
                n = lmin + 8 < -16 ? lmin + 8 : -16;
                if (cx + n < 0) n = -cx;
            } else if (a <= 0x604c) {
                /* $6033: width of the view for the walk-back test (see the <$3C read at pc $6043) */
                int l = cam_held(d, 0) && lmin + 24 < 0 ? lmin + 24 : 0, r = cam_held(d, 1) && rmax - 24 > 256 ? rmax - 24 : 256;
                if (cx + l < 0) l = -cx;
                n = r - l;
            } else {
                /* $646A: an enemy landing (thrown, knocked down) past camera+272 is put back at camera+272: while the
                   camera is held on the right, 16 px past the picture's edge */
                n = cam_held(d, 1) && rmax - 8 > 0x110 ? rmax - 8 : 0x110;
            }
            return (uint8_t)(a == 0x604b || a == 0x646d || a == 0x4924 ? n >> 8 : n);   /* operand high bytes: $604B, $646D, $4924 */
        }
        if (d->edge_spawn && d->bank == 1 && (a == 0x606a || a == 0x606b)) {
            /* $6033 (bank 1): a character more than 64 px outside the 4:3 view is deleted: only once it is off the picture */
            int n = -EDGE_LMIN + 16;                            /* the widest picture: see EDGE_RMAX */
            return (uint8_t)(a == 0x606a ? n >> 8 : n);
        }
        if (d->edge_spawn && d->bank == 0 && a >= 0x46b2 && a <= 0x46c1 && (a <= 0x46b3 || a >= 0x46c0)) {
            /* $46A3, the game's "is this character on screen" test: X from camera-32 to camera+288. Widened. */
            int n = a <= 0x46b3 ? -EDGE_LMIN + 16 : EDGE_RMAX + 16; /* the widest picture: see EDGE_RMAX */
            return (uint8_t)((a & 1) ? n : n >> 8);
        }
        if (d->edge_spawn && d->bank == 5 && a >= 0x53aa && a <= 0x53b5 && (a <= 0x53ab || a >= 0x53b4)) {
            /* $53A7: a player more than 32 px outside the arcade view (X < camera-32 or > camera-32+$140) is taken off
               and dropped back in at the middle. Widened to 32 px outside the picture (the players may be in the margins,
               see $8D60). The left offset is kept from going below camera 0, where the game would skip the test (BMI). */
            int rmax, lmin, cx = d->ram[0x3c] << 8 | d->ram[0x3d];
            edge_geom(d, &rmax, &lmin);
            int lo = lmin + 24 - 32, hi = rmax - 24 + 32;
            if (lo > -32) lo = -32;
            if (hi < 288) hi = 288;
            if (cx + lo < 0) lo = cx >= 32 ? -cx : -32;
            int n = a <= 0x53ab ? lo : hi - lo;
            return (uint8_t)((a & 1) ? n : n >> 8);
        }
        if (d->edge_spawn && d->bank == 5 && a >= 0x5a52 && a <= 0x5c75) { int v = edge_prop(d, a); if (v >= 0) return (uint8_t)v; }
        return *r;
    }
    switch (a) {
    case 0x3800: return d->in0;
    case 0x3801: return d->in1;
    case 0x3802: return (uint8_t)((d->in_extra & 0x07) | (d->vblank ? 0x08 : 0) | (sub_suspended(d) ? 0 : 0x10) | 0xe0);
    case 0x3803: return d->dsw0;
    case 0x3804: return d->dsw1;
    }
    if (a >= 0x380b && a <= 0x380f) { int_ack(d, a - 0x380b, 0xff); return 0xff; }
    return 0xff;
}
static void main_wr(void *ctx, uint16_t a, uint8_t v) {
    Dd *d = ctx;
    if (a < 0x1000) {
        if (d->edge_spawn && d->cpu.pc == 0x630f && d->bank == 0 && a >= 0x3b9 && (a - 0x3b9) % 0x55 == 0 && a < 0x3b9 + 10 * 0x55) {
            int x = d->ram[a - 1] << 8 | v, cx = d->ram[0xa46] << 8 | d->ram[0xa47], rel = x - cx, rmax, lmin;
            edge_geom(d, &rmax, &lmin);
            if (rel > 256 && rel < rmax) x = cx + rmax;
            else if (rel < 0 && rel > lmin) {
                /* not below world 0: the game's X tests are unsigned, so an enemy at X < 0 counts as far off to the
                   right, never acts and never comes in, and a camera lock waiting for it to be beaten never ends (this
                   happened at the first fight of mission 1, camera 212, with an enemy placed at camera 102 - 110) */
                x = cx + lmin;
                if (x < 0) x = 0;
            }
            d->ram[a - 1] = (uint8_t)(x >> 8); v = (uint8_t)x;
        }
        if (d->edge_spawn && d->cpu.pc == 0x633a && d->bank == 0 && a >= 0x3fe && (a - 0x3fe) % 0x55 == 0 && a < 0x3fe + 10 * 0x55
            && (v & 0x80) && !(d->ram[a] & 0x80) && !d->ram[a - 0x4a + 0x45]) {
            /* a waiting enemy wakes up already inside the widescreen margin (its wave was loaded with the camera past its
               wake-up distance): move it out to the edge, as if it had been woken there */
            uint8_t *e = &d->ram[a - 0x4a];
            int x = e[4] << 8 | e[5], cx = d->ram[0xa46] << 8 | d->ram[0xa47], rel = x - cx, rmax, lmin;
            edge_geom(d, &rmax, &lmin);
            if (rel > 256 + 16 && rel < rmax) { x = cx + rmax; e[4] = (uint8_t)(x >> 8); e[5] = (uint8_t)x; }
        }
        if (d->edge_spawn && (d->cpu.pc == 0xe186 || d->cpu.pc == 0x8cf6) && (a == 0x3da || a == 0x3db || a == 0x438 || a == 0x439)) {
            /* $E174 / $8CE9 store a player's position in the arcade view as 8.8 (+$38), from the low bytes only, so a
               player standing in a widescreen margin (allowed during camera locks, see $8D60 in main_rd) wraps round, and
               the scroll code ($E2ED: <$40 scroll left, >=$C0 scroll right) would scroll the wrong way. Saturate it. */
            const uint8_t *p = &d->ram[a & ~1] - 0x38;
            int rel = (p[4] << 8 | p[5]) - (d->ram[0x3c] << 8 | d->ram[0x3d]);
            if (rel < 0) v = 0; else if (rel > 255) v = (a & 1) ? 0 : 0xff;
        }
        if (d->edge_spawn && opening_scene(d) && a >= 0x3b9 && (a - 0x3b9) % 0x55 == 0 && a < 0x3b9 + 10 * 0x55) {
            int x = d->ram[a - 1] << 8 | v, cx = d->ram[0xa46] << 8 | d->ram[0xa47];
            if (x - cx > 470 && x - cx < 0x4000) { x = cx + 470; d->ram[a - 1] = (uint8_t)(x >> 8); v = (uint8_t)x; }
        }
        d->ram[a] = v; return;
    }
    if (a < 0x1400) { d->pal[a - 0x1000] = v; pal_dirty = 1; return; }
    if (a < 0x1800) return;
    if (a < 0x2000) { d->fgram[a - 0x1800] = v; return; }
    if (a < 0x2800) { if (sub_suspended(d)) d->comram[a & 0x1ff] = v; return; }
    if (a < 0x3000) { d->sprram[a - 0x2800] = v; return; }
    if (a < 0x3800) { d->bgram[a - 0x3000] = v; return; }
    switch (a) {
    case 0x3808: {
        d->scrollx = (d->scrollx & 0xff) | ((v & 1) << 8);
        d->scrolly = (d->scrolly & 0xff) | ((v & 2) << 7);
        d->flip = !(v & 0x04);
        int rst = !(v & 0x08);
        if (rst && !d->sub_reset) m6801_reset(&d->sub);
        if (!rst && d->sub_reset) { m6801_reset(&d->sub); d->t_sub = d->t_main; }
        d->sub_reset = rst;
        int halt = (v & 0x10) ? 1 : 0;
        if (!halt && d->sub_halt && d->t_sub < d->t_main) d->t_sub = d->t_main;
        d->sub_halt = halt;
        d->bank = (v & 0xe0) >> 5;
        return;
    }
    case 0x3809: d->scrollx = (d->scrollx & 0x100) | v; return;
    case 0x380a: d->scrolly = (d->scrolly & 0x100) | v; return;
    }
    if (a >= 0x380b && a <= 0x380f) int_ack(d, a - 0x380b, v);
}

/* =========================================================== sound CPU bus == */
static uint8_t snd_rd(void *ctx, uint16_t a) {
    Dd *d = ctx;
    if (a < 0x1000) return d->sndram[a];
    if (a == 0x1000) { m6809_set_irq(&d->snd, 0); return d->soundlatch; }
    if (a == 0x1800) return (uint8_t)(d->msm[0].idle | (d->msm[1].idle << 1));
    if (a == 0x2800 || a == 0x2801) { sound_sync(d, d->snd.cycles); return ymw_read(d->ym, a & 1); }
    if (a >= 0x8000) return d->rom_snd[a - 0x8000];
    return 0xff;
}
static void snd_wr(void *ctx, uint16_t a, uint8_t v) {
    Dd *d = ctx; uint64_t now = d->snd.cycles;
    if (a < 0x1000) { d->sndram[a] = v; return; }
    if (a == 0x2800 || a == 0x2801) { sound_sync(d, now); ymw_write(d->ym, a & 1, v); ym_poll(d, now); return; }
    if (a >= 0x3800 && a <= 0x3807) {
        Msm *m = &d->msm[a & 1];
        switch ((a & 7) >> 1) {
        case 0: m->idle = 0; m->reset = 0; break;
        case 1: m->end = (uint32_t)(v & 0x7f) << 9; break;
        case 2: m->pos = (uint32_t)(v & 0x7f) << 9; break;
        case 3: m->idle = 1; m->reset = 1; break;
        }
    }
}

/* ================================================================== video ==== */
static int gbit(const uint8_t *p, long bit) { return (p[bit >> 3] >> (7 - (bit & 7))) & 1; }
static void decode_gfx(uint8_t *out, const uint8_t *region, int w, int h, int count, const long *pl, const long *xo, const long *yo, long inc) {
    for (int n = 0; n < count; n++)
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            long b = (long)n * inc + xo[x] + yo[y]; int pix = 0;
            for (int p = 0; p < 4; p++) pix = (pix << 1) | gbit(region, b + pl[p]);
            out[(n * h + y) * w + x] = (uint8_t)pix;
        }
}
static void build_gfx(Dd *d, const DdRoms *rm) {
    static const long cpl[4] = { 0, 2, 4, 6 }, cxo[8] = { 1, 0, 65, 64, 129, 128, 193, 192 }, cyo[8] = { 0, 8, 16, 24, 32, 40, 48, 56 };
    decode_gfx(d->g_chars, rm->chars, 8, 8, 1024, cpl, cxo, cyo, 32 * 8);
    for (int n = 0; n < 1024; n++) { int z = 0; for (int k = 0; k < 64; k++) z += d->g_chars[n * 64 + k] == 0; char_solid[n] = (z == 0); }
    long txo[16], tyo[16];
    for (int i = 0; i < 16; i++) { txo[i] = (i >> 2) * 128 + (3 - (i & 3)); tyo[i] = i * 8; }
    uint8_t *buf = malloc(0x80000);
    for (int i = 0; i < 8; i++) memcpy(buf + i * 0x10000, rm->sprites[i], 0x10000);
    long spl[4] = { 0x40000L * 8 + 0, 0x40000L * 8 + 4, 0, 4 };
    decode_gfx(d->g_sprites, buf, 16, 16, 4096, spl, txo, tyo, 64 * 8);
    for (int i = 0; i < 4; i++) memcpy(buf + i * 0x10000, rm->tiles[i], 0x10000);
    long tpl[4] = { 0x20000L * 8 + 0, 0x20000L * 8 + 4, 0, 4 };
    decode_gfx(d->g_tiles, buf, 16, 16, 2048, tpl, txo, tyo, 64 * 8);
    for (int n = 0; n < 2048; n++) { int p = d->g_tiles[n * 256], k = 1; while (k < 256 && d->g_tiles[n * 256 + k] == p) k++; tile_flat[n] = (int16_t)(k == 256 ? p : -1); }
    free(buf);
}

/* The whole game world is one fixed grid of 256x256 pages in ROM (the game's own lookup is $E7AB/$E872/$E898/$E8A4):
   $EA44 = width, height in pages, then one byte per page (bits 7-5 select a list at $EC24, bits 4-0 the entry); that gives
   a slot whose word at $EC66 holds the ROM bank (bits 7-5) and the 512-byte page number in that bank. A page is 16x16 tiles,
   2 bytes each, rows stored top (high world Y) first. World tile (tx, ty): tx grows right, ty grows UP.
   Returns 0 when the tile is outside the world or on an empty page, else 1 + the page's set (bits 7-5), which is the mission
   it belongs to: missions sit next to each other in the world but each has its own palette. */
static int rom16(Dd *d, int a) { return d->rom_main[a] << 8 | d->rom_main[a + 1]; }
int dd_world_tile(Dd *d, int tx, int ty, int *attr, int *code) {
    int w = d->rom_main[0xea44], h = d->rom_main[0xea45], px = tx >> 4, py = ty >> 4;
    if (tx < 0 || ty < 0 || px >= w || py >= h) return 0;
    int e = d->rom_main[0xea46 + w * (h - 1 - py) + px];
    if (!e) return 0;                                       /* empty page: nothing there */
    int slot = d->rom_main[rom16(d, 0xec24 + (e >> 5) * 2) + (e & 0x1f)];
    int wd = rom16(d, 0xec66 + slot * 2), bank = (wd >> 13) & 7;
    long base = 0x10000L + bank * 0x4000L + (wd & 0xff) * 512L + (((tx & 15) + ((15 - (ty & 15)) << 4)) * 2);
    if (base + 1 >= (long)sizeof d->rom_main) return 0;
    int a = d->rom_main[base];
    *attr = ((a & 0xf0) >> 1) | (a & 7); *code = d->rom_main[base + 1];
    return 1 + (e >> 5);
}

/* A map tile the margins may show: it belongs to the view's mission, or its page has been on screen during it. */
static int margin_tile(Dd *d, int tx, int ty, int *at, int *code) {
    int s = dd_world_tile(d, tx, ty, at, code);
    return s && (s == d->wide_set || d->page_ok[ty >> 4][tx >> 4]);
}

static void update_palette(Dd *d) {
    for (int i = 0; i < 512; i++) {
        int lo = d->pal[i], hi = d->pal[0x200 + i];
        pal_rgb[i] = ((uint32_t)((lo & 0xf) * 17) << 16) | ((uint32_t)((lo >> 4) * 17) << 8) | (uint32_t)((hi & 0xf) * 17);
    }
    pal_dirty = 0;
}

/* Widescreen layout, once per frame. The margins show the level map only when the arcade view itself is showing it
   (not on the title, story or score screens). Near the end of the world, or of a part of it with nothing beside it,
   the wide window slides instead of showing empty space: the arcade view moves off centre, the text layer stays centred. */
static int world_check(Dd *d, int sx, int y, int *tx, int *ty, int *t) {
    int my = (y + 8 + d->scrolly) & 511, mx = (sx + d->scrollx) & 511, col = mx >> 4, row = my >> 4;
    *t = (col & 0x0f) | ((row & 0x0f) << 4) | ((col & 0x10) << 4) | ((row & 0x10) << 5);
    *tx = (nearest(d->scrollx, cam_x(d), 512) + sx) >> 4;
    *ty = nearest(31 - row, (cam_y(d) >> 4) + 7, 32);
    return 0;
}
static int column_holes(Dd *d, int tx, const int *tys, int n, int behind) {   /* rows of this column the margins can't fill */
    int at, code, k = 0, black[16], unseen[16];
    for (int i = 0; i < n; i++) {
        black[i] = 0; unseen[i] = 0;
        if (!margin_tile(d, tx, tys[i], &at, &code)) { k++; continue; }
        int f = tile_flat[code | (at & 7) << 8], pen = 256 + ((at >> 3) & 7) * 16 + f;
        black[i] = f >= 0 && !(d->pal[pen] | (d->pal[0x200 + pen] & 0x0f));
        unseen[i] = black[i] && !d->tver[tys[i] * DD_OVL_W + tx];
    }
    if (k == 0) { int b = 0; for (int i = 0; i < n; i++) b += black[i]; if (b == n) return n; }   /* all black: past the end of a room */
    /* Behind the camera, solid black running in from the top or bottom edge that the arcade view never showed is map the
       game never uses (below a cliff path): count it as empty. Ahead it may be a pit or a dark corner still to come. */
    if (behind) {
        int top = 0, bot = 0;
        while (top < n && unseen[top]) top++;
        while (bot < n - top && unseen[n - 1 - bot]) bot++;
        if (top >= 2) k += top;
        if (bot >= 2) k += bot;
    }
    return k > n ? n : k;
}
/* Where the arcade view sits in a W-wide picture (left offset), from the level map and the scenery memory only. Pure:
   also used by the edge-spawn option while the game runs. */
static int layout_target(Dd *d, int W, int *world, int *set) {
    int m = W - 256, tys[15], match = 0, total = 0;
    for (int r = 0; r < 15; r++) {
        int y = r < 14 ? r * 16 + 8 : 231, tx, ty, t, at, code;
        for (int c = 0; c < 16; c++) {
            world_check(d, c * 16 + 8, y, &tx, &ty, &t);
            total++;
            if (dd_world_tile(d, tx, ty, &at, &code) && at == d->bgram[t * 2] && code == d->bgram[t * 2 + 1]) match++;
        }
        tys[r] = ty;
    }
    *world = match * 2 > total; *set = -1;              /* -1: not looked up */
    if (!*world) return m / 2;
    int cx = nearest(d->scrollx, cam_x(d), 512), at, code;
    *set = dd_world_tile(d, (cx + 128) >> 4, tys[7], &at, &code);      /* the mission the view is in */
    if (!*set) { *world = 0; return m / 2; }
    int keep = d->wide_set; d->wide_set = *set;            /* margin_tile() checks pages against it */
    /* Where the map of this mission runs out beside the view (level ends, other missions' pages, empty pages), slide the
       wide window: of all its positions take the one showing the fewest empty margin pixels, the most centred of those. */
    static int hole[2 * DD_WIDE_MAX + 32], acc[2 * DD_WIDE_MAX + 33];
    int x0 = cx - m;                                       /* hole[i]: empty rows at world x = x0 + i, for the margins */
    for (int i = 0, T = -99999, h = 0; i < m; i++) { int x = x0 + i; if ((x >> 4) != T) { T = x >> 4; h = column_holes(d, T, tys, 15, 1); } hole[i] = h; }
    for (int i = 0, T = -99999, h = 0; i < m; i++) { int x = cx + 256 + i; if ((x >> 4) != T) { T = x >> 4; h = column_holes(d, T, tys, 15, 0); } hole[m + i] = h; }
    acc[0] = 0;
    for (int i = 0; i < 2 * m; i++) acc[i + 1] = acc[i] + hole[i];
    int best = m / 2, bestv = 1 << 30;
    for (int left = 0; left <= m; left++) {
        int v = (acc[m] - acc[m - left]) + (acc[m + (m - left)] - acc[m]);      /* left margin: x0+m-left..; right: m-left px */
        if (v < bestv || (v == bestv && abs(left - m / 2) < abs(best - m / 2))) { bestv = v; best = left; }
    }
    d->wide_set = keep;
    return best;
}
static void wide_layout(Dd *d, int W) {
    int prev = d->wide_left, was = d->wide_world, world, set;
    int best = layout_target(d, W, &world, &set);
    d->wide_world = world; if (set >= 0) d->wide_set = set;
    if (!world) { d->wide_left = (W - 256) / 2; return; }
    if (was && prev >= 0 && prev <= W - 256 && abs(best - prev) > 6) best = prev + (best > prev ? 6 : -6);  /* ease big jumps */
    d->wide_left = best;
}

/* Run-time scenery changes, once per frame (whether or not widescreen is on, so save states don't depend on it).
   Only background tiles the arcade view fully shows are trusted (not the 8-pixel border the game masks). */
static void ovl_clear(Dd *d) { if (d->ovl_count) memset(d->ovl, 0, sizeof d->ovl); d->ovl_count = 0; memset(d->page_ok, 0, sizeof d->page_ok); memset(d->tver, 0, sizeof d->tver); }
static void ovl_update(Dd *d) {
    int cx = cam_x(d), cy = cam_y(d), wx = nearest(d->scrollx, cx, 512);
    int x0 = (16 - ((d->scrollx) & 15)) & 15, y0 = (16 - ((8 + d->scrolly) & 15)) & 15;
    int match = 0, total = 0, at, code;
    for (int pass = 0; pass < 2; pass++) {
        for (int y = y0; y + 15 < 232; y += 16) {
            if (y < 8) continue;
            int my = (y + 8 + d->scrolly) & 511, row = my >> 4;
            int ty = nearest(31 - row, (cy >> 4) + 7, 32);
            for (int x = x0; x + 15 < 248; x += 16) {
                if (x < 8) continue;
                int mx = (x + d->scrollx) & 511, col = mx >> 4;
                int t = (col & 0x0f) | ((row & 0x0f) << 4) | ((col & 0x10) << 4) | ((row & 0x10) << 5);
                int tx = (wx + x) >> 4, s = dd_world_tile(d, tx, ty, &at, &code);
                int ra = d->bgram[t * 2], rc = d->bgram[t * 2 + 1], same = s && at == ra && code == rc;
                if (pass == 0) { total++; match += same; continue; }
                if (s) d->tver[ty * DD_OVL_W + tx] = (uint16_t)d->psnap_id;
                if (same && s != d->ovl_set) d->page_ok[ty >> 4][tx >> 4] = 1;
                if (!s || (s != d->ovl_set && !d->page_ok[ty >> 4][tx >> 4])) continue;
                uint32_t *o = &d->ovl[ty * DD_OVL_W + tx], v = same ? 0 : 0x10000u | (uint32_t)ra << 8 | (uint32_t)rc;
                if (*o != v && (!v || *o || d->ovl_count < DD_OVL_MAX)) { d->ovl_count += (v != 0) - (*o != 0); *o = v; }
            }
        }
        if (pass == 0) {
            if (!total || match * 2 <= total) { if (++d->ovl_idle >= 120) ovl_clear(d); return; }
            uint32_t cur[128];
            for (int i = 0; i < 128; i++) { int lo = d->pal[256 + i], hi = d->pal[0x200 + 256 + i]; cur[i] = (uint32_t)lo | (uint32_t)hi << 8; }
            if (!d->psnap_id || memcmp(cur, d->psnap[d->psnap_id & 255], sizeof cur)) { d->psnap_id++; memcpy(d->psnap[d->psnap_id & 255], cur, sizeof cur); }
            d->ovl_idle = 0;
            int set = dd_world_tile(d, (wx + 128) >> 4, (cy >> 4) + 7, &at, &code);
            if (!set) return;
            if (set != d->ovl_set || cx < d->ovl_lastcx - 256) { ovl_clear(d); d->ovl_set = set; }
            d->ovl_lastcx = cx;
        }
    }
}

/* Once per widescreen frame: which sprite entries may be drawn outside the arcade view (see Dd.spr_ok). */
static void sprite_reveal(Dd *d) {
    int16_t px[410], py[410]; uint8_t pseen[410]; int pn = d->spr_n, fresh = d->spr_fresh;
    memcpy(px, d->spr_x, sizeof px); memcpy(py, d->spr_y, sizeof py); memcpy(pseen, d->spr_seen, sizeof pseen);
    /* Objects the main CPU hands to the sub CPU ($2001: 8 bytes each, world X in bytes 2-3): their full X tells which
       side of the view a sprite with an ambiguous 9-bit X is on. */
    int obj[16], no = 0, cx = cam_x(d);
    for (int e = 0; e < 16; e++) {
        const uint8_t *c = &d->comram[1 + e * 8];
        if (!(c[0] | c[1] | c[2] | c[3] | c[4] | c[5])) continue;
        int rel = (c[2] << 8 | c[3]) - cx;
        if (rel > -300 && rel < 560) obj[no++] = rel;
    }
    /* raw positions */
    int n = 0, rx[410], ry[410], on[410];
    for (int i = 0; i + 4 < 0x800; i += 5, n++) {
        const uint8_t *q = &d->sprram[i]; int attr = q[1];
        on[n] = attr & 0x80;
        ry[n] = 232 - q[0] + ((attr & 1) << 8); rx[n] = 240 - q[4] + ((attr & 2) << 7);
    }
    /* A character is several pieces written one after another. Its pieces are grouped and the group gets one side, so a
       character is never split between the right margin and the left one. */
    for (int g0 = 0; g0 < n; ) {
        if (!on[g0]) { d->spr_x[g0] = -9999; d->spr_seen[g0] = 0; d->spr_ok[g0] = 1; g0++; continue; }
        int g1 = g0 + 1;
        while (g1 < n && on[g1] && abs(ry[g1] - ry[g1 - 1]) <= 48) {
            int dx = abs(rx[g1] - rx[g1 - 1]); if (dx > 256) dx = 512 - dx;     /* adjacent across the 9-bit wrap too */
            if (dx > 32) break;
            g1++;
        }
        /* reference: a piece already on the visible 4:3 range anchors the group */
        int anchor = -9999, wide = 0;
        for (int k = g0; k < g1; k++) { if (rx[k] < 256) anchor = rx[k]; else wide = 1; }
        int left = 0;                                     /* 1: the group's wide pieces are left of the view (X - 512) */
        if (wide) {
            int sx = 0, m = 0;
            for (int k = g0; k < g1; k++) if (rx[k] >= 256) { sx += rx[k]; m++; }
            sx /= m;
            if (anchor != -9999) left = abs((sx - 512) - anchor) < abs(sx - anchor);
            else {
                int orr = 1 << 20, ol = 1 << 20, c = sx + 8;  /* objects: authoritative when one side's is clearly nearer */
                for (int j = 0; j < no; j++) { int a = abs(obj[j] - c), b = abs(obj[j] - (c - 512)); if (a < orr) orr = a; if (b < ol) ol = b; }
                if (orr <= 40 && orr + 16 < ol) left = 0;
                else if (ol <= 40 && ol + 16 < orr) left = 1;
                else {
                    int dr = 1 << 20, dl = 1 << 20;           /* else the side the same pieces were on last frame */
                    for (int k = g0; k < g1; k++) {
                        if (rx[k] < 256) continue;
                        for (int j = 0; j < pn; j++) {
                            if (px[j] == -9999 || abs(py[j] - ry[k]) > 24) continue;
                            int a = abs(px[j] - rx[k]), b = abs(px[j] - (rx[k] - 512));
                            if (a < dr) dr = a;
                            if (b < dl) dl = b;
                        }
                    }
                    if (dr > 24 && dl > 24) { dr = orr; dl = ol; if (!no) dl = sx >= SPR_WRAP ? 0 : 1, dr = 1 - dl; }
                    left = dl < dr;
                }
            }
        }
        for (int k = g0; k < g1; k++) {
            int sx = rx[k] >= 256 && left ? rx[k] - 512 : rx[k], sy = ry[k];
            const uint8_t *q = &d->sprram[k * 5];
            int size = (q[1] & 0x30) >> 4, x0 = size >= 2 ? sx - 16 : sx, x1 = sx + 16;
            int seen = fresh || (x0 >= 0 && x1 <= 256);
            for (int j = 0; j < pn && !seen; j++)
                if (pseen[j] && abs(px[j] - sx) <= 20 && abs(py[j] - sy) <= 20) seen = 1;
            d->spr_x[k] = (int16_t)sx; d->spr_y[k] = (int16_t)sy; d->spr_seen[k] = (uint8_t)seen; d->spr_ok[k] = (uint8_t)seen;
        }
        g0 = g1;
    }
    d->spr_n = n; d->spr_fresh = 0;
}

/* One scanline 'W' pixels wide (W = 256 is the arcade view). Extra width shows more of the 512-pixel background map on
   both sides; sprites keep their positions; the text/HUD layer stays centred. */
static void render_line(Dd *d, int y, uint32_t *out, int W) {
    uint16_t pen[DD_WIDE_MAX];
    int off = W > 256 ? d->wide_left : 0, foff = (W - 256) / 2;
    /* background: 32x32 tiles of 16x16, scroll applied, row offset +8 (tilemap scrolldy -8) */
    int my = (y + 8 + d->scrolly) & 511;
    int wx0 = 0, ty = 0;
    if (off > 0 || W > 256) {                         /* widescreen: world position of this line */
        wx0 = nearest(d->scrollx, cam_x(d), 512) - off;
        ty = nearest(31 - (my >> 4), (cam_y(d) >> 4) + 7, 32);
    }
    const uint32_t *snp[DD_WIDE_MAX];                /* margin pixels: colours the tile last had on screen (NULL = live) */
    for (int x = 0; x < W; x++) {
        int mx = (x - off + d->scrollx) & 511;
        snp[x] = 0;
        int col = mx >> 4, row = my >> 4;
        int t = (col & 0x0f) | ((row & 0x0f) << 4) | ((col & 0x10) << 4) | ((row & 0x10) << 5);
        int at = d->bgram[t * 2], code = d->bgram[t * 2 + 1];
        if (x < off || x >= off + 256) {
            /* margin: the level map straight from ROM. (Background RAM outside the view can't be trusted: the game blanks
               or half-draws it, and only keeps the columns it is about to scroll in up to date.) */
            int tx = (wx0 + x) >> 4;
            if (!d->wide_world || !margin_tile(d, tx, ty, &at, &code)) {
                if (d->wide_world && y >= 8 && y < 232) d->wide_holes++;
                pen[x] = 0x1000; continue;
            }
            uint32_t o = d->ovl[ty * DD_OVL_W + tx];
            if (o) { at = (o >> 8) & 0xff; code = o & 0xff; }
            uint16_t age = (uint16_t)(d->psnap_id - d->tver[ty * DD_OVL_W + tx]);
            if (d->tver[ty * DD_OVL_W + tx] && age && age < 255) snp[x] = d->psnap[d->tver[ty * DD_OVL_W + tx] & 255];
        }
        code |= (at & 7) << 8;
        int px = mx & 15, py = my & 15;
        if (at & 0x40) px = 15 - px;
        if (at & 0x80) py = 15 - py;
        pen[x] = (uint16_t)(256 + ((at >> 3) & 7) * 16 + d->g_tiles[code * 256 + py * 16 + px]);
    }
    /* sprites, in RAM order (later entries on top) */
    for (int i = 0; i + 4 < 0x800; i += 5) {
        const uint8_t *s = &d->sprram[i];
        int attr = s[1];
        if (!(attr & 0x80)) continue;
        int sy = 232 - s[0] + ((attr & 1) << 8);
        if (y < sy - 16 || y >= sy + 16) continue;
        int sx = 240 - s[4] + ((attr & 2) << 7);
        if (W > 256 && sx >= 256 && d->spr_x[i / 5] < 0) sx -= 512;     /* widescreen: 9-bit X wraps to the left (see sprite_reveal) */
        int size = (attr & 0x30) >> 4, fx = attr & 8, fy = attr & 4;
        int color = (s[2] >> 4) & 7;
        int which = (s[3] | ((s[2] & 0x0f) << 8)) & ~size;
        int px[4], py[4], ord[4], n = 0;
        switch (size) {
        case 0: px[0] = sx; py[0] = sy; ord[0] = 0; n = 1; break;
        case 1: px[0] = sx; py[0] = sy - 16; ord[0] = 0; px[1] = sx; py[1] = sy; ord[1] = 1; n = 2; break;
        case 2: px[0] = sx - 16; py[0] = sy; ord[0] = 0; px[1] = sx; py[1] = sy; ord[1] = 2; n = 2; break;
        default: px[0] = sx - 16; py[0] = sy - 16; ord[0] = 0; px[1] = sx - 16; py[1] = sy; ord[1] = 1;
                 px[2] = sx; py[2] = sy - 16; ord[2] = 2; px[3] = sx; py[3] = sy; ord[3] = 3; n = 4; break;
        }
        int clip0 = 0, clip1 = W;
        if (W > 256 && !d->spr_ok[i / 5] && !d->edge_spawn) { clip0 = off; clip1 = off + 256; }   /* not yet in view: keep it out of the margins */
        for (int k = 0; k < n; k++) {
            int ry = y - py[k];
            if (ry < 0 || ry >= 16) continue;
            const uint8_t *g = &d->g_sprites[((which + ord[k]) & 4095) * 256 + (fy ? 15 - ry : ry) * 16];
            for (int c = 0; c < 16; c++) {
                int x = px[k] + c + off;
                if (x < clip0 || x >= clip1) continue;
                int p = g[fx ? 15 - c : c];
                if (p) pen[x] = (uint16_t)(128 + color * 16 + p);
            }
        }
    }
    /* text layer: 32x32 chars of 8x8, not scrolled, row offset +8 */
    int fy = (y + 8) & 255;
    for (int x = 0; x < 256; x++) {
        int idx = ((fy >> 3) * 32 + (x >> 3)) * 2;
        int at = d->fgram[idx], code = (d->fgram[idx + 1] | ((at & 7) << 8)) & 1023;
        if (W > 256 && char_solid[code] && ((x >> 3) == 0 || (x >> 3) == 31 || (fy >> 3) == 1 || (fy >> 3) == 30)) continue;   /* the game's 8-pixel border mask */
        int p = d->g_chars[code * 64 + (fy & 7) * 8 + (x & 7)];
        if (p) pen[x + foff] = (uint16_t)((at >> 5) * 16 + p);
    }
    for (int x = 0; x < W; x++) {
        int p = pen[x];
        if (p == 0x1000) out[x] = 0;
        else if (snp[x] && p >= 256 && p < 384) { uint32_t c = snp[x][p - 256], lo = c & 0xff, hi = c >> 8; out[x] = ((lo & 0xf) * 17) << 16 | ((lo >> 4) * 17) << 8 | (hi & 0xf) * 17; }
        else out[x] = pal_rgb[p];
    }
}

static void draw_line(Dd *d, int y) {
    if (pal_dirty) update_palette(d);
    render_line(d, y, &d->fb[y * DD_W], DD_W);
    if (d->wide_n > DD_W) {
        int w = d->wide_n > DD_WIDE_MAX ? DD_WIDE_MAX : (d->wide_n & ~1);
        if (y == 0 && d->fbw_n != w) d->spr_fresh = 1;
        d->fbw_n = w;
        if (y == 0) { wide_layout(d, w); sprite_reveal(d); d->wide_holes = 0; }
        render_line(d, y, &d->fbw[y * w], w);
    } else d->fbw_n = 0;
}

/* ============================================================ scheduling ==== */
static int vcount(int L) { int v = L + 8; return v >= 0x100 ? ((v - 0x18) | 0x100) : v; }

static void video_line(Dd *d, int L) {
    if (L >= 1 && L <= DD_H) draw_line(d, L - 1);          /* line L-1 is finished at the start of line L */
    d->vblank = (L >= DD_H);
    int v = vcount(L), vp = vcount(L ? L - 1 : DD_LINES - 1);
    if (v == 0xf8) m6809_set_nmi(&d->cpu, 1);
    if (!(vp & 8) && (v & 8)) m6809_set_firq(&d->cpu, 1);
}

static void process_events(Dd *d, uint64_t now) {
    for (;;) {
        uint64_t best = NEVER; int what = -1;
        if (d->line < DD_LINES) { best = d->frame_start + (uint64_t)d->line * DD_CLK_PER_LINE; what = 0; }
        if (d->ym_deadline[0] < best) { best = d->ym_deadline[0]; what = 1; }
        if (d->ym_deadline[1] < best) { best = d->ym_deadline[1]; what = 2; }
        for (int c = 0; c < 2; c++) {
            if (d->msm[c].next_toggle < best) { best = d->msm[c].next_toggle; what = 3 + c; }
            if (d->msm[c].capture_time < best) { best = d->msm[c].capture_time; what = 5 + c; }
        }
        if (what < 0 || best > now) return;
        switch (what) {
        case 0: video_line(d, d->line); d->line++; break;
        case 1: case 2: { int t = what - 1; d->ym_deadline[t] = NEVER; ymw_timer_expired(d->ym, t); ym_poll(d, best); } break;
        case 3: case 4: msm_toggle(d, what - 3, best); break;
        case 5: case 6: msm_capture(d, what - 5, best); break;
        }
    }
}

void dd_run_frame(Dd *d) {
    uint64_t frame_end = d->frame_start + DD_CLK_PER_FRAME;
    d->audio_count = 0;
    for (;;) {
        uint64_t now = d->t_main; int who = 0;
        if (d->t_sub < now) { now = d->t_sub; who = 1; }
        if (d->t_snd < now) { now = d->t_snd; who = 2; }
        if (now >= frame_end) break;
        process_events(d, now);
        if (who == 0)      { if (d->trace) d->trace(d); d->cpu.cycles = now; d->t_main += (uint64_t)m6809_step(&d->cpu) * 4; }
        else if (who == 1) {
            if (sub_suspended(d)) d->t_sub = d->t_main > now ? d->t_main : now + 4;
            else { d->sub.cycles = now; d->t_sub += (uint64_t)m6801_step(&d->sub) * 8; }
        }
        else               { d->snd.cycles = now; d->t_snd += (uint64_t)m6809_step(&d->snd) * 8; }
    }
    process_events(d, frame_end);
    sound_sync(d, frame_end);
    d->frame_start = frame_end; d->line = 0; d->frame_count++;
    ovl_update(d);
}

void dd_render_now(Dd *d) { pal_dirty = 1; d->spr_fresh = 1; for (int y = 0; y < DD_H; y++) draw_line(d, y); }
void dd_set_inputs(Dd *d, uint8_t p1, uint8_t p2, uint8_t extra) { d->in0 = (uint8_t)~p1; d->in1 = (uint8_t)~p2; d->in_extra = (uint8_t)~extra; }

void dd_reset(Dd *d) {
    memset(d->ram, 0, sizeof d->ram);
    d->bank = 0; d->scrollx = d->scrolly = 0; d->flip = 0;
    d->sub_reset = 1; d->sub_halt = 0; d->sub_port = 0xff;
    d->soundlatch = 0; d->ym_irq = 0;
    d->ym_deadline[0] = d->ym_deadline[1] = NEVER;
    ymw_reset(d->ym);
    for (int c = 0; c < 2; c++) {
        memset(&d->msm[c], 0, sizeof d->msm[c]);
        d->msm[c].idle = 1; d->msm[c].reset = 1; d->msm[c].pending = -1;
        d->msm[c].next_toggle = MSM_HALF; d->msm[c].capture_time = NEVER;
    }
    d->t_main = d->t_sub = d->t_snd = 0; d->frame_start = 0; d->line = 0; d->vblank = 0;
    d->out_next = 250; d->ym_n = 1; d->ym_ta = 0; d->ym_tb = ym_time(1); d->ym_ya = d->ym_yb = 0; d->audio_count = 0;
    m6809_reset(&d->cpu);
    m6801_reset(&d->sub);
    m6809_reset(&d->snd);
    ovl_clear(d); d->ovl_set = 0; d->ovl_idle = 0; d->ovl_lastcx = 0;
    d->lock_rcam = d->lock_lcam = LOCK_NONE; d->lock_rrel = -1; d->lock_lrel = LOCK_HELD;
    d->spr_fresh = 1;
    pal_dirty = 1;
}

int dd_init(Dd *d, const DdRoms *rm) {
    memset(d, 0, sizeof *d);
    if (!diff_ready) msm_tables();
    memcpy(d->rom_main + 0x8000, rm->main[0], 0x8000);
    for (int i = 0; i < 3; i++) memcpy(d->rom_main + 0x10000 + i * 0x8000, rm->main[1 + i], 0x8000);
    memcpy(d->rom_sub, rm->sub, 0x4000);
    memcpy(d->rom_snd, rm->sound, 0x8000);
    for (int i = 0; i < 2; i++) memcpy(d->adpcm_rom[i], rm->adpcm[i], 0x10000);
    build_gfx(d, rm);
    d->dsw0 = 0xff; d->dsw1 = 0xff; d->gain = 1.0f;
    dd_set_inputs(d, 0, 0, 0);
    d->cpu.rd = main_rd; d->cpu.wr = main_wr; d->cpu.ctx = d;
    d->sub.rd = sub_rd; d->sub.wr = sub_wr; d->sub.port6_w = sub_port6_w; d->sub.ctx = d;
    d->snd.rd = snd_rd; d->snd.wr = snd_wr; d->snd.ctx = d;
    d->ym = ymw_create(ym_irq_cb, d);
    dd_reset(d);
    return 0;
}

/* ----------------------------------------------------------------- save states */
#define YM_STATE_CAP 8192
#define OVL_CHUNK_MAX (20 + 168 + DD_OVL_MAX * 5 + 20)
int dd_state_max(void) { return (int)offsetof(Dd, state_end) + 8 + YM_STATE_CAP + OVL_CHUNK_MAX; }
int dd_save_state(Dd *d, uint8_t *buf) {
    int n = (int)offsetof(Dd, state_end);
    memcpy(buf, d, n);
    int yn = ymw_save(d->ym, buf + n + 8, YM_STATE_CAP);
    if (yn > YM_STATE_CAP) return 0;
    memcpy(buf + n, &yn, 4); memcpy(buf + n + 4, &n, 4);
    /* extra chunk: run-time scenery ("OVL2", set, idle, lastcx, count, 6x28 page flags, then x16 y8 attr8 code8 each) */
    uint8_t *o = buf + n + 8 + yn;
    int hdr[5] = { 0x324c564f, d->ovl_set, d->ovl_idle, d->ovl_lastcx, 0 }, k = 0;
    memcpy(o + 20, d->page_ok, 168);
    uint8_t *e = o + 20 + 168;
    for (int i = 0; i < DD_OVL_W * DD_OVL_H; i++) if (d->ovl[i]) {
        e[0] = (uint8_t)(i % DD_OVL_W); e[1] = (uint8_t)((i % DD_OVL_W) >> 8); e[2] = (uint8_t)(i / DD_OVL_W);
        e[3] = (uint8_t)(d->ovl[i] >> 8); e[4] = (uint8_t)d->ovl[i]; e += 5; k++;
    }
    hdr[4] = k; memcpy(o, hdr, 20);
    int lk[5] = { 0x314b434c, d->lock_rcam, d->lock_lcam, d->lock_rrel, d->lock_lrel };   /* "LCK1": camera locks (main_rd $8D60) */
    memcpy(e, lk, 20);
    return n + 8 + yn + 20 + 168 + k * 5 + 20;
}
int dd_load_state(Dd *d, const uint8_t *buf, int len) {
    int n = (int)offsetof(Dd, state_end), hn, yn;
    if (len < n + 8) return 0;
    memcpy(&yn, buf + n, 4); memcpy(&hn, buf + n + 4, 4);
    if (hn != n || yn < 0 || len < n + 8 + yn) return 0;
    M6809 c = d->cpu, s = d->snd; M6801 b = d->sub; YmW *ym = d->ym;
    memcpy(d, buf, n);
    d->cpu.rd = c.rd; d->cpu.wr = c.wr; d->cpu.ctx = c.ctx;
    d->snd.rd = s.rd; d->snd.wr = s.wr; d->snd.ctx = s.ctx;
    d->sub.rd = b.rd; d->sub.wr = b.wr; d->sub.port6_w = b.port6_w; d->sub.ctx = b.ctx;
    d->ym = ym;
    ymw_load(d->ym, buf + n + 8, yn);
    d->audio_count = 0;
    d->ovl_count = 1; ovl_clear(d); d->ovl_set = 0; d->ovl_idle = 0; d->ovl_lastcx = 0;
    d->lock_rcam = d->lock_lcam = LOCK_NONE; d->lock_rrel = -1; d->lock_lrel = LOCK_HELD;
    int hdr[5], rest = len - (n + 8 + yn);
    const uint8_t *o = buf + n + 8 + yn;
    if (rest >= 20 + 168) {                             /* older saves have no scenery chunk */
        memcpy(hdr, o, 20);
        if (hdr[0] == 0x324c564f && hdr[4] >= 0 && rest >= 20 + 168 + hdr[4] * 5) {
            d->ovl_set = hdr[1]; d->ovl_idle = hdr[2]; d->ovl_lastcx = hdr[3];
            memcpy(d->page_ok, o + 20, 168);
            for (int k = 0; k < hdr[4]; k++) {
                const uint8_t *e = o + 20 + 168 + k * 5;
                int x = e[0] | e[1] << 8, y = e[2];
                if (x < DD_OVL_W && y < DD_OVL_H && d->ovl_count < DD_OVL_MAX) { d->ovl[y * DD_OVL_W + x] = 0x10000u | (uint32_t)e[3] << 8 | e[4]; d->ovl_count++; }
            }
            int lk[5], at = 20 + 168 + hdr[4] * 5;
            if (rest >= at + 20) { memcpy(lk, o + at, 20); if (lk[0] == 0x314b434c) { d->lock_rcam = lk[1]; d->lock_lcam = lk[2]; d->lock_rrel = lk[3]; d->lock_lrel = lk[4]; } }
        }
    }
    dd_render_now(d);
    return 1;
}
