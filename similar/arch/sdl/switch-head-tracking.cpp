/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */
#include "switch-head-tracking.h"

#if defined(__SWITCH__) && DXX_USE_OGL
#include "args.h"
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
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <ctime>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <physfs.h>
extern "C" {
#include <switch/arm/counter.h>
#include <switch/runtime/hosversion.h>
#include <switch/services/applet.h>
#include <switch/services/hid.h>
}

/* The console IMU (SevenSixAxisSensor) delivers 1000 samples per second.
 * Each sample holds acceleration in g, angular velocity in turns per second
 * with the firmware's bias estimate already subtracted, and the firmware's
 * fused quaternion, all in the console's own axes. The firmware quaternion
 * starts at identity and takes about three seconds to find gravity, so the
 * tracker integrates the angular velocity itself from an accelerometer start,
 * corrects tilt slowly from the accelerometer, and predicts the pose for the
 * moment the frame is shown. The heading depends only on the gyro bias. The
 * firmware keeps re-estimating it, also while the head moves, where its
 * estimate wanders by tenths of a degree per second. Once the player has
 * calibrated, the tracker adds the firmware estimate back and subtracts the
 * bias measured while the console lay still. The bias changes with
 * temperature, so the calibration lasts until the game exits.
 */

namespace dcx {
namespace {

constexpr uint64_t sample_gap_ms = 500;
constexpr float pi = std::numbers::pi_v<float>;
constexpr float minimum_horizontal_view = .174f; // About 10 degrees from vertical.
// Tilt correction from the accelerometer: fast just after the start, then slow
// enough that head accelerations barely move the horizon.
constexpr float settle_seconds = .5f;
constexpr float settle_time_constant = .2f;
constexpr float tilt_time_constant = 2;
constexpr float acceleration_tolerance = .1f; // g
constexpr float max_tilt_correction = .349f; // 20 degrees.
constexpr unsigned tilt_reacquire_samples = 2000;
// From the swap to the light reaching the eye. Tuned by eye on an OLED
// console: 15 ms felt comfortable and more made no visible difference.
constexpr float display_latency = .02f;
constexpr float max_prediction_seconds = .06f;
// Gyro calibration: the console must lie still this long, with no sample
// further than these limits from the first one.
constexpr float calibration_seconds = 3;
constexpr uint64_t calibration_timeout_ms = 20000;
constexpr float still_rate_tolerance = .005f; // rad/s, about 0.3 degrees per second.
constexpr float still_acceleration_tolerance = .02f; // g
constexpr float rad_per_mdeg = pi / 180000;
constexpr long max_gyro_bias_mdeg_per_second = 5000;
#if defined(DXX_SWITCH_VR_IMU_RAW)
constexpr bool raw_imu_orientation = true;
#else
constexpr bool raw_imu_orientation = false;
#endif

using vec3 = std::array<float, 3>;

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

