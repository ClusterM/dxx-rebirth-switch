/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */
#include "switch-head-tracking.h"

#if defined(__SWITCH__) && DXX_USE_OGL
#include "console.h"
#include "joy.h"
#include "game.h"
#include "playsave.h"
#include "switch-vr.h"
#include "vecmat.h"
#include <SDL_timer.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <utility>
extern "C" {
#include <switch/services/applet.h>
#include <switch/services/hid.h>
}

namespace dcx {
namespace {

constexpr uint64_t sample_gap_ms = 500;
constexpr uint64_t calibration_ms = 3000;
constexpr uint64_t calibration_timeout_ms = 15000;
constexpr float pi = std::numbers::pi_v<float>;
constexpr float rad_per_mdeg = pi / 180000;
constexpr float minimum_horizontal_view = .174f; // About 10 degrees from vertical.
#if defined(DXX_SWITCH_VR_IMU_RAW)
constexpr bool raw_imu_orientation = true;
#else
constexpr bool raw_imu_orientation = false;
#endif

struct orientation
{
	float x{}, y{}, z{}, w{1};

	orientation conjugate() const
	{
		return {-x, -y, -z, w};
	}

	orientation operator*(const orientation &r) const
	{
		return {
			w * r.x + x * r.w + y * r.z - z * r.y,
			w * r.y - x * r.z + y * r.w + z * r.x,
			w * r.z + x * r.y - y * r.x + z * r.w,
			w * r.w - x * r.x - y * r.y - z * r.z,
		};
	}
};

orientation yaw_rotation(const float angle)
{
	const auto half = angle * .5f;
	return {0, 0, std::sin(half), std::cos(half)};
}

struct view_heading
{
	float angle, horizontal;
};

view_heading heading(const orientation &pose)
{
	// Screen forward is device -Z. In the Z-up sensor frame the
	// level, zero-heading screen looks along +Y.
	const auto x = 2*(pose.x*pose.z + pose.w*pose.y);
	const auto y = 2*(pose.w*pose.x - pose.y*pose.z);
	return {std::atan2(x, y), std::sqrt(x*x + y*y)};
}

std::optional<orientation> read_orientation(const HidSevenSixAxisSensorState &state)
{
	// libnx exposes the floats as an opaque block. Verify the console
	// sensor ABI before decoding QuaternionX through QuaternionW.
	// https://switchbrew.org/wiki/HID_services#InitializeSevenSixAxisSensor
	static_assert(offsetof(HidSevenSixAxisSensorState, unk_x18) == 0x18);
	static_assert(sizeof(HidSevenSixAxisSensorState) == 0x40);
	const auto &v = state.unk_x18;
	const auto x = v[6], y = v[7], z = v[8], w = v[9];
	const auto norm2 = x*x + y*y + z*z + w*w;
	if (!std::isfinite(norm2) || norm2 < .25f || norm2 > 2.25f)
		return std::nullopt;
	const auto inverse_norm = 1.f / std::sqrt(norm2);
	return orientation{x * inverse_norm, y * inverse_norm, z * inverse_norm, w * inverse_norm};
}

using gravity_vector = std::array<float, 3>;

std::optional<orientation> read_acceleration(const HidSevenSixAxisSensorState &state)
{
	const auto &v = state.unk_x18; // AccelerationX through AccelerationZ, in g.
	const auto magnitude2 = v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
	if (!(magnitude2 >= .85f*.85f && magnitude2 <= 1.15f*1.15f))
		return std::nullopt;
	const auto inverse_magnitude = 1.f / std::sqrt(magnitude2);
	return orientation{v[0] * inverse_magnitude, v[1] * inverse_magnitude, v[2] * inverse_magnitude, 0};
}

void update_gravity(gravity_vector &filtered, bool &acquired, const orientation &acceleration,
	const orientation &raw, const uint64_t elapsed)
{
	const auto world = raw * acceleration * raw.conjugate();
	const gravity_vector measured{{world.x, world.y, world.z}};
	if (!acquired)
	{
		// The console quaternion starts near identity and can take
		// several seconds to settle. Use measured down while it converges.
		filtered = measured;
		acquired = measured[2] <= -.9962f; // cos(5 degrees) from down.
		return;
	}
	// Large differences from the fused down direction are likely to be
	// linear acceleration. Keep the last correction during those samples.
	if (measured[2] > -.9063f) // cos(25 degrees) from down.
		return;
	// Filter the residual in world space, so tracking a real head turn
	// does not wait for an average of the old device-space directions.
	const auto response = -std::expm1(-(elapsed / 350.f));
	for (unsigned i = 0; i != measured.size(); ++i)
		filtered[i] = std::lerp(filtered[i], measured[i], response);
}

orientation align_to_gravity(const orientation &raw, const gravity_vector &filtered, const bool preserve_heading)
{
	const auto [x, y, z] = filtered;
	// Shortest rotation taking the filtered vector to world down.
	const auto length = std::sqrt(x*x + y*y + z*z);
	const auto w = length - z;
	const auto norm2 = x*x + y*y + w*w;
	orientation level{1, 0, 0, 0}; // Half turn about X when down is reversed.
	if (norm2 > 1e-12f)
	{
		const auto inverse_norm = 1.f / std::sqrt(norm2);
		level = {-y * inverse_norm, x * inverse_norm, 0, w * inverse_norm};
	}
	const auto levelled = level * raw;
	if (!preserve_heading)
		return levelled;

	// Preserve the gyro heading. Fade the azimuth adjustment near the
	// poles, where the forward direction has no stable horizontal bearing.
	const auto before = heading(raw);
	const auto after = heading(levelled);
	const auto strength = std::clamp((std::min(before.horizontal, after.horizontal) -
		minimum_horizontal_view) / (.342f - minimum_horizontal_view), 0.f, 1.f);
	return yaw_rotation(std::remainder(before.angle - after.angle, 2 * pi) * strength) * levelled;
}

vms_matrix camera_rotation(const orientation &relative)
{
	// The console's positive Z points out of the display toward the user.
	// Descent's positive Z points into the scene. Reflect Z on both sides
	// of the relative rotation, then give the engine its three basis vectors.
	const auto x = -relative.x, y = -relative.y, z = relative.z, w = relative.w;
	return {
		{fl2f(1 - 2*(y*y + z*z)), fl2f(2*(x*y + w*z)), fl2f(2*(x*z - w*y))},
		{fl2f(2*(x*y - w*z)), fl2f(1 - 2*(x*x + z*z)), fl2f(2*(y*z + w*x))},
		{fl2f(2*(x*z + w*y)), fl2f(2*(y*z - w*x)), fl2f(1 - 2*(x*x + y*y))},
	};
}

struct rest_window
{
	orientation first;
	std::optional<uint64_t> start;

