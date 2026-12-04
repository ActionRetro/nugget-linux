/* lisa/test/asmtest.c's half in assembly: the kernel's own file (each name
 * "test..."), then the programs' string routines (each "u...") */
#define ASMTEST
#include "/src/linux/arch/m68k/lib/lib68000.S"
#undef FN
#define FN(x) u##x
#include "/userland/str68000.S"
