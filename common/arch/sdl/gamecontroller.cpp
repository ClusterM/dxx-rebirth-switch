/*
 * This file is part of the DXX-Rebirth project <https://github.com/dxx-rebirth/dxx-rebirth/>.
 * It is copyright by its individual contributors, as recorded in the
 * project's Git history.  See COPYING.txt at the top level for license
 * terms and a link to the Git history.
 */
/*
 *
 * SDL2 GameController support
 *
 */

#include "dxxsconf.h"
#include "joy.h"

#if DXX_MAX_JOYSTICKS && SDL_MAJOR_VERSION == 2

#include <memory>
#include <vector>
#include <array>
#ifdef __SWITCH__
#include "window.h"
#include "switch-controller.h"
#if DXX_USE_OGL
#include "switch-head-tracking.h"
#endif
#if DXX_MAX_AXES_PER_JOYSTICK
#include <algorithm>
#include <cmath>
#include <numbers>
#endif
#endif
#include "key.h"
#include "dxxerror.h"
#include "timer.h"
#include "console.h"
#include "event.h"
#include "u_mem.h"
#include "kconfig.h"
#include "physfsx.h"
#include "compiler-range_for.h"
#include "d_enumerate.h"
#include "d_range.h"
#include "partial_range.h"
#include "physfsrwops.h"

/* Allow the build system to pick whether to search the SDL base directory. */
#ifndef DXX_ENABLE_GAMECONTROLLER_SEARCH_SDL_BASE_DIRECTORY
#ifdef __linux__
/* By default, disable on Linux, since it is normal for Linux
 * to install the executable in a directory separate from data files.
 */
#define DXX_ENABLE_GAMECONTROLLER_SEARCH_SDL_BASE_DIRECTORY	0
#else
/* By default, enable on other platforms, since it is common for Windows
 * systems to bundle everything in one directory.  Mac OS X may work the same,
 * and the extra search is harmless if it is not needed.
 */
#define DXX_ENABLE_GAMECONTROLLER_SEARCH_SDL_BASE_DIRECTORY	1
#endif
#endif

