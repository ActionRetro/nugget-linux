// rich.h: NugMail's message text as nugui's paragraphs -- HTML (made plain:
// bold, links, quotes, lists, preformatted text kept; no styles, colors or
// pictures) and plain text (its "> " quoting as bars, its links made links)
#ifndef NUGMAIL_RICH_H
#define NUGMAIL_RICH_H
#include "nugui.h"

void html_paras(const std::string &html, std::vector<nui::Para> &out);
void text_paras(const std::string &text, std::vector<nui::Para> &out);

#endif
