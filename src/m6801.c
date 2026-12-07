/* Hitachi HD63701 (6801 family) CPU core - original implementation. See m6801.h. */
#include "m6801.h"
#include <string.h>

#define TCSR_ICF 0x80
#define TCSR_OCF 0x40
#define TCSR_TOF 0x20
#define TCSR_EICI 0x10
#define TCSR_EOCI 0x08
#define TCSR_ETOI 0x04

/* ---------------------------------------------------------------- memory -- */
static void port6_out(M6801 *m) {
    uint8_t ddr = m->regs[0x16];
    if (m->port6_w) m->port6_w(m->ctx, (uint8_t)((m->regs[0x17] & ddr) | (ddr ^ 0xff)));
}
static uint8_t RB(M6801 *m, uint16_t a) {
    if (a < 0x20) {
        switch (a) {
        case 0x08: m->pending_tcsr = m->tcsr & (TCSR_OCF | TCSR_TOF | TCSR_ICF); return m->tcsr;
        case 0x09: if (m->pending_tcsr & TCSR_TOF) { m->tcsr &= ~TCSR_TOF; m->pending_tcsr &= ~TCSR_TOF; }
                   m->latch_lo = (uint8_t)m->frc; return (uint8_t)(m->frc >> 8);
        case 0x0a: return m->latch_lo;
        case 0x0b: return (uint8_t)(m->ocr >> 8);
        case 0x0c: return (uint8_t)m->ocr;
        case 0x17: { uint8_t ddr = m->regs[0x16]; return (uint8_t)((m->regs[0x17] & ddr) | (ddr ^ 0xff)); }
        default:   return m->regs[a];
        }
    }
    if (a >= 0x40 && a < 0x140) return m->ram[a - 0x40];
    return m->rd(m->ctx, a);
}
static void WB(M6801 *m, uint16_t a, uint8_t v) {
    if (a < 0x20) {
        switch (a) {
        case 0x08: m->tcsr = (uint8_t)((m->tcsr & 0xe0) | (v & 0x1f)); break;
        case 0x09: m->frc = 0xfff8; break;                                 /* any write to the counter presets it */
        case 0x0a: break;
        case 0x0b: case 0x0c:
            if (a == 0x0b) m->ocr = (uint16_t)((m->ocr & 0x00ff) | (v << 8)); else m->ocr = (uint16_t)((m->ocr & 0xff00) | v);
            if (m->pending_tcsr & TCSR_OCF) { m->tcsr &= ~TCSR_OCF; m->pending_tcsr &= ~TCSR_OCF; }
            break;
        case 0x16: m->regs[0x16] = v; port6_out(m); break;
        case 0x17: m->regs[0x17] = v; port6_out(m); break;
        default:   m->regs[a] = v; break;
        }
        return;
    }
    if (a >= 0x40 && a < 0x140) { m->ram[a - 0x40] = v; return; }
    m->wr(m->ctx, a, v);
}
static inline uint16_t RW(M6801 *m, uint16_t a) { return (uint16_t)((RB(m, a) << 8) | RB(m, (uint16_t)(a + 1))); }
static inline void WW(M6801 *m, uint16_t a, uint16_t v) { WB(m, a, (uint8_t)(v >> 8)); WB(m, (uint16_t)(a + 1), (uint8_t)v); }
static inline uint8_t F8(M6801 *m) { return RB(m, m->pc++); }
static inline uint16_t F16(M6801 *m) { uint16_t v = RW(m, m->pc); m->pc += 2; return v; }
static inline void PUSH8(M6801 *m, uint8_t v) { WB(m, m->s--, v); }
static inline uint8_t PULL8(M6801 *m) { return RB(m, ++m->s); }
static inline void PUSH16(M6801 *m, uint16_t v) { PUSH8(m, (uint8_t)v); PUSH8(m, (uint8_t)(v >> 8)); }
static inline uint16_t PULL16(M6801 *m) { uint16_t h = PULL8(m); return (uint16_t)((h << 8) | PULL8(m)); }
#define GETD(m) ((uint16_t)(((m)->a << 8) | (m)->b))
#define SETD(m, v) do { uint16_t _v = (v); (m)->a = (uint8_t)(_v >> 8); (m)->b = (uint8_t)_v; } while (0)

