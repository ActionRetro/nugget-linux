/*
 * Nugget Installer: a Mac OS application (System 6 and 7, 68000 and up)
 * that installs Nugget Linux on a Mac OS hard disk, so that holding L at
 * startup boots Linux instead of Mac OS.
 *
 * Install reads the ordinary Nugget Linux boot floppies (in any order, in
 * any drive) and writes into the chosen disk's System Folder:
 *   - "Linux": the compressed kernel and root's part on disk 1 (disk 1's
 *     "Linux" file less the floppy loader's 16 KB stage 2);
 *   - "Linux 2": disk 2's "Linux 2" file as it is, if there's a disk 2;
 *   - "NuggetLoader": our own loader, resource 'NLDR' 128 (loader/: the
 *     ROM runs it as if it were the System), told disk 1's build and disk 2
 *     length; its resource fork keeps the disk's original boot blocks
 *     ('NBBK' 128).
 * Then it adds our chooser (loader/chooser.S, resource 'NCHO' 128) to the
 * disk's boot blocks, keeping Apple's header and code: see README.md.
 * Remove puts the original boot blocks back and deletes those files.
 *
 * Like Apple's Installer it may run from a floppy: everything it needs from
 * its own file is loaded at launch, and it ejects its floppy when it asks
 * for the Nugget Linux ones.
 *
 * Copyright the Nugget Linux authors. GPL-2.0.
 */
#include <Quickdraw.h>
#include <Dialogs.h>
#include <Fonts.h>
#include <Events.h>
#include <Files.h>
#include <Devices.h>
#include <Resources.h>
#include <Memory.h>
#include <OSUtils.h>
#include <ToolUtils.h>
#include <string.h>

#ifndef TARGET_API_MAC_CARBON
#define NewUserItemUPP NewUserItemProc	/* older Dialogs.h */
#endif

enum {
	kInstall = 1, kQuit, kRemove, kText, kFrame, kTitle, kVolume, kSwitch
};

#define BUF_SIZE	(32 * 1024L)
#define ROOT_DIR	2		/* fsRtDirID: a volume's root directory */
#define BB_CODE		0x8A		/* boot block code area: 0x8A..0x3FF */
#define STAGE2_SIZE	0x4000		/* the floppy loader's stage 2, at the start of disk 1's "Linux" */
#define S2_PART2_LEN	32		/* stage 2 header (floppy/layout.h, loader/layout.h) */
#define S2_BUILD_ID	36
#define D2_HDR_SIZE	512

static const unsigned char kLoader[] = "\pNuggetLoader";
static const unsigned char kImage[] = "\pLinux";
static const unsigned char kImage2[] = "\pLinux 2";
static const char kS2Magic[] = "MacPlusLinuxBoot";
static const char kD2Magic[] = "MacPlusLinuxDsk2";

static DialogPtr dlg;
static Ptr buf;
static Boolean busy;		/* installing: Quit is Cancel */
static Boolean cancelled;
static Boolean inserted;	/* a disk was inserted (and mounted) */
static Handle chooser;		/* 'NCHO' 128 and 'NLDR' 128, loaded at start: */
static Handle loader;		/* our own floppy may be ejected later */

/* The disk we install on. */
static struct {
	Boolean ok;
	short vref;		/* volume */
	long dir;		/* its System Folder (blessed folder) */
	short drive, dref;	/* its drive and driver */
	Str255 name;
} tgt;
static short startupDrive;
static short selfVRef;		/* the volume we run from, if a floppy; else 0 */

/* ---- strings ---- */

static void pstrcat(unsigned char *d, const unsigned char *s)
{
	short n = s[0];

	if (d[0] + n > 255)
		n = 255 - d[0];
	BlockMove(s + 1, d + d[0] + 1, n);
	d[0] += n;
}

static void pcat_c(unsigned char *d, const char *s)
{
	while (*s && d[0] < 255)
		d[++d[0]] = *s++;
}

static void pcat_num(unsigned char *d, long n)
{
	Str255 s;

	NumToString(n, s);
	pstrcat(d, s);
}

static long be32(const unsigned char *p)
{
	return (long)p[0] << 24 | (long)p[1] << 16 | (long)p[2] << 8 | p[3];
}

static void put_be32(unsigned char *p, long v)
{
	p[0] = v >> 24;
	p[1] = v >> 16;
	p[2] = v >> 8;
	p[3] = v;
}

static void put_be16(unsigned char *p, short v)
{
	p[0] = v >> 8;
	p[1] = v;
}

/* ---- the dialog ---- */

