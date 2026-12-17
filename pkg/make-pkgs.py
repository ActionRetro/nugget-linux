#!/usr/bin/env python3
"""make-pkgs.py: Nugget Linux's packages for nugpkg (the 68030 Macs), made on
the host from recipes (pkg/recipes/NAME.recipe) -- Debian's m68k packages,
from a dated snapshot of its ports archive (SNAPSHOT, pinned: the same each
time), checked against its Packages index's SHA-256, and our own files.

  make-pkgs.py OUTDIR [NAME...]   the packages (all recipes, or those named)
                                  into OUTDIR, with OUTDIR/INDEX
  make-pkgs.py --base OUT.tar     the base image's C library (glibc, libgcc)
                                  from the same snapshot: mac030/make-mac030.sh's
  make-pkgs.py --zlib OUTDIR      zlib, static (libz.a, zlib.h): nugpkg's own
                                  gunzip -- twice BusyBox's speed on a 68030

A package (NAME_VERSION.nugpkg) is a gzip'd tar of its files, their paths
from / (usr/bin/gcc), owned by root, with its manifest in it at
var/lib/nugpkg/info/NAME.manifest. The .debs' files are streamed from their
data.tar straight into it: nothing unpacked on the host's own disk (a Mac's
is case-insensitive).

A recipe, "Key: value" lines (a value going on in indented lines):
  Package, Version, Description   (Description's first line its summary)
  Debian: the Debian packages wanted -- they and what they need, less
          what the base image has (BASE) and Skip
  Skip: Debian packages not taken (a Debian system's own: dpkg, perl...)
  Exclude: paths left out (a path, or a path's start: usr/share/doc)
  Files: SRC:DEST pairs -- SRC from pkg/files, or build/... from pkg/build
         (%20 a space in either)
  Links: DEST:TARGET pairs -- symbolic links, what Debian's install scripts
         make (update-alternatives: vim's /usr/bin/vim, mawk's awk), which
         nugpkg doesn't run
  Depends: other nugpkg packages -- their Debian packages not in this one
  CABundle: DEST -- the certificates' bundle (ca-certificates's .crt files,
         one after another), as Debian's update-ca-certificates makes it

A package's first member is its file list (var/lib/nugpkg/info/NAME.list,
as tar -t says them): nugpkg reads it from the package's start and stops,
not the whole package gunzipped first just to list it. Debian packages two
recipes both need (a library) are in both: nugpkg shares their files.
"""
import gzip, hashlib, io, json, lzma, os, re, sys, tarfile, time, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
SNAPSHOT = "20261216T183812Z"
ARCHIVE = "https://snapshot.debian.org/archive/debian-ports/%s/" % SNAPSHOT
CACHE = os.path.join(HERE, "build", "cache")
# what the base image has: its C library, from this snapshot too
BASE = ["libc6", "libgcc-s2", "gcc-16-base"]
# (every recipe's) a Debian system's own, not taken -- unless a recipe names
# one itself (build-essential's diffutils, perl's perl-base) -- and
# what's left out of every package
SKIP = set("dpkg debconf perl-base tar coreutils bash dash debianutils base-files libc-bin gzip sed "
           "grep findutils diffutils install-info sensible-utils init-system-helpers usrmerge "
           "libdebconfclient0 adduser passwd login util-linux mount systemd systemd-sysv "
           "libsystemd0 libudev1 lsb-base readline-common".split())
EXCLUDE = ("usr/share/doc usr/share/man usr/share/info usr/share/locale usr/share/lintian usr/share/bug "
           "usr/share/doc-base usr/share/menu usr/share/applications usr/share/icons usr/share/pixmaps "
           "usr/share/bash-completion usr/share/zsh usr/share/fish").split()


