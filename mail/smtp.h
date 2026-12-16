// smtp.h: NugMail's sending (smtp.cxx) -- a message to its recipients by
// SMTP, logged in (AUTH PLAIN, or LOGIN)
#ifndef NUGMAIL_SMTP_H
#define NUGMAIL_SMTP_H
#include <string>
#include <vector>

// security: 0 none, 1 TLS (465), 2 STARTTLS (587); true if sent, else err says why
bool smtp_send(const std::string &host, int port, int security, bool verify,
	       const std::string &user, const std::string &pass, const std::string &from,
	       const std::vector<std::string> &rcpts, const std::string &msg, std::string &err);

#endif