static Handle item(short i)
{
	short type;
	Handle h;
	Rect r;

	GetDialogItem(dlg, i, &type, &h, &r);
	return h;
}

static void set_text(short i, const unsigned char *s)
{
	SetDialogItemText(item(i), s);
	DrawDialog(dlg);
}

static void say(const unsigned char *s)
{
	set_text(kText, s);
}

static void say_c(const char *s)
{
	Str255 p;

	p[0] = 0;
	pcat_c(p, s);
	say(p);
}

static void enable(short i, Boolean on)
{
	HiliteControl((ControlHandle)item(i), on ? 0 : 255);
}

static void buttons(Boolean installing)
{
	busy = installing;
	enable(kInstall, !installing && tgt.ok);
	enable(kRemove, !installing && tgt.ok);
	enable(kSwitch, !installing);
	SetControlTitle((ControlHandle)item(kQuit),
			(ConstStringPtr)(installing ? "\pCancel" : "\pQuit"));
}

/* The default button's outline. */
static pascal void frame_proc(DialogRef d, DialogItemIndex i)
{
	short type;
	Handle h;
	Rect r;

	GetDialogItem(d, kInstall, &type, &h, &r);
	InsetRect(&r, -4, -4);
	PenSize(3, 3);
	FrameRoundRect(&r, 16, 16);
	PenNormal();
}

/*
 * One round of events. Returns the button clicked, or typed (Return and
 * Enter: Install or Update; Tab: Switch Disk; Command-R: Remove; Command-period and
 * Command-Q: Quit or Cancel), or 0. Sets inserted when a disk was inserted
 * (and mounted, by GetNextEvent).
 */
static short poll(void)
{
	EventRecord ev;
	DialogPtr which;
	short hit = 0;

	SystemTask();
	if (!GetNextEvent(everyEvent, &ev))
		return 0;
	if (ev.what == diskEvt) {
		if (HiWord(ev.message) == noErr)
			inserted = true;
		return 0;
	}
	if (ev.what == keyDown || ev.what == autoKey) {
		char c = ev.message & charCodeMask;
		Boolean cmd = (ev.modifiers & cmdKey) != 0;

		if ((c == '\r' || c == 3) && !busy && tgt.ok)
			hit = kInstall;
		else if (c == '\t' && !busy)
			hit = kSwitch;
		else if (cmd && (c == '.' || c == 'q' || c == 'Q'))
			hit = kQuit;
		else if (cmd && (c == 'r' || c == 'R') && !busy && tgt.ok)
			hit = kRemove;
		if (hit) {
			HiliteControl((ControlHandle)item(hit), 1);
			Delay(8, NULL);
			HiliteControl((ControlHandle)item(hit), 0);
			return hit;
		}
	}
	if (IsDialogEvent(&ev) && DialogSelect(&ev, &which, &hit) && which == dlg)
		return hit;
	return 0;
}

/* ---- files ---- */

static OSErr get_info(short vref, long dir, const unsigned char *name, HFileParam *fp)
{
	memset(fp, 0, sizeof(*fp));
	fp->ioNamePtr = (StringPtr)name;
	fp->ioVRefNum = vref;
	fp->ioDirID = dir;
	return PBHGetFInfoSync((HParmBlkPtr)fp);
}

static Boolean exists(short vref, long dir, const unsigned char *name)
{
	HFileParam fp;

	return get_info(vref, dir, name, &fp) == noErr;
}

static OSErr delete_file(short vref, long dir, const unsigned char *name)
{
	HParamBlockRec pb;

	memset(&pb, 0, sizeof(pb));
	pb.fileParam.ioNamePtr = (StringPtr)name;
	pb.fileParam.ioVRefNum = vref;
	pb.fileParam.ioDirID = dir;
	return PBHDeleteSync(&pb);
}

/* A new empty file in the target's System Folder (replacing any). */
static OSErr create_file(const unsigned char *name, OSType creator, OSType type)
{
	HParamBlockRec pb;
	HFileParam fp;
	OSErr e;

	delete_file(tgt.vref, tgt.dir, name);
	memset(&pb, 0, sizeof(pb));
	pb.fileParam.ioNamePtr = (StringPtr)name;
	pb.fileParam.ioVRefNum = tgt.vref;
	pb.fileParam.ioDirID = tgt.dir;
	e = PBHCreateSync(&pb);
	if (!e)
		e = get_info(tgt.vref, tgt.dir, name, &fp);
	if (e)
		return e;
	fp.ioFlFndrInfo.fdType = type;
	fp.ioFlFndrInfo.fdCreator = creator;
	fp.ioDirID = tgt.dir;
	return PBHSetFInfoSync((HParmBlkPtr)&fp);
}

