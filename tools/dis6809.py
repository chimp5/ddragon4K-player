"""Minimal Motorola 6809 disassembler for reverse engineering (reads a flat 64 KB image)."""
import sys
R8 = {}
def t(code, name, mode): R8[code] = (name, mode)
# mode: inh, imm8, imm16, dir, ext, idx, rel8, rel16, tfr, psh
ops = """
00 NEG dir;03 COM dir;04 LSR dir;06 ROR dir;07 ASR dir;08 ASL dir;09 ROL dir;0A DEC dir;0C INC dir;0D TST dir;0E JMP dir;0F CLR dir
12 NOP inh;13 SYNC inh;16 LBRA rel16;17 LBSR rel16;19 DAA inh;1A ORCC imm8;1C ANDCC imm8;1D SEX inh;1E EXG tfr;1F TFR tfr
20 BRA rel8;21 BRN rel8;22 BHI rel8;23 BLS rel8;24 BCC rel8;25 BCS rel8;26 BNE rel8;27 BEQ rel8;28 BVC rel8;29 BVS rel8;2A BPL rel8;2B BMI rel8;2C BGE rel8;2D BLT rel8;2E BGT rel8;2F BLE rel8
30 LEAX idx;31 LEAY idx;32 LEAS idx;33 LEAU idx;34 PSHS psh;35 PULS psh;36 PSHU psh;37 PULU psh;39 RTS inh;3A ABX inh;3B RTI inh;3C CWAI imm8;3D MUL inh;3F SWI inh
40 NEGA inh;43 COMA inh;44 LSRA inh;46 RORA inh;47 ASRA inh;48 ASLA inh;49 ROLA inh;4A DECA inh;4C INCA inh;4D TSTA inh;4F CLRA inh
50 NEGB inh;53 COMB inh;54 LSRB inh;56 RORB inh;57 ASRB inh;58 ASLB inh;59 ROLB inh;5A DECB inh;5C INCB inh;5D TSTB inh;5F CLRB inh
60 NEG idx;63 COM idx;64 LSR idx;66 ROR idx;67 ASR idx;68 ASL idx;69 ROL idx;6A DEC idx;6C INC idx;6D TST idx;6E JMP idx;6F CLR idx
70 NEG ext;73 COM ext;74 LSR ext;76 ROR ext;77 ASR ext;78 ASL ext;79 ROL ext;7A DEC ext;7C INC ext;7D TST ext;7E JMP ext;7F CLR ext
"""
for line in ops.strip().split('\n'):
    for e in line.split(';'):
        c, n, m = e.split(); t(int(c, 16), n, m)
ab = [('SUB',0),('CMP',1),('SBC',2),(None,3),('AND',4),('BIT',5),('LD',6),('ST',7),('EOR',8),('ADC',9),('OR',10),('ADD',11)]
for base, reg in ((0x80, 'A'), (0xC0, 'B')):
    for nm, k in ab:
        if nm is None: continue
        for mi, mode in enumerate(('imm8', 'dir', 'idx', 'ext')):
            if nm == 'ST' and mode == 'imm8': continue
            t(base + mi * 16 + k, nm + reg, mode)
for mi, mode in enumerate(('imm16', 'dir', 'idx', 'ext')):
    t(0x83 + mi * 16, 'SUBD', mode); t(0xC3 + mi * 16, 'ADDD', mode)
    t(0x8C + mi * 16, 'CMPX', mode); t(0xCC + mi * 16, 'LDD', mode); t(0x8E + mi * 16, 'LDX', mode); t(0xCE + mi * 16, 'LDU', mode)
    if mode != 'imm16':
        t(0x8F + mi * 16, 'STX', mode); t(0xCD + mi * 16, 'STD', mode); t(0xCF + mi * 16, 'STU', mode)
    t(0x8D + mi * 16, 'JSR' if mi else 'BSR', mode if mi else 'rel8')
P10 = {0x3F: ('SWI2', 'inh')}
for mi, mode in enumerate(('imm16', 'dir', 'idx', 'ext')):
    P10[0x83 + mi * 16] = ('CMPD', mode); P10[0x8C + mi * 16] = ('CMPY', mode); P10[0x8E + mi * 16] = ('LDY', mode); P10[0xCE + mi * 16] = ('LDS', mode)
    if mode != 'imm16': P10[0x8F + mi * 16] = ('STY', mode); P10[0xCF + mi * 16] = ('STS', mode)
