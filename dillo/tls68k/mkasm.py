#!/usr/bin/env python3
"""mkasm.py OUT.S: nugp256's 256-bit multiply and square in 68030 assembly
(nugp256_mul16, nugp256_sqr16: c[16] = a[8] * b[8], the words least first),
unrolled, by columns (product scanning): each column's products summed into
three registers (mulu.l's 64-bit product, then add.l / addx.l / addx.l), its
low word stored, the three rotated. The square: a column's two products
a[i]*a[j] and a[j]*a[i] multiplied once, added twice -- 36 multiplies, not
64.

    void nugp256_mul16(uint32_t c[16], const uint32_t a[8], const uint32_t b[8]);
    void nugp256_sqr16(uint32_t c[16], const uint32_t a[8]);

(SVR4's m68k calls: the arguments on the stack; d0-d1/a0-a1 free, the rest
kept.)"""
import sys


def gen(name, square):
    out = []
    o = out.append
    o("\t.globl\t%s" % name)
    o("\t.type\t%s, @function" % name)
    o("%s:" % name)
    o("\tmoveml\t%d2-%d5/%a2,%sp@-")            # 5 registers: 20 bytes
    o("\tmoveal\t%sp@(24),%a0")                  # c
    o("\tmoveal\t%sp@(28),%a1")                  # a
    o("\tmoveal\t%%sp@(%d),%%a2" % (28 if square else 32))  # b (a, squared)
    o("\tmoveq\t#0,%d5")                          # (zero, for addx)
    acc = ["%d2", "%d3", "%d4"]
    for r in acc:
        o("\tmoveq\t#0,%s" % r)
    for k in range(15):
        lo, mid, hi = acc
        for i in range(max(0, k - 7), min(7, k) + 1):
            j = k - i
            if square and j < i:
                continue
            o("\tmovel\t%%a1@(%d),%%d0" % (4 * i))
            o("\tmulul\t%%a2@(%d),%%d1:%%d0" % (4 * j))
            times = 2 if square and i != j else 1
            for _ in range(times):
                o("\taddl\t%%d0,%s" % lo)
                o("\taddxl\t%%d1,%s" % mid)
                o("\taddxl\t%%d5,%s" % hi)
        o("\tmovel\t%s,%%a0@(%d)" % (lo, 4 * k))
        o("\tmoveq\t#0,%s" % lo)
        acc = [mid, hi, lo]
    o("\tmovel\t%s,%%a0@(60)" % acc[0])
    o("\tmoveml\t%sp@+,%d2-%d5/%a2")
    o("\trts")
    o("\t.size\t%s, .-%s" % (name, name))
    return out


lines = ["/* nugp256's multiply and square, 68030: made by mkasm.py */", "\t.text"]
lines += gen("nugp256_mul16", False)
lines += gen("nugp256_sqr16", True)
lines.append('\t.section\t.note.GNU-stack,"",@progbits')
open(sys.argv[1], "w").write("\n".join(lines) + "\n")
