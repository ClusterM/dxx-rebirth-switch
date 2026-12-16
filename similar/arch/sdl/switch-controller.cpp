/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */

#include "switch-controller.h"
#include "args.h"
#include "console.h"
#include "event.h"
#include "joy.h"
#include "gr.h"
#include "newmenu.h"
#include "text.h"
#include "timer.h"
#include "window.h"
#include "endlevel.h"
#include "newdemo.h"
#include "playsave.h"

#include <SDL.h>
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <future>
#include <memory>
#include <optional>
#include <utility>

extern "C" {
#include <switch/applets/hid_la.h>
#include <switch/kernel/svc.h>
#include <switch/kernel/thread.h>
#include <switch/runtime/pad.h>
#include <switch/services/applet.h>
}

namespace dcx {
namespace {

// SDL's Switch joystick driver merges Handheld and No1 and can open its own
// eight-player applet. Read each Npad separately, including the inactive slots.
constexpr auto npad_ids = std::to_array<HidNpadIdType>({
	HidNpadIdType_No1, HidNpadIdType_No2, HidNpadIdType_No3, HidNpadIdType_No4,
	HidNpadIdType_No5, HidNpadIdType_No6, HidNpadIdType_No7, HidNpadIdType_No8,
	HidNpadIdType_Handheld,
});
std::array<PadState, npad_ids.size()> pads{};
std::optional<unsigned> active_slot;
unsigned active_style{}, acknowledged_connections{};
struct controller_selection;
controller_selection *selection_window{};

// Reject accessory styles if HID reports them after the system applet returns.
constexpr unsigned accessory_styles = HidNpadStyleTag_NpadGc | HidNpadStyleTag_NpadPalma |
	HidNpadStyleTag_NpadLark | HidNpadStyleTag_NpadHandheldLark | HidNpadStyleTag_NpadLucia |
	HidNpadStyleTag_NpadLagon | HidNpadStyleTag_NpadLager;
struct connections
{
	unsigned connected{}, usable{}, single_joycons{};
	bool operator==(const connections &) const = default;

	std::optional<unsigned> sole_controller() const
	{
		if (connected == usable && std::has_single_bit(usable))
			return std::countr_zero(usable);
		return {};
	}