/* ----------------------------------------------------------------- flags -- */
static inline void sf(M6801 *m, uint8_t f, int on) { if (on) m->cc |= f; else m->cc &= (uint8_t)~f; }
static inline void nz8(M6801 *m, uint8_t v) { sf(m, F01_N, v & 0x80); sf(m, F01_Z, v == 0); }
static inline void nz16(M6801 *m, uint16_t v) { sf(m, F01_N, v & 0x8000); sf(m, F01_Z, v == 0); }
static inline uint8_t logic(M6801 *m, uint8_t v) { nz8(m, v); m->cc &= (uint8_t)~F01_V; return v; }
static uint8_t add8(M6801 *m, uint8_t a, uint8_t b, int c) {
    unsigned r = (unsigned)a + b + c;
    sf(m, F01_H, (a ^ b ^ r) & 0x10); sf(m, F01_C, r & 0x100); sf(m, F01_V, (~(a ^ b) & (a ^ r)) & 0x80); nz8(m, (uint8_t)r);
    return (uint8_t)r;
}
static uint8_t sub8(M6801 *m, uint8_t a, uint8_t b, int c) {
    unsigned r = (unsigned)a - b - c;
    sf(m, F01_C, r & 0x100); sf(m, F01_V, ((a ^ b) & (a ^ r)) & 0x80); nz8(m, (uint8_t)r);
    return (uint8_t)r;
}
static uint16_t add16(M6801 *m, uint16_t a, uint16_t b) {
    uint32_t r = (uint32_t)a + b;
    sf(m, F01_C, r & 0x10000); sf(m, F01_V, (~(a ^ b) & (a ^ r)) & 0x8000); nz16(m, (uint16_t)r);
    return (uint16_t)r;
}
static uint16_t sub16(M6801 *m, uint16_t a, uint16_t b) {
    uint32_t r = (uint32_t)a - b;
    sf(m, F01_C, r & 0x10000); sf(m, F01_V, ((a ^ b) & (a ^ r)) & 0x8000); nz16(m, (uint16_t)r);
    return (uint16_t)r;
}
/* read-modify-write group: op is the low nibble of $4x/$5x/$6x/$7x */
static uint8_t rmw(M6801 *m, int op, uint8_t v) {
    uint8_t r = v;
    switch (op) {
    case 0x0: r = (uint8_t)(0 - v); sf(m, F01_C, r != 0); sf(m, F01_V, r == 0x80); nz8(m, r); break;          /* NEG */
    case 0x3: r = (uint8_t)~v; nz8(m, r); m->cc &= (uint8_t)~F01_V; m->cc |= F01_C; break;                     /* COM */
    case 0x4: r = v >> 1; sf(m, F01_C, v & 1); nz8(m, r); sf(m, F01_V, v & 1); break;                          /* LSR (N=0, V=N^C=C) */
    case 0x6: r = (uint8_t)((v >> 1) | ((m->cc & F01_C) << 7)); sf(m, F01_C, v & 1); nz8(m, r);
              sf(m, F01_V, ((r >> 7) ^ (v & 1)) & 1); break;                                                    /* ROR */
    case 0x7: r = (uint8_t)((v >> 1) | (v & 0x80)); sf(m, F01_C, v & 1); nz8(m, r);
              sf(m, F01_V, ((r >> 7) ^ (v & 1)) & 1); break;                                                    /* ASR */
    case 0x8: r = (uint8_t)(v << 1); sf(m, F01_C, v & 0x80); nz8(m, r); sf(m, F01_V, ((r >> 7) ^ (v >> 7)) & 1); break; /* ASL */
    case 0x9: r = (uint8_t)((v << 1) | (m->cc & F01_C)); sf(m, F01_C, v & 0x80); nz8(m, r);
              sf(m, F01_V, ((r >> 7) ^ (v >> 7)) & 1); break;                                                   /* ROL */
    case 0xa: r = (uint8_t)(v - 1); sf(m, F01_V, v == 0x80); nz8(m, r); break;                                 /* DEC */
    case 0xc: r = (uint8_t)(v + 1); sf(m, F01_V, v == 0x7f); nz8(m, r); break;                                 /* INC */
    case 0xd: nz8(m, v); m->cc &= (uint8_t)~(F01_V | F01_C); break;                                            /* TST */
    case 0xf: r = 0; m->cc = (uint8_t)((m->cc & ~(F01_N | F01_V | F01_C)) | F01_Z); break;                     /* CLR */
    }
    return r;
}
static int cond(M6801 *m, int c) {
    int C = m->cc & F01_C, Z = (m->cc & F01_Z) != 0, N = (m->cc & F01_N) != 0, V = (m->cc & F01_V) != 0;
    switch (c) {
    case 0x0: return 1;           case 0x1: return 0;
    case 0x2: return !(C || Z);   case 0x3: return C || Z;
    case 0x4: return !C;          case 0x5: return C != 0;
    case 0x6: return !Z;          case 0x7: return Z;
    case 0x8: return !V;          case 0x9: return V;
    case 0xa: return !N;          case 0xb: return N;
    case 0xc: return N == V;      case 0xd: return N != V;
    case 0xe: return !Z && N == V;
    default:  return Z || N != V;
    }
}