def fetch(url, path, sha256=None):
    if not os.path.exists(path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        print("fetching", url, file=sys.stderr)
        tmp = path + ".part"
        with urllib.request.urlopen(url) as r, open(tmp, "wb") as f:
            while True:
                b = r.read(1 << 16)
                if not b:
                    break
                f.write(b)
        os.rename(tmp, path)
    if sha256:
        h = hashlib.sha256(open(path, "rb").read()).hexdigest()
        if h != sha256:
            os.remove(path)
            sys.exit("%s: SHA-256 %s, not the index's %s" % (path, h, sha256))
    return path


def packages():
    """the snapshot's m68k index: name -> its fields (the first of each)"""
    p = fetch(ARCHIVE + "dists/unstable/main/binary-m68k/Packages.xz",
              os.path.join(CACHE, SNAPSHOT, "Packages.xz"))
    pk, cur, last = {}, {}, None
    for line in lzma.open(p, "rt", encoding="utf-8", errors="replace"):
        if line == "\n":
            if "Package" in cur and "Filename" in cur:
                pk.setdefault(cur["Package"], cur)
            cur, last = {}, None
        elif line[0] in " \t":
            if last:
                cur[last] += "\n" + line.rstrip("\n")
        else:
            k, _, v = line.partition(":")
            cur[k] = v.strip()
            last = k
    prov = {}
    for n, d in pk.items():
        for v in d.get("Provides", "").split(","):
            m = re.match(r"\s*([a-z0-9.+-]+)", v)
            if m:
                prov.setdefault(m.group(1), n)
    return pk, prov


def closure(pk, prov, roots, skip):
    """the packages roots need, those in skip (and BASE) left out"""
    def deps(p):
        out = []
        for f in ("Pre-Depends", "Depends"):
            for alt in pk[p].get(f, "").split(","):
                for a in alt.split("|"):
                    m = re.match(r"\s*([a-z0-9.+-]+)", a)
                    if not m:
                        continue
                    n = m.group(1)
                    if n in pk:
                        out.append(n)
                        break
                    if n in prov:
                        out.append(prov[n])
                        break
        return out
    seen, todo = set(), list(roots)
    while todo:
        p = todo.pop()
        if p in seen or p in skip or p in BASE or p not in pk:
            continue
        seen.add(p)
        todo += deps(p)
    missing = [r for r in roots if r not in pk]
    if missing:
        sys.exit("not in the snapshot: " + " ".join(missing))
    return sorted(seen)


def deb(pk, name):
    d = pk[name]
    return fetch(ARCHIVE + d["Filename"], os.path.join(CACHE, "debs", os.path.basename(d["Filename"])),
                 d.get("SHA256"))


def deb_data(path):
    """a .deb's data.tar, opened (an ar archive: its members in turn)"""
    f = open(path, "rb")
    if f.read(8) != b"!<arch>\n":
        sys.exit(path + ": not a .deb")
    while True:
        h = f.read(60)
        if len(h) < 60:
            sys.exit(path + ": no data.tar")
        name, size = h[:16].decode().strip().rstrip("/"), int(h[48:58])
        body = f.read(size)
        if size & 1:
            f.read(1)
        if name.startswith("data.tar"):
            if name.endswith(".xz"):
                body = lzma.decompress(body)
            elif name.endswith(".zst"):
                sys.exit(path + ": zstd-packed (python has no zstd here)")
            elif name.endswith(".gz"):
                body = gzip.decompress(body)
            return tarfile.open(fileobj=io.BytesIO(body))


def norm(name):
    name = name[2:] if name.startswith("./") else name
    return name.rstrip("/")


def excluded(path, excl):
    return any(path == e or path.startswith(e + "/") for e in excl)


def read_recipe(path):
    r, last = {}, None
    for line in open(path):
        if not line.strip() or line.startswith("#"):
            continue
        if line[0] in " \t" and last:
            r[last] += "\n" + line.strip()
            continue
        k, _, v = line.partition(":")
        r[k.strip()] = v.strip()
        last = k.strip()
    return r


def add_member(out, ti, data, seen):
    if ti.name in seen:
        return
    seen.add(ti.name)
    ti.uid = ti.gid = 0
    ti.uname = ti.gname = "root"
    out.addfile(ti, io.BytesIO(data) if data is not None else None)


def deps_debs(names, pk, prov, seen=None):
    """the Debian packages nugpkg packages (and theirs) have: not in one
    that Depends on them"""
    seen = set() if seen is None else seen
    out = set()
    for n in names:
        if n in seen:
            continue
        seen.add(n)
        r = read_recipe(os.path.join(HERE, "recipes", n + ".recipe"))
        if r.get("Debian"):
            rt = r["Debian"].split()
            out |= set(closure(pk, prov, rt, (SKIP - set(rt)) | set(r.get("Skip", "").split())))
        out |= deps_debs(r.get("Depends", "").replace(",", " ").split(), pk, prov, seen)
    return out


def build(recipe, outdir, pk, prov):
    r = read_recipe(recipe)
    name, ver = r["Package"], r["Version"]
    roots = r.get("Debian", "").split()
    skip = (SKIP - set(roots)) | set(r.get("Skip", "").split())
    skip |= deps_debs(r.get("Depends", "").replace(",", " ").split(), pk, prov)
    excl = EXCLUDE + [e.strip("/") for e in r.get("Exclude", "").split()]
    debs = closure(pk, prov, r.get("Debian", "").split(), skip) if r.get("Debian") else []
    out_path = os.path.join(outdir, "%s_%s.nugpkg" % (name, ver))
    raw = io.BytesIO()
    seen, isize = set(), 0
    members = []          # (its members, gathered: the list of them first)

    class Gather:
        def addfile(self, ti, f=None):
            members.append((ti, f.read() if f is not None else None))
    out = Gather()
    if True:
        for d in debs:
            t = deb_data(deb(pk, d))
            for ti in t.getmembers():
                p = norm(ti.name)
                if not p or excluded(p, excl):
                    continue
                ti.name = p
                data = t.extractfile(ti).read() if ti.isfile() else None
                isize += ti.size if ti.isfile() else 0
                add_member(out, ti, data, seen)
        for pair in r.get("Files", "").split():
            src, dest = pair.replace("%20", " ").split(":")	# (%20: a space, "Midnight Commander")
            sp = (os.path.join(HERE, src) if src.startswith(("build/", "nugpy/"))
                  else os.path.join(HERE, "files", src))
            if os.path.isdir(sp):
                for root, dirs, files in os.walk(sp):
                    for fn in sorted(files):
                        f = os.path.join(root, fn)
                        d = os.path.join(dest, os.path.relpath(f, sp))
                        ti = tarfile.TarInfo(d)
                        data = open(f, "rb").read()
                        ti.size, ti.mode, ti.mtime = len(data), 0o755 if os.access(f, os.X_OK) else 0o644, int(time.time())
                        isize += ti.size
                        add_member(out, ti, data, seen)
            else:
                ti = tarfile.TarInfo(dest)
                data = open(sp, "rb").read()
                ti.size, ti.mode, ti.mtime = len(data), 0o755 if os.access(sp, os.X_OK) else 0o644, int(time.time())
                isize += ti.size
                add_member(out, ti, data, seen)
        if r.get("CABundle"):
            pem = b"".join(d for ti, d in members
                           if ti.name.startswith("usr/share/ca-certificates/") and ti.name.endswith(".crt"))
            ti = tarfile.TarInfo(r["CABundle"])
            ti.size, ti.mode, ti.mtime = len(pem), 0o644, int(time.time())
            add_member(out, ti, pem, seen)
        for pair in r.get("Links", "").split():
            dest, target = pair.split(":")
            ti = tarfile.TarInfo(dest)
            ti.type, ti.linkname, ti.mode, ti.mtime = tarfile.SYMTYPE, target, 0o777, int(time.time())
            add_member(out, ti, None, seen)
        man = manifest(r, isize, debs, pk)
        ti = tarfile.TarInfo("var/lib/nugpkg/info/%s.manifest" % name)
        ti.size, ti.mode, ti.mtime = len(man), 0o644, int(time.time())
        add_member(out, ti, man, seen)
    # the file list first, as tar -t says them (folders with a /), itself too
    lp = "var/lib/nugpkg/info/%s.list" % name
    names = [lp] + [ti.name + ("/" if ti.isdir() else "") for ti, _ in members]
    lst = ("\n".join(names) + "\n").encode()
    with tarfile.open(fileobj=raw, mode="w", format=tarfile.GNU_FORMAT) as t:
        ti = tarfile.TarInfo(lp)
        ti.size, ti.mode, ti.mtime = len(lst), 0o644, int(time.time())
        ti.uid = ti.gid = 0
        ti.uname = ti.gname = "root"
        t.addfile(ti, io.BytesIO(lst))
        for ti, data in members:
            t.addfile(ti, io.BytesIO(data) if data is not None else None)
    gz = gzip.compress(raw.getvalue(), 6)
    os.makedirs(outdir, exist_ok=True)
    open(out_path, "wb").write(gz)
    return r, os.path.basename(out_path), len(gz), hashlib.sha256(gz).hexdigest(), isize, debs


def manifest(r, isize, debs, pk):
    lines = ["Package: " + r["Package"], "Version: " + r["Version"],
             "Installed-Size: %d" % ((isize + 1023) // 1024)]
    if r.get("Depends"):
        lines.append("Depends: " + r["Depends"])
    lines.append("Base: glibc " + pk["libc6"]["Version"])
    if debs:
        lines.append("Debian: " + " ".join("%s=%s" % (d, pk[d]["Version"]) for d in debs))
    desc = r.get("Description", "").split("\n")
    lines.append("Description: " + desc[0])
    lines += [" " + d for d in desc[1:]]
    return ("\n".join(lines) + "\n").encode()


def main():
    args = sys.argv[1:]
    pk, prov = packages()
    if args and args[0] == "--zlib":
        out = args[1]
        os.makedirs(os.path.join(out, "include"), exist_ok=True)
        t = deb_data(deb(pk, "zlib1g-dev"))
        for ti in t.getmembers():
            p = norm(ti.name)
            if ti.isfile() and (p.endswith("/libz.a") or p in ("usr/include/zlib.h", "usr/include/zconf.h")):
                d = os.path.join(out, "include" if p.endswith(".h") else "", os.path.basename(p))
                open(d, "wb").write(t.extractfile(ti).read())
        print("%s: zlib %s" % (out, pk["zlib1g-dev"]["Version"]))
        return
    if args and args[0] == "--base":
        out = args[1]
        seen = set()
        with tarfile.open(out, "w", format=tarfile.GNU_FORMAT) as t:
            for d in BASE:
                src = deb_data(deb(pk, d))
                for ti in src.getmembers():
                    p = norm(ti.name)
                    if not p or excluded(p, ["usr/share/doc", "usr/share/lintian", "usr/share/man"]):
                        continue
                    ti.name = p
                    add_member(t, ti, src.extractfile(ti).read() if ti.isfile() else None, seen)
            ver = ("glibc %s\n" % pk["libc6"]["Version"]).encode()
            ti = tarfile.TarInfo("etc/nugget-base")
            ti.size, ti.mode, ti.mtime = len(ver), 0o644, int(time.time())
            add_member(t, ti, ver, seen)
        print("%s: glibc %s, from Debian's snapshot %s" % (out, pk["libc6"]["Version"], SNAPSHOT))
        return
    outdir = args[0]
    names = args[1:] or sorted(f[:-7] for f in os.listdir(os.path.join(HERE, "recipes")) if f.endswith(".recipe"))
    index = []
    for n in names:
        r, fn, size, sha, isize, debs = build(os.path.join(HERE, "recipes", n + ".recipe"), outdir, pk, prov)
        print("%s: %d KB (%d KB installed, %d Debian packages)" % (fn, size // 1024, isize // 1024, len(debs)))
        desc = r.get("Description", "").split("\n")
        e = ["Package: " + r["Package"], "Version: " + r["Version"], "File: " + fn, "Size: %d" % size,
             "Installed-Size: %d" % ((isize + 1023) // 1024), "SHA256: " + sha,
             "Base: glibc " + pk["libc6"]["Version"]]
        if r.get("Depends"):
            e.append("Depends: " + r["Depends"])
        e.append("Description: " + desc[0])
        e += [" " + d for d in desc[1:]]
        index.append("\n".join(e))
    # (an INDEX of what's there: the packages made before kept in it)
    ip = os.path.join(outdir, "INDEX")
    old = {}
    if os.path.exists(ip):
        for blk in open(ip).read().split("\n\n"):
            m = re.match(r"Package: (\S+)", blk)
            if m:
                old[m.group(1)] = blk.strip()
    for blk in index:
        old[re.match(r"Package: (\S+)", blk).group(1)] = blk
    open(ip, "w").write("\n\n".join(old[k] for k in sorted(old)) + "\n")
    print(ip + ": %d packages" % len(old))


if __name__ == "__main__":
    main()
