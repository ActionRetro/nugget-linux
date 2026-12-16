# NugMail

Email for Nugget Linux on the 68030 Macs (the SE/30). It reads and organizes
mail over IMAP and sends it over SMTP. It's an FLTK app on the desktop's SDK,
built the same way as Dillo (`../dillo`), with the same TLS.

- **Read:** pick a folder from the toolbar's menu. The newest 60 messages are
  listed, and the "(older messages)" row at the end loads 60 more. Unread mail
  is bold, `!` marks a flagged message, and `<` one you've answered.
- **The message view:** HTML mail is shown by FLTK's `Fl_Help_View`, with its
  styles, colors, scripts and pictures removed (a picture shows its alt text).
  Plain text is shown with its links made into links.
  - Message > Open in Dillo opens the whole HTML message in Dillo.
  - A web link opens in Dillo; a `mailto:` link opens a new message.
  - An attachment's name saves it to a file.
- **Send:** New, Reply, Reply All (your own address left out) and Forward
  (the text inline). Messages go out as UTF-8 plain text, quoted-printable
  when needed. A reply is marked as answered. A copy goes to Sent, except on
  Gmail, which keeps its own copy.
- **Organize:**
  - Archive: Gmail's All Mail, or the server's Archive folder.
  - Delete: to Trash, or deleted for good when already in Trash.
  - Move: to any folder.
  - Flag, and Mark as Unread.
  - Mailbox > New, Rename and Delete Folder. Folder names can be in any
    language (IMAP's modified UTF-7).
- **Checking:** every 5 minutes it checks for new mail, and beeps when there
  is some. Get Mail checks at once.
- **Keys:** W/S (or J/K) move up and down the list, as the arrows do. Delete
  moves a message to Trash, and Return replies. The Command-keys are N (new),
  D (send), G (get mail), R (reply), U (unread) and L (flag).

## Accounts

File > Account Settings... (it opens by itself the first time). Settings are
kept in `/hd/NugPrefs/NugMail` (else `~/.nugmail`), readable by root only.
The password is base64-encoded there: hidden from a glance, not encrypted.

- **Gmail:** turn on 2-Step Verification, make an app password at
  myaccount.google.com/apppasswords, and use it as the password. The servers
  are imap.gmail.com:993 and smtp.gmail.com:465, both TLS.
- **Proton Mail:** this needs Proton Mail Bridge (a paid plan), running on
  another computer.
  - Bridge listens only on that computer's own address (127.0.0.1), so it has
    to be reachable from the network: Bridge's advanced settings, or a port
    forward.
  - Use Bridge's IMAP and SMTP ports (1143 and 1025, STARTTLS) and the
    password Bridge shows (not your Proton password).
  - Turn "Check the servers' certificates" off: Bridge's certificate is its
    own, not signed by a CA.
- **Anything else:** any IMAP server, with TLS (993), STARTTLS (143), or none.

## How it's made

- `net.c`: TCP and mbedTLS, as Dillo's TLS is:
  - three tiers: RSA key exchange first, then ECDHE-RSA, then anything,
    remembered per host
  - each host's session resumed
  - trusted CAs read from Dillo's `/etc/ssl/nugget-ca.bin`, each one parsed
    only when needed
  - the 68030 assembly P-256, P-384 and RSA from `../dillo/tls68k`
- `imap.cxx`: IMAP4rev1 (LOGIN, LIST with special-use folders, SELECT,
  FETCH, BODYSTRUCTURE, a part at a time, STORE, MOVE or
  COPY+EXPUNGE, CREATE/RENAME/DELETE, APPEND).
- `smtp.cxx`: EHLO, STARTTLS, AUTH PLAIN/LOGIN, and DATA with leading dots
  doubled.
- `mime.cxx`:
  - quoted-printable and base64
  - RFC 2047 headers
  - UTF-8, Latin-1/-15 and Windows-1252 converted to UTF-8; bad UTF-8 read as
    Windows-1252
  - addresses and dates
  - HTML made plain
  - modified UTF-7
- `nugmail.cxx`: the window.
  - The servers are talked to by one worker thread. A TLS handshake's math
    takes seconds on a 16 MHz 68030, and the window keeps answering
    meanwhile.
  - Each job is a pair of functions: the work done on the worker, then what's
    done with the result in the window's thread. A byte down a pipe wakes the
    window's thread (`Fl::add_fd`).

Build: `../dillo/make-dillo.sh` first (FLTK, mbedTLS), then `./make-mail.sh`
→ `build/NugMail`. `../mac030/make-mac030.sh` puts it in the root as
`/apps/NugMail` (Apps > Internet).

Testing:
- `NUGMAIL_TEST="list;show 1;html;reply;send;..."` runs steps when the worker
  is idle and logs to stderr, with `NUGFLTK_NODESK=1 NUGFLTK_DUMP=x.pbm`
  under qemu-m68k.
- It was checked against Dovecot 2.4 (STARTTLS and TLS) and a small SMTP sink
  in the build container: reading (multipart/alternative HTML in Latin-1,
  Windows-1252 text, attachments), reply-all, sending, Sent, archive, delete,
  and a non-ASCII folder.