static OSErr open_fork(short vref, long dir, const unsigned char *name, Boolean rsrc,
		       SignedByte perm, short *ref)
{
	HParamBlockRec pb;
	OSErr e;

	memset(&pb, 0, sizeof(pb));
	pb.ioParam.ioNamePtr = (StringPtr)name;
	pb.ioParam.ioVRefNum = vref;
	pb.fileParam.ioDirID = dir;
	pb.ioParam.ioPermssn = perm;
	e = rsrc ? PBHOpenRFSync(&pb) : PBHOpenSync(&pb);
	*ref = pb.ioParam.ioRefNum;
	return e;
}

static void close_fork(short ref)
{
	ParamBlockRec pb;

	memset(&pb, 0, sizeof(pb));
	pb.ioParam.ioRefNum = ref;
	PBCloseSync(&pb);
}

/* Read or write; *got (if given): how much was read (to an end of file). */
static OSErr rw(short ref, Boolean write, Ptr p, long off, long len, long *got)
{
	ParamBlockRec pb;
	OSErr e;

	memset(&pb, 0, sizeof(pb));
	pb.ioParam.ioRefNum = ref;
	pb.ioParam.ioBuffer = p;
	pb.ioParam.ioReqCount = len;
	pb.ioParam.ioPosMode = fsFromStart;
	pb.ioParam.ioPosOffset = off;
	e = write ? PBWriteSync(&pb) : PBReadSync(&pb);
	if (got)
		*got = pb.ioParam.ioActCount;
	return e;
}

/* Read the start of a file's data fork; noErr if all n bytes came. */
static OSErr read_head(short vref, long dir, const unsigned char *name, Ptr p, long n)
{
	short ref;
	long got = 0;
	OSErr e;

	e = open_fork(vref, dir, name, false, fsRdPerm, &ref);
	if (e)
		return e;
	rw(ref, false, p, 0, n, &got);
	close_fork(ref);
	return got == n ? noErr : eofErr;
}

/* Write a whole fork of a file in the target's System Folder. */
static OSErr write_fork(const unsigned char *name, Boolean rsrc, Ptr p, long n)
{
	short ref;
	OSErr e;

	e = open_fork(tgt.vref, tgt.dir, name, rsrc, fsRdWrPerm, &ref);
	if (e)
		return e;
	e = rw(ref, true, p, 0, n, NULL);
	close_fork(ref);
	return e;
}

static long free_bytes(void)
{
	HParamBlockRec pb;

	memset(&pb, 0, sizeof(pb));
	pb.volumeParam.ioVRefNum = tgt.vref;
	if (PBHGetVInfoSync(&pb))
		return 0;
	return (long)pb.volumeParam.ioVFrBlk * pb.volumeParam.ioVAlBlkSiz;
}

/* Write out the target's catalog and bitmap now, not at shutdown. */
static void flush(void)
{
	ParamBlockRec pb;

	memset(&pb, 0, sizeof(pb));
	pb.volumeParam.ioVRefNum = tgt.vref;
	PBFlushVolSync(&pb);
}

/*
 * Copy a floppy file's data fork, from byte skip on, into a new file of
 * the same name in the target's System Folder.
 */
static OSErr copy_data(short sv, long sd, const unsigned char *name, long skip)
{
	HFileParam src;
	short in, out;
	long off, len;
	OSErr e;
	Str255 s;

	e = get_info(sv, sd, name, &src);
	if (e)
		return e;
	len = src.ioFlLgLen - skip;
	delete_file(tgt.vref, tgt.dir, name);
	if (len + 16384 > free_bytes())
		return dskFulErr;
	e = create_file(name, 'NUGL', 'BINA');
	if (e)
		return e;
	e = open_fork(sv, sd, name, false, fsRdPerm, &in);
	if (e)
		goto out;
	e = open_fork(tgt.vref, tgt.dir, name, false, fsRdWrPerm, &out);
	if (e) {
		close_fork(in);
		goto out;
	}
	for (off = 0; off < len && !e && !cancelled; off += BUF_SIZE) {
		long n = len - off < BUF_SIZE ? len - off : BUF_SIZE;

		e = rw(in, false, buf, skip + off, n, NULL);
		if (!e)
			e = rw(out, true, buf, off, n, NULL);
		s[0] = 0;
		pcat_c(s, "Copying \"");
		pstrcat(s, name);
		pcat_c(s, "\" to \"");
		pstrcat(s, tgt.name);
		pcat_c(s, "\": ");
		pcat_num(s, (off + n) * 100 / len);
		pcat_c(s, "%");
		say(s);
		if (poll() == kQuit)
			cancelled = true;
	}
	close_fork(in);
	close_fork(out);
out:
	if (e || cancelled)
		delete_file(tgt.vref, tgt.dir, name);
	return e;
}