	std::optional<unsigned> sole_single_joycon() const
	{
		if (connected == single_joycons && std::has_single_bit(connected))
			return std::countr_zero(connected);
		return {};
	}
};

connections scan_controllers()
{
	connections result{};
	const bool docked = appletGetOperationMode() == AppletOperationMode_Console;
	for (unsigned slot = 0; slot != pads.size(); ++slot)
	{
		auto &pad = pads[slot];
		padUpdate(&pad);
		if (docked && npad_ids[slot] == HidNpadIdType_Handheld)
			continue;
		const auto bit = 1u << slot;
		if (hidGetNpadStyleSet(npad_ids[slot]) & accessory_styles)
		{
			result.connected |= bit;
			continue;
		}
		if (!padIsConnected(&pad))
			continue;
		result.connected |= bit;
		const auto style = padGetStyleSet(&pad) & HidNpadStyleSet_NpadStandard;
		constexpr unsigned both = HidNpadAttribute_IsLeftConnected | HidNpadAttribute_IsRightConnected;
		const auto halves = padGetAttributes(&pad) & both;
		// Some handheld reports only carry IsConnected. Dual activation mode
		// requires both rails in that case (and supports integrated controls).
		if (style == HidNpadStyleTag_NpadFullKey ||
			(style == HidNpadStyleTag_NpadHandheld && (!halves || halves == both)) ||
			(style == HidNpadStyleTag_NpadJoyDual && halves == both))
			result.usable |= bit;
		else if (style & (HidNpadStyleTag_NpadJoyLeft | HidNpadStyleTag_NpadJoyRight))
			result.single_joycons |= bit;
	}
	return result;
}

// Keep the physical Nintendo button labels and the SDL IDs stored in pilot profiles.
constexpr std::pair<HidNpadButton, SDL_GameControllerButton> buttons[]{
	{HidNpadButton_Minus, SDL_CONTROLLER_BUTTON_BACK}, {HidNpadButton_Plus, SDL_CONTROLLER_BUTTON_START},
	{HidNpadButton_L, SDL_CONTROLLER_BUTTON_LEFTSHOULDER}, {HidNpadButton_R, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER},
	{HidNpadButton_A, SDL_CONTROLLER_BUTTON_A}, {HidNpadButton_B, SDL_CONTROLLER_BUTTON_B},
	{HidNpadButton_X, SDL_CONTROLLER_BUTTON_X}, {HidNpadButton_Y, SDL_CONTROLLER_BUTTON_Y},
	{HidNpadButton_StickL, SDL_CONTROLLER_BUTTON_LEFTSTICK}, {HidNpadButton_StickR, SDL_CONTROLLER_BUTTON_RIGHTSTICK},
	{HidNpadButton_Left, SDL_CONTROLLER_BUTTON_DPAD_LEFT}, {HidNpadButton_Right, SDL_CONTROLLER_BUTTON_DPAD_RIGHT},
	{HidNpadButton_Up, SDL_CONTROLLER_BUTTON_DPAD_UP}, {HidNpadButton_Down, SDL_CONTROLLER_BUTTON_DPAD_DOWN},
};
uint64_t previous_buttons{}, ignore_until_release{};
std::array<Sint16, SDL_CONTROLLER_AXIS_MAX> previous_axes{};

void queue_controller_input(const PadState &pad)
{
	const auto held = padGetButtons(&pad);
	ignore_until_release &= held;
	const auto pressed = held & ~ignore_until_release;
	const auto changed = std::exchange(previous_buttons, pressed) ^ pressed;
	for (const auto &[mask, button] : buttons)
	{
		if (!(changed & mask))
			continue;
		SDL_Event event{};
		const bool down = pressed & mask;
		event.cbutton.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
		event.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
		event.cbutton.button = button;
		SDL_PushEvent(&event);
	}

	const auto left = padGetStickPos(&pad, 0), right = padGetStickPos(&pad, 1);
	const std::array<int, SDL_CONTROLLER_AXIS_MAX> axes{{
		left.x, -left.y, right.x, -right.y,
		(pressed & HidNpadButton_ZL) ? SDL_JOYSTICK_AXIS_MAX : 0,
		(pressed & HidNpadButton_ZR) ? SDL_JOYSTICK_AXIS_MAX : 0,
	}};
	for (unsigned i = 0; i != axes.size(); ++i)
	{
		const auto value = static_cast<Sint16>(std::clamp(axes[i], SDL_JOYSTICK_AXIS_MIN, SDL_JOYSTICK_AXIS_MAX));
		if (std::exchange(previous_axes[i], value) == value)
			continue;
		SDL_Event event{};
		event.caxis.type = SDL_CONTROLLERAXISMOTION;
		event.caxis.axis = i;
		event.caxis.value = value;
		SDL_PushEvent(&event);
	}
}

// HD Rumble holds the last sample until another one arrives, so a stop has to
// be sent explicitly. The same sample is repeated at least every 500 ms so a
// steady lock is not silenced.
constexpr uint64_t rumble_repeat_ms = 500;
struct vibration_output
{
	bool ready{};
	std::array<HidVibrationDeviceHandle, 2> handles{};
	HidVibrationValue value_left{}, value_right{}, pending_value_left{}, pending_value_right{};
	uint16_t duration_low_left{}, duration_low_right{}, duration_high_left{}, duration_high_right{};
	uint64_t stop_time_low_left{}, stop_time_low_right{}, stop_time_high_left{}, stop_time_high_right{};
	float fade_low_left{}, fade_low_right{}, fade_high_left{}, fade_high_right{};
	uint64_t sent_at{};
	player_dead_state last_player_dead_state{};
	Result last_failure{};
};

vibration_output rumble{};

static HidVibrationValue fix_vibration_value(const HidVibrationValue &input)
{
	const float hz_low = input.freq_low;
	const float amp_low = input.amp_low;
	const float hz_high = input.freq_high;
	const float amp_high = input.amp_high;

	HidVibrationValue value{};
	const bool active_low = hz_low > 0.f && amp_low > 0.f;
	const bool active_high = hz_high > 0.f && amp_high > 0.f;
	value.amp_low = active_low ? amp_low : 0.f;
	value.freq_low = active_low ? hz_low : 160.f;
	value.amp_high = active_high ? amp_high : 0.f;
	value.freq_high = active_high ? hz_high : 320.f;

	return value;
}

static bool rumble_send(const HidVibrationValue &left, const HidVibrationValue &right)
{
	if (!rumble.ready)
		return false;
	const std::array<HidVibrationValue, 2> values{{
		fix_vibration_value(left),
		fix_vibration_value(right),
	}};
	const auto rc = hidSendVibrationValues(rumble.handles.data(), values.data(), static_cast<s32>(values.size()));
	if (R_FAILED(rc))
	{
		if (rumble.last_failure != rc)
			con_printf(CON_NORMAL, "Switch rumble: send failed (%#x)", rc);
		rumble.last_failure = rc;
		return false;
	}
	if (rumble.last_failure)
		con_printf(CON_NORMAL, "Switch rumble: send restored");
	rumble.last_failure = 0;
	return true;
}

static void rumble_sync(bool force = false)
{
	// Rumble must stop when the game is paused or in the menu,
	// so use SDL_GetTicks64() instead of GameTime64.
	const auto now = SDL_GetTicks64();

	if (Player_dead_state != rumble.last_player_dead_state && Player_dead_state == player_dead_state::exploded)
	{
		// Boom!
		rumble_left_low(180.0f, 1.0f, 1000, 0.075f);
		rumble_right_low(180.0f, 1.0f, 1000, 0.075f);
	}
	rumble.last_player_dead_state = Player_dead_state;

	if (rumble.stop_time_low_left > 0 && now > rumble.stop_time_low_left) {
		rumble.pending_value_left.freq_low = rumble.pending_value_left.amp_low = 0;
		rumble.stop_time_low_left = 0;
	}
	if (rumble.stop_time_low_right > 0 && now > rumble.stop_time_low_right) {
		rumble.pending_value_right.freq_low = rumble.pending_value_right.amp_low = 0;
		rumble.stop_time_low_right = 0;
	}
	if (rumble.stop_time_high_left > 0 && now > rumble.stop_time_high_left) {
		rumble.pending_value_left.freq_high = rumble.pending_value_left.amp_high = 0;
		rumble.stop_time_high_left = 0;
	}
	if (rumble.stop_time_high_right > 0 && now > rumble.stop_time_high_right) {
		rumble.pending_value_right.freq_high = rumble.pending_value_right.amp_high = 0;
		rumble.stop_time_high_right = 0;
	}
	if (rumble.fade_low_left > 0.0f && rumble.pending_value_left.amp_low > 0.0f) {
		rumble.pending_value_left.amp_low = rumble.pending_value_left.amp_low * (1.0f - rumble.fade_low_left);
	}
	if (rumble.fade_low_right > 0.0f && rumble.pending_value_right.amp_low > 0.0f) {
		rumble.pending_value_right.amp_low = rumble.pending_value_right.amp_low * (1.0f - rumble.fade_low_right);
	}
	if (rumble.fade_high_left > 0.0f && rumble.pending_value_left.amp_high > 0.0f) {
		rumble.pending_value_left.amp_high = rumble.pending_value_left.amp_high * (1.0f - rumble.fade_high_left);
	}
	if (rumble.fade_high_right > 0.0f && rumble.pending_value_right.amp_high > 0.0f) {
		rumble.pending_value_right.amp_high = rumble.pending_value_right.amp_high * (1.0f - rumble.fade_high_right);
	}

	if (!rumble.ready || !active_slot || appletGetFocusState() != AppletFocusState_InFocus ||
		Endlevel_sequence != endlevel_sequence::off || Player_dead_state != player_dead_state::no ||
		(Newdemo_state != ND_STATE_NORMAL && Newdemo_state != ND_STATE_RECORDING))
	{
		// Stop permanent rumble patterns
		rumble_stop();
	}

	if (!PlayerCfg.HDRumble)
	{
		// Force stop the rumble if the user has disabled it in the settings
		rumble.pending_value_left = {};
		rumble.pending_value_right = {};
		rumble.duration_low_left = rumble.duration_low_right = rumble.duration_high_left = rumble.duration_high_right = 0;
		rumble.stop_time_low_left = rumble.stop_time_low_right = rumble.stop_time_high_left = rumble.stop_time_high_right = 0;
		rumble.fade_low_left = rumble.fade_low_right = rumble.fade_high_left = rumble.fade_high_right = 0;
	}

	// Do not send the same rumble pattern again if it is still active
	if (!force && 
		rumble.value_left.freq_low == rumble.pending_value_left.freq_low && rumble.value_right.freq_low == rumble.pending_value_right.freq_low &&
		rumble.value_left.amp_low == rumble.pending_value_left.amp_low && rumble.value_right.amp_low == rumble.pending_value_right.amp_low &&
		rumble.value_left.freq_high == rumble.pending_value_left.freq_high && rumble.value_right.freq_high == rumble.pending_value_right.freq_high &&
		rumble.value_left.amp_high == rumble.pending_value_left.amp_high && rumble.value_right.amp_high == rumble.pending_value_right.amp_high &&
		now - rumble.sent_at < rumble_repeat_ms)
		return;

	if (rumble_send(rumble.pending_value_left, rumble.pending_value_right))
	{
		rumble.sent_at = now;
		rumble.value_left = rumble.pending_value_left;
		rumble.value_right = rumble.pending_value_right;

		// Schedule stop timers if any
		if (rumble.duration_low_left > 0) {
			rumble.stop_time_low_left = now + rumble.duration_low_left;
			rumble.duration_low_left = 0;
		}
		if (rumble.duration_low_right > 0) {
			rumble.stop_time_low_right = now + rumble.duration_low_right;
			rumble.duration_low_right = 0;
		}
		if (rumble.duration_high_left > 0) {
			rumble.stop_time_high_left = now + rumble.duration_high_left;
			rumble.duration_high_left = 0;
		}
		if (rumble.duration_high_right > 0) {
			rumble.stop_time_high_right = now + rumble.duration_high_right;
			rumble.duration_high_right = 0;
		}
	}
}

static void release_vibration_devices()
{
	rumble.pending_value_left = {};
	rumble.pending_value_right = {};
	rumble_sync(true);
	rumble = {};
}

static void acquire_vibration_devices(const unsigned slot)
{
	const auto id = npad_ids[slot];
	const auto style = id == HidNpadIdType_Handheld ? HidNpadStyleTag_NpadHandheld :
		static_cast<HidNpadStyleTag>(active_style & HidNpadStyleSet_NpadFullCtrl);
	std::array<HidVibrationDeviceHandle, 2> handles{};
	const auto rc = hidInitializeVibrationDevices(handles.data(), static_cast<s32>(handles.size()), id, style);
	if (R_FAILED(rc))
	{
		con_printf(CON_NORMAL, "Switch rumble: no vibration devices for Npad %u style %#x (%#x)", id, style, rc);
		return;
	}
	std::optional<HidVibrationDeviceHandle> left, right;
	for (const auto handle : handles)
	{
		HidVibrationDeviceInfo info{};
		if (R_FAILED(hidGetVibrationDeviceInfo(handle, &info)))
			continue;
		if (info.position == HidVibrationDevicePosition_Left)
			left = handle;
		else if (info.position == HidVibrationDevicePosition_Right)
			right = handle;
	}
	if (!left || !right)
	{
		// libnx returns the left actuator first and the right actuator second.
		con_printf(CON_NORMAL, "Switch rumble: device positions unavailable for Npad %u; using handle order", id);
		left = handles[0];
		right = handles[1];
	}
	rumble = {};
	rumble.handles[0] = *left;
	rumble.handles[1] = *right;
	rumble.ready = true;
	rumble_sync(true);
	con_printf(CON_NORMAL, "Switch rumble: vibration devices ready for Npad %u style %#x", id, style);
}

static void select_controller(const unsigned slot, const connections devices)
{
	release_vibration_devices();
	active_slot = slot;
	active_style = padGetStyleSet(&pads[slot]);
	acknowledged_connections = devices.connected;
	acquire_vibration_devices(slot);
	SDL_FlushEvents(SDL_CONTROLLERAXISMOTION, SDL_CONTROLLERBUTTONUP);
#if DXX_MAX_JOYSTICKS
	num_controllers = !CGameArg.CtlNoJoystick;
	gamecontroller_flush();
#else
	switch_flush_controller();
#endif
	con_printf(CON_NORMAL, "Switch controller: selected Npad %u (style %#x, attributes %#x)",
		npad_ids[slot], active_style, padGetAttributes(&pads[slot]));
}

struct picker_result
{
	Result status{};
	HidLaControllerSupportResultInfo info{};
};

static picker_result show_controller_picker()
{
	HidLaControllerSupportArg arg;
	hidLaCreateControllerSupportArg(&arg);
	arg.hdr.player_count_min = arg.hdr.player_count_max = 1;
	arg.hdr.enable_take_over_connection = 1;
	arg.hdr.enable_left_justify = 0;
	arg.hdr.enable_permit_joy_dual = 1;
	arg.hdr.enable_single_mode = appletGetOperationMode() == AppletOperationMode_Handheld;
	arg.hdr.enable_identification_color = 0;

	picker_result result;
	result.status = hidLaShowControllerSupportForSystem(&result.info, &arg, false);
	return result;
}

// Owned outside the window: closing the window must not wait for the applet,
// and a replacement window must not launch a second applet. libnx cannot
// detach a std::thread, and a joinable one would terminate at exit, so the
// picker uses a kernel thread that owns its task.
using picker_task = std::packaged_task<picker_result()>;
std::future<picker_result> picker;
Thread picker_thread{};

static void run_picker(void *const arg)
{
	const std::unique_ptr<picker_task> task{static_cast<picker_task *>(arg)};
	(*task)();
}

static Result start_picker()
{
	auto task = std::make_unique<picker_task>(show_controller_picker);
	auto result = task->get_future();
	s32 priority = 0x2c;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	if (const auto rc = threadCreate(&picker_thread, run_picker, task.get(), nullptr, 0x20000, priority, -2); R_FAILED(rc))
		return rc;
	if (const auto rc = threadStart(&picker_thread); R_FAILED(rc))
	{
		threadClose(&picker_thread);
		return rc;
	}
	task.release();
	picker = std::move(result);
	return 0;
}

static void finish_picker()
{
	threadWaitForExit(&picker_thread);
	threadClose(&picker_thread);
}

constexpr uint64_t stick_directions = HidNpadButton_StickLLeft | HidNpadButton_StickLUp |
	HidNpadButton_StickLRight | HidNpadButton_StickLDown | HidNpadButton_StickRLeft |
	HidNpadButton_StickRUp | HidNpadButton_StickRRight | HidNpadButton_StickRDown;
struct unsupported_controller_warning;
unsupported_controller_warning *warning_window{};

// The system applet accepts a single Joy-Con, which the game cannot use.
// Explain that before the applet opens when it is the only controller.
struct unsupported_controller_warning final : passive_messagebox
{
	uint64_t ignore_until_release;

