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
HidSixAxisSensorHandle switch_controller_sensor();

}
#endif