	orientation normalized() const
	{
		const auto inverse_norm = 1.f / std::sqrt(x*x + y*y + z*z + w*w);
		return {x * inverse_norm, y * inverse_norm, z * inverse_norm, w * inverse_norm};
	}
};

vec3 rotate(const orientation &q, const vec3 &v)
{
	const auto r = q * orientation{v[0], v[1], v[2], 0} * q.conjugate();
	return {{r.x, r.y, r.z}};
}

float length(const vec3 &v)
{
	return std::sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
}

// The rotation by angular velocity `rate` (rad/s) over `seconds`.
orientation rotation_over(const vec3 &rate, const float seconds)
{
	const auto speed = length(rate);
	const auto half = .5f * speed * seconds;
	const auto scale = speed > 1e-9f ? std::sin(half) / speed : .5f * seconds;
	return {rate[0] * scale, rate[1] * scale, rate[2] * scale, std::cos(half)};
}

orientation yaw_rotation(const float angle)
{
	const auto half = angle * .5f;
	return {0, 0, std::sin(half), std::cos(half)};
}

// A turn about the level frame's X axis, which points right of the heading.
orientation pitch_rotation(const float angle)
{
	const auto half = angle * .5f;
	return {std::sin(half), 0, 0, std::cos(half)};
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
	// libnx exposes the floats as an opaque block: AccelerationX..Z,
	// AngularVelocityX..Z and QuaternionX..W.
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

vec3 read_acceleration(const HidSevenSixAxisSensorState &state)
{
	const auto &v = state.unk_x18;
	return {{v[0], v[1], v[2]}};
}

// The firmware's angular velocity in rad/s, with its bias estimate added.
vec3 read_rate(const HidSevenSixAxisSensorState &state)
{
	const auto &v = state.unk_x18;
	constexpr float rad_per_turn = 2 * pi;
	return {{v[3] * rad_per_turn, v[4] * rad_per_turn, v[5] * rad_per_turn}};
}

// The rotation that takes measured down `u` (unit, console axes) to world down.
orientation level_from_down(const vec3 &u)
{
	const auto [x, y, z] = u;
	const auto w = 1 - z;
	const auto norm2 = x*x + y*y + w*w;
	if (norm2 < 1e-12f)
		return {1, 0, 0, 0}; // Half turn about X when down is reversed.
	const auto inverse_norm = 1.f / std::sqrt(norm2);
	return {-y * inverse_norm, x * inverse_norm, 0, w * inverse_norm};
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

/* IMU research trace, enabled with -debug. Writes every console IMU
 * sample, every poll with the tracker state, and every frame boundary to
 * saves/imu-YYYYMMDD-HHMMSS.csv for offline analysis. Row types:
 *   I,<now_ns>,<key>,<value...>    session information
 *   S,<poll_ns>,<sampling_number>,<timestamp0>,<unk_x10>,<f0>..<f9>
 *   P,<start_ns>,<read_ns>,<end_ns>,<caller>,<flight>,<returned>,<new>,
 *     <first_sn>,<min_sn>,<max_sn>,<pose>,<fw_at_rest>,<fw_fusion_error>,
 *     <fw_bias_x>,<fw_bias_y>,<fw_bias_z>,<settling>,<qx>,<qy>,<qz>,<qw>,
 *     <rate_x>,<rate_y>,<rate_z>,<age_ms>,<horizon_ms>,
 *     <reference_yaw>,<render_to_warp_ms>
 *   B,<now_ns>                      a frame began, just after the swap
 *   E,<now_ns>,<event>              recenter, level-load reset, suspend
 *   X,<now_ns>,<bytes>,<write_ns>   the trace buffer was written to the card
 * Times are armGetSystemTick in nanoseconds, rates in rad/s. The buffer is
 * written when it fills, when tracking stops and at exit, so the writes
 * rarely stall a frame.
 */
constexpr std::size_t trace_flush_bytes = 32u << 20;
constexpr std::size_t trace_limit_bytes = 512u << 20;

uint64_t now_ns()
{
	return armTicksToNs(armGetSystemTick());
}

struct imu_trace
{
	std::FILE *file{};
	std::string buffer;
	std::size_t written{};
	bool opened{}, stopped{};
	uint64_t last_logged_sn{};
	bool any_logged{};

	~imu_trace()
	{
		close();
	}
	bool enabled()
	{
		if (stopped || CGameArg.DbgVerbose < CON_DEBUG)
			return false;
		if (!opened)
			open();
		return file;
	}
	void open()
	{
		opened = true;
		const auto dir = PHYSFS_getWriteDir();
		if (!dir)
		{
			stopped = true;
			return;
		}
		const auto t = std::time(nullptr);
		std::tm tm{};
		localtime_r(&t, &tm);
		char name[32];
		std::strftime(name, sizeof(name), "imu-%Y%m%d-%H%M%S.csv", &tm);
		std::string path{dir};
		if (!path.empty() && path.back() != '/')
			path += '/';
		path += name;
		file = std::fopen(path.c_str(), "wb");
		if (!file)
		{
			stopped = true;
			con_printf(CON_NORMAL, "Switch VR head tracking: cannot create IMU trace %s", path.c_str());
			return;
		}
		con_printf(CON_NORMAL, "Switch VR head tracking: writing IMU trace to %s", path.c_str());
		buffer.reserve(trace_flush_bytes + 4096);
		const auto hos = hosversionGet();
		row("I,%llu,hos,%u.%u.%u\n", ns(), HOSVER_MAJOR(hos), HOSVER_MINOR(hos), HOSVER_MICRO(hos));
		row("I,%llu,sdl_ticks_ms,%llu\n", ns(), static_cast<unsigned long long>(SDL_GetTicks64()));
		row("I,%llu,tick_freq,%llu\n", ns(), static_cast<unsigned long long>(armGetSystemTickFreq()));
	}
	static unsigned long long ns()
	{
		return now_ns();
	}
	[[gnu::format(printf, 2, 3)]]
	void row(const char *format, ...)
	{
		char line[512];
		va_list args;
		va_start(args, format);
		const auto n = std::vsnprintf(line, sizeof(line), format, args);
		va_end(args);
		if (n > 0)
			buffer.append(line, std::min<std::size_t>(n, sizeof(line) - 1));
		if (buffer.size() >= trace_flush_bytes)
			flush();
	}
	void flush()
	{
		if (!file || buffer.empty())
			return;
		const auto start = now_ns();
		const auto size = buffer.size();
		std::fwrite(buffer.data(), 1, size, file);
		std::fflush(file);
		buffer.clear();
		written += size;
		char line[96];
		const auto n = std::snprintf(line, sizeof(line), "X,%llu,%zu,%llu\n", ns(), size,
			static_cast<unsigned long long>(now_ns() - start));
		buffer.append(line, n);
		if (written >= trace_limit_bytes)
		{
			con_puts(CON_NORMAL, "Switch VR head tracking: IMU trace size limit reached");
			close();
			stopped = true;
		}
	}
	void close()
	{
		if (!file)
			return;
		std::fwrite(buffer.data(), 1, buffer.size(), file);
		buffer.clear();
		std::fclose(file);
		file = nullptr;
	}
	void event(const char *what)
	{
		// Only into a trace that a started sensor has opened.
		if (file && enabled())
			row("E,%llu,%s\n", ns(), what);
	}
};

imu_trace trace;

struct sensor_session
{
	bool started{}, reported_missing{};
	Result last_start_error{};
	uint64_t retry_at{}, last_sample_at{};
	uint64_t horizon_hint_until{};

	// The previous sample of the stream.
	bool have_sample{};
	uint64_t sampling_number{}, timestamp{}, context{};
	orientation firmware;

	// The fused orientation, console axes to the Z-up world.
	std::optional<orientation> attitude;
	uint64_t settle_until{};
	unsigned tilt_rejected{};
	vec3 rate{}; // Latest angular velocity, rad/s.

	// Sensor timestamps run on their own clock: system time minus this
	// offset, tracked as the smallest difference seen.
	std::optional<int64_t> clock_offset;
	uint64_t clock_offset_at{};
	float render_to_warp{.008f};
	std::optional<uint64_t> frame_poll_at;
	float age{}, horizon{};

	std::optional<float> reference_yaw;
	std::optional<uint64_t> auto_center_at;
	std::optional<vms_matrix> pose;
};

sensor_session sensor;
bool flight_tracking{};

// Samples of the bias-free gyro rate while the console lies still.
struct rest_window
{
	unsigned samples{};
	uint64_t start{}, last{};
	vec3 reference_rate{}, reference_acceleration{}, sum{};

	void add(const HidSevenSixAxisSensorState &state, const vec3 &rate)
	{
		const auto acceleration = read_acceleration(state);
		bool still = samples && state.timestamp0 - last < 50'000'000;
		for (std::size_t i = 0; still && i != 3; ++i)
			still = std::abs(rate[i] - reference_rate[i]) < still_rate_tolerance &&
				std::abs(acceleration[i] - reference_acceleration[i]) < still_acceleration_tolerance;
		if (!still)
		{
			samples = 0;
			sum = {};
			start = state.timestamp0;
			reference_rate = rate;
			reference_acceleration = acceleration;
		}
		for (std::size_t i = 0; i != 3; ++i)
			sum[i] += rate[i];
		++samples;
		last = state.timestamp0;
	}
	float seconds() const
	{
		return samples ? (last - start) * 1e-9f : 0;
	}
};

std::optional<uint64_t> calibration_start;
rest_window calibration_rest;
// The calibrated gyro bias, mdeg/s in the console's axes, kept until exit.
std::optional<std::array<int16_t, 3>> gyro_bias;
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
	const auto bias = gyro_bias.value_or(std::array<int16_t, 3>{});
	if (gyro_bias)
		con_printf(CON_NORMAL, "Switch VR head tracking: console IMU started, calibrated gyro bias %+d %+d %+d mdeg/s",
			bias[0], bias[1], bias[2]);
	else
		con_puts(CON_NORMAL, "Switch VR head tracking: console IMU started, firmware gyro bias estimate");
	if (trace.enabled())
		trace.row("I,%llu,sensor_start,display_latency_ms,%g,gyro_calibrated,%d,%d,%d,%d\n", trace.ns(),
			display_latency * 1e3f, gyro_bias.has_value(), bias[0], bias[1], bias[2]);
	return true;
}

void reset_sensor_orientation()
{
	sensor.have_sample = false;
	sensor.attitude.reset();
	sensor.tilt_rejected = 0;
	sensor.rate = {};
	sensor.clock_offset.reset();
	sensor.reference_yaw.reset();
	sensor.horizon_hint_until = 0;
}

void correct_tilt(orientation &attitude, const vec3 &acceleration, const float seconds, const uint64_t timestamp)
{
	const auto magnitude = length(acceleration);
	if (!(std::abs(magnitude - 1) < acceleration_tolerance))
		return;
	const bool settling = timestamp < sensor.settle_until;
	const auto m = rotate(attitude, {{acceleration[0] / magnitude, acceleration[1] / magnitude, acceleration[2] / magnitude}});
	// Measured down in the world. Turn it toward -Z about a horizontal
	// axis, so the correction never changes the heading.
	const auto horizontal = std::hypot(m[0], m[1]);
	const auto angle = std::atan2(horizontal, -m[2]);
	if (!settling && angle > max_tilt_correction)
	{
		// Long enough that it cannot be a head movement: start over.
		if (++sensor.tilt_rejected >= tilt_reacquire_samples)
		{
			sensor.settle_until = timestamp + static_cast<uint64_t>(settle_seconds * 1e9f);
			trace.event("tilt_reacquire");
		}
		return;
	}
	sensor.tilt_rejected = 0;
	if (horizontal < 1e-7f)
		return;
	const auto step = angle * std::min(1.f, seconds / (settling ? settle_time_constant : tilt_time_constant));
	const auto scale = std::sin(.5f * step) / horizontal;
	attitude = (orientation{-m[1] * scale, m[0] * scale, 0, std::cos(.5f * step)} * attitude).normalized();
}

/* Feed one new sample of the stream into the fused orientation.
 * `correction`, in rad/s, replaces the firmware's bias estimate.
 */
void integrate(const HidSevenSixAxisSensorState &state, const orientation &firmware, const std::optional<vec3> &correction)
{
	const auto acceleration = read_acceleration(state);
	sensor.rate = read_rate(state);
	if (correction)
		for (std::size_t i = 0; i != 3; ++i)
			sensor.rate[i] -= (*correction)[i];

	float seconds = .001f;
	if (!sensor.attitude)
	{
		const auto magnitude = length(acceleration);
		if (std::abs(magnitude - 1) < .15f)
		{
			sensor.attitude = level_from_down({{acceleration[0] / magnitude, acceleration[1] / magnitude, acceleration[2] / magnitude}});
			sensor.settle_until = state.timestamp0 + static_cast<uint64_t>(settle_seconds * 1e9f);
			sensor.tilt_rejected = 0;
		}
	}
	else if (sensor.have_sample && state.sampling_number == sensor.sampling_number + 1)
	{
		seconds = std::clamp((state.timestamp0 - sensor.timestamp) * 1e-9f, 0.f, .005f);
		*sensor.attitude = (*sensor.attitude * rotation_over(sensor.rate, seconds)).normalized();
	}
	else if (sensor.have_sample)
		// Samples were lost while a frame or a level load took too long.
		// The firmware quaternion carries the rotation across the gap.
		*sensor.attitude = (*sensor.attitude * (sensor.firmware.conjugate() * firmware)).normalized();
	if (sensor.attitude)
		correct_tilt(*sensor.attitude, acceleration, seconds, state.timestamp0);

	sensor.have_sample = true;
	sensor.sampling_number = state.sampling_number;
	sensor.timestamp = state.timestamp0;
	sensor.context = state.unk_x10;
	sensor.firmware = firmware;
}

/* Turn the forward heading toward the view at a fixed slow rate. A player
 * who mostly looks ahead then cancels a slow gyro drift without noticing.
 */
void auto_center()
{
	const auto last = std::exchange(sensor.auto_center_at, sensor.timestamp);
	const unsigned speed = ::PlayerCfg.VRKitCalibration.head_tracking_auto_center;
	if (!speed || calibration_start || !last || sensor.timestamp <= *last || !sensor.attitude || !sensor.reference_yaw)
		return;
	const auto view = heading(*sensor.attitude);
	if (view.horizontal < minimum_horizontal_view)
		return;
	// Weighted by how level the view is: the heading of a steep view is unsteady.
	constexpr float rad_per_degree_minute = pi / (180 * 60);
	const auto step = speed * rad_per_degree_minute * std::min((sensor.timestamp - *last) * 1e-9f, .1f) * view.horizontal;
	const auto offset = std::remainder(view.angle - *sensor.reference_yaw, 2 * pi);
	sensor.reference_yaw = std::remainder(*sensor.reference_yaw + std::clamp(offset, -step, step), 2 * pi);
}

void update_camera_pose(const orientation &current, const orientation &shown)
{
	if (!sensor.reference_yaw)
	{
		const auto view = heading(current);
		if (view.horizontal >= minimum_horizontal_view)
			sensor.reference_yaw = view.angle;
	}
	if (!sensor.reference_yaw && !raw_imu_orientation)
		return;
	// Turn the Z-up sensor frame into the upright landscape screen frame.
	// The raw test can show tilt before a heading is available.
	constexpr float half_sqrt_two = std::numbers::sqrt2_v<float> / 2;
	constexpr orientation from_world{-half_sqrt_two, 0, 0, half_sqrt_two};
	// A reclined seat tilts the forward view up by the recline angle.
	constexpr float rad_per_degree = pi / 180;
	const auto recline = ::PlayerCfg.VRKitCalibration.head_tracking_recline * rad_per_degree;
	sensor.pose = camera_rotation(from_world * pitch_rotation(-recline) * yaw_rotation(-sensor.reference_yaw.value_or(0.f)) * shown);
}

/* Read every buffered sample newer than the last one and update the pose.
 * `caller` is 'f' for a flight frame, 'm' for a frame outside flight,
 * 'w' for the turn applied just before the lens pass and 'c' for the gyro
 * calibration.
 */
std::optional<orientation> poll_sensor(const uint64_t now, const char caller)
{
	if (!start_sensor(now))
		return std::nullopt;

	const auto start = now_ns();
	std::array<HidSevenSixAxisSensorState, 0x21> states{};
	std::size_t count{};
	const auto rc = hidGetSevenSixAxisSensorStates(states.data(), states.size(), &count);
	const auto read = now_ns();
	const auto returned = R_SUCCEEDED(rc) ? std::min(count, states.size()) : 0;
	std::array<const HidSevenSixAxisSensorState *, 0x21> order{};
	for (std::size_t i = 0; i != returned; ++i)
		order[i] = &states[i];
	std::sort(order.begin(), order.begin() + returned, [](auto a, auto b) {
		return a->sampling_number < b->sampling_number;
	});
	const bool tracing = trace.enabled();
	/* The firmware subtracts its own bias estimate from every rate. The
	 * calibration measures the rate without it, and a calibrated bias
	 * replaces it.
	 */
	std::optional<vec3> firmware_bias;
	if (calibration_start || gyro_bias || tracing)
	{
		UtilFloat3 bias{};
		if (R_SUCCEEDED(hidGetGyroBias(&bias)))
			firmware_bias = vec3{{bias.value[0], bias.value[1], bias.value[2]}};
	}
	std::optional<vec3> correction;
	if (firmware_bias && gyro_bias && !calibration_start)
	{
		const auto &bias = *gyro_bias;
		correction = vec3{{(*firmware_bias)[0] + bias[0] * rad_per_mdeg, (*firmware_bias)[1] + bias[1] * rad_per_mdeg,
			(*firmware_bias)[2] + bias[2] * rad_per_mdeg}};
	}
	// The buffer also returns samples already integrated, so judge the
	// stream by its newest sample. A level load can interrupt polling while
	// the console IMU keeps running: keep the orientation when the stream
	// is continuous.
	if (sensor.have_sample && returned)
	{
		const auto &newest = *order[returned - 1];
		if (newest.unk_x10 != sensor.context || newest.sampling_number < sensor.sampling_number ||
			(newest.sampling_number > sensor.sampling_number && newest.timestamp0 < sensor.timestamp))
		{
			trace.event("stream_reset");
			reset_sensor_orientation();
		}
	}
	unsigned fresh{};
	for (std::size_t i = 0; i != returned; ++i)
	{
		const auto &state = *order[i];
		if (tracing && (!trace.any_logged || state.sampling_number > trace.last_logged_sn))
		{
			const auto &f = state.unk_x18;
			trace.row("S,%llu,%llu,%llu,%llu,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g\n",
				static_cast<unsigned long long>(read), static_cast<unsigned long long>(state.sampling_number),
				static_cast<unsigned long long>(state.timestamp0), static_cast<unsigned long long>(state.unk_x10),
				f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9]);
			trace.last_logged_sn = state.sampling_number;
			trace.any_logged = true;
		}
		if (sensor.have_sample && state.sampling_number <= sensor.sampling_number)
			continue;
		const auto firmware = read_orientation(state);
		if (!firmware)
			continue;
		if constexpr (raw_imu_orientation)
		{
			sensor.attitude = *firmware;
			sensor.have_sample = true;
			sensor.sampling_number = state.sampling_number;
			sensor.timestamp = state.timestamp0;
			sensor.context = state.unk_x10;
		}
		else
			integrate(state, *firmware, correction);
		if (calibration_start && firmware_bias)
		{
			auto rate = read_rate(state);
			for (std::size_t i = 0; i != 3; ++i)
				rate[i] -= (*firmware_bias)[i];
			calibration_rest.add(state, rate);
		}
		++fresh;
	}

	if (!fresh)
	{
		if (now - sensor.last_sample_at >= sample_gap_ms && !std::exchange(sensor.reported_missing, true))
		{
			trace.event("samples_missing");
			reset_sensor_orientation();
			sensor.pose.reset();
			con_puts(CON_NORMAL, "Switch VR head tracking: no fresh console IMU orientation");
		}
		if (sensor.reported_missing)
			return std::nullopt;
	}
	else
	{
		sensor.last_sample_at = now;
		sensor.reported_missing = false;
		const auto observed = static_cast<int64_t>(read) - static_cast<int64_t>(sensor.timestamp);
		// Let the offset rise by 10 us per second so the two clocks may drift.
		sensor.clock_offset = sensor.clock_offset
			? std::min(*sensor.clock_offset + static_cast<int64_t>((read - sensor.clock_offset_at) / 100000), observed)
			: observed;
		sensor.clock_offset_at = read;
	}
	if (!sensor.attitude)
		return std::nullopt;
	if (fresh)
		auto_center();

	// Predict the pose for when the frame reaches the eye: the age of the
	// newest sample, the display latency, and for a frame drawn now, the
	// time until the turn before the lens pass.
	if (caller == 'w')
	{
		if (sensor.frame_poll_at && read - *sensor.frame_poll_at < 50'000'000)
			sensor.render_to_warp = std::lerp(sensor.render_to_warp, (read - *sensor.frame_poll_at) * 1e-9f, .05f);
		sensor.frame_poll_at.reset();
	}
	else
		sensor.frame_poll_at = read;
	sensor.age = sensor.clock_offset
		? std::clamp((static_cast<int64_t>(now_ns()) - static_cast<int64_t>(sensor.timestamp) - *sensor.clock_offset) * 1e-9f, 0.f, .1f)
		: 0;
	sensor.horizon = raw_imu_orientation ? 0 : std::min(max_prediction_seconds,
		sensor.age + display_latency + (caller == 'w' ? 0 : sensor.render_to_warp));
	const auto shown = *sensor.attitude * rotation_over(sensor.rate, sensor.horizon);
	// Menus use the pose too, so the heading carries into and out of a level.
	update_camera_pose(*sensor.attitude, shown);

	if (tracing)
	{
		bool at_rest{};
		const auto at_rest_rc = hidIsSevenSixAxisSensorAtRest(&at_rest);
		std::array<float, 4> fusion_error{};
		const auto fusion_rc = hidGetSensorFusionError(fusion_error.data());
		const auto &q = *sensor.attitude;
		trace.row("P,%llu,%llu,%llu,%c,%d,%zu,%u,%llu,%llu,%llu,%d,%d,%.7g,%.7g,%.7g,%.7g,%d,"
			"%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.4f,%.4f,%.7g,%.4f\n",
			static_cast<unsigned long long>(start), static_cast<unsigned long long>(read),
			static_cast<unsigned long long>(now_ns()), caller, flight_tracking, returned, fresh,
			static_cast<unsigned long long>(returned ? states[0].sampling_number : 0),
			static_cast<unsigned long long>(returned ? order[0]->sampling_number : 0),
			static_cast<unsigned long long>(returned ? order[returned - 1]->sampling_number : 0),
			sensor.pose.has_value(), R_SUCCEEDED(at_rest_rc) ? at_rest : -1,
			R_SUCCEEDED(fusion_rc) ? fusion_error[0] : -1.f,
			firmware_bias ? (*firmware_bias)[0] : NAN, firmware_bias ? (*firmware_bias)[1] : NAN,
			firmware_bias ? (*firmware_bias)[2] : NAN, sensor.timestamp < sensor.settle_until,
			q.x, q.y, q.z, q.w,
			sensor.rate[0], sensor.rate[1], sensor.rate[2], sensor.age * 1e3f, sensor.horizon * 1e3f,
			sensor.reference_yaw.value_or(NAN), sensor.render_to_warp * 1e3f);
	}
	return sensor.attitude;
}

}

