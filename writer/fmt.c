/*
 * The formats: which a file is (by its first bytes, then its name), and
 * the plain ones -- text (UTF-8 or Windows-1252, as it turns out) and
 * HTML (read simply: paragraphs, headings, lists, bold and the rest;
 * written with the same).
 */
#include "nw.h"

const char *const fmt_ext[FMT_N] = { "txt", "rtf", "docx", "odt", "doc", "html", "wri" };
const char *const fmt_title[FMT_N] = {
	"Plain Text", "Rich Text (RTF)", "Word (.docx)", "OpenDocument (.odt)",
	"Word 97-2003 (.doc)", "Web Page (HTML)", "Windows Write",
};
const u8 fmt_can_write[FMT_N] = { 1, 1, 1, 1, 1, 1, 0 };

static int ends(const char *name, const char *ext)
{
	int n = strlen(name), e = strlen(ext);

	return n > e && name[n - e - 1] == '.' && !nw_strncasecmp(name + n - e, ext, e);
}

int fmt_guess(const u8 *s, unsigned n, const char *name)
{
	int i;

	if (n >= 5 && !memcmp(s, "{\\rtf", 5))
		return FMT_RTF;
	if (n >= 8 && !memcmp(s, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8))
		return FMT_DOC;
	if (n >= 4 && !memcmp(s, "PK\3\4", 4)) {
		/* an .odt's first member is its "mimetype", stored */
		if (n > 80 && !memcmp(s + 30, "mimetype", 8))
			return FMT_ODT;
		return name && ends(name, "odt") ? FMT_ODT : FMT_DOCX;
	}
	if (n >= 2 && s[0] == 0x31 && s[1] == 0xBE)	/* (Write's 0xBE31) */
		return FMT_WRI;
	if (name)
		for (i = 0; i < FMT_N; i++)
			if (ends(name, fmt_ext[i]))
				return i == FMT_DOCX || i == FMT_ODT || i == FMT_DOC ? FMT_TXT : i;
	if (name && (ends(name, "htm") || ends(name, "xhtml")))
		return FMT_HTML;
	for (i = 0; i < (int)n && i < 512; i++)
		if (s[i] == '<' && i + 5 < (int)n && (!nw_strncasecmp((const char *)s + i, "<html", 5) ||
						   !nw_strncasecmp((const char *)s + i, "<!doct", 6)))
			return FMT_HTML;
	return FMT_TXT;
}

struct doc *read_wri(const u8 *s, unsigned n);

struct doc *fmt_read(int fmt, const u8 *s, unsigned n, const char **err)
{
	struct doc *d = NULL;

	*err = NULL;
	switch (fmt) {
	case FMT_TXT: d = read_txt(s, n); break;
	case FMT_RTF: d = read_rtf(s, n); break;
	case FMT_DOCX: d = read_docx(s, n, err); break;
	case FMT_ODT: d = read_odt(s, n, err); break;
	case FMT_DOC: d = read_doc(s, n, err); break;
	case FMT_HTML: d = read_html(s, n); break;
	case FMT_WRI: d = read_wri(s, n); break;
	}
	if (!d && !*err)
		*err = nw_oom ? "There isn't enough memory to open it." : "It couldn't be read.";
	return d;
}

int fmt_write(int fmt, struct doc *d, struct buf *o)
{
	switch (fmt) {
	case FMT_TXT: return write_txt(d, o);
	case FMT_RTF: return write_rtf(d, o);
	case FMT_DOCX: return write_docx(d, o);
	case FMT_ODT: return write_odt(d, o);
	case FMT_DOC: return write_doc(d, o);
	case FMT_HTML: return write_html(d, o);
	}
	return -1;
}

/* ---- plain text ---- */

static int is_utf8(const u8 *s, unsigned n)
{
	unsigned i = 0;
	int high = 0;

	while (i < n) {
		u8 c = s[i];
		int k = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 :
			(c & 0xF8) == 0xF0 ? 3 : -1;

		if (k < 0)
			return 0;
		if (k)
			high = 1;
		i++;
		while (k--) {
			if (i >= n || (s[i] & 0xC0) != 0x80)
				return 0;
			i++;
		}
	}
	return high;
}

