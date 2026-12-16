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

#include <SDL.h>
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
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

void select_controller(const unsigned slot, const connections devices)
{
	active_slot = slot;
	active_style = padGetStyleSet(&pads[slot]);
	acknowledged_connections = devices.connected;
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

picker_result show_controller_picker()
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

void run_picker(void *const arg)
{
	const std::unique_ptr<picker_task> task{static_cast<picker_task *>(arg)};
	(*task)();
}

Result start_picker()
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

void finish_picker()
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
	if (!window_get_front() || appletGetFocusState() != AppletFocusState_InFocus)
		return;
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
	if (!CGameArg.CtlNoJoystick)
		queue_controller_input(pads[*active_slot]);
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

}
