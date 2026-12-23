#!/usr/bin/env python3
"""mksyms.py: nm -n's output (stdin) to C -- the program's functions, by
address, for Window_Nug.c's timing.txt (make-classicube.sh)."""
import sys
syms = []
for l in sys.stdin:
    p = l.split()
    if len(p) == 3 and p[1] in 'tT':
        syms.append((int(p[0], 16), p[2]))
print('/* (made by mksyms.py) */')
print('const int nug_sym_n = %d;' % len(syms))
print('const unsigned long nug_sym_addr[] = {')
for a, _ in syms:
    print('\t0x%x,' % a)
print('};')
print('const char *const nug_sym_name[] = {')
for _, n in syms:
    print('\t"%s",' % n)
print('};')
