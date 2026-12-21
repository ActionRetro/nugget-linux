/*
 * nwtest: NugWrite's documents on a host -- a file read, laid out, a page
 * drawn to a PBM, written again in another format; for checking the
 * formats against LibreOffice and textutil without a Mac.
 *
 *   nwtest IN [-d] [-p PAGE OUT.pbm] [-o OUT.ext] [-w WIDTH]
 *   -d: the paragraphs and their looks, listed
 *   -e: an edit test (type, split, delete, copy and paste, undo-free)
 */
#include <stdio.h>
#include <stdlib.h>
#include "../nw.h"

static u8 *slurp(const char *path, unsigned *n)
{
	FILE *f = fopen(path, "rb");
	u8 *b;
	long l;

	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	l = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = malloc(l + 1);
	*n = fread(b, 1, l, f);
	fclose(f);
	return b;
}

static void dump(struct doc *d)
{
	int i, k;

	printf("page %dx%d margins %d %d %d %d, %d paragraphs, %d pages\n", d->pw, d->ph, d->ml, d->mr,
	       d->mt, d->mb, d->np, d->npages);
	for (i = 0; i < d->nf; i++)
		printf("font %d: %s (%s)\n", i, d->fname[i], fam_name[fam_of_name(d->fname[i])]);
	for (k = 0; k < 2; k++) {
		struct para *h = k ? d->ftr : d->hdr;

		if (h && h->n) {
			int j;

			printf("%s: \"", k ? "footer" : "header");
			for (j = 0; j < h->n; j++)
				putchar(h->t[j] == NW_PGNUM ? '#' : h->t[j] == NW_LB ? '|' : h->t[j]);
			printf("\"\n");
		}
	}
	for (i = 0; i < d->np; i++) {
		struct para *p = d->p[i];
		int st = 0, j;

		printf("[%d] %s al%d li%d ri%d fi%d sb%d sa%d ls%d%s%s list%d/%d lines%d: ", i,
		       st_name[p->a.style], p->a.align, p->a.li, p->a.ri, p->a.fi, p->a.sb, p->a.sa,
		       p->a.ls, p->a.flags & PF_PAGEBRK ? " PB" : "", p->a.flags & PF_KEEPNEXT ? " KN" : "",
		       p->a.list, p->a.level, p->nln);
		for (k = 0; k < p->nr; k++) {
			struct run *r = &p->r[k];

			printf("{f%d %d%s%s%s%s%s%s c%d \"", r->font, r->size, r->flags & RF_B ? " B" : "",
			       r->flags & RF_I ? " I" : "", r->flags & RF_U ? " U" : "", r->flags & RF_S ? " S" : "",
			       r->flags & RF_SUP ? " ^" : "", r->flags & RF_SUB ? " _" : "", r->color);
			for (j = st; j < st + r->len && j < st + 50; j++) {
				int c = p->t[j];

				if (c == '\t') printf("\\t");
				else if (c == NW_LB) printf("\\n");
				else if (c == NW_PGNUM) printf("#");
				else if (c >= 0x80) printf("\\x%02x", c);
				else putchar(c);
			}
			if (r->len > 50)
				printf("...");
			printf("\"} ");
			st += r->len;
		}
		printf("\n");
	}
}

static void pbm(struct doc *d, int pg, const char *path, int w)
{
	struct canvas c;
	struct view v;
	FILE *f;

	memset(&v, 0, sizeof(v));
	c.w = w ? w : d->pw + 20;
	c.h = d->ph + 20;
	c.stride = (c.w + 7) / 8;
	c.bits = calloc(c.stride, c.h);
	v.vx = -10;
	v.vy = page_top(d, pg) - 10;
	draw_doc(&c, d, &v, 0, c.h);
	f = fopen(path, "wb");
	fprintf(f, "P4\n%d %d\n", c.w, c.h);
	fwrite(c.bits, c.stride, c.h, f);
	fclose(f);
}

static void edit_test(struct doc *d)
{
	struct pos a = { 0, 0 }, b;
	struct doc *c;

	doc_insert(d, a, (const u8 *)"Typed. ", 7, NULL);
	a.o = 3;
	doc_split(d, a);
	b.p = 1, b.o = 2;
	doc_delete(d, (struct pos){ 0, 1 }, b);
	if (d->np > 2) {
		c = doc_copy(d, (struct pos){ 0, 0 }, (struct pos){ 2, 3 });
		if (c) {
			struct pos e;

			doc_paste(d, (struct pos){ d->np - 1, d->p[d->np - 1]->n }, c, &e);
			doc_free(c);
			printf("pasted to %d.%d\n", e.p, e.o);
		}
	}
	b.p = d->np - 1, b.o = d->p[d->np - 1]->n;
	doc_set_char(d, (struct pos){ 0, 0 }, (struct pos){ 0, 3 }, CA_FLAGS, RF_B | RF_U, RF_B | RF_U);
	doc_set_style(d, 0, ST_H1);
	{
		int i;

		for (i = 0; i < d->np; i++)
			if (!para_runs_ok(d->p[i]))
				printf("RUNS BAD in %d\n", i);
	}
	lay_doc(d);
}

