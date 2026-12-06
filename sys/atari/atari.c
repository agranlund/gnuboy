/*
 * Atari system file
 * req's SDL
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <SDL/SDL.h>
#include <mint/cookie.h>

#include "../../defs.h"
#include "../../rc.h"
#include "fb.h"
#include "input.h"
#include "shadowblit.h"


#define DOTDIR ".gnuboy"

extern void sdljoy_process_event(SDL_Event *event);

struct fb fb;

static int use_yuv = -1;
static int fullscreen = 1;
static int use_altenter = 1;

static SDL_Surface *screen;
static SDL_Overlay *overlay;
static SDL_Rect overlay_rect;

static byte *scr_shadow = 0;
static byte *scr_compare = 0;
static int shadow_stale;
static int nova;

static int vmode[3] = { 320, 200, 8 };

rcvar_t vid_exports[] =
{
	RCV_VECTOR("vmode", &vmode, 3, "video mode: w h bpp"),
	RCV_BOOL("yuv", &use_yuv, "try to use hardware YUV scaling"),
	RCV_BOOL("fullscreen", &fullscreen, "whether to start in fullscreen mode"),
	RCV_BOOL("altenter", &use_altenter, "alt-enter can toggle fullscreen"),
	RCV_END
};

/* keymap - mappings of the form { scancode, localcode } - from sdl/keymap.c */
extern int keymap[][2];

static int mapscancode(SDLKey sym)
{
	/* this could be faster:  */
	/*  build keymap as int keymap[256], then ``return keymap[sym]'' */

	int i;
	for (i = 0; keymap[i][0]; i++)
		if (keymap[i][0] == sym)
			return keymap[i][1];
	if (sym >= '0' && sym <= '9')
		return sym;
	if (sym >= 'a' && sym <= 'z')
		return sym;
	return 0;
}

static void overlay_init()
{
	if (!use_yuv) return;

	if (use_yuv < 0)
		if (vmode[0] < 320 || vmode[1] < 288)
			return;

	overlay = SDL_CreateYUVOverlay(320, 144, SDL_YUY2_OVERLAY, screen);

	if (!overlay) return;

	if (!overlay->hw_overlay || overlay->planes > 1)
	{
		SDL_FreeYUVOverlay(overlay);
		overlay = 0;
		return;
	}

	SDL_LockYUVOverlay(overlay);

	fb.w = 160;
	fb.h = 144;
	fb.pelsize = 4;
	fb.pitch = overlay->pitches[0];
	fb.ptr = overlay->pixels[0];
	fb.yuv = 1;
	fb.cc[0].r = fb.cc[1].r = fb.cc[2].r = fb.cc[3].r = 0;
	fb.dirty = 1;
	fb.enabled = 1;

	overlay_rect.x = 0;
	overlay_rect.y = 0;
	overlay_rect.w = vmode[0];
	overlay_rect.h = vmode[1];

	/* Color channels are 0=Y, 1=U, 2=V, 3=Y1 */
	switch (overlay->format)
	{
		/* FIXME - support more formats */
	case SDL_YUY2_OVERLAY:
	default:
		fb.cc[0].l = 0;
		fb.cc[1].l = 24;
		fb.cc[2].l = 8;
		fb.cc[3].l = 16;
		break;
	}

	SDL_UnlockYUVOverlay(overlay);
}

void vid_init()
{
    long cookie;
	int flags;

    if (Getcookie(C_NOVA, &cookie) == C_FOUND) {
        nova = 1;
    }
    flags = SDL_ANYFORMAT | SDL_HWPALETTE | SDL_HWSURFACE;

	if (fullscreen)
		flags |= SDL_FULLSCREEN;

	if (SDL_Init(SDL_INIT_VIDEO))
		die("SDL: Couldn't initialize SDL: %s\n", SDL_GetError());

	if (!(screen = SDL_SetVideoMode(vmode[0], vmode[1], vmode[2], flags)))
		die("SDL: can't set video mode: %s\n", SDL_GetError());

	SDL_ShowCursor(0);

	overlay_init();
	if (fb.yuv)
        return;

	SDL_LockSurface(screen);
    memset(screen->pixels, 0, screen->pitch * screen->h);

	fb.w = 160;
	fb.h = 144;
	fb.pelsize = screen->format->BytesPerPixel;
	fb.pitch = 160 * fb.pelsize;
	fb.indexed = fb.pelsize == 1;
    
	fb.cc[0].r = screen->format->Rloss;
	fb.cc[0].l = screen->format->Rshift;
	fb.cc[1].r = screen->format->Gloss;
	fb.cc[1].l = screen->format->Gshift;
	fb.cc[2].r = screen->format->Bloss;
	fb.cc[2].l = screen->format->Bshift;

    // videl wouldn't need this, since sdl gives a ram shadow automatically...
    // nova and ctpci benefits from it though
    scr_shadow = calloc(fb.pitch * fb.h, 3);

    // nova: use compare buffer to reduce bus traffic
    if (nova) {
        scr_compare = calloc(fb.pitch * fb.h, 3);
    }

    fb.ptr = scr_shadow ? scr_shadow : screen->pixels;

	SDL_UnlockSurface(screen);
    SDL_Flip(screen);

	fb.enabled = 1;
	fb.dirty = 0;
}


