/*
 * DOOM on the 68030 Macs: its music -- the MUS lumps (D_E1M1 and the rest:
 * MIDI's events, made smaller) played by a little synthesizer of our own,
 * not the sound cards' FM chip, which would cost the 68030 far more than
 * it has: each note a plain wave (square, a narrow pulse, triangle, saw,
 * by its instrument's family) with a decay or a held level; the drums
 * bursts of noise, the kick and the toms a falling triangle. Eight voices
 * at once, at a quarter of the sound chip's rate (5,564 a second: the
 * output's 8 bits, mono). doomnug.c's mixer asks for it a stretch at a
 * time (nmus_render), into a ring it reads again as it mixes its effects.
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "nugmus.h"

unsigned mus_wave(short *o, int count, const short *tab, unsigned p, unsigned sf, int si,
		  int mask);

#define RQ	5564.25			/* (the rate: the chip's 22,257 / 4) */
#define TICKS	140			/* (MUS's ticks a second) */
#define NV	8			/* (voices) */
#define BLOCK	128			/* (the envelopes and levels each 128: ~23 ms --
					 * each 32, their sums were half the music's time) */
#define LEVELS	32

/* the waves: 256 a cycle (the phase's top 8 bits), at each of 32 levels --
 * a voice's samples looked up, not multiplied (the noise its own, 4,096
 * long: the phase's top 12 bits) */
enum { W_SQUARE, W_PULSE, W_TRI, W_SAW, W_NOISE, NW };
static short wave[NW - 1][LEVELS][256];
static short noise[LEVELS][4096];

static uint32_t note_step[128];	/* (a note's phase step: 2^32 a cycle) */
static uint32_t bend[256];		/* (16.16: MUS's 0..255, 128 none, +-2 semitones) */

struct voice {
	int on, chan, note, drum;	/* (drum: its kind, 0 none) */
	int vel, wave, released;
	uint32_t ph, st, st0;		/* (phase, step, step before the bend: 2^32 a cycle) */
	long env;			/* (16.16, 0..1) */
	long decay, rel;		/* (16.16 a block: how much it keeps) */
	long hold;			/* (16.16: the level it decays to, 0 none) */
	long drop;			/* (16.16 a block: the pitch's, the kick's) */
	unsigned age;
	const short *tab;		/* (its wave at its level now) */
	int noisy;
};
static struct voice v[NV];

struct chan {
	int inst, vol, vel, bend;
};
static struct chan ch[16];

static const unsigned char *song, *score, *pos, *end;
static int looping, playing, paused, volume = 100;
static long long wait_q;		/* (16.16: quarter-rate samples to the next event) */
static long q_per_tick;			/* (16.16) */
static unsigned age;

static int made;

static void make(void)
{
	int l, i, n;
	uint32_t r = 12345;

	for (l = 0; l < LEVELS; l++) {
		int a = l * 128;	/* (a voice at most +-3,968: the effects' scale, >> 7 out) */

		for (i = 0; i < 256; i++) {
			wave[W_SQUARE][l][i] = i < 128 ? a : -a;
			wave[W_PULSE][l][i] = i < 64 ? a : -a / 3;
			wave[W_TRI][l][i] = (i < 128 ? i * 2 - 128 : 383 - i * 2) * a / 128;
			wave[W_SAW][l][i] = (i - 128) * a / 128;
		}
	}
	for (i = 0; i < 4096; i++) {
		int s;

		r = r * 1103515245 + 12345;
		s = (int)((r >> 16) & 255) - 128;
		for (l = 0; l < LEVELS; l++)
			noise[l][i] = s * l * 128 / 128;
	}
	for (n = 0; n < 128; n++) {
		double f = 440.0 * pow(2.0, (n - 69) / 12.0);

		while (f > RQ / 2.2)	/* (past what this rate can play: an octave down) */
			f /= 2;
		note_step[n] = (uint32_t)(f / RQ * 4294967296.0);
	}
	for (i = 0; i < 256; i++)
		bend[i] = (uint32_t)(65536.0 * pow(2.0, (i - 128) / 128.0 * 2.0 / 12.0));
	q_per_tick = (long)(RQ / TICKS * 65536.0);
	made = 1;
}

/* (16.16 a block: what's kept of the level, for a fall to a tenth in ms) */
static long keep_for(int ms)
{
	double blocks = ms / (1000.0 * BLOCK / RQ);

	return blocks < 1 ? 0 : (long)(65536.0 * pow(0.1, 1.0 / blocks));
}

