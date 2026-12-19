/*
 * This file is part of the DXX-Rebirth project. See COPYING.txt for license terms.
 */
#pragma once

#ifdef __SWITCH__
extern "C" {
#include <switch/services/hid.h>
}

namespace dcx {

void switch_init_controllers();
void switch_poll_controller();
void switch_flush_controller();
bool switch_controller_is_handheld();
// A Joy-Con or another rail controller sits on the console, whichever controller is selected.
bool switch_controller_rail_attached();
HidSixAxisSensorHandle switch_controller_sensor();

void rumble_left_low(float hz, float amp, uint16_t duration_ms = 0, float fade = 0.0f);
void rumble_right_low(float hz, float amp, uint16_t duration_ms = 0, float fade = 0.0f);
void rumble_left_high(float hz, float amp, uint16_t duration_ms = 0, float fade = 0.0f);
void rumble_right_high(float hz, float amp, uint16_t duration_ms = 0, float fade = 0.0f);
void rumble_stop();
}
#endif
