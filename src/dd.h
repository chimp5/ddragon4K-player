/* Technos "Double Dragon" (1987, US set "ddragonu") arcade hardware emulation.
 * Hardware description derived from the MAME ddragon driver (BSD-3-Clause; Philip Bennett, Carlos A. Lozano,
 * Rob Rosenbrock, Phil Stroffolino, Ernesto Corvi, David Haywood, R. Belmont). */
#ifndef DD_MACHINE_H
#define DD_MACHINE_H
#include <stdint.h>
#include "m6809.h"
#include "m6801.h"
#include "ym2151w.h"

#define DD_W 256
#define DD_H 240
#define DD_MASTER 12000000
#define DD_LINES 272
#define DD_CLK_PER_LINE 768
#define DD_CLK_PER_FRAME ((uint64_t)DD_LINES * DD_CLK_PER_LINE)     /* 208896 master clocks */
#define DD_FPS ((double)DD_MASTER / (double)DD_CLK_PER_FRAME)       /* 57.44 Hz */
#define DD_SAMPLE_RATE 48000
#define DD_MAX_FRAME_SAMPLES 900
#define DD_WIDE_MAX 512
#define DD_OVL_W (28 * 16)                    /* world size in tiles (the ROM map is 28 x 6 pages of 16 x 16) */
#define DD_OVL_H (6 * 16)
#define DD_OVL_MAX 4096                       /* most run-time scenery changes remembered */

/* inputs: bit set = pressed */
#define DD_RIGHT 0x01
#define DD_LEFT  0x02
#define DD_UP    0x04
#define DD_DOWN  0x08
#define DD_BTN1  0x10     /* punch */
#define DD_BTN2  0x20     /* kick */
#define DD_START1 0x40    /* in P1 port */
#define DD_START2 0x80
#define DD_COIN1 0x40     /* in P2 port */
#define DD_COIN2 0x80
#define DD_SERVICE 0x01   /* "extra" bits */
#define DD_P1_BTN3 0x02   /* jump */
#define DD_P2_BTN3 0x04

typedef struct DdRoms {
    const uint8_t *main[4];                  /* 21a-1-5.26 (fixed), 21j-2-3.25, 21a-3.24, 21a-4.23 (banked), 32 KB each */
    const uint8_t *sub;                      /* 21jm-0.ic55 (16 KB, HD63701 internal ROM) */
    const uint8_t *sound;                    /* 21j-0-1 (32 KB) */
    const uint8_t *chars;                    /* 21j-5 (32 KB) */
    const uint8_t *sprites[8];               /* 21j-a .. 21j-h (64 KB each) */
    const uint8_t *tiles[4];                 /* 21j-8 21j-9 21j-i 21j-j (64 KB each) */
    const uint8_t *adpcm[2];                 /* 21j-6, 21j-7 (64 KB each) */
} DdRoms;

typedef struct Msm {
    int reset, data, signal, step, vck, idle, pending;    /* pending: low nibble still to play (-1 = none) */
    uint32_t pos, end;
    uint64_t next_toggle, capture_time;
} Msm;

