/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */
#pragma once

#ifdef __SWITCH__
#include "gr.h"
#include <SDL.h>
extern "C" {
#include <switch/services/applet.h>
}

namespace dcx {

#if DXX_USE_OGL
void switch_resize_game_screen(SDL_Window &window);
#endif

inline constexpr screen_mode switch_display_fallback(const AppletOperationMode operation_mode)
{
	return operation_mode == AppletOperationMode_Console ? screen_mode{1920, 1080} : screen_mode{1280, 720};
}

inline screen_mode switch_display_mode(const screen_mode fallback)
{
	s32 width{}, height{};
	if (R_SUCCEEDED(appletGetDefaultDisplayResolution(&width, &height)) &&
		width >= 320 && width <= UINT16_MAX && height >= 200 && height <= UINT16_MAX)
		return screen_mode(width, height);
	return fallback;
}

inline screen_mode switch_initial_display_mode()
{
	return switch_display_mode(switch_display_fallback(appletGetOperationMode()));
}

inline void switch_update_display_window(SDL_Window &window)
{
	static auto previous_operation_mode = appletGetOperationMode();
	static Uint64 next_query{};
	const auto now = SDL_GetTicks64();
	const auto operation_mode = appletGetOperationMode();
	const bool operation_mode_changed = operation_mode != previous_operation_mode;
	if (!operation_mode_changed && now < next_query)
		return;
	previous_operation_mode = operation_mode;
	next_query = now + 1000;

	// SDL's fullscreen flag enables a hardcoded dock/handheld switch.
	// Instead, keep the Switch's borderless window at the system-selected size.
	int width{}, height{};
	SDL_GetWindowSize(&window, &width, &height);
	const auto mode = switch_display_mode(operation_mode_changed ? switch_display_fallback(operation_mode) : screen_mode(width, height));
	if (width != SM_W(mode) || height != SM_H(mode))
		SDL_SetWindowSize(&window, SM_W(mode), SM_H(mode));
}

}
#endif
