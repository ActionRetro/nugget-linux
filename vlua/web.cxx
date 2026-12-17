// web.cxx: VisualLua's Web control underneath (web.h) -- HTTP and HTTPS
// (NugMail's connections, mail/net.c: TLS by Mbed TLS, the certificate
// checked as it's made) on a thread a request: a handshake's arithmetic is
// seconds on a 16 MHz 68030, and the program's window answers meanwhile.
// And JSON (an API's answer as Lua tables, and back) and URLs' escapes.
#include "web.h"
#include "nugui.h"
#include "lua.hpp"
#include "net.h"
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <deque>
#include <time.h>
#include <set>

using std::string;
using std::vector;

namespace vl {

#define WEB_MAX (4 << 20)	// (an answer cut off at 4 MB: the RAM's)
#define UA "VisualLua/1.0 (Nugget Linux)"

// ---- HTTP ----

static bool url_split(const string &url, bool &tls, string &host, int &port, string &path)
{
	size_t p;
	if (!strncasecmp(url.c_str(), "https://", 8))
		tls = true, p = 8, port = 443;
	else if (!strncasecmp(url.c_str(), "http://", 7))
		tls = false, p = 7, port = 80;
	else
		return false;
	size_t s = url.find_first_of("/?#", p);
	host = url.substr(p, s == string::npos ? string::npos : s - p);
	path = s == string::npos ? "/" : url.substr(s);
	if (path[0] != '/')
		path = "/" + path;
	size_t h = path.find('#');		// (a fragment's the page's, not the server's)
	if (h != string::npos)
		path.erase(h);
	size_t c = host.rfind(':');
	if (c != string::npos && host.find(']') == string::npos) {
		port = atoi(host.c_str() + c + 1);
		host.erase(c);
	}
	return !host.empty();
}

static string trim(const char *s)
{
	while (*s == ' ' || *s == '\t')
		s++;
	string r = s;
	while (!r.empty() && (r.back() == ' ' || r.back() == '\t' || r.back() == '\r'))
		r.pop_back();
	return r;
}

// ---- connections kept open: a host's next request (a widget's, every few
// minutes) without its connection, or its TLS, made again ----

#define IDLE_MS 20000		// (kept this long after its last answer)
#define POOL 4

struct Idle { string key; struct net *n; long long at; };
static pthread_mutex_t pool_mu = PTHREAD_MUTEX_INITIALIZER;
static vector<Idle> pool;

static long long ms_now()
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static struct net *pool_take(const string &key)
{
	struct net *n = NULL;
	pthread_mutex_lock(&pool_mu);
	for (size_t i = 0; i < pool.size(); i++)
		if (pool[i].key == key && ms_now() - pool[i].at < IDLE_MS) {
			n = pool[i].n;
			pool.erase(pool.begin() + i);
			break;
		}
	pthread_mutex_unlock(&pool_mu);
	return n;
}

static void pool_put(const string &key, struct net *n)
{
	vector<struct net *> old;
	pthread_mutex_lock(&pool_mu);
	for (size_t i = 0; i < pool.size();)	// (run out, or the oldest past POOL: closed)
		if (ms_now() - pool[i].at >= IDLE_MS || pool.size() >= POOL) {
			old.push_back(pool[i].n);
			pool.erase(pool.begin() + i);
		} else
			i++;
	pool.push_back(Idle{ key, n, ms_now() });
	pthread_mutex_unlock(&pool_mu);
	for (size_t i = 0; i < old.size(); i++)
		net_close(old[i]);
}

// (the worker's) one request, redirects followed: a's status and text, or err
static void http_do(string method, string url, string body, const vector<string> &headers, WebAnswer &a)
{
	a.status = 0;
	for (int hops = 0; hops < 6; hops++) {
		bool tls;
		string host, path;
		int port;
		if (!url_split(url, tls, host, port, path)) {
			a.err = "\"" + url + "\" isn't a web address (http:// or https://)";
			return;
		}
		char e[200];
		string key = string(tls ? "s:" : "p:") + host + ":" + std::to_string(port);
		// (one kept open, for a GET: a POST's never sent twice, on a fresh one)
		struct net *n = method == "GET" ? pool_take(key) : NULL;
		bool reused = n != NULL;
		string req = method + " " + path + " HTTP/1.1\r\nHost: " + host + "\r\nUser-Agent: " UA "\r\n";
		bool accept = false, ctype = false;
		for (size_t i = 0; i < headers.size(); i++) {
			req += headers[i] + "\r\n";
			accept |= !strncasecmp(headers[i].c_str(), "Accept:", 7);
			ctype |= !strncasecmp(headers[i].c_str(), "Content-Type:", 13);
		}
		if (!accept)
			req += "Accept: */*\r\n";
		if (method != "GET") {
			if (!ctype)
				req += "Content-Type: application/x-www-form-urlencoded\r\n";
			req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
		}
		req += "Connection: keep-alive\r\n\r\n";
		if (method != "GET")
			req += body;
		char line[2048];
		for (;;) {		// (a kept one the server's closed since: once more, a new one)
			if (!n && !(n = net_open(host.c_str(), port, tls, 1, e, sizeof e))) {
				a.err = host + ": " + e;
				return;
			}
			if (net_write(n, req.data(), req.size()) == 0 && net_getline(n, line, sizeof line) >= 0)
				break;
			net_close(n);
			n = NULL;
			if (!reused) {
				a.err = host + ": no answer (the connection closed or timed out)";
				return;
			}
			reused = false;
		}
		int code = 0;
		sscanf(line, "HTTP/%*s %d", &code);
		long long length = -1;
		bool chunked = false, keep = true;
		string location;
		while (net_getline(n, line, sizeof line) > 0) {
			if (!strncasecmp(line, "Connection:", 11) && strcasestr(line, "close"))
				keep = false;
			if (!strncasecmp(line, "Content-Length:", 15))
				length = atoll(line + 15);
			else if (!strncasecmp(line, "Location:", 9))
				location = trim(line + 9);
			else if (!strncasecmp(line, "Transfer-Encoding:", 18) && strcasestr(line, "chunked"))
				chunked = true;
		}
		if (code >= 300 && code < 400 && code != 304 && !location.empty()) {
			net_close(n);
			if (location[0] == '/')
				location = string(tls ? "https://" : "http://") + host +
					   (port != (tls ? 443 : 80) ? ":" + std::to_string(port) : "") + location;
			else if (location.find("://") == string::npos)
				location = url.substr(0, url.rfind('/') + 1) + location;
			url = location;
			if (code != 307 && code != 308 && method != "GET") {	// (as browsers: then a GET)
				method = "GET";
				body.clear();
			}
			continue;
		}
		string &t = a.text;
		t.clear();
		static __thread char buf[8192];
		long long chunk_left = 0;
		bool ok = true;
		for (;;) {
			int want = sizeof buf;
			if (chunked) {
				if (chunk_left == 0) {
					if (net_getline(n, line, sizeof line) < 0) { ok = false; break; }
					if (!line[0] && net_getline(n, line, sizeof line) < 0) { ok = false; break; }
					chunk_left = strtoll(line, NULL, 16);
					if (chunk_left == 0) {	// (the last: its trailers, to the blank
						// line -- left unread, the next answer on a kept
						// connection began with them)
						int k;
						while ((k = net_getline(n, line, sizeof line)) > 0)
							;
						if (k < 0)
							keep = false;
						break;
					}
				}
				if (want > chunk_left)
					want = chunk_left;
			} else if (length >= 0 && length - (long long)t.size() < want)
				want = length - t.size();
			if (want == 0)
				break;
			int k = net_read_some(n, buf, want);
			if (k <= 0) {
				if (k < 0 || (length >= 0 && (long long)t.size() < length) || chunked)
					ok = false;
				break;
			}
			if (t.size() + k > WEB_MAX) {
				net_close(n);
				a.err = url + ": the answer's more than 4 MB (cut off)";
				t.clear();
				return;
			}
			t.append(buf, k);
			if (chunked)
				chunk_left -= k;
		}
		// (its end known -- a length, or chunks -- and not closed: kept for the next)
		if (ok && keep && (chunked || length >= 0))
			pool_put(key, n);
		else
			net_close(n);
		if (!ok) {
			a.err = host + ": the answer was cut off (" + std::to_string(t.size()) + " bytes)";
			t.clear();
			return;
		}
		a.status = code;
		a.url = url;
		return;
	}
	a.err = url + ": too many redirects";
}

// ---- the requests' threads, their answers to the app's loop ----

struct Req {
	int id;
	string method, url, body;
	vector<string> headers;
	std::function<void(const WebAnswer &)> done;
	WebAnswer a;
};

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static std::deque<Req *> answered;
static std::set<int> forgotten;
static int wake[2] = { -1, -1 };
static int next_id = 1;

static void *req_thread(void *p)
{
	Req *r = (Req *)p;
	http_do(r->method, r->url, r->body, r->headers, r->a);
	pthread_mutex_lock(&mu);
	answered.push_back(r);
	pthread_mutex_unlock(&mu);
	(void)!write(wake[1], "", 1);
	return NULL;
}

static void answers()
{
	char b[64];
	while (read(wake[0], b, sizeof b) > 0)
		;
	for (;;) {
		pthread_mutex_lock(&mu);
		Req *r = answered.empty() ? NULL : answered.front();
		if (r)
			answered.pop_front();
		bool drop = r && forgotten.erase(r->id);
		pthread_mutex_unlock(&mu);
		if (!r)
			break;
		if (!drop && r->done)
			r->done(r->a);
		delete r;
	}
}

int web_request(const string &method, const string &url, const string &body, const vector<string> &headers,
		std::function<void(const WebAnswer &)> done)
{
	if (wake[0] < 0) {
		if (pipe(wake) < 0)
			return 0;
		fcntl(wake[0], F_SETFL, O_NONBLOCK);
		nui::App::get().watch(wake[0], answers);
	}
	Req *r = new Req;
	r->id = next_id++;
	r->method = method;
	r->url = url;
	r->body = body;
	r->headers = headers;
	r->done = done;
	pthread_t th;
	pthread_attr_t at;
	pthread_attr_init(&at);
	pthread_attr_setstacksize(&at, 256 * 1024);	// (TLS's handshake: some 30 KB of it)
	pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
	int id = r->id;
	if (pthread_create(&th, &at, req_thread, r) != 0) {
		delete r;
		return 0;
	}
	return id;
}

void web_forget(int id)
{
	pthread_mutex_lock(&mu);
	forgotten.insert(id);
	pthread_mutex_unlock(&mu);
}

// ---- JSON ----

struct JDec {
	lua_State *L;
	const char *s, *p, *e;
	string err;
	int depth;
	bool fail(const char *why)
	{
		if (err.empty()) {
			char b[80];
			snprintf(b, sizeof b, "%s (at character %d)", why, (int)(p - s) + 1);
			err = b;
		}
		return false;
	}
	void ws() { while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
	static void utf8(string &o, unsigned c)
	{
		if (c < 0x80) o += (char)c;
		else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
		else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
		else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
	}
	bool hex4(unsigned &v)
	{
		if (e - p < 4)
			return fail("a \\u with fewer than 4 hex digits");
		v = 0;
		for (int i = 0; i < 4; i++, p++) {
			int c = *p, d = isdigit(c) ? c - '0' : isxdigit(c) ? (tolower(c) - 'a' + 10) : -1;
			if (d < 0)
				return fail("a \\u with fewer than 4 hex digits");
			v = v << 4 | d;
		}
		return true;
	}
	bool str(string &o)
	{
		p++;		// (its ")
		while (p < e && *p != '"') {
			if (*p != '\\') {
				o += *p++;
				continue;
			}
			if (++p >= e)
				break;
			char c = *p++;
			switch (c) {
			case 'n': o += '\n'; break;
			case 't': o += '\t'; break;
			case 'r': o += '\r'; break;
			case 'b': o += '\b'; break;
			case 'f': o += '\f'; break;
			case 'u': {
				unsigned v;
				if (!hex4(v))
					return false;
				if (v >= 0xD800 && v < 0xDC00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u') {
					unsigned lo;
					p += 2;
					if (!hex4(lo))
						return false;
					v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
				}
				utf8(o, v);
				break;
			}
			default: o += c;		// (\" \\ \/)
			}
		}
		if (p >= e)
			return fail("a string with no end");
		p++;
		return true;
	}
	bool value()
	{
		ws();
		if (p >= e)
			return fail("nothing where a value should be");
		if (++depth > 200)
			return fail("nested too deeply");
		luaL_checkstack(L, 4, "JSON");
		bool ok = true;
		if (*p == '{') {
			p++;
			lua_newtable(L);
			ws();
			if (p < e && *p == '}')
				p++;
			else
				for (;;) {
					ws();
					if (p >= e || *p != '"') { ok = fail("an object's key isn't a string"); break; }
					string k;
					if (!(ok = str(k)))
						break;
					ws();
					if (p >= e || *p != ':') { ok = fail("no : after an object's key"); break; }
					p++;
					if (!(ok = value()))
						break;
					lua_setfield(L, -2, k.c_str());
					ws();
					if (p < e && *p == ',') { p++; continue; }
					if (p < e && *p == '}') { p++; break; }
					ok = fail("no , or } in an object");
					break;
				}
		} else if (*p == '[') {
			p++;
			lua_newtable(L);
			int n = 0;
			ws();
			if (p < e && *p == ']')
				p++;
			else
				for (;;) {
					if (!(ok = value()))
						break;
					lua_rawseti(L, -2, ++n);
					ws();
					if (p < e && *p == ',') { p++; continue; }
					if (p < e && *p == ']') { p++; break; }
					ok = fail("no , or ] in a list");
					break;
				}
		} else if (*p == '"') {
			string v;
			if ((ok = str(v)))
				lua_pushlstring(L, v.data(), v.size());
		} else if (e - p >= 4 && !strncmp(p, "true", 4)) {
			p += 4;
			lua_pushboolean(L, 1);
		} else if (e - p >= 5 && !strncmp(p, "false", 5)) {
			p += 5;
			lua_pushboolean(L, 0);
		} else if (e - p >= 4 && !strncmp(p, "null", 4)) {
			p += 4;
			lua_pushnil(L);		// (a key with null: as if it weren't there)
		} else if (*p == '-' || isdigit((unsigned char)*p)) {
			const char *a = p;
			while (p < e && (isdigit((unsigned char)*p) || strchr("+-.eE", *p)))
				p++;
			string num(a, p - a);
			if (!lua_stringtonumber(L, num.c_str()))
				ok = fail("a number that isn't one");
		} else
			ok = fail("something that isn't JSON");
		depth--;
		return ok;
	}
};

// JsonDecode(text): its value (tables for objects and lists), or nil and why
static int l_jsondecode(lua_State *L)
{
	size_t n;
	const char *s = luaL_checklstring(L, 1, &n);
	JDec d{ L, s, s, s + n, "", 0 };
	int top = lua_gettop(L);
	if (d.value()) {
		d.ws();
		if (d.p == d.e)
			return 1;
		d.fail("more after the value");
	}
	lua_settop(L, top);
	lua_pushnil(L);
	lua_pushstring(L, ("JsonDecode: " + d.err).c_str());
	return 2;
}

static void jenc(lua_State *L, int i, string &o, int depth)
{
	if (depth > 100)
		luaL_error(L, "JsonEncode: nested too deeply (a table inside itself?)");
	switch (lua_type(L, i)) {
	case LUA_TNIL: o += "null"; return;
	case LUA_TBOOLEAN: o += lua_toboolean(L, i) ? "true" : "false"; return;
	case LUA_TNUMBER: {
		char b[40];
		if (lua_isinteger(L, i))
			snprintf(b, sizeof b, "%lld", (long long)lua_tointeger(L, i));
		else
			snprintf(b, sizeof b, "%.14g", lua_tonumber(L, i));
		o += b;
		return;
	}
	case LUA_TSTRING: {
		size_t n;
		const char *s = lua_tolstring(L, i, &n);
		o += '"';
		for (size_t k = 0; k < n; k++) {
			unsigned char c = s[k];
			if (c == '"') o += "\\\"";
			else if (c == '\\') o += "\\\\";
			else if (c == '\n') o += "\\n";
			else if (c == '\r') o += "\\r";
			else if (c == '\t') o += "\\t";
			else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
			else o += (char)c;
		}
		o += '"';
		return;
	}
	case LUA_TTABLE: {
		i = lua_absindex(L, i);
		luaL_checkstack(L, 4, "JSON");
		lua_Integer n = luaL_len(L, i), count = 0;
		lua_pushnil(L);
		while (lua_next(L, i)) {
			count++;
			lua_pop(L, 1);
		}
		if (n > 0 && count == n) {	// (1..n and nothing else: a list)
			o += '[';
			for (lua_Integer k = 1; k <= n; k++) {
				if (k > 1)
					o += ',';
				lua_geti(L, i, k);
				jenc(L, -1, o, depth + 1);
				lua_pop(L, 1);
			}
			o += ']';
			return;
		}
		o += '{';
		bool first = true;
		lua_pushnil(L);
		while (lua_next(L, i)) {
			if (!first)
				o += ',';
			first = false;
			lua_pushvalue(L, -2);		// (the key, as a string: numbers too)
			size_t kn;
			const char *k = luaL_tolstring(L, -1, &kn);
			lua_pushlstring(L, k, kn);
			jenc(L, -1, o, depth + 1);
			lua_pop(L, 3);
			o += ':';
			jenc(L, -1, o, depth + 1);
			lua_pop(L, 1);
		}
		o += '}';
		return;
	}
	default:
		luaL_error(L, "JsonEncode: a %s can't be JSON", luaL_typename(L, i));
	}
}

// JsonEncode(value): its JSON text
static int l_jsonencode(lua_State *L)
{
	string o;
	jenc(L, 1, o, 0);
	lua_pushlstring(L, o.data(), o.size());
	return 1;
}

// UrlEncode(text): fit for a web address's query ("New York" -> "New%20York")
static int l_urlencode(lua_State *L)
{
	size_t n;
	const char *s = luaL_tolstring(L, 1, &n);
	string o;
	for (size_t i = 0; i < n; i++) {
		unsigned char c = s[i];
		if (isalnum(c) || strchr("-_.~", c))
			o += (char)c;
		else {
			char b[4];
			snprintf(b, sizeof b, "%%%02X", c);
			o += b;
		}
	}
	lua_pushlstring(L, o.data(), o.size());
	return 1;
}

void web_open_lib(lua_State *L)
{
	lua_register(L, "JsonDecode", l_jsondecode);
	lua_register(L, "JsonEncode", l_jsonencode);
	lua_register(L, "UrlEncode", l_urlencode);
}

}  // namespace vl
