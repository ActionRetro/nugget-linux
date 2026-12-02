/* Nugget Installer's resources. build.sh generates loader.r, the hard disk
 * loader: 'NLDR' 128, NuggetLoader's data fork (loader/sysentry.S and
 * loader/stage2.c), and 'NCHO' 128, the boot block code (loader/chooser.S);
 * and icon.r, the Nugget penguin (mkicon.py): the Finder icon and 'ICON'
 * 128, in the dialog. */
#include "Dialogs.r"
#include "Processes.r"

resource 'DLOG' (128) {
	{ 50, 56, 246, 456 },
	dBoxProc,
	invisible,
	noGoAway,
	0,
	128,
	"Nugget Installer",
	centerMainScreen
};

resource 'DITL' (128) {
	{
		{ 162, 300, 182, 380 }, Button { enabled, "Install" };
		{ 162, 20, 182, 100 }, Button { enabled, "Quit" };
		{ 162, 190, 182, 270 }, Button { enabled, "Remove" };
		{ 68, 20, 154, 380 }, StaticText { disabled, "" };
		{ 158, 296, 186, 384 }, UserItem { disabled };
		{ 8, 20, 26, 330 }, StaticText { disabled, "Nugget Linux for the hard disk" };
		{ 38, 20, 56, 280 }, StaticText { disabled, "" };
		{ 36, 290, 56, 380 }, Button { enabled, "Switch Disk" };
		{ 2, 348, 34, 380 }, Icon { disabled, 128 };
	}
};

resource 'SIZE' (-1) {
	reserved,
	ignoreSuspendResumeEvents,
	reserved,
	cannotBackground,
	needsActivateOnFGSwitch,
	backgroundAndForeground,
	dontGetFrontClicks,
	ignoreChildDiedEvents,
	is32BitCompatible,
	notHighLevelEventAware,
	onlyLocalHLEvents,
	notStationeryAware,
	dontUseTextEditServices,
	reserved,
	reserved,
	reserved,
	200 * 1024,
	200 * 1024
};

#include "loader.r"
#include "icon.r"