struct doc *read_txt(const u8 *s, unsigned n)
{
	struct doc *d = doc_new();
	struct para *p;
	struct run r;
	const u8 *e = s + n;
	int utf = is_utf8(s, n);
	u8 chunk[128];
	int k = 0;

	if (!d)
		return NULL;
	doc_font(d, "Times New Roman", -1);
	memset(&r, 0, sizeof(r));
	r.size = 24;
	if (n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF)
		s += 3;
	p = imp_para(d);
	while (p && s < e) {
		unsigned u = *s;
		int c;

		if (u == '\r' || u == '\n' || u == '\f') {
			if (k)
				para_append(p, chunk, k, &r), k = 0;
			if (u == '\r' && s + 1 < e && s[1] == '\n')
				s++;
			s++;
			p = imp_para(d);
			if (p && u == '\f')
				p->a.flags |= PF_PAGEBRK;
			continue;
		}
		if (utf && u >= 0x80)
			u = utf8_get(&s, e);
		else
			s++;
		c = u >= 0x80 && utf ? cp_from_uni(u) : (int)u;
		if (c == -2)
			continue;
		if (c < 0)
			c = '?';
		if (c < 32 && c != '\t')
			continue;
		chunk[k++] = c;
		if (k == sizeof(chunk))
			para_append(p, chunk, k, &r), k = 0;
	}
	if (p && k)
		para_append(p, chunk, k, &r);
	/* (a file's last newline: no empty paragraph after it) */
	if (d->np > 1 && !d->p[d->np - 1]->n)
		doc_remove_para(d, d->np - 1);
	if (nw_oom) {
		doc_free(d);
		return NULL;
	}
	imp_finish(d);
	return d;
}

int write_txt(struct doc *d, struct buf *o)
{
	int i, k;

	for (i = 0; i < d->np; i++) {
		struct para *p = d->p[i];

		if (p->a.list) {
			u8 lab[8];
			int n = list_label(d, i, lab);

			for (k = 0; k < p->a.level; k++)
				b_puts(o, "  ");
			for (k = 0; k < n; k++)
				b_utf8(o, lab[k] == 0x95 ? '*' : lab[k]);
			b_putc(o, ' ');
		}
		for (k = 0; k < p->n; k++) {
			int c = p->t[k];

			if (c == NW_LB)
				b_putc(o, '\n');
			else if (c == '\t' || c >= 32)
				b_utf8(o, c);
		}
		b_putc(o, '\n');
	}
	return nw_oom ? -1 : 0;
}

/* ---- HTML ---- */

static void put_style_tag(struct buf *o, int style, int close)
{
	static const char *const tag[ST_N] = { "p", "h1", "h2", "h1", "h2", "h3", "blockquote", "pre" };

	b_puts(o, close ? "</" : "<");
	b_puts(o, tag[style]);
	if (!close && style == ST_TITLE)
		b_puts(o, " class=\"title\"");
	if (!close && style == ST_SUBTITLE)
		b_puts(o, " class=\"subtitle\"");
}