/* ---- NuggetLoader's resource fork: nothing, or 'NBBK' 128 ---- */

/* The resource fork bytes, into p; with the boot blocks bb as 'NBBK' 128 if
 * given. Returns the length. */
static long make_rsrc(unsigned char *p, const unsigned char *bb)
{
	long dlen = bb ? 4 + 1024 : 0;
	long mlen = bb ? 50 : 30;
	unsigned char *m = p + 256 + dlen;

	memset(p, 0, 256 + dlen + mlen);
	put_be32(p, 256);
	put_be32(p + 4, 256 + dlen);
	put_be32(p + 8, dlen);
	put_be32(p + 12, mlen);
	BlockMove(p, m, 16);
	put_be16(m + 24, 28);		/* type list */
	put_be16(m + 26, mlen);		/* name list (empty) */
	if (!bb) {
		put_be16(m + 28, -1);	/* no types */
		return 256 + mlen;
	}
	put_be32(p + 256, 1024);
	BlockMove(bb, p + 260, 1024);
	put_be16(m + 28, 0);		/* one type */
	BlockMove("NBBK", m + 30, 4);
	put_be16(m + 34, 0);		/* one resource */
	put_be16(m + 36, 10);		/* its reference list, from the type list */
	put_be16(m + 38, 128);		/* id */
	put_be16(m + 40, -1);		/* no name */
	/* attributes 0, data at 0, handle 0 */
	return 256 + dlen + mlen;
}

/* The original boot blocks kept in NuggetLoader ('NBBK' 128): noErr if found. */
static OSErr saved_boot_blocks(unsigned char *bb)
{
	short ref;
	long got = 0, doff, moff, tl, n, i;
	unsigned char *p = (unsigned char *)buf;
	OSErr e;

	e = open_fork(tgt.vref, tgt.dir, kLoader, true, fsRdPerm, &ref);
	if (e)
		return e;
	rw(ref, false, buf, 0, 4096, &got);
	close_fork(ref);
	if (got < 16)
		return resNotFound;
	doff = be32(p);
	moff = be32(p + 4);
	if (moff + 30 > got)
		return resNotFound;
	tl = moff + (p[moff + 24] << 8 | p[moff + 25]);
	n = (short)(p[tl] << 8 | p[tl + 1]) + 1;
	for (i = 0; i < n && tl + 10 + 8 * i <= got; i++) {
		unsigned char *t = p + tl + 2 + 8 * i;

		if (!memcmp(t, "NBBK", 4)) {
			unsigned char *r = p + tl + (t[6] << 8 | t[7]);
			long off = doff + ((long)r[5] << 16 | r[6] << 8 | r[7]);

			if (off + 4 + 1024 > got || be32(p + off) != 1024)
				return resNotFound;
			BlockMove(p + off + 4, bb, 1024);
			return bb[0] == 'L' && bb[1] == 'K' ? noErr : resNotFound;
		}
	}
	return resNotFound;
}

/* ---- boot blocks ---- */

static OSErr boot_blocks(Boolean write, Ptr p)
{
	ParamBlockRec pb;

	memset(&pb, 0, sizeof(pb));
	pb.ioParam.ioRefNum = tgt.dref;
	pb.ioParam.ioVRefNum = tgt.drive;
	pb.ioParam.ioBuffer = p;
	pb.ioParam.ioReqCount = 1024;
	pb.ioParam.ioPosMode = fsFromStart;
	pb.ioParam.ioPosOffset = 0;
	return write ? PBWriteSync(&pb) : PBReadSync(&pb);
}

/* Where chooser.S keeps its "orig" word (slot - 2) and the loader's name. */
static long name_slot(void)
{
	long i, n = GetHandleSize(chooser);
	unsigned char *c = (unsigned char *)*chooser;

	for (i = 2; i + 13 <= n; i++)
		if (c[i] == kLoader[0] && !memcmp(c + i + 1, kLoader + 1, kLoader[0]))
			return i;
	return -1;
}

