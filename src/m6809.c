/* Motorola MC6809 CPU core - original implementation for the Yie Ar Kung-Fu emulator. */
#include "m6809.h"

#define RB(m,a)   ((m)->rd((m)->ctx,(uint16_t)(a)))
#define WB(m,a,v) ((m)->wr((m)->ctx,(uint16_t)(a),(uint8_t)(v)))

static inline uint16_t RW(M6809 *m, uint16_t a) { return (uint16_t)((RB(m,a) << 8) | RB(m,(uint16_t)(a+1))); }
static inline void     WW(M6809 *m, uint16_t a, uint16_t v) { WB(m,a,v>>8); WB(m,(uint16_t)(a+1),v); }
static inline uint8_t  F8(M6809 *m)  { return RB(m, m->pc++); }
static inline uint16_t F16(M6809 *m) { uint16_t v = RW(m, m->pc); m->pc += 2; return v; }

#define GETD(m)    ((uint16_t)(((m)->a << 8) | (m)->b))
#define SETD(m,v)  do { uint16_t _v = (v); (m)->a = _v >> 8; (m)->b = (uint8_t)_v; } while (0)

/* ---- flag helpers --------------------------------------------------- */
static inline void setnz8(M6809 *m, uint8_t v)   { m->cc = (m->cc & ~(CC_N|CC_Z)) | ((v & 0x80) ? CC_N : 0) | (v == 0 ? CC_Z : 0); }
static inline void setnz16(M6809 *m, uint16_t v) { m->cc = (m->cc & ~(CC_N|CC_Z)) | ((v & 0x8000) ? CC_N : 0) | (v == 0 ? CC_Z : 0); }
static inline void setf(M6809 *m, uint8_t f, int on) { if (on) m->cc |= f; else m->cc &= ~f; }

static uint8_t add8(M6809 *m, uint8_t a, uint8_t b, int c) {
    unsigned r = a + b + c;
    setf(m, CC_H, (a ^ b ^ r) & 0x10);
    setf(m, CC_C, r & 0x100);
    setf(m, CC_V, (~(a ^ b) & (a ^ r)) & 0x80);
    setnz8(m, (uint8_t)r);
    return (uint8_t)r;
}
static uint8_t sub8(M6809 *m, uint8_t a, uint8_t b, int c) {
    unsigned r = a - b - c;
    setf(m, CC_C, r & 0x100);
    setf(m, CC_V, ((a ^ b) & (a ^ r)) & 0x80);
    setnz8(m, (uint8_t)r);
    return (uint8_t)r;
}
static uint16_t add16(M6809 *m, uint16_t a, uint16_t b) {
    uint32_t r = (uint32_t)a + b;
    setf(m, CC_C, r & 0x10000);
    setf(m, CC_V, (~(a ^ b) & (a ^ r)) & 0x8000);
    setnz16(m, (uint16_t)r);
    return (uint16_t)r;
}
static uint16_t sub16(M6809 *m, uint16_t a, uint16_t b) {
    uint32_t r = (uint32_t)a - b;
    setf(m, CC_C, r & 0x10000);
    setf(m, CC_V, ((a ^ b) & (a ^ r)) & 0x8000);
    setnz16(m, (uint16_t)r);
    return (uint16_t)r;
}
static inline void logic8(M6809 *m, uint8_t r) { setnz8(m, r); m->cc &= ~CC_V; }
static inline void ld16(M6809 *m, uint16_t v)  { setnz16(m, v); m->cc &= ~CC_V; }

/* ---- stack ----------------------------------------------------------- */
static inline void pshs8(M6809 *m, uint8_t v)  { WB(m, --m->s, v); }
static inline void pshs16(M6809 *m, uint16_t v){ pshs8(m, v & 0xff); pshs8(m, v >> 8); }
static inline uint8_t  puls8(M6809 *m)  { return RB(m, m->s++); }
static inline uint16_t puls16(M6809 *m) { uint16_t h = puls8(m); return (uint16_t)((h << 8) | puls8(m)); }
static inline void pshu8(M6809 *m, uint8_t v)  { WB(m, --m->u, v); }
static inline void pshu16(M6809 *m, uint16_t v){ pshu8(m, v & 0xff); pshu8(m, v >> 8); }
static inline uint8_t  pulu8(M6809 *m)  { return RB(m, m->u++); }
static inline uint16_t pulu16(M6809 *m) { uint16_t h = pulu8(m); return (uint16_t)((h << 8) | pulu8(m)); }

