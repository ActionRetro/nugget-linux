# Packages (nugpkg)

Software to add to Nugget Linux on the 68030 Macs (the SE/30) after it's
installed, and to take away again: `nugpkg` in a terminal, or the
Packages app (Apps > System), which shows the same thing in a window.

## Using it

```sh
nugpkg update                  # what there is, fetched from the sources
nugpkg list                    # it (* installed)
nugpkg info build-essential    # a package's description
nugpkg install build-essential
nugpkg remove build-essential
nugpkg files lua               # what a package installed
nugpkg install /hd/lua_5.4.9-1.nugpkg   # a package file, from a disk
```

The sources are in `/etc/nugpkg/sources`, one a line: a web address (the
project's GitHub release, `https://github.com/ActionRetro/nugget-linux/releases/download/packages`,
to start), or a folder on a disk with an `INDEX` and packages in it (a
floppy, the BlueSCSI's card, a folder made by NugFTP): nothing downloaded.

A package file on a disk (`NAME_VERSION.nugpkg`, shown as a taped box)
opens in Packages when it's double-clicked, which asks to install it from
there; or Packages' Install from File... (Command-O) picks one. While a package downloads or installs, Packages' Install button is
Cancel: a download stops at once and its file is deleted; an unpacking
finishes and is then taken away again -- the package installed whole or not
at all (`nugpkg` does the same on SIGTERM).

Every download is checked against its SHA-256 in the INDEX before it's
unpacked. A package is installed whole or not at all. Its files are listed
in `/var/lib/nugpkg/info/NAME.files`, and anything it replaced is kept and
put back when it's removed (a BusyBox command's link, say). Packages that
need others get them first; one that's needed can't be removed from under
another.

## The packages

| | |
|---|---|
| `build-essential` | Debian's gcc and g++, make, binutils and the C library's headers: building programs on the machine itself, `./configure && make` as on any Linux. `nugcc -o App app.c` builds a desktop app (the SDK and nugui are in `/usr/include/nug`). About 125 MB installed, a 44 MB download. |
| `lua` | Lua 5.4's interpreter, `lua` in a terminal: the language VisualLua's programs are in. |

## The C library

Debian's compilers for m68k come from its rolling "unstable" release, and
they need its C library: glibc 2.43. So the SE/30's image takes its glibc
from the same dated snapshot of Debian's archive as the packages
(`SNAPSHOT` in `make-pkgs.py`), not from the cross compiler's older one.
Programs built with the cross compiler run on it unchanged. A package
says which glibc it was made for (`Base:`), `/etc/nugget-base` says which
the system has, and `nugpkg` won't install one made for another: a new
image, not a package, changes the C library.

## Making them

On the host, after `../vlua/make-vlua.sh` (Lua) and `../dillo/make-dillo.sh`
(mbedTLS):

```sh
./make-sdk-lib.sh            # the SDK as a library, Lua's interpreter
./make-pkgs.py build/repo    # every recipe: build/repo/*.nugpkg and INDEX
./make-nugpkg.sh             # nugpkg and Packages, for the image
./publish.sh build/repo      # (the project's: up to its GitHub release)
```

`LOCALPKGS=1 ../mac030/make-mac030.sh` makes a test image with
`build/repo`'s packages in Nugget HD's Packages folder, to install from the
disk.

`make-pkgs.py` fetches Debian's packages from the snapshot (once, into
`build/cache`), checks each against the snapshot's Packages index, and
streams their files straight into the package: nothing is unpacked on the
host's disk. A recipe (`recipes/NAME.recipe`) names the Debian packages
wanted (what they need comes with them, less what the base image has),
paths to leave out (documentation, translations, LTO), and files of our
own (`files/`, `build/`).

A package, `NAME_VERSION.nugpkg`, is a gzip'd tar of its files from `/`,
owned by root, its manifest at `var/lib/nugpkg/info/NAME.manifest`. The
INDEX is the manifests' fields, a blank line between packages, with each
file's name, size and SHA-256.

## Licenses

The Debian packages' programs are their authors', under their own licenses
(GCC, binutils and make: GPL; glibc: LGPL). Their exact versions are in
each manifest's `Debian:` field, and their sources are in the same
snapshot: `https://snapshot.debian.org/archive/debian-ports/` and
`https://snapshot.debian.org/package/NAME/VERSION/`.
