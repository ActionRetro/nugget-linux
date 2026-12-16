# NugFTP

Files to and from servers for Nugget Linux on the 68030 Macs and up (the
SE/30, the NeXT), in the manner of FileZilla. It speaks FTP, FTPS and SFTP.
This computer's files are on the left and the server's on the right. It's a
native app of the desktop's, on nugui (`../userland/nugui`: C++ controls on
the SDK, drawn as the desktop draws its own). It isn't for the Plus.

- **Sites:** File > Sites... (Command-K) keeps a list of servers, each
  with its protocol, server, port, user name, password, and the folders to
  start in on each side. Pick one from the pop-up at the top and Connect.
- **Moving around:** double-click a folder to open it, or ".." to go up.
  Typing a path into the field above a side and pressing Return goes there.
- **Transfers:** pick files or folders and press Upload or Download, or
  double-click a file to send it to the other side. Folders go with all
  that's in them. Transfers are queued and done one at a time, with their
  progress in the status line and each one in the log. Transfer > Stop
  (Command-period) stops the current one and empties the queue.
- **Organizing:** New Folder, Rename and Delete on either side (the Local
  and Server menus, or the buttons). A folder is deleted with everything in
  it, after asking.
- **Keys:** W and S (or the arrows) move up and down a list, A goes to the
  folder above, D or Return opens a folder or sends a file across, Delete
  deletes, and Tab moves to the other side.

## The protocols

- **FTP:** plain, unencrypted.
- **FTPS:** FTP over TLS, explicit (AUTH TLS on port 21) or implicit (TLS
  from the start, port 990). The transfers are encrypted too (PROT P). The
  server's certificate is checked against Dillo's trusted CAs unless "Check
  the certificate" is off, for a server with its own, self-signed one.
- **SFTP:** files over SSH (port 22), with a password (or the server's
  keyboard-interactive login answered with it). The key exchange is ECDH on
  P-256, and the server's key ECDSA or RSA, which OpenSSH servers have. It
  takes a few seconds on a 16 MHz 68030.
  - **The server's key:** the first time, NugFTP shows its SHA256
    fingerprint (as `ssh` shows it) and asks before connecting. Once
    accepted, it's kept in `NugPrefs/NugFTP.hosts`. A server whose key has
    changed is refused; delete its line there if you know why it changed.

The sites are kept in `/hd/NugPrefs/NugFTP` (else `~/.nugftp`), readable by
root only. The passwords are base64-encoded there: hidden from a glance, not
encrypted.

## How it's made

- `remote.h`: one interface for the servers, `Remote`. Every call is the
  worker thread's and blocks.
- `ftp.cxx`: FTP and FTPS, over NugMail's `../mail/net.c` (TCP and mbedTLS).
  - Passive mode always: EPSV, else PASV. PASV's address is ignored in
    favor of the server's own name, since a server behind a router often
    gives an inside one.
  - Each data connection is opened, the command sent, and then (for FTPS)
    its TLS begun, since servers start TLS on it only once they have the
    command. `net.c` resumes the host's last session, which is what servers
    such as vsftpd require of a data connection.
  - Listings by MLSD where the server has it, else LIST, read as Unix's
    `ls -l` (with or without the group) or as Windows'.
- `sftp.cxx`: SFTP through libssh2, its cryptography Dillo's mbedTLS (P-256
  and RSA in 68030 code of our own, `../dillo/tls68k`).
- `nugftp.cxx`: the window (nugui), and the worker thread: each job a pair
  of functions, the work done there and then what's done with it in the
  window's thread, woken by a byte down a pipe that nugui's loop watches.

Build: `../dillo/make-dillo.sh` first (for mbedTLS), then `./fetch.sh`
(libssh2's source, never committed) and `./make-ftp.sh` → `build/NugFTP`.
`../mac030/make-mac030.sh` puts it in the root as `/apps/NugFTP`
(Apps > Internet).

Testing: `NUGFTP_TEST="connect;up f;down g;rmkdir x;..."` runs steps when
nothing's pending, logging to stderr (`NUGUI_TRACE=1` logs the desktop's
events too). It needs the desktop, so it's tested in MAME, against
BusyBox's ftpd in the emulated machine. The steps: `connect`, `sites`, `lcd` and `rcd` a
folder, `up` and `down` a name, `rmkdir` a name, `rdel` a name, `rren` a
name and its new name, `list`, `quit`. The protocol code (`ftp.cxx`,
`sftp.cxx`) was checked in the build container against vsftpd (FTP, FTPS
explicit with `require_ssl_reuse`, FTPS implicit) and OpenSSH's sshd (SFTP):
listings, uploads and downloads of files and folder trees (checksums
compared), new folders and renames. The native window was checked in MAME
against BusyBox's ftpd: the same steps, the Sites window, typing.