static void push_all(M6809 *m) {
    m->cc |= CC_E;
    pshs16(m, m->pc); pshs16(m, m->u); pshs16(m, m->y); pshs16(m, m->x);
    pshs8(m, m->dp); pshs8(m, m->b); pshs8(m, m->a); pshs8(m, m->cc);
}

/* ---- indexed addressing --------------------------------------------- */
static uint16_t ea_idx(M6809 *m) {
    uint8_t p = F8(m);
    uint16_t *r;
    switch ((p >> 5) & 3) { case 0: r = &m->x; break; case 1: r = &m->y; break; case 2: r = &m->u; break; default: r = &m->s; }
    uint16_t ea;
    if (!(p & 0x80)) {                         /* 5-bit signed offset */
        int off = p & 0x1f; if (off & 0x10) off -= 32;
        m->cyc += 1;
        return (uint16_t)(*r + off);
    }
    int ind = (p & 0x10) ? 3 : 0;
    switch (p & 0x0f) {
    case 0x0: ea = *r; *r += 1; m->cyc += 2; ind = 0; break;
    case 0x1: ea = *r; *r += 2; m->cyc += 3; break;
    case 0x2: *r -= 1; ea = *r; m->cyc += 2; ind = 0; break;
    case 0x3: *r -= 2; ea = *r; m->cyc += 3; break;
    case 0x4: ea = *r; break;
    case 0x5: ea = (uint16_t)(*r + (int8_t)m->b); m->cyc += 1; break;
    case 0x6: ea = (uint16_t)(*r + (int8_t)m->a); m->cyc += 1; break;
    case 0x8: { int8_t o = (int8_t)F8(m);  ea = (uint16_t)(*r + o); m->cyc += 1; } break;
    case 0x9: { int16_t o = (int16_t)F16(m); ea = (uint16_t)(*r + o); m->cyc += 4; } break;
    case 0xB: ea = (uint16_t)(*r + GETD(m)); m->cyc += 4; break;
    case 0xC: { int8_t o = (int8_t)F8(m);  ea = (uint16_t)(m->pc + o); m->cyc += 1; } break;
    case 0xD: { int16_t o = (int16_t)F16(m); ea = (uint16_t)(m->pc + o); m->cyc += 5; } break;
    case 0xF: ea = F16(m); m->cyc += 5; ind = 0; break;                     /* extended indirect */
    default:  ea = *r; break;                                               /* illegal postbyte */
    }
    m->cyc += ind;
    if (p & 0x10) ea = RW(m, ea);
    return ea;
}

static inline uint16_t ea_mode(M6809 *m, int mode) {   /* 1=direct 2=indexed 3=extended */
    if (mode == 1) return (uint16_t)((m->dp << 8) | F8(m));
    if (mode == 2) return ea_idx(m);
    return F16(m);
}

/* ---- 8-bit read-modify-write ops ----------------------------------- */
static uint8_t do_rmw(M6809 *m, int sub, uint8_t v, int *store) {
    uint8_t r = v; unsigned c;
    *store = 1;
    switch (sub) {
    case 0x0: r = (uint8_t)(0 - v); setnz8(m, r); setf(m, CC_V, v == 0x80); setf(m, CC_C, v != 0); break;
    case 0x3: r = ~v; setnz8(m, r); m->cc &= ~CC_V; m->cc |= CC_C; break;
    case 0x4: setf(m, CC_C, v & 1); r = v >> 1; setnz8(m, r); break;
    case 0x6: c = m->cc & CC_C; setf(m, CC_C, v & 1); r = (v >> 1) | (c << 7); setnz8(m, r); break;
    case 0x7: setf(m, CC_C, v & 1); r = (v >> 1) | (v & 0x80); setnz8(m, r); break;
    case 0x8: setf(m, CC_C, v & 0x80); r = v << 1; setnz8(m, r); setf(m, CC_V, ((r >> 7) ^ (v >> 7)) & 1); break;
    case 0x9: c = m->cc & CC_C; setf(m, CC_C, v & 0x80); r = (v << 1) | c; setnz8(m, r); setf(m, CC_V, ((r >> 7) ^ (v >> 7)) & 1); break;
    case 0xA: r = v - 1; setnz8(m, r); setf(m, CC_V, v == 0x80); break;
    case 0xC: r = v + 1; setnz8(m, r); setf(m, CC_V, v == 0x7f); break;
    case 0xD: setnz8(m, v); m->cc &= ~CC_V; *store = 0; break;
    case 0xF: r = 0; m->cc = (m->cc & ~(CC_N|CC_V|CC_C)) | CC_Z; break;
    default:  *store = 0; break;
    }
    return r;
}

