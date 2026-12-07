/* Motorola MC6809 CPU core - original implementation for the Yie Ar Kung-Fu emulator. */
#ifndef M6809_H
#define M6809_H
#include <stdint.h>

#define CC_C 0x01
#define CC_V 0x02
#define CC_Z 0x04
#define CC_N 0x08
#define CC_I 0x10
#define CC_H 0x20
#define CC_F 0x40
#define CC_E 0x80

typedef struct M6809 {
    uint16_t pc, x, y, u, s;
    uint8_t  a, b, dp, cc;
    uint8_t  irq, firq;              /* level-sensitive input lines            */
    uint8_t  nmi_line, nmi_pending;  /* edge-sensitive NMI                     */
    uint8_t  nmi_armed;              /* NMI is ignored until S has been loaded */
    uint8_t  sync, cwai;
    uint64_t cycles;                 /* cycle count at start of current insn   */
    uint32_t bad_ops; uint16_t bad_pc; uint8_t bad_op;  /* debug: undefined (e.g. HD6309-only) opcodes executed */
    int      cyc;                    /* cycles used by the current insn        */
    uint8_t (*rd)(void *ctx, uint16_t addr);
    void    (*wr)(void *ctx, uint16_t addr, uint8_t val);
    void    *ctx;
} M6809;

void m6809_reset(M6809 *m);
int  m6809_step(M6809 *m);           /* run one instruction / interrupt; returns cycles */
void m6809_set_irq(M6809 *m, int level);
void m6809_set_firq(M6809 *m, int level);
void m6809_set_nmi(M6809 *m, int level);

#endif
