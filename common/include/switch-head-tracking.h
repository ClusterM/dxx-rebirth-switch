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
switch_head_tracking_recenter_result switch_head_tracking_recenter();
bool switch_head_tracking_horizon_hint();

void switch_head_tracking_begin_calibration();
switch_gyro_calibration_progress switch_head_tracking_poll_calibration();
void switch_head_tracking_end_calibration();

}
#endif
