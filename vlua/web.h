// web.h: VisualLua's Web control underneath -- a request (GET, POST) on a
// thread of its own, its answer handed to the app's loop when it's come;
// and JSON and URLs for the program's Lua
#ifndef VLUA_WEB_H
#define VLUA_WEB_H
#include <string>
#include <vector>
#include <functional>

struct lua_State;

namespace vl {

struct WebAnswer {
	int status;		// (the server's: 200; 0 none came)
	std::string text;	// (its body)
	std::string err;	// ("" it came: else why not -- the network, the address)
	std::string url;	// (where it came from, redirects followed)
};

// started: its id (done(a) later, on the app's loop -- never if forgotten)
int web_request(const std::string &method, const std::string &url, const std::string &body,
		const std::vector<std::string> &headers, std::function<void(const WebAnswer &)> done);
void web_forget(int id);	// (its answer dropped when it comes: a program stopped)

// JsonDecode, JsonEncode, UrlEncode: the program's globals
void web_open_lib(lua_State *L);

}  // namespace vl

#endif
