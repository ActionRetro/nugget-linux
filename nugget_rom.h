#ifndef NUGGET_ROM_H
#define NUGGET_ROM_H

#define NUGGET_ROM_BASE ((const unsigned char *)0x400000)

enum nugget_rom_model {
	NUGGET_ROM_UNKNOWN,
	NUGGET_ROM_PLUS,
	NUGGET_ROM_CLASSIC,
};

static inline enum nugget_rom_model nugget_rom_model(const volatile unsigned char *rom)
{
	unsigned long checksum = (unsigned long)rom[0] << 24 |
				 (unsigned long)rom[1] << 16 |
				 (unsigned long)rom[2] << 8 | rom[3];

	switch (checksum) {
	case 0x4d1eeee1:	/* Plus and 512Ke ROM revisions 1–3 */
	case 0x4d1eeae1:
	case 0x4d1f8172:
		return NUGGET_ROM_PLUS;
	case 0xa49f9914:	/* Original Classic, 341-0813 */
		return NUGGET_ROM_CLASSIC;
	default:
		return NUGGET_ROM_UNKNOWN;
	}
}

static inline unsigned long nugget_rom_size(void)
{
	switch (nugget_rom_model(NUGGET_ROM_BASE)) {
	case NUGGET_ROM_PLUS:
		return 0x20000;
	case NUGGET_ROM_CLASSIC:
		return 0x80000;
	default:
		return 0;
	}
}

#endif
