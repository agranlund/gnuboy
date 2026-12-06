#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <SDL/SDL.h>
#include "rc.h"
#include "pcm.h"
#include "sys.h"
#include "cpu.h"
#include "sound.h"

#define RINGBUF_SIZE    2048
#define STAGING_SIZE    64

#define RINGBUF_MASK   ((RINGBUF_SIZE / 4) - 1)

static uint32_t ring[RINGBUF_SIZE / 4];
static uint32_t staging[STAGING_SIZE / 4];
static volatile uint16_t rd;
static volatile uint16_t wr;
static int target;
static int paused;

static inline int ring_bytes(void)
{
	return (int)(uint16_t)(wr - rd) << 2;
}

static void audio_callback(void *blah, byte *stream, int len)
{
	uint32_t *dst = (uint32_t *)stream;
	uint16_t r = rd;
	uint16_t avail = wr - r;
	uint16_t total = len >> 2;
	uint16_t fill = (avail < total) ? avail : total;
	uint16_t i;

	for (i = 0; i < fill; i++) {
		*dst++ = ring[r++ & RINGBUF_MASK];
    }

    for (; i < total; i++) {
		*dst++ = 0;
    }

    rd = r;
}

int pcm_init_sdl()
{
	SDL_AudioSpec as = {0}, ob;
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
		return 0;
    }

	as.freq = 8195;
	as.channels = 1;
	as.format = AUDIO_S8;
	as.samples = 256;
	as.callback = audio_callback;
	as.userdata = 0;
	if (SDL_OpenAudio(&as, &ob) == -1) {
		return 0;
    }

	pcm.hz = ob.freq;
	pcm.stereo = ob.channels - 1;
	pcm.len = STAGING_SIZE;
	pcm.buf = (byte *)staging;
	pcm.pos = 0;
	memset(staging, 0, sizeof staging);

	rd = wr = 0;
	target = ob.samples << 1;
	if (target > (RINGBUF_SIZE / 2)) {
		target = (RINGBUF_SIZE / 2);
    }

	SDL_PauseAudio(0);
	return 1;
}

int pcm_submit_sdl()
{
	uint16_t total = pcm.pos >> 2;

	pcm.pos = 0;
	if (paused) {
		return 1;
    }

	uint16_t w = wr;
	uint16_t avail = (RINGBUF_SIZE / 4) - (w - rd);
    total = (total < avail) ? total : avail;

    uint32_t* src = staging;
    while (total--) {
		ring[w++ & RINGBUF_MASK] = *src++;
    }

	wr = w;
	return 1;
}

void pcm_sync_sdl()
{
	int avail;

	if (paused) {
		pcm.pos = 0;
		return;
	}

	while (ring_bytes() > target) {
		SDL_Delay(0);
    }

	sound_mix();
	avail = ring_bytes();
	if (avail < target) {
		sound_advance(1 + (snd.rate * (target - avail)));
		sound_mix();
	}
}

void pcm_close_sdl()
{
	SDL_CloseAudio();
}

void pcm_pause_sdl(int dopause)
{
	paused = dopause;
	SDL_PauseAudio(paused);
}
