#ifndef NUGGET_ROM_H
#define NUGGET_ROM_H

#define NUGGET_ROM_BASE ((const unsigned char *)0x400000)

static inline int nugget_rom_is_classic(void)
{
	const unsigned char *version = NUGGET_ROM_BASE + 8;

	return version[0] == 0x02 && version[1] == 0x76;
}

static inline unsigned long nugget_rom_size(void)
{
	return nugget_rom_is_classic() ? 0x80000 : 0x20000;
}

#endif
