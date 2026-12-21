/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */
#pragma once

#include "dxxsconf.h"

#if defined(__SWITCH__) && DXX_USE_OGL
#include "fwd-vecmat.h"

namespace dcx {

enum class switch_gyro_calibration_phase
{
	waiting,
	sampling,
	saved,
	unavailable,
	timed_out,
};

struct switch_gyro_calibration_progress
{
	switch_gyro_calibration_phase phase;
	unsigned percent{};
};

enum class switch_head_tracking_recenter_result
{
	centered,
	unavailable,
	near_vertical,
};

// Update the sensor before drawing the player camera, for both eyes.
void switch_head_tracking_update(bool flight);
void switch_head_tracking_update_menu();
void switch_head_tracking_suspend();
void switch_head_tracking_center_on_next_sample();
const vms_matrix *switch_head_tracking_pose();
/* The head pose outside flight too, for the interface panel: menus,
 * briefings and movies hang where the player last centered the view.
 */
const vms_matrix *switch_head_tracking_interface_pose();
/* Poll the sensor again and return the newest pose, for turning a finished
 * frame just before it is shown. nullptr while tracking is off.
 */
const vms_matrix *switch_head_tracking_latest_pose();
// Hold - and press + outside the game window to center the view.
bool switch_head_tracking_recenter_from_menu();
switch_head_tracking_recenter_result switch_head_tracking_recenter();
bool switch_head_tracking_horizon_hint();

void switch_head_tracking_begin_calibration();
switch_gyro_calibration_progress switch_head_tracking_poll_calibration();
void switch_head_tracking_end_calibration();
// With -debug, mark the start of a frame in the IMU research trace.
void switch_head_tracking_trace_frame();

}

#ifdef DXX_BUILD_DESCENT
namespace dsx {

/* The head rotation that the player camera uses this frame, or nullptr
 * when the camera follows the ship.  Sound panning uses it too.
 */
const vms_matrix *switch_head_tracking_view_rotation();

}
#endif
#endif
