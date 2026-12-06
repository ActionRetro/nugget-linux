#!/bin/sh
# nugdesk's fonts, as C headers in $1: the kernel's 6x11 (the Lisa's system
# font), and X's 6x13 (public domain; Microwindows has it compiled), its
# printable ASCII only, a byte a row (the Plus desktop's terminal font).
D=${1:-/tmp}
awk 'BEGIN{print "static const unsigned char font6x11[] = {"} /^\t0x[0-9a-f][0-9a-f],/{print $1} END{print "};"}' \
  /src/linux/lib/fonts/font_6x11.c > $D/font6x11.h
awk 'BEGIN{print "static const unsigned char font6x13[] = {"}
     /_X6x13_bits\[\]/{on=1; next}
     on && /^};/{on=0}
     on && /^0x[0-9a-f][0-9a-f][0-9a-f][0-9a-f],/{ if (n >= 32*13 && n < 127*13) print "0x" substr($1,3,2) ","; n++ }
     END{print "};"}' /desktop/microwindows/src/fonts/compiled/X6x13.c > $D/font6x13.h
# NugMUD's: the kernel's 6x10, 7x14 and 8x16 (GPL), printable ASCII only, a
# byte a row as 6x13's
for f in 6x10 7x14 8x16; do
  h=${f#*x}
  awk -v h=$h -v f=$f 'BEGIN{print "static const unsigned char font" f "[] = {"}
       /^\t0x[0-9a-fA-F][0-9a-fA-F],/{ if (n >= 32*h && n < 127*h) print $1; n++ }
       END{print "};"}' /src/linux/lib/fonts/font_$f.c > $D/font$f.h
done