	unsupported_controller_warning(const uint64_t held) :
		passive_messagebox(menu_title{nullptr}, menu_subtitle{"This controller is not supported.\nPlease select another one."}, TXT_OK, grd_curscreen->sc_canvas),
		ignore_until_release{held}
	{
		warning_window = this;
	}

	~unsupported_controller_warning() override
	{
		warning_window = nullptr;
	}

	// The game does not take input from this Joy-Con, so read it directly.
	void poll()
	{
		window_select(*this);
		const auto slot = scan_controllers().sole_single_joycon();
		const auto held = slot ? padGetButtons(&pads[*slot]) & ~stick_directions : 0;
		ignore_until_release &= held;
		if (!slot || (held & ~ignore_until_release))
			window_close(this);
	}
};

struct controller_selection final : window
{
	// A modal window pauses single-player and keeps network games ticking.
	// The system applet draws the entire controller selection UI.
	std::optional<unsigned> confirmed_slot;
	Uint64 check_at{}, confirm_until{};
	bool warned{};

	controller_selection() :
		window(grd_curscreen->sc_canvas, 0, 0, 1, 1)
	{
		selection_window = this;
	}

	~controller_selection() override
	{
		selection_window = nullptr;
	}

	void open_picker(const connections devices)
	{
		confirmed_slot.reset();
		confirm_until = 0;
		if (picker.valid())
			return;
		if (const auto slot = devices.sole_single_joycon(); slot && !std::exchange(warned, true))
		{
			con_printf(CON_NORMAL, "Switch controller: single Joy-Con at Npad %u is not supported", npad_ids[*slot]);
			window_create<unsupported_controller_warning>(padGetButtons(&pads[*slot]));
			return;
		}
		warned = false;
		con_printf(CON_NORMAL, "Switch controller: opening picker (connected %#x, usable %#x, applet type %d)",
			devices.connected, devices.usable, appletGetAppletType());
		if (const auto rc = start_picker(); R_FAILED(rc))
		{
			con_printf(CON_NORMAL, "Switch controller: could not start picker (%#x)", rc);
			check_at = SDL_GetTicks64() + 1000;
		}
	}

