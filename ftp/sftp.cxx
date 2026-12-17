// sftp.cxx: SFTP for NugFTP (remote.h) -- libssh2 (ftp/fetch.sh), its
// cryptography mbedTLS's (Dillo's: P-256 and RSA in 68030 code of our own,
// dillo/tls68k), so the key exchange is ECDH on P-256 and the host key
// ECDSA or RSA, as OpenSSH servers have them.
//
// The host key: its SHA256 fingerprint, as ssh shows it, looked for in the
// known hosts (NugPrefs/NugFTP.hosts: "host:port SHA256:..." a line). Not
// there: the connection closed, UNKNOWN_KEY said with key_seen; the window
// asks, known_add, and connects again. A different one there: refused.
#include "remote.h"
#include <libssh2.h>
#include <libssh2_sftp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

string key_seen;

static string hosts_path()
{
	struct stat st;
	if (stat("/hd/NugPrefs", &st) == 0 && S_ISDIR(st.st_mode))
		return "/hd/NugPrefs/NugFTP.hosts";
	const char *h = getenv("HOME");
	return string(h ? h : "/root") + "/.nugftp_hosts";
}

// the known fingerprint of host:port ("" if none)
static string known(const string &hp)
{
	FILE *f = fopen(hosts_path().c_str(), "r");
	char line[512];
	string fp;
	if (!f)
		return fp;
	while (fgets(line, sizeof line, f)) {
		char *sp = strchr(line, ' ');
		if (!sp)
			continue;
		*sp = 0;
		if (hp == line) {
			fp = sp + 1;
			while (!fp.empty() && (fp[fp.size() - 1] == '\n' || fp[fp.size() - 1] == '\r'))
				fp.erase(fp.size() - 1);
		}
	}
	fclose(f);
	return fp;
}

bool known_add(const string &hp, const string &fp)
{
	FILE *f = fopen(hosts_path().c_str(), "a");
	if (!f)
		return false;
	fprintf(f, "%s %s\n", hp.c_str(), fp.c_str());
	fclose(f);
	return true;
}

static string b64(const unsigned char *p, int n)	// (unpadded, as ssh shows it)
{
	static const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	string o;
	for (int i = 0; i < n; i += 3) {
		unsigned v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
		o += t[v >> 18 & 63];
		o += t[v >> 12 & 63];
		if (i + 1 < n)
			o += t[v >> 6 & 63];
		if (i + 2 < n)
			o += t[v & 63];
	}
	return o;
}

static const char *kbd_pass;
static void kbd_cb(const char *, int, const char *, int, int n, const LIBSSH2_USERAUTH_KBDINT_PROMPT *,
		   LIBSSH2_USERAUTH_KBDINT_RESPONSE *r, void **)
{
	for (int i = 0; i < n; i++) {		// (every prompt answered with the password)
		r[i].text = strdup(kbd_pass ? kbd_pass : "");
		r[i].length = strlen(r[i].text);
	}
}

class SftpRemote : public Remote {
	int sock;
	LIBSSH2_SESSION *ses;
	LIBSSH2_SFTP *sftp;
public:
	SftpRemote() : sock(-1), ses(NULL), sftp(NULL) {
		static bool inited;
		if (!inited) {
			libssh2_init(0);
			inited = true;
		}
	}
	~SftpRemote() { close(); }

	void say(const string &s) { if (log) log(s); }

	bool why(string &err, const string &what) {	// (libssh2's last error)
		char *m = NULL;
		if (ses)
			libssh2_session_last_error(ses, &m, NULL, 0);
		unsigned long fx = sftp ? libssh2_sftp_last_error(sftp) : 0;
		err = what;
		if (fx == LIBSSH2_FX_NO_SUCH_FILE)
			err += ": no such file or folder";
		else if (fx == LIBSSH2_FX_PERMISSION_DENIED)
			err += ": permission denied";
		else if (fx == LIBSSH2_FX_FAILURE)
			err += ": the server said no";
		else if (m && *m)
			err += string(": ") + m;
		say(err);
		int e = ses ? libssh2_session_last_errno(ses) : 0;
		if (e == LIBSSH2_ERROR_SOCKET_RECV || e == LIBSSH2_ERROR_SOCKET_SEND ||
		    e == LIBSSH2_ERROR_SOCKET_DISCONNECT || e == LIBSSH2_ERROR_TIMEOUT)
			close();
		return false;
	}

