/*
 * gbapu.c: the Game Boy's sound (the DMG's APU) for GB Emu on the SE/30 --
 * included by gbcore.c (GB_APU). Its four channels -- two square waves (the
 * first with a sweep), the wave table, the noise -- with their length
 * counters, envelopes and the frame sequencer (512 Hz), mixed to one
 * channel (NR51's either side, NR50's louder side) as 8-bit samples for
 * /dev/pcm: the front end takes each frame's (gb_apu_take).
 *
 * Made as it's needed: each write to a sound register first makes the
 * samples up to its clock (the machine's cyc), then changes what plays; the
 * frame's end makes the rest. Samples at half /dev/pcm's rate (11,128 a
 * second: a third of the 68030's time at the full rate), each given twice.
 *
 * Copyright (C) 2026 the Nugget Linux port. GPL-2.0-or-later.
 */

#define APU_RATE	(NUG_APU_PCM_RATE / 2)
/* (the machine's clocks a sample, 16.16) */
#define APU_CPS		((uint32_t)(((uint64_t)GB_CLOCK << 16) / APU_RATE))
#define APU_BUF		2048
#define FS_CLOCKS	8192		/* (the frame sequencer: 512 a second) */

struct apu_sq {				/* channels 1 and 2 */
	uint8_t on, dac, len_en, duty, vol, env_vol, env_add, env_per, env_t;
	int len;
	int freq;
	uint32_t ph, inc;
	uint16_t lev_key;		/* (lev's duty and volume, 0xffff: none yet) */
	int16_t lev[8];			/* (its level at each of its 8 steps) */
};

struct apu {
	struct apu_sq sq[2];
	/* channel 1's sweep */
	uint8_t sw_per, sw_neg, sw_shift, sw_t, sw_on;
	int sw_shadow;
	/* channel 3, the wave */
	uint8_t w_on, w_dac, w_len_en, w_shift;
	int w_len, w_freq;
	uint32_t w_ph, w_inc;
	uint8_t wave[32];
	uint8_t w_dirty;		/* (w_lev to be made again: the table or shift changed) */
	int16_t w_lev[32];
	/* channel 4, the noise */
	uint8_t n_on, n_dac, n_len_en, n_vol, n_env_vol, n_env_add, n_env_per, n_env_t, n_short;
	int n_len;
	uint32_t n_pos, n_step;		/* (16.16, in the LFSR's sequence) */
	/* all of it */
	uint8_t power, nr50, nr51;
	int32_t t;			/* (the clock made to, as the frame's cyc) */
	int32_t fs_next;		/* (the frame sequencer's next step) */
	int fs_step;
	uint32_t acc;			/* (clocks toward the next sample, 16.16) */
	int n;
	uint8_t buf[APU_BUF];
};

/* the noise's LFSR sequences, as bits: 15-bit (32767) and 7-bit (127) */
static uint8_t lfsr15[32767 / 8 + 1], lfsr7[16];

static void lfsr_make(void)
{
	unsigned r = 0x7fff, i;

	for (i = 0; i < 32767; i++) {
		unsigned b = (r ^ (r >> 1)) & 1;

		if (!(r & 1))
			lfsr15[i >> 3] |= 1 << (i & 7);
		r = (r >> 1) | (b << 14);
	}
	r = 0x7f;
	for (i = 0; i < 127; i++) {
		unsigned b = (r ^ (r >> 1)) & 1;

		if (!(r & 1))
			lfsr7[i >> 3] |= 1 << (i & 7);
		r = (r >> 1) | (b << 6);
	}
}

static const uint8_t duties[4] = { 0x01, 0x81, 0x87, 0x7e };	/* (8 steps each, bit 7 first) */

/* a square's step a sample, for its frequency: 0, too high to hear (a
 * game's 2047, its silence) */
static uint32_t sq_inc(int f)
{
	uint64_t i;

	if (2048 - f < 12)
		return 0;
	i = ((uint64_t)APU_CPS << 16) / ((uint64_t)(2048 - f) * 32);	/* (2^32 a wave) */
	return (uint32_t)i;
}

static uint32_t wave_inc(int f)
{
	if (2048 - f < 6)
		return 0;
	return (uint32_t)(((uint64_t)APU_CPS << 16) / ((uint64_t)(2048 - f) * 64));
}

static void noise_set(struct apu *a, uint8_t v)
{
	int s = v >> 4, r = v & 7;
	uint32_t div = r ? 16 * r : 8;

	a->n_short = (v >> 3) & 1;
	if (s >= 14)
		a->n_step = 0;		/* (no clocks: it stays as it is) */
	else
		a->n_step = (uint32_t)(((uint64_t)GB_CLOCK << 16) / ((uint64_t)(div << s) * APU_RATE));
}