int write_html(struct doc *d, struct buf *o)
{
	int i, k, inlist = 0;
	static const char *const al[] = { "left", "center", "right", "justify" };

	b_puts(o, "<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n"
	       "<meta name=\"generator\" content=\"NugWrite\">\n<style>\n"
	       "body { font-family: 'Times New Roman', serif; max-width: 40em; margin: 2em auto; }\n"
	       "h1, h2, h3 { font-family: Arial, sans-serif; }\n"
	       ".title { font-size: 28pt; text-align: center; }\n"
	       ".subtitle { font-size: 18pt; text-align: center; font-weight: normal; }\n"
	       "</style>\n</head>\n<body>\n");
	for (i = 0; i < d->np; i++) {
		struct para *p = d->p[i];
		int st = 0;

		if (p->a.list != inlist) {
			if (inlist)
				b_puts(o, inlist == LI_BULLET ? "</ul>\n" : "</ol>\n");
			if (p->a.list)
				b_puts(o, p->a.list == LI_BULLET ? "<ul>\n" : "<ol>\n");
			inlist = p->a.list;
		}
		if (inlist)
			b_puts(o, "<li>");
		else {
			put_style_tag(o, p->a.style, 0);
			if (p->a.align != AL_LEFT && p->a.style != ST_TITLE && p->a.style != ST_SUBTITLE) {
				b_puts(o, " style=\"text-align: ");
				b_puts(o, al[p->a.align]);
				b_puts(o, "\"");
			}
			b_puts(o, ">");
		}
		for (k = 0; k < p->nr; k++) {
			struct run *r = &p->r[k];
			int f = r->flags;

			if (f & RF_B) b_puts(o, "<b>");
			if (f & RF_I) b_puts(o, "<i>");
			if (f & RF_U) b_puts(o, "<u>");
			if (f & RF_S) b_puts(o, "<s>");
			if (f & RF_SUP) b_puts(o, "<sup>");
			if (f & RF_SUB) b_puts(o, "<sub>");
			{
				int j;

				for (j = st; j < st + r->len; j++) {
					if (p->t[j] == NW_LB)
						b_puts(o, "<br>");
					else if (p->t[j] == '\t')
						b_puts(o, "&emsp;");
					else
						b_xml(o, p->t + j, 1);
				}
			}
			if (f & RF_SUB) b_puts(o, "</sub>");
			if (f & RF_SUP) b_puts(o, "</sup>");
			if (f & RF_S) b_puts(o, "</s>");
			if (f & RF_U) b_puts(o, "</u>");
			if (f & RF_I) b_puts(o, "</i>");
			if (f & RF_B) b_puts(o, "</b>");
			st += r->len;
		}
		if (!p->n && !inlist)
			b_puts(o, "<br>");
		if (inlist)
			b_puts(o, "</li>\n");
		else {
			put_style_tag(o, p->a.style, 1);
			b_puts(o, ">\n");
		}
	}
	if (inlist)
		b_puts(o, inlist == LI_BULLET ? "</ul>\n" : "</ol>\n");
	b_puts(o, "</body>\n</html>\n");
	return nw_oom ? -1 : 0;
}

/* HTML read: tags as they come (no tree), text's runs of spaces one */
static int tag_is(const char *t, int n, const char *name)
{
	int l = strlen(name);

	return n == l && !nw_strncasecmp(t, name, l);
}

struct doc *read_html(const u8 *s, unsigned n)
{
	struct doc *d = doc_new();
	struct para *p;
	struct run r;
	const u8 *e = s + n;
	int skip = 0, pre = 0, sp = 1, list = 0, level = -1, style = ST_NORMAL;
	u8 ch[256];