/* Our chooser is in these boot blocks (at the bra's target): where, or 0. */
static short chooser_at(const unsigned char *bb)
{
	long slot = name_slot();
	short off;

	if (slot < 0 || bb[6] != 0x44 || bb[2] != 0x60 || bb[3] != 0)
		return 0;
	off = 4 + (short)(bb[4] << 8 | bb[5]);
	if (off < BB_CODE || off + slot > 1024)
		return 0;
	return memcmp(bb + off, *chooser, slot - 2) ? 0 : off;
}

/* Add the chooser to the boot blocks bb (as read from the disk) and write them. */
static OSErr patch_boot_blocks(unsigned char *bb)
{
	long len = GetHandleSize(chooser), slot = name_slot(), i;
	short off, orig = 0;
	Boolean runs, free_tail = true;
	unsigned char *code;
	OSErr e;

	if (slot < 0)
		return resNotFound;
	/* Their own code runs (System 7) if bbVersion's high byte is 0x44 or
	 * has both top bits set: then we go after it, else over it at 0x8A. */
	runs = bb[6] == 0x44 || (bb[6] & 0xC0) == 0xC0;
	if (runs) {
		if (bb[2] != 0x60)
			return paramErr;
		orig = 4 + (bb[3] ? (signed char)bb[3] : (short)(bb[4] << 8 | bb[5]));
	}
	off = (1024 - len) & ~1;
	for (i = off; i < 1024; i++)
		if (bb[i] != 0 && bb[i] != 0xDA)
			free_tail = false;
	if (!free_tail) {
		if (runs)
			return dskFulErr;
		off = BB_CODE;
	}
	code = bb + off;
	BlockMove(*chooser, code, len);
	put_be16(code + slot - 2, orig);
	bb[2] = 0x60;
	bb[3] = 0;
	put_be16(bb + 4, off - 4);
	bb[6] = 0x44;
	e = boot_blocks(true, (Ptr)bb);
	if (e)
		return e;
	memset(bb, 0, 1024);
	e = boot_blocks(false, (Ptr)bb);	/* read back */
	if (!e && chooser_at(bb) != off)
		e = ioErr;
	return e;
}

/* Is Nugget Linux on the target: 0 no, 1 the files, 2 and the chooser. */
static short installed(void)
{
	if (!exists(tgt.vref, tgt.dir, kLoader))
		return 0;
	if (boot_blocks(false, buf) || !chooser_at((unsigned char *)buf))
		return 1;
	return 2;
}

/* ---- volumes ---- */

/* Eject a floppy we're done with, and forget it if nothing of it is open. */
static void eject(short vref)
{
	ParamBlockRec pb;

	memset(&pb, 0, sizeof(pb));
	pb.volumeParam.ioVRefNum = vref;
	PBEject(&pb);
	memset(&pb, 0, sizeof(pb));
	pb.volumeParam.ioVRefNum = vref;
	PBUnmountVol(&pb);
}

/*
 * The index'th mounted volume, if Nugget Linux can go on it: online, HFS,
 * not a floppy, not locked, with a System Folder (so it can start up).
 */
static Boolean volume(short index, Boolean *any)
{
	HParamBlockRec pb;
	Str255 name;

	memset(&pb, 0, sizeof(pb));
	pb.volumeParam.ioNamePtr = name;
	pb.volumeParam.ioVolIndex = index;
	if (PBHGetVInfoSync(&pb)) {
		*any = false;
		return false;
	}
	*any = true;
	if (pb.volumeParam.ioVDrvInfo == 0 || pb.volumeParam.ioVSigWord != 0x4244 ||
	    pb.volumeParam.ioVDRefNum == -5 || (pb.volumeParam.ioVAtrb & 0x8080) ||
	    pb.volumeParam.ioVFndrInfo[0] == 0)
		return false;
	tgt.ok = true;
	tgt.vref = pb.volumeParam.ioVRefNum;
	tgt.dir = pb.volumeParam.ioVFndrInfo[0];
	tgt.drive = pb.volumeParam.ioVDrvInfo;
	tgt.dref = pb.volumeParam.ioVDRefNum;
	BlockMove(name, tgt.name, name[0] + 1);
	return true;
}

static short tgt_index;

/* The Install button: Update when Nugget Linux is on the disk already. */
static void install_title(Boolean update)
{
	SetControlTitle((ControlHandle)item(kInstall),
			(ConstStringPtr)(update ? "\pUpdate" : "\pInstall"));
}