	window_event_result update()
	{
		using namespace std::chrono_literals;
		if (warning_window)
			return window_event_result::handled;
		if (picker.valid())
		{
			if (picker.wait_for(0s) != std::future_status::ready)
				return window_event_result::handled;
			const auto result = picker.get();
			finish_picker();
			con_printf(CON_NORMAL, "Switch controller: picker returned %#x (players %d, Npad %u)",
				result.status, result.info.player_count, result.info.selected_id);
			// The system applet reports zero players even for a successful selection.
			if (R_SUCCEEDED(result.status) && result.info.player_count >= 0 && result.info.player_count <= 1)
			{
				const auto it = std::ranges::find(npad_ids, result.info.selected_id);
				if (it != npad_ids.end())
					confirmed_slot = static_cast<unsigned>(it - npad_ids.begin());
			}
			// Wait for HID to publish the new assignment before validating it.
			check_at = SDL_GetTicks64() + 200;
		}
		const auto now = SDL_GetTicks64();
		if (now < check_at || appletGetFocusState() != AppletFocusState_InFocus)
			return window_event_result::handled;
		const auto devices = scan_controllers();
		if (confirmed_slot)
		{
			if (devices.usable & (1u << *confirmed_slot))
			{
				select_controller(*confirmed_slot, devices);
				return window_event_result::close;
			}
			if (!confirm_until)
				confirm_until = now + 1000;
			if (now < confirm_until)
				return window_event_result::handled;
			con_printf(CON_NORMAL, "Switch controller: unsupported selection at Npad %u (style %#x)",
				npad_ids[*confirmed_slot], hidGetNpadStyleSet(npad_ids[*confirmed_slot]));
		}
		open_picker(devices);
		return window_event_result::handled;
	}