namespace dcx {

int num_controllers{};
joybutton_text_t gcbutton_text;

namespace {

#ifndef __SWITCH__
struct SDL_GameController_deleter
{
	static void operator()(SDL_GameController *gc)
	{
		SDL_GameControllerClose(gc);
	}
};

struct d_gamecontroller
{
	std::unique_ptr<SDL_GameController, SDL_GameController_deleter> handle;
	SDL_JoystickID instance_id{-1};
};

static std::array<d_gamecontroller, DXX_MAX_JOYSTICKS> GameControllers;
#endif

struct d_event_joystickbutton : d_event
{
	const unsigned button;
	constexpr d_event_joystickbutton(const event_type t, const unsigned b) :
		d_event{t}, button{b}
	{
	}
};

struct d_event_joystick_moved : d_event, d_event_joystick_axis_value
{
	using d_event::d_event;
};

/* SDL_GameController has a fixed layout:
 * 15 buttons: A, B, X, Y, Back, Guide, Start, LeftStick, RightStick,
 *             LeftShoulder, RightShoulder, DPadUp, DPadDown, DPadLeft, DPadRight
 * 6 axes:     LeftX, LeftY, RightX, RightY, TriggerLeft, TriggerRight
 *
 * We map these to a virtual joystick with:
 *   Buttons 0-14: the 15 GameController buttons
 *   Buttons 15-26: axis-as-button pairs (6 axes * 2 directions)
 *   Axes 0-5: the 6 GameController axes
 */

constexpr unsigned GC_NUM_BUTTONS = SDL_CONTROLLER_BUTTON_MAX;
constexpr unsigned GC_NUM_AXES = SDL_CONTROLLER_AXIS_MAX;
constexpr unsigned GC_NUM_VIRTUAL_BUTTONS = GC_NUM_BUTTONS + (2 * GC_NUM_AXES);
constexpr unsigned GC_AXIS_BUTTON_START = GC_NUM_BUTTONS;
constexpr int gc_axis_button_deadzone = 38; // About 30% of the stick's range.

#if defined(__SWITCH__) && DXX_MAX_BUTTONS_PER_JOYSTICK
std::array<bool, GC_NUM_BUTTONS> switch_buttons{};
const window *switch_back_window{};
const window *switch_x_window{};
bool switch_back_used{};
bool switch_consume_plus_up{};
#endif

static const char *gc_button_name(int button)
{
	switch (button)
	{
		case SDL_CONTROLLER_BUTTON_A: return "A";
		case SDL_CONTROLLER_BUTTON_B: return "B";
		case SDL_CONTROLLER_BUTTON_X: return "X";
		case SDL_CONTROLLER_BUTTON_Y: return "Y";
		case SDL_CONTROLLER_BUTTON_BACK:
#ifdef __SWITCH__
			return "-";
		case SDL_CONTROLLER_BUTTON_START: return "+";
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "L";
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "R";
#else
			return "Back";
		case SDL_CONTROLLER_BUTTON_START: return "Start";
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "LB";
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "RB";
#endif
		case SDL_CONTROLLER_BUTTON_GUIDE: return "Guide";
		case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "L3";
		case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return "R3";
		case SDL_CONTROLLER_BUTTON_DPAD_UP: return "Up";
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "Down";
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "Left";
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return "Right";
		default: return "?";
	}
}

constexpr std::array<char, 3> gc_axis_name(const SDL_GameControllerAxis axis)
{
	switch (axis)
	{
		case SDL_CONTROLLER_AXIS_LEFTX:
			return {"LX"};
		case SDL_CONTROLLER_AXIS_LEFTY:
			return {"LY"};
		case SDL_CONTROLLER_AXIS_RIGHTX:
			return {"RX"};
		case SDL_CONTROLLER_AXIS_RIGHTY:
			return {"RY"};
		case SDL_CONTROLLER_AXIS_TRIGGERLEFT:
#ifdef __SWITCH__
			return {"ZL"};
		case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:
			return {"ZR"};
#else
			return {"LT"};
		case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:
			return {"RT"};
#endif
		default:
			[[unlikely]];
			return {"?\0"};
	}
}

#if DXX_MAX_BUTTONS_PER_JOYSTICK
constexpr auto gc_key_map{[]() {
#ifdef __SWITCH__
	std::array<unsigned, 1 + (GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_RIGHTY * 2) + 1)> gc_key_map{};
	// The right stick navigates like the left one, for playing with one hand.
	gc_key_map[GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_RIGHTX * 2)] = KEY_RIGHT;
	gc_key_map[GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_RIGHTX * 2) + 1] = KEY_LEFT;
	gc_key_map[GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_RIGHTY * 2)] = KEY_DOWN;
	gc_key_map[GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_RIGHTY * 2) + 1] = KEY_UP;
#else
	std::array<unsigned, 1 + (GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_LEFTY * 2) + 1)> gc_key_map{};
#endif
	// Standard menu key mappings using GameController button names
	gc_key_map[SDL_CONTROLLER_BUTTON_A] = KEY_ENTER;
	gc_key_map[SDL_CONTROLLER_BUTTON_B] = KEY_ESC;
	gc_key_map[SDL_CONTROLLER_BUTTON_X] = KEY_SPACEBAR;
	gc_key_map[SDL_CONTROLLER_BUTTON_Y] = KEY_DELETE;
	gc_key_map[SDL_CONTROLLER_BUTTON_DPAD_UP] = KEY_UP;
	gc_key_map[SDL_CONTROLLER_BUTTON_DPAD_DOWN] = KEY_DOWN;
	gc_key_map[SDL_CONTROLLER_BUTTON_DPAD_LEFT] = KEY_LEFT;
	gc_key_map[SDL_CONTROLLER_BUTTON_DPAD_RIGHT] = KEY_RIGHT;