static void apu_status(gb_t *g)
{
	struct apu *a = g->apu;

	g->io[0x26] = (a->power ? 0x80 : 0) | 0x70 | (a->sq[0].on ? 1 : 0) | (a->sq[1].on ? 2 : 0) |
		      (a->w_on ? 4 : 0) | (a->n_on ? 8 : 0);
}

/*
 * n samples (each given twice), mixed: a channel at a time, each its own
 * loop -- its phase and step in registers, its level a table's (its 8
 * steps, the wave's 32) by the phase's top bits (the 68030's shifter: one
 * instruction) -- summed into mix[], then each sum out as both bytes at
 * once through a table of the volume's (the old way, a sample at a time
 * through all four channels' fields, was a third of the 68030's time).
 * The same samples as that, exactly.
 */
static int16_t apu_mix[APU_BUF / 2];

long gb_apu_calls, gb_apu_made;		/* (a test's: spans made, samples in them) */

static void apu_samples(struct apu *a, int n)
{
	int16_t *m = apu_mix;
	uint8_t pan = a->nr51 | a->nr51 >> 4;
	int i, k, used = 0, mv;
	uint16_t *o;

	if (n > (APU_BUF - 1 - a->n) / 2)
		n = (APU_BUF - 1 - a->n) / 2;
	if (n <= 0)
		return;
	gb_apu_calls++, gb_apu_made += n;
	for (k = 0; k < 2; k++) {
		struct apu_sq *q = &a->sq[k];
		const int16_t *lev = q->lev;
		uint32_t ph = q->ph, inc = q->inc;
		int j;

		if (!q->on || !(pan & (1 << k)) || !inc)
			continue;
		if (q->lev_key != (q->duty << 8 | q->vol)) {	/* (made again only if changed) */
			q->lev_key = q->duty << 8 | q->vol;
			for (j = 0; j < 8; j++)
				q->lev[j] = (duties[q->duty] << j) & 0x80 ? q->vol : -q->vol;
		}
		if (used)
			for (i = 0; i < n; i++)
				ph += inc, m[i] += lev[ph >> 29];
		else
			for (i = 0; i < n; i++)
				ph += inc, m[i] = lev[ph >> 29];
		q->ph = ph;
		used = 1;
	}
	if (a->w_on && (pan & 4) && a->w_inc) {
		const int16_t *lev = a->w_lev;
		uint32_t ph = a->w_ph, inc = a->w_inc;

		if (a->w_dirty) {
			a->w_dirty = 0;
			for (k = 0; k < 32; k++)
				a->w_lev[k] = ((a->wave[k] >> a->w_shift) << 1) - (15 >> a->w_shift);
		}
		if (used)
			for (i = 0; i < n; i++)
				ph += inc, m[i] += lev[ph >> 27];
		else
			for (i = 0; i < n; i++)
				ph += inc, m[i] = lev[ph >> 27];
		a->w_ph = ph;
		used = 1;
	}
	if (a->n_on && (pan & 8)) {
		const uint8_t *bits = a->n_short ? lfsr7 : lfsr15;
		uint32_t pos = a->n_pos, step = a->n_step, wrap = (a->n_short ? 127u : 32767u) << 16;
		int v = a->n_vol;

		if (!used)
			memset(m, 0, n * sizeof *m);
		for (i = 0; i < n; i++) {
			unsigned b;

			pos += step;
			if (pos >= wrap)	/* (% : the 15-bit's place past the 7-bit's
						 * end, switched mid-note) */
				pos %= wrap;
			b = pos >> 16;
			m[i] += bits[b >> 3] & (1 << (b & 7)) ? v : -v;
		}
		a->n_pos = pos;
		used = 1;
	}
	/* (out: s * (NR50's louder side + 1) / 4 -- four channels' +-15 at most:
	 * +-120, never past a byte -- as two bytes) */
	mv = ((a->nr50 >> 4) & 7) > (a->nr50 & 7) ? (a->nr50 >> 4) & 7 : a->nr50 & 7;
	o = (uint16_t *)(a->buf + a->n);	/* (a->n even: a word's place) */
	if (!used) {
		for (i = 0; i < n; i++)
			o[i] = 0x8080;
	} else {
		static uint16_t tab[121];
		static int tab_mv = -1;

		if (tab_mv != mv) {
			for (k = -60; k <= 60; k++) {
				uint8_t b = 0x80 + k * (mv + 1) / 4;

				tab[k + 60] = b << 8 | b;
			}
			tab_mv = mv;
		}
		for (i = 0; i < n; i++)
			o[i] = tab[m[i] + 60];
	}
	a->n += 2 * n;
}

