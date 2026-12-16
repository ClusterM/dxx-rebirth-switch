/*
 * This file is part of the DXX-Rebirth project <https://github.com/dxx-rebirth/dxx-rebirth/>.
 * It is copyright by its individual contributors, as recorded in the
 * project's Git history.  See COPYING.txt at the top level for license
 * terms and a link to the Git history.
 */
/*
 *
 * SDL video functions.
 *
 */

#include <algorithm>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <math.h>
#include <SDL.h>
#include "switch-display.h"
#include "gr.h"
#include "grdef.h"
#include "palette.h"
#include "game.h"
#include "console.h"
#include "u_mem.h"
#include "dxxerror.h"
#include "vers_id.h"
#include "gamefont.h"
#include "args.h"
#include "config.h"
#include "mouse.h"

#include "compiler-range_for.h"
#include "d_range.h"
#include <memory>

using std::min;

namespace dcx {

static SDL_Surface *canvas;
static int gr_installed;

#if SDL_MAJOR_VERSION == 1
static int sdl_video_flags = SDL_SWSURFACE | SDL_HWPALETTE | SDL_DOUBLEBUF;
static SDL_Surface *screen;

void gr_flip()
{
	SDL_BlitSurface(canvas, nullptr, screen, nullptr);
	SDL_Flip(screen);
}

// returns possible (fullscreen) resolutions if any.
uint_fast32_t gr_list_modes(std::array<screen_mode, 50> &gsmodes)
{
	int modesnum{0};
	int sdl_check_flags = sdl_video_flags;

	sdl_check_flags |= SDL_FULLSCREEN; // always use Fullscreen as lead.

	SDL_Rect **const modes{SDL_ListModes(NULL, sdl_check_flags)};
	if (modes == nullptr) // check if we get any modes - if not, return 0
		return 0;

	if (modes == reinterpret_cast<SDL_Rect**>(-1))
	{
		return 0; // can obviously use any resolution... strange!
	}
	else
	{
		for (int i = 0; modes[i]; ++i)
		{
			if (modes[i]->w > 0xFFF0 || modes[i]->h > 0xFFF0 // resolutions saved in 32bits. so skip bigger ones (unrealistic in 2010) (kreatordxx - made 0xFFF0 to kill warning)
				|| modes[i]->w < 320 || modes[i]->h < 200) // also skip everything smaller than 320x200
				continue;
			gsmodes[modesnum].width = modes[i]->w;
			gsmodes[modesnum].height = modes[i]->h;
			modesnum++;
			if (modesnum >= gsmodes.size()) // that really seems to be enough big boy.
				break;
		}
		return modesnum;
	}
}
#elif SDL_MAJOR_VERSION == 2
SDL_Window *g_pRebirthSDLMainWindow;
static SDL_Renderer *renderer;
static SDL_Texture *frame;
static std::array<uint32_t, 256> frame_palette;

void gr_flip()
{
	void *pixels;
	int pitch;
	if (SDL_LockTexture(frame, nullptr, &pixels, &pitch) < 0)
		Error("Cannot lock frame texture: %s", SDL_GetError());
	auto dst = static_cast<uint8_t *>(pixels);
	auto src = static_cast<const uint8_t *>(canvas->pixels);
	for (int y = 0; y < canvas->h; ++y, src += canvas->pitch, dst += pitch)
		std::transform(src, src + canvas->w, reinterpret_cast<uint32_t *>(dst),
			[](uint8_t index) { return frame_palette[index]; });
	SDL_UnlockTexture(frame);
	SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
	if (SDL_RenderClear(renderer) < 0 || SDL_RenderCopy(renderer, frame, nullptr, nullptr) < 0)
		Error("Cannot present frame texture: %s", SDL_GetError());
#ifdef __SWITCH__
	// The Switch video driver has no native mouse cursor.
	if (SDL_ShowCursor(SDL_QUERY) == SDL_ENABLE)
	{
		const auto [x, y, z] = mouse_get_pos();
		const SDL_Point cursor[]{{x, y}, {x, y + 12}, {x + 3, y + 9}, {x + 8, y + 9}, {x, y}};
		SDL_RenderDrawLines(renderer, cursor, std::size(cursor));
		SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
		SDL_RenderDrawLine(renderer, x + 1, y + 2, x + 1, y + 9);
		SDL_RenderDrawLine(renderer, x + 2, y + 4, x + 5, y + 7);
	}
#endif
	SDL_RenderPresent(renderer);
}
#endif

}