/* random edits, the model's invariants checked after each */
static int check(struct doc *d, const char *what, int k)
{
	int i;

	for (i = 0; i < d->np; i++)
		if (!para_runs_ok(d->p[i]) || d->p[i]->nr < 1) {
			printf("FUZZ %d %s: paragraph %d's runs bad\n", k, what, i);
			return 1;
		}
	if (d->np < 1) {
		printf("FUZZ %d %s: no paragraphs\n", k, what);
		return 1;
	}
	return 0;
}

static struct pos rpos(struct doc *d)
{
	struct pos p;

	p.p = rand() % d->np;
	p.o = d->p[p.p]->n ? rand() % (d->p[p.p]->n + 1) : 0;
	return p;
}

static void fuzz(struct doc *d, int n)
{
	int k;

	for (k = 0; k < n; k++) {
		struct pos a = rpos(d), b = rpos(d), e;
		int op = rand() % 8;
		const char *what = "";

		if (pos_cmp(a, b) > 0) {
			struct pos t = a;

			a = b, b = t;
		}
		switch (op) {
		case 0: what = "insert"; doc_insert(d, a, (const u8 *)"xyz abc ", 1 + rand() % 8, NULL); break;
		case 1: what = "delete"; doc_delete(d, a, b); break;
		case 2: what = "split"; doc_split(d, a); break;
		case 3: what = "bold"; doc_set_char(d, a, b, CA_FLAGS, RF_B, rand() & 1 ? RF_B : 0); break;
		case 4: what = "size"; doc_set_char(d, a, b, CA_SIZE, 0, 16 + rand() % 40); break;
		case 5: {
			struct doc *c = doc_copy(d, a, b);

			what = "paste";
			if (c) {
				doc_paste(d, rpos(d), c, &e);
				doc_free(c);
			}
			break;
		}
		case 6: what = "style"; doc_set_style(d, a.p, rand() % ST_N); break;
		case 7: {
			struct run r;

			what = "insert-run";
			memset(&r, 0, sizeof(r));
			r.size = 20 + rand() % 10;
			r.flags = rand() & 15;
			doc_insert(d, a, (const u8 *)"QQ", 2, &r);
			break;
		}
		}
		if (check(d, what, k))
			return;
		if (k % 50 == 0)
			lay_doc(d);
	}
	lay_doc(d);
	printf("fuzz: %d edits fine, %d paragraphs, %d pages\n", n, d->np, d->npages);
}

int main(int argc, char **argv)
{
	unsigned n;
	u8 *s;
	const char *err;
	struct doc *d;
	int i, fmt, w = 0;

	if (argc < 2)
		return 1;
	s = slurp(argv[1], &n);
	if (!s) {
		perror(argv[1]);
		return 1;
	}
	fmt = fmt_guess(s, n, argv[1]);
	d = fmt_read(fmt, s, n, &err);
	if (!d) {
		printf("%s: %s\n", argv[1], err);
		return 1;
	}
	printf("%s: %s\n", argv[1], fmt_title[fmt]);
	lay_doc(d);
	for (i = 2; i < argc; i++) {
		if (!strcmp(argv[i], "-d"))
			dump(d);
		else if (!strcmp(argv[i], "-e"))
			edit_test(d);
		else if (!strcmp(argv[i], "-f") && i + 1 < argc)
			fuzz(d, atoi(argv[++i]));
		else if (!strcmp(argv[i], "-w") && i + 1 < argc)
			w = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-p") && i + 2 < argc) {
			pbm(d, atoi(argv[i + 1]), argv[i + 2], w);
			i += 2;
		} else if (!strcmp(argv[i], "-o") && i + 1 < argc) {
			const char *o = argv[++i];
			struct buf b = { 0 };
			int f = fmt_guess((const u8 *)"", 0, o);
			FILE *fo;

			{
				const char *dot = strrchr(o, '.');
				int k;

				for (k = 0; dot && k < FMT_N; k++)
					if (!strcmp(dot + 1, fmt_ext[k]))
						f = k;
			}
			if (fmt_write(f, d, &b)) {
				printf("write %s failed\n", o);
				return 1;
			}
			fo = fopen(o, "wb");
			fwrite(b.p, 1, b.n, fo);
			fclose(fo);
			printf("wrote %s (%s, %u bytes)\n", o, fmt_title[f], b.n);
		}
	}
	printf("heap free %u\n", nw_heap_free());
	return 0;
}