/* Show the target and what's on it. */
static void show_target(void)
{
	Str255 s;
	short st;

	s[0] = 0;
	if (!tgt.ok) {
		install_title(false);
		pcat_c(s, "Install on: no hard disk with Mac OS");
		set_text(kVolume, s);
		say_c("There is no Mac OS hard disk (HFS, with a System Folder, not "
		      "locked) to install Nugget Linux on.");
		buttons(false);
		return;
	}
	pcat_c(s, "Install on: \"");
	pstrcat(s, tgt.name);
	pcat_c(s, tgt.drive == startupDrive ? "\" (startup disk)" : "\"");
	set_text(kVolume, s);
	st = installed();
	install_title(st != 0);
	s[0] = 0;
	if (st == 2) {
		pcat_c(s, "Nugget Linux is installed on \"");
		pstrcat(s, tgt.name);
		pcat_c(s, "\": hold down L when it starts up the Mac. Update copies "
		       "it again from the floppies; Remove takes it off.");
	} else if (st == 1) {
		pcat_c(s, "Nugget Linux's files are on \"");
		pstrcat(s, tgt.name);
		pcat_c(s, "\", but its startup code isn't (Mac OS was installed "
		       "again?): Update puts it back; Remove takes the files off.");
	} else {
		pcat_c(s, "Installs Nugget Linux on \"");
		pstrcat(s, tgt.name);
		pcat_c(s, "\", next to Mac OS: hold down L when it starts up the Mac "
		       "to start Linux. Install asks for the Nugget Linux floppies.");
	}
	say(s);
	buttons(false);
}

#define MAX_VOLUMES	32
static short eligible[MAX_VOLUMES];

/* The volumes Nugget Linux can go on (indexes; overwrites tgt). */
static short list_targets(void)
{
	short n = 0, i;
	Boolean any = true;

	for (i = 1; n < MAX_VOLUMES; i++) {
		Boolean ok = volume(i, &any);

		if (!any)
			break;
		if (ok)
			eligible[n++] = i;
	}
	return n;
}

static void choose(short k)
{
	Boolean any;

	tgt.ok = false;
	if (k >= 0 && volume(eligible[k], &any))
		tgt_index = eligible[k];
	show_target();
}

/* Pick the startup disk if it can (first), else the next volume that can. */
static void next_target(Boolean first)
{
	short n = list_targets(), k;
	Boolean any;

	for (k = 0; first && k < n; k++)
		if (volume(eligible[k], &any) && tgt.drive == startupDrive) {
			choose(k);
			return;
		}
	for (k = 0; !first && k < n; k++)
		if (eligible[k] > tgt_index) {
			choose(k);
			return;
		}
	choose(n ? 0 : -1);
}

/* After disks came and went: the same target if it's still there. */
static void refresh_target(void)
{
	short n, k, vref = tgt.vref;
	Boolean was = tgt.ok, any;

	n = list_targets();
	for (k = 0; was && k < n; k++)
		if (volume(eligible[k], &any) && tgt.vref == vref) {
			choose(k);
			return;
		}
	next_target(true);
}

/* ---- our own floppy ---- */

/*
 * Load all of our own resources and keep them: the Mac then never needs our
 * file again, which matters once our floppy is ejected.
 */
static void preload(void)
{
	short i, j, nt, nr;
	ResType t;
	Handle h;

	SetResLoad(true);
	nt = Count1Types();
	for (i = 1; i <= nt; i++) {
		Get1IndType(&t, i);
		nr = Count1Resources(t);
		for (j = 1; j <= nr; j++) {
			h = Get1IndResource(t, j);
			if (h)
				HNoPurge(h);
		}
	}
}

/* The floppy we run from (the volume of our resource file), or 0. */
static short own_floppy(void)
{
	FCBPBRec fcb;
	HParamBlockRec pb;

	memset(&fcb, 0, sizeof(fcb));
	fcb.ioRefNum = CurResFile();
	if (PBGetFCBInfoSync(&fcb))
		return 0;
	memset(&pb, 0, sizeof(pb));
	pb.volumeParam.ioVRefNum = fcb.ioFCBVRefNum;
	if (PBHGetVInfoSync(&pb) || pb.volumeParam.ioVDRefNum != -5)	/* .Sony */
		return 0;
	return pb.volumeParam.ioVRefNum;
}

/* Our floppy is in a drive: out with it, to make room for the Nugget ones. */
static void eject_own_floppy(void)
{
	HParamBlockRec pb;

	if (!selfVRef)
		return;
	memset(&pb, 0, sizeof(pb));
	pb.volumeParam.ioVRefNum = selfVRef;
	if (!PBHGetVInfoSync(&pb) && pb.volumeParam.ioVDrvInfo != 0)
		eject(selfVRef);	/* (stays mounted, offline: our file is open) */
}