#ifndef __SWITCH__
	gc_key_map[SDL_CONTROLLER_BUTTON_START] = KEY_PAUSE;
#endif
	gc_key_map[SDL_CONTROLLER_BUTTON_BACK] = KEY_ESC;
	gc_key_map[SDL_CONTROLLER_BUTTON_LEFTSTICK] = KEY_F4 + KEY_SHIFTED; // Guidebot menu (D2)
	// Left stick axis-buttons map to arrows for menu navigation
	gc_key_map[GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_LEFTX * 2)] = KEY_RIGHT;      // +LX = right
	gc_key_map[GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_LEFTX * 2) + 1] = KEY_LEFT;   // -LX = left
	gc_key_map[GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_LEFTY * 2)] = KEY_DOWN;       // +LY = down
	gc_key_map[GC_AXIS_BUTTON_START + (SDL_CONTROLLER_AXIS_LEFTY * 2) + 1] = KEY_UP;     // -LY = up
	return gc_key_map;
}()};
#endif

static std::array<int, GC_NUM_AXES> gc_axis_values{};

static window_event_result gc_send_axis_event(const unsigned axis, const int value)
{
	d_event_joystick_moved event{event_type::joystick_moved};
	event.axis = axis;
	event.value = value;
	return event_send(event);
}

#if defined(__SWITCH__) && DXX_MAX_AXES_PER_JOYSTICK
static_assert(switch_accelerometer_ay < JOY_MAX_AXES);

HidSixAxisSensorHandle accelerometer_handle{};
bool accelerometer_started{};
bool accelerometer_has_sample{};
bool accelerometer_sample_weak{};
Uint64 accelerometer_retry_at{};
switch_accelerometer_config accelerometer_config{};
std::array<std::optional<int>, 2> accelerometer_last_axes{};
constexpr float radians_to_degrees{180.f / std::numbers::pi_v<float>};

enum class motion_gap { none, no_controller, no_handle, no_sample };
motion_gap accelerometer_gap{motion_gap::none};

static void switch_report_motion_gap(const motion_gap gap, const char *const text)
{
	if (accelerometer_gap == gap)
		return;
	accelerometer_gap = gap;
	con_printf(CON_NORMAL, "Switch motion: %s", text);
}

static void switch_stop_accelerometer()
{
	if (accelerometer_started)
		hidStopSixAxisSensor(accelerometer_handle);
	accelerometer_started = false;
	accelerometer_has_sample = false;
	accelerometer_sample_weak = false;
	accelerometer_handle = {};
	accelerometer_retry_at = 0;
	accelerometer_gap = motion_gap::none;
}

static void switch_report_sample_strength(const HidVector &sample)
{
	const bool weak = std::hypot(sample.x, sample.y, sample.z) < .1f;
	if (weak == accelerometer_sample_weak)
		return;
	accelerometer_sample_weak = weak;
	if (weak)
		con_printf(CON_NORMAL, "Switch motion: sample has no gravity (%+.3f, %+.3f, %+.3f)", sample.x, sample.y, sample.z);
	else
		con_printf(CON_NORMAL, "Switch motion: gravity restored (%+.3f, %+.3f, %+.3f)", sample.x, sample.y, sample.z);
}

