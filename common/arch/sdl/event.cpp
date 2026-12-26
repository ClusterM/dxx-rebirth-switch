/*
 * This file is part of the DXX-Rebirth project <https://github.com/dxx-rebirth/dxx-rebirth/>.
 * It is copyright by its individual contributors, as recorded in the
 * project's Git history.  See COPYING.txt at the top level for license
 * terms and a link to the Git history.
 */
/*
 *
 * SDL Event related stuff
 *
 *
 */

#include <ranges>
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef __SWITCH__
#include <utility>
#include "switch-controller.h"
#endif
#include "event.h"
#include "key.h"
#include "mouse.h"
#include "window.h"
#include "timer.h"
#include "cmd.h"
#include "config.h"
#include "inferno.h"
#include "switch-display.h"
#include "switch-head-tracking.h"
#include "switch-vr.h"

#include "joy.h"
#include "args.h"
#include "partial_range.h"

namespace dcx {

namespace {

struct event_poll_state
{
	uint8_t clean_uniframe{1};
	const window *const front_window = window_get_front();
	window_event_result highest_result = window_event_result::ignored;
	void process_event_batch(std::ranges::subrange<const SDL_Event *>);
};

}

#if SDL_MAJOR_VERSION == 2
extern SDL_Window *g_pRebirthSDLMainWindow;

#ifdef __SWITCH__
static bool capture_game_touch{};
static bool switch_lost_game_focus{};
static AppletHookCookie game_focus_hook{};

static void switch_game_focus_changed(const AppletHookType type, void *)
{
	if (type == AppletHookType_OnResume ||
		(type == AppletHookType_OnFocusState && appletGetFocusState() != AppletFocusState_InFocus))
		switch_lost_game_focus = true;
}

void event_capture_game_touch(const bool capture)
{
	if (capture == capture_game_touch)
		return;
	capture_game_touch = capture;
	switch_lost_game_focus = false;
	if (capture)
		appletHook(&game_focus_hook, switch_game_focus_changed, nullptr);
	else
		appletUnhook(&game_focus_hook);
}
#endif

static void windowevent_handler(const SDL_WindowEvent &windowevent)
{
	switch (windowevent.event)
	{
#ifdef __SWITCH__
		case SDL_WINDOWEVENT_FOCUS_LOST:
			event_send(d_event{event_type::input_focus_lost});
			break;
#endif
		case SDL_WINDOWEVENT_SIZE_CHANGED:
			{
#if defined(__SWITCH__) && DXX_USE_OGL
				if (g_pRebirthSDLMainWindow && windowevent.windowID == SDL_GetWindowID(g_pRebirthSDLMainWindow))
					switch_resize_game_screen(*g_pRebirthSDLMainWindow);
#else
				const d_window_size_event e{windowevent.data1, windowevent.data2};
				event_send(e);
#endif
				break;
			}
	}
}
#endif

namespace {

static void event_notify_begin_loop()
{
	const d_event_begin_loop event;
	event_send(event);
}

static void event_notify_end_loop()
{
	event_send(d_event_end_loop{});
}

}

window_event_result event_poll()
{
	event_poll_state state;
	event_notify_begin_loop();

#ifdef __SWITCH__
	SDL_PumpEvents();
	if (std::exchange(switch_lost_game_focus, false))
	{
#if DXX_USE_OGL
		switch_head_tracking_suspend();
#endif
		state.highest_result = event_send(d_event{event_type::input_focus_lost});
	}
	if (g_pRebirthSDLMainWindow)
		switch_update_display_window(*g_pRebirthSDLMainWindow);
	switch_poll_controller();
#endif
	for (;;)
	{
	// If the front window changes, exit this loop, otherwise unintended behavior can occur
	// like pressing 'Return' really fast at 'Difficulty Level' causing multiple games to be started
		if (state.front_window != window_get_front())
			break;
#ifdef __SWITCH__
		// Leave pending events in SDL when input changes the active window or opens an applet.
		std::array<SDL_Event, 1> events;
#else
		std::array<SDL_Event, 128> events;
		SDL_PumpEvents();
#endif
#if SDL_MAJOR_VERSION == 1
		const auto peep = SDL_PeepEvents(events.data(), events.size(), SDL_GETEVENT, SDL_ALLEVENTS);
#elif SDL_MAJOR_VERSION == 2
		const auto peep = SDL_PeepEvents(events.data(), events.size(), SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT);
#endif
		if (peep <= 0)
			break;
		state.process_event_batch(unchecked_partial_range(events, static_cast<unsigned>(peep)));
		if (state.highest_result == window_event_result::deleted)
			break;
	}
#if defined(__SWITCH__) && DXX_MAX_AXES_PER_JOYSTICK && SDL_MAJOR_VERSION == 2
	if (state.highest_result != window_event_result::deleted && state.front_window == window_get_front() && !CGameArg.CtlNoJoystick)
		state.highest_result = std::max(switch_poll_accelerometer(), state.highest_result);
#endif
	// Send the idle event if there were no other events (or they were ignored)
	if (state.highest_result == window_event_result::ignored)
	{
		const d_event ievent{event_type::idle};
		state.highest_result = std::max(event_send(ievent), state.highest_result);
	}
	else
	{
#if DXX_USE_EDITOR
		event_reset_idle_seconds();
#endif
	}
	mouse_cursor_autohide();
	event_notify_end_loop();
	return state.highest_result;
}

#ifdef __SWITCH__
/* In VR the screen faces the lenses, and the face or the headset presses
 * it by accident, so touch input is dropped.
 */
static bool switch_touch_ignored()
{
#if DXX_USE_OGL
	return switch_vr_active();
#else
	return false;
#endif
}

/* Outside the game window, the first finger acts as a mouse. SDL's own touch
 * emulation is not used, so its events are dropped in process_event_batch.
 */
static window_event_result switch_touch_mouse_event(const SDL_TouchFingerEvent &finger)
{
	static bool tracking;
	static SDL_FingerID tracked_finger;
	if (finger.type == SDL_FINGERDOWN)
	{
		// event_flush can drop a release, so a lone finger always takes over.
		if (tracking && SDL_GetNumTouchFingers(finger.touchId) > 1)
			return window_event_result::ignored;
		tracking = true;
		tracked_finger = finger.fingerId;
	}
	else if (!tracking || tracked_finger != finger.fingerId)
		return window_event_result::ignored;
	const auto released = finger.type == SDL_FINGERUP;
	if (released)
		tracking = false;
	const int x = finger.x * SWIDTH, y = finger.y * SHEIGHT;
	if (finger.type == SDL_FINGERMOTION)
	{
		SDL_MouseMotionEvent motion{};
		motion.type = SDL_MOUSEMOTION;
		motion.which = SDL_TOUCH_MOUSEID;
		motion.x = x;
		motion.y = y;
		return mouse_motion_handler(&motion);
	}
	SDL_MouseButtonEvent button{};
	button.type = released ? SDL_MOUSEBUTTONUP : SDL_MOUSEBUTTONDOWN;
	button.which = SDL_TOUCH_MOUSEID;
	button.button = SDL_BUTTON_LEFT;
	button.state = released ? SDL_RELEASED : SDL_PRESSED;
	button.x = x;
	button.y = y;
	return mouse_button_handler(&button);
}
#endif

void event_poll_state::process_event_batch(const std::ranges::subrange<const SDL_Event *> events)
{
	for (auto &&event : events)
	{
		window_event_result result;
		switch(event.type) {
#if SDL_MAJOR_VERSION == 2
			case SDL_WINDOWEVENT:
				windowevent_handler(event.window);
				continue;
#endif
			case SDL_KEYDOWN:
			case SDL_KEYUP:
				if (clean_uniframe)
				{
					clean_uniframe=0;
					unicode_frame_buffer = {};
				}
				result = key_handler(&event.key);
				break;
			case SDL_MOUSEBUTTONDOWN:
			case SDL_MOUSEBUTTONUP:
#ifdef __SWITCH__
				if (event.button.which == SDL_TOUCH_MOUSEID)
					continue;
#endif
				if (CGameArg.CtlNoMouse)
					continue;
				result = mouse_button_handler(&event.button);
				break;
			case SDL_MOUSEMOTION:
#ifdef __SWITCH__
				if (event.motion.which == SDL_TOUCH_MOUSEID)
					continue;
#endif
				if (CGameArg.CtlNoMouse)
					continue;
				result = mouse_motion_handler(&event.motion);
				break;
#ifdef __SWITCH__
			case SDL_FINGERDOWN:
			case SDL_FINGERMOTION:
			case SDL_FINGERUP:
			{
				if (event.tfinger.touchId == SDL_MOUSE_TOUCHID || switch_touch_ignored())
					continue;
				if (!capture_game_touch)
				{
					result = switch_touch_mouse_event(event.tfinger);
					break;
				}
				const auto type = event.type == SDL_FINGERDOWN ? event_type::touch_down
					: event.type == SDL_FINGERUP ? event_type::touch_up : event_type::touch_moved;
				const auto [x, y] =
#if DXX_USE_OGL
					switch_vr_ui_position(event.tfinger.x, event.tfinger.y);
#else
					std::pair{event.tfinger.x, event.tfinger.y};
#endif
				result = event_send(d_touch_event{type, event.tfinger.fingerId, x, y});
				break;
			}
			case SDL_APP_WILLENTERBACKGROUND:
#if DXX_USE_OGL
				switch_head_tracking_suspend();
#endif
				result = event_send(d_event{event_type::input_focus_lost});
				break;
#endif
#if DXX_MAX_JOYSTICKS
#if SDL_MAJOR_VERSION == 2
#if DXX_MAX_BUTTONS_PER_JOYSTICK
			case SDL_CONTROLLERBUTTONDOWN:
			case SDL_CONTROLLERBUTTONUP:
				if (CGameArg.CtlNoJoystick)
					continue;
				result = gc_button_handler(&event.cbutton);
				break;
#endif
#if DXX_MAX_AXES_PER_JOYSTICK
			case SDL_CONTROLLERAXISMOTION:
				if (CGameArg.CtlNoJoystick)
					continue;
#if (DXX_MAX_BUTTONS_PER_JOYSTICK || DXX_MAX_HATS_PER_JOYSTICK)
				highest_result = std::max(gc_axisbutton_handler(&event.caxis), highest_result);
#endif
				result = gc_axis_handler(&event.caxis);
				break;
#endif
#ifndef __SWITCH__
			case SDL_CONTROLLERDEVICEADDED:
				if (CGameArg.CtlNoJoystick)
					continue;
				result = gc_device_added(&event.cdevice);
				break;
			case SDL_CONTROLLERDEVICEREMOVED:
				if (CGameArg.CtlNoJoystick)
					continue;
				result = gc_device_removed(&event.cdevice);
				break;
#endif
#endif
			case SDL_JOYBUTTONDOWN:
			case SDL_JOYBUTTONUP:
				if (CGameArg.CtlNoJoystick)
					continue;
				result = joy_button_handler(&event.jbutton);
				break;
			case SDL_JOYAXISMOTION:
				if (CGameArg.CtlNoJoystick)
					continue;
#if DXX_MAX_BUTTONS_PER_JOYSTICK || DXX_MAX_HATS_PER_JOYSTICK
				highest_result = std::max(joy_axisbutton_handler(&event.jaxis), highest_result);
#endif
				result = joy_axis_handler(&event.jaxis);
				break;
			case SDL_JOYHATMOTION:
				if (CGameArg.CtlNoJoystick)
					continue;
				result = joy_hat_handler(&event.jhat);
				break;
			case SDL_JOYBALLMOTION:
				continue;
#endif
			case SDL_QUIT: {
				result = call_default_handler(d_event{event_type::quit});
				break;
			}
			default:
				continue;
		}
		highest_result = std::max(result, highest_result);
	}
}

void event_flush()
{
	std::array<SDL_Event, 128> events;
	for (;;)
	{
		SDL_PumpEvents();
#if SDL_MAJOR_VERSION == 1
		const auto peep = SDL_PeepEvents(events.data(), events.size(), SDL_GETEVENT, SDL_ALLEVENTS);
#elif SDL_MAJOR_VERSION == 2
		const auto peep = SDL_PeepEvents(events.data(), events.size(), SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT);
#endif
		if (peep != events.size())
			break;
	}
}

window_event_result call_default_handler(const d_event &event)
{
	return standard_handler(event);
}

window_event_result event_send(const d_event &event)
{
	window *wind;
	window_event_result handled = window_event_result::ignored;

	for (wind = window_get_front(); wind && handled == window_event_result::ignored; wind = window_get_prev(*wind))
		if (wind->is_visible())
		{
			handled = wind->send_event(event);

			if (handled == window_event_result::deleted) // break away if necessary: window_send_event() could have closed wind by now
				break;
			if (wind->is_modal())
				break;
		}
	
	if (handled == window_event_result::ignored)
		return call_default_handler(event);

	return handled;
}

// Process the first event in queue, sending to the appropriate handler
// This is the new object-oriented system
// Uses the old system for now, but this may change
window_event_result event_process(void)
{
	window *wind = window_get_front();
	window_event_result highest_result;

	timer_update();

	highest_result = event_poll();	// send input events first

	cmd_queue_process();

	// Doing this prevents problems when a draw event can create a newmenu,
	// such as some network menus when they report a problem
	// Also checking for window_event_result::deleted in case a window was created
	// with the same pointer value as the deleted one
	if ((highest_result == window_event_result::deleted) || (window_get_front() != wind))
		return highest_result;

#if defined(__SWITCH__) && DXX_USE_OGL
	switch_vr_begin_frame();
	switch_head_tracking_update_menu();
#endif
	const d_event event{event_type::window_draw};	// then draw all visible windows
	for (wind = window_get_first(); wind != nullptr;)
	{
		if (wind->is_visible())
		{
			auto prev = window_get_prev(*wind);
			auto result = wind->send_event(event);
			highest_result = std::max(result, highest_result);
			if (result == window_event_result::deleted)
			{
				if (!prev)
				{
					wind = window_get_first();
					continue;
				}
				wind = prev;	// take the previous window and get the next one from that (if prev isn't nullptr)
			}
		}
		wind = window_get_next(*wind);
	}

	gr_flip();

	return highest_result;
}

namespace {

template <bool activate_focus>
static void event_change_focus()
{
	const auto enable_grab = activate_focus && CGameCfg.Grabinput && likely(!CGameArg.DbgForbidConsoleGrab);
#if SDL_MAJOR_VERSION == 1
	SDL_WM_GrabInput(enable_grab ? SDL_GRAB_ON : SDL_GRAB_OFF);
#elif SDL_MAJOR_VERSION == 2
	SDL_SetWindowGrab(g_pRebirthSDLMainWindow, enable_grab ? SDL_TRUE : SDL_FALSE);
	SDL_SetRelativeMouseMode(enable_grab ? SDL_TRUE : SDL_FALSE);
#endif
	if (activate_focus)
		mouse_disable_cursor();
	else
		mouse_enable_cursor();
}

}

void event_enable_focus()
{
	event_change_focus<true>();
}

void event_disable_focus()
{
	event_change_focus<false>();
}

#if DXX_USE_EDITOR
static fix64 last_event = 0;

void event_reset_idle_seconds()
{
	last_event = timer_query();
}

fix event_get_idle_seconds()
{
	return (timer_query() - last_event)/F1_0;
}
#endif

}
