/*
 * This file is part of the DXX-Rebirth project <https://github.com/dxx-rebirth/dxx-rebirth/>.
 * It is copyright by its individual contributors, as recorded in the
 * project's Git history.  See COPYING.txt at the top level for license
 * terms and a link to the Git history.
 */
/*
 *  Display an error or warning messagebox using the SDL2 messagebox function.
 *
 */

#include <SDL.h>
#include "window.h"
#include "event.h"
#include "messagebox.h"
#ifdef __SWITCH__
#include <cstring>
extern "C" {
#include <switch/applets/error.h>
#include <switch/kernel/svc.h>
}
#endif

namespace dcx {

static void display_sdl_alert(const char *message, int error)
{
#ifdef __SWITCH__
	// SDL2 has no message-box backend on this target. Report boot errors
	// even when the video window and PhysicsFS log do not exist yet.
	svcOutputDebugString(message, std::strlen(message));
	ErrorApplicationConfig config;
	if (R_SUCCEEDED(errorApplicationCreate(&config, error ? "DXX-Rebirth could not continue." : "DXX-Rebirth warning", message)))
		errorApplicationShow(&config);
#else
	window	*wind;

	// Handle Descent's windows properly
	if ((wind = window_get_front()))
		wind->send_event(d_event{event_type::window_deactivated});

	int fullscreen = (grd_curscreen && gr_check_fullscreen());
	if (fullscreen)
		gr_toggle_fullscreen();

	SDL_ShowSimpleMessageBox(error?SDL_MESSAGEBOX_ERROR:SDL_MESSAGEBOX_WARNING, error?"Sorry, a critical error has occurred.":"Attention!", message, NULL);

	if ((wind = window_get_front()))
		wind->send_event(d_event{event_type::window_activated});

	if (!error && fullscreen)
		gr_toggle_fullscreen();
#endif
}

void msgbox_warning(const std::span<const char> message)
{
	display_sdl_alert(message.data(), 0);
}

void msgbox_error(const char *message)
{
	display_sdl_alert(message, 1);
}

}