namespace dsx {

int gr_set_mode(screen_mode mode)
{
#if SDL_MAJOR_VERSION == 1
	screen=NULL;

	SDL_WM_SetCaption(DESCENT_VERSION, DXX_SDL_WINDOW_CAPTION);
	SDL_WM_SetIcon( SDL_LoadBMP( DXX_SDL_WINDOW_ICON_BITMAP ), NULL );

	const auto sdl_video_flags = ::sdl_video_flags;
	const auto DbgBpp{CGameArg.DbgBpp};
	if(SDL_VideoModeOK(SM_W(mode), SM_H(mode), DbgBpp, sdl_video_flags))
	{
	}
	else
	{
		con_printf(CON_URGENT,"Cannot set %hux%hu. Fallback to 640x480", SM_W(mode), SM_H(mode));
		mode.width = 640;
		mode.height = 480;
		Game_screen_mode = mode;
	}
	const unsigned w = SM_W(mode), h = SM_H(mode);
	screen = SDL_SetVideoMode(w, h, DbgBpp, sdl_video_flags);

	if (screen == NULL)
	{
		Error("Could not set %dx%dx%d video mode\n", w, h, DbgBpp);
		exit(1);
	}

	canvas = SDL_CreateRGBSurface(sdl_video_flags, w, h, 8, 0, 0, 0, 0);
#elif SDL_MAJOR_VERSION == 2
	const unsigned w = SM_W(mode), h = SM_H(mode);
	if (!g_pRebirthSDLMainWindow)
	{
#ifdef __SWITCH__
		// The Switch video driver needs EGL loaded before it can create
		// its single, focused window. Only SDL's presenter uses GLES2.
		const auto flags = SDL_WINDOW_OPENGL | SDL_WINDOW_BORDERLESS;
		const auto display_mode = switch_initial_display_mode();
#else
		const unsigned flags = (!CGameCfg.WindowMode && !CGameArg.SysWindow ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0)
			| (CGameArg.SysNoBorders ? SDL_WINDOW_BORDERLESS : 0);
#endif
#ifdef __SWITCH__
		g_pRebirthSDLMainWindow = SDL_CreateWindow(DESCENT_VERSION, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SM_W(display_mode), SM_H(display_mode), flags);
#else
		g_pRebirthSDLMainWindow = SDL_CreateWindow(DESCENT_VERSION, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, flags);
#endif
		if (!g_pRebirthSDLMainWindow)
			Error("Cannot create SDL window: %s", SDL_GetError());
		renderer = SDL_CreateRenderer(g_pRebirthSDLMainWindow, -1, 0);
		if (!renderer)
			Error("Cannot create SDL renderer: %s", SDL_GetError());
	}
#ifndef __SWITCH__
	else if (!gr_check_fullscreen())
		SDL_SetWindowSize(g_pRebirthSDLMainWindow, w, h);
#endif
	if (SDL_RenderSetLogicalSize(renderer, w, h) < 0)
		Error("Cannot set renderer logical size: %s", SDL_GetError());
	if (frame)
		SDL_DestroyTexture(frame);
	frame = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
	if (!frame)
		Error("Cannot create frame texture: %s", SDL_GetError());
	canvas = SDL_CreateRGBSurface(0, w, h, 8, 0, 0, 0, 0);
#endif
	if (canvas == NULL)
	{
		Error("Could not create canvas surface\n");
		exit(1);
	}

	*grd_curscreen = {};
	grd_curscreen->sdl_surface = RAII_SDL_Surface(canvas);
	grd_curscreen->set_screen_width_height(w, h);
	grd_curscreen->sc_aspect = fixdiv(grd_curscreen->get_screen_width() * CGameCfg.AspectX, grd_curscreen->get_screen_height() * CGameCfg.AspectY);
	gr_init_canvas(grd_curscreen->sc_canvas, reinterpret_cast<unsigned char *>(canvas->pixels), bm_mode::linear, w, h);
	grd_curscreen->sc_canvas.cv_bitmap.bm_rowsize = canvas->pitch;
	window_update_canvases();
	gr_set_default_canvas();

	SDL_ShowCursor(0);
	gamefont_choose_game_font(w,h);
	gr_palette_load(gr_palette);
	gr_remap_color_fonts();

	return 0;
}

}

namespace dcx {

int gr_check_fullscreen(void)
{
#if defined(__SWITCH__)
	return 1;
#elif SDL_MAJOR_VERSION == 1
	return !!(sdl_video_flags & SDL_FULLSCREEN);
#else
	return !!(SDL_GetWindowFlags(g_pRebirthSDLMainWindow) & SDL_WINDOW_FULLSCREEN);
#endif
}

void gr_toggle_fullscreen()
{
#if SDL_MAJOR_VERSION == 1
	sdl_video_flags ^= SDL_FULLSCREEN;
	const int WindowMode = !(sdl_video_flags & SDL_FULLSCREEN);
	CGameCfg.WindowMode = WindowMode;
	gr_remap_color_fonts();
	SDL_WM_ToggleFullScreen(screen);
#elif !defined(__SWITCH__)
	const auto was_fullscreen = gr_check_fullscreen();
	if (!SDL_SetWindowFullscreen(g_pRebirthSDLMainWindow, was_fullscreen ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP))
		CGameCfg.WindowMode = was_fullscreen;
#endif
}

}

