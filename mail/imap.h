// imap.h: NugMail's IMAP4rev1 client (imap.cxx) -- one connection, its
// commands one at a time (NugMail's worker thread's)
#ifndef NUGMAIL_IMAP_H
#define NUGMAIL_IMAP_H
#include <string>
#include <vector>
#include <time.h>

struct net;

// a response's value: an atom, a string (quoted or literal), NIL, or a list
struct IVal {
	enum { ATOM, STR, NIL, LIST } t;
	std::string s;
	std::vector<IVal> l;
	bool is(const char *a) const;		// (an atom, case aside)
	const IVal *after(const char *key) const;	// (a list's item after the atom key)
};

struct Folder {
	std::string name;	// (the server's: modified UTF-7)
	std::string show;	// (UTF-8, as shown)
	char delim;
	std::string special;	// "\Sent", "\Trash", "\Junk", "\Drafts", "\All", "\Archive", "\Flagged"
	bool noselect;
};

struct MsgInfo {
	unsigned uid, seq, size;
	bool seen, flagged, answered;
	time_t when;
	std::string from, to, cc, replyto, subject, date, msgid, refs, inreplyto;
};

// a part of a message (BODYSTRUCTURE's): its number ("1.2"), its type
struct Part {
	std::string id, type, subtype, charset, enc, name, disp;
	unsigned size;
	std::vector<Part> kids;		// (a multipart's)
};

class Imap {
public:
	Imap() : appended(0), n(0), tag(0), exists(0), has_move(false), has_uidplus(false) {}
	~Imap() { close(); }
	// security: 0 none, 1 TLS (993), 2 STARTTLS (143)
	bool open(const std::string &host, int port, int security, bool verify,
		  const std::string &user, const std::string &pass);
	void close();
	bool up() const { return n != 0; }
	std::string err;			// (the last failure's words)

	bool list(std::vector<Folder> &out);
	bool select(const std::string &mbox);	// (exists, uidvalidity after)
	bool noop();
	bool headers(const std::string &set, bool uid, std::vector<MsgInfo> &out);
	bool structure(unsigned uid, Part &out);
	bool body_part(unsigned uid, const std::string &part, std::string &out);	// (raw: as encoded)
	bool store(unsigned uid, bool add, const char *flags);
	bool move(unsigned uid, const std::string &to);
	bool copy(unsigned uid, const std::string &to);
	bool expunge_uid(unsigned uid);
	bool create(const std::string &mbox);
	bool rename(const std::string &from, const std::string &to);
	bool remove(const std::string &mbox);
	bool append(const std::string &mbox, const char *flags, const std::string &msg);
	unsigned appended;		// (the last append's UID: APPENDUID's, 0 not told)
	// the selected folder's messages with that Message-ID (a draft's copies)
	bool search_msgid(const std::string &msgid, std::vector<unsigned> &uids);
	// the selected folder's messages with text in them (TEXT: its headers
	// and body, as the server looks)
	bool search_text(const std::string &text, std::vector<unsigned> &uids);
	bool search(const std::string &criteria, std::vector<unsigned> &uids);

	std::string selected;
	unsigned exists, uidvalidity;
	bool has_move, has_uidplus;

private:
	struct net *n;
	unsigned tag;
	std::vector<std::vector<IVal> > untagged;	// (the last command's)
	bool open1(const std::string &host, int port, int security, bool verify,
		   const std::string &user, const std::string &pass);
	bool cmd(const std::string &c);
	bool read_resp(std::string &buf);
	bool fail(const std::string &why);
	static std::string q(const std::string &s);
};

void parse_values(const std::string &buf, size_t &i, std::vector<IVal> &out);
void parse_structure(const IVal &v, const std::string &id, Part &out);

#endif