static std::optional<HidVector> switch_read_acceleration()
{
	const auto handle = num_controllers ? switch_controller_sensor() : HidSixAxisSensorHandle{};
	if (handle.type_value != accelerometer_handle.type_value)
	{
		switch_stop_accelerometer();
		accelerometer_handle = handle;
	}
	if (!handle.type_value)
	{
		switch_report_motion_gap(num_controllers ? motion_gap::no_handle : motion_gap::no_controller,
			num_controllers ? "unavailable, sensor handle lookup failed" : "unavailable, no controller is active");
		return {};
	}
	if (!accelerometer_started)
	{
		const auto now = SDL_GetTicks64();
		if (now < accelerometer_retry_at)
			return {};
		const auto rc = hidStartSixAxisSensor(handle);
		if (R_FAILED(rc))
		{
			con_printf(CON_NORMAL, "Switch motion: start failed for handle %#x (%#x)", handle.type_value, rc);
			accelerometer_retry_at = now + 1000;
			accelerometer_gap = motion_gap::none;
			return {};
		}
		accelerometer_started = true;
		con_printf(CON_NORMAL, "Switch motion: started handle %#x", handle.type_value);
	}
	HidSixAxisSensorState state{};
	// The controller manager already validated this Npad. Some reports expose
	// acceleration before the six-axis stream sets its own connection flag.
	if (!hidGetSixAxisSensorStates(handle, &state, 1))
	{
		switch_report_motion_gap(motion_gap::no_sample, "unavailable, sensor returned no sample");
		return {};
	}
	if (accelerometer_gap != motion_gap::none)
		switch_report_motion_gap(motion_gap::none, "samples resumed");
	if (!std::exchange(accelerometer_has_sample, true))
		con_printf(CON_NORMAL, "Switch motion: first sample (%+.3f, %+.3f, %+.3f), attributes %#x",
			state.acceleration.x, state.acceleration.y, state.acceleration.z, state.attributes);
	switch_report_sample_strength(state.acceleration);
	return state.acceleration;
}

static std::optional<float> switch_ay_angle(const HidVector &sample)
{
	if (!std::isfinite(sample.y) || !std::isfinite(sample.z) || std::hypot(sample.y, sample.z) < .1f)
		return {};
	return std::atan2(sample.z, sample.y) * radians_to_degrees;
}

static int switch_tilt_to_axis(const float degrees)
{
	return std::min(127, static_cast<int>(std::lround(std::clamp(degrees / 45.f, -1.f, 1.f) * 128.f)));
}

static int switch_ax_value(const float x)
{
	return std::isfinite(x) ? switch_tilt_to_axis(std::asin(std::clamp(x, -1.f, 1.f)) * radians_to_degrees) : 0;
}

static int switch_ay_value(const HidVector &sample)
{
	if (accelerometer_config.ay_enabled && accelerometer_config.ay_zero_mdeg)
		if (const auto angle = switch_ay_angle(sample))
			return switch_tilt_to_axis(std::remainder(*accelerometer_config.ay_zero_mdeg / 1000.f - *angle, 360.f));
	return 0;
}
#endif

