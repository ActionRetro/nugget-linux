// mime.h: NugMail's message pieces -- decoding what comes (quoted-printable,
// base64, RFC 2047's encoded words, charsets to UTF-8, dates, addresses)
// and encoding what goes (a message: headers, quoted-printable UTF-8).
#ifndef NUGMAIL_MIME_H
#define NUGMAIL_MIME_H
#include <string>
#include <vector>
#include <time.h>

std::string lower(const std::string &s);
std::string trim(const std::string &s);

std::string qp_decode(const std::string &s, bool header = false);
std::string b64_decode(const std::string &s);
std::string b64_encode(const std::string &s);
// (a body's bytes, by its Content-Transfer-Encoding)
std::string cte_decode(const std::string &s, const std::string &enc);
// (to UTF-8 from a charset: UTF-8 and ASCII, Latin-1, -15, Windows-1252)
std::string to_utf8(const std::string &s, const std::string &charset);
// (a header's encoded words decoded, its folding undone: UTF-8)
std::string header_decode(const std::string &s);
std::string header_encode(const std::string &s);	// (one word, if not ASCII)

// headers: a message's or a part's, unfolded; a field's value by name
struct Headers {
	std::vector<std::pair<std::string, std::string> > f;	// (name lower-cased)
	void parse(const std::string &text);
	std::string get(const char *name) const;
};
// a Content-Type-like value: "text/html; charset=utf-8" -> its parameter
std::string param(const std::string &value, const char *name);

// addresses: "Name <a@b>, c@d" -> each one's mailbox (a@b) and display name
struct Addr { std::string name, mbox; };
std::vector<Addr> parse_addrs(const std::string &s);
std::string addr_show(const Addr &a);		// "Name" or the mailbox

time_t imap_date(const char *s);		// INTERNALDATE's "17-Jul-1996 02:44:25 -0700"
std::string short_date(time_t t);		// the list's: "14:05", "Dec 3", "3/4/25"
std::string rfc_date(time_t t);			// "Tue, 16 Dec 2026 14:05:00 +0000"

// HTML: made safe and plain for FLTK's Fl_Help_View (no styles, scripts,
// colors, pictures); text as HTML (its links made links); HTML as text
std::string html_clean(const std::string &html);
std::string text_to_html(const std::string &text);
std::string html_to_text(const std::string &html);
std::string html_esc(const std::string &s);
void put_entity(std::string &out, const std::string &name);	// ("amp", "#233": its UTF-8 added)

// IMAP's modified UTF-7 mailbox names
std::string mutf7_decode(const std::string &s);
std::string mutf7_encode(const std::string &s);

// an outgoing message's text body: quoted-printable if it needs it
std::string qp_encode(const std::string &s);
bool needs_qp(const std::string &s);

#endif