typedef struct Dd {
    /* ======== dynamic state: everything from here to 'state_end' is saved/restored ======== */
    M6809 cpu; M6801 sub; M6809 snd;
    YmW *ym;

    uint8_t ram[0x1000];                     /* 0x0000-0x0fff */
    uint8_t pal[0x400];                      /* 0x1000-0x13ff: low bytes 0x000-0x1ff, high bytes 0x200-0x3ff */
    uint8_t fgram[0x800];                    /* 0x1800-0x1fff */
    uint8_t comram[0x200];                   /* 0x2000-0x21ff main / 0x8000-0x81ff sub */
    uint8_t sprram[0x800];                   /* 0x2800-0x2fff */
    uint8_t bgram[0x800];                    /* 0x3000-0x37ff */
    uint8_t sndram[0x1000];
    int bank, scrollx, scrolly, flip;
    int sub_reset, sub_halt;                 /* sub CPU held in reset / halted by the main CPU */
    uint8_t sub_port;                        /* last port 6 value */

    uint8_t in0, in1, in_extra, dsw0, dsw1;

    uint8_t soundlatch;
    int ym_irq;
    uint64_t ym_deadline[2];
    Msm msm[2];

    /* scheduling (master clocks) */
    uint64_t t_main, t_sub, t_snd;
    uint64_t frame_start; int line;           /* next video line event to process */
    int vblank;

    /* audio generation */
    uint64_t out_next;                        /* time of next 48 kHz output sample */
    uint64_t ym_n;                            /* YM2151 samples generated so far */
    uint64_t ym_ta, ym_tb; int32_t ym_ya, ym_yb;
    char state_end[1];
    /* ======== static data / outputs (not part of save states) ======== */
    float gain;
    int audio_count;
    int16_t audio[DD_MAX_FRAME_SAMPLES];
    uint32_t fb[DD_W * DD_H];                 /* 0x00RRGGBB, arcade view */
    int frame_count;
    void (*trace)(struct Dd *d);              /* debug: called before every main-CPU instruction when set */
    int wide_n;                               /* >256: also render a widescreen view of this width into fbw */
    int fbw_n;                                /* width actually rendered into fbw (0 = none) */
    uint32_t fbw[DD_WIDE_MAX * DD_H];
    int wide_left, wide_world, wide_set;      /* widescreen: arcade view's offset in the wide picture; 1 = the view shows the level map; its mission + 1 */
    int wide_holes;                           /* debug: margin pixels with no level map in the last frame */
    /* Gameplay option (set by the front end, not saved in states): the width of the widescreen picture, 0 = off. Enemies wake
       up, or are placed, just past the edge of that picture instead of just past the arcade's 4:3 edge, so they walk in
       through the margins. */
    int edge_spawn;
    /* With edge_spawn: camera position at the last frame the camera was held at a right / left limit (LOCK_NONE = none),
       so the players' bounds go back to the arcade's gradually after a lock, and the furthest player position when it ended
       (-1 and 0x7fff = still locked). Kept in save states as an extra chunk. */
    int lock_rcam, lock_lcam, lock_rrel, lock_lrel;
    /* Sprites the game creates just outside the arcade view would pop into the margins: each sprite is followed from frame
       to frame and drawn outside the arcade view only once it has been fully inside it. */
    int spr_n, spr_fresh;
    int16_t spr_x[410], spr_y[410];
    uint8_t spr_seen[410], spr_ok[410];
    /* Scenery the game changes at run time (doors opening, walls broken through): the tiles the arcade view last showed
       where they differ from the ROM map, so the margins show them too. Kept in save states as an extra chunk. */
    uint32_t ovl[DD_OVL_H * DD_OVL_W];        /* 0 = as in ROM, else 0x10000 | attr << 8 | code */
    int ovl_count, ovl_set, ovl_idle, ovl_lastcx;
    uint8_t page_ok[6][28];                   /* pages of other missions the arcade view has shown during this one */
    /* The game reprograms background colours for the scenery ahead once the old scenery has left the arcade view, so the
       margins draw each tile in the colours it last had on screen: tver = palette snapshot it was last seen in. */
    uint16_t tver[DD_OVL_H * DD_OVL_W];
    uint32_t psnap[256][128];
    int psnap_id;

    uint8_t rom_main[0x30000];               /* 0x8000-0xffff fixed, banks at 0x10000 + k * 0x4000 */
    uint8_t rom_sub[0x4000];
    uint8_t rom_snd[0x8000];
    uint8_t adpcm_rom[2][0x10000];
    uint8_t g_chars[1024 * 64];
    uint8_t g_sprites[4096 * 256];
    uint8_t g_tiles[2048 * 256];
} Dd;

int  dd_init(Dd *d, const DdRoms *roms);
void dd_reset(Dd *d);
void dd_run_frame(Dd *d);
int  dd_state_max(void);
int  dd_save_state(Dd *d, uint8_t *buf);
int  dd_load_state(Dd *d, const uint8_t *buf, int n);
void dd_render_now(Dd *d);                   /* redraw the whole picture from current video RAM (after loading a state) */
int  dd_world_tile(Dd *d, int tx, int ty, int *attr, int *code);   /* level map straight from ROM: 0 = nothing, else 1 + mission */
void dd_set_inputs(Dd *d, uint8_t p1_pressed, uint8_t p2_pressed, uint8_t extra_pressed);
#endif