/* (the sweep's next frequency: over 2047, the channel off) */
static int sweep_calc(struct apu *a)
{
	int d = a->sw_shadow >> a->sw_shift, f = a->sw_neg ? a->sw_shadow - d : a->sw_shadow + d;

	if (f > 2047)
		a->sq[0].on = 0;
	return f;
}

static void fs_tick(struct apu *a)
{
	int s = a->fs_step, k;

	a->fs_step = (s + 1) & 7;
	if (!(s & 1)) {			/* (0, 2, 4, 6: the lengths) */
		for (k = 0; k < 2; k++)
			if (a->sq[k].len_en && a->sq[k].len && !--a->sq[k].len)
				a->sq[k].on = 0;
		if (a->w_len_en && a->w_len && !--a->w_len)
			a->w_on = 0;
		if (a->n_len_en && a->n_len && !--a->n_len)
			a->n_on = 0;
	}
	if (s == 2 || s == 6) {		/* (the sweep) */
		if (a->sw_t && !--a->sw_t) {
			a->sw_t = a->sw_per ? a->sw_per : 8;
			if (a->sw_on && a->sw_per) {
				int f = sweep_calc(a);

				if (f <= 2047 && a->sw_shift) {
					a->sw_shadow = a->sq[0].freq = f;
					a->sq[0].inc = sq_inc(f);
					sweep_calc(a);
				}
			}
		}
	}
	if (s == 7) {			/* (the envelopes) */
		for (k = 0; k < 2; k++) {
			struct apu_sq *q = &a->sq[k];

			if (q->env_per && q->env_t && !--q->env_t) {
				q->env_t = q->env_per;
				if (q->env_add && q->vol < 15)
					q->vol++;
				else if (!q->env_add && q->vol > 0)
					q->vol--;
			}
		}
		if (a->n_env_per && a->n_env_t && !--a->n_env_t) {
			a->n_env_t = a->n_env_per;
			if (a->n_env_add && a->n_vol < 15)
				a->n_vol++;
			else if (!a->n_env_add && a->n_vol > 0)
				a->n_vol--;
		}
	}
}

/* the samples made up to the clock to */
static void apu_run(gb_t *g, int32_t to)
{
	struct apu *a = g->apu;

	while (a->t < to) {
		int32_t e = to < a->fs_next ? to : a->fs_next;

		if (a->power) {
			uint32_t n;

			a->acc += (uint32_t)(e - a->t) << 16;
			n = a->acc / APU_CPS;		/* (the samples in it: one divide) */
			a->acc -= n * APU_CPS;
			apu_samples(a, n);
		} else {		/* (off: silence, the time kept) */
			a->acc += (uint32_t)(e - a->t) << 16;
			while (a->acc >= APU_CPS && a->n < APU_BUF - 1) {
				a->acc -= APU_CPS;
				a->buf[a->n++] = 0x80;
				a->buf[a->n++] = 0x80;
			}
			a->acc %= APU_CPS;
		}
		a->t = e;
		if (e == a->fs_next) {
			if (a->power)
				fs_tick(a);
			a->fs_next += FS_CLOCKS;
		}
	}
}

static void env_load(uint8_t v, uint8_t *vol, uint8_t *add, uint8_t *per, uint8_t *dac)
{
	*vol = v >> 4;
	*add = (v >> 3) & 1;
	*per = v & 7;
	*dac = (v & 0xf8) != 0;
}