/* ------------------------------------------------------------ interrupts -- */
static int take_interrupt(M6801 *m, uint16_t vec) {
    if (!m->wai) { PUSH16(m, m->pc); PUSH16(m, m->x); PUSH8(m, m->a); PUSH8(m, m->b); PUSH8(m, m->cc); }
    m->wai = m->slp = 0;
    m->cc |= F01_I;
    m->pc = RW(m, vec);
    return 12;
}
static void timer_advance(M6801 *m, int n) {
    uint16_t old = m->frc;
    uint16_t to_match = (uint16_t)(m->ocr - old);              /* counts until FRC == OCR */
    if (to_match != 0 && to_match <= (uint16_t)n) m->tcsr |= TCSR_OCF;
    if ((uint32_t)old + (uint32_t)n > 0xffff) m->tcsr |= TCSR_TOF;
    m->frc = (uint16_t)(old + n);
}

void m6801_reset(M6801 *m) {
    memset(m->regs, 0, sizeof m->regs);
    m->regs[0x14] = 0x40;                                      /* RAM enabled */
    m->cc = F01_I | 0xc0; m->a = m->b = 0; m->x = 0; m->s = 0;
    m->wai = m->slp = 0; m->nmi_pending = 0;
    m->frc = 0; m->ocr = 0xffff; m->tcsr = 0; m->pending_tcsr = 0;
    m->pc = RW(m, 0xfffe);
}
void m6801_set_irq(M6801 *m, int level) { m->irq = level ? 1 : 0; }
void m6801_set_nmi(M6801 *m, int level) {
    if (level && !m->nmi_line) m->nmi_pending = 1;
    m->nmi_line = level ? 1 : 0;
}

