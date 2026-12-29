"""いろいろな Z80 の命令を並べた .COM を作る。

使い方: python3 gen_random.py 番号 出力.com

番号が同じなら、同じ内容になる。1つの .COM に命令の種類の半分が入り、
続き番号の偶数と奇数（2 と 3 など）で全体になる。
"""
import random
import sys

seed = int(sys.argv[1])
random.seed(seed)
out = bytearray()


def word(lo, hi):
    v = random.randrange(lo, hi)
    return [v & 255, v >> 8]


def setup_registers(block):
    """レジスタに、プログラムを壊さない範囲の値を入れる"""
    out.extend([0x31] + word(0x9000, 0x9800))           # LD SP,nn
    out.extend([0x21] + word(0x8000, 0x8800))           # LD HL,nn
    if random.random() < .3:
        out.extend([0xE5, 0xF1])                        # PUSH HL; POP AF
    out.extend([0x3e, random.randrange(256),            # LD A,n; 演算 n
                random.choice([0xc6, 0xd6, 0xee, 0xe6]), random.randrange(256)])
    out.extend([0x11] + word(0x8800, 0x8f00))           # LD DE,nn
    # ブロック命令では、繰り返しの回数を少なくする
    out.extend([0x01] + ([random.randrange(1, 4), 0] if block
                         else word(0x8080, 0x8f00)))    # LD BC,nn
    out.extend([0xdd, 0x21] + word(0xa100, 0xa800))     # LD IX,nn
    out.extend([0xfd, 0x21] + word(0xa100, 0xa800))     # LD IY,nn


# HALT、接頭辞、LD SP,nn
SKIP = {0x76, 0xcb, 0xed, 0xdd, 0xfd, 0x31}
# 2バイトの値か番地が続く命令
WORD_OPERAND = {0x01, 0x11, 0x21, 0x22, 0x2a, 0x32, 0x3a}


def encode_main(op, prefix):
    """接頭辞なし、または DD / FD の命令。扱わないものは None"""
    x, y, z = op >> 6, (op >> 3) & 7, op & 7
    head = [prefix] if prefix else []
    operand = []
    uses_memory = ((x == 1 and (y == 6 or z == 6)) or (x == 2 and z == 6)
                   or op in (0x34, 0x35, 0x36))
    if prefix and uses_memory:
        operand.append(random.randrange(256))           # IX+d の d
    if op in (0xc3, 0xcd) or (x == 3 and z in (2, 4)):  # JP、CALL は次の命令へ
        target = 0x100 + len(out) + len(head) + 3
        return head + [op, target & 255, target >> 8]
    if op in (0x10, 0x18) or (x == 0 and z == 0 and y >= 4):
        return head + [op, 0]                           # DJNZ、JR も次の命令へ
    if op in (0xc9, 0xe9) or (x == 3 and z in (0, 7)):  # RET、JP (HL)、RST
        return None
    if op in WORD_OPERAND:
        operand += word(0x8000, 0x8f00)
    elif z == 6 and x in (0, 3) or op in (0xd3, 0xdb):
        operand.append(random.randrange(256))
    return head + [op] + operand


ops = []
for prefix in (0, 0xdd, 0xfd):
    ops += [('main', op, prefix) for op in range(256) if op not in SKIP]
    ops += [('cb', op, prefix) for op in range(256)]
ops += [('ed', op, 0) for op in range(256)]

# 続き番号の2つで、全部の命令を半分ずつ受け持つ
random.seed(seed // 2)
random.shuffle(ops)
half = len(ops) // 2
ops = ops[:half] if seed % 2 else ops[half:]
random.seed(seed)

for kind, op, prefix in ops:
    if kind == 'ed' and (op == 0x7b or (op & 0xc7) == 0x45):
        continue                                        # LD SP,(nn)、RETN、RETI
    if kind == 'main' and encode_main(op, prefix) is None:
        continue
    setup_registers(kind == 'ed' and op >= 0xb0)
    if kind == 'main':
        out.extend(encode_main(op, prefix))
    elif kind == 'cb':
        out.extend([prefix, 0xcb, random.randrange(256), op] if prefix
                   else [0xcb, op])
    else:
        out.extend([0xed, op])
        if (op & 0xc7) == 0x43:                         # LD (nn),rr / LD rr,(nn)
            out.extend(word(0x8000, 0x8f00))
    # SCF、CCF、EX AF,AF'、EXX、EX DE,HL、CPL、DAA を混ぜる
    for _ in range(random.randrange(3)):
        out.append(random.choice([0x37, 0x3f, 0x08, 0xd9, 0xeb, 0x2f, 0x27]))
out += bytes([0x31, 0xe0, 0xfe, 0xc3, 0, 0])            # LD SP,FEE0; JP 0

with open(sys.argv[2], 'wb') as f:
    f.write(out)