namespace dsx {

int gr_init()
{
	// Only do this function once!
	if (gr_installed==1)
		return -1;

	if (SDL_Init(SDL_INIT_VIDEO) < 0)
	{
		Error("SDL library video initialisation failed: %s.",SDL_GetError());
	}

	grd_curscreen = std::make_unique<grs_screen>();

#if SDL_MAJOR_VERSION == 1
	if (!CGameCfg.WindowMode && !CGameArg.SysWindow)
		sdl_video_flags|=SDL_FULLSCREEN;

	if (CGameArg.SysNoBorders)
		sdl_video_flags|=SDL_NOFRAME;

	if (CGameArg.DbgSdlHWSurface)
		sdl_video_flags|=SDL_HWSURFACE;

	if (CGameArg.DbgSdlASyncBlit)
		sdl_video_flags|=SDL_ASYNCBLIT;
#endif

	// Set the mode.
	grd_curscreen->sc_canvas.cv_fade_level = GR_FADE_OFF;
	grd_curscreen->sc_canvas.cv_font = NULL;
	grd_curscreen->sc_canvas.cv_font_fg_color = 0;
	grd_curscreen->sc_canvas.cv_font_bg_color = 0;
	gr_set_current_canvas( &grd_curscreen->sc_canvas );

	gr_installed = 1;

	return 0;
}

void gr_close()
{
	if (gr_installed==1)
	{
		gr_installed = 0;
		grd_curscreen.reset();
		canvas = nullptr;
#if SDL_MAJOR_VERSION == 2
		if (frame)
			SDL_DestroyTexture(std::exchange(frame, nullptr));
		if (renderer)
			SDL_DestroyRenderer(std::exchange(renderer, nullptr));
		if (g_pRebirthSDLMainWindow)
			SDL_DestroyWindow(std::exchange(g_pRebirthSDLMainWindow, nullptr));
#endif
		SDL_ShowCursor(1);
	}
}

}

namespace dcx {

// Palette functions follow.
static int last_r=0, last_g=0, last_b=0;

static void set_canvas_palette(std::array<SDL_Color, 256> &colors)
{
#if SDL_MAJOR_VERSION == 1
	SDL_SetColors(canvas, colors.data(), 0, colors.size());
#else
	std::ranges::transform(colors, frame_palette.begin(), [](SDL_Color &c) {
		c.a = 255;
		return 0xff000000u | (uint32_t{c.r} << 16) | (uint32_t{c.g} << 8) | c.b;
	});
	SDL_SetPaletteColors(canvas->format->palette, colors.data(), 0, colors.size());
#endif
}

void gr_palette_step_up( int r, int g, int b )
{
	palette_array_t &p = gr_palette;
	SDL_Palette *palette;

	if ( (r==last_r) && (g==last_g) && (b==last_b) )
		return;

	last_r = r;
	last_g = g;
	last_b = b;

	palette = canvas->format->palette;

	if (palette == NULL)
		return; // Display is not palettised

	std::array<SDL_Color, 256> colors{};
	range_for (const int i, xrange(256u))
	{
		const auto ir = static_cast<int>(p[i].r) + r + gr_palette_gamma;
		colors[i].r = std::clamp(ir, 0, 63) * 4;
		const auto ig = static_cast<int>(p[i].g) + g + gr_palette_gamma;
		colors[i].g = std::clamp(ig, 0, 63) * 4;
		const auto ib = static_cast<int>(p[i].b) + b + gr_palette_gamma;
		colors[i].b = std::clamp(ib, 0, 63) * 4;
	}
	set_canvas_palette(colors);
}

void gr_palette_load(const palette_array_t &pal)
{
	SDL_Palette *palette;
	std::array<uint8_t, 64> gamma;

	if (canvas && pal != gr_current_pal)
		SDL_FillRect(canvas, NULL, SDL_MapRGB(canvas->format, 0, 0, 0));

	copy_bound_palette(gr_current_pal, pal);

	if (canvas == NULL)
		return;

	palette = canvas->format->palette;

	if (palette == NULL)
		return; // Display is not palettised

	range_for (const int i, xrange(64u))
		gamma[i] = static_cast<int>((pow((14.0 / 32.0), 1.0) * i) + 0.5);

	std::array<SDL_Color, 256> colors{};
	for (int i = 0, j = 0; j < 256; j++)
	{
		const auto c = gr_find_closest_color(gamma[gr_palette[j].r], gamma[gr_palette[j].g], gamma[gr_palette[j].b]);
		gr_fade_table[(gr_fade_level{14})][j] = c;
		colors[j].r = (min(gr_current_pal[i].r + gr_palette_gamma, 63)) * 4;
		colors[j].g = (min(gr_current_pal[i].g + gr_palette_gamma, 63)) * 4;
		colors[j].b = (min(gr_current_pal[i].b + gr_palette_gamma, 63)) * 4;
		i++;
	}

	set_canvas_palette(colors);
	last_r = last_g = last_b = 0;
	reset_computed_colors();
	gr_remap_color_fonts();
}

void gr_palette_read(palette_array_t &pal)
{
	SDL_Palette *palette;
	unsigned i;

	palette = canvas->format->palette;

	if (palette == NULL)
		return; // Display is not palettised

	for (i = 0; i < 256; i++)
	{
		pal[i].r = palette->colors[i].r / 4;
		pal[i].g = palette->colors[i].g / 4;
		pal[i].b = palette->colors[i].b / 4;
	}
}

}