	if (!d)
		return NULL;
	doc_font(d, "Times New Roman", -1);
	style_run(ST_NORMAL, &r, d);
	p = imp_para(d);
	style_pattr(ST_NORMAL, &p->a);
	while (p && s < e) {
		if (*s == '<') {
			const u8 *t = s + 1, *q;
			int close = 0, tl;

			if (s + 3 < e && !memcmp(s, "<!--", 4)) {
				for (s += 4; s + 2 < e && memcmp(s, "-->", 3); s++)
					;
				s += 3;
				continue;
			}
			if (*t == '/')
				close = 1, t++;
			for (q = t; q < e && (((*q | 32) >= 'a' && (*q | 32) <= 'z') || (*q >= '0' && *q <= '9')); q++)
				;
			tl = q - t;
			while (q < e && *q != '>')
				q++;
			s = q + 1;
#define T(x) tag_is((const char *)t, tl, x)
			if (T("script") || T("style") || T("head") || T("title")) {
				skip += close ? -1 : 1;
				if (skip < 0)
					skip = 0;
				continue;
			}
			if (T("p") || T("div") || T("h1") || T("h2") || T("h3") || T("h4") || T("h5") ||
			    T("h6") || T("li") || T("blockquote") || T("pre") || T("tr") || T("dt") ||
			    T("dd") || T("ul") || T("ol") || T("table") || T("hr")) {
				int ns = ST_NORMAL;

				if (T("ul") || T("ol")) {
					if (close) {
						if (--level < 0)
							list = 0, level = -1;
					} else
						list = T("ul") ? LI_BULLET : LI_NUMBER, level++;
				}
				if (!close) {
					if (T("h1")) ns = ST_H1;
					else if (T("h2")) ns = ST_H2;
					else if (T("h3") || T("h4") || T("h5") || T("h6")) ns = ST_H3;
					else if (T("blockquote")) ns = ST_QUOTE;
					else if (T("pre")) ns = ST_CODE, pre = 1;
				} else if (T("pre"))
					pre = 0;
				if (p->n) {
					p = imp_para(d);
					if (!p)
						break;
				}
				style = close ? (pre ? ST_CODE : ST_NORMAL) : ns;
				style_pattr(style, &p->a);
				style_run(style, &r, d);
				p->r[0] = r;
				p->a.list = !close && T("li") ? list : 0;
				p->a.level = level > 0 ? level : 0;
				sp = 1;
				continue;
			}
			if (T("br")) {
				u8 lb = NW_LB;

				para_append(p, &lb, 1, &r);
				sp = 1;
				continue;
			}
			if (T("td") || T("th")) {
				if (!close && p->n) {
					u8 tb = '\t';

					para_append(p, &tb, 1, &r);
				}
				continue;
			}
			{
				int fl = T("b") || T("strong") ? RF_B : T("i") || T("em") || T("cite") ? RF_I :
					 T("u") || T("ins") ? RF_U : T("s") || T("strike") || T("del") ? RF_S :
					 T("sup") ? RF_SUP : T("sub") ? RF_SUB : 0;

				if (fl) {
					if (close)
						r.flags &= ~fl;
					else
						r.flags |= fl;
				}
				if (T("code") || T("tt") || T("kbd"))
					r.font = close ? 0 : doc_font(d, "Courier New", -1);
			}
#undef T
			continue;
		}
		{
			const u8 *t = s;
			int k = 0;

			while (s < e && *s != '<')
				s++;
			if (skip)
				continue;
			/* (decoded: entities, UTF-8, 200 bytes at a time, none cut;
			 * then spaces folded) */
			while (p && t < s) {
				const u8 *c = t + 200 < s ? t + 200 : s, *a;
				int m, j;

				while (c < s && (*c & 0xC0) == 0x80)
					c++;
				for (a = c; a > t && c - a < 10 && a[-1] != '&' && a[-1] != ';'; a--)
					;
				if (a > t && a[-1] == '&') {
					while (c < s && *c != ';')
						c++;
					if (c < s)
						c++;
				}
				m = xml_decode((const char *)t, c - t, ch, sizeof(ch));
				t = c;
				k = 0;
				for (j = 0; j < m; j++) {
					int c = ch[j];

					if (!pre && (c == '\n' || c == '\r' || c == '\t' || c == ' ')) {
						if (sp)
							continue;
						c = ' ';
						sp = 1;
					} else if (pre && c == '\n') {
						if (k)
							para_append(p, ch, k, &r), k = 0;
						p = imp_para(d);
						if (!p)
							break;
						style_pattr(ST_CODE, &p->a);
						continue;
					} else
						sp = 0;
					if (c == '\r')
						continue;
					ch[k++] = c;
				}
				if (p && k)
					para_append(p, ch, k, &r);
			}
		}
	}
	if (nw_oom || !p) {
		doc_free(d);
		return NULL;
	}
	if (d->np > 1 && !d->p[d->np - 1]->n)
		doc_remove_para(d, d->np - 1);
	imp_finish(d);
	return d;
}

/* ---- Windows Write (.wri): its text, paragraphs at CR LF ---- */

struct doc *read_wri(const u8 *s, unsigned n)
{
	unsigned fcmac;

	if (n < 128)
		return NULL;
	fcmac = s[14] | s[15] << 8 | s[16] << 16 | (unsigned)s[17] << 24;
	if (fcmac > n || fcmac < 128)
		return NULL;
	return read_txt(s + 128, fcmac - 128);
}
