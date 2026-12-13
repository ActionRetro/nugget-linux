#!/usr/bin/env python3
"""The Trash's icons (nugdesk.c's eb, em, fb, fm): the can as it is, its lid
drawn here -- empty, closed; full, its lid lifted off and tipped, paper showing. Prints them
as text, then as the C arrays."""
import sys
N=32
eb=[0x00000000,0x00000000,0x0003c000,0x00042000,0x0ffffff0,0x10000008,0x10000008,0x10000008,0x0ffffff0,0x03ffffc0,0x02000040,0x02000040,0x02222240]+[0x02444440]*14+[0x02222240,0x02000040,0x02000040,0x01ffff80,0]
em=[0,0,0x0003c000,0x0007e000,0x0ffffff0,0x1ffffff8,0x1ffffff8,0x1ffffff8,0x0ffffff0]+[0x03ffffc0]*21+[0x01ffff80,0]
def rows(v): return [[(v[y]>>(31-x))&1 for x in range(N)] for y in range(N)]
def words(g): return [int(''.join(map(str,r)),2) for r in g]
def line(g,x0,y0,x1,y1):
    dx=abs(x1-x0); dy=-abs(y1-y0); sx=1 if x0<x1 else -1; sy=1 if y0<y1 else -1; e=dx+dy
    while True:
        g[y0][x0]=1
        if x0==x1 and y0==y1: break
        if 2*e>=dy: e+=dy; x0+=sx
        if 2*e<=dx: e+=dx; y0+=sy
# the can: rows 9 on, as now
def can(): return rows(eb), rows(em)
def empty():
    b,m=can()
    for y in range(9): b[y]=[0]*N; m[y]=[0]*N
    for x in range(14,18): b[4][x]=m[4][x]=1            # the handle
    b[5][13]=b[5][18]=1
    for x in range(13,19): m[5][x]=1
    for x in range(4,28): b[6][x]=b[8][x]=1              # the lid: 24 wide, 3 tall,
    b[7][4]=b[7][27]=1                                   # square at its ends (a dot
    for y in (6,7,8):                                    # alone got lost in the gray)
        for x in range(4,28): m[y][x]=1
    return b,m
def full():
    b,m=can()
    for y in range(9): b[y]=[0]*N; m[y]=[0]*N
    # the lid: the closed one's (24 wide, 3 tall), lifted off and tipped --
    # its left a row higher (one step, left of the handle: a slant drawn a
    # pixel at a time, a lid's 3 rows went to a jagged blob)
    def lid(x0,x1,top,lend,rend):
        for x in range(x0,x1+1):
            b[top][x]=b[top+2][x]=1
            for y in range(top,top+3): m[y][x]=1
        for x,on in ((x0,lend),(x1,rend)):
            if on:
                for y in range(top,top+3): b[y][x]=1
    lid(4,9,2,1,0)
    lid(10,27,3,0,1)
    for x in range(14,18): b[1][x]=m[1][x]=m[2][x]=1     # the handle, as closed
    b[2][13]=b[2][18]=m[2][13]=m[2][18]=1
    # what's in it: crumpled paper, between the lid and the rim
    junk=["...##.....#.#.....##..",
          "..#..#...#.#.#...#..#.",
          ".#....#.#.....#.#....#"]
    for dy,r in enumerate(junk):
        for dx,c in enumerate(r):
            if c=='#': b[6+dy][5+dx]=1
    for y,(a,c) in zip((6,7,8),((8,24),(7,25),(6,26))):
        for x in range(a,c+1): m[y][x]=1
    return b,m
def show(b,m):
    for y in range(N): print(''.join('#' if b[y][x] else ('.' if m[y][x] else ' ') for x in range(N)))
b,m=empty(); show(b,m); E=(words(b),words(m)); print()
b,m=full(); show(b,m); F=(words(b),words(m))
for name,v in (('eb',E[0]),('em',E[1]),('fb',F[0]),('fm',F[1])):
    print('%s: ' % name + ', '.join('0x%08x' % x for x in v))
