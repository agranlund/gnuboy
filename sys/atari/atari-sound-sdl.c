#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <SDL/SDL.h>
#include "rc.h"
#include "pcm.h"
#include "sys.h"
#include "cpu.h"
#include "sound.h"

#define BUFSZ   2048
#define STAGING 256
#define CHUNK   256

static byte buf[BUFSZ];
static byte staging[STAGING];
static volatile int fill;
static int target;
static int paused;

static void audio_callback(void *blah, byte *stream, int len)
{
	int n = (fill < len) ? fill : len;
	memcpy(stream, buf, n);
	memset(stream + n, 0, len - n);
	fill -= n;
	if (fill)
		memmove(buf, buf + n, fill);
}

int pcm_init_sdl()
{
	SDL_AudioSpec as = {0}, ob;
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0)
		return 0;

	as.freq = 8194;
	as.channels = 1;
	as.format = AUDIO_S8;
	as.samples = CHUNK;
	as.callback = audio_callback;
	as.userdata = 0;
	if (SDL_OpenAudio(&as, &ob) == -1)
		return 0;

	pcm.hz = ob.freq;
	pcm.stereo = ob.channels - 1;
	pcm.len = STAGING;
	pcm.buf = staging;
	pcm.pos = 0;
	memset(staging, 0, sizeof staging);

	fill = 0;
	target = ob.samples << 1;
	if (target > BUFSZ / 2)
		target = BUFSZ / 2;

	SDL_PauseAudio(0);
	return 1;
}

int pcm_submit_sdl()
{
	int n = pcm.pos;
	if (n > STAGING) n = STAGING;
	if (paused) {
		pcm.pos = 0;
		return 1;
	}
	SDL_LockAudio();
	if (fill + n > BUFSZ) {
		int drop = fill + n - BUFSZ;
		memmove(buf, buf + drop, fill - drop);
		fill -= drop;
	}
	memcpy(buf + fill, staging, n);
	fill += n;
	SDL_UnlockAudio();
	pcm.pos = 0;
	return 1;
}

void pcm_sync_sdl()
{
	int avail;

	if (!paused) {
		while (fill > target) {
            SDL_Delay(0);
        }
	}

	sound_mix();
	avail = fill + pcm.pos;
	if (!paused && avail < target) {
		sound_advance(1 + (snd.rate * (target - avail)));
		sound_mix();
	}
	pcm_submit_sdl();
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