#ifndef __SWITCH__
static void gc_load_controller_db()
{
	// Try to load gamecontrollerdb.txt from PhysFS search path
	if (auto &&[rwops, physfserr]{PHYSFSRWOPS_openRead("gamecontrollerdb.txt")}; rwops)
	{
		if (const auto n{SDL_GameControllerAddMappingsFromRW(rwops.get(), 0)}; n >= 0)
		{
			con_printf(CON_NORMAL, "gamecontroller: loaded %d mappings from PhysFS gamecontrollerdb.txt", n);
			return;
		}
		con_printf(CON_NORMAL, "gamecontroller: PhysFS found gamecontrollerdb.txt, but no mappings could be loaded: %s", SDL_GetError());
	}
	else if (physfserr != PHYSFS_ERR_NOT_FOUND)
		con_printf(CON_NORMAL, "gamecontroller: failed to use PhysFS to open gamecontrollerdb.txt: %s", PHYSFS_getErrorByCode(physfserr));
#ifdef DXX_GAMECONTROLLER_DB_DIRECTORY
	/* Allow the build system to specify one additional search directory.  If
	 * set, `DXX_GAMECONTROLLER_DB_DIRECTORY` must be a string literal suitable
	 * for use with `SDL_RWFromFile`.  It must be a path in the platform native
	 * form and, if relative, is parsed relative to the current working
	 * directory of the game.
	 */
	{
		static constexpr char path[]{DXX_GAMECONTROLLER_DB_DIRECTORY};
		if (const auto n{SDL_GameControllerAddMappingsFromFile(path)}; n >= 0)
		{
			con_printf(CON_NORMAL, "gamecontroller: loaded %d mappings from %s", n, path);
			return;
		}
		con_printf(CON_NORMAL, "gamecontroller: found " DXX_GAMECONTROLLER_DB_DIRECTORY ", but no mappings could be loaded: %s", SDL_GetError());
	}
#endif
#if DXX_ENABLE_GAMECONTROLLER_SEARCH_SDL_BASE_DIRECTORY
	// Also try from the executable directory
	if (const auto base = SDL_GetBasePath())
	{
		std::array<char, PATH_MAX> path;
		snprintf(path.data(), path.size(), "%sgamecontrollerdb.txt", base);
		SDL_free(base);
		const auto n = SDL_GameControllerAddMappingsFromFile(path.data());
		if (n >= 0)
		{
			con_printf(CON_NORMAL, "gamecontroller: loaded %d mappings from %s", n, path.data());
			return;
		}
		con_printf(CON_NORMAL, "gamecontroller: SDL base directory contained gamecontrollerdb.txt, but no mappings could be loaded: %s", SDL_GetError());
	}
#endif
}

static void gc_open_controller(int device_index)
{
	// Check if already open (SDL2 may fire ADDED for already-connected devices)
	const auto instance_id = SDL_JoystickGetDeviceInstanceID(device_index);
	for (int i = 0; i < num_controllers; i++)
	{
		if (GameControllers[i].instance_id == instance_id)
			return;
	}

	if (num_controllers >= DXX_MAX_JOYSTICKS)
	{
		con_printf(CON_NORMAL, "gamecontroller: ignoring device %d, max %d controllers supported", device_index, DXX_MAX_JOYSTICKS);
		return;
	}

	auto &gc = GameControllers[num_controllers];
	gc.handle.reset(SDL_GameControllerOpen(device_index));
	if (!gc.handle)
	{
		con_printf(CON_NORMAL, "gamecontroller: failed to open device %d: %s", device_index, SDL_GetError());
		return;
	}

	auto *joy = SDL_GameControllerGetJoystick(gc.handle.get());
	gc.instance_id = SDL_JoystickInstanceID(joy);
	const char *name = SDL_GameControllerName(gc.handle.get());
	con_printf(CON_NORMAL, "gamecontroller %d: %s (instance %d)", num_controllers, name ? name : "Unknown", gc.instance_id);
	num_controllers++;
}

static void gc_close_controller(SDL_JoystickID instance_id)
{
	for (int i = 0; i < num_controllers; i++)
	{
		if (GameControllers[i].instance_id == instance_id)
		{
			con_printf(CON_NORMAL, "gamecontroller: removed controller %d (instance %d)", i, instance_id);
			GameControllers[i].handle.reset();
			GameControllers[i].instance_id = -1;
			// Shift remaining controllers down
			for (int j = i; j < num_controllers - 1; j++)
				GameControllers[j] = std::move(GameControllers[j + 1]);
			num_controllers--;
			return;
		}
	}
}

#endif

} // end anonymous namespace

#if DXX_MAX_AXES_PER_JOYSTICK
constexpr gamecontroller_axis_text_array gamecontroller_axis_text{
	[]() {
		gamecontroller_axis_text_array r;
		for (const auto i : {
			SDL_CONTROLLER_AXIS_LEFTX,
			SDL_CONTROLLER_AXIS_LEFTY,
			SDL_CONTROLLER_AXIS_RIGHTX,
			SDL_CONTROLLER_AXIS_RIGHTY,
			SDL_CONTROLLER_AXIS_TRIGGERLEFT,
			SDL_CONTROLLER_AXIS_TRIGGERRIGHT
			})
			r[i] = gc_axis_name(i);
#ifdef __SWITCH__
		r[switch_accelerometer_ax] = {{'A', 'X', '\0'}};
		r[switch_accelerometer_ay] = {{'A', 'Y', '\0'}};
#endif
		return r;
	}()
};
#endif

