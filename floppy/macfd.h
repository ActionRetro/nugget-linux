#ifndef NUGGET_MACFD_H
#define NUGGET_MACFD_H

#include <errno.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define MACFD_STATUS	_IOR(2, 0x60, int)
#define MACFD_FORMAT_TRACK _IOW(2, 0x66, int)
#define MACFD_HD_SIZE	1474560
#define MACFD_DD_SIZE	819200
#define MACFD_SS_SIZE	409600
#define MACFD_HD_TRACK	(18 * 512)

/* Leave the file positioned at the default start of a copy. */
static inline off_t macfd_size(int fd)
{
	off_t size = lseek(fd, 0, SEEK_END);

	if (size >= 0 && lseek(fd, 0, SEEK_SET) < 0)
		return -1;
	return size;
}

/* Copying a complete HD track writes the format too. A part that ends
 * mid-track needs the unwritten sectors to exist for read/modify/write.
 */
static inline int macfd_copy_edge(int fd, off_t size, off_t end)
{
	char sector[512];

	if (size != MACFD_HD_SIZE || end % MACFD_HD_TRACK == 0)
		return 0;
	if (lseek(fd, end, SEEK_SET) != end)
		return -1;
	if (read(fd, sector, sizeof(sector)) == sizeof(sector))
		return 0;
	return ioctl(fd, MACFD_FORMAT_TRACK, end / MACFD_HD_TRACK);
}

#endif
