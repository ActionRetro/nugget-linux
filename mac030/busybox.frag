# The 68030 Macs' BusyBox (make-mac030.sh): the Plus's applets
# (userland/busybox-nommu-base.config), built for an MMU 68030 with
# Debian's glibc, static, its own init
CONFIG_CROSS_COMPILER_PREFIX=""
CONFIG_SYSROOT=""
CONFIG_EXTRA_CFLAGS="-m68020-40"
CONFIG_EXTRA_LDFLAGS=""
CONFIG_STATIC=y
CONFIG_INIT=y
CONFIG_FEATURE_USE_INITTAB=y
CONFIG_FEATURE_INIT_SCTTY=y
CONFIG_VI=y
CONFIG_FEATURE_VI_MAX_LEN=256
CONFIG_FEATURE_VI_COLON=y
CONFIG_FEATURE_VI_YANKMARK=y
CONFIG_FEATURE_VI_SEARCH=y
CONFIG_FEATURE_VI_USE_SIGNALS=y
CONFIG_FEATURE_VI_WIN_RESIZE=y
CONFIG_MORE=y
CONFIG_HOSTNAME=y
# (archives: nugpkg's packages are gzip'd tars; and sources to build, with
# build-essential -- tar, gzip, xz, bzip2 read and gzip written)
CONFIG_TAR=y
CONFIG_FEATURE_TAR_CREATE=y
CONFIG_FEATURE_TAR_AUTODETECT=y
CONFIG_FEATURE_TAR_GNU_EXTENSIONS=y
CONFIG_FEATURE_TAR_LONG_OPTIONS=y
CONFIG_FEATURE_SEAMLESS_GZ=y
CONFIG_FEATURE_SEAMLESS_XZ=y
CONFIG_FEATURE_SEAMLESS_BZ2=y
CONFIG_GZIP=y
CONFIG_GUNZIP=y
CONFIG_ZCAT=y
CONFIG_UNXZ=y
CONFIG_XZCAT=y
CONFIG_BUNZIP2=y
CONFIG_BZCAT=y
# (the shell's line editing, which the Plus goes without: a command's
# history -- the up and down arrows, or Control-P and Control-N -- kept in
# ~/.hush_history after each one; the left and right arrows and the rest of
# its keys to edit the line; Tab to finish a name. Job control with it:
# hush keeps its history only with that -- and Control-Z, fg, bg, each
# command its own process group, what Force Quit sees in a terminal)
CONFIG_FEATURE_EDITING=y
CONFIG_FEATURE_EDITING_MAX_LEN=1024
CONFIG_FEATURE_EDITING_HISTORY=500
CONFIG_FEATURE_EDITING_SAVEHISTORY=y
CONFIG_FEATURE_EDITING_FANCY_PROMPT=y
CONFIG_FEATURE_EDITING_WINCH=y
CONFIG_FEATURE_TAB_COMPLETION=y
CONFIG_HUSH_SAVEHISTORY=y
CONFIG_HUSH_JOB=y
# (DHCP: the Network panel's "Using DHCP" -- udhcpc, its script
# /etc/udhcpc.script)
CONFIG_UDHCPC=y
CONFIG_FEATURE_UDHCPC_ARPING=y
CONFIG_FEATURE_UDHCP_PORT=n
CONFIG_UDHCPC_DEFAULT_SCRIPT="/etc/udhcpc.script"
CONFIG_UDHCPC_DEFAULT_INTERFACE="eth0"
CONFIG_UDHCP_DEBUG=0