void gamecontroller_init()
{
#ifndef __SWITCH__
	if (SDL_Init(SDL_INIT_GAMECONTROLLER) < 0) {
		con_printf(CON_NORMAL, "gamecontroller: initialization failed: %s.", SDL_GetError());
		return;
	}
	gc_load_controller_db();
	SDL_GameControllerEventState(SDL_ENABLE);
#endif
	num_controllers = 0;
	gc_axis_values = {};
	gcbutton_text.clear();

	// Set up fixed button/axis text and key mappings
	gcbutton_text.resize(GC_NUM_VIRTUAL_BUTTONS);

	// Button text and key mappings
	for (unsigned i = 0; i < GC_NUM_BUTTONS; i++)
	{
		auto &text = gcbutton_text[i];
		snprintf(text.data(), text.size(), "%s", gc_button_name(i));
	}

	// Axis-as-button text and key mappings
	for (unsigned i = 0; i < GC_NUM_AXES; i++)
	{
		const auto base = GC_AXIS_BUTTON_START + (i * 2);
		auto &text_pos = gcbutton_text[base];
		auto &text_neg = gcbutton_text[base + 1];
		auto &&name{gc_axis_name(static_cast<SDL_GameControllerAxis>(i))};
#ifdef __SWITCH__
		if (i >= SDL_CONTROLLER_AXIS_TRIGGERLEFT)
		{
			snprintf(text_pos.data(), text_pos.size(), "%s", name.data());
			continue;
		}
#endif
		snprintf(text_pos.data(), text_pos.size(), "+%s", name.data());
		snprintf(text_neg.data(), text_neg.size(), "-%s", name.data());
	}

#ifndef __SWITCH__
	const auto n_js = SDL_NumJoysticks();
	con_printf(CON_NORMAL, "gamecontroller: %d joystick(s) detected", n_js);
	for (int i = 0; i < n_js; i++)
	{
		if (SDL_IsGameController(i))
			gc_open_controller(i);
	}
#endif
}

void gamecontroller_close()
{
#if defined(__SWITCH__) && DXX_MAX_AXES_PER_JOYSTICK
	switch_stop_accelerometer();
#endif
#ifndef __SWITCH__
	for (auto &gc : GameControllers)
		gc.handle.reset();
#endif
	num_controllers = 0;
	gcbutton_text.clear();
}

void gamecontroller_flush()
{
#ifdef __SWITCH__
	switch_flush_controller();
#endif
#if defined(__SWITCH__) && DXX_MAX_AXES_PER_JOYSTICK
	accelerometer_last_axes = {};
#endif
#if defined(__SWITCH__) && DXX_MAX_BUTTONS_PER_JOYSTICK
	switch_back_window = nullptr;
	switch_x_window = nullptr;
	switch_buttons = {};
	switch_consume_plus_up = false;
#endif
	if (!num_controllers)
		return;
	gc_axis_values = {};
}

// --- GameController event handlers ---

