# Nugget Linux

[![Nugget Linux on a Mac Plus (video)](https://img.youtube.com/vi/66Vu42qfWV4/maxresdefault.jpg)](https://youtu.be/66Vu42qfWV4)

Mainline Linux on a stock Macintosh Plus: a 68000 at 7.83 MHz with no MMU,
2 or 4 MB of RAM, booting from 800K floppies or a hard disk. It has a shell,
networking and a small desktop with a mashup of Mac, Lisa and NeXT styling.

![Nugget Linux](nugget-penguin.png)

## What you need

- A Macintosh Plus (or an SE or Classic: their ADB keyboard and mouse work
  too) with:
  - **2 MB of RAM** for Nugget Linux without networking: the shell floppy, or
    the 2 MB hard disk with the desktop and the apps;
  - **4 MB of RAM** for networking (and the biggest games).

  Each boot disk checks for the RAM it needs and stops with a message if
  there's less.
- An 800K floppy drive. A second (external) drive makes installing easier;
  a Floppy Emu works as either drive.
- For networking (optional), one of:
  - an Asante EN/SC SCSI Ethernet adapter,
  - a DaynaPORT SCSI/Link Ethernet adapter, or what emulates one (a BlueSCSI
    v2 in its network mode), or
  - SLIP over a serial cable on the printer port.

It also runs in emulators: [Snow](https://snowemu.com) (its absolute mouse,
its DaynaPORT, SLIP on its printer port), Mini vMac (its mouse and its disk:
the hard disk image), and MAME.

## The disks

The same disks boot a real Plus and the emulators (`./make-dist.sh` puts
them all in `dist/`). There are three ways to run it:

| Disks | What you get |
|---|---|
| `nugget-plus-shell.dsk` | One 800K floppy: a BusyBox shell and the desktop. No networking. 2 MB. |
| `nugget-plus-1.dsk` + `nugget-plus-2.dsk` | Two 800K floppies: the desktop with networking. Boot disk 1; it asks for disk 2. |
| `nugget-plus-hd.dsk` | The same system on one 5 MB hard disk image, for a Floppy Emu in HD20 mode or Mini vMac: no disk 2, no unpacking, and the apps and games on it too (Linux reads it as `/dev/hd0`; the desktop shows it as "Nugget HD" and keeps its settings there). |
| `nugget-plus-hd.hda` | The same 5 MB disk as a SCSI hard disk, for a BlueSCSI (name it `HD00_512.hda` for SCSI ID 0) or Snow. It carries its own small Mac OS driver, so the Plus ROM boots from it. |
| `nugget-plus-hd-2mb.dsk` / `.hda` | Without networking, for 2 MB: the desktop and the apps on a 5 MB hard disk (HD20 or SCSI, as above). It boots straight into the desktop; Quit Desktop leaves a shell, where `desktop` starts it again. The biggest games (Super Action Guy, Time Guy 3D, Legend of Moof, GB Emu, Great Borrow Car 6) need 4 MB: on 2 MB they say there isn't enough memory. |
| `nugget-plus-apps.dsk` | The apps, on an 800K floppy of their own: put it in either drive once the desktop is up. |
| `nugget-plus-games.dsk` | The games, on a floppy of their own: in the other drive (or swapped in), they join the Apps menu's Games. |
| `nugget-lisa.image` | The Lisa's 5 MB ProFile image (see [lisa/NOTES.md](lisa/NOTES.md)). |

Each floppy also comes as a DiskCopy 4.2 `.image`. In emulators: MAME and
Snow boot the floppies or the SCSI disk (`.hda`), Mini vMac the shell
floppy or the hard disk image (`.dsk`).

So there are two releases: **with networking**, which needs 4 MB (the two
floppies, or `nugget-plus-hd`), and **without networking**, which needs
2 MB (the shell floppy, or `nugget-plus-hd-2mb`). The networking kernel is
too big for one floppy, which is why its desktop needs two disks (or the
hard disk image). The 2 MB hard disk keeps its system's files on the disk
and reads each program in as it runs, instead of holding them all in RAM.

Write the images to 800K floppies, or load them in a Floppy Emu, and boot
the Plus from disk 1 (or the HD20 image). Once it's running, `nuggetinstall`
at the shell, or the NuggetInstall app on the desktop, copies the disks onto
blank floppies.

At the shell, type `desktop` to start the desktop. For Ethernet,
`eth-up 192.168.1.250` (your own address) or the Network control panel on
the desktop; for SLIP on the printer port, `net-up`. The network icon in
the menu bar, left of the clock, is solid while a connection is up, and a
click on it opens the Network panel.

## The desktop

NugDesk is a custom ultra-light desktop, one program that draws straight to
the screen. The Mac Plus and the Apple Lisa run the same one. It has:

- a Finder-like file manager that reads and writes Mac (HFS) floppies, with
  a View menu, a Trash that keeps what's put in it until it's emptied, and
  a RAM disk
- each app's own menu bar while it's in front, and an Apps menu
- built in: NugTerm (a terminal), Eyes, NugMon (a system monitor), Floppy Saver,
  NuggetInstall, and the Network, Settings and Wallpaper control panels
- the Plus ROM's own Chicago font and cursors
- sound (with the networking set): the games' effects and jingles, an alert
  sound chosen in Settings, and the volume there too or from the speaker in
  the menu bar (a slider under it; the speaker crossed out when it's off)

The apps and games live on a disk, in its Applications and Games folders,
as on the Lisa's ProFile: Calculator, NugEdit (a text editor), Scribble (a
paint program), FrogSurf, NugIRC (an IRC client), NugMUD (a MUD client), Bricks, Bubbles,
Chuck-a-Puck, Doubles, Facets, GB Emu (a Game Boy emulator, its code
translated for the 68000 as it runs: homebrew games from a ROMs folder on
the hard disk, in a window or full screen; the Plus's), Great Borrow Car 6 (a top-down city:
walk about, borrow any vehicle, drive it; the Plus's, and only in builds
made with its tileset), Landmine, Legend of Moof (an action
dungeon: rescue Moof, the famous dog wizard, from Dark Lord Klank and the
Minions of Eep, ten floors down; the Plus's), LisaQuest (a roguelike),
Solitaire, Super Action Guy (a platformer) and Time Guy 3D. With that disk in a drive they're in
the Apps menu (the games in a Games submenu); each runs from a copy on the
RAM disk.

Settings saved from the desktop go in a `NugPrefs` folder on a Mac floppy
and come back when that disk is inserted.

NugIRC connects to Libera.Chat, OFTC, EFnet, Undernet, IRCnet or Rizon
(its Servers menu: plain connections on port 6667, as the Plus has no
SSL), or a server of your own (Custom...), with each channel's users at
the right and a Find Channels window for the busiest channels or a
search. A channel's topic shows under the status line. Its windows can be resized, with scroll bars for the talk, the
users and the channels found, and File > New Window shows another channel
beside the first (up to three). File > Settings has your nickname and a
second choice, your real name, a quit message, times on lines, joins and
quits shown or not, a beep when your nickname's said, connecting again
when the line drops, and the ten servers in the Servers menu, each with a
server password (for a bouncer), a NickServ password (sent by SASL where
the server has it) and channels to join. They're kept on the apps disk
(`NugPrefs:IRC`, passwords too, as plain text), and it connects to the last
server when it next opens. It needs the networking set.

NugMUD is a MUD client. It draws its text itself, in one of four
fonts that come with it (6x10, 6x13, 7x14 and 8x16), with the bold,
underline and inverse the MUD sends (and colored text bold, if you like),
black on white or white on black. Its map window draws each room as you
walk into it, from the room numbers and exits the MUD sends (GMCP or
MSDP), or else from the room's name and its "Exits:" line; click a room
to walk there, and each world's map is kept. It also has saved worlds
(a character and password sent when the MUD asks), aliases, triggers
(send something, bold the line, beep, or hide it), speedwalks (`.3n2e`),
the commands you've typed on Up and Down, and a session log saved onto
the apps disk (NugMUD Logs). It needs the networking set.

NugTerm keeps about 300 lines that have scrolled off the top, shown again
with its scroll bar. Drag to select (double-click for a word), then Copy;
its View menu has standard window sizes, Clear Screen, Clear Scrollback,
Reset, and three settings kept with the desktop's: a beep for the bell (the
Plus's speaker), an underline cursor, and whether typing scrolls back to
the bottom. File > Save Text As saves everything it's kept. The single
shell floppy's NugTerm has the scrollback but no menu bar.

FrogSurf is a web browser that uses FrogFind. Its source isn't in this
repository, so a build from this source leaves it out.

See [desktop/README.md](desktop/README.md) for how the desktop works.

## Writing your own apps

The desktop has an SDK. [sdk/README.md](sdk/README.md) is the guide: setting
up, a first app, how the desktop and the 68000 shape what you write, and
full-screen games. `sdk/build.sh` builds an app, and `sdk/mkdisk.py` puts
it on a floppy image.

## Building

The build runs in Docker. On macOS the Linux kernel tree needs a
case-sensitive volume.

1. Build the image and the toolchain (crosstool-ng, m68k uClinux with
   uClibc-ng and elf2flt):
   ```sh
   docker build -t macplus-build docker
   docker run --rm -v macplus-xtools:/home/build/x-tools -v macplus-work:/home/build/work \
     -v $PWD/docker:/scripts macplus-build /scripts/build-toolchain.sh
   ```
2. Get the third-party sources into the places the build expects, and apply
   our patches:
   - `src/linux`: [crmaykish/mackerel-linux](https://github.com/crmaykish/mackerel-linux)
     at commit `4fa7985a3` (Linux 7.3.5), plus
     `patches/linux-7.3.5-macplus.patch`
   - `desktop/microwindows`: [ghaerr/microwindows](https://github.com/ghaerr/microwindows)
     at `3b20527`, plus `desktop/microwindows.patch`
   - `hfs/hfsutils-3.2.6`: hfsutils 3.2.6 (see [hfs/README.md](hfs/README.md)),
     plus `hfs/hfsutils.patch`
   - BusyBox is downloaded by the build.
3. A Python with machfs, for writing HFS:
   `python3 -m venv .venv && .venv/bin/pip install machfs`
4. Build:
   ```sh
   ./make-floppy.sh shell  # floppy/nugget-plus-shell.dsk and the 2 MB hard disk
   ./make-floppy.sh set    # floppy/nugget-plus-1.dsk, -2.dsk, nugget-plus-apps.dsk and -games.dsk
   ./make-floppy.sh hd     # floppy/nugget-plus-hd.dsk and .hda (and the apps and games floppies;
                           # and nugget-plus-hd-2mb with these apps, after a shell build)
   ./make-dist.sh          # all of them and the Lisa's, in dist/
   ```
   `MACPLUS_QUIET=1` in front boots as the Lisa does, a status line under
   the bar instead of the kernel's messages
   (they're always in `dmesg`). The `mame/` directory has the test scripts.

## Where things are

| Directory | What's in it |
|---|---|
| `patches/` | The kernel changes: the Mac Plus platform, the floppy (IWM), serial, SCSI Ethernet, keyboard, mouse and framebuffer drivers; and `lisaem-nugget.patch`, for running the Lisa port in the LisaEm emulator |
| `floppy/` | The boot blocks, the second-stage loader, and the disk image writer |
| `userland/` | The BusyBox configuration and patches, and our own commands (`nuggetinstall`, `eth-up`, `fetch` ...) |
| `desktop/` | The desktop: our apps and our changes to Microwindows |
| `hfs/` | Mac disk support (libhfs) and Floppy Saver |
| `docker/` | The build image and toolchain |
| `mame/` | Emulator tests and profiling scripts |
| `sdk/` | For writing your own apps and games: the developer guide, build and disk scripts, templates |
| `asante/` | Notes from working out the Asante EN/SC's protocol |
| `slip/` | A SLIP gateway for testing networking |

## Credits

- The 68000 port this started from is Colin Maykish's
  [Mackerel-08](https://github.com/crmaykish/mackerel-linux).
- The DaynaPORT driver and the emulators' absolute mouse are from Benjamin
  Herrenschmidt's ([ozbenh](https://github.com/ozbenh)) pull requests #5 and #7.
- Linux, BusyBox, uClibc-ng, Microwindows (Nano-X) and hfsutils are the work of
  their authors, under their own licenses.
- Time Guy 3D's officer is by Nmn; its walls, other foes, weapons, pickups
  and HUD face are free-to-use art, most from [OpenGameArt](https://opengameart.org).
- Super Action Guy's art is Kenney's [1-Bit Platformer Pack](https://kenney.nl) (CC0),
  with tiles cut from the "monochrome caves" scene (public domain).
- Legend of Moof's hero, rat, slime, bat, walls, floors and things are a
  CC0 dungeon pack; its other Minions of Eep are Cole Foster's
  [Small Strangers](https://colefoster.itch.io/small-strangers-gb-studio-monsters)
  (used in the game under its license); Moof, Dark Lord Klank and the
  heart container are the game's own.
- Great Borrow Car 6's city, people and vehicles are a bought Game Boy
  Color city tileset. It isn't in this repository: the game is built only
  where the tileset is (`GBC/City`), and the disk images built from it
  include it.

## Notes

Developed using Claude.

## License

Our own code is under the GNU General Public License, version 2: see
[LICENSE](LICENSE). The kernel and BusyBox changes are GPL-2.0 as those
projects are. Third-party code keeps its own license.
