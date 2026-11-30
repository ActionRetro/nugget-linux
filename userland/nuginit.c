/*
 * nuginit: a small init for Nugget Linux on the Lisa (lisa/mkrootfs.sh puts
 * it at /sbin/init).
 *
 * BusyBox's init stays in memory as long as the machine runs, and a BusyBox
 * process holds ~28 KB (its data, bss and stack) -- on a 2 MB Lisa, a good
 * part of what programs have. This does the little the Lisa needs of an
 * init in a few KB:
 *   - mounts /proc and /tmp (a ramfs), and quiets the console's log level
 *     (as dmesg -n 4)
 *   - runs /etc/rc (the banner, and whatever else is to run at startup)
 *   - keeps a login shell on tty1, started again when it exits
 *   - reaps the processes it inherits
 *   - shuts down as BusyBox's poweroff, reboot and halt ask (they signal
 *     process 1: USR2, TERM, USR1; the Lisa's power key runs poweroff):
 *     everything is sent TERM, then KILL, then sync and reboot(2)
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/kd.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/syscall.h>
#include <sys/wait.h>

static volatile sig_atomic_t stop;	/* the reboot(2) command, once asked */

static void on_signal(int sig)
{
	stop = sig == SIGUSR2 ? RB_POWER_OFF : sig == SIGTERM ? RB_AUTOBOOT :
	       RB_HALT_SYSTEM;
}

static void say(const char *s)
{
	write(2, s, strlen(s));
}

/* argv[0] the program; on tty1 in a session of its own if tty */
static pid_t start(const char *path, char *const argv[], int tty)
{
	pid_t pid = vfork();

	if (pid == 0) {
		if (tty) {
			setsid();
			close(0);
			if (open("/dev/tty1", O_RDWR) == 0) {
				ioctl(0, TIOCSCTTY, 0);
				dup2(0, 1);
				dup2(0, 2);
			}
		}
		execv(path, argv);
		_exit(127);
	}
	return pid;
}

int main(void)
{
	static char *const rc[] = { "sh", "/etc/rc", 0 };
	static char *const shell[] = { "-sh", 0 };
	struct sigaction sa;
	pid_t pid, sh = 0;

	if (getpid() != 1)
		return 1;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;	/* (no SA_RESTART: wait() returns) */
	sigaction(SIGUSR1, &sa, 0);
	sigaction(SIGUSR2, &sa, 0);
	sigaction(SIGTERM, &sa, 0);
	signal(SIGINT, SIG_IGN);	/* (Ctrl-Alt-Del) */

	mount("proc", "/proc", "proc", 0, 0);
	mount("tmp", "/tmp", "ramfs", 0, 0);
	syscall(SYS_syslog, 8, 0, 4);	/* the console log level: warnings up */

	pid = start("/bin/sh", rc, 0);
	while (pid > 0 && !stop && wait(0) != pid)
		;
	while (!stop) {
		if (!sh) {
			sh = start("/bin/sh", shell, 1);
			if (sh < 0) {
				sh = 0;
				sleep(1);
				continue;
			}
		}
		pid = wait(0);
		if (pid == sh) {
			sh = 0;
			sleep(1);	/* (a shell that can't start: not in a loop) */
		} else if (pid < 0 && errno == ECHILD) {
			sh = 0;
		}
	}

	/* which it is, for the desktop's notice (nugdesk reads it at TERM) */
	{
		int fd = open("/tmp/.shutdown", O_WRONLY | O_CREAT | O_TRUNC, 0644);

		if (fd >= 0) {
			write(fd, stop == RB_POWER_OFF ? "off\n" : stop == RB_AUTOBOOT ?
			      "reboot\n" : "halt\n", stop == RB_AUTOBOOT ? 7 : 4);
			close(fd);
		}
	}
	say("\nThe system is going down.\n");
	kill(-1, SIGTERM);
	sleep(1);
	kill(-1, SIGKILL);
	sync();
	/* the console back to text if the desktop left it in graphics (not to
	 * switch off: its notice stays up until the power goes) */
	if (stop != RB_POWER_OFF) {
		int vt = open("/dev/tty0", O_RDWR);

		if (vt >= 0)
			ioctl(vt, KDSETMODE, KD_TEXT);
	}
	reboot(stop);
	return 0;
}