	bool open(const Site &s, string &err) {
		close();
		char port[8];
		snprintf(port, sizeof port, "%d", s.port_or_default());
		struct addrinfo hints = {}, *ai;
		hints.ai_family = AF_INET;
		hints.ai_socktype = SOCK_STREAM;
		say("Looking up " + s.host);
		if (getaddrinfo(s.host.c_str(), port, &hints, &ai)) {
			err = "No such server: " + s.host;
			return false;
		}
		sock = socket(ai->ai_family, ai->ai_socktype, 0);
		if (sock < 0 || connect(sock, ai->ai_addr, ai->ai_addrlen) < 0) {
			freeaddrinfo(ai);
			close();
			err = "Couldn't connect to " + s.host + ":" + port;
			return false;
		}
		freeaddrinfo(ai);
		int one = 1;
		setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
		ses = libssh2_session_init();
		if (!ses) {
			close();
			err = "Out of memory";
			return false;
		}
		libssh2_session_set_blocking(ses, 1);
		libssh2_session_set_timeout(ses, 120000);	// (a 68030's key exchange: seconds)
		say("SSH: the key exchange (a few seconds)");
		if (libssh2_session_handshake(ses, sock))
			return why(err, "The SSH handshake failed");
		const unsigned char *h =
			(const unsigned char *)libssh2_hostkey_hash(ses, LIBSSH2_HOSTKEY_HASH_SHA256);
		string fp = h ? "SHA256:" + b64(h, 32) : "";
		string hp = s.host + ":" + port, k = known(hp);
		say("Host key " + fp);
		if (k.empty() || k != fp) {
			key_seen = fp;
			err = string(k.empty() ? UNKNOWN_KEY : CHANGED_KEY) + " for " + hp;
			close();
			return false;
		}
		string user = s.user;
		char *methods = libssh2_userauth_list(ses, user.c_str(), user.size());
		bool ok = false;
		if (methods && strstr(methods, "password"))
			ok = !libssh2_userauth_password(ses, user.c_str(), s.pass.c_str());
		if (!ok && methods && strstr(methods, "keyboard-interactive")) {
			kbd_pass = s.pass.c_str();
			ok = !libssh2_userauth_keyboard_interactive(ses, user.c_str(), kbd_cb);
			kbd_pass = NULL;
		}
		if (!ok)
			return why(err, "The server refused the name and password");
		sftp = libssh2_sftp_init(ses);
		if (!sftp)
			return why(err, "The server has no SFTP");
		say("Connected (SFTP)");
		return true;
	}

	void close() {
		if (sftp)
			libssh2_sftp_shutdown(sftp);
		sftp = NULL;
		if (ses) {
			libssh2_session_disconnect(ses, "bye");
			libssh2_session_free(ses);
		}
		ses = NULL;
		if (sock >= 0)
			::close(sock);
		sock = -1;
	}

	bool alive() { return sftp != NULL; }

	bool home(string &dir, string &err) {
		char b[1024];
		int n = libssh2_sftp_realpath(sftp, ".", b, sizeof b - 1);
		if (n <= 0)
			return why(err, "Couldn't find the folder you start in");
		dir.assign(b, n);
		return true;
	}

