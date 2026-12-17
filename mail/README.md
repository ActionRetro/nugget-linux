# NugMail

Email for Nugget Linux on the 68030 Macs (the SE/30). It
reads and organizes mail over IMAP and sends it over SMTP. It's a native app
of the desktop's, on nugui (`../userland/nugui`: C++ controls on the SDK,
drawn as the desktop draws its own), with Dillo's TLS. It isn't for the Plus.

- **Read:** pick a folder from the pop-up menu at the top right. The newest
  60 messages are listed, and the "(older messages)" row at the end loads 60
  more. Unread mail is bold with a `*`, `!` marks a flagged message, and `<`
  one you've answered. Click a message to read it below the list;
  double-click it (or press D or Return) to open it in a window of its own.
- **Find, sort, show:** type in Search (top right) and the list narrows to
  the messages from, to or about those words; Return asks the server to
  search the whole folder, the messages' text too. Mailbox > Show All
  Messages, Unread Only or Flagged Only; Sort by Date, Sender or Subject
  ("Re:" and "Fwd:" aside). Command-F goes to Search.
- **The panes:** the list above the message, or beside it (each message in
  two lines there: who and when, then the subject) -- Preferences' Layout.
  Drag the divider between them to make the list taller or wider. The
  window opens maximized (the application menu's Restore Size: smaller).
- **Preferences** (File > Preferences..., Command-comma): Account (the
  provider, the address, the password, the servers), Layout (the panes,
  how often mail's checked, the beep, marking mail read when it's shown),
  Personalization (your name, a signature for new messages and replies,
  above or under the quoted message, and whether replies quote at all).
- **The message view:** HTML mail is shown with its headings and bold, links,
  lists, quotes, preformatted text and rules; its styles, colors, scripts and
  pictures are removed (a picture shows its alt text). Plain text is shown
  with its links made into links, and its `>` quoting as a bar for each
  level.
  - Message > Open in Dillo opens the whole HTML message in Dillo.
  - A web link opens in Dillo; a `mailto:` link opens a new message.
  - An attachment's name saves it to a file.
- **Send:** New, Reply, Reply All (your own address left out) and Forward
  (the text inline). Messages go out as UTF-8 plain text, quoted-printable
  when needed. A reply is marked as answered. A copy goes to Sent, except on
  Gmail, which keeps its own copy.
- **Drafts:** File > Save as Draft (Command-S) keeps a message you're writing
  in the Drafts folder (one is made if the server has none), and closing one
  you've changed asks whether to save it. Each save replaces the copy before.
  In Drafts, double-click a draft (or Return) to go on writing it; once it's
  sent, the draft is taken away.
- **Organize:**
  - Archive: Gmail's All Mail, or the server's Archive folder.
  - Delete: to Trash, or deleted for good when already in Trash.
  - Move: Message > Move To..., then pick a folder.
  - Flag, and Mark as Unread.
  - Mailbox > New, Rename and Delete Folder. Folder names can be in any
    language (IMAP's modified UTF-7).
- **Checking:** every 5 minutes it checks for new mail, and beeps when there
  is some. Get Mail checks at once.
- **Keys:** W and S move up and down the list, as the arrows do. D or Return
  opens the message in its own window, Space pages through the one shown, and
  Delete moves it to Trash. The Command-keys are N (new), D (send), S (save as draft), G (get
  mail), O (open in a window), R (reply), U (unread) and L (flag). Reply,
  Forward and the rest act on the message in the front window.

## Accounts

File > Preferences... (it opens by itself the first time). Settings are
kept in `/hd/NugPrefs/NugMail` (else `~/.nugmail`), readable by root only.
The password is base64-encoded there: hidden from a glance, not encrypted.

- **Gmail:** turn on 2-Step Verification, make an app password at
  myaccount.google.com/apppasswords, and use it as the password. The servers
  are imap.gmail.com:993 and smtp.gmail.com:465, both TLS.
- **iCloud Mail, Yahoo Mail, AOL Mail, Fastmail:** each wants an app
  password, made on its website (the dialog says where). The servers are
  filled in.
- **Zoho Mail, GMX, mail.com:** turn IMAP on in the provider's settings
  first. Zoho's European accounts use imap.zoho.eu and smtp.zoho.eu, and
  gmx.net's use imap.gmx.net and mail.gmx.net.
- **Outlook.com isn't offered:** Microsoft no longer accepts a password for
  IMAP, only its own sign-in (OAuth).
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
- `rich.cxx`: a message's HTML or text as nugui's paragraphs of styled spans
  (`TextView`), after `mime.cxx` has made the HTML safe.
- `nugmail.cxx`: the windows (the list and the message, a message on its
  own, a new message on nugui's `TextEdit`, the account, Move To).
  - The servers are talked to by one worker thread. A TLS handshake's math
    takes seconds on a 16 MHz 68030, and the window keeps answering
    meanwhile.
  - Each job is a pair of functions: the work done on the worker, then what's
    done with the result in the window's thread. A byte down a pipe wakes the
    window's thread (nugui's `App::watch`).

Build: `../dillo/make-dillo.sh` first (for mbedTLS), then `./make-mail.sh`
→ `build/NugMail`. `../mac030/make-mac030.sh` puts it in the root as
`/apps/NugMail` (Apps > Internet).

Testing:
- `NUGMAIL_TEST="list;show 1;html;reply;send;..."` runs steps when the worker
  is idle and logs to stderr. `html` prints the message as it's shown (its
  paragraphs) and the last new message's fields and text; `account` and
  `moveask` open those dialogs; `eml FILE` puts a one-part message from a
  file in the list (the window tried without a server); `typeed TEXT` and
  `typeto TEXT` type into the last new message, timed.
- Under qemu-m68k, with no desktop, a stand-in that only says hello lets it
  run (its drawing is dropped): that's how it was checked against Dovecot 2.4
  (STARTTLS and TLS) and a small SMTP sink in the build container: reading
  (multipart/alternative HTML in Latin-1, Windows-1252 text, attachments,
  lists, nested quotes), reply-all, sending, Sent, archive, delete, and a
  non-ASCII folder. The windows themselves were checked in MAME.
