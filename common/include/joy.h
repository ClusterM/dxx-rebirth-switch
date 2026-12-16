/*
 * This file is part of the DXX-Rebirth project <https://github.com/dxx-rebirth/dxx-rebirth/>.
 * It is copyright by its individual contributors, as recorded in the
 * project's Git history.  See COPYING.txt at the top level for license
 * terms and a link to the Git history.
 */
/*
 *
 * Header for joystick functions
 *
 */

#pragma once

#include "dxxsconf.h"
#include "dsx-ns.h"
#include "fwd-event.h"

#ifdef __SWITCH__
#include <array>
#include <optional>
#endif

#if DXX_MAX_JOYSTICKS
#include <SDL.h>

namespace dcx {

constexpr unsigned JOY_MAX_AXES{DXX_MAX_AXES_PER_JOYSTICK * DXX_MAX_JOYSTICKS};

struct d_event_joystick_axis_value
{
	unsigned axis;
	int value;
};

extern void joy_init();
extern void joy_close();
extern void joy_flush();
extern int apply_deadzone(int value, int deadzone);

}
#else
#define joy_flush()
#define joy_close()	static_cast<void>(0)
#endif

namespace dcx {

#if DXX_MAX_BUTTONS_PER_JOYSTICK
bool joy_translate_menu_key(const d_event &event);
int event_joystick_get_button(const d_event &event);
window_event_result joy_button_handler(const SDL_JoyButtonEvent *jbe);
#else
#define joy_button_handler(jbe) (static_cast<const SDL_JoyButtonEvent *const &>(jbe), window_event_result::ignored)
#endif

#if DXX_MAX_HATS_PER_JOYSTICK
window_event_result joy_hat_handler(const SDL_JoyHatEvent *jhe);
#else
#define joy_hat_handler(jbe) (static_cast<const SDL_JoyHatEvent *const &>(jbe), window_event_result::ignored)
#endif

#if DXX_MAX_AXES_PER_JOYSTICK
const d_event_joystick_axis_value &event_joystick_get_axis(const d_event &event);
window_event_result joy_axis_handler(const SDL_JoyAxisEvent *jae);
#else
#define joy_axis_handler(jbe) (static_cast<const SDL_JoyAxisEvent *const &>(jbe), window_event_result::ignored)
#endif

#if DXX_MAX_AXES_PER_JOYSTICK && (DXX_MAX_BUTTONS_PER_JOYSTICK || DXX_MAX_HATS_PER_JOYSTICK)
window_event_result joy_axisbutton_handler(const SDL_JoyAxisEvent *jae);
#else
#define joy_axisbutton_handler(jbe) (static_cast<const SDL_JoyAxisEvent *const &>(jbe), window_event_result::ignored)
#endif

#if DXX_MAX_JOYSTICKS
#if SDL_MAJOR_VERSION == 2

#if DXX_MAX_AXES_PER_JOYSTICK
#ifdef __SWITCH__
constexpr unsigned switch_accelerometer_ax{SDL_CONTROLLER_AXIS_MAX};
constexpr unsigned switch_accelerometer_ay{switch_accelerometer_ax + 1};
constexpr unsigned gamecontroller_axis_count{switch_accelerometer_ay + 1};
constexpr int switch_accelerometer_turn_mdeg{360000};

struct switch_accelerometer_config
{
	bool ay_enabled{};
	std::optional<int> ay_zero_mdeg;
};

void switch_configure_accelerometer(const switch_accelerometer_config &);
std::optional<int> switch_capture_ay_zero();
std::array<int, 2> switch_accelerometer_axes();
window_event_result switch_poll_accelerometer();
#else
constexpr unsigned gamecontroller_axis_count{SDL_CONTROLLER_AXIS_MAX};
#endif
#endif

window_event_result gc_button_handler(const SDL_ControllerButtonEvent *cbe);
window_event_result gc_axis_handler(const SDL_ControllerAxisEvent *cae);
window_event_result gc_axisbutton_handler(const SDL_ControllerAxisEvent *cae);
window_event_result gc_device_added(const SDL_ControllerDeviceEvent *cde);
window_event_result gc_device_removed(const SDL_ControllerDeviceEvent *cde);

void gamecontroller_init();
void gamecontroller_flush();
void gamecontroller_close();
unsigned gamecontroller_menu_key(unsigned button);
bool gamecontroller_translate_menu_key(unsigned button);

extern int num_controllers;
#if defined(__SWITCH__) && DXX_MAX_BUTTONS_PER_JOYSTICK
bool switch_controller_button_down(const d_event &, SDL_GameControllerButton);
bool switch_controller_button_held(SDL_GameControllerButton);
bool switch_controller_horizontal_held(bool left);
std::array<int, 4> switch_controller_stick_axes();
bool switch_controller_take_minus_combo();
void switch_controller_consume_plus_release();
bool switch_controller_reordering();
#endif
#endif

#endif

}
