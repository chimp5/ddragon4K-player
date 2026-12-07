/* Hitachi HD63701 (6801 family) CPU core, for the Double Dragon sub CPU.
   6800/6801 instruction set plus the HD6301 additions (AIM, OIM, EIM, TIM, XGDX, SLP).
   On-chip: registers $00-$1F (port 6 and the free-running timer are implemented), 256 bytes RAM at $40-$13F.
   Everything else goes to the rd/wr callbacks. Cycle counts follow the HD6301 timing table. */
#ifndef M6801_H
#define M6801_H
#include <stdint.h>

#define F01_C 0x01
#define F01_V 0x02
#define F01_Z 0x04
#define F01_N 0x08
#define F01_I 0x10
#define F01_H 0x20

typedef struct M6801 {
    uint16_t pc, s, x;
    uint8_t  a, b, cc;
    uint8_t  irq;                    /* external IRQ1 level */
    uint8_t  nmi_line, nmi_pending;  /* NMI is edge triggered */
    uint8_t  wai, slp;               /* waiting for an interrupt (WAI: state already stacked) */
    uint8_t  halted, in_reset;       /* driven by the main board */
    /* on-chip timer */
    uint16_t frc, ocr;
    uint8_t  tcsr, pending_tcsr;     /* flags read while set, cleared by the following counter/compare access */
    uint8_t  latch_lo;               /* FRC low-byte latch */
    uint8_t  regs[0x20];
    uint8_t  ram[0x100];             /* $40-$13F */
    uint64_t cycles;
    uint32_t bad_ops; uint16_t bad_pc; uint8_t bad_op;   /* debug: undefined opcodes executed */
    uint8_t (*rd)(void *ctx, uint16_t addr);
    void    (*wr)(void *ctx, uint16_t addr, uint8_t val);
    void    (*port6_w)(void *ctx, uint8_t val);
    void    *ctx;
} M6801;

void m6801_reset(M6801 *m);
int  m6801_step(M6801 *m);           /* one instruction or interrupt; returns E-clock cycles */
void m6801_set_irq(M6801 *m, int level);
void m6801_set_nmi(M6801 *m, int level);

#endif