/* ---- branches ------------------------------------------------------- */
static int cond(M6809 *m, int c) {
    int C = m->cc & CC_C, Z = (m->cc & CC_Z) != 0, N = (m->cc & CC_N) != 0, V = (m->cc & CC_V) != 0;
    switch (c & 0xf) {
    case 0x0: return 1;           case 0x1: return 0;
    case 0x2: return !(C | Z);    case 0x3: return C | Z;
    case 0x4: return !C;          case 0x5: return C;
    case 0x6: return !Z;          case 0x7: return Z;
    case 0x8: return !V;          case 0x9: return V;
    case 0xA: return !N;          case 0xB: return N;
    case 0xC: return N == V;      case 0xD: return N != V;
    case 0xE: return !Z && (N == V);
    default:  return Z || (N != V);
    }
}

/* ---- TFR / EXG ------------------------------------------------------ */
static uint16_t get_reg(M6809 *m, int r) {
    switch (r) {
    case 0: return GETD(m); case 1: return m->x; case 2: return m->y; case 3: return m->u;
    case 4: return m->s;    case 5: return m->pc;
    case 8: return 0xff00 | m->a; case 9: return 0xff00 | m->b;
    case 10: return 0xff00 | m->cc; case 11: return 0xff00 | m->dp;
    default: return 0xffff;
    }
}
static void set_reg(M6809 *m, int r, uint16_t v) {
    switch (r) {
    case 0: SETD(m, v); break; case 1: m->x = v; break; case 2: m->y = v; break; case 3: m->u = v; break;
    case 4: m->s = v; m->nmi_armed = 1; break; case 5: m->pc = v; break;
    case 8: m->a = (uint8_t)v; break; case 9: m->b = (uint8_t)v; break;
    case 10: m->cc = (uint8_t)v; break; case 11: m->dp = (uint8_t)v; break;
    default: break;
    }
}

/* ---- interrupts ------------------------------------------------------ */
void m6809_set_irq(M6809 *m, int level)  { m->irq  = level ? 1 : 0; }
void m6809_set_firq(M6809 *m, int level) { m->firq = level ? 1 : 0; }
void m6809_set_nmi(M6809 *m, int level) {
    level = level ? 1 : 0;
    if (level && !m->nmi_line) m->nmi_pending = 1;
    m->nmi_line = level;
}

void m6809_reset(M6809 *m) {
    m->a = m->b = m->dp = 0;
    m->x = m->y = m->u = m->s = 0;
    m->cc = CC_I | CC_F;
    m->irq = m->firq = m->nmi_line = m->nmi_pending = m->nmi_armed = 0;
    m->sync = m->cwai = 0;
    m->pc = RW(m, 0xfffe);
}

static int service_irq(M6809 *m, int which, int already_pushed) {
    uint16_t vec; int cycles;
    if (which == 0) { /* NMI */
        if (!already_pushed) push_all(m);
        m->cc |= CC_I | CC_F; vec = 0xfffc; cycles = 19;
    } else if (which == 1) { /* FIRQ */
        if (!already_pushed) { m->cc &= ~CC_E; pshs16(m, m->pc); pshs8(m, m->cc); }
        m->cc |= CC_I | CC_F; vec = 0xfff6; cycles = 10;
    } else { /* IRQ */
        if (!already_pushed) push_all(m);
        m->cc |= CC_I; vec = 0xfff8; cycles = 19;
    }
    m->pc = RW(m, vec);
    return cycles;
}

#define CY(n) (m->cyc += (n))

