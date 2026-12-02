| Boot block code added to a Mac OS volume: start Nugget Linux instead of
| Mac OS when L is held during startup.
|
| Nugget Installer (or install-hd.py) puts this in the unused end of the
| volume's boot blocks, points the bra at offset 2 here and sets
| bbVersion's high byte to 0x44, so that the ROM (Plus, SE, Classic, LC...) calls it before opening the
| System: jsr 2(a6), a6 = the boot blocks in memory.
|
| - L: replace the System file's name in the boot blocks in memory with
|   ours and return. The ROM then mounts the volume, opens "NuggetLoader"
|   (in the System Folder) as the System, and runs its data fork: our loader.
| - Otherwise: carry on as if we weren't there: jump to the boot blocks'
|   own code if they had some (System 7), else return (System 6: the ROM
|   opens "System").
|
| Keeps a5, a6 and the stack as they are. Position independent.

	.text
	.globl	_start
_start:
	| (Only the keyboard's state: the event queue isn't set up yet, its
	| head is still the $FF the ROM fills low memory with.)
	btst	#5,0x178		| KeyMap: key code 0x25 (L) held?
	beq.s	macos
to_linux:
	lea	name(%pc),%a0
	lea	10(%a6),%a1		| bbSysName (Str15)
	moveq	#15,%d0
3:	move.b	(%a0)+,(%a1)+
	dbra	%d0,3b
	rts
macos:
	move.w	orig(%pc),%d0		| the original code's offset, 0 if none
	beq.s	4f
	jmp	0(%a6,%d0.w)
4:	rts

	.globl	orig
orig:	.word	0			| patched by the installer
name:	.byte	12			| Str15: the loader's name
	.ascii	"NuggetLoader"
	.byte	0,0,0