	bool update(const bool at_rest, const orientation &sample, const uint64_t now)
	{
		if (!at_rest)
		{
			start.reset();
			return false;
		}
		if (!start)
		{
			first = sample;
			start = now;
		}
		return true;
	}

	std::optional<float> bias(const orientation &sample, const uint64_t elapsed) const
	{
		const auto delta = sample * first.conjugate();
		// The fused sensor frame is Z-up. Extract the twist about its
		// vertical so the correction does not fight the native tilt fusion.
		const auto yaw = std::remainder(2 * std::atan2(delta.z, delta.w), 2 * pi);
		const auto rate = yaw * 1000 / (elapsed * rad_per_mdeg);
		// A measurable tilt or too much yaw means the console was moved.
		if (delta.x*delta.x + delta.y*delta.y > .000019f ||
			std::abs(rate) > switch_vr_max_gyro_bias_mdeg_per_second)
			return std::nullopt;
		return rate;
	}
};

struct sensor_session
{
	bool started{}, reported_missing{}, gravity_acquired{};
	Result last_start_error{};
	uint64_t retry_at{}, last_sample_at{};
	uint64_t horizon_hint_until{};
	uint64_t sampling_number{}, timestamp{}, context{};
	std::optional<orientation> corrected;
	std::optional<float> reference_yaw;
	gravity_vector gravity{};
	std::optional<vms_matrix> pose;
	float yaw_correction{};
};

sensor_session sensor;
bool flight_tracking{};
std::optional<uint64_t> calibration_start;
rest_window manual_rest;
switch_gyro_calibration_progress calibration_progress{};

bool can_sample()
{
	return appletGetOperationMode() == AppletOperationMode_Handheld &&
		appletGetFocusState() == AppletFocusState_InFocus;
}

bool tracking_enabled()
{
	return ::PlayerCfg.VRKitStereoscopic3D && ::PlayerCfg.VRKitCalibration.head_tracking;
}

bool start_sensor(const uint64_t now)
{
	if (sensor.started)
		return true;
	if (now < sensor.retry_at)
		return false;
	const auto init = hidInitializeSevenSixAxisSensor();
	const auto rc = R_FAILED(init) ? init : hidStartSevenSixAxisSensor();
	if (R_FAILED(rc))
	{
		if (R_SUCCEEDED(init))
			hidFinalizeSevenSixAxisSensor();
		if (sensor.last_start_error != rc)
			con_printf(CON_NORMAL, "Switch VR head tracking: console IMU %s failed (%#x)",
				R_FAILED(init) ? "initialization" : "start", rc);
		sensor.last_start_error = rc;
		sensor.retry_at = now + 2000;
		return false;
	}
	sensor.started = true;
	sensor.last_sample_at = now;
	return true;
}

void reset_sensor_orientation()
{
	sensor.corrected.reset();
	sensor.gravity_acquired = false;
	sensor.yaw_correction = 0;
	sensor.reference_yaw.reset();
	sensor.horizon_hint_until = 0;
	manual_rest.start.reset();
}

void update_camera_pose(const orientation &corrected)
{
	if (!sensor.reference_yaw)
	{
		const auto view = heading(corrected);
		if (view.horizontal >= minimum_horizontal_view)
			sensor.reference_yaw = view.angle;
	}
	if (!sensor.reference_yaw && !raw_imu_orientation)
		return;
	// Turn the Z-up sensor frame into the upright landscape screen frame.
	// The raw test can show tilt before a heading is available.
	constexpr float half_sqrt_two = std::numbers::sqrt2_v<float> / 2;
	constexpr orientation from_world{-half_sqrt_two, 0, 0, half_sqrt_two};
	sensor.pose = camera_rotation(from_world * yaw_rotation(-sensor.reference_yaw.value_or(0.f)) * corrected);
}

std::optional<orientation> poll_sensor(const uint64_t now)
{
	if (!start_sensor(now))
		return std::nullopt;

	HidSevenSixAxisSensorState state{};
	size_t count{};
	const auto rc = hidGetSevenSixAxisSensorStates(&state, 1, &count);
	const bool fresh = R_SUCCEEDED(rc) && count && (state.sampling_number != sensor.sampling_number ||
		state.timestamp0 != sensor.timestamp || state.unk_x10 != sensor.context);
	const auto raw = fresh ? read_orientation(state) : std::nullopt;
	const auto elapsed = now - sensor.last_sample_at;
	if (!raw)
	{
		if (elapsed >= sample_gap_ms && !std::exchange(sensor.reported_missing, true))
		{
			reset_sensor_orientation();
			sensor.pose.reset();
			con_puts(CON_NORMAL, "Switch VR head tracking: no fresh console IMU orientation");
		}
		return std::nullopt;
	}

	// A level load can interrupt polling while the console IMU keeps
	// running. Keep its gravity estimate when the stream is continuous.
	if (state.unk_x10 != sensor.context || state.timestamp0 < sensor.timestamp)
		reset_sensor_orientation();
	sensor.sampling_number = state.sampling_number;
	sensor.timestamp = state.timestamp0;
	sensor.context = state.unk_x10;
	sensor.last_sample_at = now;
	sensor.reported_missing = false;

	auto corrected = *raw;
	if constexpr (!raw_imu_orientation)
	{
		if (sensor.corrected)
			sensor.yaw_correction = std::remainder(sensor.yaw_correction -
				::PlayerCfg.VRKitCalibration.gyro_bias_mdeg_per_second * rad_per_mdeg * elapsed / 1000.f, 2 * pi);
		const auto acceleration = read_acceleration(state);
		if (acceleration)
		{
			// A single sample cannot stand in for a blocking level load.
			update_gravity(sensor.gravity, sensor.gravity_acquired, *acceleration, *raw,
				elapsed < sample_gap_ms ? elapsed : 0);
		}
		else if (!sensor.gravity_acquired)
			return std::nullopt;
		corrected = yaw_rotation(sensor.yaw_correction) * align_to_gravity(*raw, sensor.gravity, sensor.gravity_acquired);
	}
	sensor.corrected = corrected;
	// Menus use the pose too, so the heading carries into and out of a level.
	update_camera_pose(corrected);
	return raw;
}

}

void switch_head_tracking_suspend()
{
	if (sensor.started)
	{
		hidStopSevenSixAxisSensor();
		hidFinalizeSevenSixAxisSensor();
	}
	sensor = {};
	manual_rest = {};
}

void switch_head_tracking_center_on_next_sample()
{
	sensor.reference_yaw.reset();
	sensor.pose.reset();
	sensor.horizon_hint_until = 0;
}

void switch_head_tracking_update(const bool flight)
{
	flight_tracking = flight;
	if (calibration_start)
		return;
	if (!tracking_enabled() || !can_sample())
	{
		switch_head_tracking_suspend();
		return;
	}
	poll_sensor(SDL_GetTicks64());
}

void switch_head_tracking_update_menu()
{
	const auto game = ::dsx::Game_wind;
	if (!game || !game->is_visible())
	{
		switch_head_tracking_update(false);
		// The game window sets the rotation itself while it is drawn.
		switch_vr_set_interface_rotation(switch_head_tracking_interface_pose());
	}
}

const vms_matrix *switch_head_tracking_pose()
{
	return flight_tracking && !calibration_start && sensor.pose ? &*sensor.pose : nullptr;
}

const vms_matrix *switch_head_tracking_interface_pose()
{
	return !calibration_start && sensor.pose ? &*sensor.pose : nullptr;
}

const vms_matrix *switch_head_tracking_latest_pose()
{
	if (calibration_start || !sensor.started || !tracking_enabled() || !can_sample())
		return nullptr;
	poll_sensor(SDL_GetTicks64());
	return sensor.pose ? &*sensor.pose : nullptr;
}

bool switch_head_tracking_recenter_from_menu()
{
	// The game window centers with its own message.
	const auto front = window_get_front();
	if (!sensor.started || calibration_start || !front || front == ::dsx::Game_wind)
		return false;
	if (!switch_controller_take_minus_combo())
		return false;
	switch_head_tracking_recenter();
	return true;
}

switch_head_tracking_recenter_result switch_head_tracking_recenter()
{
	using result = switch_head_tracking_recenter_result;
	const auto now = SDL_GetTicks64();
	if (!sensor.corrected || now - sensor.last_sample_at >= sample_gap_ms)
	{
		con_puts(CON_NORMAL, "Switch VR head tracking: recenter unavailable");
		return result::unavailable;
	}
	const auto view = heading(*sensor.corrected);
	if (view.horizontal < minimum_horizontal_view)
	{
		sensor.horizon_hint_until = now + 2000;
		con_puts(CON_NORMAL, "Switch VR head tracking: recenter skipped near vertical");
		return result::near_vertical;
	}
	sensor.horizon_hint_until = 0;
	sensor.reference_yaw = view.angle;
	update_camera_pose(*sensor.corrected);
	con_puts(CON_NORMAL, "Switch VR head tracking: recentered heading");
	return result::centered;
}

bool switch_head_tracking_horizon_hint()
{
	return flight_tracking && SDL_GetTicks64() < sensor.horizon_hint_until;
}

void switch_head_tracking_begin_calibration()
{
	calibration_start = SDL_GetTicks64();
	calibration_progress = {switch_gyro_calibration_phase::waiting};
	manual_rest = {};
	con_puts(CON_NORMAL, "Switch VR head tracking: calibrating console IMU at rest");
}

switch_gyro_calibration_progress switch_head_tracking_poll_calibration()
{
	using phase = switch_gyro_calibration_phase;
	if (!calibration_start || (calibration_progress.phase != phase::waiting &&
		calibration_progress.phase != phase::sampling))
		return calibration_progress;

	const auto now = SDL_GetTicks64();
	if (!can_sample())
		return calibration_progress = {phase::unavailable};
	if (now - *calibration_start >= calibration_timeout_ms)
	{
		const bool available = sensor.corrected.has_value();
		con_printf(CON_NORMAL, "Switch VR head tracking: calibration %s",
			available ? "timed out" : "has no console IMU samples");
		return calibration_progress = {available ? phase::timed_out : phase::unavailable};
	}

	const auto sample = poll_sensor(now);
	if (!sample)
	{
		if (!sensor.started)
			return calibration_progress = {phase::unavailable};
		if (!manual_rest.start)
			calibration_progress = {phase::waiting};
		return calibration_progress;
	}
	if (!raw_imu_orientation && !sensor.gravity_acquired)
		return calibration_progress = {phase::waiting};
	bool at_rest{};
	const auto at_rest_result = hidIsSevenSixAxisSensorAtRest(&at_rest);
	if (!manual_rest.update(R_SUCCEEDED(at_rest_result) && at_rest, *sample, now))
		return calibration_progress = {phase::waiting};
	const auto elapsed = now - *manual_rest.start;
	if (elapsed < calibration_ms)
		return calibration_progress = {phase::sampling, static_cast<unsigned>(elapsed * 100 / calibration_ms)};
	if (const auto bias = manual_rest.bias(*sample, elapsed))
	{
		const auto rounded = std::lround(*bias);
		::PlayerCfg.VRKitCalibration.gyro_bias_mdeg_per_second = rounded;
		con_printf(CON_NORMAL, "Switch VR head tracking: calibrated yaw bias %+ld mdeg/s", rounded);
		return calibration_progress = {phase::saved, 100};
	}
	manual_rest.start.reset();
	return calibration_progress = {phase::waiting};
}

void switch_head_tracking_end_calibration()
{
	calibration_start.reset();
	manual_rest = {};
	if (!tracking_enabled() || !can_sample())
		switch_head_tracking_suspend();
}

}
#endif