/* an instrument (MIDI's program): its wave, how it falls, what it holds */
static void inst_of(int p, int *w, long *decay, long *hold)
{
	static long k100, k300, k800, k2000;

	if (!k100)
		k100 = keep_for(100), k300 = keep_for(300), k800 = keep_for(800), k2000 = keep_for(2000);
	*hold = 0;
	if (p < 8)		/* (pianos) */
		*w = W_TRI, *decay = k800;
	else if (p < 16)	/* (bells, mallets) */
		*w = W_TRI, *decay = k300;
	else if (p < 24)	/* (organs) */
		*w = W_SQUARE, *decay = 65536, *hold = 65536;
	else if (p < 32)	/* (guitars: the distorted ones square) */
		*w = p == 29 || p == 30 ? W_SQUARE : W_PULSE, *decay = k2000, *hold = 26000;
	else if (p < 40)	/* (basses) */
		*w = W_TRI, *decay = k800, *hold = 40000;
	else if (p < 56)	/* (strings, choirs) */
		*w = W_SAW, *decay = k2000, *hold = 45000;
	else if (p < 64)	/* (brass) */
		*w = W_SAW, *decay = k800, *hold = 40000;
	else if (p < 80)	/* (reeds, pipes) */
		*w = W_PULSE, *decay = k800, *hold = 40000;
	else if (p < 88)	/* (synth leads) */
		*w = W_SQUARE, *decay = k800, *hold = 40000;
	else if (p < 96)	/* (pads) */
		*w = W_SAW, *decay = k2000, *hold = 45000;
	else
		*w = W_TRI, *decay = k300;
	(void)k100;
}

static struct voice *voice_new(void)
{
	struct voice *best = &v[0];
	int i;

	for (i = 0; i < NV; i++) {
		struct voice *x = &v[i];

		if (!x->on)
			return x;
		/* (else the oldest let go, else the oldest) */
		if ((x->released && !best->released) ||
		    (x->released == best->released && (int)(age - x->age) > (int)(age - best->age)))
			best = x;
	}
	return best;
}

static void note_on(int c, int note, int vel)
{
	struct voice *x = voice_new();

	memset(x, 0, sizeof(*x));
	x->on = 1;
	x->chan = c;
	x->note = note;
	x->vel = vel;
	x->age = age++;
	x->env = 65536;
	x->rel = keep_for(60);
	if (c == 15) {			/* (the drums: General MIDI's keys) */
		x->drum = note;
		x->noisy = 1;
		x->decay = keep_for(120);
		x->st = 0x40000000;
		switch (note) {
		case 35: case 36:	/* (the kick: a triangle, falling -- from E3: lower,
					 * the speaker only buzzed) */
			x->noisy = 0, x->wave = W_TRI, x->st = note_step[52];
			x->decay = keep_for(140), x->drop = 62000;
			break;
		case 41: case 43: case 45: case 47: case 48: case 50:	/* (toms) */
			x->noisy = 0, x->wave = W_TRI, x->st = note_step[note + 14];
			x->decay = keep_for(200), x->drop = 64500;
			break;
		case 42: case 44:	/* (the closed hi-hat) */
			x->decay = keep_for(40), x->st = 0xc0000000;
			break;
		case 46:		/* (open) */
			x->decay = keep_for(220), x->st = 0xc0000000;
			break;
		case 49: case 52: case 55: case 57:	/* (crashes) */
			x->decay = keep_for(700), x->st = 0xa0000000;
			break;
		case 51: case 53: case 59:		/* (rides) */
			x->decay = keep_for(350), x->st = 0xb0000000;
			break;
		case 38: case 40:	/* (snares) */
			x->decay = keep_for(160), x->st = 0x50000000;
			break;
		}
		x->rel = x->decay;	/* (a drum's let go plays out) */
		x->st0 = x->st;
		return;
	}
	inst_of(ch[c].inst, &x->wave, &x->decay, &x->hold);
	/* (up where the SE/30's little speaker plays them: under 150 Hz or so
	 * it gives only a low square's harmonics, a buzz -- E1M1's guitars on
	 * E2, its bass on E1. The basses two octaves up, the rest not under
	 * C3) */
	if (ch[c].inst >= 32 && ch[c].inst < 40)
		note += 24;
	while (note < 48)
		note += 12;
	x->st0 = note_step[note > 127 ? 127 : note];
	x->st = (uint32_t)(((unsigned long long)x->st0 * bend[ch[c].bend]) >> 16);
}

static void note_off(int c, int note)
{
	int i;

	for (i = 0; i < NV; i++)
		if (v[i].on && v[i].chan == c && v[i].note == note && !v[i].released) {
			v[i].released = 1;
			if (c != 15)
				v[i].decay = v[i].rel, v[i].hold = 0;
		}
}

static void all_off(void)
{
	memset(v, 0, sizeof(v));
}

static void reset_chans(void)
{
	int c;

	for (c = 0; c < 16; c++)
		ch[c].inst = 0, ch[c].vol = 100, ch[c].vel = 127, ch[c].bend = 128;
}

