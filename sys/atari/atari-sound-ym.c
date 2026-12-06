#include <stdint.h>
#include <string.h>
#include <SDL/SDL.h>
#include <mint/osbind.h>
#include <mint/cookie.h>
#include <mint/falcon.h>
#include "defs.h"
#include "pcm.h"
#include "sound.h"
#include "hw.h"
#include "regs.h"

/* -----------------------------------------------------------------------------------
 *
 * YM2149
 * Approximate GB sound on YM2149.
 * regs are written once per emulated frame.
 *   pulse 1 -> A, pulse 2 -> B, wave -> C
 *   noise -> mixed onto the quietest channel (noise only if that channel is idle).
 * ---------------------------------------------------------------------------------*/

#define YM_CLOCK        2000000
#define YM_K            (YM_CLOCK >> 7)     /* 15625 */
#define YM_REGS         11                  /* tone, noise, mixer and volume registers */
#define YM_MIXER_OFF    0x3F
#define FRAME_US        16743
#define QUEUE_LEN       4

#define S1 (snd.ch[0])
#define S2 (snd.ch[1])
#define S3 (snd.ch[2])
#define S4 (snd.ch[3])

/* GB linear volume -> YM logarithmic level (~3dB per step) */
static const uint8_t ymvol[16] = { 0, 7, 9, 10, 11, 12, 12, 13, 13, 14, 14, 14, 14, 15, 15, 15 };
static const uint8_t wavevol[4] = { 0, 15, 8, 4 };
static const uint8_t silence[YM_REGS] = { 0,0,0,0,0,0,0, YM_MIXER_OFF, 0,0,0 };

static uint8_t queue[QUEUE_LEN][YM_REGS];
static int queued;
static Uint32 deadline;
static int resync;
static const uint8_t *ym_src;

static long ym_flush(void)
{
    volatile uint8_t *sel = (volatile uint8_t *)0xFFFF8800;
    volatile uint8_t *dat = (volatile uint8_t *)0xFFFF8802;
    uint16_t sr;
    uint8_t io;
    int i;

    __asm__ volatile ("move.w %%sr,%0\n\tor.w #0x0700,%%sr" : "=d"(sr) : : "cc");
    *sel = 7;
    io = *sel & 0xC0;
    for (i = 0; i < YM_REGS; i++) {
        *sel = i;
        *dat = (i == 7) ? (io | ym_src[i]) : ym_src[i];
    }
    __asm__ volatile ("move.w %0,%%sr" : : "d"(sr) : "cc");
    return 0;
}

static void ym_write(const uint8_t *regs)
{
    ym_src = regs;
    Supexec(ym_flush);
}

static int tone_period(int d, int shift)
{
    int p = (d * YM_K) >> shift;
    return p > 0xFFF ? 0xFFF : p;
}

static void ym_build(uint8_t *ym)
{
    int vol[3] = { 0, 0, 0 };
    int per[3] = { 0, 0, 0 };
    int master, nv, ch, i, d, p, mixer;

    memset(ym, 0, YM_REGS);
    ym[7] = YM_MIXER_OFF;
    if (!(R_NR52 & 128))
        return;

    if (S1.on && (R_NR51 & 0x11)) {
        d = 2048 - (((R_NR14&7)<<8) + R_NR13);
        per[0] = tone_period(d, 14);
        vol[0] = S1.envol;
    }
    if (S2.on && (R_NR51 & 0x22)) {
        d = 2048 - (((R_NR24&7)<<8) + R_NR23);
        per[1] = tone_period(d, 14);
        vol[1] = S2.envol;
    }
    if (S3.on && (R_NR30 & 0x80) && (R_NR51 & 0x44)) {
        d = 2048 - (((R_NR34&7)<<8) + R_NR33);
        per[2] = tone_period(d, 13);
        vol[2] = wavevol[(R_NR32>>5) & 3];
    }

    mixer = YM_MIXER_OFF;
    for (i = 0; i < 3; i++) {
        if (per[i] && vol[i])
            mixer &= ~(1 << i);
        else
            vol[i] = 0;
    }

    nv = (S4.on && (R_NR51 & 0x88)) ? S4.envol : 0;
    if (nv) {
        ch = 2;
        for (i = 1; i >= 0; i--)
            if (vol[i] < vol[ch]) ch = i;
        d = R_NR43 & 7;
        p = (d ? d << 1 : 1) << (R_NR43 >> 4);
        p = p > 255 ? 31 : (p * YM_K) >> 16;
        ym[6] = p < 1 ? 1 : p > 31 ? 31 : p;
        mixer &= ~(8 << ch);
        if (nv > vol[ch])
            vol[ch] = nv;
    }

    master = R_NR50 & 7;
    if (((R_NR50 >> 4) & 7) > master)
        master = (R_NR50 >> 4) & 7;

    for (i = 0; i < 3; i++) {
        ym[i*2]   = per[i] & 0xFF;
        ym[i*2+1] = per[i] >> 8;
        ym[8+i]   = ymvol[(vol[i] * (master + 1)) >> 3];
    }
    ym[7] = mixer;
}

/* -----------------------------------------------------------------------------------
 *
 * Gnuboy
 *
 * ---------------------------------------------------------------------------------*/

int pcm_init_ym()
{
    long snd;

    if (Getcookie(C__SND, &snd) != C_FOUND || !(snd & SND_PSG))
        return 0;

    pcm.hz = 0;
    pcm.buf = 0;
    pcm.len = 0;
    pcm.pos = 0;
    pcm.stereo = 0;
    queued = 0;
    resync = 1;
    ym_write(silence);
    return 1;
}

void pcm_close_ym() {
    ym_write(silence);
}

int pcm_submit_ym() {
    return 1;
}

void pcm_frame_ym()
{
    sound_mix();
    if (queued < QUEUE_LEN)
        queued++;
    ym_build(queue[queued - 1]);
}

void pcm_sync_ym()
{
    int i, wait;
    Uint32 now;

    if (resync) {
        deadline = SDL_GetTicks() * 1000;
        resync = 0;
    }

    for (i = 0; i < queued; i++) {
        now = SDL_GetTicks() * 1000;
        wait = (int)(deadline - now);
        if (wait < -2 * FRAME_US) {
            deadline = now;
        } else if (wait >= 1000) {
            SDL_Delay(wait / 1000);
        }
        ym_write(queue[i]);
        deadline += FRAME_US;
    }
    queued = 0;
}

void pcm_pause_ym(int dopause)
{
    if (dopause) {
        ym_write(silence);
    }
    queued = 0;
    resync = 1;
}