window_event_result gc_button_handler(const SDL_ControllerButtonEvent *const cbe)
{
	const unsigned button = cbe->button;
	if (button >= GC_NUM_BUTTONS)
		return window_event_result::ignored;
#if defined(__SWITCH__) && DXX_MAX_BUTTONS_PER_JOYSTICK
	const bool down = cbe->type == SDL_CONTROLLERBUTTONDOWN;
	if (std::exchange(switch_buttons[button], down) == down)
		return window_event_result::handled;
	if (button == SDL_CONTROLLER_BUTTON_BACK)
	{
		if (down)
		{
			switch_back_window = window_get_front();
			switch_back_used = false;
		}
		else if (const auto owner = std::exchange(switch_back_window, nullptr); owner && owner == window_get_front() && !switch_back_used)
			return event_keycommand_send(KEY_ESC);
		return window_event_result::handled;
	}
	if (button == SDL_CONTROLLER_BUTTON_START && !down && std::exchange(switch_consume_plus_up, false))
		return window_event_result::handled;
#if DXX_USE_OGL
	if (button == SDL_CONTROLLER_BUTTON_START && down && switch_head_tracking_recenter_from_menu())
	{
		switch_consume_plus_up = true;
		return window_event_result::handled;
	}
#endif
	if (button == SDL_CONTROLLER_BUTTON_X)
		switch_x_window = down ? window_get_front() : nullptr;
#endif

	const d_event_joystickbutton event{
		(cbe->type == SDL_CONTROLLERBUTTONDOWN) ? event_type::joystick_button_down : event_type::joystick_button_up,
		button
	};
	con_printf(CON_DEBUG, "gamecontroller: button %s (%u) %s", gc_button_name(button), button,
		(cbe->type == SDL_CONTROLLERBUTTONDOWN) ? "down" : "up");
	return event_send(event);
}

namespace {

static window_event_result gc_send_axis_button_event(unsigned button, event_type e)
{
	const d_event_joystickbutton event{e, button};
	return event_send(event);
}

}

window_event_result gc_axisbutton_handler(const SDL_ControllerAxisEvent *const cae)
{
	const auto axis = cae->axis;
	if (axis >= GC_NUM_AXES)
		return window_event_result::ignored;

	const auto button = GC_AXIS_BUTTON_START + (axis * 2);
	const auto old_value = gc_axis_values[axis];
	const auto new_raw = cae->value / 256;  // Scale to -128..127

	auto prev_value = apply_deadzone(old_value, gc_axis_button_deadzone);
	auto new_value = apply_deadzone(new_raw, gc_axis_button_deadzone);

	window_event_result highest_result{window_event_result::ignored};

	if (prev_value <= 0 && new_value >= 0)
	{
		if (prev_value < 0)
			highest_result = std::max(gc_send_axis_button_event(button + 1, event_type::joystick_button_up), highest_result);
		if (new_value > 0)
			highest_result = std::max(gc_send_axis_button_event(button, event_type::joystick_button_down), highest_result);
	}
	else if (prev_value >= 0 && new_value <= 0)
	{
		if (prev_value > 0)
			highest_result = std::max(gc_send_axis_button_event(button, event_type::joystick_button_up), highest_result);
		if (new_value < 0)
			highest_result = std::max(gc_send_axis_button_event(button + 1, event_type::joystick_button_down), highest_result);
	}

	return highest_result;
}

window_event_result gc_axis_handler(const SDL_ControllerAxisEvent *const cae)
{
	const auto axis = cae->axis;
	if (axis >= GC_NUM_AXES)
		return window_event_result::ignored;

	const auto new_value = cae->value / 256;
	auto &old_value = gc_axis_values[axis];
	if (old_value == new_value)
		return window_event_result::ignored;

	old_value = new_value;
	return gc_send_axis_event(axis, new_value);
}

#if defined(__SWITCH__) && DXX_MAX_AXES_PER_JOYSTICK
void switch_configure_accelerometer(const switch_accelerometer_config &config)
{
	accelerometer_config = config;
}