/* --------------------------------------------------------------- execute -- */
int m6801_step(M6801 *m) {
    int cyc;
    if (m->nmi_pending) { m->nmi_pending = 0; cyc = take_interrupt(m, 0xfffc); timer_advance(m, cyc); return cyc; }
    if (!(m->cc & F01_I)) {
        uint16_t vec = 0;
        if (m->irq) vec = 0xfff8;
        else if ((m->tcsr & TCSR_ICF) && (m->tcsr & TCSR_EICI)) vec = 0xfff6;
        else if ((m->tcsr & TCSR_OCF) && (m->tcsr & TCSR_EOCI)) vec = 0xfff4;
        else if ((m->tcsr & TCSR_TOF) && (m->tcsr & TCSR_ETOI)) vec = 0xfff2;
        if (vec) { cyc = take_interrupt(m, vec); timer_advance(m, cyc); return cyc; }
    }
    if (m->wai || m->slp) { timer_advance(m, 1); return 1; }

    uint16_t opc = m->pc;
    uint8_t op = F8(m);
    uint16_t ea = 0; uint8_t t8; uint16_t t16;
    cyc = 1;
    switch (op) {
    /* ---- inherent $00-$3F ---- */
    case 0x01: break;                                                                        /* NOP */
    case 0x04: t16 = GETD(m); sf(m, F01_C, t16 & 1); t16 >>= 1; SETD(m, t16); nz16(m, t16); sf(m, F01_V, m->cc & F01_C); break; /* LSRD */
    case 0x05: t16 = GETD(m); sf(m, F01_C, t16 & 0x8000); t16 = (uint16_t)(t16 << 1); SETD(m, t16); nz16(m, t16);
               sf(m, F01_V, ((t16 >> 15) ^ (m->cc & F01_C)) & 1); break;                    /* ASLD */
    case 0x06: m->cc = (uint8_t)(m->a | 0xc0); break;                                        /* TAP */
    case 0x07: m->a = (uint8_t)(m->cc | 0xc0); break;                                        /* TPA */
    case 0x08: m->x++; sf(m, F01_Z, m->x == 0); break;                                       /* INX */
    case 0x09: m->x--; sf(m, F01_Z, m->x == 0); break;                                       /* DEX */
    case 0x0a: m->cc &= (uint8_t)~F01_V; break;
    case 0x0b: m->cc |= F01_V; break;
    case 0x0c: m->cc &= (uint8_t)~F01_C; break;
    case 0x0d: m->cc |= F01_C; break;
    case 0x0e: m->cc &= (uint8_t)~F01_I; break;
    case 0x0f: m->cc |= F01_I; break;
    case 0x10: m->a = sub8(m, m->a, m->b, 0); break;                                         /* SBA */
    case 0x11: sub8(m, m->a, m->b, 0); break;                                                /* CBA */
    case 0x16: m->b = logic(m, m->a); break;                                                 /* TAB */
    case 0x17: m->a = logic(m, m->b); break;                                                 /* TBA */
    case 0x18: t16 = m->x; m->x = GETD(m); SETD(m, t16); cyc = 2; break;                     /* XGDX */
    case 0x19: {                                                                             /* DAA */
        uint8_t lsn = m->a & 0x0f, msn = m->a >> 4, cf = 0;
        if ((m->cc & F01_H) || lsn > 9) cf |= 0x06;
        if ((m->cc & F01_C) || msn > 9 || (msn > 8 && lsn > 9)) cf |= 0x60;
        unsigned r = (unsigned)m->a + cf;
        if (r & 0x100) m->cc |= F01_C;
        m->a = (uint8_t)r; nz8(m, m->a); m->cc &= (uint8_t)~F01_V; cyc = 2; break;
    }
    case 0x1a: m->slp = 1; cyc = 4; break;                                                   /* SLP */
    case 0x1b: m->a = add8(m, m->a, m->b, 0); break;                                         /* ABA */
    case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26: case 0x27:
    case 0x28: case 0x29: case 0x2a: case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f:
        t8 = F8(m); if (cond(m, op & 0xf)) m->pc = (uint16_t)(m->pc + (int8_t)t8); cyc = 3; break;
    case 0x30: m->x = (uint16_t)(m->s + 1); break;                                           /* TSX */
    case 0x31: m->s++; break;                                                                /* INS */
    case 0x32: m->a = PULL8(m); cyc = 3; break;
    case 0x33: m->b = PULL8(m); cyc = 3; break;
    case 0x34: m->s--; break;                                                                /* DES */
    case 0x35: m->s = (uint16_t)(m->x - 1); break;                                           /* TXS */
    case 0x36: PUSH8(m, m->a); cyc = 4; break;
    case 0x37: PUSH8(m, m->b); cyc = 4; break;
    case 0x38: m->x = PULL16(m); cyc = 4; break;                                             /* PULX */
    case 0x39: m->pc = PULL16(m); cyc = 5; break;                                            /* RTS */
    case 0x3a: m->x = (uint16_t)(m->x + m->b); break;                                        /* ABX */
    case 0x3b: m->cc = (uint8_t)(PULL8(m) | 0xc0); m->b = PULL8(m); m->a = PULL8(m); m->x = PULL16(m); m->pc = PULL16(m); cyc = 10; break; /* RTI */
    case 0x3c: PUSH16(m, m->x); cyc = 5; break;                                              /* PSHX */
    case 0x3d: t16 = (uint16_t)(m->a * m->b); SETD(m, t16); sf(m, F01_C, t16 & 0x80); cyc = 7; break; /* MUL */
    case 0x3e: PUSH16(m, m->pc); PUSH16(m, m->x); PUSH8(m, m->a); PUSH8(m, m->b); PUSH8(m, m->cc); m->wai = 1; cyc = 9; break; /* WAI */
    case 0x3f: PUSH16(m, m->pc); PUSH16(m, m->x); PUSH8(m, m->a); PUSH8(m, m->b); PUSH8(m, m->cc);
               m->cc |= F01_I; m->pc = RW(m, 0xfffa); cyc = 12; break;                         /* SWI */
    /* ---- accumulator RMW ---- */
    case 0x40: case 0x43: case 0x44: case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4c: case 0x4d: case 0x4f:
        m->a = rmw(m, op & 0xf, m->a); break;
    case 0x50: case 0x53: case 0x54: case 0x56: case 0x57: case 0x58: case 0x59: case 0x5a: case 0x5c: case 0x5d: case 0x5f:
        m->b = rmw(m, op & 0xf, m->b); break;
    /* ---- memory RMW, indexed $6x / extended $7x; HD6301 bit ops ---- */
    case 0x61: case 0x62: case 0x65: case 0x6b:                                              /* AIM/OIM/EIM/TIM ind */
    case 0x71: case 0x72: case 0x75: case 0x7b: {                                            /* AIM/OIM/EIM/TIM dir */
        uint8_t imm = F8(m);
        ea = (op & 0x10) ? F8(m) : (uint16_t)(m->x + F8(m));
        uint8_t v = RB(m, ea);
        switch (op & 0xf) {
        case 0x1: v = logic(m, v & imm); WB(m, ea, v); break;
        case 0x2: v = logic(m, v | imm); WB(m, ea, v); break;
        case 0x5: v = logic(m, v ^ imm); WB(m, ea, v); break;
        default:  logic(m, v & imm); break;
        }
        cyc = (op & 0xf) == 0xb ? ((op & 0x10) ? 4 : 5) : ((op & 0x10) ? 6 : 7);
        break;
    }
    case 0x60: case 0x63: case 0x64: case 0x66: case 0x67: case 0x68: case 0x69: case 0x6a: case 0x6c: case 0x6d: case 0x6f:
    case 0x70: case 0x73: case 0x74: case 0x76: case 0x77: case 0x78: case 0x79: case 0x7a: case 0x7c: case 0x7d: case 0x7f: {
        ea = (op & 0x10) ? F16(m) : (uint16_t)(m->x + F8(m));
        int sub = op & 0xf;
        if (sub == 0xf) { rmw(m, 0xf, 0); WB(m, ea, 0); cyc = 5; }
        else if (sub == 0xd) { rmw(m, 0xd, RB(m, ea)); cyc = 4; }
        else { WB(m, ea, rmw(m, sub, RB(m, ea))); cyc = 6; }
        break;
    }
    case 0x6e: m->pc = (uint16_t)(m->x + F8(m)); cyc = 3; break;                             /* JMP ind */
    case 0x7e: m->pc = F16(m); cyc = 3; break;                                               /* JMP ext */
    /* ---- A / D / X / S group $80-$BF, B / D / X group $C0-$FF ---- */
    default: {
        if (op < 0x80) { m->bad_ops++; m->bad_pc = opc; m->bad_op = op; break; }
        int mode = (op >> 4) & 3, lo = op & 0xf, isb = op >= 0xc0;
        /* 16-bit operand instructions */
        int wide = (lo == 0x3 || lo == 0xc || lo == 0xe);
        if (lo == 0xd && !isb) {                                                             /* BSR / JSR */
            if (mode == 0) { t8 = F8(m); PUSH16(m, m->pc); m->pc = (uint16_t)(m->pc + (int8_t)t8); cyc = 5; }
            else {
                ea = mode == 1 ? F8(m) : mode == 2 ? (uint16_t)(m->x + F8(m)) : F16(m);
                PUSH16(m, m->pc); m->pc = ea; cyc = mode == 3 ? 6 : 5;
            }
            break;
        }
        if (mode == 0) {                                                                     /* immediate */
            if (lo == 0x7 || lo == 0xf || (lo == 0xd && isb)) { m->bad_ops++; m->bad_pc = opc; m->bad_op = op; break; }
            if (wide) { t16 = F16(m); cyc = 3; } else { t8 = F8(m); cyc = 2; }
        } else {
            ea = mode == 1 ? F8(m) : mode == 2 ? (uint16_t)(m->x + F8(m)) : F16(m);
            int base = mode == 1 ? 3 : 4;
            int store = (lo == 0x7 || lo == 0xf || (lo == 0xd && isb));
            if (store) {
                cyc = base + ((lo == 0xf || lo == 0xd) ? 1 : 0) - (mode == 1 ? 0 : 0);
                if (lo == 0x7) { uint8_t v = isb ? m->b : m->a; logic(m, v); WB(m, ea, v); cyc = mode == 1 ? 3 : 4; }
                else if (lo == 0xd) { t16 = GETD(m); nz16(m, t16); m->cc &= (uint8_t)~F01_V; WW(m, ea, t16); cyc = mode == 1 ? 4 : 5; } /* STD */
                else { t16 = isb ? m->x : m->s; nz16(m, t16); m->cc &= (uint8_t)~F01_V; WW(m, ea, t16); cyc = mode == 1 ? 4 : 5; }  /* STX / STS */
                break;
            }
            if (wide) { t16 = RW(m, ea); cyc = base + 1; } else { t8 = RB(m, ea); cyc = base; }
        }
        uint8_t *acc = isb ? &m->b : &m->a;
        switch (lo) {
        case 0x0: *acc = sub8(m, *acc, t8, 0); break;                                        /* SUB */
        case 0x1: sub8(m, *acc, t8, 0); break;                                               /* CMP */
        case 0x2: *acc = sub8(m, *acc, t8, m->cc & F01_C); break;                            /* SBC */
        case 0x3: if (isb) SETD(m, add16(m, GETD(m), t16)); else SETD(m, sub16(m, GETD(m), t16)); break; /* ADDD / SUBD */
        case 0x4: *acc = logic(m, *acc & t8); break;                                         /* AND */
        case 0x5: logic(m, *acc & t8); break;                                                /* BIT */
        case 0x6: *acc = logic(m, t8); break;                                                /* LDA */
        case 0x8: *acc = logic(m, *acc ^ t8); break;                                         /* EOR */
        case 0x9: *acc = add8(m, *acc, t8, m->cc & F01_C); break;                            /* ADC */
        case 0xa: *acc = logic(m, *acc | t8); break;                                         /* ORA */
        case 0xb: *acc = add8(m, *acc, t8, 0); break;                                        /* ADD */
        case 0xc: if (isb) { SETD(m, t16); nz16(m, t16); m->cc &= (uint8_t)~F01_V; }        /* LDD */
                  else sub16(m, m->x, t16); break;                                           /* CPX */
        case 0xe: nz16(m, t16); m->cc &= (uint8_t)~F01_V; if (isb) m->x = t16; else m->s = t16; break; /* LDX / LDS */
        default: m->bad_ops++; m->bad_pc = opc; m->bad_op = op; break;
        }
        break;
    }
    }
    timer_advance(m, cyc);
    return cyc;
}
