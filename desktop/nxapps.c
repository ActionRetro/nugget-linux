/*
 * nxapps: the desktop's programs in one file, as BusyBox is for the
 * commands. The root filesystem is held in RAM, so each program's own copy
 * of the C library and the Nano-X client library (about 40 KB a program)
 * cost RAM whether it ran or not. /bin/nxterm, /apps/Terminal and the rest
 * are links to this; it runs the program it was run as (or "nxapps NAME").
 *
 * Each program is linked on its own first (Makefile.nugget), its main
 * renamed NAME_main and everything else it defines made local to it, so
 * their names can't clash. HAVE_NAME says which are in.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef int (*mainfn)(int, char **);

#define APP(n) extern int n##_main(int, char **);
#ifdef HAVE_nxterm
APP(nxterm)
#endif
#ifdef HAVE_eyes
APP(eyes)
#endif
#ifdef HAVE_nxcalc
APP(nxcalc)
#endif
#ifdef HAVE_nxmine
APP(nxmine)
#endif
#ifdef HAVE_nugedit
APP(nugedit)
#endif
#ifdef HAVE_nugmon
APP(nugmon)
#endif
#ifdef HAVE_nxdoubles
APP(nxdoubles)
#endif
#ifdef HAVE_frogsurf
APP(frogsurf)
#endif
#ifdef HAVE_network
APP(network)
#endif
#ifdef HAVE_settings
APP(settings)
#endif
#ifdef HAVE_about
APP(about)
#endif
#ifdef HAVE_nuginstall
APP(nuginstall)
#endif
#ifdef HAVE_wallpaper
APP(wallpaper)
#endif

/* by the names they're run as: /bin's, and /apps' (any case) */
static const struct {
	const char *name, *alias;
	mainfn fn;
} apps[] = {
#ifdef HAVE_nxterm
	{ "nxterm", "terminal", nxterm_main },
#endif
#ifdef HAVE_eyes
	{ "eyes", "xeyes", eyes_main },
#endif
#ifdef HAVE_nxcalc
	{ "nxcalc", "calculator", nxcalc_main },
#endif
#ifdef HAVE_nxmine
	{ "nxmine", "landmine", nxmine_main },
#endif
#ifdef HAVE_nugedit
	{ "nugedit", NULL, nugedit_main },
#endif
#ifdef HAVE_nugmon
	{ "nugmon", NULL, nugmon_main },
#endif
#ifdef HAVE_nxdoubles
	{ "nxdoubles", "doubles", nxdoubles_main },
#endif
#ifdef HAVE_frogsurf
	{ "frogsurf", NULL, frogsurf_main },
#endif
#ifdef HAVE_network
	{ "network", NULL, network_main },
#endif
#ifdef HAVE_settings
	{ "settings", NULL, settings_main },
#endif
#ifdef HAVE_about
	{ "about", NULL, about_main },
#endif
#ifdef HAVE_nuginstall
	{ "nuginstall", "nuggetinstall", nuginstall_main },
#endif
#ifdef HAVE_wallpaper
	{ "wallpaper", NULL, wallpaper_main },
#endif
};

static mainfn find(const char *path)
{
	const char *base = strrchr(path, '/');
	unsigned i;

	base = base ? base + 1 : path;
	for (i = 0; i < sizeof(apps) / sizeof(apps[0]); i++)
		if (!strcasecmp(base, apps[i].name) ||
		    (apps[i].alias && !strcasecmp(base, apps[i].alias)))
			return apps[i].fn;
	return NULL;
}

int main(int argc, char **argv)
{
	mainfn fn = find(argv[0]);
	unsigned i;

	if (!fn && argc > 1 && (fn = find(argv[1]))) {
		argc--;
		argv++;
	}
	if (fn)
		return fn(argc, argv);
	fputs("nxapps: run as one of:", stderr);
	for (i = 0; i < sizeof(apps) / sizeof(apps[0]); i++)
		fprintf(stderr, " %s", apps[i].name);
	fputs("\n", stderr);
	return 1;
}