int m6809_step(M6809 *m) {
    m->cyc = 0;

    /* --- interrupt / wait-state handling --- */
    {
        int nmi = m->nmi_pending && m->nmi_armed;
        int firq = m->firq && !(m->cc & CC_F);
        int irq  = m->irq  && !(m->cc & CC_I);
        if (m->cwai) {
            if (nmi)       { m->nmi_pending = 0; m->cwai = 0; return service_irq(m, 0, 1); }
            if (firq)      { m->cwai = 0; return service_irq(m, 1, 1); }
            if (irq)       { m->cwai = 0; return service_irq(m, 2, 1); }
            return 1;
        }
        if (m->sync) {
            if (nmi || firq || irq || m->firq || m->irq) m->sync = 0; else return 1;
        }
        if (nmi)  { m->nmi_pending = 0; return service_irq(m, 0, 0); }
        if (firq) return service_irq(m, 1, 0);
        if (irq)  return service_irq(m, 2, 0);
    }

    uint16_t opc = m->pc;
    uint8_t op = F8(m);
    uint16_t ea; uint8_t t8; uint16_t t16; int st; int mode;

    switch (op >> 4) {

    /* ============ 0x0_ : direct-page read-modify-write ============ */
    case 0x0:
        ea = ea_mode(m, 1);
        if ((op & 0xf) == 0xe) { m->pc = ea; CY(3); break; }          /* JMP direct */
        t8 = do_rmw(m, op & 0xf, RB(m, ea), &st);
        if (st) WB(m, ea, t8);
        CY(6);
        break;

    /* ============ 0x1_ : misc ============ */
    case 0x1:
        switch (op & 0xf) {
        case 0x0: case 0x1: {                                  /* page 2 / page 3 prefixes */
            uint8_t op2 = F8(m);
            int pg = op & 1;
            if (!pg && op2 >= 0x21 && op2 <= 0x2f) {           /* long conditional branches */
                int16_t o = (int16_t)F16(m);
                if (cond(m, op2)) { m->pc += o; CY(6); } else CY(5);
                break;
            }
            if (op2 == 0x3f) {                                 /* SWI2 / SWI3 */
                push_all(m); m->pc = RW(m, pg ? 0xfff2 : 0xfff4); CY(20); break;
            }
            mode = (op2 >> 4) & 3;
            switch (op2) {
            case 0x83: case 0x93: case 0xa3: case 0xb3:        /* CMPD / CMPU */
                if (mode == 0) { t16 = F16(m); CY(5); } else { ea = ea_mode(m, mode); t16 = RW(m, ea); CY(mode == 1 ? 7 : mode == 2 ? 7 : 8); }
                if (pg) sub16(m, m->u, t16); else sub16(m, GETD(m), t16);
                break;
            case 0x8c: case 0x9c: case 0xac: case 0xbc:        /* CMPY / CMPS */
                if (mode == 0) { t16 = F16(m); CY(5); } else { ea = ea_mode(m, mode); t16 = RW(m, ea); CY(mode == 1 ? 7 : mode == 2 ? 7 : 8); }
                if (pg) sub16(m, m->s, t16); else sub16(m, m->y, t16);
                break;
            case 0x8e: case 0x9e: case 0xae: case 0xbe:        /* LDY */
                if (pg) { CY(2); break; }
                if (mode == 0) { t16 = F16(m); CY(4); } else { ea = ea_mode(m, mode); t16 = RW(m, ea); CY(mode == 1 ? 6 : mode == 2 ? 6 : 7); }
                m->y = t16; ld16(m, t16);
                break;
            case 0x9f: case 0xaf: case 0xbf:                   /* STY */
                if (pg) { CY(2); break; }
                ea = ea_mode(m, mode); WW(m, ea, m->y); ld16(m, m->y); CY(mode == 3 ? 7 : 6);
                break;
            case 0xce: case 0xde: case 0xee: case 0xfe:        /* LDS */
                if (pg) { CY(2); break; }
                if (mode == 0) { t16 = F16(m); CY(4); } else { ea = ea_mode(m, mode); t16 = RW(m, ea); CY(mode == 1 ? 6 : mode == 2 ? 6 : 7); }
                m->s = t16; m->nmi_armed = 1; ld16(m, t16);
                break;
            case 0xdf: case 0xef: case 0xff:                   /* STS */
                if (pg) { CY(2); break; }
                ea = ea_mode(m, mode); WW(m, ea, m->s); ld16(m, m->s); CY(mode == 3 ? 7 : 6);
                break;
            default: m->bad_ops++; m->bad_pc = opc; m->bad_op = op; CY(2); break;                              /* undefined */
            }
            break;
        }
        case 0x2: CY(2); break;                                /* NOP */
        case 0x3: m->sync = 1; CY(4); break;                   /* SYNC */
        case 0x6: { int16_t o = (int16_t)F16(m); m->pc += o; CY(5); } break;      /* LBRA */
        case 0x7: { int16_t o = (int16_t)F16(m); pshs16(m, m->pc); m->pc += o; CY(9); } break; /* LBSR */
        case 0x9: {                                            /* DAA */
            uint8_t lsn = m->a & 0x0f, msn = m->a & 0xf0, cf = 0;
            if (lsn > 9 || (m->cc & CC_H)) cf |= 0x06;
            if (msn > 0x80 && lsn > 9) cf |= 0x60;
            if (msn > 0x90 || (m->cc & CC_C)) cf |= 0x60;
            uint16_t t = (uint16_t)m->a + cf;
            m->cc &= ~CC_V; setnz8(m, (uint8_t)t);
            if (t & 0x100) m->cc |= CC_C;
            m->a = (uint8_t)t; CY(2);
        } break;
        case 0xa: m->cc |= F8(m); CY(3); break;                /* ORCC */
        case 0xc: m->cc &= F8(m); CY(3); break;                /* ANDCC */
        case 0xd: m->a = (m->b & 0x80) ? 0xff : 0; setnz16(m, GETD(m)); CY(2); break;   /* SEX */
        case 0xe: { uint8_t p = F8(m); uint16_t a1 = get_reg(m, p >> 4), a2 = get_reg(m, p & 15);
                    set_reg(m, p >> 4, a2); set_reg(m, p & 15, a1); CY(8); } break;   /* EXG */
        case 0xf: { uint8_t p = F8(m); set_reg(m, p & 15, get_reg(m, p >> 4)); CY(6); } break; /* TFR */
        default: m->bad_ops++; m->bad_pc = opc; m->bad_op = op; CY(2); break;
        }
        break;

    /* ============ 0x2_ : short branches ============ */
    case 0x2: { int8_t o = (int8_t)F8(m); if (cond(m, op)) m->pc += o; CY(3); } break;

    /* ============ 0x3_ : LEA, PSH/PUL, misc ============ */
    case 0x3:
        switch (op & 0xf) {
        case 0x0: ea = ea_idx(m); m->x = ea; setf(m, CC_Z, ea == 0); CY(4); break;
        case 0x1: ea = ea_idx(m); m->y = ea; setf(m, CC_Z, ea == 0); CY(4); break;
        case 0x2: ea = ea_idx(m); m->s = ea; m->nmi_armed = 1; CY(4); break;
        case 0x3: ea = ea_idx(m); m->u = ea; CY(4); break;
        case 0x4: {                                            /* PSHS */
            uint8_t p = F8(m); CY(5);
            if (p & 0x80) { pshs16(m, m->pc); CY(2); }
            if (p & 0x40) { pshs16(m, m->u);  CY(2); }
            if (p & 0x20) { pshs16(m, m->y);  CY(2); }
            if (p & 0x10) { pshs16(m, m->x);  CY(2); }
            if (p & 0x08) { pshs8(m, m->dp);  CY(1); }
            if (p & 0x04) { pshs8(m, m->b);   CY(1); }
            if (p & 0x02) { pshs8(m, m->a);   CY(1); }
            if (p & 0x01) { pshs8(m, m->cc);  CY(1); }
        } break;
        case 0x5: {                                            /* PULS */
            uint8_t p = F8(m); CY(5);
            if (p & 0x01) { m->cc = puls8(m); CY(1); }
            if (p & 0x02) { m->a  = puls8(m); CY(1); }
            if (p & 0x04) { m->b  = puls8(m); CY(1); }
            if (p & 0x08) { m->dp = puls8(m); CY(1); }
            if (p & 0x10) { m->x  = puls16(m); CY(2); }
            if (p & 0x20) { m->y  = puls16(m); CY(2); }
            if (p & 0x40) { m->u  = puls16(m); CY(2); }
            if (p & 0x80) { m->pc = puls16(m); CY(2); }
        } break;
        case 0x6: {                                            /* PSHU */
            uint8_t p = F8(m); CY(5);
            if (p & 0x80) { pshu16(m, m->pc); CY(2); }
            if (p & 0x40) { pshu16(m, m->s);  CY(2); }
            if (p & 0x20) { pshu16(m, m->y);  CY(2); }
            if (p & 0x10) { pshu16(m, m->x);  CY(2); }
            if (p & 0x08) { pshu8(m, m->dp);  CY(1); }
            if (p & 0x04) { pshu8(m, m->b);   CY(1); }
            if (p & 0x02) { pshu8(m, m->a);   CY(1); }
            if (p & 0x01) { pshu8(m, m->cc);  CY(1); }
        } break;
        case 0x7: {                                            /* PULU */
            uint8_t p = F8(m); CY(5);
            if (p & 0x01) { m->cc = pulu8(m); CY(1); }
            if (p & 0x02) { m->a  = pulu8(m); CY(1); }
            if (p & 0x04) { m->b  = pulu8(m); CY(1); }
            if (p & 0x08) { m->dp = pulu8(m); CY(1); }
            if (p & 0x10) { m->x  = pulu16(m); CY(2); }
            if (p & 0x20) { m->y  = pulu16(m); CY(2); }
            if (p & 0x40) { m->s  = pulu16(m); CY(2); }
            if (p & 0x80) { m->pc = pulu16(m); CY(2); }
        } break;
        case 0x9: m->pc = puls16(m); CY(5); break;             /* RTS */
        case 0xa: m->x += m->b; CY(3); break;                  /* ABX */
        case 0xb:                                              /* RTI */
            m->cc = puls8(m);
            if (m->cc & CC_E) { m->a = puls8(m); m->b = puls8(m); m->dp = puls8(m);
                m->x = puls16(m); m->y = puls16(m); m->u = puls16(m); CY(15); } else CY(6);
            m->pc = puls16(m);
            break;
        case 0xc: m->cc &= F8(m); push_all(m); m->cwai = 1; CY(20); break;   /* CWAI */
        case 0xd: { uint16_t r = (uint16_t)m->a * m->b; SETD(m, r);                /* MUL */
                    setf(m, CC_Z, r == 0); setf(m, CC_C, r & 0x80); CY(11); } break;
        case 0xf: push_all(m); m->cc |= CC_I | CC_F; m->pc = RW(m, 0xfffa); CY(19); break; /* SWI */
        default: m->bad_ops++; m->bad_pc = opc; m->bad_op = op; CY(2); break;
        }
        break;

    /* ============ 0x4_ / 0x5_ : accumulator read-modify-write ============ */
    case 0x4: t8 = do_rmw(m, op & 0xf, m->a, &st); if (st) m->a = t8; CY(2); break;
    case 0x5: t8 = do_rmw(m, op & 0xf, m->b, &st); if (st) m->b = t8; CY(2); break;

    /* ============ 0x6_ / 0x7_ : indexed / extended read-modify-write ============ */
    case 0x6: case 0x7:
        ea = ea_mode(m, (op >> 4) == 6 ? 2 : 3);
        if ((op & 0xf) == 0xe) { m->pc = ea; CY(3 + ((op >> 4) == 7 ? 1 : 0)); break; }   /* JMP */
        t8 = do_rmw(m, op & 0xf, RB(m, ea), &st);
        if (st) WB(m, ea, t8);
        CY((op >> 4) == 7 ? 7 : 6);
        break;

    /* ============ 0x8_-0xB_ : A-accumulator / D / X group ============ */
    case 0x8: case 0x9: case 0xa: case 0xb:
        mode = (op >> 4) & 3;
        switch (op & 0xf) {
        case 0x0: case 0x1: case 0x2: case 0x4: case 0x5: case 0x6: case 0x8: case 0x9: case 0xa: case 0xb:
            if (mode == 0) t8 = F8(m); else { ea = ea_mode(m, mode); t8 = RB(m, ea); }
            CY(mode == 0 ? 2 : mode == 3 ? 5 : 4);
            switch (op & 0xf) {
            case 0x0: m->a = sub8(m, m->a, t8, 0); break;                       /* SUBA */
            case 0x1: sub8(m, m->a, t8, 0); break;                              /* CMPA */
            case 0x2: m->a = sub8(m, m->a, t8, m->cc & CC_C); break;            /* SBCA */
            case 0x4: m->a &= t8; logic8(m, m->a); break;                       /* ANDA */
            case 0x5: logic8(m, m->a & t8); break;                              /* BITA */
            case 0x6: m->a = t8; logic8(m, t8); break;                          /* LDA  */
            case 0x8: m->a ^= t8; logic8(m, m->a); break;                       /* EORA */
            case 0x9: m->a = add8(m, m->a, t8, m->cc & CC_C); break;            /* ADCA */
            case 0xa: m->a |= t8; logic8(m, m->a); break;                       /* ORA  */
            case 0xb: m->a = add8(m, m->a, t8, 0); break;                       /* ADDA */
            }
            break;
        case 0x7:                                                               /* STA */
            if (mode == 0) { CY(2); break; }
            ea = ea_mode(m, mode); WB(m, ea, m->a); logic8(m, m->a); CY(mode == 3 ? 5 : 4); break;
        case 0x3: case 0xc: case 0xe:                                           /* SUBD / CMPX / LDX */
            if (mode == 0) { t16 = F16(m); CY((op & 0xf) == 0xe ? 3 : 4); }
            else { ea = ea_mode(m, mode); t16 = RW(m, ea);
                   if ((op & 0xf) == 0xe) CY(mode == 3 ? 6 : 5); else CY(mode == 3 ? 7 : 6); }
            if ((op & 0xf) == 0x3) SETD(m, sub16(m, GETD(m), t16));
            else if ((op & 0xf) == 0xc) sub16(m, m->x, t16);
            else { m->x = t16; ld16(m, t16); }
            break;
        case 0xd:                                                               /* BSR / JSR */
            if (mode == 0) { int8_t o = (int8_t)F8(m); pshs16(m, m->pc); m->pc += o; CY(7); }
            else { ea = ea_mode(m, mode); pshs16(m, m->pc); m->pc = ea; CY(mode == 3 ? 8 : 7); }
            break;
        case 0xf:                                                               /* STX */
            if (mode == 0) { CY(2); break; }
            ea = ea_mode(m, mode); WW(m, ea, m->x); ld16(m, m->x); CY(mode == 3 ? 6 : 5); break;
        }
        break;

    /* ============ 0xC_-0xF_ : B-accumulator / D / U group ============ */
    case 0xc: case 0xd: case 0xe: case 0xf:
        mode = (op >> 4) & 3;
        switch (op & 0xf) {
        case 0x0: case 0x1: case 0x2: case 0x4: case 0x5: case 0x6: case 0x8: case 0x9: case 0xa: case 0xb:
            if (mode == 0) t8 = F8(m); else { ea = ea_mode(m, mode); t8 = RB(m, ea); }
            CY(mode == 0 ? 2 : mode == 3 ? 5 : 4);
            switch (op & 0xf) {
            case 0x0: m->b = sub8(m, m->b, t8, 0); break;
            case 0x1: sub8(m, m->b, t8, 0); break;
            case 0x2: m->b = sub8(m, m->b, t8, m->cc & CC_C); break;
            case 0x4: m->b &= t8; logic8(m, m->b); break;
            case 0x5: logic8(m, m->b & t8); break;
            case 0x6: m->b = t8; logic8(m, t8); break;
            case 0x8: m->b ^= t8; logic8(m, m->b); break;
            case 0x9: m->b = add8(m, m->b, t8, m->cc & CC_C); break;
            case 0xa: m->b |= t8; logic8(m, m->b); break;
            case 0xb: m->b = add8(m, m->b, t8, 0); break;
            }
            break;
        case 0x7:                                                               /* STB */
            if (mode == 0) { CY(2); break; }
            ea = ea_mode(m, mode); WB(m, ea, m->b); logic8(m, m->b); CY(mode == 3 ? 5 : 4); break;
        case 0x3: case 0xc: case 0xe:                                           /* ADDD / LDD / LDU */
            if (mode == 0) { t16 = F16(m); CY((op & 0xf) == 0x3 ? 4 : 3); }
            else { ea = ea_mode(m, mode); t16 = RW(m, ea);
                   if ((op & 0xf) == 0x3) CY(mode == 3 ? 7 : 6); else CY(mode == 3 ? 6 : 5); }
            if ((op & 0xf) == 0x3) SETD(m, add16(m, GETD(m), t16));
            else if ((op & 0xf) == 0xc) { SETD(m, t16); ld16(m, t16); }
            else { m->u = t16; ld16(m, t16); }
            break;
        case 0xd:                                                               /* STD */
            if (mode == 0) { CY(2); break; }
            ea = ea_mode(m, mode); WW(m, ea, GETD(m)); ld16(m, GETD(m)); CY(mode == 3 ? 6 : 5); break;
        case 0xf:                                                               /* STU */
            if (mode == 0) { CY(2); break; }
            ea = ea_mode(m, mode); WW(m, ea, m->u); ld16(m, m->u); CY(mode == 3 ? 6 : 5); break;
        }
        break;
    }
    return m->cyc;
}