std::optional<int> switch_capture_ay_zero()
{
	const auto sample = switch_read_acceleration();
	if (!sample)
	{
		con_puts(CON_NORMAL, "AY calibration failed: no accelerometer sample");
		return {};
	}
	const auto angle = switch_ay_angle(*sample);
	if (!angle)
	{
		con_printf(CON_NORMAL, "AY calibration failed: unusable YZ projection (X=%+.4f g, Y=%+.4f g, Z=%+.4f g)", sample->x, sample->y, sample->z);
		return {};
	}
	auto zero_mdeg = static_cast<int>(std::lround(*angle * 1000.f));
	if (zero_mdeg < 0)
		zero_mdeg += switch_accelerometer_turn_mdeg;
	con_printf(CON_NORMAL, "AY calibration: X=%+.4f g, Y=%+.4f g, Z=%+.4f g, zero=%.3f deg", sample->x, sample->y, sample->z, zero_mdeg / 1000.);
	return zero_mdeg;
}

std::array<int, 2> switch_accelerometer_axes()
{
	if (const auto sample = switch_read_acceleration())
		return {{switch_ax_value(sample->x), switch_ay_value(*sample)}};
	return {};
}

window_event_result switch_poll_accelerometer()
{
	const auto values = switch_accelerometer_axes();

	const auto front = window_get_front();
	auto result = window_event_result::ignored;
	for (unsigned i = 0; i != values.size(); ++i)
	{
		if (accelerometer_last_axes[i] == values[i])
			continue;
		accelerometer_last_axes[i] = values[i];
		result = std::max(gc_send_axis_event(switch_accelerometer_ax + i, values[i]), result);
		if (result == window_event_result::deleted || window_get_front() != front)
			break;
	}
	return result;
}
#endif

#ifndef __SWITCH__
window_event_result gc_device_added(const SDL_ControllerDeviceEvent *const cde)
{
	con_printf(CON_NORMAL, "gamecontroller: device added (index %d)", cde->which);
	gc_open_controller(cde->which);
	return window_event_result::handled;
}

window_event_result gc_device_removed(const SDL_ControllerDeviceEvent *const cde)
{
	con_printf(CON_NORMAL, "gamecontroller: device removed (instance %d)", cde->which);
	gc_close_controller(cde->which);
	return window_event_result::handled;
}
#endif

#if DXX_MAX_BUTTONS_PER_JOYSTICK
#ifdef __SWITCH__
bool switch_controller_button_down(const d_event &event, const SDL_GameControllerButton button)
{
	return event.type == event_type::joystick_button_down && event_joystick_get_button(event) == button;
}

bool switch_controller_button_held(const SDL_GameControllerButton button)
{
	return switch_buttons[button];
}

bool switch_controller_horizontal_held(const bool left)
{
	for (const auto axis : {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_RIGHTX})
		if (const auto x = apply_deadzone(gc_axis_values[axis], gc_axis_button_deadzone); left ? x < 0 : x > 0)
			return true;
	return switch_controller_button_held(left ? SDL_CONTROLLER_BUTTON_DPAD_LEFT : SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
}

std::array<int, 4> switch_controller_stick_axes()
{
	return {gc_axis_values[SDL_CONTROLLER_AXIS_LEFTX], gc_axis_values[SDL_CONTROLLER_AXIS_LEFTY],
		gc_axis_values[SDL_CONTROLLER_AXIS_RIGHTX], gc_axis_values[SDL_CONTROLLER_AXIS_RIGHTY]};
}

bool switch_controller_take_minus_combo()
{
	if (!switch_back_window || switch_back_window != window_get_front())
		return false;
	switch_back_used = true;
	return true;
}

void switch_controller_consume_plus_release()
{
	switch_consume_plus_up = true;
}

bool switch_controller_reordering()
{
	return switch_x_window && switch_x_window == window_get_front();
}

#endif

unsigned gamecontroller_menu_key(const unsigned button)
{
	return button < gc_key_map.size() ? gc_key_map[button] : 0;
}

bool gamecontroller_translate_menu_key(const unsigned button)
{
	if (const auto key = gamecontroller_menu_key(button))
	{
		event_keycommand_send(key);
		return true;
	}
	return false;
}
#endif

}

#endif // DXX_MAX_JOYSTICKS && SDL_MAJOR_VERSION == 2