static void apu_write(gb_t *g, uint16_t addr, uint8_t v)
{
	struct apu *a = g->apu;
	int r = addr & 0xff, k;

	apu_run(g, g->cyc);
	if (r >= 0x30) {		/* (the wave table) */
		g->io[r] = v;
		a->wave[(r - 0x30) * 2] = v >> 4;
		a->wave[(r - 0x30) * 2 + 1] = v & 15;
		a->w_dirty = 1;
		return;
	}
	if (r == 0x26) {
		if (!(v & 0x80) && a->power) {	/* (off: every register cleared) */
			uint8_t w[32];

			memcpy(w, a->wave, 32);
			memset(a, 0, offsetof(struct apu, t));
			memcpy(a->wave, w, 32);
			a->w_dirty = 1;
			a->sq[0].lev_key = a->sq[1].lev_key = 0xffff;
			memset(g->io + 0x10, 0, 0x16);
		} else if ((v & 0x80) && !a->power) {
			a->power = 1;
			a->fs_step = 0;
		}
		apu_status(g);
		return;
	}
	if (!a->power)			/* (off: not written) */
		return;
	g->io[r] = v;
	switch (r) {
	case 0x10:
		a->sw_per = (v >> 4) & 7;
		a->sw_neg = (v >> 3) & 1;
		a->sw_shift = v & 7;
		break;
	case 0x11: case 0x16:
		k = r == 0x16;
		a->sq[k].duty = v >> 6;
		a->sq[k].len = 64 - (v & 63);
		break;
	case 0x12: case 0x17:
		k = r == 0x17;
		env_load(v, &a->sq[k].env_vol, &a->sq[k].env_add, &a->sq[k].env_per, &a->sq[k].dac);
		if (!a->sq[k].dac)
			a->sq[k].on = 0;
		break;
	case 0x13: case 0x18:
		k = r == 0x18;
		a->sq[k].freq = (a->sq[k].freq & 0x700) | v;
		a->sq[k].inc = sq_inc(a->sq[k].freq);
		break;
	case 0x14: case 0x19: {
		struct apu_sq *q = &a->sq[k = r == 0x19];

		q->freq = (q->freq & 0xff) | (v & 7) << 8;
		q->inc = sq_inc(q->freq);
		q->len_en = (v >> 6) & 1;
		if (v & 0x80) {		/* (triggered) */
			q->on = q->dac;
			if (!q->len)
				q->len = 64;
			q->vol = q->env_vol;
			q->env_t = q->env_per;
			if (!k) {
				a->sw_shadow = q->freq;
				a->sw_t = a->sw_per ? a->sw_per : 8;
				a->sw_on = a->sw_per || a->sw_shift;
				if (a->sw_shift)
					sweep_calc(a);
			}
		}
		break;
	}
	case 0x1a:
		a->w_dac = v >> 7;
		if (!a->w_dac)
			a->w_on = 0;
		break;
	case 0x1b:
		a->w_len = 256 - v;
		break;
	case 0x1c: {
		static const uint8_t sh[4] = { 4, 0, 1, 2 };

		a->w_shift = sh[(v >> 5) & 3];
		a->w_dirty = 1;
		break;
	}
	case 0x1d:
		a->w_freq = (a->w_freq & 0x700) | v;
		a->w_inc = wave_inc(a->w_freq);
		break;
	case 0x1e:
		a->w_freq = (a->w_freq & 0xff) | (v & 7) << 8;
		a->w_inc = wave_inc(a->w_freq);
		a->w_len_en = (v >> 6) & 1;
		if (v & 0x80) {
			a->w_on = a->w_dac;
			if (!a->w_len)
				a->w_len = 256;
			a->w_ph = 0;
		}
		break;
	case 0x20:
		a->n_len = 64 - (v & 63);
		break;
	case 0x21:
		env_load(v, &a->n_env_vol, &a->n_env_add, &a->n_env_per, &a->n_dac);
		if (!a->n_dac)
			a->n_on = 0;
		break;
	case 0x22:
		noise_set(a, v);
		break;
	case 0x23:
		a->n_len_en = (v >> 6) & 1;
		if (v & 0x80) {
			a->n_on = a->n_dac;
			if (!a->n_len)
				a->n_len = 64;
			a->n_vol = a->n_env_vol;
			a->n_env_t = a->n_env_per;
			a->n_pos = 0;
		}
		break;
	case 0x24:
		a->nr50 = v;
		break;
	case 0x25:
		a->nr51 = v;
		break;
	}
	apu_status(g);
}

/* the sound on (with the machine as it is) or off */
void gb_apu_on(gb_t *g, int on)
{
	if (!on) {
		free(g->apu);
		g->apu = NULL;
		g->japu = 0;
		return;
	}
	if (g->apu)
		return;
	if (!lfsr15[0] && !lfsr15[1])
		lfsr_make();
	if (!(g->apu = calloc(1, sizeof(struct apu))))
		return;
	{
		struct apu *a = g->apu;
		int r;

		a->w_dirty = 1;
		a->sq[0].lev_key = a->sq[1].lev_key = 0xffff;
		a->t = g->cyc;
		a->fs_next = g->cyc + FS_CLOCKS;
		/* (what the registers say already: as written) */
		a->power = 1;
		for (r = 0x30; r < 0x40; r++)
			apu_write(g, 0xff00 + r, g->io[r]);
		a->power = (g->io[0x26] & 0x80) != 0;
		if (a->power)
			for (r = 0x10; r < 0x26; r++)
				if (r != 0x14 && r != 0x19 && r != 0x1e && r != 0x23)
					apu_write(g, 0xff00 + r, g->io[r]);
		apu_status(g);
	}
	g->japu = 1;
}

/* the clocks moved back by d (the frame's end; the screen turned on) */
static void apu_shift(gb_t *g, int32_t d)
{
	struct apu *a = g->apu;

	apu_run(g, g->cyc);
	a->t -= d;
	a->fs_next -= d;
}

/* the samples made so far (n of them), taken */
int gb_apu_take(gb_t *g, uint8_t *out, int max)
{
	struct apu *a = g->apu;
	int n;

	if (!a)
		return 0;
	n = a->n < max ? a->n : max;
	memcpy(out, a->buf, n);
	a->n = 0;
	return n;
}
