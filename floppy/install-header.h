#ifndef NUGGET_INSTALL_HEADER_H
#define NUGGET_INSTALL_HEADER_H

#include <string.h>
#include <unistd.h>

#define NUGGET_BOOT_MAGIC "MacPlusLinuxBoot"
#define NUGGET_DISK2_MAGIC "MacPlusLinuxDsk2"
#define NUGGET_DISK2_LOCATOR "NuggetD2"

/* Boot block code stores the disk 1 payload offset at 0x8c. New disk 2
 * images have a locator in their unused first block. Old sets used 0xa00.
 */
static inline int nugget_header(int fd, const unsigned char first[512],
			       unsigned char header[40], long size)
{
	const unsigned char *p = NULL;
	unsigned long offset = 0xa00;

	if (first[0] == 'L' && first[1] == 'K')
		p = first + 0x8c;
	else if (!memcmp(first, NUGGET_DISK2_LOCATOR, 8))
		p = first + 8;
	if (p)
		offset = (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 |
			 (unsigned long)p[2] << 8 | p[3];
	if (size < 1536 || offset < 1024 || offset % 512 ||
	    offset > (unsigned long)size - 512)
		return -1;
	if (lseek(fd, offset, SEEK_SET) != (off_t)offset ||
	    read(fd, header, 40) != 40)
		return -1;
	return 0;
}

#endif