void switch_head_tracking_suspend()
{
	if (sensor.started)
	{
		trace.event("suspend");
		trace.flush();
		hidStopSevenSixAxisSensor();
		hidFinalizeSevenSixAxisSensor();
	}
	sensor = {};
	calibration_rest = {};
}

void switch_head_tracking_center_on_next_sample()
{
	trace.event("center_on_next_sample");
	sensor.reference_yaw.reset();
	sensor.pose.reset();
	sensor.horizon_hint_until = 0;
}

void switch_head_tracking_update(const bool flight)
{
	flight_tracking = flight;
	// The calibration polls the sensor itself, even with tracking off.
	if (calibration_start)
		return;
	if (!tracking_enabled() || !can_sample())
	{
		switch_head_tracking_suspend();
		return;
	}
	poll_sensor(SDL_GetTicks64(), flight ? 'f' : 'm');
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
	poll_sensor(SDL_GetTicks64(), 'w');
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
	if (!sensor.attitude || now - sensor.last_sample_at >= sample_gap_ms)
	{
		con_puts(CON_NORMAL, "Switch VR head tracking: recenter unavailable");
		return result::unavailable;
	}
	const auto view = heading(*sensor.attitude);
	if (view.horizontal < minimum_horizontal_view)
	{
		sensor.horizon_hint_until = now + 2000;
		con_puts(CON_NORMAL, "Switch VR head tracking: recenter skipped near vertical");
		return result::near_vertical;
	}
	sensor.horizon_hint_until = 0;
	sensor.reference_yaw = view.angle;
	update_camera_pose(*sensor.attitude, *sensor.attitude * rotation_over(sensor.rate, sensor.horizon));
	trace.event("recenter");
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
	calibration_rest = {};
	trace.event("calibration_start");
	con_puts(CON_NORMAL, "Switch VR head tracking: calibrating the console gyro at rest");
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
	poll_sensor(now, 'c');
	if (!sensor.started)
		return calibration_progress = {phase::unavailable};
	const auto seconds = calibration_rest.seconds();
	if (seconds >= calibration_seconds)
	{
		std::array<int16_t, 3> bias;
		bool valid = true;
		for (std::size_t i = 0; i != 3; ++i)
		{
			const auto mdeg = std::lround(calibration_rest.sum[i] / calibration_rest.samples / rad_per_mdeg);
			valid = valid && std::abs(mdeg) <= max_gyro_bias_mdeg_per_second;
			bias[i] = mdeg;
		}
		if (valid)
		{
			gyro_bias = bias;
			trace.event("calibration_saved");
			con_printf(CON_NORMAL, "Switch VR head tracking: calibrated gyro bias %+d %+d %+d mdeg/s from %u samples",
				bias[0], bias[1], bias[2], calibration_rest.samples);
			return calibration_progress = {phase::saved, 100};
		}
		calibration_rest = {};
	}
	if (now - *calibration_start >= calibration_timeout_ms)
	{
		const bool available = sensor.have_sample;
		con_printf(CON_NORMAL, "Switch VR head tracking: gyro calibration %s",
			available ? "timed out" : "has no console IMU samples");
		return calibration_progress = {available ? phase::timed_out : phase::unavailable};
	}
	// Brief stillness between movements is not worth showing.
	if (seconds < .2f)
		return calibration_progress = {phase::waiting};
	return calibration_progress = {phase::sampling, static_cast<unsigned>(seconds * 100 / calibration_seconds)};
}

void switch_head_tracking_end_calibration()
{
	calibration_start.reset();
	calibration_rest = {};
	trace.event("calibration_end");
	if (!tracking_enabled() || !can_sample())
		switch_head_tracking_suspend();
}

void switch_head_tracking_trace_frame()
{
	if (sensor.started && trace.enabled())
		trace.row("B,%llu\n", trace.ns());
}

}
#endif