	bool list(const string &dir, vector<RFile> &out, string &err) {
		out.clear();
		LIBSSH2_SFTP_HANDLE *d = libssh2_sftp_opendir(sftp, dir.c_str());
		if (!d)
			return why(err, "Couldn't open the folder");
		char name[512], longe[1024];
		LIBSSH2_SFTP_ATTRIBUTES a;
		int n;
		while ((n = libssh2_sftp_readdir_ex(d, name, sizeof name, longe, sizeof longe, &a)) > 0) {
			RFile f;
			f.name.assign(name, n);
			if (f.name == "." || f.name == "..")
				continue;
			if (a.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) {
				f.dir = LIBSSH2_SFTP_S_ISDIR(a.permissions);
				if (LIBSSH2_SFTP_S_ISLNK(a.permissions)) {	// (a link: what it points to)
					LIBSSH2_SFTP_ATTRIBUTES t;
					string p = path_join(dir, f.name);
					if (!libssh2_sftp_stat(sftp, p.c_str(), &t) &&
					    (t.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS))
						f.dir = LIBSSH2_SFTP_S_ISDIR(t.permissions);
					f.link = "->";
				}
			}
			if (a.flags & LIBSSH2_SFTP_ATTR_SIZE)
				f.size = a.filesize;
			if (a.flags & LIBSSH2_SFTP_ATTR_ACMODTIME)
				f.mtime = a.mtime;
			out.push_back(f);
		}
		libssh2_sftp_closedir(d);
		if (n < 0)
			return why(err, "The listing was cut short");
		return true;
	}

	bool mkdir(const string &p, string &err) {
		return libssh2_sftp_mkdir(sftp, p.c_str(), 0755) ? why(err, "Couldn't make the folder") : true;
	}
	bool rmdir(const string &p, string &err) {
		return libssh2_sftp_rmdir(sftp, p.c_str()) ? why(err, "Couldn't delete the folder") : true;
	}
	bool remove(const string &p, string &err) {
		return libssh2_sftp_unlink(sftp, p.c_str()) ? why(err, "Couldn't delete the file") : true;
	}
	bool rename(const string &a, const string &b, string &err) {
		return libssh2_sftp_rename_ex(sftp, a.c_str(), a.size(), b.c_str(), b.size(),
					      LIBSSH2_SFTP_RENAME_OVERWRITE | LIBSSH2_SFTP_RENAME_ATOMIC |
						      LIBSSH2_SFTP_RENAME_NATIVE)
			       ? why(err, "Couldn't rename it")
			       : true;
	}

	bool get(const string &remote, const string &local, XferProgress p, string &err) {
		LIBSSH2_SFTP_HANDLE *h = libssh2_sftp_open(sftp, remote.c_str(), LIBSSH2_FXF_READ, 0);
		if (!h)
			return why(err, "Couldn't download the file");
		int fd = ::open(local.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (fd < 0) {
			libssh2_sftp_close(h);
			err = "Couldn't write " + local;
			return false;
		}
		static char b[32768];
		long long done = 0;
		ssize_t k;
		bool ok = true;
		while ((k = libssh2_sftp_read(h, b, sizeof b)) > 0) {
			if (write(fd, b, k) != k) {
				err = "Couldn't write " + local + " (the disk full?)";
				ok = false;
				break;
			}
			done += k;
			if (p && !p(done)) {
				err = "Stopped.";
				ok = false;
				break;
			}
		}
		::close(fd);
		libssh2_sftp_close(h);
		if (ok && k < 0)
			return why(err, "The download was cut short");
		return ok;
	}

	bool put(const string &local, const string &remote, XferProgress p, string &err) {
		int fd = ::open(local.c_str(), O_RDONLY);
		if (fd < 0) {
			err = "Couldn't read " + local;
			return false;
		}
		LIBSSH2_SFTP_HANDLE *h = libssh2_sftp_open(sftp, remote.c_str(),
							   LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
							   0644);
		if (!h) {
			::close(fd);
			return why(err, "Couldn't upload the file");
		}
		static char b[32768];
		long long done = 0;
		ssize_t k;
		bool ok = true;
		while (ok && (k = read(fd, b, sizeof b)) > 0) {
			char *q = b;
			while (k > 0) {		// (libssh2 may take less than all of it)
				ssize_t w = libssh2_sftp_write(h, q, k);
				if (w < 0) {
					ok = false;
					break;
				}
				q += w;
				k -= w;
				done += w;
			}
			if (ok && p && !p(done)) {
				err = "Stopped.";
				ok = false;
				::close(fd);
				libssh2_sftp_close(h);
				return false;
			}
		}
		::close(fd);
		libssh2_sftp_close(h);
		return ok ? true : why(err, "The upload was cut short");
	}
};

Remote *sftp_remote() { return new SftpRemote; }