for c in range(0x21, 0x30): P10[c] = ('L' + R8[c][0], 'rel16')
P11 = {0x3F: ('SWI3', 'inh')}
for mi, mode in enumerate(('imm16', 'dir', 'idx', 'ext')):
    P11[0x83 + mi * 16] = ('CMPU', mode); P11[0x8C + mi * 16] = ('CMPS', mode)
REGS = ['D', 'X', 'Y', 'U', 'S', 'PC', '?', '?', 'A', 'B', 'CC', 'DP', '?', '?', '?', '?']
IR = ['X', 'Y', 'U', 'S']
def idx(mem, pc):
    pb = mem[pc]; pc += 1; r = IR[(pb >> 5) & 3]
    if not pb & 0x80:
        o = pb & 0x1f; o = o - 32 if o & 16 else o; return '%d,%s' % (o, r), pc
    ind = pb & 0x10; k = pb & 0x0f
    if k == 0: s = ',%s+' % r
    elif k == 1: s = ',%s++' % r
    elif k == 2: s = ',-%s' % r
    elif k == 3: s = ',--%s' % r
    elif k == 4: s = ',%s' % r
    elif k == 5: s = 'B,%s' % r
    elif k == 6: s = 'A,%s' % r
    elif k == 8: o = mem[pc]; pc += 1; s = '%d,%s' % (o - 256 if o > 127 else o, r)
    elif k == 9: o = mem[pc] << 8 | mem[pc + 1]; pc += 2; s = '$%04X,%s' % (o, r)
    elif k == 11: s = 'D,%s' % r
    elif k == 12: o = mem[pc]; pc += 1; o = o - 256 if o > 127 else o; s = '$%04X,PCR' % ((pc + o) & 0xffff)
    elif k == 13: o = mem[pc] << 8 | mem[pc + 1]; pc += 2; s = '$%04X,PCR' % ((pc + o) & 0xffff)
    elif k == 15: o = mem[pc] << 8 | mem[pc + 1]; pc += 2; s = '$%04X' % o
    else: s = '??'
    return ('[%s]' % s) if ind else s, pc
def dis(mem, pc):
    start = pc; op = mem[pc]; pc += 1; tab = R8
    if op == 0x10: tab = P10; op = mem[pc]; pc += 1
    elif op == 0x11: tab = P11; op = mem[pc]; pc += 1
    if op not in tab: return start, pc, 'FCB $%02X' % mem[start]
    nm, mode = tab[op]; arg = ''
    if mode == 'imm8': arg = '#$%02X' % mem[pc]; pc += 1
    elif mode == 'imm16': arg = '#$%04X' % (mem[pc] << 8 | mem[pc + 1]); pc += 2
    elif mode == 'dir': arg = '<$%02X' % mem[pc]; pc += 1
    elif mode == 'ext': arg = '$%04X' % (mem[pc] << 8 | mem[pc + 1]); pc += 2
    elif mode == 'idx': arg, pc = idx(mem, pc)
    elif mode == 'rel8': o = mem[pc]; pc += 1; arg = '$%04X' % ((pc + (o - 256 if o > 127 else o)) & 0xffff)
    elif mode == 'rel16': o = mem[pc] << 8 | mem[pc + 1]; pc += 2; arg = '$%04X' % ((pc + (o - 65536 if o > 32767 else o)) & 0xffff)
    elif mode == 'tfr': b = mem[pc]; pc += 1; arg = '%s,%s' % (REGS[b >> 4], REGS[b & 15])
    elif mode == 'psh':
        b = mem[pc]; pc += 1; names = ['CC', 'A', 'B', 'DP', 'X', 'Y', 'U' if nm[-1] == 'S' else 'S', 'PC']
        arg = ','.join(names[i] for i in range(8) if b >> i & 1)
    return start, pc, '%-5s %s' % (nm, arg)
if __name__ == '__main__':
    # usage: dis6809.py image.bin start end
    mem = open(sys.argv[1], 'rb').read()
    pc = int(sys.argv[2], 16); end = int(sys.argv[3], 16)
    while pc < end:
        s, pc, txt = dis(mem, pc)
        print('%04X  %-12s %s' % (s, ' '.join('%02X' % mem[i] for i in range(s, pc)), txt))
