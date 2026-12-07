"""Minimal Motorola 6801 / Hitachi HD6301 disassembler (flat 64 KB image)."""
import sys
T = {}
for c, n in {0x01:'NOP',0x04:'LSRD',0x05:'ASLD',0x06:'TAP',0x07:'TPA',0x08:'INX',0x09:'DEX',0x0A:'CLV',0x0B:'SEV',0x0C:'CLC',0x0D:'SEC',
             0x0E:'CLI',0x0F:'SEI',0x10:'SBA',0x11:'CBA',0x16:'TAB',0x17:'TBA',0x18:'XGDX',0x19:'DAA',0x1A:'SLP',0x1B:'ABA',
             0x30:'TSX',0x31:'INS',0x32:'PULA',0x33:'PULB',0x34:'DES',0x35:'TXS',0x36:'PSHA',0x37:'PSHB',0x38:'PULX',0x39:'RTS',
             0x3A:'ABX',0x3B:'RTI',0x3C:'PSHX',0x3D:'MUL',0x3E:'WAI',0x3F:'SWI'}.items(): T[c] = (n, 'inh')
for i, n in enumerate(['BRA','BRN','BHI','BLS','BCC','BCS','BNE','BEQ','BVC','BVS','BPL','BMI','BGE','BLT','BGT','BLE']): T[0x20 + i] = (n, 'rel')
un = {0:'NEG',3:'COM',4:'LSR',6:'ROR',7:'ASR',8:'ASL',9:'ROL',0xA:'DEC',0xC:'INC',0xD:'TST',0xF:'CLR'}
for k, n in un.items(): T[0x40 + k] = (n + 'A', 'inh'); T[0x50 + k] = (n + 'B', 'inh'); T[0x60 + k] = (n, 'idx'); T[0x70 + k] = (n, 'ext')
T[0x6E] = ('JMP', 'idx'); T[0x7E] = ('JMP', 'ext')
for c, n in {0x61:'AIM',0x62:'OIM',0x65:'EIM',0x6B:'TIM'}.items(): T[c] = (n, 'imidx'); T[c + 0x10] = (n, 'imdir')
acc = {0:'SUB',1:'CMP',2:'SBC',4:'AND',5:'BIT',6:'LDA',7:'STA',8:'EOR',9:'ADC',0xA:'ORA',0xB:'ADD'}
for base, r in ((0x80, 'A'), (0xC0, 'B')):
    for k, n in acc.items():
        for mi, mode in enumerate(('imm', 'dir', 'idx', 'ext')):
            if n == 'STA' and mode == 'imm': continue
            T[base + mi * 16 + k] = (n + r, mode)
for mi, mode in enumerate(('imm16', 'dir', 'idx', 'ext')):
    T[0x83 + mi * 16] = ('SUBD', mode); T[0x8C + mi * 16] = ('CPX', mode); T[0x8E + mi * 16] = ('LDS', mode)
    T[0xC3 + mi * 16] = ('ADDD', mode); T[0xCC + mi * 16] = ('LDD', mode); T[0xCE + mi * 16] = ('LDX', mode)
    if mi:
        T[0x8D + mi * 16] = ('JSR', mode); T[0x8F + mi * 16] = ('STS', mode); T[0xCD + mi * 16] = ('STD', mode); T[0xCF + mi * 16] = ('STX', mode)
T[0x8D] = ('BSR', 'rel')
def dis(m, pc):
    s = pc; op = m[pc]; pc += 1
    if op not in T: return s, pc, 'FCB $%02X' % op
    n, mode = T[op]
    if mode == 'inh': a = ''
    elif mode == 'rel': o = m[pc]; pc += 1; a = '$%04X' % ((pc + (o - 256 if o > 127 else o)) & 0xffff)
    elif mode == 'imm': a = '#$%02X' % m[pc]; pc += 1
    elif mode == 'imm16': a = '#$%04X' % (m[pc] << 8 | m[pc + 1]); pc += 2
    elif mode == 'dir': a = '<$%02X' % m[pc]; pc += 1
    elif mode == 'idx': a = '%d,X' % m[pc]; pc += 1
    elif mode == 'ext': a = '$%04X' % (m[pc] << 8 | m[pc + 1]); pc += 2
    elif mode == 'imidx': a = '#$%02X,%d,X' % (m[pc], m[pc + 1]); pc += 2
    elif mode == 'imdir': a = '#$%02X,<$%02X' % (m[pc], m[pc + 1]); pc += 2
    return s, pc, '%-5s %s' % (n, a)
if __name__ == '__main__':
    m = open(sys.argv[1], 'rb').read(); pc = int(sys.argv[2], 16); end = int(sys.argv[3], 16)
    while pc < end:
        s, pc, t = dis(m, pc)
        print('%04X  %-12s %s' % (s, ' '.join('%02X' % m[i] for i in range(s, pc)), t))