/* ---- Install ---- */

struct parts {
	Boolean have1, have2;
	long part2_len, build_id;	/* from disk 1's stage 2 */
	long d2_build;			/* from disk 2's header */
};

/*
 * Copy what the mounted volumes (other than the target) have of what we
 * still need: disk 1's "Linux" (starts with the floppy loader's stage 2)
 * and disk 2's "Linux 2" (its header). Eject the floppies used.
 */
static OSErr scan(struct parts *pt)
{
	HParamBlockRec pb;
	unsigned char head[64];
	short i;
	OSErr e;

	for (i = 1; !cancelled; i++) {
		short vref;
		Boolean used = false;

		memset(&pb, 0, sizeof(pb));
		pb.volumeParam.ioVolIndex = i;
		if (PBHGetVInfoSync(&pb))
			break;
		vref = pb.volumeParam.ioVRefNum;
		if (pb.volumeParam.ioVDrvInfo == 0 || vref == tgt.vref)
			continue;
		if (!pt->have1 && !read_head(vref, ROOT_DIR, kImage, (Ptr)head, 48) &&
		    !memcmp(head, kS2Magic, 16)) {
			e = copy_data(vref, ROOT_DIR, kImage, STAGE2_SIZE);
			if (e)
				return e;
			pt->part2_len = be32(head + S2_PART2_LEN);
			pt->build_id = be32(head + S2_BUILD_ID);
			pt->have1 = !cancelled;
			used = true;
		}
		if (!pt->have2 && !cancelled &&
		    !read_head(vref, ROOT_DIR, kImage2, (Ptr)head, 24) &&
		    !memcmp(head, kD2Magic, 16)) {
			e = copy_data(vref, ROOT_DIR, kImage2, 0);
			if (e)
				return e;
			pt->d2_build = be32(head + 16);
			pt->have2 = !cancelled;
			used = true;
		}
		if (used && pb.volumeParam.ioVDRefNum == -5) {	/* .Sony: a floppy */
			eject(vref);
			i = 0;		/* the volume list changed: start over */
		}
	}
	return noErr;
}

static void report(OSErr e, const char *what)
{
	Str255 s;

	s[0] = 0;
	pcat_c(s, what);
	pcat_c(s, " (error ");
	pcat_num(s, e);
	pcat_c(s, ")");
	if (e == dskFulErr)
		pcat_c(s, ": not enough room.");
	say(s);
}

/* NuggetLoader, from 'NLDR' 128, for this build; keeping the boot blocks bb. */
static OSErr write_loader(const struct parts *pt, const unsigned char *bb)
{
	long n = GetHandleSize(loader), i, rlen;
	unsigned char *p = (unsigned char *)buf;
	OSErr e;

	if (n > BUF_SIZE)
		return paramErr;
	BlockMove(*loader, buf, n);
	for (i = 512; i + 48 <= n; i += 2)
		if (!memcmp(p + i, kS2Magic, 16))
			break;
	if (i + 48 > n)
		return paramErr;
	put_be32(p + i + S2_PART2_LEN, pt->part2_len);
	put_be32(p + i + S2_BUILD_ID, pt->build_id);
	if (n + 2048 + 16384 > free_bytes())
		return dskFulErr;
	e = create_file(kLoader, 'NUGL', 'nlod');
	if (!e)
		e = write_fork(kLoader, false, buf, n);
	if (!e) {
		rlen = make_rsrc(p, bb);
		e = write_fork(kLoader, true, buf, rlen);
	}
	return e;
}

