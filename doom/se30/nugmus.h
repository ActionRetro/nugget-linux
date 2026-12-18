/* DOOM on the 68030 Macs: its music (nugmus.c) */
#ifndef NUGMUS_H
#define NUGMUS_H
int nmus_play(const void *mus, int len, int loop);	/* (0, or -1: not MUS) */
void nmus_stop(void);
void nmus_pause(int paused);
void nmus_volume(int vol);				/* (0..127) */
int nmus_playing(void);
int nmus_audible(void);				/* (playing, not paused, its volume not 0) */
/* the next n samples, at a quarter of the chip's rate: written to o */
void nmus_render(short *o, int n);
#endif
