/*
 * XML, pulled a piece at a time: an element opened (its name and its
 * attributes' text), closed, or text between. No DTDs, no namespaces
 * resolved (the names keep their prefixes: "w:p", "text:p"), comments,
 * processing instructions and CDATA's markers passed over. Enough for
 * Word's and OpenDocument's XML, which never needs more.
 */
#include "nw.h"

void xml_init(struct xml *x, const char *s, unsigned n)
{
	memset(x, 0, sizeof(*x));
	x->p = s;
	x->end = s + n;
}

static int isname(int c)
{
	return c > ' ' && c != '>' && c != '/' && c != '=';
}

int xml_next(struct xml *x)
{
	const char *p = x->p, *e = x->end;

	if (x->empty) {			/* <a/>: its close */
		x->empty = 0;
		x->type = X_CLOSE;
		x->depth--;
		return X_CLOSE;
	}
	for (;;) {
		if (p >= e)
			return x->type = X_EOF;
		if (*p != '<') {		/* text, up to the next tag */
			const char *s = p;

			while (p < e && *p != '<')
				p++;
			x->text = s;
			x->tlen = p - s;
			x->p = p;
			return x->type = X_TEXT;
		}
		if (p + 3 < e && p[1] == '!' && p[2] == '-' && p[3] == '-') {
			for (p += 4; p + 2 < e && !(p[0] == '-' && p[1] == '-' && p[2] == '>'); p++)
				;
			p += 3;
			continue;
		}
		if (p + 8 < e && !memcmp(p, "<![CDATA[", 9)) {
			const char *s = p + 9;

			for (p = s; p + 2 < e && !(p[0] == ']' && p[1] == ']' && p[2] == '>'); p++)
				;
			x->text = s;
			x->tlen = p - s;
			x->p = p + 3;
			return x->type = X_TEXT;	/* (as text: its & taken as is... */
		}
		if (p + 1 < e && (p[1] == '?' || p[1] == '!')) {
			while (p < e && *p != '>')
				p++;
			p++;
			continue;
		}
		break;
	}
	p++;
	if (p < e && *p == '/') {		/* </name> */
		const char *n = ++p;

		while (p < e && isname(*p))
			p++;
		x->name = n;
		x->nlen = p - n;
		while (p < e && *p != '>')
			p++;
		x->p = p + 1;
		x->depth--;
		return x->type = X_CLOSE;
	}
	{
		const char *n = p, *a;

		while (p < e && isname(*p))
			p++;
		x->name = n;
		x->nlen = p - n;
		a = p;
		while (p < e && *p != '>') {	/* (quoted '>'s passed) */
			if (*p == '"' || *p == '\'') {
				char q = *p++;

				while (p < e && *p != q)
					p++;
			}
			p++;
		}
		x->attrs = a;
		x->alen = p - a;
		x->empty = p > a && p[-1] == '/';
		if (x->empty)
			x->alen--;
		x->p = p + 1;
		x->depth++;
		return x->type = X_OPEN;
	}
}

int xml_is(struct xml *x, const char *name)
{
	int n = strlen(name);

	return n == x->nlen && !memcmp(x->name, name, n);
}

const char *xml_attr(struct xml *x, const char *name, int *len)
{
	const char *p = x->attrs, *e = x->attrs + x->alen;
	int n = strlen(name);

	while (p < e) {
		const char *s;

		while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
			p++;
		s = p;
		while (p < e && *p != '=' && *p > ' ')
			p++;
		{
			int matched = p - s == n && !memcmp(s, name, n);
			char q;
			const char *v;

			while (p < e && *p != '"' && *p != '\'')
				p++;
			if (p >= e)
				return NULL;
			q = *p++;
			v = p;
			while (p < e && *p != q)
				p++;
			if (matched) {
				if (len)
					*len = p - v;
				return v;
			}
			p++;
		}
	}
	return NULL;
}

int xml_attr_int(struct xml *x, const char *name, int dflt)
{
	int n;
	const char *v = xml_attr(x, name, &n);

	return v && n ? nw_atoi(v, n) : dflt;
}

int xml_decode(const char *s, int n, u8 *out, int max)
{
	const u8 *p = (const u8 *)s, *e = p + n;
	int o = 0;

	while (p < e && o < max) {
		unsigned u;

		if (*p == '&') {
			const u8 *q = p + 1;

			while (q < e && *q != ';' && q - p < 10)
				q++;
			if (q < e && *q == ';') {
				int l = q - p - 1;
				const char *k = (const char *)p + 1;

				u = 0;
				if (l == 2 && !memcmp(k, "lt", 2)) u = '<';
				else if (l == 2 && !memcmp(k, "gt", 2)) u = '>';
				else if (l == 3 && !memcmp(k, "amp", 3)) u = '&';
				else if (l == 4 && !memcmp(k, "quot", 4)) u = '"';
				else if (l == 4 && !memcmp(k, "apos", 4)) u = '\'';
				else if (l == 4 && !memcmp(k, "nbsp", 4)) u = 0xA0;
				else if (l > 1 && k[0] == '#') {
					int i;

					if (k[1] == 'x' || k[1] == 'X')
						for (i = 2; i < l; i++) {
							int c = k[i];

							u = u * 16 + (c <= '9' ? c - '0' : (c | 32) - 'a' + 10);
						}
					else
						u = nw_atoi(k + 1, l - 1);
				}
				if (u) {
					p = q + 1;
					goto put;
				}
			}
			u = *p++;
		} else if (*p < 0x80) {
			u = *p++;
		} else {
			u = utf8_get(&p, e);
		}
put:
		{
			int c = cp_from_uni(u);

			if (c == -2)
				continue;
			out[o++] = c < 0 ? '?' : c;
		}
	}
	return o;
}

void xml_skip(struct xml *x)
{
	int d = x->depth;

	if (x->type != X_OPEN)
		return;
	while (x->depth >= d && xml_next(x) != X_EOF)
		;
}