	window_event_result event_handler(const d_event &event) override
	{
		if (event.type == event_type::loop_begin_loop)
			return update();
		if (event.type == event_type::idle)
			timer_delay_ms(1);
		return window_event_result::ignored;
	}
};

}

void switch_init_controllers()
{
	// Single Joy-Con are never usable, but must be visible to warn about them.
	padConfigureInput(8, HidNpadStyleSet_NpadStandard);
	const auto rc = hidSetNpadHandheldActivationMode(HidNpadHandheldActivationMode_Dual);
	if (R_FAILED(rc))
		con_printf(CON_NORMAL, "Switch controller: cannot require both attached Joy-Con (%#x)", rc);
	for (unsigned i = 0; i != pads.size(); ++i)
		padInitializeWithMask(&pads[i], uint64_t{1} << npad_ids[i]);
}

void switch_poll_controller()
{
	if (warning_window)
	{
		warning_window->poll();
		return;
	}
	if (selection_window)
	{
		window_select(*selection_window);
		return;
	}
	const auto devices = scan_controllers();
	acknowledged_connections &= devices.connected;
	if (!active_slot || !(devices.usable & (1u << *active_slot)) ||
		active_style != padGetStyleSet(&pads[*active_slot]) || devices.connected != acknowledged_connections)
	{
		release_vibration_devices();
		if (active_slot)
			event_send(d_event{event_type::controller_disconnected});
		active_slot.reset();
#if DXX_MAX_JOYSTICKS
		num_controllers = 0;
#endif
		if (const auto slot = devices.sole_controller())
			select_controller(*slot, devices);
		else
		{
			window_create<controller_selection>()->open_picker(devices);
			return;
		}
	}
	if (!CGameArg.CtlNoJoystick) {
		queue_controller_input(pads[*active_slot]);
		rumble_sync();
	}
}

void switch_flush_controller()
{
	previous_buttons = 0;
	previous_axes = {};
	ignore_until_release = 0;
	if (active_slot)
	{
		auto &pad = pads[*active_slot];
		padUpdate(&pad);
		ignore_until_release = padGetButtons(&pad);
	}
}

bool switch_controller_is_handheld()
{
	return active_slot && npad_ids[*active_slot] == HidNpadIdType_Handheld;
}

HidSixAxisSensorHandle switch_controller_sensor()
{
	if (!active_slot)
		return {};
	const auto slot = *active_slot;
	const auto id = npad_ids[slot];
	const auto style = id == HidNpadIdType_Handheld ? HidNpadStyleTag_NpadHandheld :
		static_cast<HidNpadStyleTag>(active_style & HidNpadStyleSet_NpadFullCtrl);
	const bool pair = style == HidNpadStyleTag_NpadJoyDual;
	std::array<HidSixAxisSensorHandle, 2> handles{};
	const auto rc = hidGetSixAxisSensorHandles(handles.data(), pair ? 2 : 1, id, style);
	static Result last_failure{};
	if (R_FAILED(rc))
	{
		if (last_failure != rc)
			con_printf(CON_NORMAL, "Switch motion: no sensor handles for Npad %u style %#x (%#x)", id, style, rc);
		last_failure = rc;
		return {};
	}
	if (last_failure)
		con_printf(CON_NORMAL, "Switch motion: sensor handles restored for Npad %u style %#x", id, style);
	last_failure = 0;
	return handles[pair]; // Prefer the right Joy-Con of a complete pair.
}

static int rounded_freq(const float hz)
{
	return hz > 0.f ? static_cast<int>(std::lround(hz)) : 0;
}

static float rounded_amp(const int hz, const float amp)
{
	return hz > 0 ? std::clamp(amp, 0.f, 1.f) : 0.f;
}

void rumble_left_low(const float hz, const float amp, uint16_t duration_ms, float fade)
{
	// con_printf(CON_NORMAL, "rumble_left_low: hz = %f, amp = %f, duration_ms = %d, fade = %f", hz, amp, duration_ms, fade);
	const auto r_hz = rounded_freq(hz);
	const auto r_amp = rounded_amp(r_hz, amp);
	rumble.pending_value_left.freq_low = r_hz;
	rumble.pending_value_left.amp_low = r_amp;
	rumble.duration_low_left = duration_ms;
	rumble.stop_time_low_left = 0;
	rumble.fade_low_left = fade;
}

void rumble_right_low(const float hz, const float amp, uint16_t duration_ms, float fade)
{
	// con_printf(CON_NORMAL, "rumble_right_low: hz = %f, amp = %f, duration_ms = %d, fade = %f", hz, amp, duration_ms, fade);
	const auto r_hz = rounded_freq(hz);
	const auto r_amp = rounded_amp(r_hz, amp);
	rumble.pending_value_right.freq_low = r_hz;
	rumble.pending_value_right.amp_low = r_amp;
	rumble.duration_low_right = duration_ms;
	rumble.stop_time_low_right = 0;
	rumble.fade_low_right = fade;
}

void rumble_left_high(const float hz, const float amp, uint16_t duration_ms, float fade)
{
	// con_printf(CON_NORMAL, "rumble_left_high: hz = %f, amp = %f, duration_ms = %d, fade = %f", hz, amp, duration_ms, fade);
	const auto r_hz = rounded_freq(hz);
	const auto r_amp = rounded_amp(r_hz, amp);
	rumble.pending_value_left.freq_high = r_hz;
	rumble.pending_value_left.amp_high = r_amp;
	rumble.duration_high_left = duration_ms;
	rumble.stop_time_high_left = 0;
	rumble.fade_high_left = fade;
}

void rumble_right_high(const float hz, const float amp, uint16_t duration_ms, float fade)
{
	// con_printf(CON_NORMAL, "rumble_right_high: hz = %f, amp = %f, duration_ms = %d, fade = %f", hz, amp, duration_ms, fade);
	const auto r_hz = rounded_freq(hz);
	const auto r_amp = rounded_amp(r_hz, amp);
	rumble.pending_value_right.freq_high = r_hz;
	rumble.pending_value_right.amp_high = r_amp;
	rumble.duration_high_right = duration_ms;
	rumble.stop_time_high_right = 0;
	rumble.fade_high_right = fade;
}

void rumble_stop()
{
	// Stop only timerless rumble patterns,
	if (rumble.stop_time_low_left == 0 && rumble.duration_low_left == 0) {
		rumble.pending_value_left.freq_low = rumble.pending_value_left.amp_low = 0;
	}
	if (rumble.stop_time_low_right == 0 && rumble.duration_low_right == 0) {
		rumble.pending_value_right.freq_low = rumble.pending_value_right.amp_low = 0;
	}
	if (rumble.stop_time_high_left == 0 && rumble.duration_high_left == 0) {
		rumble.pending_value_left.freq_high = rumble.pending_value_left.amp_high = 0;
	}
	if (rumble.stop_time_high_right == 0 && rumble.duration_high_right == 0) {
		rumble.pending_value_right.freq_high = rumble.pending_value_right.amp_high = 0;
	}
}

}
