# The Lisa's BusyBox (lisa/mkrootfs.sh): the Plus's (busybox-nommu-base.config
# and macplus.frag), less what the Lisa can't use. Its root is RAM, for good.
# mount's CIFS: libbb's xconnect, which brings the C library's DNS and
# getaddrinfo (~15 KB; the Lisa has no network)
# CONFIG_FEATURE_MOUNT_CIFS is not set
# mount LABEL=: volume_id's FAT, NTFS, UDF and HFS readers (~5 KB)
# CONFIG_FEATURE_MOUNT_LABEL is not set
# CONFIG_VOLUMEID is not set
# eject: the Plus's floppies (the Lisa's drive isn't Linux's)
# CONFIG_EJECT is not set
# mount: its NFS fallback (mount host:/dir, always built in) still brings
# the DNS code; with no block devices, mount had only /proc and ramfs to
# mount, and nuginit mounts those itself (umount and mountpoint stay)
# CONFIG_MOUNT is not set
# microcom: a terminal on a serial port (microcom -s 9600 /dev/ttyS0), for
# a modem; Ctrl-X quits
CONFIG_MICROCOM=y