static void install(void)
{
	struct parts pt = { 0 };
	unsigned char bb[1024], orig[1024];
	Boolean had_chooser, have_orig, updating = installed() != 0;
	short hit;
	OSErr e;

	cancelled = false;
	inserted = true;		/* look at what's mounted already */
	buttons(true);
	/* The original boot blocks: these, or those kept by a previous install. */
	e = boot_blocks(false, (Ptr)bb);
	if (e || bb[0] != 'L' || bb[1] != 'K') {
		report(e ? e : noMacDskErr, "Couldn't read the disk's boot blocks");
		goto done;
	}
	had_chooser = chooser_at(bb) != 0;
	have_orig = had_chooser ? saved_boot_blocks(orig) == noErr : true;
	if (!had_chooser)
		BlockMove(bb, orig, 1024);

	for (;;) {
		if (inserted) {
			inserted = false;
			e = scan(&pt);
			if (e) {
				report(e, "Copying failed");
				goto done;
			}
			if (pt.have1 && (pt.have2 || !pt.part2_len))
				break;
			eject_own_floppy();
			say_c(!pt.have1 ? "Insert Nugget Linux disk 1 (the boot disk), in any drive."
					: "Insert Nugget Linux disk 2, in any drive.");
		}
		if (cancelled)
			break;
		hit = poll();
		if (hit == kQuit)
			cancelled = true;
	}
	flush();
	if (cancelled) {
		say_c(updating ? "Cancelled: Update again to finish, or Remove."
			       : "Cancelled: Install again to finish, or Remove.");
		goto done;
	}
	if (pt.part2_len && pt.d2_build != pt.build_id) {
		delete_file(tgt.vref, tgt.dir, kImage2);
		say_c("Disk 2 is from a different Nugget Linux than disk 1. Click "
		      "Install again with disks that go together.");
		goto done;
	}
	if (!pt.part2_len)
		delete_file(tgt.vref, tgt.dir, kImage2);
	e = write_loader(&pt, have_orig ? orig : NULL);
	flush();
	if (e) {
		report(e, "Writing NuggetLoader failed");
		goto done;
	}
	if (!had_chooser) {
		say_c("Updating the disk's boot blocks...");
		e = patch_boot_blocks(bb);
		if (e) {
			report(e, "The files are in place, but updating the boot blocks failed");
			goto done;
		}
	}
	buttons(false);
	install_title(true);
	if (!have_orig)
		say_c("Done (but the original boot blocks weren't kept, so Remove "
		      "won't be able to put them back). Hold down L at startup for Linux.");
	else if (updating)
		say_c("Updated. To start Nugget Linux, restart and hold down L "
		      "until the penguin appears. Without L, Mac OS starts as usual.");
	else
		say_c("Done. To start Nugget Linux, restart and hold down L "
		      "until the penguin appears. Without L, Mac OS starts as usual.");
	return;
done:
	flush();
	buttons(false);
}

/* ---- Remove ---- */

static void uninstall(void)
{
	unsigned char bb[1024], orig[1024];
	OSErr e = noErr;

	buttons(true);
	if (!boot_blocks(false, (Ptr)bb) && chooser_at(bb)) {
		e = saved_boot_blocks(orig);
		if (!e)
			e = boot_blocks(true, (Ptr)orig);
		if (e) {
			report(e, "Couldn't put the original boot blocks back; nothing removed");
			buttons(false);
			return;
		}
	}
	delete_file(tgt.vref, tgt.dir, kLoader);
	delete_file(tgt.vref, tgt.dir, kImage);
	delete_file(tgt.vref, tgt.dir, kImage2);
	flush();
	show_target();
	say_c("Nugget Linux was removed from this disk.");
}

/* ---- main ---- */

int main(void)
{
	SysEnvRec env;
	HParamBlockRec pb;
	short type, hit;
	Handle h;
	Rect r;

	InitGraf(&qd.thePort);
	InitFonts();
	InitWindows();
	InitMenus();
	TEInit();
	InitDialogs(NULL);
	InitCursor();
	FlushEvents(everyEvent, 0);

	preload();
	selfVRef = own_floppy();
	buf = NewPtr(BUF_SIZE);
	chooser = GetResource('NCHO', 128);
	loader = GetResource('NLDR', 128);
	dlg = GetNewDialog(128, NULL, (WindowPtr)-1);
	if (!buf || !dlg || !chooser || !loader)
		return 1;
	HNoPurge(chooser);
	HNoPurge(loader);
	GetDialogItem(dlg, kFrame, &type, &h, &r);
	SetDialogItem(dlg, kFrame, type, (Handle)NewUserItemUPP(frame_proc), &r);
	ShowWindow(dlg);
	SetPort(dlg);

	if (!SysEnvirons(1, &env)) {
		memset(&pb, 0, sizeof(pb));
		pb.volumeParam.ioVRefNum = env.sysVRefNum;
		if (!PBHGetVInfoSync(&pb))
			startupDrive = pb.volumeParam.ioVDrvInfo;
	}
	next_target(true);
	for (;;) {
		hit = poll();
		if (hit == kQuit)
			break;
		if (hit == kInstall)
			install();
		else if (hit == kRemove)
			uninstall();
		else if (hit == kSwitch)
			next_target(false);
		if (inserted && !busy) {	/* volumes came: is ours still there? */
			inserted = false;
			refresh_target();
		}
	}
	return 0;
}