void ev_poll(int wait)
{
	event_t ev;
	SDL_Event event;
	(void) wait;

	while (SDL_PollEvent(&event))
	{
		switch(event.type)
		{
		case SDL_ACTIVEEVENT:
			if (event.active.state == SDL_APPACTIVE)
				fb.enabled = event.active.gain;
			break;
		case SDL_KEYDOWN:
#if 0
			if ((event.key.keysym.sym == SDLK_RETURN) && (event.key.keysym.mod & KMOD_ALT))
				SDL_WM_ToggleFullScreen(screen);
#endif
			ev.type = EV_PRESS;
			ev.code = mapscancode(event.key.keysym.sym);
			ev_postevent(&ev);
			break;
		case SDL_KEYUP:
			ev.type = EV_RELEASE;
			ev.code = mapscancode(event.key.keysym.sym);
			ev_postevent(&ev);
			break;
		case SDL_JOYHATMOTION:
		case SDL_JOYAXISMOTION:
		case SDL_JOYBUTTONUP:
		case SDL_JOYBUTTONDOWN:
			sdljoy_process_event(&event);
			break;
		case SDL_QUIT:
			exit(1);
			break;
		default:
			break;
		}
	}
}

static char sdl_pal_changed = 1;
static SDL_Color sdl_pal[256];

void vid_setpal(int i, int r, int g, int b)
{
    SDL_Color* c = &sdl_pal[i & 0xff];
    c->r = r;
    c->g = g;
    c->b = b;
    sdl_pal_changed = 1;
}

void vid_preinit()
{
}

void vid_close()
{
	if (overlay)
	{
		SDL_UnlockYUVOverlay(overlay);
		SDL_FreeYUVOverlay(overlay);
	}
	SDL_Quit();
    if (scr_shadow) {
	    free(scr_shadow);
        scr_shadow = 0;
    }
    if (scr_compare) {
        free(scr_compare);
        scr_compare = 0;
    }
	fb.enabled = 0;
}

void vid_settitle(char *title)
{
	SDL_WM_SetCaption(title, title);
}

void vid_begin()
{
	if (overlay)
	{
		SDL_LockYUVOverlay(overlay);
		fb.ptr = overlay->pixels[0];
		return;
	}

    SDL_LockSurface(screen);
    fb.ptr = scr_shadow ? scr_shadow : screen->pixels;
}

void vid_end()
{
	if (overlay)
	{
		SDL_UnlockYUVOverlay(overlay);
		if (fb.enabled)
			SDL_DisplayYUVOverlay(overlay, &overlay_rect);
		return;
	}

    Sint32 offs_x = ((screen->w - 160) >> 1);
    Sint32 offs_y = ((screen->h - 144) >> 1);

	if (fb.enabled) {
        if (scr_shadow)
        {
            byte *vram = (byte *)screen->pixels + (offs_y * screen->pitch) + (offs_x * fb.pelsize);
            shadowblit(vram, scr_shadow, scr_compare, fb.pitch, 144, fb.pitch, screen->pitch,
                     shadow_stale ? SBLIT_COMPAREBUF_WRITE : SBLIT_COMPAREBUF_READ | SBLIT_COMPAREBUF_WRITE);

            shadow_stale = 0;
        }
    }
    SDL_UnlockSurface(screen);

    if (fb.enabled) {
        SDL_UpdateRect(screen, offs_x, offs_y, 160, 144);
        //SDL_Flip();
    }

    if (sdl_pal_changed) {
        sdl_pal_changed = 0;
        SDL_SetColors(screen, sdl_pal, 0, 256);
    }
}



void *sys_timer()
{
	static Uint32 tv;
	tv = SDL_GetTicks() * 1000;
	return (void*)&tv;
}

int sys_elapsed(Uint32 *cl)
{
	Uint32 now;
	Uint32 usecs;

	now = SDL_GetTicks() * 1000;
	usecs = now - *cl;
	*cl = now;
	return usecs;
}

void sys_sleep(int us)
{
	SDL_Delay(us/1000);
}


void sys_checkdir(char *path, int wr)
{
}

void sys_initpath()
{
    static char* path = ".";
    rc_setvar("rcpath", 1, &path);
    rc_setvar("savedir", 1, &path);
    return;
}

void sys_sanitize(char *s) {
}