/* the events up to the next wait */
static void events(void)
{
	while (pos && pos < end) {
		int d = *pos++, type = (d >> 4) & 7, c = d & 15, a, b, i;

		switch (type) {
		case 0:			/* (a key let go) */
			note_off(c, *pos++ & 127);
			break;
		case 1:			/* (pressed; its velocity, if it's given) */
			a = *pos++;
			if (a & 128)
				ch[c].vel = *pos++ & 127;
			if (ch[c].vel)
				note_on(c, a & 127, ch[c].vel);
			break;
		case 2:			/* (the pitch wheel) */
			ch[c].bend = *pos++;
			for (i = 0; i < NV; i++)
				if (v[i].on && v[i].chan == c && c != 15)
					v[i].st = (uint32_t)(((unsigned long long)v[i].st0 *
								   bend[ch[c].bend]) >> 16);
			break;
		case 3:			/* (a system event: 10, 11 all off) */
			a = *pos++;
			if (a == 10 || a == 11)
				for (i = 0; i < NV; i++)
					if (v[i].chan == c)
						v[i].on = 0;
			break;
		case 4:			/* (a controller: 0 the instrument, 3 the volume) */
			a = *pos++;
			b = *pos++;
			if (a == 0)
				ch[c].inst = b & 127;
			else if (a == 3)
				ch[c].vol = b > 127 ? 127 : b;
			break;
		case 5:			/* (a measure's end) */
			break;
		case 6:			/* (the score's end: again, or done) */
			if (looping) {
				pos = score;
				continue;
			}
			pos = NULL;
			playing = 0;
			return;
		default:
			break;
		}
		if (d & 128) {		/* (the last before a wait: how long, in ticks) */
			long t = 0;

			do {
				b = *pos++;
				t = t * 128 + (b & 127);
			} while ((b & 128) && pos < end);
			wait_q += (long long)t * q_per_tick;
			if (wait_q > 0)
				return;
		}
	}
	pos = NULL;			/* (ran off its end) */
	playing = 0;
}

/* a voice's level now, its wave at that level */
static void level_of(struct voice *x)
{
	long a = (long)x->vel * ch[x->chan].vol >> 7;	/* (0..127) */
	int l;

	a = a * volume >> 7;
	a = a * (x->env >> 4) >> 12;
	l = (int)(a >> 2);
	if (l >= LEVELS)
		l = LEVELS - 1;
	x->tab = x->noisy ? noise[l] : wave[x->wave][l];
	if (!l && (x->released || !x->hold) && x->env < 2000)
		x->on = 0;		/* (played out) */
}

/* n samples (quarter-rate) of the music into o: added */
static void render_block(short *o, int n)
{
	int i, k;

	for (k = 0; k < NV; k++) {
		struct voice *x = &v[k];
		const short *t;
		uint32_t ph, st;

		if (!x->on)
			continue;
		level_of(x);
		if (!x->on)
			continue;
		t = x->tab;
		ph = x->ph;
		st = x->st;
#ifdef SE30	/* (mixasm.S's: the phase swapped, 16 bits of its fraction) */
		{
			int sh = x->noisy ? 20 : 24;
			uint32_t mask = x->noisy ? 4095 : 255, p;

			p = (((ph >> (sh - 16)) & 0xffff) << 16) | (ph >> sh);
			p = mus_wave(o, n, t, p, ((st >> (sh - 16)) & 0xffff) << 16, st >> sh, mask);
			ph = ((p & mask) << sh) | ((p >> 16) << (sh - 16)) | (ph & ((1u << (sh - 16)) - 1));
		}
		(void)i;
#else
		if (x->noisy)
			for (i = 0; i < n; i++, ph += st)
				o[i] += t[ph >> 20];
		else
			for (i = 0; i < n; i++, ph += st)
				o[i] += t[ph >> 24];
#endif
		x->ph = ph;
		/* (its envelope: a block's fall, to what it holds) */
		if (x->env > x->hold) {
			x->env = (long)(((long long)x->env * x->decay) >> 16);
			if (x->env < x->hold)
				x->env = x->hold;
		}
		if (x->drop)
			x->st = (uint32_t)(((unsigned long long)x->st * x->drop) >> 16);
	}
}

void nmus_render(short *o, int n)
{
	memset(o, 0, n * sizeof(*o));
	if (!playing || paused || !volume)
		return;
	while (n > 0) {
		int k = n < BLOCK ? n : BLOCK;

		/* (the events due by this block's start -- a score with no
		 * waits, looping, not for ever) */
		int guard = 0;

		while (playing && wait_q <= 0 && guard++ < 64)
			events();
		if (wait_q <= 0)
			wait_q = 1 << 16;
		render_block(o, k);
		wait_q -= (long long)k << 16;
		o += k;
		n -= k;
	}
}

int nmus_play(const void *data, int len, int loop)
{
	const unsigned char *d = data;
	int start, slen;

	if (!made)
		make();
	nmus_stop();
	if (len < 16 || memcmp(d, "MUS\x1a", 4))
		return -1;
	slen = d[4] | d[5] << 8;
	start = d[6] | d[7] << 8;
	if (start >= len)
		return -1;
	song = d;
	score = d + start;
	end = start + slen <= len ? score + slen : d + len;
	pos = score;
	looping = loop;
	wait_q = 0;
	reset_chans();
	all_off();
	playing = 1;
	paused = 0;
	return 0;
}

void nmus_stop(void)
{
	playing = 0;
	pos = NULL;
	all_off();
}

void nmus_pause(int p)
{
	paused = p;
}

void nmus_volume(int vol)
{
	volume = vol < 0 ? 0 : vol > 127 ? 127 : vol;
}

int nmus_playing(void)
{
	return playing;
}

int nmus_audible(void)
{
	return playing && !paused && volume;
}
