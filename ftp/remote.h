// remote.h: NugFTP's servers -- one interface, FTP and FTPS (ftp.cxx) and
// SFTP (sftp.cxx) behind it. Every call is the worker thread's, and blocks;
// false and err said if it failed.
#ifndef NUGFTP_REMOTE_H
#define NUGFTP_REMOTE_H

#include <string>
#include <vector>
#include <functional>
#include <time.h>

using std::string;
using std::vector;

enum Proto { P_FTP, P_FTPS, P_FTPS_IMPLICIT, P_SFTP, P_N };

struct Site {
	string name, host, user, pass, rdir, ldir;
	int proto, port;		// (port 0: the protocol's own)
	bool verify;			// (FTPS: the certificate checked)
	Site() : proto(P_SFTP), port(0), verify(true) {}
	int port_or_default() const {
		return port ? port : proto == P_SFTP ? 22 : proto == P_FTPS_IMPLICIT ? 990 : 21;
	}
};

struct RFile {
	string name, link;		// (link: where a symbolic link points, if said)
	bool dir;
	long long size;
	time_t mtime;			// (0: not known)
	RFile() : dir(false), size(-1), mtime(0) {}
};

// a transfer's progress: the bytes done so far; false to stop it
typedef std::function<bool(long long done)> XferProgress;

class Remote {
public:
	virtual ~Remote() {}
	virtual bool open(const Site &s, string &err) = 0;
	virtual void close() = 0;
	virtual bool alive() = 0;			// (connected, as far as it knows)
	virtual bool home(string &dir, string &err) = 0;	// (where it starts)
	virtual bool list(const string &dir, vector<RFile> &out, string &err) = 0;
	virtual bool mkdir(const string &path, string &err) = 0;
	virtual bool rmdir(const string &path, string &err) = 0;
	virtual bool remove(const string &path, string &err) = 0;
	virtual bool rename(const string &from, const string &to, string &err) = 0;
	virtual bool get(const string &remote, const string &local, XferProgress p, string &err) = 0;
	virtual bool put(const string &local, const string &remote, XferProgress p, string &err) = 0;
	// (each line said to and by the server, for the log: the worker's)
	std::function<void(const string &)> log;
};

Remote *ftp_remote();
Remote *sftp_remote();

// SFTP: a server's key not known yet, or changed -- err begins so, and
// key_seen holds its fingerprint ("SHA256:..."): asked, then known_add
#define UNKNOWN_KEY "Unknown host key"
#define CHANGED_KEY "The host key changed"
extern string key_seen;
bool known_add(const string &hostport, const string &fp);

// a path's parts
string path_join(const string &dir, const string &name);
string path_parent(const string &dir);

#endif
